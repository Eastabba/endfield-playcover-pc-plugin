#pragma once
#include "UFRCompletionPresent.hpp"
#include "UFRFramePacer.hpp"
#include <condition_variable>
#include <chrono>
#include <deque>

// Finite opt-in experiment. Sources are owned render backbuffers; only actual
// CAMetalLayer drawables may enter SubmitCopy or positive presentation counts.
namespace UFROffscreenPresentV1 {
namespace P=UFRFramePresentV1;
// The fourth argument says that the source is a raw-scene MetalFX output and
// needs the scene-to-display Y conversion. Finite mode already materializes
// its generated texture in display orientation, so it passes false.
using SubmitCopy=bool (^)(id<CAMetalDrawable>,id<MTLTexture>,double,bool,id<MTLEvent>,uint64_t,MTLCommandBufferHandler);
using SubmitGuardedCopy=bool (^)(id<CAMetalDrawable>,id<MTLTexture>,id<MTLTexture>,id<MTLBuffer>,double,id<MTLEvent>,uint64_t,MTLCommandBufferHandler);
struct FITiming {
    std::mutex mutex;
    __strong id<MTLEvent> event=nil;
    uint64_t eventValue=0;
    __strong id<MTLBuffer> validity=nil;
    std::atomic<bool> gpuFailed{false};
    double commitHost=0,gpuStart=0,gpuEnd=0;
    double completionCallbackHost=0, readinessHost=0;
};
using SourceFactory=id<CAMetalDrawable> (^)(CAMetalLayer*);
namespace Detail {
struct State;
struct Slot {__strong id<MTLTexture> original=nil,generated=nil;bool busy=false;};
struct SlotLease {
    std::weak_ptr<State> state;std::shared_ptr<Slot> slot;
    uint64_t sourceSerial=0;
    bool producerActive=false;
    ~SlotLease();
};
}
}

// A render backbuffer adapter, never passed to a Metal present method. Its
// presentation time is published only by the actual copied real drawable.
@interface UFROffscreenDrawableV1 : NSObject<CAMetalDrawable> {
@public
    std::mutex sourceMutex;
    std::shared_ptr<UFROffscreenPresentV1::Detail::SlotLease> sourceLease;
    __weak CAMetalLayer* sourceLayer;
    NSUInteger sourceIdentity;
    double actualTime;
    double acquireEnterHost;
    double acquireExitHost;
    NSMutableArray* sourceHandlers;
    std::function<void()> rejectDirect;
}
- (void)observedActualReal:(id<MTLDrawable>)drawable;
@end
@implementation UFROffscreenDrawableV1
- (id<MTLTexture>)texture {std::lock_guard<std::mutex> lock(sourceMutex);return sourceLease?sourceLease->slot->original:nil;}
- (CAMetalLayer*)layer {return sourceLayer;}
- (NSUInteger)drawableID {return sourceIdentity;}
- (CFTimeInterval)presentedTime {std::lock_guard<std::mutex> lock(sourceMutex);return actualTime;}
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler {
    if(!handler)return;std::lock_guard<std::mutex> lock(sourceMutex);
    if(!sourceHandlers)sourceHandlers=[NSMutableArray array];[sourceHandlers addObject:[handler copy]];
}
- (void)observedActualReal:(id<MTLDrawable>)drawable {
    NSArray* handlers=nil;
    {std::lock_guard<std::mutex> lock(sourceMutex);actualTime=drawable.presentedTime;handlers=[sourceHandlers copy];sourceHandlers=nil;}
    // Observers receive the REAL drawable and its real identity/time.
    for(MTLDrawablePresentedHandler callback in handlers)callback(drawable);
}
- (void)present {if(rejectDirect)rejectDirect();}
- (void)presentAtTime:(CFTimeInterval)time {(void)time;[self present];}
- (void)presentAfterMinimumDuration:(CFTimeInterval)duration {(void)duration;[self present];}
@end

namespace UFROffscreenPresentV1 {
inline id<MTLRenderPipelineState> CreateCopyPipeline(id<MTLDevice> device,NSError** error) {
    NSString* source=[P::Detail::ShaderSource() stringByAppendingString:@R"UFRCOPY(
fragment half4 ufr_backbuffer_fragment(UFRPresentVertex v [[stage_in]],
    texture2d<half,access::read> src [[texture(0)]]) {
    return half4(src.read(uint2(v.position.xy)).rgb, half(1.0));
}
)UFRCOPY"];
    id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:error];if(!library)return nil;
    auto* d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[library newFunctionWithName:@"ufr_present_vertex"];
    d.fragmentFunction=[library newFunctionWithName:@"ufr_backbuffer_fragment"];
    d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    return [device newRenderPipelineStateWithDescriptor:d error:error];
}
inline id<MTLRenderPipelineState> CreateFlipPipeline(id<MTLDevice> device,NSError** error) {
    id<MTLLibrary> library=[device newLibraryWithSource:P::Detail::ShaderSource() options:nil error:error];
    if(!library)return nil;
    auto* d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[library newFunctionWithName:@"ufr_present_vertex"];
    d.fragmentFunction=[library newFunctionWithName:@"ufr_present_fragment"];
    d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    return [device newRenderPipelineStateWithDescriptor:d error:error];
}
inline bool EncodeCopy(id<MTLCommandBuffer> cb,id<MTLTexture> target,id<MTLTexture> source,id<MTLRenderPipelineState> pipeline) {
    auto* pass=[MTLRenderPassDescriptor new];pass.colorAttachments[0].texture=target;
    pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];if(!e)return false;
    e.label=@"UFR display-orientation BGRA backbuffer to real drawable";
    [e setRenderPipelineState:pipeline];[e setFragmentTexture:source atIndex:0];
    [e setViewport:MTLViewport{0,0,double(target.width),double(target.height),0,1}];[e setCullMode:MTLCullModeNone];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e endEncoding];return true;
}
inline bool EncodeFlipCopy(id<MTLCommandBuffer> cb,id<MTLTexture> target,id<MTLTexture> source,id<MTLRenderPipelineState> pipeline) {
    auto* pass=[MTLRenderPassDescriptor new];pass.colorAttachments[0].texture=target;
    pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];if(!e)return false;
    e.label=@"UFR raw-scene generated backbuffer Y flip to real drawable";
    [e setRenderPipelineState:pipeline];[e setFragmentTexture:source atIndex:0];
    [e setViewport:MTLViewport{0,0,double(target.width),double(target.height),0,1}];[e setCullMode:MTLCullModeNone];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[e endEncoding];return true;
}
namespace Detail {
struct Record:UFRCompletionPresentV1::Detail::Record {
    bool settled=false;
    bool generatedMetadataAbandoned=false,realMetadataAbandoned=false;
    bool generatedCopyAbandoned=false,realCopyAbandoned=false;
    bool guardedFallback=false;
    bool generatedTimingInvalid=false,realTimingInvalid=false;
    unsigned copyAbandoned=0;
    double generatedSubmitReturnHost=0,realSubmitReturnHost=0;
    double generatedScheduledTarget=0, realScheduledTarget=0;
    double generatedAcquireMs=0, realAcquireMs=0;
    double acquireEnterHost=0, acquireExitHost=0, commitHost=0;
};
constexpr double kInterval=1.0/120.0;
// WindowServer can report generated and real drawables at the same positive
// presentedTime when both callbacks land in one vblank. That is negative
// evidence for this pair's cadence, but it is recoverable presentation jitter;
// do not permanently disable a healthy FI stream because of one merged slot.
inline bool PairTimingRecoverable(double delta,double interval=kInterval) {
    return std::isfinite(delta)&&std::isfinite(interval)&&interval>0&&
        delta>=0&&delta<=interval*4.0;
}
// WindowServer/ProMotion can report a real drawable timestamp between the
// nominal grid and two-and-a-half grid intervals while the generated and real
// callbacks remain ordered. Treat that bounded jitter as a soft skip. Product
// pacing counts hard gaps and stops after a consecutive streak, while finite
// mode keeps its original first-hard-failure behavior.
inline bool TimingIsSoftSkip(double delta,double interval=kInterval) {
    if(!std::isfinite(interval)||interval<=0)interval=kInterval;
    // A 60-Hz product pair can be observed one 120-Hz vblank early on a
    // ProMotion surface; leave a small rounding margin around the half-grid
    // boundary instead of treating that single pair as terminal.
    return std::isfinite(delta) && delta >= interval * .45 &&
        delta <= interval * 2.5 && std::abs(delta-interval) > .003;
}
enum class PairTimingDisposition { Healthy,RecoverableJitter,HardFailure };
inline PairTimingDisposition ClassifyPairTiming(double delta,double interval=kInterval) {
    if(!std::isfinite(delta)||!std::isfinite(interval)||interval<=0||delta<0)return PairTimingDisposition::HardFailure;
    if(std::abs(delta-interval)<=.003)return PairTimingDisposition::Healthy;
    return PairTimingRecoverable(delta,interval)?PairTimingDisposition::RecoverableJitter:
        PairTimingDisposition::HardFailure;
}
// A display callback can legitimately lose a drawable during a host hitch.
// Keep the experiment alive across a short burst, but never count a zero
// presentedTime as a displayed frame.
constexpr unsigned kMaximumConsecutiveUnpresented=16;
constexpr uint64_t kMaximumConsecutiveProductPairTimingFailures=6;
constexpr uint64_t kMaximumPairTimingLogs=16;
inline uint64_t AdvanceConsecutiveHardPairTiming(uint64_t previous,PairTimingDisposition disposition) {
    if(disposition!=PairTimingDisposition::HardFailure)return 0;
    return previous<kMaximumConsecutiveProductPairTimingFailures?previous+1:previous;
}
// Six 3928x2466 BGRA8 textures plus Metal row/allocation padding fit.
constexpr uint64_t kOwnLimit=320ull*1024*1024;
constexpr size_t kFirstDetailedPairs=128;
constexpr size_t kLastDetailedPairs=16;
constexpr size_t kRecentDisplaySamples=128;
constexpr size_t kRecentProductDrawableIDs=256;
struct Job {
    std::shared_ptr<Record> record;
    std::shared_ptr<SlotLease> slot;
    std::shared_ptr<P::Detail::Lifetime> fiHold;
    __strong id<CAMetalDrawable> native=nil;
    __strong UFROffscreenDrawableV1* adapter=nil;
    bool ready=false,abandoned=false;
    std::shared_ptr<std::atomic<bool>> fiReady;
    __strong id<MTLEvent> fiReadyEvent=nil;
    uint64_t fiReadyEventValue=0;
    std::shared_ptr<FITiming> fiTiming;
};
struct State {
    std::mutex mutex;std::condition_variable available;
    __weak CAMetalLayer* layer=nil;
    __strong id<MTLDevice> device=nil;
    __strong id<MTLRenderPipelineState> flipPipeline=nil;
    __strong dispatch_queue_t hostQueue=nil;
    __strong dispatch_source_t timer=nil;
    SubmitCopy submit=nil;SubmitGuardedCopy guardedSubmit=nil;P::AcquireDrawable acquire=nil;double(^now)(void)=nil;
    P::Options options;
    std::vector<std::shared_ptr<Slot>> slots;
    std::deque<std::shared_ptr<Job>> jobs;
    std::vector<std::shared_ptr<Record>> records;
    std::unique_ptr<UFRFramePacerV1::Scheduler> pacer;
    std::vector<P::Detail::Observation> observations;
    std::deque<P::Detail::Observation> recentObservations;
    std::vector<double> recentIntervals;
    std::deque<NSUInteger> actualIDs;
    bool active=false,armed=false,submitting=false,product=false;
    double productPeriod=1.0/120.0;
    double productSubmissionLeadPeriods=UFRFramePacerV1::Scheduler::kSubmissionLeadPeriods;
    int productMaxPacerQueued=-1;
    int productMaxInFlight=0;
    int productInFlightMode=0; // 0=slot_borrowed, 1=gpu_producer
    NSString* failure=nil;
    unsigned borrowed=0,pending=0,peakBorrowed=0,peakPending=0;
    unsigned producerInFlight=0,peakProducerInFlight=0;
    uint64_t backpressureWaits=0,backpressureTimeouts=0;
    UFRFramePacerV1::FixedTimingWindow backpressureWaitMsWindow;
    UFRFramePacerV1::FixedTimingWindow sourceToActualMsWindow;
    UFRFramePacerV1::FixedTimingWindow acquireEnterToActualMsWindow;
    UFRFramePacerV1::FixedTimingWindow commitToActualMsWindow;
    UFRFramePacerV1::FixedTimingWindow prodEndToTargetMsWindow;
    UFRFramePacerV1::FixedTimingWindow targetToActualMsWindow;
    uint64_t ownBytes=0,peakOwnBytes=0,sourceSerial=0,sourceFrames=0;
    uint64_t producerCompleted=0,producerErrors=0,copyCompleted=0,copyErrors=0;
    uint64_t producerAbandoned=0,metadataAbandoned=0,copyAbandoned=0;
    uint64_t realDisplayed=0,genDisplayed=0,callbacks=0,duplicates=0,skipped=0,timingFailures=0,identityFailures=0;
    uint64_t recoverableTimingJitter=0,hardTimingFailures=0;
    uint64_t consecutiveHardTimingFailures=0,peakConsecutiveHardTimingFailures=0;
    uint64_t pairTimingLogs=0,pairTimingLogsSuppressed=0;
    uint64_t guardedCopyRequests=0,guardedFallbackDisplays=0;
    uint64_t actualIntervalCount=0;
    uint64_t pairRecordCount=0;
    uint64_t consecutiveUnpresented=0,peakConsecutiveUnpresented=0;
    uint64_t acceptedPairs=0,originalOnly=0,presentRequests=0,acquireRequests=0,acquireFailures=0;
    double deadline=0,lastTarget=0,firstActual=0,lastActual=0,maxSourceWaitMs=0,maxDisplayWaitMs=0;
};
inline bool ObservePairTiming(State& state,double delta,double interval,
    const char*& timingStatus,bool& shouldLog) {
    const auto disposition=ClassifyPairTiming(delta,interval);
    if(disposition==PairTimingDisposition::Healthy) {
        if(state.product)state.consecutiveHardTimingFailures=0;
        return false;
    }
    ++state.timingFailures;
    bool terminal=false;
    if(state.product) {
        state.consecutiveHardTimingFailures=AdvanceConsecutiveHardPairTiming(
            state.consecutiveHardTimingFailures,disposition);
        state.peakConsecutiveHardTimingFailures=std::max(
            state.peakConsecutiveHardTimingFailures,state.consecutiveHardTimingFailures);
        if(disposition==PairTimingDisposition::HardFailure)++state.hardTimingFailures;
        else ++state.recoverableTimingJitter;
        terminal=disposition==PairTimingDisposition::HardFailure&&
            state.consecutiveHardTimingFailures>=kMaximumConsecutiveProductPairTimingFailures;
        timingStatus=terminal?"failure":(disposition==PairTimingDisposition::HardFailure?
            "hard-deferred":(TimingIsSoftSkip(delta,interval)?"soft-skip":"recoverable"));
    }else {
        const bool softSkip=TimingIsSoftSkip(delta,interval);
        terminal=!softSkip&&disposition==PairTimingDisposition::HardFailure;
        timingStatus=terminal?"failure":(softSkip?"soft-skip":"recoverable");
    }
    if(state.pairTimingLogs<kMaximumPairTimingLogs) {
        ++state.pairTimingLogs;shouldLog=true;
    }else ++state.pairTimingLogsSuppressed;
    return terminal;
}
inline void RecordPair(State& state,const std::shared_ptr<Record>& record) {
    ++state.pairRecordCount;
    if(state.product&&state.records.size()==kFirstDetailedPairs+kLastDetailedPairs)
        state.records.erase(state.records.begin()+kFirstDetailedPairs);
    state.records.push_back(record);
}
inline void RecordObservation(State& state,const P::Detail::Observation& observation) {
    if(!state.product)state.observations.push_back(observation);
    state.recentObservations.push_back(observation);
    if(state.recentObservations.size()>kRecentDisplaySamples)state.recentObservations.pop_front();
}
inline NSDictionary* TimingSummaryStatus(const UFRFramePacerV1::TimingSummary& summary) {
    return @{@"p50":@(summary.p50),@"p95":@(summary.p95),@"p99":@(summary.p99),@"maximum":@(summary.maximum),
        @"sampleCount":@(summary.sampleCount),@"totalValid":@(summary.totalValid),@"missing":@(summary.missing)};
}
inline NSDictionary* PacerTimeoutAgeStatus(const UFRFramePacerV1::Scheduler* pacer) {
    const auto summary=pacer?pacer->candidateTimeoutAgeSummary():UFRFramePacerV1::TimingSummary{};
    return @{@"p50":@(summary.p50),@"p95":@(summary.p95),@"maximum":@(summary.maximum),
        @"sampleCount":@(summary.sampleCount),@"totalValid":@(summary.totalValid),@"missing":@(summary.missing)};
}
inline bool RememberDrawableID(State& state,NSUInteger identity) {
    if(std::find(state.actualIDs.begin(),state.actualIDs.end(),identity)!=state.actualIDs.end())return false;
    if(state.product&&state.actualIDs.size()==kRecentProductDrawableIDs)state.actualIDs.pop_front();
    state.actualIDs.push_back(identity);
    return true;
}
struct CopyBlockHold {
    std::shared_ptr<State> state;
    std::atomic<bool> terminal{false};
    std::function<void()> abandon;
    ~CopyBlockHold(){if(!terminal.load(std::memory_order_acquire)&&abandon)abandon();}
};
inline void ReleasePoolIfIdle(State& s) {
    if(!s.active&&!s.borrowed){s.slots.clear();s.ownBytes=0;s.flipPipeline=nil;}
}
inline bool ReleaseProducerCreditLocked(State& s, SlotLease* lease) {
    if (!lease || !lease->producerActive) return false;
    lease->producerActive = false;
    if (s.producerInFlight) --s.producerInFlight;
    return true;
}
inline SlotLease::~SlotLease() {
#if defined(UFR_PIPELINE_TIMELINE_API)
    if(sourceSerial) UFRPipelineTimeline::NoteFGSlotLeaseReleased(sourceSerial);
#endif
    if(auto s=state.lock()) {
        {std::lock_guard<std::mutex> lock(s->mutex);ReleaseProducerCreditLocked(*s,this);slot->busy=false;if(s->borrowed)--s->borrowed;ReleasePoolIfIdle(*s);}
        s->available.notify_all();
    }
}
inline void Stop(const std::shared_ptr<State>& s,NSString* failure=nil) {
    dispatch_source_t timer=nil;
    {std::lock_guard<std::mutex> lock(s->mutex);s->active=false;
     if(failure&&!s->failure)s->failure=[failure copy];timer=s->timer;s->timer=nil;ReleasePoolIfIdle(*s);}
    if(timer)dispatch_source_cancel(timer);
    // Presented/copy callbacks can call Stop while the pacer worker is
    // blocked in the producer/present callback. Never join from that path;
    // Scheduler's owner/destructor performs the eventual join.
    if(s->pacer)s->pacer->requestStop();
    s->available.notify_all();
}
inline id<CAMetalDrawable> AcquireSource(const std::shared_ptr<State>& s,CAMetalLayer* layer) {
    const auto entered=std::chrono::steady_clock::now();
    const double acquireEnterHost=s->now();
    std::unique_lock<std::mutex> lock(s->mutex);
    if(layer!=s->layer||!s->active)return nil;
    const auto until=entered+std::chrono::milliseconds(s->product?1500:300);
    const auto bpUntil=std::min(until,entered+std::chrono::milliseconds(60));
    auto freeSlot=[&]()->std::shared_ptr<Slot>{for(auto& slot:s->slots)if(!slot->busy)return slot;return {};};
    auto backpressured=[&]()->bool{
        if(!s->product)return false;
        if(s->productMaxInFlight > 0) {
            const unsigned activeCount = (s->productInFlightMode == 1) ? s->producerInFlight : s->borrowed;
            if(activeCount >= static_cast<unsigned>(s->productMaxInFlight))
                return true;
        }
        return s->productMaxPacerQueued >= 0 && s->pacer &&
            s->pacer->queuedCount() > static_cast<size_t>(s->productMaxPacerQueued);
    };
    std::shared_ptr<Slot> slot;
    bool waitedBackpressure=false;
    double bpMsRecorded=0;
    while(s->active&&s->now()<s->deadline&&!(slot=freeSlot())) {
        if(s->available.wait_until(lock,until)==std::cv_status::timeout)break;
    }
    if(s->active&&slot&&backpressured()) {
        waitedBackpressure=true;
        const auto bpStart=std::chrono::steady_clock::now();
        while(s->active&&s->now()<s->deadline&&backpressured()) {
            if(s->available.wait_until(lock,bpUntil)==std::cv_status::timeout) {
                if(backpressured())++s->backpressureTimeouts;
                break;
            }
        }
        const double bpMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-bpStart).count();
        bpMsRecorded=bpMs;
        s->backpressureWaitMsWindow.add(bpMs);
        ++s->backpressureWaits;
        // Re-check slot availability after waking from backpressure wait.
        if(s->active&&!(slot=freeSlot())) {
            while(s->active&&s->now()<s->deadline&&!(slot=freeSlot())) {
                if(s->available.wait_until(lock,until)==std::cv_status::timeout)break;
            }
        }
    }
    s->maxSourceWaitMs=std::max(s->maxSourceWaitMs,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-entered).count());
    if(!s->active)return nil;
    if(!slot||!P::Detail::ValidLayer(layer,s->device,s->options)) {
        lock.unlock();Stop(s,slot?@"offscreen-layer-changed":@"offscreen-backbuffer-timeout");return nil;
    }
    const double acquireExitHost=s->now();
    uint32_t slotIdx=0;
    for(size_t i=0;i<s->slots.size();++i){if(s->slots[i].get()==slot.get()){slotIdx=static_cast<uint32_t>(i);break;}}
    slot->busy=true;++s->borrowed;s->peakBorrowed=std::max(s->peakBorrowed,s->borrowed);
    ++s->producerInFlight;s->peakProducerInFlight=std::max(s->peakProducerInFlight,s->producerInFlight);
    const uint64_t serial=++s->sourceSerial;
    const uint32_t borrowedNow=s->borrowed;
    auto lease=std::make_shared<SlotLease>();lease->state=s;lease->slot=slot;lease->sourceSerial=serial;lease->producerActive=true;
    auto* result=[UFROffscreenDrawableV1 new];result->sourceLease=std::move(lease);result->sourceLayer=layer;
    result->sourceIdentity=(NSUInteger(1)<<63)|serial;
    result->acquireEnterHost=acquireEnterHost;result->acquireExitHost=acquireExitHost;
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteFGAcquireSource(serial, slotIdx, borrowedNow, acquireEnterHost, acquireExitHost, bpMsRecorded);
#else
    (void)slotIdx;(void)borrowedNow;(void)bpMsRecorded;
#endif
    const std::weak_ptr<State> weak=s;
    result->rejectDirect=[weak]{if(auto alive=weak.lock())Stop(alive,@"direct-offscreen-adapter-present-not-supported");};
    (void)waitedBackpressure;
    return result;
}
inline void Finalize(State& s,Record& r) {
    const unsigned expected=unsigned(r.generatedSubmitted)+unsigned(r.realSubmitted);
    if(!r.settled&&(r.producerDone||r.abandoned)&&r.submissionResolved&&r.presentGPUDone+r.copyAbandoned>=expected&&
       (!r.generatedSubmitted||r.generatedCallback||r.generatedMetadataAbandoned)&&
       (!r.realSubmitted||r.realCallback||r.realMetadataAbandoned)) {
        r.settled=true;
        r.finalized=r.producerDone&&!r.abandoned&&!r.copyAbandoned&&!r.generatedMetadataAbandoned&&!r.realMetadataAbandoned&&
            (!r.generatedSubmitted||r.generatedCallback)&&(!r.realSubmitted||r.realCallback);
        if(s.pending)--s.pending;
    }
}
// Must destroy the returned lease OUTSIDE State::mutex: its destructor returns
// a slot to that same state and wakes the real nextDrawable boundary.
inline std::shared_ptr<SlotLease> ReleaseReadHoldIfDone(Job& job) {
    const auto& r=*job.record;
    if(r.producerDone&&r.submissionResolved&&r.presentGPUDone+r.copyAbandoned>=unsigned(r.generatedSubmitted)+unsigned(r.realSubmitted))
        return std::move(job.slot);
    return {};
}
inline std::shared_ptr<P::Detail::Lifetime> ReleaseFIHoldIfDone(Job& job) {
    const auto& r=*job.record;
    if(r.producerDone&&r.submissionResolved&&r.presentGPUDone+r.copyAbandoned>=unsigned(r.generatedSubmitted)+unsigned(r.realSubmitted))
        return std::move(job.fiHold);
    return {};
}
inline void MetadataAbandoned(const std::weak_ptr<State>& weak,const std::shared_ptr<Record>& r,bool generated) {
    auto s=weak.lock();if(!s)return;
    Stop(s,@"actual-presentation-metadata-block-abandoned");
    std::lock_guard<std::mutex> lock(s->mutex);
    bool& abandoned=generated?r->generatedMetadataAbandoned:r->realMetadataAbandoned;
    if(abandoned||(generated?r->generatedCallback:r->realCallback))return;
    abandoned=true;++s->metadataAbandoned;Finalize(*s,*r);
}
inline void CopyAbandoned(const std::weak_ptr<State>& weak,const std::shared_ptr<Job>& job,bool generated) {
    auto s=weak.lock();if(!s){job->slot.reset();return;}
    // First disable ALL slot reuse, before another reader can release its hold.
    // The production copy factory admits only retained-reference Metal CBs:
    // encoded resources stay owned by Metal even without a host callback.
    // Destruction of the last block is negative evidence, never GPU success.
    Stop(s,@"copy-completion-block-abandoned-without-GPU-terminal");
    std::shared_ptr<SlotLease> released;
    std::shared_ptr<P::Detail::Lifetime> fiHold;
    {std::lock_guard<std::mutex> lock(s->mutex);auto& r=*job->record;
     bool& abandoned=generated?r.generatedCopyAbandoned:r.realCopyAbandoned;
     if(abandoned||(generated?r.generatedPresentGPUDone:r.realPresentGPUDone))return;
     abandoned=true;++r.copyAbandoned;++s->copyAbandoned;
     released=ReleaseReadHoldIfDone(*job);fiHold=ReleaseFIHoldIfDone(*job);Finalize(*s,r);}
    released.reset();fiHold.reset();
}
inline void Presented(const std::weak_ptr<State>& weak,const std::shared_ptr<Record>& r,bool generated,id<MTLDrawable> d) {
    auto s=weak.lock();if(!s)return;NSString* failure=nil;
    const char* timingStatus=nullptr;
    double generatedActual=0,realActual=0,deltaMs=0,generatedTarget=0,realTarget=0;
    bool shouldLogTiming=false;
    {std::lock_guard<std::mutex> lock(s->mutex);bool& called=generated?r->generatedCallback:r->realCallback;
     if(called){++s->duplicates;return;}called=true;++s->callbacks;
     const double actual=d.presentedTime;
     const bool identityMatches=d.drawableID==(generated?r->generatedID:r->realID);
     auto timing=generated&&r->timing?std::static_pointer_cast<FITiming>(r->timing):nullptr;
     const bool guardedFallback=timing&&timing->gpuFailed.load(std::memory_order_acquire);
     if(!identityMatches) {
         ++s->identityFailures;failure=@"actual-drawable-identity-mismatch";
     }else if(!std::isfinite(actual)||actual<=0) {
         ++s->skipped;++s->consecutiveUnpresented;
         s->peakConsecutiveUnpresented=std::max(s->peakConsecutiveUnpresented,s->consecutiveUnpresented);
         (generated?r->generatedActual:r->realActual)=actual;
         if(!std::isfinite(actual))(generated?r->generatedTimingInvalid:r->realTimingInvalid)=true;
         if(guardedFallback) {
             r->timingChecked=true;
             failure=@"fi-gpu-error-guarded-copy-not-presented";
         }else if(s->consecutiveUnpresented>=Detail::kMaximumConsecutiveUnpresented)
             failure=@"actual-drawable-not-presented";
         if(s->product&&r->candidate&&!r->timingChecked&&r->generatedCallback&&r->realCallback&&
            (r->generatedTimingInvalid||r->realTimingInvalid)) {
             r->timingChecked=true;
             const double pairInterval=s->productPeriod>0?s->productPeriod:kInterval;
             const double delta=r->realActual-r->generatedActual;
             if(ObservePairTiming(*s,delta,pairInterval,timingStatus,shouldLogTiming))
                 failure=@"within-pair-actual-presentation-timing";
             generatedActual=r->generatedActual;realActual=r->realActual;deltaMs=delta*1000.0;
             generatedTarget=r->generatedTarget;realTarget=r->realTarget;
         }
     }else {
         s->consecutiveUnpresented=0;
         if(s->firstActual<=0)s->firstActual=actual;
         if(s->lastActual>0&&actual>s->lastActual) {
             ++s->actualIntervalCount;
             s->recentIntervals.push_back(actual-s->lastActual);
             if(s->recentIntervals.size()>kRecentDisplaySamples)s->recentIntervals.erase(s->recentIntervals.begin());
         }
         if(actual>s->lastActual)s->lastActual=actual;
         if(guardedFallback) {
             r->timingChecked=true;
             r->guardedFallback=true;
             ++s->guardedFallbackDisplays;
             failure=@"fi-gpu-error-guarded-native-fallback";
         }else {
             (generated?r->generatedActual:r->realActual)=actual;
             if(generated)++s->genDisplayed;else ++s->realDisplayed;
#if defined(UFR_PIPELINE_TIMELINE_API)
             UFRPipelineTimeline::NoteFGPresented(r->ordinal, generated, actual);
#endif
             const double producerEnd=std::isfinite(r->producerEnd)&&r->producerEnd>0?r->producerEnd:0;
             if(!generated) {
                 if(r->source>0 && actual>=r->source)
                     s->sourceToActualMsWindow.add((actual-r->source)*1000.0);
                 if(r->acquireEnterHost>0 && actual>=r->acquireEnterHost)
                     s->acquireEnterToActualMsWindow.add((actual-r->acquireEnterHost)*1000.0);
                 if(r->commitHost>0 && actual>=r->commitHost)
                     s->commitToActualMsWindow.add((actual-r->commitHost)*1000.0);
                 if(producerEnd>0 && r->realTarget>=producerEnd)
                     s->prodEndToTargetMsWindow.add((r->realTarget-producerEnd)*1000.0);
                 if(r->realTarget>0 && actual>=r->realTarget)
                     s->targetToActualMsWindow.add((actual-r->realTarget)*1000.0);
             }
             RecordObservation(*s,{r->ordinal,d.drawableID,generated,
                                   generated?r->generatedTarget:r->realTarget,actual,producerEnd});
             if(s->product&&r->candidate&&!r->timingChecked&&r->generatedCallback&&r->realCallback&&
                (r->generatedTimingInvalid||r->realTimingInvalid)) {
                 r->timingChecked=true;
                 const double pairInterval=s->productPeriod>0?s->productPeriod:kInterval;
                 const double delta=r->realActual-r->generatedActual;
                 if(ObservePairTiming(*s,delta,pairInterval,timingStatus,shouldLogTiming))
                     failure=@"within-pair-actual-presentation-timing";
                 generatedActual=r->generatedActual;
                 realActual=r->realActual;
                 deltaMs=delta*1000.0;
                 generatedTarget=r->generatedTarget;
                 realTarget=r->realTarget;
             }else if(r->candidate&&!r->timingChecked&&r->generatedActual>0&&r->realActual>0) {
                 r->timingChecked=true;
                 const double delta=r->realActual-r->generatedActual;
                 const double pairInterval=s->product&&s->productPeriod>0?s->productPeriod:kInterval;
                 if(ObservePairTiming(*s,delta,pairInterval,timingStatus,shouldLogTiming))
                     failure=@"within-pair-actual-presentation-timing";
                 generatedActual=r->generatedActual;
                 realActual=r->realActual;
                 deltaMs=delta*1000.0;
                 generatedTarget=r->generatedTarget;
                 realTarget=r->realTarget;
             }
         }
     }
     Finalize(*s,*r);}
    if(failure)Stop(s,failure);
    // ULog can perform synchronous I/O. Release the presenter mutex before
    // logging so a slow sink cannot block the next drawable submission.
    if(timingStatus&&shouldLogTiming)
        ULog("[GAME-FG] pair timing %s ordinal=%llu generated=%.9f real=%.9f deltaMs=%.3f genTarget=%.9f realTarget=%.9f",
             timingStatus,(unsigned long long)r->ordinal,generatedActual,realActual,deltaMs,generatedTarget,realTarget);
}
inline void CopyCompleted(const std::weak_ptr<State>& weak,const std::shared_ptr<Job>& job,bool generated,id<MTLCommandBuffer> cb) {
    if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;
    auto s=weak.lock();if(!s){job->slot.reset();return;}
    NSString* failure=nil;std::shared_ptr<SlotLease> released;
    std::shared_ptr<P::Detail::Lifetime> fiHold;
    {std::lock_guard<std::mutex> lock(s->mutex);auto& r=*job->record;
     bool& done=generated?r.generatedPresentGPUDone:r.realPresentGPUDone;if(done)return;done=true;++r.presentGPUDone;
     const auto queue=reinterpret_cast<uintptr_t>((__bridge void*)cb.commandQueue);
     (generated?r.generatedPresentCB:r.realPresentCB)=reinterpret_cast<uintptr_t>((__bridge void*)cb);
     (generated?r.generatedPresentQueue:r.realPresentQueue)=queue;
     (generated?r.generatedCopyGPUStart:r.realCopyGPUStart)=cb.GPUStartTime;
     (generated?r.generatedCopyGPUEnd:r.realCopyGPUEnd)=cb.GPUEndTime;
     const bool separate=cb.commandQueue&&cb.device==s->device&&queue!=r.producerQueue;
     if(separate&&cb.status==MTLCommandBufferStatusCompleted&&!cb.error)++s->copyCompleted;
     else{++r.presentGPUError;++s->copyErrors;failure=separate?@"copy-present-GPU-error":@"copy-present-queue-not-independent";}
     released=ReleaseReadHoldIfDone(*job);fiHold=ReleaseFIHoldIfDone(*job);Finalize(*s,r);}
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteFGPresentCopyCompleted(job->record->ordinal, generated, cb);
#endif
    released.reset();fiHold.reset();if(failure)Stop(s,failure);
}
inline id<CAMetalDrawable> AcquireDisplay(const std::shared_ptr<State>& s, double& waitedMs,
                                          double* outBegin=nullptr, double* outEnd=nullptr) {
    if(!P::Detail::ValidLayer(s->layer,s->device,s->options)){Stop(s,@"actual-layer-changed");return nil;}
    const double begin=s->now();id<CAMetalDrawable> d=s->acquire(s->layer);const double end=s->now();
    if(outBegin)*outBegin=begin;
    if(outEnd)*outEnd=end;
    NSString* failure=nil;
    if(!d)failure=@"actual-drawable-unavailable";
    else if(!P::Detail::ValidDrawable(d,s->layer,s->device,s->options,true))
        failure=@"actual-drawable-incompatible-texture";
    {std::lock_guard<std::mutex> lock(s->mutex);++s->acquireRequests;
     if(std::isfinite(end)&&end>=begin)waitedMs=(end-begin)*1000;
     s->maxDisplayWaitMs=std::max(s->maxDisplayWaitMs,waitedMs);
     if(!failure&&!RememberDrawableID(*s,d.drawableID))failure=@"actual-drawable-duplicate";
     if(failure)++s->acquireFailures;}
    if(failure){Stop(s,failure);return nil;}return d;
}
inline bool Submit(const std::shared_ptr<State>& s,std::shared_ptr<Job> job,bool generated,id<CAMetalDrawable> d,id<MTLTexture> source,double requestedTarget=0,double acquireMs=0,double acquireEnter=0,double acquireExit=0) {
    if(!d)return false;const auto r=job->record;const std::weak_ptr<State> weak=s;double target=0;
    {std::lock_guard<std::mutex> lock(s->mutex);const double now=s->now();
     if(!std::isfinite(now)||now<=0)return false;
     target=requestedTarget>0?std::max(now+.0005,requestedTarget):std::max(now+.0005,s->lastTarget+kInterval);s->lastTarget=target;
     (generated?r->generatedID:r->realID)=d.drawableID;(generated?r->generatedTarget:r->realTarget)=target;
     (generated ? r->generatedScheduledTarget : r->realScheduledTarget) = requestedTarget;
     (generated ? r->generatedAcquireMs : r->realAcquireMs) = acquireMs;}
    double submitHost=0;
    {std::lock_guard<std::mutex> lock(s->mutex);
     submitHost=s->now();
     if(generated)r->generatedSubmitHost=submitHost;else r->realSubmitHost=submitHost;}
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteFGPresentSubmit(r->ordinal, generated, target, acquireEnter, acquireExit, acquireMs, submitHost);
#else
    (void)acquireEnter;(void)acquireExit;(void)submitHost;
#endif
    UFROffscreenDrawableV1* adapter=generated?nil:job->adapter;
    auto observation=std::make_shared<UFRCompletionPresentV1::Detail::ProducerBlockToken>();
    observation->abandon=[weak,r,generated]{MetadataAbandoned(weak,r,generated);};
    [d addPresentedHandler:^(id<MTLDrawable> actual){
        observation->terminal.store(true,std::memory_order_release);
        Presented(weak,r,generated,actual);if(adapter)[adapter observedActualReal:actual];
    }];
    // A copied GPU completion block owns this state until its actual terminal.
    // Keeping block storage after completion must not keep resources alive.
    auto hold=std::make_shared<CopyBlockHold>();hold->state=s;
    hold->abandon=[weak,job,generated]{CopyAbandoned(weak,job,generated);};
    id<MTLEvent> waitEvent=nil;uint64_t waitValue=0;id<MTLBuffer> validity=nil;
    if(generated&&job->fiTiming) {
        std::lock_guard<std::mutex> timingLock(job->fiTiming->mutex);
        waitEvent=job->fiTiming->event;waitValue=job->fiTiming->eventValue;validity=job->fiTiming->validity;
    }
    MTLCommandBufferHandler completed=^(id<MTLCommandBuffer> cb){
        if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;
        if(hold->terminal.exchange(true,std::memory_order_acq_rel))return;
        auto alive=std::move(hold->state);CopyCompleted(alive,job,generated,cb);
    };
    const bool guarded=generated&&validity&&waitEvent&&waitValue&&s->guardedSubmit;
    bool submitted=false;
    if(guarded) {
        id<MTLTexture> fallback=job->slot&&job->slot->slot?job->slot->slot->original:nil;
        if(fallback)submitted=s->guardedSubmit(d,source,fallback,validity,target,waitEvent,waitValue,completed);
    }else submitted=s->submit(d,source,target,s->product&&generated,waitEvent,waitValue,completed);
    const double submitReturnHost=s->now();
    {std::lock_guard<std::mutex> lock(s->mutex);(generated?r->generatedSubmitted:r->realSubmitted)=submitted;
     (generated?r->generatedSubmitReturnHost:r->realSubmitReturnHost)=submitReturnHost;
     if(submitted) {
         ++s->presentRequests;
         if(guarded)++s->guardedCopyRequests;
     }}
    return submitted;
}
inline bool AcquireAndSubmit(const std::shared_ptr<State>& state,const std::shared_ptr<Job>& job,
                             bool generated,id<MTLTexture> source,double target=0) {
    // CAMetalLayer has a small drawable pool. Drain temporary Objective-C
    // references after every submit, including on the C++ pacing worker.
    @autoreleasepool {
        double waitedMs = 0, acqBegin = 0, acqEnd = 0;
        id<CAMetalDrawable> display = AcquireDisplay(state, waitedMs, &acqBegin, &acqEnd);
        return Submit(state,job,generated,display,source,target,waitedMs,acqBegin,acqEnd);
    }
}
inline void Drain(std::shared_ptr<State> s) {
    if(s->product)return;
    dispatch_async(s->hostQueue,^{@autoreleasepool{
        for(;;) {
            std::shared_ptr<Job> job;
            {std::lock_guard<std::mutex> lock(s->mutex);
             if(s->jobs.empty()||(!s->jobs.front()->ready&&!s->jobs.front()->abandoned)){s->submitting=false;return;}
             if(s->jobs.front()->record->candidate&&s->jobs.front()->fiReady &&
                !s->jobs.front()->fiReady->load(std::memory_order_acquire)){s->submitting=false;return;}
             job=std::move(s->jobs.front());s->jobs.pop_front();s->submitting=true;job->record->submitStart=s->now();}
            const auto r=job->record;bool generated=false,real=false;
            if(!job->abandoned&&r->producerOK) {
                if(job->slot) {
                    if(r->candidate)generated=AcquireAndSubmit(s,job,true,job->slot->slot->generated);
                    real=AcquireAndSubmit(s,job,false,job->slot->slot->original);
                }else real=Submit(s,job,false,job->native,nil);
            }
            std::shared_ptr<SlotLease> released;
            {std::lock_guard<std::mutex> lock(s->mutex);r->submissionResolved=true;r->submitEnd=s->now();
             if(!job->abandoned)released=ReleaseReadHoldIfDone(*job);Finalize(*s,*r);}
            released.reset();job->native=nil;job->adapter=nil;
            if(job->abandoned){job->slot.reset();job->fiHold.reset();}
            else if(r->producerOK&&(!real||(r->candidate&&!generated)))Stop(s,@"actual-copy-present-submission-failed");
        }
    }});
}
inline void DiscardProductJob(const std::shared_ptr<State>& state, const std::shared_ptr<Job>& job) {
    std::shared_ptr<SlotLease> released;
    std::shared_ptr<P::Detail::Lifetime> fiHold;
    bool wakeProducer = false;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto& record = *job->record;
        job->abandoned = true;
        record.abandoned = true;
        record.submissionResolved = true;
        wakeProducer = ReleaseProducerCreditLocked(*state, job->slot.get());
        released = ReleaseReadHoldIfDone(*job);
        fiHold = ReleaseFIHoldIfDone(*job);
        Finalize(*state, record);
    }
    if (wakeProducer) state->available.notify_all();
}
inline void ProducerTerminal(const std::weak_ptr<State>& weak,const std::shared_ptr<Job>& job,
    const std::shared_ptr<UFRCompletionPresentV1::Detail::ProducerBlockToken>& token,id<MTLCommandBuffer> cb) {
    if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;
    if(token->terminal.exchange(true,std::memory_order_acq_rel))return;
    auto s=weak.lock();if(!s){job->slot.reset();job->native=nil;job->adapter=nil;return;}
    const bool okay=cb.status==MTLCommandBufferStatusCompleted&&!cb.error;
    std::shared_ptr<P::Detail::Lifetime> completedFI;
    bool productActive=false;
    bool wakeProducer=false;
    UFRFramePacerV1::Entry entry;
    {std::lock_guard<std::mutex> lock(s->mutex);
     if(!s->product&&job->fiHold&&job->fiHold->generated)completedFI=std::move(job->fiHold);
     job->ready=true;auto& r=*job->record;
     r.producerDone=true;r.producerOK=okay;r.producerEnd=cb.GPUEndTime;r.ready=s->now();
     wakeProducer=ReleaseProducerCreditLocked(*s,job->slot.get());
     if(okay)++s->producerCompleted;else ++s->producerErrors;
     productActive=okay&&s->product&&s->active;
     if(productActive){
        entry.ordinal=job->record->ordinal;entry.payload=job;
        entry.fiReady=job->fiReady;
        entry.queuedAt=r.ready;
        entry.candidate=r.candidate;
     }
    }
    if(wakeProducer)s->available.notify_all();
    if(completedFI)completedFI->releaseResourceHold();
    if(s->product) {
        if(productActive&&s->pacer&&s->pacer->enqueue(std::move(entry)))return;
        if(!okay)Stop(s,@"producer-GPU-error");
        DiscardProductJob(s,job);
    } else {
        if(!okay)Stop(s,@"producer-GPU-error");
        Drain(s);
    }
}
} // Detail

class Presenter {
    std::shared_ptr<Detail::State> state_;
    explicit Presenter(std::shared_ptr<Detail::State> s):state_(std::move(s)){}
    static std::unique_ptr<Presenter> Prepared(id<MTLDevice> device,CAMetalLayer* layer,
        const P::Options& options,NSArray* originals,NSArray* generated,id<MTLRenderPipelineState> pipeline,
        SubmitCopy submit,double(^now)(void),P::AcquireDrawable acquire,bool product,
        SubmitGuardedCopy guardedSubmit=nil) {
        if(!device||!pipeline||!submit||!now||!P::Detail::ValidOptions(options)||
           !P::Detail::ValidLayer(layer,device,options)||layer.maximumDrawableCount!=3||
           originals.count!=3||generated.count!=(product?0:originals.count))return {};
        auto s=std::make_shared<Detail::State>();s->device=device;s->layer=layer;s->options=options;
        s->flipPipeline=pipeline;s->submit=[submit copy];s->guardedSubmit=[guardedSubmit copy];
        s->now=[now copy];s->product=product;
        s->acquire=acquire?[acquire copy]:[^id<CAMetalDrawable>(CAMetalLayer* l){return [l nextDrawable];} copy];
        for(unsigned i=0;i<3;i++) {
            id<MTLTexture> a=originals[i],b=product?nil:generated[i];
            if(!P::Detail::Shape(a,device,options,MTLPixelFormatBGRA8Unorm)||
               a.storageMode!=MTLStorageModeShared||!(a.usage&MTLTextureUsageRenderTarget)||
               !(a.usage&MTLTextureUsageShaderRead)||!a.allocatedSize)return {};
            if(!product&&(!P::Detail::Shape(b,device,options,MTLPixelFormatBGRA8Unorm)||a==b||
               !(b.usage&MTLTextureUsageRenderTarget)||!(b.usage&MTLTextureUsageShaderRead)||!b.allocatedSize))return {};
            for(auto& slot:s->slots)
                if(a==slot->original||a==slot->generated||(b&&(b==slot->original||b==slot->generated)))return {};
            if(a.allocatedSize>Detail::kOwnLimit-s->ownBytes)return {};
            s->ownBytes+=a.allocatedSize;
            const uint64_t generatedBytes=b.allocatedSize;
            if(generatedBytes>Detail::kOwnLimit-s->ownBytes)return {};
            s->ownBytes+=generatedBytes;
            auto slot=std::make_shared<Detail::Slot>();
            slot->original=a;slot->generated=b;s->slots.push_back(slot);
        }
        s->peakOwnBytes=s->ownBytes;s->hostQueue=dispatch_queue_create("org.ufr.offscreen.present",DISPATCH_QUEUE_SERIAL);
        return std::unique_ptr<Presenter>(new Presenter(std::move(s)));
    }
public:
    ~Presenter() {
        stop();
        if (state_ && state_->pacer) {
            // Shutdown can run under the game bridge lock. Keep State alive
            // until the worker returns and join on the presenter queue.
            auto draining = std::move(state_);
            dispatch_async(draining->hostQueue, ^{
                draining->pacer->stopAndDrain();
            });
        }
    }
    Presenter(const Presenter&)=delete;Presenter& operator=(const Presenter&)=delete;
    static std::unique_ptr<Presenter> Create(id<MTLDevice> device,CAMetalLayer* layer,const P::Options& options,
        SubmitCopy submit,NSError** error=nullptr,P::AcquireDrawable acquire=nil,bool product=false,
        SubmitGuardedCopy guardedSubmit=nil) {
        if(!P::Detail::ValidOptions(options)||!P::Detail::ValidLayer(layer,device,options)||
           uint64_t(options.width)*options.height*4*(product?3:6)>Detail::kOwnLimit){
            P::Detail::Fail(error,@"offscreen allocation budget or layer shape invalid");return {};
        }
        id<MTLLibrary> lib=[device newLibraryWithSource:P::Detail::ShaderSource() options:nil error:error];if(!lib)return {};
        auto* d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[lib newFunctionWithName:@"ufr_present_vertex"];
        d.fragmentFunction=[lib newFunctionWithName:@"ufr_present_fragment"];d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
        id<MTLRenderPipelineState> p=[device newRenderPipelineStateWithDescriptor:d error:error];if(!p)return {};
        auto* originals=[NSMutableArray array];auto* generated=[NSMutableArray array];
        for(unsigned i=0;i<3;i++) {
            auto* td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:options.width height:options.height mipmapped:NO];
            td.storageMode=MTLStorageModeShared;td.hazardTrackingMode=MTLHazardTrackingModeTracked;
            td.usage=MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget;
            id<MTLTexture> a=[device newTextureWithDescriptor:td];if(!a)return {};
            a.label=@"UFR owned final render backbuffer";[originals addObject:a];
            // Product copies the leased MetalFX output directly. Only the
            // finite path stages a separate display-orientation texture.
            if(product)continue;
            td.storageMode=MTLStorageModePrivate;
            id<MTLTexture> b=[device newTextureWithDescriptor:td];if(!b)return {};
            b.label=@"UFR owned display-orientation generated backbuffer";[generated addObject:b];
        }
        return Prepared(device,layer,options,originals,generated,p,submit,^double{return CACurrentMediaTime();},
                        acquire,product,guardedSubmit);
    }
#if defined(UFR_FRAME_PRESENT_TESTING)
    static std::unique_ptr<Presenter> CreateForTesting(id<MTLDevice>,CAMetalLayer*,
        const P::Options&,NSArray*,NSArray*,id<MTLRenderPipelineState>,SubmitCopy,
        double (^)(void),P::AcquireDrawable=nil,bool product=false,SubmitGuardedCopy guardedSubmit=nil);
#endif
    bool arm(double now) {
        auto s=state_;std::lock_guard<std::mutex> lock(s->mutex);
        if(s->armed||!std::isfinite(now)||now<=0||std::abs(now-s->now())>.05)return false;
        s->armed=s->active=true;s->deadline=s->options.unbounded?INFINITY:now+s->options.maximumSeconds;
        if(s->options.unbounded) {
            if(s->product) {
                const std::weak_ptr<Detail::State> weak=s;
                s->pacer=std::make_unique<UFRFramePacerV1::Scheduler>(s->productPeriod,s->now(),
                    [weak](const std::shared_ptr<void>& payload,bool generated,double target) {
                        auto alive=weak.lock();if(!alive)return false;
                        auto job=std::static_pointer_cast<Detail::Job>(payload);
                        if(!job||!job->record){
                            Detail::Stop(alive,@"pacer-invalid-job-payload");
                            return false;
                        }
                        std::shared_ptr<Detail::SlotLease> slot;
                        std::shared_ptr<P::Detail::Lifetime> fiHold;
                        id<MTLTexture> source=nil;
                        bool invalid=false;
                        {
                            std::lock_guard<std::mutex> lock(alive->mutex);
                            if(!alive->active||job->abandoned||!job->slot||!job->slot->slot)
                                invalid=true;
                            else {
                                slot=job->slot;
                                if(generated) {
                                    fiHold=job->fiHold;
                                    if(!fiHold) invalid=true;
                                    else {
                                        std::lock_guard<std::mutex> fiLock(fiHold->mutex);
                                        source=fiHold->generated;
                                        if(!source) invalid=true;
                                    }
                                } else {
                                    source=job->slot->slot->original;
                                    if(!source) invalid=true;
                                }
                            }
                        }
                        if(invalid){
                            Detail::Stop(alive,generated?@"pacer-generated-source-missing":@"pacer-real-source-missing");
                            return false;
                        }
                        bool okay=Detail::AcquireAndSubmit(alive,job,generated,source,target);
                        if(!okay){Detail::Stop(alive,@"actual-copy-present-submission-failed");return false;}
                        if(!generated) {
                            std::shared_ptr<Detail::SlotLease> released;
                            std::shared_ptr<P::Detail::Lifetime> fiHold;
                            {std::lock_guard<std::mutex> lock(alive->mutex);auto& r=*job->record;
                             r.submissionResolved=true;r.submitEnd=alive->now();released=Detail::ReleaseReadHoldIfDone(*job);
                             fiHold=Detail::ReleaseFIHoldIfDone(*job);Detail::Finalize(*alive,r);}
                            released.reset();fiHold.reset();
                        }
                        return okay;
                    },
                    [weak](const std::shared_ptr<void>& payload) {
                        auto alive=weak.lock();if(!alive)return;
                        auto job=std::static_pointer_cast<Detail::Job>(payload);
                        if(!job||!job->record)return;
                        Detail::DiscardProductJob(alive,job);
                    },
                    s->productSubmissionLeadPeriods,
                    [weak]{
                        if(auto alive=weak.lock()) alive->available.notify_all();
                    });
                s->pacer->start(^double{return CACurrentMediaTime();},s->lastActual);
            }
            return true;
        }
        const std::weak_ptr<Detail::State> weak=s;
        s->timer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,dispatch_get_global_queue(QOS_CLASS_UTILITY,0));
        if(!s->timer){s->active=false;return false;}
        dispatch_source_set_timer(s->timer,dispatch_time(DISPATCH_TIME_NOW,int64_t(s->options.maximumSeconds*NSEC_PER_SEC)),DISPATCH_TIME_FOREVER,NSEC_PER_MSEC);
        dispatch_source_set_event_handler(s->timer,^{if(auto alive=weak.lock())Detail::Stop(alive);});dispatch_resume(s->timer);return true;
    }
    SourceFactory sourceFactory() const {auto s=state_;return ^id<CAMetalDrawable>(CAMetalLayer* l){return Detail::AcquireSource(s,l);};}
    void configureProductHz(unsigned hz) {if(state_&&hz)state_->productPeriod=1.0/double(hz);}
    void configureProductLead(double leadPeriods) {
        if(state_&&std::isfinite(leadPeriods)&&leadPeriods>=1.0&&leadPeriods<=2.5)
            state_->productSubmissionLeadPeriods=leadPeriods;
    }
    void configureProductMaxPacerQueued(int maxQueued) {
        if(state_) state_->productMaxPacerQueued=(maxQueued>=0&&maxQueued<=2)?maxQueued:-1;
    }
    void configureProductMaxInFlight(int maxInFlight) {
        if(state_) state_->productMaxInFlight=(maxInFlight>=1&&maxInFlight<=3)?maxInFlight:0;
    }
    void configureProductInFlightMode(int mode) {
        if(state_) state_->productInFlightMode=(mode==1)?1:0;
    }
    void stop(){if(state_)Detail::Stop(state_);}
    double minimumFallbackTime() const {auto s=state_;std::lock_guard<std::mutex> lock(s->mutex);
        const double period=s->product&&s->productPeriod>0?s->productPeriod:Detail::kInterval;
        return s->lastTarget+period;}
    bool consume(id<MTLCommandBuffer> cb,id<CAMetalDrawable> drawable,CAMetalLayer* layer,id<MTLTexture> generated,
        std::shared_ptr<void> lease,uint64_t ordinal,double source,
        std::shared_ptr<std::atomic<bool>> fiReady={},id<MTLEvent> fiReadyEvent=nil,uint64_t fiReadyEventValue=0,
        double fiCommitHost=0,double fiGPUStart=0,double fiGPUEnd=0,std::shared_ptr<FITiming> fiTiming={}) {
        auto s=state_;const bool adapter=[drawable isKindOfClass:[UFROffscreenDrawableV1 class]];
        bool productNativeTransition=false;
        {
            std::lock_guard<std::mutex> lock(s->mutex);
            if(!adapter&&!s->active&&s->jobs.empty()&&!s->submitting&&!s->borrowed)return false;
            productNativeTransition=s->product&&!adapter;
        }
        // Product pacing owns only the three offscreen source slots.  A
        // native drawable can arrive during a transition or when the source
        // factory was bypassed; never enqueue that job into the product
        // scheduler, whose real half requires a SlotLease.  Returning false
        // lets the bridge pass this one frame through the game's native
        // present while the product queue remains alive for the next adapter.
        if(productNativeTransition){
            return false;
        }
        if(!cb||!cb.retainedReferences||cb.device!=s->device||!cb.commandQueue||cb.commandQueue.device!=s->device||
           cb.status>MTLCommandBufferStatusEnqueued||layer!=s->layer||!P::Detail::ValidLayer(layer,s->device,s->options)) {
            Detail::Stop(s,@"invalid-offscreen-producer");return adapter;
        }
        auto job=std::make_shared<Detail::Job>();auto r=std::make_shared<Detail::Record>();job->record=r;
        if(adapter) {
            auto* a=(UFROffscreenDrawableV1*)drawable;std::lock_guard<std::mutex> lock(a->sourceMutex);
            if(!a->sourceLease||a->sourceLease->state.lock()!=s){Detail::Stop(s,@"offscreen-adapter-already-consumed-or-foreign");return true;}
            r->acquireEnterHost=a->acquireEnterHost;r->acquireExitHost=a->acquireExitHost;
            job->slot=std::move(a->sourceLease);job->adapter=a;
        }else {
            if(!P::Detail::ValidDrawable(drawable,layer,s->device,s->options)){Detail::Stop(s,@"invalid-native-transition-drawable");return false;}
            job->native=drawable;
        }
        r->ordinal=ordinal;r->source=source;r->commitHost=s->now();r->producerCB=reinterpret_cast<uintptr_t>((__bridge void*)cb);
        r->producerQueue=reinterpret_cast<uintptr_t>((__bridge void*)cb.commandQueue);
        {
            std::lock_guard<std::mutex> lock(s->mutex);
            if(ordinal)++s->sourceFrames;
            r->candidate=s->active&&job->slot&&generated&&lease&&std::isfinite(source)&&source>0&&
                P::Detail::Shape(generated,s->device,s->options,MTLPixelFormatRGBA8Unorm)&&
                generated.storageMode==MTLStorageModePrivate&&(generated.usage&MTLTextureUsageShaderRead);
            if(r->candidate) {
                job->fiHold=std::make_shared<P::Detail::Lifetime>();job->fiHold->generated=generated;
                job->fiHold->pipeline=s->flipPipeline;job->fiHold->outputLease=std::move(lease);++s->acceptedPairs;
                job->fiReady=std::move(fiReady);
                job->fiReadyEvent=fiReadyEvent;job->fiReadyEventValue=fiReadyEventValue;
                job->fiTiming=fiTiming?std::move(fiTiming):std::make_shared<FITiming>();
                { std::lock_guard<std::mutex> timingLock(job->fiTiming->mutex);
                  if(fiReadyEvent&&(!job->fiTiming->event||!job->fiTiming->eventValue)) {
                      job->fiTiming->event=fiReadyEvent;job->fiTiming->eventValue=fiReadyEventValue;
                  }
                  if(fiCommitHost>0)job->fiTiming->commitHost=fiCommitHost;
                  if(fiGPUStart>0)job->fiTiming->gpuStart=fiGPUStart;
                  if(fiGPUEnd>0)job->fiTiming->gpuEnd=fiGPUEnd;
                }
                r->timing=job->fiTiming;
                r->fiCommitHost=fiCommitHost;r->fiGPUStart=fiGPUStart;r->fiGPUEnd=fiGPUEnd;
            }else ++s->originalOnly;
            ++s->pending;s->peakPending=std::max(s->peakPending,s->pending);Detail::RecordPair(*s,r);
            if(!s->product)s->jobs.push_back(job);
        }
        if(r->candidate&&!s->product&&!P::Detail::Encode(cb,job->slot->slot->generated,generated,s->flipPipeline)) {
            {std::lock_guard<std::mutex> lock(s->mutex);r->candidate=false;--s->acceptedPairs;++s->originalOnly;}
            Detail::Stop(s,@"offscreen-generated-copy-encoder-unavailable");
        }
        const std::weak_ptr<Detail::State> weak=s;auto token=std::make_shared<UFRCompletionPresentV1::Detail::ProducerBlockToken>();
        token->abandon=[weak,job]{if(auto alive=weak.lock()) {
            Detail::Stop(alive,@"producer-block-abandoned-without-GPU-terminal");
            bool wakeProducer = false;
            {std::lock_guard<std::mutex> lock(alive->mutex);
             if(job->abandoned)return;job->abandoned=true;job->record->abandoned=true;++alive->producerAbandoned;
             wakeProducer=Detail::ReleaseProducerCreditLocked(*alive,job->slot.get());}
            if(wakeProducer)alive->available.notify_all();
            Detail::Drain(alive);
        }};
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done){Detail::ProducerTerminal(weak,job,token,done);}];
#if defined(UFR_PIPELINE_TIMELINE_API)
        UFRPipelineTimeline::NoteFGGameCB(job->slot ? job->slot->sourceSerial : 0, ordinal, r->candidate, source, r->commitHost, cb);
#endif
        return true;
    }
    void wake() { if(state_){if(state_->pacer)state_->pacer->notify();else Detail::Drain(state_);} }
    NSDictionary* status(bool detailed=false) const {
        auto s=state_;std::lock_guard<std::mutex> lock(s->mutex);std::vector<double> times,intervals;
        uint64_t intervalCount=s->actualIntervalCount;double span=s->lastActual>0&&s->firstActual>0?s->lastActual-s->firstActual:0;
        if(detailed&&!s->product) {
            for(auto& o:s->observations)times.push_back(o.actual);std::sort(times.begin(),times.end());
            intervals.clear();for(size_t i=1;i<times.size();i++)if(times[i]>times[i-1])intervals.push_back(times[i]-times[i-1]);
            span=0;for(double d:intervals)span+=d;intervalCount=intervals.size();
        } else intervals=s->recentIntervals;
        auto sorted=intervals;std::sort(sorted.begin(),sorted.end());
        const double p95=sorted.empty()?0:sorted[std::min(sorted.size()-1,size_t(std::ceil(sorted.size()*.95)-1))];
        auto* observations=[NSMutableArray array];auto* records=[NSMutableArray array];
        auto* recent=[NSMutableArray array];
        for(auto& o:s->recentObservations)[recent addObject:@{@"sourceOrdinal":@(o.ordinal),@"drawableID":@(o.drawableID),
            @"kind":o.generated?@"generated":@"real",@"targetHostTime":@(o.target),@"actualPresentedHostTime":@(o.actual),
            @"producerGPUEndTime":@(o.producerEnd)}];
        if(detailed) {
            if(s->product)observations=recent;
            else for(auto& o:s->observations)[observations addObject:@{@"sourceOrdinal":@(o.ordinal),@"drawableID":@(o.drawableID),
                @"kind":o.generated?@"generated":@"real",@"targetHostTime":@(o.target),@"actualPresentedHostTime":@(o.actual)}];
            for(size_t i=0;i<s->records.size();i++) {
                if(i>=Detail::kFirstDetailedPairs&&i+Detail::kLastDetailedPairs<s->records.size())continue;
                auto& r=*s->records[i];
                double fiCommit=r.fiCommitHost,fiStart=r.fiGPUStart,fiEnd=r.fiGPUEnd;
                double fiCallback=0, fiReady=0;
                bool fiGpuFailed=false,fiValidityAvailable=false;
                if(r.timing) {
                    auto timing=std::static_pointer_cast<FITiming>(r.timing);
                    std::lock_guard<std::mutex> timingLock(timing->mutex);
                    fiCommit=timing->commitHost;fiStart=timing->gpuStart;fiEnd=timing->gpuEnd;
                    fiCallback=timing->completionCallbackHost;fiReady=timing->readinessHost;
                    fiGpuFailed=timing->gpuFailed.load(std::memory_order_acquire);
                    fiValidityAvailable=timing->validity!=nil;
                }
                [records addObject:@{@"sourceOrdinal":@(r.ordinal),@"candidate":@(r.candidate),
                    @"producerCommandBuffer":@(r.producerCB),@"producerCommandQueue":@(r.producerQueue),
                    @"generatedPresentCommandBuffer":@(r.generatedPresentCB),@"realPresentCommandBuffer":@(r.realPresentCB),
                    @"generatedPresentCommandQueue":@(r.generatedPresentQueue),@"realPresentCommandQueue":@(r.realPresentQueue),
                    @"generatedDrawableID":@(r.generatedID),@"realDrawableID":@(r.realID),
                    @"sourceHostTime":@(r.source),@"producerGPUEndTime":@(r.producerEnd),@"readyHostTime":@(r.ready),
                    @"fiCommitHostTime":@(fiCommit),@"fiGPUStartTime":@(fiStart),@"fiGPUEndTime":@(fiEnd),
                    @"fiCompletionCallbackHostTime":@(fiCallback),@"fiReadinessHostTime":@(fiReady),
                    @"fiGpuFailed":@(fiGpuFailed),@"fiValidityAvailable":@(fiValidityAvailable),
                    @"generatedSubmitHostTime":@(r.generatedSubmitHost),@"realSubmitHostTime":@(r.realSubmitHost),
                    @"generatedSubmitReturnHostTime":@(r.generatedSubmitReturnHost),@"realSubmitReturnHostTime":@(r.realSubmitReturnHost),
                    @"generatedCopyGPUStartTime":@(r.generatedCopyGPUStart),@"generatedCopyGPUEndTime":@(r.generatedCopyGPUEnd),
                    @"realCopyGPUStartTime":@(r.realCopyGPUStart),@"realCopyGPUEndTime":@(r.realCopyGPUEnd),
                    @"submitStartHostTime":@(r.submitStart),@"submitEndHostTime":@(r.submitEnd),
                    @"generatedTargetHostTime":@(r.generatedTarget),@"realTargetHostTime":@(r.realTarget),
                    @"generatedScheduledTargetHostTime":@(r.generatedScheduledTarget),@"realScheduledTargetHostTime":@(r.realScheduledTarget),
                    @"generatedDrawableAcquireMs":@(r.generatedAcquireMs),@"realDrawableAcquireMs":@(r.realAcquireMs),
                    @"generatedActualHostTime":@(r.generatedActual),@"realActualHostTime":@(r.realActual),
                    @"producerGPUOK":@(r.producerOK),@"producerAbandoned":@(r.abandoned),
                    @"producerTerminalObserved":@(r.producerDone),@"settled":@(r.settled),
                    @"generatedMetadataAbandoned":@(r.generatedMetadataAbandoned),@"realMetadataAbandoned":@(r.realMetadataAbandoned),
                    @"generatedCopyCompletionAbandoned":@(r.generatedCopyAbandoned),@"realCopyCompletionAbandoned":@(r.realCopyAbandoned),
                    @"guardedNativeFallback":@(r.guardedFallback),
                    @"generatedSubmitted":@(r.generatedSubmitted),@"realSubmitted":@(r.realSubmitted),
                    @"presentGPUCompletedCount":@(r.presentGPUDone),@"presentGPUErrorCount":@(r.presentGPUError),@"fullyObserved":@(r.finalized)}];
            }
        }
        return @{@"backend":@"owned-offscreen-backbuffers-ordered-independent-copy-CBs",@"active":@(s->active),
            @"everArmed":@(s->armed),@"terminalReason":s->failure?:@"stopped",@"failure":s->failure?:(id)[NSNull null],
            @"ownByteLimit":@(Detail::kOwnLimit),@"ownAllocatedBytes":@(s->ownBytes),@"peakOwnAllocatedBytes":@(s->peakOwnBytes),
            @"borrowedSlots":@(s->borrowed),@"peakBorrowedSlots":@(s->peakBorrowed),@"pendingPairs":@(s->pending),
            @"peakPendingPairs":@(s->peakPending),@"queuedOriginals":@(s->jobs.size()),@"submitting":@(s->submitting),
            @"sourceFrames":@(s->sourceFrames),@"acceptedPairs":@(s->acceptedPairs),@"originalOnlyFallbacks":@(s->originalOnly),
            @"producerGPUCompletedSourceFrames":@(s->producerCompleted),@"producerGPUErrorSourceFrames":@(s->producerErrors),
            @"producerAbandonedSourceFrames":@(s->producerAbandoned),@"presentationMetadataAbandoned":@(s->metadataAbandoned),
            @"copyCompletionAbandoned":@(s->copyAbandoned),
            @"presentQueueGPUCompleted":@(s->copyCompleted),@"presentQueueGPUErrors":@(s->copyErrors),
            @"presentRequests":@(s->presentRequests),@"presentedCallbacks":@(s->callbacks),
            @"presentedRealFrames":@(s->realDisplayed),@"presentedGeneratedFrames":@(s->genDisplayed),
            @"generatedDropped":@(s->pacer?s->pacer->generatedDropped():0),
            @"sourceOverflowDrops":@(s->pacer?s->pacer->sourceOverflowDrops():0),
            @"candidateTimeoutDrops":@(s->pacer?s->pacer->candidateTimeoutDrops():0),
            @"candidateTimeoutAgeMs":Detail::PacerTimeoutAgeStatus(s->pacer.get()),
            @"pacerPresented":@(s->pacer?s->pacer->pacerPresented():0),
            @"pacerQueuedPairs":@(s->pacer?s->pacer->queuedCount():0),
            @"maxPacerQueuedConfig":@(s->productMaxPacerQueued),
            @"maxInFlightConfig":@(s->productMaxInFlight),
            @"inFlightModeConfig":@(s->productInFlightMode),
            @"producerInFlight":@(s->producerInFlight),
            @"peakProducerInFlight":@(s->peakProducerInFlight),
            @"backpressureWaits":@(s->backpressureWaits),
            @"backpressureTimeouts":@(s->backpressureTimeouts),
            @"sameFrameLatency":@{
                @"backpressureWaitMs":Detail::TimingSummaryStatus(s->backpressureWaitMsWindow.summary()),
                @"sourceToActualPresentedMs":Detail::TimingSummaryStatus(s->sourceToActualMsWindow.summary()),
                @"acquireEnterToActualPresentedMs":Detail::TimingSummaryStatus(s->acquireEnterToActualMsWindow.summary()),
                @"commitToActualPresentedMs":Detail::TimingSummaryStatus(s->commitToActualMsWindow.summary()),
                @"prodEndToTargetMs":Detail::TimingSummaryStatus(s->prodEndToTargetMsWindow.summary()),
                @"targetToActualMs":Detail::TimingSummaryStatus(s->targetToActualMsWindow.summary()),
            },
            @"pacerGridHz":@(s->pacer?s->pacer->gridHz():0),
            @"pacerSubmissionLeadPeriods":@(s->pacer?s->pacer->submissionLeadPeriods():s->productSubmissionLeadPeriods),
            @"pairExpectedIntervalMs":@((s->product&&s->productPeriod>0?s->productPeriod:Detail::kInterval)*1000.0),
            @"repeatOrMissedVsyncs":@(s->pacer?s->pacer->repeatOrMissedVsyncs():0),
            @"skippedOrUnpresented":@(s->skipped),@"timingFailures":@(s->timingFailures),
            @"recoverableTimingJitter":@(s->recoverableTimingJitter),@"hardTimingFailures":@(s->hardTimingFailures),
            @"consecutiveHardTimingFailures":@(s->consecutiveHardTimingFailures),
            @"peakConsecutiveHardTimingFailures":@(s->peakConsecutiveHardTimingFailures),
            @"pairTimingLogs":@(s->pairTimingLogs),@"pairTimingLogsSuppressed":@(s->pairTimingLogsSuppressed),
            @"guardedCopyRequests":@(s->guardedCopyRequests),@"guardedFallbackDisplays":@(s->guardedFallbackDisplays),
            @"duplicateCallbacks":@(s->duplicates),
            @"peakConsecutiveUnpresented":@(s->peakConsecutiveUnpresented),@"drawableIdentityFailures":@(s->identityFailures),
            @"acquireRequests":@(s->acquireRequests),@"acquireFailures":@(s->acquireFailures),
            @"maximumSourceBackbufferWaitMs":@(s->maxSourceWaitMs),@"maximumActualDrawableWaitMs":@(s->maxDisplayWaitMs),
            @"actualPresentedHz":@(span>0?intervalCount/span:0),@"actualWindowSeconds":@(span),@"actualIntervalCount":@(intervalCount),
            @"actualP95IntervalMs":@(p95*1000),@"validated120Hz":@NO,@"recentObservations":recent,@"observations":observations,@"pairs":records,
            @"pairRecordCount":@(s->pairRecordCount),@"detailedPairRecordCount":@(records.count),
            @"omittedPairRecords":@(s->pairRecordCount-records.count),
            @"measurement":@"Only actual layer drawable positive presentedTime callbacks; offscreen IDs never count as display"};
    }
};
#if defined(UFR_FRAME_PRESENT_TESTING)
inline std::unique_ptr<Presenter> Presenter::CreateForTesting(id<MTLDevice> d,CAMetalLayer* l,
    const P::Options& o,NSArray* a,NSArray* b,id<MTLRenderPipelineState> p,SubmitCopy submit,
    double(^now)(void),P::AcquireDrawable acquire,bool product,SubmitGuardedCopy guardedSubmit) {
    return Prepared(d,l,o,a,b,p,submit,now,acquire,product,guardedSubmit);
}
#endif
}
