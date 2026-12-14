// DualSense device state, output merging, and HID lifecycle integration.
#pragma once

#include "UFRDualSenseProtocol.hpp"
#include "UFRDualSenseTouchpad.hpp"
#include <atomic>
#include <CoreAudio/CoreAudio.h>
#include <dlfcn.h>
#include <mutex>
#include <limits>
#include <vector>

// Dynamically bind macOS IOKit: the production library remains Mac Catalyst.
// Keep the normal input device open; compatibility corrections are limited to
// explicitly verified game methods and the selected DualSense.
struct UFRHIDAPI {
    using DeviceCallback = void(*)(void*, int32_t, void*, void*);
    using ReportCallback = void(*)(void*, int32_t, void*, uint32_t, uint32_t, uint8_t*, CFIndex);
    void* (*create)(CFAllocatorRef, uint32_t) = nullptr;
    int32_t (*open)(void*, uint32_t) = nullptr;
    int32_t (*close)(void*, uint32_t) = nullptr;
    void (*match)(void*, CFArrayRef) = nullptr;
    CFSetRef (*devices)(void*) = nullptr;
    CFTypeRef (*property)(void*, CFStringRef) = nullptr;
    int32_t (*deviceOpen)(void*, uint32_t) = nullptr;
    int32_t (*deviceClose)(void*, uint32_t) = nullptr;
    int32_t (*setReport)(void*, uint32_t, CFIndex, const uint8_t*, CFIndex) = nullptr;
    void (*onConnect)(void*, DeviceCallback, void*) = nullptr;
    void (*onDisconnect)(void*, DeviceCallback, void*) = nullptr;
    void (*onInput)(void*, ReportCallback, void*) = nullptr;
    void (*setQueue)(void*, dispatch_queue_t) = nullptr;
    void (*activate)(void*) = nullptr;
    void (*cancel)(void*) = nullptr;
    void (*onCancel)(void*, dispatch_block_t) = nullptr;
};

struct UFRDSTriggerRequest {
    void* owner;
    uint32_t handle;
    uint8_t priority, mask;
    ufrds::Trigger effect;
};
struct UFRDSLightBarEffect {
    void* owner = nullptr;
    uint32_t handle = 0;
    uint8_t priority = 0;
    uint8_t red = 0, green = 0, blue = 0;
};
struct UFRDSRequests {
    struct Motor { float level = 0; double until = 0; } motors[2];
    std::vector<UFRDSTriggerRequest> triggers;
    ufrds::Trigger appliedTriggers[2] = {ufrds::off(), ufrds::off()};
    ufrds::Output::Lightbar lightbar{};
    std::vector<UFRDSLightBarEffect> lightbarEffects;
    uint32_t nextHandle = 0xf0000000u;
    uint32_t nextLightbarHandle = 0xe0000000u;
    bool directLightbarSet = false;
    uint8_t directRed = 0, directGreen = 0, directBlue = 0;
    uint8_t maxPriority = 0;
    uint64_t triggerSequence = 0;
    bool focused = true, motion = false, adaptive = false;

    void clear() {
        bool hadLeds = lightbar.lightbar || lightbar.player || lightbar.setup || lightbar.muteLed;
        bool pendingRelease = lightbar.releaseLeds;
        if (!triggers.empty() || maxPriority || appliedTriggers[0] != ufrds::off() || appliedTriggers[1] != ufrds::off() || hadLeds)
            ++triggerSequence;
        motors[0] = {}; motors[1] = {}; triggers.clear(); maxPriority = 0;
        lightbarEffects.clear(); directLightbarSet = false;
        lightbar = {};
        lightbar.releaseLeds = hadLeds || pendingRelease;
        appliedTriggers[0] = appliedTriggers[1] = ufrds::off();
    }
    void applyLightbarColor() {
        const UFRDSLightBarEffect* best = nullptr;
        for (const auto& effect : lightbarEffects)
            if (!best || effect.priority >= best->priority) best = &effect;
        if (best) {
            lightbar.lightbar = true;
            lightbar.releaseLeds = false;
            lightbar.red = best->red; lightbar.green = best->green; lightbar.blue = best->blue;
            lightbar.brightness = 2;
        } else if (directLightbarSet) {
            lightbar.lightbar = true;
            lightbar.releaseLeds = false;
            lightbar.red = directRed; lightbar.green = directGreen; lightbar.blue = directBlue;
            lightbar.brightness = 2;
        } else {
            lightbar.lightbar = false;
            lightbar.releaseLeds = true;
        }
    }
    void setDirectLightbar(uint8_t red, uint8_t green, uint8_t blue) {
        directLightbarSet = true; directRed = red; directGreen = green; directBlue = blue;
        applyLightbarColor(); ++triggerSequence;
    }
    uint32_t beginLightbarEffect(void* owner, uint8_t priority, uint8_t red, uint8_t green, uint8_t blue) {
        uint32_t handle = ++nextLightbarHandle;
        lightbarEffects.push_back({owner, handle, priority, red, green, blue});
        applyLightbarColor(); ++triggerSequence;
        return handle;
    }
    void endLightbarEffect(void* owner, uint32_t handle) {
        auto it = std::find_if(lightbarEffects.begin(), lightbarEffects.end(), [&](const auto& effect) {
            return effect.owner == owner && effect.handle == handle;
        });
        if (it == lightbarEffects.end()) return;
        lightbarEffects.erase(it); applyLightbarColor(); ++triggerSequence;
    }
    void motor(unsigned index, float level, double duration, bool stopOthers, double now) {
        if (index > 1 || !std::isfinite(level) || !std::isfinite(duration) || duration < 0) return;
        if (stopOthers) motors[1 - index] = {};
        motors[index] = { std::clamp(level, 0.f, 1.f), duration > 0 ? now + duration : std::numeric_limits<double>::infinity() };
    }
    const UFRDSTriggerRequest* bestTrigger() const {
        const UFRDSTriggerRequest* best = nullptr;
        for (const auto& request : triggers)
            if (request.priority && (!best || request.priority >= best->priority)) best = &request;
        return best;
    }
    void applyTrigger(const UFRDSTriggerRequest& request) {
        // PC libScePad only sets the validity bit for each requested side.
        // A new L2 command preserves the last R2 effect, and vice versa.
        for (unsigned side = 0; side < 2; ++side)
            if (request.mask & (1u << side)) appliedTriggers[side] = request.effect;
        maxPriority = request.priority;
        ++triggerSequence;
    }
    void applyDirectTrigger(uint8_t mask, const ufrds::Trigger& effect) {
        if (!mask || (mask & ~3)) return;
        for (unsigned side = 0; side < 2; ++side)
            if (mask & (1u << side)) appliedTriggers[side] = effect;
        ++triggerSequence;
    }
    uint32_t trigger(void* owner, uint32_t handle, uint8_t priority, uint8_t mask, const ufrds::Trigger& effect) {
        if (!mask || (mask & ~3)) return handle;
        priority = std::min<uint8_t>(priority, 9); // PC ScePadManager._ClampPriority
        // Preserve the game's incrementing handle. If a platform implementation
        // returns zero, supply an opaque handle for a matching EndTriggerEffect.
        if (!handle) handle = ++nextHandle;
        triggers.erase(std::remove_if(triggers.begin(), triggers.end(), [&](const auto& r) {
            return r.owner == owner && r.handle == handle;
        }), triggers.end());
        triggers.push_back({owner, handle, priority, mask, effect});
        if (priority >= maxPriority) applyTrigger(triggers.back());
        return handle;
    }
    void end(void* owner, uint32_t handle) {
        auto found = std::find_if(triggers.begin(), triggers.end(), [&](const auto& r) {
            return r.owner == owner && r.handle == handle;
        });
        if (found == triggers.end()) return;
        uint8_t removedPriority = found->priority;
        triggers.erase(found);
        if (triggers.empty()) {
            appliedTriggers[0] = appliedTriggers[1] = ufrds::off();
            ++triggerSequence;
        }
        // PC keeps maxPriority even when the map becomes empty. Its update
        // scans buckets 9..1, so a remaining priority-zero effect is not sent.
        if (removedPriority >= maxPriority)
            if (const auto* best = bestTrigger()) applyTrigger(*best);
    }
    ufrds::Output output(double now, double gain) const {
        ufrds::Output result;
        if (!focused) return result;
        if (motion) {
            if (motors[0].until > now) result.leftMotor = uint8_t(std::lround(motors[0].level * gain * 255));
            if (motors[1].until > now) result.rightMotor = uint8_t(std::lround(motors[1].level * gain * 255));
        }
        if (adaptive) {
            result.leftTrigger = appliedTriggers[0];
            result.rightTrigger = appliedTriggers[1];
        }
        result.lightbar = lightbar;
        return result;
    }
};

static std::mutex g_dsMutex;
// Audio callbacks read focus/motion policy without taking the HID mutex.
static std::atomic<uint8_t> g_dsPcmPolicy{1}; // focus=1, game motion enabled=2, selected=4
static std::atomic<uint64_t> g_dsPcmEpoch{0};
static std::atomic<bool> g_dsMotionPcmReady{false};
// Native CoreHaptics/output initialization can change the controller's mode.
// Only signal the HID queue here; audio callbacks never perform device I/O.
static std::atomic<uint64_t> g_dsPcmHardwareEpoch{0};
// A dylib constructor can enqueue work before this translation unit's C++ global
// initializers run. Construct these process-lifetime objects on first use.
static UFRDSRequests& ufr_ds_requests()
{
    static UFRDSRequests* value = new UFRDSRequests;
    return *value;
}
#define g_dsRequests (ufr_ds_requests())
static std::atomic<bool> g_dsConnected{false};
static std::atomic<bool> g_dsOutputReady{false}, g_dsRumbleBridgeComplete{false};
static std::atomic<uint64_t> g_dsVibrationCapabilityChecks{0}, g_dsVibrationCapabilityFallbacks{0};
static std::atomic<uint64_t> g_dsMotorCountFallbacks{0};
static std::atomic<int> g_dsNativeSupportsVibration{-1}, g_dsNativeMotorCount{-1};
static std::atomic<uint64_t> g_dsGameRumble{0}, g_dsGameTriggers{0};
static std::atomic<uint64_t> g_dsLightbarRequests{0}, g_dsPlayerLedRequests{0}, g_dsMuteLedRequests{0}, g_dsVolumeGainRequests{0};
static std::atomic<uint64_t> g_dsLightbarEffectCalls{0};
static std::atomic<bool> g_dsLightbarEffectReady{false};
static std::atomic<bool> g_dsPsIconSupportFixed{false};
static std::atomic<uint64_t> g_dsPsIconRefreshCalls{0};
static std::atomic<bool> g_dsPsIconRefreshPending{false};
static std::atomic<bool> g_dsPsIconRefreshForcePending{false};
static std::atomic<bool> g_dsTriggerCfgCompatInstalled{false};
static std::atomic<uint64_t> g_audioPCInitBankConverted{0};
static std::atomic<bool> g_audioPCInitBankEarlyHook{false};
static std::atomic<bool> g_audioPCInitBankEarlyHookFailed{false};
static std::atomic<uint64_t> g_audioPCInitBankEarlyHookHits{0};
static void* g_audioPCInitEarlyTargets[3]{};
static void* g_audioPCInitNameLoad[2]{};
static void* g_audioPCInitNameTargets[2]{};
static std::atomic<bool> g_audioPCDyldCallbackRegistered{false};
static std::atomic<bool> g_audioPCDyldCallbackInstalling{false};
static std::atomic<uint32_t> g_audioPCDyldHookState{0};
static std::atomic<bool> g_audioPCInitDiagnosticLogged{false};
static std::atomic<uint64_t> g_dsVolumeGainSequence{0};
static std::atomic<uint64_t> g_dsMotionSensorRequests{0}, g_dsOrientationResets{0}, g_dsCapabilityRejects{0};
static std::atomic<bool> g_dsMotionSensorEnabled{true};
static std::atomic<int> g_dsJackKnown{-1}, g_dsJackConnected{0};
static std::atomic<int> g_dsMicKnown{-1}, g_dsMicMuted{0};
static std::atomic<int> g_dsBatteryKnown{-1}, g_dsBatteryLevel{0}, g_dsBatteryCharging{0};
static std::atomic<uint8_t> g_dsAudioPathRequested{3};
static std::atomic<bool> g_dsAudioPathExplicit{false};
static std::atomic<uint8_t> g_dsHeadphoneVolume{127}, g_dsMicrophoneVolume{0};
static std::atomic<int32_t> g_dsGyroOffset[3]{};
static std::atomic<int32_t> g_dsAccelOffset[3]{};
static std::atomic<int32_t> g_dsCurrentGyro[3]{};
static std::atomic<int32_t> g_dsCurrentAccel[3]{};
static std::atomic<bool> g_dsCurrentMotionKnown{false};
// Timestamp and both physical trigger bytes are one atomic snapshot. Readers on
// the Unity thread must never combine an old axis with a newer report time.
static std::atomic<uint64_t> g_dsInputSnapshot{0};
// One coherent report: milliseconds (upper 32 bits), held Create/Options bits,
// and independent 15-bit press counters. Preserve taps between Unity frames.
static std::atomic<uint64_t> g_dsMenuSnapshot{0};
static std::atomic<uint64_t> g_dsMenuKeyChecks{0}, g_dsMenuKeyCorrections{0};
static std::atomic<uint64_t> g_dsTouchPositionReads{0},g_dsTouchKeyCorrections{0};
static std::atomic<uint64_t> g_dsTouchSwipeEvents[3]{};
static std::atomic<bool> g_dsTouchpadBridgeReady{false};
static ufrds::TouchpadMailbox& ufr_ds_touchpad_mailbox()
{
    static auto* value=new ufrds::TouchpadMailbox;
    return *value;
}
static std::atomic<uint64_t> g_dsGameAxisCalls{0}, g_dsAxisFallbacks{0};
static std::atomic<float> g_dsOriginalAxes[2]{};
static std::atomic<int> g_dsGameInputType{-1}, g_dsGamePlatform{-1};
static std::atomic<bool> g_dsInspectRequested{false};
static std::atomic<bool> g_dsLuaInspectRequested{false};
static std::atomic<bool> g_dsFeedbackTraceRequested{false}, g_dsFeedbackTraceActive{false};
static std::atomic<uint32_t> g_dsFeedbackObservers{0}, g_dsPhysicalButtons{0};
static std::atomic<uint64_t> g_dsCrossSnapshot{0};
static std::atomic<float> g_dsFeedbackTracePeak{0};
static std::atomic<uint64_t> g_dsInputUpdateCalls{0}, g_dsInputCheckCalls{0};
static std::atomic<uint32_t> g_dsInputFlags{0}, g_dsInputValidFlags{0};
static std::atomic<int> g_dsSuppressionFrames{-1}, g_dsAxisGate{0};
static std::atomic<uint64_t> g_dsAudioOutputAdds{0}, g_dsMotionInitCalls{0};
static std::atomic<uint64_t> g_dsPadHandleFallbacks{0};
static std::atomic<uint64_t> g_audioSpeakerAddAttempts{0}, g_audioSpeakerAddSuccesses{0};
static std::atomic<bool> g_audioSpeakerBackendReady{false};
static std::atomic<bool> g_audioPCContentReady{false},g_audioControllerPS{false};
static std::atomic<uint64_t> g_audioPCBanksConverted{0},g_audioPCObjectsConverted{0},g_audioPCBanksRejected{0};
static std::atomic<uint64_t> g_audioPCFileBanksConverted{0},g_audioPCFileBanksRejected{0};
static std::atomic<bool> g_audioPCMediaReady{false};
static std::atomic<uint64_t> g_audioPCMediaSet{0},g_audioPCMediaUnset{0},g_audioPCMediaRetained{0};
static std::atomic<uint64_t> g_audioPCMediaRejected{0},g_audioPCMediaPreloads{0};
static std::atomic<uint64_t> g_audioPCMediaRegistryRejected{0};
static std::atomic<int> g_audioPCMediaResult{0};
static std::atomic<bool> g_audioPCPrepareReady{false};
static std::atomic<uint64_t> g_audioPCPrepareRequests{0},g_audioPCPrepareReads{0},g_audioPCPrepareSuccesses{0};
static std::atomic<uint64_t> g_audioPCPrepareFailures{0},g_audioPCPrepareWithoutRead{0},g_audioPCPrepareRejected{0};
static std::atomic<uint64_t> g_audioPSStateCalls{0};
static std::atomic<int> g_audioPSStateResult{0};
static std::atomic<uint64_t> g_audioSpeakerSinkInits{0}, g_audioSpeakerSinkConsumes{0}, g_audioSpeakerSinkFrames{0};
static std::atomic<uint64_t> g_audioSpeakerSinkGain{0};
static std::atomic<uint32_t> g_audioSpeakerSinkRate{0}, g_audioSpeakerSinkChannels{0};
static std::atomic<int> g_audioSpeakerSinkResult{-1};
static std::atomic<uint32_t> g_audioSpeakerMappedDevice{UINT32_MAX};
static std::atomic<uint64_t> g_audioPlayerIndexFixes{0};
static std::atomic<uint64_t> g_audioSpeakerOutput{0};
static std::atomic<uint32_t> g_audioSpeakerOutputDevice{UINT32_MAX};
static std::atomic<int> g_audioSpeakerOutputState{0};
static std::atomic<uint64_t> g_dsSpeakerVolumeCalls{0};
static std::atomic<uint32_t> g_dsSpeakerVolume{127},g_dsSpeakerVolumeRequested{127};
static std::atomic<uint64_t> g_dsMotionFrames{0}, g_dsMotionActiveFrames{0};
static std::atomic<uint64_t> g_dsMotionDispatches{0};
static std::atomic<float> g_dsMotionPeak{0};
static std::atomic<uint32_t> g_dsMotionChannels{0};
static std::atomic<uint32_t> g_dsMotionBlockFrames{0};
static std::atomic<float> g_dsMotionRumble[2]{};
static std::atomic<double> g_dsMotionRumbleAt{-10};
static std::atomic<uint64_t> g_dsMotionRumbleFrames{0};
static std::atomic<uint64_t> g_dsHapticsConsumeCalls{0}, g_dsHapticsConsumeMatches{0};
static std::atomic<uint64_t> g_hapticsRealPcmFrames{0}, g_hapticsSynthFrames{0};
static std::atomic<float> g_hapticsPcmPeak{0}, g_hapticsGate{0};
static std::atomic<float> g_hapticsOutputPeak{0};
static std::atomic<float> g_hapticsSpeakerPeak{0}, g_hapticsSpeakerOutputPeak{0};
static std::atomic<int> g_dsMotionInitResult{-1};
static std::atomic<uint32_t> g_dsMotionDevice{UINT32_MAX};
static std::atomic<uint32_t> g_dsMotionLiveDevice{UINT32_MAX};
static std::atomic<bool> g_dsMotionEngine{false};
static std::atomic<bool> g_audioSpeakerSourceActive{false};

static bool ufr_hid_trigger_input(bool isLeft, float& value)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return false;
    uint64_t snapshot = g_dsInputSnapshot.load(std::memory_order_acquire);
    uint64_t now = uint64_t((since_start() + 1) * 1000);
    uint64_t time = snapshot >> 16;
    if (!time || now < time || now - time > 250) return false;
    { std::lock_guard<std::mutex> guard(g_dsMutex);
      if (!g_dsRequests.focused) return false; }
    value = float((snapshot >> (isLeft ? 8 : 0)) & 255) / 255.f;
    return true;
}

static bool ufr_hid_menu_input(uint64_t& snapshot)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return false;
    snapshot = g_dsMenuSnapshot.load(std::memory_order_acquire);
    uint64_t now = uint64_t((since_start() + 1) * 1000), time = snapshot >> 32;
    if (!time || now < time || now - time > 250) return false;
    std::lock_guard<std::mutex> guard(g_dsMutex);
    return g_dsRequests.focused;
}

static bool ufr_hid_touchpad_input(ufrds::TouchpadSnapshot& snapshot)
{
    snapshot=ufr_ds_touchpad_mailbox().snapshot();
    if (!g_dsConnected.load(std::memory_order_acquire) || !snapshot.hasReport) return false;
    uint64_t now=uint64_t((since_start()+1)*1000);
    if (!snapshot.timestampMs || now<snapshot.timestampMs || now-snapshot.timestampMs>250) return false;
    std::lock_guard<std::mutex> guard(g_dsMutex);
    return g_dsRequests.focused;
}

static void ufr_hid_motor(unsigned index, float level, double duration, bool stopOthers = false)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (g_dsRequests.focused && g_dsRequests.motion)
        g_dsRequests.motor(index, level, duration, stopOthers, since_start());
}
static uint32_t ufr_hid_trigger(void* owner, uint32_t handle, uint8_t priority, uint8_t mask, const ufrds::Trigger& effect)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return handle;
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused || !g_dsRequests.adaptive) return handle;
    return g_dsRequests.trigger(owner, handle, priority, mask, effect);
}
static void ufr_hid_rewired_trigger(uint8_t mask, const ufrds::Trigger& effect)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused || !g_dsRequests.adaptive) return;
    g_dsRequests.applyDirectTrigger(mask, effect);
}
static void ufr_hid_end_trigger(void* owner, uint32_t handle)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    g_dsRequests.end(owner, handle);
}
static void ufr_hid_stop_motors(void)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    g_dsRequests.motors[0] = {}; g_dsRequests.motors[1] = {};
}

[[maybe_unused]] static bool ufr_hid_set_lightbar(uint8_t red, uint8_t green, uint8_t blue, uint8_t brightness = 2)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused) { ++g_dsCapabilityRejects; return false; }
    g_dsRequests.setDirectLightbar(red, green, blue);
    g_dsRequests.lightbar.brightness = std::min<uint8_t>(brightness, 2);
    ++g_dsLightbarRequests; ++g_dsRequests.triggerSequence;
    return true;
}
static uint32_t ufr_hid_begin_lightbar_effect(void* owner, uint8_t priority,
                                               uint8_t red, uint8_t green, uint8_t blue)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return 0; }
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused) { ++g_dsCapabilityRejects; return 0; }
    ++g_dsLightbarEffectCalls;
    return g_dsRequests.beginLightbarEffect(owner, priority, red, green, blue);
}
static void ufr_hid_end_lightbar_effect(void* owner, uint32_t handle)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    g_dsRequests.endLightbarEffect(owner, handle);
}
static bool ufr_hid_set_player_leds(uint8_t mask)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused) { ++g_dsCapabilityRejects; return false; }
    g_dsRequests.lightbar.player = true; g_dsRequests.lightbar.playerLeds = mask & 0x1f;
    ++g_dsPlayerLedRequests; ++g_dsRequests.triggerSequence;
    return true;
}
static bool ufr_hid_set_mute_led(bool on)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!g_dsRequests.focused) { ++g_dsCapabilityRejects; return false; }
    g_dsRequests.lightbar.muteLed = true; g_dsRequests.lightbar.muteLedOn = on;
    ++g_dsMuteLedRequests; ++g_dsRequests.triggerSequence;
    return true;
}
static bool ufr_hid_set_motion_sensor(bool enabled)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    g_dsMotionSensorEnabled.store(enabled, std::memory_order_release);
    ++g_dsMotionSensorRequests;
    return true;
}
static bool ufr_hid_set_volume_gain(uint8_t speaker, uint8_t headphone, uint8_t microphone)
{
    auto valid = [](uint8_t value) { return value <= 127 || value == 255; };
    if (!valid(speaker) || !valid(headphone) || !valid(microphone)) { ++g_dsCapabilityRejects; return false; }
    if (speaker != 255) g_dsSpeakerVolume.store(speaker, std::memory_order_release);
    if (headphone != 255) g_dsHeadphoneVolume.store(headphone, std::memory_order_release);
    if (microphone != 255) g_dsMicrophoneVolume.store(microphone, std::memory_order_release);
    ++g_dsVolumeGainRequests; ++g_dsVolumeGainSequence;
    return true;
}
static void ufr_hid_clear(void)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    g_dsRequests.clear();
}
static void ufr_hid_settings(bool motion, bool adaptive)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (!motion) { g_dsRequests.motors[0] = {}; g_dsRequests.motors[1] = {}; }
    if (!adaptive) {
        if (!g_dsRequests.triggers.empty() || g_dsRequests.appliedTriggers[0] != ufrds::off() ||
            g_dsRequests.appliedTriggers[1] != ufrds::off()) ++g_dsRequests.triggerSequence;
        g_dsRequests.triggers.clear(); g_dsRequests.maxPriority = 0;
        g_dsRequests.appliedTriggers[0] = g_dsRequests.appliedTriggers[1] = ufrds::off();
    }
    g_dsRequests.motion = motion; g_dsRequests.adaptive = adaptive;
    if (motion) g_dsPcmPolicy.fetch_or(2,std::memory_order_release);
    else g_dsPcmPolicy.fetch_and(uint8_t(~2u),std::memory_order_release);
}
static void ufr_hid_focus(bool focused)
{
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if (g_dsRequests.focused && !focused) { ++g_dsPcmEpoch;ufr_ds_touchpad_mailbox().reset(); }
    g_dsRequests.focused = focused;
    if (focused) g_dsPcmPolicy.fetch_or(1,std::memory_order_release);
    else g_dsPcmPolicy.fetch_and(uint8_t(~1u),std::memory_order_release);
    if (!focused) g_dsRequests.clear();
}
static void ufr_hid_selection(bool selected)
{
    if (selected) g_dsPcmPolicy.fetch_or(4,std::memory_order_release);
    else if (g_dsPcmPolicy.fetch_and(uint8_t(~4u),std::memory_order_acq_rel) & 4) {
        ++g_dsPcmEpoch;ufr_ds_touchpad_mailbox().reset();
    }
}

struct UFRHIDRuntime {
    UFRHIDAPI api;
    void* library = nullptr;
    void* manager = nullptr;
    void* device = nullptr;
    ufrds::Transport transport = ufrds::Transport::USB;
    dispatch_queue_t queue = nullptr;
    dispatch_source_t timer = nullptr;
    uint8_t sequence = 0;
    uint64_t triggerSequence = 0;
    uint32_t speakerVolume = UINT32_MAX;
    uint8_t audioPath = 3, sentAudioPath = 0xff;
    bool pcmArmed = false;
    double lastPcmSend = -1;
    uint64_t pcmHardwareEpoch = 0, pcmPowerRefreshes = 0;
    uint64_t sentVolumeGainSequence = 0;
    ufrds::Report lastUsbAudioReport;
    ufrds::Output last;
    ufrds::Input input;
    bool sent = false, stopping = false;
    double lastInput = -1, lastSend = -1, retryAfter = 0, lastDiscovery = -10, lastStatus = -10, lastRequest = -1;
    uint64_t inputs = 0, invalidInputs = 0, writes = 0, writeErrors = 0;
    uint64_t triggerPresses[2]{};
    uint64_t squarePresses = 0;
    uint64_t menuPresses[2]{};
    uint8_t triggerPeaks[2]{};
    double gain = 1;
};
static UFRHIDRuntime& ufr_hid_runtime()
{
    static UFRHIDRuntime* value = new UFRHIDRuntime;
    return *value;
}
#define g_hid (ufr_hid_runtime())
static char g_hidQueueKey;

static bool ufr_hid_reset_orientation(void)
{
    if (!g_dsConnected.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    if (!g_dsCurrentMotionKnown.load(std::memory_order_acquire)) { ++g_dsCapabilityRejects; return false; }
    g_dsGyroOffset[0].store(g_dsCurrentGyro[0].load(std::memory_order_acquire), std::memory_order_release);
    g_dsGyroOffset[1].store(g_dsCurrentGyro[1].load(std::memory_order_acquire), std::memory_order_release);
    g_dsGyroOffset[2].store(g_dsCurrentGyro[2].load(std::memory_order_acquire), std::memory_order_release);
    g_dsAccelOffset[0].store(g_dsCurrentAccel[0].load(std::memory_order_acquire), std::memory_order_release);
    g_dsAccelOffset[1].store(g_dsCurrentAccel[1].load(std::memory_order_acquire), std::memory_order_release);
    g_dsAccelOffset[2].store(g_dsCurrentAccel[2].load(std::memory_order_acquire), std::memory_order_release);
    ++g_dsOrientationResets;
    return true;
}

struct UFRCoreAudioAPI {
    void* library = nullptr;
    OSStatus (*getSize)(AudioObjectID, const AudioObjectPropertyAddress*, UInt32,
                        const void*, UInt32*, void*) = nullptr;
    OSStatus (*getData)(AudioObjectID, const AudioObjectPropertyAddress*, UInt32,
                        const void*, UInt32*, void*) = nullptr;
    OSStatus (*setData)(AudioObjectID, const AudioObjectPropertyAddress*, UInt32,
                        const void*, UInt32, const void*) = nullptr;
    OSStatus (*createIOProc)(AudioDeviceID, AudioDeviceIOProc, void*, AudioDeviceIOProcID*) = nullptr;
    OSStatus (*destroyIOProc)(AudioDeviceID, AudioDeviceIOProcID) = nullptr;
    OSStatus (*startDevice)(AudioDeviceID, AudioDeviceIOProcID) = nullptr;
    OSStatus (*stopDevice)(AudioDeviceID, AudioDeviceIOProcID) = nullptr;
};
static UFRCoreAudioAPI& ufr_coreaudio_api()
{
    static UFRCoreAudioAPI* api = [] {
        auto* value = new UFRCoreAudioAPI;
        value->library = dlopen("/System/Library/Frameworks/CoreAudio.framework/CoreAudio", RTLD_LAZY | RTLD_LOCAL);
        if (value->library) {
            value->getSize = (decltype(value->getSize))dlsym(value->library, "AudioObjectGetPropertyDataSize");
            value->getData = (decltype(value->getData))dlsym(value->library, "AudioObjectGetPropertyData");
            value->setData = (decltype(value->setData))dlsym(value->library, "AudioObjectSetPropertyData");
            value->createIOProc = (decltype(value->createIOProc))dlsym(value->library, "AudioDeviceCreateIOProcID");
            value->destroyIOProc = (decltype(value->destroyIOProc))dlsym(value->library, "AudioDeviceDestroyIOProcID");
            value->startDevice = (decltype(value->startDevice))dlsym(value->library, "AudioDeviceStart");
            value->stopDevice = (decltype(value->stopDevice))dlsym(value->library, "AudioDeviceStop");
        }
        return value;
    }();
    return *api;
}
static bool ufr_coreaudio_pcm_format(const AudioStreamBasicDescription& format)
{
    bool planar = format.mFormatFlags & kAudioFormatFlagIsNonInterleaved;
    return format.mSampleRate == 48000 && format.mFormatID == kAudioFormatLinearPCM &&
           (format.mFormatFlags & kAudioFormatFlagIsFloat) &&
           !(format.mFormatFlags & kAudioFormatFlagIsBigEndian) &&
           format.mBitsPerChannel == 32 && format.mChannelsPerFrame == 4 &&
           format.mFramesPerPacket == 1 && format.mBytesPerFrame == (planar ? 4u : 16u) &&
           format.mBytesPerPacket == format.mBytesPerFrame;
}
static uint32_t ufr_coreaudio_device()
{
    auto& api = ufr_coreaudio_api();
    if (!api.getSize || !api.getData) return UINT32_MAX;
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                          kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (api.getSize(kAudioObjectSystemObject, &address, 0, nullptr, &size, nullptr) != noErr ||
        size < sizeof(AudioDeviceID) || size > 4096) return UINT32_MAX;
    std::vector<AudioDeviceID> devices(size / sizeof(AudioDeviceID));
    if (api.getData(kAudioObjectSystemObject, &address, 0, nullptr, &size, devices.data()) != noErr)
        return UINT32_MAX;
    for (AudioDeviceID device : devices) {
        CFStringRef name = nullptr;
        UInt32 nameSize = sizeof(name);
        AudioObjectPropertyAddress nameAddress = {kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
                                                  kAudioObjectPropertyElementMain};
        if (api.getData(device, &nameAddress, 0, nullptr, &nameSize, &name) != noErr || !name) continue;
        bool match = CFStringFind(name, CFSTR("DualSense"), kCFCompareCaseInsensitive).location != kCFNotFound;
        CFRelease(name);
        if (!match) continue;
        AudioObjectPropertyAddress streamAddress = {kAudioDevicePropertyStreamConfiguration,
            kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain};
        UInt32 streamSize = 0;
        if (api.getSize(device, &streamAddress, 0, nullptr, &streamSize, nullptr) != noErr ||
            streamSize < sizeof(AudioBufferList) || streamSize > 64 * 1024) continue;
        std::vector<uint8_t> storage(streamSize);
        auto* list = (AudioBufferList*)storage.data();
        if (api.getData(device, &streamAddress, 0, nullptr, &streamSize, list) != noErr) continue;
        uint32_t channels = 0;
        for (UInt32 i = 0; i < list->mNumberBuffers; ++i) channels += list->mBuffers[i].mNumberChannels;
        if (channels != 4) continue;
        AudioStreamBasicDescription format{};
        UInt32 formatSize = sizeof(format);
        AudioObjectPropertyAddress formatAddress = {kAudioDevicePropertyStreamFormat,
            kAudioObjectPropertyScopeOutput,kAudioObjectPropertyElementMain};
        if (api.getData(device,&formatAddress,0,nullptr,&formatSize,&format) == noErr &&
            formatSize == sizeof(format) && ufr_coreaudio_pcm_format(format)) return device;
    }
    return UINT32_MAX;
}

// PC's Motion sink can feed the DualSense audio haptics path, while the iOS
// build only exposes a CoreHaptics sink. Keep a small, lock-free PCM ring and
// feed the DualSense's own CoreAudio output when that path is available.
static constexpr uint64_t kUFRHapticsFrames = 1u << 17;
static constexpr uint64_t kUFRHapticsMask = kUFRHapticsFrames - 1;
static constexpr uint64_t kUFRHapticsSpeakerFrames = 1u << 15;
static constexpr uint64_t kUFRHapticsSpeakerMask = kUFRHapticsSpeakerFrames - 1;
struct UFRHapticsRuntime {
    std::mutex lifecycle;
    uint64_t epoch = 0; // HAL-owned after start; invalidate audio across focus/selection changes
    std::vector<float> ring;
    std::vector<float> speakerRing;
    std::atomic<uint64_t> write{0}, read{0};
    std::atomic<uint64_t> pushed{0}, rendered{0}, dropped{0};
    std::atomic<uint64_t> speakerWrite{0}, speakerRead{0};
    std::atomic<uint64_t> speakerPushed{0}, speakerRendered{0}, speakerDropped{0};
    std::atomic<uint64_t> generation{0};
    std::atomic<uint32_t> producers{0};
    std::atomic<uint32_t> sourceChannels{0}, outputChannels{0};
    std::atomic<uint32_t> speakerChannels{0};
    std::atomic<uint64_t> engineCalls{0}, engineMainFrames{0}, engineAuxFrames{0};
    std::atomic<int> state{0}; // 0 idle, 1 failed, 2 running
    std::atomic<double> lastAttempt{-10};
    bool hapticsEnabled = false, speakerEnabled = false;
    float outputVolume = -1.f;
    int outputMute = -1;
    uint32_t device = 0;
    AudioDeviceIOProcID proc = nullptr;
};
static UFRHapticsRuntime& ufr_haptics_runtime()
{
    static UFRHapticsRuntime* value = new UFRHapticsRuntime;
    return *value;
}
static void ufr_haptics_stop();
// The Wwise audio thread never waits for the control thread. Disconnect first
// closes this gate, then drains accepted producers before restarting the HAL.
// The generation check also rejects a producer suspended before its increment.
struct UFRHapticsProducer {
    UFRHapticsRuntime& rt;
    bool accepted;
    explicit UFRHapticsProducer(UFRHapticsRuntime& value):rt(value) {
        // These three gate atomics share the SC order with stop's close/drain:
        // either stop sees this increment or this producer sees the closure.
        uint64_t generation=rt.generation.load(std::memory_order_seq_cst);
        rt.producers.fetch_add(1,std::memory_order_seq_cst);
        accepted=rt.state.load(std::memory_order_seq_cst)==2 &&
            generation==rt.generation.load(std::memory_order_seq_cst);
        if (!accepted) rt.producers.fetch_sub(1,std::memory_order_seq_cst);
    }
    ~UFRHapticsProducer() {if (accepted) rt.producers.fetch_sub(1,std::memory_order_seq_cst);}
    explicit operator bool() const {return accepted;}
    UFRHapticsProducer(const UFRHapticsProducer&)=delete;
};
static OSStatus ufr_haptics_io_proc(AudioObjectID, const AudioTimeStamp*, const AudioBufferList*,
                                    const AudioTimeStamp*, AudioBufferList* output,
                                    const AudioTimeStamp*, void*)
{
    auto& rt = ufr_haptics_runtime();
    if (!output || !output->mNumberBuffers || rt.ring.empty()) return noErr;
    size_t frames = SIZE_MAX;
    uint32_t outputChannels = 0;
    for (UInt32 i = 0; i < output->mNumberBuffers; ++i) {
        const auto& buffer = output->mBuffers[i];
        if (!buffer.mData || !buffer.mNumberChannels) return noErr;
        size_t count = buffer.mDataByteSize / (size_t(buffer.mNumberChannels) * sizeof(float));
        frames = std::min(frames, count);
        outputChannels += buffer.mNumberChannels;
    }
    if (!frames || frames == SIZE_MAX) return noErr;
    // A stereo audio endpoint cannot carry the independent speaker and motor
    // pairs. Never send the haptic waveform to its audible front channels.
    if (outputChannels != 4) {
        for (UInt32 b = 0; b < output->mNumberBuffers; ++b)
            memset(output->mBuffers[b].mData,0,output->mBuffers[b].mDataByteSize);
        return noErr;
    }
    uint8_t policy = g_dsPcmPolicy.load(std::memory_order_acquire);
    uint64_t epoch = g_dsPcmEpoch.load(std::memory_order_acquire);
    bool flush = epoch != rt.epoch;
    rt.epoch = epoch;
    if (flush || !rt.hapticsEnabled || (policy & 7) != 7)
        rt.read.store(rt.write.load(std::memory_order_acquire),std::memory_order_release);
    if (flush || !rt.speakerEnabled || (policy & 5) != 5)
        rt.speakerRead.store(rt.speakerWrite.load(std::memory_order_acquire),std::memory_order_release);
    uint64_t available = rt.write.load(std::memory_order_acquire) - rt.read.load(std::memory_order_acquire);
    if (available > kUFRHapticsFrames) available = kUFRHapticsFrames;
    uint64_t take = rt.hapticsEnabled && (policy & 7) == 7 ? std::min<uint64_t>(available, frames) : 0;
    uint64_t speakerAvailable = rt.speakerRing.empty() ? 0 :
        rt.speakerWrite.load(std::memory_order_acquire) - rt.speakerRead.load(std::memory_order_acquire);
    if (speakerAvailable > kUFRHapticsSpeakerFrames) speakerAvailable = kUFRHapticsSpeakerFrames;
    uint64_t speakerTake = rt.speakerEnabled && (policy & 5) == 5 ? std::min<uint64_t>(speakerAvailable, frames) : 0;
    auto* ring = rt.ring.data();
    auto* speaker = rt.speakerRing.empty() ? nullptr : rt.speakerRing.data();
    float outputPeak = 0.f, speakerPeak = 0.f;
    for (size_t frame = 0; frame < frames; ++frame) {
        float left = 0, right = 0, speakerLeft = 0, speakerRight = 0;
        if (frame < take) {
            uint64_t index = (rt.read.load(std::memory_order_relaxed) + frame) & kUFRHapticsMask;
            left = ring[index * 2];
            right = ring[index * 2 + 1];
        }
        if (speaker && frame < speakerTake) {
            uint64_t index = (rt.speakerRead.load(std::memory_order_relaxed) + frame) & kUFRHapticsSpeakerMask;
            speakerLeft = speaker[index * 2];
            speakerRight = speaker[index * 2 + 1];
        }
        uint32_t channelOffset = 0;
        for (UInt32 b = 0; b < output->mNumberBuffers; ++b) {
            auto& buffer = output->mBuffers[b];
            auto* samples = (float*)buffer.mData;
            for (UInt32 channel = 0; channel < buffer.mNumberChannels; ++channel) {
                // DualSense USB presents four channels: front L/R are the
                // controller speaker, rear L/R are the voice-coil haptics.
                uint32_t outputChannel = channelOffset + channel;
                float value = outputChannel == 0 ? speakerLeft : outputChannel == 1 ? speakerRight :
                              outputChannel == 2 ? left : outputChannel == 3 ? right : 0.f;
                if (outputChannel == 2 || outputChannel == 3)
                    outputPeak = std::max(outputPeak, std::fabs(value));
                if (outputChannel < 2) speakerPeak = std::max(speakerPeak, std::fabs(value));
                samples[frame * buffer.mNumberChannels + channel] = value;
            }
            channelOffset += buffer.mNumberChannels;
        }
    }
    rt.read.store(rt.read.load(std::memory_order_relaxed) + take, std::memory_order_release);
    rt.speakerRead.store(rt.speakerRead.load(std::memory_order_relaxed) + speakerTake, std::memory_order_release);
    rt.outputChannels.store(outputChannels, std::memory_order_relaxed);
    float previousPeak = g_hapticsOutputPeak.load(std::memory_order_relaxed);
    while (outputPeak > previousPeak &&
           !g_hapticsOutputPeak.compare_exchange_weak(previousPeak, outputPeak, std::memory_order_relaxed)) {}
    previousPeak = g_hapticsSpeakerOutputPeak.load(std::memory_order_relaxed);
    while (speakerPeak > previousPeak &&
           !g_hapticsSpeakerOutputPeak.compare_exchange_weak(previousPeak, speakerPeak, std::memory_order_relaxed)) {}
    rt.rendered.store(rt.rendered.load(std::memory_order_relaxed) + frames, std::memory_order_relaxed);
    rt.speakerRendered.store(rt.speakerRendered.load(std::memory_order_relaxed) + speakerTake, std::memory_order_relaxed);
    return noErr;
}
static void ufr_haptics_push_pcm(void* self, void* buffer, float gainStart, float gainEnd)
{
    auto& rt = ufr_haptics_runtime();
    UFRHapticsProducer producer(rt);
    if (!producer || rt.ring.empty() || !self || !buffer) return;
    // AkAudioBuffer: channel config +8, max frames +16, valid frames +18.
    // Motion self+0x20/+0x24 describe CoreHaptics envelope subdivisions;
    // using them here drops/reorders the waveform even with a working hook.
    uint32_t channels = *(uint8_t*)((char*)buffer + 8);
    uint32_t frames = *(uint16_t*)((char*)buffer + 0x10);
    uint32_t supplied = *(uint16_t*)((char*)buffer + 0x12);
    if (channels < 1 || channels > 8 || frames < 1 || frames > 4096) return;
    if (supplied > frames || !std::isfinite(gainStart) || !std::isfinite(gainEnd)) return;
    const float* data = *(const float**)buffer;
    if (!data || !frames) return;
    uint64_t write = rt.write.load(std::memory_order_relaxed);
    uint64_t read = rt.read.load(std::memory_order_acquire);
    if (write < read || write - read + frames > kUFRHapticsFrames) {
        rt.dropped.fetch_add(frames, std::memory_order_relaxed);
        return;
    }
    auto* ring = rt.ring.data();
    // PC AkQuadAudioHapticsSink ramps over ValidFrames. MaxFrames still
    // determines the plane stride and the queued block length.
    const float gainStep = supplied ? (gainEnd - gainStart) / float(supplied) : 0.f;
    float peak = 0.f;
    for (uint32_t channel = 0; channel < channels; ++channel) {
        const float* samples = data + size_t(channel) * frames;
        float gain = gainStart;
        for (uint32_t frame = 0; frame < frames; ++frame) {
            float sample = 0.f;
            if (frame < supplied) {
                if (std::isfinite(samples[frame])) sample = samples[frame] * gain;
                gain += gainStep;
            }
            peak = std::max(peak, std::fabs(sample));
            if (channel < 2) {
                uint64_t index = (write + frame) & kUFRHapticsMask;
                ring[index * 2 + channel] = sample;
            }
        }
    }
    if (channels == 1) {
        // A mono sink feeds the same waveform to both voice-coil channels.
        for (uint32_t frame = 0; frame < frames; ++frame) {
            uint64_t index = (write + frame) & kUFRHapticsMask;
            ring[index * 2 + 1] = ring[index * 2];
        }
    }
    rt.sourceChannels.store(channels, std::memory_order_relaxed);
    rt.write.store(write + frames, std::memory_order_release);
    rt.pushed.fetch_add(frames, std::memory_order_relaxed);
    g_hapticsRealPcmFrames.fetch_add(frames, std::memory_order_relaxed);
    float previous = g_hapticsPcmPeak.load(std::memory_order_relaxed);
    while (peak > previous && !g_hapticsPcmPeak.compare_exchange_weak(previous, peak, std::memory_order_relaxed)) {}
}
// Called only by the identified No_Output/Controller_Speaker secondary sink.
// The original iOS Init binds this top-level bus to plugin181; the bridge
// preserves its authored contents instead of copying an unrelated system mix.
static void ufr_haptics_push_speaker_pcm(void* buffer, float gainStart, float gainEnd)
{
    auto& rt = ufr_haptics_runtime();
    UFRHapticsProducer producer(rt);
    if (!producer || !buffer || !rt.speakerEnabled || rt.speakerRing.empty()) return;
    uint32_t channels = *(uint8_t*)((char*)buffer + 8);
    uint32_t frames = *(uint16_t*)((char*)buffer + 16), valid = *(uint16_t*)((char*)buffer + 18);
    const float* data = *(const float**)buffer;
    if (!data || channels < 1 || channels > 2 || !frames || frames > 4096 || valid > frames ||
        !std::isfinite(gainStart) || !std::isfinite(gainEnd)) return;
    uint64_t write = rt.speakerWrite.load(std::memory_order_relaxed), read = rt.speakerRead.load(std::memory_order_acquire);
    if (write < read || write - read + frames > kUFRHapticsSpeakerFrames) {
        rt.speakerDropped.fetch_add(frames, std::memory_order_relaxed); return;
    }
    // PC matched stereo ramps over MaxFrames. The shared HAL clock also needs
    // the silent tail so the next speaker block stays aligned with Motion.
    float step = (gainEnd - gainStart) / float(frames);
    float peak = 0.f;
    for (uint32_t i = 0; i < frames; ++i) {
        float gain = gainStart + step * float(i);
        for (uint32_t c = 0; c < 2; ++c) {
            float sample = i < valid ? data[(channels == 2 ? size_t(c) * frames : 0) + i] * gain : 0.f;
            if (!std::isfinite(sample)) sample = 0.f;
            rt.speakerRing[((write + i) & kUFRHapticsSpeakerMask) * 2 + c] = sample;
            peak = std::max(peak,std::fabs(sample));
        }
    }
    rt.speakerChannels.store(channels, std::memory_order_relaxed);
    rt.speakerWrite.store(write + frames, std::memory_order_release);
    rt.speakerPushed.fetch_add(frames, std::memory_order_relaxed);
    float previous = g_hapticsSpeakerPeak.load(std::memory_order_relaxed);
    while (peak > previous && !g_hapticsSpeakerPeak.compare_exchange_weak(previous,peak,std::memory_order_relaxed)) {}
}
static void ufr_haptics_push_silence(bool speaker, uint32_t frames)
{
    auto& rt=ufr_haptics_runtime();
    UFRHapticsProducer producer(rt);
    if (!producer || !frames || frames>4096) return;
    auto& ring=speaker?rt.speakerRing:rt.ring;
    auto& writeCounter=speaker?rt.speakerWrite:rt.write;
    auto& readCounter=speaker?rt.speakerRead:rt.read;
    auto& pushed=speaker?rt.speakerPushed:rt.pushed;
    auto& dropped=speaker?rt.speakerDropped:rt.dropped;
    uint64_t capacity=speaker?kUFRHapticsSpeakerFrames:kUFRHapticsFrames;
    if (ring.size()!=capacity*2) return;
    uint64_t write=writeCounter.load(std::memory_order_relaxed),read=readCounter.load(std::memory_order_acquire);
    if (write<read || write-read+frames>capacity) { dropped.fetch_add(frames);return; }
    for (uint32_t i=0;i<frames;++i) {
        uint64_t index=(write+i)&(capacity-1);
        ring[index*2]=ring[index*2+1]=0.f;
    }
    writeCounter.store(write+frames,std::memory_order_release);
    pushed.fetch_add(frames,std::memory_order_relaxed);
}
static bool ufr_coreaudio_enable_output(uint32_t device, UFRHapticsRuntime& rt)
{
    auto& api = ufr_coreaudio_api();
    if (!api.getData || !api.setData || !device) return false;
    AudioObjectPropertyAddress volumeAddress = {kAudioDevicePropertyVolumeScalar,
        kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
    AudioObjectPropertyAddress muteAddress = {kAudioDevicePropertyMute,
        kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
    Float32 before = -1.f;
    UInt32 volumeSize = sizeof(before);
    if (api.getData(device, &volumeAddress, 0, nullptr, &volumeSize, &before) != noErr)
        before = -1.f;
    UInt32 mute = 0;
    UInt32 muteSize = sizeof(mute);
    OSStatus muteRead = api.getData(device, &muteAddress, 0, nullptr, &muteSize, &mute);
    Float32 target = 1.f;
    UInt32 targetMute = 0;
    OSStatus volumeSet = api.setData(device, &volumeAddress, 0, nullptr, sizeof(target), &target);
    OSStatus muteSet = api.setData(device, &muteAddress, 0, nullptr, sizeof(targetMute), &targetMute);
    Float32 after = before;
    volumeSize = sizeof(after);
    if (api.getData(device, &volumeAddress, 0, nullptr, &volumeSize, &after) != noErr) after = -1.f;
    UInt32 afterMute = mute;
    muteSize = sizeof(afterMute);
    if (api.getData(device, &muteAddress, 0, nullptr, &muteSize, &afterMute) != noErr) afterMute = 0;
    rt.outputVolume = after;
    rt.outputMute = int(afterMute);
    ULog("[HID-haptics] DualSense output volume before=%.3f after=%.3f muteRead=0x%x muteSet=0x%x volumeSet=0x%x",
         before, after, (unsigned)muteRead, (unsigned)muteSet, (unsigned)volumeSet);
    return after > .01f && afterMute == 0;
}
static void ufr_haptics_tick()
{
    auto& rt = ufr_haptics_runtime();
    std::lock_guard<std::mutex> lifecycle(rt.lifecycle);
    if ((!cfg_hid_haptics_pcm() && !cfg_hid_speaker()) ||
        rt.state.load(std::memory_order_acquire) == 2 ||
        (!g_dsMotionPcmReady.load(std::memory_order_acquire) &&
         !g_audioSpeakerSourceActive.load(std::memory_order_acquire)) ||
        !g_dsConnected.load(std::memory_order_acquire) || g_hid.transport != ufrds::Transport::USB) return;
    double now = since_start();
    double last = rt.lastAttempt.load(std::memory_order_acquire);
    if (now < last || now - last < 3) return;
    rt.lastAttempt.store(now, std::memory_order_release);
    auto& api = ufr_coreaudio_api();
    if (!api.createIOProc || !api.destroyIOProc || !api.startDevice || !api.stopDevice) return;
    uint32_t device = ufr_coreaudio_device();
    if (device == UINT32_MAX || !device) {
        rt.state.store(1, std::memory_order_release);
        ULog("[HID-haptics] DualSense CoreAudio device unavailable");
        return;
    }
    rt.hapticsEnabled = cfg_hid_haptics_pcm() != 0;
    rt.speakerEnabled = cfg_hid_speaker() != 0;
    if (rt.ring.empty()) rt.ring.assign(kUFRHapticsFrames * 2, 0.f);
    if (rt.speakerRing.empty()) rt.speakerRing.assign(kUFRHapticsSpeakerFrames * 2, 0.f);
    if (!ufr_coreaudio_enable_output(device, rt))
        ULog("[HID-haptics] DualSense output volume could not be raised; continuing with current control");
    // Producer counters remain monotonic across restarts. Discard the old
    // queue only while the HAL is inactive and all accepted producers drained.
    rt.read.store(rt.write.load(std::memory_order_acquire), std::memory_order_release);
    rt.speakerRead.store(rt.speakerWrite.load(std::memory_order_acquire), std::memory_order_release);
    rt.epoch = g_dsPcmEpoch.load(std::memory_order_acquire);
    rt.proc = nullptr;
    rt.device = device;
    OSStatus created = api.createIOProc(device, ufr_haptics_io_proc, &rt, &rt.proc);
    OSStatus started = created == noErr && rt.proc ? api.startDevice(device, rt.proc) : created;
    if (created != noErr || started != noErr || !rt.proc) {
        if (rt.proc && api.destroyIOProc) api.destroyIOProc(device, rt.proc);
        rt.proc = nullptr;
        rt.state.store(1, std::memory_order_release);
        ULog("[HID-haptics] CoreAudio output start failed device=%u create=0x%x start=0x%x",
             device, (unsigned)created, (unsigned)started);
        return;
    }
    rt.state.store(2, std::memory_order_seq_cst);
    g_dsPcmHardwareEpoch.fetch_add(1, std::memory_order_release);
    ULog("[HID-haptics] CoreAudio haptics output started device=%u ring=%llu frames speakerRing=%llu",
         device, (unsigned long long)kUFRHapticsFrames, (unsigned long long)kUFRHapticsSpeakerFrames);
}
static void ufr_haptics_stop()
{
    auto& rt = ufr_haptics_runtime();
    std::lock_guard<std::mutex> lifecycle(rt.lifecycle);
    rt.state.store(0, std::memory_order_seq_cst);
    rt.generation.fetch_add(1,std::memory_order_seq_cst);
    while (rt.producers.load(std::memory_order_seq_cst)) usleep(50);
    auto& api = ufr_coreaudio_api();
    if (rt.proc && rt.device && api.stopDevice) api.stopDevice(rt.device, rt.proc);
    if (rt.proc && rt.device && api.destroyIOProc) api.destroyIOProc(rt.device, rt.proc);
    rt.proc = nullptr;
    rt.state.store(0, std::memory_order_seq_cst);
    // Keep the preallocated ring so the audio thread never observes a
    // reallocation while a callback is still draining.
}

static bool ufr_hid_send_report(const ufrds::Report& report)
{
    if (!g_hid.device || !g_hid.api.setReport) { g_dsOutputReady.store(false, std::memory_order_release); return false; }
    int32_t result = g_hid.api.setReport(g_hid.device, 1, report.bytes[0], report.bytes.data(), (CFIndex)report.length);
    if (result) {
        g_dsOutputReady.store(false, std::memory_order_release);
        ++g_hid.writeErrors;
        g_hid.retryAfter = since_start() + 1;
        if (g_hid.writeErrors <= 3 || g_hid.writeErrors % 60 == 0)
            ULog("[HID] output report=0x%02X length=%zu failed=0x%08X errors=%llu", report.bytes[0], report.length,
                 (unsigned)result, (unsigned long long)g_hid.writeErrors);
        return false;
    }
    if (report.bytes[0] == 0x02 && ((report.bytes[1] & 0xf0) || (report.bytes[2] & ufrds::kValidFlag1AudioControl2)))
        g_hid.lastUsbAudioReport = report;
    ++g_hid.writes;
    g_dsOutputReady.store(true, std::memory_order_release);
    return true;
}
static bool ufr_hid_write(const ufrds::Output& output)
{
    // SDL restores audio haptics as soon as classic motor amplitudes reach
    // zero. Keeping the previous motor mode here mutes PCM indefinitely.
    bool updateMotors = output.leftMotor || output.rightMotor;
    uint32_t volume=g_dsSpeakerVolume.load(std::memory_order_acquire);
    ufrds::Report report;
    if (cfg_hid_speaker()) {
        auto audio=ufrds::speakerAudioControl();
        audio.setVolumeGain(uint8_t(volume), g_dsHeadphoneVolume.load(std::memory_order_acquire),
                            g_dsMicrophoneVolume.load(std::memory_order_acquire));
        audio.setOutputPath(g_hid.audioPath);
        report=ufrds::report(g_hid.transport,output,g_hid.sequence++,updateMotors,audio);
    } else report=ufrds::report(g_hid.transport,output,g_hid.sequence++,updateMotors,false);
    if (!ufr_hid_send_report(report)) return false;
    if (!g_hid.sent) ULog("[HID] output ready report=0x%02X length=%zu result=0; game motors/triggers and PC audio control", report.bytes[0], report.length);
    g_hid.last = output; g_hid.lastSend = since_start(); g_hid.sent = true;
    g_hid.speakerVolume=volume;g_hid.sentAudioPath=g_hid.audioPath;
    g_hid.sentVolumeGainSequence=g_dsVolumeGainSequence.load(std::memory_order_acquire);
    return true;
}
static void ufr_hid_pcm_tick(double now, const ufrds::Output& output)
{
    uint8_t policy = g_dsPcmPolicy.load(std::memory_order_acquire);
    bool motion = cfg_hid_haptics_pcm() && g_dsMotionPcmReady.load(std::memory_order_acquire) && (policy & 7) == 7;
    bool speaker = cfg_hid_speaker() && g_audioSpeakerSourceActive.load(std::memory_order_acquire) && (policy & 5) == 5;
    bool qualified = g_hid.device && g_dsConnected.load(std::memory_order_acquire) &&
        g_hid.transport == ufrds::Transport::USB && ufr_haptics_runtime().state.load(std::memory_order_acquire) == 2 &&
        g_hid.lastInput >= 0 && now - g_hid.lastInput <= 1 && (motion || speaker);
    // Never take the actuator mode away from an authored classic motor event.
    // Returning from that event must re-arm PCM immediately, even inside 250ms.
    if (!qualified || output.leftMotor || output.rightMotor) { g_hid.pcmArmed = false; return; }
    uint64_t epoch = g_dsPcmHardwareEpoch.load(std::memory_order_acquire);
    if (g_hid.pcmArmed && g_hid.pcmHardwareEpoch == epoch && now >= g_hid.lastPcmSend && now - g_hid.lastPcmSend < .25) return;
    if (now < g_hid.retryAfter || !ufr_hid_send_report(ufrds::audioPcmEnable())) return;
    g_hid.pcmArmed = true; g_hid.lastPcmSend = now; g_hid.pcmHardwareEpoch = epoch;
    ++g_hid.pcmPowerRefreshes;
}
static void ufr_hid_attach(void*, int32_t result, void*, void* device)
{
    if (result || !device || g_hid.device || g_hid.stopping) return;
    CFTypeRef value = g_hid.api.property(device, CFSTR("Transport"));
    if (!value || CFGetTypeID(value) != CFStringGetTypeID()) return;
    if (CFEqual(value, CFSTR("USB"))) g_hid.transport = ufrds::Transport::USB;
    else if (CFEqual(value, CFSTR("Bluetooth"))) g_hid.transport = ufrds::Transport::Bluetooth;
    else { ULog("[HID] unsupported DualSense transport; device skipped"); return; }
    int32_t opened = g_hid.api.deviceOpen(device, 0);
    if (opened) { ULog("[HID] non-exclusive device open failed=0x%08X; will retry", (unsigned)opened); return; }
    CFRetain(device); g_hid.device = device;
    g_dsOutputReady.store(false, std::memory_order_release);
    g_hid.lastInput = -1; g_hid.sent = false; g_hid.retryAfter = 0; g_hid.sequence = 0;
    g_hid.pcmArmed = false;
    g_dsInputSnapshot.store(0, std::memory_order_release);
    g_dsMenuSnapshot.store(0, std::memory_order_release);
    ufr_ds_touchpad_mailbox().reset();
    g_dsPhysicalButtons.store(0, std::memory_order_release);
    g_hid.input = {};
    g_dsCurrentMotionKnown.store(false, std::memory_order_release);
    for (auto& value : g_dsCurrentGyro) value.store(0, std::memory_order_release);
    for (auto& value : g_dsCurrentAccel) value.store(0, std::memory_order_release);
    for (auto& value : g_dsGyroOffset) value.store(0, std::memory_order_release);
    for (auto& value : g_dsAccelOffset) value.store(0, std::memory_order_release);
    g_dsMotionSensorEnabled.store(true, std::memory_order_release);
    g_dsJackKnown.store(-1, std::memory_order_release); g_dsJackConnected.store(0, std::memory_order_release);
    g_dsMicKnown.store(-1, std::memory_order_release); g_dsMicMuted.store(0, std::memory_order_release);
    g_dsBatteryKnown.store(-1, std::memory_order_release); g_dsBatteryLevel.store(0, std::memory_order_release);
    g_dsBatteryCharging.store(0, std::memory_order_release);
    g_hid.audioPath=3;g_dsAudioPathRequested.store(3, std::memory_order_release);g_dsAudioPathExplicit.store(false, std::memory_order_release);g_dsSpeakerVolume.store(127, std::memory_order_release);
    g_dsHeadphoneVolume.store(127, std::memory_order_release);g_dsMicrophoneVolume.store(0, std::memory_order_release);
    g_hid.sentAudioPath=0xff;g_hid.speakerVolume=UINT32_MAX;g_hid.sentVolumeGainSequence=0;
    g_dsConnected.store(true, std::memory_order_release);
    ULog("[HID] DualSense connected transport=%s; normal game input remains available",
         g_hid.transport == ufrds::Transport::USB ? "USB" : "Bluetooth");
    ufr_hid_write({});
}
static void ufr_hid_detach(void*, int32_t, void*, void* device)
{
    if (!g_hid.device || g_hid.device != device) return;
    g_dsConnected.store(false, std::memory_order_release);
    g_hid.lastUsbAudioReport.length = 0;
    g_hid.pcmArmed = false;
    g_dsOutputReady.store(false, std::memory_order_release);
    g_dsInputSnapshot.store(0, std::memory_order_release);
    g_dsMenuSnapshot.store(0, std::memory_order_release);
    ufr_ds_touchpad_mailbox().reset();
    g_dsPhysicalButtons.store(0, std::memory_order_release);
    g_hid.input = {};
    g_dsCurrentMotionKnown.store(false, std::memory_order_release);
    for (auto& value : g_dsCurrentGyro) value.store(0, std::memory_order_release);
    for (auto& value : g_dsCurrentAccel) value.store(0, std::memory_order_release);
    for (auto& value : g_dsGyroOffset) value.store(0, std::memory_order_release);
    for (auto& value : g_dsAccelOffset) value.store(0, std::memory_order_release);
    g_dsJackKnown.store(-1, std::memory_order_release); g_dsMicKnown.store(-1, std::memory_order_release);
    g_dsBatteryKnown.store(-1, std::memory_order_release);
    g_dsMotionSensorEnabled.store(true, std::memory_order_release);
    g_dsAudioPathRequested.store(3, std::memory_order_release); g_dsAudioPathExplicit.store(false, std::memory_order_release);
    g_hid.audioPath=3; g_hid.speakerVolume=UINT32_MAX; g_hid.sentAudioPath=0xff; g_hid.sentVolumeGainSequence=0;
    g_dsHeadphoneVolume.store(127, std::memory_order_release); g_dsMicrophoneVolume.store(0, std::memory_order_release);
    g_dsMotionPcmReady.store(false, std::memory_order_release); g_audioSpeakerSourceActive.store(false, std::memory_order_release);
    g_audioSpeakerOutput.store(0, std::memory_order_release); g_audioSpeakerOutputState.store(0, std::memory_order_release);
    g_audioSpeakerMappedDevice.store(UINT32_MAX, std::memory_order_release); g_audioSpeakerOutputDevice.store(UINT32_MAX, std::memory_order_release);
    g_dsPcmHardwareEpoch.fetch_add(1, std::memory_order_release);
    ufr_haptics_stop();
    { std::lock_guard<std::mutex> guard(g_dsMutex); g_dsRequests.clear(); }
    g_hid.api.deviceClose(g_hid.device, 0);
    CFRelease(g_hid.device); g_hid.device = nullptr; g_hid.sent = false;
    ULog("[HID] DualSense disconnected; requests cleared; waiting for reconnect");
}
static void ufr_hid_input(void*, int32_t result, void* sender, uint32_t type, uint32_t reportID, uint8_t* bytes, CFIndex length)
{
    if (result || sender != g_hid.device || type != 0 || length <= 0 || g_hid.stopping) return;
    ufrds::Input parsed;
    if (!ufrds::input(g_hid.transport, reportID, bytes, (size_t)length, parsed)) { ++g_hid.invalidInputs; return; }
    if (!g_dsMotionSensorEnabled.load(std::memory_order_acquire)) parsed.motionKnown = false;
    else if (parsed.motionKnown) {
        parsed.gyro.x = int16_t(std::clamp<int32_t>(int32_t(parsed.gyro.x) - g_dsGyroOffset[0].load(std::memory_order_acquire), -32768, 32767));
        parsed.gyro.y = int16_t(std::clamp<int32_t>(int32_t(parsed.gyro.y) - g_dsGyroOffset[1].load(std::memory_order_acquire), -32768, 32767));
        parsed.gyro.z = int16_t(std::clamp<int32_t>(int32_t(parsed.gyro.z) - g_dsGyroOffset[2].load(std::memory_order_acquire), -32768, 32767));
        parsed.accel.x = int16_t(std::clamp<int32_t>(int32_t(parsed.accel.x) - g_dsAccelOffset[0].load(std::memory_order_acquire), -32768, 32767));
        parsed.accel.y = int16_t(std::clamp<int32_t>(int32_t(parsed.accel.y) - g_dsAccelOffset[1].load(std::memory_order_acquire), -32768, 32767));
        parsed.accel.z = int16_t(std::clamp<int32_t>(int32_t(parsed.accel.z) - g_dsAccelOffset[2].load(std::memory_order_acquire), -32768, 32767));
    }
    if (parsed.motionKnown) {
        g_dsCurrentMotionKnown.store(true, std::memory_order_release);
        g_dsCurrentGyro[0].store(parsed.gyro.x, std::memory_order_release);
        g_dsCurrentGyro[1].store(parsed.gyro.y, std::memory_order_release);
        g_dsCurrentGyro[2].store(parsed.gyro.z, std::memory_order_release);
        g_dsCurrentAccel[0].store(parsed.accel.x, std::memory_order_release);
        g_dsCurrentAccel[1].store(parsed.accel.y, std::memory_order_release);
        g_dsCurrentAccel[2].store(parsed.accel.z, std::memory_order_release);
    } else g_dsCurrentMotionKnown.store(false, std::memory_order_release);
    if (parsed.jackKnown) {
        if (!g_dsAudioPathExplicit.load(std::memory_order_acquire)) g_hid.audioPath=parsed.jackConnected?0:3;
        g_dsJackKnown.store(1, std::memory_order_release); g_dsJackConnected.store(parsed.jackConnected, std::memory_order_release);
    }
    if (parsed.micKnown) {
        g_dsMicKnown.store(1, std::memory_order_release); g_dsMicMuted.store(parsed.micMuted, std::memory_order_release);
    }
    if (parsed.battery.known) {
        g_dsBatteryKnown.store(1, std::memory_order_release); g_dsBatteryLevel.store(parsed.battery.level, std::memory_order_release);
        g_dsBatteryCharging.store(parsed.battery.charging, std::memory_order_release);
    }
    if (!g_hid.inputs) ULog("[HID] input ready report=0x%02X length=%ld L2=%u R2=%u", reportID, (long)length, parsed.leftTrigger, parsed.rightTrigger);
    uint8_t oldAxes[] = {g_hid.input.leftTrigger, g_hid.input.rightTrigger};
    uint8_t axes[] = {parsed.leftTrigger, parsed.rightTrigger};
    for (unsigned i = 0; i < 2; ++i) {
        g_hid.triggerPeaks[i] = std::max(g_hid.triggerPeaks[i], axes[i]);
        if (oldAxes[i] <= 16 && axes[i] > 16) {
            ++g_hid.triggerPresses[i];
        }
    }
    if ((parsed.buttons & 0x10) && !(g_hid.input.buttons & 0x10)) {
        ++g_hid.squarePresses;
    }
    uint32_t menuChanged = (g_hid.input.buttons ^ parsed.buttons) & 0x3000;
    if (menuChanged) {
        for (unsigned i = 0; i < 2; ++i)
            if ((menuChanged & parsed.buttons) & (0x1000u << i)) ++g_hid.menuPresses[i];
        ULog("[HID-input] physical Create=%d Options=%d buttons=0x%X", bool(parsed.buttons & 0x1000),
             bool(parsed.buttons & 0x2000), parsed.buttons);
    }
    double now = since_start();
    ufr_ds_touchpad_mailbox().publish(parsed,uint64_t((now+1)*1000));
    if ((parsed.buttons & 0x20) && !(g_hid.input.buttons & 0x20)) {
        uint32_t presses = uint32_t(g_dsCrossSnapshot.load(std::memory_order_relaxed)) + 1;
        g_dsCrossSnapshot.store((uint64_t((now + 1) * 1000) << 32) | presses, std::memory_order_release);
    }
    g_dsPhysicalButtons.store(parsed.buttons, std::memory_order_release);
    ++g_hid.inputs; g_hid.input = parsed; g_hid.lastInput = now;
    uint64_t snapshot = (uint64_t((g_hid.lastInput + 1) * 1000) << 16) |
                        (uint64_t(parsed.leftTrigger) << 8) | parsed.rightTrigger;
    g_dsInputSnapshot.store(snapshot, std::memory_order_release);
    uint64_t menus = (uint64_t((g_hid.lastInput + 1) * 1000) << 32) |
                     ((parsed.buttons >> 12) & 3) |
                     ((g_hid.menuPresses[0] & 0x7fff) << 2) |
                     ((g_hid.menuPresses[1] & 0x7fff) << 17);
    g_dsMenuSnapshot.store(menus, std::memory_order_release);
}

static void ufr_hid_requests(double now)
{
    if (now - g_hid.lastRequest < .25) return;
    g_hid.lastRequest = now;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-hid.request"];
    NSString* text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nullptr];
    if (!text) return;
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    NSString* request = [text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    std::lock_guard<std::mutex> guard(g_dsMutex);
    if ([request isEqualToString:@"stop"]) { g_dsRequests.clear(); ULog("[HID] manual stop: motors and triggers released"); }
    else if ([request isEqualToString:@"inspect"]) g_dsInspectRequested.store(true, std::memory_order_release);
    else if ([request isEqualToString:@"inspect-lua"]) g_dsLuaInspectRequested.store(true, std::memory_order_release);
    else if ([request isEqualToString:@"trace-feedback"]) g_dsFeedbackTraceRequested.store(true, std::memory_order_release);
    else ULog("[HID] invalid request; expected stop, inspect, inspect-lua or trace-feedback");
}
static void ufr_hid_status(double now)
{
    if (now - g_hid.lastStatus < 5) return;
    g_hid.lastStatus = now;
    bool motion, adaptive, focused;
    { std::lock_guard<std::mutex> guard(g_dsMutex); motion = g_dsRequests.motion; adaptive = g_dsRequests.adaptive; focused = g_dsRequests.focused; }
    uint32_t flags = g_dsInputFlags.load(), valid = g_dsInputValidFlags.load();
    auto inputFlag = [flags, valid](unsigned bit) { return valid & (1u << bit) ? int(bool(flags & (1u << bit))) : -1; };
    const uint64_t speakerConsumes = g_audioSpeakerSinkConsumes.load(std::memory_order_acquire);
    const uint64_t gainBits = g_audioSpeakerSinkGain.load(std::memory_order_relaxed);
    float gains[2];
    memcpy(gains, &gainBits, sizeof(gains));
    id lastConsumeGain = NSNull.null;
    if (speakerConsumes && std::isfinite(gains[0]) && std::isfinite(gains[1]))
        lastConsumeGain = @{@"gainStart": @(gains[0]), @"gainEnd": @(gains[1])};
    const auto& packet = g_hid.lastUsbAudioReport;
    id lastUsbAudioReport = NSNull.null;
    if (packet.length) {
        const auto& bytes = packet.bytes;
        NSData* payload = [NSData dataWithBytes:bytes.data() length:packet.length];
        lastUsbAudioReport = @{
            @"reportId": @(bytes[0]), @"length": @(packet.length),
            @"validFlag0": @(bytes[1]), @"validFlag1": @(bytes[2]), @"validFlag2": @(bytes[39]),
            @"speakerVolume": @(bytes[6]), @"audioControl": @(bytes[8]), @"audioControl2": @(bytes[37]),
            @"bytesBase64": [payload base64EncodedStringWithOptions:0]
        };
    }
    NSDictionary* status = @{
        @"connected": @(g_hid.device != nullptr), @"transport": g_hid.device ? (g_hid.transport == ufrds::Transport::USB ? @"USB" : @"Bluetooth") : @"none",
        @"inputReports": @(g_hid.inputs), @"invalidInputReports": @(g_hid.invalidInputs),
        @"CreatePresses": @(g_hid.menuPresses[0]), @"OptionsPresses": @(g_hid.menuPresses[1]),
        @"menuKeyChecks": @(g_dsMenuKeyChecks.load()), @"menuKeyCorrections": @(g_dsMenuKeyCorrections.load()),
        @"touchpadBridgeReady": @(g_dsTouchpadBridgeReady.load()),
        @"touchpadPositionReads": @(g_dsTouchPositionReads.load()), @"touchpadKeyCorrections": @(g_dsTouchKeyCorrections.load()),
        @"touchpadSwipeStarts": @(g_dsTouchSwipeEvents[0].load()), @"touchpadSwipeMoves": @(g_dsTouchSwipeEvents[1].load()),
        @"touchpadSwipeEnds": @(g_dsTouchSwipeEvents[2].load()),
        @"pcInitBankConverted": @(g_audioPCInitBankConverted.load()),
        @"pcInitBankEarlyHook": @(g_audioPCInitBankEarlyHook.load()),
        @"pcInitBankEarlyHookFailed": @(g_audioPCInitBankEarlyHookFailed.load()),
        @"pcInitBankEarlyHookHits": @(g_audioPCInitBankEarlyHookHits.load()),
        @"pcInitBankDyldCallbackRegistered": @(g_audioPCDyldCallbackRegistered.load()),
        @"pcInitBankDyldHookState": @(g_audioPCDyldHookState.load()),
        @"psIconSupportFixed": @(g_dsPsIconSupportFixed.load()),
        @"psIconRefreshCalls": @(g_dsPsIconRefreshCalls.load()),
        @"psTriggerCfgCompatInstalled": @(g_dsTriggerCfgCompatInstalled.load()),
        @"lightBarEffectCalls": @(g_dsLightbarEffectCalls.load()),
        @"CreatePressed": @(bool(g_hid.input.buttons & 0x1000)), @"OptionsPressed": @(bool(g_hid.input.buttons & 0x2000)),
        @"outputReports": @(g_hid.writes), @"outputErrors": @(g_hid.writeErrors),
        @"pcmHardwareArmed": @(g_hid.pcmArmed), @"pcmPowerRefreshes": @(g_hid.pcmPowerRefreshes),
        @"outputReady": @(g_dsOutputReady.load()), @"vibrationBridgeComplete": @(g_dsRumbleBridgeComplete.load()),
        @"vibrationCapabilityChecks": @(g_dsVibrationCapabilityChecks.load()),
        @"vibrationCapabilityFallbacks": @(g_dsVibrationCapabilityFallbacks.load()),
        @"motorCountCapabilityFallbacks": @(g_dsMotorCountFallbacks.load()),
        @"nativeSupportsVibration": @(g_dsNativeSupportsVibration.load()), @"nativeMotorCount": @(g_dsNativeMotorCount.load()),
        @"feedbackTraceActive": @(g_dsFeedbackTraceActive.load()), @"feedbackObservers": @(g_dsFeedbackObservers.load()),
        @"gameRumbleRequests": @(g_dsGameRumble.load()), @"gameTriggerRequests": @(g_dsGameTriggers.load()),
        @"audioOutputAdds": @(g_dsAudioOutputAdds.load()), @"motionInitCalls": @(g_dsMotionInitCalls.load()),
        @"padHandleFallbacks": @(g_dsPadHandleFallbacks.load()),
        @"speakerAddAttempts": @(g_audioSpeakerAddAttempts.load()),
        @"speakerAddSuccesses": @(g_audioSpeakerAddSuccesses.load()),
        @"speakerBackendReady": @(g_audioSpeakerBackendReady.load()),
        @"pcContentReady": @(g_audioPCContentReady.load()),
        @"pcBanksConverted": @(g_audioPCBanksConverted.load()),
        @"pcFileBanksConverted": @(g_audioPCFileBanksConverted.load()),
        @"pcFileBanksRejected": @(g_audioPCFileBanksRejected.load()),
        @"pcObjectsConverted": @(g_audioPCObjectsConverted.load()),
        @"pcBanksRejected": @(g_audioPCBanksRejected.load()),
        @"pcMediaReady": @(g_audioPCMediaReady.load()),
        @"pcMediaSetEntries": @(g_audioPCMediaSet.load()),
        @"pcMediaUnsetEntries": @(g_audioPCMediaUnset.load()),
        @"pcMediaRetainedBytes": @(g_audioPCMediaRetained.load()),
        @"pcMediaRejected": @(g_audioPCMediaRejected.load()+g_audioPCMediaRegistryRejected.load()),
        @"pcMediaPreloads": @(g_audioPCMediaPreloads.load()),
        @"pcMediaResult": @(g_audioPCMediaResult.load()),
        @"pcPrepareReady": @(g_audioPCPrepareReady.load()),
        @"pcPrepareRequests": @(g_audioPCPrepareRequests.load()),
        @"pcPrepareReads": @(g_audioPCPrepareReads.load()),
        @"pcPrepareSuccesses": @(g_audioPCPrepareSuccesses.load()),
        @"pcPrepareFailures": @(g_audioPCPrepareFailures.load()),
        @"pcPrepareWithoutRead": @(g_audioPCPrepareWithoutRead.load()),
        @"pcPrepareRejected": @(g_audioPCPrepareRejected.load()),
        @"controllerStatePS": @(g_audioControllerPS.load()),
        @"controllerPSStateCalls": @(g_audioPSStateCalls.load()),
        @"controllerPSStateResult": @(g_audioPSStateResult.load()),
        @"motionPcmReady": @(g_dsMotionPcmReady.load()),
        @"speakerSinkInits": @(g_audioSpeakerSinkInits.load()),
        @"speakerSinkConsumes": @(speakerConsumes),
        @"speakerLastConsumeGain": lastConsumeGain,
        @"speakerLastUsbAudioReportSubmitted": lastUsbAudioReport,
        @"speakerSinkFrames": @(g_audioSpeakerSinkFrames.load()),
        @"speakerSinkResult": @(g_audioSpeakerSinkResult.load()),
        @"speakerSinkRate": @(g_audioSpeakerSinkRate.load()),
        @"speakerSinkChannels": @(g_audioSpeakerSinkChannels.load()),
        @"speakerPlayerIndexFixes": @(g_audioPlayerIndexFixes.load()),
        @"speakerMappedDevice": @(g_audioSpeakerMappedDevice.load()),
        @"speakerOutputState": @(g_audioSpeakerOutputState.load()),
        @"speakerOutputHandle": @(g_audioSpeakerOutput.load()),
        @"speakerOutputDevice": @(g_audioSpeakerOutputDevice.load()),
        @"speakerVolumeCalls": @(g_dsSpeakerVolumeCalls.load()),
        @"speakerVolume": @(g_dsSpeakerVolume.load()),
        @"speakerVolumeRequested": @(g_dsSpeakerVolumeRequested.load()),
        @"headphoneVolume": @(g_dsHeadphoneVolume.load()),
        @"microphoneVolume": @(g_dsMicrophoneVolume.load()),
        @"volumeGainRequests": @(g_dsVolumeGainRequests.load()),
        @"speakerOutputPath": @(g_hid.audioPath),
        @"headsetJackKnown": @(g_hid.input.jackKnown),
        @"headsetJackConnected": @(g_hid.input.jackConnected),
        @"microphoneKnown": @(g_hid.input.micKnown),
        @"microphoneMuted": @(g_hid.input.micMuted),
        @"motionSensorKnown": @(g_hid.input.motionKnown),
        @"motionSensorEnabled": @(g_dsMotionSensorEnabled.load()),
        @"gyro": @[@(g_hid.input.gyro.x), @(g_hid.input.gyro.y), @(g_hid.input.gyro.z)],
        @"accelerometer": @[@(g_hid.input.accel.x), @(g_hid.input.accel.y), @(g_hid.input.accel.z)],
        @"sensorTimestamp": @(g_hid.input.sensorTimestamp),
        @"batteryKnown": @(g_hid.input.battery.known),
        @"batteryLevel": @(g_hid.input.battery.level),
        @"batteryCharging": @(g_hid.input.battery.charging),
        @"batteryFull": @(g_hid.input.battery.full),
        @"lightbarRequests": @(g_dsLightbarRequests.load()),
        @"playerLedRequests": @(g_dsPlayerLedRequests.load()),
        @"muteLedRequests": @(g_dsMuteLedRequests.load()),
        @"motionSensorRequests": @(g_dsMotionSensorRequests.load()),
        @"orientationResets": @(g_dsOrientationResets.load()),
        @"capabilityRejects": @(g_dsCapabilityRejects.load()),
        @"motionInitResult": @(g_dsMotionInitResult.load()), @"motionDeviceId": @(g_dsMotionDevice.load()),
        @"motionLiveDeviceId": @(g_dsMotionLiveDevice.load()),
        @"motionHapticEngine": @(g_dsMotionEngine.load()), @"motionFrames": @(g_dsMotionFrames.load()),
        @"motionActiveFrames": @(g_dsMotionActiveFrames.load()),
        @"motionDispatches": @(g_dsMotionDispatches.load()), @"motionPeak": @(g_dsMotionPeak.load()),
        @"motionChannels": @(g_dsMotionChannels.load()),
        @"motionBlockFrames": @(g_dsMotionBlockFrames.load()),
        @"motionRumbleL": @(g_dsMotionRumble[0].load()), @"motionRumbleR": @(g_dsMotionRumble[1].load()),
        @"motionRumbleFrames": @(g_dsMotionRumbleFrames.load()),
        @"hapticsPcmState": @(ufr_haptics_runtime().state.load()),
        @"hapticsPcmDevice": @(ufr_haptics_runtime().device),
        @"hapticsOutputVolume": @(ufr_haptics_runtime().outputVolume),
        @"hapticsOutputMute": @(ufr_haptics_runtime().outputMute),
        @"hapticsPcmPushed": @(ufr_haptics_runtime().pushed.load()),
        @"hapticsPcmRendered": @(ufr_haptics_runtime().rendered.load()),
        @"hapticsPcmDropped": @(ufr_haptics_runtime().dropped.load()),
        @"hapticsSourceChannels": @(ufr_haptics_runtime().sourceChannels.load()),
        @"hapticsOutputChannels": @(ufr_haptics_runtime().outputChannels.load()),
        @"hapticsConsumeCalls": @(g_dsHapticsConsumeCalls.load()),
        @"hapticsConsumeMatches": @(g_dsHapticsConsumeMatches.load()),
        @"hapticsRealPcmFrames": @(g_hapticsRealPcmFrames.load()),
        @"hapticsSynthFrames": @(g_hapticsSynthFrames.load()),
        @"hapticsPcmPeak": @(g_hapticsPcmPeak.load()),
        @"hapticsOutputPeak": @(g_hapticsOutputPeak.load()),
        @"hapticsGate": @(g_hapticsGate.load()),
        @"speakerSourceActive": @(g_audioSpeakerSourceActive.load()),
        @"hapticsEngineCalls": @(ufr_haptics_runtime().engineCalls.load()),
        @"hapticsEngineMainFrames": @(ufr_haptics_runtime().engineMainFrames.load()),
        @"hapticsEngineAuxFrames": @(ufr_haptics_runtime().engineAuxFrames.load()),
        @"hapticsSpeakerPushed": @(ufr_haptics_runtime().speakerPushed.load()),
        @"hapticsSpeakerRendered": @(ufr_haptics_runtime().speakerRendered.load()),
        @"hapticsSpeakerDropped": @(ufr_haptics_runtime().speakerDropped.load()),
        @"hapticsSpeakerChannels": @(ufr_haptics_runtime().speakerChannels.load()),
        @"speakerPcmPeak": @(g_hapticsSpeakerPeak.load()),
        @"speakerOutputPeak": @(g_hapticsSpeakerOutputPeak.load()),
        @"gameTriggerAxisCalls": @(g_dsGameAxisCalls.load()), @"triggerAxisFallbacks": @(g_dsAxisFallbacks.load()),
        @"originalL2": @(g_dsOriginalAxes[0].load()), @"originalR2": @(g_dsOriginalAxes[1].load()),
        @"gameInputType": @(g_dsGameInputType.load()), @"gamePlatform": @(g_dsGamePlatform.load()),
        @"gameInputUpdateCalls": @(g_dsInputUpdateCalls.load()), @"gameInputCheckCalls": @(g_dsInputCheckCalls.load()),
        @"enableController": @(inputFlag(0)), @"trimNonTargetInputChecks": @(inputFlag(1)),
        @"disableChangeInputDeviceCheck": @(inputFlag(2)), @"needProcessTryChange": @(inputFlag(3)),
        @"inChangingInputDevice": @(inputFlag(4)), @"suppressActionsForDeviceSwitch": @(inputFlag(5)),
        @"hasFocusedInputField": @(inputFlag(6)), @"disableCheckInputForNetMask": @(inputFlag(7)),
        @"hasGamepadTemplate": @(inputFlag(8)), @"usingController": @(inputFlag(9)),
        @"unityFocused": @(inputFlag(10)), @"autoUpdateInputBindingMask": @(inputFlag(11)),
        @"suppressionFramesRemaining": @(g_dsSuppressionFrames.load()), @"lastTriggerAxisGate": @(g_dsAxisGate.load()),
        @"motionSetting": @(motion), @"triggerSetting": @(adaptive), @"focused": @(focused),
        @"L2": @(g_hid.input.leftTrigger), @"R2": @(g_hid.input.rightTrigger),
        @"buttons": @(g_hid.input.buttons),
        @"L2Peak": @(g_hid.triggerPeaks[0]), @"R2Peak": @(g_hid.triggerPeaks[1]),
        @"L2Presses": @(g_hid.triggerPresses[0]), @"R2Presses": @(g_hid.triggerPresses[1]),
        @"SquarePressed": @(bool(g_hid.input.buttons & 0x10)), @"SquarePresses": @(g_hid.squarePresses),
        @"pid": @(getpid()), @"updatedAtSeconds": @(now),
        @"sentRightMotor": @(g_hid.last.rightMotor), @"sentLeftMotor": @(g_hid.last.leftMotor),
        @"sentR2Mode": @(g_hid.last.rightTrigger[0]), @"sentL2Mode": @(g_hid.last.leftTrigger[0])
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-hid.status.json"] atomically:YES];
}
static void ufr_hid_tick(void)
{
    if (g_hid.stopping) return;
    double now = since_start();
    if (g_dsAudioPathExplicit.load(std::memory_order_acquire))
        g_hid.audioPath = g_dsAudioPathRequested.load(std::memory_order_acquire);
    else if (g_dsJackKnown.load(std::memory_order_acquire) == 1)
        g_hid.audioPath = g_dsJackConnected.load(std::memory_order_acquire) ? 0 : 3;
    else g_hid.audioPath = 3;
    if (!g_hid.device && g_hid.manager && now - g_hid.lastDiscovery >= 5) {
        g_hid.lastDiscovery = now;
        CFSetRef devices = g_hid.api.devices(g_hid.manager);
        if (devices) {
            std::vector<const void*> values((size_t)CFSetGetCount(devices));
            if (!values.empty()) CFSetGetValues(devices, values.data());
            for (const void* device : values) ufr_hid_attach(nullptr, 0, nullptr, const_cast<void*>(device));
            CFRelease(devices);
        }
    }
    ufr_hid_requests(now);
    if (g_hid.device && now >= g_hid.retryAfter) {
        ufrds::Output output;
        uint64_t triggerSequence;
        { std::lock_guard<std::mutex> guard(g_dsMutex);
          if (g_hid.lastInput >= 0 && now - g_hid.lastInput <= 1) output = g_dsRequests.output(now, g_hid.gain);
          else g_dsRequests.clear();
          triggerSequence = g_dsRequests.triggerSequence; }
        if (!g_hid.sent || !g_dsOutputReady.load(std::memory_order_acquire) || !(output == g_hid.last) ||
            (cfg_hid_speaker() && (g_hid.speakerVolume!=g_dsSpeakerVolume.load(std::memory_order_acquire) ||
                                  g_hid.sentAudioPath!=g_hid.audioPath ||
                                  g_hid.sentVolumeGainSequence!=g_dsVolumeGainSequence.load(std::memory_order_acquire))) ||
            triggerSequence != g_hid.triggerSequence || (output.active() && now - g_hid.lastSend >= .25))
            if (ufr_hid_write(output)) {
                g_hid.triggerSequence = triggerSequence;
                std::lock_guard<std::mutex> guard(g_dsMutex);
                if (g_dsRequests.lightbar.releaseLeds && output.lightbar.releaseLeds) g_dsRequests.lightbar.releaseLeds=false;
            }
        ufr_hid_pcm_tick(now, output);
    }
    ufr_hid_status(now);
}

static bool ufr_hid_load_api(void)
{
    g_hid.library = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_NOW | RTLD_LOCAL);
    if (!g_hid.library) { ULog("[HID] IOKit unavailable: %s", dlerror()); return false; }
#define UFR_HID_SYMBOL(member, name) do { \
    g_hid.api.member = (decltype(g_hid.api.member))dlsym(g_hid.library, name); \
    if (!g_hid.api.member) ULog("[HID] missing symbol %s: %s", name, dlerror()); \
} while (0)
    UFR_HID_SYMBOL(create, "IOHIDManagerCreate"); UFR_HID_SYMBOL(open, "IOHIDManagerOpen");
    UFR_HID_SYMBOL(close, "IOHIDManagerClose"); UFR_HID_SYMBOL(match, "IOHIDManagerSetDeviceMatchingMultiple");
    UFR_HID_SYMBOL(devices, "IOHIDManagerCopyDevices"); UFR_HID_SYMBOL(property, "IOHIDDeviceGetProperty");
    UFR_HID_SYMBOL(deviceOpen, "IOHIDDeviceOpen"); UFR_HID_SYMBOL(deviceClose, "IOHIDDeviceClose");
    UFR_HID_SYMBOL(setReport, "IOHIDDeviceSetReport"); UFR_HID_SYMBOL(onConnect, "IOHIDManagerRegisterDeviceMatchingCallback");
    UFR_HID_SYMBOL(onDisconnect, "IOHIDManagerRegisterDeviceRemovalCallback"); UFR_HID_SYMBOL(onInput, "IOHIDManagerRegisterInputReportCallback");
    UFR_HID_SYMBOL(setQueue, "IOHIDManagerSetDispatchQueue"); UFR_HID_SYMBOL(activate, "IOHIDManagerActivate");
    UFR_HID_SYMBOL(cancel, "IOHIDManagerCancel");
    UFR_HID_SYMBOL(onCancel, "IOHIDManagerSetCancelHandler");
#undef UFR_HID_SYMBOL
    const auto& a = g_hid.api;
    return a.create && a.open && a.close && a.match && a.devices && a.property && a.deviceOpen && a.deviceClose &&
           a.setReport && a.onConnect && a.onDisconnect && a.onInput && a.setQueue && a.activate && a.cancel && a.onCancel;
}
static void ufr_hid_shutdown(void)
{
    ufr_haptics_stop();
    if (!g_hid.queue) return;
    auto stop = ^{
        if (g_hid.stopping) return;
        g_hid.stopping = true;
        if (g_hid.timer) dispatch_source_cancel(g_hid.timer);
        if (g_hid.device) { ufr_hid_write({}); ufr_hid_detach(nullptr, 0, nullptr, g_hid.device); }
        if (g_hid.manager) { g_hid.api.cancel(g_hid.manager); g_hid.api.close(g_hid.manager, 0); g_hid.manager = nullptr; }
    };
    if (dispatch_get_specific(&g_hidQueueKey)) stop(); else dispatch_sync(g_hid.queue, stop);
}
static bool ufr_application_active(void)
{
    Class cls = NSClassFromString(@"UIApplication");
    SEL shared = sel_registerName("sharedApplication"), state = sel_registerName("applicationState");
    if (cls && [cls respondsToSelector:shared]) {
        id app = ((id(*)(id, SEL))objc_msgSend)(cls, shared);
        if ([app respondsToSelector:state]) return ((NSInteger(*)(id, SEL))objc_msgSend)(app, state) == 0;
    }
    return true; // Foundation-only test/diagnostic hosts have no UIApplication.
}
static void ufr_hid_start(void)
{
    if (!cfg_hid() || g_hid.queue) return;
    g_hid.queue = dispatch_queue_create("ufr.dualsense", DISPATCH_QUEUE_SERIAL);
    dispatch_queue_set_specific(g_hid.queue, &g_hidQueueKey, &g_hidQueueKey, nullptr);
    g_hid.gain = 1.f; // preserve the game's authored motor intensity
    ufr_hid_focus(ufr_application_active());
    NSNotificationCenter* notifications = [NSNotificationCenter defaultCenter];
    [notifications addObserverForName:@"UIApplicationWillResignActiveNotification" object:nil queue:nil usingBlock:^(NSNotification*) { ufr_hid_focus(false); }];
    [notifications addObserverForName:@"UIApplicationDidBecomeActiveNotification" object:nil queue:nil usingBlock:^(NSNotification*) { ufr_hid_focus(true); }];
    [notifications addObserverForName:@"UIApplicationWillTerminateNotification" object:nil queue:nil usingBlock:^(NSNotification*) { ufr_hid_shutdown(); }];
    atexit(ufr_hid_shutdown);
    dispatch_async(g_hid.queue, ^{ @autoreleasepool {
        if (!ufr_hid_load_api()) { ULog("[HID] required IOKit symbols unavailable; feedback disabled"); return; }
        g_hid.manager = g_hid.api.create(kCFAllocatorDefault, 0);
        if (!g_hid.manager) { ULog("[HID] IOHIDManagerCreate failed"); return; }
        NSArray* matches = @[
            @{ @"VendorID": @0x054c, @"ProductID": @0x0ce6, @"PrimaryUsagePage": @1, @"PrimaryUsage": @5 }
        ];
        g_hid.api.match(g_hid.manager, (__bridge CFArrayRef)matches);
        g_hid.api.onConnect(g_hid.manager, ufr_hid_attach, nullptr);
        g_hid.api.onDisconnect(g_hid.manager, ufr_hid_detach, nullptr);
        g_hid.api.onInput(g_hid.manager, ufr_hid_input, nullptr);
        g_hid.api.setQueue(g_hid.manager, g_hid.queue);
        void* retainedManager = g_hid.manager;
        g_hid.api.onCancel(retainedManager, ^{ CFRelease(retainedManager); });
        int32_t opened = g_hid.api.open(g_hid.manager, 0);
        if (opened) {
            ULog("[HID] IOHIDManagerOpen failed=0x%08X; feedback disabled", (unsigned)opened);
            g_hid.api.activate(g_hid.manager); g_hid.api.cancel(g_hid.manager);
            g_hid.manager = nullptr; return;
        }
        g_hid.api.activate(g_hid.manager);
        ULog("[HID] persistent feedback enabled gain=%.2f; waiting for DualSense USB/Bluetooth", g_hid.gain);
        g_hid.timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, g_hid.queue);
        dispatch_source_set_timer(g_hid.timer, dispatch_time(DISPATCH_TIME_NOW, 0), 20 * NSEC_PER_MSEC, 2 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(g_hid.timer, ^{ @autoreleasepool { ufr_hid_tick(); } });
        dispatch_resume(g_hid.timer);
    } });
}
