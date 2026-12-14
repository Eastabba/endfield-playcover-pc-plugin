// Metal object hooks and bounded shader/encoder diagnostics.
#pragma once
#include "UFRCPPControl.hpp"
#include "UFRShaderTiming.hpp"
#include "UFRCharacterSnowShadow.hpp"

#include <map>
#include <set>
#include <atomic>
#include <mutex>
#if __has_include(<Metal/MTL4BufferRange.h>)
#import <Metal/MTL4BufferRange.h>
#else
typedef struct { uint64_t bufferAddress; uint64_t length; } MTL4BufferRange;
#endif

// Install hooks only on Metal objects actually returned by the runtime. Each Class/SEL
// gets its own block IMP and original implementation, so inheritance and super calls
// do not depend on a global original pointer.
struct UFRObjCHook { IMP original; IMP replacement; };
using UFRHookKey = std::pair<uintptr_t, uintptr_t>;
static std::recursive_mutex& ufr_hook_mutex() { static auto* m = new std::recursive_mutex; return *m; }
static std::map<UFRHookKey, UFRObjCHook>& ufr_hook_registry()
{ static auto* r = new std::map<UFRHookKey, UFRObjCHook>; return *r; }

template<class Factory>
static bool ufr_swizzle(Class cls, const char* name, Factory factory)
{
    std::lock_guard<std::recursive_mutex> lock(ufr_hook_mutex());
    SEL selector = sel_registerName(name);
    UFRHookKey key{(uintptr_t)cls, (uintptr_t)selector};
    auto& registry = ufr_hook_registry();
    if (registry.count(key)) return true;
    Method method = class_getInstanceMethod(cls, selector);
    if (!method) return false; // Check selector availability for older systems.
    IMP original = method_getImplementation(method);
    for (Class parent = class_getSuperclass(cls); parent; parent = class_getSuperclass(parent)) {
        auto found = registry.find({(uintptr_t)parent, (uintptr_t)selector});
        if (found != registry.end() && found->second.replacement == original) {
            original = found->second.original;
            break;
        }
    }
    IMP replacement = imp_implementationWithBlock(factory(original, selector));
    if (!replacement) return false;
    registry.emplace(key, UFRObjCHook{original, replacement});
    // Make an inherited method owned by this concrete class before replacing it.
    if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method)))
        method_setImplementation(class_getInstanceMethod(cls, selector), replacement);
    return true;
}

enum UFRRole { DeviceRole, QueueRole, BufferRole, HeapRole, ASRole, ComputeRole,
    RenderRole, ArgumentRole, PipelineRole, LibraryRole, FunctionRole, TableRole, CompilerRole,
    CPPSpatialAuxRole, BlitRole, ComputeRTAuditRole };
static std::set<std::pair<uintptr_t, int>>& ufr_hook_roles()
{ static auto* r = new std::set<std::pair<uintptr_t, int>>; return *r; }
#define UFR_CLASS_ONCE(object, role) \
    if (!(object)) return; \
    std::lock_guard<std::recursive_mutex> classLock(ufr_hook_mutex()); \
    Class cls = object_getClass(object); \
    if (!cls || !ufr_hook_roles().emplace((uintptr_t)cls, (role)).second) return

enum UFRCount {
    DevASSize, DevASDesc, HeapASSize, HeapASOffset, HeapASDesc, HeapASDescOffset,
    ASCreated, ASFailed, ASEncoder, ASBuild3, ASRefit3, ASBuild4, ASRefit4,
    ComputeASBind, VertexASBind, FragmentASBind, ArgumentASBind,
    IFTCreated, ComputeIFTBind, RenderIFTBind, ArgumentIFTBind,
    TableASBind, TableIFTBind, TableResourceBind,
    CommandBuffer, UnretainedCommandBuffer, DescriptorCommandBuffer, CommandBuffer4,
    RenderEncoder, ComputeEncoder, BlitEncoder, Commit3, Commit4,
    RenderEncoder4, ComputeEncoder4, Queue4, Table4,
    DeviceName, SupportsRT, IOSOnMac, Catalyst,
    LibraryFailed, FunctionFailed, PipelineFailed, RTLanguageUpgrade,
    UFRCountTotal, UFRCountNone = -1
};
static const char* const ufr_count_names[UFRCountTotal] = {
    "devASSize", "devASDescriptor", "heapASSize", "heapASOffset", "heapASDescriptor", "heapASDescriptorOffset",
    "asCreateSuccess", "asCreateNil", "asEncoder", "asBuild3", "asRefit3", "asBuild4", "asRefit4",
    "computeASBind", "vertexASBind", "fragmentASBind", "argumentASBind",
    "iftCreate", "computeIFTBind", "renderIFTBind", "argumentIFTBind",
    "tableASBind", "tableIFTBind", "tableResourceBind",
    "commandBuffer", "commandBufferUnretained", "commandBufferDescriptor", "commandBuffer4",
    "renderEncoder", "computeEncoder", "blitEncoder", "commit3", "commit4",
    "renderEncoder4", "computeEncoder4", "queue4", "argumentTable4",
    "deviceName", "supportsRaytracing", "isiOSAppOnMac", "isMacCatalystApp",
    "libraryFailed", "functionFailed", "pipelineFailed", "rtLanguageUpgrade"
};
static std::atomic<uint64_t> g_mtl_counts[UFRCountTotal];

// Bounded startup-only shader/library/PSO factory timing.  The first admitted
// factory call assigns one capture token; the module never claims a cache hit
// or miss, and it never mutates a descriptor or original Metal argument.
static const char* ufr_shader_timing_input_kind(SEL selector)
{
    if (g_probeInternal || UFRShaderCacheV1::internal || ufr_runtime_stopping() || !UFRShaderTimingV1::Enabled()) return nullptr;
    if (!selector) return nullptr;
    const char* name = sel_getName(selector);
    if (!name) return nullptr;
    if (!strncmp(name,"newFunction",11) && !UFRShaderTimingV1::FunctionsEnabled()) return nullptr;
    if (strstr(name, "newLibraryWithSource:options:completionHandler:")) return "source";
    if (strstr(name, "newLibraryWithSource:options:error:")) return "source";
    if (strstr(name, "newLibraryWithData:error:")) return "data";
    if (strstr(name, "newLibraryWithURL:error:")) return "url";
    if (strstr(name, "newDefaultLibraryWithBundle:error:")) return "bundle";
    if (strstr(name, "newDefaultLibrary")) return "default";
    if (strstr(name, "newFunctionWithName:constantValues:error:")) return "name+constantValues";
    if (strstr(name, "newFunctionWithName:")) return "name";
    if (strstr(name, "newFunctionWithDescriptor:completionHandler:")) return "descriptor+async";
    if (strstr(name, "newFunctionWithDescriptor:error:")) return "descriptor";
    if (strstr(name, "newComputePipelineStateWithDescriptor:dynamicLinkingDescriptor:compilerTaskOptions:error:")) return "descriptor+dynamicLinking";
    if (strstr(name, "newComputePipelineStateWithDescriptor:compilerTaskOptions:error:")) return "descriptor+compilerTaskOptions";
    if (strstr(name, "newComputePipelineStateWithDescriptor:options:reflection:error:")) return "descriptor+options+reflection";
    if (strstr(name, "newComputePipelineStateWithDescriptor:options:completionHandler:")) return "descriptor+options+async";
    if (strstr(name, "newComputePipelineStateWithDescriptor:completionHandler:")) return "descriptor+async";
    if (strstr(name, "newComputePipelineStateWithDescriptor:error:")) return "descriptor";
    if (strstr(name, "newComputePipelineStateWithFunction:options:completionHandler:")) return "function+options+async";
    if (strstr(name, "newComputePipelineStateWithFunction:completionHandler:")) return "function+async";
    if (strstr(name, "newComputePipelineStateWithFunction:error:")) return "function";
    if (strstr(name, "newRenderPipelineStateWithTileDescriptor:options:reflection:error:")) return "tileDescriptor+options+reflection";
    if (strstr(name, "newRenderPipelineStateWithTileDescriptor:options:completionHandler:")) return "tileDescriptor+options+async";
    if (strstr(name, "newRenderPipelineStateWithMeshDescriptor:options:reflection:error:")) return "meshDescriptor+options+reflection";
    if (strstr(name, "newRenderPipelineStateWithMeshDescriptor:options:completionHandler:")) return "meshDescriptor+options+async";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:dynamicLinkingDescriptor:compilerTaskOptions:error:")) return "descriptor+dynamicLinking";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:")) return "descriptor+compilerTaskOptions";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:options:reflection:error:")) return "descriptor+options+reflection";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:options:completionHandler:")) return "descriptor+options+async";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:completionHandler:")) return "descriptor+async";
    if (strstr(name, "newRenderPipelineStateWithDescriptor:error:")) return "descriptor";
    if (strstr(name, "newCompilerWithDescriptor:error:")) return "compiler";
    return nullptr;
}

static void ufr_shader_timing_initialize_from_config(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        UFRShaderTimingV1::Config config;
        config.enabled = cfg_integer("UFR_SHADER_TIMING_ENABLE", 0, 0, 1) != 0;
        config.maxSeconds = cfg_number("UFR_SHADER_TIMING_SECONDS", 120.0, 0.001, 300.0);
        config.maxRecords = (uint32_t)cfg_integer("UFR_SHADER_TIMING_CAPACITY", 512, 1, 1024);
        config.includeFunctions = cfg_integer("UFR_SHADER_TIMING_FUNCTIONS",0,0,1)!=0;
        UFRShaderTimingV1::Initialize(config);
    });
}

// Defined in UFRMetalFX.hpp (included immediately after this header).  The
// probe supplies actual command-buffer attachment/drawable objects to a
// read-only geometry audit.  No extra GPU work is encoded by this path.
static void ufr_metalfx_audit_output_geometry(id commandBuffer,
                                              id<MTLTexture> source,
                                              id<MTLTexture> drawable);
// Default-unarmed, bounded CPP color metadata observer, defined in
// UFRCPPColorAudit.hpp. Every original Metal call keeps its exact arguments;
// the observer inserts no commands and never changes pipeline/texture state.
static void ufr_cpp_color_created(id commandBuffer);
static void ufr_cpp_color_arm(NSString* tag, unsigned frames, double notBefore, double until);
static void ufr_cpp_color_begin(id commandBuffer, id encoder, MTLRenderPassDescriptor* descriptor);
static void ufr_cpp_color_pipeline(id encoder, id pipeline);
static NSDictionary* ufr_cpp_color_pipeline_snapshot(id descriptor, NSString* factory, bool requested);
static void ufr_cpp_color_pipeline_identity_created(id actualPipeline, NSDictionary* snapshot);
static void ufr_cpp_color_fragment(id encoder, id<MTLTexture> texture, NSUInteger index);
static void ufr_cpp_color_fragments(id encoder, const id<MTLTexture> __unsafe_unretained* textures, NSRange range);
static void ufr_cpp_color_note(id encoder, NSString* text);
static void ufr_cpp_color_draw_totals(id encoder, uint64_t draws, uint64_t indexedDraws,
                                      uint64_t indirectDraws, uint64_t vertices, uint64_t indices);
static void ufr_cpp_color_end(id encoder);
static void ufr_cpp_color_commit(id commandBuffer);
static void ufr_cpp_color_aux_begin(id commandBuffer, id encoder, bool parallel);
static void ufr_cpp_color_aux_end(id encoder);
static void ufr_cpp_color_draw_returned(id encoder, uint64_t vertices, bool indexed, uint64_t indices, bool indirect,
                                        NSUInteger primitive, NSUInteger start, NSUInteger instances, NSUInteger base);
static void ufr_cpp_native_evidence_commit(id commandBuffer);

// Default-OFF native CPP Spatial experiment. Only a bounded explicitly armed
// helper can encode or replace a texture; ordinary and internal calls forward.
static void ufr_cpp_spatial_created(id commandBuffer);
static void ufr_cpp_spatial_drawable(id drawable);
static void ufr_cpp_spatial_before_render(id commandBuffer, MTLRenderPassDescriptor* descriptor);
static void ufr_cpp_spatial_begin(id commandBuffer, id encoder, MTLRenderPassDescriptor* descriptor);
static void ufr_cpp_spatial_aux_begin(id commandBuffer, id encoder);
static void ufr_cpp_spatial_aux_end(id encoder);
static void ufr_cpp_spatial_end(id encoder, uint64_t draws, uint64_t indexedDraws,
                              uint64_t indirectDraws, uint64_t vertices, uint64_t indices);
static id<MTLTexture> ufr_cpp_spatial_fragment(id encoder, id<MTLTexture> texture, NSUInteger index);
static bool ufr_cpp_spatial_fragments(id encoder, const id<MTLTexture> __unsafe_unretained* textures,
    NSRange range, id<MTLTexture> __unsafe_unretained* scratch, size_t capacity);
static void ufr_cpp_spatial_fragment_applied(id encoder, id<MTLTexture> actual, NSUInteger index);
static void ufr_cpp_spatial_commit(id commandBuffer);
static void ufr_cpp_spatial_evidence_commit(id commandBuffer);
static NSDictionary* ufr_cpp_spatial_continuous_status(void);
static std::atomic<bool> g_cppSpatialHookDiscovery{false};

static void ufr_cpp_spatial_install_layer_hook(void)
{
    if (ufr_runtime_stopping()) return;
    g_cppSpatialHookDiscovery.store(true, std::memory_order_release);
    Class cls = NSClassFromString(@"CAMetalLayer");
    if (!cls) return;
    ufr_swizzle(cls, "nextDrawable", [](IMP original, SEL sel) {
        return ^id(id layer) {
#if defined(UFR_GAME_FG_BRIDGE_API)
            const double fgAcquireStarted=UFRGameFrameBridgeV1::DrawableStart();
#endif
            id result = nil;
#if defined(UFR_GAME_FG_BRIDGE_API)
            result = UFRGameFrameBridgeV1::SourceDrawable(layer);
#endif
            const bool directAcquire = (result == nil);
            const double directEnter = (directAcquire && UFRPipelineTimeline::Enabled()) ? CACurrentMediaTime() : 0.0;
            if (!result) result = ((id(*)(id, SEL))original)(layer, sel);
            if (directAcquire && directEnter > 0.0 && !g_probeInternal && !ufr_runtime_stopping()) {
                UFRPipelineTimeline::NoteDirectNextDrawable(directEnter, CACurrentMediaTime(), (CAMetalLayer*)layer);
            }
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                ufr_cpp_spatial_drawable(result);
                UFRCPPTemporalGraft::NoteDrawable(result);
            }
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (!g_probeInternal && !ufr_runtime_stopping()) UFRGameFrameBridgeV1::Drawable(result,fgAcquireStarted);
#endif
            return result;
        };
    });
}

static void ufr_log_site(const char* event, void* caller)
{
    Dl_info info = {};
    uint64_t threadID = 0;
    pthread_threadid_np(nullptr, &threadID);
    if (caller && dladdr(caller, &info) && info.dli_fbase)
        ULog("[TRACE] %s t=%.3fs thread=%llu caller=%s+0x%llX", event, since_start(),
            (unsigned long long)threadID, info.dli_fname ? info.dli_fname : "?",
            (unsigned long long)((uintptr_t)caller - (uintptr_t)info.dli_fbase));
    else ULog("[TRACE] %s t=%.3fs thread=%llu caller=%p", event, since_start(),
              (unsigned long long)threadID, caller);
}

static void ufr_count(UFRCount counter, void* caller = nullptr)
{
    if (g_probeInternal || counter == UFRCountNone || !cfg_mtl_audit()) return;
    if (g_mtl_counts[counter].fetch_add(1, std::memory_order_relaxed) == 0 && caller)
        ufr_log_site(ufr_count_names[counter], caller);
}

struct UFRTrackedResource { __weak id object; bool intersectionTable; };
static std::mutex& ufr_resource_mutex() { static auto* m = new std::mutex; return *m; }
static std::map<uint64_t, UFRTrackedResource>& ufr_resources()
{ static auto* r = new std::map<uint64_t, UFRTrackedResource>; return *r; }
static void ufr_track_resource(id object, bool intersectionTable)
{
    if (!object || ![object respondsToSelector:@selector(gpuResourceID)]) return;
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        MTLResourceID resource = ((MTLResourceID(*)(id, SEL))objc_msgSend)(object, @selector(gpuResourceID));
        if (!resource._impl) return;
        std::lock_guard<std::mutex> lock(ufr_resource_mutex());
        ufr_resources()[resource._impl] = {object, intersectionTable};
    }
}

static void ufr_created(UFRCount counter, id object, void* caller)
{
    if (g_probeInternal || !cfg_mtl_audit()) return;
    if (counter == IFTCreated && !object) return;
    ufr_count(counter, caller);
    if (counter >= DevASSize && counter <= HeapASDescOffset) {
        ufr_count(object ? ASCreated : ASFailed);
        if (object) ufr_track_resource(object, false);
    } else if (counter == IFTCreated && object) ufr_track_resource(object, true);
}

typedef void (*UFRDiscover)(id);
typedef id (*UFRNew0)(id, SEL) __attribute__((ns_returns_retained));
typedef id (*UFRNew1)(id, SEL, id) __attribute__((ns_returns_retained));
typedef id (*UFRNewNumber)(id, SEL, NSUInteger) __attribute__((ns_returns_retained));
typedef id (*UFRNewError)(id, SEL, id, NSError* __autoreleasing*) __attribute__((ns_returns_retained));
typedef id (*UFRNewTwoError)(id, SEL, id, id, NSError* __autoreleasing*) __attribute__((ns_returns_retained));
typedef void (*UFRLibrarySourceAsync)(id, SEL, NSString*, MTLCompileOptions*, void (^)(id, NSError*));
typedef void (^UFRLibraryCompletion)(id, NSError*);

// Preserve the original return value and NSError. Record compile failures before a
// later nil-function Metal assertion hides the source, and save failed source only
// when requested, with a limit of 16 files at 4 MiB each.
static void ufr_metal_failure(SEL selector, id result, NSError* error,
                              id argument, id options, void* caller)
{
    if (result || g_probeInternal) return;
    const char* name = sel_getName(selector);
    UFRCount counter = strstr(name, "Library") ? LibraryFailed :
        strstr(name, "Function") && !strstr(name, "Pipeline") ? FunctionFailed :
        strstr(name, "Pipeline") ? PipelineFailed : UFRCountNone;
    if (counter == UFRCountNone) return;
    ufr_count(counter, caller);
    ULog("[MTL-ERROR] %s returned nil; domain=%s code=%ld detail=%s", name,
         error.domain.UTF8String ?: "unknown", (long)error.code,
         [[error description] substringToIndex:MIN((NSUInteger)8192, error.description.length)].UTF8String ?: "unavailable");
    if (!strcmp(name, "newLibraryWithSource:options:error:") &&
        [argument isKindOfClass:[NSString class]]) {
        NSString* source = argument;
        NSUInteger language = [options respondsToSelector:@selector(languageVersion)]
            ? ((NSUInteger(*)(id, SEL))objc_msgSend)(options, @selector(languageVersion)) : 0;
        ULog("[MTL-ERROR] failed source length=%lu languageVersion=%lu", (unsigned long)source.length, (unsigned long)language);
        if (!cfg_integer("UFR_SHADER_DUMP", 0, 0, 1)) return;
        static std::atomic<unsigned> files{0};
        unsigned index = files.fetch_add(1, std::memory_order_relaxed);
        if (index >= 16 || source.length > 4 * 1024 * 1024) return;
        NSData* data = [source dataUsingEncoding:NSUTF8StringEncoding];
        if (!data || data.length > 4 * 1024 * 1024) return;
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-failed-shader-%d-%u.metal", getpid(), index]];
        NSError* fileError = nil;
        BOOL saved = [data writeToFile:path options:NSDataWritingAtomic error:&fileError];
        ULog("[MTL-ERROR] failed source saved=%d path=%s error=%s", saved, path.fileSystemRepresentation,
             fileError.description.UTF8String ?: "none");
    } else if ([argument isKindOfClass:[NSString class]]) {
        ULog("[MTL-ERROR] function name=%s", [argument UTF8String]);
    }
}

static MTLCompileOptions* ufr_rt_compile_options(NSString* source, MTLCompileOptions* options, id<MTLDevice> device)
{
    if (g_probeInternal || ![source isKindOfClass:[NSString class]] ||
        [source rangeOfString:@"metal_raytracing"].location == NSNotFound ||
        [source rangeOfString:@"intersection_query"].location == NSNotFound) return options;
    NSUInteger version = options ? options.languageVersion : 0;
    ULog("[MTL] RT query shader compile requested languageVersion=%lu bytes=%lu upgradeEnabled=%d",
         (unsigned long)version, (unsigned long)[source lengthOfBytesUsingEncoding:NSUTF8StringEncoding], cfg_rt_msl());
    if (!cfg_rt_msl()) return options;
    if (@available(macOS 12.0, iOS 15.0, macCatalyst 15.0, *)) {
        if (version >= MTLLanguageVersion2_4) return options;
        UFRProbeScope internal;
        if (!device || !device.supportsRaytracing) return options;
        // The original game shader fails under MSL 2.3 and passes under 2.4. These query
        // types require 2.4. Preserve all other source and compile settings, and raise
        // the language version only for RT source containing these features.
        MTLCompileOptions* adjusted = options ? [options copy] : [MTLCompileOptions new];
        adjusted.languageVersion = MTLLanguageVersion2_4;
        g_mtl_counts[RTLanguageUpgrade].fetch_add(1, std::memory_order_relaxed);
        ULog("[MTL] RT query shader languageVersion %lu -> %lu (copied options; source unchanged)",
             (unsigned long)version, (unsigned long)adjusted.languageVersion);
        return adjusted;
    }
    return options;
}

// Successful Shader inputs are captured only by an explicit research launch.
// No configuration value or Shader name stands in for returned-object identity.
static bool ufr_cpp_shader_source_requested()
{
    if (g_probeInternal || ufr_runtime_stopping()) return false;
    static const bool requested = [] {
        return ufr_cpp_control_requested("research") && ufr_cpp_control_requested("shaderSource");
    }();
    // Product frame generation needs the same immutable function identities
    // that the UI admission table checks.  Requiring a separate research
    // control file made UFR_FG reach the scan with UNKNOWN shader pairs and
    // fall back before the first source frame.  Product mode remains bounded
    // by the existing shader-source admission limits; explicit research
    // controls still work unchanged.
    const bool product = UFRFrameGenControllerV1::RuntimeConfig::ProductEnabled();
    return requested || product;
}
static void hook_library_class(id object);
static bool ufr_library_data(Class cls, UFRDiscover discover)
{
    return ufr_swizzle(cls, "newLibraryWithData:error:", [=](IMP original, SEL sel) {
        return ^id(id object, dispatch_data_t input, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            id snapshot = ufr_cpp_shader_source_requested() ? ufr_cpp_shader_binary_snapshot(input, true) : nil;
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel_getName(sel), timingInput, 0, false, true) : 0;
            id result = ((UFRNewError)original)(object, sel, input, error);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), false);
            if (!UFRCharacterSnowShadow::BuildingShadow() && result)
                UFRCharacterSnowShadow::LibraryCreated(result, (id<MTLDevice>)object, input);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteLibraryCreatedFromData(result, input);
            if (snapshot) ufr_cpp_shader_library_created(result, snapshot);
            if (!g_probeInternal) {
                ufr_metal_failure(sel, result, error ? *error : nil, input, nil, __builtin_return_address(0));
                if (discover) discover(result);
            }
            return result;
        };
    });
}
static id ufr_cpp_shader_function_factory_snapshot(id library, id argument, SEL selector)
{
    if (!ufr_cpp_shader_source_requested() || !selector) return nil;
    const char* factory = sel_getName(selector);
    constexpr char namePrefix[] = "newFunctionWithName:";
    constexpr char descriptorPrefix[] = "newFunctionWithDescriptor:";
    bool byName = factory && !strncmp(factory, namePrefix, sizeof(namePrefix) - 1);
    bool byDescriptor = factory && !strncmp(factory, descriptorPrefix, sizeof(descriptorPrefix) - 1);
    if (!byName && !byDescriptor) return nil;
    NSString* name = nil;
    @try {
        id candidate = byName ? argument :
            ([argument respondsToSelector:@selector(name)] ? ((id(*)(id, SEL))objc_msgSend)(argument, @selector(name)) : nil);
        if ([candidate isKindOfClass:[NSString class]]) name = candidate;
    } @catch (NSException*) { name = nil; }
    return ufr_cpp_shader_function_snapshot(library, name, [NSString stringWithUTF8String:factory], true);
}
static bool ufr_library_source(Class cls, UFRDiscover discover)
{
    return ufr_swizzle(cls, "newLibraryWithSource:options:error:", [=](IMP original, SEL sel) {
        return ^id(id object, NSString* source, MTLCompileOptions* options, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            MTLCompileOptions* adjusted = ufr_rt_compile_options(source, options, object);
            id snapshot = ufr_cpp_shader_source_requested() ? ufr_cpp_shader_source_snapshot(source, adjusted, true) : nil;
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, nil, false, true) : 0;
            id result = ((UFRNewTwoError)original)(object, sel, source, adjusted, error);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), false);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRCharacterSnowShadow::NoteComputeLibraryFromSource(result, source);
            if (snapshot) ufr_cpp_shader_library_created(result, snapshot);
            if (!g_probeInternal) {
                ufr_metal_failure(sel, result, error ? *error : nil, source, adjusted, __builtin_return_address(0));
                if (discover) discover(result);
                else if (ufr_cpp_shader_source_requested()) hook_library_class(result);
            }
            return result;
        };
    });
}

static bool ufr_library_source_async(Class cls, UFRDiscover discover)
{
    return ufr_swizzle(cls, "newLibraryWithSource:options:completionHandler:", [=](IMP original, SEL sel) {
        return ^(id object, NSString* source, MTLCompileOptions* options, UFRLibraryCompletion completion) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            MTLCompileOptions* adjusted = ufr_rt_compile_options(source, options, object);
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, nil, true, completion != nil) : 0;
            UFRLibraryCompletion wrapped = completion ? ^(id result, NSError* error) {
                UFRShaderTimingV1::AsyncCompletionEnd(timingToken, result != nil, error, false);
                if (!ufr_runtime_stopping() && result)
                    UFRCharacterSnowShadow::NoteComputeLibraryFromSource(result, source);
                if (discover) discover(result);
                completion(result, error);
            } : (UFRLibraryCompletion)nil;
            ((UFRLibrarySourceAsync)original)(object, sel, source, adjusted, wrapped);
            UFRShaderTimingV1::AsyncSubmitEnd(timingToken, true, nil, false);
        };
    });
}

static void ufr_new0(Class cls, const char* name, UFRCount counter, UFRDiscover discover = nullptr)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, nil, false, true) : 0;
            id result = ((UFRNew0)original)(object, sel);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, nil, false);
            if (!g_probeInternal) { ufr_created(counter, result, __builtin_return_address(0)); if (discover) discover(result); }
            return result;
        };
    });
}
static NSString* ufr_metal_function_name(id argument, SEL selector)
{
    const char* selectorName = selector ? sel_getName(selector) : nullptr;
    if (selectorName && strstr(selectorName, "newFunctionWithName:") && [argument isKindOfClass:[NSString class]])
        return (NSString*)argument;
    if ([argument respondsToSelector:@selector(name)]) {
        id value = ((id(*)(id, SEL))objc_msgSend)(argument, @selector(name));
        if ([value isKindOfClass:[NSString class]]) return (NSString*)value;
    }
    return nil;
}
static void ufr_new1(Class cls, const char* name, UFRCount counter, UFRDiscover discover = nullptr)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object, id argument) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            id sourceSnapshot = ufr_cpp_shader_function_factory_snapshot(object, argument, sel);
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, argument, false, true) : 0;
            id result = ((UFRNew1)original)(object, sel, argument);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, nil, false);
            if (sourceSnapshot) ufr_cpp_shader_function_created(result, sourceSnapshot);
            if (!UFRCharacterSnowShadow::BuildingShadow() && result) {
                NSString* fnName = ufr_metal_function_name(argument, sel);
                UFRCharacterSnowShadow::FunctionCreated(result, object, fnName);
                if (strstr(sel_getName(sel), "newFunction"))
                    UFRCharacterSnowShadow::NoteComputeFunction(result, object, fnName);
            }
            if (!g_probeInternal && !ufr_runtime_stopping() && result && strstr(sel_getName(sel), "newFunction"))
                UFRNativeRenderOpt::NoteFunctionCreated(result, object, ufr_metal_function_name(argument, sel));
            if (!g_probeInternal) {
                ufr_metal_failure(sel, result, nil, argument, nil, __builtin_return_address(0));
                ufr_created(counter, result, __builtin_return_address(0)); if (discover) discover(result);
            }
            return result;
        };
    });
}
static void ufr_new_number(Class cls, const char* name, UFRCount counter, UFRDiscover discover = nullptr)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object, NSUInteger argument) __attribute__((ns_returns_retained)) {
            id result = ((UFRNewNumber)original)(object, sel, argument);
            if (!g_probeInternal) { ufr_created(counter, result, __builtin_return_address(0)); if (discover) discover(result); }
            return result;
        };
    });
}
// Opt-in startup provenance must precede the real factory: the game may mutate
// or release a descriptor immediately after compilation. This pure C gate
// excludes ordinary, internal, stopping and non-classic factories before any
// Foundation or descriptor access. The helper keeps only bounded metadata.
static NSDictionary* ufr_cpp_color_pipeline_factory_snapshot(id descriptor, SEL selector)
{
    if (g_probeInternal || ufr_runtime_stopping() || !selector) return nil;
    const char* name = sel_getName(selector);
    constexpr char prefix[] = "newRenderPipelineStateWithDescriptor:";
    if (!name || strncmp(name, prefix, sizeof(prefix) - 1)) return nil;
    static const bool requested = ufr_cpp_control_requested("research");
    if (!requested) return nil;
    return ufr_cpp_color_pipeline_snapshot(descriptor, [NSString stringWithUTF8String:name], true);
}
// Keep Metal's native pipeline, reflection and error as the application's
// factory result. Snow uses a companion PSO only during supported draws.
static id ufr_snow_pipeline_descriptor(id descriptor, SEL selector)
{
    if (g_probeInternal || ufr_runtime_stopping()) return nil;
    return UFRCharacterSnowShadow::PreparePipelineDescriptor(descriptor, selector);
}

static void ufr_snow_pipeline_complete(id native, id snow, id descriptor, SEL selector, NSError* error)
{
    if (ufr_runtime_stopping()) return;
    if (snow) UFRCharacterSnowShadow::PipelineCreated(snow, native, descriptor, selector);
    else UFRCharacterSnowShadow::PipelineFallback(descriptor, selector, error);
}

template <class Create>
static void ufr_snow_compile_pipeline(id native, id shadow, SEL selector, Create create)
{
    if (!native || !shadow || ufr_runtime_stopping() ||
        UFRCharacterSnowShadow::PairRecordOwner(native)) return;
    UFRCharacterSnowShadow::ShadowBuildScope scope;
    NSError* error = nil;
    id snow = create(shadow, &error);
    ufr_snow_pipeline_complete(native, snow, shadow, selector, error);
}

static void ufr_new_error(Class cls, const char* name, UFRCount counter, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object, id argument, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            auto cached = ufr_shader_cache_prepare(object, sel, argument);
            NSDictionary* snapshot = ufr_cpp_color_pipeline_factory_snapshot(argument, sel);
            // Product UI frame generation needs an immutable copy of every
            // render-pipeline descriptor before the game mutates/releases it.
            // Keep this independent from research shader provenance: the UI
            // alpha path is explicitly enabled by UFR_FG and performs its own
            // strict admission checks later.
            id uiAlphaSnapshot = UFRUIAlphaV1::SnapshotPipeline((MTLRenderPipelineDescriptor*)argument);
            id sourceSnapshot = ufr_cpp_shader_function_factory_snapshot(object, argument, sel);
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, cached.submitted, false, true) : 0;
            id snowDescriptor = ufr_snow_pipeline_descriptor(argument, sel);
            id result = ((UFRNewError)original)(object, sel, cached.submitted, error);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), false);
            ufr_shader_cache_complete(cached, result);
            if (sourceSnapshot) ufr_cpp_shader_function_created(result, sourceSnapshot);
            if (!UFRCharacterSnowShadow::BuildingShadow() && result) {
                if (strstr(sel_getName(sel), "newFunction")) {
                    NSString* fnName = ufr_metal_function_name(argument, sel);
                    UFRCharacterSnowShadow::FunctionCreated(result, object, fnName);
                    UFRCharacterSnowShadow::NoteComputeFunction(result, object, fnName);
                } else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRCharacterSnowShadow::NoteComputePipeline(result, argument);
                }
            }
            if (!g_probeInternal && !ufr_runtime_stopping() && result) {
                if (strstr(sel_getName(sel), "newFunction"))
                    UFRNativeRenderOpt::NoteFunctionCreated(result, object, ufr_metal_function_name(argument, sel));
                else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRNativeRenderOpt::NoteComputePipelineCreated(result, argument);
                    UFRRTAudit::NoteComputePipelineCreated(result, argument);
                }
            }
            if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
            if (uiAlphaSnapshot && result) UFRUIAlphaV1::PipelineCreated(result, uiAlphaSnapshot);
            ufr_snow_compile_pipeline(result, snowDescriptor, sel,
                [&](id shadow, NSError* __autoreleasing* shadowError) {
                    return ((UFRNewError)original)(object, sel, shadow, shadowError);
                });
            if (!g_probeInternal) {
                ufr_metal_failure(sel, result, error ? *error : nil, argument, nil, __builtin_return_address(0));
                ufr_created(counter, result, __builtin_return_address(0)); if (discover) discover(result);
            }
            return result;
        };
    });
}
static void ufr_new_two_error(Class cls, const char* name, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object, id a, id b, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            NSDictionary* snapshot = ufr_cpp_color_pipeline_factory_snapshot(a, sel);
            id sourceSnapshot = ufr_cpp_shader_function_factory_snapshot(object, a, sel);
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, a, false, true) : 0;
            id snowDescriptor = ufr_snow_pipeline_descriptor(a, sel);
            id result = ((UFRNewTwoError)original)(object, sel, a, b, error);
            UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), false);
            if (sourceSnapshot) ufr_cpp_shader_function_created(result, sourceSnapshot);
            if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
            if (!UFRCharacterSnowShadow::BuildingShadow() && result) {
                if (strstr(sel_getName(sel), "newFunction")) {
                    NSString* fnName = ufr_metal_function_name(a, sel);
                    UFRCharacterSnowShadow::FunctionCreated(result, object, fnName);
                    UFRCharacterSnowShadow::NoteComputeFunction(result, object, fnName);
                } else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRCharacterSnowShadow::NoteComputePipeline(result, a);
                }
            }
            if (!g_probeInternal && !ufr_runtime_stopping() && result) {
                if (strstr(sel_getName(sel), "newFunction"))
                    UFRNativeRenderOpt::NoteFunctionCreated(result, object, ufr_metal_function_name(a, sel));
                else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRNativeRenderOpt::NoteComputePipelineCreated(result, a);
                    UFRRTAudit::NoteComputePipelineCreated(result, a);
                }
            }
            ufr_snow_compile_pipeline(result, snowDescriptor, sel,
                [&](id shadow, NSError* __autoreleasing* shadowError) {
                    return ((UFRNewTwoError)original)(object, sel, shadow, b, shadowError);
                });
            if (!g_probeInternal) {
                ufr_metal_failure(sel, result, error ? *error : nil, a, b, __builtin_return_address(0));
                if (discover) discover(result);
            }
            return result;
        };
    });
}
typedef void (^UFRCompletion)(id, NSError*);
typedef void (^UFRReflectionCompletion)(id, id, NSError*);
static void ufr_async1(Class cls, const char* name, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^(id object, id descriptor, UFRCompletion completion) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            auto cached = ufr_shader_cache_prepare(object, sel, descriptor, completion != nil);
            id snowDescriptor = completion
                ? ufr_snow_pipeline_descriptor(descriptor, sel) : nil;
            if (!completion && UFRCharacterSnowShadow::Active() &&
                strstr(sel_getName(sel), "newRenderPipelineStateWithDescriptor"))
                UFRCharacterSnowShadow::PipelineAsyncSkipped(sel);
            NSDictionary* snapshot = completion ? ufr_cpp_color_pipeline_factory_snapshot(descriptor, sel) : nil;
            id uiAlphaSnapshot = completion ? UFRUIAlphaV1::SnapshotPipeline((MTLRenderPipelineDescriptor*)descriptor) : nil;
            id sourceSnapshot = completion ? ufr_cpp_shader_function_factory_snapshot(object, descriptor, sel) : nil;
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, cached.submitted, true, completion != nil) : 0;
            UFRCompletion finish = completion ? ^(id result, NSError* error) {
                UFRShaderTimingV1::AsyncCompletionEnd(timingToken, result != nil, error, false);
                ufr_shader_cache_complete(cached, result);
                if (sourceSnapshot) ufr_cpp_shader_function_created(result, sourceSnapshot);
                if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
                if (uiAlphaSnapshot && result) UFRUIAlphaV1::PipelineCreated(result, uiAlphaSnapshot);
                if (!UFRCharacterSnowShadow::BuildingShadow() && result) {
                    if (strstr(sel_getName(sel), "newFunction")) {
                        NSString* fnName = ufr_metal_function_name(descriptor, sel);
                        UFRCharacterSnowShadow::FunctionCreated(result, object, fnName);
                        UFRCharacterSnowShadow::NoteComputeFunction(result, object, fnName);
                    } else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                        UFRCharacterSnowShadow::NoteComputePipeline(result, descriptor);
                    }
                }
                if (!ufr_runtime_stopping() && result) {
                    if (strstr(sel_getName(sel), "newFunction"))
                        UFRNativeRenderOpt::NoteFunctionCreated(result, object, ufr_metal_function_name(descriptor, sel));
                    else if (strstr(sel_getName(sel), "newComputePipelineState")) {
                        UFRNativeRenderOpt::NoteComputePipelineCreated(result, descriptor);
                        UFRRTAudit::NoteComputePipelineCreated(result, descriptor);
                    }
                }
                if (discover) discover(result);
                completion(result, error);
            } : (UFRCompletion)nil;
            UFRCompletion wrapped = completion ? ^(id result, NSError* error) {
                if (!result || !snowDescriptor || ufr_runtime_stopping() ||
                    UFRCharacterSnowShadow::PairRecordOwner(result)) {
                    finish(result, error);
                    return;
                }
                UFRCharacterSnowShadow::ShadowBuildScope scope;
                ((void(*)(id, SEL, id, UFRCompletion))original)(
                    object, sel, snowDescriptor,
                    ^(id snow, NSError* shadowError) {
                        ufr_snow_pipeline_complete(result, snow, snowDescriptor, sel, shadowError);
                        finish(result, error);
                    });
            } : (UFRCompletion)nil;
            ((void(*)(id, SEL, id, UFRCompletion))original)(
                object, sel, cached.submitted, wrapped);
            UFRShaderTimingV1::AsyncSubmitEnd(timingToken, true, nil, false);
        };
    });
}
static void ufr_async_options(Class cls, const char* name, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^(id object, id descriptor, NSUInteger options, UFRReflectionCompletion completion) {
            const char* timingInput = ufr_shader_timing_input_kind(sel);
            auto cached = ufr_shader_cache_prepare(object, sel, descriptor, completion != nil);
            id snowDescriptor = completion
                ? ufr_snow_pipeline_descriptor(descriptor, sel) : nil;
            if (!completion && UFRCharacterSnowShadow::Active() &&
                strstr(sel_getName(sel), "newRenderPipelineStateWithDescriptor"))
                UFRCharacterSnowShadow::PipelineAsyncSkipped(sel);
            NSDictionary* snapshot = completion ? ufr_cpp_color_pipeline_factory_snapshot(descriptor, sel) : nil;
            id uiAlphaSnapshot = completion ? UFRUIAlphaV1::SnapshotPipeline((MTLRenderPipelineDescriptor*)descriptor) : nil;
            uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, cached.submitted, true, completion != nil) : 0;
            UFRReflectionCompletion finish = completion ? ^(id result, id reflection, NSError* error) {
                UFRShaderTimingV1::AsyncCompletionEnd(timingToken, result != nil, error, reflection != nil);
                ufr_shader_cache_complete(cached, result);
                if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
                if (uiAlphaSnapshot && result) UFRUIAlphaV1::PipelineCreated(result, uiAlphaSnapshot);
                if (!ufr_runtime_stopping() && result && strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRCharacterSnowShadow::NoteComputePipeline(result, descriptor);
                    UFRNativeRenderOpt::NoteComputePipelineCreated(result, descriptor);
                    UFRRTAudit::NoteComputePipelineCreated(result, descriptor);
                }
                if (discover) discover(result);
                completion(result, reflection, error);
            } : (UFRReflectionCompletion)nil;
            UFRReflectionCompletion wrapped = completion ? ^(id result, id reflection, NSError* error) {
                if (!result || !snowDescriptor || ufr_runtime_stopping() ||
                    UFRCharacterSnowShadow::PairRecordOwner(result)) {
                    finish(result, reflection, error);
                    return;
                }
                UFRCharacterSnowShadow::ShadowBuildScope scope;
                ((void(*)(id, SEL, id, NSUInteger, UFRReflectionCompletion))original)(
                    object, sel, snowDescriptor, options & ~MTLPipelineOptionFailOnBinaryArchiveMiss,
                    ^(id snow, id, NSError* shadowError) {
                        ufr_snow_pipeline_complete(result, snow, snowDescriptor, sel, shadowError);
                        finish(result, reflection, error);
                    });
            } : (UFRReflectionCompletion)nil;
            ((void(*)(id, SEL, id, NSUInteger, UFRReflectionCompletion))original)(
                object, sel, cached.submitted, options, wrapped);
            UFRShaderTimingV1::AsyncSubmitEnd(timingToken, true, nil, false);
        };
    });
}
// Non-new factories follow +0 ownership and must not use the +1 wrappers above.
static void ufr_factory0(Class cls, const char* name, UFRCount counter, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object) {
            id result = ((id(*)(id, SEL))original)(object, sel);
            if (!g_probeInternal) { ufr_count(counter, __builtin_return_address(0)); if (discover) discover(result); }
            return result;
        };
    });
}
static void ufr_factory1(Class cls, const char* name, UFRCount counter, UFRDiscover discover)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id object, id descriptor) {
            id result = ((id(*)(id, SEL, id))original)(object, sel, descriptor);
            if (!g_probeInternal) { ufr_count(counter, __builtin_return_address(0)); if (discover) discover(result); }
            return result;
        };
    });
}

static void ufr_bind_one(Class cls, const char* name, UFRCount counter)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^(id object, id resource, NSUInteger index) {
            // nil means unbound and is not evidence that an RT resource was consumed.
            if (resource) {
                ufr_count(counter, __builtin_return_address(0));
                if (!g_probeInternal && !ufr_runtime_stopping()) {
                    if (counter == ComputeASBind) UFRRTAudit::NoteASBind(object, resource, 0);
                    else if (counter == VertexASBind) UFRRTAudit::NoteASBind(object, resource, strcmp(name, "setTileAccelerationStructure:atBufferIndex:") == 0 ? 3 : 1);
                    else if (counter == FragmentASBind) UFRRTAudit::NoteASBind(object, resource, 2);
                    else if (counter == ArgumentASBind) UFRRTAudit::NoteASBind(object, resource, 4);
                }
            }
            ((void(*)(id, SEL, id, NSUInteger))original)(object, sel, resource, index);
        };
    });
}
static void ufr_bind_many(Class cls, const char* name, UFRCount counter)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^(id object, const id __unsafe_unretained* resources, NSRange range) {
            for (NSUInteger i = 0; resources && i < range.length; ++i)
                if (resources[i]) { ufr_count(counter, __builtin_return_address(0)); break; }
            ((void(*)(id, SEL, const id __unsafe_unretained*, NSRange))original)(object, sel, resources, range);
        };
    });
}

static void hook_command_buffer_class(id object);
static void hook_compute_encoder_class(id object);
static void hook_render_encoder_class(id object);
static void hook_argument_encoder_class(id object);
static void hook_pipeline_class(id object);
static void hook_function_class(id object);

static void ufr_cpp_spatial_hook_aux_encoder(id object)
{
    if (g_probeInternal || ufr_runtime_stopping() ||
        (!g_cppSpatialHookDiscovery.load(std::memory_order_acquire) &&
         !UFRCPPTemporalGraft::Configured() &&
         !UFRCharacterSnowShadow::Active())) return;
    UFR_CLASS_ONCE(object, CPPSpatialAuxRole);
    ufr_swizzle(cls, "endEncoding", [](IMP original, SEL sel) {
        return ^(id encoder) {
            ((void(*)(id, SEL))original)(encoder, sel);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                ufr_cpp_color_aux_end(encoder);
                ufr_cpp_spatial_aux_end(encoder);
                UFRCPPTemporalTopologyProbe::AuxEnd(encoder);
                UFRCPPTemporalGraft::AuxEnd(encoder);
                UFRCharacterSnowShadow::ComputeEndEncoder(encoder);
            }
        };
    });
}

static void ufr_cpp_spatial_aux_factory0(Class cls, const char* name, UFRCount count,
                                       UFRDiscover discover = nullptr)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id cb) {
            id result = nil;
            UFRRTAudit::PendingPassSlot auditSlot;
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRRTAudit::Enabled()) {
                if (count == ASEncoder && [cb respondsToSelector:@selector(accelerationStructureCommandEncoderWithDescriptor:)]) {
                    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
                        MTLAccelerationStructurePassDescriptor* d =
                            (MTLAccelerationStructurePassDescriptor*)UFRRTAudit::PrepareASPassDescriptor(cb, nil, auditSlot);
                        if (auditSlot.sampleBuffer) {
                            UFRProbeScope internal;
                            result = [(id<MTLCommandBuffer>)cb accelerationStructureCommandEncoderWithDescriptor:d];
                        }
                    }
                } else if (count == ComputeEncoder && [cb respondsToSelector:@selector(computeCommandEncoderWithDescriptor:)]) {
                    MTLComputePassDescriptor* d = UFRRTAudit::PrepareComputePassDescriptor(cb, nil, MTLDispatchTypeSerial, auditSlot);
                    if (auditSlot.sampleBuffer) {
                        UFRProbeScope internal;
                        result = [(id<MTLCommandBuffer>)cb computeCommandEncoderWithDescriptor:d];
                    }
                } else if (count == BlitEncoder && [cb respondsToSelector:@selector(blitCommandEncoderWithDescriptor:)]) {
                    MTLBlitPassDescriptor* d = UFRRTAudit::PrepareBlitPassDescriptor(cb, nil, auditSlot);
                    if (auditSlot.sampleBuffer) {
                        UFRProbeScope internal;
                        result = [(id<MTLCommandBuffer>)cb blitCommandEncoderWithDescriptor:d];
                    }
                }
            }
            if (!result) result = ((id(*)(id, SEL))original)(cb, sel);
            if (!g_probeInternal) {
                ufr_count(count, __builtin_return_address(0));
                if (discover) discover(result);
                ufr_cpp_spatial_hook_aux_encoder(result);
                if (!ufr_runtime_stopping()) {
                    ufr_cpp_color_aux_begin(cb, result, false);
                    ufr_cpp_spatial_aux_begin(cb, result);
                    const bool isCompute = (count == ComputeEncoder || count == ComputeEncoder4);
                    if (count == ASEncoder) {
                        UFRRTAudit::NoteEncoderCreated(cb, result, 0, auditSlot);
                        UFRNativeRenderOpt::NoteASEncoderCB(result, cb);
                    } else if (isCompute) UFRRTAudit::NoteEncoderCreated(cb, result, 1, auditSlot);
                    else if (count == BlitEncoder) UFRRTAudit::NoteEncoderCreated(cb, result, 3, auditSlot);
                    if (isCompute)
                        UFRCPPTemporalTopologyProbe::ComputeBegin(cb, result);
                    UFRCPPTemporalGraft::AuxBegin(cb, result, isCompute);
                }
            }
            return result;
        };
    });
}
static void ufr_cpp_spatial_aux_factory1(Class cls, const char* name, UFRCount count,
                                       UFRDiscover discover = nullptr)
{
    ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
        return ^id(id cb, id descriptor) {
            id effectiveDesc = descriptor;
            UFRRTAudit::PendingPassSlot auditSlot;
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRRTAudit::Enabled()) {
                if (count == ASEncoder) {
                    effectiveDesc = UFRRTAudit::PrepareASPassDescriptor(cb, descriptor, auditSlot);
                } else if (count == ComputeEncoder) {
                    effectiveDesc = UFRRTAudit::PrepareComputePassDescriptor(
                        cb, (MTLComputePassDescriptor*)descriptor, MTLDispatchTypeSerial, auditSlot);
                } else if (count == BlitEncoder) {
                    effectiveDesc = UFRRTAudit::PrepareBlitPassDescriptor(
                        cb, (MTLBlitPassDescriptor*)descriptor, auditSlot);
                }
            }
            id result = ((id(*)(id, SEL, id))original)(cb, sel, effectiveDesc);
            if (!g_probeInternal) {
                ufr_count(count, __builtin_return_address(0));
                if (discover) discover(result);
                ufr_cpp_spatial_hook_aux_encoder(result);
                if (!ufr_runtime_stopping()) {
                    ufr_cpp_color_aux_begin(cb, result, strcmp(name, "parallelRenderCommandEncoderWithDescriptor:") == 0);
                    ufr_cpp_spatial_aux_begin(cb, result);
                    const bool isCompute = (count == ComputeEncoder || count == ComputeEncoder4);
                    if (count == ASEncoder) {
                        UFRRTAudit::NoteEncoderCreated(cb, result, 0, auditSlot);
                        UFRNativeRenderOpt::NoteASEncoderCB(result, cb);
                    } else if (isCompute) UFRRTAudit::NoteEncoderCreated(cb, result, 1, auditSlot);
                    else if (count == BlitEncoder) UFRRTAudit::NoteEncoderCreated(cb, result, 3, auditSlot);
                    if (isCompute)
                        UFRCPPTemporalTopologyProbe::ComputeBegin(cb, result);
                    UFRCPPTemporalGraft::AuxBegin(cb, result, isCompute);
                }
            }
            return result;
        };
    });
}

static void hook_as_encoder_class(id object)
{
    UFR_CLASS_ONCE(object, ASRole);
    ufr_swizzle(cls, "buildAccelerationStructure:descriptor:scratchBuffer:scratchBufferOffset:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, id scratch, NSUInteger offset) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRNativeRenderOpt::ObserveTLASBuild(s, a, d);
                UFRNativeRenderOpt::ASBuildDecision dec =
                    UFRNativeRenderOpt::DecideTLASBuild(s, a, d, scratch, offset);
                if (dec.action == UFRNativeRenderOpt::ASBuildAction::RefitWithDescriptor) {
                    ufr_count(ASRefit3, __builtin_return_address(0));
                    UFRRTAudit::NoteASRefit(s, a, dec.descriptor, a);
                    UFRProbeScope internal;
                    [(id<MTLAccelerationStructureCommandEncoder>)s
                        refitAccelerationStructure:(id<MTLAccelerationStructure>)a
                                        descriptor:dec.descriptor
                                       destination:(id<MTLAccelerationStructure>)a
                                     scratchBuffer:(id<MTLBuffer>)scratch
                               scratchBufferOffset:offset];
                    return;
                }
                if (dec.action == UFRNativeRenderOpt::ASBuildAction::BuildWithDescriptor) {
                    ufr_count(ASBuild3, __builtin_return_address(0));
                    UFRRTAudit::NoteASBuild(s, a, dec.descriptor);
                    ((void(*)(id, SEL, id, id, id, NSUInteger))original)(s, sel, a, dec.descriptor, scratch, offset);
                    return;
                }
                ufr_count(ASBuild3, __builtin_return_address(0));
                UFRRTAudit::NoteASBuild(s, a, d);
            } else {
                ufr_count(ASBuild3, __builtin_return_address(0));
            }
            ((void(*)(id, SEL, id, id, id, NSUInteger))original)(s, sel, a, d, scratch, offset);
        };
    });
    ufr_swizzle(cls, "refitAccelerationStructure:descriptor:destination:scratchBuffer:scratchBufferOffset:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, id dest, id scratch, NSUInteger offset) {
            ufr_count(ASRefit3, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteASRefit(s, a, d, dest);
                if (d && ![d isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]])
                    UFRNativeRenderOpt::NoteBLASRefit(dest ? dest : a);
            }
            ((void(*)(id, SEL, id, id, id, id, NSUInteger))original)(s, sel, a, d, dest, scratch, offset);
        };
    });
    ufr_swizzle(cls, "refitAccelerationStructure:descriptor:destination:scratchBuffer:scratchBufferOffset:options:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, id dest, id scratch, NSUInteger offset, NSUInteger options) {
            ufr_count(ASRefit3, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteASRefit(s, a, d, dest);
                if (d && ![d isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]])
                    UFRNativeRenderOpt::NoteBLASRefit(dest ? dest : a);
            }
            ((void(*)(id, SEL, id, id, id, id, NSUInteger, NSUInteger))original)(s, sel, a, d, dest, scratch, offset, options);
        };
    });
    ufr_swizzle(cls, "copyAccelerationStructure:toAccelerationStructure:", [](IMP original, SEL sel) {
        return ^(id s, id src, id dst) {
            if (!g_probeInternal && !ufr_runtime_stopping()) UFRRTAudit::NoteASCopy(s, false);
            ((void(*)(id, SEL, id, id))original)(s, sel, src, dst);
        };
    });
    ufr_swizzle(cls, "copyAndCompactAccelerationStructure:toAccelerationStructure:", [](IMP original, SEL sel) {
        return ^(id s, id src, id dst) {
            if (!g_probeInternal && !ufr_runtime_stopping()) UFRRTAudit::NoteASCopy(s, true);
            ((void(*)(id, SEL, id, id))original)(s, sel, src, dst);
        };
    });
    ULog("[MTL] AS encoder observed: %s", class_getName(cls));
}

static void hook_compute_rt_audit_class(id object)
{
    UFR_CLASS_ONCE(object, ComputeRTAuditRole);
    ufr_swizzle(cls, "useResource:usage:", [](IMP original, SEL sel) {
        return ^(id s, id resource, MTLResourceUsage usage) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteUseResource(s, resource, true);
                if (UFRCharacterSnowShadow::IsSkinningComputeEncoder(s))
                    UFRCharacterSnowShadow::NoteComputeUseResource(resource);
            }
            ((void(*)(id, SEL, id, MTLResourceUsage))original)(s, sel, resource, usage);
        };
    });
    ufr_swizzle(cls, "useResources:count:usage:", [](IMP original, SEL sel) {
        return ^(id s, const id __unsafe_unretained* resources, NSUInteger count, MTLResourceUsage usage) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                if (UFRCharacterSnowShadow::IsSkinningComputeEncoder(s) && resources) {
                    for (NSUInteger i = 0; i < count; ++i)
                        UFRCharacterSnowShadow::NoteComputeUseResource(resources[i]);
                }
                UFRRTAudit::NoteUseResources(s, resources, count, true);
                UFRNativeRenderOpt::CallUseResourcesDedup(resources, count, usage,
                    [&](const id __unsafe_unretained* effRes, NSUInteger effCount, MTLResourceUsage effUsage) {
                        ((void(*)(id, SEL, const id __unsafe_unretained*, NSUInteger, MTLResourceUsage))original)(
                            s, sel, effRes, effCount, effUsage);
                    });
                return;
            }
            ((void(*)(id, SEL, const id __unsafe_unretained*, NSUInteger, MTLResourceUsage))original)(s, sel, resources, count, usage);
        };
    });
}

static void hook_compute_encoder_class(id object)
{
    if (UFRRTAudit::Enabled() || UFRNativeRenderOpt::UseResourcesDedupEnabled() ||
        (UFRCharacterSnowShadow::Active() && UFRCharacterSnowShadow::RTBindPoseEnabled()))
        hook_compute_rt_audit_class(object);
    UFR_CLASS_ONCE(object, ComputeRole);
    const bool mtlAudit = cfg_mtl_audit();
    const bool rtAudit = UFRRTAudit::Enabled();
    if (mtlAudit || rtAudit) {
        ufr_bind_one(cls, "setAccelerationStructure:atBufferIndex:", ComputeASBind);
        ufr_bind_one(cls, "setIntersectionFunctionTable:atBufferIndex:", ComputeIFTBind);
        ufr_bind_many(cls, "setIntersectionFunctionTables:withBufferRange:", ComputeIFTBind);
    }
    if (rtAudit) {
        ufr_swizzle(cls, "pushDebugGroup:", [](IMP original, SEL sel) {
            return ^(id s, NSString* text) {
                ((void(*)(id, SEL, NSString*))original)(s, sel, text);
                if (!g_probeInternal && !ufr_runtime_stopping()) UFRRTAudit::NoteDebugGroup(s, text);
            };
        });
    }
    ufr_swizzle(cls, "setComputePipelineState:", [=](IMP original, SEL sel) {
        return ^(id s, id pipeline) {
            if (mtlAudit) hook_pipeline_class(pipeline);
            ((void(*)(id, SEL, id))original)(s, sel, pipeline);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteComputePipeline(s, pipeline);
                UFRCPPTemporalTopologyProbe::NotePipeline(s, pipeline);
                UFRNativeRenderOpt::NoteComputePipelineBound(s, pipeline);
                UFRCharacterSnowShadow::ComputePipelineBound(s, pipeline);
            }
        };
    });
    ufr_swizzle(cls, "setBuffer:offset:atIndex:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index) {
            ((void(*)(id, SEL, id<MTLBuffer>, NSUInteger, NSUInteger))original)(s, sel, buffer, offset, index);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCharacterSnowShadow::ComputeBufferBound(s, buffer, offset, index);
                UFRNativeRenderOpt::NoteBufferGpuTouched(buffer);
            }
        };
    });
    ufr_swizzle(cls, "setBuffers:offsets:withRange:", [](IMP original, SEL sel) {
        return ^(id s, const id<MTLBuffer> __unsafe_unretained* buffers, const NSUInteger* offsets, NSRange range) {
            ((void(*)(id, SEL, const id<MTLBuffer> __unsafe_unretained*, const NSUInteger*, NSRange))original)(s, sel, buffers, offsets, range);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCharacterSnowShadow::ComputeBuffersBound(s, buffers, offsets, range);
                if (UFRNativeRenderOpt::TLASDiagEnabled() && buffers) {
                    for (NSUInteger i = 0; i < range.length; ++i)
                        UFRNativeRenderOpt::NoteBufferGpuTouched(buffers[i]);
                }
            }
        };
    });
    ufr_swizzle(cls, "setBufferOffset:atIndex:", [](IMP original, SEL sel) {
        return ^(id s, NSUInteger offset, NSUInteger index) {
            ((void(*)(id, SEL, NSUInteger, NSUInteger))original)(s, sel, offset, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::ComputeBufferOffsetChanged(s, offset, index);
        };
    });
    ufr_swizzle(cls, "setTexture:atIndex:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLTexture> tex, NSUInteger index) {
            id<MTLTexture> selected = (!g_probeInternal && !ufr_runtime_stopping())
                ? UFRCPPTemporalGraft::FilterComputeTexture(s, tex) : tex;
            ((void(*)(id, SEL, id<MTLTexture>, NSUInteger))original)(s, sel, selected, index);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCPPTemporalTopologyProbe::NoteTexture(s, selected, index);
                UFRNativeRenderOpt::NoteComputeTextureBound(s, selected, index);
            }
        };
    });
    ufr_swizzle(cls, "setTextures:withRange:", [](IMP original, SEL sel) {
        return ^(id s, const id<MTLTexture> __unsafe_unretained* textures, NSRange range) {
            const id<MTLTexture> __unsafe_unretained* selected = textures;
            id<MTLTexture> __unsafe_unretained graftScratch[16] = {};
            if (!g_probeInternal && !ufr_runtime_stopping() &&
                UFRCPPTemporalGraft::FilterComputeTextures(s, textures, range, graftScratch, 16)) {
                selected = graftScratch;
            }
            ((void(*)(id, SEL, const id<MTLTexture> __unsafe_unretained*, NSRange))original)(s, sel, selected, range);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCPPTemporalTopologyProbe::NoteTextures(s, selected, range);
                UFRNativeRenderOpt::NoteComputeTexturesBound(s, selected, range);
            }
        };
    });
    ufr_swizzle(cls, "dispatchThreadgroups:threadsPerThreadgroup:", [](IMP original, SEL sel) {
        return ^(id s, MTLSize grid, MTLSize tg) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCharacterSnowShadow::NoteComputeDispatch(s, grid, tg);
                UFRNativeRenderOpt::FilterComputeDispatch(s, grid, tg);
            }
            ((void(*)(id, SEL, MTLSize, MTLSize))original)(s, sel, grid, tg);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteComputeDispatch(s, grid, tg, true);
                UFRCPPTemporalTopologyProbe::NoteComputeDispatch(s, grid, tg);
            }
        };
    });
    ufr_swizzle(cls, "dispatchThreads:threadsPerThreadgroup:", [](IMP original, SEL sel) {
        return ^(id s, MTLSize grid, MTLSize tg) {
            ((void(*)(id, SEL, MTLSize, MTLSize))original)(s, sel, grid, tg);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRRTAudit::NoteComputeDispatch(s, grid, tg, false);
                UFRCPPTemporalTopologyProbe::NoteComputeDispatch(s, grid, tg);
            }
        };
    });
    // Metal 4 passes MTL4BufferRange by value as two uint64_t values, never as id<MTLBuffer>.
    ufr_swizzle(cls, "buildAccelerationStructure:descriptor:scratchBuffer:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, MTL4BufferRange scratch) {
            ufr_count(ASBuild4, __builtin_return_address(0));
            ((void(*)(id, SEL, id, id, MTL4BufferRange))original)(s, sel, a, d, scratch);
        };
    });
    ufr_swizzle(cls, "refitAccelerationStructure:descriptor:destination:scratchBuffer:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, id dest, MTL4BufferRange scratch) {
            ufr_count(ASRefit4, __builtin_return_address(0));
            ((void(*)(id, SEL, id, id, id, MTL4BufferRange))original)(s, sel, a, d, dest, scratch);
        };
    });
    ufr_swizzle(cls, "refitAccelerationStructure:descriptor:destination:scratchBuffer:options:", [](IMP original, SEL sel) {
        return ^(id s, id a, id d, id dest, MTL4BufferRange scratch, NSUInteger options) {
            ufr_count(ASRefit4, __builtin_return_address(0));
            ((void(*)(id, SEL, id, id, id, MTL4BufferRange, NSUInteger))original)(s, sel, a, d, dest, scratch, options);
        };
    });
    ULog("[MTL] compute encoder observed: %s", class_getName(cls));
}

// ---------------------------------------------------------------------------
// Render/GPU audit
//
// The API-call counters above only show that Metal objects were created.  They
// do not show which render targets were actually bound, whether draw calls
// were issued, or whether submitted command buffers completed on the GPU.
// Keep a bounded, low-overhead audit that is enabled together with UFR_MTL and
// publish it beside the other diagnostics.  It is deliberately aggregate
// data: no per-draw log is emitted and no encoder/resource is retained.
// ---------------------------------------------------------------------------
struct UFRRenderPassAudit {
    uint64_t colorPasses = 0;
    uint64_t depthPasses = 0;
    uint64_t colorWidth = 0;
    uint64_t colorHeight = 0;
    uint64_t colorSamples = 0;
    uint64_t colorFormat = 0;
    uint64_t drawCalls = 0;
    uint64_t indexedDrawCalls = 0;
    uint64_t indirectDrawCalls = 0;
    uint64_t submittedVertices = 0;
    uint64_t submittedIndices = 0;
};

static char g_ufr_render_pass_key;
static std::mutex& ufr_render_audit_mutex()
{ static auto* m = new std::mutex; return *m; }
static std::map<std::string, uint64_t>& ufr_render_target_shapes()
{ static auto* m = new std::map<std::string, uint64_t>; return *m; }
static std::atomic<uint64_t> g_ufr_render_pass_count{0};
static std::atomic<uint64_t> g_ufr_color_pass_count{0};
static std::atomic<uint64_t> g_ufr_depth_pass_count{0};
static std::atomic<uint64_t> g_ufr_draw_calls{0};
static std::atomic<uint64_t> g_ufr_indexed_draw_calls{0};
static std::atomic<uint64_t> g_ufr_indirect_draw_calls{0};
static std::atomic<uint64_t> g_ufr_submitted_vertices{0};
static std::atomic<uint64_t> g_ufr_submitted_indices{0};
static std::atomic<uint64_t> g_ufr_completed_command_buffers{0};
static std::atomic<uint64_t> g_ufr_error_command_buffers{0};
static std::atomic<uint64_t> g_ufr_gpu_duration_samples{0};
static std::atomic<uint64_t> g_ufr_gpu_duration_ns{0};
static std::atomic<uint64_t> g_ufr_gpu_duration_max_ns{0};
// A command buffer can contain several render/compute passes, so its GPU
// duration is not a frame-rate measurement.  Request timestamps measure CPU
// submission cadence; MTLDrawable.presentedTime measures display presentation.
// Keep them separate.  Neither probe delays, drops, or reschedules a present.
static std::mutex& ufr_present_mutex()
{ static auto* m = new std::mutex; return *m; }
static std::vector<double>& ufr_present_intervals()
{ static auto* values = new std::vector<double>; return *values; }
static uint64_t g_ufr_present_calls = 0;
static double g_ufr_present_first = 0.0;
static double g_ufr_present_last = 0.0;

static double ufr_present_now(void)
{
    struct timespec ts = {};
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void ufr_record_present(bool includeInternal = false)
{
    if (g_probeInternal && !includeInternal) return;
    const double now = ufr_present_now();
    std::lock_guard<std::mutex> lock(ufr_present_mutex());
    if (g_ufr_present_last > 0.0 && now > g_ufr_present_last) {
        auto& intervals = ufr_present_intervals();
        intervals.push_back(now - g_ufr_present_last);
        if (intervals.size() > 512) intervals.erase(intervals.begin());
    } else if (g_ufr_present_first == 0.0) {
        g_ufr_present_first = now;
    }
    g_ufr_present_last = now;
    ++g_ufr_present_calls;
}

static NSDictionary* ufr_present_status(void)
{
    std::vector<double> intervals;
    uint64_t calls = 0;
    double first = 0.0, last = 0.0;
    {
        std::lock_guard<std::mutex> lock(ufr_present_mutex());
        intervals = ufr_present_intervals();
        calls = g_ufr_present_calls;
        first = g_ufr_present_first;
        last = g_ufr_present_last;
    }
    double mean = 0.0, p95 = 0.0, rate = 0.0;
    if (!intervals.empty()) {
        double total = 0.0;
        for (double interval : intervals) total += interval;
        mean = total / intervals.size();
        std::sort(intervals.begin(), intervals.end());
        size_t index = (size_t)std::ceil(intervals.size() * 0.95) - 1;
        p95 = intervals[std::min(index, intervals.size() - 1)];
    }
    if (first > 0.0 && last > first && calls > 1)
        rate = (double)(calls - 1) / (last - first);
    return @{@"measurement": @"CPU present request; not display FPS",
             @"presentCalls": @(calls),
             @"presentRateHz": @(rate),
             @"recentPresentRateHz": @(mean > 0.0 ? 1.0 / mean : 0.0),
             @"recentIntervalCount": @(intervals.size()),
             @"presentMeanIntervalMs": @(mean * 1000.0),
             @"presentP95IntervalMs": @(p95 * 1000.0),
             @"presentWindowSeconds": @((last > first) ? (last - first) : 0.0)};
}

struct UFRDrawablePresentation {
    uint64_t callbacks = 0, frames = 0, skipped = 0, nonIncreasing = 0;
    double first = 0.0, last = 0.0;
    std::vector<double> intervals;
};
static std::mutex& ufr_drawable_presentation_mutex()
{ static auto* m = new std::mutex; return *m; }
static std::map<uintptr_t, UFRDrawablePresentation>& ufr_drawable_presentations()
{ static auto* values = new std::map<uintptr_t, UFRDrawablePresentation>; return *values; }

static std::atomic<double> g_ufrLastDirectPresentedTime{0.0};
static std::mutex& ufr_direct_pacer_mutex()
{ static auto* m = new std::mutex; return *m; }
static UFRFramePacing::AbsoluteDeadlinePacer& ufr_direct_pacer()
{ static auto* p = new UFRFramePacing::AbsoluteDeadlinePacer; return *p; }
static std::atomic<IMP> g_ufrOriginalPresentAtTimeIMP{nullptr};

static void ufr_record_drawable_presentation(uintptr_t layer, double timestamp)
{
    std::lock_guard<std::mutex> lock(ufr_drawable_presentation_mutex());
    auto& value = ufr_drawable_presentations()[layer];
    ++value.callbacks;
    // Metal reports zero when a drawable was skipped or never presented.
    if (!std::isfinite(timestamp) || timestamp <= 0.0) { ++value.skipped; return; }
    if (value.last > 0.0 && timestamp <= value.last) { ++value.nonIncreasing; return; }
    if (value.last > 0.0) {
        value.intervals.push_back(timestamp - value.last);
        if (value.intervals.size() > 512) value.intervals.erase(value.intervals.begin());
    } else value.first = timestamp;
    value.last = timestamp;
    g_ufrLastDirectPresentedTime.store(timestamp, std::memory_order_release);
    ++value.frames;
}

static void ufr_watch_drawable_presentation(id drawable, bool includeInternal = false)
{
    if ((g_probeInternal && !includeInternal) || ![drawable respondsToSelector:@selector(addPresentedHandler:)] ||
        ![drawable respondsToSelector:@selector(presentedTime)]) return;
    // Separate CAMetalLayers so a second window cannot inflate the frame rate.
    uintptr_t layer = 0;
    SEL layerSelector = sel_registerName("layer");
    if ([drawable respondsToSelector:layerSelector])
        layer = (uintptr_t)(__bridge void*)((id(*)(id, SEL))objc_msgSend)(drawable, layerSelector);
    [(id<MTLDrawable>)drawable addPresentedHandler:^(id<MTLDrawable> completed) {
        ufr_record_drawable_presentation(layer, completed.presentedTime);
    }];
}

static NSArray* ufr_drawable_presentation_status(void)
{
    std::map<uintptr_t, UFRDrawablePresentation> snapshot;
    { std::lock_guard<std::mutex> lock(ufr_drawable_presentation_mutex()); snapshot = ufr_drawable_presentations(); }
    NSMutableArray* result = [NSMutableArray array];
    for (auto& item : snapshot) {
        auto& value = item.second;
        double total = 0.0, p95 = 0.0;
        for (double interval : value.intervals) total += interval;
        if (!value.intervals.empty()) {
            std::sort(value.intervals.begin(), value.intervals.end());
            size_t index = (size_t)std::ceil(value.intervals.size() * 0.95) - 1;
            p95 = value.intervals[std::min(index, value.intervals.size() - 1)];
        }
        double mean = value.intervals.empty() ? 0.0 : total / value.intervals.size();
        [result addObject:@{@"measurement": @"MTLDrawable.presentedTime via addPresentedHandler",
            @"layerIdentity": [NSString stringWithFormat:@"0x%llx", (unsigned long long)item.first],
            @"callbacks": @(value.callbacks), @"presentedFrames": @(value.frames),
            @"skippedOrUnpresented": @(value.skipped), @"nonIncreasingTimestamps": @(value.nonIncreasing),
            @"lifetimeRateHz": @((value.last > value.first && value.frames > 1)
                ? (double)(value.frames - 1) / (value.last - value.first) : 0.0),
            @"recentRateHz": @(mean > 0.0 ? 1.0 / mean : 0.0),
            @"recentMeanIntervalMs": @(mean * 1000.0), @"recentP95IntervalMs": @(p95 * 1000.0),
            @"recentIntervalCount": @(value.intervals.size()), @"recentWindowSeconds": @(total),
            @"lifetimeWindowSeconds": @(value.last > value.first ? value.last - value.first : 0.0)}];
    }
    return result;
}

static UFRRenderPassAudit* ufr_render_pass_state(id encoder)
{
    NSValue* value = objc_getAssociatedObject(encoder, &g_ufr_render_pass_key);
    return value ? static_cast<UFRRenderPassAudit*>(value.pointerValue) : nullptr;
}

static char g_ufr_command_buffer_color_key;
static char g_ufr_command_buffer_lowres_color_key;

// Retain the latest substantial color target on the same command buffer as a
// later presentDrawable:.  This is observational by default; the optional
// geometry audit reads it only when UFR_METALFX_OUTPUT=1 is explicitly set.
static void ufr_render_record_command_buffer_color(id commandBuffer, id<MTLTexture> texture)
{
    if (!cfg_metalfx_output_audit() || !commandBuffer || !texture ||
        texture.width < 1024 || texture.height < 576) return;
    objc_setAssociatedObject(commandBuffer, &g_ufr_command_buffer_color_key,
                             texture, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    // Keep the largest scene-sized target separately.  A later drawable-sized
    // pass can be 3024x1890; it is not a valid 1920x1200 FX input, while an
    // earlier 1920x1200 attachment on the same command buffer may be.
    if (texture.width <= 2048 && texture.height <= 1536) {
        id<MTLTexture> previous = (id<MTLTexture>)objc_getAssociatedObject(
            commandBuffer, &g_ufr_command_buffer_lowres_color_key);
        uint64_t currentArea = (uint64_t)texture.width * (uint64_t)texture.height;
        uint64_t previousArea = previous
            ? (uint64_t)previous.width * (uint64_t)previous.height : 0;
        if (!previous || currentArea > previousArea)
            objc_setAssociatedObject(commandBuffer, &g_ufr_command_buffer_lowres_color_key,
                                     texture, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}

static id<MTLTexture> ufr_render_command_buffer_color(id commandBuffer)
{
    if (!commandBuffer) return nil;
    return (id<MTLTexture>)objc_getAssociatedObject(commandBuffer,
                                                     &g_ufr_command_buffer_color_key);
}

static id<MTLTexture> ufr_render_command_buffer_lowres_color(id commandBuffer)
{
    if (!commandBuffer) return nil;
    return (id<MTLTexture>)objc_getAssociatedObject(
        commandBuffer, &g_ufr_command_buffer_lowres_color_key);
}

static void ufr_render_record_descriptor_color(id commandBuffer,
                                               MTLRenderPassDescriptor* descriptor)
{
    if (!commandBuffer || !descriptor || (!cfg_mtl_audit() && !cfg_metalfx_output_audit())) return;
    for (NSUInteger i = 0; i < 8; ++i) {
        id<MTLTexture> texture = descriptor.colorAttachments[i].texture;
        if (texture) ufr_render_record_command_buffer_color(commandBuffer, texture);
    }
}

static const char* ufr_pixel_format_name(MTLPixelFormat format)
{
    switch (format) {
        case MTLPixelFormatBGRA8Unorm: return "BGRA8Unorm";
        case MTLPixelFormatBGRA8Unorm_sRGB: return "BGRA8Unorm_sRGB";
        case MTLPixelFormatRGBA8Unorm: return "RGBA8Unorm";
        case MTLPixelFormatRGBA8Unorm_sRGB: return "RGBA8Unorm_sRGB";
        case MTLPixelFormatRGBA16Float: return "RGBA16Float";
        case MTLPixelFormatR16Float: return "R16Float";
        case MTLPixelFormatR32Float: return "R32Float";
        case MTLPixelFormatDepth32Float: return "Depth32Float";
        case MTLPixelFormatDepth32Float_Stencil8: return "Depth32Float_Stencil8";
        case MTLPixelFormatDepth24Unorm_Stencil8: return "Depth24Unorm_Stencil8";
        case MTLPixelFormatStencil8: return "Stencil8";
        default: return "Other";
    }
}

static void ufr_render_record_shape(id<MTLTexture> texture, const char* attachment)
{
    if (!texture) return;
    const std::string key = std::string(attachment) + ":" +
        std::to_string(texture.width) + "x" + std::to_string(texture.height) +
        ":" + std::to_string(texture.sampleCount) + ":" +
        std::to_string((unsigned long)texture.pixelFormat) + ":" +
        ufr_pixel_format_name(texture.pixelFormat);
    std::lock_guard<std::mutex> lock(ufr_render_audit_mutex());
    auto& shapes = ufr_render_target_shapes();
    if (shapes.size() < 64 || shapes.count(key)) ++shapes[key];
}

struct UFRFastRenderDrawSlot {
    uintptr_t encoder = 0;
    uint64_t drawCalls = 0;
    uint64_t indexedDrawCalls = 0;
    uint64_t indirectDrawCalls = 0;
    uint64_t submittedVertices = 0;
    uint64_t submittedIndices = 0;
};
static thread_local UFRFastRenderDrawSlot g_ufr_fast_render_slots[4];
static thread_local uint32_t g_ufr_fast_render_next = 0;

static void ufr_render_pass_begin(id encoder, MTLRenderPassDescriptor* descriptor)
{
    if (!encoder || g_probeInternal || !cfg_mtl()) return;
    if (!cfg_mtl_audit()) {
        const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
        uint32_t target = 4;
        for (uint32_t i = 0; i < 4; ++i) {
            if (g_ufr_fast_render_slots[i].encoder == encPtr || g_ufr_fast_render_slots[i].encoder == 0) {
                target = i;
                break;
            }
        }
        if (target == 4) target = g_ufr_fast_render_next++ & 3u;
        g_ufr_fast_render_slots[target] = {encPtr, 0, 0, 0, 0, 0};
        return;
    }
    auto* state = new UFRRenderPassAudit;
    objc_setAssociatedObject(encoder, &g_ufr_render_pass_key,
                             [NSValue valueWithPointer:state], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    uint64_t colorAttachments = 0;
    if (descriptor) {
        for (NSUInteger i = 0; i < 8; ++i) {
            MTLRenderPassColorAttachmentDescriptor* color = descriptor.colorAttachments[i];
            id<MTLTexture> texture = color.texture;
            if (!texture) continue;
            ++colorAttachments;
            state->colorWidth = std::max<uint64_t>(state->colorWidth, texture.width);
            state->colorHeight = std::max<uint64_t>(state->colorHeight, texture.height);
            state->colorSamples = std::max<uint64_t>(state->colorSamples, texture.sampleCount);
            state->colorFormat = (uint64_t)texture.pixelFormat;
            ufr_render_record_shape(texture, "color");
        }
        MTLRenderPassDepthAttachmentDescriptor* depth = descriptor.depthAttachment;
        if (depth.texture) {
            state->depthPasses = 1;
            ufr_render_record_shape(depth.texture, "depth");
        }
        MTLRenderPassStencilAttachmentDescriptor* stencil = descriptor.stencilAttachment;
        if (stencil.texture) ufr_render_record_shape(stencil.texture, "stencil");
    }
    state->colorPasses = colorAttachments ? 1 : 0;
    g_ufr_render_pass_count.fetch_add(1, std::memory_order_relaxed);
    if (state->colorPasses) g_ufr_color_pass_count.fetch_add(1, std::memory_order_relaxed);
    if (state->depthPasses) g_ufr_depth_pass_count.fetch_add(1, std::memory_order_relaxed);
}

static bool ufr_render_pass_take_totals(id encoder, UFRRenderPassAudit& out)
{
    out = {};
    if (!encoder) return false;
    if (!cfg_mtl_audit()) {
        const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
        for (uint32_t i = 0; i < 4; ++i) {
            if (g_ufr_fast_render_slots[i].encoder == encPtr) {
                out.drawCalls = g_ufr_fast_render_slots[i].drawCalls;
                out.indexedDrawCalls = g_ufr_fast_render_slots[i].indexedDrawCalls;
                out.indirectDrawCalls = g_ufr_fast_render_slots[i].indirectDrawCalls;
                out.submittedVertices = g_ufr_fast_render_slots[i].submittedVertices;
                out.submittedIndices = g_ufr_fast_render_slots[i].submittedIndices;
                g_ufr_fast_render_slots[i].encoder = 0;
                return true;
            }
        }
        return false;
    }
    NSValue* value = objc_getAssociatedObject(encoder, &g_ufr_render_pass_key);
    if (!value) return false;
    auto* state = static_cast<UFRRenderPassAudit*>(value.pointerValue);
    if (!state) return false;
    out = *state;
    g_ufr_draw_calls.fetch_add(state->drawCalls, std::memory_order_relaxed);
    g_ufr_indexed_draw_calls.fetch_add(state->indexedDrawCalls, std::memory_order_relaxed);
    g_ufr_indirect_draw_calls.fetch_add(state->indirectDrawCalls, std::memory_order_relaxed);
    g_ufr_submitted_vertices.fetch_add(state->submittedVertices, std::memory_order_relaxed);
    g_ufr_submitted_indices.fetch_add(state->submittedIndices, std::memory_order_relaxed);
    objc_setAssociatedObject(encoder, &g_ufr_render_pass_key, nil, OBJC_ASSOCIATION_ASSIGN);
    delete state;
    return true;
}

static void ufr_render_draw(id encoder, uint64_t vertices, bool indexed, uint64_t indices, bool indirect)
{
    if (g_probeInternal || !encoder) return;
    if (UFRRTAudit::Enabled()) UFRRTAudit::NoteRenderDraw(encoder);
    if (!cfg_mtl_audit()) {
        const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
        for (uint32_t i = 0; i < 4; ++i) {
            if (g_ufr_fast_render_slots[i].encoder == encPtr) {
                if (indirect) ++g_ufr_fast_render_slots[i].indirectDrawCalls;
                else if (indexed) { ++g_ufr_fast_render_slots[i].indexedDrawCalls; g_ufr_fast_render_slots[i].submittedIndices += indices; }
                else { ++g_ufr_fast_render_slots[i].drawCalls; g_ufr_fast_render_slots[i].submittedVertices += vertices; }
                return;
            }
        }
        return;
    }
    auto* state = ufr_render_pass_state(encoder);
    if (!state) return;
    if (indirect) ++state->indirectDrawCalls;
    else if (indexed) { ++state->indexedDrawCalls; state->submittedIndices += indices; }
    else { ++state->drawCalls; state->submittedVertices += vertices; }
}

static void ufr_gpu_completion(id commandBuffer)
{
    if (!commandBuffer || !cfg_mtl() || !cfg_mtl_audit() ||
        ![commandBuffer respondsToSelector:@selector(addCompletedHandler:)]) return;
    static char completionKey;
    if (objc_getAssociatedObject(commandBuffer, &completionKey)) return;
    objc_setAssociatedObject(commandBuffer, &completionKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [(id<MTLCommandBuffer>)commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        g_ufr_completed_command_buffers.fetch_add(1, std::memory_order_relaxed);
        if (completed.status == MTLCommandBufferStatusError || completed.error)
            g_ufr_error_command_buffers.fetch_add(1, std::memory_order_relaxed);
        double start = completed.GPUStartTime;
        double end = completed.GPUEndTime;
        if (start > 0.0 && end >= start) {
            uint64_t duration = (uint64_t)((end - start) * 1000000000.0);
            g_ufr_gpu_duration_samples.fetch_add(1, std::memory_order_relaxed);
            g_ufr_gpu_duration_ns.fetch_add(duration, std::memory_order_relaxed);
            uint64_t previous = g_ufr_gpu_duration_max_ns.load(std::memory_order_relaxed);
            while (duration > previous && !g_ufr_gpu_duration_max_ns.compare_exchange_weak(
                       previous, duration, std::memory_order_relaxed)) {}
        }
    }];
}

static void ufr_render_audit_write_status(void)
{
    if (!cfg_mtl()) return;
    NSArray* shapes = @[];
    {
        std::lock_guard<std::mutex> lock(ufr_render_audit_mutex());
        NSMutableArray* values = [NSMutableArray array];
        for (const auto& item : ufr_render_target_shapes())
            [values addObject:@{ @"shape": [NSString stringWithUTF8String:item.first.c_str()],
                                 @"count": @(item.second) }];
        shapes = [values copy];
    }
    uint64_t samples = g_ufr_gpu_duration_samples.load(std::memory_order_relaxed);
    uint64_t total = g_ufr_gpu_duration_ns.load(std::memory_order_relaxed);
    NSMutableDictionary* status = [@{
        @"pid": @(getpid()),
        @"mtlAudit": @(cfg_mtl_audit()),
        @"mtlFastHooks": @(cfg_mtl_fast_hooks()),
        @"shaderTiming": UFRShaderTimingV1::Status(),
        @"shaderCache": ufr_shader_cache_status(),
        @"renderPasses": @(g_ufr_render_pass_count.load(std::memory_order_relaxed)),
        @"colorPasses": @(g_ufr_color_pass_count.load(std::memory_order_relaxed)),
        @"depthPasses": @(g_ufr_depth_pass_count.load(std::memory_order_relaxed)),
        @"drawCalls": @(g_ufr_draw_calls.load(std::memory_order_relaxed)),
        @"indexedDrawCalls": @(g_ufr_indexed_draw_calls.load(std::memory_order_relaxed)),
        @"indirectDrawCalls": @(g_ufr_indirect_draw_calls.load(std::memory_order_relaxed)),
        @"submittedVertices": @(g_ufr_submitted_vertices.load(std::memory_order_relaxed)),
        @"submittedIndices": @(g_ufr_submitted_indices.load(std::memory_order_relaxed)),
        @"completedCommandBuffers": @(g_ufr_completed_command_buffers.load(std::memory_order_relaxed)),
        @"errorCommandBuffers": @(g_ufr_error_command_buffers.load(std::memory_order_relaxed)),
        @"gpuDurationSamples": @(samples),
        @"gpuDurationTotalNs": @(total),
        @"gpuDurationMeanNs": @(samples ? total / samples : 0),
        @"gpuDurationMaxNs": @(g_ufr_gpu_duration_max_ns.load(std::memory_order_relaxed)),
        @"present": ufr_present_status(),
        @"displayPresentation": ufr_drawable_presentation_status(),
        @"renderTargetShapes": shapes,
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    } mutableCopy];
    // The continuous helper exposes only immutable CPU counters here. This
    // writer runs inside the diagnostics internal scope, without Metal work.
    NSDictionary* continuous = ufr_cpp_spatial_continuous_status();
    if (continuous) status[@"cppSpatialContinuous"] = continuous;
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-metal.status.json"];
    if (![data writeToFile:path options:NSDataWritingAtomic error:nullptr])
        ULog("[MTL] render audit status write failed");
}

static id ufr_snow_draw_encoder(id encoder)
{
    return g_probeInternal || ufr_runtime_stopping() ? nil : encoder;
}

static void hook_render_encoder_class(id object)
{
    if (ufr_runtime_stopping()) return;
    UFR_CLASS_ONCE(object, RenderRole);
    const bool fullProbe = cfg_mtl();
    const bool mtlAudit = cfg_mtl_audit();
    const bool rtAudit = UFRRTAudit::Enabled();
    const bool pcTexDraw = cfg_integer("UFR_PC_TEXTURE_DRAW_AUDIT", 0, 0, 1) != 0;
    ufr_swizzle(cls, "setVertexBuffer:offset:atIndex:", [=](IMP original, SEL sel) {
        UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(cls, original);
        return ^(id encoder, id buffer, NSUInteger offset, NSUInteger index) {
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (fullProbe) UFRGameFrameBridgeV1::Bind(encoder, buffer, offset, index);
#endif
            ((void(*)(id, SEL, id, NSUInteger, NSUInteger))original)(encoder, sel, buffer, offset, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::VertexBufferBound(encoder, (id<MTLBuffer>)buffer, offset, index);
        };
    });
    ufr_swizzle(cls, "setVertexBuffers:offsets:withRange:", [=](IMP original, SEL sel) {
        return ^(id encoder, const id __unsafe_unretained* buffers, const NSUInteger* offsets, NSRange range) {
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (fullProbe) UFRGameFrameBridgeV1::BindArray(encoder, buffers, offsets, range);
#endif
            ((void(*)(id, SEL, const id __unsafe_unretained*, const NSUInteger*, NSRange))original)(encoder, sel, buffers, offsets, range);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::VertexBuffersBound(
                    encoder, reinterpret_cast<const id<MTLBuffer> __unsafe_unretained*>(buffers), offsets, range);
        };
    });
    ufr_swizzle(cls, "setVertexBufferOffset:atIndex:", [](IMP original, SEL sel) {
        return ^(id encoder, NSUInteger offset, NSUInteger index) {
            ((void(*)(id, SEL, NSUInteger, NSUInteger))original)(encoder, sel, offset, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::VertexBufferOffsetChanged(encoder, offset, index);
        };
    });
    ufr_swizzle(cls, "setVertexBytes:length:atIndex:", [=](IMP original, SEL sel) {
        return ^(id encoder, const void* bytes, NSUInteger length, NSUInteger index) {
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (fullProbe) UFRGameFrameBridgeV1::Inline(encoder, bytes, length, index);
#endif
            ((void(*)(id, SEL, const void*, NSUInteger, NSUInteger))original)(encoder, sel, bytes, length, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::VertexBytesBound(encoder, index);
        };
    });
    if (fullProbe) {
#if defined(UFR_GAME_FG_BRIDGE_API)
        ufr_swizzle(cls, "setFragmentBuffer:offset:atIndex:", [](IMP original, SEL sel) {
            return ^(id encoder, id buffer, NSUInteger offset, NSUInteger index) {
                UFRGameFrameBridgeV1::Bind(encoder, buffer, offset, index);
                ((void(*)(id, SEL, id, NSUInteger, NSUInteger))original)(encoder, sel, buffer, offset, index);
            };
        });
        ufr_swizzle(cls, "setFragmentBuffers:offsets:withRange:", [](IMP original, SEL sel) {
            return ^(id encoder, const id __unsafe_unretained* buffers, const NSUInteger* offsets, NSRange range) {
                UFRGameFrameBridgeV1::BindArray(encoder, buffers, offsets, range);
                ((void(*)(id, SEL, const id __unsafe_unretained*, const NSUInteger*, NSRange))original)(encoder, sel, buffers, offsets, range);
            };
        });
        ufr_swizzle(cls, "setFragmentBytes:length:atIndex:", [](IMP original, SEL sel) {
            return ^(id encoder, const void* bytes, NSUInteger length, NSUInteger index) {
                UFRGameFrameBridgeV1::Inline(encoder, bytes, length, index);
                ((void(*)(id, SEL, const void*, NSUInteger, NSUInteger))original)(encoder, sel, bytes, length, index);
            };
        });
#endif
        if (mtlAudit || rtAudit) {
            ufr_bind_one(cls, "setVertexAccelerationStructure:atBufferIndex:", VertexASBind);
            ufr_bind_one(cls, "setFragmentAccelerationStructure:atBufferIndex:", FragmentASBind);
            ufr_bind_one(cls, "setVertexIntersectionFunctionTable:atBufferIndex:", RenderIFTBind);
            ufr_bind_one(cls, "setFragmentIntersectionFunctionTable:atBufferIndex:", RenderIFTBind);
            ufr_bind_one(cls, "setTileAccelerationStructure:atBufferIndex:", VertexASBind);
            ufr_bind_one(cls, "setTileIntersectionFunctionTable:atBufferIndex:", RenderIFTBind);
            ufr_bind_many(cls, "setVertexIntersectionFunctionTables:withBufferRange:", RenderIFTBind);
            ufr_bind_many(cls, "setFragmentIntersectionFunctionTables:withBufferRange:", RenderIFTBind);
            ufr_bind_many(cls, "setTileIntersectionFunctionTables:withBufferRange:", RenderIFTBind);
        }
    }
    ufr_swizzle(cls, "setRenderPipelineState:", [=](IMP original, SEL sel) {
        UFRCharacterSnowShadow::SetEncoderPipelineSetter(cls, original);
        return ^(id s, id pipeline) {
            if (fullProbe && mtlAudit) hook_pipeline_class(pipeline);
            ((void(*)(id, SEL, id))original)(s, sel, pipeline);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCharacterSnowShadow::PipelineBound(s, pipeline);
                UFRCPPTemporalTopologyProbe::NotePipeline(s, pipeline);
            }
            if (fullProbe) ufr_cpp_color_pipeline(s, pipeline);
        };
    });
    ufr_swizzle(cls, "setFragmentTexture:atIndex:", [=](IMP original, SEL sel) {
        UFRCharacterSnowShadow::SetEncoderSetter(cls, false, original);
        return ^(id s, id<MTLTexture> texture, NSUInteger index) {
            if (g_probeInternal || ufr_runtime_stopping()) {
                ((void(*)(id, SEL, id<MTLTexture>, NSUInteger))original)(s, sel, texture, index);
                return;
            }
            id<MTLTexture> selected = fullProbe ? ufr_cpp_spatial_fragment(s, texture, index) : texture;
            selected = UFRCPPTemporalGraft::FilterFragmentTexture(s, selected, index);
            ((void(*)(id, SEL, id<MTLTexture>, NSUInteger))original)(s, sel, selected, index);
            UFRCharacterSnowShadow::FragmentTextureBound(s, selected, index);
            UFRCPPTemporalTopologyProbe::NoteTexture(s, selected, index);
            if (fullProbe) {
                ufr_cpp_spatial_fragment_applied(s, selected, index);
                ufr_cpp_color_fragment(s, selected, index);
                UFRPCTextureDrawV1::Fragment(s, selected, index);
            }
        };
    });
    ufr_swizzle(cls, "setFragmentSamplerState:atIndex:", [=](IMP original, SEL sel) {
        UFRCharacterSnowShadow::SetEncoderSetter(cls, true, original);
        return ^(id s, id<MTLSamplerState> sampler, NSUInteger index) {
            ((void(*)(id, SEL, id<MTLSamplerState>, NSUInteger))original)(s, sel, sampler, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::FragmentSamplerBound(s, sampler, index);
        };
    });
    ufr_swizzle(cls, "setFragmentSamplerState:lodMinClamp:lodMaxClamp:atIndex:", [=](IMP original, SEL sel) {
        UFRCharacterSnowShadow::SetEncoderLODSamplerSetter(cls, original);
        return ^(id s, id<MTLSamplerState> sampler, float minClamp, float maxClamp, NSUInteger index) {
            ((void(*)(id, SEL, id<MTLSamplerState>, float, float, NSUInteger))original)(s, sel, sampler, minClamp, maxClamp, index);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::FragmentSamplerLODBound(s, sampler, minClamp, maxClamp, index);
        };
    });
    ufr_swizzle(cls, "setFragmentSamplerStates:withRange:", [](IMP original, SEL sel) {
        return ^(id s, const id<MTLSamplerState> __unsafe_unretained* samplers, NSRange range) {
            ((void(*)(id, SEL, const id<MTLSamplerState> __unsafe_unretained*, NSRange))original)(s, sel, samplers, range);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::FragmentSamplersBound(s, samplers, range);
        };
    });
    ufr_swizzle(cls,
        UFRCharacterSnowShadow::FragmentSamplerStatesLODSelector,
        [](IMP original, SEL sel) {
        return ^(id s, const id<MTLSamplerState> __unsafe_unretained* samplers, const float* minClamps, const float* maxClamps, NSRange range) {
            ((void(*)(id, SEL, const id<MTLSamplerState> __unsafe_unretained*, const float*, const float*, NSRange))original)(s, sel, samplers, minClamps, maxClamps, range);
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRCharacterSnowShadow::FragmentSamplersLODBound(s, samplers, minClamps, maxClamps, range);
        };
    });
    if (fullProbe && (mtlAudit || pcTexDraw)) {
        ufr_swizzle(cls, "setVertexTexture:atIndex:", [](IMP original, SEL sel) {
            return ^(id s, id<MTLTexture> texture, NSUInteger index) {
                ((void(*)(id, SEL, id<MTLTexture>, NSUInteger))original)(s, sel, texture, index);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Vertex(s,texture,index);
            };
        });
        ufr_swizzle(cls, "setVertexTextures:withRange:", [](IMP original, SEL sel) {
            return ^(id s, const id<MTLTexture> __unsafe_unretained* textures, NSRange range) {
                ((void(*)(id, SEL, const id<MTLTexture> __unsafe_unretained*, NSRange))original)(s,sel,textures,range);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Vertices(s,textures,range);
            };
        });
    }
    if (fullProbe && (mtlAudit || rtAudit || pcTexDraw)) {
        // Indirect-resource declarations are observations of possible access.
        // Keep their counters separate from explicit texture-bound draws.
        ufr_swizzle(cls, "useResource:usage:stages:", [](IMP original, SEL sel) {
            return ^(id s, id<MTLResource> resource, MTLResourceUsage usage, MTLRenderStages stages) {
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRRTAudit::NoteUseResource(s,resource,false);
                ((void(*)(id,SEL,id<MTLResource>,MTLResourceUsage,MTLRenderStages))original)(s,sel,resource,usage,stages);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Resource(s,resource,usage,stages);
            };
        });
        ufr_swizzle(cls, "useResources:count:usage:stages:", [](IMP original, SEL sel) {
            return ^(id s, const id<MTLResource> __unsafe_unretained* resources, NSUInteger count, MTLResourceUsage usage, MTLRenderStages stages) {
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRRTAudit::NoteUseResources(s,resources,count,false);
                ((void(*)(id,SEL,const id<MTLResource> __unsafe_unretained*,NSUInteger,MTLResourceUsage,MTLRenderStages))original)(s,sel,resources,count,usage,stages);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Resources(s,resources,count,usage,stages);
            };
        });
        ufr_swizzle(cls, "useResource:usage:", [](IMP original, SEL sel) {
            // Legacy forms carry no stage metadata. The nonzero mask below is an
            // eligibility value only; the observer reports no stage attribution.
            return ^(id s, id<MTLResource> resource, MTLResourceUsage usage) {
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRRTAudit::NoteUseResource(s,resource,false);
                ((void(*)(id,SEL,id<MTLResource>,MTLResourceUsage))original)(s,sel,resource,usage);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Resource(s,resource,usage,MTLRenderStageVertex|MTLRenderStageFragment);
            };
        });
        ufr_swizzle(cls, "useResources:count:usage:", [](IMP original, SEL sel) {
            return ^(id s, const id<MTLResource> __unsafe_unretained* resources, NSUInteger count, MTLResourceUsage usage) {
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRRTAudit::NoteUseResources(s,resources,count,false);
                ((void(*)(id,SEL,const id<MTLResource> __unsafe_unretained*,NSUInteger,MTLResourceUsage))original)(s,sel,resources,count,usage);
                if(!g_probeInternal&&!ufr_runtime_stopping())UFRPCTextureDrawV1::Resources(s,resources,count,usage,MTLRenderStageVertex|MTLRenderStageFragment);
            };
        });
    }
    ufr_swizzle(cls, "setFragmentTextures:withRange:", [=](IMP original, SEL sel) {
        return ^(id s, const id<MTLTexture> __unsafe_unretained* textures, NSRange range) {
            if (g_probeInternal || ufr_runtime_stopping()) {
                ((void(*)(id, SEL, const id<MTLTexture> __unsafe_unretained*, NSRange))original)(s, sel, textures, range);
                return;
            }
            id<MTLTexture> __unsafe_unretained scratch[8] = {};
            bool changed = fullProbe && ufr_cpp_spatial_fragments(s, textures, range, scratch, 8);
            const id<MTLTexture> __unsafe_unretained* selected = changed ? scratch : textures;
            id<MTLTexture> __unsafe_unretained graftScratch[16] = {};
            if (UFRCPPTemporalGraft::FilterFragmentTextures(s, selected, range, graftScratch, 16))
                selected = graftScratch;
            ((void(*)(id, SEL, const id<MTLTexture> __unsafe_unretained*, NSRange))original)(s, sel, selected, range);
            for (NSUInteger i = 0; selected && i < range.length; ++i)
                UFRCharacterSnowShadow::FragmentTextureBound(s, selected[i], range.location + i);
            UFRCPPTemporalTopologyProbe::NoteTextures(s, selected, range);
            if (fullProbe) {
                if (changed && range.location == 0 && range.length == 1)
                    ufr_cpp_spatial_fragment_applied(s, scratch[0], 0);
                ufr_cpp_color_fragments(s, selected, range);
                UFRPCTextureDrawV1::Fragments(s, selected, range);
            }
        };
    });
    if (fullProbe && (mtlAudit || rtAudit)) {
        for (const char* name : {"pushDebugGroup:", "insertDebugSignpost:"}) {
            const bool isGroup = (strcmp(name, "pushDebugGroup:") == 0);
            ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
                return ^(id s, NSString* text) {
                    ((void(*)(id, SEL, NSString*))original)(s, sel, text);
                    if (mtlAudit) ufr_cpp_color_note(s, text);
                    if (isGroup && !g_probeInternal && !ufr_runtime_stopping()) UFRRTAudit::NoteDebugGroup(s, text);
                };
            });
        }
    }
    ufr_swizzle(cls, "setViewport:", [](IMP original, SEL sel) {
        return ^(id s, MTLViewport vp) {
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRCPPTemporalGraft::Active())
                vp = UFRCPPTemporalGraft::FilterViewport(s, vp);
            ((void(*)(id, SEL, MTLViewport))original)(s, sel, vp);
        };
    });
    ufr_swizzle(cls, "setViewports:count:", [](IMP original, SEL sel) {
        return ^(id s, const MTLViewport* vps, NSUInteger count) {
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRCPPTemporalGraft::Active() && vps && count > 0 && count <= 8) {
                MTLViewport scaled[8];
                for (NSUInteger i = 0; i < count; ++i)
                    scaled[i] = UFRCPPTemporalGraft::FilterViewport(s, vps[i]);
                ((void(*)(id, SEL, const MTLViewport*, NSUInteger))original)(s, sel, scaled, count);
                return;
            }
            ((void(*)(id, SEL, const MTLViewport*, NSUInteger))original)(s, sel, vps, count);
        };
    });
    ufr_swizzle(cls, "setScissorRect:", [](IMP original, SEL sel) {
        return ^(id s, MTLScissorRect rect) {
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRCPPTemporalGraft::Active())
                rect = UFRCPPTemporalGraft::FilterScissor(s, rect);
            ((void(*)(id, SEL, MTLScissorRect))original)(s, sel, rect);
        };
    });
    ufr_swizzle(cls, "setScissorRects:count:", [](IMP original, SEL sel) {
        return ^(id s, const MTLScissorRect* rects, NSUInteger count) {
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRCPPTemporalGraft::Active() && rects && count > 0 && count <= 8) {
                MTLScissorRect scaled[8];
                for (NSUInteger i = 0; i < count; ++i)
                    scaled[i] = UFRCPPTemporalGraft::FilterScissor(s, rects[i]);
                ((void(*)(id, SEL, const MTLScissorRect*, NSUInteger))original)(s, sel, scaled, count);
                return;
            }
            ((void(*)(id, SEL, const MTLScissorRect*, NSUInteger))original)(s, sel, rects, count);
        };
    });
    ufr_swizzle(cls, "drawPrimitives:vertexStart:vertexCount:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger start, NSUInteger count) {
            if (!g_probeInternal && !ufr_runtime_stopping() &&
                UFRCPPTemporalGraft::ShouldSuppressDraw(s, start, count)) {
                return;
            }
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, count, false, 0, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger))original)(s, sel, type, start, count);
            if (fullProbe) ufr_cpp_color_draw_returned(s, count, false, 0, false, type, start, 1, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0);
        };
    });
    ufr_swizzle(cls, "drawPrimitives:vertexStart:vertexCount:instanceCount:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger start, NSUInteger count, NSUInteger instances) {
            if (!g_probeInternal && !ufr_runtime_stopping() && instances == 1 &&
                UFRCPPTemporalGraft::ShouldSuppressDraw(s, start, count)) {
                return;
            }
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, count * instances, false, 0, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger, NSUInteger))original)(s, sel, type, start, count, instances);
            if (fullProbe) ufr_cpp_color_draw_returned(s, count * instances, false, 0, false, type, start, instances, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0 && instances != 0);
        };
    });
    ufr_swizzle(cls, "drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger start, NSUInteger count, NSUInteger instances, NSUInteger base) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, count * instances, false, 0, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger, NSUInteger, NSUInteger))original)(s, sel, type, start, count, instances, base);
            if (fullProbe) ufr_cpp_color_draw_returned(s, count * instances, false, 0, false, type, start, instances, base);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0 && instances != 0);
        };
    });
    ufr_swizzle(cls, "drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger count, NSUInteger indexType, id buffer, NSUInteger offset) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, 0, true, count, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger, id, NSUInteger))original)(s, sel, type, count, indexType, buffer, offset);
            if (fullProbe) ufr_cpp_color_draw_returned(s, 0, true, count, false, type, 0, 1, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0);
        };
    });
    ufr_swizzle(cls, "drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger count, NSUInteger indexType, id buffer, NSUInteger offset, NSUInteger instances) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, 0, true, count * instances, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger, id, NSUInteger, NSUInteger))original)(s, sel, type, count, indexType, buffer, offset, instances);
            if (fullProbe) ufr_cpp_color_draw_returned(s, 0, true, count * instances, false, type, 0, instances, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0 && instances != 0);
        };
    });
    ufr_swizzle(cls, "drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger count, NSUInteger indexType, id buffer, NSUInteger offset, NSUInteger instances, NSInteger baseVertex, NSUInteger baseInstance) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, 0, true, count * instances, false);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, NSUInteger, id, NSUInteger, NSUInteger, NSInteger, NSUInteger))original)(s, sel, type, count, indexType, buffer, offset, instances, baseVertex, baseInstance);
            if (fullProbe) ufr_cpp_color_draw_returned(s, 0, true, count * instances, false, type, 0, instances, baseInstance);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::Draw(s, count != 0 && instances != 0);
        };
    });
    ufr_swizzle(cls, "drawPrimitives:indirectBuffer:indirectBufferOffset:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, id buffer, NSUInteger offset) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, 0, false, 0, true);
            ((void(*)(id, SEL, NSUInteger, id, NSUInteger))original)(s, sel, type, buffer, offset);
            if (fullProbe) ufr_cpp_color_draw_returned(s, 0, false, 0, true, type, 0, 0, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::DrawIndirect(s);
        };
    });
    ufr_swizzle(cls, "drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:", [=](IMP original, SEL sel) {
        return ^(id s, NSUInteger type, NSUInteger indexType, id indexBuffer, NSUInteger indexOffset, id indirectBuffer, NSUInteger indirectOffset) {
            UFRCharacterSnowShadow::DrawScope snowScope(ufr_snow_draw_encoder(s));
            if (fullProbe) ufr_render_draw(s, 0, true, 0, true);
            ((void(*)(id, SEL, NSUInteger, NSUInteger, id, NSUInteger, id, NSUInteger))original)(s, sel, type, indexType, indexBuffer, indexOffset, indirectBuffer, indirectOffset);
            if (fullProbe) ufr_cpp_color_draw_returned(s, 0, true, 0, true, type, 0, 0, 0);
            if (fullProbe && !g_probeInternal && !ufr_runtime_stopping()) UFRPCTextureDrawV1::DrawIndirect(s);
        };
    });
    ufr_swizzle(cls, "endEncoding", [=](IMP original, SEL sel) {
        return ^(id s) {
            if (!fullProbe || ufr_runtime_stopping()) {
                ((void(*)(id, SEL))original)(s, sel);
                UFRCharacterSnowShadow::EndEncoder(s);
                return;
            }
            UFRRenderPassAudit totals{};
            const bool counted = ufr_render_pass_take_totals(s, totals);
            ((void(*)(id, SEL))original)(s, sel);
            UFRCharacterSnowShadow::EndEncoder(s);
            if (counted) {
                ufr_cpp_color_draw_totals(s, totals.drawCalls, totals.indexedDrawCalls,
                                          totals.indirectDrawCalls, totals.submittedVertices,
                                          totals.submittedIndices);
                UFRCPPTemporalTopologyProbe::RenderEnd(s, totals.drawCalls, totals.indexedDrawCalls,
                                                       totals.submittedVertices, totals.submittedIndices);
                UFRCPPTemporalGraft::RenderEnd(s, totals.drawCalls, totals.indexedDrawCalls,
                                               totals.submittedVertices);
            } else {
                UFRCPPTemporalTopologyProbe::RenderEnd(s, 0, 0, 0, 0);
                UFRCPPTemporalGraft::RenderEnd(s, 0, 0, 0);
            }
            ufr_cpp_color_end(s);
            UFRPCTextureDrawV1::End(s);
            ufr_cpp_spatial_end(s, totals.drawCalls, totals.indexedDrawCalls,
                                totals.indirectDrawCalls, totals.submittedVertices,
                                totals.submittedIndices);
        };
    });
    ULog("[MTL] render encoder observed: %s", class_getName(cls));
}

static void hook_argument_encoder_class(id object)
{
    UFR_CLASS_ONCE(object, ArgumentRole);
    ufr_bind_one(cls, "setAccelerationStructure:atIndex:", ArgumentASBind);
    ufr_bind_one(cls, "setIntersectionFunctionTable:atIndex:", ArgumentIFTBind);
    ufr_bind_many(cls, "setIntersectionFunctionTables:withRange:", ArgumentIFTBind);
    ufr_new_number(cls, "newArgumentEncoderForBufferAtIndex:", UFRCountNone, hook_argument_encoder_class);
    ULog("[MTL] argument encoder observed: %s", class_getName(cls));
}

static void hook_pipeline_class(id object)
{
    if (!cfg_mtl() || !cfg_mtl_audit()) return;
    UFR_CLASS_ONCE(object, PipelineRole);
    ufr_new1(cls, "newIntersectionFunctionTableWithDescriptor:", IFTCreated);
    ufr_swizzle(cls, "newIntersectionFunctionTableWithDescriptor:stage:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, id, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, id d, NSUInteger stage) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, d, stage);
            ufr_created(IFTCreated, result, __builtin_return_address(0));
            return result;
        };
    });
}
static void hook_function_class(id object)
{
    if (!cfg_mtl() || (!cfg_mtl_audit() && !UFRRTAudit::Enabled())) return;
    UFR_CLASS_ONCE(object, FunctionRole);
    ufr_new_number(cls, "newArgumentEncoderWithBufferIndex:", UFRCountNone, hook_argument_encoder_class);
    ufr_swizzle(cls, "newArgumentEncoderWithBufferIndex:reflection:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger, id __autoreleasing*) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger index, id __autoreleasing* reflection) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, index, reflection);
            if (!g_probeInternal) hook_argument_encoder_class(result);
            return result;
        };
    });
}
static void hook_library_class(id object)
{
    UFR_CLASS_ONCE(object, LibraryRole);
    ufr_new1(cls, "newFunctionWithName:", UFRCountNone, hook_function_class);
    ufr_new_error(cls, "newFunctionWithDescriptor:error:", UFRCountNone, hook_function_class);
    ufr_new_two_error(cls, "newFunctionWithName:constantValues:error:", hook_function_class);
    ufr_async1(cls, "newFunctionWithDescriptor:completionHandler:", hook_function_class);
}

static void hook_compiler_class(id object)
{
    UFR_CLASS_ONCE(object, CompilerRole);
    const bool shaderServices = cfg_mtl() || ufr_shader_cache_requested() ||
        cfg_integer("UFR_SHADER_TIMING_ENABLE", 0, 0, 1);
    if (shaderServices)
        ufr_new_two_error(cls, "newComputePipelineStateWithDescriptor:compilerTaskOptions:error:", hook_pipeline_class);
    ufr_new_two_error(cls, "newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:", hook_pipeline_class);
    for (const char* name : {"newComputePipelineStateWithDescriptor:dynamicLinkingDescriptor:compilerTaskOptions:error:",
                            "newRenderPipelineStateWithDescriptor:dynamicLinkingDescriptor:compilerTaskOptions:error:"}) {
        if (!shaderServices && strstr(name, "newCompute")) continue;
        ufr_swizzle(cls, name, [](IMP original, SEL sel) {
            typedef id (*Create)(id, SEL, id, id, id, NSError* __autoreleasing*) __attribute__((ns_returns_retained));
            return ^id(id s, id descriptor, id linking, id options, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
                const char* timingInput = ufr_shader_timing_input_kind(sel);
                NSDictionary* snapshot = ufr_cpp_color_pipeline_factory_snapshot(descriptor, sel);
                uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, descriptor, false, true) : 0;
                id snowDescriptor = ufr_snow_pipeline_descriptor(descriptor, sel);
                id result = ((Create)original)(s, sel, descriptor, linking, options, error);
                UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), false);
                if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
                ufr_snow_compile_pipeline(result, snowDescriptor, sel,
                    [&](id shadow, NSError* __autoreleasing* shadowError) {
                        return ((Create)original)(s, sel, shadow, linking, options, shadowError);
                    });
                if (!g_probeInternal && !ufr_runtime_stopping() && result && strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRNativeRenderOpt::NoteComputePipelineCreated(result, descriptor);
                    UFRRTAudit::NoteComputePipelineCreated(result, descriptor);
                }
                if (!g_probeInternal && cfg_mtl_audit()) hook_pipeline_class(result);
                return result;
            };
        });
    }
}

static void hook_heap_class(id object)
{
    UFR_CLASS_ONCE(object, HeapRole);
    ufr_swizzle(cls, "newAccelerationStructureWithSize:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger size) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, size);
            ufr_created(HeapASSize, result, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::AS, 0, size);
            return result;
        };
    });
    ufr_swizzle(cls, "newAccelerationStructureWithDescriptor:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, id) __attribute__((ns_returns_retained));
        return ^id(id s, id descriptor) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, descriptor);
            ufr_created(HeapASDesc, result, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::AS, 0, 0);
            return result;
        };
    });
    ufr_swizzle(cls, "newAccelerationStructureWithSize:offset:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger size, NSUInteger offset) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, size, offset);
            ufr_created(HeapASOffset, result, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::AS, offset, size);
            return result;
        };
    });
    ufr_swizzle(cls, "newAccelerationStructureWithDescriptor:offset:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, id, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, id descriptor, NSUInteger offset) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, descriptor, offset);
            ufr_created(HeapASDescOffset, result, __builtin_return_address(0));
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::AS, offset, 0);
            return result;
        };
    });
    ufr_swizzle(cls, "newBufferWithLength:options:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger, MTLResourceOptions) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger length, MTLResourceOptions options) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, length, options);
            if (!g_probeInternal && !ufr_runtime_stopping() && result) {
                UFRCharacterSnowShadow::NoteBufferCreated(result);
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::Buffer, 0, length);
            }
            return result;
        };
    });
    ufr_swizzle(cls, "newBufferWithLength:options:offset:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger, MTLResourceOptions, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger length, MTLResourceOptions options, NSUInteger offset) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, length, options, offset);
            if (!g_probeInternal && !ufr_runtime_stopping() && result) {
                UFRCharacterSnowShadow::NoteBufferCreated(result);
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::Buffer, offset, length);
            }
            return result;
        };
    });
    ufr_swizzle(cls, "newTextureWithDescriptor:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, id) __attribute__((ns_returns_retained));
        return ^id(id s, id descriptor) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, descriptor);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::Texture, 0, 0);
            return result;
        };
    });
    ufr_swizzle(cls, "newTextureWithDescriptor:offset:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, id, NSUInteger) __attribute__((ns_returns_retained));
        return ^id(id s, id descriptor, NSUInteger offset) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, descriptor, offset);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRNativeRenderOpt::NoteHeapResourceAllocated(s, result, UFRNativeRenderOpt::HeapResKind::Texture, offset, 0);
            return result;
        };
    });
    ULog("[MTL] heap observed: %s", class_getName(cls));
}

static void hook_blit_encoder_class(id object)
{
    if (g_probeInternal || ufr_runtime_stopping() ||
        (!UFRCPPTemporalGraft::Configured() && !UFRNativeRenderOpt::TLASDiagEnabled() && !UFRRTAudit::Enabled())) return;
    UFR_CLASS_ONCE(object, BlitRole);
    if (UFRRTAudit::Enabled()) {
        ufr_swizzle(cls, "pushDebugGroup:", [](IMP original, SEL sel) {
            return ^(id s, NSString* text) {
                ((void(*)(id, SEL, NSString*))original)(s, sel, text);
                if (!g_probeInternal && !ufr_runtime_stopping()) UFRRTAudit::NoteDebugGroup(s, text);
            };
        });
    }
    ufr_swizzle(cls, "copyFromBuffer:sourceOffset:toBuffer:destinationOffset:size:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLBuffer> src, NSUInteger srcOff, id<MTLBuffer> dst, NSUInteger dstOff, NSUInteger sz) {
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRNativeRenderOpt::NoteBufferGpuTouched(dst);
            ((void(*)(id, SEL, id<MTLBuffer>, NSUInteger, id<MTLBuffer>, NSUInteger, NSUInteger))original)(
                s, sel, src, srcOff, dst, dstOff, sz);
        };
    });
    ufr_swizzle(cls, "fillBuffer:range:value:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLBuffer> buf, NSRange range, uint8_t value) {
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRNativeRenderOpt::NoteBufferGpuTouched(buf);
            ((void(*)(id, SEL, id<MTLBuffer>, NSRange, uint8_t))original)(s, sel, buf, range, value);
        };
    });
    ufr_swizzle(cls, "copyFromTexture:sourceSlice:sourceLevel:sourceOrigin:sourceSize:toTexture:destinationSlice:destinationLevel:destinationOrigin:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLTexture> src, NSUInteger srcSlice, NSUInteger srcLevel,
                 MTLOrigin srcOrigin, MTLSize srcSize,
                 id<MTLTexture> dst, NSUInteger dstSlice, NSUInteger dstLevel, MTLOrigin dstOrigin) {
            if (!g_probeInternal && !ufr_runtime_stopping())
                src = UFRCPPTemporalGraft::FilterBlitSourceTexture(s, src);
            ((void(*)(id, SEL, id<MTLTexture>, NSUInteger, NSUInteger, MTLOrigin, MTLSize,
                      id<MTLTexture>, NSUInteger, NSUInteger, MTLOrigin))original)(
                s, sel, src, srcSlice, srcLevel, srcOrigin, srcSize, dst, dstSlice, dstLevel, dstOrigin);
        };
    });
    ufr_swizzle(cls, "copyFromTexture:sourceSlice:sourceLevel:toTexture:destinationSlice:destinationLevel:sliceCount:levelCount:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLTexture> src, NSUInteger srcSlice, NSUInteger srcLevel,
                 id<MTLTexture> dst, NSUInteger dstSlice, NSUInteger dstLevel,
                 NSUInteger sliceCount, NSUInteger levelCount) {
            if (!g_probeInternal && !ufr_runtime_stopping())
                src = UFRCPPTemporalGraft::FilterBlitSourceTexture(s, src);
            ((void(*)(id, SEL, id<MTLTexture>, NSUInteger, NSUInteger,
                      id<MTLTexture>, NSUInteger, NSUInteger, NSUInteger, NSUInteger))original)(
                s, sel, src, srcSlice, srcLevel, dst, dstSlice, dstLevel, sliceCount, levelCount);
        };
    });
    ufr_swizzle(cls, "copyFromTexture:toTexture:", [](IMP original, SEL sel) {
        return ^(id s, id<MTLTexture> src, id<MTLTexture> dst) {
            if (!g_probeInternal && !ufr_runtime_stopping())
                src = UFRCPPTemporalGraft::FilterBlitSourceTexture(s, src);
            ((void(*)(id, SEL, id<MTLTexture>, id<MTLTexture>))original)(s, sel, src, dst);
        };
    });
    ULog("[MTL] blit encoder observed: %s", class_getName(cls));
}

static void hook_command_buffer_class(id object)
{
    if (ufr_runtime_stopping()) return;
    if (!cfg_mtl()) {
        UFR_CLASS_ONCE(object, BufferRole);
        ufr_factory1(cls, "renderCommandEncoderWithDescriptor:", UFRCountNone,
                     hook_render_encoder_class);
        ufr_swizzle(cls, "renderCommandEncoderWithDescriptor:options:", [](IMP original, SEL sel) {
            return ^id(id buffer, id descriptor, NSUInteger options) {
                id encoder = ((id(*)(id, SEL, id, NSUInteger))original)(buffer, sel, descriptor, options);
                if (!g_probeInternal && !ufr_runtime_stopping()) hook_render_encoder_class(encoder);
                return encoder;
            };
        });
        if (UFRCharacterSnowShadow::Active()) {
            ufr_factory0(cls, "computeCommandEncoder", UFRCountNone, [](id enc) {
                hook_compute_encoder_class(enc);
                ufr_cpp_spatial_hook_aux_encoder(enc);
            });
            ufr_factory1(cls, "computeCommandEncoderWithDescriptor:", UFRCountNone, [](id enc) {
                hook_compute_encoder_class(enc);
                ufr_cpp_spatial_hook_aux_encoder(enc);
            });
            ufr_swizzle(cls, "computeCommandEncoderWithDispatchType:", [](IMP original, SEL sel) {
                return ^id(id buffer, NSUInteger type) {
                    id encoder = ((id(*)(id, SEL, NSUInteger))original)(buffer, sel, type);
                    if (!g_probeInternal && !ufr_runtime_stopping() && encoder) {
                        hook_compute_encoder_class(encoder);
                        ufr_cpp_spatial_hook_aux_encoder(encoder);
                    }
                    return encoder;
                };
            });
        }
        return;
    }
    // Queue factory discover() runs for each real newly returned CB, even if
    // its concrete class was already swizzled. Unarmed observer is a no-op.
    ufr_cpp_color_created(object);
    if (!g_probeInternal && !ufr_runtime_stopping()) ufr_cpp_spatial_created(object);
    UFR_CLASS_ONCE(object, BufferRole);
    bool metal4 = ![object respondsToSelector:@selector(commit)];
    ufr_cpp_spatial_aux_factory0(cls, "accelerationStructureCommandEncoder", ASEncoder, hook_as_encoder_class);
    ufr_cpp_spatial_aux_factory1(cls, "accelerationStructureCommandEncoderWithDescriptor:", ASEncoder, hook_as_encoder_class);
    ufr_cpp_spatial_aux_factory0(cls, "computeCommandEncoder", metal4 ? ComputeEncoder4 : ComputeEncoder, hook_compute_encoder_class);
    ufr_cpp_spatial_aux_factory1(cls, "computeCommandEncoderWithDescriptor:", ComputeEncoder, hook_compute_encoder_class);
    ufr_swizzle(cls, "computeCommandEncoderWithDispatchType:", [](IMP original, SEL sel) {
        return ^id(id s, NSUInteger type) {
            id result = nil;
            UFRRTAudit::PendingPassSlot auditSlot;
            if (!g_probeInternal && !ufr_runtime_stopping() && UFRRTAudit::Enabled() &&
                [s respondsToSelector:@selector(computeCommandEncoderWithDescriptor:)]) {
                MTLComputePassDescriptor* d = UFRRTAudit::PrepareComputePassDescriptor(
                    s, nil, static_cast<MTLDispatchType>(type), auditSlot);
                if (auditSlot.sampleBuffer) {
                    UFRProbeScope internal;
                    result = [(id<MTLCommandBuffer>)s computeCommandEncoderWithDescriptor:d];
                }
            }
            if (!result) result = ((id(*)(id, SEL, NSUInteger))original)(s, sel, type);
            if (!g_probeInternal) {
                ufr_count(ComputeEncoder, __builtin_return_address(0)); hook_compute_encoder_class(result);
                ufr_cpp_spatial_hook_aux_encoder(result);
                if (!ufr_runtime_stopping()) {
                    ufr_cpp_color_aux_begin(s, result, false);
                    ufr_cpp_spatial_aux_begin(s, result);
                    UFRRTAudit::NoteEncoderCreated(s, result, 1, auditSlot);
                    UFRCPPTemporalTopologyProbe::ComputeBegin(s, result);
                    UFRCPPTemporalGraft::AuxBegin(s, result, true);
                }
            }
            return result;
        };
    });
    ufr_swizzle(cls, "renderCommandEncoderWithDescriptor:", [=](IMP original, SEL sel) {
        return ^id(id s, id descriptor) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                ufr_cpp_spatial_before_render(s, (MTLRenderPassDescriptor*)descriptor);
                UFRCPPTemporalGraft::BeforeFinalBridge(s, (MTLRenderPassDescriptor*)descriptor);
            }
#if defined(UFR_GAME_FG_BRIDGE_API)
            UFRGameFrameBridgeV1::Before(s, (MTLRenderPassDescriptor*)descriptor);
#endif
            id effectiveDescriptor = descriptor;
#if defined(UFR_CPP_UI_ALPHA_API)
            if (!g_probeInternal && !ufr_runtime_stopping() &&
                UFRUIRecordV1::uiState.load(std::memory_order_acquire) != 1 &&
                UFRUIRecordV1::uiState.load(std::memory_order_acquire) != 2)
                effectiveDescriptor = UFRUIAlphaV1::BeforeRender(s, (MTLRenderPassDescriptor*)descriptor);
#endif
            if (!g_probeInternal && !ufr_runtime_stopping())
                effectiveDescriptor = UFRCPPTemporalGraft::BeforeRender(s, (MTLRenderPassDescriptor*)effectiveDescriptor);
            UFRRTAudit::PendingPassSlot renderAuditSlot;
            if (!g_probeInternal && !ufr_runtime_stopping() && !metal4 && UFRRTAudit::Enabled()) {
                effectiveDescriptor = UFRRTAudit::PrepareRenderPassDescriptor(
                    s, (MTLRenderPassDescriptor*)effectiveDescriptor, renderAuditSlot);
            }
            id result = ((id(*)(id, SEL, id))original)(s, sel, effectiveDescriptor);
            if (!g_probeInternal) {
                ufr_count(metal4 ? RenderEncoder4 : RenderEncoder, __builtin_return_address(0));
                hook_render_encoder_class(result);
                UFRCharacterSnowShadow::BeginEncoder(result);
                ufr_render_pass_begin(result, (MTLRenderPassDescriptor*)descriptor);
                UFRPCTextureDrawV1::Begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                ufr_render_record_descriptor_color(s, (MTLRenderPassDescriptor*)descriptor);
                ufr_cpp_color_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                if (!ufr_runtime_stopping()) {
                    UFRUIRecordV1::ufr_ui_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    ufr_cpp_spatial_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    UFRRTAudit::NoteEncoderCreated(s, result, 2, renderAuditSlot, (MTLRenderPassDescriptor*)descriptor);
                    UFRCPPTemporalTopologyProbe::RenderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    UFRCPPTemporalGraft::RenderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
#if defined(UFR_GAME_FG_BRIDGE_API)
                    UFRGameFrameBridgeV1::EncoderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
#endif
                }
            }
#if defined(UFR_CPP_UI_ALPHA_API)
            // Keep the genuine descriptor in Spatial's pointer identity checks.
            // Alpha Wrap must observe the completed Spatial_begin association.
            if (!g_probeInternal)
                result = UFRUIAlphaV1::Wrap(s, result, (MTLRenderPassDescriptor*)descriptor);
#endif
            if (!g_probeInternal && !ufr_runtime_stopping()) return UFRUIRecordV1::UIWrap(result);
            return result;
        };
    });
    ufr_swizzle(cls, "renderCommandEncoderWithDescriptor:options:", [](IMP original, SEL sel) {
        return ^id(id s, id descriptor, NSUInteger options) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                ufr_cpp_spatial_before_render(s, (MTLRenderPassDescriptor*)descriptor);
                UFRCPPTemporalGraft::BeforeFinalBridge(s, (MTLRenderPassDescriptor*)descriptor);
            }
#if defined(UFR_GAME_FG_BRIDGE_API)
            UFRGameFrameBridgeV1::Before(s, (MTLRenderPassDescriptor*)descriptor);
#endif
            id effectiveDescriptor = descriptor;
#if defined(UFR_CPP_UI_ALPHA_API)
            if (!g_probeInternal && !ufr_runtime_stopping() &&
                UFRUIRecordV1::uiState.load(std::memory_order_acquire) != 1 &&
                UFRUIRecordV1::uiState.load(std::memory_order_acquire) != 2)
                effectiveDescriptor = UFRUIAlphaV1::BeforeRender(s, (MTLRenderPassDescriptor*)descriptor);
#endif
            if (!g_probeInternal && !ufr_runtime_stopping())
                effectiveDescriptor = UFRCPPTemporalGraft::BeforeRender(s, (MTLRenderPassDescriptor*)effectiveDescriptor);
            id result = ((id(*)(id, SEL, id, NSUInteger))original)(s, sel, effectiveDescriptor, options);
            if (!g_probeInternal) {
                ufr_count(RenderEncoder4, __builtin_return_address(0));
                hook_render_encoder_class(result);
                UFRCharacterSnowShadow::BeginEncoder(result);
                ufr_render_pass_begin(result, (MTLRenderPassDescriptor*)descriptor);
                UFRPCTextureDrawV1::Begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                ufr_render_record_descriptor_color(s, (MTLRenderPassDescriptor*)descriptor);
                ufr_cpp_color_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                if (!ufr_runtime_stopping()) {
                    UFRUIRecordV1::ufr_ui_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    ufr_cpp_spatial_begin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    UFRRTAudit::NoteEncoderCreated(s, result, 2);
                    UFRCPPTemporalTopologyProbe::RenderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
                    UFRCPPTemporalGraft::RenderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
#if defined(UFR_GAME_FG_BRIDGE_API)
                    UFRGameFrameBridgeV1::EncoderBegin(s, result, (MTLRenderPassDescriptor*)descriptor);
#endif
                }
            }
#if defined(UFR_CPP_UI_ALPHA_API)
            if (!g_probeInternal)
                result = UFRUIAlphaV1::Wrap(s, result, (MTLRenderPassDescriptor*)descriptor);
#endif
            if (!g_probeInternal && !ufr_runtime_stopping()) return UFRUIRecordV1::UIWrap(result);
            return result;
        };
    });
    ufr_cpp_spatial_aux_factory0(cls, "blitCommandEncoder", BlitEncoder, hook_blit_encoder_class);
    ufr_cpp_spatial_aux_factory1(cls, "blitCommandEncoderWithDescriptor:", BlitEncoder, hook_blit_encoder_class);
    ufr_cpp_spatial_aux_factory0(cls, "resourceStateCommandEncoder", UFRCountNone);
    ufr_cpp_spatial_aux_factory1(cls, "resourceStateCommandEncoderWithDescriptor:", UFRCountNone);
    ufr_cpp_spatial_aux_factory1(cls, "parallelRenderCommandEncoderWithDescriptor:", UFRCountNone);
    ufr_swizzle(cls, "commit", [](IMP original, SEL sel) {
        return ^(id s) {
            ufr_count(Commit3, __builtin_return_address(0));
            ufr_gpu_completion(s);
            ufr_cpp_color_commit(s);
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                UFRCPPTemporalTopologyProbe::Commit(s);
                UFRCPPTemporalGraft::Commit(s);
                ufr_pc_texture_commit(s);
                UFRPCTextureDrawV1::Commit(s);
                ufr_cpp_native_evidence_commit(s);
                // The evidence getter requires a closed, still-uncommitted
                // Spatial frame; queue readback before sealing that state.
                ufr_cpp_spatial_evidence_commit(s);
                ufr_cpp_spatial_commit(s);
                UFRRTAudit::NoteCommit(s);
                UFRNativeRenderOpt::NoteCBCommitted(s);
            }
            ((void(*)(id, SEL))original)(s, sel);
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (!g_probeInternal && !ufr_runtime_stopping()) UFRGameFrameBridgeV1::Commit(s);
#endif
        };
    });
    ufr_swizzle(cls, "presentDrawable:", [](IMP original, SEL sel) {
        return ^(id s, id drawable) {
            if (!g_probeInternal && !ufr_runtime_stopping()) UFRNativeRenderOpt::NotePresent();
#if defined(UFR_GAME_FG_BRIDGE_API)
            if (UFRGameFrameBridgeV1::Present(s,drawable,0,0))return;
#endif
            ufr_record_present();
            ufr_watch_drawable_presentation(drawable);
            double pacedTarget = 0.0;
            IMP atTimeIMP = g_ufrOriginalPresentAtTimeIMP.load(std::memory_order_acquire);
            const int pacedFps = g_ufrDirectPacedTargetFPS.load(std::memory_order_acquire);
            if (!g_probeInternal && !ufr_runtime_stopping() && pacedFps > 0 && atTimeIMP) {
                const int maxHz = g_ufrDirectScreenMaxHz.load(std::memory_order_acquire);
                const double lastPres = g_ufrLastDirectPresentedTime.load(std::memory_order_acquire);
                std::lock_guard<std::mutex> pLock(ufr_direct_pacer_mutex());
                pacedTarget = ufr_direct_pacer().nextTarget(CACurrentMediaTime(), pacedFps, maxHz, lastPres);
            }
            if (!g_probeInternal && !ufr_runtime_stopping())
                UFRPipelineTimeline::NoteDirectPresent((id<MTLCommandBuffer>)s, (id<MTLDrawable>)drawable, pacedTarget);
            if (cfg_metalfx_output_audit() && [drawable respondsToSelector:@selector(texture)])
                ufr_metalfx_audit_output_geometry(
                    s, ufr_render_command_buffer_lowres_color(s)
                        ?: ufr_render_command_buffer_color(s),
                    ((id<MTLTexture>(*)(id, SEL))objc_msgSend)(drawable, @selector(texture)));
            if (pacedTarget > 0.0 && atTimeIMP) {
                ((void(*)(id, SEL, id, double))atTimeIMP)(s, @selector(presentDrawable:atTime:), drawable, pacedTarget);
            } else {
                ((void(*)(id, SEL, id))original)(s, sel, drawable);
            }
        };
    });
    for (const char* name : {"presentDrawable:atTime:",
                             "presentDrawable:afterMinimumDuration:"}) {
        ufr_swizzle(cls, name, [=](IMP original, SEL sel) {
            if (sel == @selector(presentDrawable:atTime:)) {
                g_ufrOriginalPresentAtTimeIMP.store(original, std::memory_order_release);
            }
#if defined(UFR_GAME_FG_BRIDGE_API)
            if(sel==@selector(presentDrawable:atTime:)) {
                UFRGameFrameBridgeV1::RegisterPresent(cls,^(id<MTLCommandBuffer> cb,id<CAMetalDrawable> drawable,double time) {
                    ufr_record_present(true);ufr_watch_drawable_presentation(drawable,true);
                    UFRProbeScope internal;
                    ((void(*)(id,SEL,id,double))original)(cb,sel,drawable,time);
                });
            }
#endif
            return ^(id s, id drawable, double value) {
                if (!g_probeInternal && !ufr_runtime_stopping()) UFRNativeRenderOpt::NotePresent();
#if defined(UFR_GAME_FG_BRIDGE_API)
                if (UFRGameFrameBridgeV1::Present(s,drawable,sel==@selector(presentDrawable:atTime:)?1:2,value))return;
#endif
                ufr_record_present();
                ufr_watch_drawable_presentation(drawable);
                if (!g_probeInternal && !ufr_runtime_stopping())
                    UFRPipelineTimeline::NoteDirectPresent((id<MTLCommandBuffer>)s, (id<MTLDrawable>)drawable,
                                                           sel == @selector(presentDrawable:atTime:) ? value : 0.0);
                if (cfg_metalfx_output_audit() && [drawable respondsToSelector:@selector(texture)])
                    ufr_metalfx_audit_output_geometry(
                        s, ufr_render_command_buffer_lowres_color(s)
                            ?: ufr_render_command_buffer_color(s),
                        ((id<MTLTexture>(*)(id, SEL))objc_msgSend)(drawable, @selector(texture)));
                ((void(*)(id, SEL, id, double))original)(s, sel, drawable, value);
            };
        });
    }
    ULog("[MTL] command buffer observed: %s (Metal%s)", class_getName(cls), metal4 ? "4" : "3");
}

static void hook_queue_class(id object)
{
    if (ufr_runtime_stopping()) return;
    UFR_CLASS_ONCE(object, QueueRole);
    // The two selectors capture independent IMPs, so a non-retained-reference branch is not skipped by the first hook.
    const bool fullProbe = cfg_mtl();
    const bool mtlAudit = cfg_mtl_audit();
    ufr_factory0(cls, "commandBuffer", fullProbe ? CommandBuffer : UFRCountNone, hook_command_buffer_class);
    ufr_factory0(cls, "commandBufferWithUnretainedReferences",
                 fullProbe ? UnretainedCommandBuffer : UFRCountNone, hook_command_buffer_class);
    ufr_factory1(cls, "commandBufferWithDescriptor:",
                 fullProbe ? DescriptorCommandBuffer : UFRCountNone, hook_command_buffer_class);
    if (!fullProbe || !mtlAudit) return;
    ufr_swizzle(cls, "commit:count:", [](IMP original, SEL sel) {
        return ^(id s, const id __unsafe_unretained* buffers, NSUInteger count) {
            ufr_count(Commit4, __builtin_return_address(0));
            for (NSUInteger i = 0; buffers && i < count; ++i) ufr_gpu_completion(buffers[i]);
            ((void(*)(id, SEL, const id __unsafe_unretained*, NSUInteger))original)(s, sel, buffers, count);
        };
    });
    ufr_swizzle(cls, "commit:count:options:", [](IMP original, SEL sel) {
        return ^(id s, const id __unsafe_unretained* buffers, NSUInteger count, id options) {
            ufr_count(Commit4, __builtin_return_address(0));
            for (NSUInteger i = 0; buffers && i < count; ++i) ufr_gpu_completion(buffers[i]);
            ((void(*)(id, SEL, const id __unsafe_unretained*, NSUInteger, id))original)(s, sel, buffers, count, options);
        };
    });
    ULog("[MTL] command queue observed: %s", class_getName(cls));
}

static void hook_argument_table_class(id object)
{
    if (@available(macOS 26.0, iOS 26.0, macCatalyst 26.0, *)) {
    UFR_CLASS_ONCE(object, TableRole);
    ufr_swizzle(cls, "setResource:atBufferIndex:", [](IMP original, SEL sel) {
        return ^(id s, MTLResourceID resource, NSUInteger index) {
            if (!g_probeInternal && resource._impl) {
                ufr_count(TableResourceBind);
                bool known = false, intersection = false;
                {
                    std::lock_guard<std::mutex> lock(ufr_resource_mutex());
                    auto& resources = ufr_resources();
                    auto found = resources.find(resource._impl);
                    if (found != resources.end()) {
                        if (found->second.object) { known = true; intersection = found->second.intersectionTable; }
                        else resources.erase(found); // Do not treat a released AS resource ID as RT.
                    }
                }
                if (known) ufr_count(intersection ? TableIFTBind : TableASBind, __builtin_return_address(0));
            }
            ((void(*)(id, SEL, MTLResourceID, NSUInteger))original)(s, sel, resource, index);
        };
    });
    ULog("[MTL] Metal4 argument table observed: %s", class_getName(cls));
    }
}

struct UFRFamilyStat { uint64_t calls = 0; BOOL first = NO; };
static std::map<NSInteger, UFRFamilyStat>& ufr_families()
{ static auto* r = new std::map<NSInteger, UFRFamilyStat>; return *r; }
static std::mutex& ufr_family_mutex() { static auto* m = new std::mutex; return *m; }

static bool ufr_character_snow_metal_requested()
{
    return !cfg_observe() && cfg_integer("UFR_CHAR_SNOW_SHADER", 1, 0, 1);
}

static bool ufr_metal_rt_support_requested()
{
    return cfg_mtl() || cfg_rt_msl() || ufr_character_snow_metal_requested() ||
        ufr_shader_cache_requested() || cfg_integer("UFR_SHADER_TIMING_ENABLE", 0, 0, 1);
}

static void ufr_install_shader_factories(Class cls, bool snowOnly = false)
{
    if (snowOnly) {
        ufr_library_data(cls, hook_library_class);
        ufr_library_source(cls, hook_library_class);
        ufr_library_source_async(cls, hook_library_class);
        ufr_new_error(cls, "newComputePipelineStateWithFunction:error:", UFRCountNone, nullptr);
        ufr_new_error(cls, "newComputePipelineStateWithDescriptor:error:", UFRCountNone, nullptr);
        ufr_new_error(cls, "newRenderPipelineStateWithDescriptor:error:", UFRCountNone, nullptr);
        ufr_new_error(cls, "newCompilerWithDescriptor:error:", UFRCountNone, hook_compiler_class);
        ufr_async1(cls, "newComputePipelineStateWithFunction:completionHandler:", nullptr);
        ufr_async1(cls, "newRenderPipelineStateWithDescriptor:completionHandler:", nullptr);
        ufr_async_options(cls, "newComputePipelineStateWithFunction:options:completionHandler:", nullptr);
        ufr_async_options(cls, "newComputePipelineStateWithDescriptor:options:completionHandler:", nullptr);
        ufr_async_options(cls, "newRenderPipelineStateWithDescriptor:options:completionHandler:", nullptr);
    } else {
        ufr_new0(cls, "newDefaultLibrary", UFRCountNone, hook_library_class);
        ufr_new_error(cls, "newDefaultLibraryWithBundle:error:", UFRCountNone, hook_library_class);
        ufr_library_data(cls, hook_library_class);
        ufr_new_error(cls, "newLibraryWithURL:error:", UFRCountNone, hook_library_class);
        ufr_library_source(cls, hook_library_class);
        ufr_library_source_async(cls, hook_library_class);
        ufr_new_error(cls, "newComputePipelineStateWithFunction:error:", UFRCountNone, hook_pipeline_class);
        ufr_new_error(cls, "newComputePipelineStateWithDescriptor:error:", UFRCountNone, hook_pipeline_class);
        ufr_new_error(cls, "newRenderPipelineStateWithDescriptor:error:", UFRCountNone, hook_pipeline_class);
        ufr_new_error(cls, "newCompilerWithDescriptor:error:", UFRCountNone, hook_compiler_class);
        ufr_async1(cls, "newComputePipelineStateWithFunction:completionHandler:", hook_pipeline_class);
        ufr_async1(cls, "newRenderPipelineStateWithDescriptor:completionHandler:", hook_pipeline_class);
        for (const char* name : {"newComputePipelineStateWithFunction:options:completionHandler:",
                                "newComputePipelineStateWithDescriptor:options:completionHandler:",
                                "newRenderPipelineStateWithDescriptor:options:completionHandler:",
                                "newRenderPipelineStateWithMeshDescriptor:options:completionHandler:",
                                "newRenderPipelineStateWithTileDescriptor:options:completionHandler:"})
            ufr_async_options(cls, name, hook_pipeline_class);
    }
    for (const char* name : {"newComputePipelineStateWithFunction:options:reflection:error:",
                            "newComputePipelineStateWithDescriptor:options:reflection:error:",
                            "newRenderPipelineStateWithDescriptor:options:reflection:error:",
                            "newRenderPipelineStateWithMeshDescriptor:options:reflection:error:",
                            "newRenderPipelineStateWithTileDescriptor:options:reflection:error:"}) {
        if (snowOnly &&
            strcmp(name, "newRenderPipelineStateWithDescriptor:options:reflection:error:") &&
            strcmp(name, "newComputePipelineStateWithFunction:options:reflection:error:") &&
            strcmp(name, "newComputePipelineStateWithDescriptor:options:reflection:error:")) continue;
        ufr_swizzle(cls, name, [](IMP original, SEL sel) {
            typedef id (*Create)(id, SEL, id, NSUInteger, id __autoreleasing*, NSError* __autoreleasing*) __attribute__((ns_returns_retained));
            return ^id(id s, id d, NSUInteger options, id __autoreleasing* reflection, NSError* __autoreleasing* error) __attribute__((ns_returns_retained)) {
                const char* timingInput = ufr_shader_timing_input_kind(sel);
                auto cached = ufr_shader_cache_prepare(s, sel, d);
                NSDictionary* snapshot = ufr_cpp_color_pipeline_factory_snapshot(d, sel);
                id uiAlphaSnapshot = UFRUIAlphaV1::SnapshotPipeline((MTLRenderPipelineDescriptor*)d);
                uint64_t timingToken = timingInput ? UFRShaderTimingV1::Begin(sel, timingInput, cached.submitted, false, true) : 0;
                id snowDescriptor = ufr_snow_pipeline_descriptor(d, sel);
                id result = ((Create)original)(s, sel, cached.submitted, options, reflection, error);
                UFRShaderTimingV1::SyncEnd(timingToken, result != nil, result ? nil : (error ? *error : nil), reflection && *reflection);
                ufr_shader_cache_complete(cached, result);
                if (snapshot) ufr_cpp_color_pipeline_identity_created(result, snapshot);
                if (uiAlphaSnapshot && result) UFRUIAlphaV1::PipelineCreated(result, uiAlphaSnapshot);
                ufr_snow_compile_pipeline(result, snowDescriptor, sel,
                    [&](id shadow, NSError* __autoreleasing* shadowError) {
                        return ((Create)original)(s, sel, shadow,
                            options & ~MTLPipelineOptionFailOnBinaryArchiveMiss, nullptr, shadowError);
                    });
                if (!g_probeInternal && !ufr_runtime_stopping() && result && strstr(sel_getName(sel), "newComputePipelineState")) {
                    UFRCharacterSnowShadow::NoteComputePipeline(result, d);
                    UFRNativeRenderOpt::NoteComputePipelineCreated(result, d);
                    UFRRTAudit::NoteComputePipelineCreated(result, d);
                }
                if (!g_probeInternal && cfg_mtl_audit()) hook_pipeline_class(result);
                return result;
            };
        });
    }
}

static void ufr_install_buffer_tracking(Class cls)
{
    ufr_swizzle(cls, "newBufferWithLength:options:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, NSUInteger, MTLResourceOptions) __attribute__((ns_returns_retained));
        return ^id(id s, NSUInteger length, MTLResourceOptions options) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, length, options);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRCharacterSnowShadow::NoteBufferCreated(result);
            return result;
        };
    });
    ufr_swizzle(cls, "newBufferWithBytes:length:options:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, const void*, NSUInteger, MTLResourceOptions) __attribute__((ns_returns_retained));
        return ^id(id s, const void* bytes, NSUInteger length, MTLResourceOptions options) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, bytes, length, options);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRCharacterSnowShadow::NoteBufferCreated(result);
            return result;
        };
    });
    ufr_swizzle(cls, "newBufferWithBytesNoCopy:length:options:deallocator:", [](IMP original, SEL sel) {
        typedef id (*Create)(id, SEL, void*, NSUInteger, MTLResourceOptions, void (^)(void*, NSUInteger)) __attribute__((ns_returns_retained));
        return ^id(id s, void* bytes, NSUInteger length, MTLResourceOptions options, void (^deallocator)(void*, NSUInteger)) __attribute__((ns_returns_retained)) {
            id result = ((Create)original)(s, sel, bytes, length, options, deallocator);
            if (!g_probeInternal && !ufr_runtime_stopping() && result)
                UFRCharacterSnowShadow::NoteBufferCreated(result);
            return result;
        };
    });
}

static void ufr_install_render_discovery(Class cls)
{
    ufr_install_buffer_tracking(cls);
    ufr_new1(cls, "newHeapWithDescriptor:", UFRCountNone, hook_heap_class);
    ufr_new0(cls, "newCommandQueue", UFRCountNone, hook_queue_class);
    ufr_new_number(cls, "newCommandQueueWithMaxCommandBufferCount:", UFRCountNone, hook_queue_class);
    ufr_new1(cls, "newCommandQueueWithDescriptor:", UFRCountNone, hook_queue_class);
    ufr_new0(cls, "newMTL4CommandQueue", cfg_mtl() ? Queue4 : UFRCountNone, hook_queue_class);
    ufr_new_error(cls, "newMTL4CommandQueueWithDescriptor:error:",
                  cfg_mtl() ? Queue4 : UFRCountNone, hook_queue_class);
    ufr_new0(cls, "newCommandBuffer", cfg_mtl() ? CommandBuffer4 : UFRCountNone,
             hook_command_buffer_class);
}

static void hook_device_class(id object)
{
    UFR_CLASS_ONCE(object, DeviceRole);
    const bool mtlAudit = cfg_mtl_audit();
    const bool rtAudit = UFRRTAudit::Enabled();
    if (mtlAudit) {
        ufr_swizzle(cls, "supportsFamily:", [](IMP original, SEL sel) {
            return ^BOOL(id s, MTLGPUFamily family) {
                BOOL result = ((BOOL(*)(id, SEL, MTLGPUFamily))original)(s, sel, family);
                if (!g_probeInternal) {
                    uint64_t previous = 0;
                    {
                        std::lock_guard<std::mutex> lock(ufr_family_mutex());
                        auto& stat = ufr_families()[(NSInteger)family];
                        previous = stat.calls++;
                        if (!previous) stat.first = result;
                    }
                    if (!previous) {
                        char event[100]; snprintf(event, sizeof(event), "supportsFamily(%ld)=%s", (long)family, result ? "YES" : "NO");
                        ufr_log_site(event, __builtin_return_address(0));
                    }
                }
                return result;
            };
        });
        ufr_swizzle(cls, "name", [](IMP original, SEL sel) {
            return ^id(id s) {
                id result = ((id(*)(id, SEL))original)(s, sel);
                ufr_count(DeviceName, __builtin_return_address(0));
                return result;
            };
        });
        ufr_swizzle(cls, "supportsRaytracing", [](IMP original, SEL sel) {
            return ^BOOL(id s) {
                BOOL result = ((BOOL(*)(id, SEL))original)(s, sel);
                ufr_count(SupportsRT, __builtin_return_address(0));
                return result;
            };
        });
        ufr_new_number(cls, "newAccelerationStructureWithSize:", DevASSize);
        ufr_new1(cls, "newAccelerationStructureWithDescriptor:", DevASDesc);
    }
    ufr_swizzle(cls, "accelerationStructureSizesWithDescriptor:", [](IMP original, SEL sel) {
        typedef MTLAccelerationStructureSizes (*SizesFn)(id, SEL, id);
        return ^MTLAccelerationStructureSizes(id s, id descriptor) {
            if (!g_probeInternal && !ufr_runtime_stopping()) {
                return UFRNativeRenderOpt::AdjustASSizes(s, descriptor, [&](id d) {
                    return ((SizesFn)original)(s, sel, d);
                });
            }
            return ((SizesFn)original)(s, sel, descriptor);
        };
    });
    ufr_new1(cls, "newHeapWithDescriptor:", UFRCountNone, hook_heap_class);
    ufr_install_render_discovery(cls);
    if (mtlAudit || rtAudit) {
        ufr_new_error(cls, "newArgumentTableWithDescriptor:error:", Table4, hook_argument_table_class);
        ufr_new1(cls, "newArgumentEncoderWithArguments:", UFRCountNone, hook_argument_encoder_class);
        ufr_new1(cls, "newArgumentEncoderWithBufferBinding:", UFRCountNone, hook_argument_encoder_class);
    }
    ufr_install_shader_factories(cls);
    ULog("[MTL] device observed: %s (mtlAudit=%d)", class_getName(cls), mtlAudit ? 1 : 0);
}

static void install_platform_probe(void)
{
    id process = [NSProcessInfo processInfo];
    Class cls = object_getClass(process);
    for (const auto& item : {std::make_pair("isiOSAppOnMac", IOSOnMac), std::make_pair("isMacCatalystApp", Catalyst)}) {
        UFRCount counter = item.second;
        ufr_swizzle(cls, item.first, [=](IMP original, SEL sel) {
            return ^BOOL(id object) {
                BOOL result = ((BOOL(*)(id, SEL))original)(object, sel);
                if (!g_probeInternal) {
                    if (g_mtl_counts[counter].fetch_add(1, std::memory_order_relaxed) == 0) {
                        char event[100]; snprintf(event, sizeof(event), "%s=%s", ufr_count_names[counter], result ? "YES" : "NO");
                        ufr_log_site(event, __builtin_return_address(0));
                    }
                }
                return result;
            };
        });
    }
}

static void dump_family_stats(const char* when)
{
    std::map<NSInteger, UFRFamilyStat> snapshot;
    { std::lock_guard<std::mutex> lock(ufr_family_mutex()); snapshot = ufr_families(); }
    for (const auto& item : snapshot)
        ULog("[MTL] %s family=%ld calls=%llu first=%s", when, (long)item.first,
             (unsigned long long)item.second.calls, item.second.first ? "YES" : "NO");
}

static void dump_metal_rt_counters(const char* when)
{
    {
        std::lock_guard<std::mutex> lock(ufr_resource_mutex());
        auto& resources = ufr_resources();
        for (auto iterator = resources.begin(); iterator != resources.end();)
            if (!iterator->second.object) iterator = resources.erase(iterator);
            else ++iterator;
    }
    static uint64_t previous[UFRCountTotal] = {};
    uint64_t values[UFRCountTotal];
    for (int i = 0; i < UFRCountTotal; ++i) values[i] = g_mtl_counts[i].load(std::memory_order_relaxed);
    ULog("[MTL] %s elapsed=%.3fs (API call counts; delta since previous snapshot)", when, since_start());
    for (int i = 0; i < UFRCountTotal; ++i) {
        if (values[i] || (i >= ASCreated && i <= TableIFTBind))
            ULog("[MTL] %s=%llu delta=%llu", ufr_count_names[i],
                (unsigned long long)values[i], (unsigned long long)(values[i] - previous[i]));
        previous[i] = values[i];
    }
    size_t coverage = 0;
    { std::lock_guard<std::recursive_mutex> lock(ufr_hook_mutex()); coverage = ufr_hook_registry().size(); }
    ULog("[MTL] installed class/selector pairs=%zu", coverage);
    bool control = values[Commit3] || values[Commit4];
    uint64_t work = values[ASBuild3] + values[ASRefit3] + values[ASBuild4] + values[ASRefit4];
    uint64_t binds = values[ComputeASBind] + values[VertexASBind] + values[FragmentASBind] + values[ArgumentASBind] + values[TableASBind];
    if (!control) ULog("[MTL] no observed commits; zero RT counts are inconclusive");
    else if (!work && !binds) ULog("[MTL] no AS build/refit/bind observed in this coverage/window; scene and GPU Capture still required");
    else ULog("[MTL] AS activity observed; encoding/binding alone does not prove visible ray-traced output or successful GPU execution");
    ufr_render_audit_write_status();
}

static id<MTLDevice> g_metalDevice;
static bool g_metalSupportInstalled = false;
static void install_metal_rt_support(void)
{
    ufr_shader_timing_initialize_from_config();
    const bool snow = UFRCharacterSnowShadow::Initialize(ufr_character_snow_metal_requested());
    UFRCharacterSnowShadow::SetRTBindPoseEnabled(
        cfg_integer("UFR_CHAR_SNOW_RT_BINDPOSE", 1, 0, 1) != 0);
    const bool shaderServices = ufr_shader_cache_requested() ||
        cfg_integer("UFR_SHADER_TIMING_ENABLE", 0, 0, 1);
    if (g_metalSupportInstalled || (!cfg_mtl() && !cfg_rt_msl() && !snow && !shaderServices)) return;
    if (!g_metalDevice) g_metalDevice = MTLCreateSystemDefaultDevice();
    if (!g_metalDevice) { ULog("[MTL] no default device; RT support installation deferred"); return; }
    if (ufr_shader_cache_requested()) (void)ufr_shader_cache_store(g_metalDevice);
    Class cls = object_getClass(g_metalDevice);
    if (cfg_mtl()) {
        hook_device_class(g_metalDevice);
        g_metalSupportInstalled = true;
    } else if (snow || shaderServices) {
        ufr_install_shader_factories(cls, !shaderServices);
        if (cfg_rt_msl() && !shaderServices) ufr_library_source(cls, nullptr);
        if (snow) ufr_install_render_discovery(cls);
        if (cfg_rt_msl()) ufr_library_source(cls, shaderServices ? hook_library_class : nullptr);
        g_metalSupportInstalled = true;
    } else {
        // Normal play keeps only the compile-time fix and does not discover or wrap queue, encoder, or AS factories.
        g_metalSupportInstalled = ufr_library_source(object_getClass(g_metalDevice), nullptr);
        ULog("[MTL] RT shader support installed=%d class=%s; per-frame Metal probes disabled",
             g_metalSupportInstalled, class_getName(object_getClass(g_metalDevice)));
    }
    UFRProbeScope internal;
    ULog("[MTL] baseline device=%s raytracing=%s", g_metalDevice.name.UTF8String,
         g_metalDevice.supportsRaytracing ? "YES" : "NO");
    if (cfg_mtl() && cfg_mtl_audit())
        for (NSUInteger family : {1009ul, 1010ul, 2002ul, 5001ul, 5002ul})
            ULog("[MTL] baseline supportsFamily(%lu)=%s", (unsigned long)family,
                 [g_metalDevice supportsFamily:(MTLGPUFamily)family] ? "YES" : "NO");
}
