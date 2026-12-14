// CPU-only regression for the production split stream completion block.
// No Metal device, encoder, queue or GPU command is created here. The NSObject
// resource sentinel and callback-property record replace only the Metal boundary;
// Pending, its actual block/byref storage, Work and accounting are production code.
#include "../tools/UFRGameFrameInterpolationStream.hpp"
#include <cstdio>
#include <initializer_list>

@interface UFRStreamCPUCallbackRecord : NSObject
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic,strong) NSError *error;
@property(nonatomic) CFTimeInterval GPUStartTime;
@property(nonatomic) CFTimeInterval GPUEndTime;
@end
@implementation UFRStreamCPUCallbackRecord
@end

namespace UFRGameFrameInterpolationStreamV1 {
struct API_AVAILABLE(macos(27.0),macCatalyst(27.0)) StreamFixtureAccess final {
    struct Hold {
        std::unique_ptr<Stream> stream;
        std::shared_ptr<Completion> completion;
        std::weak_ptr<Stream::Work> observedWork;
        __weak id<MTLTexture> observedResource=nil;
        __strong MTLCommandBufferHandler handler=nil;
    };
    static Hold make(bool finished=false) {
        Hold hold;
        hold.stream=std::unique_ptr<Stream>(new Stream());
        auto state=std::make_shared<Stream::State>();hold.stream->_state=state;
        state->budget=std::make_shared<Existing::Budget>();
        (void)state->policy.arm(4,30,Detail::NativeTime());
        state->budget->armed.store(true,std::memory_order_release);
        auto work=std::make_shared<Stream::Work>();
        work->ticket=std::make_shared<Ticket>();work->ticket->completion=std::make_shared<Completion>();
        hold.completion=work->ticket->completion;hold.observedWork=work;
        work->freezeEncoded=true;work->finishEncoded=finished;
        work->current=std::make_shared<Existing::OwnedTexture>();
        work->current->budget=state->budget;
        work->current->value=(id<MTLTexture>)[NSObject new];
        (void)work->current->account(4096); // Synthetic cost; real ownership/accountant.
        hold.observedResource=work->current->value;
        state->active=work;state->lastSeenCompletion=hold.completion;
        hold.handler=Stream::Pending::handler(state,work);
        return hold;
    }
};
} // namespace UFRGameFrameInterpolationStreamV1

namespace FI=UFRGameFrameInterpolationStreamV1;
#define REQUIRE(expression) do { if (!(expression)) { \
    std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expression);return false; \
} } while (0)

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool NonterminalCallbackRetainsActualHold() {
    // Removing the terminal-status guard would publish completed and destroy
    // Work on status 0, the callback observed on real unsubmitted-CB teardown.
    // Statuses 1..3 and nil also cannot authorize resource release.
    for(int value : {0,1,2,3,-1}) {
        std::shared_ptr<FI::Completion> completion;
        std::unique_ptr<FI::Stream> stream;
        std::weak_ptr<void> observedWork;
        __weak id<MTLTexture> observedResource=nil;
        @autoreleasepool {
            auto hold=FI::StreamFixtureAccess::make();
            completion=hold.completion;
            stream=std::move(hold.stream);
            observedWork=hold.observedWork;
            observedResource=hold.observedResource;
            {
                __strong MTLCommandBufferHandler retainedCopy=hold.handler;
                hold.handler=nil;
                stream->reset();
                auto *record=[UFRStreamCPUCallbackRecord new];
                record.status=static_cast<MTLCommandBufferStatus>(value<0?0:value);
                retainedCopy(value<0?nil:(id<MTLCommandBuffer>)record);
                REQUIRE(!hold.completion->completed.load(std::memory_order_acquire));
                REQUIRE(!hold.completion->abandoned.load(std::memory_order_acquire));
                REQUIRE(!hold.observedWork.expired()&&hold.observedResource);
                REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()==4096);
                stream->stop();
                REQUIRE(!hold.observedWork.expired()&&hold.observedResource);
                REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()==4096);
                // ARC may extend a local block's release until its enclosing
                // autorelease scope; the scope boundary is the ownership event
                // under test, not the assignment expression itself.
            }
        }
        REQUIRE(completion->abandoned.load(std::memory_order_acquire));
        REQUIRE(!completion->completed.load(std::memory_order_acquire));
        REQUIRE(observedWork.expired()&&!observedResource);
        REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0);
    }
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool TerminalCallbackReleasesOnceAndPublishesStatus() {
    for(MTLCommandBufferStatus status : {MTLCommandBufferStatusCompleted,MTLCommandBufferStatusError}) {
        auto hold=FI::StreamFixtureAccess::make(true);
        auto *record=[UFRStreamCPUCallbackRecord new];record.status=status;
        record.GPUStartTime=12;record.GPUEndTime=13;
        if(status==MTLCommandBufferStatusError)
            record.error=[NSError errorWithDomain:@"CPU terminal error" code:7 userInfo:nil];
        hold.handler((id<MTLCommandBuffer>)record);
        REQUIRE(hold.completion->completed.load(std::memory_order_acquire));
        REQUIRE(!hold.completion->abandoned.load(std::memory_order_acquire));
        REQUIRE(hold.completion->status==status);
        REQUIRE(hold.completion->gpuSucceeded==(status==MTLCommandBufferStatusCompleted));
        REQUIRE(hold.completion->gpuStartTime==12&&hold.completion->gpuEndTime==13);
        REQUIRE(hold.observedWork.expired()&&!hold.observedResource);
        REQUIRE(hold.stream->pendingFrames()==0&&hold.stream->liveOwnAllocatedBytes()==0);
        // A retained block cannot retain resolved Work or double-decrement it.
        hold.handler((id<MTLCommandBuffer>)record);hold.handler=nil;
        REQUIRE(hold.stream->pendingFrames()==0&&hold.stream->liveOwnAllocatedBytes()==0);
        REQUIRE(!hold.completion->abandoned.load(std::memory_order_acquire));
    }
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool RealIncompleteAndCancelledCompletionRemainTerminal() {
    for(bool cancel : {false,true}) {
        auto hold=FI::StreamFixtureAccess::make();
        if(cancel)hold.stream->stop();
        auto *record=[UFRStreamCPUCallbackRecord new];record.status=MTLCommandBufferStatusCompleted;
        hold.handler((id<MTLCommandBuffer>)record);
        REQUIRE(hold.completion->completed.load(std::memory_order_acquire));
        REQUIRE(!hold.completion->abandoned.load(std::memory_order_acquire));
        REQUIRE(!hold.completion->gpuSucceeded&&hold.completion->cancelled==cancel);
        REQUIRE(hold.completion->status==MTLCommandBufferStatusCompleted);
        REQUIRE(hold.observedWork.expired()&&!hold.observedResource);
        REQUIRE(hold.stream->pendingFrames()==0&&hold.stream->liveOwnAllocatedBytes()==0);
        REQUIRE(!hold.stream->armed());
    }
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool UnexpectedHandlerDestructionStopsStreamWithoutCompletion() {
    std::shared_ptr<FI::Completion> completion;
    std::unique_ptr<FI::Stream> stream;
    __weak id<MTLTexture> observedResource=nil;
    {
        @autoreleasepool {
            auto hold=FI::StreamFixtureAccess::make();
            stream=std::move(hold.stream);
            REQUIRE(stream->armed());
            completion=hold.completion;
            observedResource=hold.observedResource;
            hold.handler=nil;
        }
    }
    REQUIRE(completion->abandoned.load(std::memory_order_acquire));
    REQUIRE(!completion->completed.load(std::memory_order_acquire));
    REQUIRE(!observedResource);
    REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0);
    REQUIRE(!stream->armed());
    return true;
}

int main() {
    @autoreleasepool {
        if(@available(macOS 27.0,macCatalyst 27.0,*)) {
            const bool ok=NonterminalCallbackRetainsActualHold()&&TerminalCallbackReleasesOnceAndPublishesStatus()&&
                RealIncompleteAndCancelledCompletionRemainTerminal()&&UnexpectedHandlerDestructionStopsStreamWithoutCompletion();
            if(ok)std::puts("PASS split-stream CPU lifetime: nonterminal callbacks retain, actual hold destruction abandons, terminal callbacks release exactly once");
            return ok?0:1;
        }
        std::fputs("API27 required for split-stream CPU lifetime test\n",stderr);return 2;
    }
}
