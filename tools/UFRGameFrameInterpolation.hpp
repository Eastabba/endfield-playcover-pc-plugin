#pragma once

// Explicitly armed, bounded OFFSCREEN experiment. Including this file
// installs no hooks or load initializer. It never commits, waits or presents.
//
// Caller contract: serialize encode with the existing Spatial boundary, after
// every producer/Spatial encoder has ended and before the final render encoder
// is opened. Prove that depth and packed motion were stored with Store, belong
// to this exact camera/scene frame, and are not subsequently overwritten before
// these same-CB copies/extractions. Advance sceneOrdinal for EVERY real scene
// frame (including rejected/missed frames), not every CB or successful callback.
// Enqueue/commit accepted scene CBs in scene order; the preceding CB must at least
// be enqueued before the next scene reaches encode. One scene frame per CB.
// Supply native monotonic seconds, exact GPU camera matrices, and a nonzero
// continuityID that changes at scene/camera cuts. Source orientation is preserved;
// a later game presentation flip is outside this experiment.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <simd/simd.h>
#include "../UFRFrameInputPolicy.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <type_traits>
#include <utility>

namespace UFRGameFrameInterpolationV1 {

constexpr NSUInteger kColorWidth = 3024, kColorHeight = 1890;
constexpr NSUInteger kFieldWidth = 2016, kFieldHeight = 1260;
constexpr unsigned kMinimumValidationSourceFrames = 4;
// Permit a bounded settling-history diagnostic. The ordinary game plumbing
// probe still requests four sources. This is a source COUNT, not permission to
// skip missed frames or exceed the explicit live-resource ceiling below.
constexpr unsigned kMaximumSourceFrames = 12;
// M4 Pro/API27 GPU comparison: the reset call AND its following call copied
// current; the third FI call first produced a midpoint. This is an observed
// minimum, not an API guarantee of correctness after a fixed warmup count.
// Every later candidate still requires numerical/visual runtime validation.
constexpr unsigned kMinimumWarmupFISubmissions = 2;
// Triple-buffered source presentation can leave four serially enqueued source
// command buffers pending while FI and copy-present work drain. This remains a
// hard bound, so a fifth pending source fails fast instead of growing without
// limit. The 768-MiB owner ceiling covers the admitted 3928x2466 final and
// 2946x1850 field geometry with four in-flight source sets plus a bounded pool.
constexpr unsigned kMaximumPendingSources = 4;
constexpr uint64_t kMaximumOwnBytes = UINT64_C(768) * 1024 * 1024;
constexpr size_t kMaximumPooledTextures = 12;
constexpr NSUInteger kSampleWidth = 126, kSampleHeight = 79;

// Each sample is five little-endian float4 values (80 bytes). Coordinates are
// floor((gridXY+.5)*textureDimensions/gridDimensions), in the raw texture frame.
// Alpha-zero magenta/green 32x32 output poison is applied before every FI encode.
struct alignas(16) Sample {
    simd_float4 previousRGBA;
    simd_float4 currentRGBA;
    simd_float4 outputRGBA;
    simd_float4 auxiliary; // decoded pixel MV.xy, extracted depth, source depth
    simd_float4 packedMotionRGBA;
};
static_assert(sizeof(Sample) == 80, "GPU sample layout must remain five float4s");
constexpr NSUInteger kSampleBytes = kSampleWidth * kSampleHeight * sizeof(Sample);
static_assert(kSampleBytes < 1024 * 1024, "Readback is bounded below one MiB per FI");

struct CameraSnapshot {
    simd_float4x4 worldToView{};
    simd_float4x4 viewToClip{}; // Exact GPU projection, including its convention.
    float nearPlane = NAN, farPlane = NAN, fieldOfViewDegrees = NAN, aspectRatio = NAN;
    float jitterPixelsX = NAN, jitterPixelsY = NAN;
    bool depthReversed = false;
    uint64_t continuityID = 0; // Caller must identify a continuous scene camera.
};

enum class ErrorCode : NSInteger {
    Unsupported = 1, Factory = 2, Pipeline = 3, NotArmed = 4, InvalidInput = 5,
    Discontinuity = 6, Allocation = 7, Encoding = 8, Exhausted = 9
};

namespace Detail {
inline bool Fail(NSError **error, ErrorCode code, NSString *message) {
    if (error) *error = [NSError errorWithDomain:@"UFRGameFrameInterpolationV1"
        code:static_cast<NSInteger>(code) userInfo:@{NSLocalizedDescriptionKey: message}];
    return false;
}

inline NSString *Pointer(id object) {
    return [NSString stringWithFormat:@"0x%llx",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>((__bridge void *)object))];
}

inline NSDictionary *TextureInfo(id<MTLTexture> texture) {
    if (!texture) return @{};
    return @{@"object": Pointer(texture), @"width": @(texture.width), @"height": @(texture.height),
        @"format": @(texture.pixelFormat), @"usage": @(texture.usage),
        @"storage": @(texture.storageMode), @"hazardTracking": @(texture.hazardTrackingMode),
        @"allocatedBytes": @(texture.allocatedSize)};
}

inline NSArray *MatrixArray(simd_float4x4 matrix) {
    NSMutableArray *values = [NSMutableArray arrayWithCapacity:16];
    for (unsigned column = 0; column != 4; ++column)
        for (unsigned row = 0; row != 4; ++row) [values addObject:@(matrix.columns[column][row])];
    return [values copy];
}

inline bool SaneMatrix(simd_float4x4 matrix) {
    for (unsigned column = 0; column != 4; ++column)
        for (unsigned row = 0; row != 4; ++row)
            if (!std::isfinite(matrix.columns[column][row]) ||
                std::abs(matrix.columns[column][row]) > 1.e8f) return false;
    const float determinant = simd_determinant(matrix);
    return std::isfinite(determinant) && std::abs(determinant) > 1.e-12f;
}

inline bool SaneSampleRegion(const UFRFGSampleRegion &region, NSUInteger colorWidth,
                             NSUInteger colorHeight) {
    return colorWidth && colorHeight && region.x < colorWidth && region.y < colorHeight &&
        region.width && region.height && region.width <= colorWidth - region.x &&
        region.height <= colorHeight - region.y;
}

inline bool SaneCamera(const CameraSnapshot &camera, NSUInteger colorWidth = kColorWidth,
                       NSUInteger colorHeight = kColorHeight) {
    const float expectedAspect = colorHeight ?
        float(colorWidth) / float(colorHeight) : NAN;
    return camera.continuityID && SaneMatrix(camera.worldToView) && SaneMatrix(camera.viewToClip) &&
        std::isfinite(camera.nearPlane) && camera.nearPlane > 0 &&
        std::isfinite(camera.farPlane) && camera.farPlane > camera.nearPlane && camera.farPlane <= 1.e8f &&
        std::isfinite(camera.fieldOfViewDegrees) && camera.fieldOfViewDegrees >= .1f &&
        camera.fieldOfViewDegrees < 179.f && std::isfinite(camera.aspectRatio) &&
        std::isfinite(expectedAspect) &&
        std::abs(camera.aspectRatio - expectedAspect) <= .02f &&
        std::isfinite(camera.jitterPixelsX) && std::abs(camera.jitterPixelsX) <= 16.f &&
        std::isfinite(camera.jitterPixelsY) && std::abs(camera.jitterPixelsY) <= 16.f;
}

constexpr double kProjectionDegreesPerRadian = 180.0 / M_PI;
constexpr float kProjectionScaleTolerance = .002f;

// View-to-clip perspective in column-major order. Column 2 may carry an
// off-center projection, while column 3 carries the reversed-Z near term.
inline float PerspectiveVerticalScale(const simd_float4x4 &matrix, float aspect) {
    const auto &x = matrix.columns[0], &y = matrix.columns[1];
    const auto &z = matrix.columns[2], &w = matrix.columns[3];
    const float scale = -y.y;
    if (!std::isfinite(aspect) || aspect <= 0 ||
        !std::isfinite(x.x) || x.x <= 1.e-4f ||
        !std::isfinite(y.y) || !(y.y < -1.e-4f) ||
        !std::isfinite(scale) || scale <= 1.e-4f ||
        !std::isfinite(z.x) || !std::isfinite(z.y) || !std::isfinite(z.z) ||
        !(std::abs(z.w + 1.f) <= 1.e-3f) || !std::isfinite(w.z) || w.z <= 0 ||
        !(std::abs(x.x - scale / aspect) <= kProjectionScaleTolerance)) return NAN;
    for (float entry : {x.y, x.z, x.w, y.x, y.z, y.w, w.x, w.y, w.w})
        if (!(std::abs(entry) <= 1.e-4f)) return NAN;
    return scale;
}

inline float LiveGPUVerticalFOV(const simd_float4x4 &matrix, float fieldAspect) {
    const float scale = PerspectiveVerticalScale(matrix, fieldAspect);
    const float fov = static_cast<float>(2 * std::atan(1.0 / scale) * kProjectionDegreesPerRadian);
    return fov >= 5.f && fov <= 170.f ? fov : NAN;
}

// Unity's Metal reversed-Z inverse projection stores
//   z' = near / (far - near),
//   w' = near * far / (far - near).
// Recovering both planes from the GPU matrix avoids comparing a live close-up
// projection with stale managed-camera values. For infinite reversed-Z z' is
// effectively zero and the caller's bounded far plane remains the fallback.
inline bool LiveGPUReversedZPlanes(const simd_float4x4 &matrix, float fallbackFar,
                                    float *outNear, float *outFar) {
    if (!outNear || !outFar) return false;
    *outNear = NAN;
    *outFar = NAN;
    const double a = double(matrix.columns[2].z);
    const double b = double(matrix.columns[3].z);
    if (!std::isfinite(a) || !std::isfinite(b) ||
        b < 1.e-4 || b > 1.e4 || a < 0 || a >= .5) return false;
    const double nearPlane = b / (1.0 + a);
    if (!std::isfinite(nearPlane) || nearPlane < 1.e-4 || nearPlane > 1.e4) return false;
    double farPlane = NAN;
    if (a > 1.e-7) {
        farPlane = b / a;
        if (!std::isfinite(farPlane) || farPlane <= nearPlane * 1.5 || farPlane > 1.e7) return false;
    } else {
        farPlane = double(fallbackFar);
        if (!std::isfinite(farPlane) || farPlane <= nearPlane * 1.5 || farPlane > 1.e7) return false;
    }
    *outNear = static_cast<float>(nearPlane);
    *outFar = static_cast<float>(farPlane);
    return std::isfinite(*outNear) && std::isfinite(*outFar);
}

inline bool ProjectionDepthMatchesCamera(const CameraSnapshot &camera) {
    if (!camera.depthReversed || !std::isfinite(camera.nearPlane) || camera.nearPlane <= 0 ||
        !std::isfinite(camera.farPlane) || camera.farPlane <= camera.nearPlane) return false;
    const double a = double(camera.viewToClip.columns[2].z);
    const double b = double(camera.viewToClip.columns[3].z);
    if (!std::isfinite(a) || !std::isfinite(b) ||
        a < 0 || a >= .5 || b < 1.e-4 || b > 1.e4) return false;
    const double actualNear = b / (1.0 + a);
    const double nearTolerance = std::max(1.e-7, double(camera.nearPlane) * .01);
    if (!std::isfinite(actualNear) ||
        std::abs(actualNear - double(camera.nearPlane)) > nearTolerance) return false;
    if (a <= 1.e-7) return true;
    const double actualFar = b / a;
    const double farTolerance = std::max(1.e-6, double(camera.farPlane) * .001);
    return std::isfinite(actualFar) &&
        std::abs(actualFar - double(camera.farPlane)) <= farTolerance;
}

inline bool ProjectionMatchesCamera(const CameraSnapshot &camera) {
    const float fov = camera.fieldOfViewDegrees;
    if (!(fov >= 5.f && fov <= 170.f)) return false;
    const float scale = PerspectiveVerticalScale(camera.viewToClip, camera.aspectRatio);
    const double expected = 1.0 / std::tan(fov / (2 * kProjectionDegreesPerRadian));
    return std::abs(scale - expected) <= kProjectionScaleTolerance &&
        std::abs(camera.viewToClip.columns[0].x - expected / camera.aspectRatio) <= kProjectionScaleTolerance &&
        ProjectionDepthMatchesCamera(camera);
}

inline NSDictionary *CameraInfo(const CameraSnapshot &camera) {
    return @{@"worldToViewColumnMajor": MatrixArray(camera.worldToView),
        @"gpuViewToClipColumnMajor": MatrixArray(camera.viewToClip),
        @"nearPlane": @(camera.nearPlane), @"farPlane": @(camera.farPlane),
        @"verticalFOVDegrees": @(camera.fieldOfViewDegrees), @"aspectRatio": @(camera.aspectRatio),
        @"jitterPixels": @[@(camera.jitterPixelsX), @(camera.jitterPixelsY)],
        @"depthReversed": @(camera.depthReversed), @"continuityID": @(camera.continuityID)};
}

inline bool ExactInput(id<MTLTexture> texture, id<MTLDevice> device, MTLPixelFormat format,
                       NSUInteger width, NSUInteger height) {
    return texture && texture.device == device && texture.pixelFormat == format &&
        texture.width == width && texture.height == height && texture.depth == 1 &&
        texture.textureType == MTLTextureType2D && texture.sampleCount == 1 &&
        texture.arrayLength == 1 && texture.mipmapLevelCount == 1 &&
        texture.storageMode == MTLStorageModePrivate && !texture.framebufferOnly &&
        (texture.usage & MTLTextureUsageShaderRead) &&
        texture.hazardTrackingMode != MTLHazardTrackingModeUntracked &&
        !texture.parentTexture && !texture.buffer && !texture.heap && !texture.isAliasable;
}

struct Budget {
    struct PooledTexture {
        __strong id<MTLTexture> value = nil;
        MTLPixelFormat format = MTLPixelFormatInvalid;
        NSUInteger width = 0, height = 0;
        MTLTextureUsage usage = MTLTextureUsageUnknown;
        uint64_t reservedBytes = 0, allocatedBytes = 0, generation = 0;
    };
    std::atomic<uint64_t> reserved{0}, allocated{0}, peakAllocated{0}, totalAllocated{0};
    std::atomic<unsigned> pending{0};
    std::atomic<bool> failed{false}, armed{false};
    std::atomic<uint64_t> texturePoolHits{0}, texturePoolMisses{0}, texturePoolReturns{0};
    std::atomic<uint64_t> texturePoolDiscards{0}, texturePoolPeakEntries{0};
    std::atomic<uint64_t> texturePoolCapacityRejects{0}, texturePoolStaleRejects{0};
    std::atomic<uint64_t> texturePoolBudgetEvictions{0}, texturePoolBudgetRecoveries{0};
    std::atomic<uint64_t> texturePoolBudgetFailures{0};
    bool reserve(uint64_t bytes) {
        uint64_t before = reserved.load(std::memory_order_relaxed);
        do {
            if (bytes > kMaximumOwnBytes || before > kMaximumOwnBytes - bytes) return false;
        } while (!reserved.compare_exchange_weak(before, before + bytes, std::memory_order_relaxed));
        return true;
    }
    void didAllocate(uint64_t bytes) {
        const uint64_t now = allocated.fetch_add(bytes, std::memory_order_relaxed) + bytes;
        totalAllocated.fetch_add(bytes, std::memory_order_relaxed);
        uint64_t peak = peakAllocated.load(std::memory_order_relaxed);
        while (peak < now && !peakAllocated.compare_exchange_weak(peak, now, std::memory_order_relaxed)) {}
    }
    void release(uint64_t allocatedBytes, uint64_t reservedBytes) {
        if (allocatedBytes)
            allocated.fetch_sub(allocatedBytes, std::memory_order_relaxed);
        if (reservedBytes)
            reserved.fetch_sub(reservedBytes, std::memory_order_relaxed);
    }
    bool takeTexture(MTLPixelFormat format, NSUInteger width, NSUInteger height,
                     MTLTextureUsage usage, PooledTexture *out) {
        if (!out) return false;
        std::lock_guard<std::mutex> lock(texturePoolMutex);
        if (!texturePoolEnabled) return false;
        const uint64_t currentGeneration = texturePoolGeneration;
        for (auto &entry : texturePool) {
            if (!entry.value || entry.generation != currentGeneration || entry.format != format ||
                entry.width != width || entry.height != height || entry.usage != usage)
                continue;
            out->value = entry.value;
            out->format = entry.format; out->width = entry.width; out->height = entry.height;
            out->usage = entry.usage; out->reservedBytes = entry.reservedBytes;
            out->allocatedBytes = entry.allocatedBytes; out->generation = entry.generation;
            entry = PooledTexture{};
            --texturePoolCount;
            texturePoolHits.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        texturePoolMisses.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    bool recycleTexture(id<MTLTexture> value, MTLPixelFormat format, NSUInteger width,
                        NSUInteger height, MTLTextureUsage usage, uint64_t reservedBytes,
                        uint64_t allocatedBytes, uint64_t generation) {
        if (!value) return false;
        std::lock_guard<std::mutex> lock(texturePoolMutex);
        if (!texturePoolEnabled) return false;
        if (generation != texturePoolGeneration) {
            texturePoolStaleRejects.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        for (auto &entry : texturePool) {
            if (entry.value) continue;
            entry.value = value; entry.format = format; entry.width = width; entry.height = height;
            entry.usage = usage; entry.reservedBytes = reservedBytes;
            entry.allocatedBytes = allocatedBytes; entry.generation = generation;
            ++texturePoolCount;
            texturePoolReturns.fetch_add(1, std::memory_order_relaxed);
            uint64_t peak = texturePoolPeakEntries.load(std::memory_order_relaxed);
            while (peak < texturePoolCount && !texturePoolPeakEntries.compare_exchange_weak(
                peak, texturePoolCount, std::memory_order_relaxed)) {}
            return true;
        }
        texturePoolCapacityRejects.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    bool reservePreferTexturePoolEviction(uint64_t bytes) {
        if (bytes > kMaximumOwnBytes) {
            texturePoolBudgetFailures.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        if (reserve(bytes)) return true;
        std::array<PooledTexture, kMaximumPooledTextures> evicted{};
        size_t evictedCount = 0;
        bool recovered = false;
        {
            std::lock_guard<std::mutex> lock(texturePoolMutex);
            while (texturePoolCount) {
                size_t victim = kMaximumPooledTextures;
                uint64_t victimReservation = 0;
                for (size_t index = 0; index < texturePool.size(); ++index) {
                    const auto &entry = texturePool[index];
                    if (entry.value && (victim == kMaximumPooledTextures ||
                        entry.reservedBytes > victimReservation)) {
                        victim = index;
                        victimReservation = entry.reservedBytes;
                    }
                }
                if (victim == kMaximumPooledTextures) break;
                evicted[evictedCount] = texturePool[victim];
                texturePool[victim] = PooledTexture{};
                --texturePoolCount;
                ++evictedCount;
                texturePoolDiscards.fetch_add(1, std::memory_order_relaxed);
                texturePoolBudgetEvictions.fetch_add(1, std::memory_order_relaxed);
                release(evicted[evictedCount - 1].allocatedBytes,
                        evicted[evictedCount - 1].reservedBytes);
                if (reserve(bytes)) {
                    recovered = true;
                    break;
                }
            }
        }
        for (size_t index = 0; index < evictedCount; ++index) evicted[index].value = nil;
        if (recovered)
            texturePoolBudgetRecoveries.fetch_add(1, std::memory_order_relaxed);
        else
            texturePoolBudgetFailures.fetch_add(1, std::memory_order_relaxed);
        return recovered;
    }
    void setTexturePoolEnabled(bool enabled) {
        std::array<PooledTexture, kMaximumPooledTextures> retired{};
        size_t retiredCount = 0;
        {
            std::lock_guard<std::mutex> lock(texturePoolMutex);
            texturePoolEnabled = enabled;
            ++texturePoolGeneration;
            for (auto &entry : texturePool) {
                if (!entry.value) continue;
                retired[retiredCount++] = entry;
                entry = PooledTexture{};
            }
            texturePoolCount = 0;
        }
        retire(retired, retiredCount);
    }
    void resetTexturePool(bool close) {
        std::array<PooledTexture, kMaximumPooledTextures> retired{};
        size_t retiredCount = 0;
        {
            std::lock_guard<std::mutex> lock(texturePoolMutex);
            if (close) texturePoolEnabled = false;
            ++texturePoolGeneration;
            for (auto &entry : texturePool) {
                if (!entry.value) continue;
                retired[retiredCount++] = entry;
                entry = PooledTexture{};
            }
            texturePoolCount = 0;
        }
        retire(retired, retiredCount);
    }
    uint64_t currentTexturePoolGeneration() const {
        std::lock_guard<std::mutex> lock(texturePoolMutex);
        return texturePoolGeneration;
    }
    size_t pooledTextureCount() const {
        std::lock_guard<std::mutex> lock(texturePoolMutex);
        return texturePoolCount;
    }
private:
    void retire(std::array<PooledTexture, kMaximumPooledTextures> &retired,
                size_t retiredCount) {
        for (size_t index = 0; index < retiredCount; ++index) {
            auto &entry = retired[index];
            texturePoolDiscards.fetch_add(1, std::memory_order_relaxed);
            entry.value = nil;
            release(entry.allocatedBytes, entry.reservedBytes);
        }
    }
    mutable std::mutex texturePoolMutex;
    std::array<PooledTexture, kMaximumPooledTextures> texturePool{};
    size_t texturePoolCount = 0;
    uint64_t texturePoolGeneration = 1;
    bool texturePoolEnabled = false;
};

// Accounting follows the strong resource, so history shared by adjacent frame
// records is counted once. Idle entries in a bounded private texture pool remain
// accounted until eviction or stop/reset. Source/game allocations and opaque
// MetalFX internal allocations are not included in the caller-visible 768-MiB
// ceiling.
template <typename Resource> struct OwnedResource {
    __strong Resource value = nil;
    std::shared_ptr<Budget> budget;
    std::shared_ptr<void> externalHold;
    uint64_t reservedBytes = 0, allocatedBytes = 0;
    bool poolable = false;
    uint64_t poolGeneration = 0;
    ~OwnedResource() {
        if constexpr (std::is_same<Resource, id<MTLTexture>>::value) {
            if (poolable && budget && value &&
                budget->recycleTexture(value, value.pixelFormat, value.width, value.height,
                    value.usage, reservedBytes, allocatedBytes, poolGeneration)) {
                value = nil;
                externalHold.reset();
                return;
            }
        }
        value = nil;
        externalHold.reset();
        if (budget) {
            budget->release(allocatedBytes, reservedBytes);
        }
    }
    bool account(uint64_t actual) {
        if (!actual) return false;
        if (actual > reservedBytes &&
            !budget->reservePreferTexturePoolEviction(actual - reservedBytes)) return false;
        if (actual < reservedBytes) budget->reserved.fetch_sub(reservedBytes - actual, std::memory_order_relaxed);
        reservedBytes = actual;
        allocatedBytes = actual;
        budget->didAllocate(actual);
        return true;
    }
};
using OwnedTexture = OwnedResource<id<MTLTexture>>;
using OwnedBuffer = OwnedResource<id<MTLBuffer>>;

inline std::shared_ptr<OwnedTexture> NewTexture(id<MTLDevice> device,
    const std::shared_ptr<Budget> &budget, MTLPixelFormat format, NSUInteger width,
    NSUInteger height, MTLTextureUsage usage, NSString *label) {
    auto resource = std::make_shared<OwnedTexture>();
    resource->budget = budget;
    Budget::PooledTexture pooled;
    if (budget->takeTexture(format, width, height, usage, &pooled)) {
        resource->value = pooled.value;
        resource->reservedBytes = pooled.reservedBytes;
        resource->allocatedBytes = pooled.allocatedBytes;
        resource->poolGeneration = pooled.generation;
        resource->poolable = true;
        resource->value.label = label;
        return resource;
    }
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
        width:width height:height mipmapped:NO];
    descriptor.storageMode = MTLStorageModePrivate;
    descriptor.hazardTrackingMode = MTLHazardTrackingModeTracked;
    descriptor.usage = usage;
    const uint64_t estimate = [device heapTextureSizeAndAlignWithDescriptor:descriptor].size;
    if (!estimate) return {};
    if (!budget->reservePreferTexturePoolEviction(estimate)) return {};
    resource->reservedBytes = estimate;
    resource->value = [device newTextureWithDescriptor:descriptor];
    if (!resource->value || !resource->account(resource->value.allocatedSize)) return {};
    resource->value.label = label;
    if ((resource->value.usage & usage) != usage || resource->value.heap || resource->value.isAliasable ||
        resource->value.hazardTrackingMode == MTLHazardTrackingModeUntracked) return {};
    resource->poolGeneration = budget->currentTexturePoolGeneration();
    resource->poolable = true;
    return resource;
}

inline std::shared_ptr<OwnedBuffer> NewSamples(id<MTLDevice> device, const std::shared_ptr<Budget> &budget) {
    const MTLResourceOptions options = MTLResourceStorageModeShared | MTLResourceHazardTrackingModeTracked;
    const uint64_t estimate = std::max<uint64_t>(kSampleBytes,
        [device heapBufferSizeAndAlignWithLength:kSampleBytes options:options].size);
    auto resource = std::make_shared<OwnedBuffer>();
    resource->budget = budget;
    if (!budget->reserve(estimate)) return {};
    resource->reservedBytes = estimate;
    resource->value = [device newBufferWithLength:kSampleBytes options:options];
    if (!resource->value || !resource->value.contents || !resource->account(resource->value.allocatedSize)) return {};
    resource->value.label = @"UFR FI bounded five-field sample readback";
    std::memset(resource->value.contents, 0xff, kSampleBytes); // Float NaNs until GPU writes.
    return resource;
}

// Used by both the core readback and the independently rendered reference.
// Integer pixel coordinates avoid float expression/fast-math rounding shifts.
inline NSString *SamplingShaderSource() {
    return @R"UFRFI(
#include <metal_stdlib>
using namespace metal;
inline uint2 ufr_fi_sample_color_pixel(uint2 grid, uint4 region) {
    return region.xy + ((2*grid+1)*region.zw)/uint2(252,158);
}
inline uint2 ufr_fi_sample_field_pixel(uint2 grid, uint4 region,
                                       uint2 fieldSize, uint2 outputSize) {
    // The game has shipped both 2016x1260 and 2268x1418 render fields while
    // retaining the same 3024x1890 output. Derive the field extent from the
    // bound texture in the kernel instead of baking one historical scale into
    // the shader source. The caller still admits only the exact dimensions
    // proven by the current build.
    return ((2*region.xy*uint2(126,79)+(2*grid+1)*region.zw) * fieldSize) /
        (uint2(252,158)*outputSize);
}
)UFRFI";
}
inline NSString *ShaderSource() {
    return [SamplingShaderSource() stringByAppendingString:@R"UFRFI(
kernel void ufr_fi_v1_unpack(texture2d<float, access::read> packed [[texture(0)]],
    texture2d<half, access::write> motion [[texture(1)]],
    constant float2 &pixelScale [[buffer(0)]], uint2 p [[thread_position_in_grid]]) {
    if (p.x >= motion.get_width() || p.y >= motion.get_height()) return;
    float2 s = 2.0f * packed.read(p).xy - 1.0f;
    float2 pixels = 2.0f * s * abs(s) * pixelScale;
    motion.write(half4(half2(pixels), half(0), half(0)), p);
}
kernel void ufr_fi_v1_poison(texture2d<float, access::write> output [[texture(0)]],
    uint2 p [[thread_position_in_grid]]) {
    if (p.x >= output.get_width() || p.y >= output.get_height()) return;
    bool checker = ((p.x / 32) + (p.y / 32)) & 1;
    output.write(checker ? float4(1,0,1,0) : float4(0,1,0,0), p);
}
struct UFRFIVertex { float4 position [[position]]; };
vertex UFRFIVertex ufr_fi_v1_depth_vertex(uint index [[vertex_id]]) {
    const float2 positions[3] = { float2(-1,-1), float2(3,-1), float2(-1,3) };
    UFRFIVertex out; out.position = float4(positions[index], 0, 1); return out;
}
struct UFRFIDepth { float value [[depth(any)]]; };
fragment UFRFIDepth ufr_fi_v1_depth_fragment(UFRFIVertex in [[stage_in]],
    depth2d<float, access::sample> source [[texture(0)]]) {
    UFRFIDepth out; out.value = source.read(uint2(in.position.xy)); return out;
}
struct UFRFISample { float4 previous, current, output, auxiliary, packed; };
kernel void ufr_fi_v1_samples(texture2d<float, access::read> previous [[texture(0)]],
    texture2d<float, access::read> current [[texture(1)]],
    texture2d<float, access::read> output [[texture(2)]],
    texture2d<float, access::read> motion [[texture(3)]],
    depth2d<float, access::sample> depth [[texture(4)]],
    depth2d<float, access::sample> sourceDepth [[texture(5)]],
    texture2d<float, access::read> packed [[texture(6)]],
    device UFRFISample *samples [[buffer(0)]], constant uint4 &region [[buffer(1)]],
    uint2 grid [[thread_position_in_grid]]) {
    if (grid.x >= 126 || grid.y >= 79) return;
    uint2 colorP = ufr_fi_sample_color_pixel(grid,region);
    uint2 fieldP = ufr_fi_sample_field_pixel(grid,region,
        uint2(motion.get_width(),motion.get_height()),
        uint2(output.get_width(),output.get_height()));
    UFRFISample out;
    out.previous = previous.read(colorP); out.current = current.read(colorP);
    out.output = output.read(colorP);
    out.auxiliary = float4(motion.read(fieldP).xy, depth.read(fieldP), sourceDepth.read(fieldP));
    out.packed = packed.read(fieldP); samples[grid.y * 126 + grid.x] = out;
}
)UFRFI"];
}
} // namespace Detail

// metadata is immutable before encode returns. Inspect completion fields only
// after completed.load(acquire); read samples only when gpuSucceeded is true.
// A successful API return means encoded, and is never a correctness verdict.
struct FrameRecord {
    __strong NSDictionary *metadata = nil;
    std::atomic<bool> completed{false};
    bool gpuSucceeded = false;
    MTLCommandBufferStatus completionStatus = MTLCommandBufferStatusNotEnqueued;
    __strong NSString *completionError = nil;
    __strong NSString *encodeError = nil; // Inspect after encode returns or completed acquire.
    double gpuStartTime = 0, gpuEndTime = 0;
    uint64_t liveOwnAllocatedBytesAtCompletion = 0;
    std::atomic<bool> encodeSucceeded{false};

    id<MTLBuffer> sampleBuffer() const { return _samples ? _samples->value : nil; }
    const Sample *samples() const {
        return completed.load(std::memory_order_acquire) && gpuSucceeded && _samples ?
            static_cast<const Sample *>(_samples->value.contents) : nullptr;
    }

private:
    std::shared_ptr<Detail::OwnedBuffer> _samples;
    friend class Experiment;
};

class API_AVAILABLE(macos(27.0), ios(27.0), macCatalyst(27.0)) Experiment final {
public:
    // The legacy entry keeps the original 3024x1890 -> 2016x1260 geometry.
    static std::unique_ptr<Experiment> create(id<MTLDevice> device, NSError **error) {
        return create(device, kColorWidth, kColorHeight, kFieldWidth, kFieldHeight, error);
    }

    // No format fallback: the exact dynamically admitted RGBA8 mixed-size
    // factory must succeed. Geometry is immutable for this instance.
    static std::unique_ptr<Experiment> create(id<MTLDevice> device, NSUInteger colorWidth,
        NSUInteger colorHeight, NSUInteger fieldWidth, NSUInteger fieldHeight, NSError **error) {
        if (error) *error = nil;
        if (!device) { Detail::Fail(error, ErrorCode::Unsupported, @"A real Metal device is required"); return {}; }
        if (!ufr_fg_dynamic_dimensions_supported(colorWidth, colorHeight, fieldWidth, fieldHeight)) {
            Detail::Fail(error, ErrorCode::Unsupported,
                @"Unsupported FI color/field geometry; no arbitrary aspect or format fallback is admitted");
            return {};
        }
        @try {
            if (![MTLFXFrameInterpolatorDescriptor supportsDevice:device]) {
                Detail::Fail(error, ErrorCode::Unsupported, @"Device reports no MetalFX frame interpolation support"); return {};
            }
            try {
                std::unique_ptr<Experiment> experiment(new Experiment());
                experiment->_device = device;
                experiment->_budget = std::make_shared<Detail::Budget>();
                experiment->_colorWidth = colorWidth;
                experiment->_colorHeight = colorHeight;
                experiment->_fieldWidth = fieldWidth;
                experiment->_fieldHeight = fieldHeight;
                MTLFXFrameInterpolatorDescriptor *descriptor = [MTLFXFrameInterpolatorDescriptor new];
                descriptor.colorTextureFormat = MTLPixelFormatRGBA8Unorm;
                descriptor.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
                descriptor.depthTextureFormat = MTLPixelFormatDepth32Float;
                descriptor.motionTextureFormat = MTLPixelFormatRG16Float;
                descriptor.uiTextureFormat = MTLPixelFormatRGBA8Unorm;
                descriptor.inputWidth = fieldWidth; descriptor.inputHeight = fieldHeight;
                descriptor.outputWidth = colorWidth; descriptor.outputHeight = colorHeight;
                descriptor.requiresPrevColorTexture = YES;
                descriptor.distortionTextureEnabled = NO; descriptor.scaler = nil;
                experiment->_interpolator = [descriptor newFrameInterpolatorWithDevice:device];
                id<MTLFXFrameInterpolator> fi = experiment->_interpolator;
                if (!fi || fi.colorTextureFormat != descriptor.colorTextureFormat ||
                    fi.outputTextureFormat != descriptor.outputTextureFormat ||
                    fi.depthTextureFormat != descriptor.depthTextureFormat ||
                    fi.motionTextureFormat != descriptor.motionTextureFormat ||
                    fi.inputWidth != fieldWidth || fi.inputHeight != fieldHeight ||
                    fi.outputWidth != colorWidth || fi.outputHeight != colorHeight) {
                    Detail::Fail(error, ErrorCode::Factory,
                        @"Exact RGBA8/Depth32Float/RG16Float MetalFX factory was nil or mismatched; no BGRA substitute attempted");
                    return {};
                }
                NSError *pipelineError = nil;
                id<MTLLibrary> library = [device newLibraryWithSource:Detail::ShaderSource() options:nil error:&pipelineError];
                const auto compute = [&](NSString *name) -> id<MTLComputePipelineState> {
                    id<MTLFunction> function = [library newFunctionWithName:name];
                    return function ? [device newComputePipelineStateWithFunction:function error:&pipelineError] : nil;
                };
                experiment->_unpack = compute(@"ufr_fi_v1_unpack");
                experiment->_poison = compute(@"ufr_fi_v1_poison");
                experiment->_sample = compute(@"ufr_fi_v1_samples");
                MTLRenderPipelineDescriptor *depthDescriptor = [MTLRenderPipelineDescriptor new];
                depthDescriptor.vertexFunction = [library newFunctionWithName:@"ufr_fi_v1_depth_vertex"];
                depthDescriptor.fragmentFunction = [library newFunctionWithName:@"ufr_fi_v1_depth_fragment"];
                depthDescriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
                depthDescriptor.rasterSampleCount = 1;
                if (depthDescriptor.vertexFunction && depthDescriptor.fragmentFunction)
                    experiment->_depthCopy = [device newRenderPipelineStateWithDescriptor:depthDescriptor error:&pipelineError];
                MTLDepthStencilDescriptor *depthState = [MTLDepthStencilDescriptor new];
                depthState.depthCompareFunction = MTLCompareFunctionAlways; depthState.depthWriteEnabled = YES;
                experiment->_depthState = [device newDepthStencilStateWithDescriptor:depthState];
                if (!experiment->_unpack || !experiment->_poison || !experiment->_sample ||
                    !experiment->_depthCopy || !experiment->_depthState) {
                    Detail::Fail(error, ErrorCode::Pipeline,
                        pipelineError.localizedDescription ?: @"Offscreen input conversion/readback pipeline creation failed");
                    return {};
                }
                return experiment;
            } catch (const std::bad_alloc &) {
                Detail::Fail(error, ErrorCode::Allocation, @"CPU allocation failed while creating bounded FI core"); return {};
            }
        } @catch (NSException *exception) {
            Detail::Fail(error, ErrorCode::Factory, exception.reason ?: @"MetalFX creation exception"); return {};
        }
    }

    // Once per instance. Caller must declare the signed motion units. The
    // mixed-size backend's expected scale requires runtime calibration; actual
    // physical displacement in output pixels is a separate measurement.
    bool arm(float signedPixelScaleX, float signedPixelScaleY, unsigned sourceFrameBudget, NSError **error,
             UFRFGMotionCoordinateSpace coordinateSpace=UFRFGMotionCoordinateSpace::CallerDeclaredPixels,
             UFRFGSampleRegion sampleRegion={}) {
        std::lock_guard<std::mutex> lock(_mutex);
        if (error) *error = nil;
        if (sampleRegion.x == 0 && sampleRegion.y == 0 &&
            sampleRegion.width == kColorWidth && sampleRegion.height == kColorHeight) {
            // The legacy default region follows a dynamically sized color
            // texture. Callers that need a subset continue to pass it exactly.
            sampleRegion = {0, 0, static_cast<uint32_t>(_colorWidth),
                            static_cast<uint32_t>(_colorHeight)};
        }
        if (_everArmed || sourceFrameBudget < 1 || sourceFrameBudget > kMaximumSourceFrames ||
            !std::isfinite(signedPixelScaleX) || !std::isfinite(signedPixelScaleY) ||
            signedPixelScaleX == 0 || signedPixelScaleY == 0 ||
            std::abs(signedPixelScaleX) > 16384.f || std::abs(signedPixelScaleY) > 16384.f ||
            !Detail::SaneSampleRegion(sampleRegion, _colorWidth, _colorHeight) ||
            static_cast<uint32_t>(coordinateSpace)>static_cast<uint32_t>(UFRFGMotionCoordinateSpace::OutputColorPixels))
            return Detail::Fail(error, ErrorCode::InvalidInput, @"Arm once with 1..12 source frames and explicit finite nonzero signed pixel scales (abs <=16384)");
        _pixelScale = {signedPixelScaleX, signedPixelScaleY};
        _motionCoordinateSpace=coordinateSpace; _sampleRegion=sampleRegion;
        _sourceBudget = sourceFrameBudget; _everArmed = true;
        _budget->armed.store(true, std::memory_order_release);
        return true;
    }

    void reset() {
        std::lock_guard<std::mutex> lock(_mutex);
        invalidateLocked(); // In-flight work retains its resources independently.
    }

    bool armed() const { return _budget->armed.load(std::memory_order_acquire); }
    uint64_t liveOwnAllocatedBytes() const { return _budget->allocated.load(std::memory_order_relaxed); }
    uint64_t peakOwnAllocatedBytes() const { return _budget->peakAllocated.load(std::memory_order_relaxed); }
    uint64_t totalOwnAllocatedBytes() const { return _budget->totalAllocated.load(std::memory_order_relaxed); }
    unsigned pendingFrames() const { return _budget->pending.load(std::memory_order_acquire); }

    bool encode(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> color,
                id<MTLTexture> depth, id<MTLTexture> packedMotion, const CameraSnapshot &camera,
                uint64_t sceneOrdinal, double monotonicSeconds,
                std::shared_ptr<FrameRecord> *record, NSError **error) {
        std::lock_guard<std::mutex> lock(_mutex);
        if (error) *error = nil;
        if (record) record->reset();
        if (_budget->failed.load(std::memory_order_acquire)) {
            invalidateLocked();
            return Detail::Fail(error, ErrorCode::Encoding, @"An earlier command buffer/encode failed; history has been invalidated");
        }
        if (!armed()) return Detail::Fail(error, _sourceFrames == _sourceBudget && _everArmed ?
            ErrorCode::Exhausted : ErrorCode::NotArmed, @"Bounded experiment is disarmed or has exhausted its source-frame budget");
        @try {
            if (!commandBuffer || commandBuffer.device != _device ||
                commandBuffer.status != MTLCommandBufferStatusNotEnqueued || !commandBuffer.commandQueue ||
                (_queue && commandBuffer.commandQueue != _queue) ||
                !Detail::ExactInput(color, _device, MTLPixelFormatRGBA8Unorm, _colorWidth, _colorHeight) ||
                !Detail::ExactInput(depth, _device, MTLPixelFormatDepth32Float_Stencil8, _fieldWidth, _fieldHeight) ||
                !Detail::ExactInput(packedMotion, _device, MTLPixelFormatRGB10A2Unorm, _fieldWidth, _fieldHeight) ||
                !Detail::SaneCamera(camera, _colorWidth, _colorHeight) ||
                !std::isfinite(monotonicSeconds) || monotonicSeconds <= 0 ||
                sceneOrdinal == UINT64_MAX) {
                invalidateLocked();
                return Detail::Fail(error, ErrorCode::InvalidInput,
                    @"Exact tracked, heap-free private inputs, unqueued same-queue CB, finite native time and exact sane camera are required; history reset");
            }
            if (_history && (!ufr_fg_consecutive(_lastOrdinal, sceneOrdinal, _lastTime, monotonicSeconds) ||
                camera.continuityID != _lastCamera.continuityID || camera.depthReversed != _lastCamera.depthReversed ||
                camera.nearPlane != _lastCamera.nearPlane || camera.farPlane != _lastCamera.farPlane ||
                camera.fieldOfViewDegrees != _lastCamera.fieldOfViewDegrees || camera.aspectRatio != _lastCamera.aspectRatio)) {
                invalidateLocked();
                return Detail::Fail(error, ErrorCode::Discontinuity,
                    @"Scene ordinals/time/camera projection are discontinuous; disarmed instead of pairing a missed frame");
            }
            if (_history && !previousEnqueuedLocked(commandBuffer)) {
                invalidateLocked();
                return Detail::Fail(error, ErrorCode::Discontinuity,
                    @"Previous scene CB was not enqueued first, failed, or is this same CB; history reset");
            }
            try { return encodeLocked(commandBuffer, color, depth, packedMotion, camera,
                                      sceneOrdinal, monotonicSeconds, record, error); }
            catch (const std::bad_alloc &) {
                invalidateLocked();
                return Detail::Fail(error, ErrorCode::Allocation, @"CPU allocation failed; bounded FI history reset");
            }
        } @catch (NSException *exception) {
            invalidateLocked();
            return Detail::Fail(error, ErrorCode::Encoding, exception.reason ?: @"Offscreen FI encode exception; history reset");
        }
    }

private:
    struct Work {
        std::shared_ptr<FrameRecord> record;
        std::shared_ptr<Detail::Budget> budget;
        std::shared_ptr<Detail::OwnedTexture> current, previous, depth, motion, output;
        __strong id<MTLTexture> sourceColor = nil, sourceDepth = nil, sourceMotion = nil;
        __strong id<MTLFXFrameInterpolator> fi = nil;
        __strong id<MTLComputePipelineState> unpack = nil, poison = nil, sample = nil;
        __strong id<MTLRenderPipelineState> depthCopy = nil;
        __strong id<MTLDepthStencilState> depthState = nil;
    };

    Experiment() = default;
    void invalidateLocked() {
        _budget->armed.store(false, std::memory_order_release);
        _history.reset(); _issuedFICount = 0;
        _lastRecord.reset(); _lastCommandBuffer = nil;
    }

    bool previousEnqueuedLocked(id<MTLCommandBuffer> current) const {
        id<MTLCommandBuffer> previous = _lastCommandBuffer;
        if (previous) return previous != current &&
            previous.status >= MTLCommandBufferStatusEnqueued && previous.status != MTLCommandBufferStatusError;
        // A deallocated CB is accepted only with our published successful completion.
        return _lastRecord && _lastRecord->completed.load(std::memory_order_acquire) && _lastRecord->gpuSucceeded;
    }

    void clearBindings() {
        _interpolator.colorTexture = nil; _interpolator.prevColorTexture = nil;
        _interpolator.depthTexture = nil; _interpolator.motionTexture = nil;
        _interpolator.outputTexture = nil;
    }

    static void dispatch(id<MTLComputeCommandEncoder> encoder, NSUInteger width, NSUInteger height) {
        [encoder dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
    }

    bool encodeLocked(id<MTLCommandBuffer> cb, id<MTLTexture> color, id<MTLTexture> sourceDepth,
        id<MTLTexture> packedMotion, const CameraSnapshot &camera, uint64_t ordinal, double time,
        std::shared_ptr<FrameRecord> *outRecord, NSError **error) {
        const bool seed = !_history;
        const bool warmup = !seed && _issuedFICount < kMinimumWarmupFISubmissions;
        const bool resetHistory = !seed && _issuedFICount == 0;
        auto work = std::make_shared<Work>();
        work->record = std::make_shared<FrameRecord>(); work->budget = _budget;
        work->sourceColor = color; work->sourceDepth = sourceDepth; work->sourceMotion = packedMotion;
        work->fi = _interpolator; work->unpack = _unpack; work->poison = _poison; work->sample = _sample;
        work->depthCopy = _depthCopy; work->depthState = _depthState;
        work->previous = _history;
        work->current = Detail::NewTexture(_device, _budget, MTLPixelFormatRGBA8Unorm,
            _colorWidth, _colorHeight, _interpolator.colorTextureUsage | MTLTextureUsageShaderRead,
            @"UFR FI independent real Spatial color history");
        if (!seed) {
            work->motion = Detail::NewTexture(_device, _budget, MTLPixelFormatRG16Float,
                _fieldWidth, _fieldHeight, _interpolator.motionTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                @"UFR FI decoded signed caller-declared pixel motion");
            work->depth = Detail::NewTexture(_device, _budget, MTLPixelFormatDepth32Float,
                _fieldWidth, _fieldHeight, _interpolator.depthTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                @"UFR FI owned extracted Depth32Float");
            work->output = Detail::NewTexture(_device, _budget, MTLPixelFormatRGBA8Unorm,
                _colorWidth, _colorHeight, _interpolator.outputTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                @"UFR FI independent OFFSCREEN output; never presented");
            work->record->_samples = Detail::NewSamples(_device, _budget);
        }
        if (!work->current || (!seed && (!work->motion || !work->depth || !work->output || !work->record->_samples))) {
            invalidateLocked();
            return Detail::Fail(error, ErrorCode::Allocation,
                @"Own texture/sample allocation failed or live 768-MiB ceiling would be exceeded; no GPU encoding; history reset");
        }
        uint64_t allocatedThisFrame = work->current->allocatedBytes;
        if (!seed) allocatedThisFrame += work->motion->allocatedBytes + work->depth->allocatedBytes +
            work->output->allocatedBytes + work->record->_samples->allocatedBytes;
        const bool inputPixels=_motionCoordinateSpace==UFRFGMotionCoordinateSpace::InputRenderPixels;
        const bool outputPixels=_motionCoordinateSpace==UFRFGMotionCoordinateSpace::OutputColorPixels;
        work->record->metadata = @{@"schema": @"ufr.fg-offscreen-core.v2", @"sourceIndex": @(_sourceFrames),
            @"colorWidth": @(_colorWidth), @"colorHeight": @(_colorHeight),
            @"fieldWidth": @(_fieldWidth), @"fieldHeight": @(_fieldHeight),
            @"kind": seed ? @"seed-copy-only" : (resetHistory ? @"first-FI-reset-warmup" :
                (warmup ? @"FI-history-warmup" : @"FI-validation-candidate")),
            @"fiSubmissionIndex": seed ? [NSNull null] : @(_issuedFICount),
            @"minimumWarmupFISubmissions": @(kMinimumWarmupFISubmissions),
            @"sceneOrdinal": @(ordinal), @"previousSceneOrdinal": seed ? [NSNull null] : @(_lastOrdinal),
            @"monotonicSeconds": @(time), @"deltaTimeSeconds": seed ? [NSNull null] : @(time - _lastTime),
            @"camera": Detail::CameraInfo(camera), @"signedDecodeScale": @[@(_pixelScale.x), @(_pixelScale.y)],
            @"motionVectorCoordinateSpace": inputPixels?@"input-render-pixels":outputPixels?@"output-color-pixels":@"caller-declared-pixels-unverified",
            @"motionVectorCoordinateExtent": inputPixels?@[@(_fieldWidth),@(_fieldHeight)]:outputPixels?@[@(_colorWidth),@(_colorHeight)]:[NSNull null],
            @"apiMotionVectorScale": @[@1,@1],
            @"motionDecode": @"2*s*abs(s), s=2*packedRG-1; then explicit signed caller pixel scale; FI scale=1",
            @"motionCalibrationVerifiedByCore": @NO, @"shouldResetHistory": @(resetHistory),
            @"requiresPrevColorTexture": @YES, @"uiTextureComposited": @NO,
            @"commandBuffer": Detail::Pointer(cb), @"commandQueue": Detail::Pointer(cb.commandQueue),
            @"sourceColor": Detail::TextureInfo(color), @"sourceDepth": Detail::TextureInfo(sourceDepth),
            @"sourcePackedMotion": Detail::TextureInfo(packedMotion),
            @"currentCopy": Detail::TextureInfo(work->current->value),
            @"previousCopy": Detail::TextureInfo(seed ? nil : work->previous->value),
            @"extractedDepth": Detail::TextureInfo(seed ? nil : work->depth->value),
            @"decodedMotion": Detail::TextureInfo(seed ? nil : work->motion->value),
            @"independentOutput": Detail::TextureInfo(seed ? nil : work->output->value),
            @"requiredUsages": @{@"color": @(_interpolator.colorTextureUsage), @"depth": @(_interpolator.depthTextureUsage),
                @"motion": @(_interpolator.motionTextureUsage), @"output": @(_interpolator.outputTextureUsage)},
            @"allocatedOwnBytesThisFrame": @(allocatedThisFrame), @"liveOwnAllocatedBytesAfterAllocation": @(liveOwnAllocatedBytes()),
            @"peakOwnAllocatedBytesAfterAllocation": @(peakOwnAllocatedBytes()), @"ownByteLimit": @(kMaximumOwnBytes),
            @"totalOwnAllocatedBytesAfterAllocation": @(totalOwnAllocatedBytes()),
            @"sampleGrid": seed ? @[] : @[@(kSampleWidth), @(kSampleHeight)],
            @"sampleStrideBytes": @(sizeof(Sample)), @"sampleBufferBytes": @(seed ? 0 : kSampleBytes),
            @"sampleLayout": @"float4 previousRGBA,currentRGBA,outputRGBA,(decodedMV.x,decodedMV.y,extractedDepth,sourceDepth),packedMotionRGBA",
            @"sampleRegionColorPixels": @[@(_sampleRegion.x),@(_sampleRegion.y),@(_sampleRegion.width),@(_sampleRegion.height)],
            @"sampleCoordinates": @"integer origin+((2*grid+1)*regionExtent)/(2*gridExtent); raw coherent pre-UI orientation",
            @"outputPoison": @"32x32 checker: odd=(1,0,1,0), even=(0,1,0,0)",
            @"completionTimesScope": @"whole original game CB including conversions/FI/samples; not isolated FI timing",
            @"callerBoundaryContract": @"same-scene stored depth/MV; producers closed; zero open encoders after Spatial",
            @"gameFrameGenerationEnabled": @NO, @"displayUnchanged": @YES};

        // Register BEFORE the first new encoder. A __block holder is consumed by
        // completion, even when the CB object retains its completed-handler block.
        // No CB or Experiment is strongly captured, and no raw Experiment pointer
        // can outlive destruction. Partial encode failure retains all work too.
        __block std::shared_ptr<Work> completionHold = work;
        _budget->pending.fetch_add(1, std::memory_order_relaxed);
        @try {
            [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
                std::shared_ptr<Work> finished = std::move(completionHold);
                if (!finished) return;
                auto result = finished->record;
                auto budget = finished->budget;
                result->completionStatus = done.status;
                result->completionError = [done.error.localizedDescription copy];
                result->gpuStartTime = done.GPUStartTime; result->gpuEndTime = done.GPUEndTime;
                result->gpuSucceeded = done.status == MTLCommandBufferStatusCompleted && !done.error &&
                    result->encodeSucceeded.load(std::memory_order_acquire);
                if (!result->gpuSucceeded) {
                    budget->failed.store(true, std::memory_order_release);
                    budget->armed.store(false, std::memory_order_release);
                }
                finished.reset(); // Release scratch only after real CB completion.
                result->liveOwnAllocatedBytesAtCompletion = budget->allocated.load(std::memory_order_relaxed);
                budget->pending.fetch_sub(1, std::memory_order_release);
                result->completed.store(true, std::memory_order_release);
            }];
        } @catch (NSException *exception) {
            _budget->pending.fetch_sub(1, std::memory_order_release);
            invalidateLocked();
            return Detail::Fail(error, ErrorCode::Encoding, exception.reason ?: @"Completion registration failed before GPU work");
        }
        ++_sourceFrames;
        _queue = cb.commandQueue;
        if (outRecord) *outRecord = work->record; // Also returned on any partial encode failure.

        id<MTLBlitCommandEncoder> blit = nil;
        id<MTLComputeCommandEncoder> compute = nil;
        id<MTLRenderCommandEncoder> render = nil;
        bool succeeded = false;
        NSString *failure = nil;
        @try {
            blit = [cb blitCommandEncoder];
            if (!blit) failure = @"Independent history copy encoder returned nil";
            else {
                blit.label = @"UFR FI freeze actual pre-UI Spatial color before pool reuse";
                [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                    sourceSize:MTLSizeMake(_colorWidth,_colorHeight,1) toTexture:work->current->value
                    destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
                [blit endEncoding]; blit = nil;
            }
            if (!failure && !seed) {
                compute = [cb computeCommandEncoder];
                if (!compute) failure = @"Motion decode/output poison encoder returned nil";
                else {
                    compute.label = @"UFR FI signed motion unpack and independent output poison";
                    [compute setComputePipelineState:_unpack];
                    [compute setTexture:packedMotion atIndex:0]; [compute setTexture:work->motion->value atIndex:1];
                    [compute setBytes:&_pixelScale length:sizeof(_pixelScale) atIndex:0];
                    dispatch(compute,_fieldWidth,_fieldHeight);
                    [compute setComputePipelineState:_poison]; [compute setTexture:work->output->value atIndex:0];
                    [compute setTexture:nil atIndex:1]; dispatch(compute,_colorWidth,_colorHeight);
                    [compute endEncoding]; compute = nil;
                }
                if (!failure) {
                    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
                    pass.depthAttachment.texture = work->depth->value;
                    pass.depthAttachment.loadAction = MTLLoadActionDontCare;
                    pass.depthAttachment.storeAction = MTLStoreActionStore;
                    render = [cb renderCommandEncoderWithDescriptor:pass];
                    if (!render) failure = @"Owned Depth32Float extraction render encoder returned nil";
                    else {
                        render.label = @"UFR FI exact raw D32FS8 depth extraction to owned D32";
                        [render setRenderPipelineState:_depthCopy]; [render setDepthStencilState:_depthState];
                        [render setCullMode:MTLCullModeNone];
                        [render setViewport:MTLViewport{0,0,double(_fieldWidth),double(_fieldHeight),0,1}];
                        [render setScissorRect:MTLScissorRect{0,0,_fieldWidth,_fieldHeight}];
                        [render setFragmentTexture:sourceDepth atIndex:0];
                        [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                        [render endEncoding]; render = nil;
                    }
                }
                if (!failure) {
                    id<MTLFXFrameInterpolator> fi = _interpolator;
                    fi.colorTexture = work->current->value; fi.prevColorTexture = work->previous->value;
                    fi.depthTexture = work->depth->value; fi.motionTexture = work->motion->value;
                    fi.outputTexture = work->output->value; fi.uiTexture = nil; fi.uiTextureComposited = NO;
                    fi.distortionTexture = nil; fi.fence = nil;
                    fi.contentWidth = _fieldWidth; fi.contentHeight = _fieldHeight;
                    fi.depthContentOffsetX = 0; fi.depthContentOffsetY = 0;
                    fi.motionContentOffsetX = 0; fi.motionContentOffsetY = 0;
                    fi.outputOffsetX = 0; fi.outputOffsetY = 0;
                    fi.motionVectorScaleX = 1; fi.motionVectorScaleY = 1;
                    fi.deltaTime = static_cast<float>(time - _lastTime);
                    fi.nearPlane = camera.nearPlane; fi.farPlane = camera.farPlane;
                    fi.fieldOfView = camera.fieldOfViewDegrees; fi.aspectRatio = camera.aspectRatio;
                    fi.jitterOffsetX = camera.jitterPixelsX; fi.jitterOffsetY = camera.jitterPixelsY;
                    fi.depthReversed = camera.depthReversed;
                    fi.worldToViewMatrix = camera.worldToView; fi.viewToClipMatrix = camera.viewToClip;
                    fi.shouldResetHistory = resetHistory;
                    [fi encodeToCommandBuffer:cb];
                    clearBindings(); // Work/completion retains every binding independently.
                    compute = [cb computeCommandEncoder];
                    if (!compute) failure = @"Post-FI comparison sample encoder returned nil";
                    else {
                        compute.label = @"UFR FI bounded previous/current/output/motion/depth readback";
                        [compute setComputePipelineState:_sample];
                        [compute setTexture:work->previous->value atIndex:0];
                        [compute setTexture:work->current->value atIndex:1]; [compute setTexture:work->output->value atIndex:2];
                        [compute setTexture:work->motion->value atIndex:3]; [compute setTexture:work->depth->value atIndex:4];
                        [compute setTexture:sourceDepth atIndex:5]; [compute setTexture:packedMotion atIndex:6];
                        [compute setBuffer:work->record->_samples->value offset:0 atIndex:0];
                        [compute setBytes:&_sampleRegion length:sizeof(_sampleRegion) atIndex:1];
                        dispatch(compute,kSampleWidth,kSampleHeight);
                        [compute endEncoding]; compute = nil;
                    }
                }
            }
            succeeded = failure == nil;
        } @catch (NSException *exception) {
            failure = exception.reason ?: @"Exception while encoding offscreen FI";
        } @finally {
            // Best-effort closure of only this core's encoders on partial failure.
            // An exception inside MetalFX's opaque encoder is not recoverable here;
            // callers must inspect record/completion and stop this experiment.
            @try { if (blit) [blit endEncoding]; } @catch (NSException *e) { if(!failure)failure=e.reason?:@"Color encoder cleanup failed"; }
            @try { if (compute) [compute endEncoding]; } @catch (NSException *e) { if(!failure)failure=e.reason?:@"Compute encoder cleanup failed"; }
            @try { if (render) [render endEncoding]; } @catch (NSException *e) { if(!failure)failure=e.reason?:@"Depth encoder cleanup failed"; }
            @try { clearBindings(); } @catch (NSException *e) { if(!failure)failure=e.reason?:@"FI binding cleanup failed"; }
        }
        if (!succeeded||failure) {
            work->record->encodeError = [failure copy] ?: @"Offscreen FI encoding failed";
            _budget->failed.store(true, std::memory_order_release); invalidateLocked();
            return Detail::Fail(error, ErrorCode::Encoding, failure ?: @"Offscreen FI encoding failed; retained until completion");
        }
        work->record->encodeSucceeded.store(true, std::memory_order_release);
        _history = work->current; _lastOrdinal = ordinal; _lastTime = time; _lastCamera = camera;
        _lastCommandBuffer = cb; _lastRecord = work->record;
        if (!seed) ++_issuedFICount;
        if (_sourceFrames == _sourceBudget) {
            _budget->armed.store(false, std::memory_order_release);
            _history.reset(); // Final Work still owns this texture through completion.
            _lastRecord.reset(); _lastCommandBuffer = nil;
        }
        return true;
    }

    __strong id<MTLDevice> _device = nil;
    __strong id<MTLCommandQueue> _queue = nil;
    __weak id<MTLCommandBuffer> _lastCommandBuffer = nil;
    __strong id<MTLFXFrameInterpolator> _interpolator = nil;
    __strong id<MTLComputePipelineState> _unpack = nil, _poison = nil, _sample = nil;
    __strong id<MTLRenderPipelineState> _depthCopy = nil;
    __strong id<MTLDepthStencilState> _depthState = nil;
    std::shared_ptr<Detail::Budget> _budget;
    std::shared_ptr<Detail::OwnedTexture> _history;
    std::shared_ptr<FrameRecord> _lastRecord;
    std::mutex _mutex;
    NSUInteger _colorWidth = kColorWidth, _colorHeight = kColorHeight;
    NSUInteger _fieldWidth = kFieldWidth, _fieldHeight = kFieldHeight;
    simd_float2 _pixelScale{};
    UFRFGMotionCoordinateSpace _motionCoordinateSpace=UFRFGMotionCoordinateSpace::CallerDeclaredPixels;
    UFRFGSampleRegion _sampleRegion{};
    CameraSnapshot _lastCamera{};
    uint64_t _lastOrdinal = 0;
    double _lastTime = 0;
    unsigned _sourceFrames = 0, _sourceBudget = 0;
    unsigned _issuedFICount = 0;
    bool _everArmed = false;
};

} // namespace UFRGameFrameInterpolationV1
