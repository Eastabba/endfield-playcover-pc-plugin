// Finite Metal presenter integration using a synthetic input scene.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
static void ULog(const char* format,...) {
    va_list arguments;va_start(arguments,format);
    vfprintf(stderr,format,arguments);fputc('\n',stderr);va_end(arguments);
}
#include "UFROffscreenPresent.hpp"
#include "UFRGameFGEventCopy.hpp"
#include <TargetConditionals.h>
#if TARGET_OS_MACCATALYST
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif
#include <atomic>
#include <cstdio>
#include <thread>

namespace O = UFROffscreenPresentV1;
#if defined(UFR_OFFSCREEN_FIXTURE_REAL_FI)
using UFRFixtureInterpolation = id<MTLTexture> (^)(id<MTLCommandBuffer>, NSUInteger, id<MTLTexture>*);
API_AVAILABLE(macos(27.0), macCatalyst(27.0))
UFRFixtureInterpolation UFRCreateFixtureInterpolation(id<MTLCommandQueue> queue, NSUInteger warmupCount);
API_AVAILABLE(macos(27.0), macCatalyst(27.0))
id<MTLTexture> UFRGenerateFixtureCandidate(id<MTLDevice> device, NSError **error);
#endif
struct FixtureCandidateLifetime {
    std::atomic<unsigned> released{0};
    std::atomic<uint64_t> leasedBytes{0};
    std::atomic<uint64_t> peakLeasedBytes{0};
};
struct DisplayFixtureLease {
    std::shared_ptr<FixtureCandidateLifetime> lifetime;
    __strong id<MTLTexture> candidate;
    const uint64_t bytes;
    DisplayFixtureLease(std::shared_ptr<FixtureCandidateLifetime> state, id<MTLTexture> texture)
        : lifetime(std::move(state)), candidate(texture), bytes(texture.allocatedSize) {
        const uint64_t total = lifetime->leasedBytes.fetch_add(bytes) + bytes;
        // The single producer adds leases. Presenter completion only subtracts.
        lifetime->peakLeasedBytes.store(std::max(total, lifetime->peakLeasedBytes.load()));
    }
    ~DisplayFixtureLease() {
        candidate = nil;
        lifetime->leasedBytes.fetch_sub(bytes);
        ++lifetime->released;
    }
};
struct FixtureAcquisitions {
    std::mutex mutex;
    __strong NSMutableArray* values=[NSMutableArray array];
};
struct FixtureFlipSample {
    std::atomic<unsigned> candidates{0};
    std::atomic<double> presentedTime{0};
    std::mutex mutex;
    __strong NSDictionary* result=nil;
};
static void SampleGeneratedDrawable(id<MTLCommandBuffer> buffer,id<MTLTexture> source,
                                    id<CAMetalDrawable> drawable,const std::shared_ptr<FixtureFlipSample>& sample) {
    constexpr NSUInteger x=900, y=730, rowBytes=256;
    id<MTLTexture> destination=drawable.texture;
    if (source.width!=destination.width || source.height!=destination.height ||
        source.width<=x || source.height<=y || source.height-1-y==y) return;
    id<MTLBuffer> bytes=[buffer.device newBufferWithLength:4*rowBytes options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit=bytes?[buffer blitCommandEncoder]:nil;
    if (!blit) return;
    const NSUInteger mirrored=source.height-1-y;
    const NSUInteger sampleY[]={y,mirrored,y,mirrored};
    for (NSUInteger i=0;i<4;++i) {
        [blit copyFromTexture:i<2?source:destination sourceSlice:0 sourceLevel:0
                 sourceOrigin:MTLOriginMake(x,sampleY[i],0) sourceSize:MTLSizeMake(1,1,1)
                     toBuffer:bytes destinationOffset:i*rowBytes destinationBytesPerRow:rowBytes destinationBytesPerImage:rowBytes];
    }
    [blit endEncoding];
    const NSUInteger drawableID=drawable.drawableID;
    [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
        const double time=presented.presentedTime;
        if (presented.drawableID==drawableID && std::isfinite(time) && time>0)
            sample->presentedTime.store(time,std::memory_order_release);
    }];
    [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        if (completed.status!=MTLCommandBufferStatusCompleted || completed.error) return;
        const auto* data=static_cast<const uint8_t*>(bytes.contents);
        bool asymmetric=false, rotated=true;
        for (NSUInteger channel=0;channel<3;++channel) {
            asymmetric|=std::abs(int(data[channel])-int(data[rowBytes+channel]))>2;
            rotated&=std::abs(int(data[channel])-int(data[3*rowBytes+2-channel]))<=1 &&
                     std::abs(int(data[rowBytes+channel])-int(data[2*rowBytes+2-channel]))<=1;
        }
        std::lock_guard<std::mutex> lock(sample->mutex);
        sample->result=@{@"drawableID":@(drawableID),@"asymmetricSource":@(asymmetric),
            @"verticalFlipAndRGBChannelsMatched":@(rotated),
            @"alphaOpaque":@(data[2*rowBytes+3]==255 && data[3*rowBytes+3]==255)};
    }];
}
static bool Clear(id<MTLCommandBuffer> cb,id<MTLTexture> texture,MTLClearColor color) {
    auto* pass=[MTLRenderPassDescriptor new];pass.colorAttachments[0].texture=texture;
    pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].clearColor=color;
    pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder=[cb renderCommandEncoderWithDescriptor:pass];
    if(!encoder)return false;[encoder endEncoding];return true;
}
static unsigned PrimeDisplay(CAMetalLayer* layer, id<MTLCommandQueue> queue) {
    // Window creation alone does not confirm WindowServer is presenting to it.
    // Keep these first native frames outside the measured producer sequence.
    unsigned consecutive = 0;
    for (unsigned attempt = 0; attempt < 4 && consecutive < 2; ++attempt) {
        @autoreleasepool {
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            id<MTLCommandBuffer> buffer = [queue commandBuffer];
            if (!drawable || !buffer || !Clear(buffer, drawable.texture, MTLClearColorMake(.04, .05, .06, 1)))
                return consecutive;
            dispatch_semaphore_t presented = dispatch_semaphore_create(0);
            auto valid = std::make_shared<std::atomic<bool>>(false);
            [drawable addPresentedHandler:^(id<MTLDrawable> frame) {
                const double time = frame.presentedTime;
                valid->store(std::isfinite(time) && time > 0, std::memory_order_release);
                dispatch_semaphore_signal(presented);
            }];
            [buffer presentDrawable:drawable atTime:CACurrentMediaTime() + 1.0 / 30.0];
            [buffer commit];
            const bool received = dispatch_semaphore_wait(presented, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2)) == 0;
            consecutive = received && valid->load(std::memory_order_acquire) ? consecutive + 1 : 0;
            if (!consecutive) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    return consecutive;
}
static NSDictionary* Run(CAMetalLayer* layer,id<MTLDevice> device,unsigned frameLimit,bool product=false) {
    @autoreleasepool {
        NSError* error=nil;
        auto* producer=[device newCommandQueue];producer.label=@"UFR fixture real producer queue";
        auto* display=[device newCommandQueue];display.label=@"UFR fixture real display queue";
        auto copy=O::CreateCopyPipeline(device,&error);
        auto flip=product?O::CreateFlipPipeline(device,&error):nil;
        auto guarded=product?UFRGameFGEventCopy::CreatePipeline(device,&error):nil;
        if(!producer||!display||!copy||(product&&(!flip||!guarded||![device newSharedEvent])))
            return @{@"failure":error.localizedDescription?:@"fixture-queue-copy-pipeline-or-event"};
        UFRFramePresentV1::Options options;options.maximumSourceFrames=frameLimit;options.maximumSeconds=8;
        options.unbounded=product; // Product presenter constructs its pacing worker in this mode.
        auto acquisitions=std::make_shared<FixtureAcquisitions>();
        auto flipSample=std::make_shared<FixtureFlipSample>();
        O::SubmitGuardedCopy guardedCopy=^bool(id<CAMetalDrawable> drawable,id<MTLTexture> generated,id<MTLTexture> original,
            id<MTLBuffer> validity,double target,id<MTLEvent> event,uint64_t value,MTLCommandBufferHandler completed){
            id<MTLCommandBuffer> cb=[display commandBuffer];
            if(!cb||!cb.retainedReferences)return false;
            [cb encodeWaitForEvent:event value:value];
            if(!UFRGameFGEventCopy::Encode(cb,drawable.texture,generated,original,validity,guarded))return false;
            if(++flipSample->candidates==24)SampleGeneratedDrawable(cb,generated,drawable,flipSample);
            [cb addCompletedHandler:completed];[cb presentDrawable:drawable atTime:target];[cb commit];return true;
        };
        if(!product)guardedCopy=nil;
        auto presenter=O::Presenter::Create(device,layer,options,
            ^bool(id<CAMetalDrawable> drawable,id<MTLTexture> source,double target,bool rawGenerated,
                  id<MTLEvent> waitEvent,uint64_t waitValue,MTLCommandBufferHandler completed){
                id<MTLCommandBuffer> cb=[display commandBuffer];
                if(!cb||!cb.retainedReferences||!source)return false;
                cb.label=@"UFR fixture actual copy and present";
                [cb addCompletedHandler:completed];
                if(waitEvent&&waitValue)[cb encodeWaitForEvent:waitEvent value:waitValue];
                const bool copied=rawGenerated?O::EncodeFlipCopy(cb,drawable.texture,source,flip):
                    O::EncodeCopy(cb,drawable.texture,source,copy);
                if(!copied)return false;
                if (rawGenerated && ++flipSample->candidates==24) SampleGeneratedDrawable(cb,source,drawable,flipSample);
                [cb presentDrawable:drawable atTime:target];[cb commit];return true;
            },&error,^id<CAMetalDrawable>(CAMetalLayer* value){
                id<CAMetalDrawable> d=[value nextDrawable];id<MTLTexture> t=d.texture;
                NSDictionary* observed=@{@"drawablePresent":@(d!=nil),@"drawableID":@(d.drawableID),
                    @"sameLayer":@(d.layer==value),@"width":@(t.width),@"height":@(t.height),
                    @"depth":@(t.depth),@"arrayLength":@(t.arrayLength),@"mips":@(t.mipmapLevelCount),
                    @"textureType":@(t.textureType),@"pixelFormat":@(t.pixelFormat),@"sampleCount":@(t.sampleCount),
                    @"storageMode":@(t.storageMode),@"hazardTrackingMode":@(t.hazardTrackingMode),
                    @"framebufferOnly":@(t.framebufferOnly),@"usage":@(t.usage),@"sameDevice":@(t.device==device),
                    @"hasParent":@(t.parentTexture!=nil),@"hasBuffer":@(t.buffer!=nil),
                    @"hasHeap":@(t.heap!=nil),@"isAliasable":@(t.isAliasable),
                    @"validOffscreenProductionGuard":@(UFRFramePresentV1::Detail::ValidDrawable(d,value,device,options,true))};
                {std::lock_guard<std::mutex> lock(acquisitions->mutex);[acquisitions->values addObject:observed];}
                return d;
            },product,guardedCopy);
        if(!presenter)return @{@"failure":error.localizedDescription?:@"fixture-presenter-create"};
        auto* td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
            width:options.width height:options.height mipmapped:NO];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
        id<MTLTexture> synthetic=[device newTextureWithDescriptor:td];
        if(!synthetic)return @{@"failure":@"fixture-synthetic-texture-allocation"};
        id<MTLCommandBuffer> initialize=[producer commandBuffer];
        if(!Clear(initialize,synthetic,MTLClearColorMake(.041,.051,.061,1)))return @{@"failure":@"fixture-initialize-encoder"};
        [initialize commit];[initialize waitUntilCompleted];
        if(initialize.status!=MTLCommandBufferStatusCompleted||initialize.error)
            return @{@"failure":initialize.error.localizedDescription?:@"fixture-initialize-GPU"};
        bool actualFI=false;
        constexpr NSUInteger liveWarmups=4;
        using Interpolation = id<MTLTexture> (^)(id<MTLCommandBuffer>, NSUInteger, id<MTLTexture>*);
        Interpolation interpolate = nil;
#if defined(UFR_OFFSCREEN_FIXTURE_REAL_FI)
        if (@available(macOS 27.0, macCatalyst 27.0, *)) {
            if (getenv("UFR_FIXTURE_PRECOMPUTED_FI")) {
                synthetic=UFRGenerateFixtureCandidate(device,&error);
                if(!synthetic)return @{@"failure":error.localizedDescription?:@"fixture-metalfx-candidate-unavailable"};
            } else {
                interpolate = UFRCreateFixtureInterpolation(producer, liveWarmups);
                if (!interpolate) return @{@"failure":@"fixture-interpolator-initialization"};
            }
            actualFI=true;
        } else {
            return @{@"failure":@"fixture-metalfx-api-unavailable"};
        }
#endif
        const unsigned displayWarmups = PrimeDisplay(layer, display);
        if (displayWarmups != 2)
            return @{@"failure":@"fixture-display-never-ready", @"fixtureDisplayWarmups":@(displayWarmups)};
        if(!presenter->arm(CACurrentMediaTime()))return @{@"failure":@"fixture-arm"};
        auto factory=presenter->sourceFactory();
        auto candidateLifetime=std::make_shared<FixtureCandidateLifetime>();
        auto producerTimings=std::make_shared<FixtureAcquisitions>();
        const auto start=std::chrono::steady_clock::now();unsigned consumed=0;
        NSString* fixtureFailure=nil;
        for(unsigned i=0;i<frameLimit;i++) {
            std::this_thread::sleep_until(start+std::chrono::microseconds((uint64_t(i)*1000000)/60));
            @autoreleasepool {
                id<CAMetalDrawable> source=factory(layer);
                if(!source){fixtureFailure=@"fixture-source-acquisition-stopped";break;}
                id<MTLCommandBuffer> cb=[producer commandBuffer];
                id<MTLCommandBuffer> fiCB=product&&interpolate?[producer commandBuffer]:cb;
                id<MTLTexture> candidate=synthetic;
                const double cpuStart=CACurrentMediaTime();
                if (interpolate) {
                    cb.label=@"UFR fixture live interpolation and source copy";
                    id<MTLTexture> color=nil;
                    candidate=interpolate(fiCB,liveWarmups+i,&color);
                    if (!candidate || !O::EncodeCopy(cb,source.texture,color,copy)) {
                        fixtureFailure=@"fixture-live-fi-encoding";break;
                    }
                } else {
                    cb.label=@"UFR fixture synthetic source producer";
                    const double value=.04+double(i%3)/1024;
                    if(!Clear(cb,source.texture,MTLClearColorMake(value,value+.01,value+.02,1))) {
                        fixtureFailure=@"fixture-source-clear-encoder";break;
                    }
                }
                auto lease=std::make_shared<DisplayFixtureLease>(candidateLifetime,candidate);
                auto ready=product?std::make_shared<std::atomic<bool>>(false):nullptr;
                auto fiTiming=product?std::make_shared<O::FITiming>():nullptr;
                id<MTLSharedEvent> event=product?[device newSharedEvent]:nil;
                if(product){
                    id<MTLBuffer> validity=[device newBufferWithLength:sizeof(uint32_t) options:MTLResourceStorageModeShared];
                    if(!event||!validity||!validity.contents){
                        fixtureFailure=@"fixture-event-or-validity-allocation";break;
                    }
                    *static_cast<uint32_t*>(validity.contents)=0;
                    fiTiming->event=event;fiTiming->eventValue=1;fiTiming->validity=validity;
                    if(!UFRGameFGEventCopy::EncodeSuccess(fiCB,validity)){
                        fixtureFailure=@"fixture-event-validity-encode";break;
                    }
                    [fiCB encodeSignalEvent:event value:1];
                }
                if (interpolate) {
                    const double cpuEnd=CACurrentMediaTime();
                    const uintptr_t candidateIdentity=reinterpret_cast<uintptr_t>((__bridge void*)candidate);
                    const NSUInteger candidateBytes=candidate.allocatedSize;
                    [fiCB addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                        const bool succeeded=completed.status==MTLCommandBufferStatusCompleted && !completed.error;
                        if(fiTiming){
                            std::lock_guard<std::mutex> timingLock(fiTiming->mutex);
                            fiTiming->completionCallbackHost=CACurrentMediaTime();
                            if(!succeeded){
                                fiTiming->gpuFailed.store(true,std::memory_order_release);
                                if(event.signaledValue<1){
                                    *static_cast<uint32_t*>(fiTiming->validity.contents)=0;
                                    event.signaledValue=1;
                                }
                            }
                        }
                        NSDictionary* row=@{@"sourceOrdinal":@(i+1),@"completed":@(succeeded),
                            @"outputIdentity":@(candidateIdentity),@"outputAllocatedBytes":@(candidateBytes),
                            @"cpuEncodeMilliseconds":@((cpuEnd-cpuStart)*1000.0),
                            @"gpuStart":@(completed.GPUStartTime),@"gpuEnd":@(completed.GPUEndTime)};
                        std::lock_guard<std::mutex> lock(producerTimings->mutex);
                        [producerTimings->values addObject:row];
                    }];
                }
                const double sourceTime=interpolate?cpuStart:CACurrentMediaTime();
                if(!presenter->consume(cb,source,layer,candidate,lease,i+1,sourceTime,ready,nil,0,0,0,0,fiTiming)) {
                    fixtureFailure=@"fixture-source-consume-rejected";break;
                }
                ++consumed;[cb commit];
                if(fiCB!=cb)[fiCB commit];
                if(ready){
                    ready->store(true,std::memory_order_release);
                    {std::lock_guard<std::mutex> timingLock(fiTiming->mutex);
                        fiTiming->readinessHost=CACurrentMediaTime();}
                    presenter->wake();
                }
            }
        }
        // Let the last product pair reach its scheduled display before stop
        // drains outstanding work.
        if(product) {
            const double lastPairDeadline=CACurrentMediaTime()+3;
            do {
                NSDictionary* final=presenter->status();
                if(![final[@"active"] boolValue]||[final[@"presentedRealFrames"] unsignedIntValue]==consumed)break;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }while(CACurrentMediaTime()<lastPairDeadline);
        }
        presenter->stop();const double drainEnd=CACurrentMediaTime()+6;
        NSDictionary* status=nil;
        do {
            status=presenter->status(true);
            if(![status[@"pendingPairs"] unsignedIntValue]&&![status[@"borrowedSlots"] unsignedIntValue]&&
               ![status[@"queuedOriginals"] unsignedIntValue]&&![status[@"submitting"] boolValue])break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while(CACurrentMediaTime()<drainEnd);
        auto* result=[NSMutableDictionary dictionaryWithDictionary:status];
        result[@"schema"]=@"ufr.offscreen.real-display-fixture.v1";
        if (interpolate)
            result[@"scope"]=@"One live MetalFX encode per consecutive synthetic source pair";
        else if (actualFI)
            result[@"scope"]=@"One precomputed MetalFX output reused to test actual Drawable handoff";
        else
            result[@"scope"]=@"Real Metal producer/copy/presentation callbacks using synthetic frames";
        result[@"fixtureMetalFXCandidate"]=@(actualFI);
        result[@"fixtureLiveMetalFX"]=@(interpolate!=nil);
        result[@"fixtureDisplayWarmups"]=@(displayWarmups);
        result[@"fixtureLiveMetalFXWarmups"]=@(interpolate?liveWarmups:0);
        result[@"fixtureWarmupSampleDiffersFromBothSources"]=@(interpolate!=nil);
        result[@"fixtureMetalFXCandidateReachedDisplay"]=@(actualFI&&[status[@"presentedGeneratedFrames"] unsignedIntValue]>0);
        result[@"device"]=device.name;result[@"fixtureRequestedSourceFrames"]=@(frameLimit);
        result[@"fixtureConsumedSourceFrames"]=@(consumed);
        result[@"fixtureReleasedCandidateLeases"]=@(candidateLifetime->released.load());
        result[@"fixtureLiveFICandidateLeasedBytes"]=@(interpolate?candidateLifetime->leasedBytes.load():0);
        result[@"fixtureLiveFICandidatePeakLeasedBytes"]=@(interpolate?candidateLifetime->peakLeasedBytes.load():0);
        result[@"fixtureProductPacer"]=@(product);result[@"fixtureFIAlwaysReady"]=@(product&&!interpolate);
        unsigned submittedBeforeFICompletion=0;
        for(NSDictionary* pair in status[@"pairs"]){
            const double submitted=[pair[@"generatedSubmitHostTime"] doubleValue];
            const double completed=[pair[@"fiCompletionCallbackHostTime"] doubleValue];
            if(submitted>0&&completed>submitted)++submittedBeforeFICompletion;
        }
        result[@"fixtureGeneratedSubmitBeforeFICompletionSamples"]=@(submittedBeforeFICompletion);
        result[@"fixtureFailure"]=fixtureFailure?:(id)[NSNull null];
        result[@"fixtureProducerQueue"]=@((uintptr_t)(__bridge void*)producer);
        result[@"fixtureDisplayQueue"]=@((uintptr_t)(__bridge void*)display);
        result[@"syntheticCandidateTextureAllocatedBytes"]=@(interpolate?0:synthetic.allocatedSize);
        result[@"gameplayFrameInterpolationValidated"]=@NO;result[@"sustained120Verified"]=@NO;
        result[@"qualityAccepted"]=@NO;
        {std::lock_guard<std::mutex> lock(acquisitions->mutex);result[@"fixtureActualDrawableShapes"]=[acquisitions->values copy];}
        {
            std::lock_guard<std::mutex> lock(flipSample->mutex);
            NSDictionary* sample=flipSample->result;
            result[@"fixtureGeneratedDrawableReadback"]=sample?:(id)[NSNull null];
            const double samplePresentedTime=flipSample->presentedTime.load(std::memory_order_acquire);
            result[@"fixtureGeneratedDrawableReadbackPresented"]=@(sample && samplePresentedTime>0);
            result[@"fixtureGeneratedDrawableReadbackPresentedTime"]=@(samplePresentedTime);
        }
        NSUInteger timed=0;
        {
            std::lock_guard<std::mutex> lock(producerTimings->mutex);
            for (NSDictionary* row in producerTimings->values) {
                const double first=[row[@"gpuStart"] doubleValue], last=[row[@"gpuEnd"] doubleValue];
                if ([row[@"completed"] boolValue] && first>0 && last>first) ++timed;
            }
            result[@"fixtureLiveFIProducerSamples"]=[producerTimings->values copy];
        }
        result[@"fixtureLiveFISuccessfulTimingCount"]=@(timed);
        const bool complete=consumed==frameLimit&&candidateLifetime->released.load()==consumed&&
            candidateLifetime->leasedBytes.load()==0&&
            (!interpolate||timed==consumed)&&
            [status[@"producerGPUCompletedSourceFrames"] unsignedIntValue]==consumed&&
            [status[@"presentQueueGPUCompleted"] unsignedIntValue]==2*consumed&&
            [status[@"presentedRealFrames"] unsignedIntValue]==consumed&&
            [status[@"presentedGeneratedFrames"] unsignedIntValue]==consumed&&
            ![status[@"pendingPairs"] unsignedIntValue]&&![status[@"borrowedSlots"] unsignedIntValue]&&
            ![status[@"ownAllocatedBytes"] unsignedLongLongValue]&&![status[@"submitting"] boolValue]&&
            status[@"failure"]==[NSNull null]&&!fixtureFailure;
        const bool cadence=[status[@"actualPresentedHz"] doubleValue]>=115 &&
            [status[@"actualP95IntervalMs"] doubleValue]>0 && [status[@"actualP95IntervalMs"] doubleValue]<=10 &&
            ![status[@"timingFailures"] unsignedLongLongValue] &&
            ![status[@"skippedOrUnpresented"] unsignedLongLongValue] &&
            ![status[@"duplicateCallbacks"] unsignedLongLongValue] &&
            ![status[@"acquireFailures"] unsignedLongLongValue] &&
            ![status[@"generatedDropped"] unsignedLongLongValue];
        result[@"fixtureStrictCadencePassed"]=@(cadence);
        result[@"fixtureIntegrationPassed"]=@(complete&&cadence);return result;
    }
}
#if TARGET_OS_MACCATALYST
static NSString* FixtureOutput;
static BOOL FixtureProductPacer;
@interface UFRDisplayFixtureView:UIView
@end
@implementation UFRDisplayFixtureView
+ (Class)layerClass{return [CAMetalLayer class];}
@end
@interface UFRDisplayFixtureController:UIViewController
@property(nonatomic) BOOL started;
- (void)startIfWindowActive;
@end
@implementation UFRDisplayFixtureController
- (void)loadView{self.view=[UFRDisplayFixtureView new];}
- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    [self startIfWindowActive];
}
- (void)startIfWindowActive {
    UIWindow* window = self.viewIfLoaded.window;
    if (self.started || !window || window.hidden ||
        window.windowScene.activationState != UISceneActivationStateForegroundActive) return;
    self.started = YES;
    const NSInteger maximumFPS = window.windowScene.screen.maximumFramesPerSecond;
    CAMetalLayer* layer=(CAMetalLayer*)self.view.layer;id<MTLDevice> device=MTLCreateSystemDefaultDevice();
    layer.device=device;layer.pixelFormat=MTLPixelFormatBGRA8Unorm;layer.drawableSize=CGSizeMake(3024,1890);
    layer.maximumDrawableCount=3;layer.framebufferOnly=NO;layer.allowsNextDrawableTimeout=YES;
    layer.presentsWithTransaction=NO;layer.displaySyncEnabled=YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^{
        NSMutableDictionary* result=[Run(layer,device,FixtureProductPacer?240:120,FixtureProductPacer) mutableCopy];
        result[@"fixtureScreenMaximumFPS"]=@(maximumFPS);
        NSData* data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nullptr];
        const bool saved=data&&[data writeToFile:FixtureOutput options:NSDataWritingAtomic error:nullptr];
        const int code=saved&&[result[@"fixtureIntegrationPassed"] boolValue]?0:1;
        dispatch_async(dispatch_get_main_queue(),^{exit(code);});
    });
}
@end
@interface UFRDisplayFixtureSceneDelegate:NSObject<UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow* window;
@end
@implementation UFRDisplayFixtureSceneDelegate
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)session;(void)options;
    if(![scene isKindOfClass:[UIWindowScene class]])return;
    self.window=[[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
    self.window.rootViewController=[UFRDisplayFixtureController new];[self.window makeKeyAndVisible];
}
- (void)sceneDidBecomeActive:(UIScene*)scene {
    (void)scene;
    [(UFRDisplayFixtureController*)self.window.rootViewController startIfWindowActive];
}
@end
@interface UFRDisplayFixtureAppDelegate:NSObject<UIApplicationDelegate>
@end
@implementation UFRDisplayFixtureAppDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
    (void)application;(void)options;return YES;
}
- (UISceneConfiguration*)application:(UIApplication*)application configurationForConnectingSceneSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)application;(void)options;
    UISceneConfiguration* config=[[UISceneConfiguration alloc] initWithName:@"UFR Fixture" sessionRole:session.role];
    config.delegateClass=[UFRDisplayFixtureSceneDelegate class];return config;
}
@end
int main(int argc,char** argv) {@autoreleasepool {
#if defined(UFR_DISPLAY_FIXTURE_OUTPUT)
    FixtureOutput=@UFR_DISPLAY_FIXTURE_OUTPUT;
#else
    FixtureOutput=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-offscreen-real-display.json"];
#endif
    NSArray<NSString*>* arguments=NSProcessInfo.processInfo.arguments;
    FixtureProductPacer=[arguments containsObject:@"--ufr-product"];
    const NSUInteger outputIndex=[arguments indexOfObject:@"--ufr-output"];
    if(outputIndex!=NSNotFound) {
        if(outputIndex+1>=arguments.count || !arguments[outputIndex+1].isAbsolutePath) return 2;
        FixtureOutput=arguments[outputIndex+1];
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        NSDictionary* timeout=@{@"failure":@"fixture-window-or-drawable-timeout", @"fixtureIntegrationPassed":@NO};
        NSData* data=[NSJSONSerialization dataWithJSONObject:timeout options:NSJSONWritingPrettyPrinted error:nullptr];
        [data writeToFile:FixtureOutput options:NSDataWritingAtomic error:nullptr];
        exit(3);
    });
    return UIApplicationMain(argc,argv,nil,NSStringFromClass([UFRDisplayFixtureAppDelegate class]));
}}
#else
int main(int argc,const char** argv) {@autoreleasepool {
    if(argc<2||argc>4){fprintf(stderr,"Usage: offscreen-display-gpu-fixture OUTPUT.json [product [sourceFrames]]\n");return 2;}
    const bool product=argc>=3&&std::string(argv[2])=="product";
    if(argc>=3&&!product)return 2;
    const unsigned frames=argc>=4?(unsigned)strtoul(argv[3],nullptr,10):120;
    if(frames<2||frames>UFRFramePresentV1::kMaximumSourceFrames)return 2;
    auto* application=[NSApplication sharedApplication];
    [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();if(!device)return 2;
    auto* window=[[NSWindow alloc] initWithContentRect:NSMakeRect(80,80,640,400)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable
        backing:NSBackingStoreBuffered defer:NO];
    window.title=@"UFR finite GPU presenter test — synthetic pixels";window.releasedWhenClosed=NO;
    auto* layer=[CAMetalLayer layer];layer.device=device;layer.pixelFormat=MTLPixelFormatBGRA8Unorm;
    layer.drawableSize=CGSizeMake(3024,1890);layer.maximumDrawableCount=3;layer.framebufferOnly=NO;
    layer.allowsNextDrawableTimeout=YES;layer.presentsWithTransaction=NO;layer.displaySyncEnabled=YES;
    window.contentView.wantsLayer=YES;window.contentView.layer=layer;
    [window orderFrontRegardless];[application finishLaunching];
    const NSInteger maximumFPS = window.screen.maximumFramesPerSecond;
    auto done=std::make_shared<std::atomic<bool>>(false);
    auto exitCode=std::make_shared<std::atomic<int>>(2);
    NSString* output=[NSString stringWithUTF8String:argv[1]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^{
        NSMutableDictionary* result=[Run(layer,device,frames,product) mutableCopy];
        result[@"fixtureScreenMaximumFPS"]=@(maximumFPS);
        NSData* data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nullptr];
        const bool saved=data&&[data writeToFile:output options:NSDataWritingAtomic error:nullptr];
        exitCode->store(saved&&[result[@"fixtureIntegrationPassed"] boolValue]?0:1);
        done->store(true,std::memory_order_release);
    });
    const double end=CACurrentMediaTime()+18;
    while(!done->load(std::memory_order_acquire)&&CACurrentMediaTime()<end)
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    [window close];return done->load()?exitCode->load():3;
}}
#endif
