// Standalone GPU/numerical smoke fixture. This does not present frames or test a game.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <simd/simd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <string>
#include <vector>

#ifndef UFR_PROBE_SDK_VERSION
#define UFR_PROBE_SDK_VERSION "unknown"
#endif
#ifndef UFR_PROBE_SOURCE_SHA256
#define UFR_PROBE_SOURCE_SHA256 "unknown"
#endif

namespace {
constexpr NSUInteger kInputWidth = 2016;
constexpr NSUInteger kInputHeight = 1260;
constexpr NSUInteger kOutputWidth = 3024;
constexpr NSUInteger kOutputHeight = 1890;

constexpr NSUInteger kMotionBytesPerPixel = 4;
constexpr float kNearPlane = 0.1f;
constexpr float kFarPlane = 1000.0f;
constexpr float kPlaneDistance = 10.0f;
constexpr float kFieldOfView = 60.0f;
constexpr float kDeltaTime = 1.0f / 60.0f;
constexpr float kTranslationPixelsPerFrame = 16.0f;
constexpr NSUInteger kTranslationMargin = 128;
constexpr NSUInteger kPhaseFitStride = 16;

struct Region {
    NSUInteger x = 0, y = 0, width = kOutputWidth, height = kOutputHeight;
};

struct Options {
    NSUInteger frames = 60;
    NSUInteger warmup = 6;
    double maxRMS = 0.002;
    double maxDifference = 0.02;
    NSString *jsonPath = nil;
    bool translation = false;
    bool bgra8 = false;
    bool help = false;
};

struct Failure {
    int code;
    std::string reason;
};

[[noreturn]] void Fail(int code, NSString *reason) {
    throw Failure{code, reason.UTF8String ?: "Unknown failure"};
}

id FiniteNumber(double number) {
    return std::isfinite(number) ? static_cast<id>(@(number)) : [NSNull null];
}

NSUInteger RowBytes(NSUInteger width, NSUInteger bytesPerPixel) {
    return (width * bytesPerPixel + 255) & ~static_cast<NSUInteger>(255);
}

NSUInteger ParseCount(const char *text, const char *name, NSUInteger lower, NSUInteger upper) {
    errno = 0;
    char *end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (errno || end == text || *end || text[0] == '-' || value < lower || value > upper) {
        Fail(2, [NSString stringWithFormat:@"%s must be an integer in [%lu, %lu]", name,
                 static_cast<unsigned long>(lower), static_cast<unsigned long>(upper)]);
    }
    return static_cast<NSUInteger>(value);
}

double ParseLimit(const char *text, const char *name) {
    errno = 0;
    char *end = nullptr;
    const double value = std::strtod(text, &end);
    if (errno || end == text || *end || !std::isfinite(value) || value < 0 || value > 1) {
        Fail(2, [NSString stringWithFormat:@"%s must be a finite value in [0, 1]", name]);
    }
    return value;
}

Options ParseOptions(int argc, const char *argv[]) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!std::strcmp(arg, "--help") || !std::strcmp(arg, "-h")) {
            options.help = true;
            continue;
        }
        if (i + 1 == argc) Fail(2, [NSString stringWithFormat:@"Missing value for %s", arg]);
        const char *value = argv[++i];
        if (!std::strcmp(arg, "--frames")) options.frames = ParseCount(value, arg, 30, 60);
        else if (!std::strcmp(arg, "--warmup")) options.warmup = ParseCount(value, arg, 1, 120);
        else if (!std::strcmp(arg, "--max-rms")) options.maxRMS = ParseLimit(value, arg);
        else if (!std::strcmp(arg, "--max-diff")) options.maxDifference = ParseLimit(value, arg);
        else if (!std::strcmp(arg, "--color-format")) {
            if (!std::strcmp(value, "rgba16f")) options.bgra8 = false;
            else if (!std::strcmp(value, "bgra8")) options.bgra8 = true;
            else Fail(2, @"--color-format must be rgba16f or bgra8");
        }
        else if (!std::strcmp(arg, "--fixture")) {
            if (!std::strcmp(value, "stationary")) options.translation = false;
            else if (!std::strcmp(value, "translation")) options.translation = true;
            else Fail(2, @"--fixture must be stationary or translation");
        }
        else if (!std::strcmp(arg, "--json")) {
            options.jsonPath = [NSString stringWithUTF8String:value];
            if (!options.jsonPath.length) Fail(2, @"--json requires a valid, nonempty UTF-8 path");
        } else Fail(2, [NSString stringWithFormat:@"Unknown option: %s", arg]);
    }
    return options;
}

// Clang arm64 provides IEEE binary16 storage/conversion; comparisons use float32.
uint16_t ToHalf(float value) {
    const _Float16 half = static_cast<_Float16>(value);
    uint16_t bits = 0;
    static_assert(sizeof(half) == sizeof(bits), "Binary16 storage required");
    std::memcpy(&bits, &half, sizeof(bits));
    return bits;
}

float FromHalf(uint16_t bits) {
    _Float16 half;
    std::memcpy(&half, &bits, sizeof(bits));
    return static_cast<float>(half);
}

// CPU references use linear UNORM (not sRGB), nearest 1/255, with BGRA byte order.
// Every comparison and phase fit reports logical RGBA channels for either storage format.
NSUInteger ColorBytesPerPixel(bool bgra8) { return bgra8 ? 4 : 8; }
NSString *ColorFormatName(bool bgra8) { return bgra8 ? @"BGRA8Unorm" : @"RGBA16Float"; }
NSUInteger StorageChannel(NSUInteger rgbaChannel, bool bgra8) {
    return bgra8 && rgbaChannel < 3 ? 2 - rgbaChannel : rgbaChannel;
}
uint8_t ToUNorm8(float value) {
    return static_cast<uint8_t>(std::floor(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f));
}
uint16_t ColorBits(const void *row, NSUInteger x, NSUInteger channel, bool bgra8) {
    const NSUInteger index = x * 4 + StorageChannel(channel, bgra8);
    return bgra8 ? static_cast<const uint8_t *>(row)[index] : static_cast<const uint16_t *>(row)[index];
}
float ReadColor(const void *row, NSUInteger x, NSUInteger channel, bool bgra8) {
    const uint16_t bits = ColorBits(row, x, channel, bgra8);
    return bgra8 ? static_cast<float>(bits) / 255.0f : FromHalf(bits);
}
void WriteColor(void *row, NSUInteger x, NSUInteger channel, float value, bool bgra8) {
    const NSUInteger index = x * 4 + StorageChannel(channel, bgra8);
    if (bgra8) static_cast<uint8_t *>(row)[index] = ToUNorm8(value);
    else static_cast<uint16_t *>(row)[index] = ToHalf(value);
}
void FillUNormPoison(void *contents, NSUInteger rowBytes) {
    std::memset(contents, 0, rowBytes * kOutputHeight);
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        auto *row = static_cast<uint8_t *>(contents) + y * rowBytes;
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            const bool checker = ((x / 32) + (y / 32)) & 1;
            // All four channels are poisoned; alpha is always zero, unlike opaque references.
            row[x * 4] = checker ? 255 : 0;
            row[x * 4 + 1] = checker ? 0 : 255;
            row[x * 4 + 2] = checker ? 255 : 0;
            row[x * 4 + 3] = 0;
        }
    }
}
uint64_t RetainedUNormPoisonChannels(const void *actualContents, const void *poisonContents,
                                   NSUInteger rowBytes) {
    uint64_t retained = 0;
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        const auto *actual = static_cast<const uint8_t *>(actualContents) + y * rowBytes;
        const auto *poison = static_cast<const uint8_t *>(poisonContents) + y * rowBytes;
        for (NSUInteger i = 0; i < kOutputWidth * 4; ++i) retained += actual[i] == poison[i];
    }
    return retained;
}

// An infinite plane with smooth periodic, band-limited texture and no occluders.
// Frame n samples T(x+.5-16*n,y+.5). Thus source features move right by 16 pixels.
struct TranslationAxes {
    std::vector<float> sx128, cx160, sx160, sx192, cx192;
    std::vector<float> cy192, cy320, sy320, sy128, cy256, sy256;

    explicit TranslationAxes(double framePhase) :
        sx128(kOutputWidth), cx160(kOutputWidth), sx160(kOutputWidth), sx192(kOutputWidth), cx192(kOutputWidth),
        cy192(kOutputHeight), cy320(kOutputHeight), sy320(kOutputHeight), sy128(kOutputHeight),
        cy256(kOutputHeight), sy256(kOutputHeight) {
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            const double position = static_cast<double>(x) + 0.5 - kTranslationPixelsPerFrame * framePhase;
            sx128[x] = static_cast<float>(std::sin(2 * M_PI * position / 128));
            cx160[x] = static_cast<float>(std::cos(2 * M_PI * position / 160));
            sx160[x] = static_cast<float>(std::sin(2 * M_PI * position / 160));
            sx192[x] = static_cast<float>(std::sin(2 * M_PI * position / 192));
            cx192[x] = static_cast<float>(std::cos(2 * M_PI * position / 192));
        }
        for (NSUInteger y = 0; y < kOutputHeight; ++y) {
            const double position = static_cast<double>(y) + 0.5;
            cy192[y] = static_cast<float>(std::cos(2 * M_PI * position / 192));
            cy320[y] = static_cast<float>(std::cos(2 * M_PI * position / 320));
            sy320[y] = static_cast<float>(std::sin(2 * M_PI * position / 320));
            sy128[y] = static_cast<float>(std::sin(2 * M_PI * position / 128));
            cy256[y] = static_cast<float>(std::cos(2 * M_PI * position / 256));
            sy256[y] = static_cast<float>(std::sin(2 * M_PI * position / 256));
        }
    }

    std::array<float, 4> Color(NSUInteger x, NSUInteger y) const {
        return {0.5f + 0.22f * sx128[x] + 0.05f * cy192[y],
                0.5f + 0.18f * (cx160[x] * cy320[y] - sx160[x] * sy320[y]) + 0.06f * sy128[y],
                0.5f + 0.20f * (sx192[x] * cy256[y] - cx192[x] * sy256[y]), 1.0f};
    }
};

void FillTranslation(void *contents, NSUInteger rowBytes, double framePhase, bool bgra8 = false) {
    const TranslationAxes axes(framePhase);
    std::memset(contents, 0, rowBytes * kOutputHeight);
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        auto *row = static_cast<uint8_t *>(contents) + y * rowBytes;
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            const auto color = axes.Color(x, y);
            for (NSUInteger c = 0; c < 4; ++c) WriteColor(row, x, c, color[c], bgra8);
        }
    }
}

void FillStationary(void *contents, NSUInteger rowBytes, bool bgra8 = false) {
    std::memset(contents, 0, rowBytes * kOutputHeight);
    // Preserve the previously passing stationary fixture byte-for-byte.
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        auto *row = static_cast<uint8_t *>(contents) + y * rowBytes;
        const float v = static_cast<float>(y) / static_cast<float>(kOutputHeight - 1);
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(kOutputWidth - 1);
            const float checker = static_cast<float>(((x / 128) + (y / 128)) & 1);
            WriteColor(row, x, 0, 0.08f + 0.70f * u, bgra8);
            WriteColor(row, x, 1, 0.10f + 0.65f * v, bgra8);
            WriteColor(row, x, 2, 0.15f + 0.20f * u + 0.25f * v + 0.10f * checker, bgra8);
            WriteColor(row, x, 3, 1.0f, bgra8);
        }
    }
}

uint64_t HashBytes(uint64_t hash, const uint8_t *bytes, NSUInteger count) {
    for (NSUInteger i = 0; i < count; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

NSString *ChecksumRegion(const void *contents, NSUInteger rowBytes, const Region &region, bool bgra8 = false) {
    const NSUInteger bytesPerPixel = ColorBytesPerPixel(bgra8);
    uint64_t hash = UINT64_C(14695981039346656037);
    const auto *bytes = static_cast<const uint8_t *>(contents);
    for (NSUInteger y = region.y; y < region.y + region.height; ++y) {
        hash = HashBytes(hash, bytes + y * rowBytes + region.x * bytesPerPixel,
                         region.width * bytesPerPixel);
    }
    return [NSString stringWithFormat:@"%016llx", static_cast<unsigned long long>(hash)];
}

NSString *Checksum(const void *contents, NSUInteger rowBytes, bool bgra8 = false) {
    return ChecksumRegion(contents, rowBytes, Region{}, bgra8);
}

NSDictionary *RegionInfo(const Region &region) {
    return @{@"x": @(region.x), @"y": @(region.y), @"width": @(region.width), @"height": @(region.height)};
}

NSString *StatusName(MTLCommandBufferStatus status) {
    switch (status) {
        case MTLCommandBufferStatusNotEnqueued: return @"not_enqueued";
        case MTLCommandBufferStatusEnqueued: return @"enqueued";
        case MTLCommandBufferStatusCommitted: return @"committed";
        case MTLCommandBufferStatusScheduled: return @"scheduled";
        case MTLCommandBufferStatusCompleted: return @"completed";
        case MTLCommandBufferStatusError: return @"error";
    }
    return @"unknown";
}

id<MTLCommandBuffer> NewCommandBuffer(id<MTLCommandQueue> queue, NSString *label) {
    MTLCommandBufferDescriptor *descriptor = [MTLCommandBufferDescriptor new];
    descriptor.errorOptions = MTLCommandBufferErrorOptionEncoderExecutionStatus;
    descriptor.retainedReferences = YES;
    id<MTLCommandBuffer> buffer = [queue commandBufferWithDescriptor:descriptor];
    if (!buffer) Fail(5, [NSString stringWithFormat:@"Cannot create command buffer: %@", label]);
    buffer.label = label;
    return buffer;
}

double Complete(id<MTLCommandBuffer> buffer, NSMutableArray *records,
                NSString *phase, NSInteger frame, bool resetHistory) {
    [buffer commit];
    [buffer waitUntilCompleted];
    const double start = buffer.GPUStartTime;
    const double end = buffer.GPUEndTime;
    const bool validTime = std::isfinite(start) && std::isfinite(end) && start > 0 && end > start;
    const double milliseconds = validTime ? (end - start) * 1000.0 : std::numeric_limits<double>::quiet_NaN();
    NSMutableDictionary *record = [@{
        @"phase": phase, @"logical_frame": @(frame), @"label": buffer.label ?: @"",
        @"status": StatusName(buffer.status), @"status_value": @(buffer.status),
        @"error": buffer.error ? static_cast<id>(buffer.error.description) : [NSNull null],
        @"gpu_start_seconds": FiniteNumber(start), @"gpu_end_seconds": FiniteNumber(end),
        @"gpu_milliseconds": FiniteNumber(milliseconds), @"gpu_timestamp_valid": @(validTime)
    } mutableCopy];
    if (frame >= 0) {
        record[@"reset_history"] = @(resetHistory);
        record[@"current_color_slot"] = @(frame % 2);
        record[@"previous_color_slot"] = @((frame + 1) % 2);
    }
    [records addObject:record];
    if (buffer.status != MTLCommandBufferStatusCompleted || buffer.error) {
        Fail(6, [NSString stringWithFormat:@"%@ failed: status=%@ error=%@", phase,
                 StatusName(buffer.status), buffer.error.description ?: @"none"]);
    }
    return milliseconds;
}

id<MTLBuffer> NewSharedBuffer(id<MTLDevice> device, NSUInteger size, NSString *label) {
    id<MTLBuffer> buffer = [device newBufferWithLength:size options:MTLResourceStorageModeShared];
    if (!buffer || !buffer.contents) Fail(5, [NSString stringWithFormat:@"Cannot allocate shared buffer: %@", label]);
    buffer.label = label;
    return buffer;
}

id<MTLTexture> NewPrivateTexture(id<MTLDevice> device, MTLPixelFormat format,
                                NSUInteger width, NSUInteger height, MTLTextureUsage usage,
                                NSString *label) {
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                       width:width height:height mipmapped:NO];
    descriptor.storageMode = MTLStorageModePrivate;
    descriptor.hazardTrackingMode = MTLHazardTrackingModeTracked;
    descriptor.usage = usage;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) Fail(5, [NSString stringWithFormat:@"Cannot allocate private texture: %@ (%lux%lu, format=%lu, usage=%lu)",
                         label, static_cast<unsigned long>(width), static_cast<unsigned long>(height),
                         static_cast<unsigned long>(format), static_cast<unsigned long>(usage)]);
    texture.label = label;
    return texture;
}

NSDictionary *TextureInfo(id<MTLTexture> texture, MTLTextureUsage requiredUsage, NSString *format) {
    return @{@"width": @(texture.width), @"height": @(texture.height), @"format": format,
             @"format_value": @(texture.pixelFormat), @"storage": @"private",
             @"storage_value": @(texture.storageMode), @"required_usage": @(requiredUsage),
             @"actual_usage": @(texture.usage), @"hazard_tracking": @"tracked"};
}

void Upload(id<MTLBlitCommandEncoder> encoder, id<MTLBuffer> buffer, NSUInteger rowBytes,
            id<MTLTexture> texture) {
    [encoder copyFromBuffer:buffer sourceOffset:0 sourceBytesPerRow:rowBytes
        sourceBytesPerImage:rowBytes * texture.height sourceSize:MTLSizeMake(texture.width, texture.height, 1)
        toTexture:texture destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
}

void Readback(id<MTLCommandQueue> queue, id<MTLTexture> texture, id<MTLBuffer> buffer,
              NSUInteger rowBytes, NSMutableArray *records, NSString *phase) {
    id<MTLCommandBuffer> command = NewCommandBuffer(queue, phase);
    id<MTLBlitCommandEncoder> encoder = [command blitCommandEncoder];
    if (!encoder) Fail(5, @"Cannot create readback blit encoder");
    [encoder copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
        sourceSize:MTLSizeMake(texture.width, texture.height, 1) toBuffer:buffer destinationOffset:0
        destinationBytesPerRow:rowBytes destinationBytesPerImage:rowBytes * texture.height];
    [encoder endEncoding];
    Complete(command, records, phase, -1, false);
    // Shared memory is CPU visible once this tracked-resource command buffer completes.
}

NSDictionary *Compare(const void *actualContents, const void *expectedContents,
                       NSUInteger rowBytes, const Options &options, const Region &region = Region{}) {
    const auto *actual = static_cast<const uint8_t *>(actualContents);
    const auto *expected = static_cast<const uint8_t *>(expectedContents);
    double sumSquared = 0, rgbSquared = 0, alphaSquared = 0, maximum = 0;
    double minimumValue = std::numeric_limits<double>::infinity();
    double maximumValue = -std::numeric_limits<double>::infinity();
    uint64_t nonfinite = 0, different = 0, compared = 0;
    uint64_t worstX = 0, worstY = 0, worstChannel = 0;
    double worstActual = 0, worstExpected = 0;
    for (NSUInteger y = region.y; y < region.y + region.height; ++y) {
        const auto *a = actual + y * rowBytes;
        const auto *e = expected + y * rowBytes;
        for (NSUInteger x = region.x; x < region.x + region.width; ++x) {
            for (NSUInteger c = 0; c < 4; ++c) {
                const double value = ReadColor(a, x, c, options.bgra8);
                const double reference = ReadColor(e, x, c, options.bgra8);
                if (ColorBits(a, x, c, options.bgra8) != ColorBits(e, x, c, options.bgra8)) ++different;
                if (!std::isfinite(value)) { ++nonfinite; continue; }
                ++compared;
                minimumValue = std::min(minimumValue, value);
                maximumValue = std::max(maximumValue, value);
                const double difference = std::abs(value - reference);
                sumSquared += difference * difference;
                if (c == 3) alphaSquared += difference * difference;
                else rgbSquared += difference * difference;
                if (difference > maximum) {
                    maximum = difference;
                    worstX = x; worstY = y; worstChannel = c;
                    worstActual = value; worstExpected = reference;
                }
            }
        }
    }
    const double pixels = static_cast<double>(region.width * region.height);
    const double rms = nonfinite ? std::numeric_limits<double>::quiet_NaN() : std::sqrt(sumSquared / (pixels * 4));
    const bool pass = nonfinite == 0 && rms <= options.maxRMS && maximum <= options.maxDifference;
    return @{
        @"passed": @(pass), @"pixels": @(region.width * region.height), @"channels": @4,
        @"comparison_region": RegionInfo(region),
        @"finite_channels": @(compared), @"nonfinite_channels": @(nonfinite), (options.bgra8 ? @"different_unorm8_channels" : @"different_half_channels"): @(different),
        @"rms_rgba": FiniteNumber(rms),
        @"rms_rgb": nonfinite ? static_cast<id>([NSNull null]) : FiniteNumber(std::sqrt(rgbSquared / (pixels * 3))),
        @"rms_alpha": nonfinite ? static_cast<id>([NSNull null]) : FiniteNumber(std::sqrt(alphaSquared / pixels)),
        @"max_abs_difference_of_finite_channels": FiniteNumber(maximum),
        @"minimum_finite_output": FiniteNumber(minimumValue), @"maximum_finite_output": FiniteNumber(maximumValue),
        @"source_checksum_fnv1a64": ChecksumRegion(expectedContents, rowBytes, region, options.bgra8),
        @"output_checksum_fnv1a64": ChecksumRegion(actualContents, rowBytes, region, options.bgra8),
        @"limits": @{@"rms_rgba": @(options.maxRMS), @"max_abs_difference": @(options.maxDifference)},
        @"worst_finite_difference": @{@"x": @(worstX), @"y": @(worstY), @"channel_rgba_index": @(worstChannel),
                                       @"actual": @(worstActual), @"expected": @(worstExpected)}
    };
}

NSDictionary *FitTranslationPhase(const void *contents, NSUInteger rowBytes,
                                  NSInteger currentFrame, const Region &region, const Options &options) {
    const auto *bytes = static_cast<const uint8_t *>(contents);
    NSMutableArray *curve = [NSMutableArray array];
    double bestRMS = std::numeric_limits<double>::infinity(), bestPhase = -1;
    uint64_t sampledPixels = 0;
    for (NSUInteger step = 0; step <= 40; ++step) {
        const double phase = static_cast<double>(step) / 40;
        const TranslationAxes axes(static_cast<double>(currentFrame) - 1 + phase);
        double squared = 0;
        uint64_t finiteChannels = 0, nonfiniteChannels = 0, pixels = 0;
        for (NSUInteger y = region.y; y < region.y + region.height; y += kPhaseFitStride) {
            const auto *row = bytes + y * rowBytes;
            for (NSUInteger x = region.x; x < region.x + region.width; x += kPhaseFitStride) {
                const auto reference = axes.Color(x, y);
                ++pixels;
                for (NSUInteger c = 0; c < 3; ++c) {
                    const double actual = ReadColor(row, x, c, options.bgra8);
                    if (!std::isfinite(actual)) { ++nonfiniteChannels; continue; }
                    const double expected = options.bgra8 ? static_cast<float>(ToUNorm8(reference[c])) / 255.0f : FromHalf(ToHalf(reference[c]));
                    const double difference = actual - expected;
                    squared += difference * difference;
                    ++finiteChannels;
                }
            }
        }
        sampledPixels = pixels;
        const double rms = nonfiniteChannels || !finiteChannels ? std::numeric_limits<double>::infinity() :
                           std::sqrt(squared / static_cast<double>(finiteChannels));
        [curve addObject:@{@"phase_from_previous_to_current": @(phase), @"sampled_rgb_rms": FiniteNumber(rms)}];
        if (rms < bestRMS) { bestRMS = rms; bestPhase = phase; }
    }
    // 0.5 is an explicit benchmark hypothesis: the installed SDK exposes no phase parameter/timestamp.
    const bool midpointPhase = std::isfinite(bestRMS) && std::abs(bestPhase - 0.5) <= 0.0500001;
    return @{@"best_phase_from_previous_to_current": @(bestPhase), @"best_sampled_rgb_rms": FiniteNumber(bestRMS),
             @"midpoint_phase_window_passed": @(midpointPhase), @"required_phase_window": @[@0.45, @0.55],
             @"phase_step": @0.025, @"grid_stride_pixels": @(kPhaseFitStride), @"sampled_pixels": @(sampledPixels),
             @"curve": curve, @"phase_zero": @"previous frame", @"phase_one": @"current frame"};
}

NSDictionary *CompareTranslation(const void *actualContents, const void *currentContents,
                                 void *previousContents, void *midpointContents, NSUInteger rowBytes,
                                 NSInteger currentFrame, const Options &options) {
    const Region region{kTranslationMargin, kTranslationMargin,
                        kOutputWidth - 2 * kTranslationMargin, kOutputHeight - 2 * kTranslationMargin};
    FillTranslation(previousContents, rowBytes, static_cast<double>(currentFrame) - 1, options.bgra8);
    FillTranslation(midpointContents, rowBytes, static_cast<double>(currentFrame) - 0.5, options.bgra8);
    NSDictionary *midpoint = Compare(actualContents, midpointContents, rowBytes, options, region);
    NSDictionary *previous = Compare(actualContents, previousContents, rowBytes, options, region);
    NSDictionary *current = Compare(actualContents, currentContents, rowBytes, options, region);
    // Additional negative control: an unwarped per-pixel average is not the translated midpoint image.
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        auto *previousRow = static_cast<uint8_t *>(previousContents) + y * rowBytes;
        const auto *currentRow = static_cast<const uint8_t *>(currentContents) + y * rowBytes;
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            for (NSUInteger c = 0; c < 4; ++c) {
                WriteColor(previousRow, x, c, (ReadColor(previousRow, x, c, options.bgra8) +
                           ReadColor(currentRow, x, c, options.bgra8)) * 0.5f, options.bgra8);
            }
        }
    }
    NSDictionary *blend = Compare(actualContents, previousContents, rowBytes, options, region);
    NSDictionary *fit = FitTranslationPhase(actualContents, rowBytes, currentFrame, region, options);
    uint64_t wholeOutputNonfinite = 0;
    for (NSUInteger y = 0; y < kOutputHeight; ++y) {
        const auto *row = static_cast<const uint8_t *>(actualContents) + y * rowBytes;
        for (NSUInteger x = 0; x < kOutputWidth; ++x) {
            for (NSUInteger c = 0; c < 4; ++c) {
                if (!std::isfinite(ReadColor(row, x, c, options.bgra8))) ++wholeOutputNonfinite;
            }
        }
    }
    const auto rmsValue = [](NSDictionary *comparison) {
        id value = comparison[@"rms_rgba"];
        return [value isKindOfClass:[NSNumber class]] ? [value doubleValue] : std::numeric_limits<double>::infinity();
    };
    const double midpointRMS = rmsValue(midpoint), previousRMS = rmsValue(previous), currentRMS = rmsValue(current);
    const double blendRMS = rmsValue(blend);
    const bool rejectsPrevious = std::isfinite(previousRMS) && previousRMS > options.maxRMS && previousRMS >= 4 * midpointRMS;
    const bool rejectsCurrent = std::isfinite(currentRMS) && currentRMS > options.maxRMS && currentRMS >= 4 * midpointRMS;
    const bool rejectsBlend = std::isfinite(blendRMS) && blendRMS > options.maxRMS && blendRMS >= 2 * midpointRMS;
    const bool passed = wholeOutputNonfinite == 0 && [midpoint[@"passed"] boolValue] &&
        rejectsPrevious && rejectsCurrent && rejectsBlend && [fit[@"midpoint_phase_window_passed"] boolValue];
    return @{@"passed": @(passed), @"logical_current_frame": @(currentFrame),
             @"previous_time_seconds": @((currentFrame - 1) * static_cast<double>(kDeltaTime)),
             @"current_time_seconds": @(currentFrame * static_cast<double>(kDeltaTime)),
             @"expected_midpoint_time_seconds": @((currentFrame - 0.5) * static_cast<double>(kDeltaTime)),
             @"interior_region": RegionInfo(region), @"whole_output_nonfinite_channels": @(wholeOutputNonfinite),
             @"expected_midpoint": midpoint, @"copy_previous_negative_control": previous,
             @"copy_current_negative_control": current, @"unwarped_half_blend_negative_control": blend,
             @"rejects_copy_previous": @(rejectsPrevious), @"rejects_copy_current": @(rejectsCurrent),
             @"rejects_unwarped_half_blend": @(rejectsBlend), @"phase_fit": fit,
             @"separation_requirements": @{@"endpoint_rms_over_midpoint_rms_minimum": @4,
                                          @"blend_rms_over_midpoint_rms_minimum": @2,
                                          @"negative_control_rms_must_exceed": @(options.maxRMS)},
             @"whole_output_checksum_fnv1a64": Checksum(actualContents, rowBytes, options.bgra8),
             @"current_source_whole_checksum_fnv1a64": Checksum(currentContents, rowBytes, options.bgra8),
             @"checksum_scope": @"nested comparison checksums cover the fixed interior region"};
}

NSDictionary *TimingSummary(const std::vector<double> &samples) {
    std::vector<double> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    for (double value : samples) sum += value;
    const double mean = sum / static_cast<double>(samples.size());
    double variance = 0;
    for (double value : samples) variance += (value - mean) * (value - mean);
    const auto quantile = [&sorted](double q) {
        const double index = q * static_cast<double>(sorted.size() - 1);
        const size_t lower = static_cast<size_t>(std::floor(index));
        const size_t upper = static_cast<size_t>(std::ceil(index));
        return sorted[lower] + (sorted[upper] - sorted[lower]) * (index - static_cast<double>(lower));
    };
    return @{@"sample_count": @(samples.size()), @"mean_ms": @(mean), @"median_ms": @(quantile(0.5)),
             @"p90_ms": @(quantile(0.9)), @"p95_ms": @(quantile(0.95)),
             @"minimum_ms": @(sorted.front()), @"maximum_ms": @(sorted.back()),
             @"population_stddev_ms": @(std::sqrt(variance / static_cast<double>(samples.size()))),
             @"scope": @"MetalFX-only Metal 3 command buffer GPU duration; synchronous standalone submissions; no presentation or game FPS"};
}

void RunProbe(const Options &options, NSMutableDictionary *result)
    API_AVAILABLE(macos(26.0), ios(26.0), macCatalyst(26.0));

void RunProbe(const Options &options, NSMutableDictionary *result) {
    result[@"stage"] = @"device_and_support";
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) Fail(3, @"MTLCreateSystemDefaultDevice returned nil");
    result[@"device"] = @{@"name": device.name ?: @"", @"registry_id": @(device.registryID),
                           @"unified_memory": @(device.hasUnifiedMemory)};
    if (!NSClassFromString(@"MTLFXFrameInterpolatorDescriptor")) Fail(3, @"MetalFX frame interpolator descriptor class unavailable");
    const BOOL supported = [MTLFXFrameInterpolatorDescriptor supportsDevice:device];
    result[@"supports_device"] = @(supported);
    if (!supported) Fail(3, @"The actual Metal device reports no MetalFX frame interpolation support");

    result[@"stage"] = @"interpolator_creation";
    MTLFXFrameInterpolatorDescriptor *descriptor = [MTLFXFrameInterpolatorDescriptor new];
    descriptor.colorTextureFormat = options.bgra8 ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatRGBA16Float;
    descriptor.outputTextureFormat = descriptor.colorTextureFormat;
    descriptor.depthTextureFormat = MTLPixelFormatDepth32Float;
    descriptor.motionTextureFormat = MTLPixelFormatRG16Float;
    descriptor.uiTextureFormat = MTLPixelFormatRGBA16Float; // UI is nil; preserve descriptor baseline.
    descriptor.inputWidth = kInputWidth; descriptor.inputHeight = kInputHeight;
    descriptor.outputWidth = kOutputWidth; descriptor.outputHeight = kOutputHeight;
    descriptor.scaler = nil;
    BOOL configuredAPI27 = NO;
    if (@available(macos 27.0, iOS 27.0, macCatalyst 27.0, *)) {
        descriptor.requiresPrevColorTexture = YES;
        descriptor.distortionTextureEnabled = NO;
        configuredAPI27 = YES;
    }
    id<MTLFXFrameInterpolator> interpolator = [descriptor newFrameInterpolatorWithDevice:device];
    result[@"interpolator_nonnil"] = @(interpolator != nil);
    if (!interpolator) Fail(4, [NSString stringWithFormat:@"newFrameInterpolatorWithDevice: returned nil for the declared mixed-size %@/Depth32Float/RG16Float fixture", ColorFormatName(options.bgra8)]);
    result[@"interpolator_class"] = NSStringFromClass([interpolator class]);
    result[@"api27_optional_configuration"] = @(configuredAPI27);
    if (interpolator.inputWidth != kInputWidth || interpolator.inputHeight != kInputHeight ||
        interpolator.outputWidth != kOutputWidth || interpolator.outputHeight != kOutputHeight ||
        interpolator.colorTextureFormat != descriptor.colorTextureFormat ||
        interpolator.depthTextureFormat != descriptor.depthTextureFormat ||
        interpolator.motionTextureFormat != descriptor.motionTextureFormat ||
        interpolator.outputTextureFormat != descriptor.outputTextureFormat) {
        Fail(4, @"Created interpolator dimensions or formats do not match the descriptor");
    }

    result[@"stage"] = @"texture_allocation";
    id<MTLTexture> colors[2] = {
        NewPrivateTexture(device, descriptor.colorTextureFormat, kOutputWidth, kOutputHeight,
                          interpolator.colorTextureUsage | MTLTextureUsageShaderRead, @"source_color_A"),
        NewPrivateTexture(device, descriptor.colorTextureFormat, kOutputWidth, kOutputHeight,
                          interpolator.colorTextureUsage | MTLTextureUsageShaderRead, @"source_color_B")
    };
    id<MTLTexture> depth = NewPrivateTexture(device, descriptor.depthTextureFormat, kInputWidth, kInputHeight,
        interpolator.depthTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget, @"static_plane_depth");
    id<MTLTexture> motion = NewPrivateTexture(device, descriptor.motionTextureFormat, kInputWidth, kInputHeight,
        interpolator.motionTextureUsage | MTLTextureUsageShaderRead,
        options.translation ? @"backward_translation_motion" : @"zero_motion");
    id<MTLTexture> output = NewPrivateTexture(device, descriptor.outputTextureFormat, kOutputWidth, kOutputHeight,
        interpolator.outputTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite, @"interpolated_output");
    result[@"textures"] = @{
        @"current_color_A": TextureInfo(colors[0], interpolator.colorTextureUsage, ColorFormatName(options.bgra8)),
        @"current_color_B": TextureInfo(colors[1], interpolator.colorTextureUsage, ColorFormatName(options.bgra8)),
        @"depth": TextureInfo(depth, interpolator.depthTextureUsage, @"Depth32Float"),
        @"motion": TextureInfo(motion, interpolator.motionTextureUsage, @"RG16Float"),
        @"output": TextureInfo(output, interpolator.outputTextureUsage, ColorFormatName(options.bgra8))
    };

    const NSUInteger colorRowBytes = RowBytes(kOutputWidth, ColorBytesPerPixel(options.bgra8));
    const NSUInteger motionRowBytes = RowBytes(kInputWidth, kMotionBytesPerPixel);
    id<MTLBuffer> source = NewSharedBuffer(device, colorRowBytes * kOutputHeight, @"source_upload_reference");
    id<MTLBuffer> zeroMotion = NewSharedBuffer(device, motionRowBytes * kInputHeight, @"zero_motion_upload");
    id<MTLBuffer> poison = NewSharedBuffer(device, colorRowBytes * kOutputHeight, options.bgra8 ? @"unorm_checker_output_poison_upload" : @"nan_output_poison_upload");
    id<MTLBuffer> readback = NewSharedBuffer(device, colorRowBytes * kOutputHeight, @"shared_readback");
    id<MTLBuffer> previousSource = options.translation ?
        NewSharedBuffer(device, colorRowBytes * kOutputHeight, @"translation_initial_previous_and_cpu_reference") : nil;
    id<MTLBuffer> midpointSource = options.translation ?
        NewSharedBuffer(device, colorRowBytes * kOutputHeight, @"translation_midpoint_cpu_reference") : nil;
    std::memset(source.contents, 0, source.length);
    std::memset(zeroMotion.contents, 0, zeroMotion.length);
    if (options.bgra8) FillUNormPoison(poison.contents, colorRowBytes);
    else {
        auto *poisonHalves = static_cast<uint16_t *>(poison.contents);
        std::fill(poisonHalves, poisonHalves + poison.length / sizeof(uint16_t), static_cast<uint16_t>(0x7e00));
    }
    if (options.translation) {
        FillTranslation(source.contents, colorRowBytes, 0, options.bgra8);
        FillTranslation(previousSource.contents, colorRowBytes, -1, options.bgra8);
        for (NSUInteger y = 0; y < kInputHeight; ++y) {
            auto *row = reinterpret_cast<uint16_t *>(static_cast<uint8_t *>(zeroMotion.contents) + y * motionRowBytes);
            for (NSUInteger x = 0; x < kInputWidth; ++x) {
                row[x * 2] = ToHalf(-kTranslationPixelsPerFrame);
                row[x * 2 + 1] = ToHalf(0);
            }
        }
    } else {
        FillStationary(source.contents, colorRowBytes, options.bgra8);
    }
    // Right-handed perspective, Metal NDC depth [0,1], eye-space z=-10, non-reversed depth.
    const double depthValue = static_cast<double>(kFarPlane) / (kFarPlane - kNearPlane) -
        static_cast<double>(kFarPlane) * kNearPlane / ((kFarPlane - kNearPlane) * kPlaneDistance);
    result[@"fixture"] = @{
        @"kind": @"two identical source frames; stationary textured plane; zero motion; no UI",
        @"pattern": @"R=.08+.70u; G=.10+.65v; B=.15+.20u+.25v+.10*((floor(x/128)+floor(y/128))%2); A=1; quantized IEEE binary16",
        @"source_checksum_fnv1a64": Checksum(source.contents, colorRowBytes, options.bgra8),
        @"depth_value": @(depthValue), @"plane_distance": @(kPlaneDistance), @"depth_reversed": @NO,
        @"near_plane": @(kNearPlane), @"far_plane": @(kFarPlane), @"vertical_field_of_view_degrees": @(kFieldOfView),
        @"aspect_ratio": @(static_cast<double>(kOutputWidth) / kOutputHeight), @"delta_time_seconds": @(kDeltaTime),
        @"jitter_pixels": @[@0, @0], @"motion_scale": @[@1, @1],
        @"previous_color_policy": @"explicit alternating textures; previous slot is the color of the immediately preceding encode; only first encode resets history",
        @"source_row_bytes": @(colorRowBytes), @"motion_row_bytes": @(motionRowBytes),
        @"expected_output": @"the identical full-resolution source image within recorded smoke tolerances"
    };
    NSString *colorChecksums[2] = {Checksum(source.contents, colorRowBytes, options.bgra8),
        options.translation ? Checksum(previousSource.contents, colorRowBytes, options.bgra8) : Checksum(source.contents, colorRowBytes, options.bgra8)};
    if (options.translation) {
        NSMutableDictionary *fixture = [result[@"fixture"] mutableCopy];
        fixture[@"kind"] = @"infinite textured plane translates right by 16 output pixels per source frame; no occluders; fixed camera; no UI";
        fixture[@"pattern"] = @"q=x+.5-16*n, r=y+.5; R=.5+.22*sin(2pi*q/128)+.05*cos(2pi*r/192); G=.5+.18*cos(2pi*q/160+2pi*r/320)+.06*sin(2pi*r/128); B=.5+.20*sin(2pi*q/192-2pi*r/256); A=1; IEEE binary16";
        fixture[@"source_translation_pixels_per_frame"] = @[@(kTranslationPixelsPerFrame), @0];
        fixture[@"motion_vector_values"] = @[@(-kTranslationPixelsPerFrame), @0];
        fixture[@"motion_vector_units"] = @"output/color fragment pixels at scale1, per SDK's current-to-previous color correspondence; vector field texture is 2016x1260";
        fixture[@"initial_current_frame"] = @0;
        fixture[@"initial_previous_frame"] = @-1;
        fixture[@"initial_previous_source_checksum_fnv1a64"] = colorChecksums[1];
        fixture[@"previous_color_policy"] = @"upload only current alternating slot for frame n; untouched previous slot holds frame n-1 from preceding encode; first encode alone resets history";
        fixture[@"expected_output"] = @"analytic textured plane at n-.5, evaluated in fixed interior region, with unchanged smoke tolerances";
        fixture[@"phase_convention"] = @"phase0=previous(n-1), phase1=current(n); .5 is the benchmark midpoint hypothesis, not an explicit output-phase promise in the installed SDK header; fitted phase is reported";
        fixture[@"required_midpoint_phase"] = @0.5;
        fixture[@"interior_margin_output_pixels"] = @(kTranslationMargin);
        fixture[@"plane_world_translation_x_per_frame"] =
            @(2.0 * kPlaneDistance * std::tan(kFieldOfView * M_PI / 360.0) * kTranslationPixelsPerFrame / kOutputHeight);
        result[@"fixture"] = fixture;
    }

    if (options.bgra8) {
        NSMutableDictionary *fixture = [result[@"fixture"] mutableCopy];
        NSString *pattern = fixture[@"pattern"];
        fixture[@"pattern"] = [pattern stringByReplacingOccurrencesOfString:@"IEEE binary16" withString:@"linear UNORM8 nearest 1/255, BGRA bytes"];
        fixture[@"reference_quantization"] = @"source, analytic midpoint and phase references quantized independently; unwarped blend averages quantized endpoints then requantizes";
        fixture[@"tolerance_policy"] = @"same default .002 RGBA RMS/.02 max as RGBA16F, selected before GPU execution; CLI overrides explicitly recorded";
        result[@"fixture"] = fixture;
    }

    id<MTLCommandQueue> queue = [device newCommandQueue];
    if (!queue) Fail(5, @"newCommandQueue returned nil");
    queue.label = @"standalone_MetalFX_Metal3_probe";
    NSMutableArray *records = [NSMutableArray array];
    result[@"command_buffers"] = records;
    result[@"stage"] = @"fixture_upload_and_depth_clear";
    id<MTLCommandBuffer> initialize = NewCommandBuffer(queue, @"fixture_upload_and_depth_clear");
    id<MTLBlitCommandEncoder> upload = [initialize blitCommandEncoder];
    if (!upload) Fail(5, @"Cannot create fixture upload encoder");
    Upload(upload, source, colorRowBytes, colors[0]);
    Upload(upload, options.translation ? previousSource : source, colorRowBytes, colors[1]);
    Upload(upload, zeroMotion, motionRowBytes, motion);
    [upload endEncoding];
    MTLRenderPassDescriptor *depthPass = [MTLRenderPassDescriptor renderPassDescriptor];
    depthPass.depthAttachment.texture = depth;
    depthPass.depthAttachment.loadAction = MTLLoadActionClear;
    depthPass.depthAttachment.storeAction = MTLStoreActionStore;
    depthPass.depthAttachment.clearDepth = depthValue;
    id<MTLRenderCommandEncoder> clear = [initialize renderCommandEncoderWithDescriptor:depthPass];
    if (!clear) Fail(5, @"Cannot create depth clear render encoder");
    [clear endEncoding];
    Complete(initialize, records, @"fixture_upload_and_depth_clear", -1, false);
    Readback(queue, colors[0], readback, colorRowBytes, records, @"verify_uploaded_source_A");
    NSDictionary *sourceValidation = Compare(readback.contents, source.contents, colorRowBytes, options);
    result[@"uploaded_source_validation"] = sourceValidation;
    if (![sourceValidation[@"source_checksum_fnv1a64"] isEqual:sourceValidation[@"output_checksum_fnv1a64"]]) {
        Fail(6, @"GPU source texture readback does not match the uploaded deterministic source");
    }
    if (options.translation) {
        Readback(queue, colors[1], readback, colorRowBytes, records, @"verify_uploaded_previous_source_B");
        NSDictionary *previousValidation = Compare(readback.contents, previousSource.contents, colorRowBytes, options);
        result[@"uploaded_previous_source_validation"] = previousValidation;
        if (![previousValidation[@"source_checksum_fnv1a64"] isEqual:previousValidation[@"output_checksum_fnv1a64"]]) {
            Fail(6, @"GPU previous source texture readback does not match analytic frame -1");
        }
    }

    interpolator.depthTexture = depth;
    interpolator.motionTexture = motion;
    interpolator.outputTexture = output;
    interpolator.uiTexture = nil;
    interpolator.uiTextureComposited = NO;
    interpolator.fence = nil; // All resources are tracked; submissions complete before reuse.
    interpolator.motionVectorScaleX = 1; interpolator.motionVectorScaleY = 1;
    interpolator.deltaTime = kDeltaTime;
    interpolator.nearPlane = kNearPlane; interpolator.farPlane = kFarPlane;
    interpolator.fieldOfView = kFieldOfView;
    interpolator.aspectRatio = static_cast<float>(kOutputWidth) / static_cast<float>(kOutputHeight);
    interpolator.jitterOffsetX = 0; interpolator.jitterOffsetY = 0;
    interpolator.depthReversed = NO;
    if (@available(macos 27.0, iOS 27.0, macCatalyst 27.0, *)) {
        interpolator.contentWidth = kInputWidth; interpolator.contentHeight = kInputHeight;
        interpolator.depthContentOffsetX = 0; interpolator.depthContentOffsetY = 0;
        interpolator.motionContentOffsetX = 0; interpolator.motionContentOffsetY = 0;
        interpolator.outputOffsetX = 0; interpolator.outputOffsetY = 0;
        interpolator.distortionTexture = nil;
        interpolator.worldToViewMatrix = matrix_identity_float4x4;
        const float focal = 1.0f / std::tan(kFieldOfView * static_cast<float>(M_PI) / 360.0f);
        simd_float4x4 projection = {};
        projection.columns[0].x = focal / interpolator.aspectRatio;
        projection.columns[1].y = focal;
        projection.columns[2].z = kFarPlane / (kNearPlane - kFarPlane);
        projection.columns[2].w = -1;
        projection.columns[3].z = kNearPlane * kFarPlane / (kNearPlane - kFarPlane);
        interpolator.viewToClipMatrix = projection;
    }
    NSInteger logicalFrame = 0;
    const auto encodeFrame = [&](NSString *phase) {
        result[@"stage"] = phase;
        const bool reset = logicalFrame == 0;
        if (options.translation) {
            // Earlier work has completed before modifying either this shared upload buffer or this slot.
            FillTranslation(source.contents, colorRowBytes, static_cast<double>(logicalFrame), options.bgra8);
            colorChecksums[logicalFrame % 2] = Checksum(source.contents, colorRowBytes, options.bgra8);
            id<MTLCommandBuffer> update = NewCommandBuffer(queue, @"translation_source_upload");
            id<MTLBlitCommandEncoder> encoder = [update blitCommandEncoder];
            if (!encoder) Fail(5, @"Cannot create translation source upload encoder");
            Upload(encoder, source, colorRowBytes, colors[logicalFrame % 2]);
            [encoder endEncoding];
            Complete(update, records, @"translation_source_upload", -1, false);
            NSMutableDictionary *uploadRecord = records.lastObject;
            uploadRecord[@"source_frame"] = @(logicalFrame);
            uploadRecord[@"uploaded_color_slot"] = @(logicalFrame % 2);
            uploadRecord[@"uploaded_source_checksum_fnv1a64"] = colorChecksums[logicalFrame % 2];
        }
        interpolator.colorTexture = colors[logicalFrame % 2];
        interpolator.prevColorTexture = colors[(logicalFrame + 1) % 2];
        interpolator.shouldResetHistory = reset;
        id<MTLCommandBuffer> command = NewCommandBuffer(queue, phase);
        [interpolator encodeToCommandBuffer:command];
        const double milliseconds = Complete(command, records, phase, logicalFrame, reset);
        if (options.translation) {
            NSMutableDictionary *record = records.lastObject;
            record[@"current_source_checksum_fnv1a64"] = colorChecksums[logicalFrame % 2];
            record[@"previous_source_checksum_fnv1a64"] = colorChecksums[(logicalFrame + 1) % 2];
            record[@"source_current_time_seconds"] = @(logicalFrame * static_cast<double>(kDeltaTime));
            record[@"source_previous_time_seconds"] = @((logicalFrame - 1) * static_cast<double>(kDeltaTime));
        }
        ++logicalFrame;
        return milliseconds;
    };
    const auto validateOutput = [&](NSString *phase) {
        result[@"stage"] = phase;
        NSString *poisonPhase = options.bgra8 ? @"poison_output_with_unorm_checker" : @"poison_output_with_nan";
        id<MTLCommandBuffer> prepare = NewCommandBuffer(queue, poisonPhase);
        id<MTLBlitCommandEncoder> poisonEncoder = [prepare blitCommandEncoder];
        if (!poisonEncoder) Fail(5, @"Cannot create output poison encoder");
        Upload(poisonEncoder, poison, colorRowBytes, output);
        [poisonEncoder endEncoding];
        Complete(prepare, records, poisonPhase, -1, false);
        if (options.bgra8) {
            Readback(queue, output, readback, colorRowBytes, records, @"verify_uploaded_unorm_poison");
            NSString *expectedChecksum = Checksum(poison.contents, colorRowBytes, true);
            NSString *actualChecksum = Checksum(readback.contents, colorRowBytes, true);
            result[[phase stringByAppendingString:@"_poison_upload"]] = @{
                @"passed": @([expectedChecksum isEqual:actualChecksum]),
                @"expected_checksum_fnv1a64": expectedChecksum, @"readback_checksum_fnv1a64": actualChecksum};
            if (![expectedChecksum isEqual:actualChecksum]) Fail(6, @"UNORM poison texture readback differs from deterministic uploaded bytes");
        }
        encodeFrame(phase);
        Readback(queue, output, readback, colorRowBytes, records, @"readback_interpolated_output");
        NSMutableDictionary *comparison = [(options.translation ?
            CompareTranslation(readback.contents, source.contents, previousSource.contents, midpointSource.contents,
                               colorRowBytes, logicalFrame - 1, options) :
            Compare(readback.contents, source.contents, colorRowBytes, options)) mutableCopy];
        if (options.bgra8) {
            const uint64_t retained = RetainedUNormPoisonChannels(readback.contents, poison.contents, colorRowBytes);
            comparison[@"whole_output_retained_poison_channels"] = @(retained);
            comparison[@"poison_overwrite_passed"] = @(retained == 0);
            comparison[@"passed"] = @([comparison[@"passed"] boolValue] && retained == 0);
        }
        result[phase] = comparison;
        if (![comparison[@"passed"] boolValue]) {
            if (options.translation) {
                NSDictionary *midpoint = comparison[@"expected_midpoint"];
                Fail(7, [NSString stringWithFormat:@"%@ translation failure: wholeNonfinite=%@ midpointRMS=%@ maxDiff=%@ fitPhase=%@ rejectsPrevious=%@ rejectsCurrent=%@ rejectsBlend=%@ retainedPoisonChannels=%@", phase,
                         comparison[@"whole_output_nonfinite_channels"], midpoint[@"rms_rgba"],
                         midpoint[@"max_abs_difference_of_finite_channels"],
                         comparison[@"phase_fit"][@"best_phase_from_previous_to_current"],
                         comparison[@"rejects_copy_previous"], comparison[@"rejects_copy_current"],
                         comparison[@"rejects_unwarped_half_blend"], comparison[@"whole_output_retained_poison_channels"] ?: @0]);
            }
            Fail(7, [NSString stringWithFormat:@"%@ numerical failure: nonfinite=%@ RMS=%@ maxDiff=%@ retainedPoisonChannels=%@", phase,
                     comparison[@"nonfinite_channels"], comparison[@"rms_rgba"],
                     comparison[@"max_abs_difference_of_finite_channels"], comparison[@"whole_output_retained_poison_channels"] ?: @0]);
        }
    };

    result[@"bootstrap_source_submissions"] = @2;
    result[@"warmup_submissions"] = @(options.warmup);
    for (NSUInteger i = 0; i < 2; ++i) encodeFrame(@"bootstrap");
    for (NSUInteger i = 0; i < options.warmup; ++i) encodeFrame(@"warmup");
    validateOutput(@"numerical_before_timing");
    std::vector<double> samples;
    samples.reserve(options.frames);
    for (NSUInteger i = 0; i < options.frames; ++i) {
        const double milliseconds = encodeFrame(@"measured_interpolation");
        if (!std::isfinite(milliseconds) || milliseconds <= 0) {
            Fail(8, @"A completed measured MetalFX command buffer did not provide a positive finite GPU duration");
        }
        samples.push_back(milliseconds);
    }
    result[@"gpu_timing"] = TimingSummary(samples);
    validateOutput(@"numerical_after_timing");
    result[@"interpolation_encodes_completed"] = @(logicalFrame);
    result[@"stage"] = @"completed";
}

int WriteResult(NSMutableDictionary *result, NSString *path, int code) {
    result[@"exit_code"] = @(code);
    NSError *error = nil;
    NSData *data = [NSJSONSerialization dataWithJSONObject:result
        options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:&error];
    if (!data) {
        std::fprintf(stderr, "JSON serialization failed: %s\n", error.description.UTF8String ?: "unknown");
        return 9;
    }
    if (path && ![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
        std::fprintf(stderr, "Cannot write JSON file %s: %s\n", path.UTF8String, error.description.UTF8String ?: "unknown");
        result[@"ok"] = @NO;
        result[@"exit_code"] = @9;
        result[@"json_write_error"] = error.description ?: @"unknown";
        data = [NSJSONSerialization dataWithJSONObject:result
            options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:nil];
        code = 9;
    }
    if (!data || std::fwrite(data.bytes, 1, data.length, stdout) != data.length || std::fputc('\n', stdout) == EOF) {
        std::fprintf(stderr, "Cannot write result JSON to stdout\n");
        return 9;
    }
    return code;
}
} // namespace

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        NSMutableDictionary *result = [@{
            @"schema": @"ufr.metalfx-frameinterp-probe.v1", @"ok": @NO,
            @"scope": @"standalone identical-frame numerical/GPU smoke; no game integration, present cadence or game acceptance",
            @"game_acceptance": @NO, @"api": @"Metal 3 MTLFXFrameInterpolator (API 26)",
            @"target": @"arm64-apple-ios15.0-macabi", @"compiled_sdk_version": @UFR_PROBE_SDK_VERSION,
            @"source_sha256": @UFR_PROBE_SOURCE_SHA256,
            @"runtime_os": NSProcessInfo.processInfo.operatingSystemVersionString,
            @"started_utc": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]], @"stage": @"arguments"
        } mutableCopy];
        Options options;
        int code = 0;
        try {
            options = ParseOptions(argc, argv);
            result[@"fixture_mode"] = options.translation ? @"translation" : @"stationary";
            result[@"color_format"] = ColorFormatName(options.bgra8);
            result[@"color_bytes_per_pixel"] = @(ColorBytesPerPixel(options.bgra8));
            result[@"color_encoding"] = options.bgra8 ? @"linear UNORM8; BGRA byte order; round(clamp(value,0,1)*255); logical RGBA comparisons" : @"IEEE binary16 RGBA";
            result[@"output_poison"] = options.bgra8 ? @"32px checker BGRA=(255,0,255,0) or (0,255,0,0); exact readback before encode; zero retained poison channels after encode" : @"all-channel quiet NaN binary16 0x7e00";
            if (options.translation) result[@"scope"] = @"standalone controlled-translation numerical/GPU smoke; no game integration, present cadence or game acceptance";
            if (options.help) {
                std::fputs("Standalone MetalFX frame interpolation GPU/numerical smoke, no game/FPS acceptance.\n"
                           "Options: --fixture stationary|translation (default stationary),\n"
                           "         --color-format rgba16f|bgra8 (default rgba16f; linear BGRA8Unorm),\n"
                           "         --frames 30..60 (default 60), --warmup 1..120 (default 6),\n"
                           "         --max-rms 0..1 (default .002), --max-diff 0..1 (default .02),\n"
                           "         --json existing-parent/result.json (also emits JSON to stdout).\n", stdout);
                return 0;
            }
            @try {
                if (@available(macos 26.0, iOS 26.0, macCatalyst 26.0, *)) RunProbe(options, result);
                else Fail(3, @"MetalFX frame interpolation requires runtime API 26 or newer");
            } @catch (NSException *exception) {
                Fail(6, [NSString stringWithFormat:@"Objective-C exception at %@: %@: %@", result[@"stage"],
                         exception.name, exception.reason ?: @"no reason"]);
            }
            result[@"ok"] = @YES;
        } catch (const Failure &failure) {
            code = failure.code;
            result[@"failure"] = [NSString stringWithUTF8String:failure.reason.c_str()] ?: @"Unknown failure";
            std::fprintf(stderr, "MetalFX frame interpolation probe failed at %s: %s\n",
                         [result[@"stage"] UTF8String], failure.reason.c_str());
        } catch (const std::exception &exception) {
            code = 6;
            result[@"failure"] = [NSString stringWithUTF8String:exception.what()] ?: @"C++ exception";
            std::fprintf(stderr, "Probe exception: %s\n", exception.what());
        }
        result[@"finished_utc"] = [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]];
        return WriteResult(result, options.jsonPath, code);
    }
}
