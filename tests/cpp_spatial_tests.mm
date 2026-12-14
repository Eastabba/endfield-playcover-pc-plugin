#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>
#include <dlfcn.h>
#include "fixture_temp_directory.hpp"

// CPU-only host. No device/queue/real texture is created. Only the external
// MetalFX factory/support entry points are replaced; the descriptor is real.
static std::atomic<bool> g_test_stopping{false};
static std::atomic<double> g_test_time{100.0};
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };
static bool ufr_runtime_stopping() { return g_test_stopping.load(); }
static double since_start() { return g_test_time.load(); }
static void ULog(const char*, ...) {}
static bool g_poison_ok = true;
static bool ufr_cpp_spatial_poison_output(id, id<MTLTexture>)
{ return g_poison_ok && g_probeInternal == 0; }
static dispatch_queue_t ufr_diagnostics_queue()
{
    static dispatch_queue_t queue = dispatch_queue_create("ufr.cpp-spatial-cpu", DISPATCH_QUEUE_SERIAL);
    return queue;
}
#if defined(UFR_CPP_SPATIAL_RED_BASELINE) || !__has_include("../UFRCPPSpatial.hpp")
static void ufr_cpp_spatial_arm(NSString*, unsigned, double, double) {}
static void ufr_cpp_spatial_created(id) {}
static void ufr_cpp_spatial_drawable(id) {}
static void ufr_cpp_spatial_before_render(id, MTLRenderPassDescriptor*) {}
static void ufr_cpp_spatial_begin(id, id, MTLRenderPassDescriptor*) {}
static void ufr_cpp_spatial_aux_begin(id, id) {}
static void ufr_cpp_spatial_aux_end(id) {}
static void ufr_cpp_spatial_end(id, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) {}
static id<MTLTexture> ufr_cpp_spatial_fragment(id, id<MTLTexture> value, NSUInteger) { return value; }
static bool ufr_cpp_spatial_fragments(id, const id<MTLTexture> __unsafe_unretained*, NSRange,
                                     id<MTLTexture> __unsafe_unretained*, size_t) { return false; }
static void ufr_cpp_spatial_fragment_applied(id, id<MTLTexture>, NSUInteger) {}
static bool ufr_cpp_spatial_evidence_textures(id, id<MTLTexture>*, id<MTLTexture>*, id<MTLTexture>*) { return false; }
static void ufr_cpp_spatial_commit(id) {}
static bool ufr_cpp_spatial_failed() { return false; }
#else
#include "../UFRCPPSpatial.hpp"
#endif

// The continuous RED run exercises the real bounded implementation as the
// missing-feature baseline, rather than failing to compile an absent API.
static void armContinuous(NSString* tag, double notBefore, double until)
{
#if defined(UFR_CPP_SPATIAL_RED_CONTINUOUS) || !defined(UFR_CPP_SPATIAL_CONTINUOUS_API)
    ufr_cpp_spatial_arm(tag, 3, notBefore, until);
#else
    ufr_cpp_spatial_arm_continuous(tag, notBefore, until);
#endif
}
// A reproducible RED baseline uses the real 30-second continuous arm, so the
// missing persistent API fails at continued scene replacement past that limit.
static void armPersistent(NSString* tag, double notBefore)
{
#if defined(UFR_CPP_SPATIAL_RED_PERSISTENT) || !defined(UFR_CPP_SPATIAL_PERSISTENT_API)
    armContinuous(tag, notBefore, notBefore + 30);
#else
    ufr_cpp_spatial_arm_persistent(tag, notBefore);
#endif
}
static NSDictionary* continuousStatus()
{
#if defined(UFR_CPP_SPATIAL_RED_CONTINUOUS) || !defined(UFR_CPP_SPATIAL_CONTINUOUS_API)
    return nil;
#else
    return ufr_cpp_spatial_continuous_status();
#endif
}

static void require(bool condition, const char* message)
{ if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); } }
static std::atomic<unsigned> g_metadata_reads{0};
static std::atomic<unsigned> g_factory_calls{0}, g_encode_calls{0}, g_output_calls{0}, g_cb_reads{0};
static bool g_supports = true, g_factory_nil = false, g_output_nil = false;
static bool g_factory_throw = false, g_output_throw = false;
static bool g_bad_scaler_geometry = false, g_bad_output_geometry = false, g_encode_throw = false;
static bool g_handler_throw = false;
static MTLTextureUsage g_color_usage = MTLTextureUsageShaderRead;
static MTLTextureUsage g_output_usage = MTLTextureUsageShaderWrite;
static __weak id g_last_scaler;
static __weak id g_last_output;

@interface CSTexture : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic) NSUInteger width, height, depth, arrayLength, mipmapLevelCount, sampleCount;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) MTLTextureUsage usage;
@property(nonatomic) MTLTextureType textureType;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic) MTLHazardTrackingMode hazardTrackingMode;
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) CSTexture* parentTexture;
@property(nonatomic, strong) id<MTLBuffer> buffer;
@property(nonatomic) uint64_t identifier;
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0));
@end
@implementation CSTexture
@synthesize width = _width, height = _height;
- (NSUInteger)width { ++g_metadata_reads; return _width; }
- (NSUInteger)height { ++g_metadata_reads; return _height; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0))
{ MTLResourceID result = {_identifier}; return result; }
@end

@interface CSDevice : NSObject
@property(nonatomic, strong) MTLTextureDescriptor* receivedDescriptor;
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor*)descriptor;
@end
static CSTexture* texture(CSDevice* device, NSUInteger width = 2016, NSUInteger height = 1260,
                           MTLPixelFormat format = MTLPixelFormatRGBA8Unorm)
{
    CSTexture* value = [CSTexture new]; value.width = width; value.height = height;
    value.depth = 1; value.arrayLength = 1; value.mipmapLevelCount = 1; value.sampleCount = 1;
    value.textureType = MTLTextureType2D; value.pixelFormat = format;
    value.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    value.storageMode = MTLStorageModePrivate; value.hazardTrackingMode = MTLHazardTrackingModeTracked;
    value.device = (id<MTLDevice>)device; value.identifier = (uintptr_t)(__bridge void*)value;
    return value;
}
@implementation CSDevice
- (id<MTLTexture>)newTextureWithDescriptor:(MTLTextureDescriptor*)descriptor
{
    require(g_probeInternal != 0, "output creation is suppressed from framework observer hooks");
    ++g_output_calls;
    if (g_output_throw) @throw [NSException exceptionWithName:@"fixture" reason:@"output failed" userInfo:nil];
    self.receivedDescriptor = [descriptor copy]; if (g_output_nil) return nil;
    CSTexture* output = texture(self, descriptor.width, descriptor.height, descriptor.pixelFormat);
    output.usage = descriptor.usage; output.storageMode = descriptor.storageMode;
    if (g_bad_output_geometry) output.width = 1920;
    g_last_output = output; return (id<MTLTexture>)output;
}
@end

@class CSCommandBuffer;
@interface CSEncoder : NSObject
@property(nonatomic, weak) CSCommandBuffer* cb;
@property(nonatomic) BOOL didEnd;
@property(nonatomic, weak) id actualTexture;
@property(nonatomic) NSUInteger actualIndex;
@property(nonatomic) NSRange actualRange;
@property(nonatomic) const void* actualArray;
- (void)endEncoding;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained*)values withRange:(NSRange)range;
@end
@interface CSCommandBuffer : NSObject
@property(nonatomic, strong) CSDevice* device;
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) double GPUStartTime, GPUEndTime;
@property(nonatomic, strong) NSMutableArray* handlers;
@property(nonatomic) unsigned openEncoders, encodesAtFinalFactory;
@property(nonatomic) BOOL didCommit, didComplete, handlerAfterCommit, finalFactoryNil;
@property(nonatomic, weak) MTLRenderPassDescriptor* receivedDescriptor;
- (CSEncoder*)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor*)descriptor;
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler;
- (void)commit;
- (void)complete;
@end
@implementation CSEncoder
- (void)endEncoding { require(!_didEnd, "test original end executes once"); _didEnd = YES; --_cb.openEncoders; }
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{ _actualTexture = texture; _actualIndex = index; }
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained*)values withRange:(NSRange)range
{ _actualArray = values; _actualRange = range; _actualTexture = values && range.length ? values[0] : nil; }
@end
@implementation CSCommandBuffer
@synthesize status = _status, error = _error, GPUStartTime = _GPUStartTime, GPUEndTime = _GPUEndTime;
- (MTLCommandBufferStatus)status { ++g_cb_reads; return _status; }
- (NSError*)error { ++g_cb_reads; return _error; }
- (double)GPUStartTime { ++g_cb_reads; return _GPUStartTime; }
- (double)GPUEndTime { ++g_cb_reads; return _GPUEndTime; }
- (instancetype)init
{ if ((self = [super init])) { _device = [CSDevice new]; _handlers = [NSMutableArray array]; } return self; }
- (CSEncoder*)renderCommandEncoderWithDescriptor:(MTLRenderPassDescriptor*)descriptor
{
    _receivedDescriptor = descriptor;
    if (descriptor.colorAttachments[0].texture.width == 3024) _encodesAtFinalFactory = g_encode_calls.load();
    if (_finalFactoryNil && descriptor.colorAttachments[0].texture.width == 3024) return nil;
    CSEncoder* value = [CSEncoder new]; value.cb = self; ++_openEncoders; return value;
}
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler
{
    if (g_handler_throw) @throw [NSException exceptionWithName:@"fixture" reason:@"completion registration failed" userInfo:nil];
    _handlerAfterCommit |= _didCommit; [_handlers addObject:[handler copy]];
}
- (void)commit { _didCommit = YES; _status = MTLCommandBufferStatusCommitted; }
- (void)complete
{
    _didComplete = YES;
    if (_status != MTLCommandBufferStatusError) _status = MTLCommandBufferStatusCompleted;
    NSArray* handlers = [_handlers copy]; [_handlers removeAllObjects];
    for (MTLCommandBufferHandler handler in handlers) handler((id<MTLCommandBuffer>)self);
}
@end
@interface CSDrawable : NSObject
@property(nonatomic, strong) id<MTLTexture> texture;
@end
@implementation CSDrawable
@end

@interface CSScaler : NSObject
@property(nonatomic) NSUInteger inputWidth, inputHeight, outputWidth, outputHeight, inputContentWidth, inputContentHeight;
@property(nonatomic) MTLPixelFormat colorTextureFormat, outputTextureFormat;
@property(nonatomic) NSInteger colorProcessingMode;
@property(nonatomic) MTLTextureUsage colorTextureUsage, outputTextureUsage;
@property(nonatomic, strong) id<MTLTexture> colorTexture, outputTexture;
@property(nonatomic, weak) CSCommandBuffer* pendingCB;
- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)cb;
@end
@implementation CSScaler
@synthesize colorTexture = _colorTexture, outputTexture = _outputTexture;
- (void)setColorTexture:(id<MTLTexture>)value
{
    require(!_pendingCB || _pendingCB.didComplete, "a scaler input cannot be changed before its actual GPU completion");
    _colorTexture = value;
}
- (void)setOutputTexture:(id<MTLTexture>)value
{
    require(!_pendingCB || _pendingCB.didComplete, "a scaler output cannot be changed before its actual GPU completion");
    _outputTexture = value;
}
- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    CSCommandBuffer* cb = (CSCommandBuffer*)commandBuffer;
    require(g_probeInternal != 0 && !cb.openEncoders && cb.status == MTLCommandBufferStatusNotEnqueued,
            "real encode call runs internally on same NotEnqueued CB with no active encoder");
    require(_colorTexture.device == (id<MTLDevice>)cb.device && _outputTexture.device == (id<MTLDevice>)cb.device,
            "source, output and actual CB must use the same device");
    require(cb.handlers.count == 1 && !cb.didCommit, "cleanup completion is registered before encode and original commit");
    _pendingCB = cb;
    ++g_encode_calls;
    if (g_encode_throw) @throw [NSException exceptionWithName:@"fixture" reason:@"encode failed" userInfo:nil];
}
@end
static BOOL fakeSupport(id, SEL, id) { return g_supports; }
static id fakeFactory(id object, SEL, id device) __attribute__((ns_returns_retained));
static id fakeFactory(id object, SEL, id device)
{
    require(g_probeInternal != 0 && device, "real descriptor factory runs internally with the actual source device");
    ++g_factory_calls;
    if (g_factory_throw) @throw [NSException exceptionWithName:@"fixture" reason:@"factory failed" userInfo:nil];
    if (g_factory_nil) return nil;
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        MTLFXSpatialScalerDescriptor* d = object;
        require(d.inputWidth == 2016 && d.inputHeight == 1260 && d.outputWidth == 3024 && d.outputHeight == 1890 &&
                d.colorTextureFormat == MTLPixelFormatRGBA8Unorm && d.outputTextureFormat == MTLPixelFormatRGBA8Unorm &&
                d.colorProcessingMode == MTLFXSpatialScalerColorProcessingModePerceptual,
                "genuine descriptor uses observed 2/3 geometry, RGBA8 output and Perceptual processing");
        CSScaler* s = [CSScaler new]; s.inputWidth = d.inputWidth; s.inputHeight = d.inputHeight;
        s.outputWidth = d.outputWidth; s.outputHeight = d.outputHeight;
        s.colorTextureFormat = d.colorTextureFormat; s.outputTextureFormat = d.outputTextureFormat;
        s.colorProcessingMode = d.colorProcessingMode;
        s.colorTextureUsage = g_color_usage; s.outputTextureUsage = g_output_usage;
        if (g_bad_scaler_geometry) s.outputHeight = 1200;
        g_last_scaler = s; return s;
    }
    return nil;
}
static void installFactoryDoubles()
{
    Class cls = NSClassFromString(@"MTLFXSpatialScalerDescriptor");
    if (!cls) { dlopen("/System/Library/Frameworks/MetalFX.framework/MetalFX", RTLD_LAZY | RTLD_LOCAL); cls = NSClassFromString(@"MTLFXSpatialScalerDescriptor"); }
    require(cls != Nil, "installed SDK runtime exposes Spatial descriptor");
    method_setImplementation(class_getClassMethod(cls, @selector(supportsDevice:)), (IMP)fakeSupport);
    method_setImplementation(class_getInstanceMethod(cls, @selector(newSpatialScalerWithDevice:)), (IMP)fakeFactory);
}
static MTLRenderPassDescriptor* descriptor(id<MTLTexture> value)
{
    MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
    d.colorAttachments[0].texture = value; d.colorAttachments[0].storeAction = MTLStoreActionStore;
    return d;
}
static CSCommandBuffer* created()
{ CSCommandBuffer* cb = [CSCommandBuffer new]; ufr_cpp_spatial_created(cb); return cb; }
static CSEncoder* begin(CSCommandBuffer* cb, MTLRenderPassDescriptor* d)
{
    ufr_cpp_spatial_before_render(cb, d);
    CSEncoder* encoder = [cb renderCommandEncoderWithDescriptor:d]; ufr_cpp_spatial_begin(cb, encoder, d);
    require(cb.receivedDescriptor == d, "original render factory receives unchanged exact descriptor"); return encoder;
}
static void end(CSEncoder* e, uint64_t draws = 1, uint64_t indexed = 2, uint64_t indirect = 0,
                 uint64_t vertices = 3, uint64_t indices = 114)
{ [e endEncoding]; ufr_cpp_spatial_end(e, draws, indexed, indirect, vertices, indices); }
static id<MTLTexture> bind(CSEncoder* e, id<MTLTexture> value, NSUInteger index = 0)
{
    id<MTLTexture> actual = ufr_cpp_spatial_fragment(e, value, index); [e setFragmentTexture:actual atIndex:index];
    ufr_cpp_spatial_fragment_applied(e, actual, index); return actual;
}
static bool binds(CSEncoder* e, const id<MTLTexture> __unsafe_unretained* values, NSRange range, size_t capacity = 8)
{
    id<MTLTexture> __unsafe_unretained scratch[8] = {};
    bool changed = ufr_cpp_spatial_fragments(e, values, range, scratch, capacity);
    const id<MTLTexture> __unsafe_unretained* actual = changed ? scratch : values;
    [e setFragmentTextures:actual withRange:range];
    if (changed) ufr_cpp_spatial_fragment_applied(e, actual[0], 0);
    if (!changed) require(e.actualArray == values, "no replacement forwards the original array pointer");
    return changed;
}
static void commit(CSCommandBuffer* cb) { ufr_cpp_spatial_commit(cb); [cb commit]; }
static void drain() { dispatch_sync(ufr_diagnostics_queue(), ^{}); }
static NSArray<NSString*>* files(NSString* tag)
{
    drain(); NSMutableArray* result = [NSMutableArray array];
    NSString* prefix = [NSString stringWithFormat:@"ufr-cpp-spatial-%@-%d-", tag, getpid()];
    for (NSString* name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:NSTemporaryDirectory() error:NULL])
        if ([name hasPrefix:prefix] && [name hasSuffix:@".json"]) [result addObject:[NSTemporaryDirectory() stringByAppendingPathComponent:name]];
    return result;
}
static NSDictionary* trace(NSString* tag)
{
    NSArray* paths = files(tag); require(paths.count == 1, "one selected CB produces exactly one completed Spatial JSON");
    NSData* data = [NSData dataWithContentsOfFile:paths[0]];
    require(data.length > 0 && data.length <= 4 * 1024 * 1024, "JSON is readable and stays inside four MiB");
    return [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
}
static void reset()
{
    drain(); g_test_stopping = false; g_probeInternal = 0; g_test_time = 100;
    ufr_cpp_spatial_arm(nil, 0, 0, 0); g_factory_calls = 0; g_encode_calls = 0; g_metadata_reads = 0;
    g_output_calls = 0; g_cb_reads = 0; g_factory_throw = false; g_output_throw = false;
    g_supports = true; g_factory_nil = false; g_output_nil = false; g_bad_scaler_geometry = false;
    g_bad_output_geometry = false; g_encode_throw = false; g_poison_ok = true; g_handler_throw = false;
    g_color_usage = MTLTextureUsageShaderRead; g_output_usage = MTLTextureUsageShaderWrite;
    for (NSString* name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:NSTemporaryDirectory() error:NULL])
        if ([name hasPrefix:@"ufr-cpp-spatial-"] && [name hasSuffix:@".json"])
            [[NSFileManager defaultManager] removeItemAtPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name] error:NULL];
}
struct Fixture {
    __strong CSCommandBuffer* cb;
    __strong CSTexture* source;
    __strong CSTexture* drawable;
    __strong MTLRenderPassDescriptor* sourceDescriptor;
    __strong MTLRenderPassDescriptor* finalDescriptor;
};
static Fixture fixture(CSCommandBuffer* cb = nil, bool markDrawable = true)
{
    Fixture f; f.cb = cb ?: created(); f.source = texture(f.cb.device);
    f.drawable = texture(f.cb.device, 3024, 1890, MTLPixelFormatBGRA8Unorm);
    f.drawable.storageMode = MTLStorageModeShared;
    f.sourceDescriptor = descriptor((id<MTLTexture>)f.source); f.finalDescriptor = descriptor((id<MTLTexture>)f.drawable);
    if (markDrawable) { CSDrawable* d = [CSDrawable new]; d.texture = (id<MTLTexture>)f.drawable; ufr_cpp_spatial_drawable(d); }
    return f;
}
static CSEncoder* produceAndFinal(Fixture& f)
{ end(begin(f.cb, f.sourceDescriptor)); return begin(f.cb, f.finalDescriptor); }

// Break caught: omitting the pre-factory encode or exact-source substitution.
static void test_genuine_before_factory_and_first_exact_bind()
{
    reset(); ufr_cpp_spatial_arm(@"genuine", 1, 100, 105); Fixture f = fixture();
    CSEncoder* e = produceAndFinal(f);
    require(g_factory_calls == 1 && g_encode_calls == 1 && f.cb.encodesAtFinalFactory == 1,
            "Spatial must encode once on the actual CB before original final encoder factory");
    id<MTLTexture> __unsafe_unretained values[1] = {(id<MTLTexture>)f.source};
    require(binds(e, values, NSMakeRange(0, 1)) && values[0] == (id<MTLTexture>)f.source && e.actualTexture != f.source,
            "only the first exact source array slot zero is replaced without mutating caller memory");
    id output = e.actualTexture; CSTexture* ui = texture(f.cb.device, 4, 4, MTLPixelFormatRGBA8Unorm_sRGB);
    require(bind(e, (id<MTLTexture>)ui) == (id<MTLTexture>)ui && bind(e, nil) == nil &&
            bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source,
            "later UI, nil clears, and repeat source binds all preserve original textures");
    require(f.cb.device.receivedDescriptor.storageMode == MTLStorageModePrivate &&
            f.cb.device.receivedDescriptor.usage == (MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite),
            "output fulfills genuine scaler usage plus later fragment read with private storage");
    end(e, 1, 80, 0, 3, 5652);
    id<MTLTexture> source = nil, replacement = nil, drawable = nil;
    require(ufr_cpp_spatial_evidence_textures(f.cb, &source, &replacement, &drawable) &&
            source == (id<MTLTexture>)f.source && replacement == output && drawable == (id<MTLTexture>)f.drawable,
            "precommit evidence exposes only actual encoded, applied, closed-frame texture objects");
    commit(f.cb);
    require(!ufr_cpp_spatial_evidence_textures(f.cb, &source, &replacement, &drawable),
            "evidence must be requested before Spatial commit marks the frame committed");
    source = nil; replacement = nil; drawable = nil;
    ufr_cpp_spatial_commit(f.cb); require(f.cb.handlers.count == 1 && !f.cb.handlerAfterCommit,
            "double commit cannot register a second completion handler");
    f.cb.GPUStartTime = 20; f.cb.GPUEndTime = 20.002; [f.cb complete]; NSDictionary* d = trace(@"genuine");
    require([d[@"encode"][@"sequence"] unsignedLongLongValue] < [d[@"finalFactory"][@"sequence"] unsignedLongLongValue] &&
            [d[@"sourceEnd"][@"originalEndReturned"] boolValue] && [d[@"finalEnd"][@"originalEndReturned"] boolValue] &&
            [d[@"replacement"][@"prepared"] boolValue] && [d[@"replacement"][@"applied"] boolValue] &&
            [d[@"laterOriginalBindings"] unsignedIntegerValue] == 3 &&
            [d[@"completion"][@"status"] unsignedIntegerValue] == MTLCommandBufferStatusCompleted &&
            [d[@"completion"][@"gpuTimingValid"] boolValue] && d[@"completion"][@"power"],
            "completed trace distinguishes encode, original factory/end, prepared/applied replacement and later original UI bindings");
}

// Break caught: touching metadata or replacing a caller pointer on inactive paths.
static void test_inactive_forwarding_and_windows()
{
    reset(); Fixture f = fixture(); CSEncoder* e = produceAndFinal(f); g_metadata_reads = 0;
    require(bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source && bind(e, nil, 4) == nil,
            "unarmed single binding forwards source and nil exactly");
    id<MTLTexture> __unsafe_unretained values[3] = {nil, (id<MTLTexture>)f.source, nil};
    require(!binds(e, values, NSMakeRange(4, 3)) && !binds(e, nullptr, NSMakeRange(0, 1)) &&
            !binds(e, values, NSMakeRange(NSUIntegerMax, 2)) && g_metadata_reads == 0,
            "unarmed arrays, nil arrays, offset ranges and overflow do no metadata work");
    end(e); commit(f.cb); require(!f.cb.handlers.count && !g_encode_calls && !ufr_cpp_spatial_failed(),
            "default-off never creates a scaler/output/handler or fails the root policy");
    for (unsigned mode = 0; mode < 3; ++mode) {
        reset(); ufr_cpp_spatial_arm(@"inactive", 1, 101, 105);
        if (mode == 0) g_probeInternal = 1;
        if (mode == 1) g_test_stopping = true;
        if (mode == 2) g_test_time = 106;
        Fixture noWork = fixture(); CSEncoder* final = produceAndFinal(noWork);
        require(bind(final, (id<MTLTexture>)noWork.source) == (id<MTLTexture>)noWork.source && !g_encode_calls,
                "internal, stopping and expired operations cannot encode or replace");
        end(final); commit(noWork.cb); g_probeInternal = 0; g_test_stopping = false;
    }
    reset(); ufr_cpp_spatial_arm(@"early", 1, 101, 105); Fixture early = fixture();
    g_test_time = 101; CSEncoder* final = produceAndFinal(early);
    require(!g_encode_calls && bind(final, (id<MTLTexture>)early.source) == (id<MTLTexture>)early.source,
            "CB returned before notBefore cannot become eligible later"); end(final); commit(early.cb);
    reset(); Fixture old = fixture(); ufr_cpp_spatial_arm(@"oldcb", 1, 100, 105);
    final = produceAndFinal(old); require(!g_encode_calls, "a CB created before arm has no creation token"); end(final); commit(old.cb);
    reset(); ufr_cpp_spatial_arm(@"expired-bind", 1, 100, 105); Fixture expired = fixture(); final = produceAndFinal(expired);
    g_test_time = 106; require(bind(final, (id<MTLTexture>)expired.source) == (id<MTLTexture>)expired.source,
            "window expiry after encode forbids replacement"); end(final); commit(expired.cb); [expired.cb complete];
}

// Break caught: accepting an alias, changed geometry, unsupported usage, or undefined store.
static void test_invalid_resource_and_descriptor_boundaries()
{
    for (unsigned mode = 0; mode < 16; ++mode) {
        reset(); ufr_cpp_spatial_arm(@"invalid", 1, 100, 105); Fixture f = fixture();
        switch (mode) {
            case 0: f.source.width = 1920; break;
            case 1: f.source.height = 1200; break;
            case 2: f.source.pixelFormat = MTLPixelFormatBGRA8Unorm; break;
            case 3: f.source.usage = MTLTextureUsageRenderTarget; break;
            case 4: f.source.storageMode = MTLStorageModeMemoryless; break;
            case 5: f.source.sampleCount = 4; break;
            case 6: f.source.parentTexture = texture(f.cb.device); break;
            case 7: f.source.mipmapLevelCount = 2; break;
            case 8: f.sourceDescriptor.colorAttachments[0].storeAction = MTLStoreActionDontCare; break;
            case 9: f.sourceDescriptor.colorAttachments[0].resolveTexture = (id<MTLTexture>)texture(f.cb.device); break;
            case 10: f.sourceDescriptor.colorAttachments[0].level = 1; break;
            case 11: f.source.hazardTrackingMode = MTLHazardTrackingModeUntracked; break;
            case 12: f.drawable.width = 1920; break;
            case 13: f.drawable.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB; break;
            case 14: f.source.device = (id<MTLDevice>)[CSDevice new]; break;
            case 15: f.finalDescriptor.colorAttachments[1].texture = (id<MTLTexture>)texture(f.cb.device); break;
        }
        CSEncoder* e = produceAndFinal(f);
        require(!g_encode_calls && bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source && ufr_cpp_spatial_failed(),
                "invalid exact source/final resource descriptor fails the arm and forwards original textures");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); ufr_cpp_spatial_arm(@"unknown-drawable", 1, 100, 105); Fixture unmarked = fixture(nil, false);
    CSEncoder* e = produceAndFinal(unmarked); require(!g_encode_calls, "a plausible texture label/geometry cannot stand in for actual drawable discovery");
    end(e); commit(unmarked.cb);
    for (NSString* tag in @[@"", @"../../escape", @"bad tag", @"中文", @"abcdefghijklmnopqrstuvwxyz0123456789ABCDE"]) {
        reset(); ufr_cpp_spatial_arm(tag, 1, 100, 105); Fixture f = fixture(); e = produceAndFinal(f);
        require(!g_encode_calls && !f.cb.handlers.count, "unsafe tags cannot arm"); end(e); commit(f.cb);
    }
    for (double until : {102.0, 131.0, static_cast<double>(INFINITY)}) {
        reset(); ufr_cpp_spatial_arm(@"bad-duration", 1, 100, until); Fixture f = fixture(); e = produceAndFinal(f);
        require(!g_encode_calls && !f.cb.handlers.count, "arm duration must be finite and within three to thirty seconds"); end(e); commit(f.cb);
    }
}

// Break caught: issuing MetalFX work inside any still-open original encoder.
static void test_closed_immediate_producer_and_aux_encoders()
{
    reset(); ufr_cpp_spatial_arm(@"open-render", 1, 100, 105); Fixture f = fixture();
    CSEncoder* source = begin(f.cb, f.sourceDescriptor); CSEncoder* final = begin(f.cb, f.finalDescriptor);
    require(!g_encode_calls && ufr_cpp_spatial_failed(), "open original render encoder rejects pre-final encode");
    end(source); end(final); commit(f.cb); [f.cb complete];
    reset(); ufr_cpp_spatial_arm(@"open-aux", 1, 100, 105); f = fixture(); end(begin(f.cb, f.sourceDescriptor));
    CSEncoder* aux = [CSEncoder new]; aux.cb = f.cb; ++f.cb.openEncoders; ufr_cpp_spatial_aux_begin(f.cb, aux);
    final = begin(f.cb, f.finalDescriptor); require(!g_encode_calls && ufr_cpp_spatial_failed(), "open compute/blit/AS/parallel/resource encoder blocks encode");
    [aux endEncoding]; ufr_cpp_spatial_aux_end(aux); end(final); commit(f.cb); [f.cb complete];
    reset(); ufr_cpp_spatial_arm(@"intervening", 1, 100, 105); f = fixture(); end(begin(f.cb, f.sourceDescriptor));
    aux = [CSEncoder new]; aux.cb = f.cb; ++f.cb.openEncoders; ufr_cpp_spatial_aux_begin(f.cb, aux);
    [aux endEncoding]; ufr_cpp_spatial_aux_end(aux); final = begin(f.cb, f.finalDescriptor);
    require(!g_encode_calls, "a closed intervening auxiliary encoder invalidates immediate source role"); end(final); commit(f.cb); [f.cb complete];
    reset(); ufr_cpp_spatial_arm(@"wrong-draw", 1, 100, 105); f = fixture(); end(begin(f.cb, f.sourceDescriptor), 0, 2, 0, 0, 114);
    final = begin(f.cb, f.finalDescriptor); require(!g_encode_calls, "source without observed fullscreen triangle is ineligible"); end(final); commit(f.cb); [f.cb complete];
}

// Break caught: rewriting an unknown first slot or replacing later UI bindings.
static void test_exact_first_binding_and_prepared_applied()
{
    for (unsigned mode = 0; mode < 6; ++mode) {
        reset(); ufr_cpp_spatial_arm(@"bad-bind", 1, 100, 105); Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
        id<MTLTexture> __unsafe_unretained values[2] = {(id<MTLTexture>)f.source, nil};
        bool changed = false;
        if (mode == 0) changed = binds(e, values, NSMakeRange(4, 1));
        if (mode == 1) changed = binds(e, nullptr, NSMakeRange(0, 1));
        if (mode == 2) changed = binds(e, values, NSMakeRange(0, 2));
        if (mode == 3) changed = binds(e, values, NSMakeRange(0, 1), 0);
        if (mode == 4) { CSTexture* alias = texture(f.cb.device); alias.identifier = f.source.identifier; changed = bind(e, (id<MTLTexture>)alias) != (id<MTLTexture>)alias; }
        if (mode == 5) changed = bind(e, nil) != nil;
        require(!changed && ufr_cpp_spatial_failed() && bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source,
                "wrong first range/nil/capacity/alias rejects whole arm and never retries replacement later");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); ufr_cpp_spatial_arm(@"applied", 1, 100, 105); Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
    id<MTLTexture> actual = ufr_cpp_spatial_fragment(e, (id<MTLTexture>)f.source, 0);
    id<MTLTexture> a = nil, b = nil, c = nil;
    require(actual != (id<MTLTexture>)f.source && !ufr_cpp_spatial_evidence_textures(f.cb, &a, &b, &c),
            "prepared replacement alone does not count as applied or closed evidence");
    [e setFragmentTexture:actual atIndex:0]; ufr_cpp_spatial_fragment_applied(e, actual, 0);
    require(!ufr_cpp_spatial_evidence_textures(f.cb, &a, &b, &c), "evidence never emits while final encoder remains open");
    end(e); require(ufr_cpp_spatial_evidence_textures(f.cb, &a, &b, &c), "actual bind return plus original end permits exact evidence");
    a = nil; b = nil; c = nil; actual = nil; commit(f.cb); [f.cb complete];
    require(!ufr_cpp_spatial_evidence_textures(f.cb, &a, &b, &c), "completed resource cleanup forbids stale evidence handles");
}

// Break caught: returning FX after a factory/output/encode failure or bad completion.
static void test_factory_output_failures_and_completion_errors()
{
    for (unsigned mode = 0; mode < 8; ++mode) {
        reset(); ufr_cpp_spatial_arm(@"factory-failure", 1, 100, 105);
        if (mode == 0) g_supports = false;
        if (mode == 1) g_factory_nil = true;
        if (mode == 2) g_output_nil = true;
        if (mode == 3) g_bad_scaler_geometry = true;
        if (mode == 4) g_bad_output_geometry = true;
        if (mode == 5) g_color_usage = MTLTextureUsageShaderWrite;
        if (mode == 6) g_encode_throw = true;
        if (mode == 7) g_poison_ok = false;
        Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
        require(ufr_cpp_spatial_failed() && bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source,
                "unsupported, nil, mismatched usage/geometry, poison and throwing encode failures forward originals");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); ufr_cpp_spatial_arm(@"gpu-error", 1, 100, 105); Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
    bind(e, (id<MTLTexture>)f.source); end(e); commit(f.cb);
    f.cb.status = MTLCommandBufferStatusError; f.cb.error = [NSError errorWithDomain:@"CPU" code:99 userInfo:nil];
    f.cb.GPUStartTime = 20; f.cb.GPUEndTime = 19; [f.cb complete]; NSDictionary* d = trace(@"gpu-error");
    require(ufr_cpp_spatial_failed() && [d[@"completion"][@"error"][@"code"] integerValue] == 99 &&
            ![d[@"completion"][@"gpuTimingValid"] boolValue] && !d[@"completion"][@"gpuDurationSeconds"],
            "real error completion fails root policy and invalid timing never fabricates GPU duration");
}

// Break caught: releasing resources before completion, retaining them after, or forming cycles.
static void test_completion_lifetime_generation_and_stopping()
{
    for (unsigned mode = 0; mode < 3; ++mode) {
        reset(); ufr_cpp_spatial_arm(@"lifetime", 1, 100, 105);
        CSCommandBuffer* cb = nil; __weak CSTexture* source = nil; __weak CSTexture* output = nil;
        __weak CSTexture* drawable = nil; __weak id scaler = nil;
        @autoreleasepool {
            Fixture f = fixture(); cb = f.cb; source = f.source; drawable = f.drawable;
            CSEncoder* e = produceAndFinal(f); bind(e, (id<MTLTexture>)f.source); end(e);
            output = g_last_output; scaler = g_last_scaler;
        }
        require(source && output && drawable && scaler, "actual source/output/drawable/scaler survive caller release until completion");
        if (mode == 1) ufr_cpp_spatial_arm(@"new-generation", 1, 100, 105);
        if (mode == 2) g_test_stopping = true;
        commit(cb); [cb complete]; drain();
        require(!source && !output && !drawable && !scaler, "completion always clears all strong resources even after rearm or stopping");
        if (mode) require(files(@"lifetime").count == 0, "old or stopping completions produce no JSON");
        g_test_stopping = false;
    }
    reset(); ufr_cpp_spatial_arm(@"no-cycle", 1, 100, 105); __weak CSCommandBuffer* weakCB = nil; __weak CSEncoder* weakE = nil;
    @autoreleasepool { Fixture f = fixture(); weakCB = f.cb; CSEncoder* e = produceAndFinal(f); weakE = e; bind(e, (id<MTLTexture>)f.source); end(e); commit(f.cb); }
    require(!weakCB && !weakE, "frame associations and completion closure form no CB/encoder retain cycle");
    reset(); ufr_cpp_spatial_arm(@"old-generation", 1, 100, 105); Fixture old = fixture();
    CSEncoder* e = produceAndFinal(old); bind(e, (id<MTLTexture>)old.source); end(e); commit(old.cb);
    dispatch_suspend(ufr_diagnostics_queue()); [old.cb complete]; ufr_cpp_spatial_arm(@"fresh-generation", 1, 100, 105);
    ufr_cpp_spatial_created(old.cb); dispatch_resume(ufr_diagnostics_queue()); drain();
    require(files(@"old-generation").count == 0, "queued JSON is suppressed by new arm generation");
    Fixture fresh = fixture(); e = produceAndFinal(fresh); bind(e, (id<MTLTexture>)fresh.source); end(e); commit(fresh.cb); [fresh.cb complete];
    require(files(@"fresh-generation").count == 1, "new generation consumes only its fresh CB and cannot reuse old tokens");
}

// Break caught: consuming encode budget on ancillary CBs or racing beyond three FX CBs.
// Break caught: the HUD's first, drawable-only render pass consumes the FX
// budget and fails the arm before the next genuine scene CB can be observed.
static void test_drawable_only_overlay_before_scene()
{
    reset(); ufr_cpp_spatial_arm(@"hud-before-scene", 1, 100, 105);
    for (unsigned i = 0; i < 3; ++i) {
        Fixture hud = fixture();
        CSEncoder* overlay = begin(hud.cb, hud.finalDescriptor);
        CSTexture* small = texture(hud.cb.device, 600, 374);
        require(bind(overlay, (id<MTLTexture>)small) == (id<MTLTexture>)small,
                "drawable-only HUD submission preserves its original texture");
        end(overlay, 1, 0, 0, 6, 0); commit(hud.cb); [hud.cb complete];
        require(!ufr_cpp_spatial_failed() && !g_factory_calls && !g_encode_calls && !hud.cb.handlers.count,
                "a first drawable-only HUD pass cannot fail or consume the genuine scene FX arm");
    }
    require(files(@"hud-before-scene").count == 0, "HUD-only CBs cannot publish a selected FX frame");
    Fixture scene = fixture(); CSEncoder* final = produceAndFinal(scene);
    require(g_encode_calls == 1 && bind(final, (id<MTLTexture>)scene.source) != (id<MTLTexture>)scene.source,
            "the next closed genuine scene retains the full encode budget after HUD submissions");
    end(final); commit(scene.cb); [scene.cb complete];
    require(files(@"hud-before-scene").count == 1, "only the actual scene publishes completed FX evidence");
}

static void test_eligible_budget_and_transient_bounds()
{
    reset(); ufr_cpp_spatial_arm(@"budget", 99, 100, 105);
    for (unsigned i = 0; i < 8; ++i) { CSCommandBuffer* ancillary = created(); end(begin(ancillary, descriptor((id<MTLTexture>)texture(ancillary.device, 32, 32)))); commit(ancillary); [ancillary complete]; }
    for (unsigned i = 0; i < 4; ++i) {
        Fixture f = fixture(); CSEncoder* e = produceAndFinal(f); id<MTLTexture> value = bind(e, (id<MTLTexture>)f.source);
        require((i < 3) == (value != (id<MTLTexture>)f.source), "eligible drawable budget permits exactly three replacement CBs");
        end(e); commit(f.cb); [f.cb complete];
    }
    require(g_encode_calls == 3 && files(@"budget").count == 3, "small ancillary CBs do not consume genuine encode budget");
    reset(); ufr_cpp_spatial_arm(@"parallel", 3, 100, 105); std::thread workers[8];
    for (auto& worker : workers) worker = std::thread([] {
        @autoreleasepool { Fixture f = fixture(); CSEncoder* e = produceAndFinal(f); bind(e, (id<MTLTexture>)f.source); end(e); commit(f.cb); [f.cb complete]; }
    });
    for (auto& worker : workers) worker.join(); drain(); require(g_encode_calls == 3 && files(@"parallel").count == 3,
            "concurrent eligible descriptors cannot overdraw three-CB encode budget");
    reset(); ufr_cpp_spatial_arm(@"bounded", 1, 100, 105); NSMutableArray* held = [NSMutableArray array];
    for (unsigned i = 0; i < 33; ++i) [held addObject:created()]; Fixture f = fixture(held[32]); CSEncoder* e = produceAndFinal(f);
    require(!g_encode_calls, "fresh creation metadata is capped at thirty-two transient CB admissions per arm"); end(e); commit(f.cb);
}

// Break caught: rapid rearming allocating additional FX resources while the
// prior generation still owns three GPU command buffers that have not completed.
static void test_resource_cap_across_rearming()
{
    reset(); ufr_cpp_spatial_arm(@"held-generation", 3, 100, 105);
    NSMutableArray<CSCommandBuffer*>* held = [NSMutableArray array];
    for (unsigned i = 0; i < 3; ++i) {
        Fixture f = fixture(); CSEncoder* e = produceAndFinal(f); bind(e, (id<MTLTexture>)f.source);
        end(e); [held addObject:f.cb];
    }
    require(g_encode_calls == 3, "three retained work sets are admitted before rapid rearm");
    ufr_cpp_spatial_arm(@"cannot-overallocate", 3, 100, 105);
    Fixture fourth = fixture(); CSEncoder* e = produceAndFinal(fourth);
    require(g_factory_calls == 3 && g_encode_calls == 3 && ufr_cpp_spatial_failed() &&
            bind(e, (id<MTLTexture>)fourth.source) == (id<MTLTexture>)fourth.source,
            "new arm cannot allocate a fourth scaler/output while three old generations retain pending GPU work");
    end(e); commit(fourth.cb); [fourth.cb complete];
    for (CSCommandBuffer* cb in held) { commit(cb); [cb complete]; }
    ufr_cpp_spatial_arm(@"capacity-restored", 1, 100, 105); Fixture fresh = fixture(); e = produceAndFinal(fresh);
    require(g_encode_calls == 4 && bind(e, (id<MTLTexture>)fresh.source) != (id<MTLTexture>)fresh.source,
            "actual completion releases the cross-generation resource cap for a fresh arm");
    end(e); commit(fresh.cb); [fresh.cb complete];
}

static CSCommandBuffer* createdOnDevice(CSDevice* device)
{
    CSCommandBuffer* cb = [CSCommandBuffer new]; cb.device = device;
    ufr_cpp_spatial_created(cb); return cb;
}

// Break caught: extending persistence by rearming each window, or retaining
// the old 30-second expiry while presenting a persistent CPU status flag.
static void test_persistent_reuse_without_rearming_and_explicit_cancel()
{
    reset(); armPersistent(@"persistent-reuse", 100); CSDevice* device = [CSDevice new];
    uint64_t generation = [continuousStatus()[@"generation"] unsignedLongLongValue];
    for (unsigned i = 0; i < 64; ++i) {
        g_test_time = 100 + 3.2 * i;
        @autoreleasepool {
            Fixture f = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(f);
            require(bind(e, (id<MTLTexture>)f.source) != (id<MTLTexture>)f.source,
                    "explicit persistent arm keeps replacing eligible scenes beyond thirty seconds without rearming");
            end(e); commit(f.cb); [f.cb complete];
        }
    }
    g_test_time = 310;
    NSDictionary* status = continuousStatus();
    require([status[@"active"] boolValue] && [status[@"persistent"] boolValue] &&
            ![status[@"expired"] boolValue] && [status[@"generation"] unsignedLongLongValue] == generation &&
            std::isfinite([status[@"until"] doubleValue]) && [NSJSONSerialization isValidJSONObject:status],
            "persistent status stays active in one generation after 300 seconds with a finite JSON expiry");
    require([status[@"completed"] unsignedIntegerValue] == 64 && [status[@"reuse"] unsignedIntegerValue] == 63 &&
            g_factory_calls == 1 && g_output_calls == 1 && ![status[@"inFlight"] unsignedIntegerValue] &&
            ![status[@"errors"] unsignedIntegerValue] && files(@"persistent-reuse").count == 3,
            "persistent scenes reuse completed work and retain only first-three detailed records");
    __weak id output = g_last_output, scaler = g_last_scaler;
    require(output && scaler, "completed persistent work remains in its bounded idle pool");
    ufr_cpp_spatial_arm(nil, 0, 0, 0);
    require(!output && !scaler && ![continuousStatus()[@"active"] boolValue],
            "explicit cancellation clears persistent idle output/scaler and disables admission");

    reset(); armContinuous(@"continuous-still-bounded", 100, 131);
    Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
    require(!g_encode_calls && !f.cb.handlers.count && ![continuousStatus()[@"active"] boolValue],
            "ordinary continuous arm still rejects a thirty-one-second duration");
    end(e); commit(f.cb); [f.cb complete];
    armContinuous(@"continuous-persistent-false", 100, 105);
    require(![continuousStatus()[@"persistent"] boolValue], "ordinary continuous status explicitly remains nonpersistent");
}

// Break caught: stopping after three scenes, accumulating a 32-entry admission
// budget, or re-creating a scaler/output after every actual GPU completion.
static void test_continuous_reuse_over_forty_scenes()
{
    reset(); armContinuous(@"continuous-reuse", 100, 105); CSDevice* device = [CSDevice new];
    for (unsigned i = 0; i < 45; ++i) {
        @autoreleasepool {
            Fixture f = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(f);
            require(bind(e, (id<MTLTexture>)f.source) != (id<MTLTexture>)f.source,
                    "continuous mode must replace every eligible scene beyond the old three-frame and 32-CB budgets");
            end(e); commit(f.cb); f.cb.GPUStartTime = 20 + i; f.cb.GPUEndTime = 20.002 + i; [f.cb complete];
        }
    }
    NSDictionary* status = continuousStatus();
    require([status[@"selected"] unsignedIntegerValue] == 45 && [status[@"encoded"] unsignedIntegerValue] == 45 &&
            [status[@"applied"] unsignedIntegerValue] == 45 && [status[@"committed"] unsignedIntegerValue] == 45 &&
            [status[@"completed"] unsignedIntegerValue] == 45 && ![status[@"errors"] unsignedIntegerValue] &&
            ![status[@"inFlight"] unsignedIntegerValue] && [status[@"reuse"] unsignedIntegerValue] == 44 &&
            [status[@"peakInFlight"] unsignedIntegerValue] == 1 && g_factory_calls == 1 && g_output_calls == 1 &&
            [status[@"poolFactoryCount"] unsignedIntegerValue] == 1 && [status[@"outputCount"] unsignedIntegerValue] == 1,
            "continuous CPU aggregate must count every scene and completed work reuse without factory/output churn");
    require([status[@"gpuTimingValidCount"] unsignedIntegerValue] == 45 &&
            fabs([status[@"gpuDurationTotalSeconds"] doubleValue] - 0.09) < 0.000001 &&
            fabs([status[@"gpuDurationMaxSeconds"] doubleValue] - 0.002) < 0.000001 &&
            files(@"continuous-reuse").count == 3,
            "only the first three scene CBs publish detail while all genuine current completions aggregate timing");
}

// Break caught: sharing an in-flight scaler/output, a fourth lease, or allowing
// a stale completion to touch GPU status or contaminate a replacement summary.
static void test_continuous_three_leases_and_stale_completion()
{
    reset(); armContinuous(@"continuous-held", 100, 105); CSDevice* device = [CSDevice new];
    NSMutableArray<CSCommandBuffer*>* held = [NSMutableArray array]; NSMutableArray* outputs = [NSMutableArray array];
    for (unsigned i = 0; i < 3; ++i) {
        Fixture f = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(f);
        id value = bind(e, (id<MTLTexture>)f.source); require(value != f.source && ![outputs containsObject:value],
                "each of three in-flight scenes exclusively owns a distinct output");
        [outputs addObject:value]; end(e); commit(f.cb); [held addObject:f.cb];
    }
    require([continuousStatus()[@"inFlight"] unsignedIntegerValue] == 3 && g_factory_calls == 3,
            "three unresolved GPU completions consume exactly three global leases");
    Fixture fourth = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(fourth);
    require(ufr_cpp_spatial_failed() && bind(e, (id<MTLTexture>)fourth.source) == (id<MTLTexture>)fourth.source &&
            g_factory_calls == 3 && g_output_calls == 3 && [continuousStatus()[@"errors"] unsignedIntegerValue] == 1,
            "a fourth busy scene fails closed before factory/output allocation so the controller can restore native");
    end(e); commit(fourth.cb); [fourth.cb complete];
    armContinuous(@"continuous-new-generation", 100, 105); unsigned reads = g_cb_reads;
    for (CSCommandBuffer* cb in held) [cb complete];
    require(g_cb_reads == reads && ![continuousStatus()[@"completed"] unsignedIntegerValue] &&
            ![continuousStatus()[@"errors"] unsignedIntegerValue],
            "old generation callbacks only release leases and cannot query GPU or update the new summary");
    Fixture fresh = fixture(createdOnDevice(device)); e = produceAndFinal(fresh);
    require(bind(e, (id<MTLTexture>)fresh.source) != (id<MTLTexture>)fresh.source,
            "actual stale completion releases global capacity for a fresh generation");
    end(e); commit(fresh.cb); [fresh.cb complete];
}

// Break caught: allocating new work after three actual completions or pooling
// work across distinct actual devices within the same continuous generation.
static void test_continuous_three_completed_work_reuse_and_device_change()
{
    reset(); armContinuous(@"continuous-three-reuse", 100, 105); CSDevice* device = [CSDevice new];
    for (unsigned round = 0; round < 2; ++round) {
        NSMutableArray<CSCommandBuffer*>* held = [NSMutableArray array];
        for (unsigned i = 0; i < 3; ++i) {
            Fixture f = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(f);
            require(bind(e, (id<MTLTexture>)f.source) != (id<MTLTexture>)f.source,
                    "all three completed work slots remain usable for the next three in-flight scenes");
            end(e); commit(f.cb); [held addObject:f.cb];
        }
        require([continuousStatus()[@"inFlight"] unsignedIntegerValue] == 3,
                "each round owns three real outstanding completion leases");
        for (CSCommandBuffer* cb in held) [cb complete];
    }
    require(g_factory_calls == 3 && g_output_calls == 3 && [continuousStatus()[@"reuse"] unsignedIntegerValue] == 3 &&
            [continuousStatus()[@"peakInFlight"] unsignedIntegerValue] == 3,
            "three completed scaler/output objects are reused without a fourth allocation");
    CSDevice* changed = [CSDevice new]; Fixture fresh = fixture(createdOnDevice(changed));
    CSEncoder* e = produceAndFinal(fresh); id<MTLTexture> output = bind(e, (id<MTLTexture>)fresh.source);
    require(output != (id<MTLTexture>)fresh.source && output.device == (id<MTLDevice>)changed &&
            g_factory_calls == 4 && g_output_calls == 4,
            "a changed actual CB device requires a fresh device-matching scaler/output");
    end(e); commit(fresh.cb); [fresh.cb complete];
}

// Break caught: losing a summary on cancel/expiry, doing Metal metadata work in
// status, admitting pre-window CBs, or querying late stopping GPU completions.
static void test_continuous_cpu_status_cancel_expiry_and_drop()
{
    reset(); armContinuous(@"continuous-window", 101, 105);
    unsigned reads = g_cb_reads, metadata = g_metadata_reads; g_probeInternal = 1;
    NSDictionary* status = continuousStatus(); g_probeInternal = 0;
    require([status[@"tag"] isEqual:@"continuous-window"] && [status[@"notBefore"] doubleValue] == 101 &&
            [status[@"until"] doubleValue] == 105 && g_cb_reads == reads && g_metadata_reads == metadata,
            "pure CPU continuous status is available internally before notBefore with tag and window");
    Fixture early = fixture(); g_test_time = 101; CSEncoder* e = produceAndFinal(early);
    require(bind(e, (id<MTLTexture>)early.source) == (id<MTLTexture>)early.source && !g_encode_calls,
            "a pre-window CB stays ineligible even when its producer closes later"); end(e); commit(early.cb);
    for (unsigned mode = 0; mode < 3; ++mode) {
        reset(); armContinuous(@"continuous-late", 100, 105); CSCommandBuffer* cb = nil;
        @autoreleasepool {
            Fixture f = fixture(); cb = f.cb; e = produceAndFinal(f); bind(e, (id<MTLTexture>)f.source); end(e); commit(cb);
        }
        if (mode == 0) ufr_cpp_spatial_arm(nil, 0, 0, 0);
        if (mode == 1) g_test_time = 106;
        if (mode == 2) g_test_stopping = true;
        reads = g_cb_reads; [cb complete]; status = continuousStatus();
        require(g_cb_reads == reads && [status[@"tag"] isEqual:@"continuous-late"] &&
                ![status[@"active"] boolValue] && ![status[@"inFlight"] unsignedIntegerValue] &&
                ![status[@"completed"] unsignedIntegerValue] && files(@"continuous-late").count == 0,
                "cancelled, expired and stopping completion preserves its CPU summary but does no GPU query/file work");
        require(mode != 1 || [status[@"expired"] boolValue], "expiry is visible in cached status");
        require(mode != 2 || [status[@"stopping"] boolValue], "stopping is visible in cached status");
    }
    reset(); armContinuous(@"continuous-drop", 100, 105); __weak CSCommandBuffer* weakCB = nil;
    @autoreleasepool {
        Fixture f = fixture(); weakCB = f.cb; e = produceAndFinal(f); bind(e, (id<MTLTexture>)f.source); end(e);
    }
    e = nil;
    require(!weakCB && ![continuousStatus()[@"inFlight"] unsignedIntegerValue] &&
            [continuousStatus()[@"dropped"] unsignedIntegerValue] == 1,
            "dropping an unsubmitted CB breaks no cycle, releases exactly one lease and records one drop");
}

// Break caught: leaking leases after a throwing completion registration,
// factory/output/setup/encode failure, or reporting timing on an errored CB.
static void test_continuous_failure_cleanup_and_gpu_error_timing()
{
    for (unsigned mode = 0; mode < 6; ++mode) {
        reset(); armContinuous(@"continuous-failure", 100, 105);
        if (mode == 0) g_handler_throw = true;
        if (mode == 1) g_factory_throw = true;
        if (mode == 2) g_output_throw = true;
        if (mode == 3) g_factory_nil = true;
        if (mode == 4) g_output_nil = true;
        if (mode == 5) g_encode_throw = true;
        @autoreleasepool {
            Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
            require(ufr_cpp_spatial_failed() && bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source,
                    "continuous registration/factory/output/encode failure always forwards the exact original");
            end(e); commit(f.cb); [f.cb complete];
        }
        require(![continuousStatus()[@"inFlight"] unsignedIntegerValue] &&
                [continuousStatus()[@"errors"] unsignedIntegerValue] == 1,
                "each continuous failed scene releases its lease exactly once and counts one error");
    }
    reset(); armContinuous(@"continuous-error-timing", 100, 105); Fixture f = fixture(); CSEncoder* e = produceAndFinal(f);
    bind(e, (id<MTLTexture>)f.source); end(e); commit(f.cb); f.cb.status = MTLCommandBufferStatusError;
    f.cb.error = [NSError errorWithDomain:@"CPU" code:1 userInfo:nil]; f.cb.GPUStartTime = 20; f.cb.GPUEndTime = 20.002;
    unsigned reads = g_cb_reads; [f.cb complete]; NSDictionary* status = continuousStatus();
    require(g_cb_reads == reads + 2 && ufr_cpp_spatial_failed() &&
            ![status[@"gpuTimingValidCount"] unsignedIntegerValue] &&
            ![status[@"gpuDurationTotalSeconds"] doubleValue] && ![status[@"inFlight"] unsignedIntegerValue],
            "a genuine error completion reads only actual status/error and cannot publish plausible GPU timing");
}

// A long run saves only three detailed frames. Its first later failure must
// remain diagnosable without extending trace capture or querying GPU in status.
static void test_first_failure_after_detail_budget()
{
    reset(); armPersistent(@"late-failure", 100); CSDevice* device = [CSDevice new];
    for (unsigned i = 0; i < 4; ++i) {
        Fixture f = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(f);
        bind(e, (id<MTLTexture>)f.source); end(e); commit(f.cb); [f.cb complete];
    }
    Fixture failed = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(failed);
    require(bind(e, (id<MTLTexture>)failed.drawable) == (id<MTLTexture>)failed.drawable,
            "a late changed final source preserves its exact original and fails closed");
    end(e); commit(failed.cb); [failed.cb complete];
    unsigned reads = g_cb_reads, metadata = g_metadata_reads;
    NSDictionary* first = continuousStatus()[@"firstFailure"];
    require([first[@"reason"] isEqual:@"first-final-fragment-not-exact-source-slot-zero"] &&
            [first[@"encoded"] boolValue] && ![first[@"applied"] boolValue],
            "first late failure reason and CPU phase survive beyond the first-three detail budget");
    require(g_cb_reads == reads && g_metadata_reads == metadata &&
            files(@"late-failure").count == 3 && [NSJSONSerialization isValidJSONObject:first],
            "failure status queries no GPU and does not increase detailed file count");
    ufr_cpp_spatial_arm(nil, 0, 0, 0);
    require([continuousStatus()[@"firstFailure"] isEqual:first],
            "native cancellation retains the first failure for diagnosis");
    armPersistent(@"late-failure-fresh", 100);
    require(continuousStatus()[@"firstFailure"] == [NSNull null],
            "a fresh generation cannot inherit the previous failure");
}

// Keep the actual last closed pass topology when a long-running scene fails
// before encode. No GPU inspection is permitted while reading the summary.
static void test_first_unsupported_bounded_pass_breadcrumbs()
{
    reset(); armPersistent(@"pass-breadcrumbs", 100); Fixture f = fixture();
    for (unsigned i = 0; i < 12; ++i) {
        CSTexture* target = texture(f.cb.device, 64 + i, 32, MTLPixelFormatRGBA8Unorm);
        CSEncoder* e = begin(f.cb, descriptor((id<MTLTexture>)target));
        end(e, 2, i, 0, 6, i * 3);
    }
    CSEncoder* final = begin(f.cb, f.finalDescriptor);
    require(!ufr_cpp_spatial_failed() && !g_encode_calls && !g_output_calls,
            "unrecognized untouched topology stays unencoded and paused during diagnosis");
    unsigned reads = g_cb_reads, metadata = g_metadata_reads;
    NSDictionary* failure = continuousStatus()[@"firstUnsupported"];
    NSArray* passes = failure[@"recentPasses"];
    require(passes.count == 8 && [failure[@"passObservationLimit"] unsignedIntegerValue] == 8 &&
            ![failure[@"candidatePresent"] boolValue] && ![failure[@"candidateClosed"] boolValue],
            "first unsupported observation preserves only eight recent CPU pass observations and candidate closure");
    for (unsigned i = 0; i < 8; ++i) {
        NSDictionary* p = passes[i];
        require([p[@"encoderIndex"] unsignedIntegerValue] == i + 4 &&
                [p[@"width"] unsignedIntegerValue] == i + 68 && [p[@"height"] unsignedIntegerValue] == 32 &&
                [p[@"closed"] boolValue] && [p[@"kind"] isEqual:@"render"] &&
                [p[@"draws"] unsignedIntegerValue] == 2 && [p[@"indexedDraws"] unsignedIntegerValue] == i + 4 &&
                [p[@"vertices"] unsignedIntegerValue] == 6 &&
                ![p[@"strictScaledAttachment"] boolValue] && ![p[@"strictNativeAttachment"] boolValue],
                "breadcrumb order, geometry and draw profile describe the original closed encoders");
    }
    require(g_cb_reads == reads && g_metadata_reads == metadata && [NSJSONSerialization isValidJSONObject:failure],
            "bounded unsupported reporting uses cached CPU primitives without GPU queries");
    end(final); commit(f.cb); [f.cb complete];
    require([continuousStatus()[@"firstUnsupported"] isEqual:failure],
            "later final encoder observations cannot mutate the saved first unsupported topology");

    reset(); armPersistent(@"aux-breadcrumb", 100); f = fixture();
    end(begin(f.cb, f.sourceDescriptor)); CSEncoder* aux = [CSEncoder new];
    ufr_cpp_spatial_aux_begin(f.cb, aux); ufr_cpp_spatial_aux_end(aux);
    final = begin(f.cb, f.finalDescriptor);
    passes = continuousStatus()[@"firstUnsupported"][@"recentPasses"];
    require(passes.count == 2 && [passes[0][@"strictScaledAttachment"] boolValue] &&
            [passes[1][@"kind"] isEqual:@"aux"] && [passes[1][@"closed"] boolValue],
            "an auxiliary pass clearing an exact scaled producer remains distinguishable from a native path");
    end(final); commit(f.cb); [f.cb complete];
}

// ESC switches this build from the scaled world camera to a native 3K menu
// producer. It must pass through without spending FX work or disarming the
// user's request, then resume exact 2K FX on the same generation.
static void test_native_menu_pass_through_and_world_resume()
{
    reset(); armPersistent(@"native-menu-resume", 100); CSDevice* device = [CSDevice new];
    const uint64_t generation = [continuousStatus()[@"generation"] unsignedLongLongValue];
    for (unsigned round = 0; round < 4; ++round) {
        Fixture menu = fixture(createdOnDevice(device)); menu.source.width = 3024; menu.source.height = 1890;
        unsigned factories = g_factory_calls, outputs = g_output_calls, encodes = g_encode_calls;
        end(begin(menu.cb, menu.sourceDescriptor), 1, 0, 0, 3, 0);
        CSEncoder* e = begin(menu.cb, menu.finalDescriptor);
        id<MTLTexture> __unsafe_unretained values[1] = {(id<MTLTexture>)menu.source};
        require(!binds(e, values, NSMakeRange(0, 1)) && menu.cb.handlers.count == 0 &&
                g_factory_calls == factories && g_output_calls == outputs && g_encode_calls == encodes &&
                !ufr_cpp_spatial_failed(),
                "an exact native menu producer forwards its original array with no FX, completion handler or fatal failure");
        end(e); commit(menu.cb); [menu.cb complete];
        NSDictionary* paused = continuousStatus();
        require([paused[@"active"] boolValue] && [paused[@"nativePassThroughCandidates"] unsignedIntegerValue] == round + 1 &&
                [paused[@"lastObservedPath"] isEqual:@"native-pass-through"] &&
                [paused[@"selected"] unsignedIntegerValue] == round &&
                [paused[@"completed"] unsignedIntegerValue] == round && ![paused[@"inFlight"] unsignedIntegerValue],
                "native observations preserve the request and never count as selected or GPU-completed FX");
        g_test_time = 100 + round * 120;
        Fixture world = fixture(createdOnDevice(device)); e = produceAndFinal(world);
        require(bind(e, (id<MTLTexture>)world.source) != (id<MTLTexture>)world.source,
                "returning to a strict 2K world producer resumes actual replacement without a new request");
        end(e); commit(world.cb); [world.cb complete];
        NSDictionary* resumed = continuousStatus();
        require([resumed[@"generation"] unsignedLongLongValue] == generation && ![resumed[@"errors"] unsignedIntegerValue] &&
                [resumed[@"lastObservedPath"] isEqual:@"spatial"] &&
                [resumed[@"encoded"] unsignedIntegerValue] == round + 1 &&
                [resumed[@"applied"] unsignedIntegerValue] == round + 1 &&
                [resumed[@"completed"] unsignedIntegerValue] == round + 1,
                "menu and world transitions keep one generation and separate native observations from actual FX completions");
    }
    unsigned reads = g_cb_reads, metadata = g_metadata_reads; (void)continuousStatus();
    require(g_factory_calls == 1 && g_output_calls == 1 && files(@"native-menu-resume").count == 3 &&
            g_cb_reads == reads && g_metadata_reads == metadata,
            "native menus retain the reusable completed work pool and first-three FX detail budget with CPU-only status");
    reset(); armPersistent(@"native-menu-in-flight", 100); device = [CSDevice new];
    Fixture held = fixture(createdOnDevice(device)); CSEncoder* heldFinal = produceAndFinal(held);
    bind(heldFinal, (id<MTLTexture>)held.source); end(heldFinal); commit(held.cb);
    Fixture menu = fixture(createdOnDevice(device)); menu.source.width = 3024; menu.source.height = 1890;
    end(begin(menu.cb, menu.sourceDescriptor), 1, 0, 0, 3, 0);
    CSEncoder* e = begin(menu.cb, menu.finalDescriptor); bind(e, (id<MTLTexture>)menu.source); end(e); commit(menu.cb);
    require([continuousStatus()[@"inFlight"] unsignedIntegerValue] == 1 && !menu.cb.handlers.count &&
            ![continuousStatus()[@"completed"] unsignedIntegerValue],
            "a native menu cannot release, reuse, or complete older in-flight FX resources");
    Fixture resumed = fixture(createdOnDevice(device)); e = produceAndFinal(resumed);
    require(bind(e, (id<MTLTexture>)resumed.source) != (id<MTLTexture>)resumed.source && g_factory_calls == 2,
            "a new world frame cannot reuse an older in-flight FX work set");
    end(e); commit(resumed.cb);
    [held.cb complete];
    NSDictionary* late = continuousStatus();
    require([late[@"lastObservedPath"] isEqual:@"spatial"] && [late[@"inFlight"] unsignedIntegerValue] == 1 &&
            [late[@"successfulFXCompleted"] unsignedIntegerValue] == 1 &&
            [late[@"lastSuccessfulFXCompletedFrameSequence"] unsignedLongLongValue] <
                [late[@"lastNativeCandidateFrameSequence"] unsignedLongLongValue],
            "a late pre-menu FX completion stays behind the native boundary while the new world frame is in flight");
    [resumed.cb complete]; late = continuousStatus();
    require([late[@"successfulFXCompleted"] unsignedIntegerValue] == 2 &&
            [late[@"lastSuccessfulFXCompletedFrameSequence"] unsignedLongLongValue] >
                [late[@"lastNativeCandidateFrameSequence"] unsignedLongLongValue],
            "the new world frame's actual successful completion advances past the native boundary");
    Fixture reused = fixture(createdOnDevice(device)); e = produceAndFinal(reused);
    require(bind(e, (id<MTLTexture>)reused.source) != (id<MTLTexture>)reused.source && g_factory_calls == 2,
            "completed old work returns to the pool for subsequent world frames");
    end(e); commit(reused.cb); [reused.cb complete];
}

// A native pass-through is an exact observed alternative, not a general
// relaxation of FX eligibility: unsupported continuous CBs stay completely original.
static void test_native_menu_validation_stays_strict()
{
    for (unsigned formatCase = 0; formatCase < 24; ++formatCase) {
        unsigned mode = formatCase % 12;
        reset(); armPersistent(@"native-menu-invalid", 100); Fixture f = fixture();
        f.source.width = 3024; f.source.height = 1890;
        f.source.pixelFormat = formatCase < 12 ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatRGBA8Unorm_sRGB;
        switch (mode) {
            case 0: f.source.width = 1920; break;
            case 1: f.source.pixelFormat = MTLPixelFormatBGRA8Unorm; break;
            case 2: f.source.usage = MTLTextureUsageRenderTarget; break;
            case 3: f.source.parentTexture = texture(f.cb.device, 3024, 1890); break;
            case 4: f.sourceDescriptor.colorAttachments[0].storeAction = MTLStoreActionDontCare; break;
            case 5: f.drawable.height = 1200; break;
            case 6: f.finalDescriptor.colorAttachments[1].texture = (id<MTLTexture>)texture(f.cb.device); break;
            case 7: f.source.device = (id<MTLDevice>)[CSDevice new]; break;
            case 8: f.source.sampleCount = 4; break;
            case 9: f.source.hazardTrackingMode = MTLHazardTrackingModeUntracked; break;
            case 10: f.source.storageMode = MTLStorageModeShared; break;
        }
        end(begin(f.cb, f.sourceDescriptor), 1, mode == 11 ? 2 : 0, 0, 3, mode == 11 ? 114 : 0);
        CSEncoder* e = begin(f.cb, f.finalDescriptor);
        require(!ufr_cpp_spatial_failed() && !g_encode_calls && !f.cb.handlers.count &&
                bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source &&
                ![continuousStatus()[@"nativePassThroughCandidates"] unsignedIntegerValue] &&
                [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1,
                "invalid native geometry or resources are not accepted as native or FX; untouched CB stays unsupported");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); armPersistent(@"native-menu-intervening", 100); Fixture f = fixture();
    f.source.width = 3024; f.source.height = 1890; end(begin(f.cb, f.sourceDescriptor), 1, 0, 0, 3, 0);
    CSEncoder* aux = [CSEncoder new]; aux.cb = f.cb; ++f.cb.openEncoders; ufr_cpp_spatial_aux_begin(f.cb, aux);
    [aux endEncoding]; ufr_cpp_spatial_aux_end(aux);
    CSEncoder* e = begin(f.cb, f.finalDescriptor);
    require(!ufr_cpp_spatial_failed() && ![continuousStatus()[@"nativePassThroughCandidates"] unsignedIntegerValue] &&
            [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1 && !g_encode_calls,
            "an intervening auxiliary encoder stays unsupported instead of being mistaken for an immediate native producer");
    end(e); commit(f.cb); [f.cb complete];
    reset(); armPersistent(@"native-menu-second-target", 100); f = fixture();
    f.source.width = 3024; f.source.height = 1890; end(begin(f.cb, f.sourceDescriptor), 1, 0, 0, 3, 0);
    e = begin(f.cb, f.finalDescriptor); bind(e, (id<MTLTexture>)f.source); end(e);
    e = begin(f.cb, f.finalDescriptor);
    require(!ufr_cpp_spatial_failed() && [continuousStatus()[@"nativePassThroughCandidates"] unsignedIntegerValue] == 1 &&
            [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1 && !g_encode_calls,
            "a later drawable without a producer is unsupported and cannot inherit the native classification");
    end(e); commit(f.cb); [f.cb complete];
}

// Actual ESC transition: a closed scaled RGBA70 scene is followed by three
// native 3K RGBA71 fullscreen passes. They remain original sRGB rendering;
// only the resumed strict RGBA70 2K world frame may create Spatial work.
static void test_native_srgb_transition_chain()
{
    reset(); armPersistent(@"native-srgb-transition", 100); CSDevice* device = [CSDevice new];
    uint64_t generation = [continuousStatus()[@"generation"] unsignedLongLongValue];
    for (unsigned round = 0; round < 3; ++round) {
        Fixture transition = fixture(createdOnDevice(device));
        end(begin(transition.cb, transition.sourceDescriptor), 1, 0, 0, 3, 0);
        CSTexture* last = nil;
        for (unsigned i = 0; i < 3; ++i) {
            last = texture(device, 3024, 1890, MTLPixelFormatRGBA8Unorm_sRGB);
            end(begin(transition.cb, descriptor((id<MTLTexture>)last)), 1, 0, 0, 3, 0);
        }
        unsigned encodes = g_encode_calls, factories = g_factory_calls;
        CSEncoder* final = begin(transition.cb, transition.finalDescriptor);
        require(!ufr_cpp_spatial_failed() && !transition.cb.handlers.count &&
                bind(final, (id<MTLTexture>)last) == (id<MTLTexture>)last &&
                g_encode_calls == encodes && g_factory_calls == factories,
                "observed closed native 3K sRGB transition passes forward unchanged without encoding or cancelling FX");
        end(final); commit(transition.cb); [transition.cb complete];
        Fixture world = fixture(createdOnDevice(device)); final = produceAndFinal(world);
        require(bind(final, (id<MTLTexture>)world.source) != (id<MTLTexture>)world.source,
                "a native sRGB transition resumes genuine 2K RGBA70 Spatial on the same request");
        end(final); commit(world.cb); [world.cb complete];
        NSDictionary* status = continuousStatus();
        require([status[@"generation"] unsignedLongLongValue] == generation &&
                [status[@"nativePassThroughCandidates"] unsignedIntegerValue] == round + 1 &&
                [status[@"successfulFXCompleted"] unsignedIntegerValue] == round + 1 &&
                ![status[@"errors"] unsignedIntegerValue],
                "sRGB native observations never contaminate successful FX completion counts");
    }
    require(g_factory_calls == 1 && g_output_calls == 1,
            "native sRGB transitions preserve the completed pool for resumed world frames");
    reset(); armPersistent(@"scaled-srgb-rejected", 100); Fixture scaled = fixture();
    scaled.source.pixelFormat = MTLPixelFormatRGBA8Unorm_sRGB;
    CSEncoder* final = produceAndFinal(scaled);
    require(!ufr_cpp_spatial_failed() && !g_encode_calls &&
            [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1 &&
            ![continuousStatus()[@"nativePassThroughCandidates"] unsignedIntegerValue] &&
            bind(final, (id<MTLTexture>)scaled.source) == (id<MTLTexture>)scaled.source,
            "supporting native sRGB pass-through cannot admit sRGB as a 2K Spatial color input");
    end(final); commit(scaled.cb); [scaled.cb complete];
}

static void observeNativeMenu(CSDevice* device)
{
    Fixture menu = fixture(createdOnDevice(device)); menu.source.width = 3024; menu.source.height = 1890;
    end(begin(menu.cb, menu.sourceDescriptor), 1, 0, 0, 3, 0);
    CSEncoder* e = begin(menu.cb, menu.finalDescriptor);
    bind(e, (id<MTLTexture>)menu.source); end(e); commit(menu.cb); [menu.cb complete];
}
static Fixture observedReturnTransition(CSDevice* device, unsigned variation = 0)
{
    Fixture f = fixture(createdOnDevice(device));
    const NSUInteger widths[] = {256, 32, 128}, heights[] = {64, 32, 128};
    for (unsigned i = 0; i < 3; ++i) {
        CSTexture* t = texture(device, widths[i], heights[i], static_cast<MTLPixelFormat>(92));
        if (i == 1) switch (variation) {
            case 1: t.width = 64; break;
            case 2: t.pixelFormat = MTLPixelFormatRGBA16Float; break;
            case 3: t.storageMode = MTLStorageModeShared; break;
            case 4: t.device = (id<MTLDevice>)[CSDevice new]; break;
            case 5: t.sampleCount = 4; break;
            case 6: t.parentTexture = texture(device, 32, 32, static_cast<MTLPixelFormat>(92)); break;
            case 7: t.hazardTrackingMode = MTLHazardTrackingModeUntracked; break;
            case 8: t.usage = MTLTextureUsageRenderTarget; break;
            case 9: t.mipmapLevelCount = 2; break;
        }
        MTLRenderPassDescriptor* d = descriptor((id<MTLTexture>)t);
        if (i == 1 && variation == 10) d.colorAttachments[0].storeAction = MTLStoreActionDontCare;
        if (i == 1 && variation == 11) d.colorAttachments[0].level = 1;
        if (i == 1 && variation == 12) d.colorAttachments[1].texture = (id<MTLTexture>)t;
        CSEncoder* e = begin(f.cb, d);
        end(e, 1, i == 1 && variation == 13 ? 1 : 0, i == 1 && variation == 14 ? 1 : 0,
            i == 1 && variation == 15 ? 6 : 3, 0);
    }
    if (variation == 16) f.drawable.width = 1920;
    if (variation == 17) f.finalDescriptor.colorAttachments[1].texture = (id<MTLTexture>)f.source;
    if (variation == 18) f.finalDescriptor.colorAttachments[0].storeAction = MTLStoreActionDontCare;
    if (variation == 19) end(begin(f.cb, descriptor((id<MTLTexture>)texture(device, 8, 8))), 1, 0, 0, 3, 0);
    if (variation == 20) { CSEncoder* aux = [CSEncoder new]; ufr_cpp_spatial_aux_begin(f.cb, aux); ufr_cpp_spatial_aux_end(aux); }
    if (variation == 21) (void)begin(f.cb, f.sourceDescriptor);
    return f;
}
static void test_observed_bounded_menu_return_transition()
{
    reset(); armPersistent(@"return-transition", 100); CSDevice* device = [CSDevice new];
    uint64_t generation = [continuousStatus()[@"generation"] unsignedLongLongValue];
    for (unsigned round = 0; round < 12; ++round) {
        g_test_time = 100 + round * 20; observeNativeMenu(device); g_test_time = 100.1 + round * 20;
        Fixture t = observedReturnTransition(device); CSEncoder* e = begin(t.cb, t.finalDescriptor);
        require(!ufr_cpp_spatial_failed() && !t.cb.handlers.count && g_encode_calls == round &&
                bind(e, (id<MTLTexture>)t.source) == (id<MTLTexture>)t.source,
                "observed recent-native three-small-pass return transition forwards originals without cancelling or encoding FX");
        end(e); commit(t.cb); [t.cb complete];
        NSDictionary* paused = continuousStatus();
        require([paused[@"transitionPassThroughCandidates"] unsignedIntegerValue] == round + 1 &&
                [paused[@"nativePassThroughCandidates"] unsignedIntegerValue] == round + 1 &&
                [paused[@"lastObservedPath"] isEqual:@"transition-pass-through"] &&
                [paused[@"successfulFXCompleted"] unsignedIntegerValue] == round &&
                [paused[@"selected"] unsignedIntegerValue] == round,
                "transition observations remain CPU-only, separate from native and GPU FX counters");
        Fixture world = fixture(createdOnDevice(device)); e = produceAndFinal(world);
        require(bind(e, (id<MTLTexture>)world.source) != (id<MTLTexture>)world.source,
                "the next strict world producer resumes genuine FX on the same request");
        end(e); commit(world.cb); [world.cb complete];
        require([continuousStatus()[@"generation"] unsignedLongLongValue] == generation &&
                [continuousStatus()[@"successfulFXCompleted"] unsignedIntegerValue] == round + 1 &&
                ![continuousStatus()[@"errors"] unsignedIntegerValue],
                "native to bounded transition to actual FX preserves one generation and errors zero");
    }
    require(g_factory_calls == 1 && g_output_calls == 1 && files(@"return-transition").count == 3,
            "bounded transition does not consume the reusable pool or first-three FX details");
    for (unsigned variation = 1; variation <= 21; ++variation) {
        reset(); armPersistent(@"invalid-transition", 100); device = [CSDevice new]; observeNativeMenu(device);
        Fixture f = observedReturnTransition(device, variation); CSEncoder* e = begin(f.cb, f.finalDescriptor);
        require(ufr_cpp_spatial_failed() == (variation == 21) && !g_encode_calls &&
                ![continuousStatus()[@"transitionPassThroughCandidates"] unsignedIntegerValue] &&
                [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == (variation == 21 ? 0u : 1u),
                "changed transition topology stays unsupported without FX; an actually open encoder remains fatal");
        end(e); commit(f.cb); [f.cb complete];
    }
    for (unsigned variation = 0; variation < 4; ++variation) {
        reset(); armPersistent(@"transition-history", 100); device = [CSDevice new];
        if (variation == 2) g_test_time = 101;
        if (variation != 0) observeNativeMenu(device);
        if (variation == 1) g_test_time = 100.501;
        if (variation == 2) g_test_time = 100.9;
        if (variation == 3) armPersistent(@"transition-new-generation", 100);
        Fixture f = observedReturnTransition(device); CSEncoder* e = begin(f.cb, f.finalDescriptor);
        require(!ufr_cpp_spatial_failed() && !g_encode_calls &&
                ![continuousStatus()[@"transitionPassThroughCandidates"] unsignedIntegerValue] &&
                [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1,
                "missing, stale, reversed or foreign-generation history stays unsupported and cannot earn transition classification");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); armPersistent(@"transition-count-bound", 100); device = [CSDevice new]; observeNativeMenu(device);
    for (unsigned i = 0; i < 9; ++i) {
        Fixture f = observedReturnTransition(device); CSEncoder* e = begin(f.cb, f.finalDescriptor);
        require(!ufr_cpp_spatial_failed() && !g_encode_calls &&
                [continuousStatus()[@"transitionPassThroughCandidates"] unsignedIntegerValue] == std::min(i + 1, 8u) &&
                [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == (i == 8 ? 1u : 0u),
                "transition classification stops after eight; further untouched CBs are explicitly unsupported instead of FX");
        end(e); commit(f.cb); [f.cb complete];
    }
    reset(); armPersistent(@"transition-second-target", 100); device = [CSDevice new]; observeNativeMenu(device);
    Fixture f = observedReturnTransition(device); CSEncoder* e = begin(f.cb, f.finalDescriptor);
    require(!ufr_cpp_spatial_failed(), "the first observed transition drawable is eligible"); end(e);
    e = begin(f.cb, f.finalDescriptor);
    require(!ufr_cpp_spatial_failed() && [continuousStatus()[@"transitionPassThroughCandidates"] unsignedIntegerValue] == 1 &&
            [continuousStatus()[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 1 && !g_encode_calls,
            "another drawable on the transition CB is unsupported, without reusing classification or injecting FX");
    end(e); commit(f.cb); [f.cb complete];
}

// Actual PID90139 failure: a valid native producer containing indexed UI
// draws is followed by an auxiliary encoder. No FX has touched this CB, so
// continuous mode must preserve the original submission and wait for an exact
// eligible producer on a later CB instead of permanently disarming the arm.
static void test_unmodified_unsupported_path_preserves_arm_and_resumes()
{
    reset(); armPersistent(@"unsupported-resume", 100); CSDevice* device = [CSDevice new];
    Fixture held = fixture(createdOnDevice(device)); CSEncoder* e = produceAndFinal(held);
    bind(e, (id<MTLTexture>)held.source); end(e); commit(held.cb);
    const uint64_t generation = [continuousStatus()[@"generation"] unsignedLongLongValue];
    unsigned factories = g_factory_calls, outputs = g_output_calls, encodes = g_encode_calls;
    NSDictionary* firstUnsupported = nil;
    for (unsigned round = 0; round < 64; ++round) {
        g_test_time = 100 + round * 10;
        Fixture f = fixture(createdOnDevice(device));
        CSEncoder* aux = [CSEncoder new]; aux.cb = f.cb; ++f.cb.openEncoders;
        ufr_cpp_spatial_aux_begin(f.cb, aux); [aux endEncoding]; ufr_cpp_spatial_aux_end(aux);
        const NSUInteger widths[] = {256, 32, 128}, heights[] = {64, 32, 128};
        for (unsigned i = 0; i < 3; ++i)
            end(begin(f.cb, descriptor((id<MTLTexture>)texture(device, widths[i], heights[i], static_cast<MTLPixelFormat>(92)))), 1, 0, 0, 3, 0);
        f.source.width = 3024; f.source.height = 1890;
        end(begin(f.cb, f.sourceDescriptor), 1, 2, 0, 3, 12);
        aux = [CSEncoder new]; aux.cb = f.cb; ++f.cb.openEncoders;
        ufr_cpp_spatial_aux_begin(f.cb, aux); [aux endEncoding]; ufr_cpp_spatial_aux_end(aux);
        e = begin(f.cb, f.finalDescriptor);
        id<MTLTexture> __unsafe_unretained values[1] = {(id<MTLTexture>)f.source};
        require(!ufr_cpp_spatial_failed() && !binds(e, values, NSMakeRange(0, 1)) &&
                !f.cb.handlers.count && g_factory_calls == factories && g_output_calls == outputs && g_encode_calls == encodes,
                "an unmodified unsupported CB preserves exact original bindings without FX, resources or fatal disarm");
        end(e);
        // A later drawable on the skipped CB stays original, without counting
        // the same submission twice or opportunistically injecting into it.
        end(begin(f.cb, f.sourceDescriptor)); e = begin(f.cb, f.finalDescriptor);
        require(bind(e, (id<MTLTexture>)f.source) == (id<MTLTexture>)f.source && !f.cb.handlers.count,
                "a skipped CB remains entirely original at subsequent drawable factories");
        end(e); commit(f.cb); [f.cb complete];
        NSDictionary* s = continuousStatus();
        require([s[@"active"] boolValue] && [s[@"generation"] unsignedLongLongValue] == generation &&
                [s[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == round + 1 &&
                [s[@"lastObservedPath"] isEqual:@"unsupported-pass-through"] &&
                ![s[@"successfulFXCompleted"] unsignedIntegerValue] && ![s[@"completed"] unsignedIntegerValue] &&
                [s[@"selected"] unsignedIntegerValue] == 1 && [s[@"inFlight"] unsignedIntegerValue] == 1 &&
                ![s[@"errors"] unsignedIntegerValue],
                "long unsupported runs remain visibly paused, count no GPU success and do not release older in-flight work");
        if (!round) firstUnsupported = s[@"firstUnsupported"];
        require([s[@"firstUnsupported"] isEqual:firstUnsupported] &&
                [firstUnsupported[@"recentPasses"] count] == 6 &&
                [firstUnsupported[@"recentPasses"][4][@"indexedDraws"] unsignedIntegerValue] == 2,
                "only one immutable bounded CPU topology snapshot is retained for an unsupported run");
    }
    [held.cb complete];
    require([continuousStatus()[@"lastObservedPath"] isEqual:@"unsupported-pass-through"] &&
            [continuousStatus()[@"successfulFXCompleted"] unsignedIntegerValue] == 1 &&
            [continuousStatus()[@"lastSuccessfulFXCompletedFrameSequence"] unsignedLongLongValue] <
                [continuousStatus()[@"lastUnsupportedCandidateFrameSequence"] unsignedLongLongValue],
            "a late actual pre-skip completion cannot erase the unsupported boundary");
    Fixture resumed = fixture(createdOnDevice(device)); e = produceAndFinal(resumed);
    require(bind(e, (id<MTLTexture>)resumed.source) != (id<MTLTexture>)resumed.source,
            "an exact 2K scene on a later CB resumes real FX without another arm");
    end(e); commit(resumed.cb); [resumed.cb complete];
    NSDictionary* s = continuousStatus(); unsigned reads = g_cb_reads, metadata = g_metadata_reads;
    (void)continuousStatus();
    require([s[@"generation"] unsignedLongLongValue] == generation && [s[@"lastObservedPath"] isEqual:@"spatial"] &&
            [s[@"successfulFXCompleted"] unsignedIntegerValue] == 2 && [s[@"selected"] unsignedIntegerValue] == 2 &&
            [s[@"completed"] unsignedIntegerValue] == 2 && ![s[@"errors"] unsignedIntegerValue] &&
            [s[@"firstFailure"] isEqual:[NSNull null]] && g_factory_calls == factories &&
            g_cb_reads == reads && g_metadata_reads == metadata && files(@"unsupported-resume").count == 2,
            "same-generation resumed FX reuses completed work while skipped frames spend no detail or GPU-success budget");
}

static void test_offscreen_rgba8_composite_continuous()
{
    reset();
    armPersistent(@"offscreen-rgba8-composite", 100);
    Fixture f = fixture();
    // Produce 2K source, then composite into an unmarked native-size RGBA8Unorm
    // offscreen target (matching Endfield's frosted-glass/gacha composite pass),
    // followed by an aux pass and the final BGRA8Unorm drawable pass.
    end(begin(f.cb, f.sourceDescriptor));
    CSTexture* offscreen = texture(f.cb.device, 3024, 1890, MTLPixelFormatRGBA8Unorm);
    MTLRenderPassDescriptor* offscreenDesc = descriptor((id<MTLTexture>)offscreen);
    CSEncoder* composite = begin(f.cb, offscreenDesc);
    require(g_encode_calls == 1, "continuous offscreen native RGBA8 composite selects MetalFX Spatial");
    id replaced = bind(composite, (id<MTLTexture>)f.source);
    require(replaced != (id)f.source && replaced != nil, "offscreen composite slot 0 receives Spatial output");
    end(composite, 1, 46, 0, 3, 1326);
    id aux = [NSObject new];
    ufr_cpp_spatial_aux_begin(f.cb, aux);
    ufr_cpp_spatial_aux_end(aux);
    CSEncoder* presentPass = begin(f.cb, f.finalDescriptor);
    require(g_encode_calls == 1, "later BGRA8 drawable pass on same CB does not double-encode");
    end(presentPass, 1, 0, 0, 3, 0);
    commit(f.cb);
    [f.cb complete];
    NSDictionary* s = continuousStatus();
    require([s[@"selected"] unsignedIntegerValue] == 1 && [s[@"applied"] unsignedIntegerValue] == 1 &&
            [s[@"completed"] unsignedIntegerValue] == 1 && [s[@"unsupportedPassThroughCandidates"] unsignedIntegerValue] == 0 &&
            ![s[@"errors"] unsignedIntegerValue] && [s[@"lastObservedPath"] isEqual:@"spatial"],
            "offscreen RGBA8 composite completes cleanly without triggering unsupported-pass-through");
}

int main()
{
    @autoreleasepool {
        installFactoryDoubles(); require(continuousStatus() == nil, "continuous summary defaults to nil before an explicit arm");
        test_unmodified_unsupported_path_preserves_arm_and_resumes();
        puts("PASS unchanged unsupported submissions stay paused, preserve in-flight work and resume exact same-arm FX");
        test_genuine_before_factory_and_first_exact_bind();
        puts("PASS genuine descriptor/encode before final factory, exact source, later UI and completion boundary");
        test_inactive_forwarding_and_windows(); puts("PASS atomic inactive/internal/stopping/window gates and original forwarding");
        test_drawable_only_overlay_before_scene(); puts("PASS drawable-only HUD submissions preserve the actual scene FX budget");
        test_invalid_resource_and_descriptor_boundaries(); puts("PASS exact geometry/format/usage/storage/sample/subresource/drawable/store validation");
        test_closed_immediate_producer_and_aux_encoders(); puts("PASS no encode inside active render or auxiliary encoder, immediate producer role");
        test_exact_first_binding_and_prepared_applied(); puts("PASS first exact binding, caller arrays, nil/offset/alias and prepared/applied evidence");
        test_factory_output_failures_and_completion_errors(); puts("PASS unsupported/nil/usage/geometry/poison/encode/completion failure forwarding");
        test_completion_lifetime_generation_and_stopping(); puts("PASS resources through completion, cleanup, no cycles, generation/queued-stop isolation");
        test_eligible_budget_and_transient_bounds(); puts("PASS eligible-only budget, parallel three-CB cap and thirty-two transient admission bound");
        test_resource_cap_across_rearming(); puts("PASS global three retained resource sets across rapid rearming and completion");
        test_persistent_reuse_without_rearming_and_explicit_cancel(); puts("PASS explicit persistent 64-scene reuse beyond 300s, one generation, finite JSON and cancellation");
        test_continuous_reuse_over_forty_scenes(); puts("PASS continuous 45-scene reuse, CPU aggregate and first-three-only detailed JSON");
        test_continuous_three_leases_and_stale_completion(); puts("PASS continuous three exclusive leases, fourth rejection and stale generation cleanup");
        test_continuous_three_completed_work_reuse_and_device_change(); puts("PASS three completed continuous work sets reused and actual device change recreated");
        test_continuous_cpu_status_cancel_expiry_and_drop(); puts("PASS continuous internal CPU status, delay/cancel/expiry/stop and unsubmitted drop cleanup");
        test_continuous_failure_cleanup_and_gpu_error_timing(); puts("PASS continuous nil/throw cleanup and real-status-only GPU timing");
        test_first_failure_after_detail_budget(); puts("PASS bounded first late failure, no status GPU queries, cancellation and generation isolation");
        test_first_unsupported_bounded_pass_breadcrumbs(); puts("PASS bounded cached unsupported topology, draw profiles and auxiliary invalidation");
        test_native_menu_pass_through_and_world_resume(); puts("PASS exact native menu pass-through and same-generation world FX resume, pool and counters");
        test_native_menu_validation_stays_strict(); puts("PASS native menu geometry, format, resource, final descriptor and immediate producer restrictions");
        test_native_srgb_transition_chain(); puts("PASS observed native sRGB transition chain, original forwarding, same-request resume and strict scaled color format");
        test_observed_bounded_menu_return_transition(); puts("PASS observed bounded menu return transition, strict topology and history limits, same-generation FX resume");
        test_offscreen_rgba8_composite_continuous(); puts("PASS continuous offscreen native RGBA8 composite path");
        reset(); puts("CPP Spatial CPU tests passed; no GPU work was created.");
    }
    return 0;
}
