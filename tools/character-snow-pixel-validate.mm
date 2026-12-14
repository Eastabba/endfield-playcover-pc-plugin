// Pixel-level validation for the packaged CharacterNPR snow pair.
// Reuses the offline Metal validator's reflection and pipeline helpers.

#define UFR_METAL_VALIDATE_NO_MAIN
#include "character-snow-metal-validate.mm"

#import <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <cmath>
#include <vector>

static constexpr NSUInteger PixelWidth = 64;
static constexpr NSUInteger PixelHeight = 64;
static constexpr float BaselineLighting = 0.35f;
static constexpr NSUInteger GlobalMipBiasOffset = 416;
static constexpr NSUInteger GlobalOutputScaleOffset = 432;
static constexpr NSUInteger GlobalLightProfileOffset = 1760;
static constexpr NSUInteger CharacterParamsOffset = 1920;
static constexpr NSUInteger CharacterTilingOffset = 1928;
static constexpr NSUInteger LegacyTilingOffset = 2024;
static constexpr NSUInteger InstanceSnowStrengthOffset = 224;
static constexpr NSUInteger InstanceStride = 256;
static constexpr NSUInteger CharacterLightColorOffset = 48;
static constexpr NSUInteger MaterialTintOffset = 96;
static constexpr NSUInteger MaterialShadowColorOffset = 112;

typedef struct {
    _Float16 r;
    _Float16 g;
    _Float16 b;
    _Float16 a;
} UFRPixel;

typedef struct {
    const char *name;
    float snow;
    float lowY;
    float highY;
    float z;
    float normalX;
    float normalY;
    float normalZ;
    float tiling;
    float mipBias;
    float lighting;
    float snowThreshold;
    uint32_t instanceFlags;
} UFRPixelCase;

static UFRPixelCase MakePixelCase(const char *name,
                                  float snow,
                                  float lowY,
                                  float z)
{
    return {
        name, snow, lowY, lowY, z,
        0.0f, 1.0f, 0.0f,
        1.0f, 0.0f, 0.35f,
        0.0f, 0,
    };
}

static uint16_t HalfBrightnessBits(float lighting)
{
    if (lighting >= 0.75f) return 0x3800;
    if (lighting >= 0.45f) return 0x3400;
    return 0x3000;
}

static NSString *SHA256File(NSString *path)
{
    NSData *data = [NSData dataWithContentsOfFile:path];
    if (!data) return nil;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, digest);
    NSMutableString *text = [NSMutableString stringWithCapacity:CC_SHA256_DIGEST_LENGTH * 2];
    for (NSUInteger index = 0; index < CC_SHA256_DIGEST_LENGTH; ++index)
        [text appendFormat:@"%02x", digest[index]];
    return text;
}

static BOOL FillTexture(id<MTLTexture> texture,
                        NSUInteger index,
                        const UFRPixelCase& testCase)
{
    MTLPixelFormat format = texture.pixelFormat;
    if (format == MTLPixelFormatDepth32Float ||
        format == MTLPixelFormatDepth16Unorm ||
        format == MTLPixelFormatStencil8) {
        return YES;
    }

    std::vector<uint8_t> bytes(16, 0);
    const float channelBias = 0.10f * (float)(index % 4);
    const float shade = 0.05f + 0.90f * BaselineLighting;
    switch (format) {
        case MTLPixelFormatRGBA32Float: {
            float *value = reinterpret_cast<float *>(bytes.data());
            value[0] = shade;
            value[1] = std::min(1.0f, shade + channelBias);
            value[2] = std::max(0.0f, shade - 0.5f * channelBias);
            value[3] = 0.35f + 0.60f * BaselineLighting;
            break;
        }
        case MTLPixelFormatRGBA16Float: {
            uint16_t *value = reinterpret_cast<uint16_t *>(bytes.data());
            const uint16_t brightness = HalfBrightnessBits(BaselineLighting);
            value[0] = brightness;
            value[1] = brightness;
            value[2] = brightness;
            value[3] = 0x3800;
            break;
        }
        case MTLPixelFormatRGBA32Sint:
        case MTLPixelFormatRGBA32Uint: {
            uint32_t *value = reinterpret_cast<uint32_t *>(bytes.data());
            const uint32_t packed = BaselineLighting >= 0.5f ? 3 : 1;
            value[0] = value[1] = value[2] = value[3] = packed;
            break;
        }
        default:
            break;
    }
    NSUInteger slices = 1;
    if (texture.textureType == MTLTextureType2DArray ||
        texture.textureType == MTLTextureType1DArray ||
        texture.textureType == MTLTextureTypeCube ||
        texture.textureType == MTLTextureTypeCubeArray) {
        slices = texture.arrayLength;
    }
    for (NSUInteger slice = 0; slice < slices; ++slice) {
        [texture replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                   mipmapLevel:0
                         slice:slice
                     withBytes:bytes.data()
                   bytesPerRow:16
                  bytesPerImage:16];
    }
    return YES;
}

static id<MTLTexture> LoadSnowTexture(id<MTLDevice> device, NSString *path, NSString **error)
{
    NSData *data = [NSData dataWithContentsOfFile:path];
    if (!data) {
        if (error) *error = [NSString stringWithFormat:@"cannot read snow texture %@", path];
        return nil;
    }
    if (data.length == 0) {
        if (error) *error = @"snow texture payload is truncated";
        return nil;
    }

    MTLTextureDescriptor *descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBC7_RGBAUnorm
                                                           width:2048
                                                          height:2048
                                                       mipmapped:YES];
    descriptor.mipmapLevelCount = 12;
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) {
        if (error) *error = @"cannot allocate BC7 snow texture";
        return nil;
    }

    const uint8_t *source = (const uint8_t *)data.bytes;
    const size_t payload = data.length;
    size_t copied = 0;
    NSUInteger width = 2048;
    NSUInteger height = 2048;
    for (NSUInteger level = 0; level < 12; ++level) {
        NSUInteger blocksWide = (width + 3) / 4;
        NSUInteger blocksHigh = (height + 3) / 4;
        size_t size = blocksWide * blocksHigh * 16;
        if (copied > payload || size > payload - copied) {
            if (error) *error = @"snow texture mip payload overrun";
            return nil;
        }
        [texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
                   mipmapLevel:level
                     withBytes:source + copied
                   bytesPerRow:blocksWide * 16];
        copied += size;
        width = MAX((NSUInteger)1, width / 2);
        height = MAX((NSUInteger)1, height / 2);
    }
    if (copied != payload) {
        if (error) *error = [NSString stringWithFormat:
            @"snow texture payload mismatch copied=%zu payload=%zu", copied, payload];
        return nil;
    }
    return texture;
}

static BOOL WriteBuffer(id<MTLBuffer> buffer, NSString *name, size_t size,
                        const UFRPixelCase& testCase,
                        NSString **error)
{
    if (!buffer || buffer.length < size) return NO;
    memset(buffer.contents, 0, buffer.length);

    if ([name containsString:@"cbuffer_0"]) {
        uint8_t *bytes = (uint8_t *)buffer.contents;
        const NSUInteger stride = 64;
        const NSUInteger matrixOffsets[] = {
            0, 64, 128, 192, 256, 320, 384, 448, 512, 576, 640,
            720, 784, 848, 912, 976, 1040, 1104, 1168, 1232, 1296
        };
        for (NSUInteger offset : matrixOffsets) {
            if (offset + stride > buffer.length) break;
            float *matrix = (float *)(bytes + offset);
            matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
        }
        // Keep snow P.y independent from clip-space coverage. All cases use
        // the same local y offsets, then translate clip space by targetY so
        // rasterization is identical while UFR_SNOW_POSITION.y changes.
        if (512 + stride <= buffer.length) {
            float *projection = (float *)(bytes + 512);
            memset(projection, 0, stride);
            projection[0] = projection[5] = projection[10] = 1.0f;
            projection[13] = 0.40f - testCase.lowY;
            projection[15] = 1.0f;
        }
        return YES;
    }
    if ([name containsString:@"cbuffer_2"]) {
        if (buffer.length < InstanceSnowStrengthOffset + 8 ||
            buffer.length < 80) {
            if (error) *error = [NSString stringWithFormat:
                @"cbuffer_2 is too short for snow material data: bytes=%lu",
                (unsigned long)buffer.length];
            return NO;
        }
        uint8_t *bytes = (uint8_t *)buffer.contents;
        float *matrix = (float *)bytes;
        matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
        uint32_t *flags = (uint32_t *)(bytes + 76);
        *flags = testCase.instanceFlags;
        const uint32_t snowBits =
            (uint32_t)llroundf(testCase.snow * 255.0f);
        for (NSUInteger offset = 0;
             offset + InstanceSnowStrengthOffset + sizeof(uint32_t) <=
                 buffer.length;
             offset += InstanceStride) {
            memcpy(bytes + offset + InstanceSnowStrengthOffset,
                   &snowBits, sizeof(snowBits));
            memcpy(bytes + offset + InstanceSnowStrengthOffset +
                       sizeof(uint32_t),
                   &snowBits, sizeof(snowBits));
        }
        return YES;
    }
    if ([name containsString:@"cbuffer_1"]) {
        if (buffer.length < LegacyTilingOffset + sizeof(float)) {
            if (error) *error = [NSString stringWithFormat:
                @"cbuffer_1 is too short for snow globals: bytes=%lu required=%lu",
                (unsigned long)buffer.length,
                (unsigned long)(LegacyTilingOffset + sizeof(float))];
            return NO;
        }
        uint8_t *bytes = (uint8_t *)buffer.contents;
        float *packed = (float *)(bytes + CharacterParamsOffset);
        packed[0] = 1.0f;
        uint32_t bits = ((uint32_t)llroundf(testCase.snow * 255.0f)) << 24;
        memcpy(bytes + CharacterParamsOffset + sizeof(float), &bits, sizeof(bits));
        float *outputScale = (float *)(bytes + GlobalOutputScaleOffset);
        outputScale[1] = 1.0f;
        float *lightProfile = (float *)(bytes + GlobalLightProfileOffset);
        lightProfile[1] = testCase.lighting;
        lightProfile[2] = 0.7f;
        lightProfile[3] = testCase.lighting;
        float *tiling = (float *)(bytes + CharacterTilingOffset);
        *tiling = testCase.tiling;
        float *mipBias = (float *)(bytes + GlobalMipBiasOffset);
        *mipBias = testCase.mipBias;
        // The current package's superseded projection lane remains neutral.
        // New packages must consume CharacterParams10.z at offset 1928.
        float *legacyScale = (float *)(bytes + LegacyTilingOffset);
        *legacyScale = 1.0f;
        return YES;
    }
    if ([name containsString:@"cbuffer_3"] &&
        buffer.length >= CharacterLightColorOffset + 16) {
        float *values = (float *)buffer.contents;
        // The shader negates member 0, so store the reverse light vector.
        values[0] = -0.36f;
        values[1] = -0.875f;
        values[2] = -0.32f;
        values[12] = values[13] = values[14] = 1.0f;
        values[15] = testCase.lighting;
        return YES;
    }
    if ([name containsString:@"cbuffer_6"] &&
        buffer.length >= MaterialShadowColorOffset + 16) {
        uint8_t *bytes = (uint8_t *)buffer.contents;
        float *values = (float *)buffer.contents;
        values[0] = 0.4f;
        values[1] = 0.5f;
        values[2] = 0.1f;
        values[24] = values[25] = values[26] = values[27] = 1.0f;
        values[28] = values[29] = values[30] = 0.45f;
        values[13] = 0.25f + 0.50f * BaselineLighting;
        values[14] = BaselineLighting;
        values[15] = 0.20f + 0.60f * BaselineLighting;
        values[16] = 0.40f + 0.40f * BaselineLighting;
        values[17] = BaselineLighting;
        values[20] = testCase.snowThreshold;
        float *materialTint = (float *)(bytes + MaterialTintOffset);
        materialTint[0] = materialTint[1] = 1.0f;
        materialTint[2] = materialTint[3] = 1.0f;
        float *shadowColor =
            (float *)(bytes + MaterialShadowColorOffset);
        shadowColor[0] = shadowColor[1] = shadowColor[2] = 0.45f;
        return YES;
    }
    return YES;
}

static id<MTLBuffer> BindBuffers(id<MTLRenderCommandEncoder> encoder,
                                 id<MTLDevice> device,
                                 NSArray<id<MTLBinding>> *bindings,
                                 BOOL vertexStage,
                                 const UFRPixelCase& testCase,
                                 NSMutableArray *resources,
                                 NSString **error)
{
    for (id<MTLBinding> binding in bindings) {
        if (!binding.used || binding.type != MTLBindingTypeBuffer) continue;
        id<MTLBufferBinding> bufferBinding = (id<MTLBufferBinding>)binding;
        NSUInteger length = MAX((NSUInteger)4, bufferBinding.bufferDataSize);
        length = RoundUp(length, 16);
        id<MTLBuffer> buffer = [device newBufferWithLength:length
                                                   options:MTLResourceStorageModeShared];
        if (!buffer) return nil;
        if (!WriteBuffer(buffer, binding.name ?: @"", bufferBinding.bufferDataSize,
                         testCase, error)) {
            return nil;
        }
        [resources addObject:buffer];
        if (vertexStage) {
            [encoder setVertexBuffer:buffer offset:0 atIndex:binding.index];
        } else {
            [encoder setFragmentBuffer:buffer offset:0 atIndex:binding.index];
        }
    }
    return resources.lastObject;
}

static id<MTLSamplerState> SnowSampler(id<MTLDevice> device)
{
    MTLSamplerDescriptor *descriptor = [MTLSamplerDescriptor new];
    descriptor.minFilter = MTLSamplerMinMagFilterLinear;
    descriptor.magFilter = MTLSamplerMinMagFilterLinear;
    descriptor.mipFilter = MTLSamplerMipFilterLinear;
    descriptor.sAddressMode = MTLSamplerAddressModeRepeat;
    descriptor.tAddressMode = MTLSamplerAddressModeRepeat;
    descriptor.rAddressMode = MTLSamplerAddressModeRepeat;
    return [device newSamplerStateWithDescriptor:descriptor];
}

static BOOL BindTexturesAndSamplers(id<MTLRenderCommandEncoder> encoder,
                                    id<MTLDevice> device,
                                    NSArray<id<MTLBinding>> *bindings,
                                    BOOL vertexStage,
                                    id<MTLTexture> snowTexture,
                                    id<MTLSamplerState> snowSampler,
                                    const UFRPixelCase& testCase,
                                    NSMutableArray *resources,
                                    NSString **error)
{
    for (id<MTLBinding> binding in bindings) {
        if (!binding.used) continue;
        if (binding.type == MTLBindingTypeTexture) {
            id<MTLTexture> texture = nil;
            if (!vertexStage && binding.index == 16) {
                texture = snowTexture;
            } else {
                texture = CreateReflectionTexture(
                    device, (id<MTLTextureBinding>)binding, error);
                if (!texture) return NO;
                FillTexture(texture, binding.index, testCase);
            }
            [resources addObject:texture];
            if (vertexStage) {
                [encoder setVertexTexture:texture atIndex:binding.index];
            } else {
                [encoder setFragmentTexture:texture atIndex:binding.index];
            }
        } else if (binding.type == MTLBindingTypeSampler) {
            id<MTLSamplerState> sampler =
                (!vertexStage && binding.index == 2)
                    ? snowSampler
                    : CreateReflectionSampler(device, binding, error);
            if (!sampler) return NO;
            [resources addObject:sampler];
            if (vertexStage) {
                [encoder setVertexSamplerState:sampler atIndex:binding.index];
            } else {
                [encoder setFragmentSamplerState:sampler atIndex:binding.index];
            }
        }
    }
    return YES;
}

static BOOL FillVertexBuffer(id<MTLBuffer> buffer,
                             MTLVertexDescriptor *descriptor,
                             const UFRPixelCase& testCase)
{
    if (!buffer || !descriptor) return NO;
    memset(buffer.contents, 0, buffer.length);
    const float localY[3] = {0.0f, 0.20f, 0.10f};
    const float positions[3][3] = {
        {-0.8f, testCase.lowY + localY[0], testCase.z},
        { 0.8f, testCase.lowY + localY[1], testCase.z},
        {-0.8f, testCase.lowY + localY[2], testCase.z},
    };
    const MTLVertexFormat formats[7] = {
        MTLVertexFormatFloat3, MTLVertexFormatFloat2, MTLVertexFormatFloat3,
        MTLVertexFormatFloat4, MTLVertexFormatFloat4, MTLVertexFormatFloat4,
        MTLVertexFormatUInt4,
    };
    for (NSUInteger vertex = 0; vertex < 3; ++vertex) {
        uint8_t *row = (uint8_t *)buffer.contents + descriptor.layouts[UFRVertexBufferIndex].stride * vertex;
        for (NSUInteger attributeIndex = 0; attributeIndex < 7; ++attributeIndex) {
            MTLVertexAttributeDescriptor *attribute = descriptor.attributes[attributeIndex];
            if (attribute.format == MTLVertexFormatInvalid) continue;
            uint8_t *destination = row + attribute.offset;
            if (attribute.format != formats[attributeIndex]) return NO;
            switch (attributeIndex) {
                case 0:
                    memcpy(destination, positions[vertex], sizeof(positions[vertex]));
                    break;
                case 1: {
                    const float value[2] = {0.5f, 0.5f};
                    memcpy(destination, value, sizeof(value));
                    break;
                }
                case 2: {
                    const float value[3] = {
                        testCase.normalX, testCase.normalY, testCase.normalZ
                    };
                    memcpy(destination, value, sizeof(value));
                    break;
                }
                case 3: {
                    const float value[4] = {1.0f, 0.0f, 0.0f, 1.0f};
                    memcpy(destination, value, sizeof(value));
                    break;
                }
                case 4: {
                    const float value[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                    memcpy(destination, value, sizeof(value));
                    break;
                }
                case 5: {
                    const float value[4] = {1.0f, 0.0f, 0.0f, 0.0f};
                    memcpy(destination, value, sizeof(value));
                    break;
                }
                case 6:
                    break;
                default:
                    return NO;
            }
        }
    }
    return YES;
}

static BOOL RenderCase(id<MTLDevice> device,
                       id<MTLCommandQueue> queue,
                       id<MTLRenderPipelineState> pipeline,
                       MTLRenderPipelineReflection *reflection,
                       MTLVertexDescriptor *vertexDescriptor,
                       NSUInteger vertexStride,
                       id<MTLTexture> snowTexture,
                       id<MTLSamplerState> snowSampler,
                       const UFRPixelCase& testCase,
                       std::vector<UFRPixel>& pixels,
                       NSString **error)
{
    NSMutableArray *renderTargets = [NSMutableArray array];
    for (NSUInteger index = 0; index < 2; ++index) {
        MTLTextureDescriptor *descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                               width:PixelWidth
                                                              height:PixelHeight
                                                            mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModeShared;
        id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
        if (!texture) {
            if (error) *error = @"cannot allocate pixel render target";
            return NO;
        }
        [renderTargets addObject:texture];
    }

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    for (NSUInteger index = 0; index < 2; ++index) {
        pass.colorAttachments[index].texture = renderTargets[index];
        pass.colorAttachments[index].loadAction = MTLLoadActionClear;
        pass.colorAttachments[index].storeAction = MTLStoreActionStore;
        pass.colorAttachments[index].clearColor = MTLClearColorMake(0.125, 0.25, 0.375, 1.0);
    }

    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder =
        [commandBuffer renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:pipeline];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setFrontFacingWinding:MTLWindingCounterClockwise];
    [encoder setViewport:(MTLViewport){0, 0, PixelWidth, PixelHeight, 0, 1}];

    NSMutableArray *resources = [NSMutableArray array];
    if (!BindBuffers(encoder, device, reflection.vertexBindings, YES, testCase,
                     resources, error) ||
        !BindBuffers(encoder, device, reflection.fragmentBindings, NO, testCase,
                     resources, error)) {
        [encoder endEncoding];
        return NO;
    }
    if (!BindTexturesAndSamplers(encoder, device, reflection.vertexBindings, YES,
                                 snowTexture, snowSampler, testCase, resources, error) ||
        !BindTexturesAndSamplers(encoder, device, reflection.fragmentBindings, NO,
                                 snowTexture, snowSampler, testCase, resources, error)) {
        [encoder endEncoding];
        return NO;
    }

    NSUInteger length = RoundUp(vertexStride * 3, 16);
    id<MTLBuffer> vertices = [device newBufferWithLength:length
                                                  options:MTLResourceStorageModeShared];
    if (!vertices) {
        [encoder endEncoding];
        if (error) *error = @"cannot allocate synthetic vertex buffer";
        return NO;
    }
    if (!FillVertexBuffer(vertices, vertexDescriptor, testCase)) {
        [encoder endEncoding];
        if (error) *error = @"synthetic vertex attributes do not match the AIR descriptor";
        return NO;
    }
    [resources addObject:vertices];
    [encoder setVertexBuffer:vertices offset:0 atIndex:UFRVertexBufferIndex];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    if (commandBuffer.status != MTLCommandBufferStatusCompleted || commandBuffer.error) {
        if (error) *error = [NSString stringWithFormat:
            @"GPU command failed status=%lu error=%@",
            (unsigned long)commandBuffer.status, ErrorText(commandBuffer.error)];
        return NO;
    }

    pixels.resize(PixelWidth * PixelHeight * 2);
    for (NSUInteger index = 0; index < 2; ++index) {
        [renderTargets[index]
            getBytes:pixels.data() + index * PixelWidth * PixelHeight
          bytesPerRow:PixelWidth * sizeof(UFRPixel)
           fromRegion:MTLRegionMake2D(0, 0, PixelWidth, PixelHeight)
          mipmapLevel:0];
    }
    return YES;
}

static double Distance(const UFRPixel& a, const UFRPixel& b)
{
    double dr = (double)(float)a.r - (double)(float)b.r;
    double dg = (double)(float)a.g - (double)(float)b.g;
    double db = (double)(float)a.b - (double)(float)b.b;
    double da = (double)(float)a.a - (double)(float)b.a;
    return std::sqrt(dr * dr + dg * dg + db * db + da * da);
}

static double RGBDistance(const UFRPixel& a, const UFRPixel& b)
{
    double dr = (double)(float)a.r - (double)(float)b.r;
    double dg = (double)(float)a.g - (double)(float)b.g;
    double db = (double)(float)a.b - (double)(float)b.b;
    return std::sqrt(dr * dr + dg * dg + db * db);
}

static BOOL CompareImageRange(const std::vector<UFRPixel>& reference,
                              const std::vector<UFRPixel>& candidate,
                              size_t begin,
                              size_t end,
                              double threshold,
                              NSUInteger *changed,
                              double *maximum)
{
    if (reference.size() != candidate.size() ||
        begin > end || end > reference.size()) {
        return NO;
    }
    NSUInteger count = 0;
    double maximumDistance = 0;
    for (size_t index = begin; index < end; ++index) {
        const UFRPixel& referencePixel = reference[index];
        const UFRPixel& candidatePixel = candidate[index];
        if (!std::isfinite((float)referencePixel.r) ||
            !std::isfinite((float)referencePixel.g) ||
            !std::isfinite((float)referencePixel.b) ||
            !std::isfinite((float)referencePixel.a) ||
            !std::isfinite((float)candidatePixel.r) ||
            !std::isfinite((float)candidatePixel.g) ||
            !std::isfinite((float)candidatePixel.b) ||
            !std::isfinite((float)candidatePixel.a)) {
            ++count;
            maximumDistance = INFINITY;
            continue;
        }
        double distance = Distance(referencePixel, candidatePixel);
        if (distance > threshold) ++count;
        maximumDistance = std::max(maximumDistance, distance);
    }
    if (changed) *changed = count;
    if (maximum) *maximum = maximumDistance;
    return YES;
}

static BOOL CompareImages(const std::vector<UFRPixel>& reference,
                          const std::vector<UFRPixel>& candidate,
                          double threshold,
                          NSUInteger *changed,
                          double *maximum)
{
    return CompareImageRange(reference, candidate, 0, reference.size(),
                             threshold, changed, maximum);
}

typedef struct {
    std::vector<UFRPixel> original;
    std::vector<UFRPixel> patched;
} UFRRenderedPair;

static BOOL CompareMRTImages(const std::vector<UFRPixel>& reference,
                             const std::vector<UFRPixel>& candidate,
                             NSUInteger mrt,
                             double threshold,
                             NSUInteger *changed,
                             double *maximum)
{
    const size_t pixelsPerMRT = PixelWidth * PixelHeight;
    if (mrt >= 2 ||
        reference.size() < pixelsPerMRT * 2 ||
        candidate.size() < pixelsPerMRT * 2) {
        return NO;
    }
    const size_t begin = mrt * pixelsPerMRT;
    return CompareImageRange(reference, candidate, begin,
                             begin + pixelsPerMRT, threshold,
                             changed, maximum);
}

static BOOL CompareSnowResponse(const UFRRenderedPair& maskPair,
                                const UFRRenderedPair& referencePair,
                                const UFRRenderedPair& candidatePair,
                                double threshold,
                                NSUInteger *changed,
                                NSUInteger *snowPixels,
                                double *maximum)
{
    if (maskPair.original.size() != maskPair.patched.size() ||
        referencePair.original.size() != referencePair.patched.size() ||
        candidatePair.original.size() != candidatePair.patched.size() ||
        maskPair.original.empty() ||
        maskPair.original.size() != referencePair.original.size() ||
        maskPair.original.size() != candidatePair.original.size()) {
        return NO;
    }

    NSUInteger count = 0;
    NSUInteger masked = 0;
    double maximumDistance = 0;
    for (size_t index = 0; index < maskPair.original.size(); ++index) {
        const UFRPixel& maskOriginal = maskPair.original[index];
        const UFRPixel& maskPatched = maskPair.patched[index];
        const UFRPixel& referenceOriginal = referencePair.original[index];
        const UFRPixel& referencePatched = referencePair.patched[index];
        const UFRPixel& candidateOriginal = candidatePair.original[index];
        const UFRPixel& candidatePatched = candidatePair.patched[index];
        const UFRPixel* pixels[] = {
            &maskOriginal, &maskPatched, &referenceOriginal,
            &referencePatched, &candidateOriginal, &candidatePatched
        };
        bool finite = true;
        for (const UFRPixel *pixel : pixels) {
            finite = finite &&
                std::isfinite((float)pixel->r) &&
                std::isfinite((float)pixel->g) &&
                std::isfinite((float)pixel->b);
        }
        if (!finite) {
            ++count;
            maximumDistance = INFINITY;
            continue;
        }
        if (RGBDistance(maskOriginal, maskPatched) <= threshold) continue;
        ++masked;

        const double referenceRed =
            (double)(float)referencePatched.r - (float)referenceOriginal.r;
        const double referenceGreen =
            (double)(float)referencePatched.g - (float)referenceOriginal.g;
        const double referenceBlue =
            (double)(float)referencePatched.b - (float)referenceOriginal.b;
        const double candidateRed =
            (double)(float)candidatePatched.r - (float)candidateOriginal.r;
        const double candidateGreen =
            (double)(float)candidatePatched.g - (float)candidateOriginal.g;
        const double candidateBlue =
            (double)(float)candidatePatched.b - (float)candidateOriginal.b;
        const double dr = referenceRed - candidateRed;
        const double dg = referenceGreen - candidateGreen;
        const double db = referenceBlue - candidateBlue;
        const double responseDistance =
            std::sqrt(dr * dr + dg * dg + db * db);
        if (responseDistance > threshold) ++count;
        maximumDistance = std::max(maximumDistance, responseDistance);
    }
    if (changed) *changed = count;
    if (snowPixels) *snowPixels = masked;
    if (maximum) *maximum = maximumDistance;
    return YES;
}

static BOOL RenderPair(id<MTLDevice> device,
                       id<MTLCommandQueue> queue,
                       id<MTLRenderPipelineState> originalPipeline,
                       MTLRenderPipelineReflection *originalReflection,
                       id<MTLRenderPipelineState> patchedPipeline,
                       MTLRenderPipelineReflection *patchedReflection,
                       MTLVertexDescriptor *vertexDescriptor,
                       NSUInteger vertexStride,
                       id<MTLTexture> snowTexture,
                       id<MTLSamplerState> snowSampler,
                       const UFRPixelCase& testCase,
                       UFRRenderedPair& rendered,
                       NSString **error)
{
    return RenderCase(device, queue, originalPipeline, originalReflection,
                      vertexDescriptor, vertexStride, snowTexture, snowSampler,
                      testCase, rendered.original, error) &&
           RenderCase(device, queue, patchedPipeline, patchedReflection,
                      vertexDescriptor, vertexStride, snowTexture, snowSampler,
                      testCase, rendered.patched, error);
}

static NSString *CaseText(const UFRPixelCase& testCase)
{
    return [NSString stringWithFormat:
        @"%s(snow=%.6f,y=%.3f..%.3f,z=%.3f,n=(%.2f,%.2f,%.2f),"
         "tiling=%.2f,mip_bias=%.2f,lighting=%.2f,threshold=%.2f,"
         "flags=0x%x)",
        testCase.name, testCase.snow, testCase.lowY, testCase.highY,
        testCase.z, testCase.normalX, testCase.normalY, testCase.normalZ,
        testCase.tiling, testCase.mipBias, testCase.lighting,
        testCase.snowThreshold,
        testCase.instanceFlags];
}

static int RunPixelValidation(NSString *originalVertexPath,
                              NSString *originalFragmentPath,
                              NSString *patchedVertexPath,
                              NSString *patchedFragmentPath,
                              NSString *snowTexturePath)
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device || ![device.name isEqualToString:@"Apple M4 Pro"]) {
        PrintError(1, @"(device)", @"environment",
                   [NSString stringWithFormat:@"requires Apple M4 Pro, got %@", device.name ?: @"none"]);
        return 69;
    }
    id<MTLCommandQueue> queue = [device newCommandQueue];
    UFRFunctionResolver *resolver = [[UFRFunctionResolver alloc] initWithDevice:device];
    NSString *error = nil;
    id<MTLFunction> originalVertex =
        [resolver functionAtPath:originalVertexPath stage:MTLFunctionTypeVertex error:&error];
    id<MTLFunction> originalFragment =
        [resolver functionAtPath:originalFragmentPath stage:MTLFunctionTypeFragment error:&error];
    id<MTLFunction> patchedVertex =
        [resolver functionAtPath:patchedVertexPath stage:MTLFunctionTypeVertex error:&error];
    id<MTLFunction> patchedFragment =
        [resolver functionAtPath:patchedFragmentPath stage:MTLFunctionTypeFragment error:&error];
    if (!originalVertex || !originalFragment || !patchedVertex || !patchedFragment) {
        PrintError(1, @"(pair)", @"function", error ?: @"cannot load one or more functions");
        return 65;
    }

    NSMutableArray<NSString *> *warnings = [NSMutableArray array];
    NSUInteger vertexStride = 0;
    MTLVertexDescriptor *vertexDescriptor =
        BuildVertexDescriptor(patchedVertex, &vertexStride, warnings, &error);
    if (!vertexDescriptor) {
        PrintError(1, @"(pair)", @"vertex-descriptor", error ?: @"cannot build vertex descriptor");
        return 65;
    }

    UFRPipelineProfile *profile = [UFRPipelineProfile new];
    profile.name = @"pixel-normal-dual-mrt-rgba16f";
    profile.weightedOIT = NO;
    MTLRenderPipelineDescriptor *originalDescriptor = [MTLRenderPipelineDescriptor new];
    originalDescriptor.label = @"ufr-snow-pixel-original";
    originalDescriptor.vertexFunction = originalVertex;
    originalDescriptor.fragmentFunction = originalFragment;
    originalDescriptor.vertexDescriptor = vertexDescriptor;
    originalDescriptor.rasterSampleCount = 1;
    originalDescriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    ConfigureColorProfiles(originalDescriptor, profile);

    MTLRenderPipelineDescriptor *patchedDescriptor = [MTLRenderPipelineDescriptor new];
    patchedDescriptor.label = @"ufr-snow-pixel-patched";
    patchedDescriptor.vertexFunction = patchedVertex;
    patchedDescriptor.fragmentFunction = patchedFragment;
    patchedDescriptor.vertexDescriptor = vertexDescriptor;
    patchedDescriptor.rasterSampleCount = 1;
    patchedDescriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    ConfigureColorProfiles(patchedDescriptor, profile);

    MTLRenderPipelineReflection *originalReflection = nil;
    MTLRenderPipelineReflection *patchedReflection = nil;
    NSError *pipelineError = nil;
    id<MTLRenderPipelineState> originalPipeline =
        [device newRenderPipelineStateWithDescriptor:originalDescriptor
                                             options:MTLPipelineOptionBindingInfo
                                          reflection:&originalReflection
                                               error:&pipelineError];
    if (!originalPipeline) {
        PrintError(1, @"(pair)", @"original-pipeline",
                   ErrorText(pipelineError) ?: @"unknown error");
        return 70;
    }
    pipelineError = nil;
    id<MTLRenderPipelineState> patchedPipeline =
        [device newRenderPipelineStateWithDescriptor:patchedDescriptor
                                             options:MTLPipelineOptionBindingInfo
                                          reflection:&patchedReflection
                                               error:&pipelineError];
    if (!patchedPipeline) {
        PrintError(1, @"(pair)", @"patched-pipeline",
                   ErrorText(pipelineError) ?: @"unknown error");
        return 70;
    }
    for (id<MTLBinding> binding in patchedReflection.vertexBindings) {
        if (binding.used && binding.type == MTLBindingTypeBuffer)
            printf("VERTEX-BUFFER index=%lu name=%s bytes=%lu\n",
                   (unsigned long)binding.index,
                   (binding.name ?: @"(unnamed)").UTF8String,
                   (unsigned long)((id<MTLBufferBinding>)binding).bufferDataSize);
    }
    for (id<MTLBinding> binding in patchedReflection.fragmentBindings) {
        if (binding.used && binding.type == MTLBindingTypeBuffer)
            printf("FRAGMENT-BUFFER index=%lu name=%s bytes=%lu\n",
                   (unsigned long)binding.index,
                   (binding.name ?: @"(unnamed)").UTF8String,
                   (unsigned long)((id<MTLBufferBinding>)binding).bufferDataSize);
    }

    id<MTLTexture> snowTexture = LoadSnowTexture(device, snowTexturePath, &error);
    id<MTLSamplerState> snowSampler = SnowSampler(device);
    if (!snowTexture || !snowSampler) {
        PrintError(1, @"(pair)", @"resources", error ?: @"cannot create snow resources");
        return 70;
    }

    float selectedZ = 0.5f;
    double selectedDelta = 0.0;
    for (NSUInteger index = 0; index <= 9; ++index) {
        UFRPixelCase search =
            MakePixelCase("search", 128.0f / 255.0f, 0.10f,
                          (float)index / 9.0f);
        UFRRenderedPair rendered;
        if (!RenderPair(device, queue, originalPipeline, originalReflection,
                        patchedPipeline, patchedReflection, vertexDescriptor,
                        vertexStride, snowTexture, snowSampler, search,
                        rendered, &error)) {
            PrintError(1, @"(pair)", @"pixel-search", error ?: @"unknown error");
            return 70;
        }
        double maximum = 0.0;
        CompareImages(rendered.original, rendered.patched, 1e-6, nullptr, &maximum);
        printf("SEARCH z=%.3f max_delta=%.9f\n", search.z, maximum);
        if (maximum > selectedDelta) {
            selectedDelta = maximum;
            selectedZ = search.z;
        }
    }
    printf("SEARCH selected_z=%.3f max_delta=%.9f\n", selectedZ, selectedDelta);

    const UFRPixelCase zero =
        MakePixelCase("zero", 0.0f, 0.10f, selectedZ);
    UFRPixelCase zeroControls = zero;
    zeroControls.name = "zero-controls";
    zeroControls.tiling = 16.0f;
    zeroControls.mipBias = 4.0f;
    zeroControls.lighting = 0.90f;
    UFRPixelCase thirty =
        MakePixelCase("thirty", 30.0f / 255.0f, 0.10f, selectedZ);
    UFRPixelCase half =
        MakePixelCase("half", 128.0f / 255.0f, 0.10f, selectedZ);
    UFRPixelCase thirtyLighting = thirty;
    thirtyLighting.name = "thirty-lighting";
    thirtyLighting.lighting = 0.90f;
    UFRPixelCase halfLighting = half;
    halfLighting.name = "half-lighting";
    halfLighting.lighting = 0.90f;
    UFRPixelCase thresholdDisabled = thirty;
    thresholdDisabled.name = "thirty-threshold-disabled";
    thresholdDisabled.snowThreshold = 0.20f;
    UFRPixelCase thirtyNormal = thirty;
    thirtyNormal.name = "thirty-normal";
    thirtyNormal.normalX = 0.0f;
    thirtyNormal.normalY = 0.0f;
    thirtyNormal.normalZ = 1.0f;
    UFRPixelCase halfNormal = half;
    halfNormal.name = "half-normal";
    halfNormal.normalX = 0.0f;
    halfNormal.normalY = 0.0f;
    halfNormal.normalZ = 1.0f;
    UFRPixelCase high =
        MakePixelCase("high", 128.0f / 255.0f, 0.45f, selectedZ);
    UFRPixelCase axis =
        MakePixelCase("axis", 30.0f / 255.0f, 0.10f, selectedZ);
    axis.instanceFlags = 0x10;
    UFRPixelCase mipBiased = half;
    mipBiased.name = "half-mip-biased";
    mipBiased.mipBias = 4.0f;
    UFRPixelCase tiled = half;
    tiled.name = "half-tiled";
    tiled.tiling = 16.0f;
    UFRPixelCase tiledMid = half;
    tiledMid.name = "half-tiled-mid";
    tiledMid.tiling = 4.0f;
    UFRPixelCase mipBiasedMid = half;
    mipBiasedMid.name = "half-mip-biased-mid";
    mipBiasedMid.mipBias = 2.0f;
    UFRPixelCase mipBiasedAndTiledMid = tiledMid;
    mipBiasedAndTiledMid.name = "half-mip-biased-tiled-mid";
    mipBiasedAndTiledMid.mipBias = 2.0f;

    UFRRenderedPair renderedZero;
    UFRRenderedPair renderedZeroControls;
    UFRRenderedPair renderedThirty;
    UFRRenderedPair renderedHalf;
    UFRRenderedPair renderedThirtyLighting;
    UFRRenderedPair renderedHalfLighting;
    UFRRenderedPair renderedThresholdDisabled;
    UFRRenderedPair renderedThirtyNormal;
    UFRRenderedPair renderedHalfNormal;
    UFRRenderedPair renderedHigh;
    UFRRenderedPair renderedAxis;
    UFRRenderedPair renderedMipBiased;
    UFRRenderedPair renderedTiled;
    UFRRenderedPair renderedTiledMid;
    UFRRenderedPair renderedMipBiasedMid;
    UFRRenderedPair renderedMipBiasedAndTiledMid;

    struct {
        const UFRPixelCase *testCase;
        UFRRenderedPair *rendered;
    } cases[] = {
        {&zero, &renderedZero},
        {&zeroControls, &renderedZeroControls},
        {&thirty, &renderedThirty},
        {&half, &renderedHalf},
        {&thirtyLighting, &renderedThirtyLighting},
        {&halfLighting, &renderedHalfLighting},
        {&thresholdDisabled, &renderedThresholdDisabled},
        {&thirtyNormal, &renderedThirtyNormal},
        {&halfNormal, &renderedHalfNormal},
        {&high, &renderedHigh},
        {&axis, &renderedAxis},
        {&mipBiased, &renderedMipBiased},
        {&tiled, &renderedTiled},
        {&tiledMid, &renderedTiledMid},
        {&mipBiasedMid, &renderedMipBiasedMid},
        {&mipBiasedAndTiledMid, &renderedMipBiasedAndTiledMid},
    };
    for (const auto& entry : cases) {
        if (!RenderPair(device, queue, originalPipeline, originalReflection,
                        patchedPipeline, patchedReflection, vertexDescriptor,
                        vertexStride, snowTexture, snowSampler, *entry.testCase,
                        *entry.rendered, &error)) {
            PrintError(1, CaseText(*entry.testCase), @"render",
                       error ?: @"unknown error");
            return 70;
        }
        NSUInteger changed = 0;
        double maximum = 0;
        CompareImages(entry.rendered->original, entry.rendered->patched,
                      1e-6, &changed, &maximum);
        printf("CASE %s original_to_patched_changed=%lu max_delta=%.9f\n",
               CaseText(*entry.testCase).UTF8String,
               (unsigned long)changed,
               maximum);
    }

    NSUInteger zeroChanged = 0;
    NSUInteger zeroControlsChanged = 0;
    NSUInteger zeroMRTChanged[2] = {};
    NSUInteger zeroControlsMRTChanged[2] = {};
    double zeroMaximum = 0;
    double zeroControlsMaximum = 0;
    CompareImages(renderedZero.original, renderedZero.patched, 0.0,
                  &zeroChanged, &zeroMaximum);
    CompareImages(renderedZeroControls.original, renderedZeroControls.patched,
                  0.0, &zeroControlsChanged, &zeroControlsMaximum);
    for (NSUInteger mrt = 0; mrt < 2; ++mrt) {
        CompareMRTImages(renderedZero.original, renderedZero.patched, mrt,
                         0.0, &zeroMRTChanged[mrt], nullptr);
        CompareMRTImages(renderedZeroControls.original,
                         renderedZeroControls.patched, mrt, 0.0,
                         &zeroControlsMRTChanged[mrt], nullptr);
    }
    NSUInteger thirtyVisible = 0, halfVisible = 0;
    NSUInteger thirtyLightingChanged = 0, halfLightingChanged = 0;
    NSUInteger thirtyLightingSnowPixels = 0, halfLightingSnowPixels = 0;
    NSUInteger thirtyNormalChanged = 0, halfNormalChanged = 0;
    NSUInteger thirtyNormalSnowPixels = 0, halfNormalSnowPixels = 0;
    NSUInteger originalThirtyLightingChanged = 0;
    NSUInteger originalHalfLightingChanged = 0;
    NSUInteger bandChanged = 0, axisChanged = 0;
    NSUInteger bandSnowPixels = 0, axisSnowPixels = 0;
    NSUInteger mipBiasChanged = 0, tilingChanged = 0;
    NSUInteger mipBiasSnowPixels = 0, tilingSnowPixels = 0;
    NSUInteger mipBiasAtTilingChanged = 0, tilingAtMipBiasChanged = 0;
    NSUInteger mipBiasAtTilingSnowPixels = 0;
    NSUInteger tilingAtMipBiasSnowPixels = 0;
    NSUInteger thresholdDisabledChanged = 0;
    double thirtyVisibleMax = 0, halfVisibleMax = 0;
    double thirtyLightingMax = 0, halfLightingMax = 0;
    double thirtyNormalMax = 0, halfNormalMax = 0;
    double bandMax = 0, axisMax = 0, mipBiasMax = 0, tilingMax = 0;
    double mipBiasAtTilingMax = 0, tilingAtMipBiasMax = 0;
    double thresholdDisabledMax = 0;
    CompareImages(renderedZero.patched, renderedThirty.patched, 1e-6,
                  &thirtyVisible, &thirtyVisibleMax);
    CompareImages(renderedZero.patched, renderedHalf.patched, 1e-6,
                  &halfVisible, &halfVisibleMax);
    CompareImages(renderedThirty.original, renderedThirtyLighting.original,
                  1e-6, &originalThirtyLightingChanged, nullptr);
    CompareImages(renderedHalf.original, renderedHalfLighting.original,
                  1e-6, &originalHalfLightingChanged, nullptr);
    CompareSnowResponse(renderedThirty, renderedThirty,
                        renderedThirtyLighting, 1e-6,
                        &thirtyLightingChanged, &thirtyLightingSnowPixels,
                        &thirtyLightingMax);
    CompareSnowResponse(renderedHalf, renderedHalf, renderedHalfLighting,
                        1e-6, &halfLightingChanged, &halfLightingSnowPixels,
                        &halfLightingMax);
    CompareSnowResponse(renderedThirty, renderedThirty, renderedThirtyNormal,
                        1e-6, &thirtyNormalChanged, &thirtyNormalSnowPixels,
                        &thirtyNormalMax);
    CompareSnowResponse(renderedHalf, renderedHalf, renderedHalfNormal,
                        1e-6, &halfNormalChanged, &halfNormalSnowPixels,
                        &halfNormalMax);
    CompareSnowResponse(renderedHalf, renderedHalf, renderedHigh, 1e-6,
                        &bandChanged, &bandSnowPixels, &bandMax);
    CompareSnowResponse(renderedThirty, renderedThirty, renderedAxis, 1e-6,
                        &axisChanged, &axisSnowPixels, &axisMax);
    CompareSnowResponse(renderedHalf, renderedHalf, renderedMipBiased,
                        1e-6, &mipBiasChanged, &mipBiasSnowPixels,
                        &mipBiasMax);
    CompareSnowResponse(renderedHalf, renderedHalf, renderedTiled, 1e-6,
                        &tilingChanged, &tilingSnowPixels, &tilingMax);
    CompareSnowResponse(renderedTiledMid, renderedTiledMid,
                        renderedMipBiasedAndTiledMid, 1e-6,
                        &mipBiasAtTilingChanged,
                        &mipBiasAtTilingSnowPixels,
                        &mipBiasAtTilingMax);
    CompareSnowResponse(renderedMipBiasedMid, renderedMipBiasedMid,
                        renderedMipBiasedAndTiledMid, 1e-6,
                        &tilingAtMipBiasChanged,
                        &tilingAtMipBiasSnowPixels,
                        &tilingAtMipBiasMax);
    CompareImages(renderedThresholdDisabled.original,
                  renderedThresholdDisabled.patched, 0.0,
                  &thresholdDisabledChanged, &thresholdDisabledMax);

    printf("PIXEL zero_changed=%lu zero_max=%.9f "
           "zero_mrt0=%lu zero_mrt1=%lu "
           "zero_controls_changed=%lu zero_controls_max=%.9f "
           "zero_controls_mrt0=%lu zero_controls_mrt1=%lu "
           "threshold_disabled=%lu threshold_disabled_max=%.9f "
           "thirty_visible=%lu thirty_visible_max=%.9f "
           "half_visible=%lu half_visible_max=%.9f "
           "thirty_lighting_snow=%lu/%lu thirty_lighting_max=%.9f "
           "half_lighting_snow=%lu/%lu half_lighting_max=%.9f "
           "thirty_normal_snow=%lu/%lu thirty_normal_max=%.9f "
           "half_normal_snow=%lu/%lu half_normal_max=%.9f "
           "band_snow=%lu/%lu band_max=%.9f "
           "axis_snow=%lu/%lu axis_max=%.9f "
           "mip_bias_snow=%lu/%lu mip_bias_max=%.9f "
           "tiling_snow=%lu/%lu tiling_max=%.9f "
           "mip_bias_at_tiling_4_snow=%lu/%lu "
           "mip_bias_at_tiling_4_max=%.9f "
           "tiling_at_mip_bias_2_snow=%lu/%lu "
           "tiling_at_mip_bias_2_max=%.9f\n",
           (unsigned long)zeroChanged, zeroMaximum,
           (unsigned long)zeroMRTChanged[0],
           (unsigned long)zeroMRTChanged[1],
           (unsigned long)zeroControlsChanged, zeroControlsMaximum,
           (unsigned long)zeroControlsMRTChanged[0],
           (unsigned long)zeroControlsMRTChanged[1],
           (unsigned long)thresholdDisabledChanged, thresholdDisabledMax,
           (unsigned long)thirtyVisible, thirtyVisibleMax,
           (unsigned long)halfVisible, halfVisibleMax,
           (unsigned long)thirtyLightingChanged,
           (unsigned long)thirtyLightingSnowPixels, thirtyLightingMax,
           (unsigned long)halfLightingChanged,
           (unsigned long)halfLightingSnowPixels, halfLightingMax,
           (unsigned long)thirtyNormalChanged,
           (unsigned long)thirtyNormalSnowPixels, thirtyNormalMax,
           (unsigned long)halfNormalChanged,
           (unsigned long)halfNormalSnowPixels, halfNormalMax,
           (unsigned long)bandChanged, (unsigned long)bandSnowPixels, bandMax,
           (unsigned long)axisChanged, (unsigned long)axisSnowPixels, axisMax,
           (unsigned long)mipBiasChanged,
           (unsigned long)mipBiasSnowPixels, mipBiasMax,
           (unsigned long)tilingChanged,
           (unsigned long)tilingSnowPixels, tilingMax,
           (unsigned long)mipBiasAtTilingChanged,
           (unsigned long)mipBiasAtTilingSnowPixels,
           mipBiasAtTilingMax,
           (unsigned long)tilingAtMipBiasChanged,
           (unsigned long)tilingAtMipBiasSnowPixels,
           tilingAtMipBiasMax);
    printf("CONTROL lighting_probe_original thirty=%lu half=%lu "
           "mip_bias_offset=%lu tiling_92_z_offset=%lu\n",
           (unsigned long)originalThirtyLightingChanged,
           (unsigned long)originalHalfLightingChanged,
           (unsigned long)GlobalMipBiasOffset,
           (unsigned long)CharacterTilingOffset);

    if (originalThirtyLightingChanged == 0 ||
        originalHalfLightingChanged == 0) {
        PrintError(1, @"(pair)", @"pixel-control",
                   @"lighting probe does not alter the original shader");
        return 70;
    }
    if (zeroChanged != 0 || zeroControlsChanged != 0 ||
        zeroMRTChanged[0] != 0 || zeroMRTChanged[1] != 0 ||
        zeroControlsMRTChanged[0] != 0 ||
        zeroControlsMRTChanged[1] != 0 ||
        thresholdDisabledChanged != 0 ||
        thirtyVisible == 0 || halfVisible == 0 ||
        thirtyLightingChanged == 0 || halfLightingChanged == 0 ||
        thirtyLightingSnowPixels == 0 || halfLightingSnowPixels == 0 ||
        thirtyNormalChanged == 0 || halfNormalChanged == 0 ||
        thirtyNormalSnowPixels == 0 || halfNormalSnowPixels == 0 ||
        bandChanged == 0 || axisChanged == 0 ||
        bandSnowPixels == 0 || axisSnowPixels == 0 ||
        mipBiasChanged == 0 || tilingChanged == 0 ||
        mipBiasSnowPixels == 0 || tilingSnowPixels == 0 ||
        mipBiasAtTilingChanged == 0 ||
        tilingAtMipBiasChanged == 0 ||
        mipBiasAtTilingSnowPixels == 0 ||
        tilingAtMipBiasSnowPixels == 0) {
        PrintError(1, @"(pair)", @"pixel-assert",
                   @"expected exact zero strength on both MRTs, a disabled "
                   @"nonzero threshold probe, visible 30/128, snow-delta "
                   @"lighting and normal response, preserved height/axis "
                   @"behavior, and independent mip-bias/tiling controls");
        return 70;
    }
    printf("PASS character snow pixels: zero exact; 30/255 and 128/255 visible "
           "with snow-delta lighting+normal response; height/axis preserved; "
           "global-16 mip bias and globals-92.z tiling independent\n");
    return 0;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
        if (argc != 6) {
            fprintf(stderr,
                    "usage: %s original_vertex.metallib original_fragment.metallib "
                    "patched_vertex.metallib patched_fragment.metallib UFRPCCharacterSnowTex.bin\n",
                    argv[0]);
            return 64;
        }
        @try {
            return RunPixelValidation(@(argv[1]), @(argv[2]), @(argv[3]),
                                      @(argv[4]), @(argv[5]));
        } @catch (NSException *exception) {
            PrintError(1, @"(exception)", @"objective-c",
                       [NSString stringWithFormat:@"%@: %@",
                        exception.name, exception.reason ?: @"(no reason)"]);
            return 70;
        }
    }
}
