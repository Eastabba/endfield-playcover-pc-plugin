#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <cstdlib>
#include <vector>

static constexpr NSUInteger kDefaultOutputWidth = 3024;
static constexpr NSUInteger kDefaultOutputHeight = 1890;
static constexpr NSUInteger kIterations = 200;
static NSUInteger gOutputWidth = kDefaultOutputWidth;
static NSUInteger gOutputHeight = kDefaultOutputHeight;

struct TimingSample {
    double milliseconds = 0;
};

static uint16_t HalfBits(float value) {
    __fp16 half = static_cast<__fp16>(value);
    uint16_t bits = 0;
    std::memcpy(&bits, &half, sizeof(bits));
    return bits;
}

static id<MTLTexture> Texture(id<MTLDevice> device, MTLPixelFormat format, NSUInteger width,
                              NSUInteger height, MTLTextureUsage usage, MTLStorageMode storage) {
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                             width:width
                                                                                            height:height
                                                                                         mipmapped:NO];
    descriptor.usage = usage;
    descriptor.storageMode = storage;
    descriptor.hazardTrackingMode = MTLHazardTrackingModeTracked;
    return [device newTextureWithDescriptor:descriptor];
}

static std::vector<uint8_t> SceneBytes(NSUInteger offset) {
    const NSUInteger bytesPerRow = gOutputWidth * 4;
    std::vector<uint8_t> bytes(bytesPerRow * gOutputHeight);
    for (NSUInteger y = 0; y < gOutputHeight; ++y) {
        for (NSUInteger x = 0; x < gOutputWidth; ++x) {
            const bool square = x >= offset && x < 460 + offset && y >= 620 && y < 1120;
            const NSUInteger i = y * bytesPerRow + x * 4;
            bytes[i + 0] = square ? 218 : static_cast<uint8_t>(20 + (x * 17) / gOutputWidth);
            bytes[i + 1] = square ? 68 : static_cast<uint8_t>(30 + (y * 23) / gOutputHeight);
            bytes[i + 2] = square ? 38 : static_cast<uint8_t>(70 + ((x + y) * 11) / (gOutputWidth + gOutputHeight));
            bytes[i + 3] = 255;
        }
    }
    return bytes;
}

static std::vector<uint8_t> SceneSample(const std::vector<uint8_t> &bytes, NSUInteger x, NSUInteger y) {
    constexpr NSUInteger sampleWidth = 32;
    constexpr NSUInteger sampleHeight = 32;
    constexpr NSUInteger bytesPerPixel = 4;
    const NSUInteger rowBytes = gOutputWidth * bytesPerPixel;
    std::vector<uint8_t> sample(sampleWidth * sampleHeight * bytesPerPixel);
    for (NSUInteger row = 0; row < sampleHeight; ++row) {
        const uint8_t *source = bytes.data() + (y + row) * rowBytes + x * bytesPerPixel;
        uint8_t *destination = sample.data() + row * sampleWidth * bytesPerPixel;
        std::memcpy(destination, source, sampleWidth * bytesPerPixel);
    }
    return sample;
}

static bool FillTexture(id<MTLTexture> texture, const std::vector<uint8_t> &bytes) {
    if (!texture || bytes.size() != gOutputWidth * gOutputHeight * 4) return false;
    [texture replaceRegion:MTLRegionMake2D(0, 0, gOutputWidth, gOutputHeight)
               mipmapLevel:0 withBytes:bytes.data() bytesPerRow:gOutputWidth * 4];
    return true;
}

static bool FillFields(id<MTLTexture> motion, id<MTLTexture> depth, NSUInteger width, NSUInteger height,
                       float displacement, NSUInteger offset = 720) {
    if (!motion || !depth) return false;
    std::vector<uint16_t> motionBytes(width * height * 2);
    std::vector<float> depthBytes(width * height, .5f);
    for (NSUInteger y = 0; y < height; ++y) {
        for (NSUInteger x = 0; x < width; ++x) {
            const bool square = x >= (offset * width / gOutputWidth) && x < ((offset + 460) * width / gOutputWidth) &&
                                y >= (620 * height / gOutputHeight) && y < (1120 * height / gOutputHeight);
            motionBytes[(y * width + x) * 2 + 0] = HalfBits(square ? -displacement : 0.f);
            motionBytes[(y * width + x) * 2 + 1] = HalfBits(0.f);
        }
    }
    [motion replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0
                withBytes:motionBytes.data() bytesPerRow:width * sizeof(uint16_t) * 2];
    [depth replaceRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0
                withBytes:depthBytes.data() bytesPerRow:width * sizeof(float)];
    return true;
}

static bool FillUI(id<MTLTexture> ui) {
    if (!ui) return false;
    std::vector<uint8_t> bytes(gOutputWidth * gOutputHeight * 4, 0);
    for (NSUInteger y = 80; y < 140; ++y) {
        for (NSUInteger x = 80; x < 900; ++x) {
            const NSUInteger i = (y * gOutputWidth + x) * 4;
            bytes[i + 0] = 100; bytes[i + 1] = 210; bytes[i + 2] = 255; bytes[i + 3] = 210;
        }
    }
    [ui replaceRegion:MTLRegionMake2D(0, 0, gOutputWidth, gOutputHeight) mipmapLevel:0
           withBytes:bytes.data() bytesPerRow:gOutputWidth * 4];
    return true;
}

[[maybe_unused]] static double Percentile(std::vector<double> values, double p) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    const double index = p * double(values.size() - 1);
    const size_t lo = static_cast<size_t>(index);
    const size_t hi = std::min(values.size() - 1, lo + 1);
    return values[lo] + (values[hi] - values[lo]) * (index - double(lo));
}

static bool Wait(id<MTLCommandBuffer> commandBuffer, NSString **failure) {
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    if (commandBuffer.status != MTLCommandBufferStatusCompleted || commandBuffer.error) {
        if (failure) *failure = commandBuffer.error.localizedDescription ?: @"Metal command buffer failed";
        return false;
    }
    return true;
}

static bool CopySample(id<MTLCommandQueue> queue, id<MTLTexture> texture, std::vector<uint8_t> *bytes, NSString **failure) {
    constexpr NSUInteger sampleWidth = 32;
    constexpr NSUInteger sampleHeight = 32;
    id<MTLBuffer> readback = [queue.device newBufferWithLength:sampleWidth * sampleHeight * 4
                                                        options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    [blit copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(720, 620, 0)
               sourceSize:MTLSizeMake(sampleWidth, sampleHeight, 1) toBuffer:readback destinationOffset:0
          destinationBytesPerRow:sampleWidth * 4 destinationBytesPerImage:sampleWidth * sampleHeight * 4];
    [blit endEncoding];
    if (!Wait(commandBuffer, failure)) return false;
    bytes->assign(static_cast<const uint8_t *>(readback.contents),
                  static_cast<const uint8_t *>(readback.contents) + readback.length);
    return true;
}

static bool SamplesDiffer(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    if (a.size() != b.size()) return false;
    for (size_t index = 0; index < a.size(); ++index) {
        if (std::abs(int(a[index]) - int(b[index])) > 2) return true;
    }
    return false;
}

struct ConfigResult {
    NSUInteger fieldWidth = 0;
    NSUInteger fieldHeight = 0;
    long pipeline = 0;
    std::vector<TimingSample> samples;
    std::vector<uint8_t> outputSample;
    std::vector<uint8_t> previousSample;
    std::vector<uint8_t> currentSample;
    bool outputDifferentFromPrevious = false;
    bool outputDifferentFromCurrent = false;
    double firstGPUStart=0,lastGPUEnd=0;
    NSString *failure = nil;
};

API_AVAILABLE(macos(27.0), macCatalyst(27.0))
static id<MTLFXFrameInterpolator> MakeInterpolator(id<MTLDevice> device, NSUInteger fieldWidth,
                                                  NSUInteger fieldHeight) {
    MTLFXFrameInterpolatorDescriptor *descriptor = [MTLFXFrameInterpolatorDescriptor new];
    descriptor.colorTextureFormat = MTLPixelFormatRGBA8Unorm;
    descriptor.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
    descriptor.uiTextureFormat = MTLPixelFormatRGBA8Unorm;
    descriptor.depthTextureFormat = MTLPixelFormatDepth32Float;
    descriptor.motionTextureFormat = MTLPixelFormatRG16Float;
    descriptor.inputWidth = fieldWidth;
    descriptor.inputHeight = fieldHeight;
    descriptor.outputWidth = gOutputWidth;
    descriptor.outputHeight = gOutputHeight;
    descriptor.distortionTextureEnabled = NO;
    descriptor.requiresPrevColorTexture = YES;
    descriptor.scaler = nil;
    return [descriptor newFrameInterpolatorWithDevice:device];
}

API_AVAILABLE(macos(27.0), macCatalyst(27.0))
static void ConfigureInterpolator(id<MTLFXFrameInterpolator> interpolator, id<MTLTexture> ui) {
    interpolator.uiTexture = ui;
    interpolator.uiTextureComposited = NO;
    interpolator.motionVectorScaleX = 1;
    interpolator.motionVectorScaleY = 1;
    interpolator.deltaTime = 1.f / 60.f;
    interpolator.nearPlane = .1f;
    interpolator.farPlane = 10000.f;
    interpolator.fieldOfView = 58.f;
    interpolator.aspectRatio = float(gOutputWidth) / float(gOutputHeight);
    interpolator.worldToViewMatrix = matrix_identity_float4x4;
    interpolator.viewToClipMatrix = matrix_identity_float4x4;
    interpolator.jitterOffsetX = 0;
    interpolator.jitterOffsetY = 0;
    interpolator.depthReversed = YES;
}

API_AVAILABLE(macos(27.0), macCatalyst(27.0))
static bool RunConfiguration(id<MTLDevice> device, NSUInteger fieldWidth, NSUInteger fieldHeight,
                             ConfigResult *result, id<MTLTexture> *verifiedOutput = nullptr) {
    result->fieldWidth = fieldWidth;
    result->fieldHeight = fieldHeight;
    id<MTLFXFrameInterpolator> interpolator = MakeInterpolator(device, fieldWidth, fieldHeight);
    if (!interpolator) {
        result->failure = @"MTLFXFrameInterpolator factory returned nil";
        return false;
    }
    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLTexture> previous = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                      MTLTextureUsageShaderRead, MTLStorageModeShared);
    id<MTLTexture> current = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                      MTLTextureUsageShaderRead, MTLStorageModeShared);
    id<MTLTexture> motion = Texture(device, MTLPixelFormatRG16Float, fieldWidth, fieldHeight,
                                     MTLTextureUsageShaderRead, MTLStorageModeShared);
    id<MTLTexture> depth = Texture(device, MTLPixelFormatDepth32Float, fieldWidth, fieldHeight,
                                   MTLTextureUsageShaderRead, MTLStorageModeShared);
    id<MTLTexture> ui = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                MTLTextureUsageShaderRead, MTLStorageModeShared);
    id<MTLTexture> output = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                    interpolator.outputTextureUsage | MTLTextureUsageShaderRead, MTLStorageModePrivate);
    if (!queue || !previous || !current || !motion || !depth || !ui || !output ||
        !FillUI(ui) || !FillFields(motion, depth, fieldWidth, fieldHeight, 12.f)) {
        result->failure = @"synthetic texture allocation or initialization failed";
        return false;
    }
    const char *pipelineEnv = getenv("UFR_FI_PIPELINE");
    const long pipeline = !verifiedOutput && pipelineEnv ? std::max(0L, std::min(8L, strtol(pipelineEnv, nullptr, 10))) : 0;
    const NSUInteger iterations = verifiedOutput ? 4 : kIterations;
    result->pipeline = pipeline;
    dispatch_semaphore_t inflight = dispatch_semaphore_create(pipeline > 0 ? pipeline : 1);
    auto timesMutex = std::make_shared<std::mutex>();
    auto pipelinedTimes = std::make_shared<std::vector<double>>();
    auto gpuWindow=std::make_shared<std::pair<double,double>>(0,0);
    id<MTLCommandBuffer> lastPipelined = nil;
    std::vector<uint8_t> previousBytes,currentBytes;
    auto sampleOutput = [&]() {
        NSString* failure=nil;
        if(!CopySample(queue,output,&result->outputSample,&failure)){result->failure=failure;return false;}
        result->previousSample=SceneSample(previousBytes,720,620);
        result->currentSample=SceneSample(currentBytes,720,620);
        result->outputDifferentFromPrevious=SamplesDiffer(result->outputSample,result->previousSample);
        result->outputDifferentFromCurrent=SamplesDiffer(result->outputSample,result->currentSample);
        return true;
    };
    for (NSUInteger i = 0; i < iterations; ++i) {
        const NSUInteger previousOffset = 720 + (i % 4) * 7;
        const NSUInteger currentOffset = previousOffset + 12;
        // Busy-GPU timing reuses one immutable input pair. CPU uploads after
        // submission would race the shared textures and invalidate both the
        // workload and output comparison. The serial mode still moves it.
        if(!pipeline||i==0) {
            previousBytes=SceneBytes(previousOffset);currentBytes=SceneBytes(currentOffset);
            if (!FillTexture(previous, previousBytes) || !FillTexture(current, currentBytes)) {
                result->failure = @"synthetic scene upload failed";
                return false;
            }
        }
        id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
        interpolator.colorTexture = current;
        interpolator.prevColorTexture = previous;
        interpolator.depthTexture = depth;
        interpolator.motionTexture = motion;
        ConfigureInterpolator(interpolator, ui);
        interpolator.outputTexture = output;
        interpolator.shouldResetHistory = i == 0;
        [interpolator encodeToCommandBuffer:commandBuffer];
        if (pipeline > 0) {
            // Pipelined timing: keep the GPU busy with up to `pipeline` FI CBs in flight.
            // Queue order protects the shared output; input textures stay immutable.
            dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER);
            [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> cb) {
                std::lock_guard<std::mutex> lock(*timesMutex);
                if (cb.status == MTLCommandBufferStatusCompleted && cb.GPUStartTime > 0 && cb.GPUEndTime >= cb.GPUStartTime) {
                    pipelinedTimes->push_back((cb.GPUEndTime - cb.GPUStartTime) * 1000.0);
                    gpuWindow->first=gpuWindow->first>0?std::min(gpuWindow->first,cb.GPUStartTime):cb.GPUStartTime;
                    gpuWindow->second=std::max(gpuWindow->second,cb.GPUEndTime);
                }
                dispatch_semaphore_signal(inflight);
            }];
            [commandBuffer commit];
            lastPipelined = commandBuffer;
            continue;
        }
        NSString *waitFailure = nil;
        if (!Wait(commandBuffer, &waitFailure)) { result->failure = waitFailure; return false; }
        const double start = commandBuffer.GPUStartTime;
        const double end = commandBuffer.GPUEndTime;
        if (!(start > 0 && end >= start)) {
            result->failure = @"GPUStartTime/GPUEndTime was zero or non-monotonic";
            return false;
        }
        result->samples.push_back(TimingSample{(end - start) * 1000.0});
        result->firstGPUStart=result->firstGPUStart>0?std::min(result->firstGPUStart,start):start;
        result->lastGPUEnd=std::max(result->lastGPUEnd,end);
        if (i == (verifiedOutput ? iterations - 1 : iterations / 2)) {
            if(!sampleOutput())return false;
        }
    }
    if (pipeline > 0) {
        [lastPipelined waitUntilCompleted];
        // The completion handlers have returned exactly one token per submitted
        // command buffer. Consume the current in-flight window once; the
        // second wait loop used to deadlock after the counter reached `pipeline`.
        for (long k = 0; k < pipeline; ++k) dispatch_semaphore_wait(inflight, DISPATCH_TIME_FOREVER);
        // libdispatch requires the value to be restored before the semaphore is released.
        for (long k = 0; k < pipeline; ++k) dispatch_semaphore_signal(inflight);
        std::lock_guard<std::mutex> lock(*timesMutex);
        for (double ms : *pipelinedTimes) result->samples.push_back(TimingSample{ms});
        result->firstGPUStart=gpuWindow->first;result->lastGPUEnd=gpuWindow->second;
        if(!sampleOutput())return false;
    }
    if (verifiedOutput && result->outputDifferentFromPrevious && result->outputDifferentFromCurrent)
        *verifiedOutput = output;
    return true;
}

#if defined(UFR_FI_TIMING_SOURCE_ONLY)
using UFRFixtureInterpolation = id<MTLTexture> (^)(id<MTLCommandBuffer>, NSUInteger, id<MTLTexture>*);

API_AVAILABLE(macos(27.0), macCatalyst(27.0))
UFRFixtureInterpolation UFRCreateFixtureInterpolation(id<MTLCommandQueue> queue, NSUInteger warmupCount) {
    constexpr NSUInteger fieldWidth = 2016;
    constexpr NSUInteger fieldHeight = 1260;
    constexpr std::array<NSUInteger, 4> offsets{720, 732, 744, 732};
    id<MTLDevice> device = queue.device;
    id<MTLFXFrameInterpolator> interpolator = MakeInterpolator(device, fieldWidth, fieldHeight);
    if (!interpolator) return nil;

    id<MTLTexture> ui = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                interpolator.uiTextureUsage, MTLStorageModeShared);
    if (!FillUI(ui)) return nil;

    std::array<id<MTLTexture>, offsets.size()> colors{}, depths{}, motions{};
    for (NSUInteger index = 0; index < offsets.size(); ++index) {
        const NSUInteger previous = (index + offsets.size() - 1) % offsets.size();
        const float displacement = float(offsets[index]) - float(offsets[previous]);
        colors[index] = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                interpolator.colorTextureUsage | MTLTextureUsageShaderRead, MTLStorageModeShared);
        depths[index] = Texture(device, MTLPixelFormatDepth32Float, fieldWidth, fieldHeight,
                                interpolator.depthTextureUsage, MTLStorageModeShared);
        motions[index] = Texture(device, MTLPixelFormatRG16Float, fieldWidth, fieldHeight,
                                 interpolator.motionTextureUsage, MTLStorageModeShared);
        if (!FillTexture(colors[index], SceneBytes(offsets[index])) ||
            !FillFields(motions[index], depths[index], fieldWidth, fieldHeight, displacement, offsets[index]))
            return nil;
    }

    // Called serially on the fixture's producer thread. All buffers go to
    // one command queue and carry immutable inputs and an independent output.
    UFRFixtureInterpolation encode = ^id<MTLTexture>(id<MTLCommandBuffer> buffer, NSUInteger ordinal, id<MTLTexture>* color) {
        const NSUInteger index = ordinal % colors.size();
        const NSUInteger previous = (index + colors.size() - 1) % colors.size();
        id<MTLTexture> output = Texture(device, MTLPixelFormatRGBA8Unorm, gOutputWidth, gOutputHeight,
                                       interpolator.outputTextureUsage | MTLTextureUsageShaderRead, MTLStorageModePrivate);
        if (!output || !buffer) return nil;
        ConfigureInterpolator(interpolator, ui);
        interpolator.colorTexture = colors[index];
        interpolator.prevColorTexture = colors[previous];
        interpolator.depthTexture = depths[index];
        interpolator.motionTexture = motions[index];
        interpolator.outputTexture = output;
        interpolator.shouldResetHistory = ordinal == 0;
        [interpolator encodeToCommandBuffer:buffer];
        *color = colors[index];
        return output;
    };
    for (NSUInteger ordinal = 0; ordinal < warmupCount; ++ordinal) {
        id<MTLCommandBuffer> buffer = [queue commandBuffer];
        id<MTLTexture> color = nil;
        id<MTLTexture> output = encode(buffer, ordinal, &color);
        if (!output || !Wait(buffer, nullptr)) return nil;
        if (ordinal + 1 == warmupCount) {
            const NSUInteger index = ordinal % colors.size();
            const NSUInteger previous = (index + colors.size() - 1) % colors.size();
            std::vector<uint8_t> sample;
            if (!CopySample(queue, output, &sample, nullptr) ||
                !SamplesDiffer(sample, SceneSample(SceneBytes(offsets[index]), 720, 620)) ||
                !SamplesDiffer(sample, SceneSample(SceneBytes(offsets[previous]), 720, 620)))
                return nil;
        }
    }
    return encode;
}

API_AVAILABLE(macos(27.0), macCatalyst(27.0))
id<MTLTexture> UFRGenerateFixtureCandidate(id<MTLDevice> device, NSError **error) {
    ConfigResult result;
    id<MTLTexture> output = nil;
    if (RunConfiguration(device, 2016, 1260, &result, &output) && output) return output;
    if (error) *error = [NSError errorWithDomain:@"UFRFixtureMetalFX" code:1
        userInfo:@{NSLocalizedDescriptionKey:result.failure ?: @"FI output sample matched an input"}];
    return nil;
}
#else
static NSDictionary *ResultJSON(const ConfigResult &result) {
    NSMutableArray *samples = [NSMutableArray arrayWithCapacity:result.samples.size()];
    std::vector<double> milliseconds;
    milliseconds.reserve(result.samples.size());
    for (const TimingSample &sample : result.samples) {
        [samples addObject:@(sample.milliseconds)];
        milliseconds.push_back(sample.milliseconds);
    }
    const double gpuSpan=result.lastGPUEnd-result.firstGPUStart;
    return @{ @"field": @[@(result.fieldWidth), @(result.fieldHeight)],
              @"output": @[@(gOutputWidth), @(gOutputHeight)],
              @"iterations": @(result.samples.size()),
              @"pipeline": @(result.pipeline),
              @"inputUploadPolicy":result.pipeline?@"one immutable input pair reused for busy-GPU timing":@"serial upload before each completed FI",
              @"observedGPUWindowSeconds":@(gpuSpan),
              @"completedFIThroughputPerSecond":@(gpuSpan>0?result.samples.size()/gpuSpan:0),
              @"samplesMilliseconds": samples,
              @"gpuMilliseconds": @{ @"p50": @(Percentile(milliseconds, .50)),
                                      @"p95": @(Percentile(milliseconds, .95)),
                                      @"p99": @(Percentile(milliseconds, .99)),
                                      @"min": @(milliseconds.empty() ? 0 : *std::min_element(milliseconds.begin(), milliseconds.end())),
                                      @"max": @(milliseconds.empty() ? 0 : *std::max_element(milliseconds.begin(), milliseconds.end())) },
              @"outputSampleDifferentFromPrevious": @(result.outputDifferentFromPrevious),
              @"outputSampleDifferentFromCurrent": @(result.outputDifferentFromCurrent),
              @"failure": result.failure ?: NSNull.null,
              @"allGpuTimesValid": @(result.samples.size() == kIterations) };
}
API_AVAILABLE(macos(27.0), macCatalyst(27.0))
static int Run(NSString *path) {
    NSString *outputFailure = nil;
    const char *outputEnv = getenv("UFR_FI_OUTPUT");
    if (outputEnv && *outputEnv) {
        unsigned long width = 0, height = 0;
        char trailing = 0;
        if (sscanf(outputEnv, "%lux%lu%c", &width, &height, &trailing) != 2 ||
            !((width == 2268 && height == 1418) || (width == 2016 && height == 1260))) {
            outputFailure = [NSString stringWithFormat:@"UFR_FI_OUTPUT must be 2268x1418 or 2016x1260, got %s", outputEnv];
        } else {
            gOutputWidth = static_cast<NSUInteger>(width);
            gOutputHeight = static_cast<NSUInteger>(height);
        }
    }
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    NSMutableDictionary *report = [@{ @"schema": @"ufr.fg-fi-timing.v1",
                                      @"scope": @"synthetic moving scene; FI encode only in each independent command buffer; no game or display",
                                      @"device": device.name ?: @"",
                                      @"deviceSupportsFrameInterpolation": device ? @([MTLFXFrameInterpolatorDescriptor supportsDevice:device]) : @NO,
                                      @"output": @[@(gOutputWidth), @(gOutputHeight)],
                                      @"iterationsPerConfiguration": @(kIterations),
                                      @"configs": @{} } mutableCopy];
    const char *pipelineEnv = getenv("UFR_FI_PIPELINE");
    report[@"pipeline"] = @(pipelineEnv ? std::max(0L, std::min(8L, strtol(pipelineEnv, nullptr, 10))) : 0);
    if (outputFailure) {
        report[@"status"] = @"invalid-output";
        report[@"failure"] = outputFailure;
        goto write;
    }
    if (!device) { report[@"status"] = @"no-metal-device"; goto write; }
    if (![MTLFXFrameInterpolatorDescriptor supportsDevice:device]) {
        report[@"status"] = @"metalfx-frame-interpolator-unsupported";
        goto write;
    }
    {
        ConfigResult wide, legacy;
        const bool wideOK = RunConfiguration(device, 2268, 1418, &wide);
        const bool legacyOK = RunConfiguration(device, 2016, 1260, &legacy);
        report[@"configs"] = @{ @"2268x1418": ResultJSON(wide), @"2016x1260": ResultJSON(legacy) };
        report[@"outputSampleCheck"] = @{ @"2268x1418": @(wideOK && wide.outputDifferentFromPrevious && wide.outputDifferentFromCurrent),
                                           @"2016x1260": @(legacyOK && legacy.outputDifferentFromPrevious && legacy.outputDifferentFromCurrent) };
        report[@"status"] = (wideOK && legacyOK && wide.samples.size() == kIterations && legacy.samples.size() == kIterations &&
                              wide.outputDifferentFromPrevious && wide.outputDifferentFromCurrent &&
                              legacy.outputDifferentFromPrevious && legacy.outputDifferentFromCurrent) ? @"pass" : @"failed";
    }
write:
    {
        NSError *error = nil;
        NSData *data = [NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
        if (!data || ![data writeToFile:path options:NSDataWritingAtomic error:&error]) {
            fprintf(stderr, "fi timing report write failed: %s\n", error.localizedDescription.UTF8String);
            return 7;
        }
        fprintf(stderr, "%s\n", report.description.UTF8String);
        return [report[@"status"] isEqual:@"pass"] ? 0 : 3;
    }
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        if (argc != 2) {
            fprintf(stderr, "usage: fg-fi-timing-fixture REPORT.json\n");
            return 2;
        }
        if (@available(macOS 27.0, macCatalyst 27.0, *)) return Run([NSString stringWithUTF8String:argv[1]]);
        fprintf(stderr, "MetalFX frame interpolation API 27 is unavailable\n");
        return 2;
    }
}
#endif
