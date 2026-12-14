#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "UFRFrameGenController.hpp"
#include "../UFRFramePacingPolicy.hpp"

namespace C = UFRFrameGenControllerV1;

static void require(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static C::Input ready() {
    C::Input input; input.inputShapeMatches = true; input.cameraMatches = true; return input;
}
static C::Controller active(C::Mode mode = C::Mode::On) {
    C::Config config; config.mode = mode; config.producerFPS = 60;
    C::Controller controller(config);
    C::Input input = ready();
    if (mode == C::Mode::Auto) input.nativeFPS = 60.0;
    controller.tick(1.0, input);
    if (mode == C::Mode::Auto) controller.tick(6.0, input);
    require(controller.state() == C::State::Active, "matching input enters Active");
    return controller;
}
static void fallbackReason(C::FailureReason expected, C::Input input) {
    C::Controller controller = active(); controller.tick(2.0, input);
    require(controller.state() == C::State::Fallback, "failure enters Fallback");
    require(controller.fallbackReason() == expected, "fallback reason is preserved");
    require(!controller.producerOverride() && !controller.vSyncZero(), "fallback restores native pacing");
}

int main() {
    using namespace UFRFramePacing;
    require(TargetFPS(120, 0, 0)==120 && VSyncCount(2, -1, 0)==2,
            "foreground uses configured pacing");
    require(TargetFPS(120, 0, 15)==15 && VSyncCount(2, -1, 15)==0,
            "opt-in background uses the lower target and vSync zero");
    require(TargetFPS(60, 0, 90)==60, "background cannot raise the original cap");
    require(TargetFPS(120, 60, 15)==60 && VSyncCount(2, 0, 15)==0,
            "bounded producer experiment owns its requested pacing");

    setenv("UFR_FG", "0", 1);
    require(!C::RuntimeConfig::ProductEnabled(), "UFR_FG=0 config is disabled");
    setenv("UFR_FG", "1", 1);
    require(C::RuntimeConfig::ProductEnabled(), "UFR_FG=1 config enables product admission");
    unsetenv("UFR_FG");
    C::Config offConfig; offConfig.mode = C::Mode::Off;
    C::Controller off(offConfig); off.tick(1.0, ready());
    require(off.state() == C::State::Off && !off.producerOverride() && !off.vSyncZero(),
            "UFR_FG=0 has no controller side effects");

    C::Config clamped; clamped.mode = C::Mode::On; clamped.producerFPS = 1;
    C::Controller bounded(clamped);
    require(bounded.producerFPS() == 30, "producer FPS lower bound is 30");
    clamped.producerFPS = 240; bounded.configure(clamped, 0);
    require(bounded.producerFPS() == 90, "producer FPS upper bound is 90");

    C::Config armingConfig; armingConfig.mode = C::Mode::On;
    C::Controller arming(armingConfig);
    C::Input wrong; wrong.inputShapeMatches = true;
    arming.tick(1.0, wrong);
    require(arming.state() == C::State::Arming, "Arming rejects incomplete input policy");
    arming.tick(2.0, ready());
    require(arming.state() == C::State::Active && arming.producerOverride() && arming.vSyncZero(),
            "Arming to Active enables producer override and vSync=0");

    C::Config onNativeConfig; onNativeConfig.mode = C::Mode::On;
    C::Controller onNative(onNativeConfig);
    C::Input onHigh = ready(); onHigh.nativeFPS = 140.0;
    onNative.tick(1.0, onHigh);
    require(onNative.state() == C::State::Active && onNative.producerOverride(),
            "On never waits for an uncapped native sample");

    C::Config autoConfig; autoConfig.mode = C::Mode::Auto;
    C::Controller autoSampling(autoConfig);
    C::Input native60 = ready(); native60.nativeFPS = 60.0;
    autoSampling.tick(1.0, native60);
    autoSampling.tick(5.999, native60);
    require(autoSampling.state() == C::State::Arming && !autoSampling.producerOverride(),
            "Auto samples the uncapped native rate before enabling");
    autoSampling.tick(6.0, native60);
    require(autoSampling.state() == C::State::Active && autoSampling.producerOverride(),
            "Auto enables after five continuous healthy native seconds");

    C::Controller autoHighSample(autoConfig);
    C::Input nativeHighSample = ready(); nativeHighSample.nativeFPS = 100.0;
    autoHighSample.tick(1.0, nativeHighSample);
    autoHighSample.tick(6.0, nativeHighSample);
    require(autoHighSample.state() == C::State::Arming && !autoHighSample.producerOverride() &&
            autoHighSample.failureCount() == 0,
            "Auto keeps native pacing when the pre-enable sample is high");

    C::Controller autoLowSample(autoConfig);
    C::Input nativeLowSample = ready(); nativeLowSample.nativeFPS = 39.9;
    autoLowSample.tick(1.0, nativeLowSample);
    autoLowSample.tick(6.0, nativeLowSample);
    require(autoLowSample.state() == C::State::Arming && !autoLowSample.producerOverride() &&
            autoLowSample.failureCount() == 0,
            "Auto keeps native pacing when the pre-enable sample is low");

    C::Controller interruptedSample(autoConfig);
    interruptedSample.tick(1.0, native60);
    interruptedSample.tick(4.0, nativeHighSample);
    interruptedSample.tick(6.0, native60);
    interruptedSample.tick(10.999, native60);
    require(interruptedSample.state() == C::State::Arming,
            "an out-of-range native sample resets the Auto sampling window");
    interruptedSample.tick(11.0, native60);
    require(interruptedSample.state() == C::State::Active,
            "Auto restarts a full five-second sample after an interruption");

    C::Controller onToAuto = active(C::Mode::On);
    C::Config switchedAuto = autoConfig;
    onToAuto.configure(switchedAuto, 2.0);
    require(onToAuto.state() == C::State::Arming && !onToAuto.producerOverride(),
            "switching an Active On session to Auto starts a fresh native sample");
    onToAuto.tick(2.0, native60);
    onToAuto.tick(7.0, native60);
    require(onToAuto.state() == C::State::Active,
            "the switched Auto session enables after its fresh sample");

    C::Input gpu = ready(); gpu.gpuError = true; fallbackReason(C::FailureReason::GPUError, gpu);
    C::Input shape = ready(); shape.cameraMatches = false; fallbackReason(C::FailureReason::InputShape, shape);
    C::Input memory = ready(); memory.memoryBudgetExceeded = true; fallbackReason(C::FailureReason::MemoryBudget, memory);
    C::Input time = ready(); time.consecutivePresentedTimeZero = 8;
    time.nativeFPS = 30.0; time.drawableStable = true;
    C::Controller shortZero = active(); shortZero.tick(2.0, time);
    require(shortZero.state() == C::State::Active, "a short presentedTime-zero burst remains recoverable");
    time.consecutivePresentedTimeZero = 16;
    fallbackReason(C::FailureReason::PresentedTimeZero, time);
    C::Input drawable = ready(); drawable.drawableStable = false; fallbackReason(C::FailureReason::DrawableSize, drawable);
    C::Input history = ready(); history.historyDiscontinuities = 3; fallbackReason(C::FailureReason::HistoryDiscontinuity, history);

    C::Controller cooldown = active(); cooldown.fallback(C::FailureReason::GPUError, 10.0);
    C::Input notDrained = ready(); cooldown.tick(20.0, notDrained);
    require(cooldown.state() == C::State::Fallback, "Fallback waits for in-flight drain");
    C::Input drained = ready(); drained.drained = true; cooldown.tick(20.0, drained);
    require(cooldown.state() == C::State::Cooldown, "drained Fallback enters Cooldown");
    cooldown.tick(29.999, ready());
    require(cooldown.state() == C::State::Cooldown, "Cooldown lasts ten seconds");
    cooldown.tick(30.0, ready());
    require(cooldown.state() == C::State::Arming, "Cooldown returns to Arming");

    C::Controller legacyNoCounters = active();
    legacyNoCounters.tick(100.0, ready());
    require(legacyNoCounters.state() == C::State::Active,
            "missing generation counters do not create a false zero-generation failure");

    C::Controller candidateStall = active();
    C::Input candidates = ready(); candidates.candidateSourceCount = 16;
    candidateStall.tick(2.0, candidates);
    require(candidateStall.state() == C::State::Fallback &&
            candidateStall.fallbackReason() == C::FailureReason::GeneratedFrameStalled,
            "sixteen stable real candidates with zero generated frames use the dedicated failure reason");
    require(std::strcmp(C::FailureName(C::FailureReason::GeneratedFrameStalled),
                        "generated-frame-stalled") == 0,
            "zero-generation fallback has a stable diagnostic name");

    C::Controller timedStall = active();
    C::Input oneCandidate = ready(); oneCandidate.candidateSourceCount = 1;
    timedStall.tick(2.0, oneCandidate);
    timedStall.tick(6.999, oneCandidate);
    require(timedStall.state() == C::State::Active,
            "zero generation waits for the full five-second timeout");
    timedStall.tick(7.0, oneCandidate);
    require(timedStall.state() == C::State::Fallback &&
            timedStall.fallbackReason() == C::FailureReason::GeneratedFrameStalled,
            "zero generation times out even before the candidate-count threshold");

    C::Controller timedWithoutCandidates = active();
    C::Input validEmptyCounters = ready(); validEmptyCounters.generationCountersValid = true;
    timedWithoutCandidates.tick(2.0, validEmptyCounters);
    timedWithoutCandidates.tick(6.999, validEmptyCounters);
    require(timedWithoutCandidates.state() == C::State::Active,
            "valid live counters do not time out before five seconds");
    timedWithoutCandidates.tick(7.0, validEmptyCounters);
    require(timedWithoutCandidates.state() == C::State::Fallback &&
            timedWithoutCandidates.fallbackReason() == C::FailureReason::GeneratedFrameStalled,
            "valid live counters time out when stable Active remains at zero generation");

    C::Controller generatedHealthy = active();
    C::Input healthyGeneration = ready(); healthyGeneration.candidateSourceCount = 1;
    healthyGeneration.generatedFrameCount = 1;
    generatedHealthy.tick(2.0, healthyGeneration);
    healthyGeneration.candidateSourceCount = 100; healthyGeneration.generatedFrameCount = 100;
    generatedHealthy.tick(3.0, healthyGeneration);
    require(generatedHealthy.state() == C::State::Active,
            "generated-frame progress clears the zero-generation window");

    C::Controller warmupGuard = active();
    C::Input warmup = ready(); warmup.candidateSourceCount = 100; warmup.warmup = true;
    warmupGuard.tick(2.0, warmup); warmupGuard.tick(10.0, warmup);
    require(warmupGuard.state() == C::State::Active,
            "warmup prevents a false zero-generation failure");
    warmup = ready(); warmup.candidateSourceCount = 101;
    warmupGuard.tick(10.5, warmup);
    require(warmupGuard.state() == C::State::Active,
            "leaving warmup starts a fresh zero-generation window");

    C::Controller rescanGuard = active();
    C::Input rescan = ready(); rescan.candidateSourceCount = 200; rescan.rescan = true;
    rescanGuard.tick(2.0, rescan); rescanGuard.tick(10.0, rescan);
    require(rescanGuard.state() == C::State::Active,
            "rescan prevents a false zero-generation failure");

    C::Controller loadingGuard = active();
    C::Input loading = ready(); loading.candidateSourceCount = 300; loading.loading = true;
    loadingGuard.tick(2.0, loading); loadingGuard.tick(10.0, loading);
    require(loadingGuard.state() == C::State::Active,
            "loading prevents a false zero-generation failure");

    C::Controller counterReset = active();
    C::Input beforeReset = ready(); beforeReset.candidateSourceCount = 4;
    counterReset.tick(2.0, beforeReset);
    C::Input reset = ready(); reset.candidateSourceCount = 2;
    counterReset.tick(3.0, reset);
    require(counterReset.state() == C::State::Active,
            "a cumulative-counter reset clears the old zero-generation window");
    counterReset.tick(7.9, reset);
    require(counterReset.state() == C::State::Active,
            "a counter reset does not inherit the old five-second timeout");
    C::Input afterReset = ready(); afterReset.candidateSourceCount = 14;
    counterReset.tick(7.95, afterReset);
    require(counterReset.state() == C::State::Active,
            "pre-reset candidate counts do not leak into the new window");
    afterReset.candidateSourceCount = 16;
    counterReset.tick(7.98, afterReset);
    require(counterReset.state() == C::State::Active,
            "post-reset candidates accumulate from the new baseline");
    afterReset.candidateSourceCount = 18;
    counterReset.tick(7.99, afterReset);
    require(counterReset.state() == C::State::Fallback &&
            counterReset.fallbackReason() == C::FailureReason::GeneratedFrameStalled,
            "post-reset candidates still reach the zero-generation threshold");

    C::Controller transient = active();
    transient.rearmTransient();
    require(transient.state() == C::State::Arming && !transient.producerOverride() && !transient.vSyncZero(),
            "transient presentation loss re-arms without consuming the fallback budget");
    transient.tick(31.0, ready());
    require(transient.state() == C::State::Active && transient.fallbackCount() == 0,
            "transient re-arm accepts the next healthy frame");

    C::Controller limited = active();
    for (unsigned i = 0; i < 4; ++i) {
        limited.fallback(C::FailureReason::GPUError, 40.0 + i);
        if (i < 3) {
            C::Input drain = ready(); drain.drained = true; limited.tick(50.0 + i, drain);
            limited.tick(60.0 + i, ready()); limited.tick(61.0 + i, ready());
        }
    }
    require(limited.state() == C::State::Disabled && limited.fallbackCount() == 4,
            "fourth failure disables the process");
    limited.resetFailures();
    C::Config manualOff; manualOff.mode = C::Mode::Off;
    C::Config manualOn; manualOn.mode = C::Mode::On;
    limited.configure(manualOff, 70.0);
    limited.configure(manualOn, 71.0);
    require(limited.state() == C::State::Arming && limited.failureCount() == 0,
            "manual off-to-on toggle after resetFailures revives a disabled controller");

    C::Controller autoHigh = active(C::Mode::Auto);
    C::Input high = ready(); high.nativeFPS = 100.0;
    autoHigh.tick(7.0, high); autoHigh.tick(11.999, high);
    require(autoHigh.state() == C::State::Active, "Auto high FPS needs five continuous seconds");
    autoHigh.tick(12.0, high);
    require(autoHigh.fallbackReason() == C::FailureReason::AutoNativeHigh, "Auto high threshold is inclusive");

    C::Controller autoLow = active(C::Mode::Auto);
    C::Input low = ready(); low.nativeFPS = 39.9;
    autoLow.tick(7.0, low); autoLow.tick(12.0, low);
    require(autoLow.fallbackReason() == C::FailureReason::AutoNativeLow, "Auto low threshold is exclusive at 40");

    require(C::ShouldRetryProductScan("pipeline-descriptor-not-cached", 0, 5.0, 30.0),
            "transient missing UI descriptor retries before the product deadline");
    require(C::ShouldRetryProductScan("pipeline-not-in-scan", 0, 5.0, 30.0),
            "transient dynamic UI pipeline admission retries before the product deadline");
    require(C::ShouldRetryProductScan("uninspected-shader-pair-in-current-UI-scan", 0, 5.0, 30.0),
            "a scene UI pair that changed during scan retries before the product deadline");
    require(C::ShouldRetryProductScan("first-scene-pipeline-changed-since-scan", 0, 5.0, 30.0),
            "a first-scene pipeline change retries before the product deadline");
    require(C::ShouldRetryProductScan("insufficient-zero-and-partial-alpha-regions", 0, 5.0, 30.0),
            "transient loading UI alpha coverage retries before the product deadline");
    require(!C::ShouldRetryProductScan("ui-extraction-recomposition-or-range", 0, 5.0, 30.0),
            "invalid UI recomposition remains a hard failure");
    require(!C::ShouldRetryProductScan("pipeline-descriptor-not-cached", 6, 5.0, 30.0),
            "descriptor retry is bounded");
    require(!C::ShouldRetryProductScan("actual-drawable-not-presented", 0, 5.0, 30.0),
            "presentation failures still use controller fallback");
    require(!C::ShouldRetryProductScan("pipeline-descriptor-not-cached", 0, 30.0, 30.0),
            "descriptor retry stops at the product deadline");
    require(C::ShouldRearmProductScan("first-scene-pipeline-changed-since-scan"),
            "a live scene pipeline change requests a fresh UI scan");
    require(C::ShouldRearmProductScan("first-scene-pipeline-changed-since-scan"),
            "a fresh UI scan remains valid after the bounded startup retry budget");
    require(C::ShouldRearmProductScan("insufficient-zero-and-partial-alpha-regions"),
            "transient live alpha admission requests a fresh UI scan");
    require(C::ShouldRearmProductScan("requested-scene-orientation-not-numerically-aligned"),
            "transient live orientation admission requests a fresh UI scan");
    require(!C::ShouldRearmProductScan("actual-drawable-not-presented"),
            "presentation failure is never converted into a UI rescan");
    require(C::ProductUIAdmissionNeedsFullGPUChecks(true, false, true),
            "a new product UI admission performs full GPU checks");
    require(!C::ProductUIAdmissionNeedsFullGPUChecks(true, true, true),
            "a validated product UI stream uses the lightweight live path");
    require(C::ProductUIAdmissionNeedsFullGPUChecks(false, true, true),
            "finite diagnostic requests preserve configured full checks");

    unsetenv("UFR_FG_PACER_LEAD");
    require(std::abs(C::RuntimeConfig::pacerLeadPeriodsForHz(120) - 2.0) < 1e-6,
            "120 Hz keeps 2.00 output periods (16.67 ms) submission lead");
    require(std::abs(C::RuntimeConfig::pacerLeadPeriodsForHz(80) - (80.0 / 60.0)) < 1e-6,
            "80 Hz uses 1.333 output periods (16.67 ms) unified lead budget");
    require(std::abs(C::RuntimeConfig::pacerLeadPeriodsForHz(60) - 1.0) < 1e-6,
            "60 Hz clamps unified lead budget to 1.00 output period (16.67 ms)");
    setenv("UFR_FG_PACER_LEAD", "1.5", 1);
    require(std::abs(C::RuntimeConfig::pacerLeadPeriodsForHz(80) - 1.5) < 1e-6,
            "explicit UFR_FG_PACER_LEAD overrides unified budget");
    setenv("UFR_FG_PACER_LEAD", "1.0", 1);
    require(std::abs(C::RuntimeConfig::pacerLeadPeriodsForHz(80) - 1.0) < 1e-6,
            "explicit UFR_FG_PACER_LEAD=1.0 honored");
    unsetenv("UFR_FG_PACER_LEAD");

    unsetenv("UFR_FG_MAX_INFLIGHT");
    require(C::RuntimeConfig::maxInFlight() == 0, "UFR_FG_MAX_INFLIGHT defaults to 0 (disabled)");
    setenv("UFR_FG_MAX_INFLIGHT", "2", 1);
    require(C::RuntimeConfig::maxInFlight() == 2, "UFR_FG_MAX_INFLIGHT=2 honored");
    setenv("UFR_FG_MAX_INFLIGHT", "9", 1);
    require(C::RuntimeConfig::maxInFlight() == 0, "out-of-range UFR_FG_MAX_INFLIGHT rejected");
    unsetenv("UFR_FG_MAX_INFLIGHT");

    C::OverloadGuard og;
    require(!og.cooldownActive() && !og.noteResourceReset(10.0), "1st resource reset does not trip overload cooldown");
    require(!og.noteResourceReset(10.1), "2nd resource reset does not trip overload cooldown");
    og.noteCandidateCompleted();
    require(og.consecutiveResetsWithoutCandidate == 0, "completed candidate clears reset streak");
    require(!og.noteResourceReset(11.0) && !og.noteResourceReset(11.1), "fresh streak counts from zero");
    require(og.noteResourceReset(11.2) && og.cooldownActive() && og.pauseCount == 1,
            "3 consecutive resource resets without candidate trip 2.0s overload cooldown");
    require(og.inCooldownWindow(12.5) && !og.readyToResume(12.5, false, 0),
            "overload cooldown holds FI paused during cooldown window");
    require(!og.readyToResume(13.3, true, 0) && !og.readyToResume(13.3, false, 1),
            "overload cooldown refuses to resume while UI slots or FI CBs remain in flight");
    require(og.readyToResume(13.3, false, 0),
            "overload cooldown resumes once timer expires and GPU/UI queues are drained");
    og.completeResume();
    require(!og.cooldownActive() && og.consecutiveResetsWithoutCandidate == 0,
            "completeResume resets guard cleanly for fresh history seeding");

    std::puts("PASS FG controller: off, arming/active, Auto native sampling, zero-generation health, fallback/cooldown, disabled cap, auto thresholds, pacing restore");
    return 0;
}
