// CPU-only production ownership/order, fake public GPU boundary.
#ifndef ULog
#include <cstring>
static void (*pairTimingLogProbe)() = nullptr;
static void FixtureLog(const char* format, ...) {
    if (pairTimingLogProbe && std::strcmp(format, "[GAME-FG] pair timing %s ordinal=%llu generated=%.9f real=%.9f deltaMs=%.3f genTarget=%.9f realTarget=%.9f") == 0)
        pairTimingLogProbe();
}
#define ULog(...) FixtureLog(__VA_ARGS__)
#endif
#define UFR_FRAME_PRESENT_FIXTURE_NO_MAIN 1
#include "frame-present-fixture.mm"
#include "UFROffscreenPresent.hpp"
#include <thread>
namespace O=UFROffscreenPresentV1;
static void PairTimingLogDoesNotHoldPresenterLock() {
    auto state = std::make_shared<O::Detail::State>();
    state->active = true;
    auto pair = std::make_shared<O::Detail::Record>();
    pair->ordinal = 1;
    pair->candidate = true;
    pair->generatedActual = 1.0;
    pair->realID = 2;
    auto* drawable = [FPFixtureDrawable new];
    drawable.drawableID = 2;
    drawable.presentedTime = 1.05;

    static std::mutex* presenterLock = nullptr;
    static bool logObserved = false, lockAvailable = false;
    presenterLock = &state->mutex;
    pairTimingLogProbe = +[] {
        logObserved = true;
        std::thread contender([] {
            lockAvailable = presenterLock->try_lock();
            if (lockAvailable) presenterLock->unlock();
        });
        contender.join();
    };
    O::Detail::Presented(state, pair, false, (id<MTLDrawable>)drawable);
    pairTimingLogProbe = nullptr;
    presenterLock = nullptr;
    assert(logObserved && lockAvailable && "synchronous pair timing logging must release the presenter lock");
    assert(!state->active && [state->failure isEqual:@"within-pair-actual-presentation-timing"]);
}

static void ProductTelemetryStaysBounded() {
    O::Detail::State product;
    product.product=true;
    constexpr size_t sampleCount=100000;
    for(size_t i=1;i<=sampleCount;i++) {
        auto record=std::make_shared<O::Detail::Record>();
        record->ordinal=i;
        O::Detail::RecordPair(product,record);
        O::Detail::RecordObservation(product,{i,i,false,double(i),double(i)});
        assert(O::Detail::RememberDrawableID(product,i));
    }
    assert(product.pairRecordCount==sampleCount&&product.records.size()==144);
    assert(product.records[0]->ordinal==1&&product.records[127]->ordinal==128);
    assert(product.records[128]->ordinal==sampleCount-15&&product.records.back()->ordinal==sampleCount);
    assert(product.observations.empty()&&product.recentObservations.size()==128);
    assert(product.recentObservations.back().ordinal==sampleCount);
    assert(product.actualIDs.size()==256&&!O::Detail::RememberDrawableID(product,sampleCount));
}
static void PairTimingTolerance(){
    constexpr double interval=1.0/120.0;
    assert(!O::Detail::TimingIsSoftSkip(interval)&&"nominal 120Hz pair is not a skip");
    assert(O::Detail::TimingIsSoftSkip(1.5*interval)&&"one-and-a-half-grid jitter is recoverable");
    assert(O::Detail::TimingIsSoftSkip(2.0*interval)&&"one missed grid is recoverable");
    assert(O::Detail::TimingIsSoftSkip(2.5*interval)&&"two-and-a-half-grid jitter is recoverable");
    assert(!O::Detail::TimingIsSoftSkip(3.0*interval)&&"three missed grids remain a hard failure");
    assert(!O::Detail::TimingIsSoftSkip(0)&&"non-positive presentation delta is never accepted");
    constexpr double productInterval=1.0/60.0;
    assert(!O::Detail::TimingIsSoftSkip(productInterval,productInterval)&&"nominal 60Hz product pair is not a skip");
    assert(O::Detail::TimingIsSoftSkip(.49*productInterval,productInterval)&&"half-grid ProMotion rounding is recoverable");
    assert(O::Detail::TimingIsSoftSkip(1.25*productInterval,productInterval)&&"60Hz product jitter is recoverable");
    assert(O::Detail::TimingIsSoftSkip(1.5*productInterval,productInterval)&&"60Hz product missed slot is recoverable");
    assert(!O::Detail::TimingIsSoftSkip(3.0*productInterval,productInterval)&&"large 60Hz product gap remains a hard failure");
}
struct OSCopy {
    __strong FPFixtureCB* cb=nil;
    __strong FPFixtureDrawable* drawable=nil;
    __strong id<MTLTexture> source=nil;
    __strong id<MTLTexture> fallback=nil;
    __strong id<MTLBuffer> validity=nil;
    __strong id waitEvent=nil;
    uint64_t waitValue=0;
    double time=0;
    bool guarded=false,rawGenerated=false;
};
struct OSSubmissions {
    std::mutex mutex;std::vector<OSCopy> values;
    std::vector<OSCopy> snapshot(){std::lock_guard<std::mutex> lock(mutex);return values;}
    void forgetSources(){std::lock_guard<std::mutex> lock(mutex);for(auto& c:values)c.source=nil;}
};
template<class F>static void OSAwait(F f){for(unsigned i=0;i<500&&!f();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));assert(f());}
struct OSHarness {
    Harness h;std::shared_ptr<OSSubmissions> copies=std::make_shared<OSSubmissions>();
    __strong FPFixtureQueue* presentQueue=[FPFixtureQueue new];
    std::unique_ptr<O::Presenter> p;
    OSHarness(bool product=false, O::P::AcquireDrawable acquire=nil,
              O::SubmitGuardedCopy guarded=nil,unsigned productHz=120){
        h.options.unbounded=product;
        auto* sources=[NSMutableArray array];auto* generated=[NSMutableArray array];
        for(unsigned i=0;i<3;i++){
            auto* a=h.drawable(1000+i).texture;
            a.usage=MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget;
            a.allocatedSize=24*1024*1024;
            [sources addObject:a];
            if(product)continue;
            auto* b=h.drawable(1100+i).texture;
            b.usage=a.usage;b.allocatedSize=a.allocatedSize;
            [generated addObject:b];
        }
        presentQueue.device=h.device;auto queue=presentQueue;auto target=copies;auto clk=h.clock;
        O::SubmitGuardedCopy guardedCopy=^bool(id<CAMetalDrawable>d,id<MTLTexture>rawGenerated,
            id<MTLTexture>nativeFallback,id<MTLBuffer>validity,double time,id<MTLEvent>waitEvent,
            uint64_t waitValue,MTLCommandBufferHandler done){
            auto* cb=[FPFixtureCB new];cb.commandQueue=queue;cb.device=queue.device;cb.keepHandlers=YES;
            [cb addCompletedHandler:done];
            {std::lock_guard<std::mutex> lock(target->mutex);
             target->values.push_back({cb,(FPFixtureDrawable*)d,rawGenerated,nativeFallback,validity,
                                       waitEvent,waitValue,time,true,true});}
            return guarded?guarded(d,rawGenerated,nativeFallback,validity,time,waitEvent,waitValue,done):true;
        };
        p=O::Presenter::CreateForTesting((id<MTLDevice>)h.device,(CAMetalLayer*)h.layer,h.options,
            sources,generated,(id<MTLRenderPipelineState>)h.pipeline,
            ^bool(id<CAMetalDrawable>d,id<MTLTexture>source,double time,bool rawGenerated,id<MTLEvent>waitEvent,uint64_t waitValue,MTLCommandBufferHandler done){
                auto* cb=[FPFixtureCB new];cb.commandQueue=queue;cb.device=queue.device;cb.keepHandlers=YES;
                [cb addCompletedHandler:done];
                {std::lock_guard<std::mutex> lock(target->mutex);
                 target->values.push_back({cb,(FPFixtureDrawable*)d,source,nil,nil,waitEvent,waitValue,time,false,rawGenerated});}
                return true;
            },
            ^double{return clk->load();},acquire,product,guardedCopy);
        assert(p);
        if(product)p->configureProductHz(productHz);
        assert(p->arm(*clk));
        assert(Count(p->status(),@"ownAllocatedBytes")==sources.count*24*1024*1024+generated.count*24*1024*1024);
    }
    id<CAMetalDrawable> source(){return p->sourceFactory()((CAMetalLayer*)h.layer);}
    void actual(NSUInteger identity){[h.layer push:h.drawable(identity)];}
    void waitCopies(unsigned n){OSAwait([&]{return copies->snapshot().size()>=n;});}
    void finishAll(){for(auto& c:copies->snapshot())[c.cb finish:true];}
    void showAll(){for(auto& c:copies->snapshot())if(!c.drawable.presentedTime)[c.drawable fire:c.time];}
};

static void PresentTimingPair(const std::shared_ptr<O::Detail::State>& state,uint64_t ordinal,double delta) {
    auto pair=std::make_shared<O::Detail::Record>();
    pair->ordinal=ordinal;pair->candidate=true;pair->generatedID=ordinal*2;pair->realID=ordinal*2+1;
    auto* generated=[FPFixtureDrawable new];generated.drawableID=pair->generatedID;generated.presentedTime=10000+ordinal;
    auto* real=[FPFixtureDrawable new];real.drawableID=pair->realID;real.presentedTime=generated.presentedTime+delta;
    O::Detail::Presented(state,pair,true,(id<MTLDrawable>)generated);
    O::Detail::Presented(state,pair,false,(id<MTLDrawable>)real);
}

static void ProductPairTimingThresholdResetsAfterRecovery(){
    auto state=std::make_shared<O::Detail::State>();
    state->product=true;state->active=true;state->productPeriod=1.0/60.0;
    uint64_t ordinal=1;
    for(unsigned i=0;i<5;i++)PresentTimingPair(state,ordinal++,state->productPeriod*5.0);
    assert(state->active&&state->consecutiveHardTimingFailures==5);
    PresentTimingPair(state,ordinal++,state->productPeriod);
    assert(state->active&&state->consecutiveHardTimingFailures==0&&
           "a healthy product pair resets the hard timing streak");
    for(unsigned i=0;i<5;i++)PresentTimingPair(state,ordinal++,state->productPeriod*5.0);
    assert(state->active&&state->consecutiveHardTimingFailures==5);
    PresentTimingPair(state,ordinal++,state->productPeriod*1.5);
    assert(state->active&&state->consecutiveHardTimingFailures==0&&state->recoverableTimingJitter==1);
    for(unsigned i=0;i<5;i++)PresentTimingPair(state,ordinal++,state->productPeriod*5.0);
    assert(state->active);
    PresentTimingPair(state,ordinal,state->productPeriod*5.0);
    assert(!state->active&&[state->failure isEqual:@"within-pair-actual-presentation-timing"]);
    assert(state->hardTimingFailures==16&&state->peakConsecutiveHardTimingFailures==6);
}

static void ProductNonfinitePairTimingUsesHardStreak(){
    auto state=std::make_shared<O::Detail::State>();
    state->product=true;state->active=true;state->productPeriod=1.0/60.0;
    for(uint64_t ordinal=1;ordinal<=5;ordinal++) {
        auto pair=std::make_shared<O::Detail::Record>();
        pair->ordinal=ordinal;pair->candidate=true;pair->generatedID=ordinal*2;pair->realID=ordinal*2+1;
        auto* generated=[FPFixtureDrawable new];
        generated.drawableID=pair->generatedID;generated.presentedTime=std::numeric_limits<double>::quiet_NaN();
        auto* real=[FPFixtureDrawable new];
        real.drawableID=pair->realID;real.presentedTime=20000+ordinal;
        O::Detail::Presented(state,pair,true,(id<MTLDrawable>)generated);
        O::Detail::Presented(state,pair,false,(id<MTLDrawable>)real);
    }
    assert(state->active&&state->hardTimingFailures==5&&state->consecutiveHardTimingFailures==5);
    auto pair=std::make_shared<O::Detail::Record>();
    pair->ordinal=6;pair->candidate=true;pair->generatedID=12;pair->realID=13;
    auto* generated=[FPFixtureDrawable new];
    generated.drawableID=pair->generatedID;generated.presentedTime=std::numeric_limits<double>::quiet_NaN();
    auto* real=[FPFixtureDrawable new];real.drawableID=pair->realID;real.presentedTime=20006;
    O::Detail::Presented(state,pair,true,(id<MTLDrawable>)generated);
    O::Detail::Presented(state,pair,false,(id<MTLDrawable>)real);
    assert(!state->active&&state->hardTimingFailures==6&&[state->failure isEqual:@"within-pair-actual-presentation-timing"]);
}

static void ProductPairTimingLogsAreBounded(){
    static unsigned logCount=0;
    logCount=0;pairTimingLogProbe=+[]{++logCount;};
    auto state=std::make_shared<O::Detail::State>();
    state->product=true;state->active=true;state->productPeriod=1.0/60.0;
    for(uint64_t i=1;i<=20;i++)PresentTimingPair(state,i,state->productPeriod*5.0);
    pairTimingLogProbe=nullptr;
    assert(logCount==O::Detail::kMaximumPairTimingLogs);
    assert(state->pairTimingLogs==O::Detail::kMaximumPairTimingLogs&&state->pairTimingLogsSuppressed==4);
}

static void ProductPairTimingRateGrids(){
    for(unsigned hz:{30u,45u,60u,90u,120u}) {
        OSHarness h(true,nil,nil,hz);
        NSDictionary* status=h.p->status();
        const double grid=[status[@"pacerGridHz"] doubleValue];
        const double intervalMs=[status[@"pairExpectedIntervalMs"] doubleValue];
        assert(std::abs(grid-double(hz))<1.e-6);
        assert(std::abs(intervalMs-1000.0/double(hz))<1.e-9);
        h.p->stop();
        for(unsigned producerFPS:{30u,45u,60u}){
            const double period=1.0/double(hz);
            const double sourceTime=1.0+1.0/double(producerFPS);
            double generated=0,real=0;
            UFRFramePacerV1::Scheduler pacer(period,sourceTime,
                [&](const std::shared_ptr<void>&,bool isGenerated,double target){
                    (isGenerated?generated:real)=target;return true;
                });
            auto ready=std::make_shared<std::atomic<bool>>(true);
            assert(pacer.enqueue({1,std::make_shared<int>(1),ready,sourceTime,true,false}));
            assert(pacer.step(sourceTime)&&pacer.step(sourceTime+period));
            assert(std::abs((real-generated)*1000-intervalMs)<1.e-6);
        }
    }
    const double intervals[]{1.0/30.0,1.0/45.0,1.0/60.0};
    for(double interval:intervals) {
        assert(O::Detail::ClassifyPairTiming(interval,interval)==O::Detail::PairTimingDisposition::Healthy);
        assert(O::Detail::ClassifyPairTiming(interval*1.5,interval)==
               O::Detail::PairTimingDisposition::RecoverableJitter);
        assert(O::Detail::ClassifyPairTiming(-.001,interval)==O::Detail::PairTimingDisposition::HardFailure);
        assert(O::Detail::ClassifyPairTiming(interval*5.0,interval)==O::Detail::PairTimingDisposition::HardFailure);
        assert(O::Detail::ClassifyPairTiming(std::numeric_limits<double>::quiet_NaN(),interval)==
               O::Detail::PairTimingDisposition::HardFailure);
    }
}

static void ProductRejectsNativeTransitionWithoutQueueing(){
    OSHarness h(true);
    auto native=h.h.drawable(3201);
    auto frame=h.h.frame(3211);
    const bool consumed=h.p->consume((id<MTLCommandBuffer>)frame.cb,(id<CAMetalDrawable>)native,
        (CAMetalLayer*)h.h.layer,nil,{},3211,*h.h.clock);
    assert(!consumed&&"product mode must reject a native transition drawable before Pacer enqueue");
    auto status=h.p->status();
    assert(status[@"failure"]==NSNull.null&&[status[@"active"] boolValue]&&
           "native transition falls through without stopping product pacing");
    h.p->stop();
}

static void ProductPresenterCanBeDestroyedDuringAcquisition() {
    struct Destruction {
        std::function<void()> destroy;
        std::atomic<bool> destroyed{false};
    };
    auto teardown = std::make_shared<Destruction>();
    std::unique_ptr<OSHarness> harness;
    @autoreleasepool {
        harness = std::make_unique<OSHarness>(true, ^id<CAMetalDrawable>(CAMetalLayer*) {
            teardown->destroy();
            teardown->destroyed.store(true, std::memory_order_release);
            return nil;
        });
    }
    auto& h = *harness;
    teardown->destroy = [&h] { h.p.reset(); };
    __weak id<MTLTexture> original = nil;
    @autoreleasepool {
        auto source = h.source();
        original = source.texture;
        auto frame = h.h.frame(3220);
        assert(source && h.p->consume((id<MTLCommandBuffer>)frame.cb, source, (CAMetalLayer*)h.h.layer,
                                      nil, {}, 3220, *h.h.clock));
        [frame.cb finish:true];
    }
    OSAwait([&] { return teardown->destroyed.load(std::memory_order_acquire); });
    OSAwait([&] { @autoreleasepool { return original == nil; } });
}

static void ProductEventWaitReachesPresentationCopy(){
    OSHarness h(true);h.actual(1901);h.actual(1902);
    id event=[NSObject new];auto timing=std::make_shared<O::FITiming>();
    {std::lock_guard<std::mutex> lock(timing->mutex);timing->event=(id<MTLEvent>)event;timing->eventValue=77;}
    auto source=h.source();auto f=h.h.frame(1911);auto lease=Lease(std::make_shared<std::atomic<unsigned>>(0));
    auto fiReady=std::make_shared<std::atomic<bool>>(true);
    assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,
        (id<MTLTexture>)f.generated,lease,19,*h.h.clock,fiReady,(id<MTLEvent>)event,77,0,0,0,timing));
    [f.cb finish:true];h.waitCopies(2);auto copies=h.copies->snapshot();
    assert(copies[0].waitEvent==event&&copies[0].waitValue==77&&
           "generated presentation copy carries the FI event wait value");
    h.finishAll();h.p->stop();
}

static void ProductGuardedFaultDrainsPublishedReadyWithoutFICpuCompletion(){
    __block unsigned guardedBlockCalls=0;
    O::SubmitGuardedCopy guarded=^bool(id<CAMetalDrawable>,id<MTLTexture>,id<MTLTexture>,
        id<MTLBuffer>,double,id<MTLEvent>,uint64_t,MTLCommandBufferHandler){
        ++guardedBlockCalls;
        return true;
    };
    OSHarness h(true,nil,guarded);
    h.actual(1971);h.actual(1972);
    id event=[NSObject new];id validityObject=[NSObject new];
    auto timing=std::make_shared<O::FITiming>();
    {std::lock_guard<std::mutex> lock(timing->mutex);
     timing->event=(id<MTLEvent>)event;timing->eventValue=97;
     timing->validity=(id<MTLBuffer>)validityObject;
     timing->commitHost=10.0;timing->gpuStart=11.0;timing->gpuEnd=12.0;}
    auto source=h.source();auto expectedFallback=source.texture;auto frame=h.h.frame(1981);
    auto lease=Lease(std::make_shared<std::atomic<unsigned>>(0));
    auto fiReady=std::make_shared<std::atomic<bool>>(true);
    assert(h.p->consume((id<MTLCommandBuffer>)frame.cb,source,(CAMetalLayer*)h.h.layer,
        (id<MTLTexture>)frame.generated,lease,31,*h.h.clock,fiReady,(id<MTLEvent>)event,97,
        10.0,11.0,12.0,timing));
    [frame.cb finish:true];h.waitCopies(2);
    assert(guardedBlockCalls==1&&"the guarded submit block must own the generated copy");
    auto copies=h.copies->snapshot();assert(copies.size()==2);
    assert(copies[0].guarded&&!copies[1].guarded);
    assert(copies[0].source==frame.generated&&copies[0].fallback==expectedFallback);
    assert(copies[0].validity==(id<MTLBuffer>)validityObject&&copies[0].waitEvent==event&&
           copies[0].waitValue==97&&copies[0].rawGenerated);
    assert(Count(h.p->status(),@"guardedCopyRequests")==1);

    timing->gpuFailed.store(true,std::memory_order_release);
    [copies[0].cb finish:true];[copies[1].cb finish:true];
    [copies[0].drawable fire:copies[0].time];
    [copies[1].drawable fire:copies[1].time];
    OSAwait([&]{
        NSDictionary* status=h.p->status();
        return Count(status,@"pendingPairs")==0&&Count(status,@"presentQueueGPUCompleted")==2;
    });
    auto status=h.p->status(true);
    assert(![status[@"active"] boolValue]&&
           [status[@"failure"] isEqual:@"fi-gpu-error-guarded-native-fallback"]);
    assert(Count(status,@"presentedGeneratedFrames")==0&&Count(status,@"presentedRealFrames")==1);
    assert(Count(status,@"guardedFallbackDisplays")==1&&Count(status,@"timingFailures")==0);
    assert(Count(status,@"borrowedSlots")==0&&Count(status,@"guardedCopyRequests")==1);
    NSDictionary* pair=status[@"pairs"][0];
    assert([pair[@"guardedNativeFallback"] boolValue]&&[pair[@"fiGpuFailed"] boolValue]&&
           [pair[@"fiValidityAvailable"] boolValue]);
    assert([pair[@"fiCompletionCallbackHostTime"] doubleValue]==0.0&&
           "published FI ready must not imply a CPU completion timestamp");
    h.p->stop();
}

static void ProductFITimingIsNotOverwrittenByCopyCompletion(){
    OSHarness h(true);h.actual(1951);h.actual(1952);
    id event=[NSObject new];auto timing=std::make_shared<O::FITiming>();
    {std::lock_guard<std::mutex> lock(timing->mutex);
     timing->event=(id<MTLEvent>)event;timing->eventValue=88;
     timing->commitHost=10.0;timing->gpuStart=11.0;timing->gpuEnd=12.0;}
    auto source=h.source();auto f=h.h.frame(1961);auto lease=Lease(std::make_shared<std::atomic<unsigned>>(0));
    auto fiReady=std::make_shared<std::atomic<bool>>(true);
    assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,
        (id<MTLTexture>)f.generated,lease,29,*h.h.clock,fiReady,(id<MTLEvent>)event,88,10.0,11.0,12.0,timing));
    [f.cb finish:true];h.waitCopies(2);
    auto copies=h.copies->snapshot();assert(copies.size()==2);
    copies[0].cb.GPUStartTime=21.0;copies[0].cb.GPUEndTime=22.0;
    [copies[0].cb finish:true];
    auto status=h.p->status(true);assert([status[@"pairs"] count]>0);
    NSDictionary* pair=status[@"pairs"][0];
    assert(std::abs([pair[@"fiCommitHostTime"] doubleValue]-10.0)<1.e-9);
    assert(std::abs([pair[@"fiGPUStartTime"] doubleValue]-11.0)<1.e-9&&
           std::abs([pair[@"fiGPUEndTime"] doubleValue]-12.0)<1.e-9&&
           "generated copy completion must not overwrite FI GPU timing");
    const double generatedSubmit=[pair[@"generatedSubmitHostTime"] doubleValue];
    const double generatedSubmitReturn=[pair[@"generatedSubmitReturnHostTime"] doubleValue];
    const double realSubmit=[pair[@"realSubmitHostTime"] doubleValue];
    const double realSubmitReturn=[pair[@"realSubmitReturnHostTime"] doubleValue];
    assert(generatedSubmit>0&&generatedSubmitReturn>=generatedSubmit&&
           "generated submit-return time must be serialized after its pre-submit marker");
    assert(realSubmit>0&&realSubmitReturn>=realSubmit&&
           "real submit-return time must be serialized after its pre-submit marker");
    assert(std::abs([pair[@"generatedCopyGPUStartTime"] doubleValue]-21.0)<1.e-9&&
           std::abs([pair[@"generatedCopyGPUEndTime"] doubleValue]-22.0)<1.e-9&&
           "generated copy GPU timing is recorded separately");
    copies[1].cb.GPUStartTime=31.0;copies[1].cb.GPUEndTime=32.0;[copies[1].cb finish:true];
    h.p->stop();
}

static void PacerTimeoutAgeIsSerialized(){
    UFRFramePacerV1::Scheduler scheduler(0.01,1.0,[](const std::shared_ptr<void>&,bool,double){return true;});
    auto candidate=std::make_shared<int>(1);
    auto ready=std::make_shared<std::atomic<bool>>(false);
    assert(scheduler.enqueue({1,candidate,ready,1.0,true,false}));
    scheduler.step(1.0);scheduler.step(1.01);scheduler.step(1.02);scheduler.step(1.03);
    NSDictionary* age=O::Detail::PacerTimeoutAgeStatus(&scheduler);
    assert([age[@"sampleCount"] unsignedIntValue]==1);
    assert([age[@"totalValid"] unsignedLongLongValue]==1);
    assert([age[@"p50"] doubleValue]>=29.9&&[age[@"p50"] doubleValue]<=30.1);
    NSError* error=nil;
    NSData* data=[NSJSONSerialization dataWithJSONObject:@{@"candidateTimeoutAgeMs":age} options:0 error:&error];
    assert(data&&!error);
}

static void ProductCandidateWaitsFromProducerCompletion() {
    constexpr double completionTime = 50000.0;
    constexpr double period = 1.0 / 120.0;
    auto state = std::make_shared<O::Detail::State>();
    state->product = true;
    state->active = true;
    state->now = ^double { return completionTime; };
    std::vector<bool> presented;
    state->pacer = std::make_unique<UFRFramePacerV1::Scheduler>(period, completionTime,
        [&](const std::shared_ptr<void>&, bool generated, double) {
            presented.push_back(generated);
            return true;
        });
    auto job = std::make_shared<O::Detail::Job>();
    job->record = std::make_shared<O::Detail::Record>();
    job->record->ordinal = 1;
    job->record->candidate = true;
    job->fiReady = std::make_shared<std::atomic<bool>>(false);
    auto token = std::make_shared<UFRCompletionPresentV1::Detail::ProducerBlockToken>();
    auto* command = [FPFixtureCB new];
    [command finish:true];
    O::Detail::ProducerTerminal(state, job, token, (id<MTLCommandBuffer>)command);

    assert(!state->pacer->step(completionTime) &&
           "a newly completed producer must give the FI candidate its readiness window");
    assert(!state->pacer->step(completionTime + period));
    assert(state->pacer->candidateTimeoutDrops() == 0);
    job->fiReady->store(true, std::memory_order_release);
    assert(state->pacer->step(completionTime + 2 * period));
    assert(state->pacer->step(completionTime + 3 * period));
    assert((presented == std::vector<bool>{true, false}));
}

static void OrderedBackbuffers(){
    OSHarness h;id<CAMetalDrawable>a=h.source(),b=h.source();
    assert(a&&b&&"active game must receive owned offscreen render backbuffers");
    assert(a.texture!=b.texture&&a.layer==(CAMetalLayer*)h.h.layer);
    assert(h.h.layer->acquireCalls==0&&"render backbuffers must not borrow display pool");
    auto ca=h.h.frame(1201),cb=h.h.frame(1202);h.actual(1301);h.actual(1302);
    assert(h.p->consume((id<MTLCommandBuffer>)ca.cb,a,(CAMetalLayer*)h.h.layer,nil,{},1,*h.h.clock));
    h.h.advance();assert(h.p->consume((id<MTLCommandBuffer>)cb.cb,b,(CAMetalLayer*)h.h.layer,nil,{},2,*h.h.clock));
    [cb.cb finish:true];std::this_thread::sleep_for(std::chrono::milliseconds(5));assert(h.copies->snapshot().empty());
    [ca.cb finish:true];h.waitCopies(2);auto calls=h.copies->snapshot();
    assert(calls[0].drawable.drawableID==1301&&calls[1].drawable.drawableID==1302);
    assert(calls[0].source&&calls[1].source&&calls[0].source!=calls[1].source);
    assert(Count(h.p->status(),@"borrowedSlots")==2&&"producer completion must not release a pending crossqueue GPU read");
    h.finishAll();OSAwait([&]{return Count(h.p->status(),@"borrowedSlots")==0;});
    assert(Count(h.p->status(),@"pendingPairs")==2&&"actual display remains independent from completed copy resources");
    h.showAll();assert(Count(h.p->status(),@"pendingPairs")==0);
    h.p->stop();assert(Count(h.p->status(),@"ownAllocatedBytes")==0);
}

static void CandidateTerminalBoundaries(){
    OSHarness h;h.actual(1401);h.actual(1402);auto destroyed=std::make_shared<std::atomic<unsigned>>(0);
    FixtureFrame f;__weak FPFixtureTexture* weakFI=nil;
    @autoreleasepool {
        auto source=h.source();f=h.h.frame(1411);f.cb.keepHandlers=YES;weakFI=f.generated;
        auto lease=Lease(destroyed);
        assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,(id<MTLTexture>)f.generated,lease,11,*h.h.clock));
        f.generated=nil;lease.reset();f.cb.encoder.generated=nil;
    }
    MTLCommandBufferHandler terminal=[f.cb.handlers.firstObject copy];
    id<MTLCommandBuffer> missing=nil;terminal(missing);
    for(unsigned status=0;status<4;status++) {
        f.cb.status=(MTLCommandBufferStatus)status;terminal((id<MTLCommandBuffer>)f.cb);
        assert(weakFI&&destroyed->load()==0&&h.copies->snapshot().empty());
        assert(Count(h.p->status(),@"producerGPUCompletedSourceFrames")==0);
    }
    [f.cb finish:true];h.waitCopies(2);
    assert(!weakFI&&destroyed->load()==1&&"FI lease ends at producer copy terminal, not display");
    assert(Count(h.p->status(),@"borrowedSlots")==1&&Count(h.p->status(),@"presentQueueGPUCompleted")==0);
    auto copies=h.copies->snapshot();
    for(auto& c:copies) {
        MTLCommandBufferHandler callback=c.cb.handlers.firstObject;callback(missing);
        for(unsigned status=0;status<4;status++) {
            c.cb.status=(MTLCommandBufferStatus)status;callback((id<MTLCommandBuffer>)c.cb);
            assert(Count(h.p->status(),@"borrowedSlots")==1&&Count(h.p->status(),@"presentQueueGPUCompleted")==0);
        }
    }
    [copies[0].cb finish:true];assert(Count(h.p->status(),@"borrowedSlots")==1);
    [copies[0].cb finish:true];assert(Count(h.p->status(),@"presentQueueGPUCompleted")==1);
    [copies[1].cb finish:true];OSAwait([&]{return Count(h.p->status(),@"borrowedSlots")==0;});
    assert(Count(h.p->status(),@"pendingPairs")==1);
    h.showAll();assert(Count(h.p->status(),@"pendingPairs")==0&&Count(h.p->status(),@"presentedGeneratedFrames")==1);
    assert(Count(h.p->status(),@"presentedRealFrames")==1&&[h.p->status()[@"observations"] count]==0);
    NSDictionary* aggregate=h.p->status();
    assert([aggregate[@"recentObservations"] count]>0&&[aggregate[@"recentObservations"] count]<=128);
    assert([aggregate[@"actualIntervalCount"] unsignedLongLongValue]>0&&
           [aggregate[@"actualP95IntervalMs"] doubleValue]>0);
    assert([h.p->status(true)[@"observations"] count]==2);h.p->stop();
}

static void DestructionKeepsBothPendingCopyReads(){
    __weak id<MTLTexture> weakOriginal=nil;
    std::shared_ptr<OSSubmissions> submissions;
    @autoreleasepool {
        OSHarness h;h.actual(1501);h.actual(1502);auto source=h.source();weakOriginal=source.texture;
        auto f=h.h.frame(1511);auto lease=Lease(std::make_shared<std::atomic<unsigned>>(0));
        assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,(id<MTLTexture>)f.generated,lease,12,*h.h.clock));
        [f.cb finish:true];h.waitCopies(2);submissions=h.copies;submissions->forgetSources();
        h.p->stop();h.p.reset();
    }
    assert(weakOriginal&&"scheduler destruction cannot release an encoded copy reader");
    auto copies=submissions->snapshot();
    [copies[0].cb finish:true];assert(weakOriginal&&"generated terminal cannot release still pending real read");
    @autoreleasepool{[copies[1].cb finish:true];}
    OSAwait([&]{return weakOriginal==nil;});
}

static void LastProducerBlockOwnsUnsubmittedSource(){
    __weak id<MTLTexture> weakOriginal=nil;MTLCommandBufferHandler retained=nil;
    @autoreleasepool {
        OSHarness h;auto source=h.source();weakOriginal=source.texture;auto f=h.h.frame(1611);f.cb.keepHandlers=YES;
        assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},13,*h.h.clock));
        retained=[f.cb.handlers.firstObject copy];h.p->stop();h.p.reset();[f.cb.handlers removeAllObjects];f.cb=nil;
    }
    assert(retained&&weakOriginal&&"actual retained unsubmitted producer block still owns render source");
    @autoreleasepool{retained=nil;}
    OSAwait([&]{return weakOriginal==nil;});
}

static void FailedProducerDoesNotInventDisplay(){
    OSHarness h;auto source=h.source();auto f=h.h.frame(1711);
    assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},14,*h.h.clock));
    [f.cb finish:false];OSAwait([&]{return Count(h.p->status(),@"queuedOriginals")==0&&Count(h.p->status(),@"borrowedSlots")==0;});
    auto s=h.p->status();assert(Count(s,@"producerGPUErrorSourceFrames")==1&&Count(s,@"pendingPairs")==0);
    assert(Count(s,@"presentRequests")==0&&Count(s,@"presentedCallbacks")==0&&Count(s,@"ownAllocatedBytes")==0);
}


// A last block being destroyed is an explicit negative observation. Merely
// retaining a block without invoking it must keep the corresponding holds.
static void AbandonedProducerSettlesWithoutInventingTerminal(){
    OSHarness h;auto source=h.source();auto f=h.h.frame(1811);f.cb.keepHandlers=YES;
    assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},15,*h.h.clock));
    MTLCommandBufferHandler held=[f.cb.handlers.firstObject copy];assert(held);
    [f.cb.handlers removeAllObjects];
    assert(Count(h.p->status(),@"pendingPairs")==1&&Count(h.p->status(),@"borrowedSlots")==1);
    @autoreleasepool{held=nil;}
    OSAwait([&]{auto s=h.p->status();return Count(s,@"queuedOriginals")==0&&Count(s,@"borrowedSlots")==0;});
    auto s=h.p->status(true);
    assert(Count(s,@"pendingPairs")==0&&"destroyed producer block must not strand draining metadata");
    assert(Count(s,@"producerGPUCompletedSourceFrames")==0&&Count(s,@"producerGPUErrorSourceFrames")==0);
    assert(Count(s,@"presentRequests")==0&&Count(s,@"presentedCallbacks")==0);
    assert(Count(s,@"producerAbandonedSourceFrames")==1&&Count(s,@"ownAllocatedBytes")==0);
    assert([s[@"pairs"][0][@"settled"] boolValue]&&![s[@"pairs"][0][@"fullyObserved"] boolValue]);
}

static void AbandonedDisplayMetadataSettlesAfterLastCopyRead(){
    for(bool gpuOK:{true,false}) {
        OSHarness h;h.actual(gpuOK?1901:1902);auto source=h.source();auto f=h.h.frame(1911);f.cb.keepHandlers=YES;
        assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},16,*h.h.clock));
        [f.cb finish:true];h.waitCopies(1);auto copy=h.copies->snapshot()[0];
        MTLDrawablePresentedHandler held=[copy.drawable.handlers.firstObject copy];assert(held);
        [copy.drawable.handlers removeAllObjects];
        assert(Count(h.p->status(),@"pendingPairs")==1&&Count(h.p->status(),@"borrowedSlots")==1);
        @autoreleasepool{held=nil;}
        assert(Count(h.p->status(),@"borrowedSlots")==1&&"lost display metadata must not release a still-owned GPU reader");
        assert(Count(h.p->status(),@"pendingPairs")==1);
        [copy.cb finish:gpuOK];
        OSAwait([&]{return Count(h.p->status(),@"borrowedSlots")==0;});
        auto s=h.p->status(true);
        assert(Count(s,@"pendingPairs")==0&&"destroyed metadata block must resolve as unobserved, not drain forever");
        assert(Count(s,@"presentedCallbacks")==0&&Count(s,@"presentedRealFrames")==0&&Count(s,@"presentedGeneratedFrames")==0);
        assert(Count(s,@"presentationMetadataAbandoned")==1&&Count(s,@"ownAllocatedBytes")==0);
        assert(Count(s,@"presentQueueGPUCompleted")==unsigned(gpuOK)&&Count(s,@"presentQueueGPUErrors")==unsigned(!gpuOK));
        assert([s[@"pairs"][0][@"settled"] boolValue]&&![s[@"pairs"][0][@"fullyObserved"] boolValue]);
    }
}

static void AbandonedCopyBlockStopsReuseWithoutInventingGPUCompletion(){
    OSHarness h;h.actual(2001);auto source=h.source();auto f=h.h.frame(2011);f.cb.keepHandlers=YES;
    assert(h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},17,*h.h.clock));
    [f.cb finish:true];h.waitCopies(1);auto copy=h.copies->snapshot()[0];
    MTLCommandBufferHandler held=[copy.cb.handlers.firstObject copy];assert(held);
    [copy.cb.handlers removeAllObjects];
    assert(Count(h.p->status(),@"borrowedSlots")==1&&Count(h.p->status(),@"pendingPairs")==1);
    @autoreleasepool{held=nil;}
    OSAwait([&]{return Count(h.p->status(),@"borrowedSlots")==0;});
    auto s=h.p->status();
    assert(!Active(s)&&Count(s,@"presentQueueGPUCompleted")==0&&Count(s,@"presentQueueGPUErrors")==0);
    assert(Count(s,@"copyCompletionAbandoned")==1&&Count(s,@"presentedCallbacks")==0);
    assert(!h.source()&&"unobserved GPU copy must disable all subsequent source reuse");
    assert(Count(s,@"pendingPairs")==1&&"still-retained display metadata remains pending independently");
    [copy.drawable.handlers removeAllObjects];
    OSAwait([&]{return Count(h.p->status(),@"pendingPairs")==0;});
    s=h.p->status(true);
    assert(Count(s,@"ownAllocatedBytes")==0&&Count(s,@"presentationMetadataAbandoned")==1);
    assert([s[@"pairs"][0][@"settled"] boolValue]&&![s[@"pairs"][0][@"fullyObserved"] boolValue]);
    // A retained, already-completed producer block must not retain the slot.
    assert(f.cb.handlers.count==1);
}

static void UnpresentedBurstKeepsOnlyRealDisplayEvidence(){
    OSHarness h;unsigned copyCount=0;
    for(unsigned i=0;i<16;i++) {
        h.actual(2600+i);auto source=h.source();auto f=h.h.frame(2700+i);
        assert(source&&h.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)h.h.layer,nil,{},2700+i,*h.h.clock));
        [f.cb finish:true];h.waitCopies(++copyCount);
        auto copy=h.copies->snapshot().back();[copy.cb finish:true];
        [copy.drawable fire:(i<15?0:copy.time)];
        OSAwait([&]{return Count(h.p->status(),@"pendingPairs")==0;});
    }
    auto s=h.p->status(true);
    assert([s[@"active"] boolValue]&&s[@"failure"]==NSNull.null);
    assert(Count(s,@"skippedOrUnpresented")==15&&Count(s,@"presentedRealFrames")==1);
    assert(Count(s,@"peakConsecutiveUnpresented")==15&&[s[@"observations"] count]==1);
    assert([s[@"observations"][0][@"actualPresentedHostTime"] doubleValue]>0);

    OSHarness stopped;
    for(unsigned i=0;i<16;i++) {
        stopped.actual(2800+i);auto source=stopped.source();auto f=stopped.h.frame(2900+i);
        assert(source&&stopped.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)stopped.h.layer,nil,{},2900+i,*stopped.h.clock));
        [f.cb finish:true];stopped.waitCopies(i+1);
        auto copy=stopped.copies->snapshot().back();[copy.cb finish:true];[copy.drawable fire:0];
        OSAwait([&]{return Count(stopped.p->status(),@"pendingPairs")==0;});
    }
    s=stopped.p->status();
    assert(![s[@"active"] boolValue]&&[s[@"failure"] isEqual:@"actual-drawable-not-presented"]);
    assert(Count(s,@"skippedOrUnpresented")==16&&Count(s,@"presentedRealFrames")==0);
    assert(Count(s,@"peakConsecutiveUnpresented")==16&&[s[@"observations"] count]==0);

    OSHarness identity;identity.actual(3001);auto source=identity.source();auto f=identity.h.frame(3101);
    assert(source&&identity.p->consume((id<MTLCommandBuffer>)f.cb,source,(CAMetalLayer*)identity.h.layer,nil,{},3101,*identity.h.clock));
    [f.cb finish:true];identity.waitCopies(1);auto copy=identity.copies->snapshot().back();
    [copy.cb finish:true];copy.drawable.drawableID=3999;[copy.drawable fire:copy.time];
    s=identity.p->status();
    assert(![s[@"active"] boolValue]&&[s[@"failure"] isEqual:@"actual-drawable-identity-mismatch"]);
    assert(Count(s,@"drawableIdentityFailures")==1&&Count(s,@"skippedOrUnpresented")==0&&
           Count(s,@"presentedRealFrames")==0);
}

int main(int argc,const char** argv){@autoreleasepool{
    if(argc==2){
        if(!strcmp(argv[1],"abandoned-producer"))AbandonedProducerSettlesWithoutInventingTerminal();
        else if(!strcmp(argv[1],"abandoned-metadata"))AbandonedDisplayMetadataSettlesAfterLastCopyRead();
        else if(!strcmp(argv[1],"abandoned-copy"))AbandonedCopyBlockStopsReuseWithoutInventingGPUCompletion();
        else if(!strcmp(argv[1],"product-destroy-during-acquire"))ProductPresenterCanBeDestroyedDuringAcquisition();
        else return 2;return 0;
    }
    OrderedBackbuffers();CandidateTerminalBoundaries();DestructionKeepsBothPendingCopyReads();
    LastProducerBlockOwnsUnsubmittedSource();FailedProducerDoesNotInventDisplay();
    AbandonedProducerSettlesWithoutInventingTerminal();AbandonedDisplayMetadataSettlesAfterLastCopyRead();
    AbandonedCopyBlockStopsReuseWithoutInventingGPUCompletion();UnpresentedBurstKeepsOnlyRealDisplayEvidence();
    ProductRejectsNativeTransitionWithoutQueueing();
    ProductPresenterCanBeDestroyedDuringAcquisition();
    ProductEventWaitReachesPresentationCopy();
    ProductGuardedFaultDrainsPublishedReadyWithoutFICpuCompletion();
    ProductFITimingIsNotOverwrittenByCopyCompletion();
    PacerTimeoutAgeIsSerialized();
    ProductCandidateWaitsFromProducerCompletion();
    ProductTelemetryStaysBounded();
    PairTimingTolerance();
    ProductPairTimingThresholdResetsAfterRecovery();
    ProductNonfinitePairTimingUsesHardStreak();
    ProductPairTimingLogsAreBounded();
    ProductPairTimingRateGrids();
    PairTimingLogDoesNotHoldPresenterLock();
    puts("offscreen-present CPU backbuffer/FIFO/terminal/destruction/error fixture PASS");
}}
