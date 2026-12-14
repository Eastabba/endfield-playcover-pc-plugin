// Rewired trigger-effect translation into DualSense protocol effects.
#pragma once
#include <string_view>
#include <utility>

#pragma pack(push, 1)
// Packed ScePad request layout copied from the verified managed call boundary.
struct UFRSceTriggerEffect {
    uint8_t parameters[11];
    uint8_t mask;
    uint32_t mode;
};
#pragma pack(pop)
static_assert(sizeof(UFRSceTriggerEffect) == 16 && alignof(UFRSceTriggerEffect) == 1);

// Translate one validated request into the protocol-neutral trigger effect.
static bool ufr_gamepad_effect(const UFRSceTriggerEffect& request, ufrds::Trigger& effect)
{
    const uint8_t* p = request.parameters;
    if (!request.mask || (request.mask & ~3)) return false;
    switch (request.mode) {
        case 0: effect = ufrds::off(); break;
        case 1:
            if (p[0] > 9 || p[1] > 8) return false;
            effect = ufrds::feedback(p[0], p[1]); break;
        case 2:
            if (p[0] < 2 || p[0] > 7 || p[1] <= p[0] || p[1] > 8 || p[2] > 8) return false;
            effect = ufrds::weapon(p[0], p[1], p[2]); break;
        case 3:
            if (p[0] > 9 || p[1] > 8) return false;
            effect = ufrds::vibration(p[0], p[1], p[2]); break;
        case 4: case 6: {
            std::array<uint8_t, 10> strengths;
            for (unsigned i = 0; i < 10; ++i) { if (p[i] > 8) return false; strengths[i] = p[i]; }
            effect = request.mode == 6 && !p[10] ? ufrds::off() : ufrds::positions(strengths, request.mode == 6 ? p[10] : 0);
            break;
        }
        case 5: {
            if (p[0] >= p[1] || p[1] > 9 || !p[2] || p[2] > 8 || !p[3] || p[3] > 8) return false;
            effect = ufrds::slope(p[0], p[1], p[2], p[3]); break;
        }
        default: return false;
    }
    return true;
}

struct UFRRewiredTriggerEffectData {
    uint8_t type = 0;
    uint8_t values[10]{};
    uint8_t frequency = 0;
};

static bool ufr_gamepad_rewired_effect(const UFRRewiredTriggerEffectData& request, ufrds::Trigger& effect)
{
    switch (request.type) {
        case 0: effect = ufrds::off(); return true;
        case 1:
            if (request.values[0] > 9 || request.values[1] > 8) return false;
            effect = ufrds::feedback(request.values[0], request.values[1]); break;
        case 2:
            if (request.values[0] < 2 || request.values[0] > 7 ||
                request.values[1] <= request.values[0] || request.values[1] > 8 ||
                !request.values[2] || request.values[2] > 8) return false;
            effect = ufrds::weapon(request.values[0], request.values[1], request.values[2]); break;
        case 3:
            if (request.values[0] > 9 || request.values[1] > 8 || !request.frequency) return false;
            effect = ufrds::vibration(request.values[0], request.values[1], request.frequency); break;
        case 4: {
            std::array<uint8_t, 10> strengths{};
            for (uint8_t value : request.values) if (value > 8) return false;
            std::copy(std::begin(request.values), std::end(request.values), strengths.begin());
            effect = ufrds::positions(strengths); break;
        }
        case 5:
            if (request.values[0] >= request.values[1] || request.values[1] > 9 ||
                !request.values[2] || request.values[2] > 8 ||
                !request.values[3] || request.values[3] > 8) return false;
            effect = ufrds::slope(request.values[0], request.values[1], request.values[2], request.values[3]); break;
        case 6: {
            std::array<uint8_t, 10> amplitudes{};
            if (!request.frequency) return false;
            for (uint8_t value : request.values) if (value > 8) return false;
            std::copy(std::begin(request.values), std::end(request.values), amplitudes.begin());
            effect = ufrds::positions(amplitudes, request.frequency); break;
        }
        default: return false;
    }
    return true;
}

static const MethodInfo* g_dsMotionSetting = nullptr;
static const MethodInfo* g_dsTriggerSetting = nullptr;
static const MethodInfo* g_dsJoystickGetter = nullptr;
static const MethodInfo* g_dsControllerName = nullptr;
static const MethodInfo* g_dsUsingController = nullptr;
static const MethodInfo* g_dsDeviceInputType = nullptr;
static const MethodInfo* g_dsDevicePlatform = nullptr;
static void* g_dsSuppressActionsField = nullptr;
static void* g_dsTouchPanelIndexField = nullptr;
static void (*g_dsFieldGetValue)(void*, void*, void*) = nullptr;
static bool g_dsDesktopCompat = false;
static const MethodInfo* g_dsGamepadTemplateGetter = nullptr;
static const MethodInfo* g_dsUnityFocused = nullptr;
static const MethodInfo* g_dsAutoBindingMask = nullptr;
struct UFRDSInputObserver {
    uint32_t (*weak)(Il2CppObject*, bool) = nullptr;
    Il2CppObject* (*target)(uint32_t) = nullptr;
    void (*release)(uint32_t) = nullptr;
    uint32_t handle = 0;
    std::mutex mutex;
    void* fields[8]{};
    void* frames = nullptr;
};
static UFRDSInputObserver& ufr_ds_input_observer()
{
    static auto* observer = new UFRDSInputObserver;
    return *observer;
}
static void ufr_gamepad_remember_input(void* instance)
{
    auto& observer = ufr_ds_input_observer();
    if (!instance || !observer.weak || !observer.target || !observer.release) return;
    std::lock_guard<std::mutex> guard(observer.mutex);
    if (observer.handle && observer.target(observer.handle) == instance) return;
    uint32_t handle = observer.weak((Il2CppObject*)instance, false);
    if (!handle) return;
    if (observer.handle) observer.release(observer.handle);
    observer.handle = handle;
}
static Il2CppObject* ufr_gamepad_observed_input()
{
    auto& observer = ufr_ds_input_observer();
    std::lock_guard<std::mutex> guard(observer.mutex);
    return observer.target && observer.handle ? observer.target(observer.handle) : nullptr;
}
static void ufr_gamepad_init_input_observer()
{
    auto& observer = ufr_ds_input_observer();
    observer.weak = (decltype(observer.weak))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new_weakref");
    observer.target = (decltype(observer.target))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_get_target");
    observer.release = (decltype(observer.release))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free");
}
static std::atomic<bool> g_dsActiveJoystick{false};
static void ufr_audio_try_speaker_output();
static void ufr_audio_query_speaker_rtpc();
static bool ufr_audio_speaker_backend_ready();
static bool ufr_gamepad_still_vibrate();
static thread_local unsigned g_dsRumbleDepth = 0;
struct UFRDSRumbleScope { UFRDSRumbleScope() { ++g_dsRumbleDepth; } ~UFRDSRumbleScope() { --g_dsRumbleDepth; } };

static const MethodInfo* ufr_gamepad_method(Il2CppClass* cls, const char* name, int result,
                                           std::initializer_list<int> arguments, bool isStatic = false)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_flags || !f_method_get_param_count ||
        !f_method_get_param || !f_method_get_return_type || !f_type_get_type) return nullptr;
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    if (!byref) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), name) || f_method_get_param_count(method) != arguments.size()) continue;
        uint32_t implementation = 0;
        if (bool(f_method_get_flags(method, &implementation) & 0x10) != isStatic) continue;
        const Il2CppType* returned = f_method_get_return_type(method);
        if (!returned || f_type_get_type(returned) != result || byref(returned)) continue;
        bool matched = true; unsigned index = 0;
        for (int expected : arguments) {
            const Il2CppType* parameter = f_method_get_param(method, index++);
            if (!parameter || f_type_get_type(parameter) != expected || byref(parameter)) matched = false;
        }
        if (matched) return method;
    }
    return nullptr;
}
static const MethodInfo* ufr_gamepad_method_named(Il2CppClass* cls, const char* name, int argc)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (!strcmp(f_method_get_name(method), name) && f_method_get_param_count(method) == (unsigned)argc) return method;
    }
    return nullptr;
}
static Il2CppObject* ufr_gamepad_invoke(const MethodInfo* method, void* instance)
{
    if (!method || !f_runtime_invoke) return nullptr;
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, instance, nullptr, &exception);
    return exception ? nullptr : result;
}
static bool ufr_gamepad_is_dualsense(void* joystick)
{
    if (!joystick || !g_dsControllerName || !f_string_length || !f_string_chars) return false;
    Il2CppObject* value = ufr_gamepad_invoke(g_dsControllerName, joystick);
    if (!value) return false;
    int32_t length = f_string_length(value);
    uint16_t* chars = f_string_chars(value);
    if (!chars || length < 1 || length > 256) return false;
    NSString* name = [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
    return [name rangeOfString:@"DualSense" options:NSCaseInsensitiveSearch].location != NSNotFound;
}
static bool ufr_gamepad_current_dualsense(void* inputManager)
{
    Il2CppObject* joystick = ufr_gamepad_invoke(g_dsJoystickGetter, inputManager);
    Il2CppObject* usingController = ufr_gamepad_invoke(g_dsUsingController, inputManager);
    void* unboxed = usingController && f_object_unbox ? f_object_unbox(usingController) : nullptr;
    bool active = ((unboxed && *(bool*)unboxed) || ufr_gamepad_still_vibrate()) && ufr_gamepad_is_dualsense(joystick);
    ufr_hid_selection(active);
    if (g_dsActiveJoystick.exchange(active, std::memory_order_acq_rel) && !active) ufr_hid_clear();
    return active;
}
static void ufr_gamepad_icon_poll(void);
static void ufr_gamepad_update_input_state()
{
    if (!g_dsDesktopCompat || !g_dsFieldGetValue) return;
    Il2CppObject* instance = ufr_gamepad_observed_input();
    uint32_t flags = 0, valid = 0;
    auto store = [&](unsigned bit, bool value) { valid |= 1u << bit; if (value) flags |= 1u << bit; };
    auto& observer = ufr_ds_input_observer();
    if (instance) {
        for (unsigned i = 0; i < 8; ++i) if (observer.fields[i]) {
            bool value = false; g_dsFieldGetValue(instance, observer.fields[i], &value); store(i, value);
        }
        if (g_dsGamepadTemplateGetter) store(8, ufr_gamepad_invoke(g_dsGamepadTemplateGetter, instance) != nullptr);
        Il2CppObject* boxed = ufr_gamepad_invoke(g_dsUsingController, instance);
        void* value = boxed && f_object_unbox ? f_object_unbox(boxed) : nullptr;
        if (value) store(9, *(bool*)value);
        if (observer.frames) { int32_t frames = 0; g_dsFieldGetValue(instance, observer.frames, &frames); g_dsSuppressionFrames = frames; }
    }
    unsigned bit = 10;
    for (const MethodInfo* method : {g_dsUnityFocused, g_dsAutoBindingMask}) {
        Il2CppObject* boxed = ufr_gamepad_invoke(method, nullptr);
        void* value = boxed && f_object_unbox ? f_object_unbox(boxed) : nullptr;
        if (value) store(bit, *(bool*)value);
        ++bit;
    }
    g_dsInputFlags.store(flags); g_dsInputValidFlags.store(valid);
    static uint32_t previousFlags = UINT32_MAX, previousValid = UINT32_MAX;
    if (flags != previousFlags || valid != previousValid) {
        ULog("[HID-input] read-only manager=%d flags=0x%x valid=0x%x controller=%d template=%d changing=%d suppressed=%d frames=%d unityFocus=%d autoMask=%d updates=%llu checks=%llu",
             instance != nullptr, flags, valid, bool(flags & (1u << 9)), bool(flags & (1u << 8)),
             bool(flags & (1u << 4)), bool(flags & (1u << 5)), g_dsSuppressionFrames.load(),
             bool(flags & (1u << 10)), bool(flags & (1u << 11)),
             (unsigned long long)g_dsInputUpdateCalls.load(), (unsigned long long)g_dsInputCheckCalls.load());
        previousFlags = flags; previousValid = valid;
    }
}
static void ufr_gamepad_update_settings(void)
{
    if (!cfg_hid()) return;
    ufr_hid_focus(ufr_application_active());
    int states[2] = {-1, -1};
    unsigned i = 0;
    for (const MethodInfo* method : {g_dsMotionSetting, g_dsTriggerSetting}) {
        Il2CppObject* result = ufr_gamepad_invoke(method, nullptr);
        void* value = result && f_object_unbox ? f_object_unbox(result) : nullptr;
        if (value) states[i] = *(bool*)value ? 1 : 0;
        ++i;
    }
    static int previous[2] = {-2, -2};
    if (states[0] != previous[0] || states[1] != previous[1]) {
        ULog("[HID] game settings motion=%s adaptiveTrigger=%s (read-only)",
             states[0] < 0 ? "unknown" : states[0] ? "on" : "off", states[1] < 0 ? "unknown" : states[1] ? "on" : "off");
        previous[0] = states[0]; previous[1] = states[1];
    }
    ufr_hid_settings(states[0] == 1, states[1] == 1);
    for (const auto& entry : {std::pair{g_dsDeviceInputType, &g_dsGameInputType},
                              std::pair{g_dsDevicePlatform, &g_dsGamePlatform}}) {
        Il2CppObject* result = ufr_gamepad_invoke(entry.first, nullptr);
        void* value = result && f_object_unbox ? f_object_unbox(result) : nullptr;
        entry.second->store(value ? *(int32_t*)value : -1, std::memory_order_release);
    }
    ufr_gamepad_update_input_state();
    if (Il2CppObject* instance = ufr_gamepad_observed_input()) ufr_gamepad_current_dualsense(instance);
    ufr_gamepad_icon_poll();
    ufr_audio_try_speaker_output();
    ufr_audio_query_speaker_rtpc();
    ufr_haptics_tick();
}

using UFRGamepadAxis = float(*)(void*, bool, const MethodInfo*);
static UFRGamepadAxis g_dsOriginalTriggerAxis = nullptr;
static float ufr_gamepad_trigger_axis(void* instance, bool isLeft, const MethodInfo* method)
{
    float native = g_dsOriginalTriggerAxis(instance, isLeft, method);
    ufr_gamepad_remember_input(instance);
    ++g_dsGameAxisCalls;
    g_dsOriginalAxes[isLeft ? 0 : 1].store(std::isfinite(native) ? native : -1);
    // The desktop UI module selects PC-specific game paths in an iOS binary.
    // Supply a real physical axis only when that path yields zero. Preserve
    // calibrated nonzero values, the selected device and device-switch gating.
    if (native != 0) { g_dsAxisGate = 1; return native; }
    if (!g_dsDesktopCompat || !instance || !g_dsSuppressActionsField ||
        !g_dsFieldGetValue || !ufr_gamepad_current_dualsense(instance)) { g_dsAxisGate = 2; return native; }
    bool suppressed = true;
    g_dsFieldGetValue(instance, g_dsSuppressActionsField, &suppressed);
    if (suppressed) { g_dsAxisGate = 3; return native; }
    float physical = 0;
    if (!ufr_hid_trigger_input(isLeft, physical)) { g_dsAxisGate = 4; return native; }
    if (physical <= 0) { g_dsAxisGate = 5; return native; }
    g_dsAxisGate = 6;
    uint64_t count = ++g_dsAxisFallbacks;
    if (count <= 8 || (cfg_debug() && count % 120 == 0))
        ULog("[HID] desktop trigger input %s original=%.3f physical=%.3f fallback=%llu",
             isLeft ? "L2" : "R2", native, physical, (unsigned long long)count);
    return physical;
}
static void ufr_gamepad_log_rumble(const char* source, float level, double duration)
{
    uint64_t count = ++g_dsGameRumble;
    if (count <= 8 || cfg_debug()) ULog("[HID] game rumble source=%s call=%llu level=%.3f duration=%.3f", source, (unsigned long long)count, level, duration);
}

using UFRVibrateController = void(*)(void*, float, float, const MethodInfo*);
static UFRVibrateController g_dsOriginalVibrateController = nullptr;
static void ufr_gamepad_vibrate(void* instance, float duration, float level, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalVibrateController(instance, duration, level, method); }
    if (g_dsRumbleDepth || !ufr_gamepad_current_dualsense(instance)) return;
    ufr_gamepad_log_rumble("InputManager.VibrateController", level, duration);
    ufr_hid_motor(0, level, duration); ufr_hid_motor(1, level, duration);
}
using UFRSetJoystick = void(*)(void*, void*, const MethodInfo*);
static UFRSetJoystick g_dsOriginalSetJoystick = nullptr;
static void ufr_gamepad_set_joystick(void* instance, void* joystick, const MethodInfo* method)
{
    g_dsOriginalSetJoystick(instance, joystick, method);
    ufr_gamepad_remember_input(instance);
    bool dualsense = ufr_gamepad_is_dualsense(joystick);
    g_dsActiveJoystick.store(dualsense, std::memory_order_release);
    ufr_hid_selection(dualsense);
    if (!dualsense) ufr_hid_clear();
    ULog("[HID] game active joystick DualSense=%s", dualsense ? "yes" : "no");
}
using UFRInputUpdate = void(*)(void*, const MethodInfo*);
static UFRInputUpdate g_dsOriginalInputUpdate = nullptr, g_dsOriginalInputCheck = nullptr;
#include "UFRGamepadTouchpad.hpp"
struct UFRDSMenuFrame {
    uint16_t presses[2]{};
    bool held[2]{}, down[2]{}, up[2]{};
    bool valid = false;
    void advance(uint64_t snapshot, bool available) {
        for (unsigned side = 0; side < 2; ++side) {
            bool pressed = available && (snapshot & (1u << side));
            uint16_t count = (snapshot >> (side ? 17 : 2)) & 0x7fff;
            down[side] = available && valid && count != presses[side];
            up[side] = available && valid && ((held[side] && !pressed) ||
                       (down[side] && (held[side] || !pressed)));
            held[side] = pressed; presses[side] = count;
        }
        valid = available;
    }
    bool get(unsigned side, int state) const {
        return state == 0 ? held[side] : state == 1 ? down[side] : up[side];
    }
};
static UFRDSMenuFrame& ufr_gamepad_menu_frame()
{
    static auto* frame = new UFRDSMenuFrame;
    return *frame;
}
using UFRGamepadKey = bool(*)(void*, int32_t, int32_t, const MethodInfo*);
static UFRGamepadKey g_dsOriginalGamepadKey = nullptr;
static bool ufr_gamepad_key(void* instance, int32_t key, int32_t state, const MethodInfo* method)
{
    bool native = g_dsOriginalGamepadKey(instance, key, state, method);
    if ((key != 19 && key != 20 && key != 22) || state < 0 || state > 2) return native;
    if (key == 22) {
        if (!g_dsTouchpadBridgeReady.load(std::memory_order_acquire) ||
            !ufr_gamepad_touchpad_current(instance)) return native;
        bool physical=ufr_gamepad_touchpad_frame().button.get(state);
        if (physical!=native) ++g_dsTouchKeyCorrections;
        return physical;
    }
    ++g_dsMenuKeyChecks;
    if (!g_dsDesktopCompat || !instance || !g_dsFieldGetValue || !g_dsSuppressActionsField ||
        !ufr_gamepad_current_dualsense(instance)) return native;
    bool suppressed = true;
    g_dsFieldGetValue(instance, g_dsSuppressActionsField, &suppressed);
    uint64_t snapshot = 0;
    auto& frame = ufr_gamepad_menu_frame();
    if (suppressed || !frame.valid || !ufr_hid_menu_input(snapshot)) return native;
    bool physical = frame.get(key == 20, state);
    if (native != physical) {
        uint64_t count = ++g_dsMenuKeyCorrections;
        if (count <= 32 || cfg_debug())
            ULog("[HID-input] menu key=%s state=%d native=%d physical=%d correction=%llu",
                 key == 20 ? "Options" : "Create",
                 state, native, physical, (unsigned long long)count);
    }
    return physical;
}
static void (*g_ufrUnityFrameLuaHook)(void) = nullptr;

static void ufr_gamepad_input_update(void* instance, const MethodInfo* method)
{
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteMainThreadTick();
#endif
    ++g_dsInputUpdateCalls; ufr_gamepad_remember_input(instance);
    if (g_dsTouchpadBridgeReady.load(std::memory_order_acquire)) ufr_gamepad_touchpad_update(instance);
    if (g_dsOriginalGamepadKey) {
        uint64_t snapshot = 0;
        bool available = ufr_hid_menu_input(snapshot);
        ufr_gamepad_menu_frame().advance(snapshot, available);
    }
    g_dsOriginalInputUpdate(instance, method);
    if (g_ufrUnityFrameLuaHook) g_ufrUnityFrameLuaHook();
}
static void ufr_gamepad_input_check(void* instance, const MethodInfo* method)
{
    ++g_dsInputCheckCalls; ufr_gamepad_remember_input(instance);
    g_dsOriginalInputCheck(instance, method);
}
using UFRJoystickVibrate = void(*)(void*, int, float, float, bool, const MethodInfo*);
static UFRJoystickVibrate g_dsOriginalJoystickVibrate = nullptr;
static void ufr_gamepad_motor(void* joystick, int motor, float level, float duration, bool stopOthers, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalJoystickVibrate(joystick, motor, level, duration, stopOthers, method); }
    if (g_dsRumbleDepth || motor < 0 || motor > 1 || !ufr_gamepad_is_dualsense(joystick)) return;
    ufr_gamepad_log_rumble("Joystick.SetVibration", level, duration);
    ufr_hid_motor((unsigned)motor, level, duration, stopOthers);
}
using UFRJoystickStop = void(*)(void*, const MethodInfo*);
using UFRJoystickMotorLevel = void(*)(void*, int, float, const MethodInfo*);
using UFRJoystickMotorDuration = void(*)(void*, int, float, float, const MethodInfo*);
using UFRJoystickMotorOther = void(*)(void*, int, float, bool, const MethodInfo*);
using UFRJoystickStereo = void(*)(void*, float, float, const MethodInfo*);
using UFRJoystickStereoTimed = void(*)(void*, float, float, float, float, const MethodInfo*);
static UFRJoystickMotorLevel g_dsOriginalMotorLevel = nullptr;
static UFRJoystickMotorDuration g_dsOriginalMotorDuration = nullptr;
static UFRJoystickMotorOther g_dsOriginalMotorOther = nullptr;
static UFRJoystickStereo g_dsOriginalStereo = nullptr;
static UFRJoystickStereoTimed g_dsOriginalStereoTimed = nullptr;
static void ufr_gamepad_single_motor(void* joystick, int motor, float level, float duration, bool other, const char* source)
{
    if (g_dsRumbleDepth || motor < 0 || motor > 1 || !ufr_gamepad_is_dualsense(joystick)) return;
    ufr_gamepad_log_rumble(source,level,duration);
    ufr_hid_motor(unsigned(motor),level,duration,other);
}
static void ufr_gamepad_motor_level(void* joystick, int motor, float level, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalMotorLevel(joystick,motor,level,method); }
    ufr_gamepad_single_motor(joystick,motor,level,0,false,"Joystick.SetVibration(int,float)");
}
static void ufr_gamepad_motor_duration(void* joystick, int motor, float level, float duration, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalMotorDuration(joystick,motor,level,duration,method); }
    ufr_gamepad_single_motor(joystick,motor,level,duration,false,"Joystick.SetVibration(int,float,float)");
}
static void ufr_gamepad_motor_other(void* joystick, int motor, float level, bool other, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalMotorOther(joystick,motor,level,other,method); }
    ufr_gamepad_single_motor(joystick,motor,level,0,other,"Joystick.SetVibration(int,float,bool)");
}
static void ufr_gamepad_stereo_forward(void* joystick, float left, float right, float leftTime, float rightTime)
{
    if (g_dsRumbleDepth || !ufr_gamepad_is_dualsense(joystick)) return;
    ufr_gamepad_log_rumble("Joystick.SetVibration(stereo)",std::max(left,right),std::max(leftTime,rightTime));
    ufr_hid_motor(0,left,leftTime);ufr_hid_motor(1,right,rightTime);
}
static void ufr_gamepad_stereo(void* joystick, float left, float right, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalStereo(joystick,left,right,method); }
    ufr_gamepad_stereo_forward(joystick,left,right,0,0);
}
static void ufr_gamepad_stereo_timed(void* joystick, float left, float right, float leftTime, float rightTime, const MethodInfo* method)
{
    { UFRDSRumbleScope scope; g_dsOriginalStereoTimed(joystick,left,right,leftTime,rightTime,method); }
    ufr_gamepad_stereo_forward(joystick,left,right,leftTime,rightTime);
}
static UFRJoystickStop g_dsOriginalJoystickStop = nullptr;
static void ufr_gamepad_stop(void* joystick, const MethodInfo* method)
{
    g_dsOriginalJoystickStop(joystick, method);
    if (ufr_gamepad_is_dualsense(joystick)) ufr_hid_stop_motors();
}
using UFRObsoleteVibrate = void(*)(void*, bool, const MethodInfo*);
static UFRObsoleteVibrate g_dsOriginalObsoleteVibrate = nullptr;
static void ufr_gamepad_audio_vibrate(void* instance, bool enabled, const MethodInfo* method)
{
    // This obsolete PC method is also a no-op absent the game's own hotfix.
    // Any native motor calls made by a hotfix use the existing motor bridge.
    g_dsOriginalObsoleteVibrate(instance, enabled, method);
}
using UFRSetTrigger = uint32_t(*)(void*, UFRSceTriggerEffect, uint8_t, const MethodInfo*);
static UFRSetTrigger g_dsOriginalSetTrigger = nullptr;
using UFRRewiredSetTrigger = bool(*)(void*, int32_t, void*, const MethodInfo*);
static UFRRewiredSetTrigger g_dsOriginalRewiredSetTrigger = nullptr;

static const MethodInfo* ufr_gamepad_rewired_method_named(Il2CppClass* cls, const char* name,
                                                           bool interfaceGetter = false)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        const char* actual = f_method_get_name(method);
        if (actual && ((!interfaceGetter && !strcmp(actual, name)) ||
                       (interfaceGetter && strstr(actual, name))) &&
            f_method_get_param_count(method) == 0) return method;
    }
    return nullptr;
}

static bool ufr_gamepad_rewired_byte_getter(void* object, const char* name, uint8_t& value)
{
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    if (!object || !objectClass || !f_runtime_invoke || !f_object_unbox) return false;
    const MethodInfo* method = ufr_gamepad_rewired_method_named(objectClass((Il2CppObject*)object), name);
    if (!method) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, (Il2CppObject*)object, nullptr, &exception);
    if (exception || !boxed) return false;
    value = *(const uint8_t*)f_object_unbox(boxed);
    return true;
}

static bool ufr_gamepad_rewired_positions_data_offset(size_t position0Offset, size_t position9Offset,
                                                      uint32_t position0Flags, uint32_t position9Flags,
                                                      size_t& dataOffset)
{
    constexpr uint32_t staticField = 0x10u;
    if ((position0Flags & staticField) || (position9Flags & staticField)) return false;
    const size_t objectHeader = 2 * sizeof(void*);
    if (position9Offset != position0Offset + 9) return false;
    if (position0Offset == 0 && position9Offset == 9) {
        dataOffset = 0;
        return true;
    }
    if (position0Offset == objectHeader && position9Offset == objectHeader + 9) {
        dataOffset = 0;
        return true;
    }
    return false;
}

static bool ufr_gamepad_rewired_positions_getter(void* object, const char* name, uint8_t (&values)[10])
{
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    auto fieldFromName = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto fieldOffset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    auto fieldFlags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    if (!object || !objectClass || !fieldFromName || !fieldOffset || !fieldFlags ||
        !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppClass* cls = objectClass((Il2CppObject*)object);
    const MethodInfo* method = ufr_gamepad_rewired_method_named(cls, name);
    if (!method) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, (Il2CppObject*)object, nullptr, &exception);
    if (exception || !boxed) return false;
    Il2CppClass* valueClass = objectClass(boxed);
    if (!valueClass) return false;
    void* position0 = fieldFromName(valueClass, "_position0");
    void* position9 = fieldFromName(valueClass, "_position9");
    if (!position0 || !position9) return false;
    size_t dataOffset = 0;
    if (!ufr_gamepad_rewired_positions_data_offset(fieldOffset(position0), fieldOffset(position9),
                                                    fieldFlags(position0), fieldFlags(position9), dataOffset))
        return false;
    const uint8_t* raw = (const uint8_t*)f_object_unbox(boxed);
    memcpy(values, raw + dataOffset, 10);
    return true;
}

static bool ufr_gamepad_rewired_decode_effect(void* object, UFRRewiredTriggerEffectData& result)
{
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    if (!object || !objectClass || !f_runtime_invoke || !f_object_unbox) return false;
    const MethodInfo* typeMethod = ufr_gamepad_rewired_method_named(
        objectClass((Il2CppObject*)object), "get_triggerEffectType", true);
    if (!typeMethod) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxedType = f_runtime_invoke(typeMethod, (Il2CppObject*)object, nullptr, &exception);
    if (exception || !boxedType) return false;
    result = {};
    result.type = uint8_t(*(const int32_t*)f_object_unbox(boxedType));
    switch (result.type) {
        case 0: return true;
        case 1:
            return ufr_gamepad_rewired_byte_getter(object, "get_position", result.values[0]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_strength", result.values[1]);
        case 2:
            return ufr_gamepad_rewired_byte_getter(object, "get_startPosition", result.values[0]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_endPosition", result.values[1]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_strength", result.values[2]);
        case 3:
            return ufr_gamepad_rewired_byte_getter(object, "get_position", result.values[0]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_amplitude", result.values[1]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_frequency", result.frequency);
        case 4:
            return ufr_gamepad_rewired_positions_getter(object, "get_strength", result.values);
        case 5:
            return ufr_gamepad_rewired_byte_getter(object, "get_startPosition", result.values[0]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_endPosition", result.values[1]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_startStrength", result.values[2]) &&
                   ufr_gamepad_rewired_byte_getter(object, "get_endStrength", result.values[3]);
        case 6:
            return ufr_gamepad_rewired_byte_getter(object, "get_frequency", result.frequency) &&
                   ufr_gamepad_rewired_positions_getter(object, "get_amplitude", result.values);
        default: return false;
    }
}

static const MethodInfo* ufr_gamepad_rewired_trigger_method(Il2CppClass* cls)
{
    auto typeName = (char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    auto freeMem = (void(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_free");
    if (!cls || !typeName || !freeMem || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_param_count || !f_method_get_return_type || !f_method_get_param) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), "SetTriggerEffect") || f_method_get_param_count(method) != 2) continue;
        char* returned = typeName(f_method_get_return_type(method));
        char* trigger = typeName(f_method_get_param(method, 0));
        char* effect = typeName(f_method_get_param(method, 1));
        bool match = returned && trigger && effect && !strcmp(returned, "System.Boolean") &&
                     !strcmp(trigger, "Rewired.ControllerExtensions.DualSenseTriggerType") &&
                     !strcmp(effect, "Rewired.ControllerExtensions.IDualSenseTriggerEffect");
        freeMem(returned); freeMem(trigger); freeMem(effect);
        if (match) return method;
    }
    return nullptr;
}

static bool ufr_gamepad_rewired_trigger(void* extension, int32_t trigger, void* effect,
                                        const MethodInfo* method)
{
    bool native = g_dsOriginalRewiredSetTrigger(extension, trigger, effect, method);
    if (!g_dsActiveJoystick.load(std::memory_order_acquire) || trigger < 0 || trigger > 1) return native;
    UFRRewiredTriggerEffectData request;
    ufrds::Trigger decoded;
    uint64_t count = ++g_dsGameTriggers;
    bool captured = ufr_gamepad_rewired_decode_effect(effect, request) &&
                    ufr_gamepad_rewired_effect(request, decoded);
    if (count <= 64 || cfg_debug())
        ULog("[HID] Rewired DualSense trigger call=%llu trigger=%d type=%u decoded=%d",
             (unsigned long long)count, trigger, request.type, captured);
    if (!captured) return native;
    ufr_hid_rewired_trigger(uint8_t(1u << trigger), decoded);
    return native;
}

struct UFRTriggerCfgProfile {
    std::string_view objectPath;
    const char* source;
    const UFRSceTriggerEffect* commands;
    size_t count;
};

// PC 603b12c28d205951b2fb9c29.ab, PSTriggerEffectCfg path ID -831576934322456376.
static constexpr UFRSceTriggerEffect kUFRGachaCommands[] = {{{1, 4}, 2, 1}};
// PC 8c9670ceae8bb7797fab753a.ab, PSTriggerEffectCfg path ID 8875869348128230717.
static constexpr UFRSceTriggerEffect kUFRArcheryCommands[] = {
    {{1, 1, 1, 2, 2, 2, 0, 0, 0, 0}, 2, 4},
    {{0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 50}, 2, 6},
};
// PC 70c39d987d5cadafdb54d020.ab, PSTriggerEffectCfg path ID -3485149137988358425.
static constexpr UFRSceTriggerEffect kUFRWaterDroneCommands[] = {{{2, 7, 160}, 2, 3}};
// PC 58b8492894be32616623a40a.ab, PSTriggerEffectCfg path ID -3737765011921756474.
static constexpr UFRSceTriggerEffect kUFRInnRushCommands[] = {{{8, 8, 8, 8}, 2, 4}};
static constexpr UFRTriggerCfgProfile kUFRTriggerCfgProfiles[] = {
    {"GachaLauncher", "pc-gacha-cfg", kUFRGachaCommands, std::size(kUFRGachaCommands)},
    {"TyphoeaArcheryHudPanel/Main/StartLockingNode/PSTriggerEffectCfg",
     "pc-archery-cfg", kUFRArcheryCommands, std::size(kUFRArcheryCommands)},
    {"WaterDroneAimPanel", "pc-water-drone-cfg", kUFRWaterDroneCommands, std::size(kUFRWaterDroneCommands)},
    {"InnMainHudPanel", "pc-inn-rush-cfg", kUFRInnRushCommands, std::size(kUFRInnRushCommands)},
};

static const UFRTriggerCfgProfile* ufr_gamepad_trigger_cfg_profile(std::string_view path)
{
    for (const auto& profile : kUFRTriggerCfgProfiles) {
        if (path.size() < profile.objectPath.size()) continue;
        const size_t start = path.size() - profile.objectPath.size();
        if ((start == 0 || path[start - 1] == '/') && path.substr(start) == profile.objectPath)
            return &profile;
    }
    return nullptr;
}

struct UFRTriggerCfgHint {
    const UFRTriggerCfgProfile* profile = nullptr;
    size_t index = 0;
    double observedAt = 0;
};

// An xLua call enters the managed ScePadManager bridge synchronously on its caller's thread.
static thread_local UFRTriggerCfgHint g_dsTriggerCfgHint;

static UFRSceTriggerEffect ufr_gamepad_resolve_trigger_request(const UFRSceTriggerEffect& request, double now,
                                                               UFRTriggerCfgHint* substituted = nullptr)
{
    if (substituted) *substituted = {};
    if (request.mode != 0 || request.mask != 0) return request;
    if (std::any_of(std::begin(request.parameters), std::end(request.parameters),
                    [](uint8_t value) { return value != 0; })) return request;
    const auto hint = std::exchange(g_dsTriggerCfgHint, {});
    if (!hint.profile || now < hint.observedAt || now - hint.observedAt > 1.0) return request;
    if (substituted) *substituted = hint;
    return hint.profile->commands[hint.index];
}
static uint32_t ufr_gamepad_trigger(void* owner, UFRSceTriggerEffect request, uint8_t priority, const MethodInfo* method)
{
    UFRTriggerCfgHint hint;
    UFRSceTriggerEffect effective = ufr_gamepad_resolve_trigger_request(request, since_start(), &hint);
    uint32_t originalHandle = g_dsOriginalSetTrigger(owner, request, priority, method);
    ufrds::Trigger effect;
    uint64_t count = ++g_dsGameTriggers;
    bool decoded = ufr_gamepad_effect(effective, effect);
    static std::atomic<unsigned> hintLogs{0};
    if (hint.profile && hintLogs.fetch_add(1, std::memory_order_relaxed) < 16) {
        const auto path = hint.profile->objectPath;
        ULog("[HID] trigger-cfg object=%.*s index=%zu source=%s call=%llu",
             int(path.size()), path.data(), hint.index, hint.profile->source, (unsigned long long)count);
    }
    if (count <= 64 || cfg_debug()) {
        char parameters[23]{};
        for (unsigned i = 0; i < 11; ++i) snprintf(parameters + i * 2, 3, "%02x", effective.parameters[i]);
        ULog("[HID] game trigger call=%llu mode=%u mask=%u priority=%u decoded=%d nativeHandle=%u parameters=%s%s",
             (unsigned long long)count, effective.mode, effective.mask, priority, decoded, originalHandle, parameters,
             hint.profile ? " source=pc-trigger-cfg" : "");
    }
    if (!decoded || !g_dsActiveJoystick.load(std::memory_order_acquire)) return originalHandle;
    return ufr_hid_trigger(owner, originalHandle, priority, effective.mask, effect);
}
using UFREndTrigger = void(*)(void*, uint32_t, const MethodInfo*);
static UFREndTrigger g_dsOriginalEndTrigger = nullptr;
static void ufr_gamepad_end_trigger(void* owner, uint32_t handle, const MethodInfo* method)
{
    g_dsOriginalEndTrigger(owner, handle, method);
    ufr_hid_end_trigger(owner, handle);
    static std::atomic<uint64_t> count{0};
    if (++count <= 64 || cfg_debug()) ULog("[HID] game trigger ended nativeHandle=%u", handle);
}

using UFRPadHandle = int32_t(*)(void*, const MethodInfo*);
static UFRPadHandle g_dsOriginalPadHandle = nullptr;
using UFRTryFindPad = bool(*)(void*, const MethodInfo*);
static UFRTryFindPad g_dsOriginalTryFindPad = nullptr;
using UFRSetSpeakerVolume = void(*)(void*, uint8_t, const MethodInfo*);
static UFRSetSpeakerVolume g_dsOriginalSpeakerVolume = nullptr;
static void* g_dsPadHandleField = nullptr;
static size_t g_dsPadHandleOffset = 0;
static bool ufr_gamepad_try_find_pad(void* owner, const MethodInfo* method)
{
    bool native = g_dsOriginalTryFindPad(owner, method);
    // Expose the implemented HID/audio bridge only after the native sink ABI
    // has been verified. This is an internal bridge token, not a Sony handle.
    if (!cfg_hid_speaker()) return native;
    if (!ufr_audio_speaker_backend_ready()) return native;
    if (!owner || !g_dsPadHandleField || g_dsPadHandleOffset < 16) return native;
    int32_t* handle = (int32_t*)((char*)owner + g_dsPadHandleOffset);
    if (*handle >= 0) return native;
    if (!g_dsConnected.load(std::memory_order_acquire) ||
        !g_dsActiveJoystick.load(std::memory_order_acquire)) return native;
    int32_t previous = *handle;
    *handle = 0;
    uint64_t count = ++g_dsPadHandleFallbacks;
    if (count <= 8 || cfg_debug())
        ULog("[HID] ScePad internal handle=%d -> 0 (TryFindSensePadHandle fallback=%llu; speaker/audio path unlocked)",
             previous, (unsigned long long)count);
    return true;
}
static void* g_dsAudioPadField = nullptr;
static size_t g_dsAudioPadOffset = 0;
static std::atomic<uint64_t> g_dsAudioManagerCalls{0};
static __attribute__((unused)) void ufr_gamepad_ensure_internal_handle(void* audioManager, const char* source)
{
    if (!cfg_hid_speaker()) return;
    if (!ufr_audio_speaker_backend_ready()) return;
    if (!audioManager || !g_dsAudioPadField || g_dsAudioPadOffset < 16 ||
        !g_dsPadHandleField || g_dsPadHandleOffset < 16 ||
        !g_dsConnected.load(std::memory_order_acquire) ||
        !g_dsActiveJoystick.load(std::memory_order_acquire)) return;
    void* pad = *(void**)((char*)audioManager + g_dsAudioPadOffset);
    if (!pad) return;
    int32_t* handle = (int32_t*)((char*)pad + g_dsPadHandleOffset);
    if (*handle >= 0) return;
    int32_t previous = *handle;
    *handle = 0;
    ++g_dsPadHandleFallbacks;
    ULog("[HID] %s set AudioGamePadManager.scePad internal handle %d -> 0", source, previous);
}
using UFRAudioManagerInit = void(*)(void*, const MethodInfo*);
using UFRAudioManagerJoystick = void(*)(void*, void*, int, const MethodInfo*);
static UFRAudioManagerInit g_dsOriginalAudioManagerInit = nullptr;
static UFRAudioManagerJoystick g_dsOriginalAudioManagerJoystick = nullptr;
static uint32_t g_dsAudioManagerWeak=0;
static std::mutex g_dsAudioManagerMutex;
static size_t g_dsAudioFeedbackOffsets[5]{}; // two output handles, two device IDs, keyboard policy
static void* ufr_gamepad_audio_manager() {
    auto& api=ufr_ds_input_observer();
    std::lock_guard<std::mutex> lock(g_dsAudioManagerMutex);
    return api.target && g_dsAudioManagerWeak?api.target(g_dsAudioManagerWeak):nullptr;
}
static void ufr_gamepad_remember_audio_manager(void* self) {
    auto& api=ufr_ds_input_observer();
    if (!self || !api.weak || !api.target || !api.release) return;
    std::lock_guard<std::mutex> lock(g_dsAudioManagerMutex);
    if (g_dsAudioManagerWeak && api.target(g_dsAudioManagerWeak)==self) return;
    uint32_t handle=api.weak((Il2CppObject*)self,false);
    if (!handle) return;
    if (g_dsAudioManagerWeak) api.release(g_dsAudioManagerWeak);
    g_dsAudioManagerWeak=handle;
}
static bool ufr_gamepad_still_vibrate() {
    void* self=ufr_gamepad_audio_manager();
    return self && g_dsAudioFeedbackOffsets[4] && *((bool*)((char*)self+g_dsAudioFeedbackOffsets[4]));
}
static void ufr_gamepad_audio_manager_init(void* self, const MethodInfo* method)
{
    ufr_gamepad_remember_audio_manager(self);
    uint64_t count = ++g_dsAudioManagerCalls;
    if (count <= 16 || cfg_debug()) ULog("[HID] AudioGamePadManager.Init call=%llu", (unsigned long long)count);
    g_dsOriginalAudioManagerInit(self, method);
}
static void ufr_gamepad_audio_manager_joystick(void* self, void* joystick, int type, const MethodInfo* method)
{
    ufr_gamepad_remember_audio_manager(self);
    uint64_t count = ++g_dsAudioManagerCalls;
    if (count <= 16 || cfg_debug()) ULog("[HID] AudioGamePadManager._OnJoystickChanged call=%llu joystick=%p type=%d",
                                         (unsigned long long)count, joystick, type);
    g_dsOriginalAudioManagerJoystick(self, joystick, type, method);
}
static void ufr_gamepad_speaker_volume(void* owner, uint8_t volume, const MethodInfo* method)
{
    g_dsSpeakerVolumeRequested.store(volume,std::memory_order_release);
    // PC passes both output fields through, including 0xff, and clears mic gain.
    ufr_hid_set_volume_gain(volume, volume, 0);
    uint64_t count = ++g_dsSpeakerVolumeCalls;
    if (count <= 8 || cfg_debug())
        ULog("[HID] ScePad speaker volume request=%u call=%llu", volume, (unsigned long long)count);
    g_dsOriginalSpeakerVolume(owner, volume, method);
}
using UFRSetBoolVoid = void(*)(void*, bool, const MethodInfo*);
using UFRResetVoid = void(*)(void*, const MethodInfo*);
using UFRSetByteVoid = void(*)(void*, uint8_t, const MethodInfo*);
using UFRSetVolumeGainVoid = void(*)(void*, uint8_t, uint8_t, uint8_t, const MethodInfo*);
using UFRGetBool = bool(*)(void*, const MethodInfo*);
using UFRGetByte = uint8_t(*)(void*, const MethodInfo*);
struct UFRUnityColor { float r, g, b, a; };
static_assert(sizeof(UFRUnityColor) == 16 && alignof(UFRUnityColor) == alignof(float));
using UFRSetLightBarEffect = uint32_t(*)(void*, UFRUnityColor, uint8_t, const MethodInfo*);
using UFREndLightBarEffect = void(*)(void*, uint32_t, const MethodInfo*);
static UFRSetBoolVoid g_dsOriginalMotionSensorState = nullptr;
static UFRResetVoid g_dsOriginalResetOrientation = nullptr;
static UFRSetByteVoid g_dsOriginalPlayerLed = nullptr;
static UFRSetByteVoid g_dsOriginalAudioPath = nullptr;
static UFRSetBoolVoid g_dsOriginalMuteLed = nullptr;
static UFRSetVolumeGainVoid g_dsOriginalVolumeGain = nullptr;
static UFRGetBool g_dsOriginalJackState = nullptr;
static UFRGetBool g_dsOriginalMicMute = nullptr;
static UFRGetByte g_dsOriginalBatteryLevel = nullptr;
static UFRSetLightBarEffect g_dsOriginalSetLightBarEffect = nullptr;
static UFREndLightBarEffect g_dsOriginalEndLightBarEffect = nullptr;
static void ufr_gamepad_motion_sensor_state(void* owner, bool enabled, const MethodInfo* method)
{
    g_dsOriginalMotionSensorState(owner, enabled, method);
    if (g_dsActiveJoystick.load(std::memory_order_acquire)) ufr_hid_set_motion_sensor(enabled);
}
static void ufr_gamepad_reset_orientation(void* owner, const MethodInfo* method)
{
    g_dsOriginalResetOrientation(owner, method);
    if (g_dsActiveJoystick.load(std::memory_order_acquire)) ufr_hid_reset_orientation();
}
static uint8_t ufr_gamepad_color_channel(float value)
{
    if (!std::isfinite(value)) return 0;
    return uint8_t(std::lround(std::clamp(value, 0.f, 1.f) * 255.f));
}
static uint32_t ufr_gamepad_lightbar_effect(void* owner, UFRUnityColor color, uint8_t priority,
                                            const MethodInfo* method)
{
    uint32_t native = g_dsOriginalSetLightBarEffect(owner, color, priority, method);
    if (!g_dsActiveJoystick.load(std::memory_order_acquire)) return native;
    uint32_t handle = ufr_hid_begin_lightbar_effect(owner, priority,
        ufr_gamepad_color_channel(color.r), ufr_gamepad_color_channel(color.g),
        ufr_gamepad_color_channel(color.b));
    return handle ? handle : native;
}
static void ufr_gamepad_end_lightbar_effect(void* owner, uint32_t handle, const MethodInfo* method)
{
    g_dsOriginalEndLightBarEffect(owner, handle, method);
    ufr_hid_end_lightbar_effect(owner, handle);
}
static void ufr_gamepad_player_led(void* owner, uint8_t mask, const MethodInfo* method)
{
    g_dsOriginalPlayerLed(owner, mask, method);
    if (g_dsActiveJoystick.load(std::memory_order_acquire)) ufr_hid_set_player_leds(mask);
}
static void ufr_gamepad_audio_path(void* owner, uint8_t path, const MethodInfo* method)
{
    g_dsOriginalAudioPath(owner, path, method);
    if (path <= 3) {
        g_dsAudioPathRequested.store(path, std::memory_order_release);
        g_dsAudioPathExplicit.store(true, std::memory_order_release);
    }
    else ++g_dsCapabilityRejects;
}
static void ufr_gamepad_mute_led(void* owner, bool on, const MethodInfo* method)
{
    g_dsOriginalMuteLed(owner, on, method);
    if (g_dsActiveJoystick.load(std::memory_order_acquire)) ufr_hid_set_mute_led(on);
}
static void ufr_gamepad_volume_gain(void* owner, uint8_t speaker, uint8_t headphone, uint8_t microphone,
                                    const MethodInfo* method)
{
    g_dsOriginalVolumeGain(owner, speaker, headphone, microphone, method);
    if (g_dsActiveJoystick.load(std::memory_order_acquire)) ufr_hid_set_volume_gain(speaker, headphone, microphone);
}
static bool ufr_gamepad_jack_state(void* owner, const MethodInfo* method)
{
    bool native = g_dsOriginalJackState(owner, method);
    return g_dsActiveJoystick.load(std::memory_order_acquire) && g_dsJackKnown.load(std::memory_order_acquire) == 1 ?
        g_dsJackConnected.load(std::memory_order_acquire) != 0 : native;
}
static bool ufr_gamepad_mic_mute(void* owner, const MethodInfo* method)
{
    bool native = g_dsOriginalMicMute(owner, method);
    return g_dsActiveJoystick.load(std::memory_order_acquire) && g_dsMicKnown.load(std::memory_order_acquire) == 1 ?
        g_dsMicMuted.load(std::memory_order_acquire) != 0 : native;
}
static uint8_t ufr_gamepad_battery_level(void* owner, const MethodInfo* method)
{
    uint8_t native = g_dsOriginalBatteryLevel(owner, method);
    return g_dsActiveJoystick.load(std::memory_order_acquire) && g_dsBatteryKnown.load(std::memory_order_acquire) == 1 ?
        uint8_t(g_dsBatteryLevel.load(std::memory_order_acquire)) : native;
}
static int32_t ufr_gamepad_pad_handle(void* owner, const MethodInfo* method)
{
    int32_t native = g_dsOriginalPadHandle(owner, method);
    // This game's iOS TryFindSensePadHandle leaves -1, which stops the upstream
    // effect path. Index zero represents our one connected HID output device;
    // expose it only when both trigger entry points are actually implemented.
    bool available = native < 0 && g_dsOriginalSetTrigger && g_dsOriginalEndTrigger &&
                     g_dsConnected.load(std::memory_order_acquire) &&
                     g_dsActiveJoystick.load(std::memory_order_acquire);
    static std::atomic<bool> logged{false};
    if (available && !logged.exchange(true))
        ULog("[HID] ScePad native handle=%d; connected DualSense uses HID bridge handle=0 (internal field bridge)", native);
    return available ? 0 : native;
}

static bool ufr_gamepad_trigger_layout(Il2CppClass* unionClass, const MethodInfo* setter)
{
    auto valueSize = (int(*)(Il2CppClass*, uint32_t*))dlsym(RTLD_DEFAULT, "il2cpp_class_value_size");
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto offset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    auto fieldValue = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    if (!unionClass || !setter || !valueSize || !field || !offset || !fieldValue || !fromType) return false;
    if (fromType(f_method_get_param(setter, 0)) != unionClass) return false;
    uint32_t alignment = 0;
    if (valueSize(unionClass, &alignment) != 16 || alignment != 1) return false;
    // IL2CPP field offsets include the 16-byte boxed-object header.
    for (const auto& entry : {std::pair{"feedback", 16u}, {"weapon", 16u}, {"vibration", 16u},
                             {"slopeFeedback", 16u}, {"multiPositionFeedback", 16u}, {"multiPositionVibration", 16u},
                             {"mask", 27u}, {"mode", 28u}}) {
        void* member = field(unionClass, entry.first);
        if (!member || offset(member) != entry.second) return false;
    }
    const char* assembly = "?";
    struct EnumValue { const char* name; int value; };
    for (const char* enumName : {"ScePadTriggerEffectMode", "TriggerMask"}) {
        Il2CppClass* cls = ufr_find_loaded_class("Plugins.LibScePad", enumName, &assembly);
        if (!cls) return false;
        std::vector<EnumValue> values;
        if (!strcmp(enumName, "TriggerMask")) values = {{"L2",1}, {"R2",2}, {"ALL",3}};
        else values = {{"SCE_PAD_TRIGGER_EFFECT_MODE_OFF",0}, {"SCE_PAD_TRIGGER_EFFECT_MODE_FEEDBACK",1},
                       {"SCE_PAD_TRIGGER_EFFECT_MODE_WEAPON",2}, {"SCE_PAD_TRIGGER_EFFECT_MODE_VIBRATION",3},
                       {"SCE_PAD_TRIGGER_EFFECT_MODE_MULTIPLE_POSITION_FEEDBACK",4}, {"SCE_PAD_TRIGGER_EFFECT_MODE_SLOPE_FEEDBACK",5},
                       {"SCE_PAD_TRIGGER_EFFECT_MODE_MULTIPLE_POSITION_VIBRATION",6}};
        for (const auto& entry : values) {
            void* member = field(cls, entry.name); uint32_t value = 0;
            if (!member) return false;
            fieldValue(member, &value);
            if (value != (unsigned)entry.value) return false;
        }
    }
    struct Layout { const char* name; int size; std::vector<const char*> fields; };
    for (const Layout& layout : std::vector<Layout>{
        {"TriggerFeedbackEffect",2,{"position","strength"}},
        {"TriggerWeaponEffect",3,{"startPosition","endPosition","strength"}},
        {"TriggerVibrationEffect",3,{"position","amplitude","frequency"}},
        {"TriggerSlopeFeedbackEffect",4,{"startPosition","endPosition","startStrength","endStrength"}},
        {"TriggerMultiPositionFeedbackEffect",10,{"strength0","strength1","strength2","strength3","strength4","strength5","strength6","strength7","strength8","strength9"}},
        {"TriggerMultiPositionVibrationEffect",11,{"amplitude0","amplitude1","amplitude2","amplitude3","amplitude4","amplitude5","amplitude6","amplitude7","amplitude8","amplitude9","frequency"}}
    }) {
        Il2CppClass* cls = ufr_find_loaded_class("Plugins.LibScePad", layout.name, &assembly);
        if (!cls || valueSize(cls, &alignment) != layout.size || alignment != 1) return false;
        for (unsigned i = 0; i < layout.fields.size(); ++i) {
            void* member = field(cls, layout.fields[i]);
            if (!member || offset(member) != 16 + i) return false;
        }
    }
    return true;
}
static bool ufr_gamepad_lightbar_effect_layout(const MethodInfo* setter)
{
    auto valueSize = (int(*)(Il2CppClass*, uint32_t*))dlsym(RTLD_DEFAULT, "il2cpp_class_value_size");
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto offset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    if (!setter || !valueSize || !fromType || !field || !offset || !f_method_get_param_count ||
        f_method_get_param_count(setter) != 2)
        return false;
    Il2CppClass* color = fromType(f_method_get_param(setter, 0));
    uint32_t alignment = 0;
    if (!color || valueSize(color, &alignment) != 16 || alignment != 4) return false;
    for (const auto& item : {std::pair{"r",16u}, std::pair{"g",20u},
                             std::pair{"b",24u}, std::pair{"a",28u}}) {
        void* member = field(color, item.first);
        if (!member || offset(member) != item.second) return false;
    }
    const char* assembly = "?";
    Il2CppClass* expected = ufr_find_loaded_class("UnityEngine", "Color", &assembly);
    return expected && expected == color;
}
static void ufr_gamepad_hook(const MethodInfo* method, void* replacement, void** original, const char* label,
                             bool tryNear = true, bool allowAdrpFirst = false)
{
    if (!method) { ULog("[HID] %s signature unavailable; bridge skipped", label); return; }
    void* address = ufr_method_address(method, label);
    bool installed = address && ufr_trace_entry(address, replacement, original, label, tryNear, allowAdrpFirst);
    ULog("[HID] %s bridge=%s", label, installed ? "installed" : "skipped");
}
static bool ufr_gamepad_desktop_module_loaded()
{
    // Desktop mode is now compiled into the main dylib.  Keep the old image
    // probe as a compatibility fallback for older installs, but do not make
    // the trigger/menu bridge depend on a second plugin being present.
    if (ufr_desktop_module_loaded()) return true;
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* path = _dyld_get_image_name(i);
        const char* name = path ? strrchr(path, '/') : nullptr;
        if (name && !strcmp(name + 1, "libUnityDesktopMode.dylib")) return true;
    }
    return false;
}
static bool ufr_gamepad_menu_layout(const MethodInfo* method)
{
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto baseType = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_enum_basetype");
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto value = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    if (!method || !fromType || !baseType || !field || !value) return false;
    for (unsigned argument = 0; argument < 2; ++argument) {
        Il2CppClass* cls = fromType(f_method_get_param(method, argument));
        const Il2CppType* underlying = cls ? baseType(cls) : nullptr;
        if (!underlying || f_type_get_type(underlying) != 8) return false;
        std::vector<std::pair<const char*, int32_t>> expected = argument == 0 ?
            std::vector<std::pair<const char*, int32_t>>{{"LeftMenuBtn",19}, {"RightMenuBtn",20}, {"TouchPanel",22}} :
            std::vector<std::pair<const char*, int32_t>>{{"Pressed",0}, {"OnPress",1}, {"OnRelease",2}};
        for (const auto& entry : expected) {
            void* member = field(cls, entry.first); int32_t actual = -1;
            if (!member) return false;
            value(member, &actual);
            if (actual != entry.second) return false;
        }
    }
    return true;
}
static void ufr_gamepad_install_trigger_input(Il2CppClass* input)
{
    if (!ufr_gamepad_desktop_module_loaded()) return;
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto type = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto flags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    g_dsFieldGetValue = (decltype(g_dsFieldGetValue))dlsym(RTLD_DEFAULT, "il2cpp_field_get_value");
    void* suppression = field ? field(input, "m_suppressActionsForDeviceSwitch") : nullptr;
    if (!suppression || !type || !flags || !g_dsFieldGetValue ||
        (flags(suppression) & 0x10) || f_type_get_type(type(suppression)) != 2) {
        ULog("[HID] desktop trigger input: device-switch suppression field unavailable; bridge skipped"); return;
    }
    g_dsSuppressActionsField = suppression;
    void* touchIndex = field(input, "m_touchPanelBtnIndex");
    if (touchIndex && !(flags(touchIndex) & 0x10) && f_type_get_type(type(touchIndex)) == 8)
        g_dsTouchPanelIndexField = touchIndex;
    g_dsDesktopCompat = true;
    auto& observer = ufr_ds_input_observer();
    unsigned index = 0;
    for (const char* name : {"enableController", "trimNonTargetInputChecks", "disableChangeInputDeviceCheck",
                            "needProcessTryChange", "<inChangingInputDevice>k__BackingField", "m_suppressActionsForDeviceSwitch",
                            "m_hasFocusedInputFiled", "disableCheckInputForNetMask"}) {
        void* member = field(input, name);
        if (member && !(flags(member) & 0x10) && f_type_get_type(type(member)) == 2) observer.fields[index] = member;
        ++index;
    }
    void* frames = field(input, "m_suppressFramesRemaining");
    if (frames && !(flags(frames) & 0x10) && f_type_get_type(type(frames)) == 8) observer.frames = frames;
    g_dsGamepadTemplateGetter = ufr_gamepad_method(input, "get_gamepadTemplate", 18, {});
    g_dsAutoBindingMask = ufr_gamepad_method(input, "get_autoUpdateInputBindingMask", 2, {}, true);
    g_dsUnityFocused = ufr_gamepad_method(get_class("UnityEngine.CoreModule", "UnityEngine", "Application"), "get_isFocused", 2, {}, true);
    ufr_gamepad_hook(ufr_gamepad_method(input, "_OnAfterInputUpdate", 1, {}),
                     (void*)ufr_gamepad_input_update, (void**)&g_dsOriginalInputUpdate, "InputManager._OnAfterInputUpdate (read-only)");
    ufr_gamepad_hook(ufr_gamepad_method(input, "_CheckInput", 1, {}),
                     (void*)ufr_gamepad_input_check, (void**)&g_dsOriginalInputCheck, "InputManager._CheckInput (read-only)");
    ufr_gamepad_hook(ufr_gamepad_method(input, "GetGamepadTriggerValue", 12, {2}),
                     (void*)ufr_gamepad_trigger_axis, (void**)&g_dsOriginalTriggerAxis,
                     "InputManager.GetGamepadTriggerValue (desktop UI compatibility)");
    const MethodInfo* key = ufr_gamepad_method(input, "_CheckGamepadKeyCode", 2, {17,17});
    if (g_dsOriginalInputUpdate && ufr_gamepad_menu_layout(key))
        ufr_gamepad_hook(key, (void*)ufr_gamepad_key, (void**)&g_dsOriginalGamepadKey,
                         "InputManager._CheckGamepadKeyCode (separate Create/Options)");
    else ULog("[HID-input] menu key/state enums or frame observer unavailable; correction skipped");
}
static void ufr_gamepad_install_touchpad(Il2CppClass* input)
{
    auto field=(void*(*)(Il2CppClass*,const char*))dlsym(RTLD_DEFAULT,"il2cpp_class_get_field_from_name");
    auto type=(const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT,"il2cpp_field_get_type");
    auto flags=(uint32_t(*)(void*))dlsym(RTLD_DEFAULT,"il2cpp_field_get_flags");
    auto offset=(size_t(*)(void*))dlsym(RTLD_DEFAULT,"il2cpp_field_get_offset");
    auto fromType=(Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT,"il2cpp_class_from_type");
    auto get=(decltype(g_dsFieldGetValue))dlsym(RTLD_DEFAULT,"il2cpp_field_get_value");
    auto set=(decltype(g_dsFieldSetValue))dlsym(RTLD_DEFAULT,"il2cpp_field_set_value");
    auto raise=(decltype(g_dsTouchRaiseException))dlsym(RTLD_DEFAULT,"il2cpp_raise_exception");
    auto parent=(Il2CppClass*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT,"il2cpp_class_get_parent");
    if (!input || !field || !type || !flags || !offset || !fromType || !get || !set || !raise || !parent || !f_runtime_invoke) {
        ULog("[HID-input] touchpad metadata API unavailable; bridge skipped");return;
    }
    void* suppression=field(input,"m_suppressActionsForDeviceSwitch");
    if (!suppression || (flags(suppression)&0x10) || f_type_get_type(type(suppression))!=2) {
        ULog("[HID-input] touchpad device-switch field ABI mismatch; bridge skipped");return;
    }
    void* extension=field(input,"<gamepadDualShock4Extension>k__BackingField");
    if (!extension || (flags(extension)&0x10) || offset(extension)!=0xa0 || f_type_get_type(type(extension))!=18) {
        ULog("[HID-input] touchpad extension field ABI mismatch; bridge skipped");return;
    }
    const char* names[]={"onStartSwipeTouchPanel","onSwipeTouchPanel","onEndSwipeTouchPanel",
        "<isSwipingTouchPanel>k__BackingField","m_lastTouchPanelPos"};
    const size_t offsets[]={0x1a0,0x1a8,0x1b0,0x1b8,0x1bc};
    void* fields[5]{};const MethodInfo* invokes[3]{};
    for (unsigned i=0;i<5;++i) {
        fields[i]=field(input,names[i]);
        if (!fields[i] || (flags(fields[i])&0x10) || offset(fields[i])!=offsets[i]) {
            ULog("[HID-input] touchpad field layout mismatch: %s; bridge skipped",names[i]);return;
        }
        const Il2CppType* value=type(fields[i]);
        if (i<3) {
            if (!value || f_type_get_type(value)!=(i<2?21:18)) {
                ULog("[HID-input] touchpad delegate field type mismatch: %s; bridge skipped",names[i]);return;
            }
            invokes[i]=ufr_gamepad_touch_delegate_method(fromType(value),i);
            if (!invokes[i]) {
                ULog("[HID-input] touchpad closed Invoke ABI unavailable: %s; bridge skipped",names[i]);return;
            }
        } else if (i==3) {
            if (!value || f_type_get_type(value)!=2) {
                ULog("[HID-input] touchpad swipe state field type mismatch; bridge skipped");return;
            }
        } else if (!ufr_gamepad_vector2_type(value,false)) {
            ULog("[HID-input] touchpad position field type mismatch; bridge skipped");return;
        }
    }
    // Beyond.MultiAction (without generic arguments) is a class rather than
    // GENERICINST. Invoke is resolved on each field's actual closed type.
    g_dsFieldGetValue=get;g_dsFieldSetValue=set;g_dsTouchRaiseException=raise;
    g_dsSuppressActionsField=suppression;g_dsTouchExtensionField=extension;
    std::copy(std::begin(fields),std::end(fields),g_dsTouchSwipeFields);
    std::copy(std::begin(invokes),std::end(invokes),g_dsTouchDelegateInvoke);
    const char* assembly="?";
    Il2CppClass* reinput=ufr_find_loaded_class("Rewired","ReInput",&assembly);
    const MethodInfo* allowed=ufr_gamepad_method(reinput,"IsInputAllowed",2,{17},true);
    if (!allowed) allowed=ufr_gamepad_method(reinput,"IsInputAllowed",2,{8},true);
    Il2CppClass* dualsense=ufr_find_loaded_class("Rewired.ControllerExtensions","DualSenseExtension",&assembly);
    const MethodInfo* enabled=nullptr;
    for (Il2CppClass* cls=dualsense;cls && !enabled;cls=parent(cls))
        enabled=ufr_gamepad_method(cls,"get_enabled",2,{});
    if (!allowed || !enabled) {
        ULog("[HID-input] original Rewired input/extension gates unavailable; touchpad bridge skipped");return;
    }
    g_dsTouchInputAllowed=allowed;g_dsTouchExtensionEnabled=enabled;
    for (unsigned i=0;i<2;++i) {
        Il2CppClass* cls=ufr_find_loaded_class("Rewired.ControllerExtensions",i?"DualShock4Extension":"DualSenseExtension",&assembly);
        const MethodInfo* method=ufr_gamepad_touch_position_method(cls);
        ufr_gamepad_hook(method,i?(void*)ufr_gamepad_touch_position<1>:(void*)ufr_gamepad_touch_position<0>,
            (void**)&g_dsOriginalTouchPosition[i],i?"DualShock4.GetTouchPosition (original PC input)":"DualSense.GetTouchPosition (original PC input)");
    }
    if (!g_dsOriginalInputUpdate)
        ufr_gamepad_hook(ufr_gamepad_method(input,"_OnAfterInputUpdate",1,{}),(void*)ufr_gamepad_input_update,
            (void**)&g_dsOriginalInputUpdate,"InputManager._OnAfterInputUpdate (touchpad input)");
    if (!g_dsOriginalGamepadKey) {
        const MethodInfo* key=ufr_gamepad_method(input,"_CheckGamepadKeyCode",2,{17,17});
        if (g_dsOriginalInputUpdate && ufr_gamepad_menu_layout(key))
            ufr_gamepad_hook(key,(void*)ufr_gamepad_key,(void**)&g_dsOriginalGamepadKey,"InputManager.TouchPanel (physical click)");
    }
    ufr_gamepad_hook(ufr_gamepad_method(input,"_ControllerTouchPanelTick",1,{}),(void*)ufr_gamepad_touch_tick,
        (void**)&g_dsOriginalTouchTick,"InputManager touchpad (original swipe delegates)");
    bool ready=g_dsOriginalTouchPosition[0] && g_dsOriginalTouchPosition[1] && g_dsOriginalTouchTick &&
        g_dsOriginalInputUpdate && g_dsOriginalGamepadKey;
    g_dsTouchpadBridgeReady.store(ready,std::memory_order_release);
    ULog("[HID-input] original PC touchpad ready=%d: two contacts, physical click, existing swipe delegates",ready);
}
#include "UFRGamepadVibration.hpp"
#include "UFRGamepadAudio.hpp"
#include "UFRGamepadFeedbackTrace.hpp"
#include "UFRGamepadIconBridge.hpp"

static void ufr_gamepad_lua_probe_install();
static void ufr_install_gamepad_bridge(void)
{
    if (!cfg_hid()) return;
    const char* assembly = "?";
    Il2CppClass* setting = ufr_find_loaded_class("Beyond", "GameSetting", &assembly);
    g_dsMotionSetting = ufr_gamepad_method(setting, "get_controllerCachedMotion", 2, {}, true);
    g_dsTriggerSetting = ufr_gamepad_method(setting, "get_controllerCachedTriggerEffect", 2, {}, true);
    if (!cfg_rt_code()) { ULog("[HID] Unity code rewriting disabled; native bridge skipped; HID test remains available"); return; }
    Il2CppClass* input = ufr_find_loaded_class("Beyond.Input", "InputManager", &assembly);
    g_dsJoystickGetter = ufr_gamepad_method(input, "get_joystick", 18, {});
    g_dsUsingController = ufr_gamepad_method(input, "get_usingController", 2, {});
    Il2CppClass* device = ufr_find_loaded_class("Beyond", "DeviceInfo", &assembly);
    g_dsDeviceInputType = ufr_gamepad_method(device, "get_inputType", 17, {}, true);
    g_dsDevicePlatform = ufr_gamepad_method(device, "get_platform", 17, {}, true);
    Il2CppClass* controller = ufr_find_loaded_class("Rewired", "Controller", &assembly);
    g_dsControllerName = ufr_gamepad_method(controller, "get_name", 14, {});
    if (!g_dsJoystickGetter || !g_dsControllerName || !g_dsUsingController) {
        ULog("[HID] DualSense game-controller identification unavailable; native bridge skipped"); return;
    }
    ufr_gamepad_init_input_observer();
    ufr_gamepad_hook(ufr_gamepad_method(input, "VibrateController", 1, {12,12}), (void*)ufr_gamepad_vibrate,
                     (void**)&g_dsOriginalVibrateController, "InputManager.VibrateController");
    ufr_gamepad_hook(ufr_gamepad_method(input, "_SetJoystick", 1, {18}), (void*)ufr_gamepad_set_joystick,
                     (void**)&g_dsOriginalSetJoystick, "InputManager._SetJoystick");
    ufr_gamepad_install_trigger_input(input);
    Il2CppClass* rewiredDualSense = ufr_find_loaded_class("Rewired.ControllerExtensions", "DualSenseExtension", &assembly);
    ufr_gamepad_hook(ufr_gamepad_rewired_trigger_method(rewiredDualSense), (void*)ufr_gamepad_rewired_trigger,
                     (void**)&g_dsOriginalRewiredSetTrigger, "Rewired.DualSenseExtension.SetTriggerEffect");
    ufr_gamepad_install_touchpad(input);
    ufr_gamepad_install_icon_bridge();
    Il2CppClass* joystick = ufr_find_loaded_class("Rewired", "Joystick", &assembly);
    const MethodInfo* commonMotor = ufr_gamepad_method(joystick, "SetVibration", 1, {8,12,12,2});
    void* commonMotorAddress = commonMotor ? ufr_method_address(commonMotor, "Joystick.SetVibration common target") : nullptr;
    ufr_gamepad_hook(commonMotor, (void*)ufr_gamepad_motor,
                     (void**)&g_dsOriginalJoystickVibrate, "Joystick.SetVibration(int,float,float,bool)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12}), (void*)ufr_gamepad_motor_level,
                     (void**)&g_dsOriginalMotorLevel, "Joystick.SetVibration(int,float)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12,12}), (void*)ufr_gamepad_motor_duration,
                     (void**)&g_dsOriginalMotorDuration, "Joystick.SetVibration(int,float,float)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12,2}), (void*)ufr_gamepad_motor_other,
                     (void**)&g_dsOriginalMotorOther, "Joystick.SetVibration(int,float,bool)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "SetVibration", 1, {12,12}), (void*)ufr_gamepad_stereo,
                     (void**)&g_dsOriginalStereo, "Joystick.SetVibration(float,float)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "SetVibration", 1, {12,12,12,12}), (void*)ufr_gamepad_stereo_timed,
                     (void**)&g_dsOriginalStereoTimed, "Joystick.SetVibration(float,float,float,float)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "StopVibration", 1, {}), (void*)ufr_gamepad_stop,
                     (void**)&g_dsOriginalJoystickStop, "Joystick.StopVibration");
    ufr_gamepad_install_vibration_capabilities(joystick, commonMotorAddress);
    Il2CppClass* audio = ufr_find_loaded_class("Beyond.Gameplay.Audio", "AudioGamePadManager", &assembly);
    ufr_gamepad_hook(ufr_gamepad_method(audio, "_ObsoleteVibrate", 1, {2}), (void*)ufr_gamepad_audio_vibrate,
                     (void**)&g_dsOriginalObsoleteVibrate, "AudioGamePadManager._ObsoleteVibrate");
    auto audioField = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto audioFieldOffset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    if (audio && audioField && audioFieldOffset) {
        void* field = audioField(audio, "<scePad>k__BackingField");
        if (field && audioFieldOffset(field) >= 16) {
            g_dsAudioPadField = field;
            g_dsAudioPadOffset = audioFieldOffset(field);
        }
        auto type=(const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT,"il2cpp_field_get_type");
        auto flags=(uint32_t(*)(void*))dlsym(RTLD_DEFAULT,"il2cpp_field_get_flags");
        const char* names[]={"m_wwiseMotionOutputDeviceId","m_wwiseControllerSpeakerOutputDeviceId",
            "m_cachedMotionOutputId","m_cachedControllerSpeakerOutputId","stillVibrateWhenUsingKeyboardAndMouse"};
        for (unsigned i=0;type && flags && i<5;++i) {
            void* field=audioField(audio,names[i]);const Il2CppType* value=field?type(field):nullptr;
            int expected=i<2?11:i<4?9:2;
            if (field && value && !(flags(field)&0x10) && f_type_get_type(value)==expected && audioFieldOffset(field)>=16)
                g_dsAudioFeedbackOffsets[i]=audioFieldOffset(field);
        }
    }
    if (g_dsAudioPadField) {
        ufr_gamepad_hook(ufr_gamepad_method_named(audio, "Init", 0), (void*)ufr_gamepad_audio_manager_init,
                         (void**)&g_dsOriginalAudioManagerInit, "AudioGamePadManager.Init");
        ufr_gamepad_hook(ufr_gamepad_method_named(audio, "_OnJoystickChanged", 2), (void*)ufr_gamepad_audio_manager_joystick,
                         (void**)&g_dsOriginalAudioManagerJoystick, "AudioGamePadManager._OnJoystickChanged");
    } else ULog("[HID] AudioGamePadManager.scePad field unavailable; internal audio bridge skipped");
    Il2CppClass* pad = ufr_find_loaded_class("Beyond.Gameplay.Audio", "ScePadManager", &assembly);
    auto padField = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto padFieldType = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto padFieldOffset = (size_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    auto padFieldFlags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    if (pad && padField && padFieldType && padFieldOffset && padFieldFlags) {
        void* field = padField(pad, "m_currScePadHandle");
        const Il2CppType* type = field ? padFieldType(field) : nullptr;
        if (field && type && !(padFieldFlags(field) & 0x10) && f_type_get_type(type) == 8 &&
            padFieldOffset(field) >= 16) {
            g_dsPadHandleField = field;
            g_dsPadHandleOffset = padFieldOffset(field);
        }
    }
    const MethodInfo* setter = ufr_gamepad_method(pad, "SetTriggerEffect", 9, {17,5});
    Il2CppClass* effect = ufr_find_loaded_class("Plugins.LibScePad", "TriggerEffectCommandUnion", &assembly);
    if (ufr_gamepad_trigger_layout(effect, setter)) {
        // Install release first: opaque handles must never be returned without a
        // matching EndTriggerEffect interceptor able to release them.
        ufr_gamepad_hook(ufr_gamepad_method(pad, "EndTriggerEffect", 1, {9}), (void*)ufr_gamepad_end_trigger,
                         (void**)&g_dsOriginalEndTrigger, "ScePadManager.EndTriggerEffect", false, true);
        if (g_dsOriginalEndTrigger)
            ufr_gamepad_hook(setter, (void*)ufr_gamepad_trigger, (void**)&g_dsOriginalSetTrigger, "ScePadManager.SetTriggerEffect");
        if (g_dsOriginalSetTrigger && g_dsOriginalEndTrigger)
            ufr_gamepad_hook(ufr_gamepad_method(pad, "get_currHandle", 8, {}), (void*)ufr_gamepad_pad_handle,
                             (void**)&g_dsOriginalPadHandle, "ScePadManager.get_currHandle");
        if (g_dsPadHandleField)
            ufr_gamepad_hook(ufr_gamepad_method(pad, "TryFindSensePadHandle", 2, {}),
                             (void*)ufr_gamepad_try_find_pad, (void**)&g_dsOriginalTryFindPad,
                             "ScePadManager.TryFindSensePadHandle (internal handle)");
        else ULog("[HID] ScePad m_currScePadHandle field unavailable; internal handle fallback skipped");
    } else ULog("[HID] ScePad trigger ABI/layout not verified; trigger bridge skipped");
    ufr_gamepad_hook(ufr_gamepad_method(pad, "SetControllerSpeakerVolume", 1, {5}),
                     (void*)ufr_gamepad_speaker_volume, (void**)&g_dsOriginalSpeakerVolume,
                     "ScePadManager.SetControllerSpeakerVolume", false, true);
    // PC libScePad exposes motion/orientation, LEDs, audio path and
    // read-state helpers as separate entry points.  Install only exact
    // primitive signatures; an absent or changed method remains on the
    // original implementation instead of guessing an ABI.
    ufr_gamepad_hook(ufr_gamepad_method(pad, "SetMotionSensorState", 1, {2}),
                     (void*)ufr_gamepad_motion_sensor_state, (void**)&g_dsOriginalMotionSensorState,
                     "ScePadManager.SetMotionSensorState", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "ResetOrientation", 1, {}),
                     (void*)ufr_gamepad_reset_orientation, (void**)&g_dsOriginalResetOrientation,
                     "ScePadManager.ResetOrientation", false, true);
    const MethodInfo* lightBarEffect = ufr_gamepad_method(pad, "SetLightBarEffect", 9, {17,5});
    const MethodInfo* endLightBarEffect = ufr_gamepad_method(pad, "EndLightBarEffect", 1, {9});
    if (ufr_gamepad_lightbar_effect_layout(lightBarEffect) && endLightBarEffect) {
        ufr_gamepad_hook(endLightBarEffect, (void*)ufr_gamepad_end_lightbar_effect,
                         (void**)&g_dsOriginalEndLightBarEffect,
                         "ScePadManager.EndLightBarEffect", false, true);
        if (g_dsOriginalEndLightBarEffect)
            ufr_gamepad_hook(lightBarEffect, (void*)ufr_gamepad_lightbar_effect,
                             (void**)&g_dsOriginalSetLightBarEffect,
                             "ScePadManager.SetLightBarEffect", false, true);
        g_dsLightbarEffectReady.store(g_dsOriginalSetLightBarEffect && g_dsOriginalEndLightBarEffect,
                                      std::memory_order_release);
    } else {
        ULog("[HID] ScePadManager LightBarEffect ABI/layout not verified; lightbar effect bridge skipped");
    }
    ufr_gamepad_hook(ufr_gamepad_method(pad, "SetPlayerLed", 1, {5}),
                     (void*)ufr_gamepad_player_led, (void**)&g_dsOriginalPlayerLed,
                     "ScePadManager.SetPlayerLed", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "SetAudioOutPath", 1, {5}),
                     (void*)ufr_gamepad_audio_path, (void**)&g_dsOriginalAudioPath,
                     "ScePadManager.SetAudioOutPath", false, true);
    const MethodInfo* muteLed = ufr_gamepad_method(pad, "SetMuteButtonLed", 1, {2});
    if (!muteLed) muteLed = ufr_gamepad_method(pad, "SetMuteLed", 1, {2});
    ufr_gamepad_hook(muteLed, (void*)ufr_gamepad_mute_led, (void**)&g_dsOriginalMuteLed,
                     "ScePadManager.SetMuteButtonLed", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "SetVolumeGain", 1, {5,5,5}),
                     (void*)ufr_gamepad_volume_gain, (void**)&g_dsOriginalVolumeGain,
                     "ScePadManager.SetVolumeGain", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "GetJackState", 2, {}),
                     (void*)ufr_gamepad_jack_state, (void**)&g_dsOriginalJackState,
                     "ScePadManager.GetJackState", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "GetMicrophoneMute", 2, {}),
                     (void*)ufr_gamepad_mic_mute, (void**)&g_dsOriginalMicMute,
                     "ScePadManager.GetMicrophoneMute", false, true);
    ufr_gamepad_hook(ufr_gamepad_method(pad, "GetBatteryLevel", 5, {}),
                     (void*)ufr_gamepad_battery_level, (void**)&g_dsOriginalBatteryLevel,
                     "ScePadManager.GetBatteryLevel", false, true);
    ULog("[HID] ScePad 16-byte value ABI, byte fields, effect enums and L2/R2 masks verified");
    // Wwise/audio interposition is opt-in: the native audio path must stay
    // untouched unless the user explicitly asks for the experimental routing.
    if (cfg_hid_audio()) ufr_gamepad_audio_install();
    else ULog("[HID] Wwise audio hooks disabled (UFR_HID_AUDIO=0); native audio path untouched");
    ufr_feedback_install();
}

#include "UFRGamepadLuaProbe.hpp"
#include "UFRGamepadAudioInspector.hpp"

// In desktop mode on the iOS client, DeviceInfo.isMobile becomes false so
// Lua scripts such as GachaLauncherCtrl access PSTriggerEffectCfg.commands[0].
// The iOS build strips PSTriggerEffectCfg.commands, causing an uncaught nil
// index error that aborts GachaLauncherCtrl:Start() and leaves PhaseManager
// stuck in Push/TransitionIn (breaking both R2 pull and O skip).
// A neutral union preserves the xLua value type. C++ supplies authored bytes
// to the HID bridge only when the matching indexed read leads to a blank request.
static const char* const kUFRTriggerCfgCompatLua = R"ufrlua(
local cs = _G.CS
local xluaLib = _G.xlua
if (type(cs) ~= 'table' and type(cs) ~= 'userdata') or type(xluaLib) ~= 'table' or type(xluaLib.getmetatable) ~= 'function' then
    return false, 'xlua-unavailable'
end
local okCfg, cfgType = pcall(function() return cs.Beyond.Input.PSTriggerEffectCfg end)
if not okCfg or cfgType == nil then
    return false, 'cfg-type-unavailable'
end
local okUnion, unionCtor = pcall(function() return cs.Plugins.LibScePad.TriggerEffectCommandUnion end)
if not okUnion or unionCtor == nil then
    return false, 'union-type-unavailable'
end
local okCmd, neutralCmd = pcall(function() return unionCtor() end)
if not okCmd or neutralCmd == nil then
    return false, 'union-ctor-failed'
end
local okMt, mt = pcall(xluaLib.getmetatable, cfgType)
if not okMt or type(mt) ~= 'table' then
    return false, 'metatable-unavailable'
end
if mt.__ufrTriggerCfgPatched then
    return true, 'already-installed'
end
local origIndex = mt.__index
if type(origIndex) ~= 'function' then
    return false, 'unexpected-index-type'
end
local hint = _G.__UFRTriggerCfgHint
if type(hint) ~= 'function' then
    return false, 'hint-unavailable'
end
local function objectPath(obj)
    local okPath, path = pcall(function()
        local current = origIndex(obj, 'name'):gsub('%(Clone%)$', '')
        local parent = origIndex(obj, 'transform').parent
        while parent ~= nil do
            current = parent.name:gsub('%(Clone%)$', '') .. '/' .. current
            parent = parent.parent
        end
        return current
    end)
    if not okPath then
        hint('')
        return nil
    end
    return path
end
local neutralCommands = setmetatable({ Length = 1, Count = 1 }, {
    __index = function(_, idx)
        if type(idx) ~= 'number' or idx < 0 or idx % 1 ~= 0 then
            return nil
        end
        return neutralCmd
    end,
})
mt.__index = function(obj, key)
    local value = origIndex(obj, key)
    if key ~= 'commands' or value ~= nil then
        return value
    end
    local path = objectPath(obj)
    if path == nil then
        return neutralCommands
    end
    local count = hint(path) or 1
    return setmetatable({ Length = count, Count = count }, {
        __index = function(_, idx)
            if type(idx) ~= 'number' or idx < 0 or idx % 1 ~= 0 then
                return nil
            end
            hint(path, idx)
            return neutralCmd
        end,
    })
end
mt.__ufrTriggerCfgPatched = true
return true, 'installed-pc-trigger-hints'
)ufrlua";

struct UFRTriggerCfgLuaAPI {
    int (*getTop)(void*) = nullptr;
    void (*setTop)(void*, int) = nullptr;
    int (*load)(void*, UFRLuaReader, void*, const char*, const char*) = nullptr;
    int (*pcall)(void*, int, int, int, intptr_t, void*) = nullptr;
    int (*type)(void*, int) = nullptr;
    int (*toBoolean)(void*, int) = nullptr;
    const char* (*toString)(void*, int, size_t*) = nullptr;
    void (*pushClosure)(void*, int(*)(void*), int) = nullptr;
    void (*setGlobal)(void*, const char*) = nullptr;
    long long (*toInteger)(void*, int, int*) = nullptr;
    void (*pushInteger)(void*, long long) = nullptr;
};

static UFRTriggerCfgLuaAPI g_dsTriggerCfgLuaAPI;

static int ufr_gamepad_lua_trigger_cfg_hint(void* state)
{
    const auto& api = g_dsTriggerCfgLuaAPI;
    const int argc = api.getTop(state);
    if ((argc != 1 && argc != 2) || api.type(state, 1) != 4) return 0;
    size_t pathSize = 0;
    const char* path = api.toString(state, 1, &pathSize);
    const auto* profile = ufr_gamepad_trigger_cfg_profile({path, pathSize});
    if (argc == 1) {
        if (!profile) g_dsTriggerCfgHint = {};
        if (!profile) return 0;
        api.pushInteger(state, static_cast<long long>(profile->count));
        return 1;
    }
    int integer = 0;
    const long long index = api.toInteger(state, 2, &integer);
    g_dsTriggerCfgHint = {};
    if (integer && index >= 0 && profile && static_cast<size_t>(index) < profile->count) {
        g_dsTriggerCfgHint = {profile, static_cast<size_t>(index), since_start()};
    } else if (integer) {
        static std::atomic<unsigned> neutralLogs{0};
        if (neutralLogs.fetch_add(1, std::memory_order_relaxed) < 16)
            ULog("[HID-lua] trigger-cfg object=%.*s index=%lld source=neutralCommands",
                 int(std::min<size_t>(pathSize, 256)), path, index);
    }
    return 0;
}

static void* g_dsTriggerCfgLuaState = nullptr;
static std::string g_dsTriggerCfgLastStatus;

static const char* ufr_gamepad_trigger_cfg_reader(void*, void* context, size_t* size)
{
    bool* supplied = static_cast<bool*>(context);
    if (*supplied) { *size = 0; return nullptr; }
    *supplied = true;
    *size = strlen(kUFRTriggerCfgCompatLua);
    return kUFRTriggerCfgCompatLua;
}

static bool ufr_gamepad_trigger_cfg_compat_needed(bool desktopMode, Il2CppClass* cfgClass,
                                                  void* commandsField, const MethodInfo* commandsGetter,
                                                  Il2CppClass* unionClass)
{
    return desktopMode && cfgClass && !commandsField && !commandsGetter && unionClass;
}

static bool ufr_gamepad_probe_trigger_cfg_compat(void)
{
    if (!ufr_gamepad_desktop_module_loaded()) return false;
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    if (!field) return false;
    const char* assembly = "?";
    Il2CppClass* cfgClass = ufr_find_loaded_class("Beyond.Input", "PSTriggerEffectCfg", &assembly);
    Il2CppClass* unionClass = ufr_find_loaded_class("Plugins.LibScePad", "TriggerEffectCommandUnion", &assembly);
    void* commandsField = cfgClass ? field(cfgClass, "commands") : nullptr;
    const MethodInfo* commandsGetter = cfgClass ? ufr_gamepad_method_named(cfgClass, "get_commands", 0) : nullptr;
    return ufr_gamepad_trigger_cfg_compat_needed(true, cfgClass, commandsField, commandsGetter, unionClass);
}

static bool ufr_gamepad_run_trigger_cfg_lua(void* state, const UFRTriggerCfgLuaAPI& api, std::string& status)
{
    if (!state || !api.getTop || !api.setTop || !api.load || !api.pcall ||
        !api.type || !api.toBoolean || !api.toString || !api.pushClosure ||
        !api.setGlobal || !api.toInteger || !api.pushInteger) {
        status = "lua-api-unavailable";
        return false;
    }
    if (state == g_dsTriggerCfgLuaState) {
        status = "cached";
        return true;
    }
    const int top = api.getTop(state);
    g_dsTriggerCfgLuaAPI = api;
    g_dsTriggerCfgHint = {};
    api.pushClosure(state, ufr_gamepad_lua_trigger_cfg_hint, 0);
    api.setGlobal(state, "__UFRTriggerCfgHint");
    bool supplied = false;
    int result = api.load(state, ufr_gamepad_trigger_cfg_reader, &supplied, "@ufr-trigger-cfg-compat-v2", "t");
    if (!result) result = api.pcall(state, 0, 2, 0, 0, nullptr);
    if (result) {
        size_t size = 0;
        const char* message = api.toString(state, -1, &size);
        status = message && size ? std::string(message, std::min<size_t>(size, 256)) : "lua-call-failed";
        api.setTop(state, top);
        g_dsTriggerCfgCompatInstalled.store(false, std::memory_order_release);
        return false;
    }
    const bool ok = api.type(state, -2) == 1 && api.toBoolean(state, -2) != 0;
    size_t reasonLen = 0;
    const char* reason = api.type(state, -1) == 4 ? api.toString(state, -1, &reasonLen) : nullptr;
    status = reason && reasonLen ? std::string(reason, std::min<size_t>(reasonLen, 128)) :
             (ok ? "installed" : "invalid-result");
    api.setTop(state, top);
    if (ok) {
        g_dsTriggerCfgLuaState = state;
        g_dsTriggerCfgCompatInstalled.store(true, std::memory_order_release);
        return true;
    }
    g_dsTriggerCfgCompatInstalled.store(false, std::memory_order_release);
    return false;
}

static void ufr_gamepad_sync_trigger_cfg_lua(void* state, const UFRTriggerCfgLuaAPI& api)
{
    if (!state || state == g_dsTriggerCfgLuaState) return;
    if (!ufr_gamepad_probe_trigger_cfg_compat()) return;
    std::string status;
    const bool ok = ufr_gamepad_run_trigger_cfg_lua(state, api, status);
    if (ok) {
        g_dsTriggerCfgLastStatus = status;
        ULog("[HID-lua] PSTriggerEffectCfg.commands desktop-compat shim %s (state=%p; iOS binary lacks commands field)",
             status.c_str(), state);
    } else if (status != g_dsTriggerCfgLastStatus) {
        g_dsTriggerCfgLastStatus = status;
        ULog("[HID-lua] PSTriggerEffectCfg.commands desktop-compat shim deferred/failed: %s (state=%p)",
             status.c_str(), state);
    }
}

static void ufr_gamepad_inspect(void)
{
    if (!g_dsInspectRequested.exchange(false, std::memory_order_acq_rel)) return;
    ufr_gamepad_audio_inspect();
    Class gc = NSClassFromString(@"GCController");
    auto object = (id(*)(id, SEL))objc_msgSend;
    auto integer = (NSInteger(*)(id, SEL))objc_msgSend;
    auto get = [object](id value, const char* name)->id {
        SEL selector = sel_registerName(name);
        return [value respondsToSelector:selector] ? object(value, selector) : nil;
    };
    NSArray* controllers = get((id)gc, "controllers");
    for (id controller in controllers) {
        id pad = get(controller, "extendedGamepad"), haptics = get(controller, "haptics");
        ULog("[HID-inspect] GameController vendor=%s category=%s playerIndex=%ld profile=%s menu=%p options=%p haptics=%s localities=%s",
             [get(controller, "vendorName") UTF8String], [get(controller, "productCategory") UTF8String],
             (long)integer(controller, sel_registerName("playerIndex")), NSStringFromClass([pad class]).UTF8String,
             (__bridge void*)get(pad, "buttonMenu"), (__bridge void*)get(pad, "buttonOptions"),
             NSStringFromClass([haptics class]).UTF8String, [get(haptics, "supportedLocalities") description].UTF8String);
    }
    ULog("[HID-inspect] read-only inputType=%d platform=%d desktopModule=%d axisCalls=%llu fallback=%llu originalL2=%.3f originalR2=%.3f",
         g_dsGameInputType.load(), g_dsGamePlatform.load(), ufr_gamepad_desktop_module_loaded(),
         (unsigned long long)g_dsGameAxisCalls.load(), (unsigned long long)g_dsAxisFallbacks.load(),
         g_dsOriginalAxes[0].load(), g_dsOriginalAxes[1].load());
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    auto fields = (void*(*)(Il2CppClass*, void**))dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    auto fieldName = (const char*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    auto fieldType = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto fieldFlags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    Il2CppObject* input = ufr_gamepad_observed_input();
    if (input && objectClass && fields && fieldName && fieldType && fieldFlags && g_dsFieldGetValue) {
        std::vector<std::pair<const char*, Il2CppObject*>> objects{{"InputManager", input}};
        for (unsigned i = 0; i < objects.size(); ++i) {
            auto entry = objects[i]; void* iterator = nullptr;
            while (void* member = fields(objectClass(entry.second), &iterator)) {
                if (fieldFlags(member) & 0x10) continue;
                const char* name = fieldName(member); int typeCode = f_type_get_type(fieldType(member));
                if (typeCode == 2) { bool value = false; g_dsFieldGetValue(entry.second, member, &value);
                    ULog("[HID-inspect] field=%s.%s bool=%d", entry.first, name, value); }
                else if (typeCode == 8) { int32_t value = 0; g_dsFieldGetValue(entry.second, member, &value);
                    ULog("[HID-inspect] field=%s.%s int=%d", entry.first, name, value); }
                else if (!i && (strstr(name, "m_rootGroup") || strstr(name, "GamepadChecker") || strstr(name, "m_keyCaches"))) {
                    Il2CppObject* value = nullptr; g_dsFieldGetValue(entry.second, member, &value);
                    if (value) objects.push_back({name, value});
                }
            }
        }
    }
    const char* assembly = "?";
    struct Target { const char* ns; const char* name; };
    for (Target target : {Target{"Beyond", "DeviceInfo"}, {"Beyond.Input", "InputManager"},
                          {"Beyond.Gameplay", "EffectManager"}, {"Rewired.ControllerExtensions", "DualSenseExtension"},
                          {"", "AkSoundEngine"}, {"", "AkSoundEnginePINVOKE"}}) {
        Il2CppClass* cls = ufr_find_loaded_class(target.ns, target.name, &assembly);
        if (!cls) continue;
        void* iterator = nullptr;
        while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
            const char* name = f_method_get_name(method);
            if (!name || (!strstr(name, "Trigger") && !strstr(name, "InputDevice") && !strstr(name, "InputType") &&
                !strstr(name, "Capture") && !strstr(name, "Version") && !strstr(name, "GetOutput") &&
                !strstr(name, "GetDevice") && !strstr(name, "AddOutput") && !strstr(name, "controllerType") &&
                !strstr(name, "inputType") && !strstr(name, "platform") && !strstr(name, "_Init") &&
                !strstr(name, "_OnJoystick") && !strstr(name, "_CheckInput") && !strstr(name, "_SetJoystick") &&
                !strstr(name, "_SyncUsingController") && !strstr(name, "_TryStop") && !strstr(name, "GetKey") &&
                !strstr(name, "get_is") && !strstr(name, "get_supports"))) continue;
            void* address = *(void**)method;
            Dl_info image{}; dladdr(address, &image);
            ULog("[HID-inspect] method=%s.%s.%s argc=%u native=%p offset=0x%llx",
                 target.ns, target.name, name, f_method_get_param_count(method), address,
                 (unsigned long long)((uintptr_t)address - (uintptr_t)image.dli_fbase));
            if (!strcmp(target.name, "DeviceInfo") && f_method_get_param_count(method) == 0 &&
                f_type_get_type(f_method_get_return_type(method)) == 2) {
                Il2CppObject* boxed = ufr_gamepad_invoke(method, nullptr);
                void* value = boxed && f_object_unbox ? f_object_unbox(boxed) : nullptr;
                if (value) ULog("[HID-inspect] DeviceInfo.%s=%d", name, *(bool*)value);
            }
        }
    }
    // Inspect the exported registration list without creating plugins, changing
    // factories, or opening audio devices. Only the common 40-byte prefix is read.
    struct Registration { void* next; uint32_t type, company, plugin, padding; void* factory; void* params; };
    static_assert(sizeof(Registration) == 40);
    void** head = (void**)dlsym(RTLD_DEFAULT, "g_pAKPluginList");
    std::vector<UFRRegion> regions;
    if (!head || !ufr_regions(head, sizeof(*head), regions)) { ULog("[HID-inspect] Wwise registration list unavailable"); return; }
    std::vector<void*> seen;
    void* node = *head;
    while (node && seen.size() < 256 && std::find(seen.begin(), seen.end(), node) == seen.end()) {
        regions.clear();
        if (!ufr_regions(node, sizeof(Registration), regions)) break;
        Registration value{}; memcpy(&value, node, sizeof(value)); seen.push_back(node);
        Dl_info image{}; dladdr(value.factory, &image);
        ULog("[HID-inspect] Wwise registration type=%u company=%u plugin=%u factory=%p offset=0x%llx image=%s",
             value.type, value.company, value.plugin, value.factory,
             (unsigned long long)((uintptr_t)value.factory - (uintptr_t)image.dli_fbase), image.dli_fname ?: "unknown");
        node = value.next;
    }
}
