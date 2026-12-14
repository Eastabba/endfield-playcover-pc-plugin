// Native evidence records and digest helpers for reproducible probes.
#pragma once

#include <CommonCrypto/CommonDigest.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <unistd.h>

// Included after Metal/Probe and before the CPU color observer. This module
// installs no hooks and only reads the two real, already rendered textures.
#define UFR_CPP_NATIVE_EVIDENCE_API 1
static dispatch_queue_t ufr_diagnostics_queue(void);
static constexpr uint64_t UFRCPPNativeEvidenceMaxLiveBytes = 64ull * 1024 * 1024;
static constexpr NSUInteger UFRCPPNativeEvidenceJSONBytes = 64 * 1024;
static constexpr NSUInteger UFRCPPNativeEvidenceClosureBytes = 24 * 1024;
static constexpr NSUInteger UFRCPPNativeEvidenceWidth = 3024, UFRCPPNativeEvidenceHeight = 1890;
static constexpr NSUInteger UFRCPPNativeEvidenceRowBytes = 12288;
static constexpr NSUInteger UFRCPPNativeEvidenceTextureBytes = 23224320;
static constexpr uint64_t UFRCPPNativeEvidenceCaptureBytes = 46448640;
static_assert(UFRCPPNativeEvidenceRowBytes == ((3024 * 4 + 255) & ~255), "256-byte rows");
static_assert(UFRCPPNativeEvidenceTextureBytes == UFRCPPNativeEvidenceRowBytes * 1890, "full padded image");
static_assert(UFRCPPNativeEvidenceCaptureBytes < UFRCPPNativeEvidenceMaxLiveBytes, "bounded two-buffer capture");

static std::atomic<uint64_t> g_ufr_cpp_native_generation{0};
static std::atomic<uintptr_t> g_ufr_cpp_native_owner{0};
static std::atomic<double> g_ufr_cpp_native_not_before{0}, g_ufr_cpp_native_until{0};
// A zero -> full-capture CAS is both the byte budget and the one-flight slot.
// It includes a cached, uncommitted note and remains charged through the writer.
static std::atomic<uint64_t> g_ufr_cpp_native_live_buffer_bytes{0};
static char g_ufr_cpp_native_record_key;

@interface UFRCPPNativeEvidenceRecord : NSObject {
@public
    uint64_t generation;
    uintptr_t commandBufferAddress;
    std::atomic<uint64_t> reservedBytes;
    std::atomic<bool> released, completed, commitAttempted, failed, readbackEncoded;
    bool handlerRegistered;
    __strong NSString* tag;
    __strong NSDictionary* closure;
    __strong NSMutableDictionary* metadata;
    __strong id<MTLTexture> source, drawable;
    __strong id<MTLBuffer> sourcePixels, drawablePixels;
}
@end

static void ufr_cpp_native_release(UFRCPPNativeEvidenceRecord* record)
{
    if (!record || record->released.exchange(true, std::memory_order_acq_rel)) return;
    // No mutex, Metal getter, Foundation allocation, or generation mutation.
    // All staging owners disappear before the slot becomes available again.
    record->sourcePixels = nil; record->drawablePixels = nil;
    record->source = nil; record->drawable = nil;
    record->metadata = nil; record->closure = nil; record->tag = nil;
    uint64_t bytes = record->reservedBytes.exchange(0, std::memory_order_acq_rel);
    if (bytes) g_ufr_cpp_native_live_buffer_bytes.fetch_sub(bytes, std::memory_order_acq_rel);
}
@implementation UFRCPPNativeEvidenceRecord
- (instancetype)init
{
    if ((self = [super init])) {
        reservedBytes.store(0); released.store(false); completed.store(false);
        commitAttempted.store(false); failed.store(false); readbackEncoded.store(false);
    }
    return self;
}
- (void)dealloc
{
    // A discarded, never committed CB drops its association and completion
    // block. There is no strong CB reference and no recursive state lock here.
    ufr_cpp_native_release(self);
}
@end

struct UFRCPPNativeEvidenceState {
    std::mutex mutex;
    uint64_t nextGeneration = 0;
    __strong NSString* tag = nil;
    __strong NSDictionary* armPower = nil;
};
static UFRCPPNativeEvidenceState& ufr_cpp_native_state()
{
    static auto* state = new UFRCPPNativeEvidenceState; // Process lifetime, like the other probes.
    return *state;
}
static bool ufr_cpp_native_current(uint64_t generation)
{
    return !ufr_runtime_stopping() && generation &&
        g_ufr_cpp_native_generation.load(std::memory_order_acquire) == generation;
}
static uint64_t ufr_cpp_native_gate(bool window)
{
    if (ufr_runtime_stopping() || g_probeInternal) return 0;
    uint64_t generation = g_ufr_cpp_native_generation.load(std::memory_order_acquire);
    if (!generation) return 0;
    if (window) {
        double now = since_start();
        if (!std::isfinite(now) || now < g_ufr_cpp_native_not_before.load(std::memory_order_relaxed) ||
            now > g_ufr_cpp_native_until.load(std::memory_order_relaxed)) return 0;
    }
    return generation;
}
static bool ufr_cpp_native_evidence_requested()
{
    // Default OFF/internal/stop/expired/consumed/busy are C/atomic-only paths.
    return ufr_cpp_native_gate(true) && !g_ufr_cpp_native_owner.load(std::memory_order_acquire) &&
        !g_ufr_cpp_native_live_buffer_bytes.load(std::memory_order_acquire);
}
static NSString* ufr_cpp_native_pointer(id object)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)object]; }
static id ufr_cpp_native_finite(double value)
{ return std::isfinite(value) ? (id)@(value) : (id)[NSNull null]; }
static NSDictionary* ufr_cpp_native_power()
{
    NSProcessInfo* info = [NSProcessInfo processInfo];
    id lowPower = [NSNull null], thermal = [NSNull null];
    if (@available(macOS 12.0, iOS 9.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(isLowPowerModeEnabled)]) lowPower = @(info.lowPowerModeEnabled);
    }
    if (@available(macOS 10.10.3, iOS 11.0, macCatalyst 13.0, *)) {
        if ([info respondsToSelector:@selector(thermalState)]) thermal = @(info.thermalState);
    }
    return @{ @"source": @"NSProcessInfo-public", @"atSeconds": ufr_cpp_native_finite(since_start()),
              @"lowPowerModeEnabled": lowPower, @"thermalState": thermal };
}

// Copy only bounded JSON primitives. In particular no texture, shader token,
// mutable nested dictionary, or caller-owned custom object enters the writer.
static id ufr_cpp_native_json_copy(id value, unsigned depth, unsigned& nodes)
{
    if (!value || depth > 7 || ++nodes > 768) return nil;
    if (value == [NSNull null]) return value;
    if ([value isKindOfClass:[NSString class]]) return [(NSString*)value length] <= 512 ? [value copy] : nil;
    if ([value isKindOfClass:[NSNumber class]]) return std::isfinite([value doubleValue]) ? [value copy] : nil;
    if ([value isKindOfClass:[NSArray class]]) {
        if ([value count] > 64) return nil;
        NSMutableArray* result = [NSMutableArray arrayWithCapacity:[value count]];
        for (id child in value) { id copy = ufr_cpp_native_json_copy(child, depth + 1, nodes); if (!copy) return nil; [result addObject:copy]; }
        return [result copy];
    }
    if ([value isKindOfClass:[NSDictionary class]]) {
        if ([value count] > 64) return nil;
        NSMutableDictionary* result = [NSMutableDictionary dictionaryWithCapacity:[value count]];
        for (id key in value) {
            if (![key isKindOfClass:[NSString class]] || ![key length] || [key length] > 96) return nil;
            id copy = ufr_cpp_native_json_copy(value[key], depth + 1, nodes); if (!copy) return nil;
            result[[key copy]] = copy;
        }
        return [result copy];
    }
    return nil;
}
static bool ufr_cpp_native_uint(id value, uint64_t& result)
{
    if (![value isKindOfClass:[NSNumber class]] || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) return false;
    const char* type = [value objCType];
    if (!type || !strchr("cCsSiIlLqQ", type[0]) || [value doubleValue] < 0) return false;
    result = [value unsignedLongLongValue]; return true;
}
static bool ufr_cpp_native_number(NSDictionary* metadata, NSString* key, uint64_t expected)
{ uint64_t actual = 0; return ufr_cpp_native_uint(metadata[key], actual) && actual == expected; }
static bool ufr_cpp_native_true(id value)
{ return [value isKindOfClass:[NSNumber class]] && CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID() && [value boolValue]; }
static bool ufr_cpp_native_object_string(id value)
{
    if (![value isKindOfClass:[NSString class]] || [value length] < 3 || [value length] > 18 || ![value hasPrefix:@"0x"]) return false;
    bool nonzero = false;
    for (NSUInteger i = 2; i < [value length]; ++i) {
        unichar c = [value characterAtIndex:i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        nonzero |= c != '0';
    }
    return nonzero;
}
static bool ufr_cpp_native_cached_texture(NSDictionary* metadata, id texture, MTLPixelFormat format, MTLStorageMode storage)
{
    if (![metadata isKindOfClass:[NSDictionary class]] || ![metadata[@"object"] isEqual:ufr_cpp_native_pointer(texture)] ||
        !ufr_cpp_native_number(metadata, @"width", 3024) || !ufr_cpp_native_number(metadata, @"height", 1890) ||
        !ufr_cpp_native_number(metadata, @"pixelFormat", format) || !ufr_cpp_native_number(metadata, @"storageMode", storage) ||
        !ufr_cpp_native_number(metadata, @"sampleCount", 1) || !ufr_cpp_native_number(metadata, @"parentChainDepth", 0) ||
        metadata[@"parentObject"] != [NSNull null] || !ufr_cpp_native_true(metadata[@"rootKnown"]) ||
        ![metadata[@"rootObject"] isEqual:metadata[@"object"]]) return false;
    uint64_t usage = 0;
    id resource = metadata[@"gpuResourceID"], rootResource = metadata[@"rootGpuResourceID"];
    if (!resource || !rootResource || ![resource isEqual:rootResource]) return false;
    uint64_t resourceID = 0;
    if (resource != [NSNull null] && !ufr_cpp_native_uint(resource, resourceID)) return false;
    return ufr_cpp_native_uint(metadata[@"usage"], usage) &&
        (usage & (format == MTLPixelFormatRGBA8Unorm ? MTLTextureUsageShaderRead : MTLTextureUsageRenderTarget));
}
static bool ufr_cpp_native_closure(NSDictionary* value, id source, id drawable)
{
    if (![value isKindOfClass:[NSDictionary class]] || ![value[@"schema"] isEqual:@"ufr.cpp-native-observer.v1"]) return false;
    for (NSString* key in @[@"allEncodersClosed", @"endReturned", @"bindReturned", @"firstDrawReturned", @"producerEndReturned"])
        if (!ufr_cpp_native_true(value[key])) return false;
    NSString* keys[] = {@"slot", @"vertices", @"primitiveType", @"vertexStart", @"instanceCount", @"baseInstance"};
    const uint64_t expected[] = {0, 3, 3, 0, 1, 0};
    for (unsigned i = 0; i < 6; ++i) if (!ufr_cpp_native_number(value, keys[i], expected[i])) return false;
    NSString* sequenceKeys[] = {@"producerEndSequence", @"sourceBindSequence", @"firstDrawSequence", @"endSequence"};
    uint64_t previous = 0;
    for (NSString* key : sequenceKeys) { uint64_t sequence = 0; if (!ufr_cpp_native_uint(value[key], sequence) || sequence <= previous) return false; previous = sequence; }
    uint64_t producer = 0, pass = 0, count = 0, aux = 0;
    if (!ufr_cpp_native_uint(value[@"producerOrdinal"], producer) || !ufr_cpp_native_uint(value[@"passOrdinal"], pass) ||
        !ufr_cpp_native_uint(value[@"renderPassCount"], count) || !ufr_cpp_native_uint(value[@"auxEncoderCount"], aux) ||
        producer >= pass || pass >= count || !count || count > 64 || aux > 64 ||
        !ufr_cpp_native_object_string(value[@"pipelineObject"]) || ![value[@"pipelineIdentity"] isKindOfClass:[NSDictionary class]]) return false;
    id pipelineObject = value[@"pipelineIdentity"][@"pipelineObject"];
    if (pipelineObject && ![pipelineObject isEqual:value[@"pipelineObject"]]) return false;
    if (!(source && drawable && source != drawable &&
        ufr_cpp_native_cached_texture(value[@"source"], source, MTLPixelFormatRGBA8Unorm, MTLStorageModePrivate) &&
        ufr_cpp_native_cached_texture(value[@"drawable"], drawable, MTLPixelFormatBGRA8Unorm, MTLStorageModeShared))) return false;
    uint64_t a = 0, b = 0;
    return !(ufr_cpp_native_uint(value[@"source"][@"gpuResourceID"], a) &&
        ufr_cpp_native_uint(value[@"drawable"][@"gpuResourceID"], b) && a && b && a == b);
}

static void ufr_cpp_native_pixels_arm(NSString* tag, double notBefore, double until)
{
    if (ufr_runtime_stopping() || g_probeInternal) return;
    auto& state = ufr_cpp_native_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    g_ufr_cpp_native_generation.store(0, std::memory_order_release);
    g_ufr_cpp_native_owner.store(0, std::memory_order_release);
    state.tag = nil; state.armPower = nil;
    @try {
        double now = since_start();
        if (![tag isKindOfClass:[NSString class]] || !tag.length || tag.length > 40 || !std::isfinite(now) ||
            !std::isfinite(notBefore) || !std::isfinite(until) || notBefore < now || until <= notBefore ||
            until - now > 30) return;
        for (NSUInteger i = 0; i < tag.length; ++i) {
            unichar c = [tag characterAtIndex:i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return;
        }
        state.tag = [tag copy]; state.armPower = ufr_cpp_native_power();
        g_ufr_cpp_native_not_before.store(notBefore, std::memory_order_relaxed);
        g_ufr_cpp_native_until.store(until, std::memory_order_relaxed);
        if (!++state.nextGeneration) ++state.nextGeneration;
        if (!ufr_runtime_stopping()) g_ufr_cpp_native_generation.store(state.nextGeneration, std::memory_order_release);
    } @catch (__unused NSException* exception) { state.tag = nil; state.armPower = nil; }
}

static void ufr_cpp_native_evidence_note_final(id commandBuffer, id<MTLTexture> source,
                                             id<MTLTexture> drawable, NSDictionary* immutableClosure)
{
    if (!ufr_cpp_native_evidence_requested() || !commandBuffer || !source || !drawable || !immutableClosure) return;
    uint64_t generation = g_ufr_cpp_native_generation.load(std::memory_order_acquire);
    auto& state = ufr_cpp_native_state(); std::lock_guard<std::mutex> lock(state.mutex);
    if (!ufr_cpp_native_current(generation) || !ufr_cpp_native_evidence_requested()) return;
    UFRProbeScope internal;
    UFRCPPNativeEvidenceRecord* record = nil;
    bool reserved = false;
    @try {
        if (objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_native_record_key) ||
            !ufr_cpp_native_closure(immutableClosure, source, drawable)) return;
        unsigned nodes = 0;
        NSDictionary* closure = ufr_cpp_native_json_copy(immutableClosure, 0, nodes);
        if (!closure) return;
        NSData* json = [NSJSONSerialization dataWithJSONObject:closure options:0 error:nil];
        if (!json.length || json.length > UFRCPPNativeEvidenceClosureBytes || !ufr_cpp_native_current(generation)) return;
        uint64_t zero = 0;
        if (!g_ufr_cpp_native_live_buffer_bytes.compare_exchange_strong(zero, UFRCPPNativeEvidenceCaptureBytes,
                std::memory_order_acq_rel, std::memory_order_acquire)) return;
        reserved = true;
        record = [UFRCPPNativeEvidenceRecord new];
        if (!record) { g_ufr_cpp_native_live_buffer_bytes.fetch_sub(UFRCPPNativeEvidenceCaptureBytes); return; }
        record->reservedBytes.store(UFRCPPNativeEvidenceCaptureBytes);
        record->generation = generation; record->commandBufferAddress = (uintptr_t)(__bridge void*)commandBuffer;
        record->tag = state.tag; record->closure = closure; record->source = source; record->drawable = drawable;
        record->metadata = [@{ @"schema": @"ufr-cpp-native-pixels-v1", @"status": @"pending", @"tag": record->tag,
            @"processID": @((int)getpid()), @"generation": @(generation), @"commandBuffer": ufr_cpp_native_pointer(commandBuffer),
            @"closure": closure, @"readbackEncoded": @NO, @"armPower": state.armPower,
            @"byteBudget": @{ @"reservedBufferBytes": @(UFRCPPNativeEvidenceCaptureBytes), @"maxLiveBufferBytes": @(UFRCPPNativeEvidenceMaxLiveBytes) },
            @"rawLayout": @"RGBA70/BGRA80; level0/slice0; four bytes per pixel; 256-aligned rows; zero padding" } mutableCopy];
        if (!ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
        objc_setAssociatedObject(commandBuffer, &g_ufr_cpp_native_record_key, record, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        g_ufr_cpp_native_owner.store(record->commandBufferAddress, std::memory_order_release);
    } @catch (__unused NSException* exception) {
        if (record) ufr_cpp_native_release(record);
        else if (reserved) g_ufr_cpp_native_live_buffer_bytes.fetch_sub(UFRCPPNativeEvidenceCaptureBytes);
    }
}

static bool ufr_cpp_native_actual_texture(id<MTLTexture> texture, id<MTLDevice> device,
                                         MTLPixelFormat format, MTLStorageMode storage)
{
    return texture && texture.device == device && texture.width == 3024 && texture.height == 1890 &&
        texture.depth == 1 && texture.arrayLength == 1 && texture.mipmapLevelCount == 1 && texture.sampleCount == 1 &&
        texture.textureType == MTLTextureType2D && texture.pixelFormat == format && texture.storageMode == storage &&
        (texture.usage & (format == MTLPixelFormatRGBA8Unorm ? MTLTextureUsageShaderRead : MTLTextureUsageRenderTarget)) &&
        !texture.framebufferOnly && !texture.parentTexture && !texture.buffer && ![texture isAliasable];
}
static bool ufr_cpp_native_resource_alias(id<MTLTexture> source, id<MTLTexture> drawable)
{
    if (source == drawable) return true;
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        if ([source respondsToSelector:@selector(gpuResourceID)] && [drawable respondsToSelector:@selector(gpuResourceID)]) {
            uint64_t a = source.gpuResourceID._impl, b = drawable.gpuResourceID._impl;
            if (a && b && a == b) return true;
        }
    }
    return false;
}
static id<MTLBuffer> ufr_cpp_native_buffer(id<MTLDevice> device) NS_RETURNS_RETAINED
{
    id<MTLBuffer> __attribute__((objc_precise_lifetime)) buffer =
        [device newBufferWithLength:UFRCPPNativeEvidenceTextureBytes options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeDefaultCache];
    if (!buffer || buffer.length != UFRCPPNativeEvidenceTextureBytes || buffer.storageMode != MTLStorageModeShared || !buffer.contents) return nil;
    memset(buffer.contents, 0, UFRCPPNativeEvidenceTextureBytes); return buffer;
}
static void ufr_cpp_native_copy(id<MTLBlitCommandEncoder> encoder, id<MTLTexture> texture, id<MTLBuffer> buffer)
{
    [encoder copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
        sourceSize:MTLSizeMake(3024, 1890, 1) toBuffer:buffer destinationOffset:0
        destinationBytesPerRow:UFRCPPNativeEvidenceRowBytes destinationBytesPerImage:UFRCPPNativeEvidenceTextureBytes];
}
static NSString* ufr_cpp_native_filename(UFRCPPNativeEvidenceRecord* record, NSString* role)
{
    return [NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSString stringWithFormat:@"ufr-cpp-native-pixels-%@-%d-%@", record->tag, (int)getpid(), role]];
}
static NSString* ufr_cpp_native_sha256(const void* bytes, size_t length)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    CC_SHA256(bytes, (CC_LONG)length, digest);
#pragma clang diagnostic pop
    char hex[CC_SHA256_DIGEST_LENGTH * 2 + 1];
    const char* digits = "0123456789abcdef";
    for (unsigned i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i) { hex[i * 2] = digits[digest[i] >> 4]; hex[i * 2 + 1] = digits[digest[i] & 15]; }
    hex[sizeof(hex) - 1] = 0; return [NSString stringWithUTF8String:hex];
}
struct UFRCPPNativeWriteCleanup {
    __strong UFRCPPNativeEvidenceRecord* record;
    std::array<std::string, 3> paths;
    bool owned[3] = {false, false, false};
    bool published = false;
    ~UFRCPPNativeWriteCleanup()
    {
        if (!published || !ufr_cpp_native_current(record->generation))
            for (unsigned i = 0; i < 3; ++i) if (owned[i]) unlink(paths[i].c_str());
        ufr_cpp_native_release(record);
    }
};
static bool ufr_cpp_native_write_bytes(UFRCPPNativeWriteCleanup& cleanup, unsigned index,
                                      const void* bytes, size_t length)
{
    if (!ufr_cpp_native_current(cleanup.record->generation)) return false;
    int fd = open(cleanup.paths[index].c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    cleanup.owned[index] = true;
    size_t offset = 0; bool ok = true;
    while (offset < length) {
        if (!ufr_cpp_native_current(cleanup.record->generation)) { ok = false; break; }
        size_t chunk = std::min<size_t>(length - offset, 1024 * 1024);
        ssize_t written = write(fd, (const uint8_t*)bytes + offset, chunk);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { ok = false; break; }
        offset += (size_t)written;
    }
    if (close(fd)) ok = false;
    return ok && offset == length && ufr_cpp_native_current(cleanup.record->generation);
}
static void ufr_cpp_native_queue_write(UFRCPPNativeEvidenceRecord* record)
{
    dispatch_async(ufr_diagnostics_queue(), ^{
        // The cleanup outlives the pool and all interior-pointer owners.
        UFRCPPNativeWriteCleanup cleanup{record, {}, {false, false, false}, false};
        if (!ufr_cpp_native_current(record->generation) || record->released.load()) return;
        @autoreleasepool {
            UFRProbeScope internal;
            @try {
                NSMutableDictionary* metadata = [record->metadata mutableCopy];
                NSMutableArray* files = [NSMutableArray arrayWithCapacity:2];
                NSString* roles[] = {@"source", @"drawable"};
                for (unsigned i = 0; i < 2; ++i) {
                    if (!ufr_cpp_native_current(record->generation)) return;
                    id<MTLBuffer> __attribute__((objc_precise_lifetime)) owner = i ? record->drawablePixels : record->sourcePixels;
                    const void* bytes = owner.contents;
                    if (!bytes || !ufr_cpp_native_current(record->generation)) return;
                    NSString* filename = ufr_cpp_native_filename(record, [roles[i] stringByAppendingString:@".raw"]);
                    cleanup.paths[i] = filename.fileSystemRepresentation;
                    NSString* sha = ufr_cpp_native_sha256(bytes, UFRCPPNativeEvidenceTextureBytes);
                    if (!ufr_cpp_native_write_bytes(cleanup, i, bytes, UFRCPPNativeEvidenceTextureBytes)) return;
                    [files addObject:@{ @"role": roles[i], @"path": filename, @"width": @3024, @"height": @1890,
                        @"bytesPerRow": @12288, @"bytes": @23224320, @"pixelFormat": @(i ? 80 : 70), @"sha256": sha }];
                }
                if (!ufr_cpp_native_current(record->generation)) return;
                metadata[@"rawFiles"] = [files copy];
                NSData* json = [NSJSONSerialization dataWithJSONObject:metadata options:NSJSONWritingSortedKeys error:nil];
                if (!json.length || json.length > UFRCPPNativeEvidenceJSONBytes || !ufr_cpp_native_current(record->generation)) return;
                cleanup.paths[2] = ufr_cpp_native_filename(record, @"metadata.json").fileSystemRepresentation;
                if (ufr_cpp_native_write_bytes(cleanup, 2, json.bytes, json.length)) cleanup.published = true;
            } @catch (__unused NSException* exception) { /* Exact owned-path and budget cleanup below. */ }
        }
    });
}
static void ufr_cpp_native_completed(UFRCPPNativeEvidenceRecord* record, id<MTLCommandBuffer> finished)
{
    if (record->completed.exchange(true, std::memory_order_acq_rel) || record->released.load()) return;
    if ((uintptr_t)(__bridge void*)finished != record->commandBufferAddress ||
        !ufr_cpp_native_current(record->generation) || record->failed.load() || !record->readbackEncoded.load()) {
        ufr_cpp_native_release(record); return;
    }
    UFRProbeScope internal;
    @try {
        // Error/stale/stop completions never query GPU timing or pixel bytes.
        MTLCommandBufferStatus status = finished.status;
        if (status != MTLCommandBufferStatusCompleted || !ufr_cpp_native_current(record->generation)) { ufr_cpp_native_release(record); return; }
        NSError* error = finished.error;
        if (error || !ufr_cpp_native_current(record->generation)) { ufr_cpp_native_release(record); return; }
        double start = finished.GPUStartTime;
        if (!ufr_cpp_native_current(record->generation)) { ufr_cpp_native_release(record); return; }
        double end = finished.GPUEndTime;
        if (!std::isfinite(start) || !std::isfinite(end) || start <= 0 || end <= start ||
            !ufr_cpp_native_current(record->generation)) { ufr_cpp_native_release(record); return; }
        record->metadata[@"completion"] = @{ @"commandBufferStatus": @(status), @"error": [NSNull null],
            @"gpuStartTime": @(start), @"gpuEndTime": @(end), @"gpuElapsedMilliseconds": @((end - start) * 1000),
            @"atSeconds": ufr_cpp_native_finite(since_start()) };
        record->metadata[@"completionPower"] = ufr_cpp_native_power();
        record->metadata[@"status"] = @"completed";
        record->source = nil; record->drawable = nil;
        if (!ufr_cpp_native_current(record->generation)) { ufr_cpp_native_release(record); return; }
        ufr_cpp_native_queue_write(record);
    } @catch (__unused NSException* exception) { ufr_cpp_native_release(record); }
}

static void ufr_cpp_native_evidence_commit(id commandBuffer)
{
    uint64_t generation = ufr_cpp_native_gate(false);
    if (!generation || !commandBuffer || g_ufr_cpp_native_owner.load(std::memory_order_acquire) != (uintptr_t)(__bridge void*)commandBuffer) return;
    UFRCPPNativeEvidenceRecord* record = nil;
    {
        auto& state = ufr_cpp_native_state(); std::lock_guard<std::mutex> lock(state.mutex);
        if (!ufr_cpp_native_current(generation)) return;
        UFRProbeScope internal;
        record = objc_getAssociatedObject(commandBuffer, &g_ufr_cpp_native_record_key);
        if (!record || record->generation != generation || record->released.load() || record->commitAttempted.exchange(true)) return;
    }
    // The state mutex is deliberately absent while registering callbacks or
    // calling Metal. A dropped CB can deallocate its record at either boundary.
    if (!ufr_cpp_native_gate(true) || !ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
    UFRProbeScope internal;
    bool encoderCreated = false;
    @try {
        id<MTLCommandBuffer> cb = (id<MTLCommandBuffer>)commandBuffer;
        if (![cb respondsToSelector:@selector(addCompletedHandler:)] || ![cb respondsToSelector:@selector(blitCommandEncoder)] ||
            cb.status != MTLCommandBufferStatusNotEnqueued) { ufr_cpp_native_release(record); return; }
        [cb addCompletedHandler:^(id<MTLCommandBuffer> finished) { ufr_cpp_native_completed(record, finished); }];
        record->handlerRegistered = true;
        if (record->released.load() || !ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
        id<MTLDevice> device = cb.device;
        if (!device || !ufr_cpp_native_actual_texture(record->source, device, MTLPixelFormatRGBA8Unorm, MTLStorageModePrivate) ||
            !ufr_cpp_native_actual_texture(record->drawable, device, MTLPixelFormatBGRA8Unorm, MTLStorageModeShared) ||
            ufr_cpp_native_resource_alias(record->source, record->drawable) ||
            ([device respondsToSelector:@selector(maxBufferLength)] && device.maxBufferLength < UFRCPPNativeEvidenceTextureBytes)) {
            ufr_cpp_native_release(record); return;
        }
        if (!ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
        record->sourcePixels = ufr_cpp_native_buffer(device);
        if (!ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
        record->drawablePixels = ufr_cpp_native_buffer(device);
        if (!record->sourcePixels || !record->drawablePixels || !ufr_cpp_native_current(generation)) { ufr_cpp_native_release(record); return; }
        id<MTLBlitCommandEncoder> encoder = [cb blitCommandEncoder];
        if (!encoder) { ufr_cpp_native_release(record); return; }
        encoderCreated = true;
        @try {
            ufr_cpp_native_copy(encoder, record->source, record->sourcePixels);
            ufr_cpp_native_copy(encoder, record->drawable, record->drawablePixels);
        } @finally { [encoder endEncoding]; }
        record->readbackEncoded.store(true, std::memory_order_release);
        if (ufr_cpp_native_current(generation)) record->metadata[@"readbackEncoded"] = @YES;
    } @catch (__unused NSException* exception) {
        record->failed.store(true, std::memory_order_release);
        // Once an encoder exists, partially encoded copies may still execute.
        // Their buffers survive until actual completion or dropped-CB dealloc.
        if (!encoderCreated) ufr_cpp_native_release(record);
    }
}
