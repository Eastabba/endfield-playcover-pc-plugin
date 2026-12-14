// Main-thread application of MetalFX and frame-generation settings.
#pragma once
#include "UFRFXPreference.hpp"
#include "UFRFrameGenPreference.hpp"
#include "UFRFXSettingsLua.hpp"

// All state and Lua/managed calls below belong to the existing main-thread
// periodic callback. A UI event records a preference; that callback performs
// the rendering transition outside the game's Toggle listener.
static bool g_fxChoiceLoaded = false, g_fxChoiceKnown = false, g_fxChoice = false;
static bool g_fxChoicePending = false;
static unsigned g_fxChoiceSequence = 0;
static NSString* g_fxChoiceError = nil;
static NSString* g_fxUIState = @"not-initialized";
static NSString* g_fxUIDiag = nil;
static void* g_fxUILuaState = nullptr;
static void* g_fxLuaManagerObject = nullptr;
static void* g_fxLuaEnvObject = nullptr;
static uint32_t g_fxLuaManagerPin = 0, g_fxLuaEnvPin = 0;
static Il2CppClass* g_fxLuaManagerClass = nullptr;
static Il2CppClass* g_fxLuaEnvClass = nullptr;
static const MethodInfo* g_fxLuaManagerGetInstance = nullptr;
static const MethodInfo* g_fxLuaManagerGetEnv = nullptr;
static const MethodInfo* g_fxLuaEnvGetL = nullptr;
static const MethodInfo* g_fxLuaGCingMethod = nullptr;
static bool g_fxLuaGCingStatic = false;
static bool g_fxLuaGCGuardReady = false;
static bool g_fxLuaGCGuardUnavailable = false;
static bool g_fxLuaGCUnavailableLogged = false;
static std::atomic<uint64_t> g_fxUILuaGCSkips{0};
static std::atomic<uint64_t> g_fxUILuaFrameRuns{0};
static std::atomic<uint64_t> g_fxUILuaFrameGCSkips{0};
static double g_fxUILastFrameTick = -100.0;
static bool g_fgChoiceLoaded = false, g_fgChoiceKnown = false, g_fgChoice = false;
static bool g_fgChoicePending = false;
static NSString* g_fgChoiceError = nil;

using UFRFXLuaFunction = int(*)(void*);
static int (*f_fxLuaGetTop)(void*) = nullptr;
static void (*f_fxLuaSetTop)(void*, int) = nullptr;
static int (*f_fxLuaLoad)(void*, UFRLuaReader, void*, const char*, const char*) = nullptr;
static int (*f_fxLuaPCall)(void*, int, int, int, intptr_t, void*) = nullptr;
static int (*f_fxLuaGetGlobal)(void*, const char*) = nullptr;
static void (*f_fxLuaSetGlobal)(void*, const char*) = nullptr;
static void (*f_fxLuaPushClosure)(void*, UFRFXLuaFunction, int) = nullptr;
static void (*f_fxLuaPushBoolean)(void*, int) = nullptr;
static void (*f_fxLuaPushInteger)(void*, long long) = nullptr;
static const char* (*f_fxLuaPushString)(void*, const char*) = nullptr;
static void (*f_fxLuaCreateTable)(void*, int, int) = nullptr;
static void (*f_fxLuaRawSetI)(void*, int, long long) = nullptr;
static int (*f_fxLuaToBoolean)(void*, int) = nullptr;
static long long (*f_fxLuaToIntegerX)(void*, int, int*) = nullptr;
static int (*f_fxLuaType)(void*, int) = nullptr;
static const char* (*f_fxLuaToString)(void*, int, size_t*) = nullptr;

static NSString* ufr_fx_settings_preference_path(bool create)
{
    NSString* root = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    if (!root) return nil;
    NSString* parent = [root stringByAppendingPathComponent:@"UnityFPSResolutionUnlocker"];
    NSError* error = nil;
    if (create && ![[NSFileManager defaultManager] createDirectoryAtPath:parent withIntermediateDirectories:YES
                                                            attributes:@{NSFilePosixPermissions: @0700} error:&error]) {
        ULog("[FX-settings] preference directory creation failed path=%s error=%s", parent.UTF8String, error.description.UTF8String);
        return nil;
    }
    return [[parent stringByResolvingSymlinksInPath] stringByAppendingPathComponent:@"fx-settings.json"];
}

static bool ufr_fx_settings_desired(void)
{
    return g_fxChoiceKnown ? g_fxChoice : ufr_precision_cpp_research_active();
}

static NSString* ufr_fg_settings_preference_path(bool create)
{
    NSString* root = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
    if (!root) return nil;
    NSString* parent = [root stringByAppendingPathComponent:@"UnityFPSResolutionUnlocker"];
    NSError* error = nil;
    if (create && ![[NSFileManager defaultManager] createDirectoryAtPath:parent withIntermediateDirectories:YES
                                                            attributes:@{NSFilePosixPermissions: @0700} error:&error]) {
        ULog("[FG-settings] preference directory creation failed path=%s error=%s", parent.UTF8String, error.description.UTF8String);
        return nil;
    }
    return [[parent stringByResolvingSymlinksInPath] stringByAppendingPathComponent:@"frame-generation.json"];
}

static bool ufr_fg_settings_desired(void)
{
    if (g_fgChoicePending) return g_fgChoice;
    const int runtime = ufr_fg_runtime_mode_override();
    if (runtime >= 0) return runtime != 0;
    return g_fgChoiceKnown ? g_fgChoice : cfg_fg() != 0;
}

static int ufr_fx_settings_lua_get(void* state)
{
    f_fxLuaPushBoolean(state, ufr_fx_settings_desired());
    return 1;
}

static int ufr_fx_settings_lua_set(void* state)
{
    bool saved = false;
    if (!ufr_runtime_stopping() && [NSThread isMainThread] && f_fxLuaType(state, 1) == 1) {
        bool enabled = f_fxLuaToBoolean(state, 1) != 0;
        NSString* path = ufr_fx_settings_preference_path(true);
        saved = ufr_fx_preference_save(path, enabled);
        if (saved) {
            g_fxChoiceKnown = true;
            g_fxChoice = enabled;
            g_fxChoicePending = true;
            g_fxChoiceError = nil;
            (void)ufr_pc_settings_mutate("ufr_metalfx_spatial", enabled, false);
            g_precisionLastApply = -1000.0;
            ULog("[FX-settings] user choice=%s saved; controller transition pending", enabled ? "ON" : "OFF");
        } else {
            g_fxChoiceError = @"preference-save-failed";
            ULog("[FX-settings] preference write failed path=%s errno=%d; previous choice and rendering retained", path.UTF8String, errno);
        }
    }
    f_fxLuaPushBoolean(state, saved);
    return 1;
}

static int ufr_fg_settings_lua_get(void* state)
{
    f_fxLuaPushBoolean(state, ufr_fg_settings_desired());
    return 1;
}

static void ufr_fg_settings_apply_saved_choice(bool enabled)
{
    g_fgChoiceKnown = true;
    g_fgChoice = enabled;
    g_fgChoicePending = !ufr_fg_runtime_set_mode(enabled ? 1 : 0);
    g_fgChoiceError = g_fgChoicePending ? @"runtime-override-rejected" : nil;
    ULog("[FG-settings] saved choice=%s runtimeOverrideAccepted=%d", enabled ? "ON" : "OFF", !g_fgChoicePending);
}

static bool ufr_fg_settings_save_choice(NSString* path, bool enabled)
{
    if (!ufr_fg_preference_save(path, enabled)) {
        g_fgChoiceError = @"preference-save-failed";
        ULog("[FG-settings] preference write failed path=%s", path.UTF8String ?: "unavailable");
        return false;
    }
    ufr_fg_settings_apply_saved_choice(enabled);
    return true;
}

static int ufr_fg_settings_lua_set(void* state)
{
    bool saved = false;
    if (!ufr_runtime_stopping() && [NSThread isMainThread] && f_fxLuaType(state, 1) == 1) {
        bool enabled = f_fxLuaToBoolean(state, 1) != 0;
        NSString* path = ufr_fg_settings_preference_path(true);
        saved = ufr_fg_settings_save_choice(path, enabled);
        if (saved) (void)ufr_pc_settings_mutate("ufr_frame_generation", enabled, false);
    }
    f_fxLuaPushBoolean(state, saved);
    return 1;
}

static int ufr_pc_settings_lua_get(void* state)
{
    bool value = false;
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        if (ident && len > 0 && len < 128) value = ufr_pc_settings_is_on(ident);
    }
    f_fxLuaPushBoolean(state, value);
    return 1;
}

static int ufr_pc_settings_lua_set(void* state)
{
    bool saved = false;
    if (!ufr_runtime_stopping() && [NSThread isMainThread] &&
        f_fxLuaType(state, 1) == 4 && f_fxLuaType(state, 2) == 1) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        const bool toggleVal = f_fxLuaToBoolean(state, 2) != 0;
        const bool cycle = f_fxLuaType(state, 3) == 1 && f_fxLuaToBoolean(state, 3) != 0;
        if (ident && len > 0 && len < 128) {
            saved = ufr_pc_settings_mutate(ident, toggleVal, cycle);
            if (saved && !std::strcmp(ident, "ufr_pc_target_resolution")) {
                g_precisionLastApply = -1000.0;
                g_precisionNativeRequestAttempts = 0;
            } else if (saved && (!std::strcmp(ident, "ufr_pc_render_scale") ||
                                 !std::strcmp(ident, "ufr_pc_metalfx_mode"))) {
                g_fxChoiceKnown = true;
                g_fxChoice = (g_ufrPCSettings.metalfxMode != "off");
                g_fxChoicePending = true;
                g_precisionLastApply = -1000.0;
            }
        }
    }
    f_fxLuaPushBoolean(state, saved);
    return 1;
}

static int ufr_pc_settings_lua_label(void* state)
{
    NSString* label = @"";
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        const bool forDropdown = f_fxLuaType(state, 2) == 1 && f_fxLuaToBoolean(state, 2) != 0;
        if (ident && len > 0 && len < 128) label = ufr_pc_settings_label_for(ident, forDropdown) ?: @"";
    }
    if (f_fxLuaPushString) f_fxLuaPushString(state, label.UTF8String);
    else f_fxLuaPushBoolean(state, 0);
    return 1;
}

static int ufr_pc_settings_lua_sync_language(void* state)
{
    const auto language = ufr_pc_settings_sync_language();
    f_fxLuaPushString(state, kUFRPCLanguageCodes[static_cast<size_t>(language)]);
    return 1;
}

static int ufr_pc_settings_lua_text(void* state)
{
    constexpr struct { std::string_view key; UFRPCText text; } keys[] = {
        {"on", UFRPCText::On}, {"off", UFRPCText::Off},
        {"displayMode", UFRPCText::DisplayMode},
        {"fullscreen", UFRPCText::Fullscreen}, {"windowed", UFRPCText::Windowed},
        {"current", UFRPCText::Current}, {"next", UFRPCText::Next},
        {"superResolution", UFRPCText::SuperResolution}, {"frameGeneration", UFRPCText::FrameGeneration}
    };
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* value = f_fxLuaToString(state, 1, &len);
        const std::string_view key(value, len);
        for (const auto& entry : keys) {
            if (key != entry.key) continue;
            f_fxLuaPushString(state, ufr_pc_l10n_text(entry.text, g_ufrPCLanguage).UTF8String);
            return 1;
        }
    }
    ULog("[PC-settings] Lua requested an unknown localization key");
    return 0;
}

static int ufr_pc_settings_lua_is_duplicate_title(void* state)
{
    bool duplicate = false;
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* title = f_fxLuaToString(state, 1, &len);
        duplicate = ufr_pc_l10n_is_duplicate_title(std::string_view(title, len), g_ufrPCLanguage);
    }
    f_fxLuaPushBoolean(state, duplicate);
    return 1;
}

static int ufr_pc_settings_lua_get_index(void* state)
{
    int idx = -1;
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        if (ident && len > 0 && len < 128) idx = ufr_pc_settings_current_index(ident);
    }
    if (f_fxLuaPushInteger) f_fxLuaPushInteger(state, idx);
    else f_fxLuaPushBoolean(state, 0);
    return 1;
}

static int ufr_pc_settings_lua_select(void* state)
{
    bool saved = false;
    if (!ufr_runtime_stopping() && [NSThread isMainThread] &&
        f_fxLuaType(state, 1) == 4 && f_fxLuaType(state, 2) == 3 && f_fxLuaToIntegerX) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        int isnum = 0;
        const long long rawIdx = f_fxLuaToIntegerX(state, 2, &isnum);
        if (ident && len > 0 && len < 128 && isnum && rawIdx >= 0 && rawIdx < 64) {
            saved = ufr_pc_settings_select_index(ident, static_cast<int>(rawIdx));
            if (saved && !std::strcmp(ident, "ufr_pc_target_resolution")) {
                g_precisionLastApply = -1000.0;
                g_precisionNativeRequestAttempts = 0;
            } else if (saved && (!std::strcmp(ident, "ufr_metalfx_spatial") ||
                                 !std::strcmp(ident, "ufr_pc_metalfx_mode") ||
                                 !std::strcmp(ident, "ufr_pc_render_scale"))) {
                const bool enabled = (g_ufrPCSettings.metalfxMode != "off");
                if (!std::strcmp(ident, "ufr_metalfx_spatial") || !std::strcmp(ident, "ufr_pc_metalfx_mode")) {
                    NSString* fxPath = ufr_fx_settings_preference_path(true);
                    if (fxPath) (void)ufr_fx_preference_save(fxPath, enabled);
                }
                g_fxChoiceKnown = true;
                g_fxChoice = enabled;
                g_fxChoicePending = true;
                g_fxChoiceError = nil;
                g_precisionLastApply = -1000.0;
            }
        }
    }
    f_fxLuaPushBoolean(state, saved ? 1 : 0);
    return 1;
}

static int ufr_pc_settings_lua_get_options(void* state)
{
    if (!f_fxLuaCreateTable || !f_fxLuaRawSetI || !f_fxLuaPushString) {
        f_fxLuaPushBoolean(state, 0);
        return 1;
    }
    NSArray<NSString*>* opts = nil;
    if (f_fxLuaType(state, 1) == 4) {
        size_t len = 0;
        const char* ident = f_fxLuaToString(state, 1, &len);
        if (ident && len > 0 && len < 128) opts = ufr_pc_settings_options_for(ident);
    }
    const int count = (int)opts.count;
    f_fxLuaCreateTable(state, count, 0);
    for (int i = 0; i < count; ++i) {
        f_fxLuaPushString(state, opts[(NSUInteger)i].UTF8String ?: "");
        f_fxLuaRawSetI(state, -2, i + 1);
    }
    return 1;
}

static int ufr_pc_macos_fs_lua_get(void* state)
{
    f_fxLuaPushBoolean(state, ufr_pc_macos_is_fullscreen() ? 1 : 0);
    return 1;
}

static int ufr_pc_macos_fs_lua_set(void* state)
{
    bool ok = false;
    if (!ufr_runtime_stopping() && [NSThread isMainThread] && f_fxLuaType(state, 1) == 1) {
        const bool wantFullscreen = f_fxLuaToBoolean(state, 1) != 0;
        ok = ufr_pc_macos_set_fullscreen(wantFullscreen);
    }
    f_fxLuaPushBoolean(state, ok ? 1 : 0);
    return 1;
}

static bool ufr_fx_settings_resolve_lua_guard(void)
{
    if (g_fxLuaGCGuardReady) return true;
    if (g_fxLuaGCGuardUnavailable) return false;
    const char* assembly = "?";
    g_fxLuaManagerClass = ufr_find_loaded_class("Beyond.Lua", "LuaManager", &assembly);
    g_fxLuaEnvClass = ufr_find_loaded_class("XLua", "LuaEnv", &assembly);
    if (!g_fxLuaManagerClass || !g_fxLuaEnvClass) return false;
    g_fxLuaManagerGetInstance = ufr_gamepad_method(g_fxLuaManagerClass, "get_instance", 18, {}, true);
    g_fxLuaManagerGetEnv = ufr_gamepad_method(g_fxLuaManagerClass, "get_luaEnv", 18, {});
    g_fxLuaEnvGetL = ufr_gamepad_method(g_fxLuaEnvClass, "get_L", 24, {});
    g_fxLuaGCingMethod = ufr_gamepad_method(g_fxLuaManagerClass, "IsLuaGCing", 2, {}, true);
    g_fxLuaGCingStatic = g_fxLuaGCingMethod != nullptr;
    if (!g_fxLuaGCingMethod)
        g_fxLuaGCingMethod = ufr_gamepad_method(g_fxLuaManagerClass, "IsLuaGCing", 2, {}, false);
    if (!g_fxLuaGCingMethod) {
        g_fxLuaGCGuardUnavailable = true;
        return false;
    }
    if (!g_fxLuaManagerGetInstance || !g_fxLuaManagerGetEnv || !g_fxLuaEnvGetL) {
        g_fxLuaGCGuardUnavailable = true;
        return false;
    }
    g_fxLuaGCGuardReady = true;
    return true;
}

static Il2CppObject* ufr_fx_settings_manager_instance(void)
{
    if (!g_fxLuaManagerGetInstance) return nullptr;
    Il2CppObject* manager = ufr_gamepad_invoke(g_fxLuaManagerGetInstance, nullptr);
    if (manager) ufr_gc_replace(g_fxLuaManagerObject, g_fxLuaManagerPin, manager);
    return manager;
}

static bool ufr_fx_settings_read_lua_gc(Il2CppObject* manager, bool& active)
{
    if (!g_fxLuaGCGuardReady || !g_fxLuaGCingMethod || !f_runtime_invoke || !f_object_unbox ||
        (!g_fxLuaGCingStatic && !manager)) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(g_fxLuaGCingMethod,
        g_fxLuaGCingStatic ? nullptr : manager, nullptr, &exception);
    void* value = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!value) return false;
    uint8_t byte = 0;
    memcpy(&byte, value, sizeof(byte));
    if (byte > 1) return false;
    active = byte != 0;
    return true;
}

static bool ufr_fx_settings_lua_gc_gate(Il2CppObject* manager, bool fromUnityFrame = false)
{
    if (!ufr_fx_settings_resolve_lua_guard()) {
        if (!g_fxLuaGCUnavailableLogged) {
            g_fxLuaGCUnavailableLogged = true;
            ULog("[FX-settings] IsLuaGCing reflection unavailable; raw Lua API disabled");
        }
        g_fxUIState = @"lua-gc-guard-unavailable";
        return false;
    }
    bool active = false;
    if (!ufr_fx_settings_read_lua_gc(manager, active)) {
        g_fxUIState = @"lua-gc-probe-failed";
        return false;
    }
    if (active) {
        if (fromUnityFrame) ++g_fxUILuaFrameGCSkips;
        else ++g_fxUILuaGCSkips;
        g_fxUIState = @"lua-gc-active";
        return false;
    }
    return true;
}

static bool ufr_fx_settings_lua_api(void)
{
#define UFR_FX_LUA_API(variable, symbol) variable = reinterpret_cast<decltype(variable)>(dlsym(RTLD_DEFAULT, symbol))
    UFR_FX_LUA_API(f_fxLuaGetTop, "lua_gettop");
    UFR_FX_LUA_API(f_fxLuaSetTop, "lua_settop");
    UFR_FX_LUA_API(f_fxLuaLoad, "lua_load");
    UFR_FX_LUA_API(f_fxLuaPCall, "lua_pcallk");
    UFR_FX_LUA_API(f_fxLuaGetGlobal, "lua_getglobal");
    UFR_FX_LUA_API(f_fxLuaSetGlobal, "lua_setglobal");
    UFR_FX_LUA_API(f_fxLuaPushClosure, "lua_pushcclosure");
    UFR_FX_LUA_API(f_fxLuaPushBoolean, "lua_pushboolean");
    UFR_FX_LUA_API(f_fxLuaPushInteger, "lua_pushinteger");
    UFR_FX_LUA_API(f_fxLuaPushString, "lua_pushstring");
    UFR_FX_LUA_API(f_fxLuaCreateTable, "lua_createtable");
    UFR_FX_LUA_API(f_fxLuaRawSetI, "lua_rawseti");
    UFR_FX_LUA_API(f_fxLuaToBoolean, "lua_toboolean");
    UFR_FX_LUA_API(f_fxLuaToIntegerX, "lua_tointegerx");
    UFR_FX_LUA_API(f_fxLuaType, "lua_type");
    UFR_FX_LUA_API(f_fxLuaToString, "lua_tolstring");
#undef UFR_FX_LUA_API
    return f_fxLuaGetTop && f_fxLuaSetTop && f_fxLuaLoad && f_fxLuaPCall && f_fxLuaGetGlobal &&
           f_fxLuaSetGlobal && f_fxLuaPushClosure && f_fxLuaPushBoolean && f_fxLuaPushString &&
           f_fxLuaToBoolean && f_fxLuaType && f_fxLuaToString;
}

static const char* ufr_fx_settings_reader(void*, void* context, size_t* size)
{
    bool* supplied = static_cast<bool*>(context);
    if (*supplied) { *size = 0; return nullptr; }
    *supplied = true;
    *size = strlen(kUFRFXSettingsLua);
    return kUFRFXSettingsLua;
}

static void* ufr_fx_settings_existing_lua(Il2CppObject* manager = nullptr)
{
    if (!ufr_fx_settings_resolve_lua_guard()) return nullptr;
    manager = manager ?: ufr_fx_settings_manager_instance();
    Il2CppObject* env = manager ? ufr_gamepad_invoke(g_fxLuaManagerGetEnv, manager) : nullptr;
    if (env) ufr_gc_replace(g_fxLuaEnvObject, g_fxLuaEnvPin, env);
    Il2CppObject* boxed = env ? ufr_gamepad_invoke(g_fxLuaEnvGetL, env) : nullptr;
    void* unboxed = boxed && f_object_unbox ? f_object_unbox(boxed) : nullptr;
    return unboxed ? *static_cast<void**>(unboxed) : nullptr;
}

static void ufr_fx_settings_update_ui(bool fromUnityFrame = false)
{
    UFRFeatureScope scope("fx.settings.ui");
    if (!ufr_fx_settings_resolve_lua_guard()) {
        ufr_fx_settings_lua_gc_gate(nullptr, fromUnityFrame);
        return;
    }
    Il2CppObject* manager = ufr_fx_settings_manager_instance();
    if (!g_fxLuaGCingStatic && !manager) { g_fxUIState = @"waiting-existing-lua"; return; }
    if (!ufr_fx_settings_lua_gc_gate(manager, fromUnityFrame)) return;
    if (!ufr_fx_settings_lua_api()) { g_fxUIState = @"lua-api-unavailable"; return; }
    void* state = ufr_fx_settings_existing_lua(manager);
    if (!state) { g_fxUIState = @"waiting-existing-lua"; return; }
    if (!ufr_fx_settings_lua_gc_gate(manager, fromUnityFrame)) return;
    ufr_gamepad_sync_trigger_cfg_lua(state, UFRTriggerCfgLuaAPI{
        f_fxLuaGetTop, f_fxLuaSetTop, f_fxLuaLoad, f_fxLuaPCall,
        f_fxLuaType, f_fxLuaToBoolean, f_fxLuaToString,
        f_fxLuaPushClosure, f_fxLuaSetGlobal, f_fxLuaToIntegerX, f_fxLuaPushInteger
    });
    if (fromUnityFrame) ++g_fxUILuaFrameRuns;
    if (state != g_fxUILuaState)
        ULog("[FX-settings] LuaEnv changed old=%p new=%p; reinstalling adapter", g_fxUILuaState, state);
    const int top = f_fxLuaGetTop(state);
    if (state != g_fxUILuaState) {
        f_fxLuaPushClosure(state, ufr_fx_settings_lua_get, 0); f_fxLuaSetGlobal(state, "__UFRFXGet");
        f_fxLuaPushClosure(state, ufr_fx_settings_lua_set, 0); f_fxLuaSetGlobal(state, "__UFRFXSet");
        f_fxLuaPushClosure(state, ufr_fg_settings_lua_get, 0); f_fxLuaSetGlobal(state, "__UFRFGGet");
        f_fxLuaPushClosure(state, ufr_fg_settings_lua_set, 0); f_fxLuaSetGlobal(state, "__UFRFGSet");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_get, 0); f_fxLuaSetGlobal(state, "__UFRPCGet");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_set, 0); f_fxLuaSetGlobal(state, "__UFRPCSet");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_label, 0); f_fxLuaSetGlobal(state, "__UFRPCLabel");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_sync_language, 0); f_fxLuaSetGlobal(state, "__UFRPCSyncLanguage");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_text, 0); f_fxLuaSetGlobal(state, "__UFRPCText");
        f_fxLuaPushClosure(state, ufr_pc_settings_lua_is_duplicate_title, 0);
        f_fxLuaSetGlobal(state, "__UFRPCIsNativeDuplicateTitle");
        if (f_fxLuaPushInteger && f_fxLuaToIntegerX && f_fxLuaCreateTable && f_fxLuaRawSetI) {
            f_fxLuaPushClosure(state, ufr_pc_settings_lua_get_index, 0); f_fxLuaSetGlobal(state, "__UFRPCGetIndex");
            f_fxLuaPushClosure(state, ufr_pc_settings_lua_select, 0); f_fxLuaSetGlobal(state, "__UFRPCSelect");
            f_fxLuaPushClosure(state, ufr_pc_settings_lua_get_options, 0); f_fxLuaSetGlobal(state, "__UFRPCGetOptions");
        }
        f_fxLuaPushClosure(state, ufr_pc_macos_fs_lua_get, 0); f_fxLuaSetGlobal(state, "__UFRMacFSGet");
        f_fxLuaPushClosure(state, ufr_pc_macos_fs_lua_set, 0); f_fxLuaSetGlobal(state, "__UFRMacFSSet");
        bool supplied = false;
        int result = f_fxLuaLoad(state, ufr_fx_settings_reader, &supplied, "@ufr-fx-settings-v1", "t");
        if (!result) result = f_fxLuaPCall(state, 0, 1, 0, 0, nullptr);
        if (result || f_fxLuaType(state, -1) != 6) {
            size_t size = 0; const char* message = f_fxLuaToString(state, -1, &size);
            ULog("[FX-settings] fixed UI adapter initialization failed: %.*s", (int)std::min<size_t>(size, 1024), message ? message : "unknown");
            g_fxUIState = @"adapter-initialization-failed";
            f_fxLuaSetTop(state, top);
            return;
        }
        f_fxLuaSetGlobal(state, "__UFRFXSettingsTick");
        g_fxUILuaState = state;
    }
    f_fxLuaGetGlobal(state, "__UFRFXSettingsTick");
    if (f_fxLuaType(state, -1) != 6) {
        g_fxUILuaState = nullptr;
        f_fxLuaSetTop(state, top);
        ULog("[FX-settings] __UFRFXSettingsTick missing in LuaEnv %p; scheduling reinstall", state);
        g_fxUIState = @"adapter-reinstalling";
        return;
    }
    const int result = f_fxLuaPCall(state, 0, 2, 0, 0, nullptr);
    if (result) {
        size_t size = 0; const char* bytes = f_fxLuaToString(state, -1, &size);
        const size_t clipped = bytes ? std::min<size_t>(size, 2048) : 0;
        NSString* message = clipped > 0 ? [[NSString alloc] initWithBytes:bytes length:clipped encoding:NSUTF8StringEncoding] : nil;
        NSString* status = @"adapter-call-failed";
        if (![g_fxUIState isEqualToString:status])
            ULog("[FX-settings] page=%s detail=%s (rawType=%d rawLen=%zu)",
                 status.UTF8String, message ? message.UTF8String : "(non-string)",
                 f_fxLuaType(state, -1), size);
        g_fxUIState = status;
        g_fxUIDiag = message ?: [NSString stringWithFormat:@"non-string-error-type-%d", f_fxLuaType(state, -1)];
        f_fxLuaSetTop(state, top);
        return;
    }
    size_t size = 0; const char* bytes = f_fxLuaToString(state, -2, &size);
    NSString* message = bytes && size <= 2048 ? [[NSString alloc] initWithBytes:bytes length:size encoding:NSUTF8StringEncoding] : nil;
    size_t dsize = 0; const char* dbytes = (f_fxLuaType(state, -1) == 4) ? f_fxLuaToString(state, -1, &dsize) : nullptr;
    NSString* diag = dbytes && dsize <= 1024 ? [[NSString alloc] initWithBytes:dbytes length:dsize encoding:NSUTF8StringEncoding] : nil;
    NSString* status = message ?: @"invalid-adapter-result";
    if (![g_fxUIState isEqualToString:status])
        ULog("[FX-settings] page=%s diag=%s", status.UTF8String, diag ? diag.UTF8String : "none");
    g_fxUIState = status;
    g_fxUIDiag = diag;
    f_fxLuaSetTop(state, top);
}

static bool ufr_fx_settings_available(void)
{
    NSString* bundle = [NSBundle mainBundle].bundleIdentifier;
    const bool knownClient = [bundle isEqualToString:@"com.gryphline.endfield.ios"] ||
                             [bundle isEqualToString:@"com.hypergryph.endfield"];
    return !ufr_runtime_stopping() && !cfg_observe() && [NSThread isMainThread] && knownClient;
}

static void ufr_fg_settings_load_choice(NSString* path = nil)
{
    if (g_fgChoiceLoaded || !ufr_fx_settings_available()) return;
    g_fgChoiceLoaded = true;
    bool choice = false;
    if (ufr_fg_preference_load(path ?: ufr_fg_settings_preference_path(false), &choice))
        ufr_fg_settings_apply_saved_choice(choice);
}

static void ufr_fx_settings_on_unity_frame(void)
{
    if (g_probeInternal || !ufr_fx_settings_available()) return;
    const double now = since_start();
    if (now - g_fxUILastFrameTick < 0.2) return;
    g_fxUILastFrameTick = now;
    ufr_fx_settings_update_ui(true);
}

static void ufr_fx_settings_tick(void)
{
    // Applying the saved Spatial choice can install hooks. Defer that
    // transition until the ordinary tick, outside the startup probe scope.
    if (g_probeInternal || !ufr_fx_settings_available()) return;
    g_ufrUnityFrameLuaHook = ufr_fx_settings_on_unity_frame;
    if (!g_fxChoiceLoaded) {
        g_fxChoiceLoaded = true;
        bool choice = false;
        if (ufr_fx_preference_load(ufr_fx_settings_preference_path(false), &choice)) {
            g_fxChoiceKnown = true; g_fxChoice = choice; g_fxChoicePending = true;
            ULog("[FX-settings] persisted choice=%s loaded; awaiting real camera", choice ? "ON" : "OFF");
        }
    }
    ufr_fg_settings_load_choice();
    if (g_fxChoicePending && g_precisionReady.load(std::memory_order_acquire) && g_precisionLiveHGCamera) {
        const bool nativeTAAU = cfg_native_taau_scale_override();
        if (cfg_metalfx() != 0 || nativeTAAU) {
            // The PC graphics preference owns scale and scaler selection.
            if (nativeTAAU) g_fxChoice = false;
            g_fxChoicePending = false;
            g_fxChoiceError = nil;
            ULog("[FX-settings] choice=%s delegated to production MetalFX (mode=%d armed=%d)",
                 g_fxChoice ? "ON" : "OFF", cfg_metalfx(), g_precisionMetalFXSpatialProductionArmed ? 1 : 0);
        } else {
            int32_t width = -1, height = -1;
            const bool ready = !g_fxChoice ||
                (ufr_precision_read_int_static(g_precisionScreenWidthGetterMethod, width) &&
                 ufr_precision_read_int_static(g_precisionScreenHeightGetterMethod, height) &&
                 ufr_pc_settings_valid_resolution(width, height));
            if (ready) {
                g_fxChoicePending = false; // One attempt per explicit choice; no loop rearming a failed GPU path.
                const bool enabled = ufr_precision_cpp_enable_user_control();
                NSDictionary* request = @{@"tag": [NSString stringWithFormat:@"settings-%u", ++g_fxChoiceSequence],
                    @"scale": g_fxChoice ? @"two_thirds" : @"native", @"fx": g_fxChoice ? @"spatial" : @"none",
                    @"continuous": @(g_fxChoice), @"persistent": @(g_fxChoice), @"readback": @0,
                    @"frames": @3, @"durationSeconds": @12};
                const bool accepted = enabled && ufr_precision_cpp_apply_request(request, since_start());
                g_fxChoiceError = accepted ? nil : @"controller-request-rejected";
                ULog("[FX-settings] choice=%s screen=%dx%d controllerAccepted=%d; GPU completion evidence remains required",
                     g_fxChoice ? "ON" : "OFF", width, height, accepted);
            }
        }
    }
    // When the Unity frame-boundary hook is actively driving Lua ticks, skip
    // the 1s GCD timer fallback so LuaMultithreadingGC between frames doesn't
    // clobber g_fxUIState to lua-gc-active or spam ufr.log.
    if (g_fxUILuaFrameRuns.load(std::memory_order_acquire) == 0 ||
        since_start() - g_fxUILastFrameTick >= 3.0) {
        ufr_fx_settings_update_ui(false);
    }
    NSDictionary* status = @{@"schema": @"ufr-fx-settings-status-v1", @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"choicePersisted": @(g_fxChoiceKnown), @"requestedEnabled": @(ufr_fx_settings_desired()),
        @"pending": @(g_fxChoicePending),
        @"controllerActive": @(ufr_precision_cpp_research_active() || g_precisionMetalFXSpatialProductionArmed),
        @"error": g_fxChoiceError ?: (id)[NSNull null], @"page": g_fxUIState ?: @"unknown",
        @"uiDiag": g_fxUIDiag ?: (id)[NSNull null],
        @"luaGCSkips": @(g_fxUILuaGCSkips.load()),
        @"luaFrameRuns": @(g_fxUILuaFrameRuns.load()),
        @"luaFrameGCSkips": @(g_fxUILuaFrameGCSkips.load()),
        @"luaGCGuardReady": @(g_fxLuaGCGuardReady),
        @"luaGCGuardUnavailable": @(g_fxLuaGCGuardUnavailable),
        @"frameGenerationEnabled": @(ufr_fg_settings_desired()),
        @"frameGenerationControllerMode": @(cfg_fg()),
        @"frameGenerationPending": @(g_fgChoicePending),
        @"frameGenerationPersisted": @(g_fgChoiceKnown),
        @"frameGenerationError": g_fgChoiceError ?: (id)[NSNull null],
        @"gpuEvidence": ufr_cpp_spatial_continuous_status() ?: (id)[NSNull null]};
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:0 error:nullptr];
    if (data) [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-fx-settings.status.json"]
                       options:NSDataWritingAtomic error:nullptr];
}
