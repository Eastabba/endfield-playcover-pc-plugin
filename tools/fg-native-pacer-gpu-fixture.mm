// Actual display measurement of the production CPU pacer, independent of the
// game's shared-drawable guard. Uses synthetic, always-ready frame pairs.
// This is neither MetalFX FI nor game quality acceptance.
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include "UFRFramePacer.hpp"
#include <cstdio>

struct Sample { uint64_t ordinal; bool generated; double target,actual,gpu; };
struct Measurements { std::mutex mutex;std::vector<Sample> samples;unsigned zero=0,errors=0; };
struct Payload { uint64_t ordinal; };
static double Percentile(std::vector<double> values,double fraction) {
    if(values.empty())return 0;
    std::sort(values.begin(),values.end());return values[std::min(values.size()-1,size_t(std::ceil(values.size()*fraction)-1))];
}
static NSDictionary* Run(CAMetalLayer* layer,unsigned frames) {
    @autoreleasepool {
        id<MTLCommandQueue> queue=[layer.device newCommandQueue];
        auto measurements=std::make_shared<Measurements>();
        auto scheduler=std::make_shared<UFRFramePacerV1::Scheduler>(1.0/120.0,CACurrentMediaTime(),
            [layer,queue,measurements](const std::shared_ptr<void>& value,bool generated,double requested) {
                @autoreleasepool {
                    auto payload=std::static_pointer_cast<Payload>(value);
                    id<CAMetalDrawable> drawable=[layer nextDrawable];
                    if(!drawable)return false;
                    id<MTLCommandBuffer> cb=[queue commandBuffer];
                    auto pass=[MTLRenderPassDescriptor new];pass.colorAttachments[0].texture=drawable.texture;
                    pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
                    const double shade=.05+double((payload->ordinal*2+(generated?0:1))%8)/1024;
                    pass.colorAttachments[0].clearColor=MTLClearColorMake(shade,shade+.01,shade+.02,1);
                    id<MTLRenderCommandEncoder> encoder=[cb renderCommandEncoderWithDescriptor:pass];
                    if(!encoder)return false;[encoder endEncoding];
                    const double target=std::max(CACurrentMediaTime()+.0005,requested);
                    auto sample=std::make_shared<Sample>(Sample{payload->ordinal,generated,target,0,0});
                    [drawable addPresentedHandler:^(id<MTLDrawable> d) {
                        std::lock_guard<std::mutex> lock(measurements->mutex);
                        sample->actual=d.presentedTime;
                        if(std::isfinite(sample->actual)&&sample->actual>0)measurements->samples.push_back(*sample);
                        else ++measurements->zero;
                    }];
                    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
                        std::lock_guard<std::mutex> lock(measurements->mutex);
                        if(done.status!=MTLCommandBufferStatusCompleted||done.error)++measurements->errors;
                        // GPU timing is independent of callback order.
                        sample->gpu=(done.GPUEndTime-done.GPUStartTime)*1000;
                    }];
                    [cb presentDrawable:drawable atTime:target];[cb commit];return true;
                }
            });
        scheduler->start(^double{return CACurrentMediaTime();});
        const double start=CACurrentMediaTime();unsigned enqueued=0;
        for(unsigned i=0;i<frames;++i) {
            const double target=start+double(i)/60.0;
            std::this_thread::sleep_for(std::chrono::duration<double>(std::max(0.0,target-CACurrentMediaTime())));
            UFRFramePacerV1::Entry entry;entry.ordinal=i+1;entry.payload=std::make_shared<Payload>(Payload{i+1});
            entry.queuedAt=CACurrentMediaTime();entry.candidate=true;entry.fiReady=std::make_shared<std::atomic<bool>>(true);
            if(!scheduler->enqueue(std::move(entry)))break;++enqueued;
        }
        const double drainEnd=CACurrentMediaTime()+3;
        while(scheduler->size()&&CACurrentMediaTime()<drainEnd)std::this_thread::sleep_for(std::chrono::milliseconds(2));
        scheduler->stopAndDrain();std::this_thread::sleep_for(std::chrono::milliseconds(250));
        std::lock_guard<std::mutex> lock(measurements->mutex);
        auto samples=measurements->samples;
        std::sort(samples.begin(),samples.end(),[](const Sample& a,const Sample& b){return a.actual<b.actual;});
        NSMutableArray* observations=[NSMutableArray array];std::vector<double> intervals;
        unsigned generated=0,real=0,orderingErrors=0;
        uint64_t previousOrdinal=0;bool previousGenerated=false;
        for(size_t i=0;i<samples.size();++i) {
            const auto& s=samples[i];
            if(i)intervals.push_back((s.actual-samples[i-1].actual)*1000);
            if(s.ordinal<previousOrdinal||(s.ordinal==previousOrdinal&&(!previousGenerated||s.generated)))++orderingErrors;
            previousOrdinal=s.ordinal;previousGenerated=s.generated;
            if(s.generated)++generated;else ++real;
            [observations addObject:@{@"sourceOrdinal":@(s.ordinal),@"generated":@(s.generated),@"target":@(s.target),@"actual":@(s.actual)}];
        }
        const double span=samples.size()>1?samples.back().actual-samples.front().actual:0;
        return @{@"schema":@"ufr.native-production-pacer-gpu.v1",@"device":layer.device.name,
            @"scope":@"production CPU pacer and atTime clamping on native private drawables; synthetic always-ready pairs, no FI or gameplay",
            @"requestedSourceFrames":@(frames),@"enqueued":@(enqueued),@"generated":@(generated),@"real":@(real),
            @"actualPresentedHz":@(span>0?double(samples.size()-1)/span:0),@"actualWindowSeconds":@(span),
            @"actualIntervalP50Ms":@(Percentile(intervals,.50)),@"actualIntervalP95Ms":@(Percentile(intervals,.95)),
            @"actualIntervalP99Ms":@(Percentile(intervals,.99)),@"zeroPresented":@(measurements->zero),
            @"gpuErrors":@(measurements->errors),@"orderingErrors":@(orderingErrors),
            @"pacerSubmissions":@(scheduler->pacerPresented()),@"generatedDropped":@(scheduler->generatedDropped()),
            @"emptyGridPoints":@(scheduler->repeatOrMissedVsyncs()),@"observations":observations,
            @"gameplayValidated":@NO,@"qualityAccepted":@NO,@"sustained120Verified":@NO};
    }
}
int main(int argc,const char** argv) {@autoreleasepool {
    if(argc!=2)return 2;
    auto app=[NSApplication sharedApplication];[app setActivationPolicy:NSApplicationActivationPolicyAccessory];
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(100,100,640,400) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.title=@"UFR pacing measurement";window.releasedWhenClosed=NO;
    auto layer=[CAMetalLayer layer];layer.device=MTLCreateSystemDefaultDevice();layer.pixelFormat=MTLPixelFormatBGRA8Unorm;
    layer.drawableSize=CGSizeMake(3024,1890);layer.maximumDrawableCount=3;layer.framebufferOnly=NO;
    layer.allowsNextDrawableTimeout=YES;layer.presentsWithTransaction=NO;layer.displaySyncEnabled=YES;
    window.contentView.wantsLayer=YES;window.contentView.layer=layer;[window orderFrontRegardless];[app finishLaunching];
    auto done=std::make_shared<std::atomic<bool>>(false);auto exitCode=std::make_shared<std::atomic<int>>(2);
    NSString* output=[NSString stringWithUTF8String:argv[1]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^{
        NSDictionary* result=Run(layer,600);
        NSData* data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nullptr];
        const bool saved=data&&[data writeToFile:output options:NSDataWritingAtomic error:nullptr];
        exitCode->store(saved&&[result[@"enqueued"] unsignedIntValue]==600&&![result[@"gpuErrors"] unsignedIntValue]&&![result[@"orderingErrors"] unsignedIntValue]?0:1);
        done->store(true,std::memory_order_release);
    });
    while(!done->load(std::memory_order_acquire))[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    [window orderOut:nil];return exitCode->load();
}}
