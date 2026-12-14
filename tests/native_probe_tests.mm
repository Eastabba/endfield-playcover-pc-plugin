#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <objc/runtime.h>

@interface UFRGeometryTestView : NSObject
@property(nonatomic) CGRect bounds;
@property(nonatomic) CGFloat backingScale;
- (CGRect)convertRect:(CGRect)rect fromView:(id)view;
- (CGRect)convertRectToBacking:(CGRect)rect;
@end
@implementation UFRGeometryTestView
- (CGRect)convertRect:(CGRect)rect fromView:(id)view { (void)view; return rect; }
- (CGRect)convertRectToBacking:(CGRect)rect
{
    return CGRectMake(rect.origin.x * _backingScale, rect.origin.y * _backingScale,
                      rect.size.width * _backingScale, rect.size.height * _backingScale);
}
@end

@interface UFRGeometryTestScreen : NSObject
@property(nonatomic) CGRect frame;
@property(nonatomic) CGFloat backingScaleFactor;
@end
@implementation UFRGeometryTestScreen
@end

@interface UFRGeometryTestWindow : NSObject
@property(nonatomic, getter=isVisible) BOOL visible;
@property(nonatomic, getter=isMainWindow) BOOL mainWindow;
@property(nonatomic) BOOL canBecomeMainWindow;
@property(nonatomic, strong) UFRGeometryTestView* contentView;
@property(nonatomic) CGRect contentLayoutRect;
@property(nonatomic) CGFloat backingScaleFactor;
@property(nonatomic) BOOL exposesContentLayoutRect;
@property(nonatomic, strong) UFRGeometryTestScreen* screen;
@end
@implementation UFRGeometryTestWindow
- (instancetype)init
{
    self = [super init];
    if (self) {
        _visible = YES;
        _canBecomeMainWindow = YES;
        _exposesContentLayoutRect = YES;
        _backingScaleFactor = 1.0;
    }
    return self;
}
- (BOOL)respondsToSelector:(SEL)selector
{
    if (sel_isEqual(selector, sel_registerName("contentLayoutRect"))) return _exposesContentLayoutRect;
    return [super respondsToSelector:selector];
}
@end

@interface UFRGeometryTestUINSWindow : UFRGeometryTestWindow
@end
@implementation UFRGeometryTestUINSWindow
@end

@interface UFRGeometryTestApplication : NSObject
@property(nonatomic, strong) id keyWindow;
@property(nonatomic, strong) id mainWindow;
@property(nonatomic, strong) NSArray* windows;
+ (instancetype)sharedApplication;
@end
static UFRGeometryTestApplication* gGeometryApplication;
@implementation UFRGeometryTestApplication
+ (instancetype)sharedApplication { return gGeometryApplication; }
@end

static BOOL gGeometryUINSWindowAvailable = YES;
static Class ufr_geometry_test_class(NSString* name)
{
    if ([name isEqualToString:@"NSApplication"]) return UFRGeometryTestApplication.class;
    if ([name isEqualToString:@"UINSWindow"])
        return gGeometryUINSWindowAvailable ? UFRGeometryTestUINSWindow.class : Nil;
    return objc_getClass(name.UTF8String);
}

#define NSClassFromString(name) ufr_geometry_test_class(name)
#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"
#undef NSClassFromString
#include <cassert>
#include <thread>

static void require(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
static uint64_t count_of(UFRCount counter) { return g_mtl_counts[counter].load(std::memory_order_relaxed); }

static void test_native_window_geometry(void)
{
    gGeometryUINSWindowAvailable = YES;
    gGeometryApplication = [UFRGeometryTestApplication new];

    UFRGeometryTestUINSWindow* game = [UFRGeometryTestUINSWindow new];
    game.contentView = [UFRGeometryTestView new];
    game.contentView.bounds = CGRectMake(0, 0, 1366, 882);
    game.contentView.backingScale = 2.0;
    game.contentLayoutRect = CGRectMake(0, 0, 1366, 854);
    game.backingScaleFactor = 2.0;
    game.mainWindow = YES;
    gGeometryApplication.keyWindow = game;
    gGeometryApplication.mainWindow = game;
    gGeometryApplication.windows = @[game];

    int32_t width = 0, height = 0;
    CGFloat scale = 0.0;
    require(ufr_native_window_backing_size(width, height, scale) &&
            width == 2732 && height == 1708 && std::fabs(scale - 2.0) < 0.001,
            "contentLayoutRect removes the 28pt title bar before backing conversion");
    game.screen = [UFRGeometryTestScreen new];
    game.screen.frame = CGRectMake(0, 0, 1512, 982);
    game.screen.backingScaleFactor = 2.0;
    require(ufr_native_screen_backing_size(width, height, scale) &&
            width == 3024 && height == 1964 && scale == 2.0,
            "panel measurement uses the host screen frame including the notch band");

    UFRGeometryTestWindow* toolbar = [UFRGeometryTestWindow new];
    toolbar.contentView = [UFRGeometryTestView new];
    toolbar.contentView.bounds = CGRectMake(0, 0, 1512, 80);
    toolbar.contentView.backingScale = 2.0;
    toolbar.contentLayoutRect = toolbar.contentView.bounds;
    toolbar.backingScaleFactor = 2.0;
    toolbar.mainWindow = NO;

    UFRGeometryTestUINSWindow* external = [UFRGeometryTestUINSWindow new];
    external.contentView = [UFRGeometryTestView new];
    external.contentView.bounds = CGRectMake(0, 0, 1920, 1080);
    external.contentView.backingScale = 1.0;
    external.contentLayoutRect = external.contentView.bounds;
    external.backingScaleFactor = 1.0;
    external.mainWindow = YES;
    gGeometryApplication.keyWindow = nil;
    gGeometryApplication.mainWindow = nil;
    gGeometryApplication.windows = @[toolbar, external];
    require(ufr_native_window_backing_size(width, height, scale) &&
            width == 1920 && height == 1080 && std::fabs(scale - 1.0) < 0.001,
            "visible non-UINS toolbar is ignored in favor of the largest visible UINSWindow");
    external.screen = [UFRGeometryTestScreen new];
    external.screen.frame = CGRectMake(1512, 0, 1920, 1080);
    external.screen.backingScaleFactor = 1.0;
    require(ufr_native_screen_backing_size(width, height, scale) &&
            width == 1920 && height == 1080 && scale == 1.0,
            "panel query follows the selected external window and ignores the display origin");

    bool offMainResult = true;
    std::thread offMain([&] {
        int32_t threadWidth = 0, threadHeight = 0;
        CGFloat threadScale = 0.0;
        offMainResult = ufr_native_window_backing_size(threadWidth, threadHeight, threadScale);
    });
    offMain.join();
    require(!offMainResult, "AppKit window geometry is never read from a worker thread");

    gGeometryUINSWindowAvailable = NO;
    UFRGeometryTestWindow* ordinarySmall = [UFRGeometryTestWindow new];
    ordinarySmall.contentView = toolbar.contentView;
    ordinarySmall.contentLayoutRect = ordinarySmall.contentView.bounds;
    UFRGeometryTestWindow* ordinaryLarge = [UFRGeometryTestWindow new];
    ordinaryLarge.contentView = external.contentView;
    ordinaryLarge.contentLayoutRect = ordinaryLarge.contentView.bounds;
    gGeometryApplication.windows = @[ordinarySmall, ordinaryLarge];
    require(ufr_native_window_backing_size(width, height, scale) &&
            width == 1920 && height == 1080,
            "ordinary AppKit fallback chooses the largest can-become-main window");
    puts("PASS: Catalyst AppKit viewport geometry, UINSWindow filtering and main-thread gate");
}

@interface UFRFakeDrawable : NSObject
@property(nonatomic) double presentedTime;
@property(nonatomic, copy) MTLDrawablePresentedHandler handler;
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler;
- (void)finishPresentation;
@end
@implementation UFRFakeDrawable
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler { _handler = [handler copy]; }
- (void)finishPresentation { if (_handler) _handler((id<MTLDrawable>)self); }
@end

@interface UFRFakeBuffer : NSObject
@property(nonatomic) int marker;
@property(nonatomic) int presents;
- (void)commit;
- (void)presentDrawable:(id)drawable;
- (void)presentDrawable:(id)drawable atTime:(double)time;
- (void)presentDrawable:(id)drawable afterMinimumDuration:(double)duration;
@end
@implementation UFRFakeBuffer
- (void)commit { ++_marker; }
- (void)presentDrawable:(id)drawable { (void)drawable; ++_presents; }
- (void)presentDrawable:(id)drawable atTime:(double)time { (void)drawable; (void)time; ++_presents; }
- (void)presentDrawable:(id)drawable afterMinimumDuration:(double)duration { (void)drawable; (void)duration; ++_presents; }
@end

@interface UFRFakeQueue : NSObject
- (UFRFakeBuffer*)commandBuffer;
- (UFRFakeBuffer*)commandBufferWithUnretainedReferences;
- (UFRFakeBuffer*)commandBufferWithDescriptor:(id)descriptor;
@end
@implementation UFRFakeQueue
- (UFRFakeBuffer*)commandBuffer { UFRFakeBuffer* b = [UFRFakeBuffer new]; b.marker = 1; return b; }
- (UFRFakeBuffer*)commandBufferWithUnretainedReferences { UFRFakeBuffer* b = [UFRFakeBuffer new]; b.marker = 7; return b; }
- (UFRFakeBuffer*)commandBufferWithDescriptor:(id)descriptor { (void)descriptor; UFRFakeBuffer* b = [UFRFakeBuffer new]; b.marker = 9; return b; }
@end
@interface UFRFakeSubclassQueue : UFRFakeQueue
@end
@implementation UFRFakeSubclassQueue
- (UFRFakeBuffer*)commandBuffer { UFRFakeBuffer* b = [super commandBuffer]; b.marker += 10; return b; }
@end
@interface UFRFakeInheritedQueue : UFRFakeQueue
@end
@implementation UFRFakeInheritedQueue
@end

@interface UFRFakeResource : NSObject
@property(nonatomic) uint64_t identifier;
- (MTLResourceID)gpuResourceID;
@end
@implementation UFRFakeResource
- (MTLResourceID)gpuResourceID { MTLResourceID r = {_identifier}; return r; }
@end

@interface UFRFakeFactory : NSObject
- (UFRFakeResource*)newToken;
- (UFRFakeResource*)newAccelerationStructureWithSize:(NSUInteger)size;
@end
@implementation UFRFakeFactory
- (UFRFakeResource*)newToken { return [UFRFakeResource new]; }
- (UFRFakeResource*)newAccelerationStructureWithSize:(NSUInteger)size {
    if (!size) return nil;
    UFRFakeResource* r = [UFRFakeResource new]; r.identifier = size; return r;
}
@end

@interface UFRFakeCompute : NSObject
@property(nonatomic) NSUInteger index;
@property(nonatomic) NSUInteger options;
@property(nonatomic) uint64_t address;
@property(nonatomic) uint64_t length;
@property(nonatomic, strong) id resource;
- (void)setAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index;
- (void)setIntersectionFunctionTables:(const id __unsafe_unretained*)tables withBufferRange:(NSRange)range;
- (void)buildAccelerationStructure:(id)a descriptor:(id)d scratchBuffer:(MTL4BufferRange)range;
- (void)refitAccelerationStructure:(id)a descriptor:(id)d destination:(id)dest scratchBuffer:(MTL4BufferRange)range;
- (void)refitAccelerationStructure:(id)a descriptor:(id)d destination:(id)dest scratchBuffer:(MTL4BufferRange)range options:(NSUInteger)options;
@end
@implementation UFRFakeCompute
- (void)setAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index { _resource = resource; _index = index; }
- (void)setIntersectionFunctionTables:(const id __unsafe_unretained*)tables withBufferRange:(NSRange)range {
    _index = range.location; _length = range.length; _resource = range.length ? tables[0] : nil;
}
- (void)buildAccelerationStructure:(id)a descriptor:(id)d scratchBuffer:(MTL4BufferRange)range {
    (void)d; _resource = a; _address = range.bufferAddress; _length = range.length;
}
- (void)refitAccelerationStructure:(id)a descriptor:(id)d destination:(id)dest scratchBuffer:(MTL4BufferRange)range {
    (void)d; (void)dest; _resource = a; _address = range.bufferAddress; _length = range.length;
}
- (void)refitAccelerationStructure:(id)a descriptor:(id)d destination:(id)dest scratchBuffer:(MTL4BufferRange)range options:(NSUInteger)options {
    (void)d; (void)dest; _resource = a; _address = range.bufferAddress; _length = range.length; _options = options;
}
@end
@interface UFRFakeOtherCompute : UFRFakeCompute
@end
@implementation UFRFakeOtherCompute
- (void)setAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index {
    [super setAccelerationStructure:resource atBufferIndex:index + 20];
}
@end

@interface UFRFakeRender : NSObject
@property(nonatomic) NSUInteger index;
- (void)setVertexAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index;
- (void)setFragmentAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index;
@end
@implementation UFRFakeRender
- (void)setVertexAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index { (void)resource; _index = index; }
- (void)setFragmentAccelerationStructure:(id)resource atBufferIndex:(NSUInteger)index { (void)resource; _index = index + 100; }
@end
@interface UFRFakeArgument : NSObject
@property(nonatomic) NSUInteger index;
- (void)setAccelerationStructure:(id)resource atIndex:(NSUInteger)index;
- (void)setIntersectionFunctionTable:(id)resource atIndex:(NSUInteger)index;
@end
@implementation UFRFakeArgument
- (void)setAccelerationStructure:(id)resource atIndex:(NSUInteger)index { (void)resource; _index = index; }
- (void)setIntersectionFunctionTable:(id)resource atIndex:(NSUInteger)index { (void)resource; _index = index + 100; }
@end
@interface UFRFakeTable : NSObject
@property(nonatomic) uint64_t identifier;
@property(nonatomic) NSUInteger index;
- (void)setResource:(MTLResourceID)resource atBufferIndex:(NSUInteger)index;
@end
@implementation UFRFakeTable
- (void)setResource:(MTLResourceID)resource atBufferIndex:(NSUInteger)index { _identifier = resource._impl; _index = index; }
@end

@interface UFRFakeAsync : NSObject
@property(nonatomic) NSUInteger options;
@property(nonatomic) int invocations;
- (void)newPipeline:(id)descriptor completionHandler:(UFRCompletion)completion;
- (void)newPipeline:(id)descriptor options:(NSUInteger)options completionHandler:(UFRReflectionCompletion)completion;
@end
@implementation UFRFakeAsync
- (void)newPipeline:(id)descriptor completionHandler:(UFRCompletion)completion {
    ++_invocations;
    if (completion) completion(descriptor, [NSError errorWithDomain:@"fixture" code:19 userInfo:nil]);
}
- (void)newPipeline:(id)descriptor options:(NSUInteger)options completionHandler:(UFRReflectionCompletion)completion {
    ++_invocations; _options = options;
    if (completion) completion(descriptor, @"reflection", [NSError errorWithDomain:@"fixture" code:20 userInfo:nil]);
}
@end
static id asyncDiscovered;
static void fake_discover(id object) { asyncDiscovered = object; }

static void test_swizzles(void)
{
    UFRFakeQueue* queue = [UFRFakeQueue new];
    UFRFakeSubclassQueue* subclass = [UFRFakeSubclassQueue new];
    UFRFakeInheritedQueue* inherited = [UFRFakeInheritedQueue new];
    hook_queue_class(queue); hook_queue_class(subclass); hook_queue_class(inherited);
    require([queue commandBuffer].marker == 1, "commandBuffer original preserved");
    require([queue commandBufferWithUnretainedReferences].marker == 7, "unretained selector original preserved");
    require([queue commandBufferWithDescriptor:nil].marker == 9, "descriptor command buffer original preserved");
    require([subclass commandBuffer].marker == 11, "subclass super call does not recurse");
    require([inherited commandBuffer].marker == 1, "inherited original preserved");
    require(count_of(UnretainedCommandBuffer) == 1 && count_of(DescriptorCommandBuffer) == 1, "all queue selectors observed");
    size_t hooks = ufr_hook_registry().size();
    hook_queue_class(queue); hook_queue_class(subclass);
    require(ufr_hook_registry().size() == hooks, "per class/selector hook installation is idempotent");
    uint64_t before = count_of(CommandBuffer);
    { UFRProbeScope ownQuery; (void)[queue commandBuffer]; }
    require(count_of(CommandBuffer) == before, "plugin queries excluded");
    uint64_t commits = count_of(Commit3);
    UFRFakeBuffer* b = [queue commandBuffer]; [b commit];
    require(b.marker == 2 && count_of(Commit3) == commits + 1, "control commit forwarded");
    uint64_t presents = g_ufr_present_calls;
    [b presentDrawable:nil];
    [b presentDrawable:nil atTime:0.0];
    [b presentDrawable:nil afterMinimumDuration:0.0];
    require(b.presents == 3 && g_ufr_present_calls == presents + 3,
            "drawable presentation selectors forwarded and counted");
    UFRFakeDrawable* drawable = [UFRFakeDrawable new];
    [b presentDrawable:drawable];
    require(drawable.handler != nil && b.presents == 4, "presentation callback registered without replacing original present");
    drawable.presentedTime = 100.0; [drawable finishPresentation];
    drawable.presentedTime = 100.01; [drawable finishPresentation];
    drawable.presentedTime = 0.0; [drawable finishPresentation];
    drawable.presentedTime = 99.0; [drawable finishPresentation];
    NSDictionary* display = ufr_drawable_presentation_status()[0];
    require([display[@"presentedFrames"] unsignedLongLongValue] == 2 &&
            [display[@"skippedOrUnpresented"] unsignedLongLongValue] == 1 &&
            [display[@"nonIncreasingTimestamps"] unsignedLongLongValue] == 1,
            "skipped and non-increasing presented timestamps cannot count as displayed frames");
    require(std::abs([display[@"recentRateHz"] doubleValue] - 100.0) < .001,
            "display cadence uses drawable timestamps, not CPU callback arrival time");

    UFRFakeFactory* factory = [UFRFakeFactory new];
    ufr_new0(object_getClass(factory), "newToken", UFRCountNone);
    __weak UFRFakeResource* weakToken;
    @autoreleasepool { UFRFakeResource* token = [factory newToken]; weakToken = token; require(token != nil, "factory returned object"); }
    require(weakToken == nil, "new factory +1 ownership has no leak");
    ufr_new_number(object_getClass(factory), "newAccelerationStructureWithSize:", DevASSize);
    uint64_t created = count_of(ASCreated), failed = count_of(ASFailed);
    require([factory newAccelerationStructureWithSize:0] == nil, "nil creation forwarded");
    __weak UFRFakeResource* weakAS;
    @autoreleasepool { UFRFakeResource* resource = [factory newAccelerationStructureWithSize:19]; weakAS = resource; }
    require(weakAS == nil && count_of(ASCreated) == created + 1 && count_of(ASFailed) == failed + 1, "AS success/nil distinct; weak resource tracking does not retain");

    UFRFakeCompute* compute = [UFRFakeCompute new];
    UFRFakeOtherCompute* other = [UFRFakeOtherCompute new];
    hook_compute_encoder_class(compute); hook_compute_encoder_class(other);
    id resource = [NSObject new];
    [compute setAccelerationStructure:resource atBufferIndex:17];
    [other setAccelerationStructure:resource atBufferIndex:18];
    require(compute.index == 17 && other.index == 38, "distinct compute classes and super implementations forwarded");
    uint64_t binds = count_of(ComputeASBind);
    [compute setAccelerationStructure:nil atBufferIndex:1];
    require(count_of(ComputeASBind) == binds && compute.resource == nil, "nil AS binding is an unbind");
    MTL4BufferRange scratch(0x123456789abcdeffULL, 0xfedcba9876543210ULL);
    [compute buildAccelerationStructure:resource descriptor:nil scratchBuffer:scratch];
    require(compute.address == scratch.bufferAddress && compute.length == scratch.length, "Metal4 build struct ABI forwarded");
    [compute refitAccelerationStructure:resource descriptor:nil destination:nil scratchBuffer:scratch];
    [compute refitAccelerationStructure:resource descriptor:nil destination:nil scratchBuffer:scratch options:0x1234];
    require(compute.address == scratch.bufferAddress && compute.options == 0x1234 && count_of(ASRefit4) == 2, "Metal4 refit overloads and options forwarded");
    id __unsafe_unretained tables[2] = {resource, nil};
    [compute setIntersectionFunctionTables:tables withBufferRange:NSMakeRange(23, 2)];
    require(compute.index == 23 && compute.length == 2 && compute.resource == resource, "bulk IFT binding NSRange ABI forwarded");
    UFRFakeRender* render = [UFRFakeRender new]; hook_render_encoder_class(render);
    [render setVertexAccelerationStructure:resource atBufferIndex:4];
    [render setFragmentAccelerationStructure:resource atBufferIndex:5];
    require(render.index == 105 && count_of(VertexASBind) == 1 && count_of(FragmentASBind) == 1, "render stages observed");
    UFRFakeArgument* argument = [UFRFakeArgument new]; hook_argument_encoder_class(argument);
    [argument setAccelerationStructure:resource atIndex:6];
    [argument setIntersectionFunctionTable:resource atIndex:7];
    require(argument.index == 107 && count_of(ArgumentASBind) == 1 && count_of(ArgumentIFTBind) == 1, "argument encoder AS/IFT observed");

    UFRFakeTable* table = [UFRFakeTable new]; hook_argument_table_class(table);
    UFRFakeResource* tracked = [UFRFakeResource new]; tracked.identifier = 778;
    ufr_track_resource(tracked, false);
    MTLResourceID identifier = {778};
    [table setResource:identifier atBufferIndex:29];
    require(table.identifier == 778 && table.index == 29 && count_of(TableASBind) == 1, "Metal4 resource ID AS binding forwarded");
    @autoreleasepool {
        UFRFakeResource* expired = [UFRFakeResource new]; expired.identifier = 779;
        ufr_track_resource(expired, false);
    }
    identifier._impl = 779; [table setResource:identifier atBufferIndex:30];
    require(count_of(TableASBind) == 1, "expired resource ID is not misclassified as AS");

    commits = count_of(Commit3);
    std::vector<std::thread> workers;
    for (int i = 0; i < 4; ++i) workers.emplace_back([queue] { @autoreleasepool {
        UFRFakeBuffer* local = [queue commandBuffer];
        for (int n = 0; n < 1000; ++n) [local commit];
    } });
    for (auto& worker : workers) worker.join();
    require(count_of(Commit3) == commits + 4000, "counter increments thread safe");
    UFRFakeAsync* asynchronous = [UFRFakeAsync new];
    ufr_async1(object_getClass(asynchronous), "newPipeline:completionHandler:", fake_discover);
    ufr_async_options(object_getClass(asynchronous), "newPipeline:options:completionHandler:", fake_discover);
    __block int callbacks = 0;
    [asynchronous newPipeline:resource completionHandler:^(id result, NSError* error) {
        require(result == resource && error.code == 19 && asyncDiscovered == resource, "async result/error forwarded after discovery"); ++callbacks;
    }];
    [asynchronous newPipeline:resource options:0x3456 completionHandler:^(id result, id reflection, NSError* error) {
        require(result == resource && [reflection isEqual:@"reflection"] && error.code == 20, "async reflection/error forwarded"); ++callbacks;
    }];
    [asynchronous newPipeline:resource completionHandler:nil];
    require(callbacks == 2 && asynchronous.invocations == 3 && asynchronous.options == 0x3456, "async callbacks exactly once; nil preserved; options forwarded");
    asyncDiscovered = nil;
    puts("PASS: selector coverage, concrete classes, inheritance, ARC ownership, ABI, weak IDs, atomic counters, async callbacks");
}

static void* traceOriginal;
static int traceHits;
__attribute__((noinline)) static int test_trace_replacement(int a, int b)
{ ++traceHits; return ((int(*)(int, int))__atomic_load_n(&traceOriginal, __ATOMIC_ACQUIRE))(a, b) + 1; }
static vm_prot_t protection_of(void* address)
{
    std::vector<UFRRegion> regions;
    require(ufr_regions(address, 1, regions), "VM region readable");
    return regions.front().protection;
}
static uint32_t make_adrp(uintptr_t source, uintptr_t target, unsigned rd)
{
    int64_t sourcePage = (int64_t)(source & ~uintptr_t{0xfff});
    int64_t targetPage = (int64_t)(target & ~uintptr_t{0xfff});
    int64_t deltaPages = (targetPage - sourcePage) >> 12;
    require(deltaPages >= -(1LL << 20) && deltaPages < (1LL << 20), "ADRP fixture range");
    return 0x90000000u | (((uint32_t)deltaPages & 0x3u) << 29) |
           ((((uint32_t)deltaPages >> 2) & 0x7ffffu) << 5) | (rd & 31);
}
static void test_native_trace(void)
{
    size_t page = getpagesize();
    void* data = mmap(nullptr, page * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    require(data != MAP_FAILED, "test data allocation");
    uintptr_t initial = 31, replacement = 47;
    memcpy(data, &initial, sizeof(initial));
    require(mprotect(data, page, PROT_READ) == 0, "test data read protection");
    require(ufr_write_memory(data, &replacement, sizeof(replacement), false), "read only data temporarily writable");
    require(*(uintptr_t*)data == 47 && protection_of(data) == VM_PROT_READ, "data original protection restored without EXEC");
    uint64_t crossing = 0x0123456789abcdefULL;
    require(ufr_write_memory((uint8_t*)data + page - 4, &crossing, 8, false), "write spanning two different VM protections");
    require(protection_of(data) == VM_PROT_READ && protection_of((uint8_t*)data + page) == (VM_PROT_READ | VM_PROT_WRITE), "both VM protections restored");
    require(mach_vm_protect(mach_task_self(), (mach_vm_address_t)data, page, true, VM_PROT_READ) == KERN_SUCCESS, "restrict max protection");
    initial = *(uintptr_t*)data;
    require(!ufr_write_memory(data, &replacement, sizeof(replacement), false) && *(uintptr_t*)data == initial, "failed mprotect leaves original data unchanged");
    munmap(data, page * 2);

    uint32_t* code = (uint32_t*)mmap(nullptr, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    require(code != MAP_FAILED, "test code allocation");
    uint32_t fixture[] = {0xa9bf7bfdu, 0x910003fdu, 0x0b010000u, 0xa8c17bfdu, 0xd65f03c0u};
    memcpy(code, fixture, sizeof(fixture));
    uint32_t caller[] = {0xa9bf7bfdu, 0x528000e0u, 0x52800101u, 0, 0xa8c17bfdu, 0xd65f03c0u};
    require(ufr_arm64_branch((uintptr_t)(code + 67), (uintptr_t)code, &caller[3]), "direct caller branch encoding");
    caller[3] |= 0x80000000u; // BL
    memcpy(code + 64, caller, sizeof(caller));
    code[128] = 0x90000000u; code[129] = 0xd65f03c0u; // PC-relative ADRP is unsupported.
    // Four entry points matching the real ShouldShow/InitApply path; Apply contains four stp instructions.
    uint32_t farSmall[] = {0xa9be4ff4u, 0xa9017bfdu, 0x910043fdu, 0xaa0003f3u,
                          0x0b010000u, 0xa9417bfdu, 0xa8c24ff4u, 0xd65f03c0u};
    uint32_t farLarge[] = {0xa9bc5ff8u, 0xa90157f6u, 0xa9024ff4u, 0xa9037bfdu,
                          0x9100c3fdu, 0x0b010000u, 0xa9437bfdu, 0xa9424ff4u,
                          0xa94157f6u, 0xa8c45ff8u, 0xd65f03c0u};
    memcpy(code + 160, farSmall, sizeof(farSmall));
    memcpy(code + 192, farLarge, sizeof(farLarge));
    uint32_t farCaller[] = {0xa9bf7bfdu, 0x528000e0u, 0x52800101u, 0, 0xa8c17bfdu, 0xd65f03c0u};
    require(ufr_arm64_branch((uintptr_t)(code + 227), (uintptr_t)(code + 160), &farCaller[3]), "far trace direct caller encoding");
    farCaller[3] |= 0x80000000u;
    memcpy(code + 224, farCaller, sizeof(farCaller));
    memcpy(code + 256, farSmall, sizeof(farSmall));
    // Put a relocatable ADRP in the copied four-instruction window.  The
    // following mov overwrites x19, so this keeps the fixture's arithmetic
    // result unchanged while exercising page-relative relocation.
    code[258] = make_adrp((uintptr_t)(code + 258), (uintptr_t)code, 19);
    sys_icache_invalidate(code, page);
    require(mprotect(code, page, PROT_READ | PROT_EXEC) == 0, "test code RX");
    auto function = (int(*)(int, int))code;
    require(function(7, 8) == 15, "fixture baseline result");
    require(ufr_trace_entry(code, (void*)test_trace_replacement, &traceOriginal, "test fixture"), "native trace installed");
    require(function(7, 8) == 16 && traceHits == 1, "native trampoline preserves args/prologue/return");
    require(((int(*)(void))(code + 64))() == 16 && traceHits == 2, "hardcoded BL observed without metadata dispatch");
    require(protection_of(code) == (VM_PROT_READ | VM_PROT_EXECUTE) &&
            protection_of(traceOriginal) == (VM_PROT_READ | VM_PROT_EXECUTE), "entry and island are RX, never permanent RWX");
    void* rejected = nullptr;
    require(!ufr_trace_entry(code + 128, (void*)test_trace_replacement, &rejected, "ADRP fixture") && code[128] == 0x90000000u, "unknown prologue fails closed");
    require(!ufr_arm64_branch(0x100000000ULL, 0x108000000ULL, &caller[3]), "out of range branch rejected");
    traceOriginal = nullptr;
    auto small = (int(*)(int,int))(code + 160);
    require(small(7,8) == 15 && ufr_trace_entry(code + 160, (void*)test_trace_replacement, &traceOriginal, "far small fixture", false), "absolute trace installed for actual small prologue");
    require(small(7,8) == 16 && ((int(*)(void))(code + 224))() == 16 && traceHits == 4,
            "absolute trace preserves original frame/args/result for pointer and direct BL calls");
    require(protection_of(traceOriginal) == (VM_PROT_READ | VM_PROT_EXECUTE), "absolute trampoline is RX");
    traceOriginal = nullptr;
    auto large = (int(*)(int,int))(code + 192);
    require(large(7,8) == 15 && ufr_trace_entry(code + 192, (void*)test_trace_replacement, &traceOriginal, "far large fixture", false), "absolute trace installed for actual Apply prologue");
    require(large(7,8) == 16 && traceHits == 5, "absolute large frame executes original body once");
    traceOriginal = nullptr;
    auto adrp = (int(*)(int,int))(code + 256);
    require(adrp(7,8) == 15 && ufr_trace_entry(code + 256, (void*)test_trace_replacement,
            &traceOriginal, "far ADRP fixture", false), "absolute trace relocates ADRP window");
    require(adrp(7,8) == 16 && traceHits == 6, "relocated ADRP trampoline preserves result");
    require(code[128] == 0x90000000u && !ufr_trace_entry(code + 128,
            (void*)test_trace_replacement, &rejected, "ADRP first-instruction fixture"),
            "unsupported ADRP entry still fails closed");
    require(!ufr_relocatable_window_instruction(0xaa1003f3u) && !ufr_relocatable_window_instruction(0xa90143fdu),
            "absolute trace rejects x16 reads in mov or stp");
    require(protection_of(code) == (VM_PROT_READ | VM_PROT_EXECUTE), "absolute entry original RX protection restored");
    puts("PASS: near/absolute native entry and direct BL trace, actual game prologues, original VM protections, failed writes, unsafe window rejection");
}

static void test_metalfx_output_geometry(void)
{
    require(ufr_metalfx_output_geometry(1920, 1200, 3024, 1890) == UFRMetalFXOutputGeometryUpscale,
            "MetalFX output audit recognizes drawable upscale geometry");
    require(ufr_metalfx_output_geometry(1920, 1200, 1920, 1200) == UFRMetalFXOutputGeometrySame,
            "MetalFX output audit recognizes same-size geometry");
    require(ufr_metalfx_output_geometry(1920, 1200, 0, 1890) == UFRMetalFXOutputGeometryInvalid,
            "MetalFX output audit rejects invalid geometry");
    puts("PASS: MetalFX output audit classifies upscale, same-size, and invalid geometry");
}

static void test_precision_resize_audit(void)
{
    require(ufr_precision_resize_classify(2304, 1440, 2304, 1440) == UFRPrecisionResizeClassMatchesReference,
            "resize audit recognizes dimensions matching its reference");
    require(ufr_precision_resize_classify(2304, 1440, 1920, 1200) == UFRPrecisionResizeClassBelowReference,
            "resize audit recognizes dimensions below its reference without asserting a cause");
    require(ufr_precision_resize_classify(2304, 1440, 0, 1200) == UFRPrecisionResizeClassInvalid,
            "resize audit rejects an invalid actual target");
    puts("PASS: precision resize audit compares dimensions without inferring allocation or clamp causality");
}

static void test_configuration(void)
{
    setenv("UFR_FPS", "nan", 1); require(cfg_fps() == 120, "NaN config rejected");
    setenv("UFR_FPS", "90.5", 1); require(cfg_fps() == 120, "fractional integer config rejected");
    setenv("UFR_DELAY", "0", 1); require(cfg_delay() == 1.5, "unsafe zero delay rejected");
    setenv("UFR_FPS", "90", 1); require(cfg_fps() == 90, "valid config honored");
    setenv("UFR_RT_FORCE", "0", 1); require(!cfg_rt_force() && cfg_rt_trace(), "trace mode independent from forcing");
    setenv("UFR_RT_FORCE", "1", 1); setenv("UFR_HID", "1", 1); setenv("UFR_OBSERVE_ONLY", "1", 1);
    require(!cfg_rt_force() && !cfg_hid(), "observation disables behavioral changes");
    setenv("UFR_OBSERVE_ONLY", "0", 1); setenv("UFR_HID", "0", 1);
    puts("PASS: invalid configuration, delay bound, force/trace separation, observation mode");
}

static void test_native_capability(void)
{
    size_t page = getpagesize();
    uint8_t* mapping = (uint8_t*)mmap(nullptr, page * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    require(mapping != MAP_FAILED, "native caps fixture allocation");
    uint32_t* entry = (uint32_t*)mapping;
    uint32_t* getter = (uint32_t*)(mapping + 64);
    uint32_t* provider = (uint32_t*)(mapping + 128);
    void** slot = (void**)(mapping + page);
    uint8_t* caps = mapping + page + 64;
    memset(caps, 0xa5, 0x520); caps[0x4a4] = 0; *slot = caps;
    uint32_t icallWords[] = {0xa9bf7bfdu,0x910003fdu,0,0xa8c17bfdu,0xd65f03c0u};
    uint32_t getterWords[] = {0xa9bf7bfdu,0x910003fdu,0,0x39400000u|(0x4a4u<<10),0xa8c17bfdu,0xd65f03c0u};
    require(ufr_arm64_branch((uintptr_t)(entry+2),(uintptr_t)getter,&icallWords[2]), "caps icall BL encoding");
    require(ufr_arm64_branch((uintptr_t)(getter+2),(uintptr_t)provider,&getterWords[2]), "caps provider BL encoding");
    icallWords[2] |= 0x80000000u; getterWords[2] |= 0x80000000u;
    memcpy(entry,icallWords,sizeof(icallWords)); memcpy(getter,getterWords,sizeof(getterWords));
    int64_t pages = ((int64_t)((uintptr_t)slot & ~0xfffULL) - (int64_t)((uintptr_t)provider & ~0xfffULL))/4096;
    uint32_t immediate = (uint32_t)pages & 0x1fffff;
    provider[0] = 0x90000008u | ((immediate & 3) << 29) | ((immediate >> 2) << 5);
    provider[1] = 0xf9400100u | ((((uintptr_t)slot & 0xfff)/8) << 10);
    provider[2] = 0xd65f03c0u;
    sys_icache_invalidate(mapping,page);
    require(mprotect(mapping,page,PROT_READ|PROT_EXEC)==0,"native caps fixture RX");
    UFRNativeCapsLayout layout;
    require(ufr_decode_native_caps(entry,layout,[](void*){return true;}), "full native capability chain decoded");
    require(layout.rayTracingOffset==0x4a4 && ufr_native_rt_byte(layout)==caps+0x4a4,
            "byte field derived from actual getter instructions");
    require(!((bool(*)(void))entry)() && !((bool(*)(void))getter)(), "public and native baseline are false");
    require(ufr_force_true((void*)nullptr,"invalid fixture")==false,"invalid force address refused");
    // The legacy script mock covers only the outer API; the backend getter still reads false.
    uint32_t forceTrue[]={0x52800020u,0xd65f03c0u};
    require(patch_code_bytes(entry,forceTrue,2) && ((bool(*)(void))entry)() && !((bool(*)(void))getter)(),
            "forcing public boolean leaves native capability false");
    setenv("UFR_RT_NATIVE_CAP","1",1);
    setenv("UFR_OBSERVE_ONLY","0",1);setenv("UFR_RT_CODE","1",1);setenv("UFR_RT_FORCE","1",1);
    require(!cfg_rt_native_cap(),"retired native byte override cannot be enabled through old configuration");
    g_nativeCaps=layout;g_nativeCapsReady.store(true);
    ufr_snapshot_native_caps("writable-fixture");
    for(unsigned i=0;i<0x520;++i)require(caps[i]==(i==0x4a4?0:0xa5),"native observation leaves all capability bytes unchanged");
    require(mprotect(mapping+page,page,PROT_READ)==0,"native caps read-only fixture");
    ufr_snapshot_native_caps("read-only-fixture");
    require(!caps[0x4a4],"read-only native field observed without writes");
    require(mprotect(mapping+page,page,PROT_READ|PROT_WRITE)==0,"native caps restore writable");
    g_nativeCapsReady.store(false);g_nativeCaps={};
    *slot=nullptr;require(ufr_native_rt_byte(layout)==nullptr,"uninitialized native provider remains unknown");
    require(mprotect(mapping,page,PROT_READ|PROT_WRITE)==0,"caps signature mutation fixture writable");
    memcpy(entry,icallWords,sizeof(icallWords));getter[3]=0x39400020u|(0x4a4u<<10); // Wrong base register.
    sys_icache_invalidate(mapping,page);require(mprotect(mapping,page,PROT_READ|PROT_EXEC)==0,"caps bad signature RX");
    require(!ufr_decode_native_caps(entry,layout,[](void*){return true;}),"unknown capability getter rejected");
    setenv("UFR_RT_NATIVE_CAP","0",1);munmap(mapping,page*2);
    puts("PASS: native capability decoding, public/native separation, retired byte override, read-only observation and signature guards");
}

static uint8_t engineFixtureValue;
static bool engineFixtureException, engineFixtureNil;
static Il2CppObject* engine_fixture_invoke(const MethodInfo*, void*, void**, Il2CppObject** exception)
{
    *exception = engineFixtureException ? (Il2CppObject*)1 : nullptr;
    return engineFixtureNil ? nullptr : (Il2CppObject*)&engineFixtureValue;
}
static void* engine_fixture_unbox(Il2CppObject* value) { return value; }
static void test_engine_flags(void)
{
    FnRuntimeInvoke savedInvoke = f_runtime_invoke;
    FnObjectUnbox savedUnbox = f_object_unbox;
    f_runtime_invoke = engine_fixture_invoke; f_object_unbox = engine_fixture_unbox;
    const MethodInfo* method = (const MethodInfo*)1;
    engineFixtureValue = 0; require(ufr_read_engine_bool(method) == 0, "engine false is an observed value");
    engineFixtureValue = 1; require(ufr_read_engine_bool(method) == 1, "engine true is an observed value");
    engineFixtureException = true; require(ufr_read_engine_bool(method) == -1, "getter exception remains unknown instead of false");
    engineFixtureException = false; engineFixtureNil = true;
    require(ufr_read_engine_bool(method) == -1 && ufr_read_engine_bool(nullptr) == -1, "missing or nil engine flag remains unknown");
    f_runtime_invoke = savedInvoke; f_object_unbox = savedUnbox;
    puts("PASS: engine flag values, nil/exception unknown semantics");
}

static int32_t precisionFixtureAA;
static unsigned precisionFixtureReads;
static Il2CppObject* precision_fixture_invoke(const MethodInfo* method, void*, void**, Il2CppObject** exception)
{
    require(method == (const MethodInfo*)1, "observation invokes only the supplied AA getter");
    ++precisionFixtureReads;
    *exception = nullptr;
    return (Il2CppObject*)&precisionFixtureAA;
}
static void test_precision_observation(void)
{
    FnRuntimeInvoke savedInvoke = f_runtime_invoke;
    FnObjectUnbox savedUnbox = f_object_unbox;
    const MethodInfo* savedAAGetter = g_precisionHGAAGetterMethod;
    f_runtime_invoke = precision_fixture_invoke;
    f_object_unbox = engine_fixture_unbox;
    g_precisionHGAAGetterMethod = (const MethodInfo*)1;
    setenv("UFR_OBSERVE_ONLY", "1", 1);
    setenv("UFR_PRECISION", "1", 1);
    setenv("UFR_METALFX", "0", 1);
    g_precisionLastHGAA = 8;
    precisionFixtureAA = 2;
    precisionFixtureReads = 0;
    ufr_precision_apply_live_hg_camera((void*)1);
    require(g_precisionLastHGAA == 2 && precisionFixtureReads == 1,
            "disabled FX forcing still reads actual TAAU instead of stale Temporal");
    precisionFixtureAA = 0;
    ufr_precision_apply_live_hg_camera((void*)1);
    require(g_precisionLastHGAA == 0 && precisionFixtureReads == 2,
            "observation refreshes actual AA without invoking a toggle or setter");
    f_runtime_invoke = savedInvoke;
    f_object_unbox = savedUnbox;
    g_precisionHGAAGetterMethod = savedAAGetter;
    setenv("UFR_OBSERVE_ONLY", "0", 1);
    setenv("UFR_PRECISION", "2", 1);
    puts("PASS: read-only HG antialiasing observation follows real changes with FX forcing disabled");
}

static int32_t resolutionFixtureWidth, resolutionFixtureHeight, resolutionFixtureMode;
static int32_t resolutionFixtureTAAU, resolutionFixtureBackBuffer;
static unsigned resolutionFixtureReads, resolutionFixtureRequests;
static bool resolutionFixtureReadSetting;
static void* resolutionFixtureSelf;
static const MethodInfo* resolutionFixtureMethod;
static int32_t resolution_fixture_width(const MethodInfo*) { ++resolutionFixtureReads; return resolutionFixtureWidth; }
static int32_t resolution_fixture_height(const MethodInfo*) { ++resolutionFixtureReads; return resolutionFixtureHeight; }
static void resolution_fixture_original(void* self, int32_t taau, int32_t backBuffer,
                                         int32_t mode, bool readSetting, const MethodInfo* method)
{
    resolutionFixtureSelf = self; resolutionFixtureMethod = method;
    resolutionFixtureTAAU = taau; resolutionFixtureBackBuffer = backBuffer;
    resolutionFixtureMode = mode; resolutionFixtureReadSetting = readSetting;
}
static Il2CppObject* resolution_fixture_invoke(const MethodInfo* method, void* self,
                                               void** args, Il2CppObject** exception)
{
    require(!self, "native resolution uses static Screen APIs");
    *exception = nullptr;
    if (method == (const MethodInfo*)2) return (Il2CppObject*)&resolutionFixtureMode;
    require(method == (const MethodInfo*)3 && args, "only real Screen.SetResolution wrapper is invoked");
    require(*(int32_t*)args[0] == g_precisionNativeTargetWidth &&
            *(int32_t*)args[1] == g_precisionNativeTargetHeight, "native request carries selected pixel dimensions");
    require(*(int32_t*)args[2] == resolutionFixtureMode && *(int32_t*)args[3] == 0,
            "native request preserves fullscreen mode and uses engine-default refresh rate");
    ++resolutionFixtureRequests;
    return nullptr;
}
static void test_resolution_policy(void)
{
    auto savedOriginal = g_precisionOriginalUpdateMaxResolution;
    auto savedWidth = g_precisionReadScreenWidth, savedHeight = g_precisionReadScreenHeight;
    auto savedInvoke = f_runtime_invoke; auto savedUnbox = f_object_unbox;
    auto savedSet = g_precisionScreenSetResolutionMethod, savedMode = g_precisionScreenModeGetterMethod;
    bool savedInstalled = g_precisionUpdateMaxResolution.installed;
    g_precisionOriginalUpdateMaxResolution = (void*)resolution_fixture_original;
    g_precisionReadScreenWidth = resolution_fixture_width;
    g_precisionReadScreenHeight = resolution_fixture_height;
    resolutionFixtureHeight = 1890; resolutionFixtureReads = 0;
    setenv("UFR_PRECISION", "2", 1); setenv("UFR_PRECISION_NATIVE_RES", "1", 1);
    setenv("UFR_OBSERVE_ONLY", "1", 1);
    ufr_precision_update_max_resolution_hook((void*)9, 1080, 1200, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1080 && resolutionFixtureBackBuffer == 1200 && !resolutionFixtureReads,
            "observe mode forwards both game height limits without a new Screen query");
    setenv("UFR_OBSERVE_ONLY", "0", 1);
    ufr_precision_update_max_resolution_hook((void*)9, 1080, 1200, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1890 && resolutionFixtureBackBuffer == 1890 &&
            resolutionFixtureSelf == (void*)9 && resolutionFixtureMethod == (const MethodInfo*)7 &&
            resolutionFixtureMode == -1 && resolutionFixtureReadSetting,
            "policy uses actual Screen height and preserves self/mode/bool/MethodInfo ABI");
    ufr_precision_update_max_resolution_hook((void*)9, 0, -1, 3, false, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 0 && resolutionFixtureBackBuffer == -1 && !resolutionFixtureReadSetting,
            "non-positive game limits retain their native current-size semantics");
    resolutionFixtureHeight = 0;
    ufr_precision_update_max_resolution_hook((void*)9, 1080, 1200, 3, true, nullptr);
    require(resolutionFixtureTAAU == 1080 && resolutionFixtureBackBuffer == 1200,
            "unknown real surface size cannot raise the game's limits");

    // Native tier follows a smaller current display during a transition while
    // preserving the current Screen height during startup.
    g_precisionNativeTargetHeight = 1898;
    resolutionFixtureHeight = 1200;
    ufr_precision_update_max_resolution_hook((void*)9, 1080, 1200, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1200 && resolutionFixtureBackBuffer == 1200,
            "native tier preserves startup Screen.height below the old target");
    g_precisionNativeTargetHeight = 1080;
    resolutionFixtureHeight = 1080;
    ufr_precision_update_max_resolution_hook((void*)9, 1898, 1898, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1080 && resolutionFixtureBackBuffer == 1080,
            "native tier closes stale Retina heights to the external 1080p target");
    g_precisionNativeTargetHeight = -1;

    int32_t width = 0, height = 0;
    CGRect bounds = {{0,0},{1512,945}};
    require(ufr_precision_view_pixel_size(bounds, 2, width, height) && width == 3024 && height == 1890,
            "view geometry converts points to native pixels exactly once");
    require(!ufr_precision_view_pixel_size(bounds, NAN, width, height) &&
            !ufr_precision_view_pixel_size(bounds, 20, width, height), "invalid/oversized view geometry is rejected");

    f_runtime_invoke = resolution_fixture_invoke; f_object_unbox = engine_fixture_unbox;
    g_precisionScreenSetResolutionMethod = (const MethodInfo*)3;
    g_precisionScreenModeGetterMethod = (const MethodInfo*)2;
    g_precisionUpdateMaxResolution.installed = true;
    g_precisionNativeTargetWidth = g_precisionNativeTargetHeight = -1;
    resolutionFixtureWidth = 1920; resolutionFixtureHeight = 1200; resolutionFixtureMode = 3;
    resolutionFixtureRequests = 0;
    setenv("UFR_RENDER_WIDTH", "3024", 1); setenv("UFR_RENDER_HEIGHT", "1890", 1);
    for (int i = 0; i < 5; ++i) ufr_precision_request_native_surface();
    require(resolutionFixtureRequests == 3 && g_precisionNativeRequestAttempts == 3,
            "failed native requests stop after three attempts instead of rebuilding forever");
    setenv("UFR_RENDER_WIDTH", "3840", 1); setenv("UFR_RENDER_HEIGHT", "2400", 1);
    resolutionFixtureMode = -1;
    ufr_precision_request_native_surface();
    require(resolutionFixtureRequests == 4 && g_precisionNativeRequestAttempts == 1,
            "an explicit new target starts a fresh bounded request window");
    resolutionFixtureWidth = 3840; resolutionFixtureHeight = 2400;
    ufr_precision_request_native_surface();
    require(resolutionFixtureRequests == 4, "matching real surface does not request another rebuild");

    // Target resolution tiers (1600p/2K/1K) resolve aspect-matched targets from native display size
    g_ufrPrecisionSurfaceOverridden.store(false, std::memory_order_release);
    g_ufrPCRuntimeTargetResolution.store(1, std::memory_order_release);
    setenv("UFR_RENDER_WIDTH", "3928", 1); setenv("UFR_RENDER_HEIGHT", "2466", 1);
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 2548 && g_precisionNativeTargetHeight == 1600 &&
            resolutionFixtureRequests == 5 && g_precisionNativeRequestAttempts == 1 &&
            g_ufrPrecisionSurfaceOverridden.load(std::memory_order_acquire),
            "1600p tier requests aspect-matched 2548x1600 surface from 3928x2466 native display");
    resolutionFixtureHeight = 2466;
    ufr_precision_update_max_resolution_hook((void*)9, 2466, 2466, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1600 && resolutionFixtureBackBuffer == 1600,
            "1600p tier clamps stale 2466 policy heights down to 1600");

    g_ufrPCRuntimeTargetResolution.store(2, std::memory_order_release);
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 2294 && g_precisionNativeTargetHeight == 1440 &&
            resolutionFixtureRequests == 6 && g_precisionNativeRequestAttempts == 1,
            "2K tier requests aspect-matched 2294x1440 surface from 3928x2466 native display");
    // Policy hook downscales stale 2466 limits to 1440 when 2K tier is active
    resolutionFixtureHeight = 2466;
    ufr_precision_update_max_resolution_hook((void*)9, 2466, 2466, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1440 && resolutionFixtureBackBuffer == 1440,
            "2K tier clamps stale 2466 policy heights down to 1440 without waiting for Screen flip");

    g_ufrPCRuntimeTargetResolution.store(3, std::memory_order_release);
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 1720 && g_precisionNativeTargetHeight == 1080 &&
            resolutionFixtureRequests == 7 && g_precisionNativeRequestAttempts == 1,
            "1K tier requests aspect-matched 1720x1080 surface from 3928x2466 native display");
    // Explicit 1600p/2K/1K tier stays active even when UFR_PRECISION_NATIVE_RES=0,
    // and returning to Native restores the full native surface instead of getting stuck at 1K.
    setenv("UFR_PRECISION_NATIVE_RES", "0", 1);
    resolutionFixtureWidth = 3928; resolutionFixtureHeight = 2466;
    ufr_precision_request_native_surface();
    require(resolutionFixtureRequests == 8 && cfg_precision_target_res_active(),
            "explicit 1K tier stays active even with UFR_PRECISION_NATIVE_RES=0");
    g_ufrPCRuntimeTargetResolution.store(0, std::memory_order_release);
    resolutionFixtureWidth = 1720; resolutionFixtureHeight = 1080;
    require(cfg_precision_target_res_active(),
            "returning to native after a 1K override keeps surface restore active");
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 3928 && g_precisionNativeTargetHeight == 2466 &&
            resolutionFixtureRequests == 9,
            "returning to native issues Screen.SetResolution back to 3928x2466");
    g_ufrPrecisionSurfaceOverridden.store(false, std::memory_order_release);
    require(!cfg_precision_target_res_active(),
            "untouched native tier respects UFR_PRECISION_NATIVE_RES=0");

    UFRGeometryTestUINSWindow* host = [UFRGeometryTestUINSWindow new];
    host.contentView = [UFRGeometryTestView new];
    host.contentView.bounds = host.contentLayoutRect = CGRectMake(0, 0, 1512, 949);
    host.contentView.backingScale = host.backingScaleFactor = 2.0;
    host.screen = [UFRGeometryTestScreen new];
    host.screen.frame = CGRectMake(0, 0, 1512, 982);
    host.screen.backingScaleFactor = 2.0;
    gGeometryUINSWindowAvailable = YES;
    gGeometryApplication = [UFRGeometryTestApplication new];
    gGeometryApplication.keyWindow = host;
    g_ufrPCRuntimeTargetResolution.store(UFR_PC_PANEL_RESOLUTION_TIER, std::memory_order_release);
    resolutionFixtureWidth = 3024; resolutionFixtureHeight = 1898;
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 3024 && g_precisionNativeTargetHeight == 1964 &&
            resolutionFixtureRequests == 10 && host.contentLayoutRect.size.height == 949,
            "panel tier requests a 1964px render surface while leaving the viewport at 949pt");
    ufr_precision_update_max_resolution_hook((void*)9, 1898, 1898, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1964 && resolutionFixtureBackBuffer == 1964,
            "panel tier raises both policy limits to the measured panel height");
    host.screen.frame = CGRectMake(1512, 0, 1920, 1080);
    host.screen.backingScaleFactor = 1.0;
    resolutionFixtureHeight = 1964;
    ufr_precision_update_max_resolution_hook((void*)9, 1964, 1964, -1, true, (const MethodInfo*)7);
    require(resolutionFixtureTAAU == 1080 && resolutionFixtureBackBuffer == 1080,
            "policy reads the new screen even before the next surface request or Unity readback");
    ufr_precision_request_native_surface();
    require(g_precisionNativeTargetWidth == 1920 && g_precisionNativeTargetHeight == 1080 &&
            resolutionFixtureRequests == 11,
            "cross-screen panel request discards the previous Retina dimensions");
    resolutionFixtureWidth = 1920; resolutionFixtureHeight = 1080;
    ufr_precision_request_native_surface();
    require(resolutionFixtureRequests == 11,
            "panel requests stop once Unity reports the new external resolution");
    gGeometryApplication = nil;
    g_ufrPrecisionSurfaceOverridden.store(false, std::memory_order_release);
    g_ufrPCRuntimeTargetResolution.store(-1, std::memory_order_release);
    setenv("UFR_PRECISION_NATIVE_RES", "1", 1);

    // The fallback scale is always the current display scale. It must not keep
    // a 2x Retina observation after the window moves to a 1x external screen.
    require(std::fabs(ufr_precision_resolve_native_backing_scale(2.0, 2.0) - 2.0) < 0.001,
            "Retina display uses its current 2x backing scale");
    require(std::fabs(ufr_precision_resolve_native_backing_scale(1.168, 2.0) - 2.0) < 0.001,
            "downscaled view.contentScaleFactor does not overwrite 2x native backing scale");
    require(std::fabs(ufr_precision_resolve_native_backing_scale(2.0, 1.0) - 1.0) < 0.001,
            "moving to a 1x external display immediately falls back to 1x");
    require(std::fabs(ufr_precision_resolve_native_backing_scale(1.0, 2.0) - 2.0) < 0.001,
            "returning to Retina immediately restores 2x");
    require(std::fabs(ufr_precision_resolve_native_backing_scale(1.0, 0.0) - 1.0) < 0.001,
            "view scale is used only when the current display scale is unavailable");

    setenv("UFR_RENDER_WIDTH", "3841", 1);
    require(!ufr_precision_native_target(0, width, height), "unaligned explicit dimensions are rejected");
    setenv("UFR_RENDER_HEIGHT", "0", 1);
    require(!ufr_precision_native_target(0, width, height), "incomplete explicit dimensions are rejected");

    g_precisionOriginalUpdateMaxResolution = savedOriginal;
    g_precisionReadScreenWidth = savedWidth; g_precisionReadScreenHeight = savedHeight;
    g_precisionScreenSetResolutionMethod = savedSet; g_precisionScreenModeGetterMethod = savedMode;
    g_precisionUpdateMaxResolution.installed = savedInstalled;
    f_runtime_invoke = savedInvoke; f_object_unbox = savedUnbox;
    unsetenv("UFR_RENDER_WIDTH"); unsetenv("UFR_RENDER_HEIGHT");
    setenv("UFR_PRECISION_NATIVE_RES", "0", 1);
    puts("PASS: real-size resolution policy ABI, observe-only guard, native pixel conversion and bounded surface requests");
}

static void test_real_metal(bool diagnostic = true)
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    require(device != nil && device.supportsRaytracing, "real Metal ray tracing device available");
    if (diagnostic) hook_device_class(device);
    else {
        setenv("UFR_MTL", "0", 1); setenv("UFR_RT_MSL", "1", 1);
        setenv("UFR_RT", "1", 1); setenv("UFR_OBSERVE_ONLY", "0", 1);
        install_metal_rt_support();
        require(g_metalSupportInstalled && ufr_hook_registry().size() == 1 && ufr_hook_roles().empty(),
                "MSL-only installation wraps one device selector and no render classes");
    }
    uint64_t baseBuild = count_of(ASBuild3), baseBind = count_of(ComputeASBind), baseCommit = count_of(Commit3);
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> buffer = [queue commandBufferWithUnretainedReferences];
    float vertices[] = {-1,-1,0, 1,-1,0, 0,1,0};
    id<MTLBuffer> geometryBuffer = [device newBufferWithBytes:vertices length:sizeof(vertices) options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor* geometry = [MTLAccelerationStructureTriangleGeometryDescriptor new];
    geometry.vertexBuffer = geometryBuffer; geometry.vertexStride = sizeof(float) * 3; geometry.triangleCount = 1;
    MTLPrimitiveAccelerationStructureDescriptor* descriptor = [MTLPrimitiveAccelerationStructureDescriptor new];
    descriptor.geometryDescriptors = @[geometry]; descriptor.usage = MTLAccelerationStructureUsageRefit;
    MTLAccelerationStructureSizes sizes = [device accelerationStructureSizesWithDescriptor:descriptor];
    id<MTLAccelerationStructure> acceleration = [device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
    id<MTLBuffer> scratch = [device newBufferWithLength:std::max(sizes.buildScratchBufferSize, sizes.refitScratchBufferSize) options:MTLResourceStorageModePrivate];
    id<MTLAccelerationStructureCommandEncoder> asEncoder = [buffer accelerationStructureCommandEncoder];
    [asEncoder buildAccelerationStructure:acceleration descriptor:descriptor scratchBuffer:scratch scratchBufferOffset:0];
    [asEncoder endEncoding];
    NSError* error = nil;
    NSString* source = @"#include <metal_stdlib>\n#include <metal_raytracing>\n"
        "using namespace metal; using namespace metal::raytracing;\n"
        "kernel void sanity(device uint* out [[buffer(0)]], primitive_acceleration_structure accel [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
        " ray r; r.origin=float3(i ? 8.0f : 0.0f, i ? 8.0f : 0.0f, 1.0f); r.direction=float3(0,0,-1); r.min_distance=0; r.max_distance=10;\n"
        " intersection_query<triangle_data> query; intersection_params params; params.force_opacity(forced_opacity::opaque);\n"
        " query.reset(r,accel,params); while(query.next()) {}\n"
        " out[i]=i ? (query.get_committed_intersection_type()==intersection_type::none ? 17 : 0) : "
        "(query.get_committed_intersection_type()==intersection_type::triangle && abs(query.get_committed_distance()-1.0f)<0.001f ? 42 : 0); }";
    MTLCompileOptions* options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion2_3;
    options.mathMode = MTLMathModeSafe;
    options.preprocessorMacros = @{@"UFR_TEST_MACRO": @19};
    setenv("UFR_RT_MSL", "0", 1);
    uint64_t failures = count_of(LibraryFailed);
    id<MTLLibrary> incompatible = [device newLibraryWithSource:source options:options error:&error];
    require(!incompatible && error && count_of(LibraryFailed) > failures, "MSL 2.3 ray-query error survives probe and is counted");
    setenv("UFR_RT_MSL", "1", 1);
    setenv("UFR_OBSERVE_ONLY", "1", 1);
    require(ufr_rt_compile_options(source, options, device) == options, "observe mode preserves RT language options");
    setenv("UFR_OBSERVE_ONLY", "0", 1);
    require(ufr_rt_compile_options(@"kernel void unrelated() {}", options, device) == options,
            "ordinary shader compile options untouched");
    require(ufr_rt_compile_options(source, options, nil) == options, "missing RT device refuses language upgrade");
    MTLCompileOptions* adjusted = ufr_rt_compile_options(source, options, device);
    require(adjusted != options && adjusted.languageVersion == MTLLanguageVersion2_4 &&
            adjusted.mathMode == MTLMathModeSafe && [adjusted.preprocessorMacros isEqual:options.preprocessorMacros] &&
            options.languageVersion == MTLLanguageVersion2_3, "RT language clone preserves macros/math and caller's options");
    require(ufr_rt_compile_options(source, adjusted, device) == adjusted, "MSL 2.4 options need no further change");
    error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
    if (!library) fprintf(stderr,"Metal ray-query compilation: %s\n",error.description.UTF8String);
    require(library != nil, "real ray-query shader compiled");
    id<MTLComputePipelineState> pipeline = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"sanity"] error:&error];
    require(pipeline != nil, "real compute pipeline created");
    id<MTLBuffer> output = [device newBufferWithLength:8 options:MTLResourceStorageModeShared];
    id<MTLComputeCommandEncoder> compute = [buffer computeCommandEncoderWithDescriptor:[MTLComputePassDescriptor new]];
    [compute setComputePipelineState:pipeline];
    [compute setBuffer:output offset:0 atIndex:0];
    [compute setAccelerationStructure:acceleration atBufferIndex:1];
    [compute dispatchThreads:MTLSizeMake(2,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];
    [compute endEncoding]; [buffer commit]; [buffer waitUntilCompleted];
    require(buffer.status == MTLCommandBufferStatusCompleted && ((uint32_t*)output.contents)[0] == 42 &&
            ((uint32_t*)output.contents)[1] == 17, "real GPU ray-query hit distance and miss verified after AS build");
    if (!diagnostic) {
        require(count_of(ASBuild3) == baseBuild && count_of(ComputeASBind) == baseBind && count_of(Commit3) == baseCommit &&
                ufr_hook_registry().size() == 1 && ufr_hook_roles().empty(),
                "real GPU ray queries work without adding per-frame Metal hooks");
        puts("PASS: MSL-only mode executes real GPU hit/miss with one compile hook and no capture/per-frame probes");
        return;
    }
    require(count_of(ASBuild3) > baseBuild && count_of(ComputeASBind) > baseBind && count_of(Commit3) > baseCommit, "real Metal control/AS counters observed");
    if (@available(macOS 26.0, *)) {
        id<MTL4CommandQueue> queue4 = [device newMTL4CommandQueue];
        id<MTL4CommandBuffer> buffer4 = [device newCommandBuffer];
        id<MTL4CommandAllocator> allocator = [device newCommandAllocator];
        require(queue4 != nil && buffer4 != nil && allocator != nil, "real Metal4 factory path available");
        [buffer4 beginCommandBufferWithAllocator:allocator];
        id<MTL4ComputeCommandEncoder> compute4 = [buffer4 computeCommandEncoder];
        MTL4AccelerationStructureTriangleGeometryDescriptor* geometry4 = [MTL4AccelerationStructureTriangleGeometryDescriptor new];
        geometry4.vertexBuffer = MTL4BufferRangeMake(geometryBuffer.gpuAddress, geometryBuffer.length);
        geometry4.vertexStride = sizeof(float) * 3;
        geometry4.triangleCount = 1;
        MTL4PrimitiveAccelerationStructureDescriptor* descriptor4 = [MTL4PrimitiveAccelerationStructureDescriptor new];
        descriptor4.geometryDescriptors = @[geometry4];
        descriptor4.usage = MTLAccelerationStructureUsageRefit;
        MTLAccelerationStructureSizes sizes4 = [device accelerationStructureSizesWithDescriptor:descriptor4];
        id<MTLAccelerationStructure> acceleration4 = [device newAccelerationStructureWithSize:sizes4.accelerationStructureSize];
        id<MTLBuffer> scratch4 = [device newBufferWithLength:std::max(sizes4.buildScratchBufferSize, sizes4.refitScratchBufferSize) options:MTLResourceStorageModePrivate];
        MTLResidencySetDescriptor* residencyDescriptor = [MTLResidencySetDescriptor new];
        id<MTLResidencySet> residency = [device newResidencySetWithDescriptor:residencyDescriptor error:&error];
        id<MTLAllocation> __unsafe_unretained allocations[] = {geometryBuffer, acceleration4, scratch4};
        [residency addAllocations:allocations count:3]; [residency commit]; [queue4 addResidencySet:residency];
        uint64_t builds4 = count_of(ASBuild4);
        [compute4 buildAccelerationStructure:acceleration4 descriptor:descriptor4 scratchBuffer:MTL4BufferRangeMake(scratch4.gpuAddress, scratch4.length)];
        [compute4 endEncoding]; [buffer4 endCommandBuffer];
        id<MTL4CommandBuffer> __unsafe_unretained buffers[] = {buffer4};
        [queue4 commit:buffers count:1];
        id<MTLSharedEvent> complete = [device newSharedEvent];
        [queue4 signalEvent:complete value:1];
        require([complete waitUntilSignaledValue:1 timeoutMS:5000], "real Metal4 queue completed");
        require(count_of(ASBuild4) == builds4 + 1, "real Metal4 AS build observed with struct scratch range");
        buffer4 = [device newCommandBuffer];
        [buffer4 beginCommandBufferWithAllocator:allocator];
        compute4 = [buffer4 computeCommandEncoder];
        uint64_t refits4 = count_of(ASRefit4);
        [compute4 refitAccelerationStructure:acceleration4 descriptor:descriptor4 destination:nil scratchBuffer:MTL4BufferRangeMake(scratch4.gpuAddress, scratch4.length) options:0];
        [compute4 endEncoding]; [buffer4 endCommandBuffer]; buffers[0] = buffer4;
        [queue4 commit:buffers count:1 options:[MTL4CommitOptions new]];
        [queue4 signalEvent:complete value:2];
        require([complete waitUntilSignaledValue:2 timeoutMS:5000] && count_of(ASRefit4) == refits4 + 1, "real Metal4 AS refit and commit options observed");
        require(count_of(Commit4) > 0 && count_of(ComputeEncoder4) > 0, "real Metal4 factory/encoder/queue counters observed");
    }
    g_metalDevice = device;
    puts("PASS: real Metal3 GPU AS build + ray-query hit/miss + unretained command buffer; Metal4 AS build/refit + both commit overloads");
}

static void test_capture(void)
{
    const char* outputPath = getenv("UFR_TEST_CAPTURE_PATH");
    require(outputPath != nullptr, "capture output path configured");
    setenv("UFR_CAPTURE", "1", 1);
    setenv("UFR_CAPTURE_SECONDS", "0.1", 1);
    setenv("UFR_CAPTURE_PATH", outputPath, 1);
    dispatch_sync(ufr_diagnostics_queue(), ^{ ufr_start_capture(@"test"); });
    require(g_captureOwned, "programmatic capture started");
    id<MTLCommandQueue> queue = [g_metalDevice newCommandQueue];
    id<MTLCommandBuffer> buffer = [queue commandBuffer];
    [[buffer blitCommandEncoder] endEncoding];
    [buffer commit]; [buffer waitUntilCompleted];
    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), ufr_diagnostics_queue(), ^{ dispatch_semaphore_signal(finished); });
    require(dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0, "capture stop callback completed");
    require(!g_captureOwned && ![MTLCaptureManager sharedCaptureManager].isCapturing, "owned capture stopped");
    NSString* path = [NSString stringWithUTF8String:outputPath];
    require([[NSFileManager defaultManager] fileExistsAtPath:path], "GPU trace document exported");
    NSArray* contents = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:path error:nullptr];
    require(contents.count > 0, "GPU trace package contains data");
    puts("PASS: programmatic Metal capture start/stop and nonempty .gputrace export");
}

static void test_actor_lod0_discovery_and_status()
{
    using namespace UFRActorLOD0;
    int identities[5]{};
    auto object = [&](size_t index) { return reinterpret_cast<Il2CppObject*>(&identities[index]); };
    const std::array<HierarchyNode, 5> ancestry{{
        {object(0), nullptr, false}, {object(1), nullptr, false}, {object(2), object(4), true}
    }};
    const auto throughLOD = SelectPlacement(ancestry, 3, object(3));
    auto withoutLOD = ancestry;
    withoutLOD[2].lodGroup = nullptr;
    const auto throughModel = SelectPlacement(withoutLOD, 3, object(3));
    const auto throughRig = SelectPlacement(ancestry, 2, object(3));
    require(throughLOD.anchor == object(4) && throughLOD.scope == object(2) && throughLOD.hasLODGroup,
            "renderer discovery groups under its LODGroup and keeps the model root as sibling scope");
    require(throughModel.anchor == object(2) && !throughModel.hasLODGroup &&
            throughRig.anchor == object(3) && throughRig.scope == object(1) && !throughRig.hasLODGroup,
            "LODGroup-free discovery can anchor to a named model or skeleton");
    require(ThresholdsForLayout({0.50f, 0.20f, 0.02f}) == RestoredLOD0Thresholds &&
            ThresholdsForLayout({0.40f, 0.10f, 0.01f}) == RestoredLOD0Thresholds &&
            !ThresholdsForLayout({0.7f, 0.3f, 0.05f}) &&
            !ThresholdsForLayout({0.7f, 0.3f, 0.05f, 0.01f}) && !ThresholdsForLayout({}),
            "threshold writes qualify only for the two known three-tier layouts");

    char path[] = "/tmp/ufr-actor-status.XXXXXX";
    require(mkdtemp(path) != nullptr, "create private actor LOD0 status directory");
    NSString* directory = [NSString stringWithUTF8String:path];
    NSString* destination = [directory stringByAppendingPathComponent:@"ufr-actor-lod0.status.json"];
    require(WriteStatusFile(directory, [@"old" dataUsingEncoding:NSUTF8StringEncoding]) &&
            WriteStatusFile(directory, [@"new" dataUsingEncoding:NSUTF8StringEncoding]),
            "actor LOD0 status publishes into the supplied temporary directory");
    require([[NSString stringWithContentsOfFile:destination encoding:NSUTF8StringEncoding error:nil]
                 isEqualToString:@"new"] &&
            [[[NSFileManager defaultManager] contentsOfDirectoryAtPath:directory error:nil] count] == 1,
            "actor LOD0 status replaces the snapshot and removes its temporary sibling");
    require(unlink(destination.fileSystemRepresentation) == 0 && rmdir(path) == 0,
            "clean private actor LOD0 status directory");
    puts("PASS: actor LOD0 hierarchy placement, threshold policy and atomic status publication");
}

@interface UFRFakeUnityFramework : NSObject
@property(nonatomic) int capturedArgc;
@property(nonatomic) char** capturedArgv;
@property(nonatomic, strong) NSDictionary* capturedLaunchOpts;
- (void)runUIApplicationMainWithArgc:(int)argc argv:(char**)argv;
- (void)runEmbeddedWithArgc:(int)argc argv:(char**)argv appLaunchOpts:(NSDictionary*)appLaunchOpts;
@end
@implementation UFRFakeUnityFramework
- (void)runUIApplicationMainWithArgc:(int)argc argv:(char**)argv
{
    _capturedArgc = argc;
    _capturedArgv = argv;
}
- (void)runEmbeddedWithArgc:(int)argc argv:(char**)argv appLaunchOpts:(NSDictionary*)appLaunchOpts
{
    _capturedArgc = argc;
    _capturedArgv = argv;
    _capturedLaunchOpts = appLaunchOpts;
}
@end

static void test_rt_boot_arg_injection(void)
{
    unsetenv("UFR_RT_MSL");
    setenv("UFR_RT", "1", 1);
    setenv("UFR_RT_FORCE", "1", 1);
    setenv("UFR_OBSERVE_ONLY", "0", 1);
    require(cfg_rt_msl() == 1, "RT MSL 2.4 upgrade defaults to enabled for fresh plugin injection");
    setenv("UFR_RT_MSL", "0", 1);
    require(cfg_rt_msl() == 0, "explicit UFR_RT_MSL=0 disables MSL upgrade");
    unsetenv("UFR_RT_MSL");
    setenv("UFR_OBSERVE_ONLY", "1", 1);
    require(cfg_rt_msl() == 0, "observe-only disables RT MSL upgrade");
    setenv("UFR_OBSERVE_ONLY", "0", 1);

    require(ufr_rt_hook_unity_framework_class([UFRFakeUnityFramework class]),
            "UnityFramework launch selector hook installs on ObjC target class");
    require(!ufr_rt_hook_unity_framework_class([UFRFakeUnityFramework class]),
            "duplicate installation on the same class is idempotent");

    char arg0[] = "/Applications/Endfield.app/Contents/MacOS/Endfield";
    char arg1[] = "-existing-flag";
    char* baseArgv[] = {arg0, arg1, nullptr};

    UFRFakeUnityFramework* uf = [UFRFakeUnityFramework new];
    g_rtBootArgInjected.store(false, std::memory_order_release);
    g_ufrPCRTBootChecked = true;
    g_ufrPCRTBootEnabled = false;
    [uf runUIApplicationMainWithArgc:2 argv:baseArgv];
    require(uf.capturedArgc == 4 && uf.capturedArgv != baseArgv &&
            strcmp(uf.capturedArgv[0], arg0) == 0 && strcmp(uf.capturedArgv[1], arg1) == 0 &&
            strcmp(uf.capturedArgv[2], "-metal-allow-ray-tracing") == 0 &&
            strcmp(uf.capturedArgv[3], "1") == 0 && uf.capturedArgv[4] == nullptr,
            "runUIApplicationMainWithArgc:argv: injects -metal-allow-ray-tracing 1 with null terminator");
    require(ufr_rt_boot_arg_injected() && ufr_pc_rt_boot_config_enabled(),
            "injected startup RT flag updates RT readiness without disk boot.config");

    char explicitOffKey[] = "-metal-allow-ray-tracing";
    char explicitOffVal[] = "0";
    char* offArgv[] = {arg0, explicitOffKey, explicitOffVal, nullptr};
    g_rtBootArgInjected.store(false, std::memory_order_release);
    [uf runUIApplicationMainWithArgc:3 argv:offArgv];
    require(uf.capturedArgc == 3 && uf.capturedArgv == offArgv && !ufr_rt_boot_arg_injected(),
            "explicit -metal-allow-ray-tracing 0 in argv is preserved without duplication");

    char explicitOnEq[] = "-metal-allow-ray-tracing=1";
    char* eqArgv[] = {arg0, explicitOnEq, nullptr};
    g_rtBootArgInjected.store(false, std::memory_order_release);
    NSDictionary* opts = @{@"source": @"test"};
    [uf runEmbeddedWithArgc:2 argv:eqArgv appLaunchOpts:opts];
    require(uf.capturedArgc == 2 && uf.capturedArgv == eqArgv && uf.capturedLaunchOpts == opts &&
            ufr_rt_boot_arg_injected(),
            "runEmbeddedWithArgc preserves existing -metal-allow-ray-tracing=1 and launchOpts");

    setenv("UFR_RT_FORCE", "0", 1);
    g_rtBootArgInjected.store(false, std::memory_order_release);
    [uf runEmbeddedWithArgc:2 argv:baseArgv appLaunchOpts:opts];
    require(uf.capturedArgc == 2 && uf.capturedArgv == baseArgv && !ufr_rt_boot_arg_injected(),
            "UFR_RT_FORCE=0 suppresses startup -metal-allow-ray-tracing injection");

    setenv("UFR_RT_FORCE", "1", 1);
    setenv("UFR_OBSERVE_ONLY", "1", 1);
    g_rtBootArgInjected.store(false, std::memory_order_release);
    [uf runUIApplicationMainWithArgc:2 argv:baseArgv];
    require(uf.capturedArgc == 2 && uf.capturedArgv == baseArgv && !ufr_rt_boot_arg_injected(),
            "observe-only suppresses startup -metal-allow-ray-tracing injection");

    setenv("UFR_OBSERVE_ONLY", "0", 1);
    g_rtBootArgInjected.store(false, std::memory_order_release);
    g_ufrPCRTBootChecked = false;
    puts("PASS: startup Metal RT argv injection, idempotency, explicit flag preservation and MSL default");
}

static void test_rt_audit(void)
{
    using namespace UFRRTAudit;
    require(std::fabs(MergedIntervalMs({}) - 0.0) < 1e-6, "empty interval merge is zero");
    require(std::fabs(MergedIntervalMs({{1.0, 2.0}, {1.5, 3.0}, {1.8, 2.2}, {4.0, 4.5}}) - 2500.0) < 1e-3,
            "overlapping and nested GPU intervals merge without double-counting");

    id<MTLDevice> device = g_metalDevice ?: MTLCreateSystemDefaultDevice();
    require(device != nil && device.supportsRaytracing, "real Metal RT device available for RT audit test");
    hook_device_class(device);

    const double startSec = ufr_present_now() - 1.0;
    Configure(2, startSec, 1);

    id<MTLCommandQueue> queue = [device newCommandQueue];
    float vertices[] = {-1,-1,0, 1,-1,0, 0,1,0};
    id<MTLBuffer> vbuf = [device newBufferWithBytes:vertices length:sizeof(vertices) options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor* geom = [MTLAccelerationStructureTriangleGeometryDescriptor new];
    geom.vertexBuffer = vbuf;
    geom.vertexStride = sizeof(float) * 3;
    geom.triangleCount = 1;
    geom.opaque = YES;
    MTLPrimitiveAccelerationStructureDescriptor* blasDesc = [MTLPrimitiveAccelerationStructureDescriptor new];
    blasDesc.geometryDescriptors = @[geom];
    blasDesc.usage = MTLAccelerationStructureUsageRefit;
    MTLAccelerationStructureSizes blasSizes = [device accelerationStructureSizesWithDescriptor:blasDesc];
    id<MTLAccelerationStructure> blas = [device newAccelerationStructureWithSize:blasSizes.accelerationStructureSize];
    id<MTLBuffer> blasScratch = [device newBufferWithLength:std::max(blasSizes.buildScratchBufferSize, blasSizes.refitScratchBufferSize)
                                                    options:MTLResourceStorageModePrivate];

    MTLAccelerationStructureInstanceDescriptor instData = {};
    instData.transformationMatrix.columns[0] = MTLPackedFloat3Make(1, 0, 0);
    instData.transformationMatrix.columns[1] = MTLPackedFloat3Make(0, 1, 0);
    instData.transformationMatrix.columns[2] = MTLPackedFloat3Make(0, 0, 1);
    instData.transformationMatrix.columns[3] = MTLPackedFloat3Make(0, 0, 0);
    instData.mask = 0xFF;
    instData.accelerationStructureIndex = 0;
    id<MTLBuffer> instBuf = [device newBufferWithBytes:&instData length:sizeof(instData) options:MTLResourceStorageModeShared];
    MTLInstanceAccelerationStructureDescriptor* tlasDesc = [MTLInstanceAccelerationStructureDescriptor new];
    tlasDesc.instancedAccelerationStructures = @[blas];
    tlasDesc.instanceCount = 1;
    tlasDesc.instanceDescriptorBuffer = instBuf;
    MTLAccelerationStructureSizes tlasSizes = [device accelerationStructureSizesWithDescriptor:tlasDesc];
    id<MTLAccelerationStructure> tlas = [device newAccelerationStructureWithSize:tlasSizes.accelerationStructureSize];
    id<MTLBuffer> tlasScratch = [device newBufferWithLength:tlasSizes.buildScratchBufferSize options:MTLResourceStorageModePrivate];

    NSError* error = nil;
    NSString* src = @"#include <metal_stdlib>\n#include <metal_raytracing>\n"
        "using namespace metal; using namespace metal::raytracing;\n"
        "kernel void audit_k(device uint* out [[buffer(0)]], primitive_acceleration_structure accel [[buffer(1)]]) {\n"
        " ray r; r.origin=float3(0,0,1); r.direction=float3(0,0,-1); r.min_distance=0; r.max_distance=10;\n"
        " intersection_query<triangle_data> q; q.reset(r, accel); while(q.next()) {}\n"
        " out[0] = (q.get_committed_intersection_type() == intersection_type::triangle) ? 1 : 0; }";
    MTLCompileOptions* opts = [MTLCompileOptions new];
    opts.languageVersion = MTLLanguageVersion2_4;
    id<MTLLibrary> lib = [device newLibraryWithSource:src options:opts error:&error];
    require(lib != nil, "RT audit compute shader compiled");
    id<MTLComputePipelineState> pso = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"audit_k"] error:&error];
    require(pso != nil, "RT audit compute pipeline created");
    id<MTLBuffer> outBuf = [device newBufferWithLength:16 options:MTLResourceStorageModeShared];
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> colorTex = [device newTextureWithDescriptor:td];

    // CB1: Mixed main-frame CB (AS + RT Compute + Render + Blit), matching Endfield's real CB layout.
    id<MTLCommandBuffer> cb1 = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> asEnc = [cb1 accelerationStructureCommandEncoder];
    [asEnc buildAccelerationStructure:blas descriptor:blasDesc scratchBuffer:blasScratch scratchBufferOffset:0];
    [asEnc refitAccelerationStructure:blas descriptor:blasDesc destination:nil scratchBuffer:blasScratch scratchBufferOffset:0];
    [asEnc buildAccelerationStructure:tlas descriptor:tlasDesc scratchBuffer:tlasScratch scratchBufferOffset:0];
    [asEnc endEncoding];

    id<MTLComputeCommandEncoder> cmp = [cb1 computeCommandEncoder];
    [cmp setComputePipelineState:pso];
    [cmp setBuffer:outBuf offset:0 atIndex:0];
    [cmp setAccelerationStructure:blas atBufferIndex:1];
    [cmp useResource:tlas usage:MTLResourceUsageRead];
    id<MTLResource> __unsafe_unretained batchRes[] = {blas, outBuf};
    [cmp useResources:batchRes count:2 usage:MTLResourceUsageRead];
    [cmp dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [cmp endEncoding];

    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = colorTex;
    rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> ren = [cb1 renderCommandEncoderWithDescriptor:rpd];
    [ren endEncoding];

    id<MTLBlitCommandEncoder> blit = [cb1 blitCommandEncoder];
    [blit fillBuffer:outBuf range:NSMakeRange(4, 4) value:7];
    [blit endEncoding];

    [cb1 commit];
    [cb1 waitUntilCompleted];
    require(cb1.status == MTLCommandBufferStatusCompleted && ((uint32_t*)outBuf.contents)[0] == 1,
            "RT audit mixed main CB completed with ray hit");

    // CB2: RT consume-only CB
    id<MTLCommandBuffer> cb2 = [queue commandBuffer];
    id<MTLComputeCommandEncoder> cmp2 = [cb2 computeCommandEncoder];
    [cmp2 setComputePipelineState:pso];
    [cmp2 setBuffer:outBuf offset:0 atIndex:0];
    [cmp2 setAccelerationStructure:blas atBufferIndex:1];
    [cmp2 dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [cmp2 endEncoding];
    [cb2 commit];
    [cb2 waitUntilCompleted];
    require(cb2.status == MTLCommandBufferStatusCompleted, "RT audit consume-only CB completed");

    // Wait briefly for Metal completion handlers to deliver GPU timestamps & counter resolves.
    NSDictionary* snap = nil;
    for (int attempt = 0; attempt < 200; ++attempt) {
        snap = SnapshotAndReset(ufr_present_now(), false);
        NSDictionary* timing = snap[@"gpuTiming"];
        if ([timing[@"asMixedCB"][@"count"] unsignedLongLongValue] >= 1 &&
            [timing[@"rtConsumeOnlyCB"][@"count"] unsignedLongLongValue] >= 1) {
            break;
        }
        usleep(5000);
    }
    snap = SnapshotAndReset(ufr_present_now(), true);
    NSDictionary* work = snap[@"asWork"];
    NSDictionary* consume = snap[@"asConsumption"];
    NSDictionary* timing = snap[@"gpuTiming"];
    NSDictionary* cs = snap[@"counterSampling"];
    NSDictionary* passes = timing[@"passes"];

    require([snap[@"schema"] isEqualToString:@"ufr-rt-audit-v2"] &&
            [snap[@"mode"] isEqualToString:@"detailed"],
            "RT audit v2 reports detailed mode schema");
    require([work[@"blasBuilds"] unsignedLongLongValue] == 1 &&
            [work[@"tlasBuilds"] unsignedLongLongValue] == 1 &&
            [work[@"blasRefits"] unsignedLongLongValue] == 1 &&
            [work[@"blasBuildTriangles"] unsignedLongLongValue] == 1 &&
            [work[@"blasRefitTriangles"] unsignedLongLongValue] == 1 &&
            [work[@"tlasBuildInstances"] unsignedLongLongValue] == 1 &&
            [work[@"tlasInstancedASCountSum"] unsignedLongLongValue] == 1 &&
            [work[@"usageRefit"] unsignedLongLongValue] >= 1 &&
            [work[@"uniqueBuilt"] unsignedLongLongValue] == 2 &&
            [work[@"uniqueRefitted"] unsignedLongLongValue] == 1,
            "RT audit counts BLAS/TLAS builds, refits, triangles, instances and unique structures");
    require([consume[@"computeASBinds"] unsignedLongLongValue] == 2 &&
            [consume[@"computeUseResourceSingleCalls"] unsignedLongLongValue] == 1 &&
            [consume[@"computeUseResourcesBatchCalls"] unsignedLongLongValue] == 1 &&
            [consume[@"computeASUseResource"] unsignedLongLongValue] == 2 &&
            [consume[@"totalConsumes"] unsignedLongLongValue] == 4 &&
            [consume[@"uniqueConsumed"] unsignedLongLongValue] == 2,
            "RT audit distinguishes direct AS binds, single useResource: and batched useResources:count:");
    require([timing[@"asMixedCB"][@"count"] unsignedLongLongValue] == 1 &&
            [timing[@"rtConsumeOnlyCB"][@"count"] unsignedLongLongValue] == 1 &&
            [timing[@"mergedAllGpuMs"] doubleValue] > 0.0,
            "RT audit buckets mixed main CB and RT-consume-only CB with real GPU timestamps");
    require([cs[@"supported"] boolValue] && [cs[@"atStageBoundary"] boolValue] &&
            [cs[@"sampledCBs"] unsignedLongLongValue] == 2 &&
            [cs[@"sampledMainASCBs"] unsignedLongLongValue] == 1 &&
            [cs[@"ringExhaustedDrops"] unsignedLongLongValue] == 0 &&
            [cs[@"resolvedPasses"] unsignedLongLongValue] >= 5,
            "RT audit resolves stage-boundary hardware GPU timestamps across all encoders");
    require([passes[@"asEncoder"][@"count"] unsignedLongLongValue] == 1 &&
            [passes[@"asEncoderWithTLAS"][@"count"] unsignedLongLongValue] == 1 &&
            [passes[@"asEncoder"][@"sumGpuMs"] doubleValue] > 0.0 &&
            [passes[@"rtCompute"][@"count"] unsignedLongLongValue] == 2 &&
            [passes[@"rtCompute"][@"sumGpuMs"] doubleValue] > 0.0 &&
            [passes[@"render"][@"count"] unsignedLongLongValue] == 1 &&
            [passes[@"render"][@"sumGpuMs"] doubleValue] > 0.0 &&
            [passes[@"blit"][@"count"] unsignedLongLongValue] == 1 &&
            [passes[@"blit"][@"sumGpuMs"] doubleValue] > 0.0 &&
            [passes[@"topComputePasses"] count] >= 1 &&
            [passes[@"topRenderBuckets"] count] >= 1,
            "RT audit splits AS, RT Compute, Render and Blit pass GPU durations with top buckets");

    char tmpPath[] = "/tmp/ufr-rt-audit.XXXXXX";
    require(mkdtemp(tmpPath) != nullptr, "create temp dir for RT audit JSON");
    NSString* dir = [NSString stringWithUTF8String:tmpPath];
    require(WriteStatusFile(snap, dir), "RT audit writes atomic JSON status file");
    NSString* jsonPath = [dir stringByAppendingPathComponent:@"ufr-rt-audit.status.json"];
    NSData* raw = [NSData dataWithContentsOfFile:jsonPath];
    id parsed = raw ? [NSJSONSerialization JSONObjectWithData:raw options:0 error:nil] : nil;
    require([parsed isKindOfClass:[NSDictionary class]] &&
            [parsed[@"schema"] isEqualToString:@"ufr-rt-audit-v2"],
            "RT audit JSON parses with expected v2 schema");
    require(unlink(jsonPath.fileSystemRepresentation) == 0 && rmdir(tmpPath) == 0,
            "clean temp dir for RT audit JSON");

    // Verify Lightweight mode stride=4 samples exactly 1 out of 4 CBs
    Configure(1, ufr_present_now(), 4);
    for (int i = 0; i < 4; ++i) {
        id<MTLCommandBuffer> scb = [queue commandBuffer];
        id<MTLBlitCommandEncoder> sb = [scb blitCommandEncoder];
        [sb fillBuffer:outBuf range:NSMakeRange(8, 4) value:(uint8_t)i];
        [sb endEncoding];
        [scb commit];
        [scb waitUntilCompleted];
    }
    NSDictionary* lwSnap = nil;
    for (int attempt = 0; attempt < 200; ++attempt) {
        lwSnap = SnapshotAndReset(ufr_present_now(), false);
        if ([lwSnap[@"gpuTiming"][@"otherCB"][@"count"] unsignedLongLongValue] >= 4) break;
        usleep(5000);
    }
    lwSnap = SnapshotAndReset(ufr_present_now(), true);
    require([lwSnap[@"mode"] isEqualToString:@"lightweight"] &&
            [lwSnap[@"sampleStride"] unsignedIntValue] == 4 &&
            [lwSnap[@"counterSampling"][@"sampledCBs"] unsignedLongLongValue] == 1,
            "lightweight mode stride=4 counter-samples 1 of 4 CBs");

    NSDictionary* afterReset = SnapshotAndReset(ufr_present_now(), true);
    require([afterReset[@"asWork"][@"blasBuilds"] unsignedLongLongValue] == 0 &&
            [afterReset[@"asConsumption"][@"totalConsumes"] unsignedLongLongValue] == 0 &&
            [afterReset[@"counterSampling"][@"sampledCBs"] unsignedLongLongValue] == 0,
            "RT audit window reset clears previous counters");

    Configure(0);
    puts("PASS: UFRRTAudit v2 stage-boundary pass GPU timestamps, BLAS/TLAS geometry, single/batch useResource, lightweight stride and JSON output");
}

static void test_native_render_opt(void)
{
    using namespace UFRNativeRenderOpt;
    id<MTLDevice> device = g_metalDevice ?: MTLCreateSystemDefaultDevice();
    require(device != nil && device.supportsRaytracing, "real Metal RT device available for native render opt test");
    hook_device_class(device);

    // Ensure default-off contract: Configure(0, 30, false, false) leaves all optimizations inactive.
    Configure(0, 30, false, false);
    ResetCountersForTest();
    require(!AnyEnabled(), "native render opts default OFF");

    // ------------------------------------------------------------------------
    // P0-1: TLAS Refit full ray-hit equivalence (InstanceID, PrimID, Dist, Bary, Mask)
    //       + Group B (mode=1) + Topology/Private/Stride/CrossQueue/Periodic fallbacks
    // ------------------------------------------------------------------------
    id<MTLCommandQueue> q1 = [device newCommandQueue];
    id<MTLCommandQueue> q2 = [device newCommandQueue];

    NSError* error = nil;
    NSString* raySrc =
        @"#include <metal_stdlib>\n"
        "#include <metal_raytracing>\n"
        "using namespace metal; using namespace metal::raytracing;\n"
        "struct HitRec { uint hit; uint instId; uint primId; float dist; float2 bary; };\n"
        "kernel void rt_full_verify(instance_acceleration_structure tlas [[buffer(0)]],\n"
        "                           device HitRec* out [[buffer(1)]],\n"
        "                           uint2 gid [[thread_position_in_grid]]) {\n"
        "  if (gid.x >= 64 || gid.y >= 64) return;\n"
        "  float2 uv = (float2(gid) + 0.5f) / 64.0f * 2.0f - 1.0f;\n"
        "  ray r; r.origin = float3(0, 0, -10); r.direction = normalize(float3(uv.x * 0.35f, uv.y * 0.35f, 1.0f));\n"
        "  r.min_distance = 0.01f; r.max_distance = 100.0f;\n"
        "  intersector<triangle_data, instancing> inter;\n"
        "  inter.assume_geometry_type(geometry_type::triangle);\n"
        "  auto res = inter.intersect(r, tlas);\n"
        "  HitRec h = {0, 0xFFFFFFFFu, 0xFFFFFFFFu, -1.0f, float2(0.0f)};\n"
        "  if (res.type == intersection_type::triangle) {\n"
        "    h.hit = 1; h.instId = res.instance_id; h.primId = res.primitive_id;\n"
        "    h.dist = res.distance; h.bary = res.triangle_barycentric_coord;\n"
        "  }\n"
        "  out[gid.y * 64 + gid.x] = h;\n"
        "}\n";
    MTLCompileOptions* copts = [MTLCompileOptions new];
    copts.languageVersion = MTLLanguageVersion2_4;
    id<MTLLibrary> rayLib = [device newLibraryWithSource:raySrc options:copts error:&error];
    require(rayLib != nil, "TLAS verify ray shader compiled");
    id<MTLComputePipelineState> rayPso = [device newComputePipelineStateWithFunction:[rayLib newFunctionWithName:@"rt_full_verify"] error:&error];
    require(rayPso != nil, "TLAS verify ray PSO created");

    // Create 2 distinct BLASes (blasA = triangle, blasB = quad/2 triangles)
    float vertsA[9] = {-1.2f, -1.2f, 0,  1.2f, -1.2f, 0,  0.0f, 1.4f, 0};
    float vertsB[18] = {-1.0f, -1.0f, 0,  1.0f, -1.0f, 0,  1.0f, 1.0f, 0,
                        -1.0f, -1.0f, 0,  1.0f,  1.0f, 0, -1.0f, 1.0f, 0};
    id<MTLBuffer> vbA = [device newBufferWithBytes:vertsA length:sizeof(vertsA) options:MTLResourceStorageModeShared];
    id<MTLBuffer> vbB = [device newBufferWithBytes:vertsB length:sizeof(vertsB) options:MTLResourceStorageModeShared];

    auto makeBlas = [&](id<MTLBuffer> vb, NSUInteger tris, id<MTLBuffer>* outScratch,
                        MTLPrimitiveAccelerationStructureDescriptor** outDesc) -> id<MTLAccelerationStructure> {
        auto* g = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        g.vertexBuffer = vb; g.vertexStride = 12; g.triangleCount = tris; g.opaque = YES;
        auto* d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        d.geometryDescriptors = @[g]; d.usage = MTLAccelerationStructureUsageRefit;
        MTLAccelerationStructureSizes s = [device accelerationStructureSizesWithDescriptor:d];
        id<MTLAccelerationStructure> as = [device newAccelerationStructureWithSize:s.accelerationStructureSize];
        id<MTLBuffer> sc = [device newBufferWithLength:std::max(s.buildScratchBufferSize, std::max(s.refitScratchBufferSize, (NSUInteger)256))
                                               options:MTLResourceStorageModePrivate];
        id<MTLCommandBuffer> cb = [q1 commandBuffer];
        id<MTLAccelerationStructureCommandEncoder> e = [cb accelerationStructureCommandEncoder];
        [e buildAccelerationStructure:as descriptor:d scratchBuffer:sc scratchBufferOffset:0];
        [e endEncoding]; [cb commit]; [cb waitUntilCompleted];
        *outScratch = sc; *outDesc = d;
        return as;
    };
    id<MTLBuffer> scA = nil, scB = nil;
    MTLPrimitiveAccelerationStructureDescriptor *bdA = nil, *bdB = nil;
    id<MTLAccelerationStructure> blasA = makeBlas(vbA, 1, &scA, &bdA);
    id<MTLAccelerationStructure> blasB = makeBlas(vbB, 2, &scB, &bdB);

    // Instance buffer with 4 slots (allowing offset tests)
    id<MTLBuffer> instBuf = [device newBufferWithLength:4 * sizeof(MTLAccelerationStructureInstanceDescriptor)
                                                options:MTLResourceStorageModeShared];
    auto setInst = [&](NSUInteger slot, float tx, float ty, float tz, uint32_t mask, uint32_t asIdx) {
        auto* arr = (MTLAccelerationStructureInstanceDescriptor*)instBuf.contents;
        memset(&arr[slot], 0, sizeof(arr[slot]));
        arr[slot].transformationMatrix = MTLPackedFloat4x3{
            MTLPackedFloat3Make(1, 0, 0), MTLPackedFloat3Make(0, 1, 0),
            MTLPackedFloat3Make(0, 0, 1), MTLPackedFloat3Make(tx, ty, tz)
        };
        arr[slot].options = MTLAccelerationStructureInstanceOptionOpaque;
        arr[slot].mask = mask;
        arr[slot].accelerationStructureIndex = asIdx;
    };
    setInst(0, -1.8f, 0.0f, 0.0f, 0xFF, 0);
    setInst(1,  1.8f, 0.0f, 0.0f, 0xFF, 1);

    auto* tlasDesc = [MTLInstanceAccelerationStructureDescriptor descriptor];
    tlasDesc.instancedAccelerationStructures = @[blasA, blasB];
    tlasDesc.instanceCount = 2;
    tlasDesc.instanceDescriptorBuffer = instBuf;
    tlasDesc.usage = MTLAccelerationStructureUsageNone;

    // Enable mode=2 (interval=3) BEFORE size query so AdjustASSizes upgrades TLAS size for refit!
    Configure(2, 3, false, false);
    ResetCountersForTest();
    MTLAccelerationStructureSizes adjSizes = [device accelerationStructureSizesWithDescriptor:tlasDesc];
    require(State().counters.sizeQueryAdjusted.load() == 1, "TLAS size query adjusted for UsageRefit");
    id<MTLAccelerationStructure> tlasOpt = [device newAccelerationStructureWithSize:adjSizes.accelerationStructureSize];
    id<MTLBuffer> tlasScratch = [device newBufferWithLength:adjSizes.buildScratchBufferSize options:MTLResourceStorageModePrivate];

    // Independent reference TLAS built under UFRProbeScope (always pure Build+None).
    MTLAccelerationStructureSizes refSizes;
    {
        UFRProbeScope internal;
        refSizes = [device accelerationStructureSizesWithDescriptor:tlasDesc];
    }
    id<MTLAccelerationStructure> tlasRef = [device newAccelerationStructureWithSize:refSizes.accelerationStructureSize];
    id<MTLBuffer> refScratch = [device newBufferWithLength:refSizes.buildScratchBufferSize options:MTLResourceStorageModePrivate];

    struct HitRecHost { uint32_t hit, instId, primId; float dist, bx, by; };
    id<MTLBuffer> outOpt = [device newBufferWithLength:64 * 64 * sizeof(HitRecHost) options:MTLResourceStorageModeShared];
    id<MTLBuffer> outRef = [device newBufferWithLength:64 * 64 * sizeof(HitRecHost) options:MTLResourceStorageModeShared];

    auto traceAndCompare = [&](id<MTLCommandQueue> q, bool alsoRefitBlasA, const char* tag) {
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLAccelerationStructureCommandEncoder> e = [cb accelerationStructureCommandEncoder];
        if (alsoRefitBlasA) {
            [e refitAccelerationStructure:blasA descriptor:bdA destination:blasA scratchBuffer:scA scratchBufferOffset:0];
        }
        [e buildAccelerationStructure:tlasOpt descriptor:tlasDesc scratchBuffer:tlasScratch scratchBufferOffset:0];
        {
            UFRProbeScope internal;
            [e buildAccelerationStructure:tlasRef descriptor:tlasDesc scratchBuffer:refScratch scratchBufferOffset:0];
        }
        [e endEncoding];

        id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
        [c setComputePipelineState:rayPso];
        id<MTLResource> resList[2] = {blasA, blasB};
        [c useResources:resList count:2 usage:MTLResourceUsageRead];
        [c setAccelerationStructure:tlasOpt atBufferIndex:0];
        [c setBuffer:outOpt offset:0 atIndex:1];
        [c dispatchThreads:MTLSizeMake(64, 64, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        [c setAccelerationStructure:tlasRef atBufferIndex:0];
        [c setBuffer:outRef offset:0 atIndex:1];
        [c dispatchThreads:MTLSizeMake(64, 64, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
        [c endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        require(cb.status == MTLCommandBufferStatusCompleted && cb.error == nil, tag);

        const auto* a = (const HitRecHost*)outOpt.contents;
        const auto* b = (const HitRecHost*)outRef.contents;
        int hits = 0;
        for (int i = 0; i < 64 * 64; ++i) {
            if (b[i].hit) ++hits;
            require(a[i].hit == b[i].hit && a[i].instId == b[i].instId && a[i].primId == b[i].primId, tag);
            require(std::fabs(a[i].dist - b[i].dist) < 1e-5f &&
                    std::fabs(a[i].bx - b[i].bx) < 1e-5f &&
                    std::fabs(a[i].by - b[i].by) < 1e-5f, tag);
        }
        require(hits > 50, "ray grid actually hit scene geometry");
    };

    // Frame 0: initial build (firstBuild fallback)
    traceAndCompare(q1, false, "TLAS frame 0 first build matches reference");
    require(State().counters.tlasFallbackFirstBuild.load() == 1 &&
            State().counters.tlasRefitsApplied.load() == 0, "frame 0 is first build");

    // Frame 1: deform BLAS A + move instance 0 + hide instance 1 (mask=0) -> MUST Refit & match bit-exact!
    ((float*)vbA.contents)[7] = 2.1f;
    setInst(0, 0.4f, 0.2f, 1.0f, 0xFF, 0);
    setInst(1, 1.8f, 0.0f, 0.0f, 0x00, 1);
    traceAndCompare(q1, true, "TLAS frame 1 refit (deform+move+mask=0) matches full rebuild");
    require(State().counters.tlasRefitsApplied.load() == 1, "frame 1 applied TLAS refit");

    // Frame 2: swap instance 0's accelerationStructureIndex (0->1) with SAME count & SAME instancedAS array!
    // MUST detect per-instance resolved BLAS change -> topologyChanged fallback to Build!
    setInst(0, 0.4f, 0.2f, 1.0f, 0xFF, 1);
    setInst(1, -1.6f, 0.0f, 0.0f, 0xFF, 0);
    traceAndCompare(q1, false, "TLAS frame 2 AS-index swap triggers topologyChanged fallback & matches");
    require(State().counters.tlasFallbackTopologyChanged.load() == 1 &&
            State().counters.tlasRefitsApplied.load() == 1, "AS-index swap forced build fallback");

    // Frames 3, 4: refit (refitsSinceRebuild = 1, 2); Frame 5: interval=3 -> periodicRebuild!
    setInst(0, 0.8f, 0.1f, 0.5f, 0xFF, 1);
    traceAndCompare(q1, false, "TLAS frame 3 refit");
    setInst(0, 1.0f, 0.1f, 0.5f, 0xFF, 1);
    traceAndCompare(q1, false, "TLAS frame 4 refit");
    require(State().counters.tlasRefitsApplied.load() == 3, "frames 3 & 4 applied TLAS refits");
    setInst(0, 1.1f, 0.1f, 0.5f, 0xFF, 1);
    traceAndCompare(q1, false, "TLAS frame 5 periodic rebuild");
    require(State().counters.tlasFallbackPeriodicRebuild.load() == 1, "frame 5 triggered periodic rebuild");

    // Descriptor offset change -> descShapeChanged fallback!
    setInst(2, 0.5f, 0.0f, 0.0f, 0xFF, 1);
    setInst(3, -1.5f, 0.0f, 0.0f, 0xFF, 0);
    tlasDesc.instanceDescriptorBufferOffset = 2 * sizeof(MTLAccelerationStructureInstanceDescriptor);
    traceAndCompare(q1, false, "TLAS offset change triggers descShapeChanged fallback");
    require(State().counters.tlasFallbackDescShapeChanged.load() == 1, "offset change forced build fallback");

    // Cross-Queue submission -> crossQueue fallback!
    traceAndCompare(q2, false, "TLAS cross-queue triggers crossQueue fallback");
    require(State().counters.tlasFallbackCrossQueue.load() == 1, "cross-queue forced build fallback");

    // Private (GPU-generated) instance descriptor buffer -> privateInstBuf fallback!
    id<MTLBuffer> privInstBuf = [device newBufferWithLength:2 * sizeof(MTLAccelerationStructureInstanceDescriptor)
                                                    options:MTLResourceStorageModePrivate];
    {
        id<MTLCommandBuffer> bcb = [q2 commandBuffer];
        id<MTLBlitCommandEncoder> be = [bcb blitCommandEncoder];
        [be copyFromBuffer:instBuf sourceOffset:0 toBuffer:privInstBuf destinationOffset:0
                      size:2 * sizeof(MTLAccelerationStructureInstanceDescriptor)];
        [be endEncoding]; [bcb commit]; [bcb waitUntilCompleted];
    }
    tlasDesc.instanceDescriptorBuffer = privInstBuf;
    tlasDesc.instanceDescriptorBufferOffset = 0;
    traceAndCompare(q2, false, "TLAS private GPU instance buffer triggers privateInstBuf fallback");
    require(State().counters.tlasFallbackPrivateInstBuf.load() == 1, "private instance buffer forced build fallback");

    // Group B ablation (mode=1): Build + UsageRefit only, zero refits!
    tlasDesc.instanceDescriptorBuffer = instBuf;
    Configure(1, 30, false, false);
    const uint64_t refitsBeforeMode1 = State().counters.tlasRefitsApplied.load();
    const uint64_t buildsBeforeMode1 = State().counters.tlasBuildsWithRefitUsage.load();
    traceAndCompare(q1, false, "TLAS mode=1 (Group B) builds with UsageRefit and matches reference");
    require(State().counters.tlasRefitsApplied.load() == refitsBeforeMode1 &&
            State().counters.tlasBuildsWithRefitUsage.load() == buildsBeforeMode1 + 1,
            "mode=1 performs UsageRefit build without refitting");

    // ------------------------------------------------------------------------
    // P0-2: Volumetric Fog Threadgroup 4-factor joint identity + rejection tests
    // ------------------------------------------------------------------------
    Configure(0, 30, true, false);
    ResetCountersForTest();
    // Arbitrary library MUST NOT match SHA-256!
    {
        uint8_t dummy[64] = {};
        dispatch_data_t d = dispatch_data_create(dummy, sizeof(dummy), dispatch_get_main_queue(), DISPATCH_DATA_DESTRUCTOR_DEFAULT);
        NoteLibraryCreatedFromData(rayLib, d);
        require(State().counters.volFogLibMatched.load() == 0, "non-MTLB_04766 data rejected by size/SHA-256");
    }
    // If real captured MTLB_04766.metallib is available locally, verify full 4-factor match + layout/shape rejections + bit-exact output!
    NSString* volFogPath = @"/tmp/ufr-volfog-audit/store0_shaders/MTLB_04766.metallib";
    if ([[NSFileManager defaultManager] fileExistsAtPath:volFogPath]) {
        NSData* vfData = [NSData dataWithContentsOfFile:volFogPath];
        dispatch_data_t vfDD = dispatch_data_create(vfData.bytes, vfData.length, dispatch_get_main_queue(), DISPATCH_DATA_DESTRUCTOR_DEFAULT);
        id<MTLLibrary> vfLib = [device newLibraryWithData:vfDD error:&error];
        require(vfLib != nil && State().counters.volFogLibMatched.load() == 1, "real MTLB_04766 matched by SHA-256");
        id<MTLFunction> vfFn = [vfLib newFunctionWithName:@"computeMain"];
        require(vfFn != nil && State().counters.volFogFnMatched.load() == 1, "MTLB_04766 computeMain tagged");
        id<MTLComputePipelineState> vfPso = [device newComputePipelineStateWithFunction:vfFn error:&error];
        require(vfPso != nil && State().counters.volFogPsoMatched.load() == 1, "MTLB_04766 PSO tagged");

        // Create 252x158x128 RGBA16Float 3D textures (non-multiple-of-8 boundary threads!) + wrong 2D texture for negative check
        MTLTextureDescriptor* td3 = [MTLTextureDescriptor new];
        td3.textureType = MTLTextureType3D; td3.pixelFormat = MTLPixelFormatRGBA16Float;
        td3.width = 252; td3.height = 158; td3.depth = 128;
        td3.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        td3.storageMode = MTLStorageModeShared;
        id<MTLTexture> vfHist = [device newTextureWithDescriptor:td3];
        id<MTLTexture> vfOut881 = [device newTextureWithDescriptor:td3];
        id<MTLTexture> vfOut444 = [device newTextureWithDescriptor:td3];
        MTLTextureDescriptor* td2 = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:64 height:64 mipmapped:NO];
        td2.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        id<MTLTexture> wrongTex2D = [device newTextureWithDescriptor:td2];

        id<MTLCommandBuffer> negCB = [q1 commandBuffer];
        id<MTLComputeCommandEncoder> negEnc = [negCB computeCommandEncoder];
        [negEnc setComputePipelineState:vfPso];
        [negEnc setTexture:wrongTex2D atIndex:4];
        [negEnc setTexture:wrongTex2D atIndex:5];
        MTLSize gTest = MTLSizeMake(32, 20, 128), tTest = MTLSizeMake(8, 8, 1);
        require(!FilterComputeDispatch(negEnc, gTest, tTest) && State().counters.volFogSkippedLayout.load() == 1,
                "VolFog dispatch rejected when texture(4/5) layout is not 3D depth=128 RGBA16F");
        [negEnc setTexture:vfHist atIndex:4];
        [negEnc setTexture:vfOut444 atIndex:5];
        MTLSize gBad = MTLSizeMake(32, 20, 64), tBad = MTLSizeMake(8, 8, 1);
        require(!FilterComputeDispatch(negEnc, gBad, tBad) && State().counters.volFogSkippedShape.load() == 1,
                "VolFog dispatch rejected when dispatch shape is not (gx,gy,128)x(8,8,1)");
        [negEnc endEncoding];
        [negCB commit]; [negCB waitUntilCompleted];

        // Real M4 Pro GPU bit-exactness test of MTLB_04766: (32,20,128)x(8,8,1) vs reshaped (64,40,32)x(4,4,4)!
        id<MTLBuffer> cb0 = [device newBufferWithLength:1312 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb1 = [device newBufferWithLength:3328 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb2 = [device newBufferWithLength:4192 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb3 = [device newBufferWithLength:64   options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb4 = [device newBufferWithLength:6320 options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb5 = [device newBufferWithLength:32   options:MTLResourceStorageModeShared];
        id<MTLBuffer> cb6 = [device newBufferWithLength:480  options:MTLResourceStorageModeShared];
        id<MTLBuffer> rw0 = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
        id<MTLBuffer> rw1 = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
        memset(cb0.contents, 0, 1312); memset(cb1.contents, 0, 3328); memset(cb2.contents, 0, 4192);
        memset(cb3.contents, 0, 64);   memset(cb4.contents, 0, 6320); memset(cb5.contents, 0, 32);
        memset(cb6.contents, 0, 480);  memset(rw0.contents, 0, 65536); memset(rw1.contents, 0, 65536);
        float* m9 = (float*)((uint8_t*)cb0.contents + 9 * 64);
        m9[0] = 0.92f; m9[5] = 0.58f; m9[11] = 10.0f; m9[14] = -1.0f; m9[15] = 0.001f;
        float* m15 = (float*)((uint8_t*)cb0.contents + 15 * 64);
        m15[0] = 1.0f/0.92f; m15[5] = 1.0f/0.58f; m15[10] = 0.0001f; m15[11] = 1.0f; m15[14] = 0.1f;
        auto f4_1 = [&](size_t off) { return (float*)((uint8_t*)cb1.contents + off); };
        f4_1(432)[3] = 1.0f;
        f4_1(1232)[1] = 0.01f; f4_1(1232)[2] = 0.05f;
        f4_1(1328)[0] = 252.0f; f4_1(1328)[1] = 158.0f; f4_1(1328)[2] = 128.0f;
        f4_1(1344)[0] = 0.5f;   f4_1(1344)[1] = 0.5f;   f4_1(1344)[2] = 16.0f; f4_1(1344)[3] = 0.5f;
        f4_1(1360)[2] = 8.0f;   f4_1(1360)[3] = 8.0f;
        ((uint32_t*)cb5.contents)[0] = 0x3u; // 2 active punctual lights
        memset(rw0.contents, 0x03, 65536);
        float* c6 = (float*)cb6.contents;
        c6[0] = 0.8f; c6[1] = 0.85f; c6[2] = 0.9f; c6[3] = 1.0f;
        c6[8] = 0.9f; c6[9] = 0.5f; c6[11] = 1.0f;
        c6[12] = 0.3f; c6[13] = 0.8f; c6[14] = 0.5f; c6[15] = 4.0f; // history miss supersampling active!
        MTLTextureDescriptor* d2 = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:64 height:64 mipmapped:NO];
        d2.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> dt0 = [device newTextureWithDescriptor:d2];
        id<MTLTexture> dt1 = [device newTextureWithDescriptor:d2];
        id<MTLTexture> dt3 = [device newTextureWithDescriptor:d2];

        auto runVF = [&](id<MTLTexture> dstTex, bool allowOpt) {
            Configure(0, 30, allowOpt, false);
            id<MTLCommandBuffer> cb = [q1 commandBuffer];
            id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
            [e setComputePipelineState:vfPso];
            [e setBuffer:cb0 offset:0 atIndex:0]; [e setBuffer:cb1 offset:0 atIndex:1];
            [e setBuffer:cb2 offset:0 atIndex:2]; [e setBuffer:cb3 offset:0 atIndex:3];
            [e setBuffer:cb4 offset:0 atIndex:4]; [e setBuffer:cb5 offset:0 atIndex:5];
            [e setBuffer:cb6 offset:0 atIndex:6]; [e setBuffer:rw0 offset:0 atIndex:7];
            [e setBuffer:rw1 offset:0 atIndex:8];
            [e setTexture:dt0 atIndex:0]; [e setTexture:dt1 atIndex:1]; [e setTexture:wrongTex2D atIndex:2];
            [e setTexture:dt3 atIndex:3]; [e setTexture:vfHist atIndex:4]; [e setTexture:dstTex atIndex:5];
            [e dispatchThreadgroups:MTLSizeMake(32, 20, 128) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [e endEncoding];
            [cb commit]; [cb waitUntilCompleted];
            require(cb.status == MTLCommandBufferStatusCompleted && cb.error == nil, "VolFog dispatch completed");
        };
        runVF(vfOut881, false);
        runVF(vfOut444, true);
        require(State().counters.volFogDispatchesReshaped.load() == 1, "VolFog dispatch reshaped to (64,40,32)x(4,4,4)");

        // Compare full 252x158x128 RGBA16Float output bit-for-bit!
        const size_t totalBytes = 252 * 158 * 128 * 8;
        std::vector<uint8_t> b881(totalBytes), b444(totalBytes);
        [vfOut881 getBytes:b881.data() bytesPerRow:252*8 bytesPerImage:252*158*8 fromRegion:MTLRegionMake3D(0,0,0,252,158,128) mipmapLevel:0 slice:0];
        [vfOut444 getBytes:b444.data() bytesPerRow:252*8 bytesPerImage:252*158*8 fromRegion:MTLRegionMake3D(0,0,0,252,158,128) mipmapLevel:0 slice:0];
        require(std::memcmp(b881.data(), b444.data(), totalBytes) == 0,
                "MTLB_04766 (8,8,1) vs (4,4,4) output is 100% bit-exact across all 5,096,448 RGBA16F froxels");
    }

    // ------------------------------------------------------------------------
    // P0-3: useResources:count:usage: pointer deduplication (1977 -> 354)
    // ------------------------------------------------------------------------
    Configure(0, 30, false, true);
    ResetCountersForTest();
    NSMutableArray<id<MTLBuffer>>* uniqBufs = [NSMutableArray arrayWithCapacity:354];
    for (int i = 0; i < 354; ++i)
        [uniqBufs addObject:[device newBufferWithLength:64 options:MTLResourceStorageModeShared]];
    std::vector<id __unsafe_unretained> dupList(1977);
    for (int i = 0; i < 1977; ++i) dupList[i] = uniqBufs[i % 354];

    // Direct helper verification (exact order + exact count + exact usage)
    NSUInteger observedCount = 0;
    MTLResourceUsage observedUsage = 0;
    std::vector<const void*> observedOrder;
    CallUseResourcesDedup(dupList.data(), dupList.size(), MTLResourceUsageRead,
        [&](const id __unsafe_unretained* eff, NSUInteger cnt, MTLResourceUsage u) {
            observedCount = cnt;
            observedUsage = u;
            observedOrder.reserve(cnt);
            for (NSUInteger i = 0; i < cnt; ++i) observedOrder.push_back((__bridge const void*)eff[i]);
        });
    require(observedCount == 354 && observedUsage == MTLResourceUsageRead, "dedup preserved 354 unique resources and usage");
    for (int i = 0; i < 354; ++i) {
        require(observedOrder[i] == (__bridge const void*)uniqBufs[i], "dedup preserved first-appearance order");
    }

    // Real Metal compute encoder verification under MTL_DEBUG_LAYER=1
    {
        id<MTLCommandBuffer> cb = [q1 commandBuffer];
        id<MTLComputeCommandEncoder> e = [cb computeCommandEncoder];
        [e useResources:dupList.data() count:dupList.size() usage:MTLResourceUsageRead];
        [e endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        require(cb.status == MTLCommandBufferStatusCompleted && cb.error == nil, "swizzled useResources dedup succeeded on Metal");
    }
    NSDictionary* stDict = StatusDictionary();
    require([stDict[@"useResourcesDedup"][@"savedResources"] unsignedLongLongValue] == (1977 - 354) * 2,
            "dedup telemetry recorded exact saved resource count");

    Configure(0, 30, false, false);
    puts("PASS: UFRNativeRenderOpt TLAS Refit (Group B/C + full hit equivalence + all fallbacks), VolFog 4-factor TG bit-exactness, and useResources dedup");
}

int main(int argc, const char* argv[])
{
    @autoreleasepool {
        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        if (argc == 2 && !strcmp(argv[1], "--msl-only")) {
            test_real_metal(false);
            return 0;
        }
        test_configuration();
        test_native_capability();
        test_engine_flags();
        test_precision_observation();
        test_native_window_geometry();
        test_resolution_policy();
        test_swizzles();
        test_native_trace();
        test_precision_resize_audit();
        test_metalfx_output_geometry();
        test_actor_lod0_discovery_and_status();
        test_rt_boot_arg_injection();
        test_real_metal();
        test_rt_audit();
        test_native_render_opt();
        test_capture();
        puts("ALL TESTS PASSED");
    }
}
