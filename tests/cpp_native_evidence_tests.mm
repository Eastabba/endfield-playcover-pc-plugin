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

static void require(bool value, const char* reason)
{ if (!value) { fprintf(stderr, "FAIL: %s\n", reason); exit(1); } }
static NSString* nativeTestTemporaryDirectory()
{
    const char* directory = getenv("UFR_CPP_NATIVE_TEST_TMP");
    require(directory && directory[0] == '/', "runner supplies its own absolute temporary directory");
    return [NSString stringWithUTF8String:directory];
}
#define NSTemporaryDirectory nativeTestTemporaryDirectory
static std::atomic<bool> g_test_stopping{false};
static std::atomic<double> g_test_time{100};
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };
static bool ufr_runtime_stopping() { return g_test_stopping.load(); }
static double since_start() { return g_test_time.load(); }
static dispatch_queue_t ufr_diagnostics_queue()
{
    static dispatch_queue_t queue = dispatch_queue_create("ufr.cpp-native-cpu", DISPATCH_QUEUE_SERIAL);
    return queue;
}
static std::atomic<unsigned> g_reads{0}, g_gpu_time_reads{0}, g_buffer_reads{0}, g_buffer_destructions{0};

#if defined(UFR_CPP_NATIVE_EVIDENCE_RED_BASELINE) || !__has_include("../UFRCPPNativeEvidence.hpp")
static void ufr_cpp_native_pixels_arm(NSString*, double, double) {}
static bool ufr_cpp_native_evidence_requested() { return false; }
static void ufr_cpp_native_evidence_note_final(id, id<MTLTexture>, id<MTLTexture>, NSDictionary*) {}
static void ufr_cpp_native_evidence_commit(id) {}
#else
#define UFR_CPP_NATIVE_TEST_HELPER 1
#include "../UFRCPPNativeEvidence.hpp"
#endif
static uint64_t charged()
{
#if defined(UFR_CPP_NATIVE_TEST_HELPER)
    return g_ufr_cpp_native_live_buffer_bytes.load();
#else
    return 0;
#endif
}

@interface NBuffer : NSObject
@property(nonatomic) NSUInteger length;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic) void* contents;
- (void*)rawBytes;
@end
@implementation NBuffer
@synthesize contents = _contents;
- (void*)contents { ++g_buffer_reads; return _contents; }
- (void*)rawBytes { return _contents; }
- (void)dealloc
{
    require(charged() == 46448640, "reservation stays charged until every staging owner is destroyed");
    ++g_buffer_destructions; free(_contents);
}
@end
@interface NBufferProbe : NSObject
@property(nonatomic, weak) NBuffer* buffer;
@end
@implementation NBufferProbe
@end
@class NCB;
@interface NDevice : NSObject
@property(nonatomic) NSUInteger maxBufferLength;
@property(nonatomic) unsigned allocations, failAllocation, throwAllocation;
@property(nonatomic, weak) NCB* cb;
@property(nonatomic, strong) NSMutableArray<NBufferProbe*>* probes;
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options;
@end
@interface NTexture : NSObject
@property(nonatomic) NSUInteger width, height, depth, arrayLength, mipmapLevelCount, sampleCount;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) MTLTextureType textureType;
@property(nonatomic) MTLTextureUsage usage;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic, getter=isFramebufferOnly) BOOL framebufferOnly;
@property(nonatomic, getter=isAliasable) BOOL aliasable;
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) id<MTLTexture> parentTexture;
@property(nonatomic, strong) id<MTLBuffer> buffer;
@property(nonatomic) uint64_t resourceID;
@property(nonatomic) BOOL throwWidth;
@property(nonatomic, strong) NSMutableData* pixels;
- (NSMutableData*)pixelStorage;
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0));
@end
@implementation NTexture
@synthesize width = _width;
- (NSUInteger)width
{ ++g_reads; if (_throwWidth) @throw [NSException exceptionWithName:@"fixture" reason:@"width" userInfo:nil]; return _width; }
- (NSMutableData*)pixelStorage
{ if (!_pixels) _pixels = [NSMutableData dataWithLength:_width * _height * 4]; return _pixels; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0))
{ MTLResourceID result = {_resourceID ? _resourceID : (uint64_t)(uintptr_t)(__bridge void*)self}; return result; }
@end
@interface NBlit : NSObject
@property(nonatomic, weak) NCB* cb;
- (void)copyFromTexture:(id<MTLTexture>)source sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level
    sourceOrigin:(MTLOrigin)origin sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)destination
    destinationOffset:(NSUInteger)offset destinationBytesPerRow:(NSUInteger)row destinationBytesPerImage:(NSUInteger)image;
- (void)endEncoding;
@end
@interface NCB : NSObject
@property(nonatomic, strong) NDevice* device;
@property(nonatomic, strong) NTexture* source;
@property(nonatomic, strong) NTexture* drawable;
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) double GPUStartTime, GPUEndTime;
@property(nonatomic) unsigned blits, openEncoders, throwHandler, throwCopy;
@property(nonatomic) BOOL nilEncoder, throwEncoder, throwEnd;
@property(nonatomic, strong) NSMutableArray<MTLCommandBufferHandler>* handlers;
@property(nonatomic, strong) NSMutableArray<void (^)(void)>* operations;
@property(nonatomic, strong) NSMutableArray<NSDictionary*>* copies;
@property(nonatomic, strong) NSMutableArray<NSString*>* events;
- (id<MTLBlitCommandEncoder>)blitCommandEncoder;
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler;
- (void)complete;
- (void)callHandlers;
@end
@implementation NDevice
- (instancetype)init
{ if ((self = [super init])) { _maxBufferLength = 64 * 1024 * 1024; _probes = [NSMutableArray array]; } return self; }
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    require(g_probeInternal > 0, "staging allocation suppresses observer hooks");
    require(_cb.handlers.count == 1, "completion registration returned before any staging allocation");
    require(charged() == 46448640 && length == 23224320, "one exact two-buffer reservation before allocation");
    require((options & MTLResourceStorageModeMask) == MTLResourceStorageModeShared, "CPU-readable Shared staging storage");
    ++_allocations; [_cb.events addObject:@"buffer"];
    if (_throwAllocation == _allocations) @throw [NSException exceptionWithName:@"fixture" reason:@"allocate" userInfo:nil];
    if (_failAllocation == _allocations) return nil;
    NBuffer* buffer = [NBuffer new]; buffer.length = length; buffer.storageMode = MTLStorageModeShared;
    buffer.contents = malloc(length); require(buffer.rawBytes != nullptr, "fake CPU allocation succeeds");
    // Nonzero initial memory makes missing zero initialization observable.
    memset(buffer.rawBytes, 0xa7, length);
    NBufferProbe* probe = [NBufferProbe new]; probe.buffer = buffer; [_probes addObject:probe];
    return (id<MTLBuffer>)buffer;
}
@end
@implementation NCB
@synthesize status = _status, error = _error, GPUStartTime = _GPUStartTime, GPUEndTime = _GPUEndTime;
- (instancetype)init
{
    if ((self = [super init])) {
        _GPUStartTime = 11; _GPUEndTime = 11.002; _handlers = [NSMutableArray array];
        _operations = [NSMutableArray array]; _copies = [NSMutableArray array]; _events = [NSMutableArray array];
    } return self;
}
- (MTLCommandBufferStatus)status { ++g_reads; return _status; }
- (NSError*)error { ++g_reads; return _error; }
- (double)GPUStartTime { ++g_gpu_time_reads; return _GPUStartTime; }
- (double)GPUEndTime { ++g_gpu_time_reads; return _GPUEndTime; }
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler
{
    require(g_probeInternal > 0 && _status == MTLCommandBufferStatusNotEnqueued, "handler is before original commit in internal scope");
    require(_device.allocations == 0 && _blits == 0 && _copies.count == 0, "registration precedes all GPU setup");
    [_events addObject:@"handler-enter"];
    if (_throwHandler == 1) @throw [NSException exceptionWithName:@"fixture" reason:@"handler-before" userInfo:nil];
    [_handlers addObject:[handler copy]];
    if (_throwHandler == 2) @throw [NSException exceptionWithName:@"fixture" reason:@"handler-after" userInfo:nil];
    [_events addObject:@"handler-return"];
}
- (id<MTLBlitCommandEncoder>)blitCommandEncoder
{
    require(g_probeInternal > 0 && _handlers.count == 1 && _openEncoders == 0, "closed game encoders and registered cleanup precede own blit");
    if (_throwEncoder) @throw [NSException exceptionWithName:@"fixture" reason:@"encoder" userInfo:nil];
    if (_nilEncoder) return nil;
    ++_blits; ++_openEncoders; [_events addObject:@"blit-open"];
    NBlit* encoder = [NBlit new]; encoder.cb = self; return (id<MTLBlitCommandEncoder>)encoder;
}
- (void)callHandlers
{ for (MTLCommandBufferHandler handler in [_handlers copy]) handler((id<MTLCommandBuffer>)self); }
- (void)complete
{
    for (void (^operation)(void) in _operations) operation(); [_operations removeAllObjects];
    if (_status != MTLCommandBufferStatusError) _status = MTLCommandBufferStatusCompleted;
    [self callHandlers]; [_handlers removeAllObjects];
}
@end
@implementation NBlit
- (void)copyFromTexture:(id<MTLTexture>)source sourceSlice:(NSUInteger)slice sourceLevel:(NSUInteger)level
    sourceOrigin:(MTLOrigin)origin sourceSize:(MTLSize)size toBuffer:(id<MTLBuffer>)destination
    destinationOffset:(NSUInteger)offset destinationBytesPerRow:(NSUInteger)row destinationBytesPerImage:(NSUInteger)image
{
    require(g_probeInternal > 0 && _cb.openEncoders == 1, "only own readback encoder is open");
    require(slice == 0 && level == 0 && offset == 0 && origin.x == 0 && origin.y == 0 && origin.z == 0,
            "real Objective-C copy ABI preserves exact zero slice/level/origin/offset");
    require(size.width == 3024 && size.height == 1890 && size.depth == 1 && row == 12288 && image == 23224320,
            "real MTLSize/MTLOrigin struct arguments and independently calculated row pitch");
    require(source == (_cb.copies.count ? (id<MTLTexture>)_cb.drawable : (id<MTLTexture>)_cb.source),
            "copy uses the exact real source then drawable object");
    [_cb.events addObject:@"copy"];
    [_cb.copies addObject:@{ @"object": [NSString stringWithFormat:@"%p", (__bridge void*)source], @"row": @(row), @"bytes": @(image) }];
    if (_cb.throwCopy == _cb.copies.count) @throw [NSException exceptionWithName:@"fixture" reason:@"copy" userInfo:nil];
    __weak NTexture* weakSource = (NTexture*)source; __weak NBuffer* weakDestination = (NBuffer*)destination;
    [_cb.operations addObject:[^{
        NTexture* actualSource = weakSource; NBuffer* actualDestination = weakDestination;
        require(actualSource && actualDestination, "unretained-reference CB resources survive to actual completion");
        const uint8_t* bytes = (const uint8_t*)actualSource.pixelStorage.bytes;
        for (NSUInteger y = 0; y < 1890; ++y)
            memcpy((uint8_t*)actualDestination.rawBytes + y * row, bytes + y * 3024 * 4, 3024 * 4);
    } copy]];
}
- (void)endEncoding
{
    require(_cb.openEncoders == 1, "own encoder closes exactly once");
    --_cb.openEncoders; [_cb.events addObject:@"blit-end"];
    if (_cb.throwEnd) @throw [NSException exceptionWithName:@"fixture" reason:@"end" userInfo:nil];
}
@end

static NSString* pointer(id value)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)value]; }
static NTexture* texture(NDevice* device, bool drawable)
{
    NTexture* result = [NTexture new]; result.width = 3024; result.height = 1890; result.depth = 1;
    result.arrayLength = 1; result.mipmapLevelCount = 1; result.sampleCount = 1; result.textureType = MTLTextureType2D;
    result.pixelFormat = drawable ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatRGBA8Unorm;
    result.storageMode = drawable ? MTLStorageModeShared : MTLStorageModePrivate;
    result.usage = drawable ? MTLTextureUsageRenderTarget : MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    result.device = (id<MTLDevice>)device; return result;
}
static NCB* fixture()
{
    NCB* cb = [NCB new]; cb.device = [NDevice new]; cb.device.cb = cb;
    cb.source = texture(cb.device, false); cb.drawable = texture(cb.device, true); return cb;
}
static NSDictionary* cachedTexture(NTexture* texture)
{
    NSString* object = pointer(texture);
    return @{ @"object": object, @"rootObject": object, @"rootKnown": @YES, @"parentObject": [NSNull null],
        @"parentChainDepth": @0, @"width": @3024, @"height": @1890, @"sampleCount": @1,
        @"storageMode": @(texture.storageMode), @"pixelFormat": @(texture.pixelFormat), @"usage": @(texture.usage),
        @"gpuResourceID": @((uint64_t)(uintptr_t)(__bridge void*)texture), @"rootGpuResourceID": @((uint64_t)(uintptr_t)(__bridge void*)texture) };
}
static NSDictionary* closure(NCB* cb)
{
    return @{ @"schema": @"ufr.cpp-native-observer.v1", @"allEncodersClosed": @YES, @"endReturned": @YES,
        @"bindReturned": @YES, @"firstDrawReturned": @YES, @"producerEndReturned": @YES, @"slot": @0, @"vertices": @3,
        @"primitiveType": @3, @"vertexStart": @0, @"instanceCount": @1, @"baseInstance": @0,
        @"producerEndSequence": @10, @"sourceBindSequence": @11, @"firstDrawSequence": @12, @"endSequence": @13,
        @"producerOrdinal": @0, @"passOrdinal": @1, @"renderPassCount": @2, @"auxEncoderCount": @0,
        @"pipelineObject": @"0x1234", @"pipelineIdentity": @{ @"status": @"UNKNOWN", @"scope": @"CPU cached actual object provenance" },
        @"source": cachedTexture(cb.source), @"drawable": cachedTexture(cb.drawable) };
}
static void arm(NSString* tag) { g_test_time = 100; ufr_cpp_native_pixels_arm(tag, 100, 105); }
static void note(NCB* cb, NSDictionary* metadata)
{ ufr_cpp_native_evidence_note_final(cb, (id<MTLTexture>)cb.source, (id<MTLTexture>)cb.drawable, metadata); }
static void capture(NCB* cb, NSString* tag)
{ arm(tag); note(cb, closure(cb)); ufr_cpp_native_evidence_commit(cb); }
static void drain() { dispatch_sync(ufr_diagnostics_queue(), ^{}); }
static NSUInteger liveBuffers(NDevice* device)
{
    @autoreleasepool { NSUInteger result = 0; for (NBufferProbe* probe in device.probes) if (probe.buffer) ++result; return result; }
}
static NSString* path(NSString* tag, NSString* role)
{
    return [NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSString stringWithFormat:@"ufr-cpp-native-pixels-%@-%d-%@", tag, (int)getpid(), role]];
}
static void noFiles(NSString* tag)
{
    for (NSString* role in @[@"source.raw", @"drawable.raw", @"metadata.json"])
        require(![[NSFileManager defaultManager] fileExistsAtPath:path(tag, role)], "rejected/stale/stop capture publishes no files");
}
static void fill(NTexture* texture, uint32_t word)
{
    uint32_t* pixels = (uint32_t*)texture.pixelStorage.mutableBytes;
    for (NSUInteger i = 0; i < 3024 * 1890; ++i) pixels[i] = word;
}
static void defaultOff()
{
    NCB* cb = fixture(); unsigned reads = g_reads, buffers = g_buffer_reads;
    require(!ufr_cpp_native_evidence_requested(), "default native readback is OFF");
    note(cb, nil); ufr_cpp_native_evidence_commit(cb);
    require(g_reads == reads && g_buffer_reads == buffers && cb.blits == 0 && cb.device.allocations == 0,
            "default OFF does no Metal metadata, associations, buffer work, or allocation");
}
static void successfulPixels()
{
    NCB* cb = fixture(); fill(cb.source, 0x2c21160b); fill(cb.drawable, 0xff5a3c1e);
    NSDictionary* observed = closure(cb); arm(@"pixels"); unsigned reads = g_reads;
    note(cb, observed);
    require(g_reads == reads && cb.handlers.count == 0 && cb.blits == 0 && cb.device.allocations == 0,
            "note caches immutable CPU metadata and real objects without Metal getters or GPU encoding");
    ufr_cpp_native_evidence_commit(cb);
    require(cb.blits == 1 && cb.copies.count == 2 && cb.device.allocations == 2,
            "native precommit encodes exactly two real texture-to-Shared-buffer copies");
    require(charged() == 46448640 && liveBuffers(cb.device) == 2, "single reservation retains both readbacks until completion and writer");
    require([cb.events isEqual:@[@"handler-enter", @"handler-return", @"buffer", @"buffer", @"blit-open", @"copy", @"copy", @"blit-end"]],
            "completion registration returns before staging allocation and own blit copy ABI calls");
    unsigned allocated = cb.device.allocations; note(cb, observed); ufr_cpp_native_evidence_commit(cb);
    require(cb.device.allocations == allocated && cb.handlers.count == 1 && cb.copies.count == 2 && !ufr_cpp_native_evidence_requested(),
            "accepted arm is consumed once and duplicate note/commit cannot encode twice");
    [cb complete]; drain();
    NSData* jsonBytes = [NSData dataWithContentsOfFile:path(@"pixels", @"metadata.json")];
    require(jsonBytes.length > 0 && jsonBytes.length <= 65536, "metadata is bounded independently of full RAW payloads");
    NSDictionary* json = [NSJSONSerialization JSONObjectWithData:jsonBytes options:0 error:nil];
    require([json[@"schema"] isEqual:@"ufr-cpp-native-pixels-v1"] && [json[@"status"] isEqual:@"completed"] &&
        [json[@"readbackEncoded"] boolValue] && [json[@"completion"][@"commandBufferStatus"] intValue] == 4 &&
        json[@"completion"][@"error"] == [NSNull null] && [json[@"commandBuffer"] isEqual:pointer(cb)] &&
        [json[@"closure"] isEqual:observed] && [json[@"processID"] intValue] == getpid(), "published schema preserves actual completed CB and observer closure");
    require([json[@"armPower"][@"source"] isEqual:@"NSProcessInfo-public"] &&
        [json[@"completionPower"][@"source"] isEqual:@"NSProcessInfo-public"] &&
        fabs([json[@"completion"][@"gpuElapsedMilliseconds"] doubleValue] - 2.0) < 0.0001,
        "arm/completion power provenance and actual completed CB GPU times are preserved");
    require([json[@"rawFiles"] count] == 2, "two bounded rawFiles records");
    require([json[@"closure"][@"producerOrdinal"] unsignedIntegerValue] == 0 &&
        [json[@"closure"][@"passOrdinal"] unsignedIntegerValue] == 1 &&
        [json[@"closure"][@"renderPassCount"] unsignedIntegerValue] == 2,
        "zero-based producer 0 and final pass 1 are valid within two observed passes");
    const char* expectedSHA[] = {"fe7b43bec282aeb67adf3fca84d2bcd8bf9edc0527a87a9f9ca837e27ba27a9a",
        "7357318ec92b195d035140645d4e9911ea3317bee35295c54c07ef78bd246207"};
    const uint8_t expectedPixels[2][4] = {{11, 22, 33, 44}, {30, 60, 90, 255}};
    for (unsigned i = 0; i < 2; ++i) {
        NSDictionary* file = json[@"rawFiles"][i];
        require([file[@"role"] isEqual:i ? @"drawable" : @"source"] && [file[@"pixelFormat"] intValue] == (i ? 80 : 70) &&
            [file[@"width"] intValue] == 3024 && [file[@"height"] intValue] == 1890 && [file[@"bytesPerRow"] intValue] == 12288 &&
            [file[@"bytes"] intValue] == 23224320 && !strcmp([file[@"sha256"] UTF8String], expectedSHA[i]),
            "RAW records contain exact geometry/channel format and independent fixed SHA256");
        NSData* raw = [NSData dataWithContentsOfFile:file[@"path"]];
        require(raw.length == 23224320, "RAW byte count is the full padded texture");
        const uint8_t* bytes = (const uint8_t*)raw.bytes;
        for (NSUInteger y = 0; y < 1890; ++y) {
            require(!memcmp(bytes + y * 12288, expectedPixels[i], 4) && !memcmp(bytes + y * 12288 + 3023 * 4, expectedPixels[i], 4),
                    "actual source/drawable channel bytes survive the same CB's completed readbacks");
            for (NSUInteger x = 12096; x < 12288; ++x) require(bytes[y * 12288 + x] == 0, "every row's padding was zero initialized");
        }
    }
    require(liveBuffers(cb.device) == 0 && charged() == 0, "writer destroys staging owners before returning the entire reservation");
}
static void gatesAndArms()
{
    NCB* cb = fixture(); NSDictionary* observed = closure(cb); arm(@"gates");
    require(ufr_cpp_native_evidence_requested(), "valid explicit finite arm enables native observation");
    g_probeInternal = 1; unsigned reads = g_reads;
    require(!ufr_cpp_native_evidence_requested(), "internal pure C gate"); note(cb, observed); ufr_cpp_native_evidence_commit(cb);
    g_probeInternal = 0; g_test_stopping = true;
    require(!ufr_cpp_native_evidence_requested(), "stop pure C gate"); note(cb, observed); ufr_cpp_native_evidence_commit(cb); g_test_stopping = false;
    g_test_time = 106;
    require(!ufr_cpp_native_evidence_requested(), "expired pure C gate"); note(cb, observed); ufr_cpp_native_evidence_commit(cb);
    require(g_reads == reads && cb.blits == 0 && charged() == 0, "internal/stop/expired gates precede all ObjC/Metal work");
    for (NSString* tag in @[@"", @"../bad", @"bad tag", @"中文", @"01234567890123456789012345678901234567890"])
        { g_test_time = 100; ufr_cpp_native_pixels_arm(tag, 100, 105); require(!ufr_cpp_native_evidence_requested(), "invalid tag disables arm"); }
    ufr_cpp_native_pixels_arm(nil, 100, 105); require(!ufr_cpp_native_evidence_requested(), "nil tag disables arm");
    const double invalid[][2] = {{100, 130.001}, {99, 105}, {100, 100}, {105, 104}, {NAN, 105}, {100, INFINITY}};
    for (const auto& window : invalid) { ufr_cpp_native_pixels_arm(@"bad-window", window[0], window[1]); require(!ufr_cpp_native_evidence_requested(), "invalid/nonfinite/>30s window disables arm"); }
    ufr_cpp_native_pixels_arm(@"future", 101, 130); require(!ufr_cpp_native_evidence_requested(), "notBefore gate uses finite monotonic time");
    g_test_time = 101; require(ufr_cpp_native_evidence_requested(), "exact notBefore is eligible");
    g_test_time = 130; require(ufr_cpp_native_evidence_requested(), "exact until is eligible");
    g_test_time = 130.001; require(!ufr_cpp_native_evidence_requested(), "strictly after until is rejected");
}
static void invalidClosure()
{
    for (unsigned variant = 0; variant < 29; ++variant) @autoreleasepool {
        NCB* cb = fixture(); NSMutableDictionary* observed = [closure(cb) mutableCopy];
        NSString* tag = [NSString stringWithFormat:@"closure-%u", variant]; arm(tag);
        switch (variant) {
            case 0: observed[@"allEncodersClosed"] = @NO; break;
            case 1: observed[@"endReturned"] = @NO; break;
            case 2: observed[@"bindReturned"] = @NO; break;
            case 3: observed[@"firstDrawReturned"] = @NO; break;
            case 4: observed[@"producerEndReturned"] = @NO; break;
            case 5: observed[@"slot"] = @1; break;
            case 6: observed[@"vertices"] = @4; break;
            case 7: observed[@"primitiveType"] = @0; break;
            case 8: observed[@"vertexStart"] = @1; break;
            case 9: observed[@"instanceCount"] = @2; break;
            case 10: observed[@"baseInstance"] = @1; break;
            case 11: observed[@"producerEndSequence"] = @11; break;
            case 12: observed[@"sourceBindSequence"] = @12; break;
            case 13: observed[@"firstDrawSequence"] = @13; break;
            case 14: observed[@"producerEndSequence"] = @0; break;
            case 15: observed[@"vertices"] = @3.0; break;
            case 16: observed[@"endReturned"] = @1; break;
            case 17: observed[@"passOrdinal"] = @0; break;
            case 18: observed[@"renderPassCount"] = @65; break;
            case 19: observed[@"auxEncoderCount"] = @65; break;
            case 20: observed[@"pipelineObject"] = @"0x0"; break;
            case 21: observed[@"pipelineIdentity"] = [NSNull null]; break;
            case 22: observed[@"source"] = cachedTexture(cb.drawable); break;
            case 23: observed[@"schema"] = @"wrong"; break;
            case 24: observed[@"extra"] = [NSObject new]; break;
            case 25: observed[@"extra"] = [@"x" stringByPaddingToLength:513 withString:@"x" startingAtIndex:0]; break;
            case 26: observed[@"extra"] = @(NAN); break;
            case 27: observed[@"pipelineIdentity"] = @{ @"pipelineObject": @"0x5678" }; break;
            case 28: observed[@"passOrdinal"] = @2; break;
        }
        unsigned reads = g_reads; note(cb, observed); ufr_cpp_native_evidence_commit(cb);
        require(g_reads == reads && charged() == 0 && cb.handlers.count == 0 && cb.blits == 0 && cb.device.allocations == 0,
                "wrong/unclosed/unsupported/oversized CPU closure rejects before Metal or reservation");
        noFiles(tag);
    }
    @autoreleasepool {
        NCB* cb = fixture(); arm(@"nil-args");
        ufr_cpp_native_evidence_note_final(nil, (id<MTLTexture>)cb.source, (id<MTLTexture>)cb.drawable, closure(cb));
        ufr_cpp_native_evidence_note_final(cb, nil, (id<MTLTexture>)cb.drawable, closure(cb));
        note(cb, nil); require(charged() == 0, "nil arguments never claim arm");
    }
}
static void immutableSnapshot()
{
    @autoreleasepool {
        NCB* cb = fixture(); NSMutableDictionary* observed = [closure(cb) mutableCopy];
        NSMutableDictionary* identity = [observed[@"pipelineIdentity"] mutableCopy]; observed[@"pipelineIdentity"] = identity;
        arm(@"immutable"); note(cb, observed); identity[@"scope"] = @"mutated-after-note"; observed[@"allEncodersClosed"] = @NO;
#if defined(UFR_CPP_NATIVE_TEST_HELPER)
        UFRCPPNativeEvidenceRecord* record = objc_getAssociatedObject(cb, &g_ufr_cpp_native_record_key);
        require([record->closure[@"allEncodersClosed"] boolValue] && ![record->closure[@"pipelineIdentity"][@"scope"] isEqual:@"mutated-after-note"],
                "cached closure is independently immutable at every nested dictionary");
#endif
        // Drop this never committed note: there were no handlers or buffers.
    }
    require(charged() == 0, "never committed CPU-only note refunds its slot on CB deallocation");
}
static void invalidActualResources()
{
    for (unsigned variant = 0; variant < 26; ++variant) @autoreleasepool {
        NCB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"actual-%u", variant]; arm(tag); note(cb, closure(cb));
        switch (variant) {
            case 0: cb.source.width = 3023; break;
            case 1: cb.drawable.height = 1889; break;
            case 2: cb.source.pixelFormat = MTLPixelFormatRGBA8Unorm_sRGB; break;
            case 3: cb.drawable.pixelFormat = MTLPixelFormatRGBA8Unorm; break;
            case 4: cb.source.storageMode = MTLStorageModeShared; break;
            case 5: cb.drawable.storageMode = MTLStorageModePrivate; break;
            case 6: cb.source.depth = 2; break;
            case 7: cb.drawable.arrayLength = 2; break;
            case 8: cb.source.mipmapLevelCount = 2; break;
            case 9: cb.drawable.mipmapLevelCount = 0; break;
            case 10: cb.source.sampleCount = 4; break;
            case 11: cb.drawable.textureType = MTLTextureType3D; break;
            case 12: cb.source.usage = MTLTextureUsageRenderTarget; break;
            case 13: cb.drawable.usage = MTLTextureUsageShaderRead; break;
            case 14: cb.source.framebufferOnly = YES; break;
            case 15: cb.drawable.framebufferOnly = YES; break;
            case 16: cb.source.parentTexture = (id<MTLTexture>)texture(cb.device, false); break;
            case 17: cb.drawable.buffer = (id<MTLBuffer>)[NSObject new]; break;
            case 18: cb.source.aliasable = YES; break;
            case 19: cb.drawable.aliasable = YES; break;
            case 20: cb.source.device = (id<MTLDevice>)[NDevice new]; break;
            case 21: cb.drawable.device = (id<MTLDevice>)[NDevice new]; break;
            case 22: cb.device.maxBufferLength = 23224319; break;
            case 23: cb.source.resourceID = 123; cb.drawable.resourceID = 123; break;
            case 24: cb.source.throwWidth = YES; break;
            case 25: cb.status = MTLCommandBufferStatusEnqueued; break;
        }
        ufr_cpp_native_evidence_commit(cb);
        require(cb.device.allocations == 0 && cb.blits == 0 && charged() == 0, "invalid exact resource geometry/device/alias/status safely rejects without allocation or blit");
        unsigned reads = g_reads; [cb callHandlers]; require(g_reads == reads && charged() == 0, "rejected record's later handler only performs idempotent cleanup");
        noFiles(tag);
    }
}
static void setupFailures()
{
    for (unsigned variant = 0; variant < 12; ++variant) @autoreleasepool {
        NCB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"failure-%u", variant];
        switch (variant) {
            case 0: cb.throwHandler = 1; break;
            case 1: cb.throwHandler = 2; break;
            case 2: cb.device.failAllocation = 1; break;
            case 3: cb.device.failAllocation = 2; break;
            case 4: cb.device.throwAllocation = 1; break;
            case 5: cb.device.throwAllocation = 2; break;
            case 6: cb.nilEncoder = YES; break;
            case 7: cb.throwEncoder = YES; break;
            case 8: cb.throwCopy = 1; break;
            case 9: cb.throwCopy = 2; break;
            case 10: cb.throwEnd = YES; break;
            case 11: cb.device.maxBufferLength = 1; break;
        }
        capture(cb, tag);
        if (variant < 2) require(cb.device.allocations == 0 && cb.blits == 0 && charged() == 0,
                "handler throwing before or after storing block never allocates or encodes");
        if (variant >= 8 && variant <= 10) require(charged() == 46448640 && liveBuffers(cb.device) == 2 && cb.openEncoders == 0,
                "partial copy/end failure keeps both GPU resources until completion and ends own encoder");
        else require(charged() == 0 && liveBuffers(cb.device) == 0, "failure before own encoder immediately destroys staging and refunds");
        [cb complete]; drain(); noFiles(tag);
        require(charged() == 0 && liveBuffers(cb.device) == 0, "all setup failure paths have mandatory exact-once cleanup");
    }
}
static void completionFailures()
{
    for (unsigned variant = 0; variant < 4; ++variant) @autoreleasepool {
        NCB* cb = fixture(); NSString* tag = [NSString stringWithFormat:@"completion-%u", variant]; capture(cb, tag);
        switch (variant) {
            case 0: cb.status = MTLCommandBufferStatusError; break;
            case 1: cb.error = [NSError errorWithDomain:@"fixture" code:7 userInfo:nil]; break;
            case 2: cb.GPUEndTime = 0; break;
            case 3: cb.GPUStartTime = NAN; break;
        }
        unsigned times = g_gpu_time_reads, bytes = g_buffer_reads;
        [cb complete]; drain(); noFiles(tag);
        if (variant < 2) require(g_gpu_time_reads == times, "non-completed/error CB cannot query actual GPU times");
        require(g_buffer_reads == bytes && liveBuffers(cb.device) == 0 && charged() == 0,
                "invalid completion never reads pixel buffers or starts writer and cleans exactly once");
        unsigned reads = g_reads; [cb callHandlers]; require(g_reads == reads && charged() == 0, "duplicate terminal callback is atomic-only");
    }
}
static void foreignCompletion()
{
    for (bool useNil : {false, true}) @autoreleasepool {
        NCB* cb = fixture(); NCB* foreign = fixture();
        NSString* tag = useNil ? @"nil-completed-cb" : @"foreign-completed-cb"; capture(cb, tag);
        require(cb.handlers.count == 1 && charged() == 46448640 && liveBuffers(cb.device) == 2,
                "wrong-CB completion fixture starts with the actual selected CB and both staging buffers");
        unsigned reads = g_reads, times = g_gpu_time_reads, bytes = g_buffer_reads;
        MTLCommandBufferHandler handler = cb.handlers[0];
        handler(useNil ? nil : (id<MTLCommandBuffer>)foreign); drain();
        require(g_reads == reads && g_gpu_time_reads == times && g_buffer_reads == bytes &&
                charged() == 0 && liveBuffers(cb.device) == 0,
                "nil/foreign completed CB is rejected by C pointer identity before any Metal getter and cleans exactly once");
        handler(useNil ? nil : (id<MTLCommandBuffer>)foreign);
        require(g_reads == reads && charged() == 0, "duplicate wrong-CB completion cannot query or refund twice");
        [cb.operations removeAllObjects]; [cb.handlers removeAllObjects]; noFiles(tag);
    }
}
static void lifetimeAndGenerations()
{
    @autoreleasepool {
        NCB* first = fixture(); NCB* other = fixture(); arm(@"one"); note(first, closure(first)); note(other, closure(other));
        ufr_cpp_native_evidence_commit(other); require(other.blits == 0 && other.device.allocations == 0, "only one CB claims an arm");
        ufr_cpp_native_evidence_commit(first); arm(@"new-while-flight");
        require(!ufr_cpp_native_evidence_requested(), "cross-generation flight occupies sole slot");
        note(other, closure(other)); ufr_cpp_native_evidence_commit(other);
        require(other.blits == 0 && other.device.allocations == 0 && charged() == 46448640, "new generation cannot overlap the old flight even under 64MiB");
        unsigned reads = g_reads, times = g_gpu_time_reads, bytes = g_buffer_reads;
        [first complete]; drain();
        require(g_reads == reads && g_gpu_time_reads == times && g_buffer_reads == bytes && liveBuffers(first.device) == 0 && charged() == 0,
                "stale completion does no Metal getters, timing, bytes, or writer work and refunds old resources only");
        noFiles(@"one"); require(ufr_cpp_native_evidence_requested(), "stale cleanup never consumes or mutates newer generation");
        note(other, closure(other)); ufr_cpp_native_evidence_commit(other); [other complete]; drain();
        require(charged() == 0, "new generation may claim after precise old cleanup");
    }
    @autoreleasepool {
        NDevice* device; __weak NCB* weakCB;
        @autoreleasepool {
            NCB* dropped = fixture(); device = dropped.device; weakCB = dropped; capture(dropped, @"dropped");
            require(liveBuffers(device) == 2 && charged() == 46448640, "uncommitted dropped CB starts with both charged buffers"); dropped = nil;
        }
        require(!weakCB && liveBuffers(device) == 0 && charged() == 0, "dropped CB has no strong CB-record-block cycle or recursive mutex cleanup");
        noFiles(@"dropped");
    }
    @autoreleasepool {
        NCB* late = fixture(); arm(@"late"); note(late, closure(late)); g_test_time = 106; unsigned reads = g_reads;
        ufr_cpp_native_evidence_commit(late);
        require(g_reads == reads && late.handlers.count == 0 && late.device.allocations == 0 && charged() == 0,
                "late uncommitted note performs only mandatory cleanup without registration or getters"); noFiles(@"late");
    }
    @autoreleasepool {
        NCB* cb = fixture(); capture(cb, @"stop"); unsigned reads = g_reads, times = g_gpu_time_reads, bytes = g_buffer_reads;
        g_test_stopping = true; [cb complete]; drain(); g_test_stopping = false;
        require(g_reads == reads && g_gpu_time_reads == times && g_buffer_reads == bytes && charged() == 0 && liveBuffers(cb.device) == 0,
                "stop completion's only effect is exact mandatory cleanup"); noFiles(@"stop");
    }
    for (bool stop : {false, true}) @autoreleasepool {
        dispatch_semaphore_t unblock = dispatch_semaphore_create(0);
        dispatch_async(ufr_diagnostics_queue(), ^{ dispatch_semaphore_wait(unblock, DISPATCH_TIME_FOREVER); });
        NCB* cb = fixture(); NSString* tag = stop ? @"queued-stop" : @"queued-old"; capture(cb, tag); [cb complete];
        require(charged() == 46448640 && liveBuffers(cb.device) == 2, "queued writer retains all bytes until writer cleanup");
        NCB* newer = fixture(); arm(@"writer-new"); note(newer, closure(newer)); ufr_cpp_native_evidence_commit(newer);
        require(newer.device.allocations == 0 && !ufr_cpp_native_evidence_requested(), "writer reservation excludes all later generations");
        unsigned reads = g_reads, bytes = g_buffer_reads; if (stop) g_test_stopping = true;
        dispatch_semaphore_signal(unblock); drain(); g_test_stopping = false;
        require(g_reads == reads && g_buffer_reads == bytes && charged() == 0 && liveBuffers(cb.device) == 0,
                "stale/stopped queued writer does not query staging contents or allocate output, and releases reservation"); noFiles(tag);
    }
}
static void rawWriteFailure()
{
    @autoreleasepool {
        NSString* tag = @"write-failure";
        NSData* sentinel = [@"preexisting" dataUsingEncoding:NSUTF8StringEncoding];
        require([sentinel writeToFile:path(tag, @"drawable.raw") atomically:YES], "fixture creates runner-owned preexisting RAW sentinel");
        NCB* cb = fixture(); capture(cb, tag); [cb complete]; drain();
        require(![[NSFileManager defaultManager] fileExistsAtPath:path(tag, @"source.raw")] &&
            ![[NSFileManager defaultManager] fileExistsAtPath:path(tag, @"metadata.json")], "failed second RAW write removes its partial first RAW and publishes no metadata");
        require([[NSData dataWithContentsOfFile:path(tag, @"drawable.raw")] isEqual:sentinel], "exclusive creation preserves any preexisting unowned role");
        require(charged() == 0 && liveBuffers(cb.device) == 0, "writer I/O failure drops all precise buffer owners before returning slot");
    }
}
int main()
{
    @autoreleasepool {
        @autoreleasepool { defaultOff(); }
        @autoreleasepool { successfulPixels(); }
        @autoreleasepool { gatesAndArms(); }
        invalidClosure(); immutableSnapshot(); invalidActualResources(); setupFailures(); completionFailures(); foreignCompletion(); lifetimeAndGenerations(); rawWriteFailure();
        require(charged() == 0, "all CPU fixtures leave zero charged bytes");
        fprintf(stdout, "PASS: cpp native evidence CPU contracts, actual ObjC copy ABI, RAW SHA256, lifecycle (no real GPU objects)\n");
    }
    return 0;
}
