// Mac Catalyst 120 Hz presentation probe without CAMetalDisplayLink.
// Mode "attime": dedicated thread, nextDrawable + presentDrawable:atTime: on an 8.333 ms grid.
// Mode "asap": dedicated thread, nextDrawable + presentDrawable: (drawable-pool paced).
// Usage: <exe> REPORT.json seconds mode   (built into an .app with the pacer fixture Info.plist)
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

@interface ProbeView : UIView
@end
@implementation ProbeView
+ (Class)layerClass { return [CAMetalLayer class]; }
@end

static std::mutex gLock;
static std::vector<double> gPresented;
static std::atomic<unsigned> gZero{0}, gSubmitted{0};
static std::atomic<bool> gStop{false};

static double Pct(std::vector<double> v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[size_t(p * double(v.size() - 1))];
}

static void Run(CAMetalLayer *layer, bool atTime) {
    id<MTLCommandQueue> queue = [layer.device newCommandQueue];
    const double period = 1.0 / 120.0;
    const double t0 = CACurrentMediaTime() + 0.05;
    for (unsigned n = 0; !gStop.load(); ++n) {
        @autoreleasepool {
            const double target = t0 + n * period;
            if (atTime) {
                // Stay at most ~2 periods ahead of the target.
                const double wake = target - 2 * period;
                const double now = CACurrentMediaTime();
                if (wake > now) [NSThread sleepForTimeInterval:wake - now];
            }
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            if (!drawable) continue;
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = drawable.texture;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            const double shade = (n & 1) ? 0.8 : 0.2;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(shade, 0.1, 1.0 - shade, 1);
            [[cb renderCommandEncoderWithDescriptor:pass] endEncoding];
            [drawable addPresentedHandler:^(id<MTLDrawable> d) {
                if (d.presentedTime > 0) { std::lock_guard<std::mutex> lock(gLock); gPresented.push_back(d.presentedTime); }
                else ++gZero;
            }];
            if (atTime) [cb presentDrawable:drawable atTime:target];
            else [cb presentDrawable:drawable];
            [cb commit];
            ++gSubmitted;
        }
    }
}

@interface ProbeScene : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
@implementation ProbeScene
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)s options:(UISceneConnectionOptions *)o {
    (void)s; (void)o;
    NSArray<NSString *> *args = NSProcessInfo.processInfo.arguments;
    NSString *out = args[1];
    const double seconds = args.count > 2 ? args[2].doubleValue : 6;
    const bool atTime = args.count > 3 ? [args[3] isEqualToString:@"attime"] : true;
    UIWindowScene *ws = (UIWindowScene *)scene;
    self.window = [[UIWindow alloc] initWithWindowScene:ws];
    ProbeView *view = [[ProbeView alloc] initWithFrame:self.window.bounds];
    self.window.rootViewController = [UIViewController new];
    self.window.rootViewController.view = view;
    [self.window makeKeyAndVisible];
    CAMetalLayer *layer = (CAMetalLayer *)view.layer;
    layer.device = MTLCreateSystemDefaultDevice();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.drawableSize = CGSizeMake(3024, 1890);
    layer.maximumDrawableCount = 3;
    const double screenMax = ws.screen.maximumFramesPerSecond;
    std::thread([layer, atTime] { Run(layer, atTime); }).detach();
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        gStop = true;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(0.3 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            std::lock_guard<std::mutex> lock(gLock);
            std::vector<double> p = gPresented, iv;
            std::sort(p.begin(), p.end());
            for (size_t i = 1; i < p.size(); ++i) iv.push_back((p[i] - p[i - 1]) * 1000);
            const double span = p.size() > 1 ? p.back() - p.front() : 0;
            NSString *json = [NSString stringWithFormat:
                @"{\"mode\":\"%s\",\"screenMaximumFramesPerSecond\":%.0f,\"submitted\":%u,\"presented\":%zu,"
                 "\"zeroPresented\":%u,\"presentFPS\":%.3f,\"p50Ms\":%.4f,\"p95Ms\":%.4f,\"p99Ms\":%.4f}\n",
                atTime ? "attime" : "asap", screenMax, gSubmitted.load(), p.size(), gZero.load(),
                span > 0 ? double(p.size() - 1) / span : 0, Pct(iv, .5), Pct(iv, .95), Pct(iv, .99)];
            [json writeToFile:out atomically:YES encoding:NSUTF8StringEncoding error:nil];
            printf("%s", json.UTF8String);
            exit(0);
        });
    });
}
@end

@interface ProbeApp : UIResponder <UIApplicationDelegate>
@end
@implementation ProbeApp
- (UISceneConfiguration *)application:(UIApplication *)a configurationForConnectingSceneSession:(UISceneSession *)s
                              options:(UISceneConnectionOptions *)o {
    (void)a; (void)o;
    UISceneConfiguration *c = [[UISceneConfiguration alloc] initWithName:@"Default Configuration" sessionRole:s.role];
    c.delegateClass = [ProbeScene class];
    return c;
}
@end

int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass([ProbeApp class])); }
}
