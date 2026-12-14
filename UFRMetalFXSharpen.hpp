// RCAS and temporal-sharpen policy derived from the selected mode.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>

// HDR-aware AMD FidelityFX RCAS (Robust Contrast Adaptive Sharpening) post-pass
// applied directly to MTLFXTemporalScaler output right after temporal upscaling
// and before tone-mapping / UI composition.
//
// Performance design for Apple Silicon:
// 1. Zero-copy output redirection lets MTLFXTemporalScaler render directly into
//    a private scratch texture and RCAS write directly to the game's output
//    texture, eliminating the full-screen blit copy (~66 MB/frame at 2278p).
// 2. An 18x18 threadgroup-memory half3 tile caches perceptual-space samples for
//    each 16x16 threadgroup, reducing texture reads ~4x and HDR sqrt/div ~5x.

struct UFRMetalFXRCASParams {
    uint32_t width;
    uint32_t height;
    float strength;
    uint32_t isHDR;
    float saturation;
};

static inline float ufr_metalfx_temporal_sharpen_strength(int sharpenMode,
                                                          float explicitOverride,
                                                          float inputScale)
{
    // The in-game "Disable all sharpening" option (mode 2) always disables RCAS immediately.
    if (sharpenMode == 2) return 0.0f;
    if (std::isfinite(explicitOverride) && explicitOverride >= 0.0f)
        return std::clamp(explicitOverride, 0.0f, 1.0f);
    const float scale = (std::isfinite(inputScale) && inputScale > 0.0f) ? inputScale : 0.75f;
    if (sharpenMode == 1) { // "Disable TAAU sharpening": gentler temporal recovery
        if (scale >= 0.99f) return 0.20f;
        if (scale >= 0.85f) return 0.28f;
        return 0.35f;
    }
    // "Game default" (original): scale-aware crisp recovery so 90% Extreme stays
    // natural while lower scales (75%/66.7%/58.8%/50%) recover sub-pixel detail.
    if (scale >= 0.99f) return 0.50f;
    if (scale >= 0.85f) return 0.60f;
    if (scale >= 0.71f) return 0.75f;
    return 0.85f;
}

static inline bool ufr_metalfx_rcas_format_is_hdr(MTLPixelFormat format)
{
    return format == MTLPixelFormatRG11B10Float ||
           format == MTLPixelFormatRGBA16Float ||
           format == MTLPixelFormatRGBA32Float ||
           format == MTLPixelFormatRGB9E5Float;
}

static inline const char* ufr_metalfx_rcas_msl_source(void)
{
    return R"MSL(
#include <metal_stdlib>
using namespace metal;

struct UFRRCASParams {
    uint width;
    uint height;
    float strength;
    uint isHDR;
    float saturation;
};

static inline float3 ufr_sanitize_rgb(float3 c) {
    return select(float3(0.0f), max(c, float3(0.0f)), isfinite(c));
}

static inline float3 ufr_apply_saturation(float3 rgb, float saturation) {
    if (abs(saturation - 1.0f) <= 1e-4f) return rgb;
    // Scale chroma distance from Rec.709 luminance so neutral greys stay invariant
    // and linear HDR values remain strictly non-negative.
    const float y = dot(rgb, float3(0.2126f, 0.7152f, 0.0722f));
    return max(y + (rgb - y) * saturation, float3(0.0f));
}

static inline float3 ufr_to_perceptual(float3 c, uint isHDR) {
    if (isHDR != 0u) {
        // Gamma-like reversible Reinhard: sqrt(c / (1 + c)) matches sRGB midtone/shadow
        // perceptual distribution while keeping arbitrary HDR peaks strictly inside [0, 1).
        return sqrt(c / (1.0f + c));
    }
    return clamp(c, 0.0f, 1.0f);
}

static inline float3 ufr_to_output(float3 p, uint isHDR) {
    if (isHDR != 0u) {
        float3 clamped = clamp(p, 0.0f, 0.9992f);
        float3 p2 = clamped * clamped;
        return p2 / max(1.0f - p2, 1.5e-4f);
    }
    return clamp(p, 0.0f, 1.0f);
}

static inline half3 ufr_load_perceptual(texture2d<float, access::read> srcTex,
                                        int2 coord, int2 maxCoord, uint isHDR) {
    uint2 clamped = uint2(clamp(coord, int2(0), maxCoord));
    return half3(ufr_to_perceptual(ufr_sanitize_rgb(srcTex.read(clamped).rgb), isHDR));
}

kernel void ufr_metalfx_rcas_kernel(
    texture2d<float, access::read> srcTex [[texture(0)]],
    texture2d<float, access::write> dstTex [[texture(1)]],
    constant UFRRCASParams& params [[buffer(0)]],
    uint2 gid [[thread_position_in_grid]],
    uint2 tid [[thread_position_in_threadgroup]])
{
    // 16x16 threadgroup with 1-pixel cross halo in fast on-chip threadgroup SRAM.
    threadgroup half3 tile[18][18];

    const int2 maxCoord = int2(int(params.width) - 1, int(params.height) - 1);
    const int2 coord = int2(gid);
    const bool inBounds = (gid.x < params.width && gid.y < params.height);

    const uint2 clampedCenter = uint2(clamp(coord, int2(0), maxCoord));
    const float4 centerRaw = srcTex.read(clampedCenter);
    // Uniform fast path when RCAS sharpening is disabled and only chroma
    // saturation compensation is active: preserves HDR highlights verbatim.
    if (params.strength <= 0.001f) {
        if (!inBounds) return;
        const float3 outRGB = ufr_apply_saturation(ufr_sanitize_rgb(centerRaw.rgb), params.saturation);
        const float outAlpha = isfinite(centerRaw.a) ? centerRaw.a : 1.0f;
        dstTex.write(float4(outRGB, outAlpha), gid);
        return;
    }
    const float3 e = ufr_to_perceptual(ufr_sanitize_rgb(centerRaw.rgb), params.isHDR);
    tile[tid.y + 1][tid.x + 1] = half3(e);

    if (tid.y == 0u) {
        tile[0][tid.x + 1] = ufr_load_perceptual(srcTex, coord + int2(0, -1), maxCoord, params.isHDR);
    } else if (tid.y == 15u) {
        tile[17][tid.x + 1] = ufr_load_perceptual(srcTex, coord + int2(0, 1), maxCoord, params.isHDR);
    }
    if (tid.x == 0u) {
        tile[tid.y + 1][0] = ufr_load_perceptual(srcTex, coord + int2(-1, 0), maxCoord, params.isHDR);
    } else if (tid.x == 15u) {
        tile[tid.y + 1][17] = ufr_load_perceptual(srcTex, coord + int2(1, 0), maxCoord, params.isHDR);
    }

    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (!inBounds) return;

    const half3 bH = tile[tid.y][tid.x + 1];
    const half3 dH = tile[tid.y + 1][tid.x];
    const half3 fH = tile[tid.y + 1][tid.x + 2];
    const half3 hH = tile[tid.y + 2][tid.x + 1];
    const half3 eH = half3(e);

    // Luma approximation matching AMD FidelityFX RCAS (computed in FP16 for 2x ALU throughput).
    const half bL = bH.g * 0.5h + (bH.r + bH.b) * 0.25h;
    const half dL = dH.g * 0.5h + (dH.r + dH.b) * 0.25h;
    const half eL = eH.g * 0.5h + (eH.r + eH.b) * 0.25h;
    const half fL = fH.g * 0.5h + (fH.r + fH.b) * 0.25h;
    const half hL = hH.g * 0.5h + (hH.r + hH.b) * 0.25h;

    // Noise suppression dampens sharpening on isolated high-frequency grain.
    half nz = 0.25h * (bL + dL + fL + hL) - eL;
    const half rangeL = max(max(max(bL, dL), max(fL, hL)), eL) -
                        min(min(min(bL, dL), min(fL, hL)), eL);
    nz = clamp(abs(nz) / max(rangeL, 1e-4h), 0.0h, 1.0h);
    nz = -0.5h * nz + 1.0h;

    const half3 mn4 = min(min(bH, dH), min(fH, hH));
    const half3 mx4 = max(max(bH, dH), max(fH, hH));
    const half3 mn4E = min(mn4, eH);
    const half3 mx4E = max(mx4, eH);

    // Anti-ringing lobe bounds per channel in perceptual [0, 1] space.
    const half3 hitMin = mn4E / max(4.0h * mx4, half3(1e-4h));
    const half3 hitMax = (1.0h - mx4E) / min(4.0h * mn4 - 4.0h, half3(-1e-4h));
    const half3 lobeRGB = max(-hitMin, hitMax);

    // AMD FSR RCAS limit = 0.25 - 1/16 = 0.1875.
    const half kRcasLimit = 0.1875h;
    const half lobeMax = max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b));
    const float lobe = float(max(-kRcasLimit, min(lobeMax, 0.0h)) * half(clamp(params.strength, 0.0f, 1.0f)) * nz);

    const float denom = 4.0f * lobe + 1.0f;
    const float3 neighborSum = float3(bH + dH + fH + hH);
    const float3 sharpenedP = (lobe * neighborSum + e) / max(denom, 1e-4f);
    // RCAS hitMin/hitMax already bound sharpenedP inside [0, 1]; clamp strictly
    // before HDR inversion so no NaN/Inf/negative value can ever reach RG11B10Float.
    const float3 safeP = clamp(sharpenedP, float3(0.0f), float3(0.9995f));
    const float3 outRGB = ufr_apply_saturation(ufr_to_output(safeP, params.isHDR), params.saturation);
    const float outAlpha = isfinite(centerRaw.a) ? centerRaw.a : 1.0f;
    dstTex.write(float4(outRGB, outAlpha), gid);
}

struct UFRRCASVOut {
    float4 position [[position]];
};

vertex UFRRCASVOut ufr_metalfx_rcas_vertex(uint vid [[vertex_id]]) {
    const float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    UFRRCASVOut out;
    out.position = float4(p * 2.0f - 1.0f, 0.0f, 1.0f);
    return out;
}

fragment float4 ufr_metalfx_rcas_fragment(
    UFRRCASVOut in [[stage_in]],
    texture2d<float, access::read> srcTex [[texture(0)]],
    constant UFRRCASParams& params [[buffer(0)]])
{
    const int2 maxCoord = int2(int(params.width) - 1, int(params.height) - 1);
    const int2 coord = int2(in.position.xy);
    const uint2 clampedCenter = uint2(clamp(coord, int2(0), maxCoord));
    const float4 centerRaw = srcTex.read(clampedCenter);
    const float outAlpha = isfinite(centerRaw.a) ? centerRaw.a : 1.0f;
    if (params.strength <= 0.001f) {
        return float4(ufr_apply_saturation(ufr_sanitize_rgb(centerRaw.rgb), params.saturation), outAlpha);
    }
    const float3 e = ufr_to_perceptual(ufr_sanitize_rgb(centerRaw.rgb), params.isHDR);
    const half3 bH = ufr_load_perceptual(srcTex, coord + int2(0, -1), maxCoord, params.isHDR);
    const half3 dH = ufr_load_perceptual(srcTex, coord + int2(-1, 0), maxCoord, params.isHDR);
    const half3 fH = ufr_load_perceptual(srcTex, coord + int2(1, 0), maxCoord, params.isHDR);
    const half3 hH = ufr_load_perceptual(srcTex, coord + int2(0, 1), maxCoord, params.isHDR);
    const half3 eH = half3(e);

    const half bL = bH.g * 0.5h + (bH.r + bH.b) * 0.25h;
    const half dL = dH.g * 0.5h + (dH.r + dH.b) * 0.25h;
    const half eL = eH.g * 0.5h + (eH.r + eH.b) * 0.25h;
    const half fL = fH.g * 0.5h + (fH.r + fH.b) * 0.25h;
    const half hL = hH.g * 0.5h + (hH.r + hH.b) * 0.25h;

    half nz = 0.25h * (bL + dL + fL + hL) - eL;
    const half rangeL = max(max(max(bL, dL), max(fL, hL)), eL) -
                        min(min(min(bL, dL), min(fL, hL)), eL);
    nz = clamp(abs(nz) / max(rangeL, 1e-4h), 0.0h, 1.0h);
    nz = -0.5h * nz + 1.0h;

    const half3 mn4 = min(min(bH, dH), min(fH, hH));
    const half3 mx4 = max(max(bH, dH), max(fH, hH));
    const half3 mn4E = min(mn4, eH);
    const half3 mx4E = max(mx4, eH);

    const half3 hitMin = mn4E / max(4.0h * mx4, half3(1e-4h));
    const half3 hitMax = (1.0h - mx4E) / min(4.0h * mn4 - 4.0h, half3(-1e-4h));
    const half3 lobeRGB = max(-hitMin, hitMax);

    const half kRcasLimit = 0.1875h;
    const half lobeMax = max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b));
    const float lobe = float(max(-kRcasLimit, min(lobeMax, 0.0h)) * half(clamp(params.strength, 0.0f, 1.0f)) * nz);

    const float denom = 4.0f * lobe + 1.0f;
    const float3 neighborSum = float3(bH + dH + fH + hH);
    const float3 sharpenedP = (lobe * neighborSum + e) / max(denom, 1e-4f);
    const float3 safeP = clamp(sharpenedP, float3(0.0f), float3(0.9995f));
    const float3 outRGB = ufr_apply_saturation(ufr_to_output(safeP, params.isHDR), params.saturation);
    return float4(outRGB, outAlpha);
}
)MSL";
}

struct UFRMetalFXRCASState {
    std::mutex mutex;
    __strong id<MTLDevice> device = nil;
    __strong id<MTLLibrary> library = nil;
    __strong id<MTLComputePipelineState> pipeline = nil;
    __strong id<MTLRenderPipelineState> fragPipeline = nil;
    MTLPixelFormat fragFormat = MTLPixelFormatInvalid;
    __strong id<MTLTexture> scratch = nil;
    NSUInteger scratchWidth = 0;
    NSUInteger scratchHeight = 0;
    MTLPixelFormat scratchFormat = MTLPixelFormatInvalid;
    MTLTextureUsage scratchUsage = MTLTextureUsageUnknown;
    bool compileFailed = false;
    std::string lastError;
};

static inline UFRMetalFXRCASState& ufr_metalfx_rcas_state(void)
{
    static UFRMetalFXRCASState* const state = new UFRMetalFXRCASState();
    return *state;
}

static inline bool ufr_metalfx_rcas_ensure_pipeline(UFRMetalFXRCASState& state,
                                                    id<MTLDevice> device,
                                                    std::string* errorOut)
{
    if (state.device != device) {
        state.device = device;
        state.library = nil;
        state.pipeline = nil;
        state.fragPipeline = nil;
        state.fragFormat = MTLPixelFormatInvalid;
        state.scratch = nil;
        state.scratchWidth = 0;
        state.scratchHeight = 0;
        state.scratchFormat = MTLPixelFormatInvalid;
        state.scratchUsage = MTLTextureUsageUnknown;
        state.compileFailed = false;
        state.lastError.clear();
    }
    if (state.compileFailed) {
        if (errorOut) *errorOut = state.lastError;
        return false;
    }
    if (!state.library) {
        NSError* error = nil;
        NSString* source = [NSString stringWithUTF8String:ufr_metalfx_rcas_msl_source()];
        state.library = [device newLibraryWithSource:source options:nil error:&error];
        if (!state.library) {
            state.compileFailed = true;
            state.lastError = error ? error.localizedDescription.UTF8String : "rcas-library-compile-failed";
            if (errorOut) *errorOut = state.lastError;
            return false;
        }
    }
    if (!state.pipeline) {
        NSError* error = nil;
        id<MTLFunction> fn = [state.library newFunctionWithName:@"ufr_metalfx_rcas_kernel"];
        if (!fn) {
            state.compileFailed = true;
            state.lastError = "rcas-kernel-function-missing";
            if (errorOut) *errorOut = state.lastError;
            return false;
        }
        id<MTLComputePipelineState> pso = [device newComputePipelineStateWithFunction:fn error:&error];
        if (!pso) {
            state.compileFailed = true;
            state.lastError = error ? error.localizedDescription.UTF8String : "rcas-pipeline-create-failed";
            if (errorOut) *errorOut = state.lastError;
            return false;
        }
        state.pipeline = pso;
    }
    return true;
}

static inline bool ufr_metalfx_rcas_ensure_fragment_pipeline(UFRMetalFXRCASState& state,
                                                             id<MTLDevice> device,
                                                             MTLPixelFormat dstFormat,
                                                             std::string* errorOut)
{
    if (!ufr_metalfx_rcas_ensure_pipeline(state, device, errorOut)) return false;
    if (state.fragPipeline && state.fragFormat == dstFormat) return true;
    NSError* error = nil;
    id<MTLFunction> vs = [state.library newFunctionWithName:@"ufr_metalfx_rcas_vertex"];
    id<MTLFunction> fs = [state.library newFunctionWithName:@"ufr_metalfx_rcas_fragment"];
    if (!vs || !fs) {
        if (errorOut) *errorOut = "rcas-fragment-functions-missing";
        return false;
    }
    MTLRenderPipelineDescriptor* rpd = [MTLRenderPipelineDescriptor new];
    rpd.vertexFunction = vs;
    rpd.fragmentFunction = fs;
    rpd.colorAttachments[0].pixelFormat = dstFormat;
    id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:rpd error:&error];
    if (!pso) {
        if (errorOut) *errorOut = error ? error.localizedDescription.UTF8String : "rcas-fragment-pso-failed";
        return false;
    }
    state.fragPipeline = pso;
    state.fragFormat = dstFormat;
    return true;
}

static inline bool ufr_metalfx_rcas_prepare_resources(id<MTLTexture> dstTexture,
                                                      NSUInteger activeWidth,
                                                      NSUInteger activeHeight,
                                                      MTLTextureUsage requiredDstUsage,
                                                      MTLTextureUsage requiredScratchUsage,
                                                      id<MTLComputePipelineState>* pipelineOut,
                                                      id<MTLTexture>* scratchOut,
                                                      NSUInteger* widthOut,
                                                      NSUInteger* heightOut,
                                                      std::string* errorOut)
{
    if (!dstTexture) {
        if (errorOut) *errorOut = "missing-output-texture";
        return false;
    }
    if (dstTexture.textureType != MTLTextureType2D ||
        dstTexture.sampleCount != 1 ||
        dstTexture.arrayLength != 1) {
        if (errorOut) *errorOut = "unsupported-texture-shape";
        return false;
    }
    if ((dstTexture.usage & requiredDstUsage) != requiredDstUsage) {
        if (errorOut) {
            *errorOut = (requiredDstUsage == (MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite))
                ? "missing-shader-read-write-usage"
                : "missing-shader-write-usage";
        }
        return false;
    }
    const NSUInteger width = activeWidth > 0 ? std::min(activeWidth, dstTexture.width) : dstTexture.width;
    const NSUInteger height = activeHeight > 0 ? std::min(activeHeight, dstTexture.height) : dstTexture.height;
    if (width < 4 || height < 4) {
        if (errorOut) *errorOut = "texture-too-small";
        return false;
    }
    id<MTLDevice> device = dstTexture.device;
    if (!device) {
        if (errorOut) *errorOut = "missing-device";
        return false;
    }

    const MTLTextureUsage scratchUsage = requiredScratchUsage | MTLTextureUsageShaderRead;
    UFRMetalFXRCASState& state = ufr_metalfx_rcas_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_metalfx_rcas_ensure_pipeline(state, device, errorOut))
        return false;

    if (!state.scratch ||
        state.scratchWidth != width ||
        state.scratchHeight != height ||
        state.scratchFormat != dstTexture.pixelFormat ||
        (state.scratchUsage & scratchUsage) != scratchUsage) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:dstTexture.pixelFormat
                                                                                        width:width
                                                                                       height:height
                                                                                    mipmapped:NO];
        desc.storageMode = MTLStorageModePrivate;
        desc.usage = scratchUsage;
        desc.hazardTrackingMode = MTLHazardTrackingModeTracked;
        id<MTLTexture> tex = [device newTextureWithDescriptor:desc];
        if (!tex) {
            state.lastError = "rcas-scratch-alloc-failed";
            if (errorOut) *errorOut = state.lastError;
            return false;
        }
        state.scratch = tex;
        state.scratchWidth = width;
        state.scratchHeight = height;
        state.scratchFormat = dstTexture.pixelFormat;
        state.scratchUsage = scratchUsage;
    }
    if (pipelineOut) *pipelineOut = state.pipeline;
    if (scratchOut) *scratchOut = state.scratch;
    if (widthOut) *widthOut = width;
    if (heightOut) *heightOut = height;
    return true;
}

static inline bool ufr_metalfx_rcas_dispatch(id<MTLCommandBuffer> commandBuffer,
                                             id<MTLComputePipelineState> pipeline,
                                             id<MTLTexture> srcTexture,
                                             id<MTLTexture> dstTexture,
                                             id<MTLFence> fence,
                                             bool waitOnFence,
                                             NSUInteger width,
                                             NSUInteger height,
                                             float strength,
                                             float saturation,
                                             std::string* errorOut)
{
    id<MTLComputeCommandEncoder> compute = [commandBuffer computeCommandEncoder];
    if (!compute) {
        if (errorOut) *errorOut = "rcas-compute-encoder-nil";
        return false;
    }
    if (fence && waitOnFence) [compute waitForFence:fence];

    UFRMetalFXRCASParams params{};
    params.width = (uint32_t)width;
    params.height = (uint32_t)height;
    params.strength = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
    params.isHDR = ufr_metalfx_rcas_format_is_hdr(dstTexture.pixelFormat) ? 1u : 0u;
    params.saturation = std::isfinite(saturation) ? std::clamp(saturation, 0.5f, 1.5f) : 1.0f;

    [compute setComputePipelineState:pipeline];
    [compute setTexture:srcTexture atIndex:0];
    [compute setTexture:dstTexture atIndex:1];
    [compute setBytes:&params length:sizeof(params) atIndex:0];
    const NSUInteger tgW = 16;
    const NSUInteger tgH = 16;
    const MTLSize grid = MTLSizeMake((width + tgW - 1) / tgW, (height + tgH - 1) / tgH, 1);
    const MTLSize threads = MTLSizeMake(tgW, tgH, 1);
    [compute dispatchThreadgroups:grid threadsPerThreadgroup:threads];
    if (fence) [compute updateFence:fence];
    [compute endEncoding];
    return true;
}

// Zero-copy path: caller redirects MTLFXTemporalScaler.outputTexture to the
// prepared scratch texture before encodeToCommandBuffer:, restores the game's
// outputTexture, then calls ufr_metalfx_rcas_encode_direct to sharpen directly
// from scratch into outputTexture with no intermediate full-screen blit copy.
static inline bool ufr_metalfx_rcas_prepare_redirect_source(id<MTLTexture> dstTexture,
                                                            NSUInteger activeWidth,
                                                            NSUInteger activeHeight,
                                                            MTLTextureUsage scalerOutputUsage,
                                                            id<MTLTexture>* scratchOut,
                                                            NSUInteger* widthOut,
                                                            NSUInteger* heightOut,
                                                            std::string* errorOut = nullptr)
{
    return ufr_metalfx_rcas_prepare_resources(dstTexture, activeWidth, activeHeight,
                                              MTLTextureUsageShaderWrite,
                                              scalerOutputUsage | MTLTextureUsageShaderRead,
                                              nullptr, scratchOut, widthOut, heightOut, errorOut);
}

static inline bool ufr_metalfx_rcas_encode_direct(id<MTLCommandBuffer> commandBuffer,
                                                  id<MTLTexture> srcTexture,
                                                  id<MTLTexture> dstTexture,
                                                  id<MTLFence> fence,
                                                  NSUInteger activeWidth,
                                                  NSUInteger activeHeight,
                                                  float strength,
                                                  std::string* errorOut = nullptr,
                                                  float saturation = 1.0f)
{
    const bool wantSharpen = std::isfinite(strength) && strength > 0.001f;
    const bool wantSaturation = std::isfinite(saturation) && std::fabs(saturation - 1.0f) > 0.001f;
    if (!commandBuffer || !srcTexture || !dstTexture || (!wantSharpen && !wantSaturation))
        return false;
    if (dstTexture.textureType != MTLTextureType2D ||
        dstTexture.sampleCount != 1 ||
        dstTexture.arrayLength != 1) {
        if (errorOut) *errorOut = "unsupported-texture-shape";
        return false;
    }
    if ((dstTexture.usage & MTLTextureUsageShaderWrite) != MTLTextureUsageShaderWrite) {
        if (errorOut) *errorOut = "missing-shader-write-usage";
        return false;
    }
    const NSUInteger width = activeWidth > 0 ? std::min(activeWidth, std::min(srcTexture.width, dstTexture.width))
                                             : std::min(srcTexture.width, dstTexture.width);
    const NSUInteger height = activeHeight > 0 ? std::min(activeHeight, std::min(srcTexture.height, dstTexture.height))
                                               : std::min(srcTexture.height, dstTexture.height);
    if (width < 4 || height < 4) {
        if (errorOut) *errorOut = "texture-too-small";
        return false;
    }
    id<MTLDevice> device = dstTexture.device;
    if (!device) {
        if (errorOut) *errorOut = "missing-device";
        return false;
    }
    id<MTLComputePipelineState> pipeline = nil;
    {
        UFRMetalFXRCASState& state = ufr_metalfx_rcas_state();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!ufr_metalfx_rcas_ensure_pipeline(state, device, errorOut))
            return false;
        pipeline = state.pipeline;
    }
    return ufr_metalfx_rcas_dispatch(commandBuffer, pipeline, srcTexture, dstTexture,
                                     fence, /*waitOnFence=*/true, width, height, strength, saturation, errorOut);
}

// Render-pass Fragment RCAS path: writes into a RenderTarget|ShaderRead texture (no ShaderWrite!)
// so Apple Silicon hardware lossless texture compression stays active on dstTexture AND avoids
// Compute<->Render synchronization barriers between Tonemap [23] and Final Composite [24].
static inline bool ufr_metalfx_rcas_encode_fragment(id<MTLCommandBuffer> commandBuffer,
                                                    id<MTLTexture> srcTexture,
                                                    id<MTLTexture> dstTexture,
                                                    NSUInteger activeWidth,
                                                    NSUInteger activeHeight,
                                                    float strength,
                                                    std::string* errorOut = nullptr,
                                                    float saturation = 1.0f)
{
    const bool wantSharpen = std::isfinite(strength) && strength > 0.001f;
    const bool wantSaturation = std::isfinite(saturation) && std::fabs(saturation - 1.0f) > 0.001f;
    if (!commandBuffer || !srcTexture || !dstTexture || (!wantSharpen && !wantSaturation))
        return false;
    if (dstTexture.textureType != MTLTextureType2D ||
        dstTexture.sampleCount != 1 ||
        dstTexture.arrayLength != 1 ||
        (dstTexture.usage & MTLTextureUsageRenderTarget) != MTLTextureUsageRenderTarget) {
        if (errorOut) *errorOut = "unsupported-fragment-rcas-dst";
        return false;
    }
    const NSUInteger width = activeWidth > 0 ? std::min(activeWidth, std::min(srcTexture.width, dstTexture.width))
                                             : std::min(srcTexture.width, dstTexture.width);
    const NSUInteger height = activeHeight > 0 ? std::min(activeHeight, std::min(srcTexture.height, dstTexture.height))
                                               : std::min(srcTexture.height, dstTexture.height);
    if (width < 4 || height < 4) {
        if (errorOut) *errorOut = "texture-too-small";
        return false;
    }
    id<MTLDevice> device = dstTexture.device;
    if (!device) {
        if (errorOut) *errorOut = "missing-device";
        return false;
    }
    id<MTLRenderPipelineState> pipeline = nil;
    {
        UFRMetalFXRCASState& state = ufr_metalfx_rcas_state();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!ufr_metalfx_rcas_ensure_fragment_pipeline(state, device, dstTexture.pixelFormat, errorOut))
            return false;
        pipeline = state.fragPipeline;
    }
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = dstTexture;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> render = [commandBuffer renderCommandEncoderWithDescriptor:rp];
    if (!render) {
        if (errorOut) *errorOut = "rcas-render-encoder-nil";
        return false;
    }
    render.label = @"UFR MetalFX Fragment RCAS";
    UFRMetalFXRCASParams params{};
    params.width = (uint32_t)width;
    params.height = (uint32_t)height;
    params.strength = std::isfinite(strength) ? std::clamp(strength, 0.0f, 1.0f) : 0.0f;
    params.isHDR = ufr_metalfx_rcas_format_is_hdr(dstTexture.pixelFormat) ? 1u : 0u;
    params.saturation = std::isfinite(saturation) ? std::clamp(saturation, 0.5f, 1.5f) : 1.0f;
    [render setRenderPipelineState:pipeline];
    [render setViewport:MTLViewport{0.0, 0.0, (double)width, (double)height, 0.0, 1.0}];
    [render setScissorRect:MTLScissorRect{0, 0, width, height}];
    [render setCullMode:MTLCullModeNone];
    [render setFragmentTexture:srcTexture atIndex:0];
    [render setFragmentBytes:&params length:sizeof(params) atIndex:0];
    [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [render endEncoding];
    return true;
}

// In-place fallback (copies outputTexture -> scratch, then sharpens scratch -> outputTexture).
static inline bool ufr_metalfx_rcas_encode(id<MTLCommandBuffer> commandBuffer,
                                           id<MTLTexture> outputTexture,
                                           id<MTLFence> fence,
                                           NSUInteger activeWidth,
                                           NSUInteger activeHeight,
                                           float strength,
                                           std::string* errorOut = nullptr,
                                           float saturation = 1.0f)
{
    const bool wantSharpen = std::isfinite(strength) && strength > 0.001f;
    const bool wantSaturation = std::isfinite(saturation) && std::fabs(saturation - 1.0f) > 0.001f;
    if (!commandBuffer || !outputTexture || (!wantSharpen && !wantSaturation))
        return false;
    id<MTLComputePipelineState> pipeline = nil;
    id<MTLTexture> scratch = nil;
    NSUInteger width = 0, height = 0;
    if (!ufr_metalfx_rcas_prepare_resources(outputTexture, activeWidth, activeHeight,
                                            MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                            MTLTextureUsageShaderRead,
                                            &pipeline, &scratch, &width, &height, errorOut))
        return false;

    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    if (!blit) {
        if (errorOut) *errorOut = "rcas-blit-encoder-nil";
        return false;
    }
    if (fence) [blit waitForFence:fence];
    [blit copyFromTexture:outputTexture
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(width, height, 1)
                toTexture:scratch
         destinationSlice:0
         destinationLevel:0
        destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];

    return ufr_metalfx_rcas_dispatch(commandBuffer, pipeline, scratch, outputTexture,
                                     fence, /*waitOnFence=*/false, width, height, strength, saturation, errorOut);
}
