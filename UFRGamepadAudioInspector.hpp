// One-shot read-only inspection of controller-audio runtime state.
#pragma once

static void ufr_audio_query_speaker_rtpc()
{
    static bool queried = false;
    if (queried || !g_audioSpeakerSourceActive.load(std::memory_order_acquire) ||
        !g_audioSpeakerSinkConsumes.load(std::memory_order_acquire)) return;
    queried = true;

    const char* assembly = nullptr;
    Il2CppClass* engine = ufr_find_loaded_class("", "AkSoundEngine", &assembly);
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    const MethodInfo* query = nullptr;
    if (engine && assembly && !strcmp(assembly, "AK.Wwise.Unity.API.dll") && byref && f_object_unbox) {
        void* iterator = nullptr;
        while (const MethodInfo* method = f_class_get_methods(engine, &iterator)) {
            if (strcmp(f_method_get_name(method), "GetRTPCValue") || f_method_get_param_count(method) != 5) continue;
            uint32_t implementation = 0;
            if (!(f_method_get_flags(method, &implementation) & 0x10)) continue;
            const int types[] = {9, 11, 9, 12, 8}; // UInt32, UInt64, UInt32, Single&, Int32&
            bool match = true;
            for (unsigned i = 0; i < 5; ++i) {
                const Il2CppType* param = f_method_get_param(method, i);
                if (!param || f_type_get_type(param) != types[i] || byref(param) != (i >= 3)) match = false;
            }
            if (match) { query = method; break; }
        }
    }
    if (!query) {
        ULog("[HID-audio] Controller_Speaker GetRTPCValue signature unavailable");
        return;
    }
    uint32_t id = 0xf9f15cfau; // au_rtpc_global_vol_controller_speaker
    uint64_t gameObject = UINT64_MAX; // AK_INVALID_GAME_OBJECT
    uint32_t playingId = 0; // AK_INVALID_PLAYING_ID
    float value = 0.f;
    int32_t scope = 1; // AkQueryRTPCValue.RTPCValue_Global
    void* args[] = {&id, &gameObject, &playingId, &value, &scope};
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(query, nullptr, args, &exception);
    auto* code = result && !exception ? (const int32_t*)f_object_unbox(result) : nullptr;
    if (code && *code == 1)
        ULog("[HID-audio] Controller_Speaker RTPC id=0x%08x queryScope=1 returnedScope=%d value=%.9g", id, scope, value);
    else
        ULog("[HID-audio] Controller_Speaker GetRTPCValue result=%d", code ? *code : -1);
}

static const MethodInfo* ufr_audio_device_list_method(Il2CppClass* cls, Il2CppClass* arrayClass)
{
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto underlying = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_enum_basetype");
    if (!cls || !arrayClass || !byref || !fromType || !underlying) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), "GetDeviceList") || f_method_get_param_count(method) != 3) continue;
        uint32_t implementation = 0;
        if (!(f_method_get_flags(method, &implementation) & 0x10)) continue;
        const Il2CppType* returned = f_method_get_return_type(method);
        if (!returned || f_type_get_type(returned) != 17 || byref(returned)) continue;
        const Il2CppType* base = underlying(fromType(returned));
        if (!base || f_type_get_type(base) != 8) continue;
        bool match = true;const int types[] = {9,9,18};
        for (unsigned i = 0; i < 3; ++i) {
            const Il2CppType* param = f_method_get_param(method, i);
            if (!param || f_type_get_type(param) != types[i] || byref(param) != (i == 1)) match = false;
        }
        if (match && fromType(f_method_get_param(method, 2)) == arrayClass) return method;
    }
    return nullptr;
}
static const MethodInfo* ufr_audio_inherited_method(Il2CppClass* cls, const char* name, int result,
                                                  std::initializer_list<int> arguments)
{
    auto parent = (Il2CppClass*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_parent");
    for (unsigned i = 0; cls && i < 8; ++i) {
        if (const MethodInfo* method = ufr_gamepad_method(cls,name,result,arguments)) return method;
        cls = parent ? parent(cls) : nullptr;
    }
    return nullptr;
}
static const char* ufr_audio_result_name(int32_t result)
{
    const char* assembly = "?";
    Il2CppClass* cls = ufr_find_loaded_class("", "AKRESULT", &assembly);
    auto fields = (void*(*)(Il2CppClass*, void**))dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    auto name = (const char*(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    auto flags = (uint32_t(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    auto value = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    auto base = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_enum_basetype");
    if (!cls || !fields || !name || !flags || !value || !base || !base(cls) || f_type_get_type(base(cls)) != 8) return "unknown";
    void* iterator = nullptr;
    for (unsigned i = 0; i < 256; ++i) {
        void* member = fields(cls, &iterator);
        if (!member) break;
        if ((flags(member) & 0x50) != 0x50) continue;
        int32_t literal = 0; value(member, &literal);
        if (literal == result) return name(member) ?: "unknown";
    }
    return "unknown";
}
static void ufr_gamepad_audio_inspect()
{
    const char* assembly = "?";
    Il2CppObject* input = ufr_gamepad_observed_input();
    Il2CppObject* joystick = input ? ufr_gamepad_invoke(g_dsJoystickGetter,input) : nullptr;
    Il2CppClass* joystickClass = ufr_find_loaded_class("Rewired", "Joystick", &assembly);
    const MethodInfo* supportsMethod = ufr_gamepad_method(joystickClass,"get_supportsVibration",2,{});
    const MethodInfo* motorsMethod = ufr_gamepad_method(joystickClass,"get_vibrationMotorCount",8,{});
    Il2CppObject* supports = joystick ? ufr_gamepad_invoke(supportsMethod,joystick) : nullptr;
    Il2CppObject* motors = joystick ? ufr_gamepad_invoke(motorsMethod,joystick) : nullptr;
    if (supports && f_object_unbox) {
        int effective = *(bool*)f_object_unbox(supports);
        int native = g_dsOriginalSupportsVibration ? g_dsOriginalSupportsVibration(joystick,supportsMethod) : effective;
        int count = motors ? *(int32_t*)f_object_unbox(motors) : -1;
        int nativeCount = g_dsOriginalMotorCount ? g_dsOriginalMotorCount(joystick,motorsMethod) : count;
        ULog("[HID-audio] selected Joystick vibration effective=%d native=%d motors=%d nativeMotors=%d HIDbridgeReady=%d",
             effective,native,count,nativeCount,g_dsRumbleBridgeComplete.load());
    }
    Il2CppClass* engine = ufr_find_loaded_class("", "AkSoundEngine", &assembly);
    Il2CppClass* arrayClass = ufr_find_loaded_class("", "AkDeviceDescriptionArray", &assembly);
    const MethodInfo* query = ufr_audio_device_list_method(engine, arrayClass);
    const MethodInfo* ctor = ufr_gamepad_method(arrayClass, ".ctor", 1, {8});
    const MethodInfo* dispose = ufr_audio_inherited_method(arrayClass, "Dispose", 1, {});
    const MethodInfo* item = ufr_audio_inherited_method(arrayClass, "get_Item", 18, {8});
    const MethodInfo* hash = ufr_gamepad_method(engine, "GetIDFromString", 9, {14}, true);
    auto newObject = (Il2CppObject*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_object_new");
    auto newString = (Il2CppObject*(*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_string_new");
    Il2CppObject* initialized = ufr_gamepad_invoke(ufr_gamepad_method(engine, "IsInitialized", 2, {}, true), nullptr);
    void* ready = initialized && f_object_unbox ? f_object_unbox(initialized) : nullptr;
    if (!ready || !*(bool*)ready || !query || !ctor || !dispose || !hash || !newObject || !newString) {
        ULog("[HID-audio] device list inspection unavailable ready=%d query=%d ctor=%d dispose=%d hash=%d",
             ready && *(bool*)ready, query != nullptr, ctor != nullptr, dispose != nullptr, hash != nullptr); return;
    }
    Il2CppClass* description = ufr_find_loaded_class("", "AkDeviceDescription", &assembly);
    const MethodInfo* deviceGetter = ufr_gamepad_method(description, "get_idDevice", 9, {});
    const MethodInfo* nameGetter = ufr_gamepad_method(description, "get_deviceName", 14, {});
    for (const char* shareSet : {"Wwise_Motion", "Controller_Speaker"}) {
        Il2CppObject* text = newString(shareSet), *exception = nullptr;
        void* hashArgs[] = {text};
        Il2CppObject* value = f_runtime_invoke(hash,nullptr,hashArgs,&exception);
        if (exception || !value) continue;
        uint32_t shareId = *(uint32_t*)f_object_unbox(value);
        Il2CppObject* descriptions = newObject(arrayClass);
        if (!descriptions) continue;
        int32_t capacity = 8;void* ctorArgs[] = {&capacity};
        f_runtime_invoke(ctor,descriptions,ctorArgs,&exception);
        if (exception) continue;
        uint32_t count = 8;void* args[] = {&shareId,&count,descriptions};
        value = f_runtime_invoke(query,nullptr,args,&exception);
        int result = !exception && value ? *(int*)f_object_unbox(value) : -1;
        ULog("[HID-audio] GetDeviceList shareSet=%s id=0x%x result=%d resultName=%s count=%u itemGetter=%d",
             shareSet, shareId, result, ufr_audio_result_name(result), count, item != nullptr);
        if (result == 1 && item && deviceGetter && nameGetter) for (int32_t i = 0; i < (int32_t)std::min(count,8u); ++i) {
            void* itemArgs[] = {&i};exception = nullptr;
            Il2CppObject* device = f_runtime_invoke(item,descriptions,itemArgs,&exception);
            if (exception || !device) continue;
            Il2CppObject* idValue = ufr_gamepad_invoke(deviceGetter,device);
            Il2CppObject* nameValue = ufr_gamepad_invoke(nameGetter,device);
            if (idValue) ULog("[HID-audio] available shareSet=%s device=%u name=%s",shareSet,
                *(uint32_t*)f_object_unbox(idValue),ufr_audio_name(nameValue).UTF8String ?: "?");
        }
        exception = nullptr;f_runtime_invoke(dispose,descriptions,nullptr,&exception);
    }
}
