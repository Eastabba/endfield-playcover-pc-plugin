#pragma once
#include "UFRFramePresent.hpp"
#include <deque>
#include <functional>

// Explicit finite experiment. Generated pixels are copied on the producer CB;
// no FI texture is read by the independent presentation queue. Every original,
// including non-generated fallbacks, enters one ordinal-ordered host queue.
// SubmitDrawable must create/commit ONE distinct CB on a separate Metal queue,
// register the supplied completion block and one atTime present, under the
// caller's internal-hook scope. It must never capture this presenter.
namespace UFRCompletionPresentV1 {
using SubmitDrawable = bool (^)(id<CAMetalDrawable>, double, MTLCommandBufferHandler);
namespace P = UFRFramePresentV1;
namespace Detail {
constexpr double kInterval = 1.0/120.0;
struct Record {
    uint64_t ordinal=0;
    uintptr_t producerQueue=0, producerCB=0;
    NSUInteger generatedID=0,realID=0;
    double source=0,delta=0,producerEnd=0,ready=0,submitStart=0,submitEnd=0;
    double fiCommitHost=0,fiGPUStart=0,fiGPUEnd=0;
    double generatedSubmitHost=0,realSubmitHost=0;
    double generatedCopyGPUStart=0,generatedCopyGPUEnd=0;
    double realCopyGPUStart=0,realCopyGPUEnd=0;
    std::shared_ptr<void> timing;
    double generatedTarget=0,realTarget=0,generatedActual=0,realActual=0;
    bool candidate=false,producerDone=false,producerOK=false,abandoned=false;
    bool generatedCallback=false,realCallback=false;
    bool generatedSubmitted=false,realSubmitted=false,submissionResolved=false;
    bool finalized=false,timingChecked=false;
    bool generatedPresentGPUDone=false,realPresentGPUDone=false;
    uintptr_t generatedPresentCB=0,realPresentCB=0,generatedPresentQueue=0,realPresentQueue=0;
    unsigned presentGPUDone=0,presentGPUError=0;
};
struct Job {
    std::shared_ptr<Record> record;
    __strong id<CAMetalDrawable> original=nil,generated=nil;
    std::shared_ptr<P::Detail::Lifetime> resourceHold;
    bool ready=false,abandoned=false;
    void clearDrawables() { original=nil;generated=nil; }
};
struct ProducerBlockToken {
    std::atomic<bool> terminal{false};
    std::function<void()> abandon;
    ~ProducerBlockToken() { if(!terminal.load(std::memory_order_acquire)&&abandon)abandon(); }
};
struct State {
    std::mutex mutex;
    P::Options options;
    __weak CAMetalLayer* layer=nil;
    __strong id<MTLDevice> device=nil;
    __strong id<MTLRenderPipelineState> pipeline=nil;
    __strong id<CAMetalDrawable> spare=nil;
    __strong dispatch_queue_t acquireQueue=nil,hostQueue=nil;
    __strong dispatch_source_t timer=nil;
    SubmitDrawable submit=nil;
    P::AcquireDrawable acquire=nil;
    double (^now)(void)=nil;
    bool armed=false,active=false,acquiring=false;
    uint64_t generation=0,requests=0,sourceFrames=0,previousOrdinal=0;
    double previousSource=0,started=0,deadline=0,lastTarget=0,maxAcquireMs=0;
    NSString* failure=nil;
    uint64_t acceptedPairs=0,presentRequests=0,callbacks=0,realDisplayed=0,genDisplayed=0;
    uint64_t skipped=0,timingFailures=0,duplicates=0,producerErrors=0,producerCompleted=0;
    uint64_t presentGPUCompleted=0,presentGPUErrors=0,acquireRequests=0,acquireReturns=0;
    uint64_t acquireFailures=0,discardedSpares=0,originalFallbacks=0;
    unsigned pending=0,peakPending=0;
    std::array<uint64_t,static_cast<unsigned>(P::Reason::Count)> reasons{};
    std::vector<NSUInteger> usedIDs;
    std::vector<std::shared_ptr<Record>> records;
    std::vector<P::Detail::Observation> observations;
    std::vector<P::Detail::AcquisitionObservation> acquisitions;
    std::deque<std::shared_ptr<Job>> jobs;
};
inline void Stop(const std::shared_ptr<State>& s,NSString* failure=nil) {
    dispatch_source_t timer=nil;
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        s->active=false;++s->generation;
        if(failure&&!s->failure)s->failure=[failure copy];
        if(s->spare){++s->discardedSpares;s->spare=nil;}
        timer=s->timer;s->timer=nil;
    }
    if(timer)dispatch_source_cancel(timer);
}
inline void Acquire(std::shared_ptr<State> s) {
    uint64_t generation=0;
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        if(!s->active||s->acquiring||s->spare||s->now()>=s->deadline)return;
        s->acquiring=true;generation=s->generation;++s->acquireRequests;
    }
    dispatch_async(s->acquireQueue,^{@autoreleasepool{
        CAMetalLayer* layer=s->layer;id<CAMetalDrawable> drawable=nil;
        bool okay=false;
        {std::lock_guard<std::mutex> lock(s->mutex);okay=s->active&&s->generation==generation;}
        double enter=0,leave=0;
        if(okay&&P::Detail::ValidLayer(layer,s->device,s->options)) {
            enter=s->now();drawable=s->acquire(layer);leave=s->now();
        }
        bool bad=false;
        {
            std::lock_guard<std::mutex> lock(s->mutex);s->acquiring=false;++s->acquireReturns;
            if(enter>0&&std::isfinite(leave)&&leave>=enter) {
                s->maxAcquireMs=std::max(s->maxAcquireMs,(leave-enter)*1000);
                if(s->acquisitions.size()<64)s->acquisitions.push_back({enter,leave,drawable?drawable.drawableID:0});
            }
            if(!s->active||generation!=s->generation||s->now()>=s->deadline) {
                if(drawable)++s->discardedSpares;
            } else if(!drawable)++s->acquireFailures;
            else if(!P::Detail::ValidDrawable(drawable,layer,s->device,s->options)) {
                ++s->acquireFailures;++s->discardedSpares;bad=true;
            } else s->spare=drawable;
        }
        if(bad)Stop(s,@"invalid-acquired-drawable");
    }});
}
inline void Finalize(State& s,Record& r) {
    const unsigned submitted=unsigned(r.generatedSubmitted)+unsigned(r.realSubmitted);
    if(!r.finalized&&r.producerDone&&r.submissionResolved&&r.presentGPUDone>=submitted&&
       (!r.generatedSubmitted||r.generatedCallback)&&(!r.realSubmitted||r.realCallback)) {
        r.finalized=true;if(s.pending)--s.pending;
    }
}
inline void Presented(const std::weak_ptr<State>& weak,const std::shared_ptr<Record>& r,
    bool generated,double actual,NSUInteger identity) {
    auto s=weak.lock();if(!s)return;
    NSString* failure=nil;
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        bool& called=generated?r->generatedCallback:r->realCallback;
        if(called){++s->duplicates;return;}called=true;++s->callbacks;
        if(!std::isfinite(actual)||actual<=0||identity!=(generated?r->generatedID:r->realID)) {
            ++s->skipped;failure=@"skipped-presentation";
        } else {
            (generated?r->generatedActual:r->realActual)=actual;
            if(generated)++s->genDisplayed;else ++s->realDisplayed;
            s->observations.push_back({r->ordinal,identity,generated,
                generated?r->generatedTarget:r->realTarget,actual});
            if(r->candidate&&!r->timingChecked&&r->generatedActual>0&&r->realActual>0) {
                r->timingChecked=true;
                if(std::abs((r->realActual-r->generatedActual)-kInterval)>.003) {
                    ++s->timingFailures;failure=@"within-pair-presentation-timing";
                }
            }
        }
        Finalize(*s,*r);
    }
    if(failure)Stop(s,failure);else Acquire(s);
}
inline void PresentCompleted(const std::weak_ptr<State>& weak,const std::shared_ptr<Record>& r,
    bool generated,id<MTLCommandBuffer> cb) {
    if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;
    auto s=weak.lock();if(!s)return;
    NSString* failure=nil;
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        bool& alreadyDone=generated?r->generatedPresentGPUDone:r->realPresentGPUDone;
        if(alreadyDone)return;alreadyDone=true;++r->presentGPUDone;
        const auto queue=reinterpret_cast<uintptr_t>((__bridge void*)cb.commandQueue);
        (generated?r->generatedPresentCB:r->realPresentCB)=reinterpret_cast<uintptr_t>((__bridge void*)cb);
        (generated?r->generatedPresentQueue:r->realPresentQueue)=queue;
        const bool separate=cb.commandQueue&&cb.device==s->device&&queue!=r->producerQueue;
        if(cb.status==MTLCommandBufferStatusCompleted&&!cb.error&&separate)++s->presentGPUCompleted;
        else {++r->presentGPUError;++s->presentGPUErrors;failure=separate?@"present-queue-GPU-error":@"presentation-queue-not-independent";}
        Finalize(*s,*r);
    }
    if(failure)Stop(s,failure);
}
inline void Drain(std::shared_ptr<State> s) {
    dispatch_async(s->hostQueue,^{@autoreleasepool{
        for(;;) {
            std::shared_ptr<Job> job;
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                if(s->jobs.empty()||(!s->jobs.front()->ready&&!s->jobs.front()->abandoned))return;
                job=std::move(s->jobs.front());s->jobs.pop_front();
            }
            const auto r=job->record;
            if(job->abandoned||!r->producerOK) {
                if(!job->abandoned) {
                    std::lock_guard<std::mutex> lock(s->mutex);
                    r->submissionResolved=true;Finalize(*s,*r);
                }
                job->clearDrawables();job->resourceHold.reset();continue;
            }
            const std::weak_ptr<State> weak=s;
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                const double now=s->now();r->ready=now;r->submitStart=now;
                const double first=std::max(now+.0005,s->lastTarget+kInterval);
                if(r->candidate){r->generatedTarget=first;r->realTarget=first+kInterval;}
                else r->realTarget=first;
                s->lastTarget=r->realTarget;
            }
            if(r->candidate)[job->generated addPresentedHandler:^(id<MTLDrawable> d){
                Presented(weak,r,true,d.presentedTime,d.drawableID);
            }];
            [job->original addPresentedHandler:^(id<MTLDrawable> d){
                Presented(weak,r,false,d.presentedTime,d.drawableID);
            }];
            bool gen=false,real=false;
            if(r->candidate)gen=s->submit(job->generated,r->generatedTarget,
                ^(id<MTLCommandBuffer> cb){PresentCompleted(weak,r,true,cb);});
            // Each callback creates a DIFFERENT CB. Never register both
            // presentations on one producer or one independent presentation CB.
            real=s->submit(job->original,r->realTarget,
                ^(id<MTLCommandBuffer> cb){PresentCompleted(weak,r,false,cb);});
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                r->generatedSubmitted=gen;r->realSubmitted=real;r->submissionResolved=true;
                s->presentRequests+=unsigned(gen)+unsigned(real);r->submitEnd=s->now();
                Finalize(*s,*r);
            }
            // API submissions now own their drawables. Pooled producer blocks
            // may retain Job, so explicitly clear its strong drawable fields.
            job->clearDrawables();job->resourceHold.reset();
            if(!real||(r->candidate&&!gen))Stop(s,@"present-submission-failed");
            Acquire(s);
        }
    }});
}
inline void ProducerTerminal(const std::weak_ptr<State>& weak,const std::shared_ptr<Job>& job,
    const std::shared_ptr<ProducerBlockToken>& token,id<MTLCommandBuffer> cb) {
    if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;
    if(token->terminal.exchange(true,std::memory_order_acq_rel))return;
    if(job->resourceHold)job->resourceHold->releaseResourceHold();
    auto s=weak.lock();if(!s){job->clearDrawables();job->resourceHold.reset();return;}
    const bool okay=cb.status==MTLCommandBufferStatusCompleted&&!cb.error;
    {
        std::lock_guard<std::mutex> lock(s->mutex);job->ready=true;
        auto& r=*job->record;r.producerDone=true;r.producerOK=okay;r.producerEnd=cb.GPUEndTime;
        if(okay)++s->producerCompleted;else ++s->producerErrors;
    }
    if(!okay)Stop(s,@"producer-GPU-error");
    Drain(s);
}
} // Detail

class Presenter {
    std::shared_ptr<Detail::State> state_;
    explicit Presenter(std::shared_ptr<Detail::State> s):state_(std::move(s)){}
    static std::unique_ptr<Presenter> Prepared(id<MTLDevice> device,CAMetalLayer* layer,
        const P::Options& options,id<MTLRenderPipelineState> pipeline,SubmitDrawable submit,
        double (^now)(void),P::AcquireDrawable acquire) {
        if(!device||!pipeline||!submit||!now||!P::Detail::ValidOptions(options)||
           !P::Detail::ValidLayer(layer,device,options)||layer.maximumDrawableCount!=3)return {};
        auto s=std::make_shared<Detail::State>();s->device=device;s->layer=layer;
        s->options=options;s->pipeline=pipeline;s->submit=[submit copy];s->now=[now copy];
        s->acquire=acquire?[acquire copy]:[^id<CAMetalDrawable>(CAMetalLayer* l){return [l nextDrawable];} copy];
        s->acquireQueue=dispatch_queue_create("org.ufr.completion-present.acquire",DISPATCH_QUEUE_SERIAL);
        s->hostQueue=dispatch_queue_create("org.ufr.completion-present.submit",DISPATCH_QUEUE_SERIAL);
        return std::unique_ptr<Presenter>(new Presenter(std::move(s)));
    }
public:
    ~Presenter(){stop();}
    Presenter(const Presenter&)=delete;Presenter& operator=(const Presenter&)=delete;
    static std::unique_ptr<Presenter> Create(id<MTLDevice> device,CAMetalLayer* layer,
        const P::Options& options,SubmitDrawable submit,NSError** error=nullptr,
        P::AcquireDrawable acquire=nil) {
        id<MTLLibrary> library=[device newLibraryWithSource:P::Detail::ShaderSource() options:nil error:error];
        if(!library)return {};
        auto* d=[MTLRenderPipelineDescriptor new];
        d.vertexFunction=[library newFunctionWithName:@"ufr_present_vertex"];
        d.fragmentFunction=[library newFunctionWithName:@"ufr_present_fragment"];
        d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
        id<MTLRenderPipelineState> pipeline=[device newRenderPipelineStateWithDescriptor:d error:error];
        return Prepared(device,layer,options,pipeline,submit,^double{return CACurrentMediaTime();},acquire);
    }
#if defined(UFR_FRAME_PRESENT_TESTING)
    static std::unique_ptr<Presenter> CreateForTesting(id<MTLDevice>, CAMetalLayer*,
        const P::Options&, id<MTLRenderPipelineState>, SubmitDrawable,double (^)(void),P::AcquireDrawable=nil);
#endif
    bool arm(double now) {
        auto s=state_;
        {
            std::lock_guard<std::mutex> lock(s->mutex);
            if(s->armed||!std::isfinite(now)||now<=0||std::abs(now-s->now())>.05)return false;
            s->armed=s->active=true;s->started=now;s->deadline=now+s->options.maximumSeconds;++s->generation;
            const std::weak_ptr<Detail::State> weak=s;
            s->timer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,dispatch_get_global_queue(QOS_CLASS_UTILITY,0));
            if(!s->timer){s->active=false;return false;}
            dispatch_source_set_timer(s->timer,dispatch_time(DISPATCH_TIME_NOW,int64_t(s->options.maximumSeconds*NSEC_PER_SEC)),DISPATCH_TIME_FOREVER,NSEC_PER_MSEC);
            dispatch_source_set_event_handler(s->timer,^{if(auto alive=weak.lock())Detail::Stop(alive);});
            dispatch_resume(s->timer);
        }
        Detail::Acquire(s);return true;
    }
    void stop(){if(state_)Detail::Stop(state_);}

    bool consume(id<MTLCommandBuffer> cb,id<CAMetalDrawable> original,CAMetalLayer* layer,
        id<MTLTexture> generated,std::shared_ptr<void> lease,uint64_t ordinal,double source) {
        auto s=state_;auto r=std::make_shared<Detail::Record>();auto job=std::make_shared<Detail::Job>();
        {
            std::lock_guard<std::mutex> lock(s->mutex);
            // During drain, queued real originals keep the same ordering.
            if(!s->active&&!s->pending&&s->jobs.empty())return false;
            if(!cb||!cb.retainedReferences||cb.device!=s->device||cb.commandQueue.device!=s->device||
               cb.status>MTLCommandBufferStatusEnqueued||layer!=s->layer||
               !P::Detail::ValidLayer(layer,s->device,s->options)||
               !P::Detail::ValidDrawable(original,layer,s->device,s->options)||
               s->jobs.size()>=3||std::find(s->usedIDs.begin(),s->usedIDs.end(),original.drawableID)!=s->usedIDs.end())return false;
            const double now=s->now();++s->requests;
            r->ordinal=ordinal;r->source=source;r->realID=original.drawableID;
            r->producerCB=reinterpret_cast<uintptr_t>((__bridge void*)cb);
            r->producerQueue=reinterpret_cast<uintptr_t>((__bridge void*)cb.commandQueue);
            P::Reason reason=P::Reason::NoGenerated;
            if(s->active&&ordinal) {
                ++s->sourceFrames;r->delta=s->previousOrdinal?source-s->previousSource:0;
                const bool consecutive=s->previousOrdinal&&ordinal==s->previousOrdinal+1;
                if(!s->previousOrdinal)reason=P::Reason::Warmup;
                else if(!consecutive)reason=P::Reason::Discontinuity;
                else if(!std::isfinite(source)||source<=0||source>now+.002||now-source>.05||
                        r->delta<1.0/75.0||r->delta>1.0/45.0)reason=P::Reason::Clock;
                else if(!generated||!lease)reason=P::Reason::NoGenerated;
                else if(!s->spare)reason=P::Reason::NoSpare;
                else if(!P::Detail::Shape(generated,s->device,s->options,MTLPixelFormatRGBA8Unorm)||
                    generated.storageMode!=MTLStorageModePrivate||!(generated.usage&MTLTextureUsageShaderRead))reason=P::Reason::InvalidInput;
                else reason=P::Reason::Scheduled;
                s->previousOrdinal=ordinal;s->previousSource=source;
                if(now>=s->deadline||s->sourceFrames>s->options.maximumSourceFrames)reason=P::Reason::Deadline;
            }
            if(reason==P::Reason::Scheduled) {
                id<CAMetalDrawable> spare=s->spare;
                if(!P::Detail::ValidDrawable(spare,layer,s->device,s->options)||spare==original||
                    spare.texture==original.texture||spare.texture==generated||spare.drawableID==original.drawableID||
                    std::find(s->usedIDs.begin(),s->usedIDs.end(),spare.drawableID)!=s->usedIDs.end())reason=P::Reason::InvalidInput;
                else {
                    job->generated=spare;s->spare=nil;r->generatedID=spare.drawableID;r->candidate=true;
                    job->resourceHold=std::make_shared<P::Detail::Lifetime>();
                    job->resourceHold->generated=generated;job->resourceHold->pipeline=s->pipeline;
                    job->resourceHold->outputLease=std::move(lease);
                    s->usedIDs.push_back(spare.drawableID);++s->acceptedPairs;
                }
            }
            ++s->reasons[static_cast<unsigned>(reason)];
            if(!r->candidate)++s->originalFallbacks;
            job->record=r;job->original=original;
            ++s->pending;s->peakPending=std::max(s->peakPending,s->pending);
            s->usedIDs.push_back(original.drawableID);s->records.push_back(r);s->jobs.push_back(job);
        }
        if(r->candidate&&!P::Detail::Encode(cb,job->generated.texture,generated,s->pipeline)) {
            // Producer still owns any encoding already performed. Its terminal
            // block, below, remains the only early-resource-release boundary.
            {std::lock_guard<std::mutex> lock(s->mutex);r->candidate=false;--s->acceptedPairs;++s->originalFallbacks;}
            job->generated=nil;Detail::Stop(s,@"generated-copy-encoder-unavailable");
        }
        const std::weak_ptr<Detail::State> weak=s;
        auto token=std::make_shared<Detail::ProducerBlockToken>();
        token->abandon=[weak,job]{
            if(auto alive=weak.lock()) {
                {std::lock_guard<std::mutex> lock(alive->mutex);job->abandoned=true;job->record->abandoned=true;}
                Detail::Stop(alive,@"producer-block-abandoned-without-GPU-terminal");Detail::Drain(alive);
            }
        };
        [cb addCompletedHandler:^(id<MTLCommandBuffer> completed){Detail::ProducerTerminal(weak,job,token,completed);}];
        Detail::Acquire(s);return true;
    }

    NSDictionary* status(bool includeDetails=false) const {
        auto s=state_;std::lock_guard<std::mutex> lock(s->mutex);
        std::vector<double> times,intervals;for(const auto& o:s->observations)times.push_back(o.actual);
        std::sort(times.begin(),times.end());uint64_t same=0;
        for(size_t i=1;i<times.size();++i) {if(times[i]>times[i-1])intervals.push_back(times[i]-times[i-1]);else ++same;}
        double duration=0,p95=0;for(double d:intervals)duration+=d;
        auto sorted=intervals;std::sort(sorted.begin(),sorted.end());
        if(!sorted.empty())p95=sorted[std::min(sorted.size()-1,size_t(std::ceil(sorted.size()*.95)-1))];
        auto* observations=[NSMutableArray array];
        if(includeDetails)for(const auto& o:s->observations)[observations addObject:@{@"sourceOrdinal":@(o.ordinal),@"drawableID":@(o.drawableID),
            @"kind":o.generated?@"generated":@"real",@"targetHostTime":@(o.target),@"actualPresentedHostTime":@(o.actual)}];
        auto* records=[NSMutableArray array];
        uint64_t completedPairs=0,errorPairs=0;
        for(size_t i=0;i<s->records.size();++i) {
            if(s->records[i]->candidate&&s->records[i]->producerDone) {
                if(s->records[i]->producerOK)++completedPairs;else ++errorPairs;
            }
            if(!includeDetails)continue;
            if(i>=128&&i+16<s->records.size())continue;
            const auto& r=*s->records[i];[records addObject:@{@"sourceOrdinal":@(r.ordinal),@"candidate":@(r.candidate),
                @"producerCommandBuffer":@(r.producerCB),@"producerCommandQueue":@(r.producerQueue),
                @"generatedPresentCommandBuffer":@(r.generatedPresentCB),@"realPresentCommandBuffer":@(r.realPresentCB),
                @"generatedPresentCommandQueue":@(r.generatedPresentQueue),@"realPresentCommandQueue":@(r.realPresentQueue),
                @"generatedDrawableID":@(r.generatedID),@"realDrawableID":@(r.realID),
                @"sourceHostTime":@(r.source),@"sourceDeltaSeconds":@(r.delta),@"producerGPUEndTime":@(r.producerEnd),
                @"readyHostTime":@(r.ready),@"submitStartHostTime":@(r.submitStart),@"submitEndHostTime":@(r.submitEnd),
                @"generatedTargetHostTime":@(r.generatedTarget),@"realTargetHostTime":@(r.realTarget),
                @"generatedActualHostTime":@(r.generatedActual),@"realActualHostTime":@(r.realActual),
                @"producerGPUOK":@(r.producerOK),@"producerAbandoned":@(r.abandoned),
                @"generatedSubmitted":@(r.generatedSubmitted),@"realSubmitted":@(r.realSubmitted),
                @"presentGPUCompletedCount":@(r.presentGPUDone),@"presentGPUErrorCount":@(r.presentGPUError),@"fullyObserved":@(r.finalized)}];
        }
        auto* reasons=[NSMutableDictionary dictionary];for(unsigned i=0;i<static_cast<unsigned>(P::Reason::Count);++i)
            reasons[@(P::ReasonName(static_cast<P::Reason>(i)))]=@(s->reasons[i]);
        return @{@"backend":@"producer-terminal-ordered-independent-CBs",@"active":@(s->active),@"everArmed":@(s->armed),
            @"terminalReason":s->failure?:@"stopped",@"failure":s->failure?:(id)[NSNull null],
            @"requests":@(s->requests),@"sourceFrames":@(s->sourceFrames),@"acceptedPairs":@(s->acceptedPairs),
            @"originalOnlyFallbacks":@(s->originalFallbacks),@"presentRequests":@(s->presentRequests),
            @"presentedCallbacks":@(s->callbacks),@"presentedRealFrames":@(s->realDisplayed),@"presentedGeneratedFrames":@(s->genDisplayed),
            @"gpuCompletedPairs":@(completedPairs),@"gpuErrorPairs":@(errorPairs),
            @"producerGPUCompletedSourceFrames":@(s->producerCompleted),@"producerGPUErrorSourceFrames":@(s->producerErrors),
            @"presentQueueGPUCompleted":@(s->presentGPUCompleted),@"presentQueueGPUErrors":@(s->presentGPUErrors),
            @"skippedOrUnpresented":@(s->skipped),@"timingFailures":@(s->timingFailures),@"duplicateCallbacks":@(s->duplicates),
            @"pendingPairs":@(s->pending),@"peakPendingPairs":@(s->peakPending),@"queuedOriginals":@(s->jobs.size()),
            @"spareReady":@(s->spare!=nil),@"acquiringSpare":@(s->acquiring),
            @"acquireRequests":@(s->acquireRequests),@"acquireReturns":@(s->acquireReturns),@"acquireFailures":@(s->acquireFailures),
            @"discardedSpares":@(s->discardedSpares),@"maximumAcquireWaitMs":@(s->maxAcquireMs),
            @"actualPresentedHz":@(duration>0?intervals.size()/duration:0),@"actualP95IntervalMs":@(p95*1000),
            @"actualIntervalCount":@(intervals.size()),@"actualWindowSeconds":@(duration),@"samePresentedTimestampCount":@(same),
            @"measurement":@"all positive generated and original-only presentedTime callbacks; quality and sustained120 unverified",
            @"validated120Hz":@NO,@"fallbackReasons":reasons,@"observations":observations,@"pairs":records};
    }
};
#if defined(UFR_FRAME_PRESENT_TESTING)
inline std::unique_ptr<Presenter> Presenter::CreateForTesting(id<MTLDevice> device,CAMetalLayer* layer,
    const P::Options& o,id<MTLRenderPipelineState> p,SubmitDrawable submit,double (^now)(void),P::AcquireDrawable acquire) {
    return Prepared(device,layer,o,p,submit,now,acquire);
}
#endif
}
