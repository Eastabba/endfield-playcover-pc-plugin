#pragma once

// Explicitly created and armed, bounded presentation experiment. Inclusion
// installs nothing. The caller owns game-CB commit and fallback presentation.
//
// Contract: call once for each real scene ordinal, after all game/FI/UI encoders
// have ended, before ANY presentation is registered on a retained classic CB.
// Submit game CBs, and their present registrations, serially on the same queue.
// Source timestamps MUST use CACurrentMediaTime's host clock. The opaque output
// lease must pin that ordinal's generated texture without owning a CB, drawable
// or CAMetalLayer. Layer configuration must stay stable while armed. The root
// must restore the 60-Hz producer override when active becomes false.
//
// Two different drawables are presented ONCE each: generated first, real second.
// A background worker acquires the spare; the hot path never calls nextDrawable,
// waits, commits, enqueues, creates a command buffer, or waits on a GPU event.
// Two pending pair records and one spare are the maximum. Source-output leases
// last through terminal completion of their final same-CB copy. CAMetalLayer has three
// actual pool entries; acquisition may wait for a previously presented entry.
// stop() cancels admission and releases the spare without waiting for that call.
// No callback captures this, a strong State, a drawable, or a layer.
//
// This mechanism does not prove generated content quality, 120-Hz display
// support, or successful display. Only positive presentedTime callbacks count
// as presentations. The same-CB/two-atTime cadence requires runtime validation.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CABase.h>
#import <dispatch/dispatch.h>
#include <TargetConditionals.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

namespace UFRFramePresentV1 {

constexpr unsigned kMaximumSourceFrames = 1800;
constexpr unsigned kMaximumPendingPairs = 2;
constexpr double kMaximumSeconds = 30.0;

struct Options {
    NSUInteger width = 3024, height = 1890;
    unsigned maximumSourceFrames = kMaximumSourceFrames;
    double maximumSeconds = kMaximumSeconds;
    unsigned readinessLeadSourceIntervals = 2;
    // Product mode is admission-controlled by UFRFrameGenController and has
    // no experiment frame/time budget. The finite request path leaves this
    // false and retains its original validation.
    bool unbounded = false;
};

inline bool ProductDrawableSizeSupported(CGSize size) {
    return size.width >= 640 && size.width <= 8192 && std::trunc(size.width) == size.width &&
        size.height >= 640 && size.height <= 8192 && std::trunc(size.height) == size.height;
}

enum class Reason : unsigned {
    Scheduled, NotArmed, Stopped, Deadline, SourceLimit, InvalidInput, Clock,
    Discontinuity, Warmup, NoGenerated, NoSpare, InFlight, DuplicateDrawable,
    Encoding, GPUError, SkippedPresentation, PresentationTiming, Acquisition,
    Count
};

inline const char *ReasonName(Reason reason) {
    static const char *const names[] = {"scheduled", "not-armed", "stopped", "deadline",
        "source-limit", "invalid-input", "clock", "discontinuity", "warmup",
        "no-generated", "no-spare", "in-flight", "duplicate-drawable", "encoding",
        "gpu-error", "skipped-presentation", "presentation-timing", "acquisition"};
    const auto index = static_cast<unsigned>(reason);
    return index < static_cast<unsigned>(Reason::Count) ? names[index] : "unknown";
}

struct Result {
    bool scheduled = false;
    bool callerMustPresentOriginal = true;
    Reason reason = Reason::NotArmed;
    // Lower bound on the caller's ORIGINAL present request. This orders request
    // targets; a missed deadline still needs actual callback/order validation.
    double minimumOriginalPresentTime = 0;
    double generatedTargetTime = 0, realTargetTime = 0;
    NSUInteger generatedDrawableID = 0, realDrawableID = 0;
};

// The root supplies the unhooked original presentDrawable:atTime: IMP here.
// It must register exactly one request, without throwing or re-entering this
// scheduler. A target that is already past is Metal's ASAP presentation case.
using PresentAtTime = void (^)(id<MTLCommandBuffer>, id<CAMetalDrawable>, CFTimeInterval);
// Root may wrap this in its thread-local internal-probe scope. The callback
// must obey the same timeout bound and must not capture the scheduler/layer.
using AcquireDrawable = id<CAMetalDrawable> (^)(CAMetalLayer *);

namespace Detail {
struct Timing {
    bool valid = false, late = false;
    double generated = 0, real = 0;
};

inline Timing PlanTimes(double source, double delta, double now, double previousReal,
                        unsigned readinessLeadSourceIntervals = 2) {
    Timing result;
    if (!std::isfinite(source) || source <= 0 || !std::isfinite(delta) ||
        delta < 1.0 / 75.0 || delta > 1.0 / 45.0 || !std::isfinite(now) || now <= 0 ||
        !std::isfinite(previousReal) || previousReal < 0 || source > now + .002 ||
        now - source > 2 * delta || readinessLeadSourceIntervals<1 ||
        readinessLeadSourceIntervals>2) return result;
    const double half = delta / 2;
    double generated = source + half;
    if (previousReal > 0) generated = std::max(generated, previousReal + half);
    result.late = generated < now;
    // Finite readiness experiment: the current CB still has GPU work ahead.
    // A past source midpoint cannot be repaired by requesting presentation at
    // CPU 'now'. Both permitted leads require actual GPU-readiness and pool
    // validation; a shorter lead is only an explicitly selected finite probe.
    result.generated = std::max(generated, now + readinessLeadSourceIntervals * delta);
    result.real = std::max(source + delta, result.generated + half);
    result.valid = result.real > result.generated && result.real <= now + 3 * delta + 1.e-9;
    return result;
}

inline NSString *ShaderSource() {
    return @R"UFRPRESENT(
#include <metal_stdlib>
using namespace metal;
struct UFRPresentVertex { float4 position [[position]]; };
vertex UFRPresentVertex ufr_present_vertex(uint i [[vertex_id]]) {
    const float2 p[3] = {float2(-1,-1), float2(3,-1), float2(-1,3)};
    return {float4(p[i],0,1)};
}
fragment half4 ufr_present_fragment(UFRPresentVertex v [[stage_in]],
                                    texture2d<half, access::read> src [[texture(0)]]) {
    const uint2 p = uint2(v.position.xy);
    const uint2 raw = uint2(p.x, src.get_height() - 1 - p.y);
    // The BGRA8 render attachment performs channel layout conversion. UI was
    // already composited by FI; the game's final display alpha is opaque.
    return half4(src.read(raw).rgb, half(1.0));
}
)UFRPRESENT";
}

inline bool Fail(NSError **error, NSString *message) {
    if (error) *error = [NSError errorWithDomain:@"UFRFramePresentV1" code:1
        userInfo:@{NSLocalizedDescriptionKey: message}];
    return false;
}

inline bool ValidOptions(const Options &o) {
    return o.width && o.height && o.width <= 8192 && o.height <= 8192 &&
        o.maximumSourceFrames && o.maximumSourceFrames <= kMaximumSourceFrames &&
        std::isfinite(o.maximumSeconds) && o.maximumSeconds > 0 &&
        o.maximumSeconds <= kMaximumSeconds && o.readinessLeadSourceIntervals>=1 &&
        o.readinessLeadSourceIntervals<=2;
}

inline bool ValidLayer(CAMetalLayer *layer, id<MTLDevice> device, const Options &o) {
    return layer && layer.device == device && layer.pixelFormat == MTLPixelFormatBGRA8Unorm &&
        layer.drawableSize.width == o.width && layer.drawableSize.height == o.height &&
        layer.maximumDrawableCount >= 3 && layer.allowsNextDrawableTimeout &&
        !layer.presentsWithTransaction && !layer.framebufferOnly;
}

inline bool Shape(id<MTLTexture> t, id<MTLDevice> device, const Options &o,
                  MTLPixelFormat format) {
    return t && t.device == device && t.pixelFormat == format &&
        t.width == o.width && t.height == o.height && t.depth == 1 &&
        t.textureType == MTLTextureType2D && t.sampleCount == 1 &&
        t.arrayLength == 1 && t.mipmapLevelCount == 1 && !t.framebufferOnly &&
        t.hazardTrackingMode != MTLHazardTrackingModeUntracked &&
        !t.parentTexture && !t.buffer && !t.heap && !t.isAliasable;
}

inline bool ValidDrawable(id<CAMetalDrawable> d, CAMetalLayer *layer,
                          id<MTLDevice> device, const Options &o, bool gpuOnlyCopy = false) {
    if (!d || d.layer != layer || ![d respondsToSelector:@selector(addPresentedHandler:)] ||
        ![d respondsToSelector:@selector(presentedTime)] || ![d respondsToSelector:@selector(drawableID)])
        return false;
    id<MTLTexture> texture = d.texture;
    bool validStorage = texture.storageMode == MTLStorageModeShared;
#if defined(__arm64__) && (TARGET_OS_OSX || TARGET_OS_MACCATALYST)
    // Some Apple Silicon CAMetalLayer textures still report Managed. The
    // offscreen presenter writes and presents them entirely on the GPU.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    validStorage |= gpuOnlyCopy && texture.storageMode == MTLStorageModeManaged;
#pragma clang diagnostic pop
#else
    (void)gpuOnlyCopy;
#endif
    return Shape(texture, device, o, MTLPixelFormatBGRA8Unorm) && validStorage &&
        (texture.usage & MTLTextureUsageRenderTarget);
}

struct Pair {
    uint64_t ordinal = 0;
    uintptr_t commandBufferIdentity = 0;
    NSUInteger generatedID = 0, realID = 0;
    double sourceTime = 0, delta = 0, generatedTarget = 0, realTarget = 0;
    double scheduleHostTime = 0, registrationStart = 0, registrationEnd = 0;
    double generatedActual = 0, realActual = 0;
    bool generatedCallback = false, realCallback = false, gpuDone = false;
    bool gpuOK = false, finalized = false, timingChecked = false, interPairTimingChecked = false;
};

struct Observation {
    uint64_t ordinal = 0;
    NSUInteger drawableID = 0;
    bool generated = false;
    double target = 0, actual = 0, producerEnd = 0;
};
struct AcquisitionObservation {
    double entered = 0, returned = 0;
    NSUInteger drawableID = 0;
};

// No CB, drawable, layer, timer, or scheduling state is owned by callback data.
struct Lifetime {
    std::mutex mutex;
    __strong id<MTLTexture> generated = nil;
    __strong id<MTLRenderPipelineState> pipeline = nil;
    std::shared_ptr<void> outputLease;
    bool gpuResourcesReleased = false;
    ~Lifetime() { releaseResourceHold(); }
    void releaseResourceHold() {
        std::lock_guard<std::mutex> lock(mutex);
        if (!gpuResourcesReleased) {
            gpuResourcesReleased = true;
            // All texture reads, including the secondary-drawable copy, are
            // encoded on this CB. Presentation subsequently consumes drawable
            // storage. Keep its observation metadata pending independently;
            // a retained display handler must not retain FI source textures.
            // Drop this holder's extra raw references before the opaque lease
            // can return its accounted storage to the FI allocation budget.
            generated = nil; pipeline = nil; outputLease.reset();
        }
    }
};

// Callbacks keep the ledger alive, but never keep State (and its spare) alive.
struct LedgerData {
    Options options;
    bool everArmed = false, active = false;
    Reason terminalReason = Reason::NotArmed;
    double started = 0, deadline = 0, previousSourceTime = 0, lastRealTarget = 0;
    uint64_t previousOrdinal = 0, generation = 0;
    uint64_t requests = 0, sourceFrames = 0, acceptedPairs = 0, presentRequests = 0;
    uint64_t gpuCompleted = 0, gpuErrors = 0, callbacks = 0, presentedReal = 0;
    uint64_t presentedGenerated = 0, skipped = 0, timingFailures = 0, duplicateCallbacks = 0;
    uint64_t acquireRequests = 0, acquireReturns = 0, acquireFailures = 0, discardedSpares = 0;
    unsigned pending = 0, peakPending = 0;
    std::array<uint64_t, static_cast<unsigned>(Reason::Count)> reasons{};
    std::vector<NSUInteger> drawableIDs;
    std::vector<std::shared_ptr<Pair>> pairs;
    std::vector<Observation> observations;
    std::vector<AcquisitionObservation> acquisitions;
    double maximumAcquireWaitSeconds = 0;
};

struct Ledger : LedgerData {
    std::mutex mutex;
    std::atomic<double> fallbackFloor{0};
    std::atomic<uint64_t> metadataBusyFallbacks{0};
    std::atomic<uint64_t> sourceAttempts{0};
};

inline bool HasDrawableID(const Ledger &l, NSUInteger identity) {
    return std::find(l.drawableIDs.begin(), l.drawableIDs.end(), identity) != l.drawableIDs.end();
}

struct State {
    std::shared_ptr<Ledger> ledger;
    __weak CAMetalLayer *layer = nil;
    __strong id<MTLDevice> device = nil;
    __strong id<MTLRenderPipelineState> pipeline = nil;
    __strong id<CAMetalDrawable> spare = nil;
    __strong dispatch_queue_t acquireQueue = nil;
    __strong dispatch_source_t deadlineTimer = nil;
    PresentAtTime present = nil;
    AcquireDrawable acquire = nil;
    double (^now)(void) = nil;
    bool acquiring = false;
};

inline void StopState(const std::shared_ptr<State> &s, Reason reason) {
    dispatch_source_t timer = nil;
    {
        std::lock_guard<std::mutex> lock(s->ledger->mutex);
        auto &l = *s->ledger;
        if (l.active || l.terminalReason == Reason::NotArmed) l.terminalReason = reason;
        l.active = false;
        ++l.generation;
        if (s->spare) { ++l.discardedSpares; s->spare = nil; }
        timer = s->deadlineTimer;
        s->deadlineTimer = nil;
    }
    if (timer) dispatch_source_cancel(timer);
}

// Pass by value: an Objective-C block captures a C++ reference parameter as a
// reference. A const shared_ptr& here would leave a dangling stack reference.
inline void RequestAcquire(std::shared_ptr<State> s) {
    uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(s->ledger->mutex);
        const auto &l = *s->ledger;
        if (!l.active || s->acquiring || s->spare || l.pending >= kMaximumPendingPairs ||
            s->now() >= l.deadline) return;
        s->acquiring = true;
        generation = l.generation;
        ++s->ledger->acquireRequests;
    }
    dispatch_async(s->acquireQueue, ^{
        @autoreleasepool {
            // Strong only on this bounded worker's stack, never in callbacks.
            CAMetalLayer *layer = s->layer;
            bool mayAcquire = false;
            {
                std::lock_guard<std::mutex> lock(s->ledger->mutex);
                mayAcquire = s->ledger->active && generation == s->ledger->generation &&
                    s->now() < s->ledger->deadline;
            }
            id<CAMetalDrawable> drawable = nil;
            double acquireEntered = 0, acquireReturned = 0;
            // Caller promises these public layer properties remain stable.
            // Checking before nextDrawable avoids starting an indefinite call.
            if (mayAcquire && ValidLayer(layer, s->device, s->ledger->options)) {
                acquireEntered = s->now();
                drawable = s->acquire(layer);
                acquireReturned = s->now();
            }
            bool configurationFailed = false;
            {
                std::lock_guard<std::mutex> lock(s->ledger->mutex);
                auto &l = *s->ledger;
                s->acquiring = false;
                ++l.acquireReturns;
                if(acquireEntered>0&&std::isfinite(acquireReturned)&&acquireReturned>=acquireEntered) {
                    l.maximumAcquireWaitSeconds=std::max(l.maximumAcquireWaitSeconds,acquireReturned-acquireEntered);
                    if(l.acquisitions.size()<64)l.acquisitions.push_back({acquireEntered,acquireReturned,drawable?drawable.drawableID:0});
                }
                if (!l.active || generation != l.generation || s->now() >= l.deadline) {
                    if (drawable) ++l.discardedSpares;
                } else if (!drawable) {
                    ++l.acquireFailures;
                } else if (!ValidDrawable(drawable, layer, s->device, l.options)) {
                    ++l.acquireFailures;
                    ++l.discardedSpares;
                    configurationFailed = true;
                } else {
                    s->spare = drawable;
                }
            }
            if (configurationFailed) StopState(s, Reason::Acquisition);
        }
    });
}

inline bool Encode(id<MTLCommandBuffer> cb, id<MTLTexture> target,
                   id<MTLTexture> generated, id<MTLRenderPipelineState> pipeline) {
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor new];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [cb renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return false;
    encoder.label = @"UFR generated RGBA raw-Y flip to opaque drawable BGRA";
    [encoder setRenderPipelineState:pipeline];
    [encoder setFragmentTexture:generated atIndex:0];
    [encoder setViewport:MTLViewport{0, 0, double(target.width), double(target.height), 0, 1}];
    [encoder setCullMode:MTLCullModeNone];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    return true;
}

inline void Finalize(Ledger &l, const std::shared_ptr<Pair> &pair) {
    if (!pair->finalized && pair->gpuDone && pair->generatedCallback && pair->realCallback) {
        pair->finalized = true;
        if (l.pending) --l.pending;
    }
}

inline bool CheckTiming(Ledger &l) {
    bool failed = false;
    for (size_t i = 0; i < l.pairs.size(); ++i) {
        auto &p = *l.pairs[i];
        if (!p.timingChecked && p.generatedCallback && p.realCallback &&
            p.generatedActual > 0 && p.realActual > 0) {
            p.timingChecked = true;
            const double interval = p.realActual - p.generatedActual;
            const double half = p.delta / 2;
            if (interval <= 0 || std::abs(interval - half) > std::max(.0025, half * .35)) {
                ++l.timingFailures; failed = true;
            }
        }
        // Adjacent source pairs should also preserve real -> generated order.
        // A skipped/fallback source creates an intentional gap in this evidence.
        if (i && !p.interPairTimingChecked && p.generatedCallback && p.generatedActual > 0) {
            const auto &previous = *l.pairs[i - 1];
            if (p.ordinal == previous.ordinal + 1 && previous.realCallback &&
                previous.realActual > 0) {
                p.interPairTimingChecked = true;
                const double interval = p.generatedActual - previous.realActual;
                const double half = p.delta / 2;
                if (interval <= 0 || std::abs(interval - half) > std::max(.003, half * .5)) {
                    ++l.timingFailures; failed = true;
                }
            }
        }
    }
    return failed;
}

inline void Presented(const std::shared_ptr<Ledger> &ledger, const std::weak_ptr<State> &weak,
                      const std::shared_ptr<Pair> &pair, bool generated, double actual,
                      NSUInteger drawableID) {
    Reason failure = Reason::Scheduled;
    {
        std::lock_guard<std::mutex> lock(ledger->mutex);
        auto &l = *ledger;
        bool &called = generated ? pair->generatedCallback : pair->realCallback;
        if (called) { ++l.duplicateCallbacks; return; }
        called = true;
        ++l.callbacks;
        if (!std::isfinite(actual) || actual <= 0 ||
            drawableID != (generated ? pair->generatedID : pair->realID)) {
            ++l.skipped;
            failure = Reason::SkippedPresentation;
        } else {
            (generated ? pair->generatedActual : pair->realActual) = actual;
            if (generated) ++l.presentedGenerated; else ++l.presentedReal;
            l.observations.push_back({pair->ordinal, drawableID, generated,
                generated ? pair->generatedTarget : pair->realTarget, actual});
            if (CheckTiming(l)) failure = Reason::PresentationTiming;
        }
        Finalize(l, pair);
    }
    if (auto s = weak.lock()) {
        if (failure != Reason::Scheduled) StopState(s, failure);
        else RequestAcquire(s);
    }
}

inline void Completed(const std::shared_ptr<Ledger> &ledger, const std::weak_ptr<State> &weak,
                      const std::shared_ptr<Pair> &pair, bool okay) {
    {
        std::lock_guard<std::mutex> lock(ledger->mutex);
        if (pair->gpuDone) return;
        pair->gpuDone = true;
        pair->gpuOK = okay;
        if (okay) ++ledger->gpuCompleted; else ++ledger->gpuErrors;
        Finalize(*ledger, pair);
    }
    if (auto s = weak.lock()) {
        if (!okay) StopState(s, Reason::GPUError);
        else RequestAcquire(s);
    }
}

inline double MinimumFallback(const Ledger &l, double now) {
    // Cached independently of the metadata lock, so contention can always fall
    // through without waiting or placing a newer requested target before it.
    return std::max(now, l.fallbackFloor.load(std::memory_order_acquire));
}

} // namespace Detail

class Scheduler {
    std::shared_ptr<Detail::State> state_;
    explicit Scheduler(std::shared_ptr<Detail::State> s) : state_(std::move(s)) {}

    static std::unique_ptr<Scheduler> Prepared(id<MTLDevice> device, CAMetalLayer *layer,
        const Options &options, id<MTLRenderPipelineState> pipeline, PresentAtTime present,
        double (^now)(void), NSError **error, AcquireDrawable acquire = nil) {
        if (!device || !pipeline || !present || !now || !Detail::ValidOptions(options) ||
            !Detail::ValidLayer(layer, device, options)) {
            Detail::Fail(error, @"Require stable matching BGRA8/shared non-framebuffer-only layer, "
                @"three drawables, timeout enabled, bounded options, and a prepared pipeline/callback");
            return {};
        }
        try {
            auto ledger = std::make_shared<Detail::Ledger>();
            ledger->options = options;
            ledger->drawableIDs.reserve(2 * options.maximumSourceFrames);
            ledger->pairs.reserve(options.maximumSourceFrames);
            ledger->observations.reserve(2 * options.maximumSourceFrames);
            auto state = std::make_shared<Detail::State>();
            state->ledger = ledger; state->device = device; state->layer = layer;
            state->pipeline = pipeline; state->present = [present copy]; state->now = [now copy];
            state->acquire = acquire ? [acquire copy] : [^id<CAMetalDrawable>(CAMetalLayer *target) {
                return [target nextDrawable];
            } copy];
            state->acquireQueue = dispatch_queue_create("org.ufr.frame-present.acquire", DISPATCH_QUEUE_SERIAL);
            return std::unique_ptr<Scheduler>(new Scheduler(std::move(state)));
        } catch (const std::bad_alloc &) {
            Detail::Fail(error, @"Bounded scheduler CPU allocation failed");
            return {};
        }
    }

public:
    ~Scheduler() { stop(); }
    Scheduler(const Scheduler &) = delete;
    Scheduler &operator=(const Scheduler &) = delete;

    // Call OFF the game/hook path. Compiles only named functions; no reflection.
    static std::unique_ptr<Scheduler> Create(id<MTLDevice> device, CAMetalLayer *layer,
        const Options &options, PresentAtTime present, NSError **error = nullptr,
        AcquireDrawable acquire = nil) {
        if (!device || !Detail::ValidOptions(options) || !Detail::ValidLayer(layer, device, options)) {
            Detail::Fail(error, @"Unsupported device/layer/options; layer properties are never changed");
            return {};
        }
        id<MTLLibrary> library = [device newLibraryWithSource:Detail::ShaderSource() options:nil error:error];
        if (!library) return {};
        MTLRenderPipelineDescriptor *descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [library newFunctionWithName:@"ufr_present_vertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:@"ufr_present_fragment"];
        descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        descriptor.colorAttachments[0].blendingEnabled = NO;
        descriptor.rasterSampleCount = 1;
        id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:error];
        if (!pipeline) return {};
        return Prepared(device, layer, options, pipeline, present,
            ^double { return CACurrentMediaTime(); }, error, acquire);
    }

    // One arm per instance. Recreating is explicit; no hidden budget reset.
    bool arm(double hostNow) {
        auto s = state_;
        {
            std::lock_guard<std::mutex> lock(s->ledger->mutex);
            auto &l = *s->ledger;
            if (l.everArmed || !std::isfinite(hostNow) || hostNow <= 0 ||
                std::abs(hostNow - s->now()) > .05 ||
                !Detail::ValidLayer(s->layer, s->device, l.options)) return false;
            l.everArmed = l.active = true; l.terminalReason = Reason::Scheduled;
            l.sourceAttempts.store(0, std::memory_order_relaxed);
            l.started = hostNow; l.deadline = hostNow + l.options.maximumSeconds;
            ++l.generation;
            const std::weak_ptr<Detail::State> weak = s;
            s->deadlineTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
            if (!s->deadlineTimer) { l.active = false; l.terminalReason = Reason::Encoding; return false; }
            dispatch_source_set_timer(s->deadlineTimer,
                dispatch_time(DISPATCH_TIME_NOW, int64_t(l.options.maximumSeconds * NSEC_PER_SEC)),
                DISPATCH_TIME_FOREVER, NSEC_PER_MSEC);
            dispatch_source_set_event_handler(s->deadlineTimer, ^{
                if (auto alive = weak.lock()) Detail::StopState(alive, Reason::Deadline);
            });
            dispatch_resume(s->deadlineTimer);
        }
        Detail::RequestAcquire(s);
        return true;
    }

    void stop() { if (state_) Detail::StopState(state_, Reason::Stopped); }

    double minimumFallbackTime() const {
        return Detail::MinimumFallback(*state_->ledger, state_->now());
    }

    Result trySchedule(id<MTLCommandBuffer> gameCB, id<CAMetalDrawable> originalDrawable,
        CAMetalLayer *layer, id<MTLTexture> generatedRGBA, std::shared_ptr<void> lease,
        uint64_t sourceOrdinal, double sourceHostTimestamp) {
        auto s = state_;
        auto ledger = s->ledger;
        const uint64_t sourceAttempt = ledger->sourceAttempts.fetch_add(1, std::memory_order_relaxed) + 1;
        Result result;
        id<CAMetalDrawable> secondary = nil;
        std::shared_ptr<Detail::Pair> pair;
        std::shared_ptr<Detail::Lifetime> lifetime;
        bool shouldStop = false;
        {
            std::unique_lock<std::mutex> lock(ledger->mutex, std::try_to_lock);
            if (!lock.owns_lock()) {
                ledger->metadataBusyFallbacks.fetch_add(1, std::memory_order_relaxed);
                result.reason = Reason::InFlight;
                result.minimumOriginalPresentTime = Detail::MinimumFallback(*ledger, s->now());
                return result;
            }
            auto &l = *ledger;
            const double now = s->now();
            ++l.requests;
            result.minimumOriginalPresentTime = Detail::MinimumFallback(l, now);
            auto reject = [&](Reason reason, bool terminal = false) {
                result.reason = reason; ++l.reasons[static_cast<unsigned>(reason)];
                if (terminal) { l.active = false; l.terminalReason = reason; shouldStop = true; }
            };
            if (!l.active) reject(l.everArmed ? l.terminalReason : Reason::NotArmed);
            else if (!std::isfinite(now) || now < l.started) reject(Reason::Clock, true);
            else if (now >= l.deadline) reject(Reason::Deadline, true);
            else if (sourceAttempt > l.options.maximumSourceFrames) reject(Reason::SourceLimit, true);
            else {
                ++l.sourceFrames;
                const bool first = !l.previousOrdinal;
                const bool consecutive = first || sourceOrdinal == l.previousOrdinal + 1;
                const double delta = first ? 0 : sourceHostTimestamp - l.previousSourceTime;
                if (!sourceOrdinal || !std::isfinite(sourceHostTimestamp) || sourceHostTimestamp <= 0 ||
                    sourceHostTimestamp > now + .002 || now - sourceHostTimestamp > .05 ||
                    (!first && (sourceOrdinal <= l.previousOrdinal || delta <= 0))) reject(Reason::Clock);
                else {
                    l.previousOrdinal = sourceOrdinal; l.previousSourceTime = sourceHostTimestamp;
                    if (!consecutive) reject(Reason::Discontinuity);
                    else if (first) reject(Reason::Warmup);
                    else if (!generatedRGBA || !lease) reject(Reason::NoGenerated);
                    else if (layer != s->layer || !Detail::ValidLayer(layer, s->device, l.options) ||
                        !gameCB || !gameCB.retainedReferences || gameCB.device != s->device ||
                        gameCB.commandQueue.device != s->device || gameCB.status > MTLCommandBufferStatusEnqueued ||
                        !Detail::ValidDrawable(originalDrawable, layer, s->device, l.options) ||
                        !Detail::Shape(generatedRGBA, s->device, l.options, MTLPixelFormatRGBA8Unorm) ||
                        generatedRGBA.storageMode != MTLStorageModePrivate ||
                        !(generatedRGBA.usage & MTLTextureUsageShaderRead) ||
                        generatedRGBA == originalDrawable.texture) reject(Reason::InvalidInput, true);
                    else if (l.pending >= kMaximumPendingPairs) reject(Reason::InFlight);
                    else if (!s->spare) reject(Reason::NoSpare);
                    else {
                        secondary = s->spare; s->spare = nil;
                        const auto timing = Detail::PlanTimes(sourceHostTimestamp, delta, now, l.lastRealTarget,
                            l.options.readinessLeadSourceIntervals);
                        if (!Detail::ValidDrawable(secondary, layer, s->device, l.options) ||
                            secondary == originalDrawable || secondary.texture == originalDrawable.texture ||
                            secondary.texture == generatedRGBA) reject(Reason::InvalidInput, true);
                        else if (secondary.drawableID == originalDrawable.drawableID ||
                            Detail::HasDrawableID(l, secondary.drawableID) || Detail::HasDrawableID(l, originalDrawable.drawableID))
                            reject(Reason::DuplicateDrawable, true);
                        else if (!timing.valid) reject(Reason::Clock);
                        else {
                            try {
                                pair = std::make_shared<Detail::Pair>();
                                lifetime = std::make_shared<Detail::Lifetime>();
                            } catch (const std::bad_alloc &) { reject(Reason::Encoding, true); }
                            if (pair && lifetime) {
                                pair->ordinal = sourceOrdinal;
                                pair->commandBufferIdentity = reinterpret_cast<uintptr_t>((__bridge void *)gameCB);
                                pair->sourceTime = sourceHostTimestamp; pair->delta = delta;
                                pair->scheduleHostTime = now;
                                pair->generatedID = secondary.drawableID; pair->realID = originalDrawable.drawableID;
                                pair->generatedTarget = timing.generated; pair->realTarget = timing.real;
                                lifetime->generated = generatedRGBA; lifetime->pipeline = s->pipeline;
                                lifetime->outputLease = std::move(lease);
                                // Reservation precedes encoding, so callbacks cannot over-admit.
                                ++l.pending; l.peakPending = std::max(l.pending, l.peakPending);
                            }
                        }
                    }
                }
            }
        }
        if (shouldStop) Detail::StopState(s, result.reason);
        if (!pair || !lifetime) { Detail::RequestAcquire(s); return result; }

        if (!Detail::Encode(gameCB, secondary.texture, generatedRGBA, s->pipeline)) {
            {
                std::lock_guard<std::mutex> lock(ledger->mutex);
                --ledger->pending; ++ledger->reasons[static_cast<unsigned>(Reason::Encoding)];
            }
            result.reason = Reason::Encoding;
            Detail::StopState(s, Reason::Encoding);
            return result;
        }
        {
            std::lock_guard<std::mutex> lock(ledger->mutex);
            // No successful path after this point asks the root to present again.
            ledger->drawableIDs.push_back(pair->generatedID); ledger->drawableIDs.push_back(pair->realID);
            ledger->pairs.push_back(pair); ++ledger->acceptedPairs; ledger->presentRequests += 2;
            ++ledger->reasons[static_cast<unsigned>(Reason::Scheduled)];
            ledger->lastRealTarget = pair->realTarget;
            ledger->fallbackFloor.store(pair->realTarget + .000001, std::memory_order_release);
        }
        const std::weak_ptr<Detail::State> weak = s;
        [gameCB addCompletedHandler:^(id<MTLCommandBuffer> completed) {
            // Metal can invoke a retained handler during unsubmitted-CB
            // teardown. That is not terminal GPU completion and must neither
            // release this hold nor publish a successful/failed GPU result.
            if (!completed) return;
            const auto status=completed.status;
            if (status!=MTLCommandBufferStatusCompleted&&status!=MTLCommandBufferStatusError) return;
            lifetime->releaseResourceHold();
            Detail::Completed(ledger, weak, pair,
                status == MTLCommandBufferStatusCompleted && !completed.error);
        }];
        [secondary addPresentedHandler:^(id<MTLDrawable> presented) {
            Detail::Presented(ledger, weak, pair, true, presented.presentedTime, presented.drawableID);
        }];
        [originalDrawable addPresentedHandler:^(id<MTLDrawable> presented) {
            Detail::Presented(ledger, weak, pair, false, presented.presentedTime, presented.drawableID);
        }];
        const double registrationStart=s->now();
        s->present(gameCB, secondary, pair->generatedTarget);
        s->present(gameCB, originalDrawable, pair->realTarget);
        const double registrationEnd=s->now();
        {
            std::lock_guard<std::mutex> lock(ledger->mutex);
            pair->registrationStart=registrationStart;pair->registrationEnd=registrationEnd;
        }
        // Acquire as soon as both requests are registered. Waiting for the real
        // presented callback here would commonly miss the next 60-Hz source.
        Detail::RequestAcquire(s);
        result.scheduled = true; result.callerMustPresentOriginal = false; result.reason = Reason::Scheduled;
        result.generatedTargetTime = pair->generatedTarget; result.realTargetTime = pair->realTarget;
        result.generatedDrawableID = pair->generatedID; result.realDrawableID = pair->realID;
        result.minimumOriginalPresentTime = minimumFallbackTime();
        return result;
    }

    NSDictionary *status(bool includeAllObservations = false) const {
        auto s = state_;
        Detail::LedgerData snapshot;
        std::vector<Detail::Pair> pairReports;
        bool spareReady = false, acquiring = false;
        uint64_t busyFallbacks = 0, sourceAttempts = 0;
        {
            std::lock_guard<std::mutex> lock(s->ledger->mutex);
            snapshot = static_cast<const Detail::LedgerData &>(*s->ledger);
            spareReady = s->spare != nil; acquiring = s->acquiring;
            busyFallbacks = s->ledger->metadataBusyFallbacks.load(std::memory_order_relaxed);
            sourceAttempts = s->ledger->sourceAttempts.load(std::memory_order_relaxed);
            const size_t begin = includeAllObservations || snapshot.pairs.size() <= 12 ? 0 : snapshot.pairs.size() - 12;
            pairReports.reserve(snapshot.pairs.size() - begin);
            for (size_t i = begin; i < snapshot.pairs.size(); ++i) pairReports.push_back(*snapshot.pairs[i]);
        }
        // Formatting and sorting the bounded report never hold the hook lock.
        const auto &l = snapshot;
        std::vector<double> times, intervals;
        times.reserve(l.observations.size());
        for (const auto &o : l.observations) times.push_back(o.actual);
        std::sort(times.begin(), times.end());
        uint64_t sameTimestamp = 0;
        std::array<uint64_t, 7> histogram{};
        for (size_t i = 1; i < times.size(); ++i) {
            const double interval = times[i] - times[i - 1];
            if (interval <= 0) { ++sameTimestamp; continue; }
            intervals.push_back(interval);
            const double ms = interval * 1000;
            const unsigned bin = ms < 4 ? 0 : ms < 6 ? 1 : ms < 10 ? 2 : ms < 14 ? 3 :
                                 ms < 20 ? 4 : ms < 30 ? 5 : 6;
            ++histogram[bin];
        }
        double sum = 0, p95 = 0;
        for (double interval : intervals) sum += interval;
        if (!intervals.empty()) {
            std::sort(intervals.begin(), intervals.end());
            p95 = intervals[std::min(intervals.size() - 1, size_t(std::ceil(intervals.size() * .95) - 1))];
        }
        NSMutableDictionary *reasons = [NSMutableDictionary dictionary];
        for (unsigned i = 0; i < static_cast<unsigned>(Reason::Count); ++i)
            reasons[@(ReasonName(static_cast<Reason>(i)))] = @(l.reasons[i]);
        NSMutableArray *records = [NSMutableArray array];
        const size_t begin = includeAllObservations || l.observations.size() <= 24 ? 0 : l.observations.size() - 24;
        for (size_t i = begin; i < l.observations.size(); ++i) {
            const auto &o = l.observations[i];
            [records addObject:@{@"sourceOrdinal": @(o.ordinal), @"drawableID": @(o.drawableID),
                @"kind": o.generated ? @"generated" : @"real", @"targetHostTime": @(o.target),
                @"actualPresentedHostTime": @(o.actual)}];
        }
        NSMutableArray *pairs = [NSMutableArray array];
        for (const auto &p : pairReports) {
            [pairs addObject:@{@"sourceOrdinal": @(p.ordinal), @"commandBufferIdentity": @(p.commandBufferIdentity),
                @"generatedDrawableID": @(p.generatedID), @"realDrawableID": @(p.realID),
                @"sourceHostTime": @(p.sourceTime), @"sourceDeltaSeconds": @(p.delta),
                @"scheduleHostTime":@(p.scheduleHostTime),@"registrationStartHostTime":@(p.registrationStart),
                @"registrationEndHostTime":@(p.registrationEnd),
                @"generatedTargetHostTime": @(p.generatedTarget), @"realTargetHostTime": @(p.realTarget),
                @"generatedActualHostTime": @(p.generatedActual), @"realActualHostTime": @(p.realActual),
                @"generatedCallback": @(p.generatedCallback), @"realCallback": @(p.realCallback),
                @"gpuDone": @(p.gpuDone), @"gpuOK": @(p.gpuOK), @"fullyObserved": @(p.finalized)}];
        }
        NSMutableArray* acquisitions=[NSMutableArray array];
        for(const auto& a:l.acquisitions)[acquisitions addObject:@{@"enteredHostTime":@(a.entered),
            @"returnedHostTime":@(a.returned),@"waitMs":@((a.returned-a.entered)*1000),@"drawableID":@(a.drawableID)}];
        return @{@"active": @(l.active), @"everArmed": @(l.everArmed),
            @"terminalReason": @(ReasonName(l.terminalReason)),
            @"requests": @(l.requests + busyFallbacks), @"sourceFrames": @(l.sourceFrames),
            @"acceptedPairs": @(l.acceptedPairs), @"presentRequests": @(l.presentRequests),
            @"gpuCompletedPairs": @(l.gpuCompleted), @"gpuErrorPairs": @(l.gpuErrors),
            @"presentedCallbacks": @(l.callbacks), @"presentedRealFrames": @(l.presentedReal),
            @"presentedGeneratedFrames": @(l.presentedGenerated), @"skippedOrUnpresented": @(l.skipped),
            @"pendingPairs": @(l.pending), @"peakPendingPairs": @(l.peakPending),
            @"timingFailures": @(l.timingFailures), @"duplicateCallbacks": @(l.duplicateCallbacks),
            @"acquireRequests": @(l.acquireRequests), @"acquireReturns": @(l.acquireReturns),
            @"acquireFailures": @(l.acquireFailures), @"discardedSpares": @(l.discardedSpares),
            @"spareReady": @(spareReady), @"acquiringSpare": @(acquiring),
            @"acquisitionSamples":acquisitions,@"maximumAcquireWaitMs":@(l.maximumAcquireWaitSeconds*1000),
            @"readinessLeadSourceIntervals":@(l.options.readinessLeadSourceIntervals),
            @"presentationLeadPolicy":@"finite readiness experiment: generated >= CPU hook + selected source intervals; real half an interval later; horizon <= 3 intervals",
            @"metadataBusyFallbacks": @(busyFallbacks),
            @"sourceRequestBudgetUsed": @(std::min<uint64_t>(sourceAttempts, l.options.maximumSourceFrames)),
            @"maximumSourceRequests": @(l.options.maximumSourceFrames), @"maximumSeconds": @(l.options.maximumSeconds),
            @"startedHostTime": @(l.started), @"deadlineHostTime": @(l.deadline),
            @"lastScheduledRealTarget": @(l.lastRealTarget),
            @"measurement": @"positive MTLDrawable.presentedTime callbacks only; content quality unproven",
            @"validated120Hz": @NO, @"samePresentedTimestampCount": @(sameTimestamp),
            @"actualIntervalCount": @(intervals.size()), @"actualWindowSeconds": @(sum),
            @"actualMeanIntervalMs": @(intervals.empty() ? 0 : 1000 * sum / intervals.size()),
            @"actualP95IntervalMs": @(p95 * 1000),
            @"actualPresentedHz": @(sum > 0 ? intervals.size() / sum : 0),
            @"intervalHistogram": @{@"under4ms": @(histogram[0]), @"4to6ms": @(histogram[1]),
                @"6to10ms": @(histogram[2]), @"10to14ms": @(histogram[3]),
                @"14to20ms": @(histogram[4]), @"20to30ms": @(histogram[5]), @"atLeast30ms": @(histogram[6])},
            @"fallbackReasons": reasons, @"observations": records, @"pairs": pairs};
    }

#if defined(UFR_FRAME_PRESENT_TESTING)
    // Fixture-only injection. No Metal device/pipeline creation or GPU work.
    static std::unique_ptr<Scheduler> CreateForTesting(id<MTLDevice> device, CAMetalLayer *layer,
        const Options &options, id<MTLRenderPipelineState> pipeline, PresentAtTime present,
        double (^now)(void), NSError **error = nullptr, AcquireDrawable acquire = nil) {
        return Prepared(device, layer, options, pipeline, present, now, error, acquire);
    }
    bool drainAcquisitionForTesting(double timeout = .25) const {
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        dispatch_async(state_->acquireQueue, ^{ dispatch_semaphore_signal(done); });
        return !dispatch_semaphore_wait(done,
            dispatch_time(DISPATCH_TIME_NOW, int64_t(timeout * NSEC_PER_SEC)));
    }
    void withMetadataLockForTesting(void (^body)(void)) const {
        std::lock_guard<std::mutex> lock(state_->ledger->mutex); body();
    }
#endif
};

} // namespace UFRFramePresentV1
