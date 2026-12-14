// Native AppKit CAMetalDisplayLink cadence probe (no game, no Catalyst).
// Distinguishes a Catalyst/UIKit 60 Hz clamp from a display/compositor limit.
// Usage: fg-displaylink-appkit-probe <seconds> [activate=1]
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <mutex>
#include <vector>

@interface Probe : NSObject <CAMetalDisplayLinkDelegate>
@property(nonatomic) id<MTLCommandQueue> queue;
@end

static std::mutex gLock;
static std::vector<double> gPresented, gTargets;
static unsigned gCallbacks = 0, gZero = 0;

@implementation Probe
- (void)metalDisplayLink:(CAMetalDisplayLink *)link needsUpdate:(CAMetalDisplayLinkUpdate *)update {
    (void)link;
    id<CAMetalDrawable> drawable = update.drawable;
    id<MTLCommandBuffer> cb = [self.queue commandBuffer];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = drawable.texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    const double shade = (gCallbacks & 1) ? 0.8 : 0.2;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(shade, 0.1, 1.0 - shade, 1);
    [[cb renderCommandEncoderWithDescriptor:pass] endEncoding];
    [drawable addPresentedHandler:^(id<MTLDrawable> d) {
        std::lock_guard<std::mutex> lock(gLock);
        if (d.presentedTime > 0) gPresented.push_back(d.presentedTime); else ++gZero;
    }];
    [cb presentDrawable:drawable];
    [cb commit];
    std::lock_guard<std::mutex> lock(gLock);
    ++gCallbacks;
    gTargets.push_back(update.targetPresentationTimestamp);
}
@end

static double Percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[size_t(p * double(v.size() - 1))];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        const double seconds = argc > 1 ? atof(argv[1]) : 5;
        const bool activate = argc > 2 ? atoi(argv[2]) != 0 : true;
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSRect frame = NSMakeRect(100, 100, 1200, 750);
        NSWindow *window = [[NSWindow alloc] initWithContentRect:frame
                                                       styleMask:NSWindowStyleMaskTitled
                                                         backing:NSBackingStoreBuffered defer:NO];
        NSView *view = [[NSView alloc] initWithFrame:frame];
        view.wantsLayer = YES;
        CAMetalLayer *layer = [CAMetalLayer layer];
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        layer.device = device;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.drawableSize = CGSizeMake(2400, 1500);
        view.layer = layer;
        window.contentView = view;
        [window makeKeyAndOrderFront:nil];
        if (activate) [app activateIgnoringOtherApps:YES];

        Probe *probe = [Probe new];
        probe.queue = [device newCommandQueue];
        CAMetalDisplayLink *link = [[CAMetalDisplayLink alloc] initWithMetalLayer:layer];
        link.preferredFrameRateRange = CAFrameRateRangeMake(120, 120, 120);
        link.delegate = probe;
        [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];

        const double screenMax = window.screen.maximumFramesPerSecond;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            [link invalidate];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(0.3 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                std::lock_guard<std::mutex> lock(gLock);
                std::vector<double> intervals;
                for (size_t i = 1; i < gPresented.size(); ++i) intervals.push_back((gPresented[i] - gPresented[i - 1]) * 1000);
                const double span = gPresented.size() > 1 ? gPresented.back() - gPresented.front() : 0;
                printf("{\"screenMaximumFramesPerSecond\":%.0f,\"activate\":%d,\"callbacks\":%u,\"presented\":%zu,"
                       "\"zeroPresented\":%u,\"presentFPS\":%.3f,\"p50Ms\":%.4f,\"p95Ms\":%.4f,\"p99Ms\":%.4f}\n",
                       screenMax, activate, gCallbacks, gPresented.size(), gZero,
                       span > 0 ? double(gPresented.size() - 1) / span : 0,
                       Percentile(intervals, .5), Percentile(intervals, .95), Percentile(intervals, .99));
                exit(0);
            });
        });
        [app run];
    }
    return 0;
}
