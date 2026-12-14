// Opt-in bounded diagnostic probe for MetalFX Temporal rendering correctness.
// Default OFF (zero runtime cost). When enabled via UFR_METALFX_TEMPORAL_PROBE=1,
// records 32 consecutive frames of jitter/MV/CB identity and captures 64x64
// center crops of RG11B10Float color + RG16Float motion + pre/post-RCAS output
// textures to mathematically verify:
//   1. Static-scene sub-pixel displacement vs deltaJitter (proves Jitter X/Y sign & unit)
//   2. Static-scene raw MV vs deltaJitter (proves whether MV contains Jitter)
//   3. Independent horizontal (X) and vertical (Y) camera motion MV sign & scale
//   4. Input vs pre-RCAS vs post-RCAS gradient sharpness & mean log-luma
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

static inline float ufr_uf11_to_float(uint32_t bits)
{
    const uint32_t exp = (bits >> 6) & 0x1Fu;
    const uint32_t mant = bits & 0x3Fu;
    if (exp == 0) return std::ldexp(static_cast<float>(mant), -20);
    if (exp == 31) return mant == 0 ? INFINITY : NAN;
    return std::ldexp(1.0f + static_cast<float>(mant) / 64.0f, static_cast<int>(exp) - 15);
}

static inline float ufr_uf10_to_float(uint32_t bits)
{
    const uint32_t exp = (bits >> 5) & 0x1Fu;
    const uint32_t mant = bits & 0x1Fu;
    if (exp == 0) return std::ldexp(static_cast<float>(mant), -19);
    if (exp == 31) return mant == 0 ? INFINITY : NAN;
    return std::ldexp(1.0f + static_cast<float>(mant) / 32.0f, static_cast<int>(exp) - 15);
}

static inline float ufr_rg11b10_log_luma(uint32_t packed)
{
    const float r = ufr_uf11_to_float(packed & 0x7FFu);
    const float g = ufr_uf11_to_float((packed >> 11) & 0x7FFu);
    const float b = ufr_uf10_to_float((packed >> 22) & 0x3FFu);
    if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) return 0.0f;
    const float y = std::max(0.0f, 0.2126f * r + 0.7152f * g + 0.0722f * b);
    return std::log2f(1.0f + y);
}

static inline double ufr_temporal_probe_bilinear(const float* img, int size, double x, double y)
{
    const double cx = std::clamp(x, 0.0, static_cast<double>(size - 1));
    const double cy = std::clamp(y, 0.0, static_cast<double>(size - 1));
    const int x0 = std::min(static_cast<int>(std::floor(cx)), size - 2);
    const int y0 = std::min(static_cast<int>(std::floor(cy)), size - 2);
    const double fx = cx - static_cast<double>(x0);
    const double fy = cy - static_cast<double>(y0);
    const float* r0 = img + y0 * size;
    const float* r1 = img + (y0 + 1) * size;
    const double v0 = static_cast<double>(r0[x0]) * (1.0 - fx) + static_cast<double>(r0[x0 + 1]) * fx;
    const double v1 = static_cast<double>(r1[x0]) * (1.0 - fx) + static_cast<double>(r1[x0 + 1]) * fx;
    return v0 * (1.0 - fy) + v1 * fy;
}

// Finds integer (dx, dy) = (prevX - curX, prevY - curY) in [-maxShift, +maxShift]
// minimizing SAD between cur[y][x] and prev[y + dy][x + dx] on [maxShift, size - maxShift).
static inline bool ufr_temporal_probe_match_displacement(const float* prevLuma,
                                                         const float* curLuma,
                                                         int size,
                                                         int maxShift,
                                                         int& outDx,
                                                         int& outDy,
                                                         double& outBestSad,
                                                         double& outZeroSad)
{
    outDx = 0;
    outDy = 0;
    outBestSad = 0.0;
    outZeroSad = 0.0;
    if (!prevLuma || !curLuma || size < maxShift * 2 + 8) return false;
    const int x0 = maxShift, x1 = size - maxShift;
    const int y0 = maxShift, y1 = size - maxShift;
    const int count = (x1 - x0) * (y1 - y0);
    double best = 1e30;
    int bestDx = 0, bestDy = 0;
    double zero = 0.0;
    for (int dy = -maxShift; dy <= maxShift; ++dy) {
        for (int dx = -maxShift; dx <= maxShift; ++dx) {
            double sad = 0.0;
            for (int y = y0; y < y1; ++y) {
                const float* curRow = curLuma + y * size;
                const float* prevRow = prevLuma + (y + dy) * size + dx;
                for (int x = x0; x < x1; ++x)
                    sad += std::fabs(static_cast<double>(curRow[x]) - static_cast<double>(prevRow[x]));
            }
            const double meanSad = sad / static_cast<double>(count);
            if (dx == 0 && dy == 0) zero = meanSad;
            if (meanSad < best) {
                best = meanSad;
                bestDx = dx;
                bestDy = dy;
            }
        }
    }
    outDx = bestDx;
    outDy = bestDy;
    outBestSad = best;
    outZeroSad = zero;
    return true;
}

// Estimates sub-pixel shift (sx, sy) = (prevX - curX, prevY - curY) minimizing
// sum (prev(x + sx, y + sy) - cur(x, y))^2 via 6-iteration Gauss-Newton Lucas-Kanade.
// For Apple MetalFX Temporal (silicon-verified on M4 Pro):
//   correct jitterOffset sign => prev - cur = -(jitter[cur] - jitter[prev]) (slope = -1.0)
//   inverted jitterOffset sign => prev - cur = +(jitter[cur] - jitter[prev]) (slope = +1.0)
static inline bool ufr_temporal_probe_subpixel_shift(const float* prevLuma,
                                                     const float* curLuma,
                                                     int size,
                                                     int margin,
                                                     double& outSx,
                                                     double& outSy,
                                                     double& outResidualRatio,
                                                     double& outMinEig)
{
    outSx = 0.0;
    outSy = 0.0;
    outResidualRatio = 1.0;
    outMinEig = 0.0;
    if (!prevLuma || !curLuma || margin < 4 || size < margin * 2 + 8) return false;
    const int x0 = margin, x1 = size - margin;
    const int y0 = margin, y1 = size - margin;
    const int count = (x1 - x0) * (y1 - y0);

    double initMse = 0.0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double d = static_cast<double>(prevLuma[y * size + x]) -
                             static_cast<double>(curLuma[y * size + x]);
            initMse += d * d;
        }
    }
    initMse /= static_cast<double>(count);

    double sx = 0.0, sy = 0.0;
    double lastMinEig = 0.0;
    for (int iter = 0; iter < 6; ++iter) {
        double sxx = 0.0, syy = 0.0, sxy = 0.0, sxt = 0.0, syt = 0.0;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const double px = static_cast<double>(x) + sx;
                const double py = static_cast<double>(y) + sy;
                const double pVal = ufr_temporal_probe_bilinear(prevLuma, size, px, py);
                const double ix = 0.5 * (ufr_temporal_probe_bilinear(prevLuma, size, px + 1.0, py) -
                                         ufr_temporal_probe_bilinear(prevLuma, size, px - 1.0, py));
                const double iy = 0.5 * (ufr_temporal_probe_bilinear(prevLuma, size, px, py + 1.0) -
                                         ufr_temporal_probe_bilinear(prevLuma, size, px, py - 1.0));
                const double r = pVal - static_cast<double>(curLuma[y * size + x]);
                sxx += ix * ix;
                syy += iy * iy;
                sxy += ix * iy;
                sxt += ix * r;
                syt += iy * r;
            }
        }
        const double trace = (sxx + syy) / static_cast<double>(count);
        const double diff = (sxx - syy) / static_cast<double>(count);
        const double off = sxy / static_cast<double>(count);
        lastMinEig = 0.5 * (trace - std::sqrt(diff * diff + 4.0 * off * off));
        const double det = sxx * syy - sxy * sxy;
        if (lastMinEig < 1e-6 || std::fabs(det) < 1e-12) return false;
        const double stepX = -(syy * sxt - sxy * syt) / det;
        const double stepY = -(-sxy * sxt + sxx * syt) / det;
        sx = std::clamp(sx + stepX, -1.5, 1.5);
        sy = std::clamp(sy + stepY, -1.5, 1.5);
        if (std::fabs(stepX) < 1e-4 && std::fabs(stepY) < 1e-4) break;
    }

    double finalMse = 0.0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double d = ufr_temporal_probe_bilinear(prevLuma, size,
                                                         static_cast<double>(x) + sx,
                                                         static_cast<double>(y) + sy) -
                             static_cast<double>(curLuma[y * size + x]);
            finalMse += d * d;
        }
    }
    finalMse /= static_cast<double>(count);
    outSx = sx;
    outSy = sy;
    outMinEig = lastMinEig;
    outResidualRatio = initMse > 1e-10 ? (finalMse / initMse) : 1.0;
    return true;
}

static inline void ufr_temporal_probe_grad_energy(const float* img,
                                                  int size,
                                                  int margin,
                                                  double& outMeanGrad,
                                                  double& outMeanLuma)
{
    outMeanGrad = 0.0;
    outMeanLuma = 0.0;
    if (!img || size < margin * 2 + 4) return;
    const int x0 = margin, x1 = size - margin - 1;
    const int y0 = margin, y1 = size - margin - 1;
    double gradAcc = 0.0, lumaAcc = 0.0;
    int n = 0;
    for (int y = y0; y < y1; ++y) {
        const float* row = img + y * size;
        const float* nextRow = img + (y + 1) * size;
        for (int x = x0; x < x1; ++x) {
            const double c = static_cast<double>(row[x]);
            gradAcc += std::fabs(c - static_cast<double>(row[x + 1])) +
                       std::fabs(c - static_cast<double>(nextRow[x]));
            lumaAcc += c;
            ++n;
        }
    }
    if (n > 0) {
        outMeanGrad = gradAcc / static_cast<double>(n);
        outMeanLuma = lumaAcc / static_cast<double>(n);
    }
}

struct UFRTemporalProbeLinearFit {
    bool valid = false;
    double slope = 0.0;
    double corr = 0.0;
    double meanAbsY = 0.0;
    double maxAbsY = 0.0;
};

static inline UFRTemporalProbeLinearFit ufr_temporal_probe_linear_fit(const std::vector<double>& xs,
                                                                      const std::vector<double>& ys)
{
    UFRTemporalProbeLinearFit out{};
    const size_t n = std::min(xs.size(), ys.size());
    if (n < 4) return out;
    double mx = 0.0, my = 0.0;
    for (size_t i = 0; i < n; ++i) {
        mx += xs[i];
        my += ys[i];
        const double ay = std::fabs(ys[i]);
        out.meanAbsY += ay;
        if (ay > out.maxAbsY) out.maxAbsY = ay;
    }
    mx /= static_cast<double>(n);
    my /= static_cast<double>(n);
    out.meanAbsY /= static_cast<double>(n);

    double vx = 0.0, vy = 0.0, cov = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double dx = xs[i] - mx;
        const double dy = ys[i] - my;
        vx += dx * dx;
        vy += dy * dy;
        cov += dx * dy;
    }
    if (vx < 1e-9) return out;
    out.valid = true;
    out.slope = cov / vx;
    out.corr = (vy > 1e-12) ? (cov / std::sqrt(vx * vy)) : 0.0;
    return out;
}

static inline const char* ufr_temporal_probe_jitter_verdict(const UFRTemporalProbeLinearFit& fit)
{
    if (!fit.valid) return "insufficient-samples";
    if (fit.maxAbsY < 0.04) return "no-subpixel-shift-detected";
    if (fit.corr <= -0.55 && fit.slope <= -0.45 && fit.slope >= -1.8) return "correct-sign";
    if (fit.corr >= 0.55 && fit.slope >= 0.45 && fit.slope <= 1.8) return "INVERTED-SIGN";
    return "inconclusive";
}

static inline const char* ufr_temporal_probe_static_mv_verdict(const UFRTemporalProbeLinearFit& fitX,
                                                               const UFRTemporalProbeLinearFit& fitY)
{
    if (!fitX.valid && !fitY.valid) return "insufficient-samples";
    if (fitX.maxAbsY < 0.05 && fitY.maxAbsY < 0.05) return "unjittered-mv";
    const bool corrJitter = (std::fabs(fitX.corr) >= 0.60 && fitX.maxAbsY >= 0.12) ||
                            (std::fabs(fitY.corr) >= 0.60 && fitY.maxAbsY >= 0.12);
    if (corrJitter) return "jittered-mv-detected";
    return "inconclusive";
}

static inline int ufr_temporal_probe_detect_jitter_period(const std::vector<std::pair<float, float>>& samples)
{
    const size_t n = samples.size();
    for (size_t p = 2; p <= n / 2; ++p) {
        bool match = true;
        for (size_t i = p; i < n; ++i) {
            if (std::fabs(samples[i].first - samples[i - p].first) > 1e-4f ||
                std::fabs(samples[i].second - samples[i - p].second) > 1e-4f) {
                match = false;
                break;
            }
        }
        if (match) return static_cast<int>(p);
    }
    return 0;
}

#if !defined(UFR_METALFX_TEMPORAL_PROBE_MATH_ONLY)

struct UFRMetalFXTemporalProbeFrameRecord {
    uint64_t frame = 0;
    float rawJitterX = 0.0f, rawJitterY = 0.0f;
    float jitterX = 0.0f, jitterY = 0.0f;
    float mvScaleX = 0.0f, mvScaleY = 0.0f;
    bool reset = false;
    uintptr_t colorPtr = 0, depthPtr = 0, mvPtr = 0, cbPtr = 0;
};

struct UFRMetalFXTemporalStaticSample {
    uint64_t prevFrame = 0;
    uint64_t curFrame = 0;
    double dJx = 0.0, dJy = 0.0;
    double subpixelX = 0.0, subpixelY = 0.0;
    double rawMVX = 0.0, rawMVY = 0.0;
    double scaledMVX = 0.0, scaledMVY = 0.0;
    double residualRatio = 1.0;
    double minEig = 0.0;
};

struct UFRMetalFXTemporalProbeState {
    static constexpr NSUInteger kCropSize = 64;
    static constexpr int kMaxShift = 12;
    static constexpr size_t kMaxJitterSamples = 32;
    static constexpr size_t kTargetStaticSamples = 20;
    static constexpr unsigned kMaxCaptureAttempts = 300;

    std::mutex mutex;
    bool done = false;
    bool inFlight = false;
    bool sharpnessInFlight = false;
    bool sharpnessDone = false;
    unsigned captureAttempts = 0;
    int jitterSignOverride = 0;
    int motionSignOverride = 0;
    float motionScaleOverride = 1.0f;
    float mipBiasOffset = 0.0f;
    bool jitteredMVEnabled = false;
    NSUInteger inputWidth = 0, inputHeight = 0;
    NSUInteger outputWidth = 0, outputHeight = 0;

    std::vector<UFRMetalFXTemporalProbeFrameRecord> frames;
    std::vector<UFRMetalFXTemporalStaticSample> staticSamples;
    std::vector<float> prevLuma;
    uint64_t prevFrame = 0;
    float prevJitterX = 0.0f, prevJitterY = 0.0f;
    bool prevReset = true;
    double lastColorInputGrad = 0.0;
    double lastColorInputMeanLuma = 0.0;

    __strong NSDictionary* motionCheckX = nil;
    __strong NSDictionary* motionCheckY = nil;
    __strong NSDictionary* sharpnessCheck = nil;

    __strong id<MTLDevice> device = nil;
    __strong id<MTLBuffer> colorReadback = nil;
    __strong id<MTLBuffer> motionReadback = nil;
    __strong id<MTLBuffer> preRcasReadback = nil;
    __strong id<MTLBuffer> postRcasReadback = nil;
};

static inline UFRMetalFXTemporalProbeState& ufr_metalfx_temporal_probe_state(void)
{
    static UFRMetalFXTemporalProbeState* const state = new UFRMetalFXTemporalProbeState();
    return *state;
}

static inline NSDictionary* ufr_metalfx_temporal_probe_fit_dict(const UFRTemporalProbeLinearFit& fit,
                                                                const char* verdict)
{
    return @{
        @"valid": @(fit.valid),
        @"slope": @(fit.slope),
        @"corr": @(fit.corr),
        @"meanAbs": @(fit.meanAbsY),
        @"maxAbs": @(fit.maxAbsY),
        @"verdict": verdict ? [NSString stringWithUTF8String:verdict] : @"",
    };
}

static inline void ufr_metalfx_temporal_probe_flush_locked(UFRMetalFXTemporalProbeState& st)
{
    std::vector<std::pair<float, float>> jitters;
    jitters.reserve(st.frames.size());
    NSMutableArray* rows = [NSMutableArray arrayWithCapacity:st.frames.size()];
    for (const auto& r : st.frames) {
        jitters.emplace_back(r.jitterX, r.jitterY);
        [rows addObject:@{
            @"frame": @(r.frame),
            @"rawJitterX": @(r.rawJitterX),
            @"rawJitterY": @(r.rawJitterY),
            @"jitterX": @(r.jitterX),
            @"jitterY": @(r.jitterY),
            @"mvScaleX": @(r.mvScaleX),
            @"mvScaleY": @(r.mvScaleY),
            @"reset": @(r.reset),
            @"colorPtr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)r.colorPtr],
            @"depthPtr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)r.depthPtr],
            @"mvPtr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)r.mvPtr],
            @"cbPtr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)r.cbPtr],
        }];
    }
    const int detectedPeriod = ufr_temporal_probe_detect_jitter_period(jitters);

    std::vector<double> dJx, dJy, subX, subY, mvX, mvY;
    NSMutableArray* staticRows = [NSMutableArray arrayWithCapacity:st.staticSamples.size()];
    for (const auto& s : st.staticSamples) {
        dJx.push_back(s.dJx);
        dJy.push_back(s.dJy);
        subX.push_back(s.subpixelX);
        subY.push_back(s.subpixelY);
        mvX.push_back(s.scaledMVX);
        mvY.push_back(s.scaledMVY);
        [staticRows addObject:@{
            @"prevFrame": @(s.prevFrame),
            @"curFrame": @(s.curFrame),
            @"deltaJitter": @[@(s.dJx), @(s.dJy)],
            @"subpixelPrevMinusCur": @[@(s.subpixelX), @(s.subpixelY)],
            @"rawMeanMV": @[@(s.rawMVX), @(s.rawMVY)],
            @"scaledMV_pixels": @[@(s.scaledMVX), @(s.scaledMVY)],
            @"residualRatio": @(s.residualRatio),
            @"minEig": @(s.minEig),
        }];
    }
    const auto fitJitterX = ufr_temporal_probe_linear_fit(dJx, subX);
    const auto fitJitterY = ufr_temporal_probe_linear_fit(dJy, subY);
    const auto fitMVX = ufr_temporal_probe_linear_fit(dJx, mvX);
    const auto fitMVY = ufr_temporal_probe_linear_fit(dJy, mvY);
    const char* jVerdictX = ufr_temporal_probe_jitter_verdict(fitJitterX);
    const char* jVerdictY = ufr_temporal_probe_jitter_verdict(fitJitterY);
    const char* mvVerdict = ufr_temporal_probe_static_mv_verdict(fitMVX, fitMVY);

    NSDictionary* staticCheck = @{
        @"sampleCount": @(st.staticSamples.size()),
        @"siliconConvention": @"prevMinusCur = -deltaJitter (slope -1.0 = correct-sign, +1.0 = INVERTED-SIGN)",
        @"jitterFitX": ufr_metalfx_temporal_probe_fit_dict(fitJitterX, jVerdictX),
        @"jitterFitY": ufr_metalfx_temporal_probe_fit_dict(fitJitterY, jVerdictY),
        @"staticMVFitX": ufr_metalfx_temporal_probe_fit_dict(fitMVX, mvVerdict),
        @"staticMVFitY": ufr_metalfx_temporal_probe_fit_dict(fitMVY, mvVerdict),
        @"staticMVVerdict": [NSString stringWithUTF8String:mvVerdict],
        @"samples": staticRows,
    };

    NSDictionary* report = @{
        @"schema": @"ufr-metalfx-temporal-probe-v2",
        @"pid": @(getpid()),
        @"inputSize": @[@(st.inputWidth), @(st.inputHeight)],
        @"outputSize": @[@(st.outputWidth), @(st.outputHeight)],
        @"config": @{
            @"jitterSignOverride": @(st.jitterSignOverride),
            @"motionSignOverride": @(st.motionSignOverride),
            @"motionScaleOverride": @(st.motionScaleOverride),
            @"mipBiasOffset": @(st.mipBiasOffset),
            @"jitteredMVEnabled": @(st.jitteredMVEnabled),
        },
        @"captureAttempts": @(st.captureAttempts),
        @"jitterSampleCount": @(st.frames.size()),
        @"detectedJitterPeriod": @(detectedPeriod),
        @"frames": rows,
        @"staticJitterAndMVCheck": staticCheck,
        @"motionCheckX": st.motionCheckX ?: (id)[NSNull null],
        @"motionCheckY": st.motionCheckY ?: (id)[NSNull null],
        @"sharpnessCheck": st.sharpnessCheck ?: (id)[NSNull null],
    };
    NSError* err = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:report
                                                   options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                     error:&err];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-metalfx-temporal-probe.json"];
    (void)[data writeToFile:path options:NSDataWritingAtomic error:&err];
}

static inline void ufr_metalfx_temporal_probe_on_encode(id scaler,
                                                        id commandBuffer,
                                                        uint64_t encodeCount,
                                                        float mvScaleX,
                                                        float mvScaleY,
                                                        float rawJitterX,
                                                        float rawJitterY,
                                                        float jitterX,
                                                        float jitterY,
                                                        bool reset,
                                                        int jitterSignOverride,
                                                        int motionSignOverride,
                                                        float motionScaleOverride,
                                                        float mipBiasOffset,
                                                        bool jitteredMVEnabled)
{
    if (!scaler || !commandBuffer) return;
    auto& state = ufr_metalfx_temporal_probe_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.done) return;

    state.jitterSignOverride = jitterSignOverride;
    state.motionSignOverride = motionSignOverride;
    state.motionScaleOverride = motionScaleOverride;
    state.mipBiasOffset = mipBiasOffset;
    state.jitteredMVEnabled = jitteredMVEnabled;

    id<MTLTexture> colorTex = ufr_metalfx_obj(scaler, "colorTexture");
    id<MTLTexture> depthTex = ufr_metalfx_obj(scaler, "depthTexture");
    id<MTLTexture> mvTex = ufr_metalfx_obj(scaler, "motionTexture");
    if (colorTex) {
        state.inputWidth = colorTex.width;
        state.inputHeight = colorTex.height;
    }
    const NSUInteger outW = ufr_metalfx_uint(scaler, "outputWidth");
    const NSUInteger outH = ufr_metalfx_uint(scaler, "outputHeight");
    if (outW > 0 && outH > 0) {
        state.outputWidth = outW;
        state.outputHeight = outH;
    }

    if (state.frames.size() < UFRMetalFXTemporalProbeState::kMaxJitterSamples) {
        UFRMetalFXTemporalProbeFrameRecord rec{};
        rec.frame = encodeCount;
        rec.rawJitterX = rawJitterX;
        rec.rawJitterY = rawJitterY;
        rec.jitterX = jitterX;
        rec.jitterY = jitterY;
        rec.mvScaleX = mvScaleX;
        rec.mvScaleY = mvScaleY;
        rec.reset = reset;
        rec.colorPtr = reinterpret_cast<uintptr_t>((__bridge void*)colorTex);
        rec.depthPtr = reinterpret_cast<uintptr_t>((__bridge void*)depthTex);
        rec.mvPtr = reinterpret_cast<uintptr_t>((__bridge void*)mvTex);
        rec.cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)commandBuffer);
        state.frames.push_back(rec);
    }

    if (state.inFlight || !colorTex || !mvTex) return;
    if (colorTex.pixelFormat != MTLPixelFormatRG11B10Float ||
        mvTex.pixelFormat != MTLPixelFormatRG16Float) return;
    constexpr NSUInteger N = UFRMetalFXTemporalProbeState::kCropSize;
    if (colorTex.width < N || colorTex.height < N ||
        mvTex.width < N || mvTex.height < N) return;

    if (encodeCount < 10) return;
    if (state.captureAttempts >= UFRMetalFXTemporalProbeState::kMaxCaptureAttempts) {
        state.done = true;
        ufr_metalfx_temporal_probe_flush_locked(state);
        return;
    }

    id<MTLDevice> dev = colorTex.device;
    if (!dev) return;
    if (state.device != dev) {
        state.device = dev;
        state.colorReadback = nil;
        state.motionReadback = nil;
        state.preRcasReadback = nil;
        state.postRcasReadback = nil;
        state.prevLuma.clear();
    }
    const NSUInteger bytesPerRow = N * 4;
    const NSUInteger totalBytes = bytesPerRow * N;
    if (!state.colorReadback) {
        UFRProbeScope internal;
        state.colorReadback = [dev newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
        state.motionReadback = [dev newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
        if (!state.colorReadback || !state.motionReadback) {
            state.done = true;
            return;
        }
    }

    const NSUInteger colorOx = (colorTex.width - N) / 2;
    const NSUInteger colorOy = (colorTex.height - N) / 2;
    const NSUInteger mvOx = (mvTex.width - N) / 2;
    const NSUInteger mvOy = (mvTex.height - N) / 2;

    id<MTLCommandBuffer> cb = (id<MTLCommandBuffer>)commandBuffer;
    {
        UFRProbeScope internal;
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        if (!blit) return;
        blit.label = @"UFR temporal v2 MV/color center crop readback";
        [blit copyFromTexture:colorTex
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(colorOx, colorOy, 0)
                   sourceSize:MTLSizeMake(N, N, 1)
                     toBuffer:state.colorReadback
            destinationOffset:0
       destinationBytesPerRow:bytesPerRow
     destinationBytesPerImage:totalBytes];
        [blit copyFromTexture:mvTex
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(mvOx, mvOy, 0)
                   sourceSize:MTLSizeMake(N, N, 1)
                     toBuffer:state.motionReadback
            destinationOffset:0
       destinationBytesPerRow:bytesPerRow
     destinationBytesPerImage:totalBytes];
        [blit endEncoding];
    }

    state.inFlight = true;
    ++state.captureAttempts;
    id<MTLBuffer> colorBuf = state.colorReadback;
    id<MTLBuffer> motionBuf = state.motionReadback;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> doneCB) {
        auto& st = ufr_metalfx_temporal_probe_state();
        std::lock_guard<std::mutex> cbLock(st.mutex);
        st.inFlight = false;
        if (st.done || doneCB.status != MTLCommandBufferStatusCompleted || doneCB.error) return;

        const uint32_t* packedColor = static_cast<const uint32_t*>(colorBuf.contents);
        const __fp16* rawMV = static_cast<const __fp16*>(motionBuf.contents);
        std::vector<float> curLuma(N * N);
        for (NSUInteger i = 0; i < N * N; ++i) curLuma[i] = ufr_rg11b10_log_luma(packedColor[i]);

        const int m0 = UFRMetalFXTemporalProbeState::kMaxShift;
        const int m1 = static_cast<int>(N) - m0;
        ufr_temporal_probe_grad_energy(curLuma.data(), static_cast<int>(N), m0,
                                       st.lastColorInputGrad, st.lastColorInputMeanLuma);

        double sumRawX = 0.0, sumRawY = 0.0;
        int validMV = 0;
        for (int y = m0; y < m1; ++y) {
            for (int x = m0; x < m1; ++x) {
                const size_t idx = static_cast<size_t>(y * N + x) * 2;
                const float mx = static_cast<float>(rawMV[idx + 0]);
                const float my = static_cast<float>(rawMV[idx + 1]);
                if (std::isfinite(mx) && std::isfinite(my)) {
                    sumRawX += mx;
                    sumRawY += my;
                    ++validMV;
                }
            }
        }
        const double meanRawX = validMV > 0 ? sumRawX / validMV : 0.0;
        const double meanRawY = validMV > 0 ? sumRawY / validMV : 0.0;
        const double scaledPxX = meanRawX * static_cast<double>(mvScaleX);
        const double scaledPxY = meanRawY * static_cast<double>(mvScaleY);

        bool shouldFlush = false;
        if (!st.prevLuma.empty() && encodeCount == st.prevFrame + 1 && !reset && !st.prevReset) {
            int dx = 0, dy = 0;
            double bestSad = 0.0, zeroSad = 0.0;
            ufr_temporal_probe_match_displacement(st.prevLuma.data(), curLuma.data(),
                                                  static_cast<int>(N), m0,
                                                  dx, dy, bestSad, zeroSad);

            // Bucket 1: Static-scene sub-pixel jitter & static MV jitter verification.
            if (dx == 0 && dy == 0 &&
                st.staticSamples.size() < UFRMetalFXTemporalProbeState::kTargetStaticSamples) {
                double sx = 0.0, sy = 0.0, resRatio = 1.0, minEig = 0.0;
                const double dJx = static_cast<double>(jitterX) - static_cast<double>(st.prevJitterX);
                const double dJy = static_cast<double>(jitterY) - static_cast<double>(st.prevJitterY);
                if (ufr_temporal_probe_subpixel_shift(st.prevLuma.data(), curLuma.data(),
                                                      static_cast<int>(N), m0,
                                                      sx, sy, resRatio, minEig) &&
                    std::fabs(sx) <= 1.2 && std::fabs(sy) <= 1.2 &&
                    (std::fabs(dJx) > 1e-3 || std::fabs(dJy) > 1e-3)) {
                    UFRMetalFXTemporalStaticSample s{};
                    s.prevFrame = st.prevFrame;
                    s.curFrame = encodeCount;
                    s.dJx = dJx;
                    s.dJy = dJy;
                    s.subpixelX = sx;
                    s.subpixelY = sy;
                    s.rawMVX = meanRawX;
                    s.rawMVY = meanRawY;
                    s.scaledMVX = scaledPxX;
                    s.scaledMVY = scaledPxY;
                    s.residualRatio = resRatio;
                    s.minEig = minEig;
                    st.staticSamples.push_back(s);
                    if (st.staticSamples.size() == 8 ||
                        st.staticSamples.size() == UFRMetalFXTemporalProbeState::kTargetStaticSamples) {
                        shouldFlush = true;
                        ULog("[MTLFX-PROBE] static sample #%zu cur=%llu dJ=(%.4f,%.4f) subpx=(%.4f,%.4f) scaledMV=(%.4f,%.4f) res=%.3f",
                             st.staticSamples.size(), (unsigned long long)encodeCount,
                             dJx, dJy, sx, sy, scaledPxX, scaledPxY, resRatio);
                    }
                }
            }

            // Bucket 2: Clear horizontal camera motion (|dx| >= 2).
            const bool goodMatch = zeroSad > 0.005 && bestSad < zeroSad * 0.85;
            if (!st.motionCheckX && goodMatch && std::abs(dx) >= 2) {
                st.motionCheckX = @{
                    @"status": @"motion-matched-x",
                    @"prevFrame": @(st.prevFrame),
                    @"curFrame": @(encodeCount),
                    @"rawMeanMV": @[@(meanRawX), @(meanRawY)],
                    @"mvScaleApplied": @[@(mvScaleX), @(mvScaleY)],
                    @"scaledMV_pixels": @[@(scaledPxX), @(scaledPxY)],
                    @"measuredPrevMinusCur_pixels": @[@(dx), @(dy)],
                    @"bestSAD": @(bestSad),
                    @"zeroSAD": @(zeroSad),
                    @"ratioScaledOverMeasuredX": @(scaledPxX / static_cast<double>(dx)),
                };
                shouldFlush = true;
                ULog("[MTLFX-PROBE] MV-X cur=%llu raw=(%.5f,%.5f) scaled=(%.2f,%.2f) measured=(%d,%d) sad=%.4f/%.4f",
                     (unsigned long long)encodeCount, meanRawX, meanRawY, scaledPxX, scaledPxY, dx, dy, bestSad, zeroSad);
            }

            // Bucket 3: Clear vertical camera motion (|dy| >= 2).
            if (!st.motionCheckY && goodMatch && std::abs(dy) >= 2) {
                st.motionCheckY = @{
                    @"status": @"motion-matched-y",
                    @"prevFrame": @(st.prevFrame),
                    @"curFrame": @(encodeCount),
                    @"rawMeanMV": @[@(meanRawX), @(meanRawY)],
                    @"mvScaleApplied": @[@(mvScaleX), @(mvScaleY)],
                    @"scaledMV_pixels": @[@(scaledPxX), @(scaledPxY)],
                    @"measuredPrevMinusCur_pixels": @[@(dx), @(dy)],
                    @"bestSAD": @(bestSad),
                    @"zeroSAD": @(zeroSad),
                    @"ratioScaledOverMeasuredY": @(scaledPxY / static_cast<double>(dy)),
                };
                shouldFlush = true;
                ULog("[MTLFX-PROBE] MV-Y cur=%llu raw=(%.5f,%.5f) scaled=(%.2f,%.2f) measured=(%d,%d) sad=%.4f/%.4f",
                     (unsigned long long)encodeCount, meanRawX, meanRawY, scaledPxX, scaledPxY, dx, dy, bestSad, zeroSad);
            }
        }

        const bool allReady = (st.frames.size() >= UFRMetalFXTemporalProbeState::kMaxJitterSamples) &&
                              (st.staticSamples.size() >= UFRMetalFXTemporalProbeState::kTargetStaticSamples) &&
                              (st.motionCheckX != nil) && (st.motionCheckY != nil) && st.sharpnessDone;
        if (allReady || st.captureAttempts >= UFRMetalFXTemporalProbeState::kMaxCaptureAttempts) {
            st.done = true;
            shouldFlush = true;
        }
        if (shouldFlush) ufr_metalfx_temporal_probe_flush_locked(st);

        st.prevLuma = std::move(curLuma);
        st.prevFrame = encodeCount;
        st.prevJitterX = jitterX;
        st.prevJitterY = jitterY;
        st.prevReset = reset;
    }];
}

// Captures one converged static frame of pre-RCAS and post-RCAS output center crops
// right after MetalFX Temporal + RCAS encode so input/pre-RCAS/post-RCAS sharpness
// can be compared objectively across MipBias and JitterSign experiments.
static inline void ufr_metalfx_temporal_probe_capture_sharpness(id commandBuffer,
                                                                id<MTLTexture> preRcasTex,
                                                                id<MTLTexture> postRcasTex,
                                                                id<MTLFence> fence,
                                                                uint64_t encodeCount,
                                                                float rcasStrength,
                                                                bool redirected)
{
    if (!commandBuffer || !preRcasTex || !postRcasTex) return;
    auto& state = ufr_metalfx_temporal_probe_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.done || state.sharpnessDone || state.sharpnessInFlight) return;
    // Wait until we have enough static frames for Temporal history to converge.
    if (state.staticSamples.size() < 8) return;
    if (preRcasTex.pixelFormat != MTLPixelFormatRG11B10Float ||
        postRcasTex.pixelFormat != MTLPixelFormatRG11B10Float) return;
    constexpr NSUInteger N = UFRMetalFXTemporalProbeState::kCropSize;
    if (preRcasTex.width < N || preRcasTex.height < N ||
        postRcasTex.width < N || postRcasTex.height < N) return;

    id<MTLDevice> dev = postRcasTex.device;
    if (!dev) return;
    const NSUInteger bytesPerRow = N * 4;
    const NSUInteger totalBytes = bytesPerRow * N;
    if (!state.preRcasReadback || !state.postRcasReadback) {
        UFRProbeScope internal;
        state.preRcasReadback = [dev newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
        state.postRcasReadback = [dev newBufferWithLength:totalBytes options:MTLResourceStorageModeShared];
        if (!state.preRcasReadback || !state.postRcasReadback) return;
    }

    const NSUInteger preOx = (preRcasTex.width - N) / 2;
    const NSUInteger preOy = (preRcasTex.height - N) / 2;
    const NSUInteger postOx = (postRcasTex.width - N) / 2;
    const NSUInteger postOy = (postRcasTex.height - N) / 2;
    id<MTLCommandBuffer> cb = (id<MTLCommandBuffer>)commandBuffer;
    {
        UFRProbeScope internal;
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        if (!blit) return;
        blit.label = @"UFR temporal v2 sharpness readback";
        if (fence) [blit waitForFence:fence];
        [blit copyFromTexture:preRcasTex
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(preOx, preOy, 0)
                   sourceSize:MTLSizeMake(N, N, 1)
                     toBuffer:state.preRcasReadback
            destinationOffset:0
       destinationBytesPerRow:bytesPerRow
     destinationBytesPerImage:totalBytes];
        [blit copyFromTexture:postRcasTex
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(postOx, postOy, 0)
                   sourceSize:MTLSizeMake(N, N, 1)
                     toBuffer:state.postRcasReadback
            destinationOffset:0
       destinationBytesPerRow:bytesPerRow
     destinationBytesPerImage:totalBytes];
        [blit endEncoding];
    }

    state.sharpnessInFlight = true;
    id<MTLBuffer> preBuf = state.preRcasReadback;
    id<MTLBuffer> postBuf = state.postRcasReadback;
    const double inputGradSnap = state.lastColorInputGrad;
    const double inputLumaSnap = state.lastColorInputMeanLuma;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> doneCB) {
        auto& st = ufr_metalfx_temporal_probe_state();
        std::lock_guard<std::mutex> cbLock(st.mutex);
        st.sharpnessInFlight = false;
        if (st.sharpnessDone || doneCB.status != MTLCommandBufferStatusCompleted || doneCB.error) return;
        const uint32_t* prePacked = static_cast<const uint32_t*>(preBuf.contents);
        const uint32_t* postPacked = static_cast<const uint32_t*>(postBuf.contents);
        std::vector<float> preLuma(N * N), postLuma(N * N);
        for (NSUInteger i = 0; i < N * N; ++i) {
            preLuma[i] = ufr_rg11b10_log_luma(prePacked[i]);
            postLuma[i] = ufr_rg11b10_log_luma(postPacked[i]);
        }
        const int m0 = UFRMetalFXTemporalProbeState::kMaxShift;
        double preGrad = 0.0, preMean = 0.0, postGrad = 0.0, postMean = 0.0;
        ufr_temporal_probe_grad_energy(preLuma.data(), static_cast<int>(N), m0, preGrad, preMean);
        ufr_temporal_probe_grad_energy(postLuma.data(), static_cast<int>(N), m0, postGrad, postMean);
        st.sharpnessCheck = @{
            @"frame": @(encodeCount),
            @"rcasStrength": @(rcasStrength),
            @"rcasRedirected": @(redirected),
            @"colorInputGrad": @(inputGradSnap),
            @"colorInputMeanLogLuma": @(inputLumaSnap),
            @"temporalPreRcasGrad": @(preGrad),
            @"temporalPreRcasMeanLogLuma": @(preMean),
            @"temporalPostRcasGrad": @(postGrad),
            @"temporalPostRcasMeanLogLuma": @(postMean),
            @"preRcasOverInputGradRatio": inputGradSnap > 1e-6 ? @(preGrad / inputGradSnap) : (id)[NSNull null],
            @"postRcasOverPreRcasGradRatio": preGrad > 1e-6 ? @(postGrad / preGrad) : (id)[NSNull null],
        };
        st.sharpnessDone = true;
        ufr_metalfx_temporal_probe_flush_locked(st);
        ULog("[MTLFX-PROBE] sharpness frame=%llu inGrad=%.5f preRcasGrad=%.5f postRcasGrad=%.5f (pre/in=%.3f post/pre=%.3f)",
             (unsigned long long)encodeCount, inputGradSnap, preGrad, postGrad,
             inputGradSnap > 1e-6 ? preGrad / inputGradSnap : 0.0,
             preGrad > 1e-6 ? postGrad / preGrad : 0.0);
    }];
}

#endif // !UFR_METALFX_TEMPORAL_PROBE_MATH_ONLY
