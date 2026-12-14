// Capability bridge exposing the verified HID vibration backend.
#pragma once

// Expose the capabilities of the working HID backend to the selected Rewired
// joystick. Never modify Rewired's internal hardware capability fields.
using UFRJoystickSupportsVibration = bool(*)(void*, const MethodInfo*);
using UFRJoystickMotorCount = int32_t(*)(void*, const MethodInfo*);
static UFRJoystickSupportsVibration g_dsOriginalSupportsVibration = nullptr;
static UFRJoystickMotorCount g_dsOriginalMotorCount = nullptr;

static bool ufr_gamepad_vibration_backend(void* joystick)
{
    if (!g_dsRumbleBridgeComplete.load(std::memory_order_acquire) ||
        !g_dsConnected.load(std::memory_order_acquire) || !g_dsOutputReady.load(std::memory_order_acquire)) return false;
    uint64_t time = g_dsInputSnapshot.load(std::memory_order_acquire) >> 16;
    uint64_t now = uint64_t((since_start() + 1) * 1000);
    if (!time || now < time || now - time > 250) return false;
    Il2CppObject* input = ufr_gamepad_observed_input();
    return input && joystick && ufr_gamepad_invoke(g_dsJoystickGetter, input) == joystick &&
           ufr_gamepad_is_dualsense(joystick);
}
static bool ufr_gamepad_supports_vibration(void* joystick, const MethodInfo* method)
{
    bool native = g_dsOriginalSupportsVibration(joystick, method);
    ++g_dsVibrationCapabilityChecks;
    if (!ufr_gamepad_vibration_backend(joystick)) return native;
    g_dsNativeSupportsVibration.store(native, std::memory_order_relaxed);
    if (!native) ++g_dsVibrationCapabilityFallbacks;
    return true;
}
static int32_t ufr_gamepad_motor_count(void* joystick, const MethodInfo* method)
{
    int32_t native = g_dsOriginalMotorCount(joystick, method);
    if (native < 0 || native >= 2 || !ufr_gamepad_vibration_backend(joystick)) return native;
    g_dsNativeMotorCount.store(native, std::memory_order_relaxed);
    ++g_dsMotorCountFallbacks;
    return 2;
}

// Some short overloads cannot be safely relocated by the entry hook. Accept
// only the exact argument setup observed in this client followed by a plain B
// to the already hooked common overload. No code is changed in these stubs.
static bool ufr_gamepad_motor_alias(void* address, void* target, std::initializer_list<uint32_t> prefix)
{
    if (!address || !target || ((uintptr_t)address & 3) || ((uintptr_t)target & 3) || prefix.size() > 2) return false;
    std::vector<UFRRegion> regions;
    if (!ufr_regions(address, (prefix.size() + 1) * sizeof(uint32_t), regions)) return false;
    const auto* code = (const uint32_t*)address;
    unsigned index = 0;
    for (uint32_t expected : prefix) if (code[index++] != expected) return false;
    uint32_t branch = code[index];
    if ((branch & 0xfc000000u) != 0x14000000u) return false;
    int64_t displacement = branch & 0x03ffffffu;
    if (displacement & 0x02000000) displacement -= 0x04000000;
    return (uintptr_t)((intptr_t)(code + index) + displacement * 4) == (uintptr_t)target;
}
static bool ufr_gamepad_motor_path(const MethodInfo* method, bool hooked, void* target,
                                   std::initializer_list<uint32_t> prefix)
{
    if (hooked) return true;
    void* address = method ? ufr_method_address(method, "Joystick.SetVibration alias") : nullptr;
    bool covered = ufr_gamepad_motor_alias(address, target, prefix);
    ULog("[HID] short vibration overload coverage=%s", covered ? "verified common target" : "unavailable");
    return covered;
}
static void ufr_gamepad_install_vibration_capabilities(Il2CppClass* joystick, void* common)
{
    bool level = ufr_gamepad_motor_path(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12}),
                                      g_dsOriginalMotorLevel != nullptr, common, {0x1e2703e1,0x52800002});
    bool duration = ufr_gamepad_motor_path(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12,12}),
                                         g_dsOriginalMotorDuration != nullptr, common, {0x52800002});
    bool other = ufr_gamepad_motor_path(ufr_gamepad_method(joystick, "SetVibration", 1, {8,12,2}),
                                      g_dsOriginalMotorOther != nullptr, common, {0x1e2703e1});
    if (!g_dsOriginalJoystickVibrate || !g_dsOriginalJoystickStop || !g_dsOriginalStereo ||
        !g_dsOriginalStereoTimed || !level || !duration || !other) {
        ULog("[HID] vibration capabilities unchanged: SetVibration / StopVibration coverage incomplete"); return;
    }
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "get_vibrationMotorCount", 8, {}),
                     (void*)ufr_gamepad_motor_count, (void**)&g_dsOriginalMotorCount, "Joystick.vibrationMotorCount (HID backend)");
    ufr_gamepad_hook(ufr_gamepad_method(joystick, "get_supportsVibration", 2, {}),
                     (void*)ufr_gamepad_supports_vibration, (void**)&g_dsOriginalSupportsVibration, "Joystick.supportsVibration (HID backend)");
    bool complete = g_dsOriginalMotorCount && g_dsOriginalSupportsVibration;
    g_dsRumbleBridgeComplete.store(complete, std::memory_order_release);
    ULog("[HID] selected DualSense HID vibration capability bridge=%s; original getters retained", complete ? "ready" : "unavailable");
}
