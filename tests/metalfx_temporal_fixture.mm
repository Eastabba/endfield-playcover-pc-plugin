#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/message.h>

#include "../UFRMetalFXSharpen.hpp"
#define UFR_METALFX_TEMPORAL_PROBE_MATH_ONLY 1
#include "../UFRMetalFXTemporalProbe.hpp"
#define UFR_CPP_TEMPORAL_GRAFT_TEST_ONLY 1
#include "../UFRCPPTemporalGraft.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static void fail(const char* message)
{
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

static void require(bool condition, const char* message)
{
    if (!condition) fail(message);
}

static float half_to_float(__fp16 value)
{
    return static_cast<float>(value);
}

static float halton(unsigned index, unsigned base)
{
    float result = 0.0f;
    float fraction = 1.0f / static_cast<float>(base);
    while (index != 0) {
        result += fraction * static_cast<float>(index % base);
        index /= base;
        fraction /= static_cast<float>(base);
    }
    return result;
}

struct TemporalTextures {
    id<MTLTexture> color;
    id<MTLTexture> depth;
    id<MTLTexture> motion;
    id<MTLTexture> output;
    id<MTLTexture> readback;
};

static id<MTLTexture> make_texture(id<MTLDevice> device, MTLPixelFormat format,
                                   NSUInteger width, NSUInteger height,
                                   MTLTextureUsage usage, MTLStorageMode storage)
{
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                            width:width
                                                                                           height:height
                                                                                        mipmapped:NO];
    descriptor.usage = usage;
    descriptor.storageMode = storage;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    require(texture != nil, "texture allocation");
    return texture;
}

static void fill_inputs(TemporalTextures textures, unsigned frame, float motionX, float motionY)
{
    const NSUInteger width = textures.color.width;
    const NSUInteger height = textures.color.height;
    std::vector<__fp16> color(width * height * 4);
    std::vector<float> depth(width * height);
    std::vector<__fp16> motion(width * height * 2);
    for (NSUInteger y = 0; y < height; ++y) {
        for (NSUInteger x = 0; x < width; ++x) {
            const NSUInteger pixel = y * width + x;
            const float stripe = ((x / 4 + y / 3 + frame) & 1) ? 0.85f : 0.10f;
            color[pixel * 4 + 0] = static_cast<__fp16>(0.08f + stripe * 0.78f);
            color[pixel * 4 + 1] = static_cast<__fp16>(0.12f + (x % 11) / 18.0f);
            color[pixel * 4 + 2] = static_cast<__fp16>(0.20f + (y % 13) / 20.0f);
            color[pixel * 4 + 3] = static_cast<__fp16>(1.0f);
            // Reversed-Z is deliberately non-constant and stays in (0, 1).
            depth[pixel] = 0.25f + 0.5f * static_cast<float>((x + y) % 17) / 16.0f;
            motion[pixel * 2 + 0] = static_cast<__fp16>(motionX);
            motion[pixel * 2 + 1] = static_cast<__fp16>(motionY);
        }
    }
    MTLRegion region = MTLRegionMake2D(0, 0, width, height);
    [textures.color replaceRegion:region mipmapLevel:0 withBytes:color.data() bytesPerRow:width * 4 * sizeof(__fp16)];
    [textures.depth replaceRegion:region mipmapLevel:0 withBytes:depth.data() bytesPerRow:width * sizeof(float)];
    [textures.motion replaceRegion:region mipmapLevel:0 withBytes:motion.data() bytesPerRow:width * 2 * sizeof(__fp16)];
}

static std::vector<float> encode_and_read(id<MTLCommandQueue> queue,
                                          id<MTLFXTemporalScaler> scaler,
                                          TemporalTextures textures,
                                          unsigned frame,
                                          float motionScaleX,
                                          float motionScaleY,
                                          bool reset)
{
    fill_inputs(textures, frame, 0.015f, -0.011f);
    scaler.colorTexture = textures.color;
    scaler.depthTexture = textures.depth;
    scaler.motionTexture = textures.motion;
    scaler.outputTexture = textures.output;
    scaler.inputContentWidth = textures.color.width;
    scaler.inputContentHeight = textures.color.height;
    scaler.motionVectorScaleX = motionScaleX;
    scaler.motionVectorScaleY = motionScaleY;
    scaler.jitterOffsetX = halton(frame + 1, 2) - 0.5f;
    scaler.jitterOffsetY = halton(frame + 1, 3) - 0.5f;
    scaler.reset = reset;
    scaler.depthReversed = YES;

    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    require(commandBuffer != nil, "command buffer allocation");
    [scaler encodeToCommandBuffer:commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    require(blit != nil, "readback blit encoder");
    [blit copyFromTexture:textures.output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
              sourceSize:MTLSizeMake(textures.output.width, textures.output.height, 1)
               toTexture:textures.readback destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    require(commandBuffer.status == MTLCommandBufferStatusCompleted, "MetalFX command buffer completion");
    require(commandBuffer.error == nil, "MetalFX command buffer error");

    std::vector<__fp16> pixels(textures.output.width * textures.output.height * 4);
    MTLRegion outputRegion = MTLRegionMake2D(0, 0, textures.output.width, textures.output.height);
    [textures.readback getBytes:pixels.data() bytesPerRow:textures.output.width * 4 * sizeof(__fp16)
                   fromRegion:outputRegion mipmapLevel:0];
    std::vector<float> result(pixels.size());
    bool nonzero = false;
    for (size_t i = 0; i < pixels.size(); ++i) {
        result[i] = half_to_float(pixels[i]);
        require(std::isfinite(result[i]), "finite MetalFX output");
        nonzero = nonzero || std::fabs(result[i]) > 0.0001f;
    }
    require(nonzero, "nonzero MetalFX output");
    return result;
}

static double difference(const std::vector<float>& left, const std::vector<float>& right)
{
    require(left.size() == right.size(), "comparison shape");
    double total = 0.0;
    for (size_t i = 0; i < left.size(); ++i) total += std::fabs(static_cast<double>(left[i] - right[i]));
    return total / static_cast<double>(left.size());
}

static TemporalTextures make_temporal_textures(id<MTLDevice> device, id<MTLFXTemporalScaler> scaler)
{
    const NSUInteger width = scaler.inputWidth;
    const NSUInteger height = scaler.inputHeight;
    const NSUInteger outputWidth = scaler.outputWidth;
    const NSUInteger outputHeight = scaler.outputHeight;
    MTLTextureUsage colorUsage = scaler.colorTextureUsage | MTLTextureUsageShaderRead;
    MTLTextureUsage depthUsage = scaler.depthTextureUsage | MTLTextureUsageShaderRead;
    MTLTextureUsage motionUsage = scaler.motionTextureUsage | MTLTextureUsageShaderRead;
    MTLTextureUsage outputUsage = scaler.outputTextureUsage | MTLTextureUsageShaderRead;
    TemporalTextures textures = {
        make_texture(device, MTLPixelFormatRGBA16Float, width, height, colorUsage, MTLStorageModeShared),
        make_texture(device, MTLPixelFormatDepth32Float, width, height, depthUsage, MTLStorageModeShared),
        make_texture(device, MTLPixelFormatRG16Float, width, height, motionUsage, MTLStorageModeShared),
        make_texture(device, MTLPixelFormatRGBA16Float, outputWidth, outputHeight, outputUsage, MTLStorageModePrivate),
        make_texture(device, MTLPixelFormatRGBA16Float, outputWidth, outputHeight, MTLTextureUsageShaderWrite, MTLStorageModeShared)
    };
    require((textures.color.usage & scaler.colorTextureUsage) == scaler.colorTextureUsage, "color usage contract");
    require((textures.depth.usage & scaler.depthTextureUsage) == scaler.depthTextureUsage, "depth usage contract");
    require((textures.motion.usage & scaler.motionTextureUsage) == scaler.motionTextureUsage, "motion usage contract");
    require((textures.output.usage & scaler.outputTextureUsage) == scaler.outputTextureUsage, "output usage contract");
    return textures;
}

static id<MTLFXTemporalScaler> make_scaler(id<MTLDevice> device, NSUInteger inputWidth,
                                           NSUInteger inputHeight, NSUInteger outputWidth,
                                           NSUInteger outputHeight)
{
    MTLFXTemporalScalerDescriptor* descriptor = [MTLFXTemporalScalerDescriptor new];
    require(descriptor != nil, "temporal descriptor allocation");
    descriptor.colorTextureFormat = MTLPixelFormatRGBA16Float;
    descriptor.depthTextureFormat = MTLPixelFormatDepth32Float;
    descriptor.motionTextureFormat = MTLPixelFormatRG16Float;
    descriptor.outputTextureFormat = MTLPixelFormatRGBA16Float;
    descriptor.inputWidth = inputWidth;
    descriptor.inputHeight = inputHeight;
    descriptor.outputWidth = outputWidth;
    descriptor.outputHeight = outputHeight;
    descriptor.autoExposureEnabled = NO;
    descriptor.requiresSynchronousInitialization = YES;
    SEL jitteredMotionSelector = NSSelectorFromString(@"isJitteredMotionVectorsEnabled");
    if ([descriptor respondsToSelector:jitteredMotionSelector]) {
        const BOOL enabled = ((BOOL(*)(id, SEL))objc_msgSend)(descriptor, jitteredMotionSelector);
        require(!enabled, "jittered motion-vector subtraction defaults off");
        std::printf("jittered_motion_vectors_descriptor=available default=%d\n", enabled ? 1 : 0);
    } else {
        std::printf("jittered_motion_vectors_descriptor=unavailable\n");
    }
    id<MTLFXTemporalScaler> scaler = [descriptor newTemporalScalerWithDevice:device];
    require(scaler != nil, "temporal scaler factory");
    require(scaler.colorTextureFormat == descriptor.colorTextureFormat &&
            scaler.depthTextureFormat == descriptor.depthTextureFormat &&
            scaler.motionTextureFormat == descriptor.motionTextureFormat &&
            scaler.outputTextureFormat == descriptor.outputTextureFormat &&
            scaler.inputWidth == inputWidth && scaler.inputHeight == inputHeight &&
            scaler.outputWidth == outputWidth && scaler.outputHeight == outputHeight,
            "temporal scaler descriptor contract");
    return scaler;
}

int main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        require(device != nil, "system Metal device");
        require([MTLFXTemporalScalerDescriptor supportsDevice:device], "device supports MetalFX temporal");
        std::printf("GPU=%s\n", device.name.UTF8String);

        const NSUInteger inputWidth = 96, inputHeight = 64, outputWidth = 144, outputHeight = 96;
        id<MTLCommandQueue> queue = [device newCommandQueue];
        require(queue != nil, "Metal command queue");
        id<MTLFXTemporalScaler> scaler = make_scaler(device, inputWidth, inputHeight, outputWidth, outputHeight);
        TemporalTextures textures = make_temporal_textures(device, scaler);
        std::printf("descriptor=%lux%lu->%lux%lu usages=color:%lu depth:%lu motion:%lu output:%lu\n",
                    inputWidth, inputHeight, outputWidth, outputHeight,
                    (unsigned long)scaler.colorTextureUsage, (unsigned long)scaler.depthTextureUsage,
                    (unsigned long)scaler.motionTextureUsage, (unsigned long)scaler.outputTextureUsage);

        std::vector<float> resetOutput = encode_and_read(queue, scaler, textures, 0, inputWidth, inputHeight, true);
        std::vector<float> continuousOutput = resetOutput;
        for (unsigned frame = 1; frame < 5; ++frame)
            continuousOutput = encode_and_read(queue, scaler, textures, frame, inputWidth, inputHeight, false);
        const double convergenceDifference = difference(resetOutput, continuousOutput);
        require(convergenceDifference > 0.000001, "temporal history changes output");
        std::printf("temporal_history_mean_abs_difference=%.9f\n", convergenceDifference);

        id<MTLFXTemporalScaler> motionScalerA = make_scaler(device, inputWidth, inputHeight, outputWidth, outputHeight);
        id<MTLFXTemporalScaler> motionScalerB = make_scaler(device, inputWidth, inputHeight, outputWidth, outputHeight);
        TemporalTextures motionTexturesA = make_temporal_textures(device, motionScalerA);
        TemporalTextures motionTexturesB = make_temporal_textures(device, motionScalerB);
        for (unsigned frame = 0; frame < 5; ++frame) {
            const bool isFirst = (frame == 0);
            (void)encode_and_read(queue, motionScalerA, motionTexturesA, frame, inputWidth, inputHeight, isFirst);
            (void)encode_and_read(queue, motionScalerB, motionTexturesB, frame, inputWidth, inputHeight, isFirst);
        }
        std::vector<float> baseMotion = encode_and_read(queue, motionScalerA, motionTexturesA, 5, inputWidth,
                                                        inputHeight, false);
        std::vector<float> alternateMotion = encode_and_read(queue, motionScalerB, motionTexturesB, 5, inputWidth * 2.0f,
                                                             inputHeight * 2.0f, false);
        const double motionDifference = difference(baseMotion, alternateMotion);
        require(motionDifference > 0.000001, "motion scale changes output");
        std::printf("motion_scale_mean_abs_difference=%.9f\n", motionDifference);

        std::vector<float> historyBeforeReset = encode_and_read(queue, scaler, textures, 6, inputWidth,
                                                                 inputHeight, false);
        std::vector<float> historyAfterReset = encode_and_read(queue, scaler, textures, 6, inputWidth,
                                                                inputHeight, true);
        const double resetDifference = difference(historyBeforeReset, historyAfterReset);
        require(resetDifference > 0.000001, "reset clears temporal history");
        std::printf("reset_history_mean_abs_difference=%.9f\n", resetDifference);

        id<MTLFXTemporalScaler> resized = make_scaler(device, inputWidth + 16, inputHeight + 8,
                                                       outputWidth + 24, outputHeight + 16);
        TemporalTextures resizedTextures = make_temporal_textures(device, resized);
        std::vector<float> resizedOutput = encode_and_read(queue, resized, resizedTextures, 0,
                                                           resized.inputWidth, resized.inputHeight, true);
        require(!resizedOutput.empty(), "resolution-change scaler output");
        std::printf("resolution_rebuild=ok output=%lux%lu\n", resized.outputWidth, resized.outputHeight);

        // Verify scale-aware RCAS strength selection policy.
        require(std::fabs(ufr_metalfx_temporal_sharpen_strength(0, -1.0f, 1.0f) - 0.50f) < 1e-5f,
                "RCAS auto native 100% strength");
        require(std::fabs(ufr_metalfx_temporal_sharpen_strength(0, -1.0f, 0.90f) - 0.60f) < 1e-5f,
                "RCAS auto extreme 90% strength");
        require(std::fabs(ufr_metalfx_temporal_sharpen_strength(0, -1.0f, 0.75f) - 0.75f) < 1e-5f,
                "RCAS auto ultra 75% strength");
        require(std::fabs(ufr_metalfx_temporal_sharpen_strength(0, -1.0f, 0.667f) - 0.85f) < 1e-5f,
                "RCAS auto quality 66.7% strength");
        require(ufr_metalfx_temporal_sharpen_strength(2, 0.8f, 0.75f) == 0.0f,
                "RCAS UI off overrides everything");
        require(std::fabs(ufr_metalfx_temporal_sharpen_strength(0, 0.55f, 0.75f) - 0.55f) < 1e-5f,
                "RCAS explicit config override");

        // Verify real GPU RCAS directly on MTLFXTemporalScaler output + MTLFence.
        auto mean_gradient = [](const std::vector<float>& rgba, NSUInteger w, NSUInteger h) {
            double acc = 0.0;
            size_t count = 0;
            for (NSUInteger y = 1; y + 1 < h; ++y) {
                for (NSUInteger x = 1; x + 1 < w; ++x) {
                    const size_t c = (y * w + x) * 4;
                    const size_t r = (y * w + (x + 1)) * 4;
                    const size_t d = ((y + 1) * w + x) * 4;
                    const double lC = 0.5 * rgba[c + 1] + 0.25 * (rgba[c] + rgba[c + 2]);
                    const double lR = 0.5 * rgba[r + 1] + 0.25 * (rgba[r] + rgba[r + 2]);
                    const double lD = 0.5 * rgba[d + 1] + 0.25 * (rgba[d] + rgba[d + 2]);
                    acc += std::fabs(lC - lR) + std::fabs(lC - lD);
                    ++count;
                }
            }
            return acc / static_cast<double>(count);
        };

        std::vector<float> unsharpened = encode_and_read(queue, scaler, textures, 7, inputWidth, inputHeight, false);
        id<MTLFence> fence = [device newFence];
        require(fence != nil, "RCAS test fence");
        scaler.fence = fence;
        fill_inputs(textures, 7, 0.015f, -0.011f);
        scaler.colorTexture = textures.color;
        scaler.depthTexture = textures.depth;
        scaler.motionTexture = textures.motion;
        scaler.outputTexture = textures.output;
        scaler.inputContentWidth = textures.color.width;
        scaler.inputContentHeight = textures.color.height;
        scaler.motionVectorScaleX = inputWidth;
        scaler.motionVectorScaleY = inputHeight;
        scaler.jitterOffsetX = halton(8, 2) - 0.5f;
        scaler.jitterOffsetY = halton(8, 3) - 0.5f;
        scaler.reset = NO;
        scaler.depthReversed = YES;
        id<MTLCommandBuffer> rcasCB = [queue commandBuffer];
        require(rcasCB != nil, "RCAS command buffer");
        [scaler encodeToCommandBuffer:rcasCB];
        std::string rcasError;
        require(ufr_metalfx_rcas_encode(rcasCB, textures.output, fence, outputWidth, outputHeight, 0.85f, &rcasError),
                "RCAS encode on real MetalFX Temporal output");
        id<MTLBlitCommandEncoder> rcasRead = [rcasCB blitCommandEncoder];
        [rcasRead waitForFence:fence];
        [rcasRead copyFromTexture:textures.output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(outputWidth, outputHeight, 1)
                        toTexture:textures.readback destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [rcasRead endEncoding];
        [rcasCB commit];
        [rcasCB waitUntilCompleted];
        require(rcasCB.status == MTLCommandBufferStatusCompleted && rcasCB.error == nil, "RCAS GPU completion");
        scaler.fence = nil;

        std::vector<__fp16> rcasHalf(outputWidth * outputHeight * 4);
        [textures.readback getBytes:rcasHalf.data() bytesPerRow:outputWidth * 4 * sizeof(__fp16)
                         fromRegion:MTLRegionMake2D(0, 0, outputWidth, outputHeight) mipmapLevel:0];
        std::vector<float> sharpened(rcasHalf.size());
        for (size_t i = 0; i < rcasHalf.size(); ++i) {
            sharpened[i] = half_to_float(rcasHalf[i]);
            require(std::isfinite(sharpened[i]) && sharpened[i] >= 0.0f, "finite non-negative RCAS output");
        }
        const double gradBefore = mean_gradient(unsharpened, outputWidth, outputHeight);
        const double gradAfter = mean_gradient(sharpened, outputWidth, outputHeight);
        require(gradAfter > gradBefore * 1.05, "RCAS increases real Temporal edge contrast");
        std::printf("rcas_edge_gradient before=%.6f after=%.6f ratio=%.3fx\n",
                    gradBefore, gradAfter, gradAfter / gradBefore);

        // Verify RG11B10Float (format 92, exact game format) HDR stability & Fail-Fast usage guard.
        id<MTLTexture> hdrTex = make_texture(device, MTLPixelFormatRG11B10Float, 32, 32,
                                             MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                             MTLStorageModeShared);
        // Pack constant 0.5 and one bright HDR spike into RGBA16F -> blit? Use RG11B10Float via compute?
        // Simpler: test RGBA16Float shared with flat 0.5 + HDR specular 20.0 spike + RG11B10Float execution.
        id<MTLTexture> hdr16 = make_texture(device, MTLPixelFormatRGBA16Float, 32, 32,
                                            MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                            MTLStorageModeShared);
        std::vector<__fp16> spike(32 * 32 * 4);
        for (size_t i = 0; i < 32 * 32; ++i) {
            const NSUInteger x = i % 32, y = i / 32;
            const float v = (x == 16 && y == 16) ? 20.0f : (x < 16 ? 0.5f : 0.2f);
            spike[i * 4 + 0] = static_cast<__fp16>(v);
            spike[i * 4 + 1] = static_cast<__fp16>(v);
            spike[i * 4 + 2] = static_cast<__fp16>(v);
            spike[i * 4 + 3] = static_cast<__fp16>(1.0f);
        }
        [hdr16 replaceRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0
                   withBytes:spike.data() bytesPerRow:32 * 4 * sizeof(__fp16)];
        id<MTLCommandBuffer> hdrCB = [queue commandBuffer];
        require(ufr_metalfx_rcas_encode(hdrCB, hdr16, nil, 32, 32, 0.72f, &rcasError), "RCAS HDR16 encode");
        require(ufr_metalfx_rcas_encode(hdrCB, hdrTex, nil, 32, 32, 0.72f, &rcasError), "RCAS RG11B10Float encode");
        [hdrCB commit];
        [hdrCB waitUntilCompleted];
        require(hdrCB.status == MTLCommandBufferStatusCompleted && hdrCB.error == nil, "RCAS HDR GPU completion");
        std::vector<__fp16> hdrOut(32 * 32 * 4);
        [hdr16 getBytes:hdrOut.data() bytesPerRow:32 * 4 * sizeof(__fp16)
             fromRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0];
        // Flat pixel at (4,4) must stay 0.5 (DC preserved).
        const float flatVal = half_to_float(hdrOut[(4 * 32 + 4) * 4]);
        require(std::fabs(flatVal - 0.5f) < 0.002f, "RCAS flat region DC preservation");
        // Specular peak at (16,16) must stay bounded and finite; neighbor at (15,16) must stay >= 0.
        const float peakVal = half_to_float(hdrOut[(16 * 32 + 16) * 4]);
        const float neighborVal = half_to_float(hdrOut[(16 * 32 + 15) * 4]);
        require(std::isfinite(peakVal) && peakVal >= 15.0f && peakVal < 40.0f, "RCAS HDR specular bounded");
        require(std::isfinite(neighborVal) && neighborVal >= 0.0f, "RCAS HDR neighbor non-negative");
        std::printf("rcas_hdr_check flat=%.4f peak=%.2f neighbor=%.4f rg11b10=ok\n",
                    flatVal, peakVal, neighborVal);

        // Fail-Fast: reject read-only texture without ShaderWrite usage.
        id<MTLTexture> readOnlyTex = make_texture(device, MTLPixelFormatRG11B10Float, 32, 32,
                                                  MTLTextureUsageShaderRead, MTLStorageModePrivate);
        id<MTLCommandBuffer> roCB = [queue commandBuffer];
        std::string roErr;
        require(!ufr_metalfx_rcas_encode(roCB, readOnlyTex, nil, 32, 32, 0.72f, &roErr) &&
                roErr == "missing-shader-read-write-usage",
                "RCAS rejects texture missing ShaderWrite usage");

        // Verify zero-copy redirected RCAS path (no blit encoder) with MTLFence.
        id<MTLFence> zcFence = [device newFence];
        require(zcFence != nil, "zero-copy RCAS fence");
        id<MTLTexture> zcScratch = nil;
        NSUInteger zcW = 0, zcH = 0;
        std::string zcErr;
        require(ufr_metalfx_rcas_prepare_redirect_source(textures.output, outputWidth, outputHeight,
                                                         scaler.outputTextureUsage, &zcScratch, &zcW, &zcH, &zcErr) &&
                zcScratch != nil && zcW == outputWidth && zcH == outputHeight,
                "zero-copy RCAS redirect scratch allocation");
        scaler.fence = zcFence;
        fill_inputs(textures, 7, 0.015f, -0.011f);
        scaler.colorTexture = textures.color;
        scaler.depthTexture = textures.depth;
        scaler.motionTexture = textures.motion;
        scaler.outputTexture = zcScratch;
        scaler.inputContentWidth = textures.color.width;
        scaler.inputContentHeight = textures.color.height;
        scaler.motionVectorScaleX = inputWidth;
        scaler.motionVectorScaleY = inputHeight;
        scaler.jitterOffsetX = halton(8, 2) - 0.5f;
        scaler.jitterOffsetY = halton(8, 3) - 0.5f;
        scaler.reset = NO;
        scaler.depthReversed = YES;
        id<MTLCommandBuffer> zcCB = [queue commandBuffer];
        require(zcCB != nil, "zero-copy command buffer");
        [scaler encodeToCommandBuffer:zcCB];
        scaler.outputTexture = textures.output;
        require(ufr_metalfx_rcas_encode_direct(zcCB, zcScratch, textures.output, zcFence,
                                               zcW, zcH, 0.85f, &zcErr),
                "zero-copy RCAS direct compute encode");
        id<MTLBlitCommandEncoder> zcRead = [zcCB blitCommandEncoder];
        [zcRead waitForFence:zcFence];
        [zcRead copyFromTexture:textures.output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                     sourceSize:MTLSizeMake(outputWidth, outputHeight, 1)
                      toTexture:textures.readback destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [zcRead endEncoding];
        [zcCB commit];
        [zcCB waitUntilCompleted];
        require(zcCB.status == MTLCommandBufferStatusCompleted && zcCB.error == nil,
                "zero-copy RCAS GPU completion");
        scaler.fence = nil;

        std::vector<__fp16> zcHalf(outputWidth * outputHeight * 4);
        [textures.readback getBytes:zcHalf.data() bytesPerRow:outputWidth * 4 * sizeof(__fp16)
                         fromRegion:MTLRegionMake2D(0, 0, outputWidth, outputHeight) mipmapLevel:0];
        std::vector<float> zcSharpened(zcHalf.size());
        for (size_t i = 0; i < zcHalf.size(); ++i) {
            zcSharpened[i] = half_to_float(zcHalf[i]);
            require(std::isfinite(zcSharpened[i]) && zcSharpened[i] >= 0.0f, "finite zero-copy RCAS output");
        }
        const double zcGrad = mean_gradient(zcSharpened, outputWidth, outputHeight);
        require(zcGrad > gradBefore * 1.05, "zero-copy RCAS increases edge contrast");
        std::printf("rcas_zero_copy_edge_gradient=%.6f ratio=%.3fx\n", zcGrad, zcGrad / gradBefore);

        // Verify exact game formats (RG11B10Float / Depth32Float_Stencil8 / RG16Float / RG11B10Float)
        // with autoExposureEnabled = YES on the real Apple Silicon MetalFX driver.
        MTLFXTemporalScalerDescriptor* gameDesc = [MTLFXTemporalScalerDescriptor new];
        gameDesc.colorTextureFormat = MTLPixelFormatRG11B10Float;
        gameDesc.depthTextureFormat = MTLPixelFormatDepth32Float_Stencil8;
        gameDesc.motionTextureFormat = MTLPixelFormatRG16Float;
        gameDesc.outputTextureFormat = MTLPixelFormatRG11B10Float;
        gameDesc.inputWidth = inputWidth;
        gameDesc.inputHeight = inputHeight;
        gameDesc.outputWidth = outputWidth;
        gameDesc.outputHeight = outputHeight;
        gameDesc.autoExposureEnabled = YES;
        gameDesc.requiresSynchronousInitialization = YES;
        id<MTLFXTemporalScaler> gameScaler = [gameDesc newTemporalScalerWithDevice:device];
        require(gameScaler != nil, "RG11B10Float + Depth32Float_Stencil8 + autoExposureEnabled scaler");
        require(gameDesc.isAutoExposureEnabled, "autoExposureEnabled descriptor readback");
        id<MTLTexture> gameColor = make_texture(device, MTLPixelFormatRG11B10Float, inputWidth, inputHeight,
                                                gameScaler.colorTextureUsage, MTLStorageModePrivate);
        id<MTLTexture> gameDepth = make_texture(device, MTLPixelFormatDepth32Float_Stencil8, inputWidth, inputHeight,
                                                gameScaler.depthTextureUsage, MTLStorageModePrivate);
        id<MTLTexture> gameMotion = make_texture(device, MTLPixelFormatRG16Float, inputWidth, inputHeight,
                                                 gameScaler.motionTextureUsage, MTLStorageModePrivate);
        id<MTLTexture> gameOut = make_texture(device, MTLPixelFormatRG11B10Float, outputWidth, outputHeight,
                                              gameScaler.outputTextureUsage | MTLTextureUsageShaderWrite,
                                              MTLStorageModePrivate);
        id<MTLTexture> gameScratch = nil;
        NSUInteger gW = 0, gH = 0;
        require(ufr_metalfx_rcas_prepare_redirect_source(gameOut, outputWidth, outputHeight,
                                                         gameScaler.outputTextureUsage, &gameScratch, &gW, &gH, &zcErr),
                "RG11B10Float zero-copy scratch prepare");
        gameScaler.colorTexture = gameColor;
        gameScaler.depthTexture = gameDepth;
        gameScaler.motionTexture = gameMotion;
        gameScaler.outputTexture = gameScratch;
        gameScaler.inputContentWidth = inputWidth;
        gameScaler.inputContentHeight = inputHeight;
        gameScaler.motionVectorScaleX = inputWidth;
        gameScaler.motionVectorScaleY = inputHeight;
        gameScaler.jitterOffsetX = 0.0f;
        gameScaler.jitterOffsetY = 0.0f;
        gameScaler.reset = YES;
        gameScaler.depthReversed = YES;
        id<MTLCommandBuffer> gameCB = [queue commandBuffer];
        [gameScaler encodeToCommandBuffer:gameCB];
        gameScaler.outputTexture = gameOut;
        require(ufr_metalfx_rcas_encode_direct(gameCB, gameScratch, gameOut, nil, gW, gH, 0.85f, &zcErr),
                "RG11B10Float zero-copy RCAS encode");
        [gameCB commit];
        [gameCB waitUntilCompleted];
        require(gameCB.status == MTLCommandBufferStatusCompleted && gameCB.error == nil,
                "RG11B10Float autoExposure + zero-copy RCAS GPU completion");
        std::printf("game_format_auto_exposure_zero_copy=ok\n");

        // Verify constant 1x1 R16Float exposureTexture with autoExposureEnabled = NO on exact game formats.
        {
            MTLFXTemporalScalerDescriptor* constExpDesc = [MTLFXTemporalScalerDescriptor new];
            constExpDesc.colorTextureFormat = MTLPixelFormatRG11B10Float;
            constExpDesc.depthTextureFormat = MTLPixelFormatDepth32Float_Stencil8;
            constExpDesc.motionTextureFormat = MTLPixelFormatRG16Float;
            constExpDesc.outputTextureFormat = MTLPixelFormatRG11B10Float;
            constExpDesc.inputWidth = inputWidth;
            constExpDesc.inputHeight = inputHeight;
            constExpDesc.outputWidth = outputWidth;
            constExpDesc.outputHeight = outputHeight;
            constExpDesc.autoExposureEnabled = NO;
            constExpDesc.requiresSynchronousInitialization = YES;
            id<MTLFXTemporalScaler> constExpScaler = [constExpDesc newTemporalScalerWithDevice:device];
            require(constExpScaler != nil && !constExpDesc.isAutoExposureEnabled,
                    "constant exposureTexture scaler with autoExposureEnabled=NO");
            id<MTLTexture> expTex = make_texture(device, MTLPixelFormatR16Float, 1, 1,
                                                 MTLTextureUsageShaderRead, MTLStorageModeShared);
            const __fp16 expVal = static_cast<__fp16>(1.25f);
            [expTex replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0
                        withBytes:&expVal bytesPerRow:sizeof(__fp16)];
            constExpScaler.colorTexture = gameColor;
            constExpScaler.depthTexture = gameDepth;
            constExpScaler.motionTexture = gameMotion;
            constExpScaler.outputTexture = gameOut;
            constExpScaler.exposureTexture = expTex;
            constExpScaler.inputContentWidth = inputWidth;
            constExpScaler.inputContentHeight = inputHeight;
            constExpScaler.motionVectorScaleX = inputWidth;
            constExpScaler.motionVectorScaleY = inputHeight;
            constExpScaler.jitterOffsetX = halton(1, 2) - 0.5f;
            constExpScaler.jitterOffsetY = halton(1, 3) - 0.5f;
            constExpScaler.reset = YES;
            constExpScaler.depthReversed = YES;
            id<MTLCommandBuffer> ceCB = [queue commandBuffer];
            [constExpScaler encodeToCommandBuffer:ceCB];
            [ceCB commit];
            [ceCB waitUntilCompleted];
            require(ceCB.status == MTLCommandBufferStatusCompleted && ceCB.error == nil,
                    "constant 1x1 R16Float exposureTexture GPU completion");
            std::printf("constant_exposure_texture_r16f=ok\n");
        }

        // Verify fused chroma saturation (strength=0 preserves HDR peak verbatim, neutral grey invariant,
        // colored HDR chroma spread increases without negative channels).
        {
            id<MTLTexture> satSrc = make_texture(device, MTLPixelFormatRGBA16Float, 16, 16,
                                                 MTLTextureUsageShaderRead, MTLStorageModeShared);
            id<MTLTexture> satDst = make_texture(device, MTLPixelFormatRGBA16Float, 16, 16,
                                                 MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                                 MTLStorageModeShared);
            std::vector<__fp16> satIn(16 * 16 * 4);
            for (size_t i = 0; i < 16 * 16; ++i) {
                const NSUInteger x = i % 16, y = i / 16;
                float r = 0.5f, g = 0.5f, b = 0.5f; // neutral grey
                if (x == 4 && y == 4) { r = 0.8f; g = 0.4f; b = 0.2f; } // warm color
                if (x == 8 && y == 8) { r = 20.0f; g = 20.0f; b = 20.0f; } // neutral HDR peak
                satIn[i * 4 + 0] = static_cast<__fp16>(r);
                satIn[i * 4 + 1] = static_cast<__fp16>(g);
                satIn[i * 4 + 2] = static_cast<__fp16>(b);
                satIn[i * 4 + 3] = static_cast<__fp16>(1.0f);
            }
            [satSrc replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0
                        withBytes:satIn.data() bytesPerRow:16 * 4 * sizeof(__fp16)];
            id<MTLCommandBuffer> satCB = [queue commandBuffer];
            require(ufr_metalfx_rcas_encode_direct(satCB, satSrc, satDst, nil, 16, 16, 0.0f, &zcErr, 1.15f),
                    "saturation-only zero-copy compute encode");
            [satCB commit];
            [satCB waitUntilCompleted];
            require(satCB.status == MTLCommandBufferStatusCompleted && satCB.error == nil,
                    "saturation-only GPU completion");
            std::vector<__fp16> satOut(16 * 16 * 4);
            [satDst getBytes:satOut.data() bytesPerRow:16 * 4 * sizeof(__fp16)
                  fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
            const size_t greyIdx = (2 * 16 + 2) * 4;
            const float gr = half_to_float(satOut[greyIdx + 0]);
            const float gg = half_to_float(satOut[greyIdx + 1]);
            const float gb = half_to_float(satOut[greyIdx + 2]);
            require(std::fabs(gr - 0.5f) < 0.002f && std::fabs(gg - 0.5f) < 0.002f && std::fabs(gb - 0.5f) < 0.002f,
                    "saturation preserves neutral grey");
            const size_t colIdx = (4 * 16 + 4) * 4;
            const float cr = half_to_float(satOut[colIdx + 0]);
            const float cg = half_to_float(satOut[colIdx + 1]);
            const float cb = half_to_float(satOut[colIdx + 2]);
            require(cr > 0.83f && cb >= 0.0f && cb < 0.18f && (cr - cb) > 0.65f,
                    "saturation expands colored HDR chroma spread cleanly");
            const size_t peakIdx = (8 * 16 + 8) * 4;
            const float pr = half_to_float(satOut[peakIdx + 0]);
            require(std::fabs(pr - 20.0f) < 0.1f,
                    "saturation-only fast path preserves HDR peak verbatim");
            std::printf("rcas_saturation_check grey=%.4f color=(%.3f,%.3f,%.3f) peak=%.2f\n",
                        gr, cr, cg, cb, pr);
        }

        // Measure 3628x2278 RG11B10Float RCAS GPU time (zero-copy direct vs blit+compute) on real GPU.
        const NSUInteger benchW = 3628, benchH = 2278;
        id<MTLTexture> benchSrc = make_texture(device, MTLPixelFormatRG11B10Float, benchW, benchH,
                                               MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                               MTLStorageModePrivate);
        id<MTLTexture> benchDst = make_texture(device, MTLPixelFormatRG11B10Float, benchW, benchH,
                                               MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                               MTLStorageModePrivate);
        // Warmup
        {
            id<MTLCommandBuffer> wcb = [queue commandBuffer];
            require(ufr_metalfx_rcas_encode_direct(wcb, benchSrc, benchDst, nil, benchW, benchH, 0.85f, &zcErr),
                    "bench warmup direct");
            [wcb commit];
            [wcb waitUntilCompleted];
        }
        double directMsTotal = 0.0, blitMsTotal = 0.0;
        const int benchIters = 10;
        for (int i = 0; i < benchIters; ++i) {
            id<MTLCommandBuffer> cb1 = [queue commandBuffer];
            require(ufr_metalfx_rcas_encode_direct(cb1, benchSrc, benchDst, nil, benchW, benchH, 0.85f, &zcErr),
                    "bench direct");
            [cb1 commit];
            [cb1 waitUntilCompleted];
            directMsTotal += (cb1.GPUEndTime - cb1.GPUStartTime) * 1000.0;

            id<MTLCommandBuffer> cb2 = [queue commandBuffer];
            require(ufr_metalfx_rcas_encode(cb2, benchDst, nil, benchW, benchH, 0.85f, &zcErr),
                    "bench blit+compute");
            [cb2 commit];
            [cb2 waitUntilCompleted];
            blitMsTotal += (cb2.GPUEndTime - cb2.GPUStartTime) * 1000.0;
        }
        std::printf("rcas_2278p_gpu_ms direct_zero_copy=%.3f blit_plus_compute=%.3f\n",
                    directMsTotal / benchIters, blitMsTotal / benchIters);

        // Verify Temporal pixel-displacement probe math (UF11/UF10 decode,
        // current-to-previous SAD matcher with known (+4, -2) shift, and 16-phase jitter period detection).
        {
            require(std::fabs(ufr_uf11_to_float(15u << 6) - 1.0f) < 1e-6f &&
                    std::fabs(ufr_uf10_to_float(15u << 5) - 1.0f) < 1e-6f,
                    "UF11/UF10 1.0 decode");
            const uint32_t packedWhite = (15u << 6) | ((15u << 6) << 11) | ((15u << 5) << 22);
            require(std::fabs(ufr_rg11b10_log_luma(packedWhite) - 1.0f) < 1e-5f,
                    "RG11B10Float log2(1 + luma) for white");

            constexpr int S = 64;
            std::vector<float> prev(S * S, 0.0f), cur(S * S, 0.0f);
            auto pattern = [](int x, int y) {
                const float fx = std::sin(static_cast<float>(x) * 0.37f) * std::cos(static_cast<float>(y) * 0.29f);
                const float gx = ((x / 5 + y / 7) & 1) ? 0.6f : 0.1f;
                return 1.0f + 0.4f * fx + gx;
            };
            // Ground truth: pixel at cur(x, y) came from prev(x + 4, y - 2),
            // so MetalFX current-to-previous vector must be (+4, -2).
            for (int y = 0; y < S; ++y) {
                for (int x = 0; x < S; ++x) {
                    prev[y * S + x] = pattern(x, y);
                    cur[y * S + x] = pattern(x + 4, y - 2);
                }
            }
            int dx = 0, dy = 0;
            double bestSad = 0.0, zeroSad = 0.0;
            require(ufr_temporal_probe_match_displacement(prev.data(), cur.data(), S, 12,
                                                          dx, dy, bestSad, zeroSad) &&
                    dx == 4 && dy == -2 && bestSad < 1e-5 && zeroSad > 0.1,
                    "pixel-displacement matcher recovers exact current-to-previous (+4, -2)");

            std::vector<std::pair<float, float>> j16;
            for (int i = 0; i < 32; ++i)
                j16.emplace_back(halton((i % 16) + 1, 2) - 0.5f, halton((i % 16) + 1, 3) - 0.5f);
            require(ufr_temporal_probe_detect_jitter_period(j16) == 16,
                    "jitter period detector identifies exact 16-phase Halton sequence");

            // Sub-pixel Gauss-Newton Lucas-Kanade recovery for static jitter shifts:
            // cur(x, y) = smooth(x + 0.375, y - 0.278) => prev - cur = (+0.375, -0.278).
            auto smoothPattern = [](double x, double y) {
                return static_cast<float>(1.0 + 0.45 * std::sin(x * 0.42 + 0.3) * std::cos(y * 0.37 - 0.2) +
                                          0.25 * std::cos(x * 0.23 - y * 0.31));
            };
            std::vector<float> spPrev(S * S, 0.0f), spCur(S * S, 0.0f);
            for (int y = 0; y < S; ++y) {
                for (int x = 0; x < S; ++x) {
                    spPrev[y * S + x] = smoothPattern(x, y);
                    spCur[y * S + x] = smoothPattern(x + 0.375, y - 0.278);
                }
            }
            double sx = 0.0, sy = 0.0, resRatio = 1.0, minEig = 0.0;
            require(ufr_temporal_probe_subpixel_shift(spPrev.data(), spCur.data(), S, 12,
                                                      sx, sy, resRatio, minEig) &&
                    std::fabs(sx - 0.375) < 0.02 && std::fabs(sy - (-0.278)) < 0.02 &&
                    resRatio < 0.05 && minEig > 1e-4,
                    "sub-pixel LK estimator recovers (+0.375, -0.278) jitter shift");

            // Verify linear-fit verdicts for correct-sign, INVERTED-SIGN, unjittered-mv, jittered-mv.
            std::vector<double> dJ = {0.5, -0.625, 0.5, -0.25, 0.5, -0.8125, 0.4375, -0.25};
            std::vector<double> negDJ, posDJ, zeroMV(dJ.size(), 0.001);
            for (double v : dJ) { negDJ.push_back(-v); posDJ.push_back(v); }
            const auto fitCorrect = ufr_temporal_probe_linear_fit(dJ, negDJ);
            const auto fitInverted = ufr_temporal_probe_linear_fit(dJ, posDJ);
            const auto fitUnjittered = ufr_temporal_probe_linear_fit(dJ, zeroMV);
            require(std::strcmp(ufr_temporal_probe_jitter_verdict(fitCorrect), "correct-sign") == 0 &&
                    std::strcmp(ufr_temporal_probe_jitter_verdict(fitInverted), "INVERTED-SIGN") == 0 &&
                    std::strcmp(ufr_temporal_probe_static_mv_verdict(fitUnjittered, fitUnjittered), "unjittered-mv") == 0 &&
                    std::strcmp(ufr_temporal_probe_static_mv_verdict(fitCorrect, fitUnjittered), "jittered-mv-detected") == 0,
                    "linear-fit jitter and static MV verdicts");
            double gradVal = 0.0, lumaVal = 0.0;
            ufr_temporal_probe_grad_energy(spPrev.data(), S, 12, gradVal, lumaVal);
            require(gradVal > 0.05 && lumaVal > 0.5, "gradient energy metric non-zero on textured patch");
            std::printf("temporal_probe_math_check dx=%d dy=%d subpx=(%.4f,%.4f) res=%.4f grad=%.4f period=16\n",
                        dx, dy, sx, sy, resRatio, gradVal);
        }

        // Real Apple Silicon verification of MTLFXTemporalScaler jitterOffsetX/Y sign convention:
        // When render shifts world features by (+jx, +jy) in pixel coordinates, scaler jitterOffset=(+jx, +jy)
        // must converge with strictly lower MAE than (-jx, +jy), (+jx, -jy), and (-jx, -jy).
        {
            auto evalJitterSign = [&](float sX, float sY) -> double {
                const NSUInteger jInW = 96, jInH = 96, jOutW = 192, jOutH = 192;
                id<MTLFXTemporalScaler> jScaler = make_scaler(device, jInW, jInH, jOutW, jOutH);
                TemporalTextures jTex = make_temporal_textures(device, jScaler);
                std::vector<float> dBuf(jInW * jInH, 0.5f);
                std::vector<__fp16> mBuf(jInW * jInH * 2, static_cast<__fp16>(0.0f));
                [jTex.depth replaceRegion:MTLRegionMake2D(0, 0, jInW, jInH) mipmapLevel:0
                                withBytes:dBuf.data() bytesPerRow:jInW * sizeof(float)];
                [jTex.motion replaceRegion:MTLRegionMake2D(0, 0, jInW, jInH) mipmapLevel:0
                                 withBytes:mBuf.data() bytesPerRow:jInW * 2 * sizeof(__fp16)];
                auto pattern = [](float px, float py) {
                    const float a = std::sinf(px * 2.7f) > 0.0f ? 0.8f : 0.1f;
                    const float b = std::sinf(py * 2.7f) > 0.0f ? 0.8f : 0.1f;
                    return 0.5f * (a + b);
                };
                std::vector<__fp16> cBuf(jInW * jInH * 4);
                for (unsigned f = 0; f < 12; ++f) {
                    const float jx = halton((f % 16) + 1, 2) - 0.5f;
                    const float jy = halton((f % 16) + 1, 3) - 0.5f;
                    for (NSUInteger y = 0; y < jInH; ++y) {
                        for (NSUInteger x = 0; x < jInW; ++x) {
                            const float v = pattern(float(x) + 0.5f - jx, float(y) + 0.5f - jy);
                            const size_t i = (y * jInW + x) * 4;
                            cBuf[i+0] = static_cast<__fp16>(v);
                            cBuf[i+1] = static_cast<__fp16>(v);
                            cBuf[i+2] = static_cast<__fp16>(v);
                            cBuf[i+3] = static_cast<__fp16>(1.0f);
                        }
                    }
                    [jTex.color replaceRegion:MTLRegionMake2D(0, 0, jInW, jInH) mipmapLevel:0
                                    withBytes:cBuf.data() bytesPerRow:jInW * 4 * sizeof(__fp16)];
                    jScaler.colorTexture = jTex.color;
                    jScaler.depthTexture = jTex.depth;
                    jScaler.motionTexture = jTex.motion;
                    jScaler.outputTexture = jTex.output;
                    jScaler.inputContentWidth = jInW;
                    jScaler.inputContentHeight = jInH;
                    jScaler.motionVectorScaleX = float(jInW);
                    jScaler.motionVectorScaleY = float(jInH);
                    jScaler.jitterOffsetX = sX * jx;
                    jScaler.jitterOffsetY = sY * jy;
                    jScaler.reset = (f == 0);
                    jScaler.depthReversed = YES;
                    id<MTLCommandBuffer> cb = [queue commandBuffer];
                    [jScaler encodeToCommandBuffer:cb];
                    if (f == 11) {
                        id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
                        [b copyFromTexture:jTex.output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                                sourceSize:MTLSizeMake(jOutW, jOutH, 1)
                                 toTexture:jTex.readback destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
                        [b endEncoding];
                    }
                    [cb commit];
                    [cb waitUntilCompleted];
                    require(cb.status == MTLCommandBufferStatusCompleted && cb.error == nil, "jitter sign GPU run");
                }
                std::vector<__fp16> outH(jOutW * jOutH * 4);
                [jTex.readback getBytes:outH.data() bytesPerRow:jOutW * 4 * sizeof(__fp16)
                             fromRegion:MTLRegionMake2D(0, 0, jOutW, jOutH) mipmapLevel:0];
                double mae = 0.0;
                size_t cnt = 0;
                for (NSUInteger y = 16; y + 16 < jOutH; ++y) {
                    for (NSUInteger x = 16; x + 16 < jOutW; ++x) {
                        const float gt = pattern((float(x) + 0.5f) * float(jInW) / float(jOutW),
                                                 (float(y) + 0.5f) * float(jInH) / float(jOutH));
                        mae += std::fabs(half_to_float(outH[(y * jOutW + x) * 4]) - gt);
                        ++cnt;
                    }
                }
                return mae / static_cast<double>(cnt);
            };
            const double maePP = evalJitterSign(+1.0f, +1.0f);
            const double maeNP = evalJitterSign(-1.0f, +1.0f);
            const double maePN = evalJitterSign(+1.0f, -1.0f);
            const double maeNN = evalJitterSign(-1.0f, -1.0f);
            require(maePP < maeNP * 0.90 && maePP < maePN * 0.90 && maePP < maeNN * 0.85,
                    "Apple MetalFX Temporal jitterOffset (+1,+1) strictly outperforms flipped X/Y signs");
            std::printf("jitter_sign_silicon_mae pp=%.5f np=%.5f pn=%.5f nn=%.5f\n",
                        maePP, maeNP, maePN, maeNN);
        }

        // Verify C++ OnePassDeferred Temporal Graft primitives on real Apple GPU:
        // 1) RGB10A2Unorm -> RG16Float MV unpack compute shader exact math
        // 2) Viewport/Scissor scaling (2722x1708 -> 3024x1898) and HGCamera jitter mapping
        // 3) Post-tonemap SDR RGBA8Unorm RCAS sharpening (isHDR = 0)
        {
            const MTLViewport vp = UFRCPPTemporalGraft::ScaleViewportRect(
                MTLViewport{0.0, 0.0, 2722.0, 1708.0, 0.0, 1.0}, 2722, 1708, 3024, 1898);
            require(std::fabs(vp.width - 3024.0) < 0.01 && std::fabs(vp.height - 1898.0) < 0.01,
                    "graft viewport scaling 2722x1708 -> 3024x1898");
            const MTLScissorRect sc = UFRCPPTemporalGraft::ScaleScissorRect(
                MTLScissorRect{0, 0, 2722, 1708}, 2722, 1708, 3024, 1898);
            require(sc.x == 0 && sc.y == 0 && sc.width == 3024 && sc.height == 1898,
                    "graft scissor scaling 2722x1708 -> 3024x1898");
            const simd_float2 j1 = UFRCPPTemporalGraft::ResolveCameraJitter(0.25f, -0.33f, 1);
            require(std::fabs(j1.x - (-0.25f)) < 1e-5f && std::fabs(j1.y - 0.33f) < 1e-5f,
                    "graft default jitterSign=1 negates both raw HGCamera axes");

            NSError* err = nil;
            id<MTLLibrary> mvLib = [device newLibraryWithSource:
                [NSString stringWithUTF8String:UFRCPPTemporalGraft::MVUnpackMSLSource()]
                                                        options:nil error:&err];
            id<MTLFunction> mvFn = mvLib ? [mvLib newFunctionWithName:@"ufr_cpp_temporal_mv_unpack"] : nil;
            id<MTLComputePipelineState> mvPSO = mvFn ? [device newComputePipelineStateWithFunction:mvFn error:&err] : nil;
            require(mvPSO != nil, "compile ufr_cpp_temporal_mv_unpack PSO");

            id<MTLTexture> packedMV = make_texture(device, MTLPixelFormatRGB10A2Unorm, 16, 16,
                                                   MTLTextureUsageShaderRead, MTLStorageModeShared);
            id<MTLTexture> decodedMV = make_texture(device, MTLPixelFormatRG16Float, 16, 16,
                                                    MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                                    MTLStorageModeShared);
            auto pack10 = [](float v) -> uint32_t {
                return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 1023.0f)) & 0x3FFu;
            };
            std::vector<uint32_t> pData(16 * 16, pack10(0.5f) | (pack10(0.5f) << 10));
            // Pixel (1,0): r=0.75 (s=+0.5), g=0.25 (s=-0.5)
            pData[1] = pack10(0.75f) | (pack10(0.25f) << 10);
            [packedMV replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0
                          withBytes:pData.data() bytesPerRow:16 * 4];
            simd_float2 pxScale = UFRCPPTemporalGraft::ResolveMVDecodeScale(200, 100, 0, 1.0f);
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            id<MTLComputeCommandEncoder> comp = [cb computeCommandEncoder];
            [comp setComputePipelineState:mvPSO];
            [comp setTexture:packedMV atIndex:0];
            [comp setTexture:decodedMV atIndex:1];
            [comp setBytes:&pxScale length:sizeof(pxScale) atIndex:0];
            [comp dispatchThreads:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [comp endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            require(cb.status == MTLCommandBufferStatusCompleted && cb.error == nil, "MV unpack GPU completion");
            std::vector<__fp16> dOut(16 * 16 * 2);
            [decodedMV getBytes:dOut.data() bytesPerRow:16 * 4 fromRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0];
            const float mv0x = half_to_float(dOut[0]), mv0y = half_to_float(dOut[1]);
            const float mv1x = half_to_float(dOut[2]), mv1y = half_to_float(dOut[3]);
            // pixel (0,0): s=0 -> (0,0); pixel (1,0): s=(+0.5,-0.5) -> 2*s*|s|*(-100,-50) = (-50, +25)
            require(std::fabs(mv0x) < 0.25f && std::fabs(mv0y) < 0.25f &&
                    std::fabs(mv1x - (-50.0f)) < 0.75f && std::fabs(mv1y - 25.0f) < 0.75f,
                    "RGB10A2 -> RG16Float unpack matches exact pixel displacement");

            // Post-tonemap SDR RGBA8Unorm RCAS verification (isHDR = 0)
            id<MTLTexture> sdrSrc = make_texture(device, MTLPixelFormatRGBA8Unorm, 32, 32,
                                                 MTLTextureUsageShaderRead, MTLStorageModeShared);
            id<MTLTexture> sdrDst = make_texture(device, MTLPixelFormatRGBA8Unorm, 32, 32,
                                                 MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
                                                 MTLStorageModeShared);
            std::vector<uint8_t> sdrIn(32 * 32 * 4, 255);
            for (int y = 0; y < 32; ++y) {
                for (int x = 0; x < 32; ++x) {
                    const uint8_t v = (x < 15) ? 80 : (x == 15 ? 128 : 180);
                    const size_t i = (y * 32 + x) * 4;
                    sdrIn[i] = sdrIn[i + 1] = sdrIn[i + 2] = v;
                }
            }
            [sdrSrc replaceRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0
                        withBytes:sdrIn.data() bytesPerRow:32 * 4];
            id<MTLCommandBuffer> rcb = [queue commandBuffer];
            std::string sdrErr;
            require(ufr_metalfx_rcas_encode_direct(rcb, sdrSrc, sdrDst, nil, 32, 32, 0.75f, &sdrErr, 1.0f),
                    "post-tonemap SDR RGBA8Unorm RCAS encode");
            [rcb commit];
            [rcb waitUntilCompleted];
            require(rcb.status == MTLCommandBufferStatusCompleted && rcb.error == nil, "SDR RCAS GPU completion");
            std::vector<uint8_t> sdrOut(32 * 32 * 4);
            [sdrDst getBytes:sdrOut.data() bytesPerRow:32 * 4 fromRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0];
            // Edge contrast across x=14..16 must increase while flat x=4 stays 80.
            const int flatOut = sdrOut[(16 * 32 + 4) * 4];
            const int edgeLeft = sdrOut[(16 * 32 + 14) * 4];
            const int edgeRight = sdrOut[(16 * 32 + 16) * 4];
            require(std::abs(flatOut - 80) <= 1 && (edgeRight - edgeLeft) > (180 - 80),
                    "post-tonemap SDR RCAS boosts edge contrast while preserving flat DC");

            // Fragment RCAS (lossless-compressible RenderTarget | ShaderRead, no ShaderWrite)
            // must be pixel-identical to Compute RCAS on SDR RGBA8Unorm.
            id<MTLTexture> sdrFragDst = make_texture(device, MTLPixelFormatRGBA8Unorm, 32, 32,
                                                     MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget,
                                                     MTLStorageModeShared);
            id<MTLCommandBuffer> fcb = [queue commandBuffer];
            std::string fragErr;
            require(ufr_metalfx_rcas_encode_fragment(fcb, sdrSrc, sdrFragDst, 32, 32, 0.75f, &fragErr, 1.0f),
                    "post-tonemap SDR RGBA8Unorm fragment RCAS encode");
            [fcb commit];
            [fcb waitUntilCompleted];
            require(fcb.status == MTLCommandBufferStatusCompleted && fcb.error == nil, "SDR fragment RCAS GPU completion");
            std::vector<uint8_t> sdrFragOut(32 * 32 * 4);
            [sdrFragDst getBytes:sdrFragOut.data() bytesPerRow:32 * 4 fromRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0];
            int fragMaxDiff = 0;
            for (size_t i = 0; i < sdrOut.size(); ++i) {
                fragMaxDiff = std::max(fragMaxDiff, std::abs(int(sdrOut[i]) - int(sdrFragOut[i])));
            }
            require(fragMaxDiff == 0, "fragment RCAS output is bit-for-bit identical to compute RCAS");

            // Sub-pixel Halton TAA projection jitter cleanup (for FG SameProjection continuity):
            // small jitter (|z.x|, |z.y| <= 0.005) is cleared; genuine off-center projections survive.
            simd_float4x4 jittered = matrix_identity_float4x4;
            jittered.columns[2].x = 0.00037f;
            jittered.columns[2].y = -0.00058f;
            jittered.columns[2].z = 0.0001f;
            jittered.columns[2].w = -1.0f;
            UFRCPPTemporalGraft::ClearSubpixelProjectionJitter(jittered);
            require(jittered.columns[2].x == 0.0f && jittered.columns[2].y == 0.0f &&
                    jittered.columns[2].z == 0.0001f && jittered.columns[2].w == -1.0f,
                    "ClearSubpixelProjectionJitter zeros sub-pixel Halton jitter without touching depth/w");
            simd_float4x4 offCenter = matrix_identity_float4x4;
            offCenter.columns[2].x = 0.08f;
            offCenter.columns[2].y = -0.0004f;
            UFRCPPTemporalGraft::ClearSubpixelProjectionJitter(offCenter);
            require(std::fabs(offCenter.columns[2].x - 0.08f) < 1e-6f &&
                    std::fabs(offCenter.columns[2].y - (-0.0004f)) < 1e-6f,
                    "ClearSubpixelProjectionJitter preserves large genuine off-center projection");

            std::printf("cpp_temporal_graft_gpu_check mv1=(%.2f,%.2f) sdrFlat=%d sdrEdgeDelta=%d->%d\n",
                        mv1x, mv1y, flatOut, 100, edgeRight - edgeLeft);
        }

        std::puts("PASS: real MetalFX Temporal descriptor, usage, multi-frame history, motion scale, reversed-Z depth, jitter, readback, resize, autoExposure, and zero-copy HDR RCAS sharpening fixture");
    }
    return 0;
}
