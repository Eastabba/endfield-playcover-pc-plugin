// Metal spatial upscaling bridge and per-frame state machine.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <limits>
#include <mutex>
#include <unistd.h>
#include <dlfcn.h>

#define UFR_CPP_SPATIAL_CONTINUOUS_API 1
#define UFR_CPP_SPATIAL_PERSISTENT_API 1

// Manually armed, default-OFF Metal 3 graft. The caller owns the genuine
// factory/bind/end/commit hooks and supplies UFRProbeScope, g_probeInternal,
// ufr_runtime_stopping(), since_start(), and the existing diagnostics queue.
// Include the optional, independently bounded evidence helper before this file.
static dispatch_queue_t ufr_diagnostics_queue(void);
static bool ufr_cpp_spatial_poison_output(id commandBuffer, id<MTLTexture> output);

static constexpr unsigned UFRCPPSpatialMaxFrames = 3;
static constexpr unsigned UFRCPPSpatialMaxCreated = 32;
static constexpr unsigned UFRCPPSpatialMaxEncoders = 256;
static constexpr unsigned UFRCPPSpatialMaxLaterBindings = 8;
static constexpr unsigned UFRCPPSpatialPassObservationLimit = 8;
static constexpr unsigned UFRCPPSpatialMaxTransitionPassThrough = 8;
static constexpr double UFRCPPSpatialTransitionSeconds = 0.5;
static constexpr NSUInteger UFRCPPSpatialMaxJSON = 4 * 1024 * 1024;
// The original bounded research fixture used a fixed 2/3 source.  Keep those
// constants as the fixture default, but let the production path bind the
// genuine scaler to the live native-output geometry (for this build: 75% of
// 3024x1890 = 2268x1418).  The values are atomic because Metal callbacks can
// observe them while the main-thread controller re-arms a new generation.
static constexpr NSUInteger UFRCPPSpatialInputWidth = 2016, UFRCPPSpatialInputHeight = 1260;
static constexpr NSUInteger UFRCPPSpatialOutputWidth = 3024, UFRCPPSpatialOutputHeight = 1890;
static std::atomic<NSUInteger> g_ufr_cpp_spatial_input_width{UFRCPPSpatialInputWidth};
static std::atomic<NSUInteger> g_ufr_cpp_spatial_input_height{UFRCPPSpatialInputHeight};
static std::atomic<NSUInteger> g_ufr_cpp_spatial_output_width{UFRCPPSpatialOutputWidth};
static std::atomic<NSUInteger> g_ufr_cpp_spatial_output_height{UFRCPPSpatialOutputHeight};
static NSUInteger ufr_cpp_spatial_input_width(void)
{ return g_ufr_cpp_spatial_input_width.load(std::memory_order_acquire); }
static NSUInteger ufr_cpp_spatial_input_height(void)
{ return g_ufr_cpp_spatial_input_height.load(std::memory_order_acquire); }
static NSUInteger ufr_cpp_spatial_output_width(void)
{ return g_ufr_cpp_spatial_output_width.load(std::memory_order_acquire); }
static NSUInteger ufr_cpp_spatial_output_height(void)
{ return g_ufr_cpp_spatial_output_height.load(std::memory_order_acquire); }
static void ufr_cpp_spatial_set_dimensions(NSUInteger inputWidth, NSUInteger inputHeight,
                                           NSUInteger outputWidth, NSUInteger outputHeight)
{
    if (inputWidth < 64 || inputHeight < 64 || outputWidth < 64 || outputHeight < 64 ||
        inputWidth > outputWidth || inputHeight > outputHeight) return;
    g_ufr_cpp_spatial_input_width.store(inputWidth, std::memory_order_release);
    g_ufr_cpp_spatial_input_height.store(inputHeight, std::memory_order_release);
    g_ufr_cpp_spatial_output_width.store(outputWidth, std::memory_order_release);
    g_ufr_cpp_spatial_output_height.store(outputHeight, std::memory_order_release);
}
static std::atomic<unsigned> g_ufr_cpp_spatial_retained{0};
static std::atomic<unsigned> g_ufr_cpp_spatial_leases{0};

struct UFRCPPSpatialCounters {
    uint64_t selected = 0, encoded = 0, applied = 0, committed = 0, completed = 0, errors = 0;
    uint64_t nativePassThroughCandidates = 0;
    uint64_t transitionPassThroughCandidates = 0;
    uint64_t unsupportedPassThroughCandidates = 0;
    uint64_t successfulFXCompleted = 0;
    uint64_t poolFactoryCount = 0, outputCount = 0, reuse = 0, peakInFlight = 0, gpuTimingValidCount = 0;
    std::atomic<uint64_t> inFlight{0}, dropped{0};
    double gpuDurationTotalSeconds = 0, gpuDurationMaxSeconds = 0, gpuStartTime = 0, gpuEndTime = 0;
};
struct UFRCPPSpatialLifecycle { std::atomic<bool> completionClaimed{false}; };
// Fixed CPU breadcrumbs, retaining no textures or encoders. A late failure
// must remain diagnosable after the first-three detailed traces are spent.
struct UFRCPPSpatialPassObservation {
    uint64_t encoderIndex, draws, indexedDraws, indirectDraws, vertices, indices;
    uintptr_t texture;
    NSUInteger width, height, pixelFormat, storageMode, usage;
    bool render, closed, strictScaledAttachment, strictNativeAttachment, strictTransitionAttachment;
};
@interface UFRCPPSpatialSummary : NSObject {
@public
    __strong NSString* tag;
    __strong NSDictionary* firstFailure;
    __strong NSDictionary* firstUnsupported;
    __strong NSDictionary* lastUnsupported;
    uint64_t generation;
    uint64_t lastObservedPathSequence;
    uint64_t lastNativeCandidateFrameSequence, lastSuccessfulFXCompletedFrameSequence;
    uint64_t lastTransitionCandidateFrameSequence;
    uint64_t lastUnsupportedCandidateFrameSequence;
    unsigned transitionPassThroughStreak;
    double lastNativeCandidateAtSeconds;
    double lastUnsupportedAtSeconds;
    double lastUnsupportedRecordAtSeconds;
    double notBefore, until;
    bool cancelled, persistent, nativePassThroughPath, transitionPassThroughPath, unsupportedPassThroughPath;
    UFRCPPSpatialCounters counters;
}
@end
@implementation UFRCPPSpatialSummary
@end

// A work object is exclusively owned by one frame until its actual completion.
// The state may own only completed, idle objects; it never owns in-flight work.
@interface UFRCPPSpatialWork : NSObject {
@public
    __strong id<MTLDevice> device;
    __strong id scaler;
    __strong id<MTLTexture> output;
    NSUInteger inputWidth, inputHeight, outputWidth, outputHeight;
    MTLPixelFormat inputFormat, outputFormat;
}
@end
@implementation UFRCPPSpatialWork
@end

@class UFRCPPSpatialFrame;
@interface UFRCPPSpatialEncoder : NSObject {
@public
    __weak UFRCPPSpatialFrame* frame;
    __strong id<MTLTexture> producer;
    __strong NSDictionary* producerMetadata;
    uint64_t generation, beginSequence;
    unsigned ordinal, observationIndex;
    bool render, final, ended, nativeProducer;
}
@end
@implementation UFRCPPSpatialEncoder
@end

@interface UFRCPPSpatialFrame : NSObject {
@public
    __weak id commandBuffer;
    __weak UFRCPPSpatialEncoder* encoders[UFRCPPSpatialMaxEncoders];
    __strong id<MTLTexture> candidate, source, output, drawable;
    __strong id scaler;
    __strong NSDictionary* candidateEnd;
    __strong NSMutableDictionary* record;
    __strong UFRCPPSpatialWork* work;
    __strong UFRCPPSpatialSummary* summary;
    uint64_t generation, sequence;
    uintptr_t pendingDescriptor;
    unsigned encoderCount, renderCount, openEncoders;
    unsigned leaseBit;
    bool selected, encoded, retainUntilCompletion, handlerRegistered, resourceCounted;
    bool firstFragmentSeen, prepared, applied, finalClosed, committed, completed;
    bool continuous, candidateClosed, detail, failureCounted, unsupported;
    UFRCPPSpatialLifecycle lifecycle;
    UFRCPPSpatialPassObservation recentPasses[UFRCPPSpatialPassObservationLimit];
}
@end
static void ufr_cpp_spatial_release_lease(UFRCPPSpatialFrame* frame)
{
    unsigned bit = frame->leaseBit;
    if (!bit) return;
    frame->leaseBit = 0; frame->resourceCounted = false;
    if (frame->summary) frame->summary->counters.inFlight.fetch_sub(1, std::memory_order_release);
    g_ufr_cpp_spatial_retained.fetch_sub(1, std::memory_order_release);
    g_ufr_cpp_spatial_leases.fetch_and(~bit, std::memory_order_release);
}
static bool ufr_cpp_spatial_acquire_lease(UFRCPPSpatialFrame* frame)
{
    unsigned mask = g_ufr_cpp_spatial_leases.load(std::memory_order_acquire);
    for (;;) {
        unsigned freeBits = (~mask) & ((1u << UFRCPPSpatialMaxFrames) - 1);
        if (!freeBits) return false;
        unsigned bit = freeBits & (0u - freeBits);
        if (!g_ufr_cpp_spatial_leases.compare_exchange_weak(mask, mask | bit, std::memory_order_acq_rel)) continue;
        frame->leaseBit = bit; frame->resourceCounted = true;
        g_ufr_cpp_spatial_retained.fetch_add(1, std::memory_order_relaxed);
        if (frame->summary) {
            auto& c = frame->summary->counters;
            uint64_t count = c.inFlight.fetch_add(1, std::memory_order_relaxed) + 1;
            c.peakInFlight = std::max(c.peakInFlight, count);
        }
        return true;
    }
}
@implementation UFRCPPSpatialFrame
- (void)dealloc
{
    // A CB dropped without completing must not strand the global counter. No
    // state lock here: a frame may deallocate while an arm holds that mutex.
    if (summary && selected && !completed) summary->counters.dropped.fetch_add(1, std::memory_order_relaxed);
    ufr_cpp_spatial_release_lease(self);
}
@end

@interface UFRCPPSpatialDrawableToken : NSObject {
@public
    uint64_t generation;
}
@end
@implementation UFRCPPSpatialDrawableToken
@end

struct UFRCPPSpatialState {
    std::mutex mutex;
    uint64_t nextGeneration = 0;
    unsigned createdCount = 0, selectedCount = 0, drawableCount = 0;
    __strong NSString* tag = nil;
    __strong NSDictionary* arm = nil;
    __strong UFRCPPSpatialSummary* summary = nil;
    __strong UFRCPPSpatialWork* idle[UFRCPPSpatialMaxFrames] = {};
    __weak UFRCPPSpatialFrame* frames[UFRCPPSpatialMaxCreated] = {};
    __weak id<MTLTexture> drawables[UFRCPPSpatialMaxCreated] = {};
};
static std::atomic<uint64_t> g_ufr_cpp_spatial_generation{0}, g_ufr_cpp_spatial_sequence{0};
static std::atomic<unsigned> g_ufr_cpp_spatial_remaining{0};
static std::atomic<double> g_ufr_cpp_spatial_not_before{0}, g_ufr_cpp_spatial_until{0};
static std::atomic<bool> g_ufr_cpp_spatial_failed{false};
static std::atomic<bool> g_ufr_cpp_spatial_continuous{false};
static char g_ufr_cpp_spatial_frame_key, g_ufr_cpp_spatial_encoder_key, g_ufr_cpp_spatial_drawable_key;

static UFRCPPSpatialState& ufr_cpp_spatial_state()
{
    // Process lifetime: stopping/late cleanup never queries a destroyed mutex.
    static auto* state = new UFRCPPSpatialState;
    return *state;
}
static uint64_t ufr_cpp_spatial_sequence()
{ return g_ufr_cpp_spatial_sequence.fetch_add(1, std::memory_order_relaxed) + 1; }
static uint64_t ufr_cpp_spatial_gate(bool requireWindow, bool requireHealthy = true)
{
    if (ufr_runtime_stopping() || g_probeInternal) return 0;
    uint64_t generation = g_ufr_cpp_spatial_generation.load(std::memory_order_acquire);
    if (!generation) return 0; // No ObjC, association, lock, allocation, or GPU.
    if (requireHealthy && g_ufr_cpp_spatial_failed.load(std::memory_order_acquire)) return 0;
    double now = since_start();
    if (!std::isfinite(now) || now > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed) ||
        (requireWindow && now < g_ufr_cpp_spatial_not_before.load(std::memory_order_relaxed))) return 0;
    return generation;
}
static bool ufr_cpp_spatial_current(uint64_t generation)
{
    return !ufr_runtime_stopping() && generation &&
        generation == g_ufr_cpp_spatial_generation.load(std::memory_order_acquire);
}
static bool ufr_cpp_spatial_failed()
{ return g_ufr_cpp_spatial_failed.load(std::memory_order_acquire); }
static NSString* ufr_cpp_spatial_pointer(id object)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)object]; }
static NSString* ufr_cpp_spatial_string(NSString* value)
{
    if (![value isKindOfClass:[NSString class]]) return @"unknown";
    if (value.length <= 96) return [value copy];
    NSUInteger count = 96; unichar last = [value characterAtIndex:count - 1];
    if (last >= 0xD800 && last <= 0xDBFF) --count;
    return [value substringToIndex:count];
}
static id ufr_cpp_spatial_class_image(id object)
{
    const char* path = object ? class_getImageName(object_getClass(object)) : nullptr;
    return path ? (id)ufr_cpp_spatial_string([NSString stringWithUTF8String:path]) : (id)[NSNull null];
}
static id ufr_cpp_spatial_resource_id(id<MTLTexture> texture)
{
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        if ([texture respondsToSelector:@selector(gpuResourceID)]) return @(texture.gpuResourceID._impl);
    }
    return [NSNull null];
}
static id ufr_cpp_spatial_texture(id<MTLTexture> texture)
{
    if (!texture) return [NSNull null];
    return @{ @"object": ufr_cpp_spatial_pointer(texture), @"gpuResourceID": ufr_cpp_spatial_resource_id(texture),
              @"width": @(texture.width), @"height": @(texture.height), @"depth": @(texture.depth),
              @"pixelFormat": @(texture.pixelFormat), @"usage": @(texture.usage), @"storageMode": @(texture.storageMode),
              @"sampleCount": @(texture.sampleCount), @"textureType": @(texture.textureType),
              @"mipmapLevelCount": @(texture.mipmapLevelCount), @"arrayLength": @(texture.arrayLength),
              @"hazardTrackingMode": @(texture.hazardTrackingMode), @"device": ufr_cpp_spatial_pointer(texture.device) };
}
static NSDictionary* ufr_cpp_spatial_power()
{
    NSProcessInfo* info = [NSProcessInfo processInfo]; id lowPower = @"unknown", thermal = @"unknown";
    if (@available(macOS 12.0, iOS 9.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(isLowPowerModeEnabled)]) lowPower = @(info.lowPowerModeEnabled);
    }
    if (@available(macOS 10.10.3, iOS 11.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(thermalState)]) thermal = @(info.thermalState);
    }
    return @{ @"source": @"NSProcessInfo-public", @"observedAtSeconds": @(since_start()),
              @"observedAtUnix": @([[NSDate date] timeIntervalSince1970]),
              @"lowPowerModeEnabled": lowPower, @"thermalState": thermal };
}
static bool ufr_cpp_spatial_plain_2d(id<MTLTexture> texture)
{
    // Exact objects only: no resource-ID, parent/root, label, or alias fallback.
    for (NSString* name in @[@"width", @"height", @"depth", @"arrayLength", @"mipmapLevelCount", @"sampleCount",
                             @"textureType", @"pixelFormat", @"usage", @"storageMode", @"hazardTrackingMode",
                             @"parentTexture", @"buffer", @"device"])
        if (![texture respondsToSelector:NSSelectorFromString(name)]) return false;
    return texture && texture.textureType == MTLTextureType2D && texture.depth == 1 && texture.arrayLength == 1 &&
        texture.mipmapLevelCount == 1 && texture.sampleCount == 1 && !texture.parentTexture && !texture.buffer &&
        texture.storageMode != MTLStorageModeMemoryless && texture.hazardTrackingMode != MTLHazardTrackingModeUntracked;
}
static bool ufr_cpp_spatial_source_at_size(id<MTLTexture> texture, id<MTLDevice> device,
                                          NSUInteger width, NSUInteger height,
                                          MTLPixelFormat format = MTLPixelFormatRGBA8Unorm)
{
    return ufr_cpp_spatial_plain_2d(texture) && texture.width == width &&
        texture.height == height && texture.pixelFormat == format &&
        texture.storageMode == MTLStorageModePrivate && texture.device == device &&
        (texture.usage & (MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget)) ==
            (MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget);
}
static bool ufr_cpp_spatial_source(id<MTLTexture> texture, id<MTLDevice> device)
{
    return ufr_cpp_spatial_source_at_size(texture, device, ufr_cpp_spatial_input_width(),
                                          ufr_cpp_spatial_input_height());
}
static bool ufr_cpp_spatial_native_source(id<MTLTexture> texture, id<MTLDevice> device)
{
    // The observed native ESC transition uses RGBA71, while its stable menu
    // uses RGBA70. Both are forwarded unchanged; Spatial's 2K input remains
    // strictly RGBA70 and its color processing descriptor is untouched.
    return ufr_cpp_spatial_source_at_size(texture, device, ufr_cpp_spatial_output_width(),
                                          ufr_cpp_spatial_output_height(), MTLPixelFormatRGBA8Unorm) ||
           ufr_cpp_spatial_source_at_size(texture, device, ufr_cpp_spatial_output_width(),
                                          ufr_cpp_spatial_output_height(), MTLPixelFormatRGBA8Unorm_sRGB);
}
static bool ufr_cpp_spatial_attachment(MTLRenderPassDescriptor* descriptor, NSUInteger width, NSUInteger height)
{
    if (!descriptor) return false;
    MTLRenderPassColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
    if (!color.texture || color.level || color.slice || color.depthPlane || color.resolveTexture ||
        color.storeAction != MTLStoreActionStore) return false;
    for (NSUInteger i = 1; i < 8; ++i)
        if (descriptor.colorAttachments[i].texture || descriptor.colorAttachments[i].resolveTexture) return false;
    if ((descriptor.renderTargetWidth && descriptor.renderTargetWidth != width) ||
        (descriptor.renderTargetHeight && descriptor.renderTargetHeight != height) || descriptor.renderTargetArrayLength > 1) return false;
    for (MTLRenderPassAttachmentDescriptor* depth in @[descriptor.depthAttachment, descriptor.stencilAttachment]) {
        if (depth.texture && (depth.texture.width != width || depth.texture.height != height || depth.texture.sampleCount != 1 ||
                              depth.texture.device != color.texture.device || depth.level || depth.slice || depth.depthPlane || depth.resolveTexture)) return false;
    }
    return true;
}
static void ufr_cpp_spatial_clear_resources(UFRCPPSpatialFrame* frame)
{
    frame->candidate = nil; frame->candidateEnd = nil;
    frame->candidateClosed = false;
    frame->source = nil; frame->output = nil; frame->drawable = nil; frame->scaler = nil; frame->work = nil;
    for (unsigned i = 0; i < frame->encoderCount; ++i) {
        UFRCPPSpatialEncoder* token = frame->encoders[i];
        if (token) { token->producer = nil; token->producerMetadata = nil; }
    }
    ufr_cpp_spatial_release_lease(frame);
}
static NSArray* ufr_cpp_spatial_pass_observations(UFRCPPSpatialFrame* frame)
{
    NSMutableArray* result = [NSMutableArray array];
    if (!frame || !frame->continuous) return result;
    const unsigned first = frame->encoderCount > UFRCPPSpatialPassObservationLimit
        ? frame->encoderCount - UFRCPPSpatialPassObservationLimit : 0;
    for (unsigned i = first; i < frame->encoderCount; ++i) {
        const auto& p = frame->recentPasses[i % UFRCPPSpatialPassObservationLimit];
        if (p.encoderIndex != i) continue;
        [result addObject:@{ @"encoderIndex": @(p.encoderIndex), @"kind": p.render ? @"render" : @"aux",
            @"closed": @(p.closed), @"texture": [NSString stringWithFormat:@"0x%llx", (unsigned long long)p.texture],
            @"width": @(p.width), @"height": @(p.height), @"pixelFormat": @(p.pixelFormat),
            @"storageMode": @(p.storageMode), @"usage": @(p.usage),
            @"strictScaledAttachment": @(p.strictScaledAttachment), @"strictNativeAttachment": @(p.strictNativeAttachment),
            @"strictTransitionAttachment": @(p.strictTransitionAttachment),
            @"draws": @(p.draws), @"indexedDraws": @(p.indexedDraws), @"indirectDraws": @(p.indirectDraws),
            @"vertices": @(p.vertices), @"indices": @(p.indices) }];
    }
    return result;
}
static bool ufr_cpp_spatial_return_transition(UFRCPPSpatialFrame* frame, double now)
{
    // The observed ESC return submits only these three small RG11B10Float
    // fullscreen passes before its drawable. It has no same-CB scene input.
    // Forward that narrow, recent-native transition without attempting FX;
    // never infer native pixels, fetch history, or exempt an arbitrary CB.
    UFRCPPSpatialSummary* s = frame->summary;
    if (!frame->continuous || !s || frame->selected || frame->encoded || frame->handlerRegistered || frame->leaseBit ||
        frame->candidate || frame->openEncoders || frame->encoderCount != 3 || frame->renderCount != 3 ||
        !s->lastNativeCandidateFrameSequence || s->lastNativeCandidateFrameSequence >= frame->sequence ||
        !std::isfinite(now) || now < s->lastNativeCandidateAtSeconds ||
        now - s->lastNativeCandidateAtSeconds > UFRCPPSpatialTransitionSeconds ||
        s->transitionPassThroughStreak >= UFRCPPSpatialMaxTransitionPassThrough) return false;
    const NSUInteger widths[] = {256, 32, 128}, heights[] = {64, 32, 128};
    for (unsigned i = 0; i < 3; ++i) {
        const auto& p = frame->recentPasses[i];
        if (p.encoderIndex != i || !p.render || !p.closed || !p.strictTransitionAttachment ||
            p.width != widths[i] || p.height != heights[i] || p.pixelFormat != MTLPixelFormatRG11B10Float ||
            p.draws != 1 || p.vertices != 3 || p.indexedDraws || p.indirectDraws || p.indices) return false;
    }
    return true;
}
static bool ufr_cpp_spatial_skip_unmodified(UFRCPPSpatialFrame* frame, id<MTLCommandBuffer> commandBuffer)
{
    // Continuous mode is an optional graft onto a game's changing render graph.
    // An unrecognized original path is ineligible for FX, not a GPU failure.
    // This branch runs before selection, handlers, leases, setup, poison or
    // encoding and skips the entire untouched CB. Never use it as recovery
    // after any FX operation; all existing post-selection failures stay fatal.
    if (!frame->continuous || !frame->summary || frame->selected || frame->encoded || frame->prepared ||
        frame->applied || frame->retainUntilCompletion || frame->handlerRegistered || frame->leaseBit ||
        frame->pendingDescriptor || frame->source || frame->output || frame->work || frame->scaler ||
        frame->openEncoders || commandBuffer.status != MTLCommandBufferStatusNotEnqueued) return false;
    UFRCPPSpatialSummary* s = frame->summary;
    const double now = since_start();
    if (!s->firstUnsupported || !s->lastUnsupported || now - s->lastUnsupportedRecordAtSeconds >= 0.5) {
        NSDictionary* record = @{
            @"reason": @"unsupported-original-render-path", @"frameSequence": @(frame->sequence),
            @"atSeconds": @(now), @"unmodified": @YES,
            @"selected": @NO, @"encoded": @NO, @"prepared": @NO, @"applied": @NO,
            @"handlerRegistered": @NO, @"leaseAcquired": @NO, @"openEncoders": @(frame->openEncoders),
            @"encoderCount": @(frame->encoderCount), @"candidatePresent": @(frame->candidate != nil),
            @"candidateClosed": @(frame->candidateClosed),
            @"passObservationLimit": @(UFRCPPSpatialPassObservationLimit),
            @"recentPasses": ufr_cpp_spatial_pass_observations(frame)
        };
        if (!s->firstUnsupported) s->firstUnsupported = record;
        s->lastUnsupported = record;
        s->lastUnsupportedRecordAtSeconds = now;
    }
    frame->unsupported = true;
    ++s->counters.unsupportedPassThroughCandidates;
    if (frame->sequence >= s->lastUnsupportedCandidateFrameSequence) s->lastUnsupportedAtSeconds = since_start();
    s->lastUnsupportedCandidateFrameSequence = std::max(s->lastUnsupportedCandidateFrameSequence, frame->sequence);
    if (frame->sequence >= s->lastObservedPathSequence) {
        s->lastObservedPathSequence = frame->sequence;
        s->nativePassThroughPath = false; s->transitionPassThroughPath = false; s->unsupportedPassThroughPath = true;
    }
    ufr_cpp_spatial_clear_resources(frame);
    return true;
}
static void ufr_cpp_spatial_fail(UFRCPPSpatialFrame* frame, NSString* reason)
{
    uint64_t generation = frame ? frame->generation : g_ufr_cpp_spatial_generation.load(std::memory_order_acquire);
    if (!ufr_cpp_spatial_current(generation)) {
        if (frame && !frame->retainUntilCompletion) ufr_cpp_spatial_clear_resources(frame);
        return;
    }
    g_ufr_cpp_spatial_failed.store(true, std::memory_order_release);
    if (frame && frame->summary && !frame->failureCounted) {
        frame->failureCounted = true; ++frame->summary->counters.errors;
    } else if (!frame && ufr_cpp_spatial_state().summary &&
               ufr_cpp_spatial_state().summary->generation == generation) {
        ++ufr_cpp_spatial_state().summary->counters.errors;
    }
    UFRCPPSpatialSummary* summary = frame ? frame->summary : ufr_cpp_spatial_state().summary;
    if (summary && summary->generation == generation && !summary->firstFailure) {
        // Preserve one bounded CPU-only reason even after the first-three JSON
        // budget is exhausted. No texture/CB property or GPU query is needed.
        summary->firstFailure = @{
            @"reason": ufr_cpp_spatial_string(reason), @"sequence": @(ufr_cpp_spatial_sequence()),
            @"atSeconds": @(since_start()), @"frameSequence": @(frame ? frame->sequence : 0),
            @"selected": @(frame && frame->selected), @"encoded": @(frame && frame->encoded),
            @"prepared": @(frame && frame->prepared), @"applied": @(frame && frame->applied),
            @"committed": @(frame && frame->committed),
            @"openEncoders": @(frame ? frame->openEncoders : 0),
            @"encoderCount": @(frame ? frame->encoderCount : 0),
            @"candidatePresent": @(frame && frame->candidate), @"candidateClosed": @(frame && frame->candidateClosed),
            @"passObservationLimit": @(UFRCPPSpatialPassObservationLimit),
            @"recentPasses": ufr_cpp_spatial_pass_observations(frame)
        };
    }
    if (frame && frame->record && !frame->record[@"failure"])
        frame->record[@"failure"] = @{ @"reason": ufr_cpp_spatial_string(reason),
                                      @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()) };
    if (frame && !frame->retainUntilCompletion) ufr_cpp_spatial_clear_resources(frame);
}
static UFRCPPSpatialFrame* ufr_cpp_spatial_frame(id commandBuffer, uint64_t generation)
{
    id raw = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_spatial_frame_key);
    if (!raw || ![raw isKindOfClass:[UFRCPPSpatialFrame class]]) return nil;
    UFRCPPSpatialFrame* frame = (UFRCPPSpatialFrame*)raw;
    return frame->generation == generation && !frame->completed && !frame->committed ? frame : nil;
}
static UFRCPPSpatialEncoder* ufr_cpp_spatial_encoder(id encoder, uint64_t generation)
{
    UFRCPPSpatialEncoder* token = objc_getAssociatedObject(encoder, &g_ufr_cpp_spatial_encoder_key);
    UFRCPPSpatialFrame* frame = token ? token->frame : nil;
    return token && token->generation == generation && !token->ended && frame &&
        frame->generation == generation && !frame->committed && !frame->completed ? token : nil;
}
static void ufr_cpp_spatial_write(NSDictionary* snapshot, uint64_t generation, uint64_t sequence)
{
    if (ufr_runtime_stopping() || g_probeInternal || !ufr_cpp_spatial_current(generation)) return;
    UFRProbeScope internal;
    @autoreleasepool {
        NSError* error = nil; NSData* data = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
        if (!data || data.length > UFRCPPSpatialMaxJSON || !ufr_cpp_spatial_current(generation)) return;
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-cpp-spatial-%@-%d-%llu.json", snapshot[@"tag"], getpid(), (unsigned long long)sequence]];
        if (!ufr_cpp_spatial_current(generation)) return;
        BOOL saved = [data writeToFile:path options:NSDataWritingAtomic error:&error];
        if (!ufr_runtime_stopping()) ULog("[CPP-SPATIAL] completed saved=%d path=%s error=%s", saved,
            path.fileSystemRepresentation, error.description.UTF8String ?: "none");
    }
}
static void ufr_cpp_spatial_register_completion(UFRCPPSpatialFrame* frame, id<MTLCommandBuffer> commandBuffer)
{
    // Register before any optional poison/MetalFX work. A disarm or stop between
    // encode and commit therefore cannot strand explicitly retained resources.
    if (frame->handlerRegistered) return;
    uint64_t generation = frame->generation, sequence = frame->sequence;
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completedBuffer) {
        if (frame->lifecycle.completionClaimed.exchange(true, std::memory_order_acq_rel)) return;
        // C-only gate before locking or querying ObjC/GPU. No late frame can
        // supply status, timing, detail, or idle work to a newer generation.
        double now = since_start();
        if (g_probeInternal || !ufr_cpp_spatial_current(generation) || !std::isfinite(now) ||
            now > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed)) {
            // Serialize strong-reference release with arm cancellation. The
            // mutex is C++ only; this branch still performs no ObjC/GPU query,
            // allocation, timestamp collection, pooling, or file work.
            auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
            frame->completed = true; ufr_cpp_spatial_clear_resources(frame); frame->record = nil; return;
        }
        NSDictionary* snapshot = nil;
        {
            auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
            if (!ufr_cpp_spatial_current(generation) || since_start() > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed)) {
                frame->completed = true; ufr_cpp_spatial_clear_resources(frame); frame->record = nil; return;
            }
            UFRProbeScope internal;
            bool good = false, valid = false; double start = 0, end = 0;
            MTLCommandBufferStatus status = MTLCommandBufferStatusError; NSError* error = nil;
            @try {
                status = completedBuffer.status; error = completedBuffer.error;
                good = status == MTLCommandBufferStatusCompleted && !error && completedBuffer == frame->commandBuffer;
                if (!good) {
                    ufr_cpp_spatial_fail(frame, @"actual-command-buffer-completion-error");
                } else {
                    // Error/foreign CBs never earn even a GPU timestamp query.
                    start = completedBuffer.GPUStartTime; end = completedBuffer.GPUEndTime;
                    valid = std::isfinite(start) && std::isfinite(end) && start > 0 && end >= start;
                }
            } @catch (NSException* exception) {
                good = false; valid = false; ufr_cpp_spatial_fail(frame, exception.reason ?: @"completion-query-exception");
            }
            if (frame->summary) {
                auto& c = frame->summary->counters; ++c.completed;
                if (good && frame->encoded && frame->prepared && frame->applied && frame->committed &&
                    frame->finalClosed && !frame->openEncoders && !frame->failureCounted) {
                    ++c.successfulFXCompleted;
                    frame->summary->lastSuccessfulFXCompletedFrameSequence =
                        std::max(frame->summary->lastSuccessfulFXCompletedFrameSequence, frame->sequence);
                }
                if (valid) {
                    ++c.gpuTimingValidCount; c.gpuDurationTotalSeconds += end - start;
                    c.gpuDurationMaxSeconds = std::max(c.gpuDurationMaxSeconds, end - start);
                    if (!c.gpuStartTime || start < c.gpuStartTime) c.gpuStartTime = start;
                    c.gpuEndTime = std::max(c.gpuEndTime, end);
                }
            }
            if (frame->record) {
                NSMutableDictionary* completion = [@{
                    @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()), @"status": @(status),
                    @"actualCommandBuffer": ufr_cpp_spatial_pointer(completedBuffer),
                    @"error": error ? @{ @"domain": ufr_cpp_spatial_string(error.domain), @"code": @(error.code),
                                        @"description": ufr_cpp_spatial_string(error.localizedDescription) } : (id)[NSNull null],
                    @"gpuStartTime": good && std::isfinite(start) ? @(start) : (id)[NSNull null],
                    @"gpuEndTime": good && std::isfinite(end) ? @(end) : (id)[NSNull null],
                    @"gpuTimingValid": @(valid), @"power": ufr_cpp_spatial_power()
                } mutableCopy];
                if (valid) completion[@"gpuDurationSeconds"] = @(end - start);
                frame->record[@"completion"] = completion; frame->record[@"resourcesReleasedAtCompletion"] = @YES;
                snapshot = [frame->record copy];
            }
            if (good && frame->continuous && frame->work && frame->encoded && frame->applied && frame->committed &&
                !frame->failureCounted && !g_ufr_cpp_spatial_failed.load(std::memory_order_acquire)) {
                @try {
                    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *))
                        ((id<MTLFXSpatialScaler>)frame->work->scaler).colorTexture = nil;
                    for (unsigned i = 0; i < UFRCPPSpatialMaxFrames; ++i) {
                        if (!state.idle[i]) { state.idle[i] = frame->work; break; }
                    }
                } @catch (NSException* exception) {
                    ufr_cpp_spatial_fail(frame, exception.reason ?: @"completed-work-reset-exception");
                }
            }
            // Mandatory cleanup is the sole late-callback exception to the
            // inactive gates: no device/resource/status queries or allocation
            // occurs on the stopping/stale path. It still releases retained work.
            frame->completed = true; ufr_cpp_spatial_clear_resources(frame); frame->record = nil;
        }
        if (snapshot && !g_probeInternal && ufr_cpp_spatial_current(generation))
            dispatch_async(ufr_diagnostics_queue(), ^{ ufr_cpp_spatial_write(snapshot, generation, sequence); });
    }];
    frame->handlerRegistered = true;
}

static void ufr_cpp_spatial_arm_mode(NSString* tag, unsigned frames, double notBefore, double until,
                                     bool continuous, bool persistent = false)
{
    if (ufr_runtime_stopping() || g_probeInternal) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    g_ufr_cpp_spatial_generation.store(0, std::memory_order_release);
    g_ufr_cpp_spatial_continuous.store(false, std::memory_order_relaxed);
    g_ufr_cpp_spatial_remaining.store(0, std::memory_order_relaxed);
    g_ufr_cpp_spatial_failed.store(false, std::memory_order_release);
    if (state.summary) state.summary->cancelled = true;
    for (unsigned i = 0; i < UFRCPPSpatialMaxFrames; ++i) state.idle[i] = nil;
    for (unsigned i = 0; i < UFRCPPSpatialMaxCreated; ++i) {
        UFRCPPSpatialFrame* old = state.frames[i];
        if (old) {
            old->record = nil; old->candidate = nil; old->candidateEnd = nil;
            if (!old->retainUntilCompletion) ufr_cpp_spatial_clear_resources(old);
        }
        state.frames[i] = nil; state.drawables[i] = nil;
    }
    state.createdCount = state.selectedCount = state.drawableCount = 0; state.tag = nil; state.arm = nil;
    double now = since_start();
    if (!frames || ![tag isKindOfClass:[NSString class]] || !tag.length || tag.length > 40 ||
        !std::isfinite(now) || !std::isfinite(notBefore) || !std::isfinite(until) || notBefore < now ||
        until <= notBefore || (!continuous && until - now < 2.99) ||
        (persistent && (!continuous || until != DBL_MAX)) || (!persistent && until - now > 30.0)) return;
    for (NSUInteger i = 0; i < tag.length; ++i) {
        unichar c = [tag characterAtIndex:i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return;
    }
    state.tag = [tag copy]; state.arm = @{ @"notBefore": @(notBefore), @"until": @(until), @"power": ufr_cpp_spatial_power() };
    g_ufr_cpp_spatial_not_before.store(notBefore, std::memory_order_relaxed);
    g_ufr_cpp_spatial_until.store(until, std::memory_order_relaxed);
    uint64_t generation = ++state.nextGeneration;
    if (continuous) {
        state.summary = [UFRCPPSpatialSummary new]; state.summary->tag = state.tag;
        state.summary->generation = generation; state.summary->notBefore = notBefore; state.summary->until = until;
        state.summary->persistent = persistent;
    }
    g_ufr_cpp_spatial_remaining.store(continuous ? 0 : std::min(frames, UFRCPPSpatialMaxFrames), std::memory_order_relaxed);
    g_ufr_cpp_spatial_continuous.store(continuous, std::memory_order_relaxed);
    g_ufr_cpp_spatial_generation.store(generation, std::memory_order_release);
}
static void ufr_cpp_spatial_arm(NSString* tag, unsigned frames, double notBefore, double until)
{ ufr_cpp_spatial_arm_mode(tag, frames, notBefore, until, false); }
static void ufr_cpp_spatial_arm_continuous(NSString* tag, double notBefore, double until)
{ ufr_cpp_spatial_arm_mode(tag, UFRCPPSpatialMaxFrames, notBefore, until, true); }
// Explicit opt-in only. The existing continuous work pool and first-three
// detail limit remain unchanged; cancellation/stop owns the end of this arm.
// DBL_MAX is finite so the cached status and arm record remain valid JSON.
static void ufr_cpp_spatial_arm_persistent(NSString* tag, double notBefore)
{ ufr_cpp_spatial_arm_mode(tag, UFRCPPSpatialMaxFrames, notBefore, DBL_MAX, true, true); }
static NSDictionary* ufr_cpp_spatial_continuous_status()
{
    // CPU cache only, deliberately callable from internal controller scopes.
    // Cancellation and expiry retain the last summary. Never inspect a CB,
    // texture, device, scaler, or association while reporting it.
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    UFRCPPSpatialSummary* s = state.summary; if (!s) return nil;
    UFRProbeScope internal; auto& c = s->counters; double now = since_start();
    bool stopping = ufr_runtime_stopping(), expired = !std::isfinite(now) || now > s->until;
    bool current = !s->cancelled && s->generation == g_ufr_cpp_spatial_generation.load(std::memory_order_acquire);
    bool failed = current && g_ufr_cpp_spatial_failed.load(std::memory_order_acquire);
    return @{ @"generation": @(s->generation), @"tag": s->tag, @"notBefore": @(s->notBefore), @"until": @(s->until),
        @"persistent": @(s->persistent),
        // A native candidate records only CPU-observed producer/descriptor
        // geometry. It does not claim a bind, GPU completion, or presentation.
        @"nativePassThroughCandidates": @(c.nativePassThroughCandidates),
        @"transitionPassThroughCandidates": @(c.transitionPassThroughCandidates),
        @"unsupportedPassThroughCandidates": @(c.unsupportedPassThroughCandidates),
        @"lastUnsupportedAtSeconds": @(s->lastUnsupportedAtSeconds),
        @"transitionPassThroughStreak": @(s->transitionPassThroughStreak),
        @"transitionPassThroughLimit": @(UFRCPPSpatialMaxTransitionPassThrough),
        @"transitionWindowSeconds": @(UFRCPPSpatialTransitionSeconds),
        @"successfulFXCompleted": @(c.successfulFXCompleted),
        @"lastNativeCandidateFrameSequence": @(s->lastNativeCandidateFrameSequence),
        @"lastTransitionCandidateFrameSequence": @(s->lastTransitionCandidateFrameSequence),
        @"lastUnsupportedCandidateFrameSequence": @(s->lastUnsupportedCandidateFrameSequence),
        @"lastSuccessfulFXCompletedFrameSequence": @(s->lastSuccessfulFXCompletedFrameSequence),
        @"lastObservedPath": s->lastObservedPathSequence
            ? (s->unsupportedPassThroughPath ? @"unsupported-pass-through" :
                (s->transitionPassThroughPath ? @"transition-pass-through" :
                    (s->nativePassThroughPath ? @"native-pass-through" : @"spatial"))) : @"none",
        @"firstFailure": s->firstFailure ?: (id)[NSNull null],
        @"firstUnsupported": s->firstUnsupported ?: (id)[NSNull null],
        @"lastUnsupported": s->lastUnsupported ?: (id)[NSNull null],
        @"selected": @(c.selected), @"encoded": @(c.encoded), @"applied": @(c.applied), @"committed": @(c.committed),
        @"completed": @(c.completed), @"errors": @(c.errors), @"poolFactoryCount": @(c.poolFactoryCount),
        @"outputCount": @(c.outputCount), @"reuse": @(c.reuse), @"peakInFlight": @(c.peakInFlight),
        @"inFlight": @(c.inFlight.load(std::memory_order_acquire)), @"dropped": @(c.dropped.load(std::memory_order_acquire)),
        @"gpuTimingValidCount": @(c.gpuTimingValidCount), @"gpuDurationTotalSeconds": @(c.gpuDurationTotalSeconds),
        @"gpuDurationMaxSeconds": @(c.gpuDurationMaxSeconds), @"gpuStartTime": @(c.gpuStartTime), @"gpuEndTime": @(c.gpuEndTime),
        @"active": @(current && !failed && !expired && !stopping), @"failed": @(failed || c.errors != 0),
        @"expired": @(expired), @"stopping": @(stopping) };
}
static void ufr_cpp_spatial_created(id commandBuffer)
{
    uint64_t generation = ufr_cpp_spatial_gate(true);
    if (!generation || !commandBuffer || (!g_ufr_cpp_spatial_continuous.load(std::memory_order_relaxed) &&
        !g_ufr_cpp_spatial_remaining.load(std::memory_order_relaxed))) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return;
    UFRProbeScope internal;
    if (objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_spatial_frame_key)) return;
    if (![commandBuffer respondsToSelector:@selector(status)] || ![commandBuffer respondsToSelector:@selector(commit)] ||
        ![commandBuffer respondsToSelector:@selector(device)] || ![commandBuffer respondsToSelector:@selector(addCompletedHandler:)] ||
        ((id<MTLCommandBuffer>)commandBuffer).status != MTLCommandBufferStatusNotEnqueued) return;
    bool continuous = g_ufr_cpp_spatial_continuous.load(std::memory_order_relaxed);
    unsigned slot = state.createdCount;
    if (continuous) {
        for (slot = 0; slot < UFRCPPSpatialMaxCreated; ++slot) {
            UFRCPPSpatialFrame* old = state.frames[slot];
            if (!old || old->committed || old->completed) break;
        }
    }
    if (slot >= UFRCPPSpatialMaxCreated) { ufr_cpp_spatial_fail(nil, @"transient-command-buffer-limit"); return; }
    UFRCPPSpatialFrame* frame = [UFRCPPSpatialFrame new]; frame->generation = generation;
    frame->sequence = ufr_cpp_spatial_sequence(); frame->commandBuffer = commandBuffer;
    frame->continuous = continuous; frame->summary = continuous ? state.summary : nil;
    frame->detail = !continuous || state.selectedCount < UFRCPPSpatialMaxFrames;
    state.frames[slot] = frame; if (!continuous) ++state.createdCount;
    objc_setAssociatedObject(commandBuffer, &g_ufr_cpp_spatial_frame_key, frame, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void ufr_cpp_spatial_drawable(id drawable)
{
    // Discovery can precede the stabilization delay; only CB creation and
    // actual encode/replacement require notBefore to have elapsed.
    uint64_t generation = ufr_cpp_spatial_gate(false);
    if (!generation || !drawable || (!g_ufr_cpp_spatial_continuous.load(std::memory_order_relaxed) &&
        !g_ufr_cpp_spatial_remaining.load(std::memory_order_relaxed))) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(false) != generation || since_start() > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed)) return;
    UFRProbeScope internal;
    if (![drawable respondsToSelector:@selector(texture)]) return;
    id<MTLTexture> texture = ((id<MTLTexture>(*)(id, SEL))objc_msgSend)(drawable, @selector(texture));
    if (!texture) return;
    UFRCPPSpatialDrawableToken* token = objc_getAssociatedObject(texture, &g_ufr_cpp_spatial_drawable_key);
    if (token && token->generation == generation) return;
    bool continuous = g_ufr_cpp_spatial_continuous.load(std::memory_order_relaxed);
    if (!continuous && state.drawableCount >= UFRCPPSpatialMaxCreated) { ufr_cpp_spatial_fail(nil, @"drawable-discovery-limit"); return; }
    token = [UFRCPPSpatialDrawableToken new]; token->generation = generation;
    state.drawables[state.drawableCount] = texture;
    if (continuous) state.drawableCount = (state.drawableCount + 1) % UFRCPPSpatialMaxCreated;
    else ++state.drawableCount;
    objc_setAssociatedObject(texture, &g_ufr_cpp_spatial_drawable_key, token, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static void ufr_cpp_spatial_before_render(id commandBuffer, MTLRenderPassDescriptor* descriptor)
{
    uint64_t generation = ufr_cpp_spatial_gate(true); if (!generation || !commandBuffer || !descriptor) return;
    const NSUInteger inputWidth = ufr_cpp_spatial_input_width();
    const NSUInteger inputHeight = ufr_cpp_spatial_input_height();
    const NSUInteger outputWidth = ufr_cpp_spatial_output_width();
    const NSUInteger outputHeight = ufr_cpp_spatial_output_height();
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return;
    UFRCPPSpatialFrame* frame = nil;
    {
        UFRProbeScope internal; frame = ufr_cpp_spatial_frame(commandBuffer, generation);
        if (!frame || frame->selected || frame->unsupported) return;
        // The HUD can submit a first drawable-only pass with six vertices.
        // No scene producer could have closed on this CB yet; leave this
        // ancillary submission unselected and preserve the scene FX budget.
        // Once an original encoder has begun, all existing source/closure
        // checks below still reject unsafe or unsupported scene paths.
        if (!frame->renderCount && !frame->openEncoders) return;
        id<MTLTexture> drawable = descriptor.colorAttachments[0].texture;
        UFRCPPSpatialDrawableToken* marker = drawable ? objc_getAssociatedObject(drawable, &g_ufr_cpp_spatial_drawable_key) : nil;
        const bool hasDrawableMarker = marker && marker->generation == generation;
        id<MTLDevice> device = ((id<MTLCommandBuffer>)commandBuffer).device;
        const bool offscreenComposite = !hasDrawableMarker && frame->continuous &&
            !frame->openEncoders && frame->candidate && frame->candidateClosed &&
            ((id<MTLCommandBuffer>)commandBuffer).status == MTLCommandBufferStatusNotEnqueued &&
            ufr_cpp_spatial_source(frame->candidate, device) &&
            ufr_cpp_spatial_source_at_size(drawable, device, outputWidth, outputHeight, MTLPixelFormatRGBA8Unorm) &&
            drawable != frame->candidate &&
            ufr_cpp_spatial_attachment(descriptor, outputWidth, outputHeight);
        if (!hasDrawableMarker && !offscreenComposite) return;
        // ESC menus in the observed build use a native 3K producer even while
        // the world camera keeps its 2/3 scale. Forward that exact alternative
        // before selecting FX work, registering a completion, or spending its
        // detail/lease budget. Unknown or invalid paths still fail below.
        if (frame->continuous && !frame->openEncoders && frame->candidate && frame->candidateClosed) {
            id<MTLDevice> device = ((id<MTLCommandBuffer>)commandBuffer).device;
            if (((id<MTLCommandBuffer>)commandBuffer).status == MTLCommandBufferStatusNotEnqueued &&
                ufr_cpp_spatial_native_source(frame->candidate, device) &&
                ufr_cpp_spatial_plain_2d(drawable) && drawable != frame->candidate && drawable.device == device &&
                drawable.width == outputWidth && drawable.height == outputHeight &&
                drawable.pixelFormat == MTLPixelFormatBGRA8Unorm && (drawable.usage & MTLTextureUsageRenderTarget) &&
                ufr_cpp_spatial_attachment(descriptor, outputWidth, outputHeight)) {
                if (frame->summary) {
                    ++frame->summary->counters.nativePassThroughCandidates;
                    if (frame->sequence >= frame->summary->lastNativeCandidateFrameSequence) {
                        frame->summary->lastNativeCandidateAtSeconds = since_start();
                        frame->summary->transitionPassThroughStreak = 0;
                    }
                    frame->summary->lastNativeCandidateFrameSequence =
                        std::max(frame->summary->lastNativeCandidateFrameSequence, frame->sequence);
                    if (frame->sequence >= frame->summary->lastObservedPathSequence) {
                        frame->summary->lastObservedPathSequence = frame->sequence;
                        frame->summary->nativePassThroughPath = true;
                        frame->summary->transitionPassThroughPath = false;
                        frame->summary->unsupportedPassThroughPath = false;
                    }
                }
                ufr_cpp_spatial_clear_resources(frame);
                return;
            }
        }
        if (ufr_cpp_spatial_return_transition(frame, since_start())) {
            id<MTLDevice> device = ((id<MTLCommandBuffer>)commandBuffer).device;
            if (((id<MTLCommandBuffer>)commandBuffer).status == MTLCommandBufferStatusNotEnqueued &&
                ufr_cpp_spatial_plain_2d(drawable) && drawable.device == device &&
                drawable.width == outputWidth && drawable.height == outputHeight &&
                drawable.pixelFormat == MTLPixelFormatBGRA8Unorm && (drawable.usage & MTLTextureUsageRenderTarget) &&
                ufr_cpp_spatial_attachment(descriptor, outputWidth, outputHeight)) {
                UFRCPPSpatialSummary* s = frame->summary;
                ++s->counters.transitionPassThroughCandidates; ++s->transitionPassThroughStreak;
                s->lastTransitionCandidateFrameSequence = std::max(s->lastTransitionCandidateFrameSequence, frame->sequence);
                if (frame->sequence >= s->lastObservedPathSequence) {
                    s->lastObservedPathSequence = frame->sequence;
                    s->nativePassThroughPath = false; s->transitionPassThroughPath = true;
                    s->unsupportedPassThroughPath = false;
                }
                ufr_cpp_spatial_clear_resources(frame);
                return;
            }
        }
        const bool targetFormatOK = offscreenComposite
            ? drawable.pixelFormat == MTLPixelFormatRGBA8Unorm
            : drawable.pixelFormat == MTLPixelFormatBGRA8Unorm;
        const bool eligible = !frame->openEncoders && frame->candidate && frame->candidateClosed &&
            ((id<MTLCommandBuffer>)commandBuffer).status == MTLCommandBufferStatusNotEnqueued &&
            ufr_cpp_spatial_source(frame->candidate, device) && ufr_cpp_spatial_plain_2d(drawable) &&
            drawable != frame->candidate && drawable.device == device && drawable.width == outputWidth &&
            drawable.height == outputHeight && targetFormatOK &&
            (drawable.usage & MTLTextureUsageRenderTarget) &&
            ufr_cpp_spatial_attachment(descriptor, outputWidth, outputHeight);
        if (!eligible && ufr_cpp_spatial_skip_unmodified(frame, (id<MTLCommandBuffer>)commandBuffer)) return;
        unsigned remaining = g_ufr_cpp_spatial_remaining.load(std::memory_order_relaxed);
        if (!frame->continuous && !remaining) return;
        if (!frame->continuous) g_ufr_cpp_spatial_remaining.store(remaining - 1, std::memory_order_relaxed);
        frame->selected = true; frame->pendingDescriptor = (uintptr_t)(__bridge void*)descriptor;
        unsigned ordinal = state.selectedCount++; frame->detail = !frame->continuous || ordinal < UFRCPPSpatialMaxFrames;
        if (frame->summary) ++frame->summary->counters.selected;
        if (frame->detail) frame->record = [@{
            @"schema": @"ufr.cpp-spatial.v1", @"tag": state.tag, @"pid": @(getpid()), @"armGeneration": @(generation),
            @"sequence": @(frame->sequence), @"frameOrdinal": @(ordinal),
            @"commandBuffer": ufr_cpp_spatial_pointer(commandBuffer), @"arm": state.arm,
            @"created": @{ @"sequence": @(frame->sequence), @"boundary": @"queue-factory-return-notEnqueued" },
            @"beforeFinalFactory": @{ @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()),
                                       @"descriptor": ufr_cpp_spatial_pointer(descriptor), @"openEncoders": @(frame->openEncoders) },
            @"source": ufr_cpp_spatial_texture(frame->candidate), @"drawable": ufr_cpp_spatial_texture(drawable),
            @"sourceEnd": frame->candidateEnd ?: (id)[NSNull null], @"laterOriginalBindings": @0,
            @"laterOriginalBindingExamples": [NSMutableArray array],
            @"limits": @{ @"FXCommandBuffers": @(UFRCPPSpatialMaxFrames), @"createdCommandBuffers": @(UFRCPPSpatialMaxCreated),
                          @"encodersPerCB": @(UFRCPPSpatialMaxEncoders), @"jsonBytes": @(UFRCPPSpatialMaxJSON) },
            @"interpretation": @"exact object binding and actual GPU completion; pixel sampling/color/display acceptance is separate; source includes worldspace fonts"
        } mutableCopy];
        @try { ufr_cpp_spatial_register_completion(frame, (id<MTLCommandBuffer>)commandBuffer); }
        @catch (NSException* exception) {
            ufr_cpp_spatial_fail(frame, exception.reason ?: @"completion-registration-exception"); return;
        }
        if (!eligible) {
            ufr_cpp_spatial_fail(frame, @"source-not-closed-immediate-or-actual-descriptor-invalid"); return;
        }
        frame->source = frame->candidate; frame->candidate = nil; frame->candidateEnd = nil; frame->drawable = drawable;
        if (!ufr_cpp_spatial_acquire_lease(frame)) {
            ufr_cpp_spatial_fail(frame, @"three-retained-work-sets-across-generations"); return;
        }
        if (frame->continuous) {
            for (unsigned i = 0; i < UFRCPPSpatialMaxFrames; ++i) {
                UFRCPPSpatialWork* idle = state.idle[i]; if (!idle) continue;
                if (idle->device != device || idle->inputWidth != inputWidth ||
                    idle->inputHeight != inputHeight || idle->outputWidth != outputWidth ||
                    idle->outputHeight != outputHeight || idle->inputFormat != MTLPixelFormatRGBA8Unorm ||
                    idle->outputFormat != MTLPixelFormatRGBA8Unorm) { state.idle[i] = nil; continue; }
                frame->work = idle; state.idle[i] = nil; ++frame->summary->counters.reuse; break;
            }
        }
        if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
            @try {
                if (!frame->work) {
                    frame->work = [UFRCPPSpatialWork new]; UFRCPPSpatialWork* work = frame->work;
                    work->device = device; work->inputWidth = inputWidth; work->inputHeight = inputHeight;
                    work->outputWidth = outputWidth; work->outputHeight = outputHeight;
                    work->inputFormat = MTLPixelFormatRGBA8Unorm; work->outputFormat = MTLPixelFormatRGBA8Unorm;
                    Class cls = NSClassFromString(@"MTLFXSpatialScalerDescriptor");
                    if (!cls) {
                        // Catalyst has no MetalFX stub: load the genuine system
                        // implementation, retaining its process-lifetime handle.
                        static void* framework = nullptr;
                        if (!framework) framework = dlopen("/System/Library/Frameworks/MetalFX.framework/MetalFX", RTLD_LAZY | RTLD_LOCAL);
                        if (framework) cls = NSClassFromString(@"MTLFXSpatialScalerDescriptor");
                    }
                    if (!cls || ![cls respondsToSelector:@selector(supportsDevice:)] || ![cls supportsDevice:device]) {
                        ufr_cpp_spatial_fail(frame, @"genuine-spatial-device-unsupported"); return;
                    }
                    MTLFXSpatialScalerDescriptor* d = [cls new];
                    if (!d || ![d respondsToSelector:@selector(newSpatialScalerWithDevice:)]) {
                        ufr_cpp_spatial_fail(frame, @"genuine-spatial-descriptor-unavailable"); return;
                    }
                    d.inputWidth = inputWidth; d.inputHeight = inputHeight;
                    d.outputWidth = outputWidth; d.outputHeight = outputHeight;
                    d.colorTextureFormat = MTLPixelFormatRGBA8Unorm; d.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
                    d.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;
                    if (frame->record) frame->record[@"descriptor"] = @{ @"object": ufr_cpp_spatial_pointer(d), @"inputWidth": @(d.inputWidth),
                        @"class": NSStringFromClass(object_getClass(d)), @"classImage": ufr_cpp_spatial_class_image(d),
                        @"inputHeight": @(d.inputHeight), @"outputWidth": @(d.outputWidth), @"outputHeight": @(d.outputHeight),
                        @"colorTextureFormat": @(d.colorTextureFormat), @"outputTextureFormat": @(d.outputTextureFormat),
                        @"colorProcessingMode": @(d.colorProcessingMode), @"factory": @"newSpatialScalerWithDevice:" };
                    if (frame->summary) ++frame->summary->counters.poolFactoryCount;
                    work->scaler = [d newSpatialScalerWithDevice:device];
                }
                UFRCPPSpatialWork* work = frame->work;
                id<MTLFXSpatialScaler> scaler = work->scaler; frame->scaler = scaler;
                if (!scaler || scaler.inputWidth != inputWidth || scaler.inputHeight != inputHeight ||
                    scaler.outputWidth != outputWidth || scaler.outputHeight != outputHeight ||
                    scaler.colorTextureFormat != MTLPixelFormatRGBA8Unorm || scaler.outputTextureFormat != MTLPixelFormatRGBA8Unorm ||
                    scaler.colorProcessingMode != MTLFXSpatialScalerColorProcessingModePerceptual ||
                    (frame->source.usage & scaler.colorTextureUsage) != scaler.colorTextureUsage) {
                    ufr_cpp_spatial_fail(frame, @"genuine-spatial-factory-nil-or-incompatible"); return;
                }
                MTLTextureUsage outputUsage = MTLTextureUsageShaderRead | scaler.outputTextureUsage;
                if (!work->output) {
                    MTLTextureDescriptor* out = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                        width:outputWidth height:outputHeight mipmapped:NO];
                    out.storageMode = MTLStorageModePrivate; out.usage = outputUsage;
                    out.hazardTrackingMode = MTLHazardTrackingModeTracked;
                    if (frame->summary) ++frame->summary->counters.outputCount;
                    work->output = [device newTextureWithDescriptor:out];
                }
                frame->output = work->output;
                if (!ufr_cpp_spatial_plain_2d(frame->output) || frame->output == frame->source || frame->output == drawable ||
                    frame->output.device != device || frame->output.width != outputWidth ||
                    frame->output.height != outputHeight || frame->output.pixelFormat != MTLPixelFormatRGBA8Unorm ||
                    frame->output.storageMode != MTLStorageModePrivate || (frame->output.usage & outputUsage) != outputUsage) {
                    ufr_cpp_spatial_fail(frame, @"genuine-spatial-output-creation-invalid"); return;
                }
                scaler.colorTexture = frame->source; scaler.outputTexture = frame->output;
                scaler.inputContentWidth = inputWidth; scaler.inputContentHeight = inputHeight;
                if (scaler.colorTexture != frame->source || scaler.outputTexture != frame->output ||
                    scaler.inputContentWidth != inputWidth || scaler.inputContentHeight != inputHeight) {
                    ufr_cpp_spatial_fail(frame, @"genuine-spatial-texture-setup-invalid"); return;
                }
                if (frame->record) {
                    frame->record[@"scaler"] = @{ @"object": ufr_cpp_spatial_pointer(scaler),
                        @"class": NSStringFromClass(object_getClass(scaler)), @"classImage": ufr_cpp_spatial_class_image(scaler),
                        @"colorTextureUsage": @(scaler.colorTextureUsage), @"outputTextureUsage": @(scaler.outputTextureUsage) };
                    frame->record[@"output"] = ufr_cpp_spatial_texture(frame->output);
                }
            } @catch (NSException* exception) { ufr_cpp_spatial_fail(frame, exception.reason ?: @"genuine-spatial-setup-exception"); return; }
        } else { ufr_cpp_spatial_fail(frame, @"spatial-runtime-unavailable"); return; }
        // From this point optional poison or FX may submit GPU commands. Even a
        // partial failure retains resources until actual CB completion.
    }
    if (ufr_cpp_spatial_gate(true) != generation || frame->openEncoders) {
        UFRProbeScope internal; ufr_cpp_spatial_fail(frame, @"window-or-stop-before-encode"); return;
    }
    // Evidence helper must own its own internal scope. It never calls back into
    // this state mutex; ordinary unarmed runs return true without GPU work.
    frame->retainUntilCompletion = true;
    if (!ufr_cpp_spatial_poison_output(commandBuffer, frame->output)) {
        UFRProbeScope internal; ufr_cpp_spatial_fail(frame, @"optional-output-poison-failed"); return;
    }
    UFRProbeScope internal;
    if (!ufr_cpp_spatial_current(generation) || since_start() > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed)) {
        ufr_cpp_spatial_fail(frame, @"window-or-stop-after-optional-poison"); return;
    }
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        @try {
            double started = since_start(); uint64_t sequence = ufr_cpp_spatial_sequence();
            [(id<MTLFXSpatialScaler>)frame->scaler encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer];
            frame->encoded = true; if (frame->summary) ++frame->summary->counters.encoded;
            if (frame->summary && frame->sequence >= frame->summary->lastObservedPathSequence) {
                frame->summary->lastObservedPathSequence = frame->sequence;
                frame->summary->nativePassThroughPath = false;
                frame->summary->transitionPassThroughPath = false;
                frame->summary->unsupportedPassThroughPath = false;
            }
            if (frame->record) frame->record[@"encode"] = @{ @"sequence": @(sequence), @"startedAtSeconds": @(started),
                @"returnedAtSeconds": @(since_start()), @"boundary": @"before-original-final-render-factory",
                @"sameActualCommandBuffer": @YES, @"openEncoders": @(frame->openEncoders), @"originalEncodeReturned": @YES };
        } @catch (NSException* exception) { ufr_cpp_spatial_fail(frame, exception.reason ?: @"genuine-spatial-encode-exception"); }
    }
}

static void ufr_cpp_spatial_begin(id commandBuffer, id encoder, MTLRenderPassDescriptor* descriptor)
{
    uint64_t generation = ufr_cpp_spatial_gate(false, false); if (!generation || !commandBuffer) return;
    const NSUInteger inputWidth = ufr_cpp_spatial_input_width();
    const NSUInteger inputHeight = ufr_cpp_spatial_input_height();
    const NSUInteger outputWidth = ufr_cpp_spatial_output_width();
    const NSUInteger outputHeight = ufr_cpp_spatial_output_height();
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_spatial_current(generation)) return; UFRProbeScope internal;
    UFRCPPSpatialFrame* frame = ufr_cpp_spatial_frame(commandBuffer, generation); if (!frame || frame->unsupported) return;
    bool final = frame->pendingDescriptor && frame->pendingDescriptor == (uintptr_t)(__bridge void*)descriptor;
    if (!encoder) { if (final) ufr_cpp_spatial_fail(frame, @"original-final-render-factory-nil"); return; }
    if (objc_getAssociatedObject(encoder, &g_ufr_cpp_spatial_encoder_key)) { ufr_cpp_spatial_fail(frame, @"reused-encoder-object"); return; }
    if (frame->encoderCount >= UFRCPPSpatialMaxEncoders) { ufr_cpp_spatial_fail(frame, @"encoder-observation-limit"); return; }
    UFRCPPSpatialEncoder* token = [UFRCPPSpatialEncoder new]; token->generation = generation; token->frame = frame;
    token->render = true; token->final = final; token->ordinal = frame->renderCount++; token->beginSequence = ufr_cpp_spatial_sequence();
    token->observationIndex = frame->encoderCount;
    frame->encoders[frame->encoderCount++] = token; ++frame->openEncoders;
    UFRCPPSpatialPassObservation* observation = nullptr;
    if (frame->continuous) {
        observation = &frame->recentPasses[token->observationIndex % UFRCPPSpatialPassObservationLimit];
        *observation = {}; observation->encoderIndex = token->observationIndex; observation->render = true;
        id<MTLTexture> texture = descriptor.colorAttachments[0].texture;
        observation->texture = (uintptr_t)(__bridge void*)texture;
        observation->width = texture.width; observation->height = texture.height;
        observation->pixelFormat = texture.pixelFormat; observation->storageMode = texture.storageMode;
        observation->usage = texture.usage;
        const NSUInteger widths[] = {256, 32, 128}, heights[] = {64, 32, 128};
        if (!frame->selected && token->observationIndex < 3 && texture.width == widths[token->observationIndex] &&
            texture.height == heights[token->observationIndex]) {
            observation->strictTransitionAttachment =
                ufr_cpp_spatial_source_at_size(texture, ((id<MTLCommandBuffer>)commandBuffer).device,
                    widths[token->observationIndex], heights[token->observationIndex], MTLPixelFormatRG11B10Float) &&
                ufr_cpp_spatial_attachment(descriptor, widths[token->observationIndex], heights[token->observationIndex]);
        }
    }
    frame->candidate = nil; frame->candidateEnd = nil; frame->candidateClosed = false;
    if (final) {
        frame->pendingDescriptor = 0;
        if (frame->record) frame->record[@"finalFactory"] = @{ @"sequence": @(token->beginSequence), @"atSeconds": @(since_start()),
            @"originalFactoryReturned": @YES, @"encoder": ufr_cpp_spatial_pointer(encoder), @"ordinal": @(token->ordinal) };
    } else if (!frame->selected && descriptor &&
               ((ufr_cpp_spatial_source(descriptor.colorAttachments[0].texture, ((id<MTLCommandBuffer>)commandBuffer).device) &&
                 ufr_cpp_spatial_attachment(descriptor, inputWidth, inputHeight)) ||
                (frame->continuous &&
                 ufr_cpp_spatial_native_source(descriptor.colorAttachments[0].texture, ((id<MTLCommandBuffer>)commandBuffer).device) &&
                 ufr_cpp_spatial_attachment(descriptor, outputWidth, outputHeight)))) {
        token->producer = descriptor.colorAttachments[0].texture;
        token->nativeProducer = token->producer.width == outputWidth && token->producer.height == outputHeight;
        if (observation) {
            observation->strictNativeAttachment = token->nativeProducer;
            observation->strictScaledAttachment = !token->nativeProducer;
        }
        if (frame->detail && (!frame->continuous || state.selectedCount < UFRCPPSpatialMaxFrames))
            token->producerMetadata = @{ @"texture": ufr_cpp_spatial_texture(token->producer), @"colorIndex": @0,
            @"level": @0, @"slice": @0, @"depthPlane": @0, @"storeAction": @(MTLStoreActionStore) };
    }
    objc_setAssociatedObject(encoder, &g_ufr_cpp_spatial_encoder_key, token, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void ufr_cpp_spatial_aux_begin(id commandBuffer, id encoder)
{
    uint64_t generation = ufr_cpp_spatial_gate(false, false); if (!generation || !commandBuffer || !encoder) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_spatial_current(generation)) return; UFRProbeScope internal;
    UFRCPPSpatialFrame* frame = ufr_cpp_spatial_frame(commandBuffer, generation); if (!frame || frame->unsupported) return;
    if (objc_getAssociatedObject(encoder, &g_ufr_cpp_spatial_encoder_key)) { ufr_cpp_spatial_fail(frame, @"reused-aux-encoder"); return; }
    if (frame->encoderCount >= UFRCPPSpatialMaxEncoders) { ufr_cpp_spatial_fail(frame, @"aux-observation-limit"); return; }
    UFRCPPSpatialEncoder* token = [UFRCPPSpatialEncoder new]; token->generation = generation; token->frame = frame;
    token->beginSequence = ufr_cpp_spatial_sequence(); token->observationIndex = frame->encoderCount;
    frame->encoders[frame->encoderCount++] = token;
    if (frame->continuous) {
        auto& p = frame->recentPasses[token->observationIndex % UFRCPPSpatialPassObservationLimit];
        p = {}; p.encoderIndex = token->observationIndex;
    }
    ++frame->openEncoders; frame->candidate = nil; frame->candidateEnd = nil; frame->candidateClosed = false;
    objc_setAssociatedObject(encoder, &g_ufr_cpp_spatial_encoder_key, token, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void ufr_cpp_spatial_aux_end(id encoder)
{
    uint64_t generation = ufr_cpp_spatial_gate(false, false); if (!generation || !encoder) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_spatial_current(generation)) return; UFRProbeScope internal;
    UFRCPPSpatialEncoder* token = ufr_cpp_spatial_encoder(encoder, generation); if (!token || token->render) return;
    UFRCPPSpatialFrame* frame = token->frame; token->ended = true;
    if (frame->continuous) {
        auto& p = frame->recentPasses[token->observationIndex % UFRCPPSpatialPassObservationLimit];
        if (p.encoderIndex == token->observationIndex) p.closed = true;
    }
    if (frame->openEncoders) --frame->openEncoders;
    frame->candidate = nil; frame->candidateEnd = nil; frame->candidateClosed = false;
}
static void ufr_cpp_spatial_end(id encoder, uint64_t draws, uint64_t indexedDraws,
                               uint64_t indirectDraws, uint64_t vertices, uint64_t indices)
{
    uint64_t generation = ufr_cpp_spatial_gate(false, false); if (!generation || !encoder) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_spatial_current(generation)) return; UFRProbeScope internal;
    UFRCPPSpatialEncoder* token = ufr_cpp_spatial_encoder(encoder, generation); if (!token || !token->render) return;
    UFRCPPSpatialFrame* frame = token->frame; token->ended = true; if (frame->openEncoders) --frame->openEncoders;
    if (frame->continuous) {
        auto& p = frame->recentPasses[token->observationIndex % UFRCPPSpatialPassObservationLimit];
        if (p.encoderIndex == token->observationIndex) {
            p.closed = true; p.draws = draws; p.indexedDraws = indexedDraws;
            p.indirectDraws = indirectDraws; p.vertices = vertices; p.indices = indices;
        }
    }
    NSDictionary* ended = nil;
    if (frame->record || (frame->detail && (!frame->continuous || state.selectedCount < UFRCPPSpatialMaxFrames))) {
        NSDictionary* totals = @{ @"draws": @(draws), @"indexedDraws": @(indexedDraws), @"indirectDraws": @(indirectDraws),
                                  @"vertices": @(vertices), @"indices": @(indices) };
        ended = @{ @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()),
            @"originalEndReturned": @YES, @"ordinal": @(token->ordinal), @"beginSequence": @(token->beginSequence), @"drawTotals": totals };
    }
    if (token->final) {
        frame->finalClosed = true; if (frame->record) frame->record[@"finalEnd"] = ended;
        if (frame->encoded && (draws != 1 || vertices != 3 || indirectDraws)) ufr_cpp_spatial_fail(frame, @"final-fullscreen-draw-profile-changed");
    } else {
        frame->candidate = nil; frame->candidateEnd = nil; frame->candidateClosed = false;
        if (!frame->selected && token->producer && draws == 1 && vertices == 3 && indirectDraws == 0 &&
            (!token->nativeProducer || (indexedDraws == 0 && indices == 0))) {
            frame->candidate = token->producer; frame->candidateClosed = true;
            if (ended && token->producerMetadata) {
                NSMutableDictionary* sourceEnd = [ended mutableCopy]; sourceEnd[@"attachment"] = token->producerMetadata;
                frame->candidateEnd = sourceEnd;
            }
        }
    }
    token->producer = nil; token->producerMetadata = nil;
}

static id<MTLTexture> ufr_cpp_spatial_prepare(UFRCPPSpatialEncoder* token, id<MTLTexture> original,
                                           NSUInteger index, bool array, bool arrayValid)
{
    UFRCPPSpatialFrame* frame = token->frame;
    if (!token->final || !frame->encoded || !frame->output) return original;
    if (frame->firstFragmentSeen) {
        if (!frame->record) return original;
        uint64_t count = [frame->record[@"laterOriginalBindings"] unsignedLongLongValue];
        frame->record[@"laterOriginalBindings"] = @(count == std::numeric_limits<uint64_t>::max() ? count : count + 1);
        NSMutableArray* examples = frame->record[@"laterOriginalBindingExamples"];
        if (examples.count < UFRCPPSpatialMaxLaterBindings)
            [examples addObject:@{ @"sequence": @(ufr_cpp_spatial_sequence()), @"index": @(index), @"array": @(array),
                                  @"original": original ? ufr_cpp_spatial_pointer(original) : (id)[NSNull null], @"unchanged": @YES }];
        return original;
    }
    frame->firstFragmentSeen = true;
    if (index || !original || original != frame->source || !arrayValid) {
        ufr_cpp_spatial_fail(frame, @"first-final-fragment-not-exact-source-slot-zero"); return original;
    }
    frame->prepared = true;
    if (frame->record) frame->record[@"replacement"] = [@{ @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()),
        @"index": @0, @"array": @(array), @"length": @1, @"prepared": @YES, @"applied": @NO,
        @"original": ufr_cpp_spatial_pointer(original), @"replacement": ufr_cpp_spatial_pointer(frame->output),
        @"identityMatch": @"exact-object", @"boundary": @"before-original-fragment-bind" } mutableCopy];
    return frame->output;
}
static id<MTLTexture> ufr_cpp_spatial_fragment(id encoder, id<MTLTexture> original, NSUInteger index)
{
    uint64_t generation = ufr_cpp_spatial_gate(true); if (!generation || !encoder) return original;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return original; UFRProbeScope internal;
    UFRCPPSpatialEncoder* token = ufr_cpp_spatial_encoder(encoder, generation); if (!token) return original;
    return ufr_cpp_spatial_prepare(token, original, index, false, true);
}
// Only write scratch on true. Caller must preserve originals as the forwarded
// pointer on false. Entries start at zero, independently of range.location.
static bool ufr_cpp_spatial_fragments(id encoder, const id<MTLTexture> __unsafe_unretained* originals, NSRange range,
                                     id<MTLTexture> __unsafe_unretained* scratch, size_t capacity)
{
    uint64_t generation = ufr_cpp_spatial_gate(true); if (!generation || !encoder) return false;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return false; UFRProbeScope internal;
    UFRCPPSpatialEncoder* token = ufr_cpp_spatial_encoder(encoder, generation); if (!token || !token->final) return false;
    bool valid = originals && scratch && scratch != originals && range.location == 0 && range.length == 1 && capacity >= 1;
    id<MTLTexture> original = originals && range.length && range.length <= NSUIntegerMax - range.location ? originals[0] : nil;
    id<MTLTexture> replacement = ufr_cpp_spatial_prepare(token, original, range.location, true, valid);
    if (!valid || replacement == original || !replacement) return false;
    scratch[0] = replacement; return true;
}
static void ufr_cpp_spatial_fragment_applied(id encoder, id<MTLTexture> actual, NSUInteger index)
{
    uint64_t generation = ufr_cpp_spatial_gate(true); if (!generation || !encoder) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return; UFRProbeScope internal;
    UFRCPPSpatialEncoder* token = ufr_cpp_spatial_encoder(encoder, generation); if (!token || !token->final) return;
    UFRCPPSpatialFrame* frame = token->frame; if (!frame->prepared || frame->applied) return;
    if (index || actual != frame->output) { ufr_cpp_spatial_fail(frame, @"prepared-fragment-did-not-reach-original-bind"); return; }
    frame->applied = true; if (frame->summary) ++frame->summary->counters.applied;
    if (!frame->record) return;
    NSMutableDictionary* record = frame->record[@"replacement"];
    record[@"applied"] = @YES; record[@"appliedSequence"] = @(ufr_cpp_spatial_sequence());
    record[@"originalBindReturned"] = @YES;
}
static bool ufr_cpp_spatial_evidence_textures(id commandBuffer, id<MTLTexture>* source,
                                            id<MTLTexture>* output, id<MTLTexture>* drawable)
{
    uint64_t generation = ufr_cpp_spatial_gate(true);
    if (!generation || !commandBuffer || !source || !output || !drawable) return false;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_cpp_spatial_gate(true) != generation) return false; UFRProbeScope internal;
    UFRCPPSpatialFrame* frame = ufr_cpp_spatial_frame(commandBuffer, generation);
    if (!frame || !frame->encoded || !frame->prepared || !frame->applied || !frame->finalClosed || frame->openEncoders ||
        !frame->source || !frame->output || !frame->drawable) return false;
    *source = frame->source; *output = frame->output; *drawable = frame->drawable; return true;
}
static void ufr_cpp_spatial_commit(id commandBuffer)
{
    uint64_t generation = ufr_cpp_spatial_gate(false, false); if (!generation || !commandBuffer) return;
    auto& state = ufr_cpp_spatial_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_spatial_current(generation)) return; UFRProbeScope internal;
    UFRCPPSpatialFrame* frame = ufr_cpp_spatial_frame(commandBuffer, generation); if (!frame) return;
    frame->committed = true;
    if (!frame->selected) { ufr_cpp_spatial_clear_resources(frame); return; }
    if (frame->summary) ++frame->summary->counters.committed;
    if (frame->encoded && (!frame->finalClosed || frame->openEncoders || !frame->prepared || !frame->applied))
        ufr_cpp_spatial_fail(frame, @"encoded-frame-missing-closed-applied-final-composite");
    if (frame->record) frame->record[@"commit"] = @{ @"sequence": @(ufr_cpp_spatial_sequence()), @"atSeconds": @(since_start()),
        @"boundary": @"before-original-commit", @"handlerRegistered": @(frame->handlerRegistered),
        @"cleanupRegisteredBeforeEncode": @YES, @"statusBeforeOriginal": @(((id<MTLCommandBuffer>)commandBuffer).status),
        @"openEncoders": @(frame->openEncoders), @"windowExpired": @(since_start() > g_ufr_cpp_spatial_until.load(std::memory_order_relaxed)) };
}
