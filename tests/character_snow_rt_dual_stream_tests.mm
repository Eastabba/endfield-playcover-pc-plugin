#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <dispatch/dispatch.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <simd/simd.h>
#include <vector>

static void ULog(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stdout, format, args);
    va_end(args);
    fputc('\n', stdout);
}

#include "UFRCharacterSnowShadow.hpp"

static void Check(bool cond, const char* msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL character snow RT dual-stream: %s\n", msg);
        std::exit(1);
    }
}

static uint32_t PackOctNormalTangent(simd_float3 n, simd_float4 t)
{
    n = simd_normalize(n);
    const float l1 = std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z);
    simd_float2 oct = simd_make_float2(n.x / l1, n.y / l1);
    if (n.z < 0.0f) {
        simd_float2 old = oct;
        oct.x = (1.0f - std::fabs(old.y)) * (old.x >= 0.0f ? 1.0f : -1.0f);
        oct.y = (1.0f - std::fabs(old.x)) * (old.y >= 0.0f ? 1.0f : -1.0f);
    }
    oct = simd_clamp(oct, simd_make_float2(-1.0f, -1.0f), simd_make_float2(1.0f, 1.0f));
    simd_float3 basis = simd_make_float3(n.y - n.z, n.z - n.x, n.x - n.y);
    basis = simd_normalize(basis - n * simd_dot(basis, n));
    simd_float3 bitangent = simd_normalize(simd_cross(n, basis));
    simd_float2 tv = simd_make_float2(simd_dot(t.xyz, basis), simd_dot(t.xyz, bitangent));
    const float tl1 = std::max(1e-6f, std::fabs(tv.x) + std::fabs(tv.y));
    const float tz = (1.0f - tv.x / tl1) * (tv.y < 0.0f ? -1.0f : 1.0f) * 0.5f;
    const uint32_t bx = static_cast<uint32_t>(static_cast<int32_t>(oct.x * 511.0f)) & 1023u;
    const uint32_t by = static_cast<uint32_t>(static_cast<int32_t>(oct.y * 511.0f)) & 1023u;
    const uint32_t bz = static_cast<uint32_t>(static_cast<int32_t>(std::clamp(tz, -1.0f, 1.0f) * 511.0f)) & 1023u;
    const uint32_t bw = (t.w >= 0.0f ? 1u : 0u) << 31u;
    return bx | (by << 10u) | (bz << 20u) | (1u << 30u) | bw;
}

static NSString* LoadHGMeshSkinningMSL()
{
    NSString* resPath = @"/Applications/Endfield.app/Data/unity default resources";
    NSData* data = [NSData dataWithContentsOfFile:resPath];
    if (data && data.length > 0) {
        const char* bytes = static_cast<const char*>(data.bytes);
        const size_t len = data.length;
        const char* key = "HGMeshSkinning";
        const char* found = static_cast<const char*>(memmem(bytes, len, key, strlen(key)));
        if (found) {
            const size_t off = static_cast<size_t>(found - bytes);
            const char* mslStart = static_cast<const char*>(
                memmem(bytes + off, len - off, "#include <metal_stdlib>", 23));
            if (mslStart) {
                const char* mslEnd = static_cast<const char*>(
                    memchr(mslStart, '\0', len - static_cast<size_t>(mslStart - bytes)));
                if (mslEnd && mslEnd > mslStart) {
                    return [[NSString alloc] initWithBytes:mslStart
                                                    length:static_cast<NSUInteger>(mslEnd - mslStart)
                                                  encoding:NSUTF8StringEncoding];
                }
            }
        }
    }
    return nil;
}

static id<MTLTexture> UploadRealSnowTexture(id<MTLDevice> device)
{
    NSData* data = [NSData dataWithContentsOfFile:@"UFRPCCharacterSnowTex.bin"];
    Check(data != nil && data.length == 5592432, "UFRPCCharacterSnowTex.bin missing or wrong size");
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBC7_RGBAUnorm
                                                                                  width:2048
                                                                                 height:2048
                                                                              mipmapped:YES];
    td.mipmapLevelCount = 12;
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    Check(tex != nil, "cannot allocate BC7 snow texture");
    const uint8_t* ptr = static_cast<const uint8_t*>(data.bytes);
    size_t off = 0;
    for (NSUInteger level = 0; level < 12; ++level) {
        const NSUInteger w = std::max<NSUInteger>(1, 2048 >> level);
        const NSUInteger h = std::max<NSUInteger>(1, 2048 >> level);
        const NSUInteger bw = (w + 3) / 4;
        const NSUInteger bh = (h + 3) / 4;
        const NSUInteger bpr = bw * 16;
        const NSUInteger bytes = bpr * bh;
        [tex replaceRegion:MTLRegionMake2D(0, 0, w, h)
               mipmapLevel:level
                 withBytes:ptr + off
               bytesPerRow:bpr];
        off += bytes;
    }
    Check(off == 5592432, "BC7 mip upload size mismatch");
    return tex;
}

static id<MTLTexture> MakeDummy2D(id<MTLDevice> device, MTLPixelFormat fmt, float r, float g, float b, float a)
{
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:4 height:4 mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    if (fmt == MTLPixelFormatRGBA8Unorm) {
        uint8_t px[4 * 4 * 4];
        for (int i = 0; i < 16; ++i) {
            px[i * 4 + 0] = static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f);
            px[i * 4 + 1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f);
            px[i * 4 + 2] = static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f);
            px[i * 4 + 3] = static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f);
        }
        [tex replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:px bytesPerRow:16];
    } else if (fmt == MTLPixelFormatDepth32Float) {
        float px[16];
        for (int i = 0; i < 16; ++i) px[i] = 1.0f;
        [tex replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:px bytesPerRow:16];
    }
    return tex;
}

static id<MTLTexture> MakeDummyCube(id<MTLDevice> device)
{
    MTLTextureDescriptor* td = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                     size:4
                                                                                mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    uint8_t px[4 * 4 * 4];
    std::memset(px, 128, sizeof(px));
    for (NSUInteger slice = 0; slice < 6; ++slice) {
        [tex replaceRegion:MTLRegionMake2D(0, 0, 4, 4)
               mipmapLevel:0
                     slice:slice
                 withBytes:px
               bytesPerRow:16
             bytesPerImage:64];
    }
    return tex;
}

// Helper: compile & run the real dual-stream vertex+fragment pair from UFRCharacterSnowShaders.bin
// for both packed (stride=16) and unpacked (stride=40) bind-pose meshes!
static void RunDualStreamPixelEquivalenceTest(
    id<MTLDevice> device,
    id<MTLCommandQueue> queue,
    id<MTLComputePipelineState> skinPSO,
    id<MTLFunction> snowVert,
    id<MTLFunction> snowFrag,
    id<MTLTexture> snowTex,
    bool packedNormal)
{
    printf("Testing RT dual-stream equivalence (packedNormal=%d)...\n", packedNormal ? 1 : 0);

    // 1. Build a Z-up character triangle in Bind Pose (x in [-0.4,0.4], y in [-0.1,0.1], z in [0.4,1.2] = torso height!)
    //    With bit 0x10 set, (x, z, -y) puts height in Y=[0.4,1.2] and normal (0, 0, 1) Z-up becomes (0, 1, 0) Y-up!
    const uint32_t stride = packedNormal ? 16u : 40u;
    const uint32_t vertCount = 3u;
    const NSUInteger bindOffset = 256;
    const NSUInteger outOffset = 4096;

    id<MTLBuffer> bindBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    id<MTLBuffer> outBuf = [device newBufferWithLength:16384 options:MTLResourceStorageModeShared];
    outBuf.label = @"compute skin vertex buffer";
    UFRCharacterSnowShadow::NoteBufferCreated(bindBuf);
    UFRCharacterSnowShadow::NoteBufferCreated(outBuf);

    // Bind-pose vertices in DCC Z-up coordinates: facing +Z (upward in Z-up!)
    const simd_float3 bindPositions[3] = {
        simd_make_float3(-0.45f, 0.05f, 0.50f),
        simd_make_float3( 0.45f, 0.05f, 0.50f),
        simd_make_float3( 0.00f, 0.05f, 1.30f),
    };
    const simd_float3 bindNormal = simd_normalize(simd_make_float3(0.05f, -0.10f, 0.99f)); // Z-up upward normal
    const simd_float4 bindTangent = simd_make_float4(1.0f, 0.0f, 0.0f, 1.0f);

    uint8_t* bindBytes = static_cast<uint8_t*>(bindBuf.contents) + bindOffset;
    for (uint32_t v = 0; v < vertCount; ++v) {
        uint8_t* dst = bindBytes + v * stride;
        std::memcpy(dst, &bindPositions[v], 12);
        if (packedNormal) {
            uint32_t packed = PackOctNormalTangent(bindNormal, bindTangent);
            std::memcpy(dst + 12, &packed, 4);
        } else {
            std::memcpy(dst + 12, &bindNormal, 12);
            std::memcpy(dst + 24, &bindTangent, 16);
        }
    }

    // Bone weights & indices (1 bone, weight = 1.0, bone index = 0)
    id<MTLBuffer> weightIdxBuf = [device newBufferWithLength:1024 options:MTLResourceStorageModeShared];
    UFRCharacterSnowShadow::NoteBufferCreated(weightIdxBuf);
    struct WeightIdx { simd_float4 w; uint32_t idx[4]; };
    WeightIdx* wi = static_cast<WeightIdx*>(weightIdxBuf.contents);
    for (uint32_t v = 0; v < vertCount; ++v) {
        wi[v].w = simd_make_float4(1.0f, 0.0f, 0.0f, 0.0f);
        wi[v].idx[0] = 0; wi[v].idx[1] = 0; wi[v].idx[2] = 0; wi[v].idx[3] = 0;
    }

    // Bone matrix: rotates Z-up -> Y-up + rotates 35 deg around Y + translates (0.6, -0.7, 0.2)
    // This makes skinned positions dramatically different from bind pose (just like live character animation!)
    // Row-major 3x4 (3 float4 rows):
    //   row0 = (cos(a),  0, sin(a), tx) -> wait, first apply Z-up -> Y-up: (x, z, -y) then animate!
    //   x' =  0.82*x + 0.57*y + 0.00*z + 0.35
    //   y' =  0.00*x + 0.00*y + 1.00*z - 0.85   (so skinned y' is in [-0.35, +0.45], right in NDC!)
    //   z' = -0.57*x + 0.82*y + 0.00*z + 0.10
    id<MTLBuffer> boneMatBuf = [device newBufferWithLength:1024 options:MTLResourceStorageModeShared];
    simd_float4* boneRows = static_cast<simd_float4*>(boneMatBuf.contents);
    // Note: vertex shader uses index = boneOffset + 3 + boneIdx*3!
    // Set both slot 0..2 (for compute skinning with skinMatricesOffset=0) and slot 3..5 (for VS skinning with base=0 -> +3)
    const simd_float4 r0 = simd_make_float4( 0.82f,  0.57f, 0.00f,  0.15f);
    const simd_float4 r1 = simd_make_float4( 0.00f,  0.00f, 1.00f, -0.85f);
    const simd_float4 r2 = simd_make_float4(-0.57f,  0.82f, 0.00f,  0.50f);
    boneRows[0] = r0; boneRows[1] = r1; boneRows[2] = r2;
    boneRows[3] = r0; boneRows[4] = r1; boneRows[5] = r2;

    // 2. Run REAL HGMeshSkinning.compute on GPU!
    id<MTLBuffer> infoBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    id<MTLBuffer> idxBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    UFRCharacterSnowShadow::SkinningInfo info{};
    const uint64_t bindAddr = bindBuf.gpuAddress;
    const uint64_t wiAddr = weightIdxBuf.gpuAddress;
    info.vertexBufferAddress0 = static_cast<uint32_t>(bindAddr >> 32);
    info.vertexBufferAddress1 = static_cast<uint32_t>(bindAddr & 0xffffffffu);
    info.vertexBufferOffset = static_cast<uint32_t>(bindOffset);
    info.vertexBufferStride = stride;
    info.weightIndexAddress0 = static_cast<uint32_t>(wiAddr >> 32);
    info.weightIndexAddress1 = static_cast<uint32_t>(wiAddr & 0xffffffffu);
    info.weightOffset = 0;
    info.indexOffset = 16;
    info.weightIndexStride = sizeof(WeightIdx);
    info.packedInfo = 3u | (1u << 2u); // hasTangent(1) | hasNormal(2) | boneCount=1 (unpacked weights)
    info.skinMatricesOffset = 0;
    info.startGroupId = 0;
    info.vertexCount = vertCount;
    info.outVertexOffset = static_cast<uint32_t>(outOffset);
    std::memcpy(infoBuf.contents, &info, sizeof(info));
    static_cast<uint32_t*>(idxBuf.contents)[0] = 0;

    id<MTLCommandBuffer> skinCB = [queue commandBuffer];
    id<MTLComputeCommandEncoder> ce = [skinCB computeCommandEncoder];
    [ce setComputePipelineState:skinPSO];
    UFRCharacterSnowShadow::ComputePipelineBound(ce, skinPSO);
    [ce setBuffer:boneMatBuf offset:0 atIndex:0];
    [ce setBuffer:outBuf offset:0 atIndex:1];
    [ce setBuffer:infoBuf offset:0 atIndex:2];
    [ce setBuffer:idxBuf offset:0 atIndex:3];
    UFRCharacterSnowShadow::ComputeBufferBound(ce, boneMatBuf, 0, 0);
    UFRCharacterSnowShadow::ComputeBufferBound(ce, outBuf, 0, 1);
    UFRCharacterSnowShadow::ComputeBufferBound(ce, infoBuf, 0, 2);
    UFRCharacterSnowShadow::ComputeBufferBound(ce, idxBuf, 0, 3);
    [ce useResource:bindBuf usage:MTLResourceUsageRead];
    [ce useResource:weightIdxBuf usage:MTLResourceUsageRead];
    const MTLSize grid = MTLSizeMake(1, 1, 1);
    const MTLSize tg = MTLSizeMake(128, 1, 1);
    UFRCharacterSnowShadow::NoteComputeDispatch(ce, grid, tg);
    [ce dispatchThreadgroups:grid threadsPerThreadgroup:tg];
    [ce endEncoding];
    UFRCharacterSnowShadow::ComputeEndEncoder(ce);
    [skinCB commit];
    [skinCB waitUntilCompleted];
    Check(skinCB.status == MTLCommandBufferStatusCompleted, "HGMeshSkinning.compute GPU execution failed");

    // Verify tracker mapped (outBuf, outOffset) -> (bindBuf, bindOffset)
    id<MTLBuffer> resolvedBuf = nil;
    NSUInteger resolvedOff = 0;
    const auto lu = UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(
        outBuf, outOffset, stride, device, resolvedBuf, resolvedOff);
    Check(lu == UFRCharacterSnowShadow::SkinnedLookup::Matched &&
          resolvedBuf == bindBuf && resolvedOff == bindOffset,
          "LookupComputeSkinnedBindPose failed to map HGMeshSkinning output to Bind-Pose buffer");

    // Verify HGMeshSkinning actually produced animated (moved) vertices in outBuf
    simd_float3 skinnedPos0;
    std::memcpy(&skinnedPos0, static_cast<const uint8_t*>(outBuf.contents) + outOffset, 12);
    Check(std::fabs(skinnedPos0.y - (bindPositions[0].z - 0.85f)) < 1e-3f,
          "HGMeshSkinning.compute did not skin vertex 0 as expected");

    // 3. Build real dual-stream render PSO using snowVert + snowFrag
    MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;  vd.attributes[0].bufferIndex = 20;
    vd.attributes[1].format = MTLVertexFormatFloat2; vd.attributes[1].offset = 0;  vd.attributes[1].bufferIndex = 21;
    vd.attributes[2].format = packedNormal ? MTLVertexFormatFloat : MTLVertexFormatFloat3;
    vd.attributes[2].offset = 12; vd.attributes[2].bufferIndex = 20;
    vd.attributes[3].format = packedNormal ? MTLVertexFormatFloat : MTLVertexFormatFloat4;
    vd.attributes[3].offset = packedNormal ? 12 : 24; vd.attributes[3].bufferIndex = 20;
    vd.attributes[4].format = MTLVertexFormatFloat4; vd.attributes[4].offset = 0;  vd.attributes[4].bufferIndex = 22;
    vd.attributes[5].format = MTLVertexFormatFloat4; vd.attributes[5].offset = 0;  vd.attributes[5].bufferIndex = 23;
    vd.attributes[6].format = MTLVertexFormatUInt4;  vd.attributes[6].offset = 16; vd.attributes[6].bufferIndex = 23;
    // Dual-stream Bind-Pose attributes on slot 30
    vd.attributes[14].format = vd.attributes[0].format; vd.attributes[14].offset = 0;  vd.attributes[14].bufferIndex = 30;
    vd.attributes[15].format = vd.attributes[2].format; vd.attributes[15].offset = 12; vd.attributes[15].bufferIndex = 30;
    vd.layouts[20].stride = stride;
    vd.layouts[21].stride = 8;
    vd.layouts[22].stride = 16;
    vd.layouts[23].stride = sizeof(WeightIdx);
    vd.layouts[30].stride = stride;

    MTLRenderPipelineDescriptor* psoDesc = [MTLRenderPipelineDescriptor new];
    psoDesc.vertexFunction = snowVert;
    psoDesc.fragmentFunction = snowFrag;
    psoDesc.vertexDescriptor = vd;
    psoDesc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    psoDesc.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA16Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> snowPSO = [device newRenderPipelineStateWithDescriptor:psoDesc error:&err];
    Check(snowPSO != nil, err ? err.description.UTF8String : "snowPSO compile failed");

    // Constant buffers matching CharacterNPR vertex + fragment expectations
    id<MTLBuffer> uvBuf = [device newBufferWithLength:256 options:MTLResourceStorageModeShared];
    simd_float2* uvs = static_cast<simd_float2*>(uvBuf.contents);
    uvs[0] = simd_make_float2(0.1f, 0.1f);
    uvs[1] = simd_make_float2(0.9f, 0.1f);
    uvs[2] = simd_make_float2(0.5f, 0.9f);
    // Populate prevPosBuf with the compute-skinned vertex positions (matches Unity's previous-frame compute-skinned buffer)
    id<MTLBuffer> prevPosBuf = [device newBufferWithLength:256 options:MTLResourceStorageModeShared];
    std::memset(prevPosBuf.contents, 0, 256);
    simd_float4* prevPos = static_cast<simd_float4*>(prevPosBuf.contents);
    for (uint32_t v = 0; v < vertCount; ++v) {
        simd_float3 sp;
        std::memcpy(&sp, static_cast<const uint8_t*>(outBuf.contents) + outOffset + v * stride, 12);
        prevPos[v] = simd_make_float4(sp.x, sp.y, sp.z, 1.0f);
    }

    id<MTLBuffer> cb0 = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    id<MTLBuffer> cb1 = [device newBufferWithLength:8192 options:MTLResourceStorageModeShared];
    id<MTLBuffer> cb2 = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
    id<MTLBuffer> cb6 = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    std::memset(cb0.contents, 0, 4096);
    std::memset(cb1.contents, 0, 8192);
    std::memset(cb2.contents, 0, 65536);
    std::memset(cb6.contents, 0, 4096);

    // Identity ViewProj in cb0 at matrix offset 8 (8*64 or member 8 — let's inspect via identity at all 4x4 slots)
    // In ufr_snow_vertex:
    //   cb0 member 8 (offset 8*16 = 128? Let's set identity for 4x4 matrices at cb0 member 8 & 15)
    // Wait: let's check actual cb0 layout from ufr_snow_vertex:
    //   cb0 = { mat4[2], ... } -> actually let's fill identity into cb2[0].worldMat (member 0 = 4x4 identity)
    //   and cb0 viewProj (offset 0x100 = 256 or member 8). Let's read cb0 & cb2 exact byte offsets from snowVert reflection!
    MTLRenderPipelineReflection* refl = nil;
    id<MTLRenderPipelineState> reflPSO = [device newRenderPipelineStateWithDescriptor:psoDesc
                                                                              options:MTLPipelineOptionBindingInfo
                                                                           reflection:&refl
                                                                                error:&err];
    (void)reflPSO;
    auto isMat4Member = [](MTLStructMember* m) -> bool {
        if (m.dataType == MTLDataTypeFloat4x4) return true;
        if (m.dataType == MTLDataTypeStruct && m.structType && m.structType.members.count == 1) {
            MTLStructMember* inner = m.structType.members.firstObject;
            if (inner.dataType == MTLDataTypeArray && inner.arrayType &&
                inner.arrayType.elementType == MTLDataTypeFloat4 &&
                inner.arrayType.arrayLength == 4) {
                return true;
            }
        }
        return false;
    };
    auto setMat4Identity = [](uint8_t* base, NSUInteger byteOff) {
        float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        std::memcpy(base + byteOff, m, sizeof(m));
    };
    uint32_t instanceFlagsOffset = 0;
    int cb0Mats = 0, cb2Mats = 0;
    for (id<MTLBinding> binding in refl.vertexBindings) {
        if (binding.type != MTLBindingTypeBuffer) continue;
        id<MTLBufferBinding> bb = (id<MTLBufferBinding>)binding;
        if (binding.index == 0 && bb.bufferStructType) {
            for (MTLStructMember* m in bb.bufferStructType.members) {
                if (isMat4Member(m)) {
                    setMat4Identity(static_cast<uint8_t*>(cb0.contents), m.offset);
                    ++cb0Mats;
                }
            }
        }
        if (binding.index == 2 && bb.bufferStructType) {
            // type_cbuffer_2 -> array of instance structs; member 0 & 3 are world/prevWorld mat4, member 1.w is flags
            MTLStructMember* arrM = bb.bufferStructType.members.firstObject;
            MTLStructType* instSt = arrM.arrayType.elementStructType;
            for (MTLStructMember* m in instSt.members) {
                if (isMat4Member(m)) {
                    setMat4Identity(static_cast<uint8_t*>(cb2.contents), m.offset);
                    ++cb2Mats;
                } else if (m.dataType == MTLDataTypeFloat4 && instanceFlagsOffset == 0) {
                    instanceFlagsOffset = static_cast<uint32_t>(m.offset + 12);
                }
            }
        }
    }
    Check(cb0Mats > 0 && cb2Mats > 0 && instanceFlagsOffset != 0,
          "failed to reflect cb0/cb2 matrices or instanceFlagsOffset");

    // Set realistic exposure/lighting/snow parameters in cb1, cb2, cb6 from fragment reflection:
    //   cb1[20] = exposure {1,1,1,1}, cb1[22] = {1,1,1,1}, cb1[92] = {0, 0, 2.25, 0}
    //   cb2[0].member7 = snow byte 204 (0xCC << 24)
    //   cb6[13..15] = brightness/saturation/contrast = 1.0, cb6[20] = snow threshold = 0.05
    for (id<MTLBinding> binding in refl.fragmentBindings) {
        if (binding.type != MTLBindingTypeBuffer) continue;
        id<MTLBufferBinding> bb = (id<MTLBufferBinding>)binding;
        if (binding.index == 1 && bb.bufferStructType) {
            auto setF4 = [&](NSUInteger idx, float a, float b, float c, float d) {
                if (idx < bb.bufferStructType.members.count) {
                    float v[4] = {a, b, c, d};
                    std::memcpy(static_cast<uint8_t*>(cb1.contents) + bb.bufferStructType.members[idx].offset, v, sizeof(v));
                }
            };
            // Populate directional/SH/exposure/env constants so character albedo + snow are visibly lit
            for (NSUInteger m = 0; m < bb.bufferStructType.members.count; ++m) {
                MTLStructMember* mem = bb.bufferStructType.members[m];
                if (mem.dataType == MTLDataTypeFloat4 &&
                    (m == 20 || m == 22 || m == 84 || m == 90 || m == 91 || m == 95 || m == 97)) {
                    setF4(m, 1.0f, 1.0f, 1.0f, 1.0f);
                }
            }
            // Populate SH ambient coefficients + exposure, keeping cb1[9] (TAA jitter) at 0!
            for (NSUInteger m = 0; m < std::min<NSUInteger>(25, bb.bufferStructType.members.count); ++m) {
                if (m == 9) continue; // TAA jitter offset: MUST stay 0!
                MTLStructMember* mem = bb.bufferStructType.members[m];
                if (mem.dataType == MTLDataTypeFloat4) {
                    setF4(m, 0.8f, 0.8f, 0.8f, 1.0f);
                }
            }
            setF4(20, 1.0f, 1.0f, 1.0f, 1.0f); // exposure = 1.0
            setF4(82, 1.0f, 1.0f, 1.0f, 1.0f); // direct & indirect light intensity = 1.0
            setF4(84, 1.0f, 1.0f, 1.0f, 1.0f); // env/diffuse irradiance tint = 1.0
            setF4(90, 1.0f, 1.0f, 1.0f, 1.0f); // rim/direct light color = 1.0
            setF4(92, 0.0f, 0.0f, 2.25f, 0.0f); // snow tiling = 2.25, read cb2[0].member7.x
            setF4(94, 0.0f, 0.0f, 0.0f, 1.0f); // skip height/aerial fog in unit test
            setF4(111, 0.0f, 0.0f, 0.0f, 1.0f); // SH ambient R L0 = 1.0
            setF4(112, 0.0f, 0.0f, 0.0f, 1.0f); // SH ambient G L0 = 1.0
            setF4(113, 0.0f, 0.0f, 0.0f, 1.0f); // SH ambient B L0 = 1.0
        }
        if (binding.index == 2 && bb.bufferStructType) {
            // Put snow=204 (0xCC << 24) ONLY in cb2[0].member7 (weather packed marker);
            // keep member 2 (bone matrix offsets) at 0 so VS skinning reads boneRows[3..5]!
            MTLStructMember* arrM = bb.bufferStructType.members.firstObject;
            MTLStructType* instSt = arrM.arrayType.elementStructType;
            Check(instSt.members.count > 7, "cb2 instance struct missing member 7");
            MTLStructMember* weatherM = instSt.members[7];
            uint32_t packedSnow = (204u << 24u);
            std::memcpy(static_cast<uint8_t*>(cb2.contents) + weatherM.offset, &packedSnow, 4);
        }
        if (binding.index == 6 && bb.bufferStructType) {
            auto setF1 = [&](NSUInteger idx, float val) {
                if (idx < bb.bufferStructType.members.count &&
                    bb.bufferStructType.members[idx].dataType == MTLDataTypeFloat) {
                    std::memcpy(static_cast<uint8_t*>(cb6.contents) + bb.bufferStructType.members[idx].offset, &val, 4);
                }
            };
            setF1(0, 0.5f);  // smoothness
            setF1(6, 1.0f);
            setF1(13, 1.0f); // brightness
            setF1(14, 1.0f); // saturation
            setF1(15, 1.0f); // contrast
            setF1(18, 0.8f); // shadow color scale
            setF1(19, 1.0f); // shadow saturation
            setF1(20, 0.05f); // snow threshold
            if (bb.bufferStructType.members.count > 24 &&
                bb.bufferStructType.members[24].dataType == MTLDataTypeFloat4) {
                float baseColor[4] = {0.15f, 0.25f, 0.75f, 1.0f}; // blue character outfit
                std::memcpy(static_cast<uint8_t*>(cb6.contents) + bb.bufferStructType.members[24].offset,
                            baseColor, sizeof(baseColor));
            }
        }
    }

    // Prepare dummy fragment textures & buffers matching snowFrag reflection
    id<MTLBuffer> dummyBuf = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
    std::memset(dummyBuf.contents, 0, 65536);
    id<MTLTexture> dummyDepth = MakeDummy2D(device, MTLPixelFormatDepth32Float, 1, 1, 1, 1);
    id<MTLTexture> dummyColor = MakeDummy2D(device, MTLPixelFormatRGBA8Unorm, 0.25f, 0.30f, 0.70f, 1.0f);
    id<MTLTexture> dummyCube = MakeDummyCube(device);
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterLinear;
    sd.sAddressMode = MTLSamplerAddressModeRepeat;
    sd.tAddressMode = MTLSamplerAddressModeRepeat;
    id<MTLSamplerState> sampler = [device newSamplerStateWithDescriptor:sd];

    const NSUInteger W = 64, H = 64;
    struct RenderResult {
        std::vector<float> rt0;
        std::vector<float> rt1;
    };
    auto renderCase = [&](uint32_t instFlags, id<MTLBuffer> posBuf, NSUInteger posOff,
                          id<MTLBuffer> bindStreamBuf, NSUInteger bindStreamOff) -> RenderResult {
        std::memcpy(static_cast<uint8_t*>(cb2.contents) + instanceFlagsOffset, &instFlags, 4);
        MTLTextureDescriptor* rtd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                       width:W height:H mipmapped:NO];
        rtd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        rtd.storageMode = MTLStorageModeShared;
        id<MTLTexture> rt0 = [device newTextureWithDescriptor:rtd];
        id<MTLTexture> rt1 = [device newTextureWithDescriptor:rtd];
        MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
        rpd.colorAttachments[0].texture = rt0;
        rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
        rpd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        rpd.colorAttachments[1].texture = rt1;
        rpd.colorAttachments[1].loadAction = MTLLoadActionClear;
        rpd.colorAttachments[1].storeAction = MTLStoreActionStore;
        rpd.colorAttachments[1].clearColor = MTLClearColorMake(0, 0, 0, 0);

        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rpd];
        [re setFrontFacingWinding:MTLWindingCounterClockwise];
        [re setRenderPipelineState:snowPSO];
        for (id<MTLBinding> binding in refl.vertexBindings) {
            if (binding.type == MTLBindingTypeBuffer && binding.index < 20) {
                [re setVertexBuffer:dummyBuf offset:0 atIndex:binding.index];
            }
        }
        [re setVertexBuffer:cb0 offset:0 atIndex:0];
        [re setVertexBuffer:cb1 offset:0 atIndex:1];
        [re setVertexBuffer:cb2 offset:0 atIndex:2];
        [re setVertexBuffer:cb6 offset:0 atIndex:3];
        [re setVertexBuffer:boneMatBuf offset:0 atIndex:4];
        [re setVertexBuffer:posBuf offset:posOff atIndex:20];
        [re setVertexBuffer:uvBuf offset:0 atIndex:21];
        [re setVertexBuffer:prevPosBuf offset:0 atIndex:22];
        [re setVertexBuffer:weightIdxBuf offset:0 atIndex:23];
        [re setVertexBuffer:bindStreamBuf offset:bindStreamOff atIndex:30];

        for (id<MTLBinding> binding in refl.fragmentBindings) {
            if (binding.type == MTLBindingTypeBuffer) {
                [re setFragmentBuffer:dummyBuf offset:0 atIndex:binding.index];
            } else if (binding.type == MTLBindingTypeTexture) {
                id<MTLTextureBinding> tb = (id<MTLTextureBinding>)binding;
                if (binding.index == 16) {
                    [re setFragmentTexture:snowTex atIndex:16];
                } else if (tb.depthTexture) {
                    [re setFragmentTexture:dummyDepth atIndex:binding.index];
                } else if (tb.textureType == MTLTextureTypeCube) {
                    [re setFragmentTexture:dummyCube atIndex:binding.index];
                } else {
                    [re setFragmentTexture:dummyColor atIndex:binding.index];
                }
            } else if (binding.type == MTLBindingTypeSampler) {
                [re setFragmentSamplerState:sampler atIndex:binding.index];
            }
        }
        [re setFragmentBuffer:cb0 offset:0 atIndex:0];
        [re setFragmentBuffer:cb1 offset:0 atIndex:1];
        [re setFragmentBuffer:cb2 offset:0 atIndex:2];
        [re setFragmentBuffer:cb6 offset:0 atIndex:6];
        [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [re endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        Check(cb.status == MTLCommandBufferStatusCompleted, "render frame failed");

        auto readRT = [&](id<MTLTexture> tex) {
            std::vector<uint16_t> raw(W * H * 4);
            [tex getBytes:raw.data() bytesPerRow:W * 8 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
            std::vector<float> out(W * H * 4);
            for (size_t i = 0; i < raw.size(); ++i) {
                __fp16 h;
                std::memcpy(&h, &raw[i], 2);
                out[i] = static_cast<float>(h);
            }
            return out;
        };
        return RenderResult{readRT(rt0), readRT(rt1)};
    };

    // Frame A (RT OFF: VS skinning enabled -> 1 | 0x10 | 0x20, posBuf = bindBuf, bindStream = bindBuf)
    auto frameA = renderCase(1u | 0x10u | 0x20u, bindBuf, bindOffset, bindBuf, bindOffset);
    // Frame B (RT ON + Dual-Stream Fix: compute-skinned -> 1 | 0x10, posBuf = outBuf, bindStream = resolved bindBuf)
    auto frameB = renderCase(1u | 0x10u, outBuf, outOffset, resolvedBuf, resolvedOff);
    // Frame C (RT ON WITHOUT Fix: compute-skinned -> 1 | 0x10, posBuf = outBuf, bindStream = outBuf [BUG!])
    auto frameC = renderCase(1u | 0x10u, outBuf, outOffset, outBuf, outOffset);

    int nonzeroPixels = 0;
    int rt1NonzeroPixels = 0;
    float maxDiffAB = 0.0f;
    float maxDiffRt1AB = 0.0f;
    float maxDiffAC = 0.0f;
    int diffPixelsAC = 0;
    for (size_t i = 0; i < W * H; ++i) {
        const float a0 = frameA.rt0[i * 4 + 0], a1 = frameA.rt0[i * 4 + 1], a2 = frameA.rt0[i * 4 + 2];
        const float b0 = frameB.rt0[i * 4 + 0], b1 = frameB.rt0[i * 4 + 1], b2 = frameB.rt0[i * 4 + 2];
        const float c0 = frameC.rt0[i * 4 + 0], c1 = frameC.rt0[i * 4 + 1], c2 = frameC.rt0[i * 4 + 2];
        if (a0 != 0.0f || a1 != 0.0f || a2 != 0.0f) ++nonzeroPixels;
        if (frameA.rt1[i * 4 + 2] != 0.0f) ++rt1NonzeroPixels;
        const float dab = std::max({std::fabs(a0 - b0), std::fabs(a1 - b1), std::fabs(a2 - b2)});
        const float dac = std::max({std::fabs(a0 - c0), std::fabs(a1 - c1), std::fabs(a2 - c2)});
        const float dr1 = std::max({
            std::fabs(frameA.rt1[i * 4 + 0] - frameB.rt1[i * 4 + 0]),
            std::fabs(frameA.rt1[i * 4 + 1] - frameB.rt1[i * 4 + 1]),
            std::fabs(frameA.rt1[i * 4 + 2] - frameB.rt1[i * 4 + 2]),
            std::fabs(frameA.rt1[i * 4 + 3] - frameB.rt1[i * 4 + 3])
        });
        maxDiffAB = std::max(maxDiffAB, dab);
        maxDiffRt1AB = std::max(maxDiffRt1AB, dr1);
        maxDiffAC = std::max(maxDiffAC, dac);
        if (dac > 0.02f) ++diffPixelsAC;
    }
    const size_t mid = (H / 2) * W + (W / 2);
    printf("  packedNormal=%d: coveredRT0=%d coveredRT1=%d midRT0=(%.4f,%.4f,%.4f,%.4f) midRT1=(%.4f,%.4f,%.4f,%.4f) maxDiffRT0(OFF vs ON_FIX)=%.6f maxDiffRT1(OFF vs ON_FIX)=%.6f maxDiffRT0(OFF vs ON_BUG)=%.6f bugDiffPixels=%d\n",
           packedNormal ? 1 : 0, nonzeroPixels, rt1NonzeroPixels,
           frameA.rt0[mid*4+0], frameA.rt0[mid*4+1], frameA.rt0[mid*4+2], frameA.rt0[mid*4+3],
           frameA.rt1[mid*4+0], frameA.rt1[mid*4+1], frameA.rt1[mid*4+2], frameA.rt1[mid*4+3],
           maxDiffAB, maxDiffRt1AB, maxDiffAC, diffPixelsAC);
    Check(nonzeroPixels > 50, "triangle did not cover enough pixels");
    Check(maxDiffAB < 0.005f, "RT ON with dual-stream fix diverged from RT OFF reference (RT0)!");
    Check(maxDiffRt1AB < 0.005f, "RT ON with dual-stream fix diverged from RT OFF reference (RT1)!");
    Check(maxDiffAC > 0.05f && diffPixelsAC > 20, "RT ON bug control did not diverge (snow path not exercised!)");
}

static void RunTrackerEdgeCaseTests(id<MTLDevice> device)
{
    printf("Testing tracker ring-buffer overwrite, sub-offset, and fail-fast fallback...\n");
    id<MTLBuffer> bindA = [device newBufferWithLength:2048 options:MTLResourceStorageModeShared];
    id<MTLBuffer> bindB = [device newBufferWithLength:2048 options:MTLResourceStorageModeShared];
    id<MTLBuffer> outBuf = [device newBufferWithLength:8192 options:MTLResourceStorageModeShared];
    id<MTLBuffer> infoBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    id<MTLBuffer> idxBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    UFRCharacterSnowShadow::NoteBufferCreated(bindA);
    UFRCharacterSnowShadow::NoteBufferCreated(bindB);
    UFRCharacterSnowShadow::NoteBufferCreated(outBuf);

    // Fake compute pipeline & encoder using real NSObject
    NSObject* fakeLib = [NSObject new];
    NSObject* fakeFn = [NSObject new];
    NSObject* fakePSO = [NSObject new];
    NSObject* fakeEnc = [NSObject new];
    NSString* skinSrc = LoadHGMeshSkinningMSL();
    Check(skinSrc != nil, "LoadHGMeshSkinningMSL failed");
    UFRCharacterSnowShadow::NoteComputeLibraryFromSource(fakeLib, skinSrc);
    UFRCharacterSnowShadow::NoteComputeFunction(fakeFn, fakeLib, @"computeMain");
    UFRCharacterSnowShadow::NoteComputePipeline(fakePSO, fakeFn);
    UFRCharacterSnowShadow::ComputePipelineBound(fakeEnc, fakePSO);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeEnc, outBuf, 0, 1);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeEnc, infoBuf, 0, 2);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeEnc, idxBuf, 0, 3);

    auto dispatchMapping = [&](id<MTLBuffer> srcBind, uint32_t srcOff, uint32_t outOff, uint32_t stride, uint32_t vCount) {
        UFRCharacterSnowShadow::SkinningInfo info{};
        const uint64_t addr = srcBind.gpuAddress;
        info.vertexBufferAddress0 = static_cast<uint32_t>(addr >> 32);
        info.vertexBufferAddress1 = static_cast<uint32_t>(addr & 0xffffffffu);
        info.vertexBufferOffset = srcOff;
        info.vertexBufferStride = stride;
        info.packedInfo = 3u | (4u << 2u);
        info.vertexCount = vCount;
        info.outVertexOffset = outOff;
        std::memcpy(infoBuf.contents, &info, sizeof(info));
        static_cast<uint32_t*>(idxBuf.contents)[0] = 0;
        UFRCharacterSnowShadow::NoteComputeDispatch(fakeEnc, MTLSizeMake(1, 1, 1), MTLSizeMake(128, 1, 1));
    };

    // 1. Initial mapping at outOff=1024 -> bindA @ 128
    dispatchMapping(bindA, 128, 1024, 16, 32);
    id<MTLBuffer> got = nil; NSUInteger gotOff = 0;
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::Matched && got == bindA && gotOff == 128,
          "initial mapping lookup failed");
    // 2. Sub-offset within interval (+3 vertices = +48 bytes)
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024 + 48, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::Matched && got == bindA && gotOff == 128 + 48,
          "sub-offset mapping lookup failed");
    // 3. Stride mismatch -> SkinnedBufferMissed (fail fast!)
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024, 40, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::SkinnedBufferMissed,
          "stride mismatch did not return SkinnedBufferMissed");
    // 4. Unmapped offset in known compute-skinned buffer -> SkinnedBufferMissed (fail fast!)
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 4096, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::SkinnedBufferMissed,
          "unmapped offset in skinned buffer did not return SkinnedBufferMissed");
    // 5. Ring-buffer overwrite at overlapping offset -> bindB @ 64 replaces bindA
    dispatchMapping(bindB, 64, 1024, 16, 32);
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::Matched && got == bindB && gotOff == 64,
          "ring-buffer overwrite did not replace stale interval");
    // 6. Ring-buffer overwrite by an untracked buffer -> MUST invalidate stale bindB interval (fail fast!)
    id<MTLBuffer> untrackedBind = [device newBufferWithLength:2048 options:MTLResourceStorageModeShared];
    dispatchMapping(untrackedBind, 0, 1024, 16, 32);
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::SkinnedBufferMissed,
          "untracked ring-buffer overwrite left stale Bind-Pose interval alive!");
    // Re-register via NoteComputeUseResource and re-dispatch -> must resolve cleanly!
    UFRCharacterSnowShadow::NoteComputeUseResource(untrackedBind);
    dispatchMapping(untrackedBind, 32, 1024, 16, 32);
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(outBuf, 1024, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::Matched && got == untrackedBind && gotOff == 32,
          "NoteComputeUseResource safety net failed to register buffer");
    // 7. Unrelated static buffer -> NotSkinnedBuffer (RT OFF fast alias!)
    Check(UFRCharacterSnowShadow::LookupComputeSkinnedBindPose(bindA, 0, 16, device, got, gotOff)
          == UFRCharacterSnowShadow::SkinnedLookup::NotSkinnedBuffer,
          "static buffer was falsely flagged as compute-skinned");
    UFRCharacterSnowShadow::ComputeEndEncoder(fakeEnc);
    printf("  tracker edge cases PASS!\n");
}

@interface UFRDualStreamMockEncoder : NSObject
@property (nonatomic, strong) NSMutableArray* pipelineCalls;
@property (nonatomic, strong) NSMutableArray* vbufCalls;
@property (nonatomic, strong) NSMutableArray* texCalls;
@property (nonatomic, strong) NSMutableArray* sampCalls;
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline;
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index;
@end

@implementation UFRDualStreamMockEncoder
- (instancetype)init {
    if ((self = [super init])) {
        _pipelineCalls = [NSMutableArray array];
        _vbufCalls = [NSMutableArray array];
        _texCalls = [NSMutableArray array];
        _sampCalls = [NSMutableArray array];
    }
    return self;
}
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline {
    [_pipelineCalls addObject:pipeline ? (id)pipeline : [NSNull null]];
}
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index {
    [_vbufCalls addObject:@{
        @"buf": buffer ? (id)buffer : [NSNull null],
        @"off": @(offset),
        @"idx": @(index)
    }];
}
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index {
    [_texCalls addObject:@{@"tex": texture ? (id)texture : [NSNull null], @"idx": @(index)}];
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index {
    [_sampCalls addObject:@{@"samp": sampler ? (id)sampler : [NSNull null], @"idx": @(index)}];
}
@end

static void RunDrawScopeEndToEndTests(
    id<MTLDevice> device,
    id<MTLFunction> snowVert,
    id<MTLFunction> snowFrag,
    id<MTLTexture> snowTex)
{
    printf("Testing DrawScope end-to-end (RT OFF alias, RT ON override+restore, fail-fast fallback, toggle)...\n");
    // Build a real native + snow pipeline pair via UFRCharacterSnowShadow::PairRecord
    MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format = MTLVertexFormatFloat3; vd.attributes[0].offset = 0;  vd.attributes[0].bufferIndex = 20;
    vd.attributes[1].format = MTLVertexFormatFloat2; vd.attributes[1].offset = 0;  vd.attributes[1].bufferIndex = 21;
    vd.attributes[2].format = MTLVertexFormatFloat;  vd.attributes[2].offset = 12; vd.attributes[2].bufferIndex = 20;
    vd.attributes[3].format = MTLVertexFormatFloat;  vd.attributes[3].offset = 12; vd.attributes[3].bufferIndex = 20;
    vd.attributes[4].format = MTLVertexFormatFloat4; vd.attributes[4].offset = 0;  vd.attributes[4].bufferIndex = 22;
    vd.attributes[5].format = MTLVertexFormatFloat4; vd.attributes[5].offset = 0;  vd.attributes[5].bufferIndex = 23;
    vd.attributes[6].format = MTLVertexFormatUInt4;  vd.attributes[6].offset = 16; vd.attributes[6].bufferIndex = 23;
    vd.attributes[14].format = MTLVertexFormatFloat3; vd.attributes[14].offset = 0;  vd.attributes[14].bufferIndex = 30;
    vd.attributes[15].format = MTLVertexFormatFloat;  vd.attributes[15].offset = 12; vd.attributes[15].bufferIndex = 30;
    vd.layouts[20].stride = 16; vd.layouts[21].stride = 8; vd.layouts[22].stride = 16;
    vd.layouts[23].stride = 32; vd.layouts[30].stride = 16;

    MTLRenderPipelineDescriptor* psoDesc = [MTLRenderPipelineDescriptor new];
    psoDesc.vertexFunction = snowVert;
    psoDesc.fragmentFunction = snowFrag;
    psoDesc.vertexDescriptor = vd;
    psoDesc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    psoDesc.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA16Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> snowPSO = [device newRenderPipelineStateWithDescriptor:psoDesc error:&err];
    Check(snowPSO != nil, "DrawScope test snowPSO compile failed");
    id<MTLRenderPipelineState> nativePSO = [device newRenderPipelineStateWithDescriptor:psoDesc error:&err];
    Check(nativePSO != nil, "DrawScope test nativePSO compile failed");

    // Wire a PairRecord onto nativePSO directly (same structure as PipelineCreated)
    auto& st = UFRCharacterSnowShadow::Current();
    UFRCharacterSnowShadow::LibraryRecord* fragLibRec = nullptr;
    for (auto& lr : st.libraries) {
        if (lr.entry->role == UFRCharacterSnowShadow::RoleFragment) { fragLibRec = &lr; break; }
    }
    Check(fragLibRec != nullptr, "missing fragment library record");
    auto* fragFnRec = new UFRCharacterSnowShadow::FunctionRecord{fragLibRec, snowFrag};
    UFRCharacterSnowFunctionRecordBox* fragFnBox = [UFRCharacterSnowFunctionRecordBox new];
    fragFnBox->record = fragFnRec;
    auto* pairRec = new UFRCharacterSnowShadow::PairRecord;
    pairRec->fragment = fragFnRec;
    pairRec->fragmentOwner = fragFnBox;
    pairRec->nativePipeline = nativePSO;
    pairRec->snowPipeline = snowPSO;
    pairRec->posBufferIndex = 20;
    pairRec->nrmBufferIndex = 20;
    pairRec->bindPosBufferIndex = 30;
    pairRec->bindNrmBufferIndex = 30;
    pairRec->posStride = 16;
    UFRCharacterSnowPairRecordBox* box = [UFRCharacterSnowPairRecordBox new];
    box->record = pairRec;
    UFRCharacterSnowShadow::SetPairRecordOwner(nativePSO, box);

    Class mockCls = [UFRDualStreamMockEncoder class];
    UFRCharacterSnowShadow::SetEncoderPipelineSetter(
        mockCls, class_getMethodImplementation(mockCls, @selector(setRenderPipelineState:)));
    UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(
        mockCls, class_getMethodImplementation(mockCls, @selector(setVertexBuffer:offset:atIndex:)));
    UFRCharacterSnowShadow::SetEncoderSetter(
        mockCls, false, class_getMethodImplementation(mockCls, @selector(setFragmentTexture:atIndex:)));
    UFRCharacterSnowShadow::SetEncoderSetter(
        mockCls, true, class_getMethodImplementation(mockCls, @selector(setFragmentSamplerState:atIndex:)));
    Check(UFRCharacterSnowShadow::PublishTexture(snowTex), "PublishTexture failed");

    id<MTLBuffer> staticBind = [device newBufferWithLength:2048 options:MTLResourceStorageModeShared];
    id<MTLBuffer> skinnedOut = [device newBufferWithLength:8192 options:MTLResourceStorageModeShared];
    id<MTLBuffer> infoBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    id<MTLBuffer> idxBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    UFRCharacterSnowShadow::NoteBufferCreated(staticBind);
    UFRCharacterSnowShadow::NoteBufferCreated(skinnedOut);

    NSObject* fakeLib = [NSObject new];
    NSObject* fakeFn = [NSObject new];
    NSObject* fakePSO = [NSObject new];
    NSObject* fakeCompEnc = [NSObject new];
    NSString* skinSrc = LoadHGMeshSkinningMSL();
    UFRCharacterSnowShadow::NoteComputeLibraryFromSource(fakeLib, skinSrc);
    UFRCharacterSnowShadow::NoteComputeFunction(fakeFn, fakeLib, @"computeMain");
    UFRCharacterSnowShadow::NoteComputePipeline(fakePSO, fakeFn);
    UFRCharacterSnowShadow::ComputePipelineBound(fakeCompEnc, fakePSO);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeCompEnc, skinnedOut, 0, 1);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeCompEnc, infoBuf, 0, 2);
    UFRCharacterSnowShadow::ComputeBufferBound(fakeCompEnc, idxBuf, 0, 3);
    UFRCharacterSnowShadow::SkinningInfo info{};
    const uint64_t sAddr = staticBind.gpuAddress;
    info.vertexBufferAddress0 = static_cast<uint32_t>(sAddr >> 32);
    info.vertexBufferAddress1 = static_cast<uint32_t>(sAddr & 0xffffffffu);
    info.vertexBufferOffset = 192;
    info.vertexBufferStride = 16;
    info.packedInfo = 3u | (4u << 2u);
    info.vertexCount = 64;
    info.outVertexOffset = 512;
    std::memcpy(infoBuf.contents, &info, sizeof(info));
    static_cast<uint32_t*>(idxBuf.contents)[0] = 0;
    UFRCharacterSnowShadow::NoteComputeDispatch(fakeCompEnc, MTLSizeMake(1, 1, 1), MTLSizeMake(128, 1, 1));
    UFRCharacterSnowShadow::ComputeEndEncoder(fakeCompEnc);

    UFRDualStreamMockEncoder* enc = [UFRDualStreamMockEncoder new];
    UFRCharacterSnowShadow::PipelineBound(enc, nativePSO);

    // Case 1: RT OFF (staticBind bound on slot 20 @ 64) -> aliases staticBind @ 64 on slot 30 & restores nil
    UFRCharacterSnowShadow::SetRTBindPoseEnabled(true);
    const uint64_t aliasesBefore = UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseAliases);
    const uint64_t restoresBefore = UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::VertexBufferRestores);
    UFRCharacterSnowShadow::VertexBufferBound(enc, staticBind, 64, 20);
    {
        UFRCharacterSnowShadow::DrawScope scope(enc);
    }
    Check(enc.vbufCalls.count == 2 &&
          enc.vbufCalls[0][@"buf"] == staticBind && [enc.vbufCalls[0][@"off"] unsignedIntegerValue] == 64 &&
          [enc.vbufCalls[0][@"idx"] unsignedIntegerValue] == 30 &&
          enc.vbufCalls[1][@"buf"] == [NSNull null] && [enc.vbufCalls[1][@"idx"] unsignedIntegerValue] == 30 &&
          enc.pipelineCalls.count == 2 && enc.pipelineCalls[0] == snowPSO && enc.pipelineCalls[1] == nativePSO &&
          UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseAliases) == aliasesBefore + 1 &&
          UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::VertexBufferRestores) == restoresBefore + 1,
          "DrawScope Case 1 (RT OFF alias) failed");

    // Case 2: RT ON (skinnedOut bound on slot 20 @ 512+32) -> overrides slot 30 with staticBind @ 192+32 & restores!
    [enc.pipelineCalls removeAllObjects];
    [enc.vbufCalls removeAllObjects];
    const uint64_t overridesBefore = UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseOverrides);
    UFRCharacterSnowShadow::VertexBufferBound(enc, skinnedOut, 544, 20);
    {
        UFRCharacterSnowShadow::DrawScope scope(enc);
    }
    Check(enc.vbufCalls.count == 2 &&
          enc.vbufCalls[0][@"buf"] == staticBind && [enc.vbufCalls[0][@"off"] unsignedIntegerValue] == 224 &&
          [enc.vbufCalls[0][@"idx"] unsignedIntegerValue] == 30 &&
          enc.vbufCalls[1][@"buf"] == [NSNull null] &&
          enc.pipelineCalls.count == 2 && enc.pipelineCalls[0] == snowPSO && enc.pipelineCalls[1] == nativePSO &&
          UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseOverrides) == overridesBefore + 1,
          "DrawScope Case 2 (RT ON compute-skinned Bind-Pose override) failed");

    // Case 3: RT ON unmapped offset in skinnedOut (offset 4096) -> FAIL FAST! Keep nativePSO, ZERO vbuf/pipeline calls!
    [enc.pipelineCalls removeAllObjects];
    [enc.vbufCalls removeAllObjects];
    const uint64_t missesBefore = UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseMisses);
    UFRCharacterSnowShadow::VertexBufferBound(enc, skinnedOut, 4096, 20);
    {
        UFRCharacterSnowShadow::DrawScope scope(enc);
    }
    Check(enc.vbufCalls.count == 0 && enc.pipelineCalls.count == 0 &&
          UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::RTBindPoseMisses) == missesBefore + 1,
          "DrawScope Case 3 (RT ON unmatched fail-fast fallback) did not keep nativePSO!");

    // Case 4: Toggle UFR_CHAR_SNOW_RT_BINDPOSE=0 -> bypasses override, aliases skinnedOut instead
    UFRCharacterSnowShadow::SetRTBindPoseEnabled(false);
    [enc.pipelineCalls removeAllObjects];
    [enc.vbufCalls removeAllObjects];
    UFRCharacterSnowShadow::VertexBufferBound(enc, skinnedOut, 544, 20);
    {
        UFRCharacterSnowShadow::DrawScope scope(enc);
    }
    Check(enc.vbufCalls.count == 2 &&
          enc.vbufCalls[0][@"buf"] == skinnedOut && [enc.vbufCalls[0][@"off"] unsignedIntegerValue] == 544 &&
          enc.pipelineCalls.count == 2 && enc.pipelineCalls[0] == snowPSO,
          "DrawScope Case 4 (toggle disabled) did not alias posBuf");
    UFRCharacterSnowShadow::SetRTBindPoseEnabled(true);

    UFRCharacterSnowShadow::EndEncoder(enc);
    UFRCharacterSnowShadow::SetPairRecordOwner(nativePSO, nil);
    printf("  DrawScope end-to-end tests PASS!\n");
}

int main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Check(device != nil, "Metal device unavailable");
        id<MTLCommandQueue> queue = [device newCommandQueue];
        Check(queue != nil, "command queue unavailable");
        Check(UFRCharacterSnowShadow::Initialize(true), "UFRCharacterSnowShadow::Initialize failed");
        UFRCharacterSnowShadow::SetRTBindPoseEnabled(true);

        NSString* msl = LoadHGMeshSkinningMSL();
        Check(msl != nil, "cannot extract HGMeshSkinning.compute from unity default resources");
        NSError* err = nil;
        id<MTLLibrary> skinLib = [device newLibraryWithSource:msl options:nil error:&err];
        Check(skinLib != nil, err ? err.description.UTF8String : "HGMeshSkinning MSL compile failed");
        UFRCharacterSnowShadow::NoteComputeLibraryFromSource(skinLib, msl);
        id<MTLFunction> skinFn = [skinLib newFunctionWithName:@"computeMain"];
        Check(skinFn != nil, "HGMeshSkinning computeMain missing");
        UFRCharacterSnowShadow::NoteComputeFunction(skinFn, skinLib, @"computeMain");
        id<MTLComputePipelineState> skinPSO = [device newComputePipelineStateWithFunction:skinFn error:&err];
        Check(skinPSO != nil, err ? err.description.UTF8String : "HGMeshSkinning PSO failed");
        UFRCharacterSnowShadow::NoteComputePipeline(skinPSO, skinFn);
        Check(UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::SkinningLibraries) >= 1 &&
              UFRCharacterSnowShadow::Count(UFRCharacterSnowShadow::SkinningPipelines) >= 1,
              "HGMeshSkinning library/pipeline not tracked");

        // Load real upgraded vertex #0 (5a692a5b) and matching fragment from UFRCharacterSnowShaders.bin!
        auto& st = UFRCharacterSnowShadow::Current();
        id<MTLFunction> snowVert = nil;
        id<MTLFunction> snowFrag = nil;
        for (size_t i = 0; i < st.libraries.size(); ++i) {
            const auto& e = *st.libraries[i].entry;
            if (e.role == UFRCharacterSnowShadow::RoleVertex && !snowVert) {
                st.libraries[i].device = device;
                id<MTLLibrary> lib = UFRCharacterSnowShadow::ShadowLibrary(st.libraries[i]);
                Check(lib != nil, "failed to load shadow vertex library");
                id<MTLFunction> fn = [lib newFunctionWithName:@"ufr_snow_vertex"];
                // Pick the 7-input vertex layout (0,1,2,3,4=TEXCOORD4,5=BLENDWEIGHTS,6=BLENDINDICES + 14,15)
                bool has6 = false, has9 = false;
                for (MTLVertexAttribute* a in fn.vertexAttributes) {
                    if (a.attributeIndex == 6) has6 = true;
                    if (a.attributeIndex == 9) has9 = true;
                }
                if (has6 && !has9) snowVert = fn;
            } else if (e.role == UFRCharacterSnowShadow::RoleFragment && !snowFrag) {
                st.libraries[i].device = device;
                id<MTLLibrary> lib = UFRCharacterSnowShadow::ShadowLibrary(st.libraries[i]);
                Check(lib != nil, "failed to load shadow fragment library");
                snowFrag = [lib newFunctionWithName:@"ufr_snow_fragment"];
            }
            if (snowVert && snowFrag) break;
        }
        Check(snowVert != nil && snowFrag != nil, "could not find matching real snow vertex/fragment pair");

        id<MTLTexture> snowTex = UploadRealSnowTexture(device);
        Check(UFRCharacterSnowShadow::PublishTexture(snowTex), "PublishTexture failed");

        RunDualStreamPixelEquivalenceTest(device, queue, skinPSO, snowVert, snowFrag, snowTex, true);
        RunDualStreamPixelEquivalenceTest(device, queue, skinPSO, snowVert, snowFrag, snowTex, false);
        RunTrackerEdgeCaseTests(device);
        RunDrawScopeEndToEndTests(device, snowVert, snowFrag, snowTex);

        printf("PASS: character snow RT dual-stream GPU equivalence & tracker tests!\n");
        return 0;
    }
}
