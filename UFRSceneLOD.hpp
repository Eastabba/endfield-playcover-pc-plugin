// Scene LOD profile selection and reversible managed policy state.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <vector>

// Values are the five official Streaming parameters from the PC package's
// DesktopSettings.ini (@3000 / @4000 / @5000). A zero profile is the explicit
// restore request.
struct UFRSceneLODProfile {
    const char* name = nullptr;
    int32_t chunkLoadRadius = 0;
    int32_t defaultLayerLoadRadius = 0;
    int32_t hlod0LayerLoadRadius = 0;
    int32_t tinyLayerLoadRadius = 0;
    int32_t lightingLayerLoadRadius = 0;
};

struct UFRSceneLODRadii {
    float chunkLoadRadius = 0;
    float defaultLayerLoadRadius = 0;
    float hlod0LayerLoadRadius = 0;
    float tinyLayerLoadRadius = 0;
    float lightingLayerLoadRadius = 0;
};

static bool ufr_scene_lod_profile(const char* name, UFRSceneLODProfile& out)
{
    if (!name) return false;
    if (!strcmp(name, "restore")) {
        out = {"restore", 0, 0, 0, 0, 0};
        return true;
    }
    if (!strcmp(name, "pc-medium")) {
        out = {"pc-medium", 128, 128, 384, 128, 128};
        return true;
    }
    if (!strcmp(name, "pc-high")) {
        out = {"pc-high", 160, 160, 512, 128, 128};
        return true;
    }
    if (!strcmp(name, "pc-very-high")) {
        out = {"pc-very-high", 256, 256, 640, 128, 128};
        return true;
    }
    return false;
}

static bool ufr_scene_lod_apply_values(UFRSceneLODRadii& current,
                                       const UFRSceneLODProfile& profile)
{
    if (!profile.name || !strcmp(profile.name, "restore")) return false;
    if (profile.chunkLoadRadius <= 0 || profile.defaultLayerLoadRadius <= 0 ||
        profile.hlod0LayerLoadRadius <= 0 || profile.tinyLayerLoadRadius <= 0 ||
        profile.lightingLayerLoadRadius <= 0)
        return false;
    UFRSceneLODRadii updated = current;
    updated.chunkLoadRadius = std::max(updated.chunkLoadRadius, float(profile.chunkLoadRadius));
    updated.defaultLayerLoadRadius = std::max(updated.defaultLayerLoadRadius,
                                               float(profile.defaultLayerLoadRadius));
    updated.hlod0LayerLoadRadius = std::max(updated.hlod0LayerLoadRadius,
                                            float(profile.hlod0LayerLoadRadius));
    updated.tinyLayerLoadRadius = std::max(updated.tinyLayerLoadRadius,
                                           float(profile.tinyLayerLoadRadius));
    updated.lightingLayerLoadRadius = std::max(updated.lightingLayerLoadRadius,
                                               float(profile.lightingLayerLoadRadius));
    if (!std::isfinite(updated.chunkLoadRadius) || !std::isfinite(updated.defaultLayerLoadRadius) ||
        !std::isfinite(updated.hlod0LayerLoadRadius) || !std::isfinite(updated.tinyLayerLoadRadius) ||
        !std::isfinite(updated.lightingLayerLoadRadius))
        return false;
    current = updated;
    return true;
}

// Compute target radii from the captured native baseline so switching between
// pc-very-high (256/256/640/128/128), pc-high (160/160/512/128/128),
// pc-medium (128/128/384/128/128) and restore works in every direction while
// never lowering a higher native baseline.
static bool ufr_scene_lod_target_from_baseline(const UFRSceneLODRadii& baseline,
                                               const UFRSceneLODProfile& profile,
                                               UFRSceneLODRadii& out)
{
    if (!profile.name) return false;
    if (!strcmp(profile.name, "restore")) {
        if (!std::isfinite(baseline.chunkLoadRadius) || baseline.chunkLoadRadius <= 0 ||
            !std::isfinite(baseline.defaultLayerLoadRadius) || baseline.defaultLayerLoadRadius <= 0 ||
            !std::isfinite(baseline.hlod0LayerLoadRadius) || baseline.hlod0LayerLoadRadius <= 0 ||
            !std::isfinite(baseline.tinyLayerLoadRadius) || baseline.tinyLayerLoadRadius <= 0 ||
            !std::isfinite(baseline.lightingLayerLoadRadius) || baseline.lightingLayerLoadRadius <= 0)
            return false;
        out = baseline;
        return true;
    }
    UFRSceneLODRadii target = baseline;
    if (!ufr_scene_lod_apply_values(target, profile)) return false;
    out = target;
    return true;
}

// Low-level IL2CPP field read adapter kept testable under UFR_SCENE_LOD_TESTING
// so the (object, fieldInfo, outValue) ABI argument order is locked by tests.
static void* ufr_scene_lod_read_field_abi(void* object, const char* name,
                                          void* (*objectClass)(void*),
                                          void* (*fieldFromName)(void*, const char*),
                                          uint32_t (*fieldFlags)(void*),
                                          void (*fieldGet)(void*, void*, void*),
                                          void (*fieldStaticGet)(void*, void*))
{
    if (!object || !name || !objectClass || !fieldFromName || !fieldFlags || !fieldGet || !fieldStaticGet)
        return nullptr;
    void* cls = objectClass(object);
    if (!cls) return nullptr;
    void* fieldInfo = fieldFromName(cls, name);
    if (!fieldInfo) return nullptr;
    void* value = nullptr;
    if (fieldFlags(fieldInfo) & 0x10) fieldStaticGet(fieldInfo, &value);
    else fieldGet(object, fieldInfo, &value);
    return value;
}

// Pure handle-validity check kept testable under UFR_SCENE_LOD_TESTING so
// disposed/zeroed native StreamingSceneV2 handles can never be passed into
// UpdateNeedProcessChunkGridSet during teleport/scene teardown.
static bool ufr_scene_lod_native_ptr_valid(uintptr_t ptr)
{
    return ptr >= 0x10000u;
}

struct UFRSceneLODRequestState {
    bool initializedFromConfig = false;
    bool explicitRequest = false;
    const char* requested = "restore";
};

static inline bool ufr_scene_lod_set_request(UFRSceneLODRequestState& state,
                                             const char* requested)
{
    UFRSceneLODProfile profile{};
    if (!ufr_scene_lod_profile(requested, profile)) return false;
    state.requested = profile.name;
    state.explicitRequest = true;
    return true;
}

// Resolve the one-time config seed for scene LOD. An explicit request made
// before the first tick (for example, a persisted pc-graphics-settings.json
// value) wins over UFR_SCENE_LOD and the pc-high fallback.
static inline const char* ufr_scene_lod_initial_request(UFRSceneLODRequestState& state,
                                                        const char* configured,
                                                        const char* fallback)
{
    if (state.initializedFromConfig) return nullptr;
    state.initializedFromConfig = true;
    if (state.explicitRequest) return nullptr;
    UFRSceneLODProfile parsed{};
    if (configured && *configured && ufr_scene_lod_profile(configured, parsed)) {
        state.requested = parsed.name;
        return state.requested;
    }
    UFRSceneLODProfile fallbackProfile{};
    if (!ufr_scene_lod_profile(fallback, fallbackProfile)) return nullptr;
    state.requested = fallbackProfile.name;
    return state.requested;
}

#if !defined(UFR_SCENE_LOD_TESTING)

static std::atomic<bool> g_ufrSceneLODReady{false};
static std::atomic<bool> g_ufrSceneLODApplyPending{true};
static std::atomic<uint64_t> g_ufrSceneLODApplyCalls{0};
static std::atomic<uint64_t> g_ufrSceneLODRollbacks{0};
static std::atomic<uint64_t> g_ufrSceneLODFailures{0};
static NSString* g_ufrSceneLODEffective = @"restore";
static NSString* g_ufrSceneLODGate = @"not-initialized";
static bool g_ufrSceneLODBaselineCaptured = false;
static UFRSceneLODRequestState g_ufrSceneLODRequestState{};
static UFRSceneLODRadii g_ufrSceneLODBaseline{};

static Il2CppClass* ufr_scene_lod_parent_class(Il2CppClass* cls)
{
    using ClassParent = Il2CppClass*(*)(Il2CppClass*);
    static ClassParent parentFn = (ClassParent)dlsym(RTLD_DEFAULT, "il2cpp_class_get_parent");
    return (cls && parentFn) ? parentFn(cls) : nullptr;
}

static const MethodInfo* ufr_scene_lod_find_method(Il2CppClass* cls, const char* name,
                                                    unsigned parameterCount, int returnType,
                                                    int parameterType = -1)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type) return nullptr;
    for (Il2CppClass* cur = cls; cur; cur = ufr_scene_lod_parent_class(cur)) {
        void* iterator = nullptr;
        while (const MethodInfo* method = f_class_get_methods(cur, &iterator)) {
            const char* mname = f_method_get_name(method);
            if (!mname || strcmp(mname, name) || f_method_get_param_count(method) != parameterCount)
                continue;
            uint32_t flags = 0;
            if (f_method_get_flags(method, &flags) & 0x10) continue;
            const Il2CppType* result = f_method_get_return_type(method);
            if (returnType >= 0 && (!result || f_type_get_type(result) != returnType)) continue;
            if (parameterType >= 0 && (!f_method_get_param || !f_method_get_param(method, 0) ||
                                        f_type_get_type(f_method_get_param(method, 0)) != parameterType))
                continue;
            return method;
        }
    }
    return nullptr;
}

static const MethodInfo* ufr_scene_lod_find_static_method(Il2CppClass* cls, const char* name,
                                                           unsigned parameterCount, int returnType)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type) return nullptr;
    for (Il2CppClass* cur = cls; cur; cur = ufr_scene_lod_parent_class(cur)) {
        void* iterator = nullptr;
        while (const MethodInfo* method = f_class_get_methods(cur, &iterator)) {
            const char* mname = f_method_get_name(method);
            if (!mname || strcmp(mname, name) || f_method_get_param_count(method) != parameterCount)
                continue;
            uint32_t flags = 0;
            if (!(f_method_get_flags(method, &flags) & 0x10)) continue;
            const Il2CppType* result = f_method_get_return_type(method);
            if (returnType >= 0 && (!result || f_type_get_type(result) != returnType)) continue;
            return method;
        }
    }
    return nullptr;
}

static Il2CppClass* ufr_scene_lod_object_class(Il2CppObject* object);

static Il2CppObject* ufr_scene_lod_invoke(const MethodInfo* method, Il2CppObject* object,
                                          std::initializer_list<void*> values, bool& success)
{
    success = false;
    if (!method || !f_runtime_invoke) return nullptr;
    using ClassIsValueType = bool(*)(Il2CppClass*);
    using MethodGetClass = Il2CppClass*(*)(const MethodInfo*);
    static ClassIsValueType isValueType = (ClassIsValueType)dlsym(RTLD_DEFAULT, "il2cpp_class_is_valuetype");
    static MethodGetClass methodGetClass = (MethodGetClass)dlsym(RTLD_DEFAULT, "il2cpp_method_get_class");
    void* receiver = object;
    if (object && isValueType && methodGetClass && f_object_unbox) {
        Il2CppClass* objCls = ufr_scene_lod_object_class(object);
        Il2CppClass* declCls = methodGetClass(method);
        if (objCls && declCls && isValueType(objCls) && isValueType(declCls))
            receiver = f_object_unbox(object);
    }
    std::vector<void*> arguments(values);
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, (Il2CppObject*)receiver,
                                            arguments.empty() ? nullptr : arguments.data(), &exception);
    success = exception == nullptr;
    return success ? result : nullptr;
}

static void* ufr_scene_lod_field_value(Il2CppObject* object, const char* name)
{
    using Field = void*(*)(void*, const char*);
    using Flags = uint32_t(*)(void*);
    using Get = void(*)(void*, void*, void*);
    using StaticGet = void(*)(void*, void*);
    using ObjectClass = void*(*)(void*);
    static Field field = (Field)dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    static Flags flags = (Flags)dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    static Get get = (Get)dlsym(RTLD_DEFAULT, "il2cpp_field_get_value");
    static StaticGet getStatic = (StaticGet)dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    static ObjectClass objectClass = (ObjectClass)dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    return ufr_scene_lod_read_field_abi(object, name, objectClass, field, flags, get, getStatic);
}

static NSString* ufr_scene_lod_string(Il2CppObject* value)
{
    if (!value || !f_string_length || !f_string_chars) return nil;
    const int32_t length = f_string_length(value);
    const uint16_t* chars = f_string_chars(value);
    if (!chars || length < 0 || length > 256) return nil;
    return [NSString stringWithCharacters:(const unichar*)chars length:(NSUInteger)length];
}

static Il2CppObject* ufr_scene_lod_string_new(const char* value)
{
    using NewString = Il2CppObject*(*)(const char*);
    static NewString stringNew = (NewString)dlsym(RTLD_DEFAULT, "il2cpp_string_new");
    return stringNew && value ? stringNew(value) : nullptr;
}

static Il2CppClass* ufr_scene_lod_object_class(Il2CppObject* object);

static bool ufr_scene_lod_object_float(Il2CppObject* value, float& output)
{
    using ObjectClass = Il2CppClass*(*)(Il2CppObject*);
    using ClassName = const char*(*)(Il2CppClass*);
    static ObjectClass objectClass = (ObjectClass)dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    static ClassName className = (ClassName)dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    if (!value || !objectClass || !className || !f_object_unbox) return false;
    const char* name = className(objectClass(value));
    void* bytes = f_object_unbox(value);
    if (!name || !bytes) return false;
    if (!strcmp(name, "Single")) { output = *(float*)bytes; return std::isfinite(output); }
    if (!strcmp(name, "Int32")) { output = float(*(int32_t*)bytes); return std::isfinite(output); }
    return false;
}

static Il2CppObject* ufr_scene_lod_hub(void)
{
    const char* assembly = "?";
    Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                   "HGRenderPipelineSettingHub", &assembly);
    const MethodInfo* getInstance = ufr_scene_lod_find_static_method(hubClass, "get_instance", 0, -1);
    bool success = false;
    return ufr_scene_lod_invoke(getInstance, nullptr, {}, success);
}

static Il2CppClass* ufr_scene_lod_object_class(Il2CppObject* object)
{
    using ObjectClass = Il2CppClass*(*)(Il2CppObject*);
    static ObjectClass objectClass = (ObjectClass)dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    return objectClass && object ? objectClass(object) : nullptr;
}

static Il2CppObject* ufr_scene_lod_parameter(Il2CppObject* hub, const char* parameterName,
                                             bool& success)
{
    success = false;
    if (!hub || !parameterName) return nullptr;
    Il2CppObject* implementation = (Il2CppObject*)ufr_scene_lod_field_value(hub, "m_impl");
    if (!implementation) return nullptr;
    Il2CppObject* registered = (Il2CppObject*)ufr_scene_lod_field_value(implementation,
                                                                         "m_registeredParameters");
    if (!registered) return nullptr;
    Il2CppClass* registeredClass = ufr_scene_lod_object_class(registered);
    const MethodInfo* containsKey = ufr_scene_lod_find_method(registeredClass, "ContainsKey", 1, -1, -1);
    const MethodInfo* getItem = ufr_scene_lod_find_method(registeredClass, "get_Item", 1, -1, -1);
    Il2CppObject* key = ufr_scene_lod_string_new("Streaming");
    if (!key || !getItem) return nullptr;
    if (containsKey) {
        bool hasOk = false;
        Il2CppObject* boxedHas = ufr_scene_lod_invoke(containsKey, registered, {key}, hasOk);
        if (!hasOk || !boxedHas || !f_object_unbox || !(*(bool*)f_object_unbox(boxedHas)))
            return nullptr;
    }
    Il2CppObject* list = ufr_scene_lod_invoke(getItem, registered, {key}, success);
    if (!success || !list) return nullptr;
    Il2CppClass* listClass = ufr_scene_lod_object_class(list);
    const MethodInfo* countMethod = ufr_scene_lod_find_method(listClass, "get_Count", 0, 8);
    const MethodInfo* itemMethod = ufr_scene_lod_find_method(listClass, "get_Item", 1, -1, 8);
    bool countSuccess = false;
    Il2CppObject* boxedCount = ufr_scene_lod_invoke(countMethod, list, {}, countSuccess);
    if (!countSuccess || !boxedCount || !f_object_unbox) return nullptr;
    const int32_t count = *(int32_t*)f_object_unbox(boxedCount);
    if (count < 0 || count > 256) return nullptr;
    const MethodInfo* nameMethod = nullptr;
    for (int32_t index = 0; index < count; ++index) {
        bool itemSuccess = false;
        Il2CppObject* at = ufr_scene_lod_invoke(itemMethod, list, {&index}, itemSuccess);
        if (!itemSuccess || !at) return nullptr;
        if (!nameMethod) nameMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(at), "get_paramName", 0, 14);
        bool nameSuccess = false;
        Il2CppObject* name = ufr_scene_lod_invoke(nameMethod, at, {}, nameSuccess);
        NSString* actualName = nameSuccess ? ufr_scene_lod_string(name) : nil;
        if ([actualName isEqualToString:[NSString stringWithUTF8String:parameterName]]) {
            success = true;
            return at;
        }
    }
    success = false;
    return nullptr;
}

static bool ufr_scene_lod_is_legacy_aggressive(void)
{
    return cfg_integer("UFR_LEGACY_AGGRESSIVE_LOD", 0, 0, 1) != 0 && !cfg_observe();
}

static void ufr_scene_lod_set_gate(NSString* value)
{
    g_ufrSceneLODGate = value ?: @"unknown";
}

static bool ufr_scene_lod_read_streaming(UFRSceneLODRadii& out)
{
    Il2CppObject* hub = ufr_scene_lod_hub();
    if (!hub) { ufr_scene_lod_set_gate(@"hub-unavailable"); return false; }
    const char* names[] = {"chunkLoadRadius", "defaultLayerLoadRadius", "hlod0LayerLoadRadius",
                           "tinyLayerLoadRadius", "lightingLayerLoadRadius"};
    float* values[] = {&out.chunkLoadRadius, &out.defaultLayerLoadRadius,
                       &out.hlod0LayerLoadRadius, &out.tinyLayerLoadRadius,
                       &out.lightingLayerLoadRadius};
    for (unsigned i = 0; i < 5; ++i) {
        bool found = false;
        Il2CppObject* parameter = ufr_scene_lod_parameter(hub, names[i], found);
        if (!found || !parameter) { ufr_scene_lod_set_gate(@"streaming-parameter-missing"); return false; }
        const MethodInfo* valueMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(parameter),
                                                                   "get_paramValue", 0, -1);
        bool invoked = false;
        Il2CppObject* value = ufr_scene_lod_invoke(valueMethod, parameter, {}, invoked);
        if (!invoked || !ufr_scene_lod_object_float(value, *values[i])) {
            ufr_scene_lod_set_gate(@"streaming-readback-failed");
            return false;
        }
    }
    return true;
}

static bool ufr_scene_lod_write_streaming(const UFRSceneLODRadii& target)
{
    Il2CppObject* hub = ufr_scene_lod_hub();
    if (!hub) { ufr_scene_lod_set_gate(@"hub-unavailable"); return false; }
    const char* names[] = {"chunkLoadRadius", "defaultLayerLoadRadius", "hlod0LayerLoadRadius",
                           "tinyLayerLoadRadius", "lightingLayerLoadRadius"};
    const float values[] = {target.chunkLoadRadius, target.defaultLayerLoadRadius,
                            target.hlod0LayerLoadRadius, target.tinyLayerLoadRadius,
                            target.lightingLayerLoadRadius};
    for (unsigned i = 0; i < 5; ++i) {
        bool found = false;
        Il2CppObject* parameter = ufr_scene_lod_parameter(hub, names[i], found);
        if (!found || !parameter) { ufr_scene_lod_set_gate(@"streaming-parameter-missing"); return false; }
        // OverrideWithString returns bool (not void) on SettingParameterBase;
        // accept any return type and verify the actual parameter readback below.
        const MethodInfo* overrideMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(parameter),
                                                                       "OverrideWithString", 1, -1, 14);
        const MethodInfo* dirtyMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(parameter),
                                                                   "MarkFeatureDirty", 0, -1);
        if (!overrideMethod || !dirtyMethod) { ufr_scene_lod_set_gate(@"streaming-write-signature-mismatch"); return false; }
        char text[32]; snprintf(text, sizeof(text), "%.0f", values[i]);
        bool writeSuccess = false;
        Il2CppObject* stringValue = ufr_scene_lod_string_new(text);
        (void)ufr_scene_lod_invoke(overrideMethod, parameter, {stringValue}, writeSuccess);
        if (!writeSuccess) { ufr_scene_lod_set_gate(@"streaming-write-failed"); return false; }
        (void)ufr_scene_lod_invoke(dirtyMethod, parameter, {}, writeSuccess);
        if (!writeSuccess) { ufr_scene_lod_set_gate(@"streaming-dirty-failed"); return false; }
    }
    bool refreshSuccess = false;
    const MethodInfo* refreshMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(hub),
                                                                 "RefreshDirtySettings", 0, -1);
    (void)ufr_scene_lod_invoke(refreshMethod, hub, {}, refreshSuccess);
    if (!refreshSuccess) { ufr_scene_lod_set_gate(@"streaming-refresh-failed"); return false; }
    return true;
}

static bool ufr_scene_lod_has_live_native_handle(Il2CppObject* obj)
{
    if (!obj) return false;
    Il2CppClass* cls = ufr_scene_lod_object_class(obj);
    if (!cls) return false;
    using ClassIsValueType = bool(*)(Il2CppClass*);
    using FieldFromName = void*(*)(Il2CppClass*, const char*);
    static ClassIsValueType isValueType = (ClassIsValueType)dlsym(RTLD_DEFAULT, "il2cpp_class_is_valuetype");
    static FieldFromName fieldFromName = (FieldFromName)dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    if (isValueType && isValueType(cls) && f_object_unbox) {
        void* raw = f_object_unbox(obj);
        if (!raw) return false;
        uintptr_t firstWord = 0;
        std::memcpy(&firstWord, raw, sizeof(firstWord));
        if (!ufr_scene_lod_native_ptr_valid(firstWord)) return false;
    }
    if (fieldFromName) {
        const char* ptrFields[] = {"m_CachedPtr", "m_Ptr", "m_NativePtr", "m_nativePtr", "m_ptr", "ptr", "m_Handle"};
        for (const char* fname : ptrFields) {
            if (!fieldFromName(cls, fname)) continue;
            uintptr_t ptr = reinterpret_cast<uintptr_t>(ufr_scene_lod_field_value(obj, fname));
            if (!ufr_scene_lod_native_ptr_valid(ptr)) return false;
        }
    }
    const char* validMethods[] = {"get_isValid", "IsValid", "get_isLoaded", "IsLoaded"};
    for (const char* mname : validMethods) {
        const MethodInfo* m = ufr_scene_lod_find_method(cls, mname, 0, 2);
        if (!m) continue;
        bool ok = false;
        Il2CppObject* boxed = ufr_scene_lod_invoke(m, obj, {}, ok);
        if (!ok || !boxed || !f_object_unbox || !(*(bool*)f_object_unbox(boxed)))
            return false;
    }
    return true;
}

static Il2CppObject* ufr_scene_lod_streaming_scene(void)
{
    const char* assembly = "?";
    // The current scene object is intentionally resolved through the verified
    // GameInstance -> world -> sceneManager -> curScene -> streamingScene chain.
    Il2CppClass* gameClass = ufr_find_loaded_class("Beyond.Gameplay", "GameInstance", &assembly);
    const MethodInfo* getInstance = ufr_scene_lod_find_static_method(gameClass, "get_instance", 0, -1);
    bool success = false;
    Il2CppObject* game = ufr_scene_lod_invoke(getInstance, nullptr, {}, success);
    if (!success || !game) return nullptr;
    Il2CppObject* world = (Il2CppObject*)ufr_scene_lod_field_value(game, "m_world");
    if (!world) return nullptr;
    Il2CppObject* manager = (Il2CppObject*)ufr_scene_lod_field_value(world, "sceneManager");
    if (!manager) return nullptr;
    const MethodInfo* currentScene = ufr_scene_lod_find_method(ufr_scene_lod_object_class(manager),
                                                                "get_curScene", 0, -1);
    Il2CppObject* scene = ufr_scene_lod_invoke(currentScene, manager, {}, success);
    if (!success || !scene) return nullptr;
    // Do not touch streamingScene while curScene is unloading or not loaded
    // (e.g. during a teleport / region transition).
    Il2CppClass* sceneCls = ufr_scene_lod_object_class(scene);
    for (const char* mname : {"get_isLoaded", "IsLoaded", "get_isValid", "IsValid"}) {
        const MethodInfo* m = ufr_scene_lod_find_method(sceneCls, mname, 0, 2);
        if (!m) continue;
        bool ok = false;
        Il2CppObject* boxed = ufr_scene_lod_invoke(m, scene, {}, ok);
        if (!ok || !boxed || !f_object_unbox || !(*(bool*)f_object_unbox(boxed)))
            return nullptr;
    }
    for (const char* mname : {"get_isUnloading", "IsUnloading", "get_isDisposing"}) {
        const MethodInfo* m = ufr_scene_lod_find_method(sceneCls, mname, 0, 2);
        if (!m) continue;
        bool ok = false;
        Il2CppObject* boxed = ufr_scene_lod_invoke(m, scene, {}, ok);
        if (ok && boxed && f_object_unbox && (*(bool*)f_object_unbox(boxed)))
            return nullptr;
    }
    const MethodInfo* streamingScene = ufr_scene_lod_find_method(sceneCls, "get_streamingScene", 0, -1);
    Il2CppObject* streaming = ufr_scene_lod_invoke(streamingScene, scene, {}, success);
    if (!success || !streaming) return nullptr;
    if (!ufr_scene_lod_has_live_native_handle(streaming)) return nullptr;
    return streaming;
}

static bool ufr_scene_lod_refresh_scene(void)
{
    Il2CppObject* streaming = ufr_scene_lod_streaming_scene();
    if (!streaming) { ufr_scene_lod_set_gate(@"scene-not-ready"); return false; }
    const MethodInfo* refresh = ufr_scene_lod_find_method(ufr_scene_lod_object_class(streaming),
                                                          "UpdateNeedProcessChunkGridSet", 0, -1);
    if (!refresh) { ufr_scene_lod_set_gate(@"scene-refresh-signature-missing"); return false; }
    bool success = false;
    (void)ufr_scene_lod_invoke(refresh, streaming, {}, success);
    if (!success) { ufr_scene_lod_set_gate(@"scene-refresh-failed"); return false; }
    return true;
}

static const char* ufr_scene_lod_selected_profile(const UFRSceneLODRadii& values)
{
    if (values.chunkLoadRadius == 256 && values.defaultLayerLoadRadius == 256 &&
        values.hlod0LayerLoadRadius == 640 && values.tinyLayerLoadRadius == 128 &&
        values.lightingLayerLoadRadius == 128)
        return "pc-very-high";
    if (values.chunkLoadRadius == 160 && values.defaultLayerLoadRadius == 160 &&
        values.hlod0LayerLoadRadius == 512 && values.tinyLayerLoadRadius == 128 &&
        values.lightingLayerLoadRadius == 128)
        return "pc-high";
    if (values.chunkLoadRadius == 128 && values.defaultLayerLoadRadius == 128 &&
        values.hlod0LayerLoadRadius == 384 && values.tinyLayerLoadRadius == 128 &&
        values.lightingLayerLoadRadius == 128)
        return "pc-medium";
    return "restore";
}

static void ufr_scene_lod_write_status(void);
static NSDictionary* ufr_scene_lod_status(void);

static bool ufr_scene_lod_reset_streaming(void)
{
    Il2CppObject* hub = ufr_scene_lod_hub();
    if (!hub) { ufr_scene_lod_set_gate(@"hub-unavailable"); return false; }
    const char* names[] = {"chunkLoadRadius", "defaultLayerLoadRadius", "hlod0LayerLoadRadius",
                           "tinyLayerLoadRadius", "lightingLayerLoadRadius"};
    for (unsigned i = 0; i < 5; ++i) {
        bool found = false;
        Il2CppObject* parameter = ufr_scene_lod_parameter(hub, names[i], found);
        if (!found || !parameter) { ufr_scene_lod_set_gate(@"streaming-parameter-missing"); return false; }
        const MethodInfo* resetMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(parameter),
                                                                  "Reset", 0, -1);
        const MethodInfo* dirtyMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(parameter),
                                                                  "MarkFeatureDirty", 0, -1);
        if (!resetMethod || !dirtyMethod) { ufr_scene_lod_set_gate(@"streaming-reset-signature-mismatch"); return false; }
        bool ok = false;
        (void)ufr_scene_lod_invoke(resetMethod, parameter, {}, ok);
        if (!ok) { ufr_scene_lod_set_gate(@"streaming-reset-failed"); return false; }
        (void)ufr_scene_lod_invoke(dirtyMethod, parameter, {}, ok);
        if (!ok) { ufr_scene_lod_set_gate(@"streaming-dirty-failed"); return false; }
    }
    bool refreshSuccess = false;
    const MethodInfo* refreshMethod = ufr_scene_lod_find_method(ufr_scene_lod_object_class(hub),
                                                                 "RefreshDirtySettings", 0, -1);
    (void)ufr_scene_lod_invoke(refreshMethod, hub, {}, refreshSuccess);
    if (!refreshSuccess) { ufr_scene_lod_set_gate(@"streaming-refresh-failed"); return false; }
    return true;
}

static bool ufr_scene_lod_apply(const char* requested)
{
    UFRSceneLODProfile profile{};
    if (!ufr_scene_lod_profile(requested, profile)) {
        ++g_ufrSceneLODFailures;
        ufr_scene_lod_set_gate(@"invalid-profile");
        ufr_scene_lod_write_status();
        return false;
    }
    g_ufrSceneLODRequestState.requested = profile.name;
    UFRSceneLODRadii before{};
    if (!ufr_scene_lod_read_streaming(before)) {
        ++g_ufrSceneLODFailures;
        ufr_scene_lod_write_status();
        return false;
    }
    const bool isRestore = !strcmp(requested, "restore");
    if (!isRestore && !ufr_scene_lod_streaming_scene()) {
        // Wait until an active 3D scene with streamingScene exists before
        // mutating Hub radii; avoids write/rollback churn on title/login screens.
        ufr_scene_lod_set_gate(@"scene-not-ready");
        ufr_scene_lod_write_status();
        return false;
    }
    if (!g_ufrSceneLODBaselineCaptured) {
        g_ufrSceneLODBaseline = before;
        g_ufrSceneLODBaselineCaptured = true;
        if (isRestore) {
            g_ufrSceneLODApplyPending.store(false, std::memory_order_release);
            g_ufrSceneLODReady.store(true, std::memory_order_release);
            g_ufrSceneLODEffective = @"restore";
            ufr_scene_lod_set_gate(@"mobile-default");
            ufr_scene_lod_write_status();
            return true;
        }
    }
    UFRSceneLODRadii target{};
    if (!ufr_scene_lod_target_from_baseline(g_ufrSceneLODBaseline, profile, target)) {
        ++g_ufrSceneLODFailures;
        ufr_scene_lod_set_gate(@"profile-application-refused");
        ufr_scene_lod_write_status();
        return false;
    }
    const bool wrote = isRestore
        ? (ufr_scene_lod_reset_streaming() || ufr_scene_lod_write_streaming(target))
        : ufr_scene_lod_write_streaming(target);
    if (!wrote) {
        ++g_ufrSceneLODFailures;
        // Stop retrying permanent reflection signature mismatches; never touch
        // streamingScene when no Hub write took place.
        if ([g_ufrSceneLODGate isEqualToString:@"streaming-write-signature-mismatch"] ||
            [g_ufrSceneLODGate isEqualToString:@"streaming-reset-signature-mismatch"]) {
            g_ufrSceneLODApplyPending.store(false, std::memory_order_release);
            ULog("[SCENE-LOD] permanent gate=%s; disabling further retries", g_ufrSceneLODGate.UTF8String);
        }
        ufr_scene_lod_write_status();
        return false;
    }
    UFRSceneLODRadii after{};
    if (!ufr_scene_lod_read_streaming(after) ||
        (!isRestore && (
            std::fabs(after.chunkLoadRadius - target.chunkLoadRadius) > 0.001f ||
            std::fabs(after.defaultLayerLoadRadius - target.defaultLayerLoadRadius) > 0.001f ||
            std::fabs(after.hlod0LayerLoadRadius - target.hlod0LayerLoadRadius) > 0.001f ||
            std::fabs(after.tinyLayerLoadRadius - target.tinyLayerLoadRadius) > 0.001f ||
            std::fabs(after.lightingLayerLoadRadius - target.lightingLayerLoadRadius) > 0.001f))) {
        ++g_ufrSceneLODFailures;
        ++g_ufrSceneLODRollbacks;
        (void)ufr_scene_lod_write_streaming(before);
        ufr_scene_lod_write_status();
        return false;
    }
    // Kick active scene grid refresh only if streamingScene is verified alive;
    // Hub RefreshDirtySettings already committed the radii for upcoming scenes.
    const bool sceneRefreshed = ufr_scene_lod_refresh_scene();
    g_ufrSceneLODApplyPending.store(false, std::memory_order_release);
    g_ufrSceneLODReady.store(true, std::memory_order_release);
    g_ufrSceneLODEffective = [NSString stringWithUTF8String:
        isRestore ? "restore" : ufr_scene_lod_selected_profile(after)];
    ++g_ufrSceneLODApplyCalls;
    ufr_scene_lod_set_gate(sceneRefreshed ? @"applied" : @"applied-hub-only");
    ULog("[SCENE-LOD] profile=%s effective=%s sceneRefreshed=%d radii=%.0f/%.0f/%.0f/%.0f/%.0f",
         requested, g_ufrSceneLODEffective.UTF8String, sceneRefreshed ? 1 : 0,
         after.chunkLoadRadius, after.defaultLayerLoadRadius,
         after.hlod0LayerLoadRadius, after.tinyLayerLoadRadius,
         after.lightingLayerLoadRadius);
    ufr_scene_lod_write_status();
    return true;
}

static bool ufr_scene_lod_request(const char* requested)
{
    if (!ufr_scene_lod_set_request(g_ufrSceneLODRequestState, requested)) return false;
    g_ufrSceneLODApplyPending.store(true, std::memory_order_release);
    return true;
}

static void ufr_scene_lod_tick(void)
{
    if (ufr_runtime_stopping() || cfg_observe()) return;
    if (cfg_cpp_render_path_override() == 0) {
        const bool active3D = (ufr_scene_lod_streaming_scene() != nullptr);
        const bool prev = g_ufrActive3DSceneReady.exchange(active3D, std::memory_order_acq_rel);
        if (prev != active3D)
            ULog("[PRECISION] active 3D scene gate %d -> %d (managed RenderGraph %s)",
                 prev ? 1 : 0, active3D ? 1 : 0, active3D ? "enabled" : "deferred for login/UI");
    }
    if (ufr_scene_lod_is_legacy_aggressive()) {
        ufr_scene_lod_set_gate(@"legacy-aggressive-explicit");
        return;
    }
    if (!g_ufrSceneLODApplyPending.load(std::memory_order_acquire)) return;
    (void)ufr_scene_lod_initial_request(g_ufrSceneLODRequestState,
                                        cfg_value("UFR_SCENE_LOD"), "pc-high");
    const char* desired = g_ufrSceneLODRequestState.requested;
    (void)ufr_scene_lod_apply(desired);
}

static NSDictionary* ufr_scene_lod_status(void)
{
    return @{
        @"pid": @(getpid()),
        @"requested": [NSString stringWithUTF8String:g_ufrSceneLODRequestState.requested],
        @"effective": g_ufrSceneLODEffective ?: @"restore",
        @"ready": @(g_ufrSceneLODReady.load(std::memory_order_acquire)),
        @"pending": @(g_ufrSceneLODApplyPending.load(std::memory_order_acquire)),
        @"baselineCaptured": @(g_ufrSceneLODBaselineCaptured),
        @"baseline": g_ufrSceneLODBaselineCaptured ? @{
            @"chunkLoadRadius": @(g_ufrSceneLODBaseline.chunkLoadRadius),
            @"defaultLayerLoadRadius": @(g_ufrSceneLODBaseline.defaultLayerLoadRadius),
            @"hlod0LayerLoadRadius": @(g_ufrSceneLODBaseline.hlod0LayerLoadRadius),
            @"tinyLayerLoadRadius": @(g_ufrSceneLODBaseline.tinyLayerLoadRadius),
            @"lightingLayerLoadRadius": @(g_ufrSceneLODBaseline.lightingLayerLoadRadius)
        } : (id)NSNull.null,
        @"applyCalls": @(g_ufrSceneLODApplyCalls.load(std::memory_order_relaxed)),
        @"rollbacks": @(g_ufrSceneLODRollbacks.load(std::memory_order_relaxed)),
        @"failures": @(g_ufrSceneLODFailures.load(std::memory_order_relaxed)),
        @"gate": g_ufrSceneLODGate ?: @"unknown",
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
}

static void ufr_scene_lod_write_status(void)
{
    NSData* data = [NSJSONSerialization dataWithJSONObject:ufr_scene_lod_status()
                                                   options:NSJSONWritingPrettyPrinted error:nullptr];
    if (data) [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-scene-lod.status.json"]
                       options:NSDataWritingAtomic error:nullptr];
}

#endif
