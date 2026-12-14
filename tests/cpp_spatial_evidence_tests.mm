#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <unistd.h>

// Foundation caches its own temporary directory and ignores a later TMPDIR.
// Override the name only in this test translation unit, before including the
// production helper, so even a failed CPU fixture stays in the runner's scope.
static NSString* ufr_cpp_evidence_test_temporary_directory()
{
    const char* directory = getenv("UFR_CPP_EVIDENCE_TEST_TMP");
    if (!directory || directory[0] != '/') {
        fprintf(stderr, "UFR_CPP_EVIDENCE_TEST_TMP must be an absolute runner-owned directory\n");
        exit(2);
    }
    return [NSString stringWithUTF8String:directory];
}
#define NSTemporaryDirectory ufr_cpp_evidence_test_temporary_directory

// CPU-only doubles emulate the documented Metal copies at completion. This
// executable never requests a Metal device, queue, real resource, or GPU work.
static std::atomic<bool> g_test_stopping{false};
static std::atomic<double> g_test_time{100.0};
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };
static bool ufr_runtime_stopping() { return g_test_stopping.load(); }
static double since_start() { return g_test_time.load(); }
static dispatch_queue_t ufr_diagnostics_queue()
{
    static dispatch_queue_t q = dispatch_queue_create("ufr.cpp-evidence-cpu", DISPATCH_QUEUE_SERIAL);
    return q;
}
static std::atomic<unsigned> g_reads{0}, g_spatial_gets{0};
static bool ufr_cpp_spatial_evidence_textures(id, id<MTLTexture>*, id<MTLTexture>*, id<MTLTexture>*);

#if defined(UFR_CPP_SPATIAL_EVIDENCE_RED_BASELINE) || !__has_include("../UFRCPPSpatialEvidence.hpp")
// A missing helper fails an observable copy contract, rather than compilation.
static void ufr_cpp_spatial_evidence_arm(NSString*, double, double) {}
static bool ufr_cpp_spatial_poison_output(id, id<MTLTexture>) { return true; }
static void ufr_cpp_spatial_evidence_commit(id) {}
#else
#define UFR_CPP_SPATIAL_EVIDENCE_TEST_HAS_HELPER 1
#include "../UFRCPPSpatialEvidence.hpp"
#endif

static void require(bool value, const char* reason)
{ if (!value) { fprintf(stderr, "FAIL: %s\n", reason); exit(1); } }
static uint64_t chargedBufferBytes()
{
#if defined(UFR_CPP_SPATIAL_EVIDENCE_TEST_HAS_HELPER)
    return g_ufr_cpp_evidence_live_buffer_bytes.load();
#else
    return 0;
#endif
}

@interface EBuffer : NSObject
@property(nonatomic) NSUInteger length;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic, copy) NSString* label;
@property(nonatomic) void* contents;
@property(nonatomic) uint64_t reservedCaptureBytes;
@end
@implementation EBuffer
- (void)dealloc
{
#if defined(UFR_CPP_SPATIAL_EVIDENCE_TEST_HAS_HELPER)
    require(!_reservedCaptureBytes || g_ufr_cpp_evidence_live_buffer_bytes.load() >= _reservedCaptureBytes,
            "capture reservation remains charged until each staging buffer is destroyed");
#endif
    free(_contents);
}
@end

// NSHashTable's weak table growth retains/autoreleases its existing objects.
// Keep the observer's collection growth completely separate from the buffers:
// these stable probe objects own only zeroing weak references to their targets.
@interface EBufferLifetimeProbe : NSObject
@property(nonatomic, weak) EBuffer* buffer;
@end
@implementation EBufferLifetimeProbe
@end

@interface EDevice : NSObject
@property(nonatomic) unsigned allocations, failAllocation;
@property(nonatomic) NSUInteger maxBufferLength;
@property(nonatomic, strong) NSMutableArray<EBufferLifetimeProbe*>* liveBuffers;
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options;
@end
@implementation EDevice
- (instancetype)init
{ if ((self = [super init])) { _maxBufferLength = 128 * 1024 * 1024; _liveBuffers = [NSMutableArray array]; } return self; }
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    require(g_probeInternal > 0, "staging allocation suppresses observer hooks");
    ++_allocations;
    if (_failAllocation == _allocations) return nil;
    require((options & MTLResourceStorageModeMask) == MTLResourceStorageModeShared, "readback storage is CPU shared");
    require(length <= 32 * 1024 * 1024, "each staging allocation stays below 32 MiB");
    EBuffer* b = [EBuffer new]; b.length = length; b.storageMode = MTLStorageModeShared;
#if defined(UFR_CPP_SPATIAL_EVIDENCE_TEST_HAS_HELPER)
    b.reservedCaptureBytes = g_ufr_cpp_evidence_live_buffer_bytes.load();
#endif
    b.contents = calloc(1, length); require(b.contents != nullptr, "fake CPU allocation succeeded");
    EBufferLifetimeProbe* probe = [EBufferLifetimeProbe new]; probe.buffer = b;
    [_liveBuffers addObject:probe]; return (id<MTLBuffer>)b;
}
@end

@interface ETexture : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic) NSUInteger width, height, depth, arrayLength, mipmapLevelCount, sampleCount;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) MTLTextureType textureType;
@property(nonatomic) MTLTextureUsage usage;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic, getter=isFramebufferOnly) BOOL framebufferOnly;
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) NSMutableData* pixels;
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0));
- (NSMutableData*)pixelStorage;
@end
@implementation ETexture
@synthesize width = _width;
- (NSUInteger)width { ++g_reads; return _width; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0))
{ MTLResourceID result = {(uint64_t)(uintptr_t)(__bridge void*)self}; return result; }
- (NSMutableData*)pixelStorage
{ if (!_pixels) _pixels = [NSMutableData dataWithLength:_width * _height * 4]; return _pixels; }
@end

@class ECB;
@interface EBlit : NSObject
@property(nonatomic, weak) ECB* cb;
- (void)copyFromBuffer:(id<MTLBuffer>)source sourceOffset:(NSUInteger)offset sourceBytesPerRow:(NSUInteger)bpr
  sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)destination
  destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level destinationOrigin:(MTLOrigin)origin;
- (void)copyFromTexture:(id<MTLTexture>)source sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level
  sourceOrigin:(MTLOrigin)origin sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)destination
  destinationOffset:(NSUInteger)offset destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi;
- (void)endEncoding;
@end
@interface ECB : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic, strong) EDevice* device;
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) double GPUStartTime, GPUEndTime;
@property(nonatomic) BOOL retainedReferences, eligible;
@property(nonatomic, strong) ETexture* source;
@property(nonatomic, strong) ETexture* output;
@property(nonatomic, strong) ETexture* drawable;
@property(nonatomic, strong) NSMutableArray* handlers;
@property(nonatomic, strong) NSMutableArray* operations;
@property(nonatomic, strong) NSMutableArray<NSDictionary*>* copies;
@property(nonatomic, strong) NSMutableArray<NSString*>* events;
@property(nonatomic) unsigned blits, openEncoders;
- (id<MTLBlitCommandEncoder>)blitCommandEncoder;
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler;
- (void)complete;
@end
@implementation ECB
@synthesize status = _status;
- (instancetype)init
{
    if ((self = [super init])) {
        _label = @"actual-game-cb-cpu-double"; _GPUStartTime = 11; _GPUEndTime = 11.002;
        _eligible = YES; _handlers = [NSMutableArray array]; _operations = [NSMutableArray array];
        _copies = [NSMutableArray array]; _events = [NSMutableArray array];
    } return self;
}
- (MTLCommandBufferStatus)status { ++g_reads; return _status; }
- (id<MTLBlitCommandEncoder>)blitCommandEncoder
{
    require(g_probeInternal > 0, "own blit encoder bypasses the framework observer");
    require(_handlers.count > 0, "cleanup handler exists before the first encoded blit");
    require(_openEncoders == 0, "only one encoder is open");
    ++_blits; ++_openEncoders; [_events addObject:@"blit-open"];
    EBlit* e = [EBlit new]; e.cb = self; return (id<MTLBlitCommandEncoder>)e;
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler
{ require(_status == MTLCommandBufferStatusNotEnqueued, "handler registers before original commit"); [_events addObject:@"handler"]; [_handlers addObject:[handler copy]]; }
- (void)complete
{
    for (void (^op)(void) in _operations) op();
    [_operations removeAllObjects];
    if (_status != MTLCommandBufferStatusError) _status = MTLCommandBufferStatusCompleted;
    NSArray* handlers = [_handlers copy]; [_handlers removeAllObjects];
    for (MTLCommandBufferHandler handler in handlers) handler((id<MTLCommandBuffer>)self);
}
@end
@implementation EBlit
- (void)copyFromBuffer:(id<MTLBuffer>)source sourceOffset:(NSUInteger)offset sourceBytesPerRow:(NSUInteger)bpr
  sourceBytesPerImage:(NSUInteger)bpi sourceSize:(MTLSize)size toTexture:(id<MTLTexture>)destination
  destinationSlice:(NSUInteger)slice destinationLevel:(NSUInteger)level destinationOrigin:(MTLOrigin)origin
{
    require(offset == 0 && slice == 0 && level == 0 && origin.x == 0 && origin.y == 0 && origin.z == 0,
            "poison upload uses exact level zero and zero offsets");
    require(size.depth == 1 && bpr % 256 == 0 && bpi == bpr * size.height, "upload has checked padded row geometry");
    [_cb.events addObject:@"upload-poison"];
    [_cb.copies addObject:@{ @"role": @"upload", @"bpr": @(bpr), @"bpi": @(bpi), @"width": @(size.width), @"height": @(size.height) }];
    __weak EBuffer* weakSource = (EBuffer*)source; __weak ETexture* weakDestination = (ETexture*)destination;
    [_cb.operations addObject:[^{
        EBuffer* s = weakSource; ETexture* d = weakDestination;
        require(s && d, "unretained-reference CB still has poison resources until completion");
        uint8_t* pixels = (uint8_t*)d.pixelStorage.mutableBytes;
        for (NSUInteger y = 0; y < size.height; ++y) memcpy(pixels + y * size.width * 4, (uint8_t*)s.contents + y * bpr, size.width * 4);
    } copy]];
}
- (void)copyFromTexture:(id<MTLTexture>)source sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level
  sourceOrigin:(MTLOrigin)origin sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)destination
  destinationOffset:(NSUInteger)offset destinationBytesPerRow:(NSUInteger)bpr destinationBytesPerImage:(NSUInteger)bpi
{
    require(offset == 0 && slice == 0 && level == 0 && origin.x == 0 && origin.y == 0 && origin.z == 0,
            "readback copies the actual full level zero texture");
    require(size.depth == 1 && bpr % 256 == 0 && bpi == bpr * size.height, "readback has checked padded row geometry");
    [_cb.events addObject:@"read-texture"];
    [_cb.copies addObject:@{ @"role": @"read", @"source": [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)source],
                            @"bpr": @(bpr), @"bpi": @(bpi), @"width": @(size.width), @"height": @(size.height) }];
    __weak ETexture* weakSource = (ETexture*)source; __weak EBuffer* weakDestination = (EBuffer*)destination;
    [_cb.operations addObject:[^{
        ETexture* s = weakSource; EBuffer* d = weakDestination;
        require(s && d, "unretained-reference CB still has captured resources until completion");
        const uint8_t* pixels = (const uint8_t*)s.pixelStorage.bytes;
        for (NSUInteger y = 0; y < size.height; ++y) memcpy((uint8_t*)d.contents + y * bpr, pixels + y * size.width * 4, size.width * 4);
    } copy]];
}
- (void)endEncoding { require(_cb.openEncoders == 1, "original own encoder end closes exactly once"); --_cb.openEncoders; [_cb.events addObject:@"blit-end"]; }
@end

static bool ufr_cpp_spatial_evidence_textures(id cb, id<MTLTexture>* source, id<MTLTexture>* output, id<MTLTexture>* drawable)
{
    ++g_spatial_gets;
    ECB* c = cb; if (!c.eligible) return false;
    *source = (id<MTLTexture>)c.source; *output = (id<MTLTexture>)c.output; *drawable = (id<MTLTexture>)c.drawable;
    return true;
}
static ETexture* texture(EDevice* device, NSUInteger w, NSUInteger h, MTLPixelFormat format, MTLTextureUsage usage)
{
    ETexture* t = [ETexture new]; t.width = w; t.height = h; t.depth = 1; t.arrayLength = 1;
    t.mipmapLevelCount = 1; t.sampleCount = 1; t.textureType = MTLTextureType2D; t.pixelFormat = format;
    t.usage = usage; t.storageMode = MTLStorageModePrivate; t.device = (id<MTLDevice>)device; t.label = @"bounded-public-label";
    return t;
}
static ECB* fixture()
{
    ECB* cb = [ECB new]; cb.device = [EDevice new];
    cb.source = texture(cb.device, 2016, 1260, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget);
    cb.output = texture(cb.device, 3024, 1890, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite);
    cb.drawable = texture(cb.device, 3024, 1890, MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget);
    return cb;
}
static void arm(NSString* tag) { g_test_time = 100; ufr_cpp_spatial_evidence_arm(tag, 100, 105); }
static void drain() { dispatch_sync(ufr_diagnostics_queue(), ^{}); }
static NSUInteger liveBufferCount(EDevice* device)
{
    @autoreleasepool {
        NSUInteger count = 0;
        for (EBufferLifetimeProbe* probe in device.liveBuffers) if (probe.buffer) ++count;
        return count;
    }
}
static void trackingIsNonOwning()
{
    // More than three objects reproduces the former weak NSHashTable growth
    // bug. Check before this surrounding pool drains; the tracker must never
    // extend the resource lifetime being measured by the production tests.
    @autoreleasepool {
        EDevice* device = [EDevice new]; UFRProbeScope internal;
        id<MTLBuffer> __strong owners[5] = {};
        for (unsigned i = 0; i < 5; ++i)
            owners[i] = [device newBufferWithLength:4 options:MTLResourceStorageModeShared];
        require(liveBufferCount(device) == 5, "five independent buffers are observable");
        for (unsigned i = 0; i < 5; ++i) owners[i] = nil;
        require(liveBufferCount(device) == 0, "tracking collection growth adds no autorelease buffer owners");
    }
}
static NSString* path(NSString* tag, NSString* role)
{ return [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"ufr-cpp-fx-pixels-%@-%d-%@", tag, (int)getpid(), role]]; }
static NSDictionary* metadata(NSString* tag)
{
    NSData* d = [NSData dataWithContentsOfFile:path(tag, @"metadata.json")];
    require(d != nil, "evidence has a completed metadata file");
    NSDictionary* json = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil];
    require([json isKindOfClass:[NSDictionary class]], "metadata is a JSON dictionary"); return json;
}
static void noRaw(NSString* tag)
{
    for (NSString* role in @[ @"poisonBefore", @"source", @"output", @"drawable" ])
        require(![[NSFileManager defaultManager] fileExistsAtPath:path(tag, [role stringByAppendingString:@".raw"])], "failure/stop publishes no pixel RAW files");
}
static void fill(ETexture* t, uint32_t word)
{
    uint32_t* bytes = (uint32_t*)t.pixelStorage.mutableBytes;
    for (NSUInteger i = 0, n = t.width * t.height; i < n; ++i) bytes[i] = word;
}
static void scaler(ECB* cb)
{
    // This CPU stage represents the independently owned genuine scaler boundary.
    // It sits after the helper upload/before-copy and before helper final copies.
    __weak ETexture* out = cb.output; __weak ETexture* drawable = cb.drawable;
    [cb.operations addObject:[^{ fill(out, 0xff2b2015); fill(drawable, 0xff5a3c1e); } copy]];
    fill(cb.source, 0x2c21160b);
}
static void poisonedCommit(ECB* cb, NSString* tag)
{
    arm(tag); require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "armed poison setup succeeds");
    scaler(cb); ufr_cpp_spatial_evidence_commit(cb);
}

static void defaultGates()
{
    ECB* cb = fixture(); unsigned before = g_reads;
    require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "unarmed helper accepts original encoding");
    ufr_cpp_spatial_evidence_commit(cb);
    require(g_reads == before && cb.blits == 0 && cb.device.allocations == 0 && g_spatial_gets == 0,
            "default OFF does no ObjC metadata, getter, association work or allocation");
    arm(@"gated"); g_probeInternal = 1; before = g_reads;
    require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "internal encoding bypasses evidence");
    ufr_cpp_spatial_evidence_commit(cb); g_probeInternal = 0;
    require(g_reads == before && cb.blits == 0, "internal gate precedes ObjC work");
    g_test_stopping = true; before = g_reads;
    require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "stopping accepts original encoding");
    ufr_cpp_spatial_evidence_commit(cb); g_test_stopping = false;
    require(g_reads == before && cb.blits == 0, "stopping gate precedes ObjC work");
    g_test_time = 106; before = g_reads;
    require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "expired arm does no GPU work");
    require(g_reads == before && cb.blits == 0, "expired window is atomic-only");
    for (NSString* tag in @[ @"", @"../bad", @"bad tag", @"中文", @"01234567890123456789012345678901234567890" ]) {
        ufr_cpp_spatial_evidence_arm(tag, 100, 105); g_test_time = 100;
        require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "invalid tag disables evidence");
    }
    for (double duration : {2.99, 30.01}) { ufr_cpp_spatial_evidence_arm(@"bad-window", 100, 100 + duration); require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "invalid window disables evidence"); }
    require(cb.device.allocations == 0, "invalid tags/windows allocate nothing");
}

static void successfulPixels()
{
    ECB* cb = fixture();
    poisonedCommit(cb, @"pixels");
    // Removing upload, changing its order, or binding a replacement source makes
    // these independently specified Metal-call arguments and RAW contents fail.
    require(cb.blits == 2 && cb.copies.count == 5, "exactly one poison blit and one precommit readback blit are encoded");
    require([cb.events[0] isEqual:@"handler"] && [cb.events[2] isEqual:@"upload-poison"] && [cb.events[3] isEqual:@"read-texture"],
            "cleanup precedes poison upload which precedes GPU before-copy");
    require([cb.copies[0][@"bpr"] unsignedIntegerValue] == 12288 && [cb.copies[0][@"bpi"] unsignedIntegerValue] == 23224320,
            "3024-wide RGBA poison uses independently calculated 256-aligned row pitch");
    require([cb.copies[2][@"bpr"] unsignedIntegerValue] == 8192 && [cb.copies[2][@"bpi"] unsignedIntegerValue] == 10321920,
            "2016-wide source uses independently calculated 256-aligned row pitch");
    NSString* sourcePointer = [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)cb.source];
    require([cb.copies[2][@"source"] isEqual:sourcePointer], "readback copies the actual getter source pointer");
    unsigned copies = (unsigned)cb.copies.count; ufr_cpp_spatial_evidence_commit(cb);
    require(cb.copies.count == copies && cb.handlers.count == 1, "repeated precommit is idempotent with one cleanup handler");
    require(liveBufferCount(cb.device) == 5, "all five buffers survive an unretained-reference command buffer");
    [cb complete];
    drain();
    NSDictionary* json = metadata(@"pixels");
    require([json[@"rawFiles"] count] == 4 && [json[@"status"] isEqual:@"completed"], "only completed valid GPU evidence publishes four roles");
    require([json[@"byteBudget"][@"rawBytes"] unsignedLongLongValue] == 79994880,
            "four padded RAW vectors are independently calculated below 96 MiB");
    NSData* before = [NSData dataWithContentsOfFile:path(@"pixels", @"poisonBefore.raw")];
    NSData* source = [NSData dataWithContentsOfFile:path(@"pixels", @"source.raw")];
    NSData* output = [NSData dataWithContentsOfFile:path(@"pixels", @"output.raw")];
    NSData* drawable = [NSData dataWithContentsOfFile:path(@"pixels", @"drawable.raw")];
    require(before.length == 23224320 && source.length == 10321920 && output.length == 23224320 && drawable.length == 23224320,
            "RAW files contain documented padded vectors and correct lengths");
    // Fixed, hand-checked hash outputs: metadata documents the independent recipe.
    const uint8_t first[] = {0x52, 0xe5, 0xfc, 0x3f};
    const uint8_t next[] = {0x18, 0x9f, 0xa2, 0x3f};
    require(memcmp(before.bytes, first, 4) == 0 && memcmp((const uint8_t*)before.bytes + 4, next, 4) == 0,
            "before vector contains actual uploaded deterministic poison");
    const uint8_t sourceFirst[] = {11, 22, 33, 44}, outFirst[] = {21, 32, 43, 255}, drawFirst[] = {30, 60, 90, 255};
    require(memcmp(source.bytes, sourceFirst, 4) == 0 && memcmp(output.bytes, outFirst, 4) == 0 && memcmp(drawable.bytes, drawFirst, 4) == 0,
            "same-CB snapshots preserve source, actual scaler output and actual BGRA drawable channels");
    for (NSUInteger i = 3024 * 4; i < 12288; ++i) require(((const uint8_t*)before.bytes)[i] == 0, "padding bytes are deterministic zero");
    require(liveBufferCount(cb.device) == 0, "all staging buffers release after queued writes");
}

static void sharedDrawableReadback()
{
    @autoreleasepool {
        ECB* cb = fixture(); cb.drawable.storageMode = MTLStorageModeShared;
        require(cb.source.storageMode == MTLStorageModePrivate && cb.output.storageMode == MTLStorageModePrivate,
                "Shared drawable fixture keeps the actual source and scaler output Private");
        poisonedCommit(cb, @"shared-drawable");
        require(cb.blits == 2 && cb.copies.count == 5,
                "same-device non-framebuffer-only Shared BGRA drawable receives final GPU blit readback");
        NSString* pointer = [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)cb.drawable];
        require([cb.copies[4][@"source"] isEqual:pointer], "Shared readback copies the actual Spatial getter drawable");
        [cb complete]; drain();
        NSDictionary* json = metadata(@"shared-drawable");
        require([json[@"status"] isEqual:@"completed"] && [json[@"rawFiles"] count] == 4 &&
                [json[@"drawable"][@"storageMode"] unsignedIntegerValue] == 0 &&
                [json[@"drawable"][@"pixelFormat"] unsignedIntegerValue] == 80 &&
                [json[@"source"][@"storageMode"] unsignedIntegerValue] == 2 &&
                [json[@"output"][@"storageMode"] unsignedIntegerValue] == 2,
                "Shared drawable evidence publishes its real BGRA storage metadata while source and output stay Private");
        NSData* drawable = [NSData dataWithContentsOfFile:path(@"shared-drawable", @"drawable.raw")];
        const uint8_t first[] = {30, 60, 90, 255};
        require(drawable.length == 23224320 && memcmp(drawable.bytes, first, 4) == 0,
                "Shared drawable RAW contains the actual same-command-buffer BGRA pixels");
        require(liveBufferCount(cb.device) == 0 && chargedBufferBytes() == 0,
                "Shared drawable readback releases all buffers before returning the reservation");
    }
}

static void spatialOutputUsage()
{
    // Literal Metal usage values independently describe compute output (3),
    // raster output (5, observed from the genuine Apple scaler), or both (7).
    for (NSUInteger usage : {3u, 5u, 7u}) @autoreleasepool {
        ECB* cb = fixture(); cb.output.usage = (MTLTextureUsage)usage;
        cb.drawable.storageMode = MTLStorageModeShared;
        NSString* tag = [NSString stringWithFormat:@"output-usage-%lu", (unsigned long)usage];
        arm(tag);
        require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output),
                "ShaderRead plus ShaderWrite or RenderTarget output permits the poison GPU blit");
        scaler(cb); ufr_cpp_spatial_evidence_commit(cb);
        require(cb.blits == 2 && cb.copies.count == 5,
                "compute or raster spatial output usage permits the full final GPU readback");
        NSString* pointer = [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)cb.output];
        require([cb.copies[3][@"source"] isEqual:pointer], "output usage support reads the actual Spatial scaler output");
        [cb complete]; drain();
        NSDictionary* json = metadata(tag);
        require([json[@"status"] isEqual:@"completed"] && [json[@"rawFiles"] count] == 4 &&
                [json[@"output"][@"usage"] unsignedIntegerValue] == usage &&
                [json[@"output"][@"storageMode"] unsignedIntegerValue] == 2,
                "raster and compute output metadata preserves its exact usage and Private storage");
        NSData* pixels = [NSData dataWithContentsOfFile:path(tag, @"output.raw")];
        const uint8_t first[] = {21, 32, 43, 255};
        require(pixels.length == 23224320 && memcmp(pixels.bytes, first, 4) == 0,
                "each supported output usage writes actual same-command-buffer RGBA pixels");
        require(liveBufferCount(cb.device) == 0 && chargedBufferBytes() == 0,
                "raster and compute output readback releases all buffers before its reservation");
    }
}

static void invalidOutput()
{
    for (unsigned variant = 0; variant < 11; ++variant) @autoreleasepool {
        ECB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"invalid-%u", variant]; arm(tag);
        switch (variant) {
            case 0: cb.output.pixelFormat = MTLPixelFormatBGRA8Unorm; break;
            case 1: cb.output.width = 3023; break;
            case 2: cb.output.framebufferOnly = YES; break;
            case 3: cb.output.storageMode = MTLStorageModeMemoryless; break;
            case 4: cb.output.sampleCount = 4; break;
            case 5: cb.output.usage = MTLTextureUsageShaderWrite; break;
            case 6: cb.output.textureType = MTLTextureType3D; break;
            case 7: cb.device.maxBufferLength = 1024; break;
            case 8: cb.output.storageMode = MTLStorageModeShared; break;
            case 9: cb.output.usage = MTLTextureUsageShaderRead; break;
            case 10: cb.output.usage = MTLTextureUsageRenderTarget; break;
        }
        require(!ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "invalid output/cap rejects poison setup");
        require(cb.blits == 0 && cb.device.allocations == 0, "invalid texture/cap emits no GPU copies or staging allocations");
        [cb complete]; drain(); noRaw(tag);
    }
}

static void stagingFailures()
{
    for (unsigned allocation : {1u, 2u, 3u, 5u}) @autoreleasepool {
        ECB* cb = fixture(); cb.device.failAllocation = allocation;
        NSString* tag = [NSString stringWithFormat:@"allocation-%u", allocation]; arm(tag);
        bool poison = ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output);
        if (allocation <= 2) require(!poison && cb.blits == 0, "poison allocation failure prevents original graft");
        else { require(poison, "poison resources were available"); ufr_cpp_spatial_evidence_commit(cb); require(cb.blits == 1, "readback allocation failure adds no partial final blit"); }
        [cb complete]; drain(); noRaw(tag);
        require(liveBufferCount(cb.device) == 0, "allocation failure releases all successfully allocated resources");
    }
}

static void rawWriteFailure()
{
    @autoreleasepool {
        NSString* tag = @"raw-write-failure";
        NSFileManager* files = [NSFileManager defaultManager];
        NSString* blocked = path(tag, @"output.raw");
        require([files createDirectoryAtPath:blocked withIntermediateDirectories:NO attributes:nil error:nil],
                "write failure fixture creates its runner-owned blocking directory");
        NSData* sentinel = [@"preexisting-unwritten-role" dataUsingEncoding:NSUTF8StringEncoding];
        NSString* marker = [blocked stringByAppendingPathComponent:@"marker"];
        require([sentinel writeToFile:marker atomically:YES] &&
                [sentinel writeToFile:path(tag, @"drawable.raw") atomically:YES], "write failure fixture stores its sentinels");
        ECB* cb = fixture(); poisonedCommit(cb, tag); [cb complete]; drain();
        NSDictionary* json = metadata(tag);
        require([json[@"status"] isEqual:@"failed"] && [json[@"failure"] isEqual:@"raw-write-failed"] &&
                [json[@"rawFiles"] count] == 0, "failed RAW write publishes failure metadata without a partial capture");
        require(![files fileExistsAtPath:path(tag, @"poisonBefore.raw")] &&
                ![files fileExistsAtPath:path(tag, @"source.raw")], "failed writer removes only its earlier successful RAW writes");
        require([[NSData dataWithContentsOfFile:marker] isEqualToData:sentinel] &&
                [[NSData dataWithContentsOfFile:path(tag, @"drawable.raw")] isEqualToData:sentinel],
                "failed writer preserves paths it did not successfully write");
        require(liveBufferCount(cb.device) == 0 && chargedBufferBytes() == 0,
                "RAW write failure destroys staging owners before releasing the reservation");
    }
}

static void finalEvidenceRejects()
{
    for (unsigned variant = 0; variant < 19; ++variant) @autoreleasepool {
        ECB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"final-invalid-%u", variant]; arm(tag);
        require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output), "poison setup before final validation succeeds");
        switch (variant) {
            case 0: cb.eligible = NO; break;
            case 1: cb.source.pixelFormat = MTLPixelFormatRGBA8Unorm_sRGB; break;
            case 2: cb.source.height = 1259; break;
            case 3: cb.drawable.framebufferOnly = YES; break;
            case 4: cb.drawable.pixelFormat = MTLPixelFormatRGBA8Unorm; break;
            case 5: cb.output = texture(cb.device, 3024, 1890, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite); break;
            case 6: cb.source.storageMode = MTLStorageModeShared; break;
            case 7: cb.output.storageMode = MTLStorageModeShared; break;
            case 8: cb.drawable.storageMode = MTLStorageModeManaged; break;
            case 9: cb.drawable.storageMode = MTLStorageModeMemoryless; break;
            case 10: cb.drawable.storageMode = MTLStorageModeShared; cb.drawable.framebufferOnly = YES; break;
            case 11: cb.drawable.storageMode = MTLStorageModeShared; cb.drawable.device = (id<MTLDevice>)[EDevice new]; break;
            case 12: cb.drawable.storageMode = MTLStorageModeShared; cb.drawable.usage = MTLTextureUsageShaderRead; break;
            case 13: cb.drawable.storageMode = MTLStorageModeShared; cb.drawable.sampleCount = 4; break;
            case 14: cb.drawable.storageMode = MTLStorageModeShared; cb.drawable.pixelFormat = MTLPixelFormatRGBA8Unorm; break;
            case 15: cb.output.usage = MTLTextureUsageShaderRead; break;
            case 16: cb.output.usage = MTLTextureUsageRenderTarget; break;
            case 17: cb.source.usage = MTLTextureUsageShaderWrite; break;
            case 18: cb.source.usage = MTLTextureUsageRenderTarget; break;
        }
        ufr_cpp_spatial_evidence_commit(cb);
        require(cb.blits == 1 && cb.device.allocations == 2, "unsafe final getter/geometry/pointer adds no readback encoder");
        [cb complete]; drain(); noRaw(tag); require(liveBufferCount(cb.device) == 0, "rejected final evidence releases poison buffers");
    }
}

static void completionErrors()
{
    for (unsigned variant = 0; variant < 4; ++variant) @autoreleasepool {
        ECB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"completion-invalid-%u", variant]; poisonedCommit(cb, tag);
        switch (variant) {
            case 0: cb.status = MTLCommandBufferStatusError; break;
            case 1: cb.error = [NSError errorWithDomain:@"cpu-test" code:7 userInfo:nil]; break;
            case 2: cb.GPUEndTime = 0; break;
            case 3: cb.GPUStartTime = NAN; break;
        }
        [cb complete]; drain(); noRaw(tag); NSDictionary* json = metadata(tag);
        require([json[@"rawFiles"] count] == 0 && [json[@"status"] isEqual:@"failed"], "bad completion emits bounded failure JSON without RAW arrays");
        require(liveBufferCount(cb.device) == 0, "bad completion drops all retained buffers");
    }
}

static void lifetimeAndGeneration()
{
    @autoreleasepool {
        ECB* first = fixture(); arm(@"old"); require(ufr_cpp_spatial_poison_output(first, (id<MTLTexture>)first.output), "old generation poison succeeds");
        ECB* second = fixture(); arm(@"budget");
        require(!ufr_cpp_spatial_poison_output(second, (id<MTLTexture>)second.output), "in-flight old generation consumes the global 128 MiB staging budget");
        require(second.device.allocations == 0 && liveBufferCount(first.device) == 2, "re-arm retains old GPU resources and allocates no over-budget buffers");
        [first complete]; [second complete]; drain(); noRaw(@"old");
        require(liveBufferCount(first.device) == 0, "old completion releases its resources despite generation suppression");
        arm(@"same-cb-new-arm"); unsigned allocations = first.device.allocations;
        require(!ufr_cpp_spatial_poison_output(first, (id<MTLTexture>)first.output), "old associated command buffer cannot be reused by a new arm");
        require(first.device.allocations == allocations, "stale CB rejection cannot reallocate");
    }
    @autoreleasepool {
        EDevice* device;
        __weak ECB* weakCB;
        @autoreleasepool {
            ECB* abandoned = fixture(); device = abandoned.device; weakCB = abandoned;
            arm(@"abandoned"); require(ufr_cpp_spatial_poison_output(abandoned, (id<MTLTexture>)abandoned.output), "abandoned CB poison setup succeeds");
            require(liveBufferCount(device) == 2, "abandoned uncommitted CB initially owns buffers");
            abandoned = nil;
        }
        require(weakCB == nil && liveBufferCount(device) == 0, "uncommitted CB deallocation has no CB-block-record cycle or staging leak");
    }
    @autoreleasepool {
        ECB* cb = fixture(); poisonedCommit(cb, @"stop-completion"); g_test_stopping = true;
        [cb complete]; drain(); g_test_stopping = false; noRaw(@"stop-completion");
        require(liveBufferCount(cb.device) == 0, "stopping completion still releases all GPU resources");
    }
    @autoreleasepool {
        dispatch_semaphore_t unblock = dispatch_semaphore_create(0);
        dispatch_async(ufr_diagnostics_queue(), ^{ dispatch_semaphore_wait(unblock, DISPATCH_TIME_FOREVER); });
        ECB* cb = fixture(); poisonedCommit(cb, @"queued-stop"); [cb complete];
        require(liveBufferCount(cb.device) == 4 && chargedBufferBytes() == 103219200,
                "queued no-copy RAW payload owns four readbacks and the entire reservation until its write runs");
        g_test_stopping = true; dispatch_semaphore_signal(unblock); drain(); g_test_stopping = false;
        noRaw(@"queued-stop"); require(liveBufferCount(cb.device) == 0 && chargedBufferBytes() == 0,
                "late stopping suppresses queued writes and releases staging owners before the reservation");
    }
    @autoreleasepool {
        dispatch_semaphore_t unblock = dispatch_semaphore_create(0);
        dispatch_async(ufr_diagnostics_queue(), ^{ dispatch_semaphore_wait(unblock, DISPATCH_TIME_FOREVER); });
        ECB* cb = fixture(); poisonedCommit(cb, @"queued-old"); [cb complete]; arm(@"fresh");
        ECB* fresh = fixture();
        require(!ufr_cpp_spatial_poison_output(fresh, (id<MTLTexture>)fresh.output) && fresh.device.allocations == 0,
                "queued writer reservation prevents a new arm from exceeding the global buffer budget");
        dispatch_semaphore_signal(unblock); drain(); noRaw(@"queued-old");
        require(liveBufferCount(cb.device) == 0 && chargedBufferBytes() == 0,
                "new arm suppresses old queued write and releases its owners before the reservation");
        [fresh complete]; drain(); noRaw(@"fresh");
    }
}

static void oneCBClaim()
{
    ECB* first = fixture(); ECB* second = fixture(); arm(@"one-cb");
    require(ufr_cpp_spatial_poison_output(first, (id<MTLTexture>)first.output), "first eligible CB claims the arm");
    unsigned allocations = first.device.allocations;
    require(ufr_cpp_spatial_poison_output(first, (id<MTLTexture>)first.output), "duplicate poison call is safe");
    require(first.device.allocations == allocations && first.blits == 1, "duplicate poison never uploads twice");
    require(ufr_cpp_spatial_poison_output(second, (id<MTLTexture>)second.output), "remaining CBs use original path");
    unsigned gets = g_spatial_gets; ufr_cpp_spatial_evidence_commit(second);
    require(second.blits == 0 && second.device.allocations == 0 && g_spatial_gets == gets, "nonselected CBs do no getter or evidence GPU work");
    [first complete]; drain();
}

static void recycledCBClaim()
{
    ECB* cb = fixture(); poisonedCommit(cb, @"recycled-cb"); [cb complete]; drain();
    NSData* published = [NSData dataWithContentsOfFile:path(@"recycled-cb", @"metadata.json")];
    const unsigned allocations = cb.device.allocations, blits = cb.blits;
    // A Metal pool can return a new CB at the consumed object's address.
    // Clearing its association models that new object's lack of our record.
    objc_setAssociatedObject(cb, &g_ufr_cpp_evidence_record_key, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    cb.status = MTLCommandBufferStatusNotEnqueued;
    require(ufr_cpp_spatial_poison_output(cb, (id<MTLTexture>)cb.output),
            "a recycled consumed CB address preserves normal FX rendering");
    require(cb.device.allocations == allocations && cb.blits == blits && chargedBufferBytes() == 0,
            "a consumed arm cannot allocate or poison a recycled CB address");
    ufr_cpp_spatial_evidence_commit(cb); drain();
    require([published isEqual:[NSData dataWithContentsOfFile:path(@"recycled-cb", @"metadata.json")]],
            "a recycled CB address cannot overwrite the completed pixel evidence");
}

int main()
{
    @autoreleasepool {
        trackingIsNonOwning();
        defaultGates();
        @autoreleasepool { successfulPixels(); }
        sharedDrawableReadback();
        spatialOutputUsage();
        invalidOutput(); stagingFailures(); rawWriteFailure(); finalEvidenceRejects(); completionErrors(); lifetimeAndGeneration();
        @autoreleasepool { oneCBClaim(); }
        @autoreleasepool { recycledCBClaim(); }
        require(chargedBufferBytes() == 0, "all CPU scenarios leave no staging reservation");
        fprintf(stdout, "PASS: cpp spatial evidence CPU contracts (no actual GPU objects)\n");
    } return 0;
}
