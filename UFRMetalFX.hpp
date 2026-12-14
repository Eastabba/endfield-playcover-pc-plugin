// MetalFX capability and lifecycle bridge used by the settings adapter.
#pragma once

#include "UFRMetalFXSharpen.hpp"

// MetalFX is an Objective-C framework feature.  The IL2CPP HGCamera hooks can
// select a scaler mode, while these narrow swizzles configure a real temporal
// descriptor before its factory consumes it, observe the resulting native
// object/encode path, and optionally run zero-copy HDR-aware FidelityFX RCAS
// sharpening directly from a redirected MetalFX output into the game's texture.

static std::atomic<uint64_t> g_metalfxTemporalCreated{0};
static std::atomic<uint64_t> g_metalfxSpatialCreated{0};
static std::atomic<uint64_t> g_metalfxTemporalFactoryCalls{0};
static std::atomic<uint64_t> g_metalfxSpatialFactoryCalls{0};
static std::atomic<uint64_t> g_metalfxTemporalCompilerFactoryCalls{0};
static std::atomic<uint64_t> g_metalfxSpatialCompilerFactoryCalls{0};
static std::atomic<uint64_t> g_metalfxTemporalEncodeCalls{0};
static std::atomic<uint64_t> g_metalfxSpatialEncodeCalls{0};
static std::atomic<uint64_t> g_metalfxTemporalSharpenCalls{0};
static std::atomic<uint64_t> g_metalfxTemporalSharpenZeroCopyCalls{0};
static std::atomic<uint64_t> g_metalfxTemporalSharpenSkipped{0};
static std::atomic<float> g_metalfxTemporalSharpenLastStrength{0.0f};
static std::atomic<float> g_metalfxTemporalSharpenLastSaturation{1.0f};
static std::atomic<uint32_t> g_metalfxTemporalSharpenLastFormat{0};
static std::atomic<bool> g_metalfxTemporalAutoExposureEnabled{false};
static std::atomic<float> g_metalfxTemporalConstantExposureValue{0.0f};
static std::atomic<float> g_metalfxTemporalLastMotionScaleX{0.0f};
static std::atomic<float> g_metalfxTemporalLastMotionScaleY{0.0f};
static std::atomic<float> g_metalfxTemporalLastJitterX{0.0f};
static std::atomic<float> g_metalfxTemporalLastJitterY{0.0f};
static std::atomic<float> g_metalfxTemporalLastPreExposure{1.0f};
static std::atomic<bool> g_metalfxTemporalHasExposureTexture{false};
static std::atomic<bool> g_metalfxTemporalHasReactiveMask{false};
static std::atomic<int> g_metalfxTemporalJitteredMotionVectorsSupported{-1};
static std::atomic<int> g_metalfxTemporalJitteredMotionVectorsEnabled{-1};
static std::atomic<uint64_t> g_metalfxTemporalResetCount{0};
static std::atomic<uint32_t> g_metalfxTemporalZeroJitterStreak{0};
static std::atomic<uint64_t> g_metalfxTemporalZeroJitterWarnings{0};
static std::atomic<uint64_t> g_metalfxDescriptorOverrideCalls{0};
static std::atomic<uint64_t> g_metalfxDescriptorOverrideVerified{0};
static std::atomic<bool> g_metalfxProbeInstalled{false};
static bool g_metalfxProbeMissingLogged = false;

enum UFRMetalFXOutputGeometry {
    UFRMetalFXOutputGeometryInvalid = 0,
    UFRMetalFXOutputGeometrySame = 1,
    UFRMetalFXOutputGeometryUpscale = 2
};

static UFRMetalFXOutputGeometry ufr_metalfx_output_geometry(int32_t inputWidth,
                                                            int32_t inputHeight,
                                                            int32_t outputWidth,
                                                            int32_t outputHeight)
{
    if (inputWidth <= 0 || inputHeight <= 0 || outputWidth <= 0 || outputHeight <= 0)
        return UFRMetalFXOutputGeometryInvalid;
    if (inputWidth == outputWidth && inputHeight == outputHeight)
        return UFRMetalFXOutputGeometrySame;
    if (outputWidth >= inputWidth && outputHeight >= inputHeight &&
        (outputWidth > inputWidth || outputHeight > inputHeight))
        return UFRMetalFXOutputGeometryUpscale;
    return UFRMetalFXOutputGeometryInvalid;
}

static std::atomic<uint64_t> g_metalfxOutputAttempts{0};
static std::atomic<uint64_t> g_metalfxOutputFailures{0};
static std::atomic<int32_t> g_metalfxOutputLastSourceWidth{-1};
static std::atomic<int32_t> g_metalfxOutputLastSourceHeight{-1};
static std::atomic<int32_t> g_metalfxOutputLastDrawableWidth{-1};
static std::atomic<int32_t> g_metalfxOutputLastDrawableHeight{-1};
static std::atomic<int> g_metalfxOutputLastGeometry{UFRMetalFXOutputGeometryInvalid};
static std::atomic<bool> g_metalfxOutputLogged{false};

static bool ufr_metalfx_responds(id object, const char* selector)
{
    return object && selector && [object respondsToSelector:sel_registerName(selector)];
}

static NSUInteger ufr_metalfx_uint(id object, const char* selector)
{
    if (!ufr_metalfx_responds(object, selector)) return 0;
    return ((NSUInteger(*)(id, SEL))objc_msgSend)(object, sel_registerName(selector));
}

static float ufr_metalfx_float(id object, const char* selector)
{
    if (!ufr_metalfx_responds(object, selector)) return -1.0f;
    return ((float(*)(id, SEL))objc_msgSend)(object, sel_registerName(selector));
}

static void ufr_metalfx_set_float(id object, const char* selector, float value)
{
    if (!ufr_metalfx_responds(object, selector)) return;
    ((void(*)(id, SEL, float))objc_msgSend)(object, sel_registerName(selector), value);
}

static id ufr_metalfx_obj(id object, const char* selector)
{
    if (!ufr_metalfx_responds(object, selector)) return nil;
    return ((id(*)(id, SEL))objc_msgSend)(object, sel_registerName(selector));
}

static bool ufr_metalfx_bool(id object, const char* selector)
{
    if (!ufr_metalfx_responds(object, selector)) return false;
    return ((bool(*)(id, SEL))objc_msgSend)(object, sel_registerName(selector));
}

static bool ufr_metalfx_set_bool(id object, const char* setter, const char* getter, bool value,
                                 bool* readback)
{
    if (!ufr_metalfx_responds(object, setter)) return false;
    ((void(*)(id, SEL, bool))objc_msgSend)(object, sel_registerName(setter), value);
    if (!readback) return true;
    if (!ufr_metalfx_responds(object, getter)) return false;
    *readback = ((bool(*)(id, SEL))objc_msgSend)(object, sel_registerName(getter));
    return true;
}

#include "UFRMetalFXTemporalProbe.hpp"

// This probe only measures a candidate color attachment and the actual
// presentation drawable.  The unexecuted output encoder was retired after
// runtime tests showed equal 1920x1200 geometry.  The existing game-owned
// factory/encode observers below remain intact.
static void ufr_metalfx_audit_output_geometry(id commandBuffer,
                                              id<MTLTexture> source,
                                              id<MTLTexture> drawable)
{
    if (!cfg_metalfx_output_audit() || !commandBuffer || !source || !drawable) return;
    g_metalfxOutputAttempts.fetch_add(1, std::memory_order_relaxed);
    const int32_t inputWidth = (int32_t)source.width;
    const int32_t inputHeight = (int32_t)source.height;
    const int32_t outputWidth = (int32_t)drawable.width;
    const int32_t outputHeight = (int32_t)drawable.height;
    g_metalfxOutputLastSourceWidth.store(inputWidth, std::memory_order_relaxed);
    g_metalfxOutputLastSourceHeight.store(inputHeight, std::memory_order_relaxed);
    g_metalfxOutputLastDrawableWidth.store(outputWidth, std::memory_order_relaxed);
    g_metalfxOutputLastDrawableHeight.store(outputHeight, std::memory_order_relaxed);
    UFRMetalFXOutputGeometry geometry = ufr_metalfx_output_geometry(
        inputWidth, inputHeight, outputWidth, outputHeight);
    g_metalfxOutputLastGeometry.store((int)geometry, std::memory_order_relaxed);
    if (geometry != UFRMetalFXOutputGeometryUpscale)
        g_metalfxOutputFailures.fetch_add(1, std::memory_order_relaxed);
    bool expected = false;
    if (g_metalfxOutputLogged.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
        ULog("[MTLFX] read-only output geometry audit source=%dx%d drawable=%dx%d class=%d (no encode)",
             inputWidth, inputHeight, outputWidth, outputHeight, (int)geometry);
}

static void ufr_metalfx_force_temporal_descriptor(id descriptor)
{
    if (!descriptor || !cfg_metalfx_force() || cfg_metalfx() != 2) return;
    g_metalfxDescriptorOverrideCalls.fetch_add(1, std::memory_order_relaxed);
    // The game owns the fixed input/output geometry.  Forcing dynamic input
    // content properties here can turn a valid 2268x1424 -> 3024x1898
    // descriptor into a nil scaler, so preserve the descriptor's own range.
    bool propertiesEnabled = ufr_metalfx_bool(descriptor, "isInputContentPropertiesEnabled");
    float minimumScale = propertiesEnabled ? ufr_metalfx_float(descriptor, "inputContentMinScale") : -1.0f;
    float maximumScale = propertiesEnabled ? ufr_metalfx_float(descriptor, "inputContentMaxScale") : -1.0f;
    bool synchronous = false;
    bool syncOK = ufr_metalfx_set_bool(
        descriptor, "setRequiresSynchronousInitialization:", "requiresSynchronousInitialization",
        true, &synchronous);
    NSUInteger inputWidth = ufr_metalfx_uint(descriptor, "inputWidth");
    NSUInteger inputHeight = ufr_metalfx_uint(descriptor, "inputHeight");
    NSUInteger outputWidth = ufr_metalfx_uint(descriptor, "outputWidth");
    NSUInteger outputHeight = ufr_metalfx_uint(descriptor, "outputHeight");
    NSUInteger colorFormat = ufr_metalfx_uint(descriptor, "colorTextureFormat");
    NSUInteger depthFormat = ufr_metalfx_uint(descriptor, "depthTextureFormat");
    NSUInteger motionFormat = ufr_metalfx_uint(descriptor, "motionTextureFormat");
    NSUInteger outputFormat = ufr_metalfx_uint(descriptor, "outputTextureFormat");
    bool autoExposureBefore = ufr_metalfx_bool(descriptor, "isAutoExposureEnabled");
    bool autoExposureAfter = autoExposureBefore;
    const bool jitteredMotionVectorsSupported =
        ufr_metalfx_responds(descriptor, "isJitteredMotionVectorsEnabled");
    bool jitteredMotionVectors = jitteredMotionVectorsSupported
        ? ufr_metalfx_bool(descriptor, "isJitteredMotionVectorsEnabled") : false;
    const int jitteredMotionVectorsOverride = cfg_metalfx_jittered_motion_vectors();
    if (jitteredMotionVectorsOverride >= 0 && jitteredMotionVectorsSupported) {
        bool readback = jitteredMotionVectors;
        if (ufr_metalfx_set_bool(descriptor, "setJitteredMotionVectorsEnabled:",
                                 "isJitteredMotionVectorsEnabled",
                                 jitteredMotionVectorsOverride != 0, &readback))
            jitteredMotionVectors = readback;
    }
    g_metalfxTemporalJitteredMotionVectorsSupported.store(
        jitteredMotionVectorsSupported ? 1 : 0, std::memory_order_release);
    g_metalfxTemporalJitteredMotionVectorsEnabled.store(
        jitteredMotionVectorsSupported ? (jitteredMotionVectors ? 1 : 0) : -1,
        std::memory_order_release);
    const float constantExposure = cfg_metalfx_exposure_value();
    // When an explicit constant exposureTexture value is configured, disable
    // autoExposureEnabled so MetalFX uses the stable 1x1 R16Float multiplier
    // instead of a per-frame auto-exposure estimate.  Otherwise, enable
    // autoExposureEnabled on linear HDR inputs when the game omits it.
    if (constantExposure > 0.0f) {
        if (autoExposureBefore) {
            (void)ufr_metalfx_set_bool(descriptor, "setAutoExposureEnabled:",
                                       "isAutoExposureEnabled", false, &autoExposureAfter);
        }
    } else if (!autoExposureBefore && cfg_metalfx_auto_exposure() &&
               ufr_metalfx_rcas_format_is_hdr((MTLPixelFormat)colorFormat)) {
        (void)ufr_metalfx_set_bool(descriptor, "setAutoExposureEnabled:",
                                   "isAutoExposureEnabled", true, &autoExposureAfter);
    }
    g_metalfxTemporalAutoExposureEnabled.store(autoExposureAfter, std::memory_order_release);
    bool rangeRecorded = !propertiesEnabled ||
        (std::isfinite(minimumScale) && std::isfinite(maximumScale) &&
         minimumScale >= 0.0f && maximumScale >= minimumScale);
    bool verified = syncOK && synchronous && rangeRecorded;
    if (verified) g_metalfxDescriptorOverrideVerified.fetch_add(1, std::memory_order_relaxed);
    ULog("[MTLFX] temporal descriptor input=%lux%lu output=%lux%lu formats=%lu/%lu/%lu/%lu autoExposure=%d->%d constExp=%.4f jitteredMV=%d/%d inputContentProperties=%d range=%.3f..%.3f sync=%d verified=%d",
         (unsigned long)inputWidth, (unsigned long)inputHeight,
         (unsigned long)outputWidth, (unsigned long)outputHeight,
         (unsigned long)colorFormat, (unsigned long)depthFormat,
         (unsigned long)motionFormat, (unsigned long)outputFormat,
         autoExposureBefore, autoExposureAfter, constantExposure,
         jitteredMotionVectorsSupported ? 1 : 0,
         jitteredMotionVectorsSupported ? (jitteredMotionVectors ? 1 : 0) : -1,
         propertiesEnabled, minimumScale, maximumScale,
         synchronous, verified);
}

static void ufr_metalfx_log_descriptor(id descriptor, const char* label)
{
    if (!descriptor) return;
    NSUInteger inW = ufr_metalfx_uint(descriptor, "inputWidth");
    NSUInteger inH = ufr_metalfx_uint(descriptor, "inputHeight");
    NSUInteger outW = ufr_metalfx_uint(descriptor, "outputWidth");
    NSUInteger outH = ufr_metalfx_uint(descriptor, "outputHeight");
    float minScale = ufr_metalfx_float(descriptor, "inputContentMinScale");
    float maxScale = ufr_metalfx_float(descriptor, "inputContentMaxScale");
    bool dynamic = ufr_metalfx_bool(descriptor, "isInputContentSizeUsingDynamicResolution");
    ULog("[MTLFX] %s created descriptor=%s input=%lux%lu output=%lux%lu scale=%.3f..%.3f dynamic=%d",
         label ?: "?", object_getClassName(descriptor), (unsigned long)inW, (unsigned long)inH,
         (unsigned long)outW, (unsigned long)outH, minScale, maxScale, dynamic);
}

typedef id (*UFRMetalFXNew2)(id, SEL, id, id) __attribute__((ns_returns_retained));

struct UFRMetalFXTemporalSharpenPlan {
    bool active = false;
    bool redirected = false;
    id<MTLTexture> gameOutput = nil;
    id<MTLTexture> scratch = nil;
    NSUInteger width = 0;
    NSUInteger height = 0;
    float inputScale = 1.0f;
    float strength = 0.0f;
    float saturation = 1.0f;
};

struct UFRMetalFXExposureState {
    std::mutex mutex;
    __strong id<MTLDevice> device = nil;
    __strong id<MTLTexture> texture = nil;
    float writtenValue = -1.0f;
    bool allocFailedLogged = false;
};

static UFRMetalFXExposureState& ufr_metalfx_exposure_state(void)
{
    static UFRMetalFXExposureState* const state = new UFRMetalFXExposureState();
    return *state;
}

static id<MTLTexture> ufr_metalfx_constant_exposure_texture(id<MTLDevice> device, float value)
{
    if (!device || !std::isfinite(value) || value <= 0.0f) return nil;
    UFRMetalFXExposureState& state = ufr_metalfx_exposure_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.device != device) {
        state.device = device;
        state.texture = nil;
        state.writtenValue = -1.0f;
        state.allocFailedLogged = false;
    }
    if (!state.texture) {
        MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                        width:1
                                                                                       height:1
                                                                                    mipmapped:NO];
        desc.usage = MTLTextureUsageShaderRead;
        desc.storageMode = MTLStorageModeShared;
        UFRProbeScope internal;
        state.texture = [device newTextureWithDescriptor:desc];
        if (!state.texture) {
            if (!state.allocFailedLogged) {
                state.allocFailedLogged = true;
                ULog("[MTLFX] constant exposureTexture allocation failed value=%.4f", value);
            }
            return nil;
        }
    }
    if (state.writtenValue != value) {
        const __fp16 halfVal = static_cast<__fp16>(value);
        [state.texture replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                         mipmapLevel:0
                           withBytes:&halfVal
                         bytesPerRow:sizeof(__fp16)];
        state.writtenValue = value;
        g_metalfxTemporalConstantExposureValue.store(value, std::memory_order_release);
        ULog("[MTLFX] temporal constant exposureTexture updated value=%.4f (1x1 R16Float)", value);
    }
    return state.texture;
}

static void ufr_metalfx_observe_and_adjust_temporal_inputs(id scaler, id commandBuffer, uint64_t encodeCount)
{
    if (!scaler) return;
    float mvX = ufr_metalfx_float(scaler, "motionVectorScaleX");
    float mvY = ufr_metalfx_float(scaler, "motionVectorScaleY");
    const int motionSign = cfg_observe() ? 0 : cfg_metalfx_motion_sign();
    const float motionScale = cfg_observe() ? 1.0f : cfg_metalfx_motion_scale();
    if ((motionSign != 0 || std::fabs(motionScale - 1.0f) > 1e-4f) &&
        std::isfinite(mvX) && std::isfinite(mvY)) {
        NSUInteger baseW = ufr_metalfx_uint(scaler, "inputContentWidth");
        NSUInteger baseH = ufr_metalfx_uint(scaler, "inputContentHeight");
        if (baseW == 0) baseW = ufr_metalfx_uint(scaler, "inputWidth");
        if (baseH == 0) baseH = ufr_metalfx_uint(scaler, "inputHeight");
        const float magX = (std::fabs(motionScale - 1.0f) > 1e-4f && baseW > 0)
            ? static_cast<float>(baseW) * motionScale : std::fabs(mvX);
        const float magY = (std::fabs(motionScale - 1.0f) > 1e-4f && baseH > 0)
            ? static_cast<float>(baseH) * motionScale : std::fabs(mvY);
        const float signX = motionSign == 0 ? (mvX < 0.0f ? -1.0f : 1.0f)
                                            : ((motionSign == 1 || motionSign == 2) ? -1.0f : 1.0f);
        const float signY = motionSign == 0 ? (mvY < 0.0f ? -1.0f : 1.0f)
                                            : ((motionSign == 1 || motionSign == 3) ? -1.0f : 1.0f);
        const float targetX = signX * magX;
        const float targetY = signY * magY;
        if (std::fabs(mvX - targetX) > 1e-3f) {
            ufr_metalfx_set_float(scaler, "setMotionVectorScaleX:", targetX);
            mvX = targetX;
        }
        if (std::fabs(mvY - targetY) > 1e-3f) {
            ufr_metalfx_set_float(scaler, "setMotionVectorScaleY:", targetY);
            mvY = targetY;
        }
    }
    const float constantExposure = cfg_observe() ? 0.0f : cfg_metalfx_exposure_value();
    if (constantExposure > 0.0f && ufr_metalfx_responds(scaler, "setExposureTexture:")) {
        id<MTLTexture> refTex = ufr_metalfx_obj(scaler, "colorTexture");
        if (!refTex) refTex = ufr_metalfx_obj(scaler, "outputTexture");
        id<MTLTexture> expTex = refTex ? ufr_metalfx_constant_exposure_texture(refTex.device, constantExposure) : nil;
        if (expTex) {
            ((void(*)(id, SEL, id))objc_msgSend)(scaler, sel_registerName("setExposureTexture:"), expTex);
        }
    }
    const float rawJitterX = ufr_metalfx_float(scaler, "jitterOffsetX");
    const float rawJitterY = ufr_metalfx_float(scaler, "jitterOffsetY");
    float jitterX = rawJitterX;
    float jitterY = rawJitterY;
    const int jitterSign = cfg_observe() ? 0 : cfg_metalfx_jitter_sign();
    if (jitterSign != 0 && std::isfinite(rawJitterX) && std::isfinite(rawJitterY)) {
        const float targetJX = (jitterSign == 1 || jitterSign == 3) ? -rawJitterX : rawJitterX;
        const float targetJY = (jitterSign == 2 || jitterSign == 3) ? -rawJitterY : rawJitterY;
        if (std::fabs(targetJX - rawJitterX) > 1e-6f) {
            ufr_metalfx_set_float(scaler, "setJitterOffsetX:", targetJX);
            jitterX = targetJX;
        }
        if (std::fabs(targetJY - rawJitterY) > 1e-6f) {
            ufr_metalfx_set_float(scaler, "setJitterOffsetY:", targetJY);
            jitterY = targetJY;
        }
    }
    const float preExposure = ufr_metalfx_float(scaler, "preExposure");
    const bool hasExposure = ufr_metalfx_obj(scaler, "exposureTexture") != nil;
    const bool hasReactive = ufr_metalfx_obj(scaler, "reactiveMaskTexture") != nil;
    const bool reset = ufr_metalfx_bool(scaler, "reset");
    const bool depthReversed = ufr_metalfx_bool(scaler, "isDepthReversed");

    g_metalfxTemporalLastMotionScaleX.store(mvX, std::memory_order_relaxed);
    g_metalfxTemporalLastMotionScaleY.store(mvY, std::memory_order_relaxed);
    g_metalfxTemporalLastJitterX.store(jitterX, std::memory_order_relaxed);
    g_metalfxTemporalLastJitterY.store(jitterY, std::memory_order_relaxed);
    g_metalfxTemporalLastPreExposure.store(preExposure, std::memory_order_relaxed);
    g_metalfxTemporalHasExposureTexture.store(hasExposure, std::memory_order_relaxed);
    g_metalfxTemporalHasReactiveMask.store(hasReactive, std::memory_order_relaxed);
    if (reset) g_metalfxTemporalResetCount.fetch_add(1, std::memory_order_relaxed);

    if (jitterX == 0.0f && jitterY == 0.0f) {
        const uint32_t streak = g_metalfxTemporalZeroJitterStreak.fetch_add(1, std::memory_order_relaxed) + 1;
        if (streak == 120u) {
            const uint64_t warns = g_metalfxTemporalZeroJitterWarnings.fetch_add(1, std::memory_order_relaxed) + 1;
            if (warns <= 5) {
                ULog("[MTLFX] WARNING: temporal jitter has been (0,0) for 120 consecutive frames (frame=%llu warnings=%llu)",
                     (unsigned long long)encodeCount, (unsigned long long)warns);
            }
        }
    } else if (g_metalfxTemporalZeroJitterStreak.load(std::memory_order_relaxed) != 0) {
        g_metalfxTemporalZeroJitterStreak.store(0, std::memory_order_relaxed);
    }

    if (encodeCount <= 3) {
        ULog("[MTLFX] temporal inputs frame=%llu mvScale=(%.1f,%.1f) signOverride=%d scaleOverride=%.2f jitter=(%.4f,%.4f) jitterSign=%d depthRev=%d reset=%d preExp=%.3f expTex=%d constExp=%.4f reactive=%d autoExp=%d",
             (unsigned long long)encodeCount, mvX, mvY, motionSign, motionScale, jitterX, jitterY, jitterSign,
             depthReversed, reset, preExposure, hasExposure, constantExposure, hasReactive,
             g_metalfxTemporalAutoExposureEnabled.load(std::memory_order_relaxed));
    }
    if (cfg_metalfx_temporal_probe()) {
        const bool jitteredMVEnabled =
            g_metalfxTemporalJitteredMotionVectorsEnabled.load(std::memory_order_relaxed) == 1;
        ufr_metalfx_temporal_probe_on_encode(scaler, commandBuffer, encodeCount,
                                             mvX, mvY, rawJitterX, rawJitterY, jitterX, jitterY, reset,
                                             jitterSign, motionSign, motionScale,
                                             cfg_metalfx_mip_bias_offset(), jitteredMVEnabled);
    }
}

static UFRMetalFXTemporalSharpenPlan ufr_metalfx_begin_temporal_sharpen(id scaler, id commandBuffer)
{
    UFRMetalFXTemporalSharpenPlan plan{};
    if (!scaler || !commandBuffer || cfg_observe() || ufr_runtime_stopping()) return plan;
    id<MTLTexture> gameOutput = ufr_metalfx_obj(scaler, "outputTexture");
    if (!gameOutput) return plan;

    const NSUInteger inW = ufr_metalfx_uint(scaler, "inputContentWidth");
    const NSUInteger outW = ufr_metalfx_uint(scaler, "outputWidth");
    const NSUInteger outH = ufr_metalfx_uint(scaler, "outputHeight");
    const float inputScale = (inW > 0 && outW > 0)
        ? (float)inW / (float)outW
        : cfg_metalfx_input_scale();
    const float strength = ufr_metalfx_temporal_sharpen_strength(
        g_ufrPCRuntimeSharpenMode.load(std::memory_order_acquire),
        cfg_metalfx_sharpen_override(),
        inputScale);
    const float saturation = cfg_metalfx_saturation();
    g_metalfxTemporalSharpenLastStrength.store(strength, std::memory_order_relaxed);
    g_metalfxTemporalSharpenLastSaturation.store(saturation, std::memory_order_relaxed);
    if (strength <= 0.001f && std::fabs(saturation - 1.0f) <= 0.001f) return plan;

    plan.active = true;
    plan.gameOutput = gameOutput;
    plan.width = outW > 0 ? outW : gameOutput.width;
    plan.height = outH > 0 ? outH : gameOutput.height;
    plan.inputScale = inputScale;
    plan.strength = strength;
    plan.saturation = saturation;

    if (!ufr_metalfx_responds(scaler, "setOutputTexture:")) return plan;
    const MTLTextureUsage scalerOutputUsage =
        (MTLTextureUsage)ufr_metalfx_uint(scaler, "outputTextureUsage");
    id<MTLTexture> scratch = nil;
    NSUInteger resolvedW = 0, resolvedH = 0;
    std::string error;
    {
        UFRProbeScope internal;
        if (ufr_metalfx_rcas_prepare_redirect_source(gameOutput, plan.width, plan.height,
                                                     scalerOutputUsage, &scratch,
                                                     &resolvedW, &resolvedH, &error) &&
            scratch) {
            ((void(*)(id, SEL, id))objc_msgSend)(scaler, sel_registerName("setOutputTexture:"), scratch);
            if (ufr_metalfx_obj(scaler, "outputTexture") == scratch) {
                plan.redirected = true;
                plan.scratch = scratch;
                plan.width = resolvedW;
                plan.height = resolvedH;
            } else {
                ((void(*)(id, SEL, id))objc_msgSend)(scaler, sel_registerName("setOutputTexture:"), gameOutput);
            }
        }
    }
    return plan;
}

static void ufr_metalfx_finish_temporal_sharpen(id scaler, id commandBuffer,
                                                const UFRMetalFXTemporalSharpenPlan& plan)
{
    if (!plan.active || !scaler || !commandBuffer || !plan.gameOutput) return;
    if (plan.redirected) {
        ((void(*)(id, SEL, id))objc_msgSend)(scaler, sel_registerName("setOutputTexture:"), plan.gameOutput);
    }
    id<MTLFence> fence = ufr_metalfx_obj(scaler, "fence");
    std::string error;
    bool ok = false;
    {
        UFRProbeScope internal;
        if (plan.redirected && plan.scratch) {
            ok = ufr_metalfx_rcas_encode_direct(commandBuffer, plan.scratch, plan.gameOutput,
                                                fence, plan.width, plan.height, plan.strength,
                                                &error, plan.saturation);
            if (!ok) {
                // Fail-safe: MetalFX wrote into scratch, so copy unsharpened pixels back into
                // gameOutput if RCAS dispatch could not encode.
                id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
                if (blit) {
                    if (fence) [blit waitForFence:fence];
                    [blit copyFromTexture:plan.scratch
                              sourceSlice:0
                              sourceLevel:0
                             sourceOrigin:MTLOriginMake(0, 0, 0)
                               sourceSize:MTLSizeMake(plan.width, plan.height, 1)
                                toTexture:plan.gameOutput
                         destinationSlice:0
                         destinationLevel:0
                        destinationOrigin:MTLOriginMake(0, 0, 0)];
                    if (fence) [blit updateFence:fence];
                    [blit endEncoding];
                }
            }
        } else {
            ok = ufr_metalfx_rcas_encode(commandBuffer, plan.gameOutput, fence,
                                         plan.width, plan.height, plan.strength,
                                         &error, plan.saturation);
        }
    }
    if (ok) {
        g_metalfxTemporalSharpenLastFormat.store((uint32_t)plan.gameOutput.pixelFormat,
                                                 std::memory_order_relaxed);
        if (plan.redirected)
            g_metalfxTemporalSharpenZeroCopyCalls.fetch_add(1, std::memory_order_relaxed);
        const uint64_t sharpened =
            g_metalfxTemporalSharpenCalls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (sharpened == 1) {
            ULog("[MTLFX] temporal RCAS sharpening active size=%lux%lu format=%lu scale=%.3f strength=%.2f sat=%.2f fence=%d zeroCopy=%d",
                 (unsigned long)plan.width, (unsigned long)plan.height,
                 (unsigned long)plan.gameOutput.pixelFormat,
                 plan.inputScale, plan.strength, plan.saturation, fence != nil, plan.redirected ? 1 : 0);
        }
    } else {
        const uint64_t skipped =
            g_metalfxTemporalSharpenSkipped.fetch_add(1, std::memory_order_relaxed) + 1;
        if (skipped <= 3) {
            ULog("[MTLFX] temporal RCAS sharpening skipped reason=%s format=%lu usage=%lu zeroCopy=%d",
                 error.empty() ? "unknown" : error.c_str(),
                 (unsigned long)plan.gameOutput.pixelFormat,
                 (unsigned long)plan.gameOutput.usage,
                 plan.redirected ? 1 : 0);
        }
    }
}

static bool ufr_metalfx_install_encode_probe(Class cls, const char* label, bool temporal)
{
    if (!cls) return false;
    return ufr_swizzle(cls, "encodeToCommandBuffer:", [=](IMP original, SEL sel) {
        return ^void(id object, id commandBuffer) {
            if (g_probeInternal) {
                ((void(*)(id, SEL, id))original)(object, sel, commandBuffer);
                return;
            }
            uint64_t count = temporal
                ? g_metalfxTemporalEncodeCalls.fetch_add(1, std::memory_order_relaxed) + 1
                : g_metalfxSpatialEncodeCalls.fetch_add(1, std::memory_order_relaxed) + 1;
            if (count <= 3)
                ULog("[MTLFX] %s encodeToCommandBuffer observed count=%llu",
                     label ?: "?", (unsigned long long)count);
            UFRMetalFXTemporalSharpenPlan plan{};
            if (temporal) {
                ufr_metalfx_observe_and_adjust_temporal_inputs(object, commandBuffer, count);
                plan = ufr_metalfx_begin_temporal_sharpen(object, commandBuffer);
            }
            ((void(*)(id, SEL, id))original)(object, sel, commandBuffer);
            if (temporal && plan.active)
                ufr_metalfx_finish_temporal_sharpen(object, commandBuffer, plan);
            if (temporal && cfg_metalfx_temporal_probe()) {
                id<MTLTexture> postTex = plan.active ? plan.gameOutput : ufr_metalfx_obj(object, "outputTexture");
                id<MTLTexture> preTex = (plan.active && plan.redirected && plan.scratch) ? plan.scratch : postTex;
                id<MTLFence> fence = ufr_metalfx_obj(object, "fence");
                ufr_metalfx_temporal_probe_capture_sharpness(
                    commandBuffer, preTex, postTex, fence, count,
                    plan.active ? plan.strength : 0.0f, plan.active && plan.redirected);
            }
        };
    });
}

static void ufr_metalfx_install_probe(void)
{
    if (g_metalfxProbeInstalled.load(std::memory_order_acquire)) return;
    Class temporal = NSClassFromString(@"MTLFXTemporalScalerDescriptor");
    Class spatial = NSClassFromString(@"MTLFXSpatialScalerDescriptor");
    if (!temporal && !spatial) {
        if (!g_metalfxProbeMissingLogged) {
            ULog("[MTLFX] descriptor classes not loaded yet; probe deferred");
            g_metalfxProbeMissingLogged = true;
        }
        return;
    }
    bool temporalHook = false;
    bool spatialHook = false;
    if (temporal) {
        temporalHook = ufr_swizzle(temporal, "newTemporalScalerWithDevice:", [](IMP original, SEL sel) {
            return ^id(id object, id device) __attribute__((ns_returns_retained)) {
                if (g_probeInternal) {
                    return ((UFRNew1)original)(object, sel, device);
                }
                g_metalfxTemporalFactoryCalls.fetch_add(1, std::memory_order_relaxed);
                ufr_metalfx_force_temporal_descriptor(object);
                id result = ((UFRNew1)original)(object, sel, device);
                if (result) {
                    g_metalfxTemporalCreated.fetch_add(1, std::memory_order_relaxed);
                    ufr_metalfx_log_descriptor(object, "temporal");
                    ufr_metalfx_install_encode_probe(object_getClass(result), "temporal", true);
                } else {
                    ULog("[MTLFX] temporal factory returned nil");
                }
                return result;
            };
        });
        // macOS 26/27's Metal 4 path uses the same descriptor with a
        // compiler argument.  Cover it separately so a Metal 4 scaler cannot
        // bypass the real descriptor force or the native encode evidence.
        temporalHook = ufr_swizzle(temporal, "newTemporalScalerWithDevice:compiler:", [](IMP original, SEL sel) {
            return ^id(id object, id device, id compiler) __attribute__((ns_returns_retained)) {
                g_metalfxTemporalCompilerFactoryCalls.fetch_add(1, std::memory_order_relaxed);
                ufr_metalfx_force_temporal_descriptor(object);
                id result = ((UFRMetalFXNew2)original)(object, sel, device, compiler);
                if (result) {
                    g_metalfxTemporalCreated.fetch_add(1, std::memory_order_relaxed);
                    ufr_metalfx_log_descriptor(object, "temporal-metal4");
                    ufr_metalfx_install_encode_probe(object_getClass(result), "temporal-metal4", true);
                } else {
                    ULog("[MTLFX] temporal Metal4 factory returned nil");
                }
                return result;
            };
        }) || temporalHook;
    }
    if (spatial) {
        spatialHook = ufr_swizzle(spatial, "newSpatialScalerWithDevice:", [](IMP original, SEL sel) {
            return ^id(id object, id device) __attribute__((ns_returns_retained)) {
                g_metalfxSpatialFactoryCalls.fetch_add(1, std::memory_order_relaxed);
                id result = ((UFRNew1)original)(object, sel, device);
                if (result) {
                    g_metalfxSpatialCreated.fetch_add(1, std::memory_order_relaxed);
                    ufr_metalfx_log_descriptor(object, "spatial");
                    ufr_metalfx_install_encode_probe(object_getClass(result), "spatial", false);
                } else {
                    ULog("[MTLFX] spatial factory returned nil");
                }
                return result;
            };
        });
        spatialHook = ufr_swizzle(spatial, "newSpatialScalerWithDevice:compiler:", [](IMP original, SEL sel) {
            return ^id(id object, id device, id compiler) __attribute__((ns_returns_retained)) {
                g_metalfxSpatialCompilerFactoryCalls.fetch_add(1, std::memory_order_relaxed);
                id result = ((UFRMetalFXNew2)original)(object, sel, device, compiler);
                if (result) {
                    g_metalfxSpatialCreated.fetch_add(1, std::memory_order_relaxed);
                    ufr_metalfx_log_descriptor(object, "spatial-metal4");
                    ufr_metalfx_install_encode_probe(object_getClass(result), "spatial-metal4", false);
                } else {
                    ULog("[MTLFX] spatial Metal4 factory returned nil");
                }
                return result;
            };
        }) || spatialHook;
    }
    if (temporalHook || spatialHook) {
        // Some OS releases expose the protocol's concrete class up front;
        // probe it when available.  The factory wrapper above also installs
        // the probe on the actual returned concrete class as a fallback.
        temporalHook = ufr_metalfx_install_encode_probe(
            NSClassFromString(@"MTLFXTemporalScaler"), "temporal", true) || temporalHook;
        spatialHook = ufr_metalfx_install_encode_probe(
            NSClassFromString(@"MTLFXSpatialScaler"), "spatial", false) || spatialHook;
        g_metalfxProbeInstalled.store(true, std::memory_order_release);
        ULog("[MTLFX] descriptor probe installed temporal=%d spatial=%d", temporalHook, spatialHook);
    }
}

static void ufr_metalfx_tick(void)
{
    if (!g_metalfxProbeInstalled.load(std::memory_order_acquire))
        ufr_metalfx_install_probe();
}
