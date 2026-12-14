// Controller-type and icon-refresh bridge for Rewired UI.
#pragma once

// ABI-compatible controller type used by the game’s icon refresh methods.
using UFRIconControllerType = int32_t;
using UFRIconGetControllerType = UFRIconControllerType(*)(void*, void*, bool*, const MethodInfo*);
using UFRIconNameChangedInstance = void(*)(void*, void*, void*, UFRIconControllerType, bool, const MethodInfo*);
using UFRIconNameChangedStatic = void(*)(void*, void*, UFRIconControllerType, bool, const MethodInfo*);

static const MethodInfo* g_dsIconControllerType = nullptr;
static const MethodInfo* g_dsIconNameChanged = nullptr;
static const MethodInfo* g_dsIconRefresh = nullptr;
static void* g_dsIconNonSupportField = nullptr;
static bool g_dsIconNameChangedStatic = false;
static UFRIconGetControllerType g_dsOriginalIconControllerType = nullptr;
static UFRIconNameChangedInstance g_dsOriginalIconNameChangedInstance = nullptr;
static UFRIconNameChangedStatic g_dsOriginalIconNameChangedStatic = nullptr;
static void (*g_dsIconStaticGet)(void*, void*) = nullptr;
static void (*g_dsIconStaticSet)(void*, void*) = nullptr;

static bool ufr_icon_enum_type(const Il2CppType* type)
{
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto baseType = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_enum_basetype");
    return type && fromType && baseType && f_type_get_type &&
           f_type_get_type(type) == 17 && baseType(fromType(type)) &&
           f_type_get_type(baseType(fromType(type))) == 8;
}

static bool ufr_icon_method_is_static(const MethodInfo* method)
{
    uint32_t implementation = 0;
    return method && f_method_get_flags && bool(f_method_get_flags(method, &implementation) & 0x10);
}

static const MethodInfo* ufr_icon_find_controller_type(Il2CppClass* input, Il2CppClass* joystick)
{
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    if (!input || !joystick || !byref || !fromType || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_param_count || !f_method_get_param || !f_method_get_return_type || !f_type_get_type)
        return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(input, &iterator)) {
        if (strcmp(f_method_get_name(method), "_GetControllerType") || f_method_get_param_count(method) != 2 ||
            ufr_icon_method_is_static(method)) continue;
        const Il2CppType* returnType = f_method_get_return_type(method);
        const Il2CppType* joystickType = f_method_get_param(method, 0);
        const Il2CppType* outputType = f_method_get_param(method, 1);
        if (!returnType || !joystickType || !outputType || !ufr_icon_enum_type(returnType) ||
            fromType(joystickType) != joystick || !byref(outputType) || f_type_get_type(outputType) != 2)
            continue;
        return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_icon_find_name_changed(Il2CppClass* device, bool& isStatic)
{
    if (!device || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count ||
        !f_method_get_param || !f_method_get_return_type || !f_type_get_type) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(device, &iterator)) {
        if (strcmp(f_method_get_name(method), "OnControllerNameChanged") || f_method_get_param_count(method) != 4)
            continue;
        const Il2CppType* returned = f_method_get_return_type(method);
        const Il2CppType* provider = f_method_get_param(method, 0);
        const Il2CppType* name = f_method_get_param(method, 1);
        const Il2CppType* type = f_method_get_param(method, 2);
        const Il2CppType* nonSupport = f_method_get_param(method, 3);
        if (!returned || f_type_get_type(returned) != 1 || !provider || !name || !type || !nonSupport || f_type_get_type(provider) != 18 ||
            f_type_get_type(name) != 14 || !ufr_icon_enum_type(type) || f_type_get_type(nonSupport) != 2)
            continue;
        isStatic = ufr_icon_method_is_static(method);
        return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_icon_find_static_getter(Il2CppClass* cls, const char* name, bool enumReturn)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count ||
        !f_method_get_return_type) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), name) || f_method_get_param_count(method) != 0 ||
            !ufr_icon_method_is_static(method)) continue;
        const Il2CppType* result = f_method_get_return_type(method);
        if ((enumReturn && ufr_icon_enum_type(result)) || (!enumReturn && result && f_type_get_type(result) == 14))
            return method;
    }
    return nullptr;
}

static bool ufr_icon_reflection_layout(Il2CppClass* device, Il2CppClass* input, Il2CppClass* joystick,
                                       Il2CppClass* hints)
{
    auto field = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto fieldType = (const Il2CppType*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    auto fieldFlags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    auto staticGet = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    auto staticSet = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_set_value");
    if (!field || !fieldType || !fieldFlags || !staticGet || !staticSet) return false;
    g_dsIconNonSupportField = field(device, "s_isNonSupportPsController");
    const Il2CppType* nonSupportType = g_dsIconNonSupportField ? fieldType(g_dsIconNonSupportField) : nullptr;
    if (!g_dsIconNonSupportField || !(fieldFlags(g_dsIconNonSupportField) & 0x10) || !nonSupportType ||
        f_type_get_type(nonSupportType) != 2) return false;
    g_dsIconStaticGet = staticGet;
    g_dsIconStaticSet = staticSet;
    g_dsIconControllerType = ufr_icon_find_static_getter(device, "get_controllerType", true);
    g_dsIconNameChanged = ufr_icon_find_name_changed(device, g_dsIconNameChangedStatic);
    const MethodInfo* controllerName = ufr_icon_find_static_getter(device, "get_controllerName", false);
    g_dsIconRefresh = ufr_gamepad_method(hints, "_RefreshAllKeyHints", 1, {}, true);
    return g_dsIconControllerType && g_dsIconNameChanged && controllerName && g_dsIconRefresh &&
           ufr_icon_find_controller_type(input, joystick);
}

static bool ufr_gamepad_icon_refresh_succeeded(Il2CppObject* exception)
{
    return exception == nullptr;
}

static bool ufr_gamepad_icon_refresh_on_main_thread(bool isMainThread)
{
    return isMainThread;
}

static bool ufr_gamepad_icon_refresh_hints(void)
{
    if (!g_dsIconRefresh || !f_runtime_invoke) return false;
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(g_dsIconRefresh, nullptr, nullptr, &exception);
    if (!ufr_gamepad_icon_refresh_succeeded(exception)) {
        ULog("[HID-input] PS5 key-hint refresh raised a managed exception");
        return false;
    }
    g_dsPsIconSupportFixed.store(true, std::memory_order_release);
    ++g_dsPsIconRefreshCalls;
    ULog("[HID-input] PS5 icon support fixed and key hints refreshed");
    return true;
}

static void ufr_gamepad_icon_refresh(bool forceRefresh = false)
{
    if (!ufr_gamepad_icon_refresh_on_main_thread([NSThread isMainThread])) {
        if (forceRefresh) g_dsPsIconRefreshForcePending.store(true, std::memory_order_release);
        bool expected = false;
        if (g_dsPsIconRefreshPending.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            dispatch_async(dispatch_get_main_queue(), ^{
                g_dsPsIconRefreshPending.store(false, std::memory_order_release);
                bool queuedForce = g_dsPsIconRefreshForcePending.exchange(false, std::memory_order_acq_rel);
                ufr_gamepad_icon_refresh(queuedForce);
            });
        }
        return;
    }
    if (!g_dsIconNonSupportField || !g_dsIconRefresh ||
        !g_dsTouchpadBridgeReady.load(std::memory_order_acquire) ||
        !g_dsConnected.load(std::memory_order_acquire) || !g_dsIconStaticGet || !g_dsIconStaticSet)
        return;
    Il2CppObject* boxed = ufr_gamepad_invoke(g_dsIconControllerType, nullptr);
    void* value = boxed && f_object_unbox ? f_object_unbox(boxed) : nullptr;
    bool nonSupport = false;
    g_dsIconStaticGet(g_dsIconNonSupportField, &nonSupport);
    if (!value || *(int32_t*)value != 1 || (!nonSupport && !forceRefresh)) return;
    bool restoreOnFailure = nonSupport || forceRefresh;
    if (nonSupport) {
        bool supported = false;
        g_dsIconStaticSet(g_dsIconNonSupportField, &supported);
    }
    if (!ufr_gamepad_icon_refresh_hints() && restoreOnFailure) {
        bool unsupported = true;
        g_dsIconStaticSet(g_dsIconNonSupportField, &unsupported);
        g_dsPsIconSupportFixed.store(false, std::memory_order_release);
    }
}

static bool ufr_gamepad_icon_dualsense_name(void* value)
{
    if (!value || !f_string_length || !f_string_chars) return false;
    int32_t length = f_string_length((Il2CppObject*)value);
    uint16_t* chars = f_string_chars((Il2CppObject*)value);
    if (!chars || length < 1 || length > 256) return false;
    NSString* name = [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
    return [name rangeOfString:@"DualSense" options:NSCaseInsensitiveSearch].location != NSNotFound;
}
static bool ufr_gamepad_icon_should_fix(bool connected, bool touchpadReady, int32_t controllerType,
                                        bool dualsenseName, bool nonSupport)
{
    return connected && touchpadReady && controllerType == 1 && dualsenseName && nonSupport;
}

static UFRIconControllerType ufr_gamepad_icon_controller_type(void* owner, void* joystick, bool* nonSupport,
                                                              const MethodInfo* method)
{
    UFRIconControllerType result = g_dsOriginalIconControllerType(owner, joystick, nonSupport, method);
    if (ufr_gamepad_icon_should_fix(g_dsConnected.load(std::memory_order_acquire),
        g_dsTouchpadBridgeReady.load(std::memory_order_acquire), result, ufr_gamepad_is_dualsense(joystick),
        nonSupport && *nonSupport)) {
        *nonSupport = false;
        g_dsPsIconSupportFixed.store(true, std::memory_order_release);
        ULog("[HID-input] PS5 DualSense controller marked touchpad-capable");
    }
    return result;
}

static void ufr_gamepad_icon_name_changed_instance(void* owner, void* provider, void* name,
                                                   UFRIconControllerType type, bool nonSupport,
                                                   const MethodInfo* method)
{
    bool fix = ufr_gamepad_icon_should_fix(g_dsConnected.load(std::memory_order_acquire),
        g_dsTouchpadBridgeReady.load(std::memory_order_acquire), type, ufr_gamepad_icon_dualsense_name(name),
        nonSupport);
    g_dsOriginalIconNameChangedInstance(owner, provider, name, type, fix ? false : nonSupport, method);
    if (fix) {
        g_dsPsIconSupportFixed.store(true, std::memory_order_release);
        ULog("[HID-input] PS5 DualSense controller marked touchpad-capable");
        ufr_gamepad_icon_refresh(true);
    }
}

static void ufr_gamepad_icon_name_changed_static(void* provider, void* name, UFRIconControllerType type,
                                                 bool nonSupport, const MethodInfo* method)
{
    bool fix = ufr_gamepad_icon_should_fix(g_dsConnected.load(std::memory_order_acquire),
        g_dsTouchpadBridgeReady.load(std::memory_order_acquire), type, ufr_gamepad_icon_dualsense_name(name),
        nonSupport);
    g_dsOriginalIconNameChangedStatic(provider, name, type, fix ? false : nonSupport, method);
    if (fix) {
        g_dsPsIconSupportFixed.store(true, std::memory_order_release);
        ULog("[HID-input] PS5 DualSense controller marked touchpad-capable");
        ufr_gamepad_icon_refresh(true);
    }
}

static void ufr_gamepad_icon_poll(void)
{
    if (!g_dsTouchpadBridgeReady.load(std::memory_order_acquire) || !g_dsConnected.load(std::memory_order_acquire)) {
        g_dsPsIconSupportFixed.store(false, std::memory_order_release);
        return;
    }
    ufr_gamepad_icon_refresh();
}

static void ufr_gamepad_install_icon_bridge(void)
{
    const char* assembly = "?";
    Il2CppClass* input = ufr_find_loaded_class("Beyond.Input", "InputManager", &assembly);
    Il2CppClass* device = ufr_find_loaded_class("Beyond", "DeviceInfo", &assembly);
    Il2CppClass* joystick = ufr_find_loaded_class("Rewired", "Joystick", &assembly);
    Il2CppClass* hints = ufr_find_loaded_class("Beyond.UI", "UIActionKeyHint", &assembly);
    if (!input || !device || !joystick || !hints || !ufr_icon_reflection_layout(device, input, joystick, hints)) {
        ULog("[HID-input] PS icon reflection signatures/fields unavailable; icon bridge skipped");
        return;
    }
    const MethodInfo* controllerType = ufr_icon_find_controller_type(input, joystick);
    if (!controllerType) return;
    ufr_gamepad_hook(controllerType, (void*)ufr_gamepad_icon_controller_type,
                     (void**)&g_dsOriginalIconControllerType,
                     "InputManager._GetControllerType (PS5 icon support)", false, true);
    if (g_dsIconNameChangedStatic)
        ufr_gamepad_hook(g_dsIconNameChanged, (void*)ufr_gamepad_icon_name_changed_static,
                         (void**)&g_dsOriginalIconNameChangedStatic,
                         "DeviceInfo.OnControllerNameChanged static (PS5 icon support)", false, true);
    else
        ufr_gamepad_hook(g_dsIconNameChanged, (void*)ufr_gamepad_icon_name_changed_instance,
                         (void**)&g_dsOriginalIconNameChangedInstance,
                         "DeviceInfo.OnControllerNameChanged (PS5 icon support)", false, true);
    bool nameHooked = g_dsIconNameChangedStatic ? g_dsOriginalIconNameChangedStatic != nullptr :
        g_dsOriginalIconNameChangedInstance != nullptr;
    if (!(g_dsOriginalIconControllerType && nameHooked))
        ULog("[HID-input] PS icon hooks were not installed; refresh remains disabled");
}
