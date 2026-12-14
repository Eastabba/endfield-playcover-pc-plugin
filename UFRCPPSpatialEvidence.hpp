// Evidence records for spatial-render and encoder observations.
#pragma once

#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <unistd.h>

// Included before UFRCPPSpatial.hpp, after Foundation/Metal/UFRMetalProbe.
// Hooks and genuine-scaler acceptance belong to the spatial module. This
// helper owns only one explicitly armed CB's poison/readback resources.
static dispatch_queue_t ufr_diagnostics_queue(void);
static bool ufr_cpp_spatial_evidence_textures(id commandBuffer,
    id<MTLTexture>* source, id<MTLTexture>* output, id<MTLTexture>* drawable);

static constexpr uint64_t UFRCPPSpatialEvidenceMaxBufferBytes = 32ull * 1024 * 1024;
static constexpr uint64_t UFRCPPSpatialEvidenceMaxRawBytes = 96ull * 1024 * 1024;
static constexpr uint64_t UFRCPPSpatialEvidenceMaxLiveBufferBytes = 128ull * 1024 * 1024;
static constexpr NSUInteger UFRCPPSpatialEvidenceMaxJSONBytes = 32 * 1024;
static constexpr NSUInteger UFRCPPSpatialEvidenceMaxLabel = 96;

struct UFRCPPSpatialEvidenceLayout {
    NSUInteger width = 0, height = 0, bytesPerRow = 0, bytes = 0;
    MTLPixelFormat pixelFormat = MTLPixelFormatInvalid;
};
static std::atomic<uint64_t> g_ufr_cpp_evidence_generation{0};
static std::atomic<uintptr_t> g_ufr_cpp_evidence_owner{0};
static std::atomic<double> g_ufr_cpp_evidence_not_before{0}, g_ufr_cpp_evidence_until{0};
static std::atomic<uint64_t> g_ufr_cpp_evidence_live_buffer_bytes{0};
static char g_ufr_cpp_evidence_record_key;

@interface UFRCPPSpatialEvidenceRecord : NSObject {
@public
    uint64_t generation, reservedBytes;
    uintptr_t commandBufferAddress;
    bool handlerRegistered, poisonEncoded, commitAttempted, readbackEncoded, completed, failed;
    __strong NSString* tag;
    __strong NSMutableDictionary* metadata;
    __strong id<MTLTexture> source, output, drawable;
    __strong id<MTLBuffer> poisonUpload, poisonBefore, sourcePixels, outputPixels, drawablePixels;
    UFRCPPSpatialEvidenceLayout sourceLayout, outputLayout;
}
@end
@implementation UFRCPPSpatialEvidenceRecord
- (void)dealloc
{
    // Fallback for an uncommitted CB: CB associations/handlers can disappear
    // without completion. There is no CB or encoder reference in this record.
    poisonUpload = nil; poisonBefore = nil; sourcePixels = nil; outputPixels = nil; drawablePixels = nil;
    source = nil; output = nil; drawable = nil;
    if (reservedBytes) g_ufr_cpp_evidence_live_buffer_bytes.fetch_sub(reservedBytes, std::memory_order_acq_rel);
}
@end

struct UFRCPPSpatialEvidenceState {
    std::mutex mutex;
    uint64_t nextGeneration = 0;
    __strong NSString* tag = nil;
    __weak UFRCPPSpatialEvidenceRecord* current = nil;
};
static UFRCPPSpatialEvidenceState& ufr_cpp_evidence_state()
{
    static auto* state = new UFRCPPSpatialEvidenceState; // Deliberate process lifetime.
    return *state;
}
static bool ufr_cpp_evidence_current(uint64_t generation)
{
    return !ufr_runtime_stopping() && generation &&
        generation == g_ufr_cpp_evidence_generation.load(std::memory_order_acquire);
}
static uint64_t ufr_cpp_evidence_gate(bool window)
{
    if (ufr_runtime_stopping() || g_probeInternal) return 0;
    uint64_t generation = g_ufr_cpp_evidence_generation.load(std::memory_order_acquire);
    if (!generation) return 0; // Default OFF: no ObjC messages/association/lock.
    if (window) {
        double now = since_start();
        if (!std::isfinite(now) || now < g_ufr_cpp_evidence_not_before.load(std::memory_order_relaxed) ||
            now > g_ufr_cpp_evidence_until.load(std::memory_order_relaxed)) return 0;
    }
    return generation;
}
static bool ufr_cpp_evidence_layout(NSUInteger width, NSUInteger height, MTLPixelFormat format,
                                    UFRCPPSpatialEvidenceLayout& result)
{
    if (!width || !height || width > (NSUIntegerMax - 255) / 4) return false;
    NSUInteger row = (width * 4 + 255) & ~NSUInteger(255);
    if (!row || height > NSUIntegerMax / row) return false;
    NSUInteger bytes = row * height;
    if (bytes > UFRCPPSpatialEvidenceMaxBufferBytes) return false;
    result = {width, height, row, bytes, format}; return true;
}
static bool ufr_cpp_evidence_reserve(uint64_t bytes)
{
    if (!bytes || bytes > UFRCPPSpatialEvidenceMaxLiveBufferBytes) return false;
    uint64_t prior = g_ufr_cpp_evidence_live_buffer_bytes.load(std::memory_order_acquire);
    do {
        if (prior > UFRCPPSpatialEvidenceMaxLiveBufferBytes - bytes) return false;
    } while (!g_ufr_cpp_evidence_live_buffer_bytes.compare_exchange_weak(prior, prior + bytes,
                        std::memory_order_acq_rel, std::memory_order_acquire));
    return true;
}
static void ufr_cpp_evidence_release(UFRCPPSpatialEvidenceRecord* record)
{
    // Called under the evidence mutex, including on stop/stale/error paths.
    record->poisonUpload = nil; record->poisonBefore = nil; record->sourcePixels = nil;
    record->outputPixels = nil; record->drawablePixels = nil;
    record->source = nil; record->output = nil; record->drawable = nil;
    uint64_t bytes = record->reservedBytes; record->reservedBytes = 0;
    if (bytes) g_ufr_cpp_evidence_live_buffer_bytes.fetch_sub(bytes, std::memory_order_acq_rel);
}
static NSString* ufr_cpp_evidence_pointer(id value)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)value]; }
static NSString* ufr_cpp_evidence_string(NSString* value)
{
    if (![value isKindOfClass:[NSString class]]) return @"unknown";
    if (value.length <= UFRCPPSpatialEvidenceMaxLabel) return [value copy];
    NSUInteger length = UFRCPPSpatialEvidenceMaxLabel;
    unichar last = [value characterAtIndex:length - 1];
    if (last >= 0xD800 && last <= 0xDBFF) --length;
    return [value substringToIndex:length];
}
static id ufr_cpp_evidence_finite(double value)
{ return std::isfinite(value) ? (id)@(value) : (id)[NSNull null]; }
static NSDictionary* ufr_cpp_evidence_power()
{
    NSProcessInfo* info = [NSProcessInfo processInfo];
    id lowPower = [NSNull null], thermal = [NSNull null];
    if (@available(macOS 12.0, iOS 9.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(isLowPowerModeEnabled)]) lowPower = @(info.lowPowerModeEnabled);
    }
    if (@available(macOS 10.10.3, iOS 11.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(thermalState)]) thermal = @(info.thermalState);
    }
    return @{ @"source": @"NSProcessInfo-public", @"atSeconds": ufr_cpp_evidence_finite(since_start()),
              @"lowPowerModeEnabled": lowPower, @"thermalState": thermal };
}
static NSDictionary* ufr_cpp_evidence_texture(id<MTLTexture> texture, const UFRCPPSpatialEvidenceLayout& layout)
{
    id resource = [NSNull null];
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        if ([texture respondsToSelector:@selector(gpuResourceID)]) resource = @(texture.gpuResourceID._impl);
    }
    return @{ @"object": ufr_cpp_evidence_pointer(texture), @"gpuResourceID": resource,
              @"label": ufr_cpp_evidence_string(texture.label), @"width": @(texture.width), @"height": @(texture.height),
              @"pixelFormat": @(texture.pixelFormat), @"usage": @(texture.usage), @"storageMode": @(texture.storageMode),
              @"sampleCount": @(texture.sampleCount), @"framebufferOnly": @(texture.framebufferOnly),
              @"bytesPerRow": @(layout.bytesPerRow), @"bufferLength": @(layout.bytes),
              @"rowPaddingBytes": @(layout.bytesPerRow - layout.width * 4),
              @"slice": @0, @"level": @0, @"bufferOffset": @0 };
}
static bool ufr_cpp_evidence_valid_texture(id<MTLTexture> texture, id<MTLDevice> device,
    NSUInteger width, NSUInteger height, MTLPixelFormat format, MTLTextureUsage requiredUsage,
    bool allowSharedStorage = false)
{
    return texture && texture.device == device && texture.width == width && texture.height == height &&
        texture.depth == 1 && texture.arrayLength == 1 && texture.mipmapLevelCount >= 1 && texture.sampleCount == 1 &&
        texture.textureType == MTLTextureType2D && texture.pixelFormat == format &&
        (texture.usage & requiredUsage) == requiredUsage &&
        (texture.storageMode == MTLStorageModePrivate || (allowSharedStorage && texture.storageMode == MTLStorageModeShared)) &&
        !texture.framebufferOnly;
}
static bool ufr_cpp_evidence_valid_output(id<MTLTexture> output, id<MTLDevice> device)
{
    // A genuine spatial scaler may request raster or shader-write output. The
    // spatial module verifies its exact outputTextureUsage before encoding;
    // these GPU blits need the readable output, not a particular writer path.
    return ufr_cpp_evidence_valid_texture(output, device, 3024, 1890, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead) &&
        (output.usage & (MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget)) != 0;
}
static void ufr_cpp_evidence_fail(UFRCPPSpatialEvidenceRecord* record, NSString* reason)
{
    record->failed = true;
    record->metadata[@"status"] = @"failed";
    if (!record->metadata[@"failure"]) record->metadata[@"failure"] = reason;
}
static NSString* ufr_cpp_evidence_filename(UFRCPPSpatialEvidenceRecord* record, NSString* role)
{
    return [NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSString stringWithFormat:@"ufr-cpp-fx-pixels-%@-%d-%@", record->tag, (int)getpid(), role]];
}

struct UFRCPPSpatialEvidenceWriteCleanup {
    __strong UFRCPPSpatialEvidenceRecord* record;
    std::array<std::string, 4> rawPaths;
    unsigned rawWritten = 0;
    std::string metadataPath;
    bool metadataWritten = false, published = false;
    void removeRaw()
    {
        for (unsigned i = 0; i < rawWritten; ++i) unlink(rawPaths[i].c_str());
        rawWritten = 0;
    }
    ~UFRCPPSpatialEvidenceWriteCleanup()
    {
        // Cancellation can arrive between successful writes. Delete only paths
        // this scope successfully created, without new Foundation work on stop.
        // The serial writer and charged reservation exclude any newer owner.
        if (!published || !ufr_cpp_evidence_current(record->generation)) {
            removeRaw();
            if (metadataWritten) unlink(metadataPath.c_str());
        }
        auto& state = ufr_cpp_evidence_state();
        std::lock_guard<std::mutex> lock(state.mutex);
        ufr_cpp_evidence_release(record);
    }
};

static void ufr_cpp_evidence_queue_write(UFRCPPSpatialEvidenceRecord* record)
{
    // The queue captures the record explicitly. For every no-copy NSData below,
    // record's strong staging buffer remains alive until the write has returned.
    // The whole reserved budget remains charged until this queue block cleans up.
    dispatch_async(ufr_diagnostics_queue(), ^{
        // Outlive the pool as well as the nested strong owner array. No-copy
        // NSData objects and any API-created autoreleases must disappear before
        // staging is released and a new generation may spend this reservation.
        UFRCPPSpatialEvidenceWriteCleanup cleanup{record, {}, 0, {}, false, false};
        @autoreleasepool {
            if (!ufr_cpp_evidence_current(record->generation)) return;
            UFRProbeScope internal;
            @try {
                NSMutableDictionary* metadata = [record->metadata mutableCopy];
                NSMutableArray* files = [NSMutableArray arrayWithCapacity:4];
                bool writeOK = true;
                if (!record->failed && record->readbackEncoded) {
                    NSString* roles[4] = { @"poisonBefore", @"source", @"output", @"drawable" };
                    id<MTLBuffer> __strong owners[4] = {record->poisonBefore, record->sourcePixels, record->outputPixels, record->drawablePixels};
                    for (unsigned i = 0; i < 4; ++i) {
                        // Gate before path/NSData creation and again before each write.
                        if (!ufr_cpp_evidence_current(record->generation)) return;
                        const auto& layout = i == 1 ? record->sourceLayout : record->outputLayout;
                        NSString* filename = ufr_cpp_evidence_filename(record, [roles[i] stringByAppendingString:@".raw"]);
                        cleanup.rawPaths[i] = filename.fileSystemRepresentation;
                        // MTLBuffer.contents returns an interior pointer. A
                        // precise strong receiver prevents ARC from adding an
                        // autorelease owner outside the charged resource scope.
                        id<MTLBuffer> __attribute__((objc_precise_lifetime)) owner = owners[i];
                        NSData* data = [NSData dataWithBytesNoCopy:owner.contents length:layout.bytes freeWhenDone:NO];
                        if (!ufr_cpp_evidence_current(record->generation)) return;
                        NSError* error = nil;
                        if (![data writeToFile:filename options:NSDataWritingAtomic error:&error]) {
                            metadata[@"status"] = @"failed"; metadata[@"failure"] = @"raw-write-failed";
                            writeOK = false; break;
                        }
                        cleanup.rawWritten = i + 1;
                        [files addObject:@{ @"role": roles[i], @"path": filename, @"bytes": @(layout.bytes),
                            @"width": @(layout.width), @"height": @(layout.height), @"bytesPerRow": @(layout.bytesPerRow),
                            @"pixelFormat": @(i == 3 ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatRGBA8Unorm) }];
                    }
                }
                if (!ufr_cpp_evidence_current(record->generation)) return;
                if (!writeOK) {
                    // Keep an I/O failure from publishing a partial usable capture.
                    cleanup.removeRaw();
                    [files removeAllObjects];
                }
                metadata[@"rawFiles"] = files;
                NSData* json = [NSJSONSerialization dataWithJSONObject:metadata options:NSJSONWritingSortedKeys error:nil];
                if (json.length && json.length <= UFRCPPSpatialEvidenceMaxJSONBytes &&
                    ufr_cpp_evidence_current(record->generation)) {
                    NSString* filename = ufr_cpp_evidence_filename(record, @"metadata.json");
                    cleanup.metadataPath = filename.fileSystemRepresentation;
                    if (ufr_cpp_evidence_current(record->generation) &&
                        [json writeToFile:filename options:NSDataWritingAtomic error:nil]) {
                        cleanup.metadataWritten = true;
                        cleanup.published = true;
                    }
                }
            } @catch (__unused NSException* exception) {
                // ARC owners and the charged reservation are still cleaned up.
            }
        }
    });
}
static void ufr_cpp_evidence_completed(UFRCPPSpatialEvidenceRecord* record, id<MTLCommandBuffer> finished)
{
    auto& state = ufr_cpp_evidence_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (record->completed) return;
    record->completed = true;
    if (!ufr_cpp_evidence_current(record->generation)) { ufr_cpp_evidence_release(record); return; }
    UFRProbeScope internal;
    @try {
        MTLCommandBufferStatus status = finished.status;
        NSError* error = finished.error;
        double start = finished.GPUStartTime, end = finished.GPUEndTime;
        record->metadata[@"completion"] = @{ @"commandBufferStatus": @(status),
            @"gpuStartTime": ufr_cpp_evidence_finite(start), @"gpuEndTime": ufr_cpp_evidence_finite(end),
            @"gpuElapsedMilliseconds": std::isfinite(start) && std::isfinite(end) ? (id)@((end - start) * 1000) : (id)[NSNull null],
            @"atSeconds": ufr_cpp_evidence_finite(since_start()), @"power": ufr_cpp_evidence_power(),
            @"error": error ? (id)@{ @"domain": ufr_cpp_evidence_string(error.domain), @"code": @(error.code) } : (id)[NSNull null] };
        if (status != MTLCommandBufferStatusCompleted || error || !std::isfinite(start) || !std::isfinite(end) ||
            start <= 0 || end <= start) ufr_cpp_evidence_fail(record, @"invalid-gpu-completion");
        if (!record->poisonEncoded || !record->readbackEncoded) ufr_cpp_evidence_fail(record, @"readback-not-encoded");
        if (!record->failed) record->metadata[@"status"] = @"completed";
        // Finished GPU no longer needs textures or the poison upload. The four
        // readback buffers transfer to the serial writer only for valid evidence.
        record->poisonUpload = nil; record->source = nil; record->output = nil; record->drawable = nil;
        if (record->failed) ufr_cpp_evidence_release(record);
        if (!ufr_cpp_evidence_current(record->generation)) { ufr_cpp_evidence_release(record); return; }
        ufr_cpp_evidence_queue_write(record);
    } @catch (__unused NSException* exception) {
        ufr_cpp_evidence_release(record);
    }
}

static void ufr_cpp_spatial_evidence_arm(NSString* tag, double notBefore, double until)
{
    if (ufr_runtime_stopping() || g_probeInternal) return;
    auto& state = ufr_cpp_evidence_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    g_ufr_cpp_evidence_generation.store(0, std::memory_order_release);
    g_ufr_cpp_evidence_owner.store(0, std::memory_order_relaxed);
    state.current = nil; state.tag = nil;
    // Re-arming never clears old in-flight resources. The old CB's completion
    // or deallocation releases them, and its reservation blocks budget overlap.
    double now = since_start(), duration = until - now;
    if (![tag isKindOfClass:[NSString class]] || !tag.length || tag.length > 40 ||
        !std::isfinite(now) || !std::isfinite(notBefore) || !std::isfinite(until) || !std::isfinite(duration) ||
        notBefore < now || until <= notBefore || duration < 2.99 || duration > 30) return;
    for (NSUInteger i = 0; i < tag.length; ++i) {
        unichar c = [tag characterAtIndex:i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return;
    }
    state.tag = [tag copy];
    g_ufr_cpp_evidence_not_before.store(notBefore, std::memory_order_relaxed);
    g_ufr_cpp_evidence_until.store(until, std::memory_order_relaxed);
    if (!++state.nextGeneration) ++state.nextGeneration;
    if (!ufr_runtime_stopping()) g_ufr_cpp_evidence_generation.store(state.nextGeneration, std::memory_order_release);
}
// Transfer the new resource at +1 through this C++ factory. Returning it at
// +0 would leave an autorelease owner in the game frame after our completion
// cleanup and after the bounded reservation had already been released.
static id<MTLBuffer> ufr_cpp_evidence_buffer(id<MTLDevice> device, const UFRCPPSpatialEvidenceLayout& layout) NS_RETURNS_RETAINED
{
    // contents is NS_RETURNS_INNER_POINTER; an imprecise receiver causes ARC
    // retain/autorelease traffic even though this factory returns at +1.
    id<MTLBuffer> __attribute__((objc_precise_lifetime)) buffer =
        [device newBufferWithLength:layout.bytes options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeDefaultCache];
    if (!buffer || buffer.length != layout.bytes || buffer.storageMode != MTLStorageModeShared) return nil;
    void* contents = buffer.contents;
    if (!contents) return nil;
    memset(contents, 0, layout.bytes); return buffer;
}
static void ufr_cpp_evidence_poison_bytes(id<MTLBuffer> buffer, const UFRCPPSpatialEvidenceLayout& layout)
{
    id<MTLBuffer> __attribute__((objc_precise_lifetime)) owner = buffer;
    uint8_t* contents = (uint8_t*)owner.contents;
    // uint32 arithmetic wraps modulo 2^32; bytes are explicit RGBA order.
    // Independent consumers can regenerate every full pixel using this recipe.
    for (NSUInteger y = 0; y < layout.height; ++y) {
        uint8_t* row = contents + y * layout.bytesPerRow;
        for (NSUInteger x = 0; x < layout.width; ++x) {
            uint32_t h = uint32_t(x) * 0x1f123bb5u ^ uint32_t(y) * 0x5f356495u ^ 0x9e3779b9u;
            h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
            row[x * 4] = uint8_t(h); row[x * 4 + 1] = uint8_t(h >> 8); row[x * 4 + 2] = uint8_t(h >> 16);
            row[x * 4 + 3] = (h & 1) ? 31 : 63;
        }
    }
}
static void ufr_cpp_evidence_copy(id<MTLBlitCommandEncoder> encoder, id<MTLTexture> texture,
                                 id<MTLBuffer> buffer, const UFRCPPSpatialEvidenceLayout& layout)
{
    [encoder copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
        sourceSize:MTLSizeMake(layout.width, layout.height, 1) toBuffer:buffer destinationOffset:0
        destinationBytesPerRow:layout.bytesPerRow destinationBytesPerImage:layout.bytes];
}

static bool ufr_cpp_spatial_poison_output(id commandBuffer, id<MTLTexture> output)
{
    uint64_t generation = ufr_cpp_evidence_gate(true); if (!generation) return true;
    uintptr_t address = (uintptr_t)(__bridge void*)commandBuffer;
    uintptr_t owner = g_ufr_cpp_evidence_owner.load(std::memory_order_acquire);
    if (owner && owner != address) return true;
    if (!commandBuffer || !output) return false;
    auto& state = ufr_cpp_evidence_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_evidence_current(generation) || !ufr_cpp_evidence_gate(true)) return true;
    owner = g_ufr_cpp_evidence_owner.load(std::memory_order_relaxed);
    if (owner && owner != address) return true;
    UFRProbeScope internal;
    UFRCPPSpatialEvidenceRecord* existing = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_evidence_record_key);
    if (existing) {
        if (existing->generation != generation) return false;
        if (existing->completed) return true;
        return !existing->failed && existing->poisonEncoded && existing->output == output;
    }
    // The arm is single-use, even if Metal recycles the consumed CB's address.
    // A pointer match without our association is a different object; let its
    // ordinary FX work proceed without another poison or evidence writer.
    if (owner) return true;
    id<MTLCommandBuffer> cb = (id<MTLCommandBuffer>)commandBuffer;
    if (![cb respondsToSelector:@selector(status)] || ![cb respondsToSelector:@selector(device)] ||
        ![cb respondsToSelector:@selector(addCompletedHandler:)] || ![cb respondsToSelector:@selector(blitCommandEncoder)] ||
        cb.status != MTLCommandBufferStatusNotEnqueued) return false;
    UFRCPPSpatialEvidenceRecord* record = [UFRCPPSpatialEvidenceRecord new];
    record->generation = generation; record->commandBufferAddress = address; record->tag = state.tag;
    record->metadata = [@{ @"schema": @"ufr-cpp-spatial-pixels-v1", @"tag": record->tag, @"processID": @((int)getpid()),
        @"generation": @(generation), @"commandBuffer": ufr_cpp_evidence_pointer(commandBuffer),
        @"commandBufferLabel": ufr_cpp_evidence_string(cb.label), @"status": @"pending",
        @"notBefore": @(g_ufr_cpp_evidence_not_before.load()), @"until": @(g_ufr_cpp_evidence_until.load()),
        @"poisonAtSeconds": ufr_cpp_evidence_finite(since_start()), @"armPower": ufr_cpp_evidence_power(),
        @"poisonEncoded": @NO, @"readbackEncoded": @NO, @"rawFiles": @[],
        @"poisonRecipe": @"uint32 h=(x*0x1f123bb5)^(y*0x5f356495)^0x9e3779b9; h^=h>>16; h*=0x7feb352d; h^=h>>15; h*=0x846ca68b; h^=h>>16; RGBA=(h&255,(h>>8)&255,(h>>16)&255,(h&1)?31:63); padding=0; all uint32 ops wrap",
        @"rawLayout": @"row-padded; bytesPerRow aligned to 256; four bytes per pixel; padding is not image pixels",
        @"acceptanceBoundary": @"spatial-module genuine encode + exact applied slot0 + original final end returned + zero open encoders" } mutableCopy];
    state.current = record;
    objc_setAssociatedObject(commandBuffer, &g_ufr_cpp_evidence_record_key, record, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    g_ufr_cpp_evidence_owner.store(address, std::memory_order_release);
    @try {
        // Registered before allocation/first blit. Block captures record only;
        // the callback's actual completed CB is never stored or captured.
        [cb addCompletedHandler:^(id<MTLCommandBuffer> finished) { ufr_cpp_evidence_completed(record, finished); }];
        record->handlerRegistered = true;
        id<MTLDevice> device = cb.device;
        if (!device || !ufr_cpp_evidence_valid_output(output, device)) {
            ufr_cpp_evidence_fail(record, @"unsupported-output-texture"); return false;
        }
        if (!ufr_cpp_evidence_layout(2016, 1260, MTLPixelFormatRGBA8Unorm, record->sourceLayout) ||
            !ufr_cpp_evidence_layout(3024, 1890, MTLPixelFormatRGBA8Unorm, record->outputLayout)) {
            ufr_cpp_evidence_fail(record, @"invalid-row-layout"); return false;
        }
        uint64_t raw = uint64_t(record->sourceLayout.bytes) + uint64_t(record->outputLayout.bytes) * 3;
        uint64_t total = raw + record->outputLayout.bytes;
        record->metadata[@"byteBudget"] = @{ @"rawBytes": @(raw), @"reservedBufferBytes": @(total),
            @"maxRawBytes": @(UFRCPPSpatialEvidenceMaxRawBytes), @"maxPerBufferBytes": @(UFRCPPSpatialEvidenceMaxBufferBytes),
            @"maxLiveBufferBytes": @(UFRCPPSpatialEvidenceMaxLiveBufferBytes) };
        if (raw > UFRCPPSpatialEvidenceMaxRawBytes || total > UFRCPPSpatialEvidenceMaxLiveBufferBytes) {
            ufr_cpp_evidence_fail(record, @"capture-byte-budget"); return false;
        }
        if ([device respondsToSelector:@selector(maxBufferLength)] && device.maxBufferLength < record->outputLayout.bytes) {
            ufr_cpp_evidence_fail(record, @"device-buffer-limit"); return false;
        }
        if (!ufr_cpp_evidence_reserve(total)) { ufr_cpp_evidence_fail(record, @"global-buffer-budget"); return false; }
        record->reservedBytes = total; record->output = output;
        record->metadata[@"output"] = ufr_cpp_evidence_texture(output, record->outputLayout);
        if (!ufr_cpp_evidence_current(generation)) return false;
        record->poisonUpload = ufr_cpp_evidence_buffer(device, record->outputLayout);
        record->poisonBefore = ufr_cpp_evidence_buffer(device, record->outputLayout);
        if (!record->poisonUpload || !record->poisonBefore) { ufr_cpp_evidence_fail(record, @"poison-buffer-allocation"); return false; }
        ufr_cpp_evidence_poison_bytes(record->poisonUpload, record->outputLayout);
        if (!ufr_cpp_evidence_current(generation)) return false;
        id<MTLBlitCommandEncoder> encoder = [cb blitCommandEncoder];
        if (!encoder) { ufr_cpp_evidence_fail(record, @"poison-blit-unavailable"); return false; }
        @try {
            [encoder copyFromBuffer:record->poisonUpload sourceOffset:0 sourceBytesPerRow:record->outputLayout.bytesPerRow
                sourceBytesPerImage:record->outputLayout.bytes sourceSize:MTLSizeMake(3024, 1890, 1)
                toTexture:output destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            ufr_cpp_evidence_copy(encoder, output, record->poisonBefore, record->outputLayout);
        } @finally { [encoder endEncoding]; }
        record->poisonEncoded = true; record->metadata[@"poisonEncoded"] = @YES;
        return true;
    } @catch (__unused NSException* exception) {
        ufr_cpp_evidence_fail(record, @"poison-setup-exception");
        if (!record->handlerRegistered) { ufr_cpp_evidence_release(record); ufr_cpp_evidence_queue_write(record); }
        return false;
    }
}

static void ufr_cpp_spatial_evidence_commit(id commandBuffer)
{
    uint64_t generation = ufr_cpp_evidence_gate(false); if (!generation || !commandBuffer) return;
    uintptr_t address = (uintptr_t)(__bridge void*)commandBuffer;
    if (g_ufr_cpp_evidence_owner.load(std::memory_order_acquire) != address) return;
    // The spatial mutex may call poison while held. Never call this getter
    // under the evidence mutex: obtain ARC strong real textures first.
    id<MTLTexture> source = nil, output = nil, drawable = nil;
    bool eligible = ufr_cpp_spatial_evidence_textures(commandBuffer, &source, &output, &drawable);
    auto& state = ufr_cpp_evidence_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_evidence_current(generation)) return;
    UFRProbeScope internal;
    UFRCPPSpatialEvidenceRecord* record = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_evidence_record_key);
    if (!record || record->generation != generation || record->completed || record->commitAttempted) return;
    record->commitAttempted = true;
    if (record->failed || !record->poisonEncoded || !record->handlerRegistered) return;
    @try {
        if (!eligible) { ufr_cpp_evidence_fail(record, @"spatial-final-evidence-rejected"); return; }
        if (output != record->output || source == output || source == drawable || output == drawable) {
            ufr_cpp_evidence_fail(record, @"poison-output-identity-mismatch"); return;
        }
        id<MTLCommandBuffer> cb = (id<MTLCommandBuffer>)commandBuffer;
        id<MTLDevice> device = cb.device;
        if (cb.status != MTLCommandBufferStatusNotEnqueued) { ufr_cpp_evidence_fail(record, @"readback-after-commit"); return; }
        if (!ufr_cpp_evidence_valid_texture(source, device, 2016, 1260, MTLPixelFormatRGBA8Unorm, MTLTextureUsageShaderRead)) {
            ufr_cpp_evidence_fail(record, @"unsupported-source-texture"); return;
        }
        if (!ufr_cpp_evidence_valid_output(output, device)) {
            ufr_cpp_evidence_fail(record, @"unsupported-final-output-texture"); return;
        }
        // CAMetalLayer can supply Shared storage on Apple silicon. This remains
        // a GPU blit; same-device/geometry/format and !framebufferOnly still apply.
        if (!ufr_cpp_evidence_valid_texture(drawable, device, 3024, 1890, MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget, true)) {
            ufr_cpp_evidence_fail(record, @"unsupported-drawable-texture"); return;
        }
        record->source = source; record->drawable = drawable;
        record->metadata[@"source"] = ufr_cpp_evidence_texture(source, record->sourceLayout);
        UFRCPPSpatialEvidenceLayout drawLayout = record->outputLayout; drawLayout.pixelFormat = MTLPixelFormatBGRA8Unorm;
        record->metadata[@"drawable"] = ufr_cpp_evidence_texture(drawable, drawLayout);
        record->sourcePixels = ufr_cpp_evidence_buffer(device, record->sourceLayout);
        record->outputPixels = ufr_cpp_evidence_buffer(device, record->outputLayout);
        record->drawablePixels = ufr_cpp_evidence_buffer(device, record->outputLayout);
        if (!record->sourcePixels || !record->outputPixels || !record->drawablePixels) {
            ufr_cpp_evidence_fail(record, @"readback-buffer-allocation"); return;
        }
        if (!ufr_cpp_evidence_current(generation)) return;
        id<MTLBlitCommandEncoder> encoder = [cb blitCommandEncoder];
        if (!encoder) { ufr_cpp_evidence_fail(record, @"readback-blit-unavailable"); return; }
        @try {
            ufr_cpp_evidence_copy(encoder, source, record->sourcePixels, record->sourceLayout);
            ufr_cpp_evidence_copy(encoder, output, record->outputPixels, record->outputLayout);
            ufr_cpp_evidence_copy(encoder, drawable, record->drawablePixels, record->outputLayout);
        } @finally { [encoder endEncoding]; }
        record->readbackEncoded = true; record->metadata[@"readbackEncoded"] = @YES;
        record->metadata[@"readbackAtSeconds"] = ufr_cpp_evidence_finite(since_start());
    } @catch (__unused NSException* exception) { ufr_cpp_evidence_fail(record, @"readback-setup-exception"); }
}
