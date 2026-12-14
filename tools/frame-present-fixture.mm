// CPU-only by default. It does not create a Metal device or contact a game.
#define UFR_FRAME_PRESENT_TESTING 1
#include "UFRFramePresent.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <atomic>
#include <chrono>
#include <deque>

namespace P = UFRFramePresentV1;

// Deliberately do not claim full Metal protocol conformance: these CPU objects
// implement exactly the public selectors exercised by the scheduler. No device
// factory, real pipeline creation, command-buffer commit, or GPU wait is used.
@interface FPFixtureTexture : NSObject
@property(nonatomic, strong) id device;
@property(nonatomic) NSUInteger width, height, depth, sampleCount, arrayLength, mipmapLevelCount;
@property(nonatomic) NSUInteger allocatedSize;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) MTLTextureType textureType;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic) MTLTextureUsage usage;
@property(nonatomic) MTLHazardTrackingMode hazardTrackingMode;
@property(nonatomic, getter=isFramebufferOnly) BOOL framebufferOnly;
@property(nonatomic, getter=isAliasable) BOOL aliasable;
@property(nonatomic, strong) id parentTexture, buffer, heap;
@end
@implementation FPFixtureTexture
@end

@interface FPFixtureDrawable : NSObject
@property(nonatomic, strong) FPFixtureTexture *texture;
@property(nonatomic, weak) id layer;
@property(nonatomic) NSUInteger drawableID;
@property(nonatomic) CFTimeInterval presentedTime;
@property(nonatomic, strong) NSMutableArray *handlers;
@property(nonatomic) BOOL keepHandlers;
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler;
- (void)fire:(double)hostTime;
@end
@implementation FPFixtureDrawable
- (instancetype)init { if ((self = [super init])) _handlers = [NSMutableArray array]; return self; }
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler { [self.handlers addObject:[handler copy]]; }
- (void)fire:(double)hostTime {
    @autoreleasepool {
        self.presentedTime = hostTime;
        NSArray *handlers = [self.handlers copy];
        if (!self.keepHandlers) [self.handlers removeAllObjects];
        for (MTLDrawablePresentedHandler handler in handlers) handler((id<MTLDrawable>)self);
    }
}
@end

@interface FPFixtureLayer : NSObject {
@public
    std::mutex availableMutex;
    std::deque<FPFixtureDrawable *> available;
    std::atomic<unsigned> acquireCalls;
    dispatch_semaphore_t acquireEntered, acquireRelease;
    bool blockAcquire;
}
@property(nonatomic, strong) id device;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) CGSize drawableSize;
@property(nonatomic) NSUInteger maximumDrawableCount;
@property(nonatomic) BOOL allowsNextDrawableTimeout, presentsWithTransaction, framebufferOnly;
- (id<CAMetalDrawable>)nextDrawable;
- (void)push:(FPFixtureDrawable *)drawable;
@end
@implementation FPFixtureLayer
- (instancetype)init {
    if ((self = [super init])) {
        acquireCalls.store(0); blockAcquire = false;
        acquireEntered = dispatch_semaphore_create(0); acquireRelease = dispatch_semaphore_create(0);
    }
    return self;
}
- (void)push:(FPFixtureDrawable *)drawable {
    std::lock_guard<std::mutex> lock(availableMutex); available.push_back(drawable);
}
- (id<CAMetalDrawable>)nextDrawable {
    acquireCalls.fetch_add(1);
    FPFixtureDrawable *drawable = nil;
    {
        std::lock_guard<std::mutex> lock(availableMutex);
        if (!available.empty()) { drawable = available.front(); available.pop_front(); }
    }
    if (blockAcquire) {
        dispatch_semaphore_signal(acquireEntered);
        // A deterministic bounded CPU stand-in for Metal's one-second timeout.
        dispatch_semaphore_wait(acquireRelease, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC));
    }
    return (id<CAMetalDrawable>)drawable;
}
@end

@interface FPFixtureEncoder : NSObject
@property(nonatomic, copy) NSString *label;
@property(nonatomic, strong) id pipeline, generated;
@property(nonatomic) unsigned drawCalls, endCalls;
@property(nonatomic) MTLViewport viewport;
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setViewport:(MTLViewport)viewport;
- (void)setCullMode:(MTLCullMode)cull;
- (void)drawPrimitives:(MTLPrimitiveType)type vertexStart:(NSUInteger)start vertexCount:(NSUInteger)count;
- (void)endEncoding;
@end
@implementation FPFixtureEncoder
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline { self.pipeline = pipeline; }
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index {
    assert(index == 0); self.generated = texture;
}
- (void)setCullMode:(MTLCullMode)cull { assert(cull == MTLCullModeNone); }
- (void)drawPrimitives:(MTLPrimitiveType)type vertexStart:(NSUInteger)start vertexCount:(NSUInteger)count {
    assert(type == MTLPrimitiveTypeTriangle && start == 0 && count == 3); ++self.drawCalls;
}
- (void)endEncoding { ++self.endCalls; }
@end

@interface FPFixtureQueue : NSObject
@property(nonatomic, strong) id device;
@end
@implementation FPFixtureQueue
@end

@interface FPFixtureCB : NSObject
@property(nonatomic, strong) id device;
@property(nonatomic, strong) FPFixtureQueue *commandQueue;
@property(nonatomic) BOOL retainedReferences, failEncoder;
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic) double GPUStartTime;
@property(nonatomic) double GPUEndTime;
@property(nonatomic, strong) NSError *error;
@property(nonatomic, strong) FPFixtureEncoder *encoder;
@property(nonatomic, strong) FPFixtureTexture *target;
@property(nonatomic, strong) NSMutableArray *handlers;
@property(nonatomic) unsigned commitCalls, encoderCalls;
@property(nonatomic) BOOL keepHandlers;
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)pass;
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler;
- (void)finish:(bool)okay;
- (void)commit;
@end
@implementation FPFixtureCB
- (instancetype)init {
    if ((self = [super init])) { _handlers = [NSMutableArray array]; _encoder = [FPFixtureEncoder new]; }
    return self;
}
- (id<MTLRenderCommandEncoder>)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor *)pass {
    ++self.encoderCalls;
    assert(pass.colorAttachments[0].loadAction == MTLLoadActionDontCare);
    assert(pass.colorAttachments[0].storeAction == MTLStoreActionStore);
    self.target = (FPFixtureTexture *)pass.colorAttachments[0].texture;
    return self.failEncoder ? nil : (id<MTLRenderCommandEncoder>)self.encoder;
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler { [self.handlers addObject:[handler copy]]; }
- (void)finish:(bool)okay {
    @autoreleasepool {
        self.status = okay ? MTLCommandBufferStatusCompleted : MTLCommandBufferStatusError;
        self.error = okay ? nil : [NSError errorWithDomain:@"fixture" code:1 userInfo:nil];
        NSArray *handlers = [self.handlers copy]; if (!self.keepHandlers) [self.handlers removeAllObjects];
        for (MTLCommandBufferHandler handler in handlers) handler((id<MTLCommandBuffer>)self);
    }
}
- (void)commit { ++self.commitCalls; }
@end

struct PresentCall { uintptr_t cb; NSUInteger drawableID; double time; };
struct LeaseToken {
    std::shared_ptr<std::atomic<unsigned>> destroyed;
    explicit LeaseToken(std::shared_ptr<std::atomic<unsigned>> d) : destroyed(std::move(d)) {}
    ~LeaseToken() { destroyed->fetch_add(1); }
};
struct FixtureFrame {
    __strong FPFixtureCB *cb = nil;
    __strong FPFixtureDrawable *real = nil;
    __strong FPFixtureTexture *generated = nil;
};

struct Harness {
    P::Options options;
    __strong NSObject *device = [NSObject new], *pipeline = [NSObject new];
    __strong FPFixtureLayer *layer = [FPFixtureLayer new];
    std::shared_ptr<std::atomic<double>> clock = std::make_shared<std::atomic<double>>(1000);
    std::shared_ptr<std::vector<PresentCall>> calls = std::make_shared<std::vector<PresentCall>>();
    std::shared_ptr<std::atomic<unsigned>> scopedAcquisitions = std::make_shared<std::atomic<unsigned>>(0);
    std::unique_ptr<P::Scheduler> scheduler;
    Harness(unsigned maximumFrames = 1800, double maximumSeconds = 30, bool customAcquire = false,
            unsigned readinessLeadSourceIntervals = 2) {
        options.width = 16; options.height = 8;
        options.maximumSourceFrames = maximumFrames; options.maximumSeconds = maximumSeconds;
        options.readinessLeadSourceIntervals = readinessLeadSourceIntervals;
        layer.device = device; layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.drawableSize = CGSizeMake(options.width, options.height);
        layer.maximumDrawableCount = 3; layer.allowsNextDrawableTimeout = YES;
        auto sharedClock = clock; auto sharedCalls = calls; auto sharedAcquisitions = scopedAcquisitions;
        P::AcquireDrawable acquire = nil;
        if (customAcquire) acquire = ^id<CAMetalDrawable>(CAMetalLayer *target) {
            sharedAcquisitions->fetch_add(1); return [target nextDrawable];
        };
        scheduler = P::Scheduler::CreateForTesting((id<MTLDevice>)device, (CAMetalLayer *)layer,
            options, (id<MTLRenderPipelineState>)pipeline,
            ^(id<MTLCommandBuffer> cb, id<CAMetalDrawable> drawable, double time) {
                sharedCalls->push_back({reinterpret_cast<uintptr_t>((__bridge void *)cb), drawable.drawableID, time});
            }, ^double { return sharedClock->load(); }, nullptr, acquire);
        assert(scheduler);
    }
    FPFixtureTexture *texture(bool generated) const {
        FPFixtureTexture *t = [FPFixtureTexture new]; t.device = device;
        t.width = options.width; t.height = options.height;
        t.depth = t.sampleCount = t.arrayLength = t.mipmapLevelCount = 1;
        t.textureType = MTLTextureType2D;
        t.pixelFormat = generated ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatBGRA8Unorm;
        t.storageMode = generated ? MTLStorageModePrivate : MTLStorageModeShared;
        t.usage = generated ? MTLTextureUsageShaderRead : MTLTextureUsageRenderTarget;
        t.hazardTrackingMode = MTLHazardTrackingModeTracked;
        return t;
    }
    FPFixtureDrawable *drawable(NSUInteger identity) const {
        auto *d = [FPFixtureDrawable new]; d.texture = texture(false); d.layer = layer;
        d.drawableID = identity; return d;
    }
    FixtureFrame frame(NSUInteger identity) const {
        FixtureFrame f; f.real = drawable(identity); f.generated = texture(true);
        f.cb = [FPFixtureCB new]; f.cb.device = device; f.cb.commandQueue = [FPFixtureQueue new];
        f.cb.commandQueue.device = device; f.cb.retainedReferences = YES;
        return f;
    }
    void armAndWarm(FPFixtureDrawable *spare) {
        if (spare) [layer push:spare];
        assert(scheduler->arm(*clock)); assert(scheduler->drainAcquisitionForTesting());
        auto warm = scheduler->trySchedule(nil, nil, (CAMetalLayer *)layer, nil, {}, 1, *clock);
        assert(!warm.scheduled && warm.callerMustPresentOriginal && warm.reason == P::Reason::Warmup);
        // A nil spare makes warmup enqueue another bounded acquisition. Finish
        // that fixture worker before asserting a specific fallback reason;
        // production deliberately permits an immediate metadata-busy fallback.
        assert(scheduler->drainAcquisitionForTesting());
    }
    void advance() { clock->store(clock->load() + 1.0 / 60.0); }
    P::Result request(FixtureFrame &f, uint64_t ordinal, std::shared_ptr<void> lease) {
        return scheduler->trySchedule((id<MTLCommandBuffer>)f.cb, (id<CAMetalDrawable>)f.real,
            (CAMetalLayer *)layer, (id<MTLTexture>)f.generated, std::move(lease), ordinal, *clock);
    }
};

static uint64_t Count(NSDictionary *status, NSString *key) { return [status[key] unsignedLongLongValue]; }
static bool Active(NSDictionary *status) { return [status[@"active"] boolValue]; }
static std::shared_ptr<LeaseToken> Lease(const std::shared_ptr<std::atomic<unsigned>> &destroyed) {
    return std::make_shared<LeaseToken>(destroyed);
}

static void TimingTests() {
    using UFRFramePresentV1::Detail::PlanTimes;
    const double delta = 1.0 / 60.0;
    auto a = PlanTimes(1000, delta, 1000, 0);
    assert(a.valid && !a.late);
    assert(std::abs(a.generated - (1000 + 2 * delta)) < 1.e-9);
    assert(std::abs(a.real - (1000 + 2.5 * delta)) < 1.e-9);
    const auto shorter = PlanTimes(1000, delta, 1000, 0, 1);
    assert(shorter.valid && std::abs(shorter.generated-(1000+delta))<1.e-9);
    assert(std::abs(shorter.real-(1000+1.5*delta))<1.e-9);
    const auto preserved = PlanTimes(1000, delta, 1000, 0, 2);
    assert(preserved.valid && preserved.generated==a.generated && preserved.real==a.real);
    assert(!PlanTimes(1000,delta,1000,0,0).valid);
    assert(!PlanTimes(1000,delta,1000,0,3).valid);
    auto b = PlanTimes(1000 + delta, delta, 1000 + delta, a.real);
    assert(b.valid && b.generated > a.real && b.real > b.generated);
    assert(std::abs(b.generated-a.real-delta/2)<1.e-9);
    auto late = PlanTimes(1000, delta, 1000 + delta, 0);
    assert(late.valid && late.late && std::abs(late.generated-(1000+3*delta))<1.e-9);
    assert(std::abs(late.real - late.generated - delta / 2) < 1.e-9);
    assert(!PlanTimes(1000, delta, 1000, 1001).valid);
    assert(PlanTimes(1000,delta,1000,1000+2*delta).valid);
    assert(!PlanTimes(1000,delta,1000,1000+2*delta+.00001).valid);
    // Captured game ordinal16620: both original targets preceded GPU end.
    // Arithmetic regression only; this does not predict new runtime timing.
    const auto captured=PlanTimes(161563.01208400005,.017376791685819626,161563.0238129167,0);
    assert(captured.valid&&captured.generated>161563.03838412501);
    for (double invalid : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity()})
        assert(!PlanTimes(1000, invalid, 1000, 0).valid);
    assert(!PlanTimes(1000, delta, 1001, 0).valid);
    assert(!PlanTimes(1001, delta, 1000, 0).valid);
    puts("PASS: bounded future readiness lead, alternating targets, captured missed-GPU-deadline regression, invalid clock rejection");
}

static void LifecycleAndTelemetryTests() {
    Harness h; auto *spare = h.drawable(100); h.armAndWarm(spare); h.advance();
    auto frame = h.frame(99); auto destroyed = std::make_shared<std::atomic<unsigned>>(0);
    auto output = Lease(destroyed); auto result = h.request(frame, 2, output); output.reset();
    assert(result.scheduled && !result.callerMustPresentOriginal);
    assert(h.calls->size() == 2 && (*h.calls)[0].drawableID == 100 && (*h.calls)[1].drawableID == 99);
    assert((*h.calls)[0].cb == (*h.calls)[1].cb && frame.cb.commitCalls == 0);
    assert(frame.cb.target == spare.texture && frame.cb.encoder.generated == frame.generated);
    assert(frame.cb.encoder.drawCalls == 1 && frame.cb.encoder.endCalls == 1);
    NSDictionary *status = h.scheduler->status();
    assert(Count(status, @"presentRequests") == 2 && Count(status, @"acceptedPairs") == 1);
    assert(Count(status, @"presentedCallbacks") == 0 && Count(status, @"gpuCompletedPairs") == 0);
    assert(Count(status, @"presentedRealFrames") == 0 && Count(status, @"presentedGeneratedFrames") == 0);
    assert(![status[@"validated120Hz"] boolValue] && destroyed->load() == 0);
    [frame.cb finish:true];
    assert(Count(h.scheduler->status(), @"gpuCompletedPairs") == 1 && destroyed->load() == 1);
    // Arrival order is arbitrary; actual host times determine display order.
    [frame.real fire:result.realTargetTime]; assert(destroyed->load() == 1);
    [spare fire:result.generatedTargetTime]; assert(destroyed->load() == 1);
    status = h.scheduler->status(true);
    assert(Count(status, @"pendingPairs") == 0 && Count(status, @"presentedCallbacks") == 2);
    assert(Count(status, @"presentedRealFrames") == 1 && Count(status, @"presentedGeneratedFrames") == 1);
    assert(Count(status, @"timingFailures") == 0 && [status[@"observations"] count] == 2);
    assert(std::abs([status[@"actualPresentedHz"] doubleValue] - 120) < 1.e-6);
    assert([status[@"actualWindowSeconds"] doubleValue] < .009); // Small evidence window, never a 120 claim.

    Harness reverse; auto *spare2 = reverse.drawable(202); reverse.armAndWarm(spare2); reverse.advance();
    auto second = reverse.frame(201); auto destroyed2 = std::make_shared<std::atomic<unsigned>>(0);
    auto r = reverse.request(second, 2, Lease(destroyed2));
    [spare2 fire:r.generatedTargetTime]; [second.real fire:r.realTargetTime];
    assert(destroyed2->load() == 0 && Count(reverse.scheduler->status(), @"pendingPairs") == 1);
    reverse.scheduler->stop(); [second.cb finish:true];
    assert(destroyed2->load() == 1 && Count(reverse.scheduler->status(), @"pendingPairs") == 0);

    // Metal may retain handler blocks after invoking them. Resource bounds must
    // follow observed completion, rather than waiting for callback-block release.
    Harness retained; auto *spare3 = retained.drawable(302); retained.armAndWarm(spare3); retained.advance();
    auto third = retained.frame(301); auto destroyed3 = std::make_shared<std::atomic<unsigned>>(0);
    third.cb.keepHandlers = spare3.keepHandlers = third.real.keepHandlers = YES;
    auto r3 = retained.request(third, 2, Lease(destroyed3));
    [third.cb finish:true]; [spare3 fire:r3.generatedTargetTime]; [third.real fire:r3.realTargetTime];
    assert(destroyed3->load() == 1 && Count(retained.scheduler->status(), @"pendingPairs") == 0);
    puts("PASS: two unique present requests on caller CB; no commit; actual-only counters; terminal GPU resource release and independent display accounting");
}

static void GPUResourceReleaseTests() {
    Harness h; auto *spare=h.drawable(802);h.armAndWarm(spare);h.advance();
    FixtureFrame f;P::Result result;__weak FPFixtureTexture *weakSource=nil;
    auto destroyed=std::make_shared<std::atomic<unsigned>>(0);
    @autoreleasepool {
        f=h.frame(801);weakSource=f.generated;
        f.cb.keepHandlers=spare.keepHandlers=f.real.keepHandlers=YES;
        result=h.request(f,2,Lease(destroyed));
        assert(result.scheduled&&destroyed->load()==0);
        // The fake encoder does not execute GPU reads. Remove fixture-owned
        // references so weakSource observes the production Lifetime itself.
        f.generated=nil;f.cb.encoder.generated=nil;
    }
    assert(weakSource!=nil);
    const auto notify=[&](id<MTLCommandBuffer> reported) {
        NSArray *handlers=[f.cb.handlers copy];
        for(MTLCommandBufferHandler handler in handlers)handler(reported);
    };
    notify(nil);
    for(auto state:{MTLCommandBufferStatusNotEnqueued,MTLCommandBufferStatusEnqueued,
                    MTLCommandBufferStatusCommitted,MTLCommandBufferStatusScheduled}) {
        f.cb.status=state;notify((id<MTLCommandBuffer>)f.cb);
        const auto status=h.scheduler->status();
        assert(weakSource!=nil&&destroyed->load()==0&&Count(status,@"gpuCompletedPairs")==0&&
               Count(status,@"gpuErrorPairs")==0&&Count(status,@"pendingPairs")==1&&Active(status));
    }
    // Same-CB copy is the final GPU consumer. Display callback metadata must
    // remain pending, while the source texture lease is no longer needed.
    [f.cb finish:true];
    assert(weakSource==nil&&destroyed->load()==1&&Count(h.scheduler->status(),@"pendingPairs")==1);
    assert(Count(h.scheduler->status(),@"presentedCallbacks")==0);
    [f.cb finish:true];
    assert(destroyed->load()==1&&Count(h.scheduler->status(),@"gpuCompletedPairs")==1);
    [f.real fire:result.realTargetTime];
    assert(Count(h.scheduler->status(),@"pendingPairs")==1);
    [spare fire:result.generatedTargetTime];
    assert(Count(h.scheduler->status(),@"pendingPairs")==0&&destroyed->load()==1);

    // An external retained completion block still owns an unsubmitted copy.
    // stop/destruction and display-block disposal cannot consume that hold.
    auto abandoned=std::make_shared<std::atomic<unsigned>>(0);
    NSArray *retainedCompletion=nil;
    @autoreleasepool {
        Harness cancel;auto *unused=cancel.drawable(812);cancel.armAndWarm(unused);cancel.advance();
        auto unsubmitted=cancel.frame(811);
        const auto scheduled=cancel.request(unsubmitted,2,Lease(abandoned));assert(scheduled.scheduled);
        retainedCompletion=[unsubmitted.cb.handlers copy];
        for(MTLCommandBufferHandler handler in retainedCompletion)handler((id<MTLCommandBuffer>)unsubmitted.cb);
        auto status=cancel.scheduler->status();
        assert(abandoned->load()==0&&Count(status,@"gpuCompletedPairs")==0&&
               Count(status,@"gpuErrorPairs")==0&&Count(status,@"pendingPairs")==1);
        assert(cancel.scheduler->drainAcquisitionForTesting());cancel.scheduler->stop();cancel.scheduler.reset();
        [unsubmitted.cb.handlers removeAllObjects];
        [unused.handlers removeAllObjects];[unsubmitted.real.handlers removeAllObjects];
        unsubmitted.cb=nil;
        assert(abandoned->load()==0);
    }
    assert(abandoned->load()==0);retainedCompletion=nil;assert(abandoned->load()==1);
    puts("PASS: nil/nonterminal completion cannot release or publish GPU completion; terminal copy releases resources before display metadata finishes");
}

static void LeadChoiceSchedulerTest() {
    Harness h(1800,30,false,1);auto* spare=h.drawable(100);
    h.armAndWarm(spare);h.advance();auto f=h.frame(99);
    const auto result=h.request(f,2,std::make_shared<int>(1));
    const double delta=1.0/60.0,now=h.clock->load();
    assert(result.scheduled&&std::abs(result.generatedTargetTime-now-delta)<1.e-9);
    assert(std::abs(result.realTargetTime-now-1.5*delta)<1.e-9);
    assert(Count(h.scheduler->status(),@"readinessLeadSourceIntervals")==1);
    [f.cb finish:true];[spare fire:result.generatedTargetTime];[f.real fire:result.realTargetTime];
    assert(Count(h.scheduler->status(),@"pendingPairs")==0);
    puts("PASS: explicit shorter lead reaches the real scheduler targets and preserves completion ownership");
}

static void TwoSlotAndFallbackTests() {
    Harness h; auto *a = h.drawable(100), *b = h.drawable(200), *c = h.drawable(300);
    [h.layer push:b]; // Place a first before arm's acquisition.
    { std::lock_guard<std::mutex> lock(h.layer->availableMutex); h.layer->available.push_front(a); }
    h.armAndWarm(nil); h.advance(); auto first = h.frame(99);
    auto token = std::make_shared<int>(7); auto r1 = h.request(first, 2, token);
    assert(r1.scheduled && h.scheduler->drainAcquisitionForTesting());
    assert(Count(h.scheduler->status(), @"spareReady") == 1 && h.layer->acquireCalls.load() == 2);
    h.advance(); auto second = h.frame(199); auto r2 = h.request(second, 3, token);
    assert(r2.scheduled && Count(h.scheduler->status(), @"pendingPairs") == 2);
    assert(h.scheduler->drainAcquisitionForTesting() && h.layer->acquireCalls.load() == 2);
    h.advance(); auto third = h.frame(299); auto fallback = h.request(third, 4, token);
    assert(!fallback.scheduled && fallback.callerMustPresentOriginal && fallback.reason == P::Reason::InFlight);
    assert(fallback.minimumOriginalPresentTime >= r2.realTargetTime);
    assert(h.scheduler->minimumFallbackTime() >= r2.realTargetTime);
    assert(third.cb.encoderCalls == 0 && h.calls->size() == 4 && third.cb.commitCalls == 0);
    [h.layer push:c]; [first.cb finish:true]; [a fire:r1.generatedTargetTime]; [first.real fire:r1.realTargetTime];
    assert(h.scheduler->drainAcquisitionForTesting());
    assert(Count(h.scheduler->status(), @"pendingPairs") == 1 && Count(h.scheduler->status(), @"spareReady") == 1);
    assert(Count(h.scheduler->status(), @"peakPendingPairs") == 2);
    [b fire:r2.generatedTargetTime]; [second.real fire:r2.realTargetTime]; [second.cb finish:true];
    assert(Count(h.scheduler->status(), @"pendingPairs") == 0);

    Harness noSpare; noSpare.armAndWarm(nil); noSpare.advance(); auto f = noSpare.frame(1);
    const auto before = std::chrono::steady_clock::now();
    auto missing = noSpare.request(f, 2, token);
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
    assert(missing.reason == P::Reason::NoSpare && missing.callerMustPresentOriginal && elapsed < .05);
    assert(f.cb.encoderCalls == 0 && noSpare.calls->empty());
    puts("PASS: immediate reacquisition; two-pair cap; no acquisition when full; fallback timestamp clamp; no-spare immediate fallback");
}

template <typename Mutator> static void InvalidFrame(Mutator mutate) {
    Harness h; auto *spare = h.drawable(10); h.armAndWarm(spare); h.advance(); auto f = h.frame(9);
    mutate(h, f); auto result = h.request(f, 2, std::make_shared<int>(1));
    assert(result.reason == P::Reason::InvalidInput && result.callerMustPresentOriginal && !result.scheduled);
    assert(!Active(h.scheduler->status()) && h.calls->empty() && f.cb.encoderCalls == 0);
}

static void ValidationAndFailureTests() {
    P::Options options; assert(P::Detail::ValidOptions(options));
    assert(options.readinessLeadSourceIntervals==2);
    options.readinessLeadSourceIntervals=1;assert(P::Detail::ValidOptions(options));
    options.readinessLeadSourceIntervals=0;assert(!P::Detail::ValidOptions(options));
    options.readinessLeadSourceIntervals=3;assert(!P::Detail::ValidOptions(options));
    options.readinessLeadSourceIntervals=2;
    options.maximumSourceFrames = 1801; assert(!P::Detail::ValidOptions(options)); options.maximumSourceFrames = 1800;
    options.maximumSeconds = 30.001; assert(!P::Detail::ValidOptions(options)); options.maximumSeconds = 30;
    options.width = 0; assert(!P::Detail::ValidOptions(options));
    InvalidFrame([](Harness &, FixtureFrame &f) { f.cb.retainedReferences = NO; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.cb.status = MTLCommandBufferStatusCommitted; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.cb.device = [NSObject new]; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.cb.commandQueue.device = [NSObject new]; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.pixelFormat = MTLPixelFormatBGRA8Unorm; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.storageMode = MTLStorageModeShared; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.usage = MTLTextureUsageShaderWrite; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.hazardTrackingMode = MTLHazardTrackingModeUntracked; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.aliasable = YES; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.generated.heap = [NSObject new]; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.real.texture.framebufferOnly = YES; });
    InvalidFrame([](Harness &, FixtureFrame &f) { f.real.texture.width = 8; });
    InvalidFrame([](Harness &h, FixtureFrame &) { h.layer.maximumDrawableCount = 2; });
    InvalidFrame([](Harness &h, FixtureFrame &) { h.layer.allowsNextDrawableTimeout = NO; });
    InvalidFrame([](Harness &h, FixtureFrame &) { h.layer.presentsWithTransaction = YES; });

    Harness duplicate; duplicate.armAndWarm(duplicate.drawable(10)); duplicate.advance(); auto dup = duplicate.frame(10);
    auto result = duplicate.request(dup, 2, std::make_shared<int>(1));
    assert(result.reason == P::Reason::DuplicateDrawable && dup.cb.encoderCalls == 0 && duplicate.calls->empty());

    Harness encoder; encoder.armAndWarm(encoder.drawable(10)); encoder.advance(); auto bad = encoder.frame(9);
    bad.cb.failEncoder = YES; auto failed = encoder.request(bad, 2, std::make_shared<int>(1));
    assert(failed.reason == P::Reason::Encoding && failed.callerMustPresentOriginal && encoder.calls->empty());
    assert(Count(encoder.scheduler->status(), @"pendingPairs") == 0 && !Active(encoder.scheduler->status()));
    puts("PASS: retained classic CB, matching queue/device/texture/layer, resource access, unique IDs, pool/timeout/transaction, encoding fallback and hard budget guards");
}

static void BoundedStopAndClockTests() {
    Harness h; h.layer->blockAcquire = true;
    __weak FPFixtureDrawable *canceledSpare = nil;
    @autoreleasepool {
        // The C++ fixture factory returns an autoreleased Objective-C object.
        // Drain its factory return before checking the scheduler's ownership;
        // otherwise -O0 tests the outer pool rather than cancellation cleanup.
        auto *spare = h.drawable(12); [h.layer push:spare]; canceledSpare = spare;
    }
    assert(h.scheduler->arm(*h.clock));
    assert(!dispatch_semaphore_wait(h.layer->acquireEntered, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 250)));
    const auto before = std::chrono::steady_clock::now(); h.scheduler->stop();
    assert(std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count() < .05);
    dispatch_semaphore_signal(h.layer->acquireRelease); assert(h.scheduler->drainAcquisitionForTesting());
    assert(!Active(h.scheduler->status()) && Count(h.scheduler->status(), @"spareReady") == 0);
    assert(Count(h.scheduler->status(), @"discardedSpares") == 1 && !h.scheduler->arm(*h.clock));
    assert(canceledSpare == nil);

    Harness scoped(1800, 30, true); scoped.armAndWarm(scoped.drawable(20));
    assert(scoped.scopedAcquisitions->load() == 1);

    Harness sourceLimit(3); sourceLimit.armAndWarm(nil); auto limitFrame = sourceLimit.frame(9);
    limitFrame.generated = nil;
    for (uint64_t ordinal = 2; ordinal <= 3; ++ordinal) {
        sourceLimit.advance();
        assert(sourceLimit.request(limitFrame, ordinal, {}).reason == P::Reason::NoGenerated);
    }
    sourceLimit.advance();
    assert(sourceLimit.request(limitFrame, 4, {}).reason == P::Reason::SourceLimit);
    assert(Count(sourceLimit.scheduler->status(), @"sourceFrames") == 3 && !Active(sourceLimit.scheduler->status()));

    Harness contention(2); contention.armAndWarm(contention.drawable(22)); contention.advance();
    auto contendedFrame = contention.frame(21); auto *target = contention.scheduler.get();
    dispatch_semaphore_t entered = dispatch_semaphore_create(0), release = dispatch_semaphore_create(0);
    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        target->withMetadataLockForTesting(^{
            dispatch_semaphore_signal(entered);
            dispatch_semaphore_wait(release, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 250));
        });
        dispatch_semaphore_signal(finished);
    });
    assert(!dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 250)));
    const auto busyStart = std::chrono::steady_clock::now();
    auto busy = contention.request(contendedFrame, 2, std::make_shared<int>(1));
    assert(!busy.scheduled && busy.callerMustPresentOriginal && busy.reason == P::Reason::InFlight);
    assert(std::chrono::duration<double>(std::chrono::steady_clock::now() - busyStart).count() < .05);
    dispatch_semaphore_signal(release);
    assert(!dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 250)));
    contention.advance();
    assert(contention.request(contendedFrame, 3, std::make_shared<int>(1)).reason == P::Reason::SourceLimit);
    assert(Count(contention.scheduler->status(), @"metadataBusyFallbacks") == 1);
    assert(Count(contention.scheduler->status(), @"sourceRequestBudgetUsed") == 2);

    Harness automatic(1800, .01); automatic.armAndWarm(automatic.drawable(21));
    dispatch_semaphore_t timerWait = dispatch_semaphore_create(0);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 50),
        dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ dispatch_semaphore_signal(timerWait); });
    assert(!dispatch_semaphore_wait(timerWait, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC * 250)));
    assert(!Active(automatic.scheduler->status()) && Count(automatic.scheduler->status(), @"spareReady") == 0);

    Harness deadline; deadline.armAndWarm(deadline.drawable(11)); deadline.clock->store(deadline.clock->load() + 30);
    auto f = deadline.frame(9); auto timedOut = deadline.request(f, 2, std::make_shared<int>(1));
    assert(timedOut.reason == P::Reason::Deadline && !Active(deadline.scheduler->status()) && deadline.calls->empty());

    Harness continuity; continuity.armAndWarm(continuity.drawable(11)); continuity.advance(); auto c = continuity.frame(9);
    assert(continuity.request(c, 3, std::make_shared<int>(1)).reason == P::Reason::Discontinuity);
    continuity.advance(); assert(continuity.request(c, 3, std::make_shared<int>(1)).reason == P::Reason::Clock);
    continuity.advance(); c.generated = nil;
    assert(continuity.request(c, 4, std::make_shared<int>(1)).reason == P::Reason::NoGenerated);
    puts("PASS: blocked-worker stop and pool release; scoped acquisition; one-shot arm; contention fallback counts against cap; automatic deadline; clock/continuity/no-generated fallback");
}

static void ObservedFailuresAndDestructionTests() {
    Harness skipped; auto *spare = skipped.drawable(10); skipped.armAndWarm(spare); skipped.advance(); auto f = skipped.frame(9);
    auto destroyed = std::make_shared<std::atomic<unsigned>>(0); auto r = skipped.request(f, 2, Lease(destroyed));
    [spare fire:0];
    assert(!Active(skipped.scheduler->status()) && Count(skipped.scheduler->status(), @"presentedGeneratedFrames") == 0);
    assert(Count(skipped.scheduler->status(), @"skippedOrUnpresented") == 1 && destroyed->load() == 0);
    [f.real fire:r.realTargetTime]; [f.cb finish:true]; assert(destroyed->load() == 1);

    Harness reversed; auto *s2 = reversed.drawable(20); reversed.armAndWarm(s2); reversed.advance(); auto f2 = reversed.frame(19);
    auto r2 = reversed.request(f2, 2, std::make_shared<int>(1));
    [s2 fire:r2.realTargetTime]; [f2.real fire:r2.generatedTargetTime];
    assert(!Active(reversed.scheduler->status()) && Count(reversed.scheduler->status(), @"timingFailures") == 1);
    [f2.cb finish:true];

    Harness interleaved; auto *early = interleaved.drawable(51), *late = interleaved.drawable(61);
    [interleaved.layer push:late];
    { std::lock_guard<std::mutex> lock(interleaved.layer->availableMutex); interleaved.layer->available.push_front(early); }
    interleaved.armAndWarm(nil); interleaved.advance(); auto before = interleaved.frame(50);
    auto beforeResult = interleaved.request(before, 2, std::make_shared<int>(1));
    assert(interleaved.scheduler->drainAcquisitionForTesting());
    interleaved.advance(); auto after = interleaved.frame(60);
    auto afterResult = interleaved.request(after, 3, std::make_shared<int>(1));
    [early fire:beforeResult.generatedTargetTime + .03]; [before.real fire:beforeResult.realTargetTime + .03];
    [late fire:afterResult.generatedTargetTime]; [after.real fire:afterResult.realTargetTime];
    assert(!Active(interleaved.scheduler->status()) && Count(interleaved.scheduler->status(), @"timingFailures") >= 1);
    [before.cb finish:true]; [after.cb finish:true];

    Harness gpu; auto *s3 = gpu.drawable(30); gpu.armAndWarm(s3); gpu.advance(); auto f3 = gpu.frame(29);
    auto d3 = std::make_shared<std::atomic<unsigned>>(0); auto r3 = gpu.request(f3, 2, Lease(d3));
    [f3.cb finish:false]; assert(!Active(gpu.scheduler->status()) && Count(gpu.scheduler->status(), @"gpuErrorPairs") == 1);
    assert(Count(gpu.scheduler->status(), @"gpuCompletedPairs") == 0 && d3->load() == 1);
    [s3 fire:r3.generatedTargetTime]; [f3.real fire:r3.realTargetTime]; assert(d3->load() == 1);

    Harness destroyedScheduler; auto *s4 = destroyedScheduler.drawable(40);
    destroyedScheduler.armAndWarm(s4); destroyedScheduler.advance(); auto f4 = destroyedScheduler.frame(39);
    auto d4 = std::make_shared<std::atomic<unsigned>>(0); auto r4 = destroyedScheduler.request(f4, 2, Lease(d4));
    assert(destroyedScheduler.scheduler->drainAcquisitionForTesting()); destroyedScheduler.scheduler.reset();
    [s4 fire:r4.generatedTargetTime]; [f4.cb finish:true]; assert(d4->load() == 1);
    [f4.real fire:r4.realTargetTime]; assert(d4->load() == 1);
    puts("PASS: zero/skip, reversed display timestamps and GPU error fail closed; callbacks remain safe after scheduler destruction");
}

#if !defined(UFR_FRAME_PRESENT_FIXTURE_NO_MAIN)
int main() {
    @autoreleasepool {
        TimingTests(); GPUResourceReleaseTests(); LifecycleAndTelemetryTests(); LeadChoiceSchedulerTest(); TwoSlotAndFallbackTests();
        ValidationAndFailureTests(); BoundedStopAndClockTests(); ObservedFailuresAndDestructionTests();
    }
    puts("PASS: CPU-only presentation scheduler fixture; no actual game/GPU/display or 120-Hz validation performed");
    return 0;
}
#endif
