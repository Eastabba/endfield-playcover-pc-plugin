#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <vector>
#include <string>
#define UFR_TESTING 1
#define UFR_CPP_SPATIAL_TEST_API 1
#define UFR_CPP_NATIVE_EVIDENCE_API 1

// This CPU host tests the production swizzle call boundaries and ABI. Separate
// helper tests exercise the real Spatial/readback implementation; no GPU is
// created by this integration fixture.
static std::vector<std::string> events;
static bool replacing = false;
static bool expectedResearch = false;
static bool expectedSource = false;
static id sourceToken, outputToken;
static void event(const char* value) { events.emplace_back(value); }
static void ufr_cpp_spatial_arm(NSString*, unsigned, double, double) {}
static void ufr_cpp_spatial_arm_continuous(NSString*, double, double) {}
static void ufr_cpp_spatial_arm_persistent(NSString*, double) {}
static void ufr_cpp_spatial_set_dimensions(NSUInteger, NSUInteger, NSUInteger, NSUInteger) {}
static std::atomic<uint64_t> g_ufr_cpp_evidence_generation{0};
static NSDictionary* ufr_cpp_spatial_continuous_status() { return nil; }
static bool ufr_cpp_spatial_failed() { return false; }
static void ufr_cpp_spatial_created(id) { event("created"); }
static void ufr_cpp_spatial_drawable(id) { event("drawable"); }
static void ufr_cpp_spatial_before_render(id, MTLRenderPassDescriptor*) { event("before-render"); }
static void ufr_cpp_spatial_begin(id, id, MTLRenderPassDescriptor*) { event("begin-render"); }
static void ufr_cpp_spatial_aux_begin(id, id) { event("begin-aux"); }
static void ufr_cpp_spatial_aux_end(id) { event("end-aux"); }
static void ufr_cpp_spatial_end(id, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) { event("end-render"); }
static id<MTLTexture> ufr_cpp_spatial_fragment(id, id<MTLTexture> t, NSUInteger index) {
    event("prepare-single"); return replacing && index == 0 && t == sourceToken ? (id<MTLTexture>)outputToken : t;
}
static bool ufr_cpp_spatial_fragments(id, const id<MTLTexture> __unsafe_unretained* t,
                                    NSRange r, id<MTLTexture> __unsafe_unretained* scratch, size_t capacity) {
    event("prepare-array");
    if (!replacing || !t || r.location || r.length != 1 || !capacity || t[0] != sourceToken) return false;
    scratch[0] = (id<MTLTexture>)outputToken; return true;
}
static void ufr_cpp_spatial_fragment_applied(id, id<MTLTexture>, NSUInteger) { event("applied"); }
static void ufr_cpp_spatial_commit(id) { event("spatial-commit"); }
static bool ufr_cpp_spatial_evidence_textures(id, id<MTLTexture>*, id<MTLTexture>*, id<MTLTexture>*) { return false; }
static void ufr_cpp_spatial_evidence_arm(NSString*, double, double) {}
static bool ufr_cpp_spatial_poison_output(id, id<MTLTexture>) { return true; }
static void ufr_cpp_spatial_evidence_commit(id) { event("evidence-commit"); }
static void ufr_cpp_native_evidence_commit(id) { event("native-evidence-commit"); }
static bool ufr_cpp_native_evidence_requested();
static void ufr_cpp_native_evidence_note_final(id, id<MTLTexture>, id<MTLTexture>, NSDictionary*) {}
static void ufr_cpp_native_pixels_arm(NSString*, double, double) {}
#include "../UnityFPSResolutionUnlocker.mm"
static bool nativeDrawRequested = false;
static bool ufr_cpp_native_evidence_requested()
{
    if (!nativeDrawRequested || g_probeInternal || ufr_runtime_stopping()) return false;
    event("native-query"); return true;
}

static void require(bool value, const char* message) { if (!value) { fprintf(stderr, "FAIL: %s\n", message); exit(1); } }
static size_t position(const char* value) {
    for (size_t i = 0; i < events.size(); ++i) if (events[i] == value) return i;
    return events.size();
}
static bool before(const char* a, const char* b) { return position(a) < position(b) && position(b) < events.size(); }

@interface UFRCPPIntegrationRender : NSObject
@property(nonatomic, strong) id texture;
@property(nonatomic) NSUInteger index;
@property(nonatomic) uintptr_t arrayPointer;
@property(nonatomic) NSRange range;
@property(nonatomic) BOOL throwDraw;
@property(nonatomic, strong) NSArray* drawArguments;
- (void)setFragmentTexture:(id)t atIndex:(NSUInteger)index;
- (void)setFragmentTextures:(const id __unsafe_unretained*)t withRange:(NSRange)range;
- (void)endEncoding;
- (void)drawPrimitives:(NSUInteger)type vertexStart:(NSUInteger)start vertexCount:(NSUInteger)count;
@end
@implementation UFRCPPIntegrationRender
- (void)setFragmentTexture:(id)t atIndex:(NSUInteger)i { event("original-single"); _texture=t; _index=i; }
- (void)setFragmentTextures:(const id __unsafe_unretained*)t withRange:(NSRange)r {
    event("original-array"); _arrayPointer=(uintptr_t)t; _range=r; _texture=t && r.length ? t[0] : nil;
}
- (void)endEncoding { event("original-render-end"); }
- (void)drawPrimitives:(NSUInteger)type vertexStart:(NSUInteger)start vertexCount:(NSUInteger)count {
    event("original-draw"); _drawArguments = @[@(type), @(start), @(count)];
    if (_throwDraw) [NSException raise:@"original-draw-failure" format:@"fixture original failure"];
}
@end
@interface UFRCPPIntegrationAux : NSObject
- (void)endEncoding;
@end
@implementation UFRCPPIntegrationAux
- (void)endEncoding { event("original-aux-end"); }
@end
@interface UFRCPPIntegrationCB : NSObject
@property(nonatomic, strong) UFRCPPIntegrationRender* renderer;
@property(nonatomic, strong) UFRCPPIntegrationAux* auxiliary;
@property(nonatomic, strong) id argument;
@property(nonatomic) NSUInteger options;
- (id)renderCommandEncoderWithDescriptor:(id)d;
- (id)renderCommandEncoderWithDescriptor:(id)d options:(NSUInteger)o;
- (id)computeCommandEncoder;
- (id)computeCommandEncoderWithDescriptor:(id)d;
- (id)computeCommandEncoderWithDispatchType:(NSUInteger)t;
- (id)blitCommandEncoder;
- (id)blitCommandEncoderWithDescriptor:(id)d;
- (id)accelerationStructureCommandEncoder;
- (id)accelerationStructureCommandEncoderWithDescriptor:(id)d;
- (id)parallelRenderCommandEncoderWithDescriptor:(id)d;
- (id)resourceStateCommandEncoder;
- (void)commit;
@end
@implementation UFRCPPIntegrationCB
- (instancetype)init { if ((self=[super init])) { _renderer=[UFRCPPIntegrationRender new]; _auxiliary=[UFRCPPIntegrationAux new]; } return self; }
- (id)renderCommandEncoderWithDescriptor:(id)d { event("original-render-factory"); _argument=d; return _renderer; }
- (id)renderCommandEncoderWithDescriptor:(id)d options:(NSUInteger)o { _options=o; return [self renderCommandEncoderWithDescriptor:d]; }
- (id)computeCommandEncoder { event("original-aux-factory"); return _auxiliary; }
- (id)computeCommandEncoderWithDescriptor:(id)d { _argument=d; return [self computeCommandEncoder]; }
- (id)computeCommandEncoderWithDispatchType:(NSUInteger)t { _options=t; return [self computeCommandEncoder]; }
- (id)blitCommandEncoder { return [self computeCommandEncoder]; }
- (id)blitCommandEncoderWithDescriptor:(id)d { _argument=d; return [self blitCommandEncoder]; }
- (id)accelerationStructureCommandEncoder { return [self computeCommandEncoder]; }
- (id)accelerationStructureCommandEncoderWithDescriptor:(id)d { _argument=d; return [self accelerationStructureCommandEncoder]; }
- (id)parallelRenderCommandEncoderWithDescriptor:(id)d { _argument=d; return [self computeCommandEncoder]; }
- (id)resourceStateCommandEncoder { return [self computeCommandEncoder]; }
- (void)commit { event("original-commit"); }
@end

// Exercise the actual device/compiler factory wrappers with original methods
// that mutate their input and defer callbacks. No Metal device is instantiated.
@interface UFRCPPIntegrationFunction : NSObject
@property(nonatomic, copy) NSString* storedName;
@property(nonatomic) MTLFunctionType functionType;
- (NSString*)name;
@end
@implementation UFRCPPIntegrationFunction
- (NSString*)name { event("function-name-read"); return _storedName; }
@end
@interface UFRCPPIntegrationPSODescriptor : MTLRenderPipelineDescriptor
@property(nonatomic, strong) MTLRenderPipelineDescriptor* backing;
@property(nonatomic, strong) id vertexObject;
@property(nonatomic, strong) id fragmentObject;
@end
@implementation UFRCPPIntegrationPSODescriptor
- (instancetype)init {
    if ((self=[super init])) {
        _backing=[MTLRenderPipelineDescriptor new];
        _backing.label=@"before-original"; _backing.rasterSampleCount=1;
        _backing.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
        UFRCPPIntegrationFunction* v=[UFRCPPIntegrationFunction new];
        v.storedName=@"actual_triangle_vertex"; v.functionType=MTLFunctionTypeVertex; _vertexObject=v;
        UFRCPPIntegrationFunction* f=[UFRCPPIntegrationFunction new];
        f.storedName=@"actual_final_fragment"; f.functionType=MTLFunctionTypeFragment; _fragmentObject=f;
    }
    return self;
}
- (NSString*)label { return _backing.label; }
- (void)setLabel:(NSString*)value { _backing.label=value; }
- (NSUInteger)sampleCount { return _backing.rasterSampleCount; }
- (MTLRenderPipelineColorAttachmentDescriptorArray*)colorAttachments { return _backing.colorAttachments; }
- (MTLPixelFormat)depthAttachmentPixelFormat { return _backing.depthAttachmentPixelFormat; }
- (MTLPixelFormat)stencilAttachmentPixelFormat { return _backing.stencilAttachmentPixelFormat; }
- (id<MTLFunction>)vertexFunction { return (id<MTLFunction>)_vertexObject; }
- (void)setVertexFunction:(id<MTLFunction>)value { _vertexObject=value; }
- (id<MTLFunction>)fragmentFunction { return (id<MTLFunction>)_fragmentObject; }
- (void)setFragmentFunction:(id<MTLFunction>)value { _fragmentObject=value; }
@end
@interface UFRCPPIntegrationPipeline : NSObject
@property(nonatomic, copy) NSString* label;
@end
@implementation UFRCPPIntegrationPipeline
@end
@interface UFRCPPIntegrationHostile : NSObject
- (NSUInteger)rasterSampleCount;
@end
@implementation UFRCPPIntegrationHostile
- (NSUInteger)rasterSampleCount { require(false,"non-classic factories must never query pipeline descriptor getters"); return 0; }
@end
@interface UFRCPPIntegrationPSODevice : NSObject
@property(nonatomic, strong) id seenDescriptor;
@property(nonatomic, strong) id seenTaskOptions;
@property(nonatomic, strong) id seenLinking;
@property(nonatomic) NSUInteger seenOptions;
@property(nonatomic) uintptr_t seenErrorPointer;
@property(nonatomic) uintptr_t seenReflectionPointer;
@property(nonatomic, strong) id lastPipeline;
@property(nonatomic, strong) NSError* originalError;
@property(nonatomic, strong) id originalReflection;
@property(nonatomic, copy) UFRCompletion pending;
@property(nonatomic, copy) UFRReflectionCompletion pendingReflection;
@property(nonatomic) bool failFactory;
@property(nonatomic) bool nilCallbackObserved;
- (id)newRenderPipelineStateWithDescriptor:(id)d error:(NSError* __autoreleasing*)e;
- (id)newRenderPipelineStateWithDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e;
- (void)newRenderPipelineStateWithDescriptor:(id)d completionHandler:(UFRCompletion)c;
- (void)newRenderPipelineStateWithDescriptor:(id)d options:(NSUInteger)o completionHandler:(UFRReflectionCompletion)c;
- (id)newRenderPipelineStateWithDescriptor:(id)d compilerTaskOptions:(id)o error:(NSError* __autoreleasing*)e;
- (id)newRenderPipelineStateWithDescriptor:(id)d dynamicLinkingDescriptor:(id)l compilerTaskOptions:(id)o error:(NSError* __autoreleasing*)e;
- (id)newComputePipelineStateWithFunction:(id)d error:(NSError* __autoreleasing*)e;
- (id)newRenderPipelineStateWithMeshDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e;
- (id)newRenderPipelineStateWithTileDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e;
@end
@implementation UFRCPPIntegrationPSODevice
- (id)originalFactory:(id)d error:(NSError* __autoreleasing*)e {
    event("original-pso-factory"); _seenDescriptor=d; _seenErrorPointer=(uintptr_t)e;
    if ([d isKindOfClass:[UFRCPPIntegrationPSODescriptor class]]) {
        UFRCPPIntegrationPSODescriptor* descriptor=d;
        descriptor.label=@"mutated-by-original";
        descriptor.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
        descriptor.vertexFunction=nil; descriptor.fragmentFunction=nil;
    }
    if (e) *e=_originalError;
    _lastPipeline=_failFactory ? nil : [UFRCPPIntegrationPipeline new];
    return _lastPipeline;
}
- (id)newRenderPipelineStateWithDescriptor:(id)d error:(NSError* __autoreleasing*)e { return [self originalFactory:d error:e]; }
- (id)newRenderPipelineStateWithDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e {
    _seenOptions=o; _seenReflectionPointer=(uintptr_t)r; if(r) *r=_originalReflection;
    return [self originalFactory:d error:e];
}
- (void)newRenderPipelineStateWithDescriptor:(id)d completionHandler:(UFRCompletion)c {
    _nilCallbackObserved=!c; [self originalFactory:d error:nullptr]; _pending=c;
}
- (void)newRenderPipelineStateWithDescriptor:(id)d options:(NSUInteger)o completionHandler:(UFRReflectionCompletion)c {
    _seenOptions=o; _nilCallbackObserved=!c; [self originalFactory:d error:nullptr]; _pendingReflection=c;
}
- (id)newRenderPipelineStateWithDescriptor:(id)d compilerTaskOptions:(id)o error:(NSError* __autoreleasing*)e {
    _seenTaskOptions=o; return [self originalFactory:d error:e];
}
- (id)newRenderPipelineStateWithDescriptor:(id)d dynamicLinkingDescriptor:(id)l compilerTaskOptions:(id)o error:(NSError* __autoreleasing*)e {
    _seenLinking=l; _seenTaskOptions=o; return [self originalFactory:d error:e];
}
- (id)newComputePipelineStateWithFunction:(id)d error:(NSError* __autoreleasing*)e { return [self originalFactory:d error:e]; }
- (id)newRenderPipelineStateWithMeshDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e {
    _seenOptions=o; _seenReflectionPointer=(uintptr_t)r; if(r) *r=_originalReflection;
    return [self originalFactory:d error:e];
}
- (id)newRenderPipelineStateWithTileDescriptor:(id)d options:(NSUInteger)o reflection:(id __autoreleasing*)r error:(NSError* __autoreleasing*)e {
    _seenOptions=o; _seenReflectionPointer=(uintptr_t)r; if(r) *r=_originalReflection;
    return [self originalFactory:d error:e];
}
@end
static void requirePipelineIdentity(id actual, id descriptor, const char* factory, bool enabled) {
    NSDictionary* identity=objc_getAssociatedObject(actual,&g_ufr_cpp_color_pipeline_identity_key);
    if (!enabled) { require(!identity,"disabled/internal/stopping factory must not cache pipeline provenance"); return; }
    require(identity!=nil,"real production factory must associate the before-original snapshot on its actual returned PSO");
    require([identity[@"descriptorObject"] isEqual:ufr_cpp_color_pointer(descriptor)] &&
            [identity[@"pipelineObject"] isEqual:ufr_cpp_color_pointer(actual)] &&
            [identity[@"factory"] isEqual:[NSString stringWithUTF8String:factory]] &&
            [identity[@"descriptorLabel"] isEqual:@"before-original"] &&
            [identity[@"colorFormats"][0] unsignedIntegerValue]==80 &&
            [identity[@"vertexFunction"][@"name"] isEqual:@"actual_triangle_vertex"] &&
            [identity[@"fragmentFunction"][@"name"] isEqual:@"actual_final_fragment"],
            "pipeline identity must come from the unmodified original input and exact factory/result");
    require(before("function-name-read","original-pso-factory"),"function identity must be read before the actual original factory");
}
static void test_pipeline_factories() {
    bool enabled=expectedResearch;
    if(enabled) require(ufr_cpp_color_pipeline_snapshot([UFRCPPIntegrationPSODescriptor new],@"cpu-preflight",true)!=nil,
                        "fixture must qualify for the real helper before exercising unchanged production wrappers");
    UFRCPPIntegrationPSODevice* device=[UFRCPPIntegrationPSODevice new];
    device.originalError=[NSError errorWithDomain:@"OriginalFactory" code:73 userInfo:nil];
    device.originalReflection=[NSObject new]; hook_device_class(device); hook_compiler_class(device);
    NSUInteger options=0xfedcba9876543210ULL;
    for (unsigned variant=0; variant<4; ++variant) {
        UFRCPPIntegrationPSODescriptor* d=[UFRCPPIntegrationPSODescriptor new];
        NSError* __autoreleasing error=nil; id __autoreleasing reflection=nil; id task=[NSObject new],linking=[NSObject new],p=nil;
        const char* name=nullptr; events.clear();
        if (!variant) { name="newRenderPipelineStateWithDescriptor:error:"; p=[device newRenderPipelineStateWithDescriptor:d error:&error]; }
        else if (variant==1) {
            name="newRenderPipelineStateWithDescriptor:options:reflection:error:";
            p=[device newRenderPipelineStateWithDescriptor:d options:options reflection:&reflection error:&error];
            require(device.seenOptions==options && device.seenReflectionPointer==(uintptr_t)&reflection && reflection==device.originalReflection,
                    "reflection factory preserves full-width options, original reflection pointer and output");
        } else if (variant==2) {
            name="newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:";
            p=[device newRenderPipelineStateWithDescriptor:d compilerTaskOptions:task error:&error];
            require(device.seenTaskOptions==task,"compiler task options preserve exact object ABI");
        } else {
            name="newRenderPipelineStateWithDescriptor:dynamicLinkingDescriptor:compilerTaskOptions:error:";
            p=[device newRenderPipelineStateWithDescriptor:d dynamicLinkingDescriptor:linking compilerTaskOptions:task error:&error];
            require(device.seenTaskOptions==task && device.seenLinking==linking,"linking/compiler objects preserve exact ABI");
        }
        require(p==device.lastPipeline && device.seenDescriptor==d && device.seenErrorPointer==(uintptr_t)&error && error==device.originalError,
                "pipeline factory preserves descriptor/result identity and original NSError pointer/output");
        requirePipelineIdentity(p,d,name,enabled);
        if(!enabled) require(position("function-name-read")==events.size(),"startup-disabled factories query no function name");
    }
    for (unsigned variant=0;variant<2;++variant) {
        UFRCPPIntegrationPSODescriptor* d=[UFRCPPIntegrationPSODescriptor new]; __block unsigned called=0; events.clear();
        if (!variant) [device newRenderPipelineStateWithDescriptor:d completionHandler:^(id result,NSError* error) {
            ++called; require(result==device.lastPipeline && error==device.originalError,"deferred callback result/error forwarded unchanged");
            requirePipelineIdentity(result,d,"newRenderPipelineStateWithDescriptor:completionHandler:",enabled);
        }];
        else [device newRenderPipelineStateWithDescriptor:d options:options completionHandler:^(id result,id reflection,NSError* error) {
            ++called; require(result==device.lastPipeline && reflection==device.originalReflection && error==device.originalError,
                              "deferred reflection callback forwards exact result/reflection/error");
            requirePipelineIdentity(result,d,"newRenderPipelineStateWithDescriptor:options:completionHandler:",enabled);
        }];
        require(!called && device.seenDescriptor==d && (!variant || device.seenOptions==options),"original async factory remains deferred and preserves input/options");
        if(!variant) { device.pending(device.lastPipeline,device.originalError); device.pending=nil; }
        else { device.pendingReflection(device.lastPipeline,device.originalReflection,device.originalError); device.pendingReflection=nil; }
        require(called==1,"original caller callback forwarded exactly once");
        unsigned admissions=g_ufr_cpp_color_pipeline_admissions.load(); events.clear();
        d=[UFRCPPIntegrationPSODescriptor new];
        if(!variant) [device newRenderPipelineStateWithDescriptor:d completionHandler:nil];
        else [device newRenderPipelineStateWithDescriptor:d options:options completionHandler:nil];
        require(device.nilCallbackObserved && !device.pending && !device.pendingReflection &&
                g_ufr_cpp_color_pipeline_admissions.load()==admissions && position("function-name-read")==events.size(),
                "nil callback stays nil and incurs no provenance admission/name query");
    }
    // A pending original callback can arrive during teardown. It must still
    // reach its caller while the optional association returns before work.
    UFRCPPIntegrationPSODescriptor* lateDescriptor=[UFRCPPIntegrationPSODescriptor new];
    __block unsigned lateCalls=0; events.clear();
    [device newRenderPipelineStateWithDescriptor:lateDescriptor completionHandler:^(id result,NSError* error) {
        ++lateCalls; require(result==device.lastPipeline && error==device.originalError,"late callback keeps original result/error");
        require(!objc_getAssociatedObject(result,&g_ufr_cpp_color_pipeline_identity_key),"late callback cannot publish pipeline metadata after stop");
    }];
    g_ufrTerminating.store(true); device.pending(device.lastPipeline,device.originalError); device.pending=nil;
    g_ufrTerminating.store(false); require(lateCalls==1,"teardown must not swallow original caller callback");

    __weak id weakPipeline=nil;
    @autoreleasepool {
        UFRCPPIntegrationPSODescriptor* d=[UFRCPPIntegrationPSODescriptor new]; events.clear();
        id __attribute__((objc_precise_lifetime)) p=[device newRenderPipelineStateWithDescriptor:d error:nullptr];
        weakPipeline=p; device.lastPipeline=nil;
        require(weakPipeline!=nil,"new factory owned result remains valid after the original drops its reference");
        requirePipelineIdentity(p,d,"newRenderPipelineStateWithDescriptor:error:",enabled);
    }
    require(!weakPipeline,"factory wrapper and metadata association retain no PSO after caller ownership ends");
    unsigned admissions=g_ufr_cpp_color_pipeline_admissions.load(); device.failFactory=true;
    UFRCPPIntegrationPSODescriptor* failed=[UFRCPPIntegrationPSODescriptor new]; NSError* __autoreleasing originalError=nil;
    require(![device newRenderPipelineStateWithDescriptor:failed error:&originalError] && originalError==device.originalError,
            "failed original factory stays nil with its exact NSError");
    require(g_ufr_cpp_color_pipeline_admissions.load()==admissions+(enabled?1:0),"failed actual factory spends only its admitted pre-original snapshot");
    device.failFactory=false;
    UFRCPPIntegrationHostile* hostile=[UFRCPPIntegrationHostile new];
    require([device newComputePipelineStateWithFunction:hostile error:nullptr]!=nil,"unrelated compute original returns normally");
    id __autoreleasing r=nil; require([device newRenderPipelineStateWithMeshDescriptor:hostile options:options reflection:&r error:nullptr]!=nil && r==device.originalReflection,
                     "mesh original reflection/options ABI is preserved without classic metadata queries");
    require([device newRenderPipelineStateWithTileDescriptor:hostile options:options reflection:nullptr error:nullptr]!=nil,
            "tile original supports exact null error/reflection pointers without classic queries");
    for(unsigned phase=0;phase<2;++phase) {
        if(!phase) g_probeInternal=1; else g_ufrTerminating.store(true);
        UFRCPPIntegrationPSODescriptor* d=[UFRCPPIntegrationPSODescriptor new]; events.clear();
        id p=[device newRenderPipelineStateWithDescriptor:d error:nullptr];
        require(p==device.lastPipeline,"internal/stopping forwards exact original result"); requirePipelineIdentity(p,d,"",false);
        require(position("function-name-read")==events.size(),"internal/stopping guards precede function metadata work");
        g_probeInternal=0; g_ufrTerminating.store(false);
    }
    puts("PASS: production device/compiler pipeline factories preserve before-original identity, ownership ABI, errors, reflection/options, deferred/nil callbacks and inactive/internal/stop forwarding (CPU only)");
}

// These factories return ordinary NSObject mocks. In particular, they never
// compile a Shader, reflect a function, or create a GPU device. The original
// deliberately mutates input so an after-original guess cannot pass.
@interface UFRCPPIntegrationLibrary : NSObject
@property(nonatomic, strong) id seenArgument;
@property(nonatomic, strong) id seenConstants;
@property(nonatomic) uintptr_t seenErrorPointer;
@property(nonatomic, strong) NSError* originalError;
@property(nonatomic, strong) id lastFunction;
@property(nonatomic, copy) UFRCompletion pending;
@property(nonatomic) bool failFactory;
@property(nonatomic) bool nilCallbackObserved;
- (id)newFunctionWithName:(NSString*)name;
- (id)newFunctionWithName:(NSString*)name constantValues:(id)values error:(NSError* __autoreleasing*)error;
- (id)newFunctionWithDescriptor:(id)descriptor error:(NSError* __autoreleasing*)error;
- (void)newFunctionWithDescriptor:(id)descriptor completionHandler:(UFRCompletion)completion;
@end
@implementation UFRCPPIntegrationLibrary
- (id)originalFunction:(id)argument error:(NSError* __autoreleasing*)error {
    event("original-function-factory"); _seenArgument=argument; _seenErrorPointer=(uintptr_t)error;
    NSString* name=[argument isKindOfClass:[NSString class]] ? argument : [argument name];
    UFRCPPIntegrationFunction* result=[UFRCPPIntegrationFunction new];
    result.storedName=name; result.functionType=MTLFunctionTypeFragment;
    if ([name isKindOfClass:[NSMutableString class]]) [(NSMutableString*)name appendString:@"_mutated_in_original"];
    if(error) *error=_originalError;
    _lastFunction=_failFactory ? nil : result; return _lastFunction;
}
- (id)newFunctionWithName:(NSString*)name { return [self originalFunction:name error:nullptr]; }
- (id)newFunctionWithName:(NSString*)name constantValues:(id)values error:(NSError* __autoreleasing*)error {
    _seenConstants=values; return [self originalFunction:name error:error];
}
- (id)newFunctionWithDescriptor:(id)descriptor error:(NSError* __autoreleasing*)error {
    return [self originalFunction:descriptor error:error];
}
- (void)newFunctionWithDescriptor:(id)descriptor completionHandler:(UFRCompletion)completion {
    _nilCallbackObserved=!completion; [self originalFunction:descriptor error:nullptr]; _pending=completion;
}
@end
@interface UFRCPPIntegrationSourceDevice : NSObject
@property(nonatomic, strong) id seenSource;
@property(nonatomic, strong) id seenOptions;
@property(nonatomic) uintptr_t seenErrorPointer;
@property(nonatomic, strong) NSError* originalError;
@property(nonatomic, strong) UFRCPPIntegrationLibrary* lastLibrary;
@property(nonatomic) bool failFactory;
- (id)newLibraryWithSource:(NSString*)source options:(MTLCompileOptions*)options error:(NSError* __autoreleasing*)error;
- (id)newLibraryWithData:(dispatch_data_t)data error:(NSError* __autoreleasing*)error;
@end
@implementation UFRCPPIntegrationSourceDevice
- (id)newLibraryWithData:(dispatch_data_t)data error:(NSError* __autoreleasing*)error {
    event("original-binary-factory"); _seenSource=data; _seenOptions=nil; _seenErrorPointer=(uintptr_t)error;
    if(error) *error=_originalError;
    _lastLibrary=_failFactory ? nil : [UFRCPPIntegrationLibrary new];
    _lastLibrary.originalError=_originalError; return _lastLibrary;
}
- (id)newLibraryWithSource:(NSString*)source options:(MTLCompileOptions*)options error:(NSError* __autoreleasing*)error {
    event("original-source-factory"); _seenSource=source; _seenOptions=options; _seenErrorPointer=(uintptr_t)error;
    if(!_failFactory && [source isKindOfClass:[NSMutableString class]]) [(NSMutableString*)source appendString:@"\n// mutated in original"];
    if(options) { options.languageVersion=MTLLanguageVersion2_4; options.preprocessorMacros=@{@"AFTER":@2}; }
    if(error) *error=_originalError;
    _lastLibrary=_failFactory ? nil : [UFRCPPIntegrationLibrary new];
    _lastLibrary.originalError=_originalError; return _lastLibrary;
}
@end
@interface UFRCPPIntegrationFunctionDescriptor : NSObject
@property(nonatomic, strong) NSString* name;
@end
@implementation UFRCPPIntegrationFunctionDescriptor
@end

static NSString* shaderSHA(NSString* source) {
    NSData* bytes=[source dataUsingEncoding:NSUTF8StringEncoding]; unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(bytes.bytes,(CC_LONG)bytes.length,digest);
    NSMutableString* value=[NSMutableString stringWithCapacity:CC_SHA256_DIGEST_LENGTH*2];
    for(unsigned i=0;i<CC_SHA256_DIGEST_LENGTH;++i) [value appendFormat:@"%02x",digest[i]]; return value;
}
static void requireFunctionSource(id function, id library, NSString* expectedSHA, NSString* requestedName, bool enabled) {
    NSDictionary* identity=ufr_cpp_shader_function_identity(function);
    if(!enabled) { require(!identity,"disabled/internal/stopping function factory cannot publish source provenance"); return; }
    require(identity!=nil,"production Source and function wrappers must associate the actual returned function");
    require([identity[@"sourceSHA256"] isEqual:expectedSHA] && [identity[@"requestedName"] isEqual:requestedName] &&
            [identity[@"libraryObject"] isEqual:ufr_cpp_color_pointer(library)] &&
            [identity[@"functionObject"] isEqual:ufr_cpp_color_pointer(function)],
            "function provenance must preserve immutable pre-original source/name and exact library/function identity");
}
static void test_shader_source_factories() {
    bool enabled=expectedResearch && expectedSource;
    UFRCPPIntegrationSourceDevice* device=[UFRCPPIntegrationSourceDevice new];
    device.originalError=[NSError errorWithDomain:@"SourceFactory" code:97 userInfo:nil];
    // Startup RT support can install this exact selector first, without a
    // discover callback. Later device discovery must not strand function hooks.
    ufr_library_source(object_getClass(device),nullptr); hook_device_class(device);
    NSMutableString* msl=[@"fragment float4 xlatMtlMain(){return float4(1);}" mutableCopy];
    NSString* expectedSHA=shaderSHA(msl); MTLCompileOptions* options=[MTLCompileOptions new];
    options.languageVersion=MTLLanguageVersion2_3; options.preprocessorMacros=@{@"BEFORE":@1};
    NSError* __autoreleasing error=nil; events.clear();
    UFRCPPIntegrationLibrary* library=[device newLibraryWithSource:msl options:options error:&error];
    require(library==device.lastLibrary && device.seenSource==msl && device.seenOptions==options &&
            device.seenErrorPointer==(uintptr_t)&error && error==device.originalError,
            "Source wrapper preserves original input/options/result and NSError pointer/output ABI");
    NSMutableString* name=[@"xlatMtlMain" mutableCopy];
    id function=[library newFunctionWithName:name];
    require(function==library.lastFunction && library.seenArgument==name,"function wrapper returns exact original object and input");
    requireFunctionSource(function,library,expectedSHA,@"xlatMtlMain",enabled);

    const unsigned char binaryBytes[]={'M','T','L','B',0,7,9};
    dispatch_data_t binary=dispatch_data_create(binaryBytes,sizeof(binaryBytes),nullptr,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    error=nil; UFRCPPIntegrationLibrary* binaryLibrary=[device newLibraryWithData:binary error:&error];
    require(binaryLibrary==device.lastLibrary && device.seenSource==binary &&
            device.seenErrorPointer==(uintptr_t)&error && error==device.originalError,
            "binary library wrapper preserves dispatch-data identity, original result and exact error ABI");
    id binaryFunction=[binaryLibrary newFunctionWithName:[@"xlatMtlMain" mutableCopy]];
    NSDictionary* binaryIdentity=ufr_cpp_shader_function_identity(binaryFunction);
    if(enabled) {
        require([binaryIdentity[@"status"] isEqual:@"UNKNOWN"] && [binaryIdentity[@"reason"] isEqual:@"library-binary-input"] &&
                [binaryIdentity[@"binaryInputByteCount"] unsignedIntegerValue]==sizeof(binaryBytes) && !binaryIdentity[@"sourceSHA256"] &&
                [binaryIdentity[@"libraryObject"] isEqual:ufr_cpp_color_pointer(binaryLibrary)],
                "actual binary factory path remains linked explicit UNKNOWN shader semantics");
    } else require(!binaryIdentity,"disabled binary path performs no source or binary association");
    device.failFactory=true;error=nil;
    require(![device newLibraryWithData:binary error:&error] && error==device.originalError,
            "failed binary factory preserves nil result and real error");device.failFactory=false;

    // Same entry name, different Source factory and actual function object.
    NSMutableString* secondSource=[@"fragment float4 xlatMtlMain(){return float4(0);}" mutableCopy];
    NSString* secondSHA=shaderSHA(secondSource);
    UFRCPPIntegrationLibrary* second=[device newLibraryWithSource:secondSource options:nil error:nullptr];
    id secondFunction=[second newFunctionWithName:[@"xlatMtlMain" mutableCopy]];
    require(function!=secondFunction,"same-named mock functions must have distinct actual identities");
    requireFunctionSource(secondFunction,second,secondSHA,@"xlatMtlMain",enabled);
    if(enabled) require(![ufr_cpp_shader_function_identity(function)[@"sourceSHA256"] isEqual:secondSHA],
                         "same function name cannot substitute another source hash");

    id constants=[NSObject new]; name=[@"specialized" mutableCopy]; error=nil;
    id specialized=[library newFunctionWithName:name constantValues:constants error:&error];
    require(specialized==library.lastFunction && library.seenConstants==constants && library.seenArgument==name &&
            library.seenErrorPointer==(uintptr_t)&error && error==library.originalError,
            "specialization wrapper preserves exact constants object and error ABI without reflection");
    requireFunctionSource(specialized,library,expectedSHA,@"specialized",enabled);
    UFRCPPIntegrationFunctionDescriptor* descriptor=[UFRCPPIntegrationFunctionDescriptor new];
    descriptor.name=[@"descriptor_entry" mutableCopy]; error=nil;
    id byDescriptor=[library newFunctionWithDescriptor:descriptor error:&error];
    require(byDescriptor==library.lastFunction && library.seenArgument==descriptor && error==library.originalError,
            "function descriptor wrapper preserves exact object/result/error");
    requireFunctionSource(byDescriptor,library,expectedSHA,@"descriptor_entry",enabled);
    descriptor=[UFRCPPIntegrationFunctionDescriptor new]; descriptor.name=[@"async_entry" mutableCopy];
    __block unsigned callbacks=0;
    [library newFunctionWithDescriptor:descriptor completionHandler:^(id result,NSError* failure) {
        ++callbacks; require(result==library.lastFunction && failure==library.originalError,"async function callback forwards exact result/error");
        requireFunctionSource(result,library,expectedSHA,@"async_entry",enabled);
    }];
    require(callbacks==0 && library.pending,"async function provenance preserves original deferral");
    library.pending(library.lastFunction,library.originalError); library.pending=nil;
    require(callbacks==1,"async function callback is forwarded once");
    [library newFunctionWithDescriptor:descriptor completionHandler:nil];
    require(library.nilCallbackObserved && !library.pending,"nil function callback is still nil");
    descriptor=[UFRCPPIntegrationFunctionDescriptor new]; descriptor.name=[@"late_entry" mutableCopy];
    [library newFunctionWithDescriptor:descriptor completionHandler:^(id result,NSError* failure) {
        ++callbacks; require(result==library.lastFunction && failure==library.originalError,"late function callback reaches original caller");
        require(!ufr_cpp_shader_function_identity(result),"late callback cannot publish provenance after stop");
    }];
    g_ufrTerminating.store(true); library.pending(library.lastFunction,library.originalError); library.pending=nil;
    g_ufrTerminating.store(false); require(callbacks==2,"stop must not swallow deferred original callback");

    library.failFactory=true; error=nil;
    require(![library newFunctionWithName:[@"failed_entry" mutableCopy] constantValues:constants error:&error] && error==library.originalError,
            "nil original function keeps its original error and does not manufacture a function"); library.failFactory=false;
    device.failFactory=true; error=nil;
    require(![device newLibraryWithSource:@"failed source" options:nil error:&error] && error==device.originalError,
            "nil original library preserves original error and cannot create provenance on a fake result"); device.failFactory=false;

    UFRCPPIntegrationPSODevice* psoDevice=[UFRCPPIntegrationPSODevice new]; hook_device_class(psoDevice);
    UFRCPPIntegrationPSODescriptor* psoDescriptor=[UFRCPPIntegrationPSODescriptor new];
    psoDescriptor.vertexObject=function; psoDescriptor.fragmentObject=secondFunction;
    id pso=[psoDevice newRenderPipelineStateWithDescriptor:psoDescriptor error:nullptr];
    NSDictionary* psoIdentity=objc_getAssociatedObject(pso,&g_ufr_cpp_color_pipeline_identity_key);
    if(enabled) {
        require([psoIdentity[@"vertexFunction"][@"sourceIdentity"][@"sourceSHA256"] isEqual:expectedSHA] &&
                [psoIdentity[@"fragmentFunction"][@"sourceIdentity"][@"sourceSHA256"] isEqual:secondSHA],
                "actual returned PSO must cache both exact pre-original function source identities despite descriptor mutation");
        require(!psoIdentity[@"_shaderSourceTokens"],"public pipeline metadata cannot contain retained source payload tokens");
        NSError* jsonError=nil;
        require([NSJSONSerialization dataWithJSONObject:psoIdentity options:0 error:&jsonError]!=nil && !jsonError,
                "pipeline source identity must stay primitive JSON without source payload or Metal resource objects");

        // Seed CPU observation tokens, rather than invent a real GPU CB. This
        // checks the production observer/export connection and BGRA gate; it
        // cannot count as actual game dispatch or pixel acceptance.
        uint64_t generation=9001;
        g_ufr_cpp_color_generation.store(generation); g_ufr_cpp_color_not_before.store(0);
        g_ufr_cpp_color_until.store(since_start()+10);
        UFRCPPColorAuditFrame* __attribute__((objc_precise_lifetime)) frame=[UFRCPPColorAuditFrame new];
        frame->generation=generation; frame->record=[NSMutableDictionary dictionary];
        UFRCPPColorAuditPass* pass=[UFRCPPColorAuditPass new]; pass->frame=frame; pass->generation=generation;
        pass->record=[@{@"pipelineLabels":[NSMutableArray array],@"droppedPipelineLabels":@0,
            @"attachments":@{@"colors":@[@{@"texture":@{@"pixelFormat":@70}}]}} mutableCopy];
        id encoder=[NSObject new]; objc_setAssociatedObject(encoder,&g_ufr_cpp_color_pass_key,pass,OBJC_ASSOCIATION_RETAIN);
        NSString* vertexPath=psoIdentity[@"vertexFunction"][@"sourceIdentity"][@"sourceArtifact"];
        NSString* fragmentPath=psoIdentity[@"fragmentFunction"][@"sourceIdentity"][@"sourceArtifact"];
        ufr_cpp_color_pipeline(encoder,pso); dispatch_sync(ufr_diagnostics_queue(),^{});
        require(![[NSFileManager defaultManager] fileExistsAtPath:vertexPath] &&
                ![[NSFileManager defaultManager] fileExistsAtPath:fragmentPath],
                "non-BGRA observer bind must not export source payloads");
        // Real outdoor depth-only passes serialize the absent color texture
        // as NSNull. The diagnostic must keep recording/forwarding and never
        // treat that null sentinel as a texture dictionary.
        for (NSDictionary* absent : @[@{@"colors":@[@{@"texture":[NSNull null]}]}, @{@"colors":@[]}]) {
            pass->record[@"attachments"]=absent;
            @try { ufr_cpp_color_pipeline(encoder,pso); }
            @catch (NSException* exception) {
                fprintf(stderr,"Depth-only production observer raised %s: %s\n",
                        exception.name.UTF8String,exception.reason.UTF8String);
                require(false,"depth-only/empty color attachments must preserve observation without exception");
            }
            dispatch_sync(ufr_diagnostics_queue(),^{});
            require(![[NSFileManager defaultManager] fileExistsAtPath:vertexPath] &&
                    ![[NSFileManager defaultManager] fileExistsAtPath:fragmentPath],
                    "depth-only/empty color attachments must not export shader source");
        }
        pass->record[@"attachments"]=@{@"colors":@[@{@"texture":@{@"pixelFormat":@80}}]};
        ufr_cpp_color_pipeline(encoder,pso); dispatch_sync(ufr_diagnostics_queue(),^{});
        NSString* vertexFile=[NSString stringWithContentsOfFile:vertexPath encoding:NSUTF8StringEncoding error:nil];
        NSString* fragmentFile=[NSString stringWithContentsOfFile:fragmentPath encoding:NSUTF8StringEncoding error:nil];
        require(vertexFile && fragmentFile && [shaderSHA(vertexFile) isEqual:expectedSHA] &&
                [shaderSHA(fragmentFile) isEqual:secondSHA],
                "bounded BGRA observer must export the exact actual PSO's immutable pre-original source bytes");
        require([ufr_cpp_shader_function_identity(function)[@"sourceExport"][@"status"] isEqual:@"WRITTEN_UNVERIFIED"],
                "a successful CPU file write must stay explicitly unverified for GPU semantics");
        g_ufr_cpp_color_generation.store(0);
    }
    for(unsigned phase=0;phase<2;++phase) {
        if(!phase) g_probeInternal=1; else g_ufrTerminating.store(true);
        id blocked=[library newFunctionWithName:[@"blocked" mutableCopy]];
        require(blocked==library.lastFunction && !ufr_cpp_shader_function_identity(blocked),
                "internal/stopping forwards original function without optional source provenance");
        g_probeInternal=0; g_ufrTerminating.store(false);
    }
    puts("PASS: production Source/library/function/PSO object chain, input mutation, error and constants ABI, deferred/nil/late callbacks, disabled/internal/stop forwarding (CPU only)");
}

static void test_native_draw_return_boundary(UFRCPPIntegrationRender* render)
{
    const uint64_t generation = 77001;
    g_ufr_cpp_color_generation.store(generation); g_ufr_cpp_color_not_before.store(0);
    g_ufr_cpp_color_until.store(since_start() + 10);
    UFRCPPColorAuditFrame* __attribute__((objc_precise_lifetime)) frame = [UFRCPPColorAuditFrame new];
    frame->generation = generation; frame->record = [NSMutableDictionary dictionary];
    UFRCPPColorAuditPass* pass = [UFRCPPColorAuditPass new];
    pass->frame = frame; pass->generation = generation; pass->record = [NSMutableDictionary dictionary];
    pass->nativeSource = (id<MTLTexture>)sourceToken; pass->nativeDrawable = (id<MTLTexture>)outputToken;
    pass->nativePipeline = @{@"object": @"CPU-original-pso", @"identity": @{@"scope": @"CPU fixture only"}};
    objc_setAssociatedObject(render, &g_ufr_cpp_color_pass_key, pass, OBJC_ASSOCIATION_RETAIN);
    nativeDrawRequested = true; render.throwDraw = YES; events.clear();
    bool raised = false;
    @try { [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; }
    @catch (NSException*) { raised = true; }
    require(raised && !pass->nativeFirstDrawSeen && position("native-query") == events.size(),
            "an original draw exception must propagate without a false returned-draw observation");
    render.throwDraw = NO; events.clear();
    [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    require(before("original-draw", "native-query") && pass->nativeFirstDraw &&
            [render.drawArguments isEqual:@[@(MTLPrimitiveTypeTriangle), @0, @3]],
            "actual original draw arguments must be preserved and observed only after the original return");
    nativeDrawRequested = false;
    objc_setAssociatedObject(render, &g_ufr_cpp_color_pass_key, nil, OBJC_ASSOCIATION_ASSIGN);
    g_ufr_cpp_color_generation.store(0);
}

int main(int argc, char** argv) { @autoreleasepool {
    const char* requested=getenv("UFR_CPP_FX_RESEARCH");
    expectedResearch=requested && !strcmp(requested,"1");
    const char* source=getenv("UFR_CPP_SHADER_SOURCE");
    expectedSource=source && !strcmp(source,"1");
    if (argc > 1) {
        expectedResearch=strcmp(argv[1], "--file-research") == 0||strcmp(argv[1], "--file-sources") == 0;
        if(strcmp(argv[1], "--file-sources") == 0)expectedSource=true;
    }
    setenv("UFR_MTL", "1", 1);
    sourceToken=[NSObject new]; outputToken=[NSObject new];
    g_cppSpatialHookDiscovery.store(true);
    UFRCPPIntegrationCB* cb=[UFRCPPIntegrationCB new];
    hook_command_buffer_class(cb);
    require(position("created")<events.size(), "every actual CB discovery must mark creation before class-once");
    events.clear(); hook_command_buffer_class(cb);
    require(position("created")<events.size(), "already-swizzled CB classes must still mark each returned instance");
    MTLRenderPassDescriptor* descriptor=[MTLRenderPassDescriptor renderPassDescriptor];
    events.clear(); id result=[cb renderCommandEncoderWithDescriptor:descriptor];
    require(result==cb.renderer && cb.argument==descriptor, "render factory must preserve actual descriptor/result identity");
    require(before("before-render","original-render-factory") && before("original-render-factory","begin-render"), "Spatial must encode before the real render factory, then begin after its return");
    events.clear(); replacing=false;
    [cb.renderer setFragmentTexture:sourceToken atIndex:7];
    require(cb.renderer.texture==sourceToken && cb.renderer.index==7, "ordinary single binding preserves texture/index");
    require(before("prepare-single","original-single") && before("original-single","applied"), "binding application is confirmed only after real original returns");
    events.clear(); replacing=true;
    [cb.renderer setFragmentTexture:sourceToken atIndex:0];
    require(cb.renderer.texture==outputToken && before("original-single","applied"), "exact selected single binding must forward actual FX output");
    id __unsafe_unretained originals[]={sourceToken};
    events.clear(); replacing=false;
    [cb.renderer setFragmentTextures:originals withRange:NSMakeRange(11,1)];
    require(cb.renderer.arrayPointer==(uintptr_t)originals && cb.renderer.texture==sourceToken && cb.renderer.range.location==11, "ordinary array preserves original pointer/range/identity");
    replacing=true;
    [cb.renderer setFragmentTextures:originals withRange:NSMakeRange(0,1)];
    require(cb.renderer.arrayPointer!=(uintptr_t)originals && cb.renderer.texture==outputToken && originals[0]==sourceToken, "replacement uses bounded scratch, never mutates caller array");
    replacing=false;
    [cb.renderer setFragmentTextures:nullptr withRange:NSMakeRange(4,0)];
    require(!cb.renderer.arrayPointer && !cb.renderer.texture, "nil/empty arrays forward unchanged");
    events.clear(); [cb.renderer endEncoding];
    require(before("original-render-end","end-render"), "Spatial closed-source observation follows real endEncoding");
    SEL selectors[]={@selector(computeCommandEncoder),@selector(blitCommandEncoder),@selector(accelerationStructureCommandEncoder),@selector(resourceStateCommandEncoder)};
    for (SEL sel:selectors) {
        events.clear(); id e=((id(*)(id,SEL))objc_msgSend)(cb,sel);
        require(e==cb.auxiliary && before("original-aux-factory","begin-aux"), "nonrender encoder is tracked after original factory");
        events.clear(); [e endEncoding];
        require(before("original-aux-end","end-aux"), "nonrender encoder closes only after original end returns");
    }
    events.clear(); [cb computeCommandEncoderWithDescriptor:descriptor];
    require(cb.argument==descriptor && before("original-aux-factory","begin-aux"), "descriptor auxiliary ABI is preserved");
    events.clear(); [cb computeCommandEncoderWithDispatchType:19];
    require(cb.options==19 && before("original-aux-factory","begin-aux"), "dispatch-type integer ABI is preserved");
    events.clear(); [cb parallelRenderCommandEncoderWithDescriptor:descriptor];
    require(cb.argument==descriptor && before("original-aux-factory","begin-aux"), "parallel parent excludes unsafe Spatial insertion");
    events.clear(); [cb commit];
    require(before("native-evidence-commit","evidence-commit"), "native readback must be queued before the original commit and existing Spatial seal");
    require(before("evidence-commit","spatial-commit") && before("spatial-commit","original-commit"), "readback must obtain closed-frame textures before Spatial seals the state, then original commit submits all work");
    test_native_draw_return_boundary(cb.renderer);
    test_pipeline_factories();
    test_shader_source_factories();
    g_probeInternal=1; events.clear(); replacing=true;
    [cb.renderer setFragmentTexture:sourceToken atIndex:0];
    require(cb.renderer.texture==sourceToken && events.size()==1 && events[0]=="original-single", "internal work must forward without graft/readback/metadata recursion");
    g_probeInternal=0; g_ufrTerminating.store(true); events.clear();
    [cb.renderer setFragmentTexture:sourceToken atIndex:0];
    require(cb.renderer.texture==sourceToken && events.size()==1 && events[0]=="original-single", "termination forwards without graft or new Foundation work");
    puts("PASS: actual production CPP swizzle ordering, all encoder boundaries, texture/array ABI, output substitution, commit, internal and stop forwarding (CPU only)");
} }
