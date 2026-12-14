// Native color and render-target audit helpers used by Metal probes.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>

// Included after UFRMetalProbe.hpp. The real swizzles supply factory-return,
// bind, post-endEncoding and pre-commit observations; this header installs no
// hooks and encodes no commands. Public getters produce metadata only.
static dispatch_queue_t ufr_diagnostics_queue(void);

static constexpr unsigned UFRCPPColorMaxFrames = 3;
static constexpr unsigned UFRCPPColorMaxPasses = 64;
static constexpr unsigned UFRCPPColorMaxFragments = 64;
static constexpr unsigned UFRCPPColorMaxTextureSlots = 64;
static constexpr unsigned UFRCPPColorMaxLabels = 8;
static constexpr unsigned UFRCPPColorMaxEdges = 256;
static constexpr NSUInteger UFRCPPColorMaxString = 96;
static constexpr NSUInteger UFRCPPColorMaxJSON = 4 * 1024 * 1024;
static constexpr unsigned UFRCPPColorMaxPipelineSnapshots = 128;
#define UFR_CPP_COLOR_PIPELINE_IDENTITY_API 1
#define UFR_CPP_COLOR_NATIVE_EVIDENCE_API 1

@class UFRCPPColorAuditFrame;
@interface UFRCPPColorAuditPass : NSObject {
@public
    __weak UFRCPPColorAuditFrame* frame;
    uint64_t generation;
    __strong NSMutableDictionary* record;
    unsigned textureSlots;
    bool ended;
    // Normally nil. Only an explicit native readback arm may retain the exact
    // drawable and its first fullscreen source until this CB's commit.
    __strong id<MTLTexture> nativeDrawable, nativeSource;
    __strong NSDictionary* nativeSourceMetadata;
    __strong NSDictionary* nativePipeline;
    __strong NSDictionary* nativeFirstDraw;
    uint64_t nativeBindSequence;
    bool nativeFirstDrawSeen;
}
@end
@implementation UFRCPPColorAuditPass
@end

@interface UFRCPPColorAuditFrame : NSObject {
@public
    uint64_t generation;
    uint64_t sequence;
    double until;
    __strong NSMutableDictionary* record;
    __strong NSMutableArray<UFRCPPColorAuditPass*>* passes;
    bool committed;
    bool completed;
    bool nativeEvidence, nativeAuxInvalid;
    unsigned nativeAuxOpen, nativeAuxTotal;
}
@end
@implementation UFRCPPColorAuditFrame
@end

@interface UFRCPPColorAuditAux : NSObject {
@public
    __weak UFRCPPColorAuditFrame* frame;
    uint64_t generation;
    bool ended;
}
@end
@implementation UFRCPPColorAuditAux
@end

struct UFRCPPColorAuditState {
    std::mutex mutex;
    uint64_t nextGeneration = 0;
    unsigned frameOrdinal = 0;
    __strong NSString* tag = nil;
    __strong NSDictionary* arm = nil;
    __weak UFRCPPColorAuditFrame* frames[UFRCPPColorMaxFrames] = {};
};
static std::atomic<uint64_t> g_ufr_cpp_color_generation{0};
static std::atomic<uint64_t> g_ufr_cpp_color_sequence{0};
static std::atomic<unsigned> g_ufr_cpp_color_remaining{0};
static std::atomic<double> g_ufr_cpp_color_not_before{0};
static std::atomic<double> g_ufr_cpp_color_until{0};
static char g_ufr_cpp_color_frame_key;
static char g_ufr_cpp_color_pass_key;
static char g_ufr_cpp_color_aux_key;
static char g_ufr_cpp_color_pipeline_identity_key;
static std::atomic<unsigned> g_ufr_cpp_color_pipeline_admissions{0};

static UFRCPPColorAuditState& ufr_cpp_color_state()
{
    // Lifetime follows the existing diagnostics queue convention. No function
    // static ObjC destructor can be queried during the stopping phase.
    static auto* state = new UFRCPPColorAuditState;
    return *state;
}
static uint64_t ufr_cpp_color_next_sequence()
{ return g_ufr_cpp_color_sequence.fetch_add(1, std::memory_order_relaxed) + 1; }

static uint64_t ufr_cpp_color_gate(bool requireWindow)
{
    if (ufr_runtime_stopping() || g_probeInternal) return 0;
    uint64_t generation = g_ufr_cpp_color_generation.load(std::memory_order_acquire);
    if (!generation) return 0; // No Foundation, association, lock, or allocation.
    if (requireWindow) {
        double now = since_start();
        if (!std::isfinite(now) || now < g_ufr_cpp_color_not_before.load(std::memory_order_relaxed) ||
            now > g_ufr_cpp_color_until.load(std::memory_order_relaxed)) return 0;
    }
    return generation;
}
static bool ufr_cpp_color_current(uint64_t generation)
{
    return !ufr_runtime_stopping() && generation &&
        generation == g_ufr_cpp_color_generation.load(std::memory_order_acquire);
}
static NSString* ufr_cpp_color_string(NSString* value)
{
    if (![value isKindOfClass:[NSString class]]) return @"unknown";
    if (value.length <= UFRCPPColorMaxString) return [value copy];
    NSUInteger length = UFRCPPColorMaxString;
    // Do not split a UTF-16 surrogate pair when bounding a public label.
    unichar last = [value characterAtIndex:length - 1];
    if (last >= 0xD800 && last <= 0xDBFF) --length;
    return [value substringToIndex:length];
}
static NSString* ufr_cpp_color_pointer(id object)
{
    return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)object];
}

// Process-lifetime provenance budget is independent of observer arms. Only
// immutable primitive metadata is associated; resource objects never enter it.
static NSDictionary* ufr_cpp_color_pipeline_function(id function)
{
    id name = nil, type = nil;
    if (function) {
        @try { if ([function respondsToSelector:@selector(name)]) name = ((id<MTLFunction>)function).name; }
        @catch (NSException*) { name = nil; }
        @try { if ([function respondsToSelector:@selector(functionType)]) type = @(((id<MTLFunction>)function).functionType); }
        @catch (NSException*) { type = nil; }
    }
    bool known = [name isKindOfClass:[NSString class]];
    return @{ @"object": function ? ufr_cpp_color_pointer(function) : (id)[NSNull null],
              @"class": function ? ufr_cpp_color_string(NSStringFromClass(object_getClass(function))) : (id)[NSNull null],
              @"name": known ? ufr_cpp_color_string(name) : (id)[NSNull null], @"nameKnown": @(known),
              @"nameTruncated": @(known && [(NSString*)name length] > UFRCPPColorMaxString),
              @"functionType": type ?: (id)[NSNull null], @"functionTypeKnown": @(type != nil) };
}
static NSDictionary* ufr_cpp_color_pipeline_snapshot(id descriptor, NSString* factory, bool requested)
{
    if (!requested || !descriptor || ufr_runtime_stopping() || g_probeInternal) return nil;
    id vertex = nil, fragment = nil;
    NSDictionary* snapshot = nil;
    {
    UFRProbeScope internal;
    @try {
        if (![descriptor isKindOfClass:[MTLRenderPipelineDescriptor class]] ||
            ![descriptor respondsToSelector:@selector(sampleCount)] ||
            ![descriptor respondsToSelector:@selector(colorAttachments)]) return nil;
        // sampleCount is the public cached getter. Use its declared NSUInteger
        // ABI without calling the deprecated property spelling through C++.
        NSUInteger samples = ((NSUInteger(*)(id, SEL))objc_msgSend)(descriptor, @selector(sampleCount));
        if (samples != 1) return nil;
        id colors = ((MTLRenderPipelineDescriptor*)descriptor).colorAttachments;
        if (![colors respondsToSelector:@selector(objectAtIndexedSubscript:)]) return nil;
        NSMutableArray* formats = [NSMutableArray arrayWithCapacity:8];
        for (NSUInteger i = 0; i < 8; ++i) {
            id attachment = [colors objectAtIndexedSubscript:i];
            if (![attachment respondsToSelector:@selector(pixelFormat)]) return nil;
            MTLPixelFormat format = ((MTLRenderPipelineColorAttachmentDescriptor*)attachment).pixelFormat;
            if (format != (i ? MTLPixelFormatInvalid : MTLPixelFormatBGRA8Unorm)) return nil;
            [formats addObject:@(format)];
        }
        unsigned ordinal = g_ufr_cpp_color_pipeline_admissions.load(std::memory_order_relaxed);
        do { if (ordinal >= UFRCPPColorMaxPipelineSnapshots) return nil; }
        while (!g_ufr_cpp_color_pipeline_admissions.compare_exchange_weak(ordinal, ordinal + 1, std::memory_order_relaxed));
        ++ordinal; // Spent even for an unknown factory or a later nil original result.
        if (ufr_runtime_stopping()) return nil;
        // Descriptor-owned CPU scalars, captured before the caller can mutate
        // them. This is evidence for UI coverage admission, never a blend change.
        auto* color = (MTLRenderPipelineColorAttachmentDescriptor*)[colors objectAtIndexedSubscript:0];
        NSDictionary* colorState = @{@"status": @"CAPTURED", @"pixelFormat": @(color.pixelFormat),
            @"writeMask": @(color.writeMask), @"blendingEnabled": @(color.blendingEnabled),
            @"sourceRGBBlendFactor": @(color.sourceRGBBlendFactor), @"destinationRGBBlendFactor": @(color.destinationRGBBlendFactor),
            @"sourceAlphaBlendFactor": @(color.sourceAlphaBlendFactor), @"destinationAlphaBlendFactor": @(color.destinationAlphaBlendFactor),
            @"rgbBlendOperation": @(color.rgbBlendOperation), @"alphaBlendOperation": @(color.alphaBlendOperation)};
        bool vertexKnown = [descriptor respondsToSelector:@selector(vertexFunction)];
        bool fragmentKnown = [descriptor respondsToSelector:@selector(fragmentFunction)];
        vertex = vertexKnown ? ((MTLRenderPipelineDescriptor*)descriptor).vertexFunction : nil;
        fragment = fragmentKnown ? ((MTLRenderPipelineDescriptor*)descriptor).fragmentFunction : nil;
        id label = [descriptor respondsToSelector:@selector(label)] ? ((MTLRenderPipelineDescriptor*)descriptor).label : nil;
        bool labelKnown = [label isKindOfClass:[NSString class]], factoryKnown = [factory isKindOfClass:[NSString class]];
        id depth = [descriptor respondsToSelector:@selector(depthAttachmentPixelFormat)] ?
            @(((MTLRenderPipelineDescriptor*)descriptor).depthAttachmentPixelFormat) : (id)[NSNull null];
        id stencil = [descriptor respondsToSelector:@selector(stencilAttachmentPixelFormat)] ?
            @(((MTLRenderPipelineDescriptor*)descriptor).stencilAttachmentPixelFormat) : (id)[NSNull null];
        snapshot = @{ @"schema": @"ufr.cpp-pipeline.v1", @"status": @"CAPTURED", @"admissionOrdinal": @(ordinal),
                  @"boundary": @"before-original-pipeline-factory",
                  @"scope": @"public cached descriptor/function CPU metadata; GPU shader execution unverified",
                  @"factory": factoryKnown ? ufr_cpp_color_string(factory) : (id)[NSNull null], @"factoryKnown": @(factoryKnown),
                  @"factoryTruncated": @(factoryKnown && factory.length > UFRCPPColorMaxString),
                  @"descriptorObject": ufr_cpp_color_pointer(descriptor),
                  @"descriptorClass": ufr_cpp_color_string(NSStringFromClass(object_getClass(descriptor))),
                  @"descriptorLabel": labelKnown ? ufr_cpp_color_string(label) : (id)[NSNull null], @"descriptorLabelKnown": @(labelKnown),
                  @"descriptorLabelTruncated": @(labelKnown && [(NSString*)label length] > UFRCPPColorMaxString),
                  @"sampleCount": @(samples), @"colorFormats": [formats copy], @"depthFormat": depth, @"stencilFormat": stencil,
                  @"colorAttachmentState": colorState,
                  @"vertexFunctionGetterKnown": @(vertexKnown), @"fragmentFunctionGetterKnown": @(fragmentKnown),
                  @"vertexFunction": ufr_cpp_color_pipeline_function(vertex), @"fragmentFunction": ufr_cpp_color_pipeline_function(fragment) };
    } @catch (NSException*) { return nil; } // Optional metadata must not prevent the original factory.
    }
#if defined(UFR_CPP_SHADER_SOURCE_API)
    if (snapshot && ufr_cpp_shader_source_requested()) {
        // Public function getters above are scoped internal. Cached source
        // tokens below are CPU data only, captured before the real PSO factory.
        NSMutableDictionary* result = [snapshot mutableCopy];
        NSMutableArray* tokens = [NSMutableArray arrayWithCapacity:2];
        for (unsigned i = 0; i < 2; ++i) {
            id function = i ? fragment : vertex;
            NSString* key = i ? @"fragmentFunction" : @"vertexFunction";
            NSMutableDictionary* metadata = [result[key] mutableCopy];
            metadata[@"sourceIdentity"] = ufr_cpp_shader_function_identity(function) ?: @{
                @"status": @"UNKNOWN", @"scope": @"no actual Source-to-library-to-function association" };
            result[key] = [metadata copy];
            id token = ufr_cpp_shader_function_capture(function);
            if (token) [tokens addObject:token];
        }
        if (tokens.count) result[@"_shaderSourceTokens"] = [tokens copy];
        snapshot = [result copy];
    }
#endif
#if defined(UFR_CPP_UI_ALPHA_API)
    if (snapshot) {
        // This optional CPU descriptor copy is private factory state. Strip it
        // before publishing the primitive JSON identity below.
        id alphaDescriptor = UFRUIAlphaV1::SnapshotPipeline((MTLRenderPipelineDescriptor*)descriptor);
        if (alphaDescriptor) {
            NSMutableDictionary* result = [snapshot mutableCopy];
            result[@"_uiAlphaDescriptor"] = alphaDescriptor;
            snapshot = [result copy];
        }
    }
#endif
    return ufr_runtime_stopping() ? nil : snapshot;
}
struct UFRCPPColorPipelineCacheState {
    std::mutex mutex;
    bool consumed[UFRCPPColorMaxPipelineSnapshots] = {};
};
static void ufr_cpp_color_pipeline_identity_created(id actualPipeline, NSDictionary* snapshot)
{
    if (!actualPipeline || !snapshot || ufr_runtime_stopping() || g_probeInternal) return;
    bool published = false;
    {
    UFRProbeScope internal;
    if (![snapshot isKindOfClass:[NSDictionary class]] || ![snapshot[@"schema"] isEqual:@"ufr.cpp-pipeline.v1"]) return;
    unsigned ordinal = [snapshot[@"admissionOrdinal"] unsignedIntValue];
    if (!ordinal || ordinal > UFRCPPColorMaxPipelineSnapshots) return;
    static auto* state = new UFRCPPColorPipelineCacheState;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (ufr_runtime_stopping() || state->consumed[ordinal - 1]) return;
    state->consumed[ordinal - 1] = true;
    if (objc_getAssociatedObject(actualPipeline, &g_ufr_cpp_color_pipeline_identity_key)) return;
    NSMutableDictionary* identity = [snapshot mutableCopy];
    [identity removeObjectForKey:@"_shaderSourceTokens"];
    [identity removeObjectForKey:@"_uiAlphaDescriptor"];
    identity[@"pipelineObject"] = ufr_cpp_color_pointer(actualPipeline);
    identity[@"pipelineClass"] = ufr_cpp_color_string(NSStringFromClass(object_getClass(actualPipeline)));
    if (!ufr_runtime_stopping()) {
        objc_setAssociatedObject(actualPipeline, &g_ufr_cpp_color_pipeline_identity_key, [identity copy], OBJC_ASSOCIATION_RETAIN);
        published = true;
    }
    }
#if defined(UFR_CPP_UI_ALPHA_API)
    if (published) UFRUIAlphaV1::PipelineCreated(actualPipeline, snapshot[@"_uiAlphaDescriptor"]);
#endif
#if defined(UFR_CPP_SHADER_SOURCE_API)
    if (published && ufr_cpp_shader_source_requested())
        ufr_cpp_shader_pipeline_sources_created(actualPipeline, snapshot[@"_shaderSourceTokens"]);
#else
    (void)published;
#endif
}
static void ufr_cpp_color_increment(NSMutableDictionary* record, NSString* key)
{
    uint64_t count = [record[key] unsignedLongLongValue];
    record[key] = @(count == std::numeric_limits<uint64_t>::max() ? count : count + 1);
}
static NSDictionary* ufr_cpp_color_power()
{
    NSProcessInfo* info = [NSProcessInfo processInfo];
    id lowPower = @"unknown";
    id thermal = @"unknown";
    NSString* thermalName = @"unknown";
    if (@available(macOS 12.0, iOS 9.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(isLowPowerModeEnabled)]) lowPower = @(info.lowPowerModeEnabled);
    }
    if (@available(macOS 10.10.3, iOS 11.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(thermalState)]) {
            NSProcessInfoThermalState state = info.thermalState;
            thermal = @(state);
            switch (state) {
                case NSProcessInfoThermalStateNominal: thermalName = @"nominal"; break;
                case NSProcessInfoThermalStateFair: thermalName = @"fair"; break;
                case NSProcessInfoThermalStateSerious: thermalName = @"serious"; break;
                case NSProcessInfoThermalStateCritical: thermalName = @"critical"; break;
                default: break;
            }
        }
    }
    return @{ @"source": @"NSProcessInfo-public", @"observedAtSeconds": @(since_start()),
              @"observedAtUnix": @([[NSDate date] timeIntervalSince1970]),
              @"lowPowerModeEnabled": lowPower, @"thermalState": thermal, @"thermalName": thermalName };
}
static id ufr_cpp_color_resource_id(id<MTLTexture> texture)
{
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        if ([texture respondsToSelector:@selector(gpuResourceID)]) return @(texture.gpuResourceID._impl);
    }
    return [NSNull null];
}
static id ufr_cpp_color_texture(id<MTLTexture> texture)
{
    if (!texture) return [NSNull null];
    id<MTLTexture> root = texture;
    id<MTLTexture> parent = nil;
    uintptr_t visited[9] = {(uintptr_t)(__bridge void*)texture};
    unsigned depth = 0;
    bool rootKnown = false;
    for (unsigned i = 0; i < 8; ++i) {
        if (![root respondsToSelector:@selector(parentTexture)]) break;
        id<MTLTexture> next = root.parentTexture;
        if (!i) parent = next;
        if (!next) { rootKnown = true; break; }
        uintptr_t identity = (uintptr_t)(__bridge void*)next;
        bool cycle = false;
        for (unsigned j = 0; j <= depth; ++j) if (visited[j] == identity) cycle = true;
        if (cycle) break;
        root = next; visited[++depth] = identity;
    }
    return @{ @"object": ufr_cpp_color_pointer(texture), @"gpuResourceID": ufr_cpp_color_resource_id(texture),
              @"label": ufr_cpp_color_string(texture.label), @"width": @(texture.width), @"height": @(texture.height),
              @"pixelFormat": @(texture.pixelFormat), @"usage": @(texture.usage),
              @"storageMode": @(texture.storageMode), @"sampleCount": @(texture.sampleCount),
              @"parentObject": parent ? ufr_cpp_color_pointer(parent) : (id)[NSNull null],
              @"rootObject": rootKnown ? ufr_cpp_color_pointer(root) : (id)[NSNull null],
              @"rootGpuResourceID": rootKnown ? ufr_cpp_color_resource_id(root) : (id)[NSNull null],
              @"rootKnown": @(rootKnown), @"parentChainDepth": @(depth),
              @"parentRelativeLevel": [texture respondsToSelector:@selector(parentRelativeLevel)] ? @(texture.parentRelativeLevel) : (id)[NSNull null],
              @"parentRelativeSlice": [texture respondsToSelector:@selector(parentRelativeSlice)] ? @(texture.parentRelativeSlice) : (id)[NSNull null] };
}
static NSDictionary* ufr_cpp_color_attachment(MTLRenderPassAttachmentDescriptor* attachment)
{
    return @{ @"texture": ufr_cpp_color_texture(attachment.texture),
              @"resolveTexture": ufr_cpp_color_texture(attachment.resolveTexture),
              @"level": @(attachment.level), @"slice": @(attachment.slice), @"depthPlane": @(attachment.depthPlane),
              @"resolveLevel": @(attachment.resolveLevel), @"resolveSlice": @(attachment.resolveSlice),
              @"resolveDepthPlane": @(attachment.resolveDepthPlane),
              @"loadAction": @(attachment.loadAction), @"storeAction": @(attachment.storeAction) };
}
static NSDictionary* ufr_cpp_color_attachments(MTLRenderPassDescriptor* descriptor)
{
    NSMutableArray* colors = [NSMutableArray arrayWithCapacity:8];
    if (descriptor) for (NSUInteger i = 0; i < 8; ++i) {
        NSMutableDictionary* color = [ufr_cpp_color_attachment(descriptor.colorAttachments[i]) mutableCopy];
        color[@"index"] = @(i); [colors addObject:color];
    }
    return @{ @"descriptorWasNull": @(!descriptor), @"colors": colors,
              @"depth": descriptor ? ufr_cpp_color_attachment(descriptor.depthAttachment) : (id)[NSNull null],
              @"stencil": descriptor ? ufr_cpp_color_attachment(descriptor.stencilAttachment) : (id)[NSNull null] };
}

static void ufr_cpp_color_arm(NSString* tag, unsigned frames, double notBefore, double until)
{
    if (ufr_runtime_stopping() || g_probeInternal) return;
    auto& state = ufr_cpp_color_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    g_ufr_cpp_color_generation.store(0, std::memory_order_release);
    g_ufr_cpp_color_remaining.store(0, std::memory_order_relaxed);
    for (unsigned i = 0; i < UFRCPPColorMaxFrames; ++i) {
        UFRCPPColorAuditFrame* old = state.frames[i];
        if (old) {
            for (UFRCPPColorAuditPass* pass in old->passes) {
                pass->record = nil; pass->frame = nil;
                pass->nativeSource = nil; pass->nativeDrawable = nil;
                pass->nativeSourceMetadata = nil; pass->nativePipeline = nil; pass->nativeFirstDraw = nil;
            }
            old->record = nil; old->passes = nil;
        }
        state.frames[i] = nil;
    }
    state.tag = nil; state.arm = nil; state.frameOrdinal = 0;
    if (!frames || ![tag isKindOfClass:[NSString class]] || !tag.length || tag.length > 40 ||
        !std::isfinite(notBefore) || !std::isfinite(until) || notBefore < 0 || until <= notBefore || until < since_start()) return;
    for (NSUInteger i = 0; i < tag.length; ++i) {
        unichar c = [tag characterAtIndex:i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) return;
    }
    state.tag = [tag copy];
    state.arm = @{ @"notBefore": @(notBefore), @"until": @(until), @"power": ufr_cpp_color_power() };
    g_ufr_cpp_color_not_before.store(notBefore, std::memory_order_relaxed);
    g_ufr_cpp_color_until.store(until, std::memory_order_relaxed);
    g_ufr_cpp_color_remaining.store(std::min(frames, UFRCPPColorMaxFrames), std::memory_order_relaxed);
    if (!ufr_runtime_stopping()) g_ufr_cpp_color_generation.store(++state.nextGeneration, std::memory_order_release);
}

static void ufr_cpp_color_created(id commandBuffer)
{
    uint64_t generation = ufr_cpp_color_gate(true);
    if (!generation || !commandBuffer || !g_ufr_cpp_color_remaining.load(std::memory_order_relaxed)) return;
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    const bool nativeRequested = ufr_cpp_native_evidence_requested();
#else
    const bool nativeRequested = false;
#endif
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation) || !ufr_cpp_color_gate(true)) return;
    UFRProbeScope internal;
    // A factory-return marker is single-use for this object, even across arms.
    if (objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_color_frame_key)) return;
    if (![commandBuffer respondsToSelector:@selector(status)] ||
        ((id<MTLCommandBuffer>)commandBuffer).status != MTLCommandBufferStatusNotEnqueued) return;
    unsigned budget = g_ufr_cpp_color_remaining.load(std::memory_order_relaxed);
    if (!budget || !g_ufr_cpp_color_remaining.compare_exchange_strong(budget, budget - 1, std::memory_order_relaxed)) return;
    UFRCPPColorAuditFrame* frame = [UFRCPPColorAuditFrame new];
    frame->nativeEvidence = nativeRequested;
    frame->generation = generation; frame->sequence = ufr_cpp_color_next_sequence();
    frame->until = g_ufr_cpp_color_until.load(std::memory_order_relaxed);
    frame->passes = [NSMutableArray arrayWithCapacity:UFRCPPColorMaxPasses];
    frame->record = [@{
        @"schema": @"ufr.cpp-color.v1", @"tag": state.tag, @"pid": @(getpid()),
        @"armGeneration": @(generation), @"sequence": @(frame->sequence), @"frameOrdinal": @(state.frameOrdinal),
        @"commandBuffer": ufr_cpp_color_pointer(commandBuffer),
        @"commandBufferLabel": ufr_cpp_color_string(((id<MTLCommandBuffer>)commandBuffer).label),
        @"created": @{ @"sequence": @(frame->sequence), @"atSeconds": @(since_start()),
                       @"status": @(MTLCommandBufferStatusNotEnqueued), @"boundary": @"queue-factory-return" },
        @"arm": state.arm, @"passes": [NSMutableArray arrayWithCapacity:UFRCPPColorMaxPasses], @"droppedPasses": @0,
        @"limits": @{ @"commandBuffers": @(UFRCPPColorMaxFrames), @"passesPerCB": @(UFRCPPColorMaxPasses),
                      @"fragmentEventsPerPass": @(UFRCPPColorMaxFragments), @"textureSlotsPerPass": @(UFRCPPColorMaxTextureSlots),
                      @"debugNamesPerPass": @(UFRCPPColorMaxLabels), @"pipelineLabelsPerPass": @(UFRCPPColorMaxLabels),
                      @"pipelineIdentitiesPerPass": @(UFRCPPColorMaxLabels), @"pipelineSnapshotAdmissions": @(UFRCPPColorMaxPipelineSnapshots),
                      @"consumptionEdgesPerCB": @(UFRCPPColorMaxEdges), @"stringUTF16Units": @(UFRCPPColorMaxString),
                      @"jsonBytes": @(UFRCPPColorMaxJSON) }
    } mutableCopy];
    state.frames[state.frameOrdinal++] = frame;
    objc_setAssociatedObject(commandBuffer, &g_ufr_cpp_color_frame_key, frame, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static bool ufr_cpp_color_native_shape(id metadata, MTLPixelFormat format, MTLStorageMode storage)
{
    if (![metadata isKindOfClass:[NSDictionary class]]) return false;
    NSDictionary* value = metadata;
    for (NSString* key in @[@"width", @"height", @"pixelFormat", @"storageMode", @"sampleCount", @"usage", @"rootKnown"])
        if (![value[key] isKindOfClass:[NSNumber class]]) return false;
    return [value[@"width"] unsignedIntegerValue] == 3024 && [value[@"height"] unsignedIntegerValue] == 1890 &&
        [value[@"pixelFormat"] unsignedIntegerValue] == format && [value[@"storageMode"] unsignedIntegerValue] == storage &&
        [value[@"sampleCount"] unsignedIntegerValue] == 1 && [value[@"rootKnown"] boolValue] &&
        value[@"parentObject"] == [NSNull null] &&
        ([value[@"usage"] unsignedIntegerValue] & (format == MTLPixelFormatRGBA8Unorm ? MTLTextureUsageShaderRead : MTLTextureUsageRenderTarget));
}

static void ufr_cpp_color_begin(id commandBuffer, id encoder, MTLRenderPassDescriptor* descriptor)
{
    uint64_t generation = ufr_cpp_color_gate(true);
    if (!generation || !commandBuffer || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation) || !ufr_cpp_color_gate(true)) return;
    UFRProbeScope internal;
    UFRCPPColorAuditFrame* frame = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_color_frame_key);
    if (!frame || frame->generation != generation || frame->committed || !frame->record ||
        objc_getAssociatedObject(encoder, &g_ufr_cpp_color_pass_key)) return;
    if (frame->passes.count >= UFRCPPColorMaxPasses) { ufr_cpp_color_increment(frame->record, @"droppedPasses"); return; }
    UFRCPPColorAuditPass* pass = [UFRCPPColorAuditPass new];
    pass->frame = frame; pass->generation = generation;
    pass->record = [@{
        @"ordinal": @(frame->passes.count), @"encoder": ufr_cpp_color_pointer(encoder),
        @"encoderLabel": ufr_cpp_color_string(((id<MTLRenderCommandEncoder>)encoder).label),
        @"beginSequence": @(ufr_cpp_color_next_sequence()), @"beginAtSeconds": @(since_start()),
        @"boundary": @"render-factory-return", @"attachments": ufr_cpp_color_attachments(descriptor),
        @"fragments": [NSMutableArray array], @"pipelineLabels": [NSMutableArray array], @"debugNames": [NSMutableArray array],
        @"ended": @NO, @"droppedFragmentEvents": @0, @"droppedPipelineLabels": @0, @"droppedDebugNames": @0
    } mutableCopy];
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    if (frame->nativeEvidence) {
        NSArray* colors = pass->record[@"attachments"][@"colors"];
        id metadata = colors.count ? colors[0][@"texture"] : nil;
        if (ufr_cpp_color_native_shape(metadata, MTLPixelFormatBGRA8Unorm, MTLStorageModeShared))
            pass->nativeDrawable = descriptor.colorAttachments[0].texture;
    }
#endif
    [frame->passes addObject:pass]; [(NSMutableArray*)frame->record[@"passes"] addObject:pass->record];
    objc_setAssociatedObject(encoder, &g_ufr_cpp_color_pass_key, pass, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// Called only with the state mutex held and after the atomic gates. Tokens are
// lightweight associations. Resource fields remain nil outside a native arm.
static UFRCPPColorAuditPass* ufr_cpp_color_pass(id encoder, uint64_t generation)
{
    UFRCPPColorAuditPass* pass = objc_getAssociatedObject(encoder, &g_ufr_cpp_color_pass_key);
    if (!pass || pass->generation != generation || !pass->record || pass->ended) return nil;
    UFRCPPColorAuditFrame* frame = pass->frame;
    if (!frame || frame->generation != generation || frame->committed || !frame->record) return nil;
    return pass;
}
static void ufr_cpp_color_aux_begin(id commandBuffer, id encoder, bool parallel)
{
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    if (!ufr_cpp_native_evidence_requested()) return;
    uint64_t generation = ufr_cpp_color_gate(true);
    if (!generation || !commandBuffer || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal;
    UFRCPPColorAuditFrame* frame = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_color_frame_key);
    if (!frame || frame->generation != generation || frame->committed || !frame->nativeEvidence) return;
    UFRCPPColorAuditAux* prior = objc_getAssociatedObject(encoder, &g_ufr_cpp_color_aux_key);
    if (parallel || frame->nativeAuxTotal >= UFRCPPColorMaxPasses || (prior && !prior->ended && prior->frame == frame)) {
        frame->nativeAuxInvalid = true; return;
    }
    UFRCPPColorAuditAux* token = [UFRCPPColorAuditAux new];
    token->frame = frame; token->generation = generation;
    ++frame->nativeAuxOpen; ++frame->nativeAuxTotal;
    objc_setAssociatedObject(encoder, &g_ufr_cpp_color_aux_key, token, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#else
    (void)commandBuffer; (void)encoder; (void)parallel;
#endif
}
static void ufr_cpp_color_aux_end(id encoder)
{
    uint64_t generation = ufr_cpp_color_gate(false); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal;
    UFRCPPColorAuditAux* token = objc_getAssociatedObject(encoder, &g_ufr_cpp_color_aux_key);
    if (!token || token->generation != generation || token->ended) return;
    UFRCPPColorAuditFrame* frame = token->frame;
    if (!frame || frame->generation != generation || frame->committed || !frame->nativeEvidence) return;
    token->ended = true;
    if (frame->nativeAuxOpen) --frame->nativeAuxOpen;
    else frame->nativeAuxInvalid = true;
}
static void ufr_cpp_color_pipeline(id encoder, id pipeline)
{
    uint64_t generation = ufr_cpp_color_gate(true); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation) || !ufr_cpp_color_gate(true)) return;
    UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation); if (!pass) return;
    NSMutableArray* labels = pass->record[@"pipelineLabels"];
    if (labels.count >= UFRCPPColorMaxLabels) { ufr_cpp_color_increment(pass->record, @"droppedPipelineLabels"); return; }
#if defined(UFR_CPP_SHADER_SOURCE_API)
    // Export only source tokens attached to a PSO actually observed in a
    // bounded BGRA pass. No source scanning or GPU getter runs here.
    if (ufr_cpp_shader_source_requested()) {
        // Depth-only passes have a real NSNull color texture. Read only typed
        // cached CPU metadata; absence is normal and must never raise inside
        // the game's original pipeline binding.
        id attachments = pass->record[@"attachments"];
        id colors = [attachments isKindOfClass:[NSDictionary class]] ? attachments[@"colors"] : nil;
        id color = [colors isKindOfClass:[NSArray class]] && [colors count] ? colors[0] : nil;
        id texture = [color isKindOfClass:[NSDictionary class]] ? color[@"texture"] : nil;
        id format = [texture isKindOfClass:[NSDictionary class]] ? texture[@"pixelFormat"] : nil;
        if ([format isKindOfClass:[NSNumber class]] && [format unsignedIntegerValue] == MTLPixelFormatBGRA8Unorm)
            ufr_cpp_shader_pipeline_export(pipeline);
    }
#endif
    UFRProbeScope internal;
    NSString* label = [pipeline respondsToSelector:@selector(label)] ? ((id<MTLRenderPipelineState>)pipeline).label : nil;
    NSDictionary* identity = pipeline ? objc_getAssociatedObject(pipeline, &g_ufr_cpp_color_pipeline_identity_key) : nil;
    if (!identity) {
        bool exhausted = g_ufr_cpp_color_pipeline_admissions.load(std::memory_order_relaxed) >= UFRCPPColorMaxPipelineSnapshots;
        identity = @{ @"status": @"UNKNOWN", @"snapshotBudgetExhausted": @(exhausted), @"snapshotCoverageTruncated": @(exhausted),
                      @"scope": @"no cached before-original descriptor provenance; GPU shader execution unverified" };
    }
    NSDictionary* event = @{ @"sequence": @(ufr_cpp_color_next_sequence()), @"object": pipeline ? ufr_cpp_color_pointer(pipeline) : (id)[NSNull null],
                             @"label": ufr_cpp_color_string(label), @"identity": identity };
    [labels addObject:event];
    if (pass->nativeDrawable && !pass->nativeFirstDrawSeen) pass->nativePipeline = pipeline ? event : nil;
}
static void ufr_cpp_color_bind(id encoder, const id<MTLTexture> __unsafe_unretained* textures, NSRange range, bool array)
{
    uint64_t generation = ufr_cpp_color_gate(true); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation) || !ufr_cpp_color_gate(true)) return;
    UFRProbeScope internal; UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation); if (!pass) return;
    NSMutableArray* fragments = pass->record[@"fragments"];
    if (fragments.count >= UFRCPPColorMaxFragments) { ufr_cpp_color_increment(pass->record, @"droppedFragmentEvents"); return; }
    bool invalidRange = range.length > NSUIntegerMax - range.location;
    NSUInteger count = invalidRange ? 0 : std::min<NSUInteger>(range.length, UFRCPPColorMaxTextureSlots - pass->textureSlots);
    NSMutableArray* slots = [NSMutableArray arrayWithCapacity:count];
    for (NSUInteger i = 0; i < count; ++i)
        [slots addObject:@{ @"index": @(range.location + i), @"texture": ufr_cpp_color_texture(textures ? textures[i] : nil) }];
    pass->textureSlots += (unsigned)count;
    const uint64_t bindSequence = ufr_cpp_color_next_sequence();
    if (pass->nativeDrawable && !pass->nativeFirstDrawSeen && range.location == 0 && range.length) {
        pass->nativeSource = nil; pass->nativeSourceMetadata = nil;
        if (!fragments.count && !invalidRange && range.length == 1 && count == 1 && textures && textures[0]) {
            id metadata = slots[0][@"texture"];
            if (ufr_cpp_color_native_shape(metadata, MTLPixelFormatRGBA8Unorm, MTLStorageModePrivate) &&
                textures[0] != pass->nativeDrawable) {
                pass->nativeSource = textures[0]; pass->nativeSourceMetadata = metadata;
                pass->nativeBindSequence = bindSequence;
            }
        }
    }
    [fragments addObject:@{ @"sequence": @(bindSequence), @"atSeconds": @(since_start()),
                            @"kind": array ? @"array" : @"single", @"location": @(range.location), @"length": @(range.length),
                            @"arrayWasNull": @(array && !textures), @"invalidRange": @(invalidRange),
                            @"textures": slots, @"droppedTextures": @(range.length - count) }];
}
static void ufr_cpp_color_draw_returned(id encoder, uint64_t vertices, bool indexed, uint64_t indices, bool indirect,
                                        NSUInteger primitive, NSUInteger start, NSUInteger instances, NSUInteger base)
{
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    if (!ufr_cpp_native_evidence_requested()) return;
    uint64_t generation = ufr_cpp_color_gate(true); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal; UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation);
    if (!pass || !pass->nativeDrawable || pass->nativeFirstDrawSeen) return;
    pass->nativeFirstDrawSeen = true;
    if (indexed || indirect || indices || vertices != 3 || primitive != MTLPrimitiveTypeTriangle ||
        start || instances != 1 || base || !pass->nativeSource || !pass->nativePipeline) {
        pass->nativeSource = nil; pass->nativeSourceMetadata = nil; return;
    }
    pass->nativeFirstDraw = @{ @"slot": @0, @"vertices": @3, @"bindReturned": @YES, @"firstDrawReturned": @YES,
                              @"primitiveType": @(primitive), @"vertexStart": @(start), @"instanceCount": @(instances), @"baseInstance": @(base),
                              @"sourceBindSequence": @(pass->nativeBindSequence),
                              @"firstDrawSequence": @(ufr_cpp_color_next_sequence()),
                              @"pipelineObject": pass->nativePipeline[@"object"],
                              @"pipelineIdentity": pass->nativePipeline[@"identity"] };
#else
    (void)encoder; (void)vertices; (void)indexed; (void)indices; (void)indirect;
    (void)primitive; (void)start; (void)instances; (void)base;
#endif
}
static void ufr_cpp_color_fragment(id encoder, id<MTLTexture> texture, NSUInteger index)
{
    if (ufr_runtime_stopping() || g_probeInternal || !g_ufr_cpp_color_generation.load(std::memory_order_acquire)) return;
    id<MTLTexture> __unsafe_unretained value = texture;
    ufr_cpp_color_bind(encoder, &value, NSMakeRange(index, 1), false);
}
static void ufr_cpp_color_fragments(id encoder, const id<MTLTexture> __unsafe_unretained* textures, NSRange range)
{
    if (ufr_runtime_stopping() || g_probeInternal || !g_ufr_cpp_color_generation.load(std::memory_order_acquire)) return;
    ufr_cpp_color_bind(encoder, textures, range, true);
}
static void ufr_cpp_color_note(id encoder, NSString* text)
{
    uint64_t generation = ufr_cpp_color_gate(true); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation) || !ufr_cpp_color_gate(true)) return;
    UFRProbeScope internal; UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation); if (!pass) return;
    NSMutableArray* names = pass->record[@"debugNames"];
    if (names.count >= UFRCPPColorMaxLabels) { ufr_cpp_color_increment(pass->record, @"droppedDebugNames"); return; }
    [names addObject:@{ @"sequence": @(ufr_cpp_color_next_sequence()), @"text": ufr_cpp_color_string(text) }];
}
static void ufr_cpp_color_end(id encoder)
{
    // Existing selected passes can close after the sampling window expires.
    uint64_t generation = ufr_cpp_color_gate(false); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal; UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation); if (!pass) return;
    pass->ended = true; pass->record[@"ended"] = @YES;
    pass->record[@"endSequence"] = @(ufr_cpp_color_next_sequence());
    pass->record[@"endAtSeconds"] = @(since_start());
    pass->record[@"endLabel"] = ufr_cpp_color_string(((id<MTLRenderCommandEncoder>)encoder).label);
    pass->record[@"originalEndReturned"] = @YES;
}
static void ufr_cpp_color_draw_totals(id encoder, uint64_t draws, uint64_t indexedDraws,
                                    uint64_t indirectDraws, uint64_t vertices, uint64_t indices)
{
    uint64_t generation = ufr_cpp_color_gate(false); if (!generation || !encoder) return;
    auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal; UFRCPPColorAuditPass* pass = ufr_cpp_color_pass(encoder, generation); if (!pass) return;
    // The real end wrapper copies its existing plain counters before releasing
    // them, returns from original endEncoding, then supplies this one snapshot.
    pass->record[@"drawTotals"] = @{ @"draws": @(draws), @"indexedDraws": @(indexedDraws),
                                    @"indirectDraws": @(indirectDraws), @"vertices": @(vertices), @"indices": @(indices),
                                    @"sequence": @(ufr_cpp_color_next_sequence()),
                                    @"boundary": @"original-end-returned" };
}

static NSString* ufr_cpp_color_identity_match(NSDictionary* a, NSDictionary* b)
{
    if (![a isKindOfClass:[NSDictionary class]] || ![b isKindOfClass:[NSDictionary class]]) return nil;
    if ([a[@"object"] isEqual:b[@"object"]]) return @"object";
    for (NSString* key in @[@"gpuResourceID", @"rootGpuResourceID"]) {
        id x = a[key]; id y = b[key];
        if ([x isKindOfClass:[NSNumber class]] && [y isKindOfClass:[NSNumber class]] &&
            [x unsignedLongLongValue] && [x isEqual:y]) return key;
    }
    id x = a[@"rootObject"]; id y = b[@"rootObject"];
    if ([x isKindOfClass:[NSString class]] && [y isKindOfClass:[NSString class]] && [x isEqual:y]) return @"rootObject";
    return nil;
}
static void ufr_cpp_color_edges(NSMutableDictionary* snapshot)
{
    // Derived only from recorded identities and sequence numbers. Root/view
    // matches are alias candidates, not proof of which mip a shader sampled.
    NSMutableArray* edges = [NSMutableArray array]; NSArray* passes = snapshot[@"passes"];
    bool truncated = false;
    for (NSDictionary* consumer in passes) {
        for (NSDictionary* event in consumer[@"fragments"]) {
            uint64_t bindSequence = [event[@"sequence"] unsignedLongLongValue];
            for (NSDictionary* slot in event[@"textures"]) {
                id texture = slot[@"texture"]; if (![texture isKindOfClass:[NSDictionary class]]) continue;
                for (NSDictionary* producer in passes) {
                    if ([producer[@"ordinal"] unsignedIntegerValue] >= [consumer[@"ordinal"] unsignedIntegerValue]) break;
                    if (![producer[@"ended"] boolValue] || [producer[@"endSequence"] unsignedLongLongValue] >= bindSequence) continue;
                    for (NSDictionary* attachment in producer[@"attachments"][@"colors"]) {
                        for (NSString* key in @[@"texture", @"resolveTexture"]) {
                            NSString* match = ufr_cpp_color_identity_match(attachment[key], texture); if (!match) continue;
                            if (edges.count >= UFRCPPColorMaxEdges) { truncated = true; goto finished; }
                            [edges addObject:@{ @"producerPass": producer[@"ordinal"], @"consumerPass": consumer[@"ordinal"],
                                                @"producerAttachment": key, @"producerColorIndex": attachment[@"index"],
                                                @"producerEndSequence": producer[@"endSequence"], @"bindingSequence": event[@"sequence"],
                                                @"fragmentIndex": slot[@"index"], @"identityMatch": match,
                                                @"rootAliasCandidate": @([match hasPrefix:@"root"]), @"closedBeforeBind": @YES }];
                        }
                    }
                }
            }
        }
    }
finished:
    snapshot[@"consumptionEdges"] = edges;
    snapshot[@"consumptionEdgesTruncated"] = @(truncated);
    snapshot[@"interpretation"] = @"closed attachment-to-fragment identity observations; scene/UI semantics and shader subresources require review";
}
static NSString* ufr_cpp_color_status_name(MTLCommandBufferStatus status)
{
    switch (status) {
        case MTLCommandBufferStatusNotEnqueued: return @"notEnqueued";
        case MTLCommandBufferStatusEnqueued: return @"enqueued";
        case MTLCommandBufferStatusCommitted: return @"committed";
        case MTLCommandBufferStatusScheduled: return @"scheduled";
        case MTLCommandBufferStatusCompleted: return @"completed";
        case MTLCommandBufferStatusError: return @"error";
        default: return @"unknown";
    }
}
static void ufr_cpp_color_write(NSDictionary* completedSnapshot, uint64_t generation, uint64_t sequence)
{
    if (ufr_runtime_stopping() || g_probeInternal || !ufr_cpp_color_current(generation)) return;
    UFRProbeScope internal;
    @autoreleasepool {
        NSMutableDictionary* snapshot = [completedSnapshot mutableCopy]; ufr_cpp_color_edges(snapshot);
        NSError* error = nil;
        NSData* data = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
        if (data.length > UFRCPPColorMaxJSON) {
            // A hard output bound also covers unusual UTF-16 label contents.
            snapshot[@"outputTruncated"] = @YES; snapshot[@"untruncatedJSONBytes"] = @(data.length);
            snapshot[@"passes"] = @[]; snapshot[@"consumptionEdges"] = @[];
            snapshot[@"consumptionEdgesTruncated"] = @YES;
            data = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
        }
        if (!ufr_cpp_color_current(generation) || !data || data.length > UFRCPPColorMaxJSON) return;
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-cpp-color-%@-%d-%llu.json", snapshot[@"tag"], getpid(), (unsigned long long)sequence]];
        if (!ufr_cpp_color_current(generation)) return;
        BOOL saved = [data writeToFile:path options:NSDataWritingAtomic error:&error];
        if (!ufr_runtime_stopping()) ULog("[CPP-COLOR] complete saved=%d passes=%lu path=%s error=%s", saved,
            (unsigned long)[snapshot[@"passes"] count], path.fileSystemRepresentation, error.description.UTF8String ?: "none");
    }
}
static NSDictionary* ufr_cpp_color_native_final(UFRCPPColorAuditFrame* frame,
                                               id<MTLTexture>* source, id<MTLTexture>* drawable)
{
    // Caller holds the audit mutex/internal scope. This is cached CPU metadata
    // only; no Metal getter or command is issued while that lock is held.
    if (!frame->nativeEvidence || frame->nativeAuxInvalid || frame->nativeAuxOpen ||
        [frame->record[@"droppedPasses"] unsignedIntegerValue]) return nil;
    UFRCPPColorAuditPass* final = nil;
    for (UFRCPPColorAuditPass* pass in frame->passes) {
        if (!pass->ended || ![pass->record[@"originalEndReturned"] boolValue]) return nil;
        if (pass->nativeDrawable) { if (final) return nil; final = pass; }
    }
    if (!final || !final->nativeSource || !final->nativeFirstDraw || !final->nativeSourceMetadata ||
        [final->record[@"droppedFragmentEvents"] unsignedIntegerValue]) return nil;
    UFRCPPColorAuditPass* producer = nil;
    for (UFRCPPColorAuditPass* pass in frame->passes) {
        if (pass == final) break;
        id attachments = pass->record[@"attachments"];
        id colors = [attachments isKindOfClass:[NSDictionary class]] ? attachments[@"colors"] : nil;
        if (![colors isKindOfClass:[NSArray class]]) continue;
        for (id attachment in colors) {
            if (![attachment isKindOfClass:[NSDictionary class]]) continue;
            for (NSString* key in @[@"texture", @"resolveTexture"]) {
                id metadata = attachment[key];
                if ([metadata isKindOfClass:[NSDictionary class]] &&
                    [metadata[@"object"] isEqual:final->nativeSourceMetadata[@"object"]]) producer = pass;
            }
        }
    }
    if (!producer || !producer->ended || ![producer->record[@"originalEndReturned"] boolValue]) return nil;
    uint64_t producerEnd = [producer->record[@"endSequence"] unsignedLongLongValue];
    uint64_t firstDraw = [final->nativeFirstDraw[@"firstDrawSequence"] unsignedLongLongValue];
    uint64_t finalEnd = [final->record[@"endSequence"] unsignedLongLongValue];
    if (!producerEnd || producerEnd >= final->nativeBindSequence || final->nativeBindSequence >= firstDraw || firstDraw >= finalEnd) return nil;
    NSMutableDictionary* closure = [final->nativeFirstDraw mutableCopy];
    closure[@"schema"] = @"ufr.cpp-native-observer.v1";
    closure[@"allEncodersClosed"] = @YES; closure[@"endReturned"] = @YES;
    closure[@"producerEndReturned"] = @YES;
    closure[@"producerOrdinal"] = producer->record[@"ordinal"];
    closure[@"producerEndSequence"] = @(producerEnd); closure[@"endSequence"] = @(finalEnd);
    closure[@"passOrdinal"] = final->record[@"ordinal"];
    closure[@"renderPassCount"] = @(frame->passes.count); closure[@"auxEncoderCount"] = @(frame->nativeAuxTotal);
    closure[@"source"] = final->nativeSourceMetadata;
    closure[@"drawable"] = final->record[@"attachments"][@"colors"][0][@"texture"];
    *source = final->nativeSource; *drawable = final->nativeDrawable;
    return [closure copy];
}

static void ufr_cpp_color_commit(id commandBuffer)
{
    uint64_t generation = ufr_cpp_color_gate(false); if (!generation || !commandBuffer) return;
    UFRCPPColorAuditFrame* frame = nil;
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    id<MTLTexture> nativeSource = nil, nativeDrawable = nil;
    NSDictionary* nativeClosure = nil;
#endif
    {
        auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
        if (!ufr_cpp_color_current(generation)) return;
        UFRProbeScope internal;
        frame = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_color_frame_key);
        if (!frame || frame->generation != generation || !frame->record || frame->committed ||
            ![commandBuffer respondsToSelector:@selector(addCompletedHandler:)]) return;
        frame->committed = true;
        frame->record[@"commit"] = @{ @"sequence": @(ufr_cpp_color_next_sequence()), @"atSeconds": @(since_start()),
                                     @"boundary": @"before-original-commit", @"handlerRegistered": @YES,
                                     @"statusBeforeOriginal": @(((id<MTLCommandBuffer>)commandBuffer).status),
                                     @"windowExpired": @(since_start() > frame->until) };
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
        nativeClosure = ufr_cpp_color_native_final(frame, &nativeSource, &nativeDrawable);
        if (nativeClosure) frame->record[@"nativeReadbackObservation"] = nativeClosure;
#endif
        for (UFRCPPColorAuditPass* pass in frame->passes) {
            pass->nativeSource = nil; pass->nativeDrawable = nil;
            pass->nativeSourceMetadata = nil; pass->nativePipeline = nil; pass->nativeFirstDraw = nil;
        }
    }
    if (!ufr_cpp_color_current(generation)) return;
    {
    UFRProbeScope internal;
    [(id<MTLCommandBuffer>)commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completedBuffer) {
        if (ufr_runtime_stopping() || g_probeInternal || !ufr_cpp_color_current(generation)) return;
        NSDictionary* snapshot = nil;
        uint64_t sequence = frame->sequence;
        {
            auto& state = ufr_cpp_color_state(); std::lock_guard<std::mutex> lock(state.mutex);
            if (!ufr_cpp_color_current(generation) || !frame->record || frame->completed) return;
            UFRProbeScope completionScope;
            MTLCommandBufferStatus status = completedBuffer.status;
            NSError* error = completedBuffer.error;
            double start = completedBuffer.GPUStartTime, end = completedBuffer.GPUEndTime;
            bool valid = std::isfinite(start) && std::isfinite(end) && start > 0 && end >= start;
            NSMutableDictionary* completion = [@{
                @"sequence": @(ufr_cpp_color_next_sequence()), @"atSeconds": @(since_start()),
                @"status": @(status), @"statusName": ufr_cpp_color_status_name(status),
                @"error": error ? @{ @"domain": ufr_cpp_color_string(error.domain), @"code": @(error.code),
                                    @"description": ufr_cpp_color_string(error.localizedDescription) } : (id)[NSNull null],
                @"gpuStartTime": std::isfinite(start) ? @(start) : (id)[NSNull null],
                @"gpuEndTime": std::isfinite(end) ? @(end) : (id)[NSNull null],
                @"gpuTimingValid": @(valid), @"power": ufr_cpp_color_power()
            } mutableCopy];
            if (valid) completion[@"gpuDurationSeconds"] = @(end - start);
            frame->completed = true; frame->record[@"completion"] = completion;
            snapshot = [frame->record copy];
        }
        if (!ufr_cpp_color_current(generation)) return;
        dispatch_async(ufr_diagnostics_queue(), ^{ ufr_cpp_color_write(snapshot, generation, sequence); });
    }];
    }
#if defined(UFR_CPP_NATIVE_EVIDENCE_API)
    // The helper's note is CPU-only and takes ownership outside the audit
    // mutex/internal scope. Its later pre-original-commit hook encodes blits.
    if (nativeClosure && ufr_cpp_color_current(generation) && ufr_cpp_native_evidence_requested())
        ufr_cpp_native_evidence_note_final(commandBuffer, nativeSource, nativeDrawable, nativeClosure);
#endif
}
