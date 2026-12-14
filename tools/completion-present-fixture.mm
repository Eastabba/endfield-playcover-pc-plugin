// CPU-only: real production ordering/ownership, fake public Metal boundaries.
#define UFR_FRAME_PRESENT_FIXTURE_NO_MAIN 1
#include "frame-present-fixture.mm"
#include "UFRCompletionPresent.hpp"
#include <thread>
namespace Q=UFRCompletionPresentV1;
struct Submission {
    __strong FPFixtureCB* cb=nil;
    __strong FPFixtureDrawable* drawable=nil;
    double time=0;
};
struct Submitted {
    std::mutex mutex;
    std::vector<Submission> values;
    std::vector<Submission> snapshot(){std::lock_guard<std::mutex> lock(mutex);return values;}
};
template<class F> static void Await(F condition) {
    for(unsigned i=0;i<500&&!condition();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(condition());
}
struct QHarness {
    Harness h;
    std::shared_ptr<Submitted> submitted=std::make_shared<Submitted>();
    __strong FPFixtureQueue* presentQueue=[FPFixtureQueue new];
    std::unique_ptr<Q::Presenter> q;
    QHarness() {
        presentQueue.device=h.device;auto cap=submitted;auto clk=h.clock;auto queue=presentQueue;
        q=Q::Presenter::CreateForTesting((id<MTLDevice>)h.device,(CAMetalLayer*)h.layer,
            h.options,(id<MTLRenderPipelineState>)h.pipeline,
            ^bool(id<CAMetalDrawable> d,double time,MTLCommandBufferHandler done) {
                auto* cb=[FPFixtureCB new];cb.commandQueue=queue;cb.device=queue.device;cb.keepHandlers=YES;
                [cb addCompletedHandler:done];
                {std::lock_guard<std::mutex> lock(cap->mutex);cap->values.push_back({cb,(FPFixtureDrawable*)d,time});}
                [cb finish:true];return true;
            },^double{return clk->load();});
        assert(q&&q->arm(*clk));
    }
    bool consume(FixtureFrame& f,uint64_t ordinal,std::shared_ptr<void> lease={}) {
        id<MTLTexture> generated=lease?(id<MTLTexture>)f.generated:nil;
        return q->consume((id<MTLCommandBuffer>)f.cb,(id<CAMetalDrawable>)f.real,
            (CAMetalLayer*)h.layer,generated,std::move(lease),ordinal,*h.clock);
    }
    void showAll() {
        auto all=submitted->snapshot();for(auto& s:all)if(!s.drawable.presentedTime)[s.drawable fire:s.time];
    }
    void waitRequests(unsigned count) {Await([&]{return Count(q->status(),@"presentRequests")>=count;});}
    void readySpare(NSUInteger identity) {[h.layer push:h.drawable(identity)];}
};

// Break: submitting an unready job or draining in completion order reorders frames.
static void OrderedFallbacks() {
    QHarness h;auto a=h.h.frame(901),b=h.h.frame(902);
    assert(h.consume(a,1)&&"original must be consumed by ordered queue");h.h.advance();assert(h.consume(b,2));
    assert(h.submitted->snapshot().empty());[b.cb finish:true];
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(h.submitted->snapshot().empty()&&"later completion cannot overtake earlier producer");
    [a.cb finish:true];h.waitRequests(2);auto calls=h.submitted->snapshot();
    assert(calls.size()==2&&calls[0].drawable.drawableID==901&&calls[1].drawable.drawableID==902);
    assert(calls[1].time>=calls[0].time+1.0/120.0-1.e-9);
    h.showAll();assert(Count(h.q->status(),@"pendingPairs")==0);h.q->stop();
}

// Break: status0..3 or stop/destruction releases a still-retained producer block.
static void NonterminalAndLastBlockLifetime() {
    __weak FPFixtureDrawable* weakOriginal=nil;MTLCommandBufferHandler retained=nil;
    @autoreleasepool {
        QHarness h;auto a=h.h.frame(911);a.cb.keepHandlers=YES;weakOriginal=a.real;
        assert(h.consume(a,1));retained=[a.cb.handlers.firstObject copy];
        for(unsigned status=0;status<4;++status) {
            a.cb.status=(MTLCommandBufferStatus)status;retained((id<MTLCommandBuffer>)a.cb);
            assert(h.submitted->snapshot().empty()&&Count(h.q->status(),@"pendingPairs")==1);
            assert(Count(h.q->status(),@"producerGPUCompletedSourceFrames")==0);
            assert(Count(h.q->status(),@"producerGPUErrorSourceFrames")==0&&[h.q->status()[@"active"] boolValue]);
        }
        id<MTLCommandBuffer> missing=nil;retained(missing);h.q->stop();h.q.reset();
        a.real=nil;[a.cb.handlers removeAllObjects];a.cb=nil;
    }
    assert(weakOriginal&&"external real block storage must continue holding drawable");
    @autoreleasepool{retained=nil;}
    // A bounded in-progress acquisition/drain task can still own State here.
    Await([&]{return weakOriginal==nil;});
}

// Break: retain FI outputs through display, or release before last producer copy.
static void TerminalReleasesCopiedFIOutput() {
    QHarness h;h.readySpare(922);
    auto warm=h.h.frame(921);assert(h.consume(warm,1));[warm.cb finish:true];h.waitRequests(1);h.showAll();
    Await([&]{return [h.q->status()[@"spareReady"] boolValue];});
    h.h.advance();FixtureFrame f;__weak FPFixtureTexture* weakOutput=nil;
    auto destroyed=std::make_shared<std::atomic<unsigned>>(0);
    @autoreleasepool {
        f=h.h.frame(923);f.cb.keepHandlers=YES;weakOutput=f.generated;
        auto lease=Lease(destroyed);assert(h.consume(f,2,lease));
        assert(Count(h.q->status(),@"acceptedPairs")==1);
        lease.reset();f.generated=nil;f.cb.encoder.generated=nil;
    }
    MTLCommandBufferHandler done=[f.cb.handlers.firstObject copy];
    for(unsigned status=0;status<4;++status) {
        f.cb.status=(MTLCommandBufferStatus)status;done((id<MTLCommandBuffer>)f.cb);
        assert(weakOutput&&destroyed->load()==0);
    }
    [f.cb finish:true];h.waitRequests(3);
    assert(!weakOutput&&destroyed->load()==1&&Count(h.q->status(),@"pendingPairs")==1);
    auto calls=h.submitted->snapshot();assert(calls[1].drawable.drawableID==922&&calls[2].drawable.drawableID==923);
    assert(calls[1].cb!=calls[2].cb&&calls[1].cb.commandQueue!=(id)f.cb.commandQueue);
    assert(std::abs(calls[2].time-calls[1].time-1.0/120.0)<1.e-9);
    h.showAll();assert(Count(h.q->status(),@"pendingPairs")==0);
    assert(Count(h.q->status(),@"presentedGeneratedFrames")==1&&Count(h.q->status(),@"presentedRealFrames")==2);
    assert([h.q->status()[@"observations"] count]==0&&"per-frame status must not box full observation history");
    assert([h.q->status()[@"pairs"] count]==0&&"per-frame status must not box full producer history");
    auto detail=h.q->status(true);
    assert([detail[@"observations"] count]==3&&[detail[@"pairs"] count]==2);
    assert(Count(detail,@"presentedGeneratedFrames")==Count(h.q->status(),@"presentedGeneratedFrames"));
    const auto before=Count(h.q->status(),@"presentQueueGPUCompleted");
    [calls[1].cb finish:true];
    assert(Count(h.q->status(),@"presentQueueGPUCompleted")==before&&"duplicate completion must not count as another GPU submission");
    h.q->stop();
}

// Break: error leaves completed producer in FIFO, or invents display to drain it.
static void GPUErrorDrainsWithoutDisplay() {
    QHarness h;auto f=h.h.frame(931);assert(h.consume(f,1));[f.cb finish:false];
    Await([&]{return Count(h.q->status(),@"queuedOriginals")==0;});
    auto s=h.q->status();assert(![s[@"active"] boolValue]);
    assert(Count(s,@"producerGPUErrorSourceFrames")==1);
    assert(Count(s,@"pendingPairs")==0&&Count(s,@"presentRequests")==0&&Count(s,@"presentedCallbacks")==0);
}

int main(){@autoreleasepool{
    OrderedFallbacks();NonterminalAndLastBlockLifetime();TerminalReleasesCopiedFIOutput();GPUErrorDrainsWithoutDisplay();
    puts("completion-present CPU ordering/terminal/lifetime/error fixture PASS");
}}
