// Experimental opt-in Phase 2 C++ OnePassDeferred MetalFX Temporal Graft.
// Controlled strictly by UFR_CPP_TEMPORAL_GRAFT=1 (default 0 = single atomic load,
// zero overhead, zero modification to Spatial + FG or C# RenderGraph paths).
//
// Verified 1.7.2 C++ OnePassDeferred (AA=2) pass topology:
//   - Pass [21] TAAU Resolve: 1 fullscreen triangle (draws=1, indexedDraws=0, vertices=3),
//       output C0 = inW x inH RG11B10Float (f92), depth = nil,
//       inputs: slot0 = pre-TAA HDR (f92), slot1 = Depth32Float_Stencil8 (f260),
//               slot2 = packed RGB10A2Unorm Motion (f90), slot3 = prev TAAU history (f92).
//   - Pass [23] Tonemapping + Color Grading: C0 = inW x inH RGBA8Unorm (f70, Store),
//       transient scratch D = inW x inH f260 (Clear, DontCare); reads TAAU C0.
//   - Pass [24] Final Composite + UI -> outW x outH BGRA8Unorm (f80) drawable; reads Tonemap C0.
//
// Graft flow on the SAME command buffer:
//   1. After TAAU Resolve closes: unpack f90 -> f65 RG16Float pixel MV (verified FG formula
//      2.0 * s * abs(s) * (-0.5 * W, -0.5 * H)) and encode MTLFXTemporalScaler
//      (inW x inH -> outW x outH RG11B10Float) using live HGCamera jitter (-X, -Y proven sign).
//   2. Redirect Tonemap [23] C0 (+ transient scratch depth/stencil) to outW x outH RGBA8Unorm,
//      swap its TAAU C0 input bind to our outW x outH Temporal HDR texture, and scale
//      viewport/scissor cleanly from inW x inH -> outW x outH.
//   3. Optionally apply zero-copy SDR RCAS AFTER Tonemapping + Bloom (so Bloom/ACES never
//      wash out contrast), then swap Tonemap C0 -> final outW x outH SDR in Final UI pass [24].
#pragma once

#define UFR_CPP_TEMPORAL_GRAFT_API 1

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <simd/simd.h>
#include "UFRMetalFXSharpen.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace UFRCPPTemporalGraft {

static inline const char* MVUnpackMSLSource()
{
    return R"MSL(
#include <metal_stdlib>
using namespace metal;

kernel void ufr_cpp_temporal_mv_unpack(
    texture2d<float, access::read> packed [[texture(0)]],
    texture2d<half, access::write> motion [[texture(1)]],
    constant float2& pixelScale [[buffer(0)]],
    uint2 p [[thread_position_in_grid]])
{
    if (p.x >= motion.get_width() || p.y >= motion.get_height()) return;
    float2 s = 2.0f * packed.read(p).xy - 1.0f;
    float2 pixels = 2.0f * s * abs(s) * pixelScale;
    motion.write(half4(half2(pixels), half(0.0h), half(0.0h)), p);
}
)MSL";
}

// Computes signed decode pixel scale for RGB10A2Unorm -> RG16Float pixel motion vectors.
// Verified baseline from FG (MTLFXFrameInterpolator, identical current-to-previous convention):
//   motionSign=0 -> (-0.5*W, -0.5*H) * motionScale
//   motionSign=1 -> (+0.5*W, +0.5*H) * motionScale
//   motionSign=2 -> (+0.5*W, -0.5*H) * motionScale
//   motionSign=3 -> (-0.5*W, +0.5*H) * motionScale
static inline simd_float2 ResolveMVDecodeScale(NSUInteger inW, NSUInteger inH,
                                               int motionSign, float motionScale)
{
    const float ms = (std::isfinite(motionScale) && motionScale > 0.0f) ? motionScale : 1.0f;
    const float baseX = 0.5f * static_cast<float>(inW) * ms;
    const float baseY = 0.5f * static_cast<float>(inH) * ms;
    switch (motionSign) {
        case 1: return simd_make_float2(+baseX, +baseY);
        case 2: return simd_make_float2(+baseX, -baseY);
        case 3: return simd_make_float2(-baseX, +baseY);
        default: return simd_make_float2(-baseX, -baseY);
    }
}

// Converts raw HGCamera+0x68/+0x6c Halton jitter into Apple MetalFX pixel jitterOffsetX/Y.
// Proven via Apple M4 Pro silicon fixture + live PID 76155/77676 sub-pixel LK verification:
//   raw HGCamera+0x68/+0x6c needs BOTH axes negated (-rawX, -rawY) -> jitterSign=1 (default).
//   jitterSign=0 -> (+rawX, -rawY) (matches game's original managed pass constructor)
//   jitterSign=2 -> (-rawX, +rawY)
//   jitterSign=3 -> (+rawX, +rawY)
static inline simd_float2 ResolveCameraJitter(float rawX, float rawY, int jitterSign)
{
    if (!std::isfinite(rawX) || !std::isfinite(rawY)) return simd_make_float2(0.0f, 0.0f);
    switch (jitterSign) {
        case 0: return simd_make_float2(+rawX, -rawY);
        case 2: return simd_make_float2(-rawX, +rawY);
        case 3: return simd_make_float2(+rawX, +rawY);
        default: return simd_make_float2(-rawX, -rawY);
    }
}

static inline MTLViewport ScaleViewportRect(MTLViewport vp,
                                            NSUInteger inW, NSUInteger inH,
                                            NSUInteger outW, NSUInteger outH)
{
    if (inW == 0 || inH == 0 || outW == 0 || outH == 0) return vp;
    if (inW == outW && inH == outH) return vp;
    const double sx = static_cast<double>(outW) / static_cast<double>(inW);
    const double sy = static_cast<double>(outH) / static_cast<double>(inH);
    MTLViewport out = vp;
    out.originX = std::clamp(vp.originX * sx, 0.0, static_cast<double>(outW));
    out.originY = std::clamp(vp.originY * sy, 0.0, static_cast<double>(outH));
    out.width = std::clamp(vp.width * sx, 1.0, static_cast<double>(outW) - out.originX);
    out.height = std::clamp(vp.height * sy, 1.0, static_cast<double>(outH) - out.originY);
    return out;
}

static inline MTLScissorRect ScaleScissorRect(MTLScissorRect r,
                                              NSUInteger inW, NSUInteger inH,
                                              NSUInteger outW, NSUInteger outH)
{
    if (inW == 0 || inH == 0 || outW == 0 || outH == 0) return r;
    if (inW == outW && inH == outH) return r;
    const double sx = static_cast<double>(outW) / static_cast<double>(inW);
    const double sy = static_cast<double>(outH) / static_cast<double>(inH);
    const NSUInteger x = std::min<NSUInteger>(outW - 1, static_cast<NSUInteger>(std::llround(r.x * sx)));
    const NSUInteger y = std::min<NSUInteger>(outH - 1, static_cast<NSUInteger>(std::llround(r.y * sy)));
    NSUInteger w = static_cast<NSUInteger>(std::llround(r.width * sx));
    NSUInteger h = static_cast<NSUInteger>(std::llround(r.height * sy));
    if (w == 0) w = 1;
    if (h == 0) h = 1;
    if (x + w > outW) w = outW - x;
    if (y + h > outH) h = outH - y;
    return MTLScissorRect{x, y, w, h};
}

// Clears sub-pixel Halton TAA jitter stored in columns[2].x/.y of Unity's Metal
// perspective projection matrix while leaving genuine large off-center projections untouched.
static inline void ClearSubpixelProjectionJitter(simd_float4x4& viewToClip)
{
    const float zx = viewToClip.columns[2].x;
    const float zy = viewToClip.columns[2].y;
    if (std::isfinite(zx) && std::isfinite(zy) &&
        std::fabs(zx) <= 0.005f && std::fabs(zy) <= 0.005f) {
        viewToClip.columns[2].x = 0.0f;
        viewToClip.columns[2].y = 0.0f;
    }
}

#if !defined(UFR_CPP_TEMPORAL_GRAFT_TEST_ONLY)

} // namespace UFRCPPTemporalGraft

// Lightweight ObjC handoff shim attached to CB on &g_ufr_cpp_spatial_frame_key
// ONLY when UFRCPPTemporalGraft is active and UFRCPPSpatial has not claimed the CB.
// Exposes the exact 7 ivar names & types read via Alpha::Field() in
// tools/UFRGameFrameBridge.hpp and tools/game-ui-alpha-probe.mm.
@interface UFRCPPTemporalFGShim : NSObject {
@public
    bool selected;
    bool encoded;
    bool applied;
    bool finalClosed;
    unsigned openEncoders;
    uintptr_t pendingDescriptor;
    __strong id<MTLTexture> output;
}
@end
@implementation UFRCPPTemporalFGShim
@end

namespace UFRCPPTemporalGraft {

static constexpr size_t kWorkRingSize = 3;
static constexpr size_t kLeaseRingSize = 6;

struct EncoderState {
    uintptr_t cbPtr = 0;
    __weak id<MTLCommandBuffer> cb = nil;
    bool isTaauCandidate = false;
    bool taauDrawSuppressed = false;
    bool isTonemapRedirected = false;
    bool isFinalPass = false;
    bool countedOpen = false;
    uintptr_t color0Ptr = 0;
    NSUInteger inW = 0, inH = 0;
    NSUInteger outW = 0, outH = 0;
    __strong id<MTLTexture> taauOutput = nil;
    __strong id<MTLTexture> slotTex[4] = {nil, nil, nil, nil};
};

struct AuxEncoderState {
    uintptr_t cbPtr = 0;
    bool isCompute = false;
};

struct CBState {
    bool hasTemporalHDR = false;
    bool pendingTonemapEnc = false;
    bool hasTonemappedNative = false;
    bool swappedComputeTaau = false;
    bool swappedTaauInput = false;
    bool swappedFinalOutput = false;
    bool finalClosed = false;
    bool mvMatchesFGFormula = false;
    unsigned openEncoders = 0;
    size_t workSlot = 0;
    size_t leaseSlot = 0;
    NSUInteger inW = 0, inH = 0;
    NSUInteger outW = 0, outH = 0;
    uintptr_t taauOutputPtr = 0;
    uintptr_t prevTaauOutputPtr = 0;
    uintptr_t origTonemapPtr = 0;
    __strong id<MTLTexture> preTaauColor = nil;
    __strong id<MTLTexture> mvRG16F = nil;
    __strong id<MTLTexture> temporalHDR = nil;
    __strong id<MTLTexture> finalNativeSDR = nil;
    __strong UFRCPPTemporalFGShim* fgShim = nil;
    std::shared_ptr<std::atomic<uint32_t>> leaseRef;
};

struct State {
    std::atomic<bool> configured{false};
    std::atomic<bool> active{false};
    std::atomic<bool> failed{false};
    std::atomic<bool> linkScalerEnabled{true};
    std::atomic<bool> zeroCopyFGEnabled{true};
    std::atomic<bool> elideTaauStoreEnabled{true};
    std::atomic<bool> fastHooksEnabled{false};
    std::atomic<const void*> fgShimKey{nullptr};
    std::atomic<uint64_t> scalerGenAtomic{0};
    std::atomic<uintptr_t> atomicSuppressed0{0};
    std::atomic<uintptr_t> atomicSuppressed1{0};
    std::atomic<uintptr_t> atomicActiveTaau0{0};
    std::atomic<uintptr_t> atomicActiveTaau1{0};
    std::atomic<uint32_t> trackedTaauCount{0};
    std::atomic<uint32_t> trackedTonemapCount{0};

    std::atomic<int> sharpenMode{0};
    std::atomic<float> sharpenOverride{-1.0f};
    std::atomic<float> saturation{1.0f};
    std::atomic<int> motionSign{0};
    std::atomic<float> motionScale{1.0f};
    std::atomic<int> jitterSign{1};
    std::atomic<uint32_t> targetOutW{0};
    std::atomic<uint32_t> targetOutH{0};
    std::atomic<float> rawJitterX{0.0f};
    std::atomic<float> rawJitterY{0.0f};
    std::atomic<bool> hasLiveJitter{false};

    std::mutex mutex;
    bool creatingResources = false;
    __strong id<MTLDevice> device = nil;
    __strong id<MTLComputePipelineState> mvUnpackPSO = nil;
    __strong id scaler = nil;
    NSUInteger scalerInW = 0, scalerInH = 0;
    NSUInteger scalerOutW = 0, scalerOutH = 0;
    __strong id<MTLTexture> mvRG16F[kLeaseRingSize] = {};
    __strong id<MTLTexture> temporalHDR[kWorkRingSize] = {};
    __strong id<MTLTexture> tonemapNative[kLeaseRingSize] = {};
    __strong id<MTLTexture> postRcasNative[kLeaseRingSize] = {};
    __strong id<MTLTexture> scratchDepth[kWorkRingSize] = {};
    std::shared_ptr<std::atomic<uint32_t>> slotLeaseRef[kLeaseRingSize] = {};

    uintptr_t suppressedTaauPtrs[2] = {0, 0};
    __strong id<MTLTexture> lastValidPreTaau = nil;
    __strong id<MTLTexture> lastTemporalHDR = nil;

    size_t workCursor = 0;
    size_t leaseCursor = 0;
    bool forceNextReset = true;
    double lastEncodeSeconds = -1000.0;
    uint64_t encodedFrames = 0;
    uint64_t taauDrawsSuppressed = 0;
    uint64_t taauStoresElided = 0;
    uint64_t computeTaauSwaps = 0;
    uint64_t computeTaauBinds = 0;
    uint64_t prevTaauComputeSwaps = 0;
    uint64_t earlyComputeTaauSwaps = 0;
    uint64_t otherRenderTaauSwaps = 0;
    uint64_t blitTaauSwaps = 0;
    uint64_t tonemapUpgraded = 0;
    uint64_t taauInputSwaps = 0;
    uint64_t finalOutputSwaps = 0;
    uint64_t rcasEncoded = 0;
    uint64_t fgShimPublished = 0;
    uint64_t fgZeroCopyColorLeases = 0;
    uint64_t fgSharedMotionLeases = 0;
    uint64_t resetCount = 0;
    uint64_t scalerRebuilds = 0;
    std::string lastError;

    std::unordered_map<uintptr_t, CBState> cbs;
    std::unordered_map<uintptr_t, EncoderState> encoders;
    std::unordered_map<uintptr_t, AuxEncoderState> auxEncoders;
};

static inline State& GetState()
{
    static State* const s = new State();
    return *s;
}

static inline void Configure(bool enabled, int motionSign, float motionScale,
                             int jitterSign, float sharpenOverride, float saturation,
                             bool linkScaler = true, bool zeroCopyFG = true, bool elideTaauStore = true)
{
    auto& st = GetState();
    st.configured.store(enabled, std::memory_order_release);
    st.motionSign.store(motionSign, std::memory_order_relaxed);
    st.motionScale.store(motionScale, std::memory_order_relaxed);
    st.jitterSign.store(jitterSign, std::memory_order_relaxed);
    st.sharpenOverride.store(sharpenOverride, std::memory_order_relaxed);
    st.saturation.store(saturation, std::memory_order_relaxed);
    st.linkScalerEnabled.store(linkScaler, std::memory_order_relaxed);
    st.zeroCopyFGEnabled.store(zeroCopyFG, std::memory_order_relaxed);
    st.elideTaauStoreEnabled.store(elideTaauStore, std::memory_order_relaxed);
}

static inline void UpdateRuntimeState(int metalfxMode, int sharpenMode,
                                      uint32_t screenW, uint32_t screenH)
{
    auto& st = GetState();
    if (!st.configured.load(std::memory_order_relaxed)) return;
    const bool wantActive = (metalfxMode == 2) && !st.failed.load(std::memory_order_relaxed);
    const bool wasActive = st.active.exchange(wantActive, std::memory_order_acq_rel);
    st.sharpenMode.store(sharpenMode, std::memory_order_relaxed);
    if (screenW >= 640 && screenH >= 360) {
        st.targetOutW.store(screenW, std::memory_order_relaxed);
        st.targetOutH.store(screenH, std::memory_order_relaxed);
    }
    if (wantActive != wasActive) {
        std::lock_guard<std::mutex> lock(st.mutex);
        if (wantActive) st.forceNextReset = true;
        st.suppressedTaauPtrs[0] = 0;
        st.suppressedTaauPtrs[1] = 0;
        st.atomicSuppressed0.store(0, std::memory_order_release);
        st.atomicSuppressed1.store(0, std::memory_order_release);
        st.atomicActiveTaau0.store(0, std::memory_order_release);
        st.atomicActiveTaau1.store(0, std::memory_order_release);
        st.lastValidPreTaau = nil;
        st.lastTemporalHDR = nil;
    }
}

static inline void SetFastHooksEnabled(bool enabled)
{
    GetState().fastHooksEnabled.store(enabled, std::memory_order_release);
}

static inline bool FastHooksEnabled()
{
    return GetState().fastHooksEnabled.load(std::memory_order_relaxed);
}

static thread_local uintptr_t t_lastUntrackedRenderEnc = 0;

static inline void UpdateCameraJitter(float rawX, float rawY)
{
    auto& st = GetState();
    if (!st.configured.load(std::memory_order_relaxed)) return;
    if (std::isfinite(rawX) && std::isfinite(rawY) &&
        std::fabs(rawX) <= 1.0f && std::fabs(rawY) <= 1.0f) {
        st.rawJitterX.store(rawX, std::memory_order_relaxed);
        st.rawJitterY.store(rawY, std::memory_order_relaxed);
        st.hasLiveJitter.store(true, std::memory_order_release);
    }
}

static inline bool Configured()
{
    return GetState().configured.load(std::memory_order_relaxed);
}

static inline bool Active()
{
    auto& st = GetState();
    return st.active.load(std::memory_order_relaxed) &&
           !st.failed.load(std::memory_order_relaxed);
}

static inline void SetFGShimKey(const void* key)
{
    GetState().fgShimKey.store(key, std::memory_order_release);
}

static inline bool LinkScalerEnabled()
{
    return GetState().linkScalerEnabled.load(std::memory_order_relaxed);
}

static inline bool ZeroCopyFGEnabled()
{
    return GetState().zeroCopyFGEnabled.load(std::memory_order_relaxed);
}

static inline uint64_t ScalerGeneration()
{
    return GetState().scalerGenAtomic.load(std::memory_order_acquire);
}

static inline id CopyScalerForFG(NSUInteger inW, NSUInteger inH,
                                 NSUInteger outW, NSUInteger outH,
                                 uint64_t* outGeneration)
{
    if (outGeneration) *outGeneration = 0;
    if (!Active() || !LinkScalerEnabled()) return nil;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (!st.scaler || st.scalerInW != inW || st.scalerInH != inH ||
        st.scalerOutW != outW || st.scalerOutH != outH) {
        return nil;
    }
    if (outGeneration) *outGeneration = st.scalerRebuilds;
    return st.scaler;
}

static inline void TryLeaseForFG(id cb, id<MTLTexture> colorTex,
                                 std::shared_ptr<void>* outColorLease,
                                 id<MTLTexture>* outMotionTex,
                                 std::shared_ptr<void>* outMotionLease)
{
    if (outColorLease) outColorLease->reset();
    if (outMotionTex) *outMotionTex = nil;
    if (outMotionLease) outMotionLease->reset();
    if (!Active() || !ZeroCopyFGEnabled() || !cb || !colorTex) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.cbs.find(cbPtr);
    if (it == st.cbs.end()) return;
    CBState& cbs = it->second;
    if (!cbs.hasTonemappedNative || !cbs.leaseRef || cbs.finalNativeSDR != colorTex) return;

    struct SlotLeaseHolder {
        __strong id<MTLTexture> tex;
        std::shared_ptr<std::atomic<uint32_t>> ref;
        ~SlotLeaseHolder() {
            tex = nil;
            if (ref) ref->fetch_sub(1, std::memory_order_release);
        }
    };

    if (outColorLease) {
        cbs.leaseRef->fetch_add(1, std::memory_order_acq_rel);
        auto holder = std::make_shared<SlotLeaseHolder>();
        holder->tex = colorTex;
        holder->ref = cbs.leaseRef;
        *outColorLease = std::static_pointer_cast<void>(holder);
        ++st.fgZeroCopyColorLeases;
    }
    if (outMotionTex && outMotionLease && cbs.mvRG16F && cbs.mvMatchesFGFormula) {
        cbs.leaseRef->fetch_add(1, std::memory_order_acq_rel);
        auto holder = std::make_shared<SlotLeaseHolder>();
        holder->tex = cbs.mvRG16F;
        holder->ref = cbs.leaseRef;
        *outMotionTex = cbs.mvRG16F;
        *outMotionLease = std::static_pointer_cast<void>(holder);
        ++st.fgSharedMotionLeases;
    }
}

struct BuiltResources {
    __strong id<MTLDevice> device = nil;
    __strong id<MTLComputePipelineState> mvUnpackPSO = nil;
    __strong id scaler = nil;
    __strong id<MTLTexture> mvRG16F[kLeaseRingSize] = {};
    __strong id<MTLTexture> temporalHDR[kWorkRingSize] = {};
    __strong id<MTLTexture> tonemapNative[kLeaseRingSize] = {};
    __strong id<MTLTexture> postRcasNative[kLeaseRingSize] = {};
    __strong id<MTLTexture> scratchDepth[kWorkRingSize] = {};
    std::string error;
};

// Builds MetalFX Temporal scaler & ring textures WITHOUT holding st.mutex!
// MetalFX internally dispatches MPSGraph prewarm command buffers on GCD worker
// threads whose [cb commit] re-enters our Metal hooks; holding st.mutex here
// would deadlock those workers.
static inline bool BuildResourcesUnlocked(id<MTLDevice> device,
                                          id<MTLComputePipelineState> existingPSO,
                                          NSUInteger inW, NSUInteger inH,
                                          NSUInteger outW, NSUInteger outH,
                                          BuiltResources& out)
{
    out.device = device;
    if (!device || inW < 64 || inH < 64 || outW < inW || outH < inH) {
        out.error = "invalid-geometry-or-device";
        return false;
    }
    out.mvUnpackPSO = existingPSO;
    if (!out.mvUnpackPSO) {
        NSError* err = nil;
        NSString* src = [NSString stringWithUTF8String:MVUnpackMSLSource()];
        id<MTLLibrary> lib = [device newLibraryWithSource:src options:nil error:&err];
        id<MTLFunction> fn = lib ? [lib newFunctionWithName:@"ufr_cpp_temporal_mv_unpack"] : nil;
        if (!fn) {
            out.error = err ? err.localizedDescription.UTF8String : "mv-unpack-library-failed";
            return false;
        }
        out.mvUnpackPSO = [device newComputePipelineStateWithFunction:fn error:&err];
        if (!out.mvUnpackPSO) {
            out.error = err ? err.localizedDescription.UTF8String : "mv-unpack-pso-failed";
            return false;
        }
    }

    if (@available(macCatalyst 16.0, macOS 13.0, *)) {
        if (![MTLFXTemporalScalerDescriptor supportsDevice:device]) {
            out.error = "device-unsupported-metalfx-temporal";
            return false;
        }
        MTLFXTemporalScalerDescriptor* desc = [MTLFXTemporalScalerDescriptor new];
        desc.colorTextureFormat = MTLPixelFormatRG11B10Float;
        desc.depthTextureFormat = MTLPixelFormatDepth32Float_Stencil8;
        desc.motionTextureFormat = MTLPixelFormatRG16Float;
        desc.outputTextureFormat = MTLPixelFormatRG11B10Float;
        desc.inputWidth = inW;
        desc.inputHeight = inH;
        desc.outputWidth = outW;
        desc.outputHeight = outH;
        desc.autoExposureEnabled = YES;
        desc.requiresSynchronousInitialization = YES;
        id<MTLFXTemporalScaler> scaler = [desc newTemporalScalerWithDevice:device];
        if (!scaler) {
            out.error = "metalfx-temporal-scaler-factory-nil";
            return false;
        }

        auto allocTex = [&](MTLPixelFormat fmt, NSUInteger w, NSUInteger h, MTLTextureUsage usage, NSString* label) -> id<MTLTexture> {
            MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:w height:h mipmapped:NO];
            td.storageMode = MTLStorageModePrivate;
            td.usage = usage;
            td.allowGPUOptimizedContents = YES;
            id<MTLTexture> t = [device newTextureWithDescriptor:td];
            if (t) t.label = label;
            return t;
        };

        const MTLTextureUsage mvUsage = scaler.motionTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        const MTLTextureUsage hdrUsage = scaler.outputTextureUsage | MTLTextureUsageShaderRead;
        // tonemapNative is ONLY written as RenderTarget (Pass [23]) and read by RCAS/UI (ShaderRead).
        // Omitting ShaderWrite enables Apple Silicon lossless texture compression (+0.25 MB metadata,
        // verified -0.287 ms faster on M4 Pro 3024x1898 Render->Compute->Copy microbenchmark).
        const MTLTextureUsage sdrUsage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;

        for (size_t i = 0; i < kWorkRingSize; ++i) {
            out.temporalHDR[i] = allocTex(MTLPixelFormatRG11B10Float, outW, outH, hdrUsage, @"UFR CPP Temporal HDR Out");
            out.scratchDepth[i] = allocTex(MTLPixelFormatDepth32Float_Stencil8, outW, outH, MTLTextureUsageRenderTarget, @"UFR CPP Temporal Native Scratch Depth");
            if (!out.temporalHDR[i] || !out.scratchDepth[i]) {
                out.error = "work-ring-texture-allocation-failed";
                return false;
            }
        }
        for (size_t i = 0; i < kLeaseRingSize; ++i) {
            out.mvRG16F[i] = allocTex(MTLPixelFormatRG16Float, inW, inH, mvUsage, @"UFR CPP Temporal MV RG16F");
            out.tonemapNative[i] = allocTex(MTLPixelFormatRGBA8Unorm, outW, outH, sdrUsage, @"UFR CPP Temporal Native Tonemap");
            // Fragment RCAS writes postRcasNative via RenderTarget (no ShaderWrite!) so Apple Silicon
            // lossless texture compression stays active across Pass [24] and FG current+prev reads.
            out.postRcasNative[i] = allocTex(MTLPixelFormatRGBA8Unorm, outW, outH, sdrUsage, @"UFR CPP Temporal Post-Tonemap RCAS");
            if (!out.mvRG16F[i] || !out.tonemapNative[i] || !out.postRcasNative[i]) {
                out.error = "lease-ring-texture-allocation-failed";
                return false;
            }
        }
        out.scaler = scaler;
        return true;
    }
    out.error = "os-unsupported-metalfx-temporal";
    return false;
}

static inline bool EnsureResources(State& st, std::unique_lock<std::mutex>& lock,
                                   id<MTLDevice> device,
                                   NSUInteger inW, NSUInteger inH,
                                   NSUInteger outW, NSUInteger outH)
{
    if (st.device == device && st.mvUnpackPSO && st.scaler &&
        st.scalerInW == inW && st.scalerInH == inH &&
        st.scalerOutW == outW && st.scalerOutH == outH) {
        return true;
    }
    if (st.creatingResources) return false;
    st.creatingResources = true;
    id<MTLComputePipelineState> existingPSO = (st.device == device) ? st.mvUnpackPSO : nil;
    lock.unlock();

    BuiltResources built{};
    bool ok = false;
    {
        UFRProbeScope internal;
        ok = BuildResourcesUnlocked(device, existingPSO, inW, inH, outW, outH, built);
    }

    lock.lock();
    st.creatingResources = false;
    if (!ok) {
        st.lastError = built.error;
        return false;
    }
    st.device = built.device;
    st.mvUnpackPSO = built.mvUnpackPSO;
    st.scaler = built.scaler;
    for (size_t i = 0; i < kWorkRingSize; ++i) {
        st.temporalHDR[i] = built.temporalHDR[i];
        st.scratchDepth[i] = built.scratchDepth[i];
    }
    for (size_t i = 0; i < kLeaseRingSize; ++i) {
        st.mvRG16F[i] = built.mvRG16F[i];
        st.tonemapNative[i] = built.tonemapNative[i];
        st.postRcasNative[i] = built.postRcasNative[i];
        st.slotLeaseRef[i] = std::make_shared<std::atomic<uint32_t>>(0);
    }
    st.scalerInW = inW;
    st.scalerInH = inH;
    st.scalerOutW = outW;
    st.scalerOutH = outH;
    st.suppressedTaauPtrs[0] = 0;
    st.suppressedTaauPtrs[1] = 0;
    st.atomicSuppressed0.store(0, std::memory_order_release);
    st.atomicSuppressed1.store(0, std::memory_order_release);
    st.atomicActiveTaau0.store(0, std::memory_order_release);
    st.atomicActiveTaau1.store(0, std::memory_order_release);
    st.lastValidPreTaau = nil;
    st.lastTemporalHDR = nil;
    st.forceNextReset = true;
    ++st.scalerRebuilds;
    st.scalerGenAtomic.store(st.scalerRebuilds, std::memory_order_release);
    ULog("[CPP-TEMPORAL-GRAFT] scaler built %lux%lu -> %lux%lu (rebuilds=%llu)",
         (unsigned long)inW, (unsigned long)inH,
         (unsigned long)outW, (unsigned long)outH,
         (unsigned long long)st.scalerRebuilds);
    return true;
}

static inline void WriteStatusLocked(const State& st)
{
    NSDictionary* status = @{
        @"schema": @"ufr-cpp-temporal-graft-v1",
        @"pid": @(getpid()),
        @"configured": @(st.configured.load(std::memory_order_relaxed)),
        @"active": @(st.active.load(std::memory_order_relaxed)),
        @"failed": @(st.failed.load(std::memory_order_relaxed)),
        @"lastError": [NSString stringWithUTF8String:st.lastError.c_str()],
        @"inputSize": @[@(st.scalerInW), @(st.scalerInH)],
        @"outputSize": @[@(st.scalerOutW), @(st.scalerOutH)],
        @"hasLiveJitter": @(st.hasLiveJitter.load(std::memory_order_relaxed)),
        @"rawJitter": @[@(st.rawJitterX.load(std::memory_order_relaxed)),
                        @(st.rawJitterY.load(std::memory_order_relaxed))],
        @"jitterSign": @(st.jitterSign.load(std::memory_order_relaxed)),
        @"motionSign": @(st.motionSign.load(std::memory_order_relaxed)),
        @"motionScale": @(st.motionScale.load(std::memory_order_relaxed)),
        @"encodedFrames": @(st.encodedFrames),
        @"taauDrawsSuppressed": @(st.taauDrawsSuppressed),
        @"taauStoresElided": @(st.taauStoresElided),
        @"computeTaauSwaps": @(st.computeTaauSwaps),
        @"computeTaauBinds": @(st.computeTaauBinds),
        @"prevTaauComputeSwaps": @(st.prevTaauComputeSwaps),
        @"earlyComputeTaauSwaps": @(st.earlyComputeTaauSwaps),
        @"otherRenderTaauSwaps": @(st.otherRenderTaauSwaps),
        @"blitTaauSwaps": @(st.blitTaauSwaps),
        @"tonemapUpgraded": @(st.tonemapUpgraded),
        @"taauInputSwaps": @(st.taauInputSwaps),
        @"finalOutputSwaps": @(st.finalOutputSwaps),
        @"rcasEncoded": @(st.rcasEncoded),
        @"fgShimPublished": @(st.fgShimPublished),
        @"fgZeroCopyColorLeases": @(st.fgZeroCopyColorLeases),
        @"fgSharedMotionLeases": @(st.fgSharedMotionLeases),
        @"linkScalerEnabled": @(st.linkScalerEnabled.load(std::memory_order_relaxed)),
        @"zeroCopyFGEnabled": @(st.zeroCopyFGEnabled.load(std::memory_order_relaxed)),
        @"elideTaauStoreEnabled": @(st.elideTaauStoreEnabled.load(std::memory_order_relaxed)),
        @"resetCount": @(st.resetCount),
        @"scalerRebuilds": @(st.scalerRebuilds),
    };
    NSError* err = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:status
                                                   options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                     error:&err];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-cpp-temporal-graft.status.json"];
    (void)[data writeToFile:path options:NSDataWritingAtomic error:&err];
}

static char g_ufr_temporal_drawable_key;

static inline void NoteDrawable(id drawable)
{
    if (FastHooksEnabled() ? !Active() : !Configured()) return;
    if (!drawable || ![drawable respondsToSelector:@selector(texture)]) return;
    id<MTLTexture> tex = ((id<MTLTexture>(*)(id, SEL))objc_msgSend)(drawable, @selector(texture));
    if (!tex) return;
    objc_setAssociatedObject(tex, &g_ufr_temporal_drawable_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// Publishes the FG/UI-alpha handoff shim onto `cb` right before UFRGameFrameBridgeV1::Before()
// when this CB has produced native-res finalNativeSDR and is opening the real final drawable pass.
// Requires the target texture to carry our nextDrawable marker (matching UFRCPPSpatial's drawable
// gate) so intermediate offscreen BGRA8Unorm menu/overlay passes never hijack the FG shim.
static inline void BeforeFinalBridge(id cb, MTLRenderPassDescriptor* desc)
{
    if (!Active() || !cb || !desc) return;
    if (((id<MTLCommandBuffer>)cb).status != MTLCommandBufferStatusNotEnqueued) return;
    auto& st = GetState();
    const void* key = st.fgShimKey.load(std::memory_order_acquire);
    if (!key) return;
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.cbs.find(cbPtr);
    if (it == st.cbs.end()) return;
    CBState& cbs = it->second;
    if (!cbs.hasTonemappedNative || !cbs.finalNativeSDR || cbs.openEncoders != 0 || cbs.fgShim) return;
    MTLRenderPassColorAttachmentDescriptor* c0 = desc.colorAttachments[0];
    if (!c0 || !c0.texture || c0.storeAction != MTLStoreActionStore ||
        c0.level || c0.slice || c0.depthPlane || c0.resolveTexture) return;
    for (NSUInteger i = 1; i < 8; ++i) {
        if (desc.colorAttachments[i] && (desc.colorAttachments[i].texture || desc.colorAttachments[i].resolveTexture))
            return;
    }
    id<MTLTexture> target = c0.texture;
    if (target.pixelFormat != MTLPixelFormatBGRA8Unorm ||
        target.width != cbs.outW || target.height != cbs.outH) {
        return;
    }
    if (!objc_getAssociatedObject(target, &g_ufr_temporal_drawable_key)) return;
    if (objc_getAssociatedObject(cb, key) != nil) return;

    UFRCPPTemporalFGShim* shim = [UFRCPPTemporalFGShim new];
    shim->selected = true;
    shim->encoded = true;
    shim->applied = cbs.swappedFinalOutput;
    shim->finalClosed = false;
    shim->openEncoders = 0;
    shim->pendingDescriptor = reinterpret_cast<uintptr_t>((__bridge void*)desc);
    shim->output = cbs.finalNativeSDR;
    objc_setAssociatedObject(cb, key, shim, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    cbs.fgShim = shim;
    ++st.fgShimPublished;
}

static inline void AuxBegin(id cb, id encoder, bool isCompute)
{
    if (!Active() || !cb || !encoder) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto cbIt = st.cbs.find(cbPtr);
    if (cbIt == st.cbs.end()) return;
    ++cbIt->second.openEncoders;
    if (cbIt->second.fgShim) cbIt->second.fgShim->openEncoders = cbIt->second.openEncoders;
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    st.auxEncoders[encPtr] = AuxEncoderState{cbPtr, isCompute};
}

static inline void AuxEnd(id encoder)
{
    if (!Active() || !encoder) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto it = st.auxEncoders.find(encPtr);
    if (it == st.auxEncoders.end()) return;
    const uintptr_t cbPtr = it->second.cbPtr;
    st.auxEncoders.erase(it);
    auto cbIt = st.cbs.find(cbPtr);
    if (cbIt != st.cbs.end() && cbIt->second.openEncoders > 0) {
        --cbIt->second.openEncoders;
        if (cbIt->second.fgShim) cbIt->second.fgShim->openEncoders = cbIt->second.openEncoders;
    }
}

static inline bool IsSuppressedTaauPtrLocked(const State& st, uintptr_t texPtr)
{
    return texPtr != 0 &&
           (texPtr == st.suppressedTaauPtrs[0] || texPtr == st.suppressedTaauPtrs[1]);
}

// Redirects ALL Compute reads of suppressed native TAAU ping-pong textures
// (both Pass [22] Bloom/Auto-Exposure AND earlier/cross-frame compute passes before Pass [21])
// to the valid inW x inH RG11B10Float preTaauColor texture.
static inline id<MTLTexture> FilterComputeTexture(id encoder, id<MTLTexture> tex)
{
    if (!Active() || !encoder || !tex) return tex;
    auto& st = GetState();
    const uintptr_t texPtr = reinterpret_cast<uintptr_t>((__bridge void*)tex);
    if (st.fastHooksEnabled.load(std::memory_order_relaxed)) {
        if (texPtr != st.atomicSuppressed0.load(std::memory_order_acquire) &&
            texPtr != st.atomicSuppressed1.load(std::memory_order_acquire) &&
            texPtr != st.atomicActiveTaau0.load(std::memory_order_acquire) &&
            texPtr != st.atomicActiveTaau1.load(std::memory_order_acquire)) {
            return tex;
        }
    }
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto encIt = st.auxEncoders.find(encPtr);
    if (encIt != st.auxEncoders.end() && encIt->second.isCompute) {
        auto cbIt = st.cbs.find(encIt->second.cbPtr);
        if (cbIt != st.cbs.end()) {
            CBState& cbs = cbIt->second;
            if (cbs.hasTemporalHDR && cbs.preTaauColor && cbs.preTaauColor != tex) {
                if (texPtr == cbs.taauOutputPtr) {
                    cbs.swappedComputeTaau = true;
                    ++st.computeTaauBinds;
                    return cbs.preTaauColor;
                }
                if (texPtr == cbs.prevTaauOutputPtr) {
                    cbs.swappedComputeTaau = true;
                    ++st.prevTaauComputeSwaps;
                    return cbs.preTaauColor;
                }
            }
        }
    }
    if (IsSuppressedTaauPtrLocked(st, texPtr) && st.lastValidPreTaau && st.lastValidPreTaau != tex &&
        tex.pixelFormat == MTLPixelFormatRG11B10Float &&
        tex.width == st.lastValidPreTaau.width && tex.height == st.lastValidPreTaau.height) {
        ++st.earlyComputeTaauSwaps;
        return st.lastValidPreTaau;
    }
    return tex;
}

static inline id<MTLTexture> FilterBlitSourceTexture(id encoder, id<MTLTexture> srcTex)
{
    if (!Active() || !encoder || !srcTex) return srcTex;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t texPtr = reinterpret_cast<uintptr_t>((__bridge void*)srcTex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto encIt = st.auxEncoders.find(encPtr);
    if (encIt != st.auxEncoders.end()) {
        auto cbIt = st.cbs.find(encIt->second.cbPtr);
        if (cbIt != st.cbs.end()) {
            CBState& cbs = cbIt->second;
            if (cbs.hasTemporalHDR && cbs.preTaauColor && cbs.preTaauColor != srcTex &&
                (texPtr == cbs.taauOutputPtr || texPtr == cbs.prevTaauOutputPtr)) {
                ++st.blitTaauSwaps;
                return cbs.preTaauColor;
            }
        }
    }
    if (IsSuppressedTaauPtrLocked(st, texPtr) && st.lastValidPreTaau && st.lastValidPreTaau != srcTex &&
        srcTex.pixelFormat == MTLPixelFormatRG11B10Float &&
        srcTex.width == st.lastValidPreTaau.width && srcTex.height == st.lastValidPreTaau.height) {
        ++st.blitTaauSwaps;
        return st.lastValidPreTaau;
    }
    return srcTex;
}

static inline bool FilterComputeTextures(id encoder,
                                         const id<MTLTexture> __unsafe_unretained* textures,
                                         NSRange range,
                                         id<MTLTexture> __unsafe_unretained* scratch,
                                         size_t scratchCap)
{
    if (!Active() || !encoder || !textures || range.length == 0) return false;
    bool changed = false;
    const NSUInteger n = range.length;
    for (NSUInteger i = 0; i < n; ++i) {
        id<MTLTexture> orig = textures[i];
        id<MTLTexture> filtered = orig ? FilterComputeTexture(encoder, orig) : nil;
        if (filtered != orig) changed = true;
        if (i < scratchCap) scratch[i] = filtered;
    }
    if (!changed || n > scratchCap) return false;
    return true;
}

// Suppresses the redundant native C++ TAAU fullscreen triangle draw in Pass [21]
// once all 4 exact TAAU inputs (f92, f260, f90, f92 at inW x inH) are verified
// AND the MetalFX Temporal scaler is already initialized for this exact geometry.
static inline bool ShouldSuppressDraw(id encoder, NSUInteger vertexStart, NSUInteger vertexCount)
{
    if (!Active() || !encoder || vertexStart != 0 || vertexCount != 3) return false;
    auto& st = GetState();
    if (st.fastHooksEnabled.load(std::memory_order_relaxed) &&
        st.trackedTaauCount.load(std::memory_order_acquire) == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto encIt = st.encoders.find(encPtr);
    if (encIt == st.encoders.end()) return false;
    EncoderState& es = encIt->second;
    if (!es.isTaauCandidate || es.taauDrawSuppressed) return false;
    if (!st.scaler || !st.mvUnpackPSO ||
        st.scalerInW != es.inW || st.scalerInH != es.inH ||
        st.scalerOutW != es.outW || st.scalerOutH != es.outH) {
        return false;
    }
    id<MTLTexture> tColor = es.slotTex[0];
    id<MTLTexture> tDepth = es.slotTex[1];
    id<MTLTexture> tMotion = es.slotTex[2];
    id<MTLTexture> tHistory = es.slotTex[3];
    if (!tColor || !tDepth || !tMotion || !tHistory || tColor == es.taauOutput) return false;
    if (tColor.pixelFormat != MTLPixelFormatRG11B10Float ||
        tDepth.pixelFormat != MTLPixelFormatDepth32Float_Stencil8 ||
        tMotion.pixelFormat != MTLPixelFormatRGB10A2Unorm ||
        tHistory.pixelFormat != MTLPixelFormatRG11B10Float) return false;
    if (tColor.width != es.inW || tColor.height != es.inH ||
        tDepth.width != es.inW || tDepth.height != es.inH ||
        tMotion.width != es.inW || tMotion.height != es.inH ||
        tHistory.width != es.inW || tHistory.height != es.inH) return false;

    // Warm newly allocated or post-reset/post-load TAAU ping-pong textures once (e.g. after
    // scene load or Spatial->Temporal toggle) so both ping-pong pointers are registered and
    // never hold uninitialized all-zero black pixels before suppression kicks in.
    const double now = since_start();
    if (st.forceNextReset || (now - st.lastEncodeSeconds) > 0.5) {
        st.suppressedTaauPtrs[0] = 0;
        st.suppressedTaauPtrs[1] = 0;
        st.atomicSuppressed0.store(0, std::memory_order_release);
        st.atomicSuppressed1.store(0, std::memory_order_release);
        return false;
    }
    const uintptr_t outPtr = reinterpret_cast<uintptr_t>((__bridge void*)es.taauOutput);
    const uintptr_t histPtr = reinterpret_cast<uintptr_t>((__bridge void*)tHistory);
    const bool knownOut = IsSuppressedTaauPtrLocked(st, outPtr);
    const bool knownHist = IsSuppressedTaauPtrLocked(st, histPtr);
    if (!knownOut || !knownHist || !st.lastValidPreTaau) {
        return false;
    }

    es.taauDrawSuppressed = true;
    ++st.taauDrawsSuppressed;
    return true;
}

// Stage 1b & Stage 2: Called BEFORE renderCommandEncoderWithDescriptor: creates a pass.
//   - Stage 1b (optional TBDR tile-flush elision): if desc is Pass [21] targeting an already-warmed
//     and fully-redirected TAAU ping-pong texture, changes storeAction Store -> DontCare so the
//     empty pass flushes 0 bytes to DRAM.
//   - Stage 2: if this CB already produced temporalHDR and desc matches Tonemap [23], redirects
//     C0 (+ transient scratch depth/stencil) to outW x outH native RGBA8Unorm + native scratch depth.
static inline id BeforeRender(id cb, MTLRenderPassDescriptor* desc)
{
    if (!Active() || !cb || !desc) return desc;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.cbs.find(cbPtr);
    if (it == st.cbs.end()) {
        if (!st.elideTaauStoreEnabled.load(std::memory_order_relaxed)) return desc;
        if (!st.scaler || !st.lastValidPreTaau || st.forceNextReset ||
            st.suppressedTaauPtrs[0] == 0 || st.suppressedTaauPtrs[1] == 0) return desc;
        if ((since_start() - st.lastEncodeSeconds) > 0.5) return desc;
        MTLRenderPassColorAttachmentDescriptor* c0 = desc.colorAttachments[0];
        if (!c0 || !c0.texture || c0.storeAction != MTLStoreActionStore) return desc;
        if (desc.colorAttachments[1] && desc.colorAttachments[1].texture) return desc;
        if (desc.depthAttachment && desc.depthAttachment.texture) return desc;
        id<MTLTexture> c0Tex = c0.texture;
        const uintptr_t c0Ptr = reinterpret_cast<uintptr_t>((__bridge void*)c0Tex);
        if (!IsSuppressedTaauPtrLocked(st, c0Ptr)) return desc;
        if (c0Tex.pixelFormat != MTLPixelFormatRG11B10Float ||
            c0Tex.width != st.scalerInW || c0Tex.height != st.scalerInH) return desc;
        UFRProbeScope internal;
        MTLRenderPassDescriptor* copy = [desc copy];
        if (!copy) return desc;
        copy.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        ++st.taauStoresElided;
        return copy;
    }
    CBState& cbs = it->second;
    if (!cbs.hasTemporalHDR || cbs.hasTonemappedNative || cbs.pendingTonemapEnc) return desc;

    MTLRenderPassColorAttachmentDescriptor* c0 = desc.colorAttachments[0];
    if (!c0 || !c0.texture) return desc;
    if (desc.colorAttachments[1] && desc.colorAttachments[1].texture) return desc;
    id<MTLTexture> origColor = c0.texture;
    if (origColor.pixelFormat != MTLPixelFormatRGBA8Unorm ||
        origColor.width != cbs.inW || origColor.height != cbs.inH ||
        c0.storeAction != MTLStoreActionStore) {
        return desc;
    }

    id<MTLTexture> origDepth = desc.depthAttachment ? desc.depthAttachment.texture : nil;
    if (origDepth) {
        if (origDepth.pixelFormat != MTLPixelFormatDepth32Float_Stencil8 ||
            origDepth.width != cbs.inW || origDepth.height != cbs.inH ||
            desc.depthAttachment.storeAction != MTLStoreActionDontCare) {
            return desc;
        }
    }

    const size_t wSlot = cbs.workSlot;
    const size_t lSlot = cbs.leaseSlot;
    if (wSlot >= kWorkRingSize || lSlot >= kLeaseRingSize ||
        !st.tonemapNative[lSlot] || !st.scratchDepth[wSlot]) return desc;
    if (st.tonemapNative[lSlot].width != cbs.outW || st.tonemapNative[lSlot].height != cbs.outH) return desc;

    UFRProbeScope internal;
    MTLRenderPassDescriptor* copy = [desc copy];
    if (!copy) return desc;
    copy.colorAttachments[0].texture = st.tonemapNative[lSlot];
    if (origDepth) {
        copy.depthAttachment.texture = st.scratchDepth[wSlot];
        if (copy.stencilAttachment && copy.stencilAttachment.texture == origDepth) {
            copy.stencilAttachment.texture = st.scratchDepth[wSlot];
        }
    }
    cbs.origTonemapPtr = reinterpret_cast<uintptr_t>((__bridge void*)origColor);
    cbs.pendingTonemapEnc = true;
    return copy;
}

static inline void RenderBegin(id cb, id encoder, MTLRenderPassDescriptor* origDesc)
{
    if (!Active() || !cb || !encoder || !origDesc) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);

    auto cbIt = st.cbs.find(cbPtr);
    if (cbIt != st.cbs.end()) {
        ++cbIt->second.openEncoders;
        if (cbIt->second.fgShim) cbIt->second.fgShim->openEncoders = cbIt->second.openEncoders;
    }
    if (cbIt != st.cbs.end() && cbIt->second.pendingTonemapEnc) {
        cbIt->second.pendingTonemapEnc = false;
        EncoderState es{};
        es.cbPtr = cbPtr;
        es.cb = (id<MTLCommandBuffer>)cb;
        es.isTonemapRedirected = true;
        es.countedOpen = true;
        es.inW = cbIt->second.inW;
        es.inH = cbIt->second.inH;
        es.outW = cbIt->second.outW;
        es.outH = cbIt->second.outH;
        if (t_lastUntrackedRenderEnc == encPtr) t_lastUntrackedRenderEnc = 0;
        auto ins = st.encoders.emplace(encPtr, std::move(es));
        if (ins.second) st.trackedTonemapCount.fetch_add(1, std::memory_order_release);
        else {
            if (ins.first->second.isTaauCandidate) st.trackedTaauCount.fetch_sub(1, std::memory_order_release);
            if (!ins.first->second.isTonemapRedirected) st.trackedTonemapCount.fetch_add(1, std::memory_order_release);
            ins.first->second = std::move(es);
        }
        return;
    }

    // Track subsequent encoders on a CB that already finished Tonemap so Stage 3
    // swaps origTonemapPtr strictly within the exact same CB and tracks finalClosed/openEncoders.
    if (cbIt != st.cbs.end() && cbIt->second.hasTonemappedNative) {
        EncoderState es{};
        es.cbPtr = cbPtr;
        es.cb = (id<MTLCommandBuffer>)cb;
        es.countedOpen = true;
        const uintptr_t descPtr = reinterpret_cast<uintptr_t>((__bridge void*)origDesc);
        if (cbIt->second.fgShim && cbIt->second.fgShim->pendingDescriptor == descPtr) {
            es.isFinalPass = true;
        }
        if (t_lastUntrackedRenderEnc == encPtr) t_lastUntrackedRenderEnc = 0;
        st.encoders[encPtr] = std::move(es);
        return;
    }

    // Track any intermediate render pass between Stage 1 and Stage 2 so openEncoders stays exact.
    if (cbIt != st.cbs.end() && cbIt->second.hasTemporalHDR) {
        EncoderState es{};
        es.cbPtr = cbPtr;
        es.cb = (id<MTLCommandBuffer>)cb;
        es.countedOpen = true;
        if (t_lastUntrackedRenderEnc == encPtr) t_lastUntrackedRenderEnc = 0;
        st.encoders[encPtr] = std::move(es);
        return;
    }
    MTLRenderPassColorAttachmentDescriptor* c0 = origDesc.colorAttachments[0];
    id<MTLTexture> c0Tex = c0 ? c0.texture : nil;
    const uintptr_t c0Ptr = c0Tex ? reinterpret_cast<uintptr_t>((__bridge void*)c0Tex) : 0;

    // Check Stage 1 TAAU Resolve candidate: single RG11B10Float color attachment, no depth, Store.
    const bool isTaauShape = (c0 && c0Tex && c0.storeAction == MTLStoreActionStore &&
                              !(origDesc.colorAttachments[1] && origDesc.colorAttachments[1].texture) &&
                              !(origDesc.depthAttachment && origDesc.depthAttachment.texture) &&
                              c0Tex.pixelFormat == MTLPixelFormatRG11B10Float &&
                              c0Tex.width >= 960 && c0Tex.height >= 540);
    if (isTaauShape) {
        const uint32_t outW = st.targetOutW.load(std::memory_order_relaxed);
        const uint32_t outH = st.targetOutH.load(std::memory_order_relaxed);
        if (outW >= c0Tex.width && outH >= c0Tex.height) {
            EncoderState es{};
            es.cbPtr = cbPtr;
            es.cb = (id<MTLCommandBuffer>)cb;
            es.isTaauCandidate = true;
            es.color0Ptr = c0Ptr;
            es.inW = c0Tex.width;
            es.inH = c0Tex.height;
            es.outW = outW;
            es.outH = outH;
            es.taauOutput = c0Tex;
            if (t_lastUntrackedRenderEnc == encPtr) t_lastUntrackedRenderEnc = 0;
            auto ins = st.encoders.emplace(encPtr, std::move(es));
            if (ins.second) st.trackedTaauCount.fetch_add(1, std::memory_order_release);
            else {
                if (ins.first->second.isTonemapRedirected) st.trackedTonemapCount.fetch_sub(1, std::memory_order_release);
                if (!ins.first->second.isTaauCandidate) st.trackedTaauCount.fetch_add(1, std::memory_order_release);
                ins.first->second = std::move(es);
            }
            return;
        }
    }
    // Track any pass whose color0 matches lastValidPreTaau so cross-frame redirection
    // never binds a render pass's own active color attachment (read-write hazard).
    if (c0Ptr != 0 && st.lastValidPreTaau &&
        c0Ptr == reinterpret_cast<uintptr_t>((__bridge void*)st.lastValidPreTaau)) {
        EncoderState es{};
        es.cbPtr = cbPtr;
        es.cb = (id<MTLCommandBuffer>)cb;
        es.color0Ptr = c0Ptr;
        if (t_lastUntrackedRenderEnc == encPtr) t_lastUntrackedRenderEnc = 0;
        st.encoders[encPtr] = std::move(es);
        return;
    }
    t_lastUntrackedRenderEnc = encPtr;
}

static inline id<MTLTexture> FilterFragmentTexture(id encoder, id<MTLTexture> tex, NSUInteger slot)
{
    if (!Active() || !encoder || !tex) return tex;
    auto& st = GetState();
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    const uintptr_t texPtr = reinterpret_cast<uintptr_t>((__bridge void*)tex);
    if (st.fastHooksEnabled.load(std::memory_order_relaxed) &&
        encPtr == t_lastUntrackedRenderEnc &&
        texPtr != st.atomicSuppressed0.load(std::memory_order_acquire) &&
        texPtr != st.atomicSuppressed1.load(std::memory_order_acquire)) {
        return tex;
    }
    std::lock_guard<std::mutex> lock(st.mutex);

    auto encIt = st.encoders.find(encPtr);
    if (encIt != st.encoders.end()) {
        EncoderState& es = encIt->second;
        if (es.isTaauCandidate) {
            if (slot < 4) es.slotTex[slot] = tex;
            return tex;
        }
        auto cbIt = st.cbs.find(es.cbPtr);
        if (cbIt != st.cbs.end()) {
            CBState& cbs = cbIt->second;
            if (es.isTonemapRedirected) {
                if ((texPtr == cbs.taauOutputPtr || texPtr == cbs.prevTaauOutputPtr) && cbs.temporalHDR) {
                    cbs.swappedTaauInput = true;
                    return cbs.temporalHDR;
                }
                return tex;
            }
            // Stage 3: Final UI composite pass [24] on the exact same CB binds origTonemapPtr -> finalNativeSDR.
            if (cbs.hasTonemappedNative && texPtr == cbs.origTonemapPtr && cbs.finalNativeSDR) {
                cbs.swappedFinalOutput = true;
                if (cbs.fgShim) cbs.fgShim->applied = true;
                return cbs.finalNativeSDR;
            }
            // Any other render pass after Stage 1 reading suppressed TAAU ping-pong texture.
            if (cbs.hasTemporalHDR &&
                (texPtr == cbs.taauOutputPtr || texPtr == cbs.prevTaauOutputPtr || IsSuppressedTaauPtrLocked(st, texPtr))) {
                id<MTLTexture> rep = cbs.preTaauColor;
                if (rep && reinterpret_cast<uintptr_t>((__bridge void*)rep) == es.color0Ptr)
                    rep = cbs.temporalHDR;
                if (rep && rep != tex) {
                    ++st.otherRenderTaauSwaps;
                    return rep;
                }
            }
        }
        // Early tracked pass (e.g. Pass [19]/[20] whose C0 == lastValidPreTaau) reading prev suppressed TAAU.
        if (IsSuppressedTaauPtrLocked(st, texPtr)) {
            id<MTLTexture> rep = st.lastValidPreTaau;
            if (rep && reinterpret_cast<uintptr_t>((__bridge void*)rep) == es.color0Ptr)
                rep = st.lastTemporalHDR;
            if (rep && rep != tex) {
                ++st.otherRenderTaauSwaps;
                return rep;
            }
        }
        return tex;
    }
    // Untracked early render pass (Passes [0..18] before Pass [21]) reading suppressed TAAU ping-pong.
    if (IsSuppressedTaauPtrLocked(st, texPtr) && st.lastValidPreTaau && st.lastValidPreTaau != tex &&
        tex.pixelFormat == MTLPixelFormatRG11B10Float &&
        tex.width == st.lastValidPreTaau.width && tex.height == st.lastValidPreTaau.height) {
        ++st.otherRenderTaauSwaps;
        return st.lastValidPreTaau;
    }
    return tex;
}

static inline bool FilterFragmentTextures(id encoder,
                                          const id<MTLTexture> __unsafe_unretained* textures,
                                          NSRange range,
                                          id<MTLTexture> __unsafe_unretained* scratch,
                                          size_t scratchCap)
{
    if (!Active() || !encoder || !textures || range.length == 0) return false;
    bool changed = false;
    const NSUInteger n = range.length;
    for (NSUInteger i = 0; i < n; ++i) {
        id<MTLTexture> orig = textures[i];
        id<MTLTexture> filtered = orig ? FilterFragmentTexture(encoder, orig, range.location + i) : nil;
        if (filtered != orig) changed = true;
        if (i < scratchCap) scratch[i] = filtered;
    }
    if (!changed || n > scratchCap) return false;
    return true;
}

static inline MTLViewport FilterViewport(id encoder, MTLViewport vp)
{
    if (!Active() || !encoder) return vp;
    auto& st = GetState();
    if (st.fastHooksEnabled.load(std::memory_order_relaxed) &&
        st.trackedTonemapCount.load(std::memory_order_acquire) == 0) {
        return vp;
    }
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.encoders.find(reinterpret_cast<uintptr_t>((__bridge void*)encoder));
    if (it == st.encoders.end() || !it->second.isTonemapRedirected) return vp;
    return ScaleViewportRect(vp, it->second.inW, it->second.inH, it->second.outW, it->second.outH);
}

static inline MTLScissorRect FilterScissor(id encoder, MTLScissorRect r)
{
    if (!Active() || !encoder) return r;
    auto& st = GetState();
    if (st.fastHooksEnabled.load(std::memory_order_relaxed) &&
        st.trackedTonemapCount.load(std::memory_order_acquire) == 0) {
        return r;
    }
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.encoders.find(reinterpret_cast<uintptr_t>((__bridge void*)encoder));
    if (it == st.encoders.end() || !it->second.isTonemapRedirected) return r;
    return ScaleScissorRect(r, it->second.inW, it->second.inH, it->second.outW, it->second.outH);
}

// Called right AFTER original(endEncoding) has closed the render encoder on the same CB.
static inline void RenderEnd(id encoder, uint64_t draws, uint64_t indexedDraws, uint64_t vertices)
{
    if (!Active() || !encoder) return;
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    if (t_lastUntrackedRenderEnc == encPtr) {
        t_lastUntrackedRenderEnc = 0;
        if (GetState().fastHooksEnabled.load(std::memory_order_relaxed)) return;
    }
    auto& st = GetState();
    std::unique_lock<std::mutex> lock(st.mutex);
    auto encIt = st.encoders.find(encPtr);
    if (encIt == st.encoders.end()) return;
    EncoderState es = std::move(encIt->second);
    st.encoders.erase(encIt);
    if (es.isTaauCandidate) st.trackedTaauCount.fetch_sub(1, std::memory_order_release);
    if (es.isTonemapRedirected) st.trackedTonemapCount.fetch_sub(1, std::memory_order_release);

    id<MTLCommandBuffer> cmdBuf = es.cb;
    const uintptr_t cbPtr = es.cbPtr;
    if (es.countedOpen) {
        auto openIt = st.cbs.find(cbPtr);
        if (openIt != st.cbs.end()) {
            if (openIt->second.openEncoders > 0) --openIt->second.openEncoders;
            if (es.isFinalPass) openIt->second.finalClosed = true;
            if (openIt->second.fgShim) {
                openIt->second.fgShim->openEncoders = openIt->second.openEncoders;
                if (es.isFinalPass) openIt->second.fgShim->finalClosed = true;
            }
        }
    }
    if (!cmdBuf) return;

    // Stage 1 completion: Exact TAAU Resolve pass [21] matched -> unpack MV + encode MetalFX Temporal!
    if (es.isTaauCandidate) {
        const bool validTaauDraw = es.taauDrawSuppressed
            ? (draws == 0 && indexedDraws == 0 && vertices == 0)
            : (draws == 1 && indexedDraws == 0 && vertices == 3);
        if (!validTaauDraw) return;
        id<MTLTexture> tColor = es.slotTex[0];
        id<MTLTexture> tDepth = es.slotTex[1];
        id<MTLTexture> tMotion = es.slotTex[2];
        id<MTLTexture> tHistory = es.slotTex[3];
        if (!tColor || !tDepth || !tMotion || !tHistory) return;
        if (tColor.pixelFormat != MTLPixelFormatRG11B10Float ||
            tDepth.pixelFormat != MTLPixelFormatDepth32Float_Stencil8 ||
            tMotion.pixelFormat != MTLPixelFormatRGB10A2Unorm ||
            tHistory.pixelFormat != MTLPixelFormatRG11B10Float) return;
        if (tColor.width != es.inW || tColor.height != es.inH ||
            tDepth.width != es.inW || tDepth.height != es.inH ||
            tMotion.width != es.inW || tMotion.height != es.inH) return;

        if (!EnsureResources(st, lock, tColor.device, es.inW, es.inH, es.outW, es.outH)) {
            if (!st.lastError.empty()) {
                st.failed.store(true, std::memory_order_release);
                ULog("[CPP-TEMPORAL-GRAFT] FAIL-FAST disabled: %s", st.lastError.c_str());
                WriteStatusLocked(st);
            }
            return;
        }

        const size_t wSlot = st.workCursor++ % kWorkRingSize;
        size_t lSlot = kLeaseRingSize;
        for (size_t tries = 0; tries < kLeaseRingSize; ++tries) {
            const size_t cand = (st.leaseCursor + tries) % kLeaseRingSize;
            if (!st.slotLeaseRef[cand] || st.slotLeaseRef[cand]->load(std::memory_order_acquire) == 0) {
                lSlot = cand;
                st.leaseCursor = (cand + 1) % kLeaseRingSize;
                break;
            }
        }
        bool slotLeaseable = (lSlot < kLeaseRingSize);
        if (!slotLeaseable) {
            lSlot = st.leaseCursor++ % kLeaseRingSize;
        }
        std::shared_ptr<std::atomic<uint32_t>> leaseRef = slotLeaseable ? st.slotLeaseRef[lSlot] : nullptr;
        id<MTLComputePipelineState> mvPSO = st.mvUnpackPSO;
        id scalerObj = st.scaler;
        id<MTLTexture> mvOut = st.mvRG16F[lSlot];
        id<MTLTexture> hdrOut = st.temporalHDR[wSlot];
        const double now = since_start();
        const bool gapReset = (now - st.lastEncodeSeconds) > 0.5;
        const bool doReset = st.forceNextReset || gapReset;
        st.forceNextReset = false;
        st.lastEncodeSeconds = now;
        if (doReset) ++st.resetCount;
        const float rawJX = st.rawJitterX.load(std::memory_order_relaxed);
        const float rawJY = st.rawJitterY.load(std::memory_order_relaxed);
        const int mvSign = st.motionSign.load(std::memory_order_relaxed);
        const float mvScale = st.motionScale.load(std::memory_order_relaxed);
        const bool mvMatchesFG = (mvSign == 0 && std::fabs(mvScale - 1.0f) < 1e-4f);
        simd_float2 pxScale = ResolveMVDecodeScale(es.inW, es.inH, mvSign, mvScale);
        simd_float2 jitter = ResolveCameraJitter(rawJX, rawJY,
                                                 st.jitterSign.load(std::memory_order_relaxed));
        // Release st.mutex before ANY Metal/MetalFX encoding so internal MetalFX
        // GCD workers can never deadlock against our Metal hooks.
        lock.unlock();

        bool encodedOK = false;
        {
            UFRProbeScope internal;
            id<MTLComputeCommandEncoder> comp = [cmdBuf computeCommandEncoder];
            if (comp) {
                comp.label = @"UFR CPP Temporal MV Unpack";
                [comp setComputePipelineState:mvPSO];
                [comp setTexture:tMotion atIndex:0];
                [comp setTexture:mvOut atIndex:1];
                [comp setBytes:&pxScale length:sizeof(pxScale) atIndex:0];
                const MTLSize tg = MTLSizeMake(16, 16, 1);
                const MTLSize grid = MTLSizeMake(es.inW, es.inH, 1);
                [comp dispatchThreads:grid threadsPerThreadgroup:tg];
                [comp endEncoding];

                if (@available(macCatalyst 16.0, macOS 13.0, *)) {
                    id<MTLFXTemporalScaler> scaler = (id<MTLFXTemporalScaler>)scalerObj;
                    scaler.colorTexture = tColor;
                    scaler.depthTexture = tDepth;
                    scaler.motionTexture = mvOut;
                    scaler.outputTexture = hdrOut;
                    scaler.inputContentWidth = es.inW;
                    scaler.inputContentHeight = es.inH;
                    scaler.motionVectorScaleX = 1.0f;
                    scaler.motionVectorScaleY = 1.0f;
                    scaler.jitterOffsetX = jitter.x;
                    scaler.jitterOffsetY = jitter.y;
                    scaler.depthReversed = YES;
                    scaler.reset = doReset ? YES : NO;
                    [scaler encodeToCommandBuffer:cmdBuf];
                    encodedOK = true;
                }
            }
        }
        if (!encodedOK) return;

        lock.lock();
        ++st.encodedFrames;
        if (st.encodedFrames <= 5) {
            ULog("[CPP-TEMPORAL-GRAFT] encoded frame=%llu %lux%lu->%lux%lu mvScale=(%.1f,%.1f) rawJ=(%.4f,%.4f) appliedJ=(%.4f,%.4f) reset=%d",
                 (unsigned long long)st.encodedFrames,
                 (unsigned long)es.inW, (unsigned long)es.inH,
                 (unsigned long)es.outW, (unsigned long)es.outH,
                 pxScale.x, pxScale.y, rawJX, rawJY, jitter.x, jitter.y, doReset ? 1 : 0);
        }

        const uintptr_t outPtr = reinterpret_cast<uintptr_t>((__bridge void*)es.taauOutput);
        const uintptr_t histPtr = reinterpret_cast<uintptr_t>((__bridge void*)tHistory);
        // Track exact ping-pong set cleanly: keep the 2 distinct pointers warmed by Pass [21].
        if (!es.taauDrawSuppressed) {
            if (st.suppressedTaauPtrs[0] != outPtr && st.suppressedTaauPtrs[1] != outPtr) {
                st.suppressedTaauPtrs[1] = st.suppressedTaauPtrs[0];
                st.suppressedTaauPtrs[0] = outPtr;
                st.atomicSuppressed0.store(st.suppressedTaauPtrs[0], std::memory_order_release);
                st.atomicSuppressed1.store(st.suppressedTaauPtrs[1], std::memory_order_release);
            }
        }
        st.lastValidPreTaau = tColor;
        st.lastTemporalHDR = hdrOut;

        CBState& cbs = st.cbs[cbPtr];
        cbs.hasTemporalHDR = true;
        cbs.workSlot = wSlot;
        cbs.leaseSlot = lSlot;
        cbs.leaseRef = std::move(leaseRef);
        cbs.mvMatchesFGFormula = mvMatchesFG;
        cbs.inW = es.inW;
        cbs.inH = es.inH;
        cbs.outW = es.outW;
        cbs.outH = es.outH;
        cbs.taauOutputPtr = outPtr;
        cbs.prevTaauOutputPtr = histPtr;
        st.atomicActiveTaau0.store(outPtr, std::memory_order_release);
        st.atomicActiveTaau1.store(histPtr, std::memory_order_release);
        cbs.preTaauColor = tColor;
        cbs.mvRG16F = mvOut;
        cbs.temporalHDR = hdrOut;
        return;
    }

    // Stage 2 completion: Native Tonemapping pass [23] closed -> run Post-Tonemap SDR RCAS!
    if (es.isTonemapRedirected) {
        auto cbIt = st.cbs.find(cbPtr);
        if (cbIt == st.cbs.end()) return;
        const size_t lSlot = cbIt->second.leaseSlot;
        const NSUInteger inW = cbIt->second.inW;
        const NSUInteger outW = cbIt->second.outW;
        const NSUInteger outH = cbIt->second.outH;
        id<MTLTexture> tonemapped = (lSlot < kLeaseRingSize) ? st.tonemapNative[lSlot] : nil;
        id<MTLTexture> rcasDst = (lSlot < kLeaseRingSize) ? st.postRcasNative[lSlot] : nil;
        if (!tonemapped) return;

        const float inputScale = (outW > 0) ? (static_cast<float>(inW) / static_cast<float>(outW)) : 0.90f;
        const float strength = ufr_metalfx_temporal_sharpen_strength(
            st.sharpenMode.load(std::memory_order_relaxed),
            st.sharpenOverride.load(std::memory_order_relaxed),
            inputScale);
        const float sat = st.saturation.load(std::memory_order_relaxed);
        lock.unlock();

        id<MTLTexture> finalOut = tonemapped;
        bool rcasOK = false;
        if (rcasDst && (strength > 0.001f || std::fabs(sat - 1.0f) > 0.001f)) {
            UFRProbeScope internal;
            std::string rcasErr;
            if (ufr_metalfx_rcas_encode_fragment(cmdBuf, tonemapped, rcasDst,
                                                 outW, outH, strength, &rcasErr, sat)) {
                finalOut = rcasDst;
                rcasOK = true;
            }
        }

        lock.lock();
        auto cbIt2 = st.cbs.find(cbPtr);
        if (cbIt2 != st.cbs.end()) {
            cbIt2->second.finalNativeSDR = finalOut;
            cbIt2->second.hasTonemappedNative = true;
        }
        if (rcasOK) ++st.rcasEncoded;
        ++st.tonemapUpgraded;
    }
}

static inline void Commit(id cb)
{
    if (!Active() || !cb) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.cbs.find(cbPtr);
    if (it != st.cbs.end()) {
        if (it->second.swappedComputeTaau) ++st.computeTaauSwaps;
        if (it->second.swappedTaauInput) ++st.taauInputSwaps;
        if (it->second.swappedFinalOutput) ++st.finalOutputSwaps;
        if (st.encodedFrames <= 3 || (st.encodedFrames % 120) == 0) {
            WriteStatusLocked(st);
        }
        if (st.finalOutputSwaps == 1) {
            ULog("[CPP-TEMPORAL-GRAFT] FIRST FULL END-TO-END FRAME COMPLETE: taau->temporal->tonemap(%lux%lu)->postRCAS->UI (encoded=%llu suppressed=%llu computeSwaps=%llu upgraded=%llu taauSwaps=%llu finalSwaps=%llu fgShim=%llu)",
                 (unsigned long)st.scalerOutW, (unsigned long)st.scalerOutH,
                 (unsigned long long)st.encodedFrames,
                 (unsigned long long)st.taauDrawsSuppressed,
                 (unsigned long long)st.computeTaauSwaps,
                 (unsigned long long)st.tonemapUpgraded,
                 (unsigned long long)st.taauInputSwaps,
                 (unsigned long long)st.finalOutputSwaps,
                 (unsigned long long)st.fgShimPublished);
        }
        st.cbs.erase(it);
    }
    for (auto eit = st.encoders.begin(); eit != st.encoders.end(); ) {
        if (eit->second.cbPtr == cbPtr) {
            if (eit->second.isTaauCandidate) st.trackedTaauCount.fetch_sub(1, std::memory_order_release);
            if (eit->second.isTonemapRedirected) st.trackedTonemapCount.fetch_sub(1, std::memory_order_release);
            eit = st.encoders.erase(eit);
        } else ++eit;
    }
    for (auto ait = st.auxEncoders.begin(); ait != st.auxEncoders.end(); ) {
        if (ait->second.cbPtr == cbPtr) ait = st.auxEncoders.erase(ait);
        else ++ait;
    }
}

#endif // !UFR_CPP_TEMPORAL_GRAFT_TEST_ONLY

} // namespace UFRCPPTemporalGraft
