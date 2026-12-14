#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>

// This host exercises Objective-C messages and JSON only. It creates no Metal
// device, real resource, command queue, shader, or GPU command buffer.
static std::atomic<bool> g_test_stopping{false};
static std::atomic<double> g_test_time{100.0};
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };
static bool ufr_runtime_stopping() { return g_test_stopping.load(); }
static double since_start() { return g_test_time.load(); }
static void ULog(const char*, ...) {}
#define UFR_CPP_NATIVE_EVIDENCE_API 1
static bool nativeRequested = false;
static unsigned nativeNotes = 0;
static __weak id nativeActualSource, nativeActualDrawable;
static NSDictionary* nativeClosure;
static bool ufr_cpp_native_evidence_requested()
{ return nativeRequested && !ufr_runtime_stopping() && !g_probeInternal; }
static void ufr_cpp_native_evidence_note_final(id, id<MTLTexture> source, id<MTLTexture> drawable, NSDictionary* closure)
{
    if (g_probeInternal) { fprintf(stderr, "FAIL: native note must leave the audit internal scope\n"); exit(1); }
    ++nativeNotes; nativeActualSource = source; nativeActualDrawable = drawable; nativeClosure = closure;
}
static dispatch_queue_t ufr_diagnostics_queue()
{
    static dispatch_queue_t queue = dispatch_queue_create("ufr.cpp-color-test", DISPATCH_QUEUE_SERIAL);
    return queue;
}

#if defined(UFR_CPP_COLOR_AUDIT_RED_BASELINE) || !__has_include("../UFRCPPColorAudit.hpp")
// The missing-observer baseline is intentionally observable as a missing
// completed trace, not as a compiler error. Kept for reproducible RED evidence.
static void ufr_cpp_color_arm(NSString*, unsigned, double, double) {}
static void ufr_cpp_color_created(id) {}
static void ufr_cpp_color_begin(id, id, MTLRenderPassDescriptor*) {}
static void ufr_cpp_color_pipeline(id, id) {}
static void ufr_cpp_color_fragment(id, id<MTLTexture>, NSUInteger) {}
static void ufr_cpp_color_fragments(id, const id<MTLTexture> __unsafe_unretained*, NSRange) {}
static void ufr_cpp_color_note(id, NSString*) {}
static void ufr_cpp_color_draw_totals(id, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) {}
static void ufr_cpp_color_end(id) {}
static void ufr_cpp_color_commit(id) {}
#else
#include "../UFRCPPColorAudit.hpp"
#endif

#ifndef UFR_CPP_COLOR_NATIVE_EVIDENCE_API
// The previous observer compiles but cannot provide a closed native final pass.
static void ufr_cpp_color_aux_begin(id, id, bool) {}
static void ufr_cpp_color_aux_end(id) {}
static void ufr_cpp_color_draw_returned(id, uint64_t, bool, uint64_t, bool, NSUInteger, NSUInteger, NSUInteger, NSUInteger) {}
#endif

#ifndef UFR_CPP_COLOR_PIPELINE_IDENTITY_API
// Observe missing behavior against the old header, without a compile failure.
static NSDictionary* ufr_cpp_color_pipeline_snapshot(id, NSString*, bool) { return nil; }
static void ufr_cpp_color_pipeline_identity_created(id, NSDictionary*) {}
#endif

static void require(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
static std::atomic<unsigned> g_metadata_reads{0};

@interface CPATexture : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic) NSUInteger width;
@property(nonatomic) NSUInteger height;
@property(nonatomic) MTLPixelFormat pixelFormat;
@property(nonatomic) MTLTextureUsage usage;
@property(nonatomic) MTLStorageMode storageMode;
@property(nonatomic) NSUInteger sampleCount;
@property(nonatomic, strong) CPATexture* parentTexture;
@property(nonatomic) NSUInteger parentRelativeLevel;
@property(nonatomic) NSUInteger parentRelativeSlice;
@property(nonatomic) uint64_t identifier;
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0));
@end
@implementation CPATexture
@synthesize label = _label, width = _width, height = _height, pixelFormat = _pixelFormat;
@synthesize usage = _usage, storageMode = _storageMode, sampleCount = _sampleCount;
@synthesize parentTexture = _parentTexture;
- (NSString*)label { ++g_metadata_reads; return _label; }
- (NSUInteger)width { ++g_metadata_reads; return _width; }
- (NSUInteger)height { ++g_metadata_reads; return _height; }
- (MTLPixelFormat)pixelFormat { ++g_metadata_reads; return _pixelFormat; }
- (MTLTextureUsage)usage { ++g_metadata_reads; return _usage; }
- (MTLStorageMode)storageMode { ++g_metadata_reads; return _storageMode; }
- (NSUInteger)sampleCount { ++g_metadata_reads; return _sampleCount; }
- (CPATexture*)parentTexture { ++g_metadata_reads; return _parentTexture; }
- (MTLResourceID)gpuResourceID API_AVAILABLE(macos(13.0), ios(16.0), macCatalyst(16.0))
{ ++g_metadata_reads; MTLResourceID r = {_identifier}; return r; }
@end

@interface CPAAttachment : NSObject
@property(nonatomic, strong) id<MTLTexture> texture;
@property(nonatomic, strong) id<MTLTexture> resolveTexture;
@property(nonatomic) NSUInteger level;
@property(nonatomic) NSUInteger slice;
@property(nonatomic) NSUInteger depthPlane;
@property(nonatomic) NSUInteger resolveLevel;
@property(nonatomic) NSUInteger resolveSlice;
@property(nonatomic) NSUInteger resolveDepthPlane;
@property(nonatomic) MTLLoadAction loadAction;
@property(nonatomic) MTLStoreAction storeAction;
@end
@implementation CPAAttachment
@end
@interface CPAColorAttachments : NSObject
@property(nonatomic, strong) NSArray<CPAAttachment*>* values;
- (CPAAttachment*)objectAtIndexedSubscript:(NSUInteger)index;
@end
@implementation CPAColorAttachments
- (instancetype)init
{
    if ((self = [super init])) {
        NSMutableArray* values = [NSMutableArray array];
        for (unsigned i = 0; i < 8; ++i) [values addObject:[CPAAttachment new]];
        _values = values;
    }
    return self;
}
- (CPAAttachment*)objectAtIndexedSubscript:(NSUInteger)index { return _values[index]; }
@end
@interface CPADescriptor : NSObject
@property(nonatomic, strong) CPAColorAttachments* colorAttachments;
@property(nonatomic, strong) CPAAttachment* depthAttachment;
@property(nonatomic, strong) CPAAttachment* stencilAttachment;
@end
@implementation CPADescriptor
- (instancetype)init
{
    if ((self = [super init])) {
        _colorAttachments = [CPAColorAttachments new];
        _depthAttachment = [CPAAttachment new];
        _stencilAttachment = [CPAAttachment new];
    }
    return self;
}
@end
@interface CPAPipeline : NSObject
@property(nonatomic, copy) NSString* label;
@end
@implementation CPAPipeline
@end

static std::atomic<unsigned> g_pipeline_queries{0}, g_pipeline_name_reads{0}, g_pipeline_admitted{0};
static std::atomic<unsigned> g_factory_queries{0};
static std::atomic<bool> g_pipeline_hostile{false};
@interface CPAFunction : NSObject
@property(nonatomic, copy) NSString* name;
@property(nonatomic) MTLFunctionType functionType;
@property(nonatomic, strong) id provider;
@end
@implementation CPAFunction
@synthesize name = _name, functionType = _functionType;
- (NSString*)name { ++g_pipeline_name_reads; return _name; }
- (MTLFunctionType)functionType { ++g_pipeline_queries; return _functionType; }
- (id)device { [NSException raise:@"unexpected-device-query" format:@"metadata must not query a device"]; return nil; }
- (id)library { [NSException raise:@"unexpected-library-query" format:@"metadata must not query a library"]; return nil; }
@end
@interface CPAHostileFactoryName : NSObject
@end
@implementation CPAHostileFactoryName
- (BOOL)isKindOfClass:(Class)type
{ (void)type; ++g_factory_queries; [NSException raise:@"unexpected-factory-name-query" format:@"budget must precede factory name inspection"]; return NO; }
@end
@interface CPAPipelineDescriptor : MTLRenderPipelineDescriptor
@property(nonatomic, strong) MTLRenderPipelineDescriptor* backing;
@property(nonatomic, strong) id vertexObject;
@property(nonatomic, strong) id fragmentObject;
@property(nonatomic) SEL missingSelector;
@end
@implementation CPAPipelineDescriptor
- (instancetype)init
{ if ((self = [super init])) _backing = [MTLRenderPipelineDescriptor new]; return self; }
- (BOOL)respondsToSelector:(SEL)selector
{
    ++g_pipeline_queries;
    if (g_pipeline_hostile) [NSException raise:@"unexpected-descriptor-query" format:@"disabled metadata gate must return first"];
    if (selector == _missingSelector) return NO;
    return [super respondsToSelector:selector];
}
- (NSString*)label { ++g_pipeline_name_reads; return _backing.label; }
- (void)setLabel:(NSString*)value { _backing.label = value; }
- (NSUInteger)sampleCount { return _backing.rasterSampleCount; }
- (NSUInteger)rasterSampleCount { return _backing.rasterSampleCount; }
- (void)setRasterSampleCount:(NSUInteger)value { _backing.rasterSampleCount = value; }
- (MTLRenderPipelineColorAttachmentDescriptorArray*)colorAttachments { return _backing.colorAttachments; }
- (MTLPixelFormat)depthAttachmentPixelFormat { return _backing.depthAttachmentPixelFormat; }
- (void)setDepthAttachmentPixelFormat:(MTLPixelFormat)value { _backing.depthAttachmentPixelFormat = value; }
- (MTLPixelFormat)stencilAttachmentPixelFormat { return _backing.stencilAttachmentPixelFormat; }
- (void)setStencilAttachmentPixelFormat:(MTLPixelFormat)value { _backing.stencilAttachmentPixelFormat = value; }
- (id<MTLFunction>)vertexFunction { ++g_pipeline_queries; return (id<MTLFunction>)_vertexObject; }
- (id<MTLFunction>)fragmentFunction { ++g_pipeline_queries; return (id<MTLFunction>)_fragmentObject; }
@end
static CPAPipelineDescriptor* pipelineDescriptor()
{
    CPAPipelineDescriptor* d = [CPAPipelineDescriptor new];
    d.rasterSampleCount = 1; d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    return d;
}
static NSDictionary* pipelineSnapshot(id descriptor, NSString* factory = @"newRenderPipelineStateWithDescriptor:error:", bool requested = true)
{
    NSDictionary* snapshot = ufr_cpp_color_pipeline_snapshot(descriptor, factory, requested);
    if (snapshot) ++g_pipeline_admitted;
    return snapshot;
}

@interface CPAEncoder : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic) BOOL didEnd;
@property(nonatomic, weak) id originalTexture;
@property(nonatomic, weak) id originalPipeline;
@property(nonatomic) NSUInteger originalIndex;
@property(nonatomic) NSRange originalRange;
@property(nonatomic) const void* originalArray;
@property(nonatomic, copy) NSString* originalNote;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained*)textures withRange:(NSRange)range;
- (void)setRenderPipelineState:(id)pipeline;
- (void)pushDebugGroup:(NSString*)text;
- (void)endEncoding;
@end
@implementation CPAEncoder
@synthesize label = _label;
- (NSString*)label { ++g_metadata_reads; return _didEnd ? @"encoder-ended-after-original" : _label; }
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{ _originalTexture = texture; _originalIndex = index; }
- (void)setFragmentTextures:(const id<MTLTexture> __unsafe_unretained*)textures withRange:(NSRange)range
{ _originalArray = textures; _originalRange = range; _originalTexture = range.length && textures ? textures[0] : nil; }
- (void)setRenderPipelineState:(id)pipeline { _originalPipeline = pipeline; }
- (void)pushDebugGroup:(NSString*)text { _originalNote = text; }
- (void)endEncoding { _didEnd = YES; }
@end

@interface CPACommandBuffer : NSObject
@property(nonatomic, copy) NSString* label;
@property(nonatomic) MTLCommandBufferStatus status;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) double GPUStartTime;
@property(nonatomic) double GPUEndTime;
@property(nonatomic, strong) NSMutableArray* handlers;
@property(nonatomic) BOOL didCommit;
@property(nonatomic) BOOL handlerAddedAfterCommit;
@property(nonatomic, weak) CPADescriptor* originalDescriptor;
- (CPAEncoder*)renderCommandEncoderWithDescriptor:(CPADescriptor*)descriptor;
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler;
- (void)commit;
- (void)complete;
@end
@implementation CPACommandBuffer
- (instancetype)init
{ if ((self = [super init])) { _handlers = [NSMutableArray array]; _label = @"fake-cb"; } return self; }
- (CPAEncoder*)renderCommandEncoderWithDescriptor:(CPADescriptor*)descriptor
{ _originalDescriptor = descriptor; CPAEncoder* encoder = [CPAEncoder new]; encoder.label = @"encoder-created-by-original"; return encoder; }
- (void)addCompletedHandler:(MTLCommandBufferHandler)handler
{ _handlerAddedAfterCommit |= _didCommit; [_handlers addObject:[handler copy]]; }
- (void)commit { _didCommit = YES; _status = MTLCommandBufferStatusCommitted; }
- (void)complete
{
    if (_status != MTLCommandBufferStatusError) _status = MTLCommandBufferStatusCompleted;
    NSArray* handlers = [_handlers copy]; [_handlers removeAllObjects];
    for (MTLCommandBufferHandler handler in handlers) handler((id<MTLCommandBuffer>)self);
}
@end
@interface CPAQueue : NSObject
- (CPACommandBuffer*)commandBuffer;
@end
@implementation CPAQueue
- (CPACommandBuffer*)commandBuffer { return [CPACommandBuffer new]; }
@end

// These boundaries model the real swizzles' original calls and their specified
// observer placement. Assertions below examine resulting JSON and arguments.
static CPACommandBuffer* created()
{ CPACommandBuffer* cb = [[CPAQueue new] commandBuffer]; ufr_cpp_color_created(cb); return cb; }
static CPAEncoder* begin(CPACommandBuffer* cb, CPADescriptor* descriptor)
{
    CPAEncoder* encoder = [cb renderCommandEncoderWithDescriptor:descriptor];
    ufr_cpp_color_begin(cb, encoder, (MTLRenderPassDescriptor*)descriptor); return encoder;
}
static void bind(CPAEncoder* encoder, id<MTLTexture> texture, NSUInteger index)
{ [encoder setFragmentTexture:texture atIndex:index]; ufr_cpp_color_fragment(encoder, texture, index); }
static void binds(CPAEncoder* encoder, const id<MTLTexture> __unsafe_unretained* textures, NSRange range)
{ [encoder setFragmentTextures:textures withRange:range]; ufr_cpp_color_fragments(encoder, textures, range); }
static void pipeline(CPAEncoder* encoder, CPAPipeline* state)
{ [encoder setRenderPipelineState:state]; ufr_cpp_color_pipeline(encoder, state); }
static void note(CPAEncoder* encoder, NSString* text)
{ [encoder pushDebugGroup:text]; ufr_cpp_color_note(encoder, text); }
static void end(CPAEncoder* encoder, uint64_t draws = 0, uint64_t indexed = 0,
                uint64_t indirect = 0, uint64_t vertices = 0, uint64_t indices = 0)
{ [encoder endEncoding]; ufr_cpp_color_draw_totals(encoder, draws, indexed, indirect, vertices, indices); ufr_cpp_color_end(encoder); }
static void commit(CPACommandBuffer* cb)
{ ufr_cpp_color_commit(cb); [cb commit]; }
static void drain() { dispatch_sync(ufr_diagnostics_queue(), ^{}); }
static CPATexture* texture(NSString* label, NSUInteger width = 2016, NSUInteger height = 1260)
{
    CPATexture* value = [CPATexture new]; value.label = label; value.width = width; value.height = height;
    value.pixelFormat = MTLPixelFormatBGRA8Unorm; value.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    value.storageMode = MTLStorageModePrivate; value.sampleCount = 1; return value;
}
static NSString* pointer(id object) { return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)object]; }
static NSArray<NSString*>* files(NSString* tag)
{
    NSString* prefix = [NSString stringWithFormat:@"ufr-cpp-color-%@-%d-", tag, getpid()];
    NSMutableArray* paths = [NSMutableArray array];
    for (NSString* name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:NSTemporaryDirectory() error:NULL])
        if ([name hasPrefix:prefix] && [name hasSuffix:@".json"]) [paths addObject:[NSTemporaryDirectory() stringByAppendingPathComponent:name]];
    return paths;
}
static NSDictionary* trace(NSString* tag)
{
    drain(); NSArray* paths = files(tag);
    require(paths.count == 1, "a completed observed command buffer must produce exactly one JSON trace");
    NSData* data = [NSData dataWithContentsOfFile:paths[0]];
    require(data.length > 0 && data.length <= 4 * 1024 * 1024, "completed JSON is nonempty and bounded to 4 MiB");
    NSError* error = nil; NSDictionary* result = [NSJSONSerialization JSONObjectWithData:data options:0 error:&error];
    require(result && !error, "completed trace is valid JSON"); return result;
}
static void reset()
{ drain(); g_test_stopping = false; g_test_time = 100.0; g_probeInternal = 0; ufr_cpp_color_arm(nil, 0, 0, 0); }

static void test_closed_pass_and_identity()
{
    reset(); ufr_cpp_color_arm(@"ordered", 1, 100.0, 105.0);
    CPACommandBuffer* cb = created(); CPADescriptor* scene = [CPADescriptor new];
    CPATexture* source = texture(@"SceneColor"); source.identifier = 901;
    CPATexture* resolved = texture(@"SceneResolved"); resolved.identifier = 902;
    CPATexture* depth = texture(@"Depth"); depth.pixelFormat = MTLPixelFormatDepth32Float;
    scene.colorAttachments[0].texture = (id<MTLTexture>)source;
    scene.colorAttachments[0].resolveTexture = (id<MTLTexture>)resolved;
    scene.colorAttachments[0].loadAction = MTLLoadActionClear;
    scene.colorAttachments[0].storeAction = MTLStoreActionStoreAndMultisampleResolve;
    scene.depthAttachment.texture = (id<MTLTexture>)depth;
    CPAEncoder* producer = begin(cb, scene); end(producer, 2, 3, 1, 126, 48);
    CPADescriptor* final = [CPADescriptor new]; CPATexture* output = texture(@"UIFinal", 3024, 1890);
    final.colorAttachments[0].texture = (id<MTLTexture>)output;
    CPAEncoder* consumer = begin(cb, final); CPAPipeline* state = [CPAPipeline new]; state.label = @"CompositeUI";
    pipeline(consumer, state); note(consumer, @"UI/final consumes scene");
    bind(consumer, (id<MTLTexture>)source, 3); bind(consumer, nil, 3);
    id<MTLTexture> __unsafe_unretained values[3] = {(id<MTLTexture>)resolved, nil, (id<MTLTexture>)source};
    binds(consumer, values, NSMakeRange(7, 3)); end(consumer);
    require(cb.originalDescriptor == final && final.colorAttachments[0].texture == (id<MTLTexture>)output,
            "render factory forwards the identical descriptor and preserves its attachment");
    require(consumer.originalArray == values && NSEqualRanges(consumer.originalRange, NSMakeRange(7, 3)) &&
            values[0] == (id<MTLTexture>)resolved && values[1] == nil && values[2] == (id<MTLTexture>)source &&
            consumer.originalPipeline == state && [consumer.originalNote isEqualToString:@"UI/final consumes scene"],
            "original fragment array, range, pipeline and debug arguments remain unchanged");
    commit(cb); NSUInteger handlerCount = cb.handlers.count;
    ufr_cpp_color_commit(cb); NSUInteger repeatedHandlerCount = cb.handlers.count;
    require(files(@"ordered").count == 0, "trace is not written before GPU completion callback");
    cb.GPUStartTime = 10.0; cb.GPUEndTime = 10.004; [cb complete]; NSDictionary* result = trace(@"ordered");
    require(cb.didCommit && !cb.handlerAddedAfterCommit && handlerCount == 1,
            "one completion handler is added before the original commit");
    require(repeatedHandlerCount == 1, "repeat commit observation never adds a second handler");
    NSArray* passes = result[@"passes"]; require(passes.count == 2, "both scene and final passes survive recording");
    NSDictionary* p0 = passes[0]; NSDictionary* p1 = passes[1]; NSArray* fragments = p1[@"fragments"];
    require([p0[@"drawTotals"][@"draws"] unsignedLongLongValue] == 2 &&
            [p0[@"drawTotals"][@"indexedDraws"] unsignedLongLongValue] == 3 &&
            [p0[@"drawTotals"][@"indirectDraws"] unsignedLongLongValue] == 1 &&
            [p0[@"drawTotals"][@"vertices"] unsignedLongLongValue] == 126 &&
            [p0[@"drawTotals"][@"indices"] unsignedLongLongValue] == 48 &&
            [p0[@"drawTotals"][@"boundary"] isEqualToString:@"original-end-returned"] &&
            [p1[@"drawTotals"][@"draws"] unsignedLongLongValue] == 0 &&
            [p1[@"drawTotals"][@"indexedDraws"] unsignedLongLongValue] == 0 &&
            [p1[@"drawTotals"][@"indirectDraws"] unsignedLongLongValue] == 0 &&
            [p1[@"drawTotals"][@"vertices"] unsignedLongLongValue] == 0 &&
            [p1[@"drawTotals"][@"indices"] unsignedLongLongValue] == 0 && p1[@"drawTotals"] != nil,
            "post-original end totals preserve nonzero counts and explicitly report a zero-draw consumer");
    require([result[@"commandBuffer"] isEqual:pointer(cb)] && [p0[@"encoder"] isEqual:pointer(producer)] &&
            [p1[@"encoder"] isEqual:pointer(consumer)], "CB and encoder object identities are exact");
    NSDictionary* color = p0[@"attachments"][@"colors"][0];
    require([color[@"texture"][@"object"] isEqual:pointer(source)] &&
            [color[@"resolveTexture"][@"object"] isEqual:pointer(resolved)] &&
            [p0[@"attachments"][@"depth"][@"texture"][@"object"] isEqual:pointer(depth)] &&
            [color[@"texture"][@"width"] unsignedIntegerValue] == 2016 &&
            [color[@"texture"][@"height"] unsignedIntegerValue] == 1260 &&
            [color[@"texture"][@"gpuResourceID"] unsignedLongLongValue] == 901,
            "scene, resolve, depth and public resource identity metadata are recorded");
    require(fragments.count == 3 && [fragments[0][@"textures"][0][@"texture"][@"object"] isEqual:pointer(source)] &&
            fragments[1][@"textures"][0][@"texture"] == [NSNull null] &&
            [fragments[2][@"location"] unsignedIntegerValue] == 7 &&
            [fragments[2][@"length"] unsignedIntegerValue] == 3 &&
            [fragments[2][@"textures"][0][@"texture"][@"object"] isEqual:pointer(resolved)] &&
            fragments[2][@"textures"][1][@"texture"] == [NSNull null] &&
            [fragments[2][@"textures"][2][@"index"] unsignedIntegerValue] == 9,
            "single nil clears and offset array entries keep their true identities and indices");
    uint64_t createdSeq = [result[@"created"][@"sequence"] unsignedLongLongValue];
    uint64_t beginSeq = [p0[@"beginSequence"] unsignedLongLongValue];
    uint64_t endSeq = [p0[@"endSequence"] unsignedLongLongValue];
    uint64_t bindSeq = [fragments[0][@"sequence"] unsignedLongLongValue];
    uint64_t finalEnd = [p1[@"endSequence"] unsignedLongLongValue];
    uint64_t commitSeq = [result[@"commit"][@"sequence"] unsignedLongLongValue];
    uint64_t completeSeq = [result[@"completion"][@"sequence"] unsignedLongLongValue];
    require(createdSeq < beginSeq && beginSeq < endSeq && endSeq < bindSeq && bindSeq < finalEnd &&
            finalEnd < commitSeq && commitSeq < completeSeq && [p0[@"ended"] boolValue] &&
            [p1[@"endLabel"] isEqualToString:@"encoder-ended-after-original"],
            "factory, pass closure, consumption, original end, pre-commit and completion order is explicit");
    require([p1[@"pipelineLabels"][0][@"label"] isEqualToString:@"CompositeUI"] &&
            [p1[@"debugNames"][0][@"text"] isEqualToString:@"UI/final consumes scene"], "pipeline and debug labels survive");
    require([result[@"consumptionEdges"] count] == 3 &&
            [result[@"consumptionEdges"][0][@"producerPass"] unsignedIntegerValue] == 0 &&
            [result[@"consumptionEdges"][0][@"consumerPass"] unsignedIntegerValue] == 1 &&
            [result[@"consumptionEdges"][0][@"closedBeforeBind"] boolValue],
            "actual closed producer attachments are linked to later fragment consumers");
    require([result[@"completion"][@"status"] unsignedIntegerValue] == MTLCommandBufferStatusCompleted &&
            std::abs([result[@"completion"][@"gpuDurationSeconds"] doubleValue] - .004) < 1e-9 &&
            [result[@"arm"][@"power"][@"observedAtUnix"] doubleValue] > 0 &&
            [result[@"completion"][@"power"][@"observedAtUnix"] doubleValue] > 0,
            "actual completion timing and contemporaneous public power observations are included");
}

static void test_inactive_and_stopping()
{
    reset(); CPATexture* t = texture(@"ignored"); CPACommandBuffer* cb = [CPACommandBuffer new];
    CPADescriptor* d = [CPADescriptor new]; d.colorAttachments[0].texture = (id<MTLTexture>)t;
    g_metadata_reads = 0; ufr_cpp_color_created(cb); CPAEncoder* e = begin(cb, d);
    bind(e, (id<MTLTexture>)t, 0); binds(e, nullptr, NSMakeRange(2, 1)); pipeline(e, nil); note(e, @"ignored"); end(e); commit(cb);
    require(g_metadata_reads == 0 && cb.handlers.count == 0, "default no-arm path never queries metadata or registers completion");
    ufr_cpp_color_arm(@"stop", 1, 100, 105); CPACommandBuffer* active = created(); CPAEncoder* activeE = begin(active, d);
    g_metadata_reads = 0; g_test_stopping = true;
    ufr_cpp_color_arm(@"ignored", 3, 100, 105); ufr_cpp_color_created([CPACommandBuffer new]);
    ufr_cpp_color_begin(active, activeE, (MTLRenderPassDescriptor*)d); bind(activeE, (id<MTLTexture>)t, 0);
    binds(activeE, nullptr, NSMakeRange(0, 1)); pipeline(activeE, nil); note(activeE, @"ignored"); end(activeE); commit(active);
    require(g_metadata_reads == 0 && active.handlers.count == 0, "stopping excludes every observer API before metadata access");
    g_test_stopping = false; reset(); ufr_cpp_color_arm(@"stop-complete", 1, 100, 105);
    CPACommandBuffer* pending = created(); end(begin(pending, d)); commit(pending);
    g_test_stopping = true; [pending complete]; drain();
    require(files(@"stop-complete").count == 0, "completion after stopping cannot write a trace");
    reset(); ufr_cpp_color_arm(@"stop-queued", 1, 100, 105);
    CPACommandBuffer* queued = created(); end(begin(queued, d)); commit(queued);
    dispatch_semaphore_t entered = dispatch_semaphore_create(0), release = dispatch_semaphore_create(0);
    dispatch_async(ufr_diagnostics_queue(), ^{ dispatch_semaphore_signal(entered); dispatch_semaphore_wait(release, DISPATCH_TIME_FOREVER); });
    require(dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) == 0,
            "test diagnostics queue blocker started");
    [queued complete]; g_test_stopping = true; dispatch_semaphore_signal(release); drain();
    require(files(@"stop-queued").count == 0, "already queued completion rechecks stopping before Foundation or file work");
    reset(); ufr_cpp_color_arm(@"internal", 1, 100, 105); g_metadata_reads = 0;
    { UFRProbeScope own; CPACommandBuffer* internal = created(); CPAEncoder* ie = begin(internal, d); bind(ie, (id<MTLTexture>)t, 0); end(ie); commit(internal); }
    require(g_metadata_reads == 0 && files(@"internal").count == 0, "plugin-internal work is excluded");
}

static void test_creation_window_and_arm_isolation()
{
    reset(); CPADescriptor* d = [CPADescriptor new]; CPACommandBuffer* old = created();
    ufr_cpp_color_arm(@"window", 1, 102, 105); CPACommandBuffer* early = created();
    g_test_time = 102; end(begin(old, d)); commit(old); end(begin(early, d)); commit(early);
    CPACommandBuffer* accepted = created(); end(begin(accepted, d));
    g_test_time = 106; CPACommandBuffer* late = created(); end(begin(late, d)); commit(late);
    commit(accepted); [accepted complete]; NSDictionary* record = trace(@"window");
    require(old.handlers.count == 0 && early.handlers.count == 0 && late.handlers.count == 0 &&
            [record[@"commandBuffer"] isEqual:pointer(accepted)] && [record[@"commit"][@"windowExpired"] boolValue],
            "only CBs created in the arm window are admitted; their closure completes after expiry");
    reset(); ufr_cpp_color_arm(@"old-arm", 1, 100, 105); CPACommandBuffer* previous = created(); end(begin(previous, d)); commit(previous);
    ufr_cpp_color_arm(@"new-arm", 1, 100, 105); ufr_cpp_color_created(previous);
    end(begin(previous, d)); ufr_cpp_color_commit(previous); [previous complete]; drain();
    require(files(@"old-arm").count == 0 && files(@"new-arm").count == 0, "a new arm never reuses old CB or old completion records");
    CPACommandBuffer* fresh = created(); end(begin(fresh, d)); commit(fresh); [fresh complete];
    require([trace(@"new-arm")[@"commandBuffer"] isEqual:pointer(fresh)], "new arm retains a fresh independent CB budget");
}

static void test_budgets_and_array_overflow()
{
    reset(); ufr_cpp_color_arm(@"budget", 99, 100, 105); CPADescriptor* d = [CPADescriptor new];
    CPATexture* t = texture(@"bound"); CPAPipeline* pso = [CPAPipeline new]; pso.label = @"pso";
    NSMutableArray<CPACommandBuffer*>* cbs = [NSMutableArray array];
    for (unsigned i = 0; i < 4; ++i) [cbs addObject:created()];
    CPACommandBuffer* cb = cbs[0];
    for (unsigned i = 0; i < 65; ++i) {
        CPAEncoder* e = begin(cb, d);
        if (i == 0) {
            for (unsigned j = 0; j < 63; ++j) bind(e, (id<MTLTexture>)t, j);
            id<MTLTexture> __unsafe_unretained values[3] = {(id<MTLTexture>)t, nil, (id<MTLTexture>)t};
            binds(e, values, NSMakeRange(20, 3)); bind(e, (id<MTLTexture>)t, 50);
            for (unsigned j = 0; j < 9; ++j) { pipeline(e, pso); note(e, @"debug"); }
        }
        end(e);
    }
    for (CPACommandBuffer* value in cbs) { commit(value); [value complete]; } drain();
    require(files(@"budget").count == 3 && cbs[3].handlers.count == 0, "arm is hard-capped at three new command buffers");
    NSDictionary* first = nil;
    for (NSString* path in files(@"budget")) {
        NSDictionary* value = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:path] options:0 error:NULL];
        if ([value[@"commandBuffer"] isEqual:pointer(cb)]) first = value;
    }
    NSArray* passes = first[@"passes"]; NSDictionary* p = passes[0]; NSArray* events = p[@"fragments"];
    require(passes.count == 64 && [first[@"droppedPasses"] unsignedIntegerValue] == 1 && events.count == 64 &&
            [p[@"droppedFragmentEvents"] unsignedIntegerValue] == 1 && [p[@"pipelineLabels"] count] == 8 &&
            [p[@"debugNames"] count] == 8 && [p[@"droppedPipelineLabels"] unsignedIntegerValue] == 1 &&
            [p[@"droppedDebugNames"] unsignedIntegerValue] == 1, "pass, fragment, debug and pipeline budgets stop at fixed boundaries");
    NSDictionary* array = events[63];
    require([array[@"length"] unsignedIntegerValue] == 3 && [array[@"textures"] count] == 1 &&
            [array[@"droppedTextures"] unsignedIntegerValue] == 2 &&
            [array[@"textures"][0][@"index"] unsignedIntegerValue] == 20,
            "oversized array preserves declared range and explicitly truncates within the fixed texture budget");
    require([first[@"commit"][@"sequence"] unsignedLongLongValue] > [passes[63][@"endSequence"] unsignedLongLongValue],
            "exhausted creation and pass budgets still record existing pass closure and commit");
}

static void test_invalid_tags_and_ranges()
{
    reset(); CPADescriptor* d = [CPADescriptor new];
    for (NSString* tag in @[@"", @"../../escape", @"has space", @"中文", @"abcdefghijklmnopqrstuvwxyz0123456789ABCDE"]) {
        ufr_cpp_color_arm(tag, 1, 100, 105); CPACommandBuffer* cb = created(); end(begin(cb, d)); commit(cb);
        require(cb.handlers.count == 0, "unsafe, empty and overlong tags cannot arm");
    }
    ufr_cpp_color_arm(@"invalid-time", 1, NAN, 105);
    CPACommandBuffer* invalidWindow = created(); end(begin(invalidWindow, d)); commit(invalidWindow);
    require(invalidWindow.handlers.count == 0, "nonfinite windows cannot arm or register a completion handler");
    ufr_cpp_color_arm(@"range-safe", 1, 100, 105); CPACommandBuffer* cb = created(); CPAEncoder* e = begin(cb, d);
    binds(e, nullptr, NSMakeRange(4, 2)); binds(e, nullptr, NSMakeRange(NSUIntegerMax, 2)); end(e); commit(cb); [cb complete];
    NSArray* events = trace(@"range-safe")[@"passes"][0][@"fragments"];
    require([events[0][@"arrayWasNull"] boolValue] && events[0][@"textures"][0][@"texture"] == [NSNull null] &&
            [events[1][@"invalidRange"] boolValue] && [events[1][@"textures"] count] == 0,
            "null arrays are recorded without dereference and overflowing ranges are explicitly rejected");
}

static void test_resource_lifetime_and_invalid_completion()
{
    reset(); ufr_cpp_color_arm(@"lifetime", 1, 100, 105); CPACommandBuffer* cb = created(); __weak CPATexture* weakResource = nil;
    @autoreleasepool {
        CPADescriptor* d = [CPADescriptor new]; CPATexture* root = texture(@"root"); root.identifier = 911;
        CPATexture* view = texture(@"view"); view.parentTexture = root; view.parentRelativeLevel = 1; view.parentRelativeSlice = 2;
        weakResource = view; d.colorAttachments[0].texture = (id<MTLTexture>)view;
        CPAEncoder* e = begin(cb, d); bind(e, (id<MTLTexture>)view, 1); end(e);
    }
    require(weakResource == nil, "observer metadata does not retain real resources until GPU completion");
    commit(cb); cb.status = MTLCommandBufferStatusError;
    cb.error = [NSError errorWithDomain:@"cpu-fixture" code:23 userInfo:@{NSLocalizedDescriptionKey:@"fake completion error"}];
    cb.GPUStartTime = 20; cb.GPUEndTime = 19; [cb complete]; NSDictionary* result = trace(@"lifetime");
    NSDictionary* meta = result[@"passes"][0][@"attachments"][@"colors"][0][@"texture"];
    require([meta[@"parentObject"] isKindOfClass:[NSString class]] && [meta[@"rootGpuResourceID"] unsignedLongLongValue] == 911 &&
            [meta[@"parentRelativeLevel"] unsignedIntegerValue] == 1 && [meta[@"parentRelativeSlice"] unsignedIntegerValue] == 2,
            "public view ancestry remains as metadata after resources deallocate");
    require([result[@"completion"][@"status"] unsignedIntegerValue] == MTLCommandBufferStatusError &&
            [result[@"completion"][@"error"][@"code"] integerValue] == 23 &&
            ![result[@"completion"][@"gpuTimingValid"] boolValue] && result[@"completion"][@"gpuDurationSeconds"] == nil,
            "error completion reports actual status and never fabricates duration from invalid timestamps");
    reset(); ufr_cpp_color_arm(@"no-cycle", 1, 100, 105); __weak CPACommandBuffer* weakCB = nil; __weak CPAEncoder* weakEncoder = nil;
    @autoreleasepool {
        CPACommandBuffer* ephemeral = created(); weakCB = ephemeral; CPAEncoder* encoder = begin(ephemeral, [CPADescriptor new]);
        weakEncoder = encoder; end(encoder); commit(ephemeral);
    }
    require(weakCB == nil && weakEncoder == nil, "associated frames and completion handlers form no CB or encoder retain cycle");
}

static void test_parallel_creation_budget()
{
    reset(); ufr_cpp_color_arm(@"parallel", 3, 100, 105);
    std::thread workers[8];
    for (unsigned i = 0; i < 8; ++i) workers[i] = std::thread([] {
        @autoreleasepool { CPACommandBuffer* cb = created(); end(begin(cb, [CPADescriptor new])); commit(cb); [cb complete]; }
    });
    for (auto& worker : workers) worker.join(); drain();
    require(files(@"parallel").count == 3, "concurrent queue factories cannot overdraw the three-CB atomic budget");
}

static void test_pipeline_before_factory_identity()
{
    reset(); CPAPipelineDescriptor* d = pipelineDescriptor(); d.label = @"before-factory";
    d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float; d.stencilAttachmentPixelFormat = MTLPixelFormatStencil8;
    CPAFunction* vertex = [CPAFunction new]; vertex.name = @"native_vertex"; vertex.functionType = MTLFunctionTypeVertex;
    CPAFunction* fragment = [CPAFunction new]; fragment.name = @"native_fragment"; fragment.functionType = MTLFunctionTypeFragment;
    d.vertexObject = vertex; d.fragmentObject = fragment;
    auto* color = d.colorAttachments[0]; color.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskBlue;
    color.blendingEnabled = YES; color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    color.sourceAlphaBlendFactor = MTLBlendFactorOne;
    color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    color.rgbBlendOperation = MTLBlendOperationAdd; color.alphaBlendOperation = MTLBlendOperationMax;
    NSDictionary* snapshot = pipelineSnapshot(d);
    require(snapshot != nil, "a qualifying descriptor produces a before-original pipeline identity snapshot");
    NSDictionary* blend = snapshot[@"colorAttachmentState"];
    require([blend[@"status"] isEqual:@"CAPTURED"] && [blend[@"writeMask"] unsignedIntegerValue] == (MTLColorWriteMaskRed | MTLColorWriteMaskBlue) &&
            [blend[@"blendingEnabled"] boolValue] && [blend[@"sourceRGBBlendFactor"] unsignedIntegerValue] == MTLBlendFactorSourceAlpha &&
            [blend[@"destinationRGBBlendFactor"] unsignedIntegerValue] == MTLBlendFactorOneMinusSourceAlpha &&
            [blend[@"sourceAlphaBlendFactor"] unsignedIntegerValue] == MTLBlendFactorOne &&
            [blend[@"destinationAlphaBlendFactor"] unsignedIntegerValue] == MTLBlendFactorOneMinusSourceAlpha &&
            [blend[@"rgbBlendOperation"] unsignedIntegerValue] == MTLBlendOperationAdd && [blend[@"alphaBlendOperation"] unsignedIntegerValue] == MTLBlendOperationMax,
            "before-original snapshot captures actual RGB/alpha blend algebra and write masks");
    require([snapshot[@"descriptorObject"] isEqual:pointer(d)] && [snapshot[@"descriptorLabel"] isEqual:@"before-factory"] &&
            [snapshot[@"sampleCount"] unsignedIntegerValue] == 1 && [snapshot[@"colorFormats"] isEqual:@[@80,@0,@0,@0,@0,@0,@0,@0]] &&
            [snapshot[@"depthFormat"] unsignedIntegerValue] == 252 && [snapshot[@"stencilFormat"] unsignedIntegerValue] == 253 &&
            [snapshot[@"vertexFunction"][@"object"] isEqual:pointer(vertex)] &&
            [snapshot[@"vertexFunction"][@"class"] isEqual:@"CPAFunction"] &&
            [snapshot[@"vertexFunction"][@"name"] isEqual:@"native_vertex"] && [snapshot[@"vertexFunction"][@"functionType"] integerValue] == 1 &&
            [snapshot[@"fragmentFunction"][@"name"] isEqual:@"native_fragment"] && [snapshot[@"fragmentFunction"][@"functionType"] integerValue] == 2,
            "snapshot preserves real descriptor and function metadata before the original factory");
    d.label = @"after-original"; d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; vertex.name = @"changed";
    color.writeMask = MTLColorWriteMaskAll; color.blendingEnabled = NO;
    require([snapshot[@"colorAttachmentState"][@"writeMask"] unsignedIntegerValue] == (MTLColorWriteMaskRed | MTLColorWriteMaskBlue) &&
            [snapshot[@"colorAttachmentState"][@"blendingEnabled"] boolValue], "mutable caller attachment cannot alter captured blend identity");
    d.vertexObject = nil; d.fragmentObject = nil;
    CPAPipeline* actual = [CPAPipeline new]; actual.label = @"actual-returned-pso";
    ufr_cpp_color_pipeline_identity_created(nil, snapshot);
    ufr_cpp_color_pipeline_identity_created(actual, snapshot);
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    ufr_cpp_color_pipeline_identity_created(actual, pipelineSnapshot(d)); // Preserve the first actual-PSO provenance.
    CPAPipeline* unrelated = [CPAPipeline new]; unrelated.label = @"uncached-pso";
    CPAPipeline* reused = [CPAPipeline new];
    ufr_cpp_color_pipeline_identity_created(reused, snapshot); // An admission cannot seed extra associations.
    ufr_cpp_color_arm(@"pso-identity", 1, 100, 105); CPACommandBuffer* cb = created(); CPAEncoder* e = begin(cb, [CPADescriptor new]);
    pipeline(e, actual); pipeline(e, unrelated); pipeline(e, reused); pipeline(e, nil);
    for (unsigned i = 0; i < 6; ++i) pipeline(e, actual);
    note(e, @"provenance still metadata-only"); bind(e, nil, 0); end(e, 1, 0, 0, 3, 0); commit(cb); [cb complete];
    NSDictionary* result = trace(@"pso-identity"); NSDictionary* pass = result[@"passes"][0]; NSArray* rows = pass[@"pipelineLabels"];
    require(rows.count == 8 && [pass[@"droppedPipelineLabels"] integerValue] == 2,
            "pipeline identities share the existing eight pipeline-bind observation budget");
    NSDictionary* identity = rows[0][@"identity"];
    require([identity[@"pipelineObject"] isEqual:pointer(actual)] && [identity[@"descriptorLabel"] isEqual:@"before-factory"] &&
            [identity[@"vertexFunction"][@"name"] isEqual:@"native_vertex"] && [identity[@"colorFormats"][0] integerValue] == 80 &&
            [rows[0][@"label"] isEqual:@"actual-returned-pso"] && [rows[1][@"identity"][@"status"] isEqual:@"UNKNOWN"] &&
            [rows[2][@"identity"][@"status"] isEqual:@"UNKNOWN"] && [rows[3][@"identity"][@"status"] isEqual:@"UNKNOWN"],
            "completed JSON links only the actual returned PSO to immutable pre-original metadata and marks missing identities UNKNOWN");
    require([pass[@"debugNames"] count] == 1 && [pass[@"fragments"] count] == 1 && [pass[@"drawTotals"][@"vertices"] integerValue] == 3,
            "adding pipeline identities preserves debug, texture-bind and draw evidence");
    BOOL immutable = NO;
    @try { [(NSMutableDictionary*)snapshot setObject:@"mutated" forKey:@"factory"]; } @catch (NSException*) { immutable = YES; }
    require(immutable, "published pipeline snapshots are immutable dictionaries");
}

static void test_pipeline_gates_and_rejections()
{
    reset(); CPAPipelineDescriptor* d = pipelineDescriptor(); NSDictionary* enabled = pipelineSnapshot(d);
    CPAPipeline* p = [CPAPipeline new]; g_pipeline_queries = 0; g_pipeline_name_reads = 0; g_pipeline_hostile = true;
    require(pipelineSnapshot(d, @"disabled", false) == nil, "requested=false avoids every descriptor query");
    g_test_stopping = true; require(pipelineSnapshot(d) == nil, "stopping excludes pipeline provenance before getters");
    ufr_cpp_color_pipeline_identity_created(p, enabled); g_test_stopping = false;
    { UFRProbeScope internal; require(pipelineSnapshot(d) == nil, "internal probe excludes pipeline provenance before getters");
      ufr_cpp_color_pipeline_identity_created(p, enabled); }
    ufr_cpp_color_pipeline_identity_created(p, nil);
    require(g_pipeline_queries == 0 && g_pipeline_name_reads == 0, "disabled, stopping and internal paths perform no resource/Foundation getter queries");
    g_pipeline_hostile = false;
    MTLRenderPipelineDescriptor* concrete = [MTLRenderPipelineDescriptor new]; concrete.rasterSampleCount = 1;
    concrete.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    require(pipelineSnapshot(concrete) != nil, "real CPU Metal render-pipeline descriptors qualify without any GPU device or function");
    require(pipelineSnapshot(nil) == nil && pipelineSnapshot([NSObject new]) == nil, "nil and unsupported descriptor classes are rejected");
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        MTLMeshRenderPipelineDescriptor* mesh = [MTLMeshRenderPipelineDescriptor new]; mesh.rasterSampleCount = 1;
        mesh.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        require(pipelineSnapshot(mesh) == nil, "mesh descriptors cannot silently stand in for classic render descriptors");
    }
    d.rasterSampleCount = 4; require(pipelineSnapshot(d) == nil, "multisample pipeline descriptors are rejected"); d.rasterSampleCount = 1;
    d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; require(pipelineSnapshot(d) == nil, "non-BGRA80 color0 is rejected");
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm; d.colorAttachments[7].pixelFormat = MTLPixelFormatBGRA8Unorm;
    require(pipelineSnapshot(d) == nil, "every other color attachment must be invalid0"); d.colorAttachments[7].pixelFormat = MTLPixelFormatInvalid;
    d.missingSelector = @selector(colorAttachments); require(pipelineSnapshot(d) == nil, "missing required public getters cannot qualify a descriptor");
    d.missingSelector = @selector(vertexFunction); NSDictionary* partial = pipelineSnapshot(d, nil);
    require(partial && partial[@"factory"] == [NSNull null] && ![partial[@"factoryKnown"] boolValue] &&
            ![partial[@"vertexFunctionGetterKnown"] boolValue] && partial[@"vertexFunction"][@"object"] == [NSNull null] &&
            partial[@"fragmentFunction"][@"object"] == [NSNull null] && ![partial[@"fragmentFunction"][@"nameKnown"] boolValue],
            "nil factory and unavailable/nil functions remain explicit UNKNOWN metadata while spending admission");
    d.missingSelector = @selector(depthAttachmentPixelFormat); NSDictionary* missingDepth = pipelineSnapshot(d);
    require(missingDepth[@"depthFormat"] == [NSNull null], "unavailable depth-format getter is explicitly null rather than fabricated invalid0");
    ufr_cpp_color_arm(@"pso-gated", 1, 100, 105); CPACommandBuffer* cb = created(); CPAEncoder* e = begin(cb, [CPADescriptor new]);
    pipeline(e, p); end(e); commit(cb); [cb complete];
    require([trace(@"pso-gated")[@"passes"][0][@"pipelineLabels"][0][@"identity"][@"status"] isEqual:@"UNKNOWN"],
            "post-factory stop/internal calls never associate the supplied snapshot");
}

static void test_pipeline_bounded_names_and_lifetime()
{
    reset(); __weak CPAPipelineDescriptor* weakDescriptor = nil; __weak CPAFunction* weakFunction = nil;
    __weak NSObject* weakProvider = nil; __weak CPAPipeline* weakPipeline = nil; NSDictionary* snapshot = nil;
    @autoreleasepool {
        CPAPipelineDescriptor* d = pipelineDescriptor(); weakDescriptor = d;
        CPAFunction* f = [CPAFunction new]; weakFunction = f; NSObject* provider = [NSObject new]; weakProvider = provider; f.provider = provider;
        NSString* prefix = [@"" stringByPaddingToLength:95 withString:@"v" startingAtIndex:0];
        f.name = [prefix stringByAppendingString:@"\U0001F600-tail"]; f.functionType = MTLFunctionTypeVertex;
        d.vertexObject = f; d.fragmentObject = [NSObject new]; d.label = [@"" stringByPaddingToLength:160 withString:@"L" startingAtIndex:0];
        snapshot = pipelineSnapshot(d, [@"" stringByPaddingToLength:150 withString:@"F" startingAtIndex:0]);
        require([snapshot[@"vertexFunction"][@"name"] isEqual:prefix] && [snapshot[@"vertexFunction"][@"nameTruncated"] boolValue] &&
                [snapshot[@"descriptorLabel"] length] == 96 && [snapshot[@"descriptorLabelTruncated"] boolValue] &&
                [snapshot[@"factory"] length] == 96 && [snapshot[@"factoryTruncated"] boolValue] &&
                snapshot[@"fragmentFunction"][@"name"] == [NSNull null] && snapshot[@"fragmentFunction"][@"functionType"] == [NSNull null],
                "names and labels are copied, bounded without splitting surrogate pairs, and absent function getters stay UNKNOWN");
        CPAPipeline* p = [CPAPipeline new]; weakPipeline = p; ufr_cpp_color_pipeline_identity_created(p, snapshot);
    }
    require(snapshot && !weakDescriptor && !weakFunction && !weakProvider && !weakPipeline,
            "saved snapshots and PSO associations retain no descriptor, function, provider or actual pipeline resources");
}

static void test_pipeline_process_cap_concurrency()
{
    reset(); // Ordinary arm/reset actions must not replenish snapshot admissions.
    CPAPipelineDescriptor* d = pipelineDescriptor(); NSDictionary* failed = pipelineSnapshot(d, nil);
    require(failed != nil, "nil factory still receives and spends a qualifying snapshot admission");
    ufr_cpp_color_pipeline_identity_created(nil, failed); // Original factory failed; its admission is still spent.
    std::thread workers[8];
    for (auto& worker : workers) worker = std::thread([] {
        @autoreleasepool {
            CPAPipelineDescriptor* local = pipelineDescriptor(); local.label = @"bounded-admission";
            for (unsigned j = 0; j < 40; ++j) ufr_cpp_color_pipeline_identity_created(nil, pipelineSnapshot(local, nil));
        }
    });
    for (auto& worker : workers) worker.join();
    require(g_pipeline_admitted == 128, "concurrent snapshots admit exactly128 over the process lifetime, including nil original results");
    CPAFunction* function = [CPAFunction new]; function.name = @"must-not-be-queried"; d.vertexObject = function;
    CPAHostileFactoryName* factory = [CPAHostileFactoryName new];
    unsigned before = g_pipeline_name_reads;
    for (unsigned j = 0; j < 12; ++j) require(pipelineSnapshot(d, (NSString*)factory) == nil, "exhausted budget cannot admit another snapshot");
    require(g_pipeline_name_reads == before && g_factory_queries == 0,
            "the128 admission cap is enforced before any descriptor/function/factory name query");
    ufr_cpp_color_arm(@"pso-cap", 1, 100, 105); CPACommandBuffer* cb = created(); CPAEncoder* e = begin(cb, [CPADescriptor new]);
    pipeline(e, [CPAPipeline new]); end(e); commit(cb); [cb complete];
    NSDictionary* unknown = trace(@"pso-cap")[@"passes"][0][@"pipelineLabels"][0][@"identity"];
    require([unknown[@"status"] isEqual:@"UNKNOWN"] && [unknown[@"snapshotBudgetExhausted"] boolValue] &&
            [unknown[@"snapshotCoverageTruncated"] boolValue],
            "a missing cached identity explicitly reports UNKNOWN and exhausted provenance coverage");
}

static void test_native_closed_final_observation()
{
    for (unsigned mode = 0; mode < 11; ++mode) {
        reset(); nativeRequested = true; nativeNotes = 0; nativeClosure = nil;
        nativeActualSource = nil; nativeActualDrawable = nil;
        ufr_cpp_color_arm(@"native_actual", 1, 100, 105);
        CPACommandBuffer* cb = created();
        CPATexture* source = texture(@"native_source", mode == 5 ? 2016 : 3024, mode == 5 ? 1260 : 1890);
        source.pixelFormat = MTLPixelFormatRGBA8Unorm;
        CPATexture* drawable = texture(@"native_drawable", 3024, 1890);
        drawable.storageMode = MTLStorageModeShared;
        CPADescriptor* producer = [CPADescriptor new]; producer.colorAttachments[0].texture = (id<MTLTexture>)source;
        CPAEncoder* scene = begin(cb, producer);
        if (mode != 2) end(scene, 0, 4, 0, 0, 120);
        id auxiliary = [NSObject new]; ufr_cpp_color_aux_begin(cb, auxiliary, false);
        CPADescriptor* final = [CPADescriptor new];
        final.colorAttachments[0].texture = (id<MTLTexture>)(mode == 6 ? source : drawable);
        CPAEncoder* screen = begin(cb, final);
        CPAPipeline* pso = [CPAPipeline new]; pso.label = @"actual-final-pso"; pipeline(screen, pso);
        bind(screen, (id<MTLTexture>)source, mode == 3 ? 1 : 0);
        ufr_cpp_color_draw_returned(screen, mode == 4 ? 0 : 3, mode == 4, mode == 4 ? 6 : 0, false,
                                    mode == 7 ? MTLPrimitiveTypeLineStrip : MTLPrimitiveTypeTriangle,
                                    mode == 8 ? 3 : 0, mode == 9 ? 3 : 1, mode == 10 ? 1 : 0);
        // Later UI binds/draws must not replace the first fullscreen source.
        CPATexture* ui = texture(@"ui", 32, 32); bind(screen, (id<MTLTexture>)ui, 0);
        ufr_cpp_color_draw_returned(screen, 0, true, 144, false, MTLPrimitiveTypeTriangle, 0, 1, 0);
        end(screen, 1, 1, 0, 3, 144);
        if (mode != 1) ufr_cpp_color_aux_end(auxiliary);
        commit(cb);
        if (!mode) {
            require(nativeNotes == 1 && nativeActualSource == source && nativeActualDrawable == drawable,
                    "closed native first slot-zero source and actual drawable must reach the readback helper once");
            require([nativeClosure[@"allEncodersClosed"] boolValue] && [nativeClosure[@"endReturned"] boolValue] &&
                    [nativeClosure[@"bindReturned"] boolValue] && [nativeClosure[@"firstDrawReturned"] boolValue] &&
                    [nativeClosure[@"producerEndReturned"] boolValue] && [nativeClosure[@"vertices"] unsignedIntegerValue] == 3 &&
                    [nativeClosure[@"slot"] unsignedIntegerValue] == 0,
                    "native evidence must carry actual producer/bind/draw/end closure observations");
        } else require(nativeNotes == 0,
                       "open auxiliary/producer, wrong first binding/draw/primitive/offset/instances, lower source and alias must fail closed");
        [cb complete]; drain();
    }
    nativeRequested = false; nativeClosure = nil; nativeActualSource = nil; nativeActualDrawable = nil;
}

int main()
{
    @autoreleasepool {
        test_closed_pass_and_identity(); puts("PASS closed scene/resolve producer, final consumer, nil clears, array identity and order");
        test_inactive_and_stopping(); puts("PASS no-arm, internal, stopping and late completion exclusion");
        test_creation_window_and_arm_isolation(); puts("PASS real factory creation boundary, time window and arm isolation");
        test_budgets_and_array_overflow(); puts("PASS bounded CB/pass/bind/label budgets and explicit array truncation");
        test_invalid_tags_and_ranges(); puts("PASS safe tags, null arrays and range overflow");
        test_resource_lifetime_and_invalid_completion(); puts("PASS metadata-only lifetime, public view ancestry and invalid GPU timing");
        test_parallel_creation_budget(); puts("PASS concurrent creation budget");
        test_native_closed_final_observation(); puts("PASS explicit native first draw/bind/producer and all encoder closure observations");
        test_pipeline_before_factory_identity(); puts("PASS immutable pre-original pipeline/function provenance on only the actual returned PSO");
        test_pipeline_gates_and_rejections(); puts("PASS pipeline disabled/internal/stop gates, descriptor qualification and explicit missing metadata");
        test_pipeline_bounded_names_and_lifetime(); puts("PASS bounded pipeline names and metadata-only resource lifetime");
        test_pipeline_process_cap_concurrency(); puts("PASS process-lifetime128 pipeline admissions, failed factories and concurrent exhaustion");
        reset(); puts("CPP color audit CPU tests passed; no GPU work was created.");
    }
    return 0;
}
