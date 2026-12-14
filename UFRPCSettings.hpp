// PC settings model, managed bindings, and main-thread preference application.
#pragma once
#include "UFRGraphicsSettingsPreference.hpp"
#include <atomic>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

// PC-aligned + Apple Metal settings engine bridge.
// Responsibilities:
// 1. Persisted preference state (UFRPCGraphicsSettings) with atomic save/load
//    and compatibility with legacy fx-settings.json / frame-generation.json.
// 2. Runtime overrides for frame rate (with foreground CADisplayLink unlock),
//    background 15 FPS throttling, MetalFX mode/scale, GTAO, contact shadow,
//    shadow resolution, character self-shadow Volume, vegetation density,
//    sharpening, and safe SceneLOD profile.
// 3. Verified unlocking of safe native PC settings (video_resolution,
//    video_rendering_scale_pc, 48-item gameSetting_key_hint tab) while
//    explicitly hiding non-Apple vendor items (DLSS, DLSSG, mobile scale).

struct UFRPCVec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// Entity & NPC visibility profiles:
// - pc-medium / pc-high: exact PC WindowsPlayer_QualityTierComponent.json values
//   (Enemy=60, Interactive=80, Npc=60, AtmosphereNpc=50, vis=(45,65), atmo=(65,85),
//   maxNPCRenderNum=50 [never lowers iOS 60], shadowLODIdx=4).
// - pc-very-high: extended NPC/entity visibility (120/140m load radii, 100/120m
//   visible/atmospheric fade, maxNPCRenderNum=80) paired with selective small-prop
//   ArtTags LODBias=0.5 & QualitySettings.lodBias=2.0 to offset mobile streaming bakes.
struct UFRPCEntityVisibilityProfile {
    float enemyLoadRadius = 0.0f;
    float interactiveLoadRadius = 0.0f;
    float npcLoadRadius = 0.0f;
    float atmosphereNpcRadius = 0.0f;
    UFRPCVec2 visibleModelDistance{};
    UFRPCVec2 visibleAtmoDistance{};
    int32_t maxNPCRenderNum = 0;
    int32_t shadowLODIdx = 0;
    bool restore = false;
};

static inline bool ufr_pc_entity_visibility_profile(const std::string& sceneLOD,
                                                    UFRPCEntityVisibilityProfile& out)
{
    out = {};
    if (sceneLOD == "restore") {
        out.restore = true;
        return true;
    }
    if (sceneLOD == "pc-medium" || sceneLOD == "pc-high") {
        out.enemyLoadRadius = 60.0f;
        out.interactiveLoadRadius = 80.0f;
        out.npcLoadRadius = 60.0f;
        out.atmosphereNpcRadius = 50.0f;
        out.visibleModelDistance = {45.0f, 65.0f};
        out.visibleAtmoDistance = {65.0f, 85.0f};
        out.maxNPCRenderNum = 50;
        out.shadowLODIdx = 4;
        return true;
    }
    if (sceneLOD == "pc-very-high") {
        out.enemyLoadRadius = 120.0f;
        out.interactiveLoadRadius = 140.0f;
        out.npcLoadRadius = 120.0f;
        out.atmosphereNpcRadius = 120.0f;
        out.visibleModelDistance = {100.0f, 120.0f};
        out.visibleAtmoDistance = {100.0f, 120.0f};
        out.maxNPCRenderNum = 80;
        out.shadowLODIdx = 4;
        return true;
    }
    return false;
}

static inline float ufr_pc_entity_visibility_floor(float baseline, float targetFloor, bool restore)
{
    if (restore) return baseline;
    return std::isfinite(baseline) ? std::max(baseline, targetFloor) : targetFloor;
}

static inline UFRPCVec2 ufr_pc_entity_visibility_vec2(UFRPCVec2 baseline, UFRPCVec2 targetFloor,
                                                      bool restore)
{
    if (restore) return baseline;
    return {
        ufr_pc_entity_visibility_floor(baseline.x, targetFloor.x, false),
        ufr_pc_entity_visibility_floor(baseline.y, targetFloor.y, false)
    };
}

static inline int32_t ufr_pc_entity_visibility_max_npc(int32_t baseline, int32_t targetFloor,
                                                       bool restore)
{
    if (restore) return baseline;
    return std::max(baseline, targetFloor);
}

#if !defined(UFR_PC_SETTINGS_TESTING)

static bool g_ufrPCSettingsLoaded = false;
static UFRPCGraphicsSettings g_ufrPCSettings;
static std::atomic<uint64_t> g_ufrPCSettingsGen{1};
static uint64_t g_ufrPCNativeDoneGen = 0;
static uint64_t g_ufrPCKeyboardDoneGen = 0;
static uint64_t g_ufrPCSelfShadowDoneGen = 0;
static uint64_t g_ufrPCHubDoneGen = 0;
static uint64_t g_ufrPCEntityVisDoneGen = 0;
static double g_ufrPCEntityVisLastCheck = -1000.0;
static uint64_t g_ufrPCEntityVisReapplies = 0;
static bool g_ufrPCShadowTouched = false;
static bool g_ufrPCVegetationTouched = false;
static bool g_ufrPCSharpenTouched = false;
static bool g_ufrPCTerrainTouched = false;
static bool g_ufrPCArtTagsTouched = false;
static std::atomic<bool> g_ufrPCNPCLodHashActive{true};
static void* g_ufrPCOrigNPCHash = nullptr;
static bool g_ufrPCNPCHashHooked = false;
static std::atomic<uint64_t> g_ufrPCNPCHashHits{0};
static std::atomic<bool> g_ufrPCNativeRulesApplied{false};
static std::atomic<bool> g_ufrPCKeyboardRulesApplied{false};
static std::atomic<bool> g_ufrPCSelfShadowApplied{false};
static uint32_t g_ufrPCSelfShadowVolumeHandle = 0;
static uint32_t g_ufrPCSelfShadowProfileHandle = 0;
static NSMutableArray* g_ufrPCNativeRuleBackup = nil;
static NSMutableArray* g_ufrPCKeyboardRuleBackup = nil;
static NSString* g_ufrPCKeyboardOriginalRuleJson = nil;
static uint32_t g_ufrPCKeyboardOriginalRuleHandle = 0;
static bool g_ufrPCKeyboardRuleExisted = false;
static uint32_t g_ufrPCKeyboardTableRetries = 0;
static bool g_ufrPCRTBootChecked = false;
static bool g_ufrPCRTBootEnabled = false;
static NSString* g_ufrPCNativeGate = @"not-initialized";
static NSString* g_ufrPCKeyboardGate = @"not-initialized";
static NSString* g_ufrPCSelfShadowGate = @"not-initialized";
static NSString* g_ufrPCShadowGate = @"not-initialized";
static NSString* g_ufrPCVegetationGate = @"not-initialized";
static NSString* g_ufrPCSharpenGate = @"not-initialized";
static NSString* g_ufrPCTerrainGate = @"not-initialized";
static NSString* g_ufrPCArtTagsGate = @"not-initialized";
static NSString* g_ufrPCEntityVisGate = @"not-initialized";
static double g_ufrPCStatusLastWrite = -1000.0;
static NSString* ufr_pc_scene_features_status_gate(void);

// Runtime override atomics (g_ufrPCRuntime*) are defined in
// UnityFPSResolutionUnlocker.mm so config accessors can read them early.

// IL2CPP reflection helpers local to UFRPCSettings.
struct UFRPCIL2CPP {
    void* (*object_new)(Il2CppClass*) = nullptr;
    Il2CppClass* (*object_get_class)(Il2CppObject*) = nullptr;
    const char* (*class_get_name)(Il2CppClass*) = nullptr;
    Il2CppClass* (*class_get_parent)(Il2CppClass*) = nullptr;
    const Il2CppType* (*class_get_type)(Il2CppClass*) = nullptr;
    Il2CppObject* (*type_get_object)(const Il2CppType*) = nullptr;
    char* (*type_get_name)(const Il2CppType*) = nullptr;
    void (*runtime_free)(void*) = nullptr;
    void* (*class_get_field_from_name)(Il2CppClass*, const char*) = nullptr;
    uint32_t (*field_get_flags)(void*) = nullptr;
    void (*field_get_value)(Il2CppObject*, void*, void*) = nullptr;
    void (*field_static_get_value)(void*, void*) = nullptr;
    void (*field_static_set_value)(void*, void*) = nullptr;
    Il2CppObject* (*field_get_value_object)(void*, Il2CppObject*) = nullptr;
    void (*field_set_value)(Il2CppObject*, void*, void*) = nullptr;
    void (*field_set_value_object)(Il2CppObject*, void*, Il2CppObject*) = nullptr;
    Il2CppClass* (*class_get_nested_types)(Il2CppClass*, void**) = nullptr;
    bool (*class_is_valuetype)(Il2CppClass*) = nullptr;
    Il2CppClass* (*method_get_class)(const MethodInfo*) = nullptr;
    Il2CppObject* (*string_new)(const char*) = nullptr;
    uint32_t (*gchandle_new)(Il2CppObject*, bool) = nullptr;
    Il2CppObject* (*gchandle_get_target)(uint32_t) = nullptr;
    void (*gchandle_free)(uint32_t) = nullptr;
    bool ready = false;
};

static UFRPCIL2CPP& ufr_pc_il2cpp(void)
{
    static UFRPCIL2CPP api;
    if (api.ready) return api;
#define UFR_PC_SYM(field, name) api.field = reinterpret_cast<decltype(api.field)>(dlsym(RTLD_DEFAULT, name))
    UFR_PC_SYM(object_new, "il2cpp_object_new");
    UFR_PC_SYM(object_get_class, "il2cpp_object_get_class");
    UFR_PC_SYM(class_get_name, "il2cpp_class_get_name");
    UFR_PC_SYM(class_get_parent, "il2cpp_class_get_parent");
    UFR_PC_SYM(class_get_type, "il2cpp_class_get_type");
    UFR_PC_SYM(type_get_object, "il2cpp_type_get_object");
    UFR_PC_SYM(type_get_name, "il2cpp_type_get_name");
    UFR_PC_SYM(runtime_free, "il2cpp_free");
    UFR_PC_SYM(class_get_field_from_name, "il2cpp_class_get_field_from_name");
    UFR_PC_SYM(field_get_flags, "il2cpp_field_get_flags");
    UFR_PC_SYM(field_get_value, "il2cpp_field_get_value");
    UFR_PC_SYM(field_static_get_value, "il2cpp_field_static_get_value");
    UFR_PC_SYM(field_static_set_value, "il2cpp_field_static_set_value");
    UFR_PC_SYM(field_get_value_object, "il2cpp_field_get_value_object");
    UFR_PC_SYM(field_set_value, "il2cpp_field_set_value");
    UFR_PC_SYM(field_set_value_object, "il2cpp_field_set_value_object");
    UFR_PC_SYM(class_get_nested_types, "il2cpp_class_get_nested_types");
    UFR_PC_SYM(class_is_valuetype, "il2cpp_class_is_valuetype");
    UFR_PC_SYM(method_get_class, "il2cpp_method_get_class");
    UFR_PC_SYM(string_new, "il2cpp_string_new");
    UFR_PC_SYM(gchandle_new, "il2cpp_gchandle_new");
    UFR_PC_SYM(gchandle_get_target, "il2cpp_gchandle_get_target");
    UFR_PC_SYM(gchandle_free, "il2cpp_gchandle_free");
#undef UFR_PC_SYM
    api.ready = api.object_new && api.object_get_class && api.class_get_name &&
                api.class_get_parent && api.class_get_type && api.type_get_object &&
                api.class_get_field_from_name && api.field_get_flags &&
                api.field_get_value && api.field_static_get_value &&
                api.field_get_value_object && api.field_set_value &&
                api.field_set_value_object && api.string_new &&
                api.gchandle_new && api.gchandle_get_target && api.gchandle_free;
    return api;
}

static const MethodInfo* ufr_pc_find_method(Il2CppClass* cls, const char* name, int argc,
                                            bool wantStatic, const char* firstParamType = nullptr)
{
    auto& api = ufr_pc_il2cpp();
    if (!cls || !name || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_param_count || !f_method_get_flags) return nullptr;
    for (Il2CppClass* cur = cls; cur; cur = api.class_get_parent(cur)) {
        void* it = nullptr;
        while (const MethodInfo* m = f_class_get_methods(cur, &it)) {
            const char* mname = f_method_get_name(m);
            if (!mname || std::strcmp(mname, name) != 0) continue;
            if ((int)f_method_get_param_count(m) != argc) continue;
            uint32_t impl = 0;
            const bool isStatic = (f_method_get_flags(m, &impl) & 0x10) != 0;
            if (isStatic != wantStatic) continue;
            if (firstParamType && argc > 0) {
                if (!f_method_get_param || !api.type_get_name) continue;
                const Il2CppType* pt = f_method_get_param(m, 0);
                char* tn = pt ? api.type_get_name(pt) : nullptr;
                const bool match = tn && std::strcmp(tn, firstParamType) == 0;
                if (tn && api.runtime_free) api.runtime_free(tn);
                if (!match) continue;
            }
            return m;
        }
    }
    return nullptr;
}

static Il2CppObject* ufr_pc_invoke(const MethodInfo* method, Il2CppObject* self,
                                   std::initializer_list<void*> args, bool& ok)
{
    ok = false;
    if (!method || !f_runtime_invoke) return nullptr;
    std::vector<void*> vec(args);
    Il2CppObject* exc = nullptr;
    Il2CppObject* ret = f_runtime_invoke(method, self, vec.empty() ? nullptr : vec.data(), &exc);
    ok = (exc == nullptr);
    return ok ? ret : nullptr;
}

static Il2CppObject* ufr_pc_invoke_name(Il2CppObject* self, const char* name,
                                        std::initializer_list<void*> args, bool& ok,
                                        const char* firstParamType = nullptr)
{
    ok = false;
    auto& api = ufr_pc_il2cpp();
    if (!self || !api.ready) return nullptr;
    Il2CppClass* cls = api.object_get_class(self);
    const MethodInfo* m = ufr_pc_find_method(cls, name, (int)args.size(), false, firstParamType);
    if (!m) return nullptr;
    void* receiver = self;
    if (api.class_is_valuetype && api.method_get_class && f_object_unbox) {
        Il2CppClass* decl = api.method_get_class(m);
        if (decl && api.class_is_valuetype(cls) && api.class_is_valuetype(decl))
            receiver = f_object_unbox(self);
    }
    return ufr_pc_invoke(m, (Il2CppObject*)receiver, args, ok);
}

static Il2CppObject* ufr_pc_invoke_static(Il2CppClass* cls, const char* name,
                                          std::initializer_list<void*> args, bool& ok,
                                          const char* firstParamType = nullptr)
{
    ok = false;
    const MethodInfo* m = ufr_pc_find_method(cls, name, (int)args.size(), true, firstParamType);
    return ufr_pc_invoke(m, nullptr, args, ok);
}

static NSString* ufr_pc_managed_string(Il2CppObject* obj)
{
    if (!obj || !f_string_length || !f_string_chars) return nil;
    int32_t len = f_string_length(obj);
    const uint16_t* chars = f_string_chars(obj);
    if (!chars || len < 0 || len > 65536) return nil;
    return [NSString stringWithCharacters:(const unichar*)chars length:(NSUInteger)len];
}

static Il2CppObject* ufr_pc_field_obj(Il2CppObject* obj, const char* name)
{
    auto& api = ufr_pc_il2cpp();
    if (!obj || !name || !api.ready) return nullptr;
    void* field = api.class_get_field_from_name(api.object_get_class(obj), name);
    if (!field) return nullptr;
    return api.field_get_value_object(field, obj);
}

static Il2CppObject* ufr_pc_static_field_obj(Il2CppClass* cls, const char* name)
{
    auto& api = ufr_pc_il2cpp();
    if (!cls || !name || !api.ready) return nullptr;
    void* field = api.class_get_field_from_name(cls, name);
    if (!field) return nullptr;
    return api.field_get_value_object(field, nullptr);
}

// ---------------------------------------------------------------------------
// Generic HGRenderPipelineSettingHub parameter override/reset helper
// ---------------------------------------------------------------------------
static bool ufr_pc_hub_override_param(const char* featureName, const char* paramName,
                                      const char* stringValue, bool reset,
                                      bool refreshNow = true, bool* hubReady = nullptr)
{
    if (hubReady) *hubReady = false;
    auto& api = ufr_pc_il2cpp();
    if (!api.ready || !featureName || !paramName) return false;
    const char* assembly = "?";
    Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                   "HGRenderPipelineSettingHub", &assembly);
    if (!hubClass) return false;
    bool ok = false;
    Il2CppObject* hub = ufr_pc_invoke_static(hubClass, "get_instance", {}, ok);
    if (!ok || !hub) return false;
    Il2CppObject* impl = ufr_pc_field_obj(hub, "m_impl");
    Il2CppObject* dict = ufr_pc_field_obj(impl, "m_registeredParameters");
    if (!dict) return false;
    if (hubReady) *hubReady = true;
    Il2CppObject* key = api.string_new(featureName);
    if (!key) return false;
    Il2CppObject* contains = ufr_pc_invoke_name(dict, "ContainsKey", {key}, ok);
    if (!ok || !contains || !f_object_unbox || !(*(bool*)f_object_unbox(contains)))
        return false;
    Il2CppObject* list = ufr_pc_invoke_name(dict, "get_Item", {key}, ok);
    if (!ok || !list) return false;
    Il2CppObject* boxedCount = ufr_pc_invoke_name(list, "get_Count", {}, ok);
    if (!ok || !boxedCount || !f_object_unbox) return false;
    const int32_t count = *(int32_t*)f_object_unbox(boxedCount);
    if (count < 0 || count > 300) return false;
    for (int32_t i = 0; i < count; ++i) {
        Il2CppObject* param = ufr_pc_invoke_name(list, "get_Item", {&i}, ok);
        if (!ok || !param) continue;
        Il2CppObject* nameObj = ufr_pc_invoke_name(param, "get_paramName", {}, ok);
        NSString* actual = ok ? ufr_pc_managed_string(nameObj) : nil;
        if (!actual || ![actual isEqualToString:[NSString stringWithUTF8String:paramName]]) continue;
        if (reset) {
            (void)ufr_pc_invoke_name(param, "Reset", {}, ok);
        } else {
            if (!stringValue) return false;
            (void)ufr_pc_invoke_name(param, "OverrideWithString", {api.string_new(stringValue)}, ok);
        }
        if (!ok) return false;
        (void)ufr_pc_invoke_name(param, "MarkFeatureDirty", {}, ok);
        if (!ok) return false;
        if (refreshNow) {
            (void)ufr_pc_invoke_name(hub, "RefreshDirtySettings", {}, ok);
            return ok;
        }
        return true;
    }
    return false;
}

static bool ufr_pc_hub_refresh_dirty(void)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) return false;
    const char* assembly = "?";
    Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                   "HGRenderPipelineSettingHub", &assembly);
    if (!hubClass) return false;
    bool ok = false;
    Il2CppObject* hub = ufr_pc_invoke_static(hubClass, "get_instance", {}, ok);
    if (!ok || !hub) return false;
    (void)ufr_pc_invoke_name(hub, "RefreshDirtySettings", {}, ok);
    return ok;
}

// ---------------------------------------------------------------------------
// Native macOS Fullscreen (Fn+F / NSWindow toggleFullScreen:) bridge for
// the native display-mode setting (video_full_screen: fullscreen / windowed).
// ---------------------------------------------------------------------------
static constexpr NSUInteger kUFRNSWindowStyleMaskFullScreen = (1UL << 14);
static bool g_ufrPCMacFSObserversInstalled = false;
static bool g_ufrPCMacFSStartupApplied = false;
static double g_ufrPCMacFSActiveSince = 0.0;
static __weak id g_ufrPCMacFSPendingWindow;
static bool g_ufrPCMacFSPendingTarget = false;
static double g_ufrPCMacFSPendingUntil = 0.0;
static void ufr_pc_settings_load_if_needed(void);
static NSString* ufr_pc_settings_preference_path(bool create);

static bool ufr_pc_macos_window_ready_for_fullscreen(id window)
{
    if (!window) return false;
    Class nsAppCls = NSClassFromString(@"NSApplication");
    if (!nsAppCls || ![nsAppCls respondsToSelector:sel_registerName("sharedApplication")]) return false;
    id nsApp = ((id(*)(id, SEL))objc_msgSend)((id)nsAppCls, sel_registerName("sharedApplication"));
    if (!nsApp || ![nsApp respondsToSelector:sel_registerName("isActive")] ||
        !((BOOL(*)(id, SEL))objc_msgSend)(nsApp, sel_registerName("isActive")))
        return false;
    if ([window respondsToSelector:sel_registerName("isVisible")] &&
        !((BOOL(*)(id, SEL))objc_msgSend)(window, sel_registerName("isVisible")))
        return false;
    if ([window respondsToSelector:sel_registerName("isKeyWindow")] &&
        !((BOOL(*)(id, SEL))objc_msgSend)(window, sel_registerName("isKeyWindow")))
        return false;
#if defined(UFR_DESKTOP_UIKIT) && UFR_DESKTOP_UIKIT
    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive)
        return false;
#endif
    return true;
}

static id ufr_pc_macos_main_window(void)
{
    int32_t width = 0, height = 0;
    CGFloat scale = 0;
    id window = ufr_native_select_host_window(width, height, scale);
    return [window respondsToSelector:sel_registerName("toggleFullScreen:")] &&
           [window respondsToSelector:sel_registerName("styleMask")] ? window : nil;
}

static bool ufr_pc_macos_is_fullscreen_raw(id window)
{
    NSUInteger mask = ((NSUInteger(*)(id, SEL))objc_msgSend)(window, sel_registerName("styleMask"));
    return (mask & kUFRNSWindowStyleMaskFullScreen) != 0;
}

static bool ufr_pc_macos_is_fullscreen(void)
{
    id window = ufr_pc_macos_main_window();
    if (window && window == g_ufrPCMacFSPendingWindow && since_start() < g_ufrPCMacFSPendingUntil)
        return g_ufrPCMacFSPendingTarget;
    return ufr_pc_macos_is_fullscreen_raw(window);
}

static bool ufr_pc_macos_save_fullscreen(bool fullscreen)
{
    if (g_ufrPCSettings.fullscreen == fullscreen) return true;
    UFRPCGraphicsSettings next = g_ufrPCSettings;
    next.fullscreen = fullscreen;
    if (!ufr_pc_settings_preference_save(ufr_pc_settings_preference_path(true), next)) {
        ULog("[DISPLAY-MODE] fullscreen preference save failed target=%d", fullscreen);
        return false;
    }
    g_ufrPCSettings.fullscreen = fullscreen;
    return true;
}

static void ufr_pc_macos_queue_fullscreen(id window, bool fullscreen)
{
    g_ufrPCMacFSPendingWindow = window;
    g_ufrPCMacFSPendingTarget = fullscreen;
    g_ufrPCMacFSPendingUntil = since_start() + 3.0;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (ufr_runtime_stopping() || window != g_ufrPCMacFSPendingWindow) return;
        if (window != ufr_pc_macos_main_window() ||
            ufr_pc_macos_is_fullscreen_raw(window) == fullscreen) {
            g_ufrPCMacFSPendingWindow = nil;
            return;
        }
        // Mac Catalyst's UINSUIKitBackgroundingController asserts if a fullscreen
        // transition runs while the app is inactive or backgrounding.
        if (!ufr_pc_macos_window_ready_for_fullscreen(window)) {
            g_ufrPCMacFSPendingWindow = nil;
            ULog("[DISPLAY-MODE] deferred -[NSWindow toggleFullScreen:] want=%d: host window not active/key",
                 fullscreen);
            return;
        }
        ULog("[DISPLAY-MODE] invoking -[NSWindow toggleFullScreen:] want=%d", fullscreen);
        ((void(*)(id, SEL, id))objc_msgSend)(window, sel_registerName("toggleFullScreen:"), nil);
    });
}

static void ufr_pc_macos_display_mode_tick(void)
{
    if (cfg_observe() || ![NSThread isMainThread]) return;
    id window = ufr_pc_macos_main_window();
    if (!window) return;
    ufr_pc_settings_load_if_needed();
    if (!g_ufrPCMacFSObserversInstalled) {
        g_ufrPCMacFSObserversInstalled = true;
        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        for (NSString* name in @[@"NSWindowDidEnterFullScreenNotification", @"NSWindowDidExitFullScreenNotification"]) {
            [center addObserverForName:name object:nil queue:[NSOperationQueue mainQueue]
                           usingBlock:^(NSNotification* note) {
                if (ufr_runtime_stopping() || cfg_observe() || note.object != ufr_pc_macos_main_window()) return;
                g_ufrPCMacFSPendingWindow = nil;
                g_ufrPCMacFSStartupApplied = true;
                ufr_pc_macos_save_fullscreen([note.name isEqualToString:@"NSWindowDidEnterFullScreenNotification"]);
            }];
        }
    }
    if (g_ufrPCMacFSStartupApplied) return;
    if (!g_ufrPCSettings.fullscreen) {
        g_ufrPCMacFSStartupApplied = true;
        return;
    }
    const bool desired = *g_ufrPCSettings.fullscreen;
    const bool current = ufr_pc_macos_is_fullscreen_raw(window);
    if (desired == current) {
        g_ufrPCMacFSStartupApplied = true;
        ULog("[DISPLAY-MODE] startup preference fullscreen=%d already matched", desired);
        return;
    }
    // Wait until the Catalyst app is genuinely active, key, and settled for >=1.0s
    // so startup fullscreen never races UIKitMacHelper backgrounding thaw assertions.
    if (!ufr_pc_macos_window_ready_for_fullscreen(window)) {
        g_ufrPCMacFSActiveSince = 0.0;
        return;
    }
    const double now = since_start();
    if (g_ufrPCMacFSActiveSince <= 0.0) {
        g_ufrPCMacFSActiveSince = now;
        return;
    }
    if (now - g_ufrPCMacFSActiveSince < 1.0) return;
    g_ufrPCMacFSStartupApplied = true;
    ULog("[DISPLAY-MODE] startup preference fullscreen=%d hostFullscreen=%d (active settled)",
         desired, current);
    ufr_pc_macos_queue_fullscreen(window, desired);
}

static bool ufr_pc_macos_set_fullscreen(bool fullscreen)
{
    if (![NSThread isMainThread] || cfg_observe()) return false;
    ufr_pc_settings_load_if_needed();
    id window = ufr_pc_macos_main_window();
    if (!window) {
        ULog("[DISPLAY-MODE] game host window unavailable");
        return false;
    }
    if (window == g_ufrPCMacFSPendingWindow && since_start() < g_ufrPCMacFSPendingUntil)
        return fullscreen == g_ufrPCMacFSPendingTarget;
    if (!ufr_pc_macos_save_fullscreen(fullscreen)) return false;
    if (fullscreen != ufr_pc_macos_is_fullscreen_raw(window))
        ufr_pc_macos_queue_fullscreen(window, fullscreen);
    return true;
}

// ---------------------------------------------------------------------------
// Metal Ray Tracing startup readiness probe (injected argv or boot.config)
// ---------------------------------------------------------------------------
static bool ufr_pc_rt_startup_enabled(void)
{
    if (!cfg_rt() || !cfg_rt_force() || cfg_observe()) return false;
    UFRPCGraphicsSettings persisted;
    persisted.rayTracing = true;
    NSString* path = ufr_pc_settings_preference_path(false);
    if (path && ufr_pc_settings_preference_load(path, persisted))
        return persisted.rayTracing;
    return true;
}

static bool ufr_pc_rt_boot_config_enabled(void)
{
    if (ufr_rt_boot_arg_injected()) return true;
    if (g_ufrPCRTBootChecked) return g_ufrPCRTBootEnabled;
    g_ufrPCRTBootChecked = true;
    NSString* bootPath = [[NSBundle mainBundle].bundlePath stringByAppendingPathComponent:@"Data/boot.config"];
    NSString* text = [NSString stringWithContentsOfFile:bootPath encoding:NSUTF8StringEncoding error:nil];
    if (text.length) {
        for (NSString* line in [text componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]]) {
            NSString* trimmed = [line stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
            if ([trimmed isEqualToString:@"metal-allow-ray-tracing=1"]) {
                g_ufrPCRTBootEnabled = true;
                break;
            }
        }
    }
    return g_ufrPCRTBootEnabled;
}

// ---------------------------------------------------------------------------
// Live Screen size probe (never hardcode 3024x1890)
// ---------------------------------------------------------------------------
static void ufr_pc_current_screen_size(int32_t& outW, int32_t& outH)
{
    outW = 0; outH = 0;
    if (g_precisionScreenWidthGetterMethod && g_precisionScreenHeightGetterMethod) {
        int32_t w = -1, h = -1;
        if (ufr_precision_read_int_static(g_precisionScreenWidthGetterMethod, w) &&
            ufr_precision_read_int_static(g_precisionScreenHeightGetterMethod, h) &&
            ufr_pc_settings_valid_resolution(w, h)) {
            outW = w; outH = h;
            return;
        }
    }
    Il2CppClass* screen = get_class("UnityEngine.CoreModule", "UnityEngine", "Screen");
    if (screen) {
        bool okW = false, okH = false;
        Il2CppObject* bw = ufr_pc_invoke_static(screen, "get_width", {}, okW);
        Il2CppObject* bh = ufr_pc_invoke_static(screen, "get_height", {}, okH);
        if (okW && okH && bw && bh && f_object_unbox) {
            int32_t w = *(int32_t*)f_object_unbox(bw);
            int32_t h = *(int32_t*)f_object_unbox(bh);
            if (ufr_pc_settings_valid_resolution(w, h)) {
                outW = w; outH = h;
            }
        }
    }
}

static void ufr_pc_native_display_size(int32_t& outW, int32_t& outH)
{
    outW = 0; outH = 0;
    int32_t w = 0, h = 0;
    if (ufr_precision_display_native_size(w, h) && ufr_pc_settings_valid_resolution(w, h)) {
        outW = w; outH = h;
        return;
    }
    if (ufr_pc_settings_valid_resolution(g_precisionDisplayNativeWidth, g_precisionDisplayNativeHeight)) {
        outW = g_precisionDisplayNativeWidth;
        outH = g_precisionDisplayNativeHeight;
        return;
    }
    ufr_pc_current_screen_size(outW, outH);
}

static void ufr_pc_active_target_size(int32_t& outW, int32_t& outH)
{
    outW = 0; outH = 0;
    if (g_ufrPCSettings.targetResolution == "panel") {
        if (ufr_precision_panel_size(outW, outH)) return;
    } else {
        int32_t nativeW = 0, nativeH = 0;
        ufr_pc_native_display_size(nativeW, nativeH);
        if (ufr_pc_resolve_target_resolution(nativeW, nativeH, g_ufrPCSettings.targetResolution, outW, outH))
            return;
    }
    ufr_pc_current_screen_size(outW, outH);
}

// ---------------------------------------------------------------------------
// Character Self-Shadow global Volume (ported from BetterMacField engine.inc)
// ---------------------------------------------------------------------------
static bool ufr_pc_apply_self_shadow(bool enable)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) { g_ufrPCSelfShadowGate = @"il2cpp-unavailable"; return false; }
    const char* assembly = "?";
    Il2CppClass* compClass = ufr_find_loaded_class("HG.Rendering.Runtime", "HGCharacterVolume", &assembly);
    if (!compClass) { g_ufrPCSelfShadowGate = @"character-volume-class-missing"; return false; }

    bool ok = false;
    Il2CppObject* profile = g_ufrPCSelfShadowProfileHandle ? api.gchandle_get_target(g_ufrPCSelfShadowProfileHandle) : nullptr;
    if (!profile) {
        if (!enable) {
            g_ufrPCSelfShadowApplied.store(false, std::memory_order_release);
            g_ufrPCSelfShadowGate = @"disabled";
            return true;
        }
        // Wait until the game runtime has finished early bootstrap before
        // creating a persistent Unity GameObject + Volume.
        Il2CppClass* settingsClass = ufr_find_loaded_class("Beyond", "GameSetting", &assembly);
        Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime", "HGRenderPipelineSettingHub", &assembly);
        Il2CppObject* early = settingsClass ? ufr_pc_static_field_obj(settingsClass, "s_earlySettingRuleNodes") : nullptr;
        Il2CppObject* hub = hubClass ? ufr_pc_invoke_static(hubClass, "get_instance", {}, ok) : nullptr;
        if (!early || !hub) {
            g_ufrPCSelfShadowGate = @"boot-not-ready";
            return false;
        }

        Il2CppClass* goClass = ufr_find_loaded_class("UnityEngine", "GameObject", &assembly);
        Il2CppClass* volClass = ufr_find_loaded_class("UnityEngine.Rendering", "Volume", &assembly);
        Il2CppClass* profClass = ufr_find_loaded_class("UnityEngine.Rendering", "VolumeProfile", &assembly);
        Il2CppClass* soClass = ufr_find_loaded_class("UnityEngine", "ScriptableObject", &assembly);
        Il2CppClass* objClass = ufr_find_loaded_class("UnityEngine", "Object", &assembly);
        if (!goClass || !volClass || !profClass || !soClass || !objClass) {
            g_ufrPCSelfShadowGate = @"volume-classes-missing";
            return false;
        }
        Il2CppObject* profType = api.type_get_object(api.class_get_type(profClass));
        profile = ufr_pc_invoke_static(soClass, "CreateInstance", {profType}, ok, "System.Type");
        if (!ok || !profile) { g_ufrPCSelfShadowGate = @"profile-create-failed"; return false; }

        Il2CppObject* go = (Il2CppObject*)api.object_new(goClass);
        if (!go) { g_ufrPCSelfShadowGate = @"gameobject-alloc-failed"; return false; }
        (void)ufr_pc_invoke_name(go, ".ctor", {api.string_new("UFR PC Character SelfShadow Override")}, ok, "System.String");
        if (!ok) { g_ufrPCSelfShadowGate = @"gameobject-ctor-failed"; return false; }

        Il2CppObject* volType = api.type_get_object(api.class_get_type(volClass));
        Il2CppObject* volume = ufr_pc_invoke_name(go, "AddComponent", {volType}, ok, "System.Type");
        if (!ok || !volume) { g_ufrPCSelfShadowGate = @"volume-add-failed"; return false; }

        bool isGlobal = true;
        (void)ufr_pc_invoke_name(volume, "set_isGlobal", {&isGlobal}, ok);
        float priority = 100000.0f, weight = 1.0f;
        if (void* pf = api.class_get_field_from_name(api.object_get_class(volume), "priority"))
            api.field_set_value(volume, pf, &priority);
        if (void* wf = api.class_get_field_from_name(api.object_get_class(volume), "weight"))
            api.field_set_value(volume, wf, &weight);
        if (void* spf = api.class_get_field_from_name(api.object_get_class(volume), "sharedProfile"))
            api.field_set_value_object(volume, spf, profile);
        else
            (void)ufr_pc_invoke_name(volume, "set_sharedProfile", {profile}, ok);
        (void)ufr_pc_invoke_name(volume, "SetInstantiatedProfile", {profile}, ok);
        (void)ufr_pc_invoke_name(volume, "Play", {}, ok);
        (void)ufr_pc_invoke_static(objClass, "DontDestroyOnLoad", {go}, ok);

        g_ufrPCSelfShadowVolumeHandle = api.gchandle_new(go, false);
        g_ufrPCSelfShadowProfileHandle = api.gchandle_new(profile, false);
    }

    Il2CppObject* components = ufr_pc_field_obj(profile, "components");
    Il2CppObject* component = nullptr;
    if (components) {
        Il2CppObject* boxedCount = ufr_pc_invoke_name(components, "get_Count", {}, ok);
        int32_t count = (ok && boxedCount && f_object_unbox) ? *(int32_t*)f_object_unbox(boxedCount) : 0;
        for (int32_t i = 0; i < count; ++i) {
            Il2CppObject* entry = ufr_pc_invoke_name(components, "get_Item", {&i}, ok);
            if (ok && entry && api.object_get_class(entry) == compClass) { component = entry; break; }
        }
    }
    if (!component) {
        bool overrides = false;
        Il2CppObject* compType = api.type_get_object(api.class_get_type(compClass));
        component = ufr_pc_invoke_name(profile, "Add", {compType, &overrides}, ok, "System.Type");
    }
    if (!component) { g_ufrPCSelfShadowGate = @"component-add-failed"; return false; }

    Il2CppObject* param = ufr_pc_field_obj(component, "charSelfShadowQualityMode");
    if (!param) { g_ufrPCSelfShadowGate = @"parameter-missing"; return false; }
    int32_t tier = 0; // AlwaysOn
    (void)ufr_pc_invoke_name(param, "set_value", {&tier}, ok);
    if (!ok) { g_ufrPCSelfShadowGate = @"value-set-failed"; return false; }
    void* ovField = api.class_get_field_from_name(api.object_get_class(param), "overrideState");
    if (!ovField) { g_ufrPCSelfShadowGate = @"override-field-missing"; return false; }
    api.field_set_value(param, ovField, &enable);
    g_ufrPCSelfShadowApplied.store(enable, std::memory_order_release);
    g_ufrPCSelfShadowGate = enable ? @"applied" : @"disabled";
    return true;
}

// ---------------------------------------------------------------------------
// Native PC setting rules (unlock video_resolution / video_rendering_scale_pc,
// hide mobile scale & non-Apple DLSS/DLSSG items)
// ---------------------------------------------------------------------------
static Il2CppObject* ufr_pc_false_rule_node(Il2CppClass* settingsClass)
{
    auto& api = ufr_pc_il2cpp();
    if (!settingsClass || !api.class_get_nested_types) return nullptr;
    void* it = nullptr;
    while (Il2CppClass* nested = api.class_get_nested_types(settingsClass, &it)) {
        const char* name = api.class_get_name(nested);
        if (name && std::strcmp(name, "RuleNodeConst") == 0) {
            bool ok = false;
            return ufr_pc_invoke_static(nested, "get_falseNode", {}, ok);
        }
    }
    return nullptr;
}

static bool ufr_pc_apply_native_setting_rules(bool enable)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) { g_ufrPCNativeGate = @"il2cpp-unavailable"; return false; }
    const char* assembly = "?";
    Il2CppClass* settingsClass = ufr_find_loaded_class("Beyond", "GameSetting", &assembly);
    if (!settingsClass) { g_ufrPCNativeGate = @"gamesetting-class-missing"; return false; }
    Il2CppObject* early = ufr_pc_static_field_obj(settingsClass, "s_earlySettingRuleNodes");
    if (!early) { g_ufrPCNativeGate = @"early-rules-unavailable"; return false; }

    bool ok = false;
    if (!enable) {
        if (!g_ufrPCNativeRuleBackup) {
            g_ufrPCNativeRulesApplied.store(false, std::memory_order_release);
            g_ufrPCNativeGate = @"disabled";
            return true;
        }
        for (NSDictionary* entry in g_ufrPCNativeRuleBackup) {
            Il2CppObject* key = api.string_new([entry[@"id"] UTF8String]);
            uint32_t handle = [entry[@"handle"] unsignedIntValue];
            if ([entry[@"existed"] boolValue] && handle) {
                Il2CppObject* saved = api.gchandle_get_target(handle);
                if (saved && f_object_unbox)
                    (void)ufr_pc_invoke_name(early, "set_Item", {key, f_object_unbox(saved)}, ok);
            } else {
                (void)ufr_pc_invoke_name(early, "Remove", {key}, ok);
            }
            if (handle) api.gchandle_free(handle);
        }
        g_ufrPCNativeRuleBackup = nil;
        g_ufrPCNativeRulesApplied.store(false, std::memory_order_release);
        g_ufrPCNativeGate = @"restored";
        return true;
    }

    if (g_ufrPCNativeRuleBackup) {
        g_ufrPCNativeRulesApplied.store(true, std::memory_order_release);
        g_ufrPCNativeGate = @"applied";
        return true;
    }

    Il2CppObject* falseNode = ufr_pc_false_rule_node(settingsClass);
    if (!falseNode) { g_ufrPCNativeGate = @"false-rule-node-missing"; return false; }

    // Hide duplicate/mobile/dead iOS items and non-Apple vendor items
    // (including native video_resolution, superseded by ufr_pc_target_resolution).
    // Note: video_full_screen is already natively visible and bridged via Lua.
    NSArray<NSString*>* hideIds = @[
        @"video_resolution",
        @"video_frame_rate",
        @"video_frame_rate_mobile",
        @"video_rendering_scale_mobile",
        @"video_rendering_scale_pc",
        @"video_quality_upscaler",
        @"video_quality_framegen",
        @"video_quality_dlss_mode",
        @"video_quality_dlssg_mode"
    ];

    NSMutableArray* backup = [NSMutableArray array];
    for (NSString* ident in hideIds) {
        Il2CppObject* key = api.string_new(ident.UTF8String);
        Il2CppObject* contains = ufr_pc_invoke_name(early, "ContainsKey", {key}, ok);
        if (!ok || !contains || !f_object_unbox) {
            for (NSDictionary* e in backup) {
                uint32_t h = [e[@"handle"] unsignedIntValue];
                if (h) api.gchandle_free(h);
            }
            g_ufrPCNativeGate = @"rule-read-failed";
            return false;
        }
        bool existed = *(bool*)f_object_unbox(contains);
        Il2CppObject* saved = existed ? ufr_pc_invoke_name(early, "get_Item", {key}, ok) : nullptr;
        uint32_t handle = saved ? api.gchandle_new(saved, false) : 0;
        [backup addObject:@{@"id": ident, @"existed": @(existed), @"handle": @(handle)}];

        void* tuple[2] = {falseNode, saved ? ufr_pc_field_obj(saved, "Item2") : nullptr};
        (void)ufr_pc_invoke_name(early, "set_Item", {key, tuple}, ok);
        if (!ok) {
            g_ufrPCNativeRuleBackup = backup;
            (void)ufr_pc_apply_native_setting_rules(false);
            g_ufrPCNativeGate = @"rule-write-failed";
            return false;
        }
    }
    g_ufrPCNativeRuleBackup = backup;
    g_ufrPCNativeRulesApplied.store(true, std::memory_order_release);
    g_ufrPCNativeGate = @"applied";
    return true;
}

// ---------------------------------------------------------------------------
// Native 48-item Keyboard Bindings Tab (ported from BetterMacField keyboard_settings.inc)
// ---------------------------------------------------------------------------
static NSArray<NSString*>* ufr_pc_managed_string_list(Il2CppObject* owner, const char* getter)
{
    bool ok = false;
    Il2CppObject* list = ufr_pc_invoke_name(owner, getter, {}, ok);
    if (!ok) return nil;
    if (!list) return @[];
    Il2CppObject* boxed = ufr_pc_invoke_name(list, "get_Count", {}, ok);
    if (!ok || !boxed || !f_object_unbox) return nil;
    int32_t count = *(int32_t*)f_object_unbox(boxed);
    if (count < 0 || count > 64) return nil;
    NSMutableArray<NSString*>* out = [NSMutableArray arrayWithCapacity:(NSUInteger)count];
    for (int32_t i = 0; i < count; ++i) {
        Il2CppObject* val = ufr_pc_invoke_name(list, "get_Item", {&i}, ok);
        NSString* s = ok ? ufr_pc_managed_string(val) : nil;
        if (!s) return nil;
        [out addObject:s];
    }
    return out;
}

static bool ufr_pc_restore_keyboard_tab(Il2CppClass* settingsClass)
{
    auto& api = ufr_pc_il2cpp();
    if (!g_ufrPCKeyboardRuleBackup) {
        g_ufrPCKeyboardRulesApplied.store(false, std::memory_order_release);
        g_ufrPCKeyboardGate = @"disabled";
        return true;
    }
    Il2CppObject* early = ufr_pc_static_field_obj(settingsClass, "s_earlySettingRuleNodes");
    Il2CppObject* cache = ufr_pc_static_field_obj(settingsClass, "s_ruleCache");
    if (!early || !cache) { g_ufrPCKeyboardGate = @"restore-rules-unavailable"; return false; }

    bool ok = false, allOk = true;
    for (NSDictionary* entry in g_ufrPCKeyboardRuleBackup) {
        Il2CppObject* key = api.string_new([entry[@"id"] UTF8String]);
        uint32_t handle = [entry[@"handle"] unsignedIntValue];
        if ([entry[@"existed"] boolValue] && handle) {
            Il2CppObject* saved = api.gchandle_get_target(handle);
            if (saved && f_object_unbox)
                (void)ufr_pc_invoke_name(early, "set_Item", {key, f_object_unbox(saved)}, ok);
            else ok = false;
        } else {
            (void)ufr_pc_invoke_name(early, "Remove", {key}, ok);
        }
        allOk = allOk && ok;
    }
    if (g_ufrPCKeyboardOriginalRuleJson) {
        Il2CppObject* rkey = api.string_new(g_ufrPCKeyboardOriginalRuleJson.UTF8String);
        if (g_ufrPCKeyboardRuleExisted && g_ufrPCKeyboardOriginalRuleHandle) {
            Il2CppObject* orig = api.gchandle_get_target(g_ufrPCKeyboardOriginalRuleHandle);
            (void)ufr_pc_invoke_name(cache, "set_Item", {rkey, orig}, ok);
        } else {
            (void)ufr_pc_invoke_name(cache, "Remove", {rkey}, ok);
        }
        allOk = allOk && ok;
    }
    if (allOk) {
        for (NSDictionary* entry in g_ufrPCKeyboardRuleBackup) {
            uint32_t handle = [entry[@"handle"] unsignedIntValue];
            if (handle) api.gchandle_free(handle);
        }
        if (g_ufrPCKeyboardOriginalRuleHandle) api.gchandle_free(g_ufrPCKeyboardOriginalRuleHandle);
        g_ufrPCKeyboardOriginalRuleHandle = 0;
        g_ufrPCKeyboardOriginalRuleJson = nil;
        g_ufrPCKeyboardRuleBackup = nil;
        g_ufrPCKeyboardRuleExisted = false;
        g_ufrPCKeyboardRulesApplied.store(false, std::memory_order_release);
        g_ufrPCKeyboardGate = @"restored";
    } else {
        g_ufrPCKeyboardGate = @"restore-failed";
    }
    return allOk;
}

static bool ufr_pc_apply_keyboard_tab(bool enable)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) { g_ufrPCKeyboardGate = @"il2cpp-unavailable"; return false; }
    const char* assembly = "?";
    Il2CppClass* settingsClass = ufr_find_loaded_class("Beyond", "GameSetting", &assembly);
    if (!settingsClass) { g_ufrPCKeyboardGate = @"gamesetting-class-missing"; return false; }
    if (!enable) return ufr_pc_restore_keyboard_tab(settingsClass);
    if (g_ufrPCKeyboardRuleBackup) {
        g_ufrPCKeyboardRulesApplied.store(true, std::memory_order_release);
        g_ufrPCKeyboardGate = @"applied";
        return true;
    }

    // Gate on GameSetting static rule dictionaries FIRST so we never trigger
    // Tables lazy initialization prematurely during early VFS/app startup.
    Il2CppObject* early = ufr_pc_static_field_obj(settingsClass, "s_earlySettingRuleNodes");
    Il2CppObject* cache = ufr_pc_static_field_obj(settingsClass, "s_ruleCache");
    if (!early || !cache) { g_ufrPCKeyboardGate = @"rules-unavailable"; return false; }

    Il2CppClass* tablesClass = ufr_find_loaded_class("Beyond.Cfg", "Tables", &assembly);
    if (!tablesClass) { g_ufrPCKeyboardGate = @"tables-class-missing"; return false; }
    bool ok = false;
    Il2CppObject* tabTable = ufr_pc_invoke_static(tablesClass, "get_settingTabTable", {}, ok);
    if (!ok || !tabTable) { g_ufrPCKeyboardGate = @"tab-table-missing"; return false; }
    Il2CppObject* tabKey = api.string_new("gameSetting_key_hint");
    // Beyond.Cfg table wrappers may not implement Dictionary.ContainsKey; check
    // only when the method exists, otherwise query get_Item directly.
    if (ufr_pc_find_method(api.object_get_class(tabTable), "ContainsKey", 1, false)) {
        Il2CppObject* hasTab = ufr_pc_invoke_name(tabTable, "ContainsKey", {tabKey}, ok);
        if (!ok || !hasTab || !f_object_unbox || !(*(bool*)f_object_unbox(hasTab))) {
            g_ufrPCKeyboardGate = (++g_ufrPCKeyboardTableRetries < 30)
                ? @"key-hint-tab-waiting" : @"key-hint-tab-missing";
            return false;
        }
    }
    Il2CppObject* tab = ufr_pc_invoke_name(tabTable, "get_Item", {tabKey}, ok);
    if (!ok || !tab) {
        g_ufrPCKeyboardGate = (++g_ufrPCKeyboardTableRetries < 30)
            ? @"key-hint-tab-waiting" : @"key-hint-tab-missing";
        return false;
    }

    NSArray<NSString*>* validPlat = ufr_pc_managed_string_list(tab, "get_validPlatform");
    NSArray<NSString*>* validInput = ufr_pc_managed_string_list(tab, "get_validInputTypes");
    NSArray<NSString*>* validStates = ufr_pc_managed_string_list(tab, "get_validGameStates");
    if (![validPlat isEqualToArray:@[@"WindowsPlayer"]] ||
        ![validInput isEqualToArray:@[@"Keyboard"]] ||
        ![validStates isEqualToArray:@[@"Main"]]) {
        g_ufrPCKeyboardGate = @"tab-rules-changed";
        return false;
    }
    Il2CppObject* origRuleObj = ufr_pc_invoke_name(tab, "get_visibleRuleJson", {}, ok);
    NSString* origRule = ok ? ufr_pc_managed_string(origRuleObj) : nil;
    id parsed = origRule ? [NSJSONSerialization JSONObjectWithData:[origRule dataUsingEncoding:NSUTF8StringEncoding]
                                                           options:0 error:nil] : nil;
    NSDictionary* platNode = @{@"key": @"Platform", @"in": @[@"WindowsPlayer"]};
    NSDictionary* kbNode = @{@"key": @"InputType", @"equal": @"Keyboard"};
    NSDictionary* mainNode = @{@"key": @"GameState", @"in": @[@"Main"]};
    NSArray* nodes = [parsed isKindOfClass:[NSDictionary class]] ? parsed[@"and"] : nil;
    if (![nodes isKindOfClass:[NSArray class]] || [(NSDictionary*)parsed count] != 1 || nodes.count != 3 ||
        ![[NSSet setWithArray:nodes] isEqualToSet:[NSSet setWithArray:@[platNode, kbNode, mainNode]]]) {
        g_ufrPCKeyboardGate = @"tab-expression-changed";
        return false;
    }

    Il2CppObject* items = ufr_pc_invoke_name(tab, "get_tabItems", {}, ok);
    Il2CppObject* boxedCount = ok && items ? ufr_pc_invoke_name(items, "get_Count", {}, ok) : nullptr;
    const int32_t itemCount = (ok && boxedCount && f_object_unbox) ? *(int32_t*)f_object_unbox(boxedCount) : -1;
    if (itemCount != 48) { g_ufrPCKeyboardGate = @"item-count-changed"; return false; }

    NSMutableArray* saved = [NSMutableArray arrayWithCapacity:48];
    NSString* failure = nil;
    for (int32_t i = 0; i < itemCount; ++i) {
        Il2CppObject* item = ufr_pc_invoke_name(items, "GetValueByIndex", {&i}, ok);
        Il2CppObject* idObj = ok && item ? ufr_pc_invoke_name(item, "get_settingId", {}, ok) : nullptr;
        NSString* ident = ok ? ufr_pc_managed_string(idObj) : nil;
        if (![ident hasPrefix:@"key_"] ||
            ![ufr_pc_managed_string_list(item, "get_validPlatform") isEqualToArray:@[@"WindowsPlayer"]]) {
            failure = @"item-platform-changed";
            break;
        }
        Il2CppObject* key = api.string_new(ident.UTF8String);
        Il2CppObject* contains = ufr_pc_invoke_name(early, "ContainsKey", {key}, ok);
        if (!ok || !contains || !f_object_unbox) { failure = @"item-rule-read-failed"; break; }
        bool existed = *(bool*)f_object_unbox(contains);
        Il2CppObject* val = existed ? ufr_pc_invoke_name(early, "get_Item", {key}, ok) : nullptr;
        if (!ok || (existed && !val)) { failure = @"item-rule-read-failed"; break; }
        [saved addObject:@{@"id": ident, @"existed": @(existed),
                           @"handle": @(val ? api.gchandle_new(val, false) : 0)}];
    }

    NSData* newJsonData = [NSJSONSerialization dataWithJSONObject:@{@"and": @[kbNode, mainNode]} options:0 error:nil];
    NSString* newRuleStr = newJsonData ? [[NSString alloc] initWithData:newJsonData encoding:NSUTF8StringEncoding] : nil;
    Il2CppObject* replacement = (!failure && newRuleStr)
        ? ufr_pc_invoke_static(settingsClass, "_ParseRule", {api.string_new(newRuleStr.UTF8String)}, ok) : nullptr;
    if (!failure && (!ok || !replacement)) failure = @"tab-rule-parse-failed";

    Il2CppObject* rkey = api.string_new(origRule.UTF8String);
    Il2CppObject* rcontains = !failure ? ufr_pc_invoke_name(cache, "ContainsKey", {rkey}, ok) : nullptr;
    if (!failure && (!ok || !rcontains || !f_object_unbox)) failure = @"tab-rule-read-failed";
    bool rexisted = !failure && *(bool*)f_object_unbox(rcontains);
    Il2CppObject* rorig = (!failure && rexisted) ? ufr_pc_invoke_name(cache, "get_Item", {rkey}, ok) : nullptr;
    if (!failure && rexisted && !ok) failure = @"tab-rule-read-failed";

    if (failure) {
        for (NSDictionary* e in saved) {
            uint32_t h = [e[@"handle"] unsignedIntValue];
            if (h) api.gchandle_free(h);
        }
        g_ufrPCKeyboardGate = failure;
        return false;
    }

    uint32_t replHandle = api.gchandle_new(replacement, false);
    g_ufrPCKeyboardRuleBackup = saved;
    g_ufrPCKeyboardOriginalRuleJson = origRule;
    g_ufrPCKeyboardRuleExisted = rexisted;
    g_ufrPCKeyboardOriginalRuleHandle = rorig ? api.gchandle_new(rorig, false) : 0;

    (void)ufr_pc_invoke_name(cache, "set_Item", {rkey, api.gchandle_get_target(replHandle)}, ok);
    if (!ok) failure = @"tab-rule-write-failed";
    for (NSDictionary* entry in saved) {
        if (failure) break;
        uint32_t h = [entry[@"handle"] unsignedIntValue];
        Il2CppObject* old = h ? api.gchandle_get_target(h) : nullptr;
        void* tuple[2] = {nullptr, old ? ufr_pc_field_obj(old, "Item2") : nullptr};
        (void)ufr_pc_invoke_name(early, "set_Item", {api.string_new([entry[@"id"] UTF8String]), tuple}, ok);
        if (!ok) failure = @"item-rule-write-failed";
    }
    api.gchandle_free(replHandle);
    if (failure) {
        (void)ufr_pc_restore_keyboard_tab(settingsClass);
        g_ufrPCKeyboardGate = failure;
        return false;
    }
    g_ufrPCKeyboardRulesApplied.store(true, std::memory_order_release);
    g_ufrPCKeyboardGate = @"applied";
    return true;
}

// ---------------------------------------------------------------------------
// Mid-distance NPC & Entity Visibility (EntityManager + NPCCrowdLODSetting)
// Expands iOS mobile entity load radii, NPC model fade distances, and max
// simultaneous rendered NPC count when SceneLOD is pc-medium / pc-high, while
// capturing exact native iOS baselines so "restore" reverts cleanly.
// ---------------------------------------------------------------------------
struct UFRPCEntityVisState {
    bool entityBaseCaptured = false;
    bool entityTouched = false;
    bool baseLowLoadQuality = false;
    float baseEnemyRadius = 0.0f;       // EntityDataType::Enemy (1)
    float baseInteractiveRadius = 0.0f; // EntityDataType::Interactive (2)
    float baseNpcRadius = 0.0f;         // EntityDataType::Npc (3)
    float baseAtmoRadius = 0.0f;
    float appliedEnemyRadius = 0.0f;
    float appliedInteractiveRadius = 0.0f;
    float appliedNpcRadius = 0.0f;
    float appliedAtmoRadius = 0.0f;

    bool crowdBaseCaptured = false;
    bool crowdTouched = false;
    UFRPCVec2 baseVisibleDist{};
    UFRPCVec2 baseAtmoDist{};
    int32_t baseMaxNPC = 0;
    int32_t baseShadowLODIdx = 0;
    UFRPCVec2 appliedVisibleDist{};
    UFRPCVec2 appliedAtmoDist{};
    int32_t appliedMaxNPC = 0;
    int32_t appliedShadowLODIdx = 0;
};

static UFRPCEntityVisState g_ufrPCEntityVis;

static bool ufr_pc_read_static_value(Il2CppClass* cls, const char* name, void* out)
{
    auto& api = ufr_pc_il2cpp();
    if (!cls || !name || !out || !api.ready || !api.field_static_get_value) return false;
    void* field = api.class_get_field_from_name(cls, name);
    if (!field || (api.field_get_flags(field) & 0x10u) == 0) return false;
    api.field_static_get_value(field, out);
    return true;
}

static bool ufr_pc_write_static_value(Il2CppClass* cls, const char* name, const void* value)
{
    auto& api = ufr_pc_il2cpp();
    if (!cls || !name || !value || !api.ready || !api.field_static_set_value) return false;
    void* field = api.class_get_field_from_name(cls, name);
    if (!field || (api.field_get_flags(field) & 0x10u) == 0) return false;
    api.field_static_set_value(field, const_cast<void*>(value));
    return true;
}

static bool ufr_pc_valid_radius(float v)
{
    return std::isfinite(v) && v >= 5.0f && v <= 500.0f;
}

static bool ufr_pc_valid_vec2_dist(UFRPCVec2 v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) &&
           v.x >= 0.0f && v.y >= 5.0f && v.y <= 500.0f && v.x <= v.y;
}

__attribute__((noinline))
static int64_t ufr_pc_npc_lod_hash_hook(Il2CppObject* self, int32_t platformLayer,
                                        uint8_t artTag, int32_t boundingbox,
                                        uint32_t lodNum, uint32_t lodIndex,
                                        const MethodInfo* method)
{
    auto original = (int64_t(*)(Il2CppObject*, int32_t, uint8_t, int32_t, uint32_t, uint32_t, const MethodInfo*))
        __atomic_load_n(&g_ufrPCOrigNPCHash, __ATOMIC_ACQUIRE);
    if (!original) return 0;
    int32_t effectivePlatform = platformLayer;
    // Decoded data_npc_lodconfig.json: Mobile(2) uses 0.02 screenRelativeHeight
    // cull threshold (half of PC(1)'s 0.01). Route Mobile->PC when PC LOD is active.
    if (g_ufrPCNPCLodHashActive.load(std::memory_order_acquire) && platformLayer == 2) {
        effectivePlatform = 1;
        g_ufrPCNPCHashHits.fetch_add(1, std::memory_order_relaxed);
    }
    return original(self, effectivePlatform, artTag, boundingbox, lodNum, lodIndex, method);
}

static void ufr_pc_install_npc_lod_hash_hook(void)
{
    // iOS post-model assembly uses the game's platform mapping to select
    // renderer slots. Its PC threshold lookup is independent of that mapping.
    if (!g_ufrPCNPCHashHooked) {
        const char* assembly = "?";
        Il2CppClass* cfgCls = ufr_find_loaded_class("Beyond.NPC.Animation", "NPCCrowdLodSettingConfig", &assembly);
        const MethodInfo* m = cfgCls ? ufr_pc_find_method(cfgCls, "GetHGLODConfigHash", 5, false) : nullptr;
        void* addr = m ? ufr_method_address(m, "NPCCrowdLodSettingConfig.GetHGLODConfigHash") : nullptr;
        if (addr && ufr_trace_entry(addr, (void*)ufr_pc_npc_lod_hash_hook,
                                    &g_ufrPCOrigNPCHash, "NPCCrowdLodSettingConfig.GetHGLODConfigHash")) {
            g_ufrPCNPCHashHooked = true;
            ULog("[PC-entity] installed PC NPC LOD config hash hook (uses PC 0.01 vs mobile 0.02 screenRelativeHeight)");
        }
    }
}

static bool ufr_pc_apply_entity_visibility(const std::string& sceneLOD, bool periodicCheck)
{
    UFRPCEntityVisibilityProfile prof{};
    if (!ufr_pc_entity_visibility_profile(sceneLOD, prof)) {
        g_ufrPCEntityVisGate = @"invalid-profile";
        return false;
    }
    g_ufrPCNPCLodHashActive.store(!prof.restore, std::memory_order_release);
    auto& api = ufr_pc_il2cpp();
    if (!api.ready || !api.field_static_set_value || !f_object_unbox) {
        g_ufrPCEntityVisGate = @"il2cpp-unavailable";
        return false;
    }

    const char* assembly = "?";
    Il2CppClass* emCls = ufr_find_loaded_class("Beyond.Gameplay.Core", "EntityManager", &assembly);
    Il2CppClass* crowdCls = ufr_find_loaded_class("Beyond.NPC.Lod", "NPCCrowdLODSetting", &assembly);
    ufr_pc_install_npc_lod_hash_hook();
    if (!emCls && !crowdCls) {
        g_ufrPCEntityVisGate = @"entity-classes-missing";
        return false;
    }

    bool entityReady = false;
    bool crowdReady = false;
    bool wroteAny = false;

    // 1. Beyond.Gameplay.Core.EntityManager load radii.
    // Verified from GameplayEntityQuality.Apply (0x3fc6b88..0x3fc6bc0):
    //   EntityDataType 1 = Enemy, 2 = Interactive, 3 = Npc (0 = Character, 4 = AbilityEntity).
    if (emCls) {
        Il2CppObject* mgr = nullptr;
        if (ufr_pc_read_static_value(emCls, "s_manager", &mgr) && mgr != nullptr) {
            auto readEntityRadius = [&](int32_t dt, float& outR) -> bool {
                bool ok = false;
                int32_t arg = dt;
                Il2CppObject* boxed = ufr_pc_invoke_static(emCls, "_GetLoadRadius", {&arg}, ok);
                if (!ok || !boxed) return false;
                float r = *(float*)f_object_unbox(boxed);
                if (!ufr_pc_valid_radius(r)) return false;
                outR = r;
                return true;
            };
            if (!g_ufrPCEntityVis.entityBaseCaptured) {
                float rEnemy = 0.0f, rInter = 0.0f, rNpc = 0.0f, atmoR = 0.0f;
                bool lowQ = false;
                if (readEntityRadius(1, rEnemy) &&
                    readEntityRadius(2, rInter) &&
                    readEntityRadius(3, rNpc) &&
                    ufr_pc_read_static_value(emCls, "s_AtmosphereNpcLoadRadius", &atmoR) &&
                    ufr_pc_valid_radius(atmoR)) {
                    (void)ufr_pc_read_static_value(emCls, "s_lowLoadQuality", &lowQ);
                    g_ufrPCEntityVis.baseEnemyRadius = rEnemy;
                    g_ufrPCEntityVis.baseInteractiveRadius = rInter;
                    g_ufrPCEntityVis.baseNpcRadius = rNpc;
                    g_ufrPCEntityVis.baseAtmoRadius = atmoR;
                    g_ufrPCEntityVis.baseLowLoadQuality = lowQ;
                    g_ufrPCEntityVis.entityBaseCaptured = true;
                    ULog("[PC-entity] baseline EntityManager enemy=%.0f interactive=%.0f npc=%.0f atmo=%.0f lowQ=%d",
                         rEnemy, rInter, rNpc, atmoR, lowQ ? 1 : 0);
                }
            }
            if (g_ufrPCEntityVis.entityBaseCaptured) {
                entityReady = true;
                bool curLowQ = false;
                (void)ufr_pc_read_static_value(emCls, "s_lowLoadQuality", &curLowQ);
                float curEnemyR = 0.0f, curInterR = 0.0f, curNpcR = 0.0f, curAtmoR = 0.0f;
                (void)readEntityRadius(1, curEnemyR);
                (void)readEntityRadius(2, curInterR);
                (void)readEntityRadius(3, curNpcR);
                (void)ufr_pc_read_static_value(emCls, "s_AtmosphereNpcLoadRadius", &curAtmoR);

                const bool targetLowQ = prof.restore ? g_ufrPCEntityVis.baseLowLoadQuality : false;
                const float targetEnemyR = ufr_pc_entity_visibility_floor(
                    g_ufrPCEntityVis.baseEnemyRadius, prof.enemyLoadRadius, prof.restore);
                const float targetInterR = ufr_pc_entity_visibility_floor(
                    g_ufrPCEntityVis.baseInteractiveRadius, prof.interactiveLoadRadius, prof.restore);
                const float targetNpcR = ufr_pc_entity_visibility_floor(
                    g_ufrPCEntityVis.baseNpcRadius, prof.npcLoadRadius, prof.restore);
                const float targetAtmoR = ufr_pc_entity_visibility_floor(
                    g_ufrPCEntityVis.baseAtmoRadius, prof.atmosphereNpcRadius, prof.restore);

                const bool needsEntityWrite = prof.restore
                    ? g_ufrPCEntityVis.entityTouched
                    : (!g_ufrPCEntityVis.entityTouched || !periodicCheck ||
                       curLowQ != targetLowQ ||
                       std::fabs(curEnemyR - targetEnemyR) > 0.5f ||
                       std::fabs(curInterR - targetInterR) > 0.5f ||
                       std::fabs(curNpcR - targetNpcR) > 0.5f ||
                       std::fabs(curAtmoR - targetAtmoR) > 0.5f);

                if (needsEntityWrite) {
                    bool ok = false;
                    bool lowArg = targetLowQ;
                    (void)ufr_pc_invoke_static(emCls, "SetLoadQualityLow", {&lowArg}, ok);
                    int32_t tEnemy = 1, tInter = 2, tNpc = 3;
                    float eR = targetEnemyR, iR = targetInterR, nR = targetNpcR, aR = targetAtmoR;
                    (void)ufr_pc_invoke_static(emCls, "SetLoadRadius", {&tEnemy, &eR}, ok);
                    (void)ufr_pc_invoke_static(emCls, "SetLoadRadius", {&tInter, &iR}, ok);
                    (void)ufr_pc_invoke_static(emCls, "SetLoadRadius", {&tNpc, &nR}, ok);
                    (void)ufr_pc_invoke_static(emCls, "SetAtmosphereNpcLoadRadius", {&aR}, ok);
                    g_ufrPCEntityVis.entityTouched = !prof.restore;
                    wroteAny = true;
                }
                if (readEntityRadius(1, curEnemyR)) g_ufrPCEntityVis.appliedEnemyRadius = curEnemyR;
                if (readEntityRadius(2, curInterR)) g_ufrPCEntityVis.appliedInteractiveRadius = curInterR;
                if (readEntityRadius(3, curNpcR)) g_ufrPCEntityVis.appliedNpcRadius = curNpcR;
                if (ufr_pc_read_static_value(emCls, "s_AtmosphereNpcLoadRadius", &curAtmoR))
                    g_ufrPCEntityVis.appliedAtmoRadius = curAtmoR;
            }
        }
    }

    // 2. Beyond.NPC.Lod.NPCCrowdLODSetting visible distances, render cap & shadow LOD index
    if (crowdCls) {
        UFRPCVec2 vis{}, atmo{};
        int32_t maxNPC = 0, shadowLOD = -1;
        const bool readVis = ufr_pc_read_static_value(crowdCls, "s_visibleModelDistance", &vis);
        const bool readAtmo = ufr_pc_read_static_value(crowdCls, "s_visibileAtmosphericModelDistance", &atmo);
        const bool readMax = ufr_pc_read_static_value(crowdCls, "s_maxNPCRenderNum", &maxNPC);
        const bool readSh = ufr_pc_read_static_value(crowdCls, "s_shadowLODIdx", &shadowLOD);
        if (readVis && readAtmo && readMax &&
            ufr_pc_valid_vec2_dist(vis) && ufr_pc_valid_vec2_dist(atmo) &&
            maxNPC > 0 && maxNPC <= 512) {
            if (!g_ufrPCEntityVis.crowdBaseCaptured) {
                g_ufrPCEntityVis.baseVisibleDist = vis;
                g_ufrPCEntityVis.baseAtmoDist = atmo;
                g_ufrPCEntityVis.baseMaxNPC = maxNPC;
                g_ufrPCEntityVis.baseShadowLODIdx = readSh ? shadowLOD : 2;
                g_ufrPCEntityVis.crowdBaseCaptured = true;
                ULog("[PC-entity] baseline NPCCrowd vis=(%.0f,%.0f) atmo=(%.0f,%.0f) maxNPC=%d shadowLOD=%d",
                     vis.x, vis.y, atmo.x, atmo.y, maxNPC, g_ufrPCEntityVis.baseShadowLODIdx);
            }
            crowdReady = true;
            const UFRPCVec2 targetVis = ufr_pc_entity_visibility_vec2(
                g_ufrPCEntityVis.baseVisibleDist, prof.visibleModelDistance, prof.restore);
            const UFRPCVec2 targetAtmo = ufr_pc_entity_visibility_vec2(
                g_ufrPCEntityVis.baseAtmoDist, prof.visibleAtmoDistance, prof.restore);
            const int32_t targetMax = ufr_pc_entity_visibility_max_npc(
                g_ufrPCEntityVis.baseMaxNPC, prof.maxNPCRenderNum, prof.restore);
            const int32_t targetSh = ufr_pc_entity_visibility_max_npc(
                g_ufrPCEntityVis.baseShadowLODIdx, prof.shadowLODIdx, prof.restore);

            const bool differs =
                std::fabs(vis.x - targetVis.x) > 0.5f || std::fabs(vis.y - targetVis.y) > 0.5f ||
                std::fabs(atmo.x - targetAtmo.x) > 0.5f || std::fabs(atmo.y - targetAtmo.y) > 0.5f ||
                maxNPC != targetMax || (readSh && shadowLOD != targetSh);
            const bool needsCrowdWrite = prof.restore ? g_ufrPCEntityVis.crowdTouched : differs;
            if (needsCrowdWrite) {
                bool w1 = ufr_pc_write_static_value(crowdCls, "s_visibleModelDistance", &targetVis);
                bool w2 = ufr_pc_write_static_value(crowdCls, "s_visibileAtmosphericModelDistance", &targetAtmo);
                bool w3 = ufr_pc_write_static_value(crowdCls, "s_maxNPCRenderNum", &targetMax);
                bool w4 = readSh ? ufr_pc_write_static_value(crowdCls, "s_shadowLODIdx", &targetSh) : false;
                if (w1 || w2 || w3 || w4) {
                    g_ufrPCEntityVis.crowdTouched = !prof.restore;
                    wroteAny = true;
                }
            }
            (void)ufr_pc_read_static_value(crowdCls, "s_visibleModelDistance", &g_ufrPCEntityVis.appliedVisibleDist);
            (void)ufr_pc_read_static_value(crowdCls, "s_visibileAtmosphericModelDistance", &g_ufrPCEntityVis.appliedAtmoDist);
            (void)ufr_pc_read_static_value(crowdCls, "s_maxNPCRenderNum", &g_ufrPCEntityVis.appliedMaxNPC);
            (void)ufr_pc_read_static_value(crowdCls, "s_shadowLODIdx", &g_ufrPCEntityVis.appliedShadowLODIdx);
        }
    }

    if (!entityReady && !crowdReady) {
        g_ufrPCEntityVisGate = @"entity-waiting-scene";
        return false;
    }
    if (wroteAny && periodicCheck) {
        g_ufrPCEntityVisReapplies += 1;
    }
    if (wroteAny) {
        ULog("[PC-entity] %s profile=%s enemyR=%.0f interR=%.0f npcR=%.0f atmoR=%.0f crowdVis=(%.0f,%.0f) crowdAtmo=(%.0f,%.0f) maxNPC=%d shadowLOD=%d",
             periodicCheck ? "reapplied" : "applied", sceneLOD.c_str(),
             g_ufrPCEntityVis.appliedEnemyRadius, g_ufrPCEntityVis.appliedInteractiveRadius,
             g_ufrPCEntityVis.appliedNpcRadius, g_ufrPCEntityVis.appliedAtmoRadius,
             g_ufrPCEntityVis.appliedVisibleDist.x, g_ufrPCEntityVis.appliedVisibleDist.y,
             g_ufrPCEntityVis.appliedAtmoDist.x, g_ufrPCEntityVis.appliedAtmoDist.y,
             g_ufrPCEntityVis.appliedMaxNPC, g_ufrPCEntityVis.appliedShadowLODIdx);
    }
    g_ufrPCEntityVisGate = prof.restore
        ? @"restored"
        : ((entityReady && crowdReady) ? @"applied" : @"partial");
    return entityReady && crowdReady;
}

// ---------------------------------------------------------------------------
// Preference path & runtime application
// ---------------------------------------------------------------------------
static NSString* ufr_pc_settings_preference_path(bool create)
{
    NSString* root = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    if (!root) return nil;
    NSString* parent = [root stringByAppendingPathComponent:@"UnityFPSResolutionUnlocker"];
    NSError* error = nil;
    if (create && ![[NSFileManager defaultManager] createDirectoryAtPath:parent withIntermediateDirectories:YES
                                                            attributes:@{NSFilePosixPermissions: @0700} error:&error]) {
        ULog("[PC-settings] preference directory creation failed path=%s error=%s",
             parent.UTF8String, error.description.UTF8String);
        return nil;
    }
    char resolved[PATH_MAX];
    NSString* realParent = realpath(parent.fileSystemRepresentation, resolved)
        ? [NSString stringWithUTF8String:resolved]
        : [parent stringByResolvingSymlinksInPath];
    return [realParent stringByAppendingPathComponent:@"pc-graphics-settings.json"];
}

static void ufr_pc_settings_sync_atomics(const UFRPCGraphicsSettings& s)
{
    g_ufrPCRuntimeTargetResolution.store(ufr_pc_target_resolution_tier(s.targetResolution), std::memory_order_release);
    g_ufrPCRuntimeFPS.store(s.frameRate, std::memory_order_release);
    g_ufrPCRuntimeBackgroundLimit.store(s.backgroundLimit ? 1 : 0, std::memory_order_release);
    int fxMode = 0;
    if (s.metalfxMode == "spatial") fxMode = 1;
    else if (s.metalfxMode == "temporal") fxMode = 2;
    g_ufrPCRuntimeMetalFXMode.store(fxMode, std::memory_order_release);
    g_ufrPCRuntimeRenderScale.store(s.renderScalePercent, std::memory_order_release);
    g_ufrPCRuntimeGTAO.store(s.gtao ? 1 : 0, std::memory_order_release);
    g_ufrPCRuntimeContactShadow.store(s.contactShadow ? 1 : 0, std::memory_order_release);
    g_ufrPCRuntimeRayTracing.store(s.rayTracing ? 1 : 0, std::memory_order_release);
    g_ufrPCRuntimeVegetation.store(s.vegetationDensity, std::memory_order_release);
    int csmProfile = 0;
    if (s.shadowResolution == 2048) csmProfile = 1;
    else if (s.shadowResolution == 4096) csmProfile = 2;
    g_ufrPCRuntimeCSMProfile.store(csmProfile, std::memory_order_release);
    int sharpenMode = 0;
    if (s.sharpen == "no-taau") sharpenMode = 1;
    else if (s.sharpen == "off") sharpenMode = 2;
    g_ufrPCRuntimeSharpenMode.store(sharpenMode, std::memory_order_release);
    g_ufrPCRuntimeSceneLODTier.store(ufr_pc_scene_lod_tier(s.sceneLOD), std::memory_order_release);
    (void)ufr_scene_lod_request(s.sceneLOD.c_str());
}

static void ufr_pc_settings_seed_defaults_from_config(UFRPCGraphicsSettings& s)
{
    // Seed initial defaults from startup config so users without a saved
    // pc-graphics-settings.json start aligned with their active ufr-config.json.
    s.targetResolution = "native";
    const int mfx = cfg_integer("UFR_METALFX", 0, 0, 2);
    if (mfx == 1) s.metalfxMode = "spatial";
    else if (mfx == 2) s.metalfxMode = "temporal";
    else s.metalfxMode = "off";

    const double scale = mfx == 0 ? 1.0 : cfg_number("UFR_METALFX_INPUT_SCALE", 0.75, 0.5, 1.0);
    if (scale >= 0.95) s.renderScalePercent = 100;
    else if (scale >= 0.875) s.renderScalePercent = 90;
    else if (scale >= 0.825) s.renderScalePercent = 85;
    else if (scale >= 0.775) s.renderScalePercent = 80;
    else if (scale >= 0.725) s.renderScalePercent = 75;
    else if (scale >= 0.685) s.renderScalePercent = 70;
    else if (scale >= 0.63) s.renderScalePercent = 67;
    else if (scale >= 0.54) s.renderScalePercent = 59;
    else s.renderScalePercent = 50;

    s.frameGen = cfg_integer("UFR_FG", 0, 0, 2) != 0;
    s.rayTracing = cfg_integer("UFR_RT_FORCE", 1, 0, 1) != 0;
    const int fps = cfg_integer("UFR_FPS", 120, 1, 240);
    if (fps <= 35) s.frameRate = 30;
    else if (fps <= 75) s.frameRate = 60;
    else if (fps <= 105) s.frameRate = 90;
    else s.frameRate = 120;
    s.backgroundLimit = cfg_integer("UFR_BACKGROUND_FPS", 15, 0, 240) > 0;
    const char* lod = cfg_value("UFR_SCENE_LOD");
    if (lod && ufr_pc_valid_scene_lod(lod)) s.sceneLOD = lod;
    else s.sceneLOD = "pc-high";
    s.actorLOD0 = cfg_integer("UFR_ACTOR_LOD0", 0, 0, 2);
    s.pcSceneFeatures = cfg_integer("UFR_PC_SCENE_FEATURES", 1, 0, 2);
    const int csm = cfg_integer("UFR_CSM_QUALITY", 0, 0, 2);
    if (csm == 1) s.shadowResolution = 2048;
    else if (csm == 2) s.shadowResolution = 4096;
    else s.shadowResolution = 0;
    s.gtao = cfg_integer("UFR_GTAO", 1, 0, 1) != 0;
    s.contactShadow = cfg_integer("UFR_CONTACT_SHADOW", 1, 0, 1) != 0;
    s.selfShadow = true;
    s.vegetationDensity = 100;
    s.sharpen = "original";
    s.keyboardBindings = true;
    s.pcNativeSettings = true;
}

static void ufr_pc_settings_load_if_needed(void)
{
    if (g_ufrPCSettingsLoaded) return;
    g_ufrPCSettingsLoaded = true;
    ufr_pc_settings_seed_defaults_from_config(g_ufrPCSettings);
    g_ufrPCRuntimeSceneLODTier.store(ufr_pc_scene_lod_tier(g_ufrPCSettings.sceneLOD), std::memory_order_release);
    UFRPCGraphicsSettings loaded;
    loaded.targetResolution = g_ufrPCSettings.targetResolution;
    loaded.metalfxMode = g_ufrPCSettings.metalfxMode;
    loaded.actorLOD0 = g_ufrPCSettings.actorLOD0;
    loaded.pcSceneFeatures = g_ufrPCSettings.pcSceneFeatures;
    if (ufr_pc_settings_preference_load(ufr_pc_settings_preference_path(false), loaded)) {
        g_ufrPCSettings = loaded;
        ufr_pc_settings_sync_atomics(g_ufrPCSettings);
        ULog("[PC-settings] persisted preference loaded res=%s metalfx=%s scale=%d fps=%d lod=%s sceneFeatures=%d",
             g_ufrPCSettings.targetResolution.c_str(),
             g_ufrPCSettings.metalfxMode.c_str(), g_ufrPCSettings.renderScalePercent,
             g_ufrPCSettings.frameRate, g_ufrPCSettings.sceneLOD.c_str(),
             g_ufrPCSettings.pcSceneFeatures);
    }
}

static bool ufr_pc_settings_apply_hub_items(const UFRPCGraphicsSettings& s)
{
    bool hubReady = false;
    bool anyWritten = false;

    // Probe Hub readiness once; if not ready yet, retry on next tick.
    auto probeHubReady = [&]() -> bool {
        auto& api = ufr_pc_il2cpp();
        if (!api.ready) return false;
        const char* assembly = "?";
        Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                       "HGRenderPipelineSettingHub", &assembly);
        if (!hubClass) return false;
        bool ok = false;
        Il2CppObject* hub = ufr_pc_invoke_static(hubClass, "get_instance", {}, ok);
        if (!ok || !hub) return false;
        Il2CppObject* impl = ufr_pc_field_obj(hub, "m_impl");
        return ufr_pc_field_obj(impl, "m_registeredParameters") != nullptr;
    };
    hubReady = probeHubReady();
    if (!hubReady) {
        g_ufrPCShadowGate = @"waiting-hub";
        g_ufrPCVegetationGate = @"waiting-hub";
        g_ufrPCSharpenGate = @"waiting-hub";
        g_ufrPCTerrainGate = @"waiting-hub";
        g_ufrPCArtTagsGate = @"waiting-hub";
        return false;
    }

    // CSM writes go through the build-gated lighting path. The Hub request
    // still controls character shadows and resets overrides on Default.
    if (s.shadowResolution == 0) {
        if (g_ufrPCShadowTouched || g_csmTileOverrideTouched || g_csmFadeOverrideTouched) {
            auto reset = [&](const char* key, bool& touched) {
                if (!touched) return true;
                if (!ufr_pc_hub_override_param("ShadowMap", key, nullptr, true, false)) return false;
                anyWritten = true;
                touched = false;
                return true;
            };
            const bool csm = reset("CSMTileResolution", g_csmTileOverrideTouched);
            const bool fade = reset("CSMFadeInnerDistance", g_csmFadeOverrideTouched);
            const bool character = reset("CharacterShadowMapResolution", g_ufrPCShadowTouched);
            g_ufrPCShadowGate = csm && fade && character ? @"restored" : @"param-unavailable";
        } else {
            g_ufrPCShadowGate = @"default";
        }
    } else {
        char cbuf[16];
        std::snprintf(cbuf, sizeof(cbuf), "%d", std::min(s.shadowResolution, 2048));
        if (ufr_pc_hub_override_param("ShadowMap", "CharacterShadowMapResolution", cbuf, false, false)) {
            anyWritten = true;
            g_ufrPCShadowTouched = true;
        }
        g_ufrPCShadowGate = @"waiting-pipeline-readback";
    }

    // Vegetation density (GrassGlobalSparsity|Grass)
    if (s.vegetationDensity < 0) {
        if (g_ufrPCVegetationTouched) {
            bool ok = ufr_pc_hub_override_param("Grass", "GrassGlobalSparsity", nullptr, true, false);
            if (ok) anyWritten = true;
            g_ufrPCVegetationGate = ok ? @"restored" : @"param-unavailable";
            g_ufrPCVegetationTouched = false;
        } else {
            g_ufrPCVegetationGate = @"default";
        }
    } else {
        char buf[16]; std::snprintf(buf, sizeof(buf), "%.2f", double(s.vegetationDensity) / 100.0);
        bool ok = ufr_pc_hub_override_param("Grass", "GrassGlobalSparsity", buf, false, false);
        if (ok) { anyWritten = true; g_ufrPCVegetationTouched = true; }
        g_ufrPCVegetationGate = ok ? @"applied" : @"param-unavailable";
    }

    // Sharpen mode (TAAU 1K/2K/4K + PostProcess SharpenEnabled)
    const bool orig = (s.sharpen == "original");
    const bool offAll = (s.sharpen == "off");
    if (orig && !g_ufrPCSharpenTouched) {
        g_ufrPCSharpenGate = @"default";
    } else {
        bool anySh = false;
        for (const char* key : {"1KSharpenStrength", "2KSharpenStrength", "4KSharpenStrength"})
            if (ufr_pc_hub_override_param("TAAU", key, orig ? nullptr : "0", orig, false)) anySh = true;
        if (ufr_pc_hub_override_param("PostProcess", "SharpenEnabled", offAll ? "0" : nullptr, !offAll, false))
            anySh = true;
        if (anySh) { anyWritten = true; g_ufrPCSharpenTouched = !orig; }
        g_ufrPCSharpenGate = anySh ? (orig ? @"restored" : @"applied") : @"param-unavailable";
    }

    // Official PC DesktopSettings.ini TerrainLODFactor=1200 (vs iOS 2500) &
    // ShadowMap.ASMScreenSizeMin=0.01 (vs iOS 0.02); reset cleanly on "restore".
    const bool pcTerrain = (s.sceneLOD != "restore");
    if (!pcTerrain) {
        if (g_ufrPCTerrainTouched) {
            bool t1 = ufr_pc_hub_override_param("Terrain", "TerrainLODFactor", nullptr, true, false);
            bool t2 = ufr_pc_hub_override_param("ShadowMap", "ASMScreenSizeMin", nullptr, true, false);
            if (t1 || t2) anyWritten = true;
            g_ufrPCTerrainGate = (t1 || t2) ? @"restored" : @"param-unavailable";
            g_ufrPCTerrainTouched = false;
        } else {
            g_ufrPCTerrainGate = @"default";
        }
    } else {
        bool t1 = ufr_pc_hub_override_param("Terrain", "TerrainLODFactor", "1200", false, false);
        bool t2 = ufr_pc_hub_override_param("ShadowMap", "ASMScreenSizeMin", "0.01", false, false);
        if (t1 || t2) { anyWritten = true; g_ufrPCTerrainTouched = true; }
        g_ufrPCTerrainGate = (t1 && t2) ? @"applied" : (t1 || t2 ? @"partial" : @"param-unavailable");
    }

    // Official PC DesktopSettings.ini [ArtTags@3000+] LODBias.* = 1.0 (vs iOS @4000 1.25)
    // and LODStreamingOffset.All = 0; reset cleanly on "restore".
    static const char* const kArtTagKeys[] = {
        "LODBias.All", "LODBias.Untagged", "LODBias.InteractiveProp", "LODBias.InteractiveModule",
        "LODBias.InteractiveTree", "LODBias.InteractiveGreenary",
        "LODBias.Grass", "LODBias.Bush", "LODBias.Tree", "LODBias.Vine"
    };
    if (!pcTerrain) {
        if (g_ufrPCArtTagsTouched) {
            bool anyArt = false;
            for (const char* k : kArtTagKeys)
                if (ufr_pc_hub_override_param("ArtTags", k, nullptr, true, false)) anyArt = true;
            if (ufr_pc_hub_override_param("LODStreaming", "LODStreamingOffset.All", nullptr, true, false))
                anyArt = true;
            if (anyArt) anyWritten = true;
            g_ufrPCArtTagsGate = anyArt ? @"restored" : @"param-unavailable";
            g_ufrPCArtTagsTouched = false;
        } else {
            g_ufrPCArtTagsGate = @"default";
        }
    } else {
        bool anyArt = false;
        for (const char* k : kArtTagKeys)
            if (ufr_pc_hub_override_param("ArtTags", k, "1.0", false, false)) anyArt = true;
        if (ufr_pc_hub_override_param("LODStreaming", "LODStreamingOffset.All", "0", false, false))
            anyArt = true;
        if (anyArt) { anyWritten = true; g_ufrPCArtTagsTouched = true; }
        g_ufrPCArtTagsGate = anyArt ? @"applied" : @"param-unavailable";
    }

    if (anyWritten) (void)ufr_pc_hub_refresh_dirty();
    ufr_distance_apply_pc_scene_lod(ufr_pc_scene_lod_tier(s.sceneLOD), true);
    return true;
}

static bool ufr_pc_settings_is_on(const char* settingId)
{
    ufr_pc_settings_load_if_needed();
    if (!settingId) return false;
    if (!std::strcmp(settingId, "ufr_pc_target_resolution")) return g_ufrPCSettings.targetResolution != "native";
    if (!std::strcmp(settingId, "ufr_pc_metalfx_mode") || !std::strcmp(settingId, "ufr_metalfx_spatial"))
        return g_ufrPCSettings.metalfxMode != "off";
    if (!std::strcmp(settingId, "ufr_pc_render_scale")) return g_ufrPCSettings.renderScalePercent < 100;
    if (!std::strcmp(settingId, "ufr_frame_generation")) return g_ufrPCSettings.frameGen;
    if (!std::strcmp(settingId, "ufr_pc_ray_tracing")) return g_ufrPCSettings.rayTracing;
    if (!std::strcmp(settingId, "ufr_pc_frame_rate")) return g_ufrPCSettings.frameRate >= 60;
    if (!std::strcmp(settingId, "ufr_pc_background_limit")) return g_ufrPCSettings.backgroundLimit;
    if (!std::strcmp(settingId, "ufr_pc_scene_lod")) return g_ufrPCSettings.sceneLOD != "restore";
    if (!std::strcmp(settingId, "ufr_pc_actor_lod0")) return g_ufrPCSettings.actorLOD0 != 0;
    if (!std::strcmp(settingId, "ufr_pc_scene_features")) return g_ufrPCSettings.pcSceneFeatures != 0;
    if (!std::strcmp(settingId, "ufr_pc_shadow_resolution")) return g_ufrPCSettings.shadowResolution > 0;
    if (!std::strcmp(settingId, "ufr_pc_self_shadow")) return g_ufrPCSettings.selfShadow;
    if (!std::strcmp(settingId, "ufr_pc_gtao")) return g_ufrPCSettings.gtao;
    if (!std::strcmp(settingId, "ufr_pc_contact_shadow")) return g_ufrPCSettings.contactShadow;
    if (!std::strcmp(settingId, "ufr_pc_vegetation_density")) return g_ufrPCSettings.vegetationDensity >= 0;
    if (!std::strcmp(settingId, "ufr_pc_sharpen")) return g_ufrPCSettings.sharpen != "original";
    if (!std::strcmp(settingId, "ufr_pc_keyboard_bindings")) return g_ufrPCSettings.keyboardBindings;
    if (!std::strcmp(settingId, "ufr_pc_native_settings")) return g_ufrPCSettings.pcNativeSettings;
    return false;
}

// Read once per adapter sync on the existing main-thread, GC-gated path. Keep
// interface language independent of preferences and the game's audio language.
static UFRPCLanguage g_ufrPCLanguage = UFRPCLanguage::CN;

static UFRPCLanguage ufr_pc_settings_sync_language()
{
    static const MethodInfo* getter = nullptr;
    static bool failureLogged = false;
    if (!getter) {
        const char* assembly = nullptr;
        Il2CppClass* cls = ufr_find_loaded_class("Beyond.I18n", "I18nUtils", &assembly);
        const MethodInfo* candidate = ufr_gamepad_method(cls, "get_curEnvLang", 17, {}, true);
        if (candidate && ufr_precision_type_named(f_method_get_return_type(candidate), "Beyond.GEnums.EnvLang"))
            getter = candidate;
    }
    Il2CppObject* boxed = ufr_gamepad_invoke(getter, nullptr);
    const auto* raw = boxed && f_object_unbox
        ? static_cast<const int32_t*>(f_object_unbox(boxed)) : nullptr;
    const auto language = raw ? ufr_pc_l10n_language(*raw) : std::nullopt;
    if (language) {
        g_ufrPCLanguage = *language;
        failureLogged = false;
    } else if (!failureLogged) {
        failureLogged = true;
        if (raw) ULog("[PC-settings] unexpected EnvLang value %d; retaining interface language", *raw);
        else ULog("[PC-settings] I18nUtils.get_curEnvLang unavailable; retaining interface language");
    }
    return g_ufrPCLanguage;
}

static NSString* ufr_pc_settings_label_for(const char* settingId, bool forDropdown = false)
{
    ufr_pc_settings_load_if_needed();
    int32_t w = 0, h = 0;
    int32_t panelW = 0, panelH = 0;
    if (settingId && !std::strcmp(settingId, "ufr_pc_target_resolution")) {
        ufr_pc_native_display_size(w, h);
        if (!forDropdown && g_ufrPCSettings.targetResolution == "panel")
            ufr_precision_panel_size(panelW, panelH);
    } else {
        ufr_pc_active_target_size(w, h);
    }
    if (forDropdown)
        return ufr_pc_format_dropdown_title(settingId, g_ufrPCSettings, w, h,
                                            ufr_pc_rt_boot_config_enabled(), g_ufrPCLanguage);
    return ufr_pc_format_setting_label(
        settingId, g_ufrPCSettings, w, h, ufr_pc_rt_boot_config_enabled(), panelW, panelH, g_ufrPCLanguage);
}

static NSArray<NSString*>* ufr_pc_settings_options_for(const char* settingId)
{
    ufr_pc_settings_load_if_needed();
    int32_t w = 0, h = 0;
    if (settingId && !std::strcmp(settingId, "ufr_pc_target_resolution")) {
        ufr_pc_native_display_size(w, h);
        int32_t panelW = 0, panelH = 0;
        ufr_precision_panel_size(panelW, panelH);
        return ufr_pc_settings_option_labels(settingId, w, h, panelW, panelH, false, g_ufrPCLanguage);
    }
    ufr_pc_active_target_size(w, h);
    return ufr_pc_settings_option_labels(settingId, w, h, 0, 0, g_ufrPCSettings.metalfxMode == "off",
                                         g_ufrPCLanguage);
}

static int ufr_pc_settings_current_index(const char* settingId)
{
    ufr_pc_settings_load_if_needed();
    return ufr_pc_settings_selected_index(g_ufrPCSettings, settingId);
}

static bool ufr_pc_settings_select_index(const char* settingId, int index)
{
    ufr_pc_settings_load_if_needed();
    if (!settingId || ufr_runtime_stopping()) return false;
    UFRPCGraphicsSettings next = g_ufrPCSettings;
    if (!ufr_pc_settings_apply_index(next, settingId, index)) return false;
    NSString* path = ufr_pc_settings_preference_path(true);
    if (!path || !ufr_pc_settings_preference_save(path, next)) {
        ULog("[PC-settings] select save failed id=%s index=%d path=%s; previous settings retained",
             settingId, index, path.UTF8String ?: "unavailable");
        return false;
    }
    g_ufrPCSettings = next;
    ufr_pc_settings_sync_atomics(g_ufrPCSettings);
    g_ufrPCSettingsGen.fetch_add(1, std::memory_order_acq_rel);
    ULog("[PC-settings] selected id=%s index=%d metalfx=%s scale=%d fps=%d lod=%s sceneFeatures=%d shadow=%d veg=%d sharpen=%s",
         settingId, index, next.metalfxMode.c_str(), next.renderScalePercent, next.frameRate,
         next.sceneLOD.c_str(), next.pcSceneFeatures, next.shadowResolution,
         next.vegetationDensity, next.sharpen.c_str());
    return true;
}

static bool ufr_pc_settings_mutate(const char* settingId, bool toggleValue, bool cycle)
{
    ufr_pc_settings_load_if_needed();
    if (!settingId || ufr_runtime_stopping()) return false;
    if (!std::strcmp(settingId, "ufr_pc_actor_lod0"))
        return cycle && ufr_pc_settings_select_index(settingId, (g_ufrPCSettings.actorLOD0 + 1) % 3);
    UFRPCGraphicsSettings next = g_ufrPCSettings;
    if (!std::strcmp(settingId, "ufr_pc_target_resolution")) {
        next.targetResolution = ufr_pc_cycle_target_resolution(next.targetResolution);
    } else if (!std::strcmp(settingId, "ufr_pc_metalfx_mode") || !std::strcmp(settingId, "ufr_metalfx_spatial")) {
        next.metalfxMode = cycle ? ufr_pc_cycle_metalfx_mode(next.metalfxMode)
                                 : (toggleValue ? "spatial" : "off");
    } else if (!std::strcmp(settingId, "ufr_pc_render_scale")) {
        next.renderScalePercent = ufr_pc_cycle_render_scale(next.renderScalePercent);
    } else if (!std::strcmp(settingId, "ufr_frame_generation")) {
        next.frameGen = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_ray_tracing")) {
        next.rayTracing = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_frame_rate")) {
        next.frameRate = ufr_pc_cycle_frame_rate(next.frameRate);
    } else if (!std::strcmp(settingId, "ufr_pc_background_limit")) {
        next.backgroundLimit = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_scene_lod")) {
        next.sceneLOD = ufr_pc_cycle_scene_lod(next.sceneLOD);
    } else if (!std::strcmp(settingId, "ufr_pc_scene_features")) {
        next.pcSceneFeatures = (next.pcSceneFeatures + 1) % 3;
    } else if (!std::strcmp(settingId, "ufr_pc_shadow_resolution")) {
        next.shadowResolution = ufr_pc_cycle_shadow_resolution(next.shadowResolution);
    } else if (!std::strcmp(settingId, "ufr_pc_self_shadow")) {
        next.selfShadow = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_gtao")) {
        next.gtao = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_contact_shadow")) {
        next.contactShadow = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_vegetation_density")) {
        next.vegetationDensity = ufr_pc_cycle_vegetation_density(next.vegetationDensity);
    } else if (!std::strcmp(settingId, "ufr_pc_sharpen")) {
        next.sharpen = ufr_pc_cycle_sharpen(next.sharpen);
    } else if (!std::strcmp(settingId, "ufr_pc_keyboard_bindings")) {
        next.keyboardBindings = toggleValue;
    } else if (!std::strcmp(settingId, "ufr_pc_native_settings")) {
        next.pcNativeSettings = toggleValue;
    } else {
        return false;
    }

    NSString* path = ufr_pc_settings_preference_path(true);
    if (!ufr_pc_settings_preference_save(path, next)) {
        ULog("[PC-settings] save failed id=%s path=%s; previous settings retained",
             settingId, path.UTF8String ?: "unavailable");
        return false;
    }
    g_ufrPCSettings = next;
    ufr_pc_settings_sync_atomics(g_ufrPCSettings);
    g_ufrPCSettingsGen.fetch_add(1, std::memory_order_acq_rel);
    ULog("[PC-settings] updated id=%s metalfx=%s scale=%d fps=%d lod=%s sceneFeatures=%d shadow=%d veg=%d sharpen=%s",
         settingId, next.metalfxMode.c_str(), next.renderScalePercent, next.frameRate,
         next.sceneLOD.c_str(), next.pcSceneFeatures, next.shadowResolution,
         next.vegetationDensity, next.sharpen.c_str());
    return true;
}

static void ufr_pc_settings_write_status(void)
{
    int32_t w = 0, h = 0, nativeW = 0, nativeH = 0, targetW = 0, targetH = 0;
    ufr_pc_current_screen_size(w, h);
    ufr_pc_native_display_size(nativeW, nativeH);
    ufr_pc_active_target_size(targetW, targetH);
    const int shadowRequested = g_ufrPCSettings.shadowResolution;
    const double shadowNow = since_start();
    const bool shadowBuildSupported = ufr_csm_build_supported();
    NSString* shadowGate = shadowRequested && g_ufrPCHubDoneGen == g_ufrPCSettingsGen.load(std::memory_order_acquire)
        ? @(ufr_csm_settings_gate(shadowRequested, shadowBuildSupported, g_csmTileObservation,
                                 g_characterShadowObservation, shadowNow))
        : g_ufrPCShadowGate;
    NSDictionary* status = @{
        @"schema": @"ufr-pc-settings-status-v1",
        @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"screenWidth": @(w),
        @"screenHeight": @(h),
        @"displayNativeWidth": @(nativeW),
        @"displayNativeHeight": @(nativeH),
        @"targetWidth": @(targetW),
        @"targetHeight": @(targetH),
        @"macOSWindowReady": @(ufr_pc_macos_main_window() != nil),
        @"macOSFullScreen": @(ufr_pc_macos_is_fullscreen()),
        @"rtBootConfigEnabled": @(ufr_pc_rt_boot_config_enabled()),
        @"rtBootArgInjected": @(ufr_rt_boot_arg_injected()),
        @"settings": @{
            @"targetResolution": [NSString stringWithUTF8String:g_ufrPCSettings.targetResolution.c_str()],
            @"metalfxMode": [NSString stringWithUTF8String:g_ufrPCSettings.metalfxMode.c_str()],
            @"renderScalePercent": @(g_ufrPCSettings.renderScalePercent),
            @"frameGen": @(g_ufrPCSettings.frameGen),
            @"rayTracing": @(g_ufrPCSettings.rayTracing),
            @"frameRate": @(g_ufrPCSettings.frameRate),
            @"backgroundLimit": @(g_ufrPCSettings.backgroundLimit),
            @"sceneLOD": [NSString stringWithUTF8String:g_ufrPCSettings.sceneLOD.c_str()],
            @"actorLOD0": @(g_ufrPCSettings.actorLOD0),
            @"pcSceneFeatures": @(g_ufrPCSettings.pcSceneFeatures),
            @"shadowResolution": @(g_ufrPCSettings.shadowResolution),
            @"selfShadow": @(g_ufrPCSettings.selfShadow),
            @"gtao": @(g_ufrPCSettings.gtao),
            @"contactShadow": @(g_ufrPCSettings.contactShadow),
            @"vegetationDensity": @(g_ufrPCSettings.vegetationDensity),
            @"sharpen": [NSString stringWithUTF8String:g_ufrPCSettings.sharpen.c_str()],
            @"keyboardBindings": @(g_ufrPCSettings.keyboardBindings),
            @"pcNativeSettings": @(g_ufrPCSettings.pcNativeSettings)
        },
        @"pcSceneFeaturesGate": ufr_pc_scene_features_status_gate() ?: @"unknown",
        @"gates": @{
            @"nativePCSettings": g_ufrPCNativeGate ?: @"unknown",
            @"keyboardBindings": g_ufrPCKeyboardGate ?: @"unknown",
            @"selfShadow": g_ufrPCSelfShadowGate ?: @"unknown",
            @"shadowResolution": shadowGate ?: @"unknown",
            @"vegetationDensity": g_ufrPCVegetationGate ?: @"unknown",
            @"sharpen": g_ufrPCSharpenGate ?: @"unknown",
            @"terrainLOD": g_ufrPCTerrainGate ?: @"unknown",
            @"artTags": g_ufrPCArtTagsGate ?: @"unknown",
            @"entityVisibility": g_ufrPCEntityVisGate ?: @"unknown",
            @"pcSceneFeatures": ufr_pc_scene_features_status_gate() ?: @"unknown"
        },
        @"shadowReadback": @{
            @"buildSupported": @(shadowBuildSupported),
            @"csmTile": ufr_csm_tile_fresh(g_csmTileObservation, shadowNow)
                ? (id)@(g_csmTileObservation.tile) : NSNull.null,
            @"characterMap": ufr_csm_tile_fresh(g_characterShadowObservation, shadowNow)
                ? (id)@(g_characterShadowObservation.tile) : NSNull.null,
            @"csmInnerFade": ufr_csm_tile_fresh(g_csmTileObservation, shadowNow) && std::isfinite(g_csmInnerFadeReadback)
                ? (id)@(g_csmInnerFadeReadback) : NSNull.null
        },
        @"entityVisibility": @{
            @"gate": g_ufrPCEntityVisGate ?: @"unknown",
            @"reapplies": @(g_ufrPCEntityVisReapplies),
            @"npcPcLodActive": @(g_ufrPCNPCLodHashActive.load(std::memory_order_acquire)),
            @"npcLodOffsetHooked": @NO,
            @"npcRestoreLodHooked": @NO,
            @"npcHashHooked": @(g_ufrPCNPCHashHooked),
            @"npcLodOffsetHits": @0,
            @"npcHashHits": @(g_ufrPCNPCHashHits.load(std::memory_order_relaxed)),
            @"entityBaseCaptured": @(g_ufrPCEntityVis.entityBaseCaptured),
            @"baseEnemyRadius": @(g_ufrPCEntityVis.baseEnemyRadius),
            @"baseInteractiveRadius": @(g_ufrPCEntityVis.baseInteractiveRadius),
            @"baseNpcRadius": @(g_ufrPCEntityVis.baseNpcRadius),
            @"baseAtmoRadius": @(g_ufrPCEntityVis.baseAtmoRadius),
            @"appliedEnemyRadius": @(g_ufrPCEntityVis.appliedEnemyRadius),
            @"appliedInteractiveRadius": @(g_ufrPCEntityVis.appliedInteractiveRadius),
            @"appliedNpcRadius": @(g_ufrPCEntityVis.appliedNpcRadius),
            @"appliedAtmoRadius": @(g_ufrPCEntityVis.appliedAtmoRadius),
            @"crowdBaseCaptured": @(g_ufrPCEntityVis.crowdBaseCaptured),
            @"baseVisibleDist": @[@(g_ufrPCEntityVis.baseVisibleDist.x), @(g_ufrPCEntityVis.baseVisibleDist.y)],
            @"baseAtmoDist": @[@(g_ufrPCEntityVis.baseAtmoDist.x), @(g_ufrPCEntityVis.baseAtmoDist.y)],
            @"baseMaxNPC": @(g_ufrPCEntityVis.baseMaxNPC),
            @"baseShadowLODIdx": @(g_ufrPCEntityVis.baseShadowLODIdx),
            @"appliedVisibleDist": @[@(g_ufrPCEntityVis.appliedVisibleDist.x), @(g_ufrPCEntityVis.appliedVisibleDist.y)],
            @"appliedAtmoDist": @[@(g_ufrPCEntityVis.appliedAtmoDist.x), @(g_ufrPCEntityVis.appliedAtmoDist.y)],
            @"appliedMaxNPC": @(g_ufrPCEntityVis.appliedMaxNPC),
            @"appliedShadowLODIdx": @(g_ufrPCEntityVis.appliedShadowLODIdx)
        },
        @"sceneLOD": ufr_scene_lod_status(),
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (data) [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-settings.status.json"]
                       options:NSDataWritingAtomic error:nullptr];
}

static bool ufr_pc_gate_is_transient(NSString* gate)
{
    if (!gate) return true;
    return [gate isEqualToString:@"not-initialized"] ||
           [gate isEqualToString:@"il2cpp-unavailable"] ||
           [gate isEqualToString:@"gamesetting-class-missing"] ||
           [gate isEqualToString:@"early-rules-unavailable"] ||
           [gate isEqualToString:@"rules-unavailable"] ||
           [gate isEqualToString:@"restore-rules-unavailable"] ||
           [gate isEqualToString:@"tables-class-missing"] ||
           [gate isEqualToString:@"tab-table-missing"] ||
           [gate isEqualToString:@"key-hint-tab-waiting"] ||
           [gate isEqualToString:@"boot-not-ready"] ||
           [gate isEqualToString:@"waiting-hub"] ||
           [gate isEqualToString:@"entity-classes-missing"] ||
           [gate isEqualToString:@"entity-waiting-scene"] ||
           [gate isEqualToString:@"partial"];
}

static void ufr_pc_settings_tick(void)
{
    if (ufr_runtime_stopping() || cfg_observe() || ![NSThread isMainThread]) return;
    ufr_pc_settings_load_if_needed();
    const uint64_t curGen = g_ufrPCSettingsGen.load(std::memory_order_acquire);
    if (g_ufrPCNativeDoneGen != curGen) {
        if (ufr_pc_apply_native_setting_rules(g_ufrPCSettings.pcNativeSettings) ||
            !ufr_pc_gate_is_transient(g_ufrPCNativeGate)) {
            g_ufrPCNativeDoneGen = curGen;
            ULog("[PC-settings] native rules gate=%s", g_ufrPCNativeGate.UTF8String ?: "?");
        }
    }
    if (g_ufrPCKeyboardDoneGen != curGen) {
        if (ufr_pc_apply_keyboard_tab(g_ufrPCSettings.keyboardBindings) ||
            !ufr_pc_gate_is_transient(g_ufrPCKeyboardGate)) {
            g_ufrPCKeyboardDoneGen = curGen;
            ULog("[PC-settings] keyboard tab gate=%s", g_ufrPCKeyboardGate.UTF8String ?: "?");
        }
    }
    if (g_ufrPCSelfShadowDoneGen != curGen) {
        if (ufr_pc_apply_self_shadow(g_ufrPCSettings.selfShadow) ||
            !ufr_pc_gate_is_transient(g_ufrPCSelfShadowGate)) {
            g_ufrPCSelfShadowDoneGen = curGen;
            ULog("[PC-settings] self-shadow gate=%s", g_ufrPCSelfShadowGate.UTF8String ?: "?");
        }
    }
    if (g_ufrPCHubDoneGen != curGen) {
        if (ufr_pc_settings_apply_hub_items(g_ufrPCSettings)) {
            g_ufrPCHubDoneGen = curGen;
            ULog("[PC-settings] hub items shadow=%s veg=%s sharpen=%s",
                 g_ufrPCShadowGate.UTF8String ?: "?",
                 g_ufrPCVegetationGate.UTF8String ?: "?",
                 g_ufrPCSharpenGate.UTF8String ?: "?");
        }
    }
    const double now = since_start();
    if (g_ufrPCEntityVisDoneGen != curGen) {
        if (ufr_pc_apply_entity_visibility(g_ufrPCSettings.sceneLOD, false) ||
            !ufr_pc_gate_is_transient(g_ufrPCEntityVisGate)) {
            g_ufrPCEntityVisDoneGen = curGen;
            g_ufrPCEntityVisLastCheck = now;
        }
    } else if (now - g_ufrPCEntityVisLastCheck >= 4.0) {
        g_ufrPCEntityVisLastCheck = now;
        (void)ufr_pc_apply_entity_visibility(g_ufrPCSettings.sceneLOD, true);
    }
    if (now - g_ufrPCStatusLastWrite >= 4.0) {
        g_ufrPCStatusLastWrite = now;
        ufr_pc_settings_write_status();
    }
}

#endif
