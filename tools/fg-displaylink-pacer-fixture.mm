#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <QuartzCore/CAMetalDisplayLink.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

static constexpr NSUInteger kWidth = 3024;
static constexpr NSUInteger kHeight = 1890;

@interface FGPacerView : UIView
@end

@implementation FGPacerView
+ (Class)layerClass { return [CAMetalLayer class]; }
@end

struct PresentedRow {
    double targetPresentationTimestamp = 0;
    double presentedTime = 0;
    uint64_t sequence = 0;
    bool generated = false;
};

API_AVAILABLE(macos(14.0), ios(17.0))
@interface FGPacer : NSObject <CAMetalDisplayLinkDelegate>
- (instancetype)initWithLayer:(CAMetalLayer *)layer screenHz:(NSInteger)screenHz;
- (void)start;
- (void)stop;
- (NSDictionary *)report;
@property(nonatomic, readonly) BOOL available;
@property(nonatomic, readonly) BOOL reachedCallback;
@end

class FGPacerState {
public:
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> available{false};
    std::atomic<bool> reachedCallback{false};
    std::atomic<uint64_t> submitted{0};
    std::atomic<uint64_t> gpuCompleted{0};
    std::atomic<uint64_t> gpuErrors{0};
    std::atomic<uint64_t> callbackCount{0};
    std::atomic<uint64_t> unavailableDrawableCount{0};
    NSInteger screenHz = 0;
    std::mutex rowMutex;
    std::vector<PresentedRow> rows;
    std::vector<double> callbackTargets;
    std::vector<double> cpuEncodeMs;
    std::vector<double> gpuMs;
    double startedAt = 0;
    double stoppedAt = 0;
    std::mutex runLoopMutex;
    std::condition_variable readyCondition;
    bool ready = false;
    CFRunLoopRef displayRunLoop = nullptr;
    std::thread displayThread;
};

@interface FGPacer () {
    CAMetalLayer *_layer;
    id<MTLDevice> _device;
    id<MTLCommandQueue> _queue;
    id<MTLTexture> _realTexture;
    id<MTLTexture> _generatedTexture;
    FGPacerState *_state;
    float _configuredMinimum;
    float _configuredMaximum;
    float _configuredPreferred;
}
@end

static id<MTLTexture> MakeSourceTexture(id<MTLDevice> device, uint8_t r, uint8_t g, uint8_t b) {
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                             width:kWidth
                                                                                            height:kHeight
                                                                                         mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) return nil;
    const NSUInteger bytesPerRow = kWidth * 4;
    std::vector<uint8_t> pixels(bytesPerRow * kHeight);
    for (NSUInteger y = 0; y < kHeight; ++y) {
        for (NSUInteger x = 0; x < kWidth; ++x) {
            const NSUInteger i = y * bytesPerRow + x * 4;
            const uint8_t stripe = static_cast<uint8_t>((x / 96 + y / 96) % 2 ? 12 : 0);
            pixels[i + 0] = static_cast<uint8_t>(b + stripe);
            pixels[i + 1] = static_cast<uint8_t>(g + stripe);
            pixels[i + 2] = static_cast<uint8_t>(r + stripe);
            pixels[i + 3] = 255;
        }
    }
    [texture replaceRegion:MTLRegionMake2D(0, 0, kWidth, kHeight)
                mipmapLevel:0
                  withBytes:pixels.data()
                bytesPerRow:bytesPerRow];
    return texture;
}

static NSDictionary *Percentiles(const std::vector<double> &values) {
    if (values.empty()) return @{ @"p50Ms": @0, @"p95Ms": @0, @"p99Ms": @0, @"sampleCount": @0 };
    std::vector<double> sorted = values;
    std::sort(sorted.begin(), sorted.end());
    auto percentile = [&sorted](double p) {
        const double index = p * double(sorted.size() - 1);
        const size_t lo = static_cast<size_t>(index);
        const size_t hi = std::min(sorted.size() - 1, lo + 1);
        return sorted[lo] + (sorted[hi] - sorted[lo]) * (index - double(lo));
    };
    return @{ @"p50Ms": @(percentile(.50)), @"p95Ms": @(percentile(.95)),
              @"p99Ms": @(percentile(.99)), @"sampleCount": @(sorted.size()) };
}

@implementation FGPacer

- (instancetype)initWithLayer:(CAMetalLayer *)layer screenHz:(NSInteger)screenHz {
    self = [super init];
    if (!self) return nil;
    _layer = layer;
    _device = layer.device;
    _queue = [_device newCommandQueue];
    _state = new FGPacerState();
    _state->screenHz = screenHz;
    _configuredMinimum = 120;
    _configuredMaximum = 120;
    _configuredPreferred = 120;
    _realTexture = MakeSourceTexture(_device, 25, 90, 180);
    _generatedTexture = MakeSourceTexture(_device, 210, 70, 35);
    return self;
}

- (BOOL)available { return _state->available.load(std::memory_order_acquire); }
- (BOOL)reachedCallback { return _state->reachedCallback.load(std::memory_order_acquire); }

- (void)displayLoop {
    @autoreleasepool {
        if (!NSClassFromString(@"CAMetalDisplayLink")) {
            std::lock_guard<std::mutex> lock(_state->runLoopMutex);
            _state->ready = true;
            _state->readyCondition.notify_all();
            return;
        }
        CAMetalDisplayLink *link = [[CAMetalDisplayLink alloc] initWithMetalLayer:_layer];
        if (!link) {
            std::lock_guard<std::mutex> lock(_state->runLoopMutex);
            _state->ready = true;
            _state->readyCondition.notify_all();
            return;
        }
        link.delegate = self;
        link.preferredFrameRateRange = CAFrameRateRangeMake(_configuredMinimum, _configuredMaximum, _configuredPreferred);
        NSRunLoop *runLoop = [NSRunLoop currentRunLoop];
        [link addToRunLoop:runLoop forMode:NSDefaultRunLoopMode];
        {
            std::lock_guard<std::mutex> lock(_state->runLoopMutex);
            _state->displayRunLoop = (CFRunLoopRef)CFRetain(CFRunLoopGetCurrent());
            _state->available.store(true, std::memory_order_release);
            _state->ready = true;
            _state->readyCondition.notify_all();
        }
        while (!_state->stopRequested.load(std::memory_order_acquire)) {
            @autoreleasepool {
                [runLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.25]];
            }
        }
        link.paused = YES;
        [link invalidate];
        {
            std::lock_guard<std::mutex> lock(_state->runLoopMutex);
            if (_state->displayRunLoop) {
                CFRelease(_state->displayRunLoop);
                _state->displayRunLoop = nullptr;
            }
        }
    }
}

- (void)start {
    _state->startedAt = CACurrentMediaTime();
    _state->displayThread = std::thread([self] { [self displayLoop]; });
    std::unique_lock<std::mutex> lock(_state->runLoopMutex);
    FGPacerState *state = _state;
    state->readyCondition.wait_for(lock, std::chrono::seconds(3), [state] { return state->ready; });
}

- (void)stop {
    _state->stopRequested.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(_state->runLoopMutex);
        if (_state->displayRunLoop) CFRunLoopStop(_state->displayRunLoop);
    }
    if (_state->displayThread.joinable()) _state->displayThread.join();
    if (_state->stoppedAt == 0) _state->stoppedAt = CACurrentMediaTime();
    id<MTLCommandBuffer> drain = [_queue commandBuffer];
    [drain commit];
    [drain waitUntilCompleted];
}

- (void)metalDisplayLink:(CAMetalDisplayLink *)link needsUpdate:(CAMetalDisplayLinkUpdate *)update {
    (void)link;
    _state->reachedCallback.store(true, std::memory_order_release);
    const double started = CACurrentMediaTime();
    const double target = update.targetPresentationTimestamp;
    _state->callbackCount.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(_state->rowMutex);
        _state->callbackTargets.push_back(target);
    }
    // Both test textures already exist. Prepare one sample per eligible
    // display update so the fixture can measure the display's full cadence.
    const uint64_t sequence = _state->submitted.load(std::memory_order_relaxed) + 1;
    const bool generated = (sequence & 1) != 0;
    id<MTLTexture> source = generated ? _generatedTexture : _realTexture;
    id<CAMetalDrawable> drawable = update.drawable;
    if (!source || !drawable || !drawable.texture ||
        drawable.texture.width != kWidth || drawable.texture.height != kHeight) {
        _state->unavailableDrawableCount.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    id<MTLCommandBuffer> commandBuffer = [_queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    if (!blit) {
        _state->gpuErrors.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    [blit copyFromTexture:source sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(kWidth, kHeight, 1) toTexture:drawable.texture destinationSlice:0
          destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
    __weak FGPacer *weakSelf = self;
    [drawable addPresentedHandler:^(id<MTLDrawable> presentedDrawable) {
        FGPacer *strongSelf = weakSelf;
        if (!strongSelf) return;
        const double presented = presentedDrawable.presentedTime;
        std::lock_guard<std::mutex> lock(strongSelf->_state->rowMutex);
        strongSelf->_state->rows.push_back(PresentedRow{target, presented, sequence, generated});
    }];
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
        FGPacer *strongSelf = weakSelf;
        if (!strongSelf) return;
        FGPacerState *state = strongSelf->_state;
        if (buffer.status != MTLCommandBufferStatusCompleted || buffer.error) {
            state->gpuErrors.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        std::lock_guard<std::mutex> lock(state->rowMutex);
        const double start = buffer.GPUStartTime, end = buffer.GPUEndTime;
        if (std::isfinite(start) && std::isfinite(end) && start > 0 && end > start)
            state->gpuMs.push_back((end - start) * 1000);
        state->gpuCompleted.fetch_add(1, std::memory_order_release);
    }];
    _state->submitted.fetch_add(1, std::memory_order_relaxed);
    [commandBuffer commit];
    [drawable present];
    {
        std::lock_guard<std::mutex> lock(_state->rowMutex);
        _state->cpuEncodeMs.push_back((CACurrentMediaTime() - started) * 1000);
    }
}

- (NSDictionary *)report {
    std::vector<PresentedRow> rows;
    std::vector<double> callbackTargets, cpuEncodeMs, gpuMs;
    {
        std::lock_guard<std::mutex> lock(_state->rowMutex);
        rows = _state->rows;
        callbackTargets = _state->callbackTargets;
        cpuEncodeMs = _state->cpuEncodeMs;
        gpuMs = _state->gpuMs;
    }
    std::vector<double> positiveTimes;
    NSMutableArray *presentations = [NSMutableArray arrayWithCapacity:rows.size()];
    NSUInteger zeroPresented = 0;
    for (const PresentedRow &row : rows) {
        if (row.presentedTime > 0) positiveTimes.push_back(row.presentedTime);
        else ++zeroPresented;
        [presentations addObject:@{ @"targetPresentationTimestamp": @(row.targetPresentationTimestamp),
                                    @"presentedTime": @(row.presentedTime),
                                    @"sequence": @(row.sequence), @"mode": row.generated ? @"generated" : @"real" }];
    }
    std::sort(positiveTimes.begin(), positiveTimes.end());
    positiveTimes.erase(std::unique(positiveTimes.begin(), positiveTimes.end()), positiveTimes.end());
    std::vector<double> intervals;
    for (size_t i = 1; i < positiveTimes.size(); ++i) intervals.push_back((positiveTimes[i] - positiveTimes[i - 1]) * 1000.0);
    const double duration = positiveTimes.size() > 1 ? positiveTimes.back() - positiveTimes.front() : 0;
    const double fps = duration > 0 ? double(positiveTimes.size() - 1) / duration : 0;
    const double observationSeconds = _state->stoppedAt - _state->startedAt;
    const double wallRate = observationSeconds > 0 ? double(positiveTimes.size()) / observationSeconds : 0;
    std::vector<double> callbackIntervals;
    for (size_t i = 1; i < callbackTargets.size(); ++i) {
        if (callbackTargets[i] > callbackTargets[i - 1])
            callbackIntervals.push_back((callbackTargets[i] - callbackTargets[i - 1]) * 1000);
    }
    const auto submitted = _state->submitted.load();
    const auto gpuCompleted = _state->gpuCompleted.load(std::memory_order_acquire);
    const auto gpuErrors = _state->gpuErrors.load();
    NSMutableArray *reasons = [NSMutableArray array];
    if (!self.available) [reasons addObject:@"CAMetalDisplayLink unavailable or failed to initialize"];
    if (_state->screenHz < 120) [reasons addObject:@"UIScreen.maximumFramesPerSecond is below 120"];
    if (self.available && !self.reachedCallback) [reasons addObject:@"display link produced no callback"];
    if (fps < 115 || wallRate < 115) [reasons addObject:@"measured presentedTime rate is below the 115 FPS acceptance floor"];
    if (gpuErrors || gpuCompleted != submitted) [reasons addObject:@"one or more GPU submissions did not complete successfully"];
    if (gpuMs.size() != submitted) [reasons addObject:@"GPU timing does not cover every submitted command buffer"];
    NSDictionary *gpuExecution = Percentiles(gpuMs);
    if ([gpuExecution[@"p95Ms"] doubleValue] > 1000.0 / 120)
        [reasons addObject:@"GPU execution p95 exceeds one 120 Hz interval"];
    return @{ @"schema": @"ufr.fg-displaylink-pacer.v2", @"durationSeconds": @(observationSeconds),
              @"scope": @"Two prebuilt GPU textures; no real frame interpolation or game loop",
              @"window": @{ @"drawableWidth": @(kWidth), @"drawableHeight": @(kHeight), @"pixelFormat": @"BGRA8Unorm" },
              @"displayLink": @{ @"available": @(self.available), @"reachedCallback": @(self.reachedCallback),
                                  @"preferredMinimum": @(_configuredMinimum), @"preferredMaximum": @(_configuredMaximum),
                                  @"preferredPreferred": @(_configuredPreferred), @"screenMaximumFramesPerSecond": @(_state->screenHz) },
              @"submitted": @(submitted), @"gpuCompleted": @(gpuCompleted), @"gpuErrors": @(gpuErrors),
              @"uniquePositivePresentedTimes": @(positiveTimes.size()), @"presentFPSOverRun": @(wallRate),
              @"callbackTargetInterval": Percentiles(callbackIntervals),
              @"cpuEncode": Percentiles(cpuEncodeMs), @"gpuExecution": gpuExecution,
              @"missingGPUSamples": @(gpuCompleted - std::min<uint64_t>(gpuCompleted,gpuMs.size())),
              @"callbacks": @(_state->callbackCount.load()), @"presentedDrawableRows": @(rows.size()),
              @"presentFPS": @(fps), @"zeroPresentedTimeCount": @(zeroPresented),
              @"unavailableDrawableCount": @(_state->unavailableDrawableCount.load()), @"presentedInterval": Percentiles(intervals),
              @"presentations": presentations, @"reasons": reasons, @"status": reasons.count ? @"not-120hz-verified" : @"120hz-presented" };
}

- (void)dealloc { delete _state; }
@end

@interface FGPacerSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@property(nonatomic, strong) FGPacer *pacer;
@property(nonatomic, copy) NSString *outputPath;
@property(nonatomic) NSTimeInterval duration;
@end

@implementation FGPacerSceneDelegate
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)connectionOptions {
    (void)session; (void)connectionOptions;
    if (![scene isKindOfClass:[UIWindowScene class]]) return;
    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    if (arguments.count < 2) return;
    self.outputPath = arguments[1];
    self.duration = arguments.count > 2 ? std::max(1.0, arguments[2].doubleValue) : 10.0;
    UIWindowScene *windowScene = (UIWindowScene *)scene;
    UIScreen *screen = windowScene.screen ?: UIScreen.mainScreen;
    self.window = [[UIWindow alloc] initWithWindowScene:windowScene];
    self.window.frame = screen.bounds;
    FGPacerView *view = [[FGPacerView alloc] initWithFrame:self.window.bounds];
    view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    self.window.rootViewController = [[UIViewController alloc] init];
    self.window.rootViewController.view = view;
    [self.window makeKeyAndVisible];
    CAMetalLayer *layer = (CAMetalLayer *)view.layer;
    layer.device = MTLCreateSystemDefaultDevice();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = NO;
    layer.drawableSize = CGSizeMake(kWidth, kHeight);
    layer.maximumDrawableCount = 3;
    self.pacer = [[FGPacer alloc] initWithLayer:layer screenHz:screen.maximumFramesPerSecond];
    [self.pacer start];
    [NSTimer scheduledTimerWithTimeInterval:self.duration target:self selector:@selector(finish:) userInfo:nil repeats:NO];
}
- (void)sceneDidDisconnect:(UIScene *)scene { (void)scene; [self.pacer stop]; }
- (void)finish:(NSTimer *)timer {
    (void)timer;
    [self.pacer stop];
    NSDictionary *report = [self.pacer report];
    NSError *error = nil;
    NSData *json = [NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
    BOOL wrote = json && [json writeToFile:self.outputPath options:NSDataWritingAtomic error:&error];
    if (!wrote) fprintf(stderr, "pacer report write failed: %s\n", error.localizedDescription.UTF8String);
    fprintf(stderr, "pacer report: %s\n", report.description.UTF8String);
    exit(wrote ? 0 : 1);
}
@end

@interface FGPacerAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation FGPacerAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    (void)application; (void)options;
    return YES;
}
- (UISceneConfiguration *)application:(UIApplication *)application
    configurationForConnectingSceneSession:(UISceneSession *)connectingSceneSession
    options:(UISceneConnectionOptions *)options {
    (void)application; (void)options;
    UISceneConfiguration *configuration = [[UISceneConfiguration alloc]
        initWithName:@"Default Configuration" sessionRole:connectingSceneSession.role];
    configuration.delegateClass = [FGPacerSceneDelegate class];
    return configuration;
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 2) {
            fprintf(stderr, "usage: fg-displaylink-pacer-fixture REPORT.json [duration-seconds]\n");
            return 2;
        }
        fprintf(stderr, "mainBundle=%s bundleIdentifier=%s\n", NSBundle.mainBundle.bundlePath.UTF8String ?: "",
                NSBundle.mainBundle.bundleIdentifier.UTF8String ?: "(nil)");
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([FGPacerAppDelegate class]));
    }
}
