#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"
#include "../UFRShaderTiming.hpp"

#include <cassert>
#include <chrono>
#include <thread>

static void require(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}

@interface UFRShaderTimingFakeLibrary : NSObject
@property(nonatomic) NSString* lastSource;
@property(nonatomic) MTLCompileOptions* lastOptions;
@property(nonatomic) NSError* lastError;
@property(nonatomic) int calls;
- (id)newLibraryWithSource:(NSString*)source options:(MTLCompileOptions*)options error:(NSError**)error;
@end

@implementation UFRShaderTimingFakeLibrary
- (id)newLibraryWithSource:(NSString*)source options:(MTLCompileOptions*)options error:(NSError**)error {
    ++_calls;
    _lastSource = source;
    _lastOptions = options;
    if (error) *error = [NSError errorWithDomain:@"shaderTimingFixture" code:42 userInfo:nil];
    return nil;
}
@end

@interface UFRShaderTimingFakeAsync : NSObject
@property(nonatomic) int calls;
@property(nonatomic) NSUInteger options;
@property(nonatomic) BOOL delayed;
@property(nonatomic, copy) UFRReflectionCompletion completion;
- (void)newRenderPipelineStateWithDescriptor:(id)descriptor options:(NSUInteger)options completionHandler:(UFRReflectionCompletion)completion;
@end

@implementation UFRShaderTimingFakeAsync
- (void)newRenderPipelineStateWithDescriptor:(id)descriptor options:(NSUInteger)options completionHandler:(UFRReflectionCompletion)completion {
    (void)descriptor;
    ++_calls;
    _options = options;
    _completion = [completion copy];
    if (completion && !_delayed) completion(nil, @"reflection", [NSError errorWithDomain:@"shaderTimingFixture" code:43 userInfo:nil]);
}
@end

static void reset_timing(bool enabled, double seconds, uint32_t capacity)
{
    UFRShaderTimingV1::Config config{enabled, seconds, capacity};
    UFRShaderTimingV1::Initialize(config);
}

static NSDictionary* first_event(void)
{
    NSDictionary* status = UFRShaderTimingV1::Status();
    NSArray* events = status[@"events"];
    require(events.count > 0, "timing status contains events");
    return events[0];
}

int main(void)
{
    @autoreleasepool {
        reset_timing(false, 120.0, 512);
        require(UFRShaderTimingV1::Begin("fixture", "source", 0, false, true) == 0,
                "disabled timing returns no token");
        require(UFRShaderTimingV1::CaptureToken() == 0, "disabled timing has no capture token");

        reset_timing(true, 120.0, 512);
        uint64_t token = UFRShaderTimingV1::Begin("fixtureSync", "source", 2, false, true);
        require(token != 0, "enabled timing returns a token");
        require(UFRShaderTimingV1::CaptureToken() != 0, "capture token is assigned");
        NSError* error = [NSError errorWithDomain:@"shaderTimingFixture" code:42 userInfo:nil];
        UFRShaderTimingV1::SyncEnd(token, false, error, false);
        NSDictionary* event = first_event();
        require([event[@"factory"] isEqualToString:@"fixtureSync"], "sync factory is recorded");
        require([event[@"inputKind"] isEqualToString:@"source"], "input kind is recorded");
        require([event[@"binaryArchives"] unsignedIntValue] == 2, "binary archive count is recorded");
        require([event[@"outcome"] isEqualToString:@"error"], "sync error outcome is recorded");
        require([event[@"errorDomain"] isEqualToString:@"shaderTimingFixture"], "error domain is recorded");
        require([event[@"errorCode"] integerValue] == 42, "error code is recorded");
        require([event[@"entryMainThread"] boolValue] == true, "entry main-thread flag is recorded");
        require([event[@"completionMainThread"] boolValue] == true, "sync completion main-thread flag is recorded");
        require([event[@"submitDurationNs"] unsignedLongLongValue] > 0, "sync submit duration is positive");

        reset_timing(true,120,512);
        token=UFRShaderTimingV1::Begin("successWithPreexistingNSError","source",0,false,true);
        UFRShaderTimingV1::SyncEnd(token,true,error,false);
        require([first_event()[@"errorDomain"] isEqual:NSNull.null],"successful factory does not interpret a preexisting NSError as a new failure");

        reset_timing(true, 120.0, 512);
        token = UFRShaderTimingV1::Begin("fixtureAsync", "descriptor", 0, true, true);
        require(token != 0, "async timing returns a token");
        std::thread background([token]() {
            @autoreleasepool {
                NSError* callbackError = [NSError errorWithDomain:@"shaderTimingFixture" code:43 userInfo:nil];
                UFRShaderTimingV1::AsyncCompletionEnd(token, false, callbackError, true);
            }
        });
        background.join();
        UFRShaderTimingV1::AsyncSubmitEnd(token, false, nil, false);
        event = first_event();
        require([event[@"factory"] isEqualToString:@"fixtureAsync"], "async factory is recorded");
        require([event[@"outcome"] isEqualToString:@"error"], "async error outcome is recorded");
        require([event[@"completionMainThread"] isKindOfClass:NSNumber.class], "callback thread field exists");
        require([event[@"completionMainThread"] boolValue] == false, "background completion flag is recorded");
        require([event[@"reflection"] boolValue] == true, "reflection presence is recorded");
        require([event[@"completionDurationNs"] unsignedLongLongValue] > 0, "async completion duration is recorded");
        require([event[@"submitDurationNs"] unsignedLongLongValue] > 0, "async submit duration is recorded");

        reset_timing(true, 120.0, 512);
        token = UFRShaderTimingV1::Begin("fixtureNilHandler", "descriptor", 0, true, false);
        require(token != 0, "nil-handler async timing returns a token");
        UFRShaderTimingV1::AsyncSubmitEnd(token, true, nil, false);
        event = first_event();
        require([event[@"outcome"] isEqualToString:@"nilHandler"], "nil-handler outcome is recorded");
        require([event[@"completionMainThread"] isEqual:[NSNull null]], "nil handler has no completion thread");
        require([event[@"completionDurationNs"] isEqual:NSNull.null], "nil handler has no invented completion duration");

        reset_timing(true, 120.0, 1);
        token = UFRShaderTimingV1::Begin("capacityOne", "source", 0, false, true);
        require(token != 0, "first capacity event is admitted");
        uint64_t droppedToken = UFRShaderTimingV1::Begin("capacityTwo", "source", 0, false, true);
        require(droppedToken == 0, "capacity limit stops new records");
        NSDictionary* capacityStatus = UFRShaderTimingV1::Status();
        require([capacityStatus[@"recordsDropped"] unsignedIntValue] > 0,
                "capacity drop is visible in status");
        require([capacityStatus[@"stopReason"] isEqualToString:@"capacity"],
                "capacity stop reason is visible in status");

        reset_timing(true, 0.001, 512);
        token = UFRShaderTimingV1::Begin("expiryOne", "source", 0, false, true);
        require(token != 0, "first expiry event is admitted");
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        require(UFRShaderTimingV1::Begin("expiryTwo", "source", 0, false, true) == 0,
                "expiry stops new records");

        reset_timing(true, 120.0, 512);
        uint64_t stale = UFRShaderTimingV1::Begin("oldCapture", "source", 0, true, true);
        reset_timing(true, 120.0, 512);
        uint64_t fresh = UFRShaderTimingV1::Begin("newCapture", "source", 0, true, true);
        require(stale != fresh, "tokens cannot alias after reinitialization");
        UFRShaderTimingV1::AsyncCompletionEnd(stale, true, nil, false);
        require([UFRShaderTimingV1::Status()[@"recordsPending"] unsignedIntValue] == 1, "late old callback cannot finish a new record");

        reset_timing(true, 120.0, 512);
        UFRShaderTimingFakeLibrary* fakeLibrary = [UFRShaderTimingFakeLibrary new];
        ufr_library_source(object_getClass(fakeLibrary), nullptr);
        NSError* libraryError = nil;
        id libraryResult = [fakeLibrary newLibraryWithSource:@"source" options:nil error:&libraryError];
        require(fakeLibrary.calls == 1, "library source hook forwards once");
        require(libraryResult == nil, "library source result is preserved");
        require([fakeLibrary.lastSource isEqualToString:@"source"], "library source argument is preserved");
        require(libraryError.code == 42, "library source error is preserved");
        NSDictionary* status = UFRShaderTimingV1::Status();
        require([status[@"clock"] isEqualToString:@"CLOCK_UPTIME_RAW"], "status labels the presentation-compatible clock");
        require([status[@"captureToken"] unsignedLongLongValue] != 0, "status exposes capture token");
        require([status[@"recordsAdmitted"] unsignedIntValue] > 0, "status exposes admitted records");
        require([first_event()[@"factory"] isEqual:@"newLibraryWithSource:options:error:"], "real library hook records its actual factory");
        require([first_event()[@"entryMonotonicNs"] unsignedLongLongValue] > 0, "event exports absolute uptime for frame correlation");

        UFRShaderTimingFakeAsync* fakeAsync = [UFRShaderTimingFakeAsync new];
        ufr_async_options(object_getClass(fakeAsync),
                          "newRenderPipelineStateWithDescriptor:options:completionHandler:", nullptr);
        __block int callbackCalls = 0;
        [fakeAsync newRenderPipelineStateWithDescriptor:nil options:77 completionHandler:^(id result, id reflection, NSError* error) {
            ++callbackCalls;
            require(result == nil, "async result is preserved");
            require([reflection isEqualToString:@"reflection"], "async reflection is preserved");
            require(error.code == 43, "async error is preserved");
        }];
        require(fakeAsync.calls == 1, "async hook forwards once");
        require(fakeAsync.options == 77, "async options argument is preserved");
        require(callbackCalls == 1, "async completion is called exactly once");
        require([first_event()[@"async"] boolValue] && [first_event()[@"outcome"] isEqual:@"error"], "inline callback produces a measured async event");
        fakeAsync.delayed=YES;
        [fakeAsync newRenderPipelineStateWithDescriptor:nil options:78 completionHandler:^(id, id, NSError*) { ++callbackCalls; }];
        require([first_event()[@"outcome"] isEqual:@"submitted"], "delayed async callback remains pending after API return");
        std::thread callbackThread([fakeAsync] {
            @autoreleasepool {fakeAsync.completion(nil,@"reflection",[NSError errorWithDomain:@"shaderTimingFixture" code:43 userInfo:nil]);}
        });callbackThread.join();
        require(callbackCalls==2 && ![first_event()[@"completionMainThread"] boolValue], "delayed callback is measured on its actual background thread");
        [fakeAsync newRenderPipelineStateWithDescriptor:nil options:79 completionHandler:nil];
        require(fakeAsync.completion==nil && [first_event()[@"outcome"] isEqual:@"nilHandler"], "nil callback is forwarded without inventing completion");
        reset_timing(true,120,512);
        std::thread stopping([] {for(int i=0;i<20;++i)UFRShaderTimingV1::Stop();});
        for(int i=0;i<20;++i)require(UFRShaderTimingV1::Status()!=nil,"concurrent stop/status remains readable");
        stopping.join();

        reset_timing(true, 120.0, 512);
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (device) {
            install_metal_rt_support(); // timing-only startup must hook real factories
            NSString* source = @"#include <metal_stdlib>\nusing namespace metal;\nkernel void timingSmoke(texture2d<float, access::read> input [[texture(0)]], texture2d<float, access::write> output [[texture(1)]], uint2 gid [[thread_position_in_grid]]) { output.write(input.read(gid), gid); }";
            NSError* error = nil;
            id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
            require(library != nil, "real Metal library smoke succeeds");
            require([first_event()[@"factory"] isEqual:@"newLibraryWithSource:options:error:"], "timing-only installation observes actual Metal library factory");
            id<MTLFunction> function = library ? [library newFunctionWithName:@"timingSmoke"] : nil;
            require(function != nil, "real Metal function smoke succeeds");
            NSError* pipelineError = nil;
            id<MTLComputePipelineState> pipeline = function ? [device newComputePipelineStateWithFunction:function error:&pipelineError] : nil;
            require(pipeline != nil, "real Metal compute pipeline smoke succeeds");
            require([first_event()[@"factory"] isEqual:@"newComputePipelineStateWithFunction:error:"], "timing-only installation observes actual PSO factory");
        } else {
            fprintf(stderr, "SKIP: no Metal device available\n");
        }
    }
    fprintf(stdout, "shader timing tests passed\n");
    return 0;
}
