#pragma once

// CPU-only product admission controller.  It deliberately owns no Metal,
// UIKit, file, or dispatch state so the transition rules can be regression
// tested without a device or WindowServer.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#import <Foundation/Foundation.h>

namespace UFRFrameGenControllerV1 {

namespace RuntimeConfig {
// The settings-page adapter can provide a live per-process override without
// rewriting the cached startup JSON. Standalone CPU fixtures leave this weak
// hook unresolved and retain the file/environment behavior.
#if defined(UFR_FG_RUNTIME_OVERRIDE_IMPLEMENTATION)
extern "C" int ufr_fg_runtime_mode_override(void);
#else
extern "C" __attribute__((weak)) int ufr_fg_runtime_mode_override(void) { return -1; }
#endif
inline int runtimeOverride() {
#if defined(UFR_FG_RUNTIME_OVERRIDE_IMPLEMENTATION)
    return ufr_fg_runtime_mode_override();
#else
    return (&ufr_fg_runtime_mode_override) ? ufr_fg_runtime_mode_override() : -1;
#endif
}
inline const char *value(const char *name) {
    if (const char *environment = std::getenv(name)) return environment;
    static NSDictionary<NSString *, NSString *> *settings = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *overridePath = std::getenv("UFR_CONFIG")
            ? [NSString stringWithUTF8String:std::getenv("UFR_CONFIG")]
            : [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-config.json"];
        NSData *data = [NSData dataWithContentsOfFile:overridePath];
        id parsed = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
        NSMutableDictionary *normalized = [NSMutableDictionary dictionary];
        if ([parsed isKindOfClass:[NSDictionary class]]) {
            for (id key in parsed) {
                id object = parsed[key];
                if ([key isKindOfClass:[NSString class]] &&
                    ([object isKindOfClass:[NSString class]] || [object isKindOfClass:[NSNumber class]]))
                    normalized[key] = [object description];
            }
        }
        settings = [normalized copy];
    });
    NSString *result = settings[[NSString stringWithUTF8String:name]];
    return result.UTF8String;
}
inline int integer(const char *name, int fallback, int low, int high) {
    const char *text = value(name);
    if (!text || !*text) return fallback;
    char *end = nullptr; long number = std::strtol(text, &end, 10);
    return end && *end == '\0' && number >= low && number <= high ? static_cast<int>(number) : fallback;
}
inline int mode() {
    const int override = runtimeOverride();
    return override >= 0 && override <= 2 ? override : integer("UFR_FG", 0, 0, 2);
}
enum class UIMode : uint8_t { Auto = 0, Alpha = 1, Composited = 2 };
inline UIMode uiMode() { return static_cast<UIMode>(integer("UFR_FG_UI_MODE", 0, 0, 2)); }
inline bool ProductEnabled() { return mode() != 0; }
inline bool HUDEnabled() { return ProductEnabled() && integer("UFR_FG_HUD", 0, 0, 1) != 0; }
// Submission lead in output refresh periods (`period = 1 / outputHz`).
// Explicit UFR_FG_PACER_LEAD (1.0..2.5) overrides the default for ablation.
// When unset, use a constant 16.67 ms submission lead budget clamped to
// [1.0, 2.0] output periods (2.00 at 120 Hz, 1.33 at 80 Hz, 1.00 at 60 Hz)
// so lower output grids do not inflate Pacer buffering latency.
inline double pacerLeadPeriodsForHz(unsigned outputHz) {
    const char *text = value("UFR_FG_PACER_LEAD");
    if (text && *text) {
        char *end = nullptr;
        const double number = std::strtod(text, &end);
        if (end && *end == '\0' && std::isfinite(number) && number >= 1.0 && number <= 2.5)
            return number;
    }
    if (outputHz == 0) return 2.0;
    return std::clamp((1.0 / 60.0) * static_cast<double>(outputHz), 1.0, 2.0);
}
inline double pacerLeadPeriods() {
    return pacerLeadPeriodsForHz(120);
}
// Experimental Pacer queue depth backpressure (`off` / -1 = disabled, preserves default).
// When >= 0 (0, 1, or 2), AcquireSource waits while pacer->queuedCount() > maxQueued.
inline int maxPacerQueued() {
    const char *text = value("UFR_FG_MAX_PACER_QUEUED");
    if (!text || !*text || std::strcmp(text, "off") == 0 || std::strcmp(text, "OFF") == 0) return -1;
    char *end = nullptr;
    const long number = std::strtol(text, &end, 10);
    if (!end || *end != '\0' || number < 0 || number > 2) return -1;
    return static_cast<int>(number);
}
// Optional producer in-flight source cap (`off` / 0 = disabled, uses full 3-slot triple-buffering).
// When 1..3, AcquireSource waits while borrowed source slots >= maxInFlight so GPU queue depth
// stays bounded even when the GPU is overloaded and the post-GPU pacer queue is empty.
inline int maxInFlight() {
    const char *text = value("UFR_FG_MAX_INFLIGHT");
    if (!text || !*text || std::strcmp(text, "off") == 0 || std::strcmp(text, "OFF") == 0) return 0;
    char *end = nullptr;
    const long number = std::strtol(text, &end, 10);
    if (!end || *end != '\0' || number < 1 || number > 3) return 0;
    return static_cast<int>(number);
}
// Producer in-flight accounting mode:
//   0 = slot_borrowed (default legacy): counts all busy SlotLeases including frames waiting in Pacer.
//   1 = gpu_producer (decoupled): counts only frames whose gameCB has not yet completed on GPU;
//       SlotLease still strictly retains the offscreen texture until realPresentCB GPU completion.
inline int inFlightMode() {
    return integer("UFR_FG_INFLIGHT_MODE", 0, 0, 1);
}
} // namespace RuntimeConfig

// Guards against resource-induced Reset -> Warmup -> Skip death spirals under GPU overload.
// Scene cuts / camera cuts are true discontinuities and do not trip this guard; repeated
// resource resets without a single completed Candidate generated frame trigger a bounded
// native pass-through cooldown so in-flight GPU work drains before re-seeding clean history.
struct OverloadGuard {
    static constexpr unsigned kResetThreshold = 3;
    static constexpr double kCooldownSeconds = 2.0;

    unsigned consecutiveResetsWithoutCandidate = 0;
    unsigned pauseCount = 0;
    double cooldownUntil = 0.0;

    void reset() {
        consecutiveResetsWithoutCandidate = 0;
        pauseCount = 0;
        cooldownUntil = 0.0;
    }
    bool inCooldownWindow(double now) const {
        return cooldownUntil > 0.0 && now < cooldownUntil;
    }
    bool cooldownActive() const {
        return cooldownUntil > 0.0;
    }
    bool readyToResume(double now, bool anyUIBusy, unsigned fiPending) const {
        return cooldownUntil > 0.0 && now >= cooldownUntil && !anyUIBusy && fiPending == 0;
    }
    bool noteResourceReset(double now) {
        if (cooldownUntil > 0.0) return false;
        ++consecutiveResetsWithoutCandidate;
        if (consecutiveResetsWithoutCandidate >= kResetThreshold) {
            cooldownUntil = now + kCooldownSeconds;
            ++pauseCount;
            return true;
        }
        return false;
    }
    void noteCandidateCompleted() {
        consecutiveResetsWithoutCandidate = 0;
    }
    void completeResume() {
        cooldownUntil = 0.0;
        consecutiveResetsWithoutCandidate = 0;
    }
};

enum class Mode : uint8_t { Off = 0, On = 1, Auto = 2 };
enum class State : uint8_t { Off, Arming, Active, Fallback, Cooldown, Disabled };
enum class FailureReason : uint8_t {
    None,
    GPUError,
    InputShape,
    MemoryBudget,
    PresentedTimeZero,
    DrawableSize,
    HistoryDiscontinuity,
    AutoNativeHigh,
    AutoNativeLow,
    Unknown,
    PresentationTiming,
    GeneratedFrameStalled
};

inline const char *ModeName(Mode value) {
    switch (value) {
        case Mode::Off: return "off";
        case Mode::On: return "on";
        case Mode::Auto: return "auto";
    }
    return "off";
}
inline const char *StateName(State value) {
    switch (value) {
        case State::Off: return "Off";
        case State::Arming: return "Arming";
        case State::Active: return "Active";
        case State::Fallback: return "Fallback";
        case State::Cooldown: return "Cooldown";
        case State::Disabled: return "Disabled";
    }
    return "Off";
}
inline const char *FailureName(FailureReason value) {
    switch (value) {
        case FailureReason::None: return "";
        case FailureReason::GPUError: return "gpu-error";
        case FailureReason::InputShape: return "input-shape-mismatch";
        case FailureReason::MemoryBudget: return "memory-budget";
        case FailureReason::PresentedTimeZero: return "presented-time-zero";
        case FailureReason::DrawableSize: return "drawable-size-changed";
        case FailureReason::HistoryDiscontinuity: return "history-discontinuity";
        case FailureReason::AutoNativeHigh: return "auto-native-fps-high";
        case FailureReason::AutoNativeLow: return "auto-native-fps-low";
        case FailureReason::GeneratedFrameStalled: return "generated-frame-stalled";
        case FailureReason::Unknown: return "unknown";
        case FailureReason::PresentationTiming: return "presentation-timing";
    }
    return "unknown";
}

struct Config {
    Mode mode = Mode::Off;
    unsigned producerFPS = 60;
    bool hud = true;
    double cooldownSeconds = 10.0;
    unsigned maximumFailures = 3; // the fourth failure disables this process
};

// A UI pipeline can be created before the live FG setting is loaded, or a
// dynamic UI pipeline can appear after the bounded scan. Those admission races
// are retryable while the product session still has time to observe a fresh
// frame; presentation/GPU failures must continue through controller fallback.
inline bool IsProductUIAdmissionTransient(const char *reason) {
    return reason &&
        (std::strcmp(reason, "pipeline-descriptor-not-cached") == 0 ||
         std::strcmp(reason, "pipeline-not-in-scan") == 0 ||
         std::strcmp(reason, "uninspected-shader-pair-in-current-UI-scan") == 0 ||
         std::strcmp(reason, "first-scene-pipeline-changed-since-scan") == 0 ||
         std::strcmp(reason, "insufficient-zero-and-partial-alpha-regions") == 0 ||
         std::strcmp(reason, "requested-scene-orientation-not-numerically-aligned") == 0);
}

inline bool ShouldRetryProductScan(const char *reason, unsigned attempts, double now, double deadline) {
    constexpr unsigned kMaximumRetries = 6;
    return IsProductUIAdmissionTransient(reason) &&
           attempts < kMaximumRetries && std::isfinite(now) && std::isfinite(deadline) && now < deadline;
}

// A live-frame admission failure means the scan ledger is stale. Reusing that
// ledger can reject every following frame and eventually consume the frame
// generation controller's process-wide failure cap. Re-arm the scan instead;
// this decision is independent of the finite startup retry budget and of the
// presentation/GPU failure controller.
inline bool ShouldRearmProductScan(const char *reason) {
    return IsProductUIAdmissionTransient(reason);
}

inline bool ProductUIAdmissionNeedsFullGPUChecks(bool productMode, bool uiReady, bool configuredChecks) {
    return configuredChecks && (!productMode || !uiReady);
}

struct Input {
    bool inputShapeMatches = false;
    bool cameraMatches = false;
    bool drawableStable = true;
    bool drained = false;
    bool gpuError = false;
    bool memoryBudgetExceeded = false;
    unsigned consecutivePresentedTimeZero = 0;
    unsigned historyDiscontinuities = 0;
    double nativeFPS = NAN;
    // Cumulative stream counters. candidateSourceCount counts finished real
    // FI Candidate pairs, while generatedFrameCount counts positive-time
    // generated frames actually presented. Warmup, Seed, and arbitrary CPU
    // submissions must not advance either counter.
    uint64_t candidateSourceCount = 0;
    uint64_t generatedFrameCount = 0;
    // These are transient admission states, not frame kinds. Any true value
    // clears the zero-generation window until stable Active resumes.
    bool warmup = false;
    bool rescan = false;
    bool loading = false;
    // Set explicitly once the bridge supplies live counters. A nonzero count
    // also implies availability so existing CPU callers can opt in gradually.
    bool generationCountersValid = false;
};

constexpr unsigned kPresentedTimeZeroRetryThreshold = 16;
constexpr double kAutoNativeMinimumFPS = 40.0;
constexpr double kAutoNativeMaximumExclusiveFPS = 100.0;
constexpr double kAutoNativeSampleSeconds = 5.0;
constexpr double kAutoNativeHealthSeconds = 5.0;
constexpr uint64_t kGeneratedFrameCandidateThreshold = 16;
constexpr double kGeneratedFrameTimeoutSeconds = 5.0;

struct Snapshot {
    Mode mode = Mode::Off;
    State state = State::Off;
    FailureReason fallbackReason = FailureReason::None;
    unsigned fallbackCount = 0;
    unsigned failureCount = 0;
    unsigned producerFPS = 60;
    bool producerOverride = false;
    bool vSyncZero = false;
    double cooldownUntil = 0;
    double nativeThresholdSince = 0;
    double autoNativeSampleSince = 0;
    double generatedFrameWindowSince = 0;
    uint64_t generatedFrameCandidateSources = 0;
};

class Controller final {
public:
    explicit Controller(Config config = {}) { configure(config, 0); }

    void configure(Config config, double now) {
        const Mode previousMode = config_.mode;
        config.producerFPS = std::min(90u, std::max(30u, config.producerFPS));
        if (!std::isfinite(config.cooldownSeconds) || config.cooldownSeconds < 0)
            config.cooldownSeconds = 10.0;
        config_ = config;
        if (config_.mode == Mode::Off) {
            state_ = State::Off;
            resetTransientWindows();
            override_ = false;
            vSyncZero_ = false;
            return;
        }
        if (state_ == State::Active && config_.mode == Mode::Auto && previousMode != Mode::Auto) {
            state_ = State::Arming;
            override_ = false;
            vSyncZero_ = false;
            resetTransientWindows();
        }
        if (state_ == State::Off && failureCount_ <= config_.maximumFailures)
            state_ = State::Arming;
        if (state_ == State::Disabled && failureCount_ <= config_.maximumFailures)
            state_ = State::Arming;
        if (state_ == State::Cooldown && now >= cooldownUntil_)
            state_ = State::Arming;
    }

    void tick(double now, const Input &input) {
        if (!std::isfinite(now)) return;
        if (config_.mode == Mode::Off) {
            state_ = State::Off;
            resetTransientWindows();
            override_ = false;
            vSyncZero_ = false;
            return;
        }
        if (state_ == State::Disabled) return;
        if (state_ == State::Cooldown) {
            override_ = false;
            vSyncZero_ = false;
            resetTransientWindows();
            if (now >= cooldownUntil_) state_ = State::Arming;
            return;
        }
        if (state_ == State::Fallback) {
            override_ = false;
            vSyncZero_ = false;
            if (input.drained) {
                cooldownUntil_ = now + config_.cooldownSeconds;
                state_ = State::Cooldown;
            }
            return;
        }
        if (state_ == State::Arming) {
            if (!admissionReady(input)) {
                autoNativeSampleActive_ = false;
                autoNativeSampleSince_ = 0;
                return;
            }
            if (config_.mode == Mode::On) {
                activate(now, input);
                return;
            }
            if (config_.mode == Mode::Auto) {
                const bool stableSample = !input.warmup && !input.rescan && !input.loading;
                const bool nativeInRange = std::isfinite(input.nativeFPS) &&
                    input.nativeFPS >= kAutoNativeMinimumFPS &&
                    input.nativeFPS < kAutoNativeMaximumExclusiveFPS;
                if (!stableSample || !nativeInRange) {
                    autoNativeSampleActive_ = false;
                    autoNativeSampleSince_ = 0;
                    return;
                }
                if (!autoNativeSampleActive_) {
                    autoNativeSampleActive_ = true;
                    autoNativeSampleSince_ = now;
                }
                if (now - autoNativeSampleSince_ >= kAutoNativeSampleSeconds)
                    activate(now, input);
            }
            return;
        }
        if (state_ != State::Active) return;

        override_ = true;
        vSyncZero_ = true;
        FailureReason reason = FailureReason::None;
        if (input.gpuError) reason = FailureReason::GPUError;
        else if (!input.inputShapeMatches || !input.cameraMatches) reason = FailureReason::InputShape;
        else if (!input.drawableStable) reason = FailureReason::DrawableSize;
        else if (input.memoryBudgetExceeded) reason = FailureReason::MemoryBudget;
        else if (input.consecutivePresentedTimeZero >= kPresentedTimeZeroRetryThreshold)
            reason = FailureReason::PresentedTimeZero;
        else if (input.historyDiscontinuities >= 3) reason = FailureReason::HistoryDiscontinuity;
        if (reason != FailureReason::None) {
            fallback(reason, now);
            return;
        }
        if (updateGenerationHealth(now, input)) {
            fallback(FailureReason::GeneratedFrameStalled, now);
            return;
        }
        if (config_.mode == Mode::Auto && std::isfinite(input.nativeFPS)) {
            const bool outOfRange = input.nativeFPS >= kAutoNativeMaximumExclusiveFPS ||
                input.nativeFPS < kAutoNativeMinimumFPS;
            if (!outOfRange) {
                resetNativeHealthWindow();
            } else if (!nativeThresholdActive_) {
                nativeThresholdActive_ = true;
                thresholdSince_ = now;
            } else if (now - thresholdSince_ >= kAutoNativeHealthSeconds) {
                fallback(input.nativeFPS >= kAutoNativeMaximumExclusiveFPS ?
                    FailureReason::AutoNativeHigh : FailureReason::AutoNativeLow, now);
            }
        } else {
            resetNativeHealthWindow();
        }
    }

    void fallback(FailureReason reason, double now) {
        if (state_ == State::Disabled || state_ == State::Off) return;
        fallbackReason_ = reason;
        ++fallbackCount_;
        ++failureCount_;
        override_ = false;
        vSyncZero_ = false;
        resetTransientWindows();
        if (failureCount_ > config_.maximumFailures) {
            state_ = State::Disabled;
            cooldownUntil_ = 0;
        } else {
            state_ = State::Fallback;
            cooldownUntil_ = now + config_.cooldownSeconds;
        }
    }

    void rearmTransient() {
        if (state_ == State::Off || state_ == State::Disabled) return;
        state_ = State::Arming;
        override_ = false;
        vSyncZero_ = false;
        cooldownUntil_ = 0;
        resetTransientWindows();
    }

    void resetFailures() {
        failureCount_ = 0;
        fallbackReason_ = FailureReason::None;
        cooldownUntil_ = 0;
    }

    const Snapshot snapshot() const {
        return {config_.mode, state_, fallbackReason_, fallbackCount_, failureCount_,
            config_.producerFPS, override_, vSyncZero_, cooldownUntil_,
            nativeThresholdActive_ ? thresholdSince_ : 0.0,
            autoNativeSampleActive_ ? autoNativeSampleSince_ : 0.0,
            generatedFrameWindowActive_ ? generatedFrameWindowSince_ : 0.0,
            generatedFrameWindowActive_ ? zeroGeneratedCandidateSources_ : 0};
    }
    Mode mode() const { return config_.mode; }
    State state() const { return state_; }
    bool active() const { return state_ == State::Active; }
    bool disabled() const { return state_ == State::Disabled; }
    bool producerOverride() const { return override_; }
    bool vSyncZero() const { return vSyncZero_; }
    unsigned producerFPS() const { return config_.producerFPS; }
    unsigned fallbackCount() const { return fallbackCount_; }
    unsigned failureCount() const { return failureCount_; }
    FailureReason fallbackReason() const { return fallbackReason_; }
    double nativeSampleSince() const {
        return autoNativeSampleActive_ ? autoNativeSampleSince_ : 0.0;
    }
    double nativeThresholdSince() const {
        return nativeThresholdActive_ ? thresholdSince_ : 0.0;
    }
    double generatedFrameWindowSince() const {
        return generatedFrameWindowActive_ ? generatedFrameWindowSince_ : 0.0;
    }
    uint64_t generatedFrameCandidateSources() const {
        return generatedFrameWindowActive_ ? zeroGeneratedCandidateSources_ : 0;
    }

private:
    static bool admissionReady(const Input &input) {
        return input.inputShapeMatches && input.cameraMatches && input.drawableStable;
    }

    static bool generationCountersAvailable(const Input &input) {
        return input.generationCountersValid ||
            input.candidateSourceCount != 0 || input.generatedFrameCount != 0;
    }

    void activate(double now, const Input &input) {
        state_ = State::Active;
        override_ = true;
        vSyncZero_ = true;
        autoNativeSampleActive_ = false;
        autoNativeSampleSince_ = 0;
        resetNativeHealthWindow();
        generatedFrameWindowActive_ = false;
        generatedFrameWindowSince_ = 0;
        zeroGeneratedCandidateSources_ = 0;
        lastCandidateSourceCount_ = input.candidateSourceCount;
        lastGeneratedFrameCount_ = input.generatedFrameCount;
        zeroGeneratedCandidateBaseline_ = input.candidateSourceCount;
        if (generationCountersAvailable(input) &&
            !input.warmup && !input.rescan && !input.loading)
            beginGenerationWindow(now, input.candidateSourceCount);
    }

    void resetNativeHealthWindow() {
        thresholdSince_ = 0;
        nativeThresholdActive_ = false;
    }

    void resetGenerationWindow(uint64_t candidateSourceCount) {
        generatedFrameWindowActive_ = false;
        generatedFrameWindowSince_ = 0;
        zeroGeneratedCandidateSources_ = 0;
        zeroGeneratedCandidateBaseline_ = candidateSourceCount;
    }

    void beginGenerationWindow(double now, uint64_t candidateSourceCount) {
        generatedFrameWindowActive_ = true;
        generatedFrameWindowSince_ = now;
        zeroGeneratedCandidateSources_ = 0;
        zeroGeneratedCandidateBaseline_ = candidateSourceCount;
    }

    void resetTransientWindows() {
        thresholdSince_ = 0;
        nativeThresholdActive_ = false;
        autoNativeSampleSince_ = 0;
        autoNativeSampleActive_ = false;
        generatedFrameWindowSince_ = 0;
        generatedFrameWindowActive_ = false;
        zeroGeneratedCandidateSources_ = 0;
        zeroGeneratedCandidateBaseline_ = 0;
        lastCandidateSourceCount_ = 0;
        lastGeneratedFrameCount_ = 0;
    }

    bool updateGenerationHealth(double now, const Input &input) {
        const bool countersAvailable = generationCountersAvailable(input);
        const bool countersReset = input.candidateSourceCount < lastCandidateSourceCount_ ||
            input.generatedFrameCount < lastGeneratedFrameCount_;
        if (input.warmup || input.rescan || input.loading || countersReset) {
            resetGenerationWindow(input.candidateSourceCount);
            lastCandidateSourceCount_ = input.candidateSourceCount;
            lastGeneratedFrameCount_ = input.generatedFrameCount;
            if (countersAvailable && !input.warmup && !input.rescan && !input.loading)
                beginGenerationWindow(now, input.candidateSourceCount);
            return false;
        }

        const uint64_t candidateDelta = input.candidateSourceCount - lastCandidateSourceCount_;
        const uint64_t generatedDelta = input.generatedFrameCount - lastGeneratedFrameCount_;
        const uint64_t previousCandidateSourceCount = lastCandidateSourceCount_;
        lastCandidateSourceCount_ = input.candidateSourceCount;
        lastGeneratedFrameCount_ = input.generatedFrameCount;

        if (!countersAvailable) {
            resetGenerationWindow(input.candidateSourceCount);
            return false;
        }
        if (generatedDelta > 0) {
            beginGenerationWindow(now, input.candidateSourceCount);
            return false;
        }
        if (!generatedFrameWindowActive_)
            beginGenerationWindow(now, previousCandidateSourceCount);
        if (candidateDelta == 0) {
            return now - generatedFrameWindowSince_ >= kGeneratedFrameTimeoutSeconds;
        }
        zeroGeneratedCandidateSources_ = input.candidateSourceCount - zeroGeneratedCandidateBaseline_;
        return zeroGeneratedCandidateSources_ >= kGeneratedFrameCandidateThreshold ||
            now - generatedFrameWindowSince_ >= kGeneratedFrameTimeoutSeconds;
    }

    Config config_{};
    State state_ = State::Off;
    FailureReason fallbackReason_ = FailureReason::None;
    unsigned fallbackCount_ = 0;
    unsigned failureCount_ = 0;
    double cooldownUntil_ = 0;
    double thresholdSince_ = 0;
    bool nativeThresholdActive_ = false;
    double autoNativeSampleSince_ = 0;
    bool autoNativeSampleActive_ = false;
    double generatedFrameWindowSince_ = 0;
    bool generatedFrameWindowActive_ = false;
    uint64_t lastCandidateSourceCount_ = 0;
    uint64_t lastGeneratedFrameCount_ = 0;
    uint64_t zeroGeneratedCandidateBaseline_ = 0;
    uint64_t zeroGeneratedCandidateSources_ = 0;
    bool override_ = false;
    bool vSyncZero_ = false;
};

} // namespace UFRFrameGenControllerV1
