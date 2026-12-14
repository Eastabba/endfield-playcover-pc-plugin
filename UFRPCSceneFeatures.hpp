// PC scene-feature profile and verified managed setter bridge.
#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// Each profile is applied only through managed setters verified for its build.
// Five independent gray-box groups audited from the iOS 1.7.2
// IPhonePlayer_QualityTierComponent.json and DesktopSettings.ini.
enum UFRPCSceneFeatureGroup : int {
    UFRPCSceneFeatureTerrain = 0,
    UFRPCSceneFeatureInteract = 1,
    UFRPCSceneFeatureLighting = 2,
    UFRPCSceneFeatureAtmosphere = 3,
    UFRPCSceneFeatureVolFog = 4,
    UFRPCSceneFeatureGroupCount = 5,
};

enum class UFRPCSceneFeatureValueType : uint8_t {
    Bool,
    Int,
    Float,
};

struct UFRPCSceneFeatureParameter {
    UFRPCSceneFeatureGroup group;
    const char* feature;
    const char* param;
    const char* desired;
    UFRPCSceneFeatureValueType type;
};

static const UFRPCSceneFeatureParameter kUFRPCSceneFeatureParameters[] = {
    {UFRPCSceneFeatureTerrain, "Terrain", "TerrainPOM", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureTerrain, "TerrainDeform", "Enable", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureTerrain, "ErosionBlend", "Enable", "1", UFRPCSceneFeatureValueType::Bool},

    {UFRPCSceneFeatureInteract, "Foliage", "foliageInteractiveEnable", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "Snow", "SnowLayerCount", "6", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureInteract, "Snow", "EnableSnowCollision", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "Snow", "EnableSnownLighting", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "Water", "waterDisplacementDistance", "64", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureInteract, "Water", "waterPrepassTextureSize", "1024.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureInteract, "RainAndWetness", "EnableMiddleDistRain", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "RainAndWetness", "EnableRainLighting", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "RainAndWetness", "EnableRainWave", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureInteract, "RainAndWetness", "EnableRainWetnessHighQuality", "1", UFRPCSceneFeatureValueType::Bool},

    {UFRPCSceneFeatureLighting, "Lighting", "PunctualLightMaxCount", "256", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "VisibilitySH", "VisSHSphereRangeScale", "5.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "ReflectionProbe", "reflectionProbeOctTextureSize", "512", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "ReflectionProbe", "reflectionProbeMaxBlitCountPerFrame", "3", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "Ink", "inkDensityResolution", "1024", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "Ink", "inkSimulationResolution", "256", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "VolumetricCloud", "downResRatio", "1.5", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "VolumetricCloud", "downResFilter", "2", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureLighting, "VolumetricCloud", "marchStepScale", "3.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "LODStreaming", "lodStreamingUnloadDirtyDistance", "20.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "Streaming", "unloadDirtyDistance", "20.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "Streaming", "hlod1LayerLoadRadius", "1024.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureLighting, "Streaming", "hlod2LayerLoadRadius", "2048.0", UFRPCSceneFeatureValueType::Float},

    {UFRPCSceneFeatureAtmosphere, "LightShaft", "enableLightShaft", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureAtmosphere, "LightShaft", "lightShaftDownSampleFactor", "2.0", UFRPCSceneFeatureValueType::Float},
    {UFRPCSceneFeatureAtmosphere, "FakePR", "fakePlanarReflectionEnable", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureAtmosphere, "AStreaks", "enableAnamorphicStreaks", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureAtmosphere, "AStreaks", "anamorphicStreaksDownSampleFactor", "0.5", UFRPCSceneFeatureValueType::Float},

    {UFRPCSceneFeatureVolFog, "VolumetricFog", "enableVolumetricFog", "1", UFRPCSceneFeatureValueType::Bool},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "gridPixelSize", "8", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "gridSizeZ", "128", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "maxSourceRTWidth", "2560", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "maxSourceRTHeight", "1440", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "historyMissSuperSampleCount", "16", UFRPCSceneFeatureValueType::Int},
    {UFRPCSceneFeatureVolFog, "VolumetricFog", "enablePunctualLightShadow", "1", UFRPCSceneFeatureValueType::Bool},
};

static constexpr size_t kUFRPCSceneFeatureParameterCount =
    sizeof(kUFRPCSceneFeatureParameters) / sizeof(kUFRPCSceneFeatureParameters[0]);

static inline const char* ufr_pc_scene_feature_group_id(int group)
{
    static const char* const ids[UFRPCSceneFeatureGroupCount] = {
        "terrain", "interact", "lighting", "atmosphere", "volfog"
    };
    return group >= 0 && group < UFRPCSceneFeatureGroupCount ? ids[group] : "unknown";
}

static inline const char* ufr_pc_scene_feature_group_env(int group)
{
    static const char* const names[UFRPCSceneFeatureGroupCount] = {
        "UFR_PC_FEAT_TERRAIN",
        "UFR_PC_FEAT_INTERACT",
        "UFR_PC_FEAT_LIGHTING",
        "UFR_PC_FEAT_ATMOS",
        "UFR_PC_FEAT_VOLFOG",
    };
    return group >= 0 && group < UFRPCSceneFeatureGroupCount ? names[group] : nullptr;
}

static inline bool ufr_pc_scene_features_mode_valid(int mode)
{
    return mode >= 0 && mode <= 2;
}

static inline bool ufr_pc_scene_features_override_valid(int override)
{
    return override >= -1 && override <= 1;
}

static inline const char* ufr_pc_scene_features_mode_label(int mode)
{
    if (mode == 0) return "关闭（手机默认）";
    if (mode == 1) return "标准 PC（地表/植被/水雨/光影）";
    if (mode == 2) return "完整 PC（含体积雾）";
    return "无效档位";
}

static inline bool ufr_pc_scene_features_group_enabled(int mode, int override, int group)
{
    if (!ufr_pc_scene_features_mode_valid(mode) ||
        !ufr_pc_scene_features_override_valid(override) ||
        group < 0 || group >= UFRPCSceneFeatureGroupCount)
        return false;
    if (override >= 0) return override != 0;
    if (mode == 0) return false;
    if (mode == 1) return group != UFRPCSceneFeatureVolFog;
    return true;
}

static inline bool ufr_pc_scene_features_character_shadow_enabled(int mode)
{
    return mode >= 1 && mode <= 2;
}

struct UFRPCSceneFeatureSelection {
    int mode = 1;
    std::array<int, UFRPCSceneFeatureGroupCount> overrides = {{-1, -1, -1, -1, -1}};

    bool group_enabled(int group) const
    {
        if (group < 0 || group >= UFRPCSceneFeatureGroupCount) return false;
        return ufr_pc_scene_features_group_enabled(mode, overrides[group], group);
    }
};

static inline std::string ufr_pc_scene_features_trimmed(const char* value)
{
    if (!value) return {};
    const char* begin = value;
    while (*begin && std::strchr(" \t\r\n", *begin)) ++begin;
    const char* end = begin + std::strlen(begin);
    while (end > begin && std::strchr(" \t\r\n", end[-1])) --end;
    return std::string(begin, static_cast<size_t>(end - begin));
}

static inline bool ufr_pc_scene_features_parse_override(const char* raw, int& out)
{
    const std::string value = ufr_pc_scene_features_trimmed(raw);
    if (value.empty()) return false;
    if (value == "-1") { out = -1; return true; }
    if (value == "0") { out = 0; return true; }
    if (value == "1") { out = 1; return true; }
    return false;
}

static inline bool ufr_pc_scene_features_parse_bool(const std::string& raw, bool& out)
{
    std::string value = ufr_pc_scene_features_trimmed(raw.c_str());
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (value == "true" || value == "on" || value == "yes") { out = true; return true; }
    if (value == "false" || value == "off" || value == "no") { out = false; return true; }
    if (value.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const double number = std::strtod(value.c_str(), &end);
    if (errno == ERANGE || !end || *end || !std::isfinite(number)) return false;
    if (number == 0.0) { out = false; return true; }
    if (number == 1.0) { out = true; return true; }
    return false;
}

static inline bool ufr_pc_scene_features_parse_number(const std::string& raw, double& out)
{
    std::string value = ufr_pc_scene_features_trimmed(raw.c_str());
    if (value.empty()) return false;
    char* end = nullptr;
    errno = 0;
    out = std::strtod(value.c_str(), &end);
    return errno != ERANGE && end && *end == '\0' && std::isfinite(out);
}

static inline bool ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType type,
                                                      const char* desired,
                                                      const char* actual)
{
    if (!desired || !actual) return false;
    if (type == UFRPCSceneFeatureValueType::Bool) {
        bool lhs = false;
        bool rhs = false;
        return ufr_pc_scene_features_parse_bool(desired, lhs) &&
               ufr_pc_scene_features_parse_bool(actual, rhs) &&
               lhs == rhs;
    }
    double lhs = 0.0;
    double rhs = 0.0;
    if (!ufr_pc_scene_features_parse_number(desired, lhs) ||
        !ufr_pc_scene_features_parse_number(actual, rhs))
        return false;
    if (type == UFRPCSceneFeatureValueType::Int)
        return std::trunc(lhs) == lhs && std::trunc(rhs) == rhs && lhs == rhs;
    const double tolerance = std::max(1.0, std::max(std::fabs(lhs), std::fabs(rhs))) * 1e-6;
    return std::fabs(lhs - rhs) <= tolerance;
}

#if !defined(UFR_PC_SCENE_FEATURES_TESTING)

#import <Foundation/Foundation.h>

enum class UFRPCSceneFeatureItemStatus : uint8_t {
    Pending,
    Applied,
    Missing,
    ReadbackUnavailable,
    ReadbackMismatch,
    Restored,
    RestoreMismatch,
    WriteFailed,
    Disabled,
};

struct UFRPCSceneFeatureItemState {
    const UFRPCSceneFeatureParameter* definition = nullptr;
    bool touched = false;
    bool beforeCaptured = false;
    uint64_t missingSignature = 0;
    std::string before;
    std::string after;
    UFRPCSceneFeatureItemStatus status = UFRPCSceneFeatureItemStatus::Pending;
};

struct UFRPCSceneFeatureHub {
    Il2CppObject* hub = nullptr;
    Il2CppObject* registered = nullptr;
};

static std::array<UFRPCSceneFeatureItemState, kUFRPCSceneFeatureParameterCount>
    g_ufrPCSceneFeatureItems{};
static bool g_ufrPCSceneFeaturesInitialized = false;
static int g_ufrPCSceneFeatureOverrides[UFRPCSceneFeatureGroupCount] = {-1, -1, -1, -1, -1};
static bool g_ufrPCSceneFeatureConfigInvalid = false;
static const char* g_ufrPCSceneFeatureConfigError = nullptr;
static uint64_t g_ufrPCSceneFeatureAttemptedSignature = 0;
static bool g_ufrPCSceneFeatureAttempted = false;
static double g_ufrPCSceneFeatureLastAttempt = -1000.0;
static double g_ufrPCSceneFeatureLastStatus = -1000.0;
static NSString* g_ufrPCSceneFeatureGate = @"not-initialized";
static bool g_ufrPCSceneFeatureRefreshFailed = false;
static constexpr uint32_t kUFRPCSceneFeatureMaxRetries = 3;
static uint32_t g_ufrPCSceneFeatureRetryCount = 0;
static uint64_t g_ufrPCSceneFeatureRetrySignature = 0;
static double g_ufrPCSceneFeatureNextAttempt = 0.0;

static bool g_ufrPCSceneCharacterShadowCaptured = false;
static bool g_ufrPCSceneCharacterShadowTouched = false;
static int32_t g_ufrPCSceneCharacterShadowBaseline = 0;
static int32_t g_ufrPCSceneCharacterShadowCurrent = 0;
static bool g_ufrPCSceneCharacterShadowCurrentValid = false;
static int32_t g_ufrPCSceneCharacterShadowDesired = 0;
static NSString* g_ufrPCSceneCharacterShadowGate = @"not-required";

static std::atomic<bool> g_ufrPCSceneVolFogSupportOverride{false};
static std::atomic<uint64_t> g_ufrPCSceneVolFogSupportHits{0};
static void* g_ufrPCSceneVolFogSupportOrig = nullptr;
static bool g_ufrPCSceneVolFogSupportHooked = false;
static bool g_ufrPCSceneVolFogSupportFailed = false;
static NSString* g_ufrPCSceneVolFogSupportGate = @"not-required";

__attribute__((noinline))
static bool ufr_pc_scene_volfog_support_hook(const MethodInfo* method)
{
    auto original = (bool(*)(const MethodInfo*))
        __atomic_load_n(&g_ufrPCSceneVolFogSupportOrig, __ATOMIC_ACQUIRE);
    if (g_ufrPCSceneVolFogSupportOverride.load(std::memory_order_acquire) && !cfg_observe()) {
        g_ufrPCSceneVolFogSupportHits.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    return original ? original(method) : false;
}

static void ufr_pc_scene_features_sync_volfog_support_hook(bool wantVolFog)
{
    if (!wantVolFog || cfg_observe()) {
        g_ufrPCSceneVolFogSupportOverride.store(false, std::memory_order_release);
        if (!g_ufrPCSceneVolFogSupportHooked && !g_ufrPCSceneVolFogSupportFailed)
            g_ufrPCSceneVolFogSupportGate = @"not-required";
        return;
    }
    if (g_ufrPCSceneVolFogSupportHooked) {
        g_ufrPCSceneVolFogSupportOverride.store(true, std::memory_order_release);
        return;
    }
    if (g_ufrPCSceneVolFogSupportFailed) return;
    if (!cfg_rt_code()) {
        g_ufrPCSceneVolFogSupportGate = @"rt-code-disabled";
        return;
    }
    const char* assembly = "?";
    Il2CppClass* fogClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                   "HGVolumetricFogRenderer", &assembly);
    if (!fogClass) {
        g_ufrPCSceneVolFogSupportGate = @"class-missing";
        return;
    }
    const MethodInfo* method = ufr_pc_find_method(fogClass, "get_supportVolumetricFog", 0, true);
    if (!method || !f_method_get_return_type || !f_type_get_type ||
        f_type_get_type(f_method_get_return_type(method)) != 2) {
        g_ufrPCSceneVolFogSupportFailed = true;
        g_ufrPCSceneVolFogSupportGate = @"signature-mismatch";
        return;
    }
    void* addr = ufr_method_address(method, "HGVolumetricFogRenderer.get_supportVolumetricFog");
    if (!addr || !ufr_trace_entry(addr, (void*)ufr_pc_scene_volfog_support_hook,
                                  &g_ufrPCSceneVolFogSupportOrig,
                                  "HGVolumetricFogRenderer.get_supportVolumetricFog")) {
        g_ufrPCSceneVolFogSupportFailed = true;
        g_ufrPCSceneVolFogSupportGate = @"hook-failed";
        return;
    }
    g_ufrPCSceneVolFogSupportHooked = true;
    g_ufrPCSceneVolFogSupportOverride.store(true, std::memory_order_release);
    g_ufrPCSceneVolFogSupportGate = @"installed";
    ULog("[PC-scene] installed HGVolumetricFogRenderer.get_supportVolumetricFog hook");
}

static void ufr_pc_scene_features_write_status(void);

static const char* ufr_pc_scene_features_item_status(UFRPCSceneFeatureItemStatus status)
{
    switch (status) {
        case UFRPCSceneFeatureItemStatus::Pending: return "pending";
        case UFRPCSceneFeatureItemStatus::Applied: return "applied";
        case UFRPCSceneFeatureItemStatus::Missing: return "missing";
        case UFRPCSceneFeatureItemStatus::ReadbackUnavailable: return "readback-unavailable";
        case UFRPCSceneFeatureItemStatus::ReadbackMismatch: return "readback-mismatch";
        case UFRPCSceneFeatureItemStatus::Restored: return "restored";
        case UFRPCSceneFeatureItemStatus::RestoreMismatch: return "restore-mismatch";
        case UFRPCSceneFeatureItemStatus::WriteFailed: return "write-failed";
        case UFRPCSceneFeatureItemStatus::Disabled: return "disabled";
    }
    return "unknown";
}

static void ufr_pc_scene_features_initialize(void)
{
    if (g_ufrPCSceneFeaturesInitialized) return;
    g_ufrPCSceneFeaturesInitialized = true;
    for (size_t i = 0; i < kUFRPCSceneFeatureParameterCount; ++i)
        g_ufrPCSceneFeatureItems[i].definition = &kUFRPCSceneFeatureParameters[i];
    for (int group = 0; group < UFRPCSceneFeatureGroupCount; ++group) {
        const char* name = ufr_pc_scene_feature_group_env(group);
        const char* raw = cfg_value(name);
        if (!raw || !*raw) continue;
        int parsed = -1;
        if (!ufr_pc_scene_features_parse_override(raw, parsed)) {
            g_ufrPCSceneFeatureConfigInvalid = true;
            g_ufrPCSceneFeatureConfigError = name;
            ULog("[PC-scene] invalid override %s=%s; expected -1, 0 or 1", name, raw);
            continue;
        }
        g_ufrPCSceneFeatureOverrides[group] = parsed;
    }
}

static UFRPCSceneFeatureSelection ufr_pc_scene_features_selection(void)
{
    UFRPCSceneFeatureSelection selection;
    selection.mode = g_ufrPCSettings.pcSceneFeatures;
    for (int group = 0; group < UFRPCSceneFeatureGroupCount; ++group)
        selection.overrides[group] = g_ufrPCSceneFeatureOverrides[group];
    return selection;
}

static uint64_t ufr_pc_scene_features_signature(const UFRPCSceneFeatureSelection& selection)
{
    uint64_t signature = static_cast<uint32_t>(selection.mode + 1);
    for (int group = 0; group < UFRPCSceneFeatureGroupCount; ++group) {
        signature <<= 2;
        signature |= static_cast<uint64_t>(selection.overrides[group] + 1);
    }
    return signature;
}

static bool ufr_pc_scene_features_resolve_hub(UFRPCSceneFeatureHub& out)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) return false;
    const char* assembly = "?";
    Il2CppClass* hubClass = ufr_find_loaded_class("HG.Rendering.Runtime",
                                                   "HGRenderPipelineSettingHub", &assembly);
    if (!hubClass) return false;
    bool ok = false;
    out.hub = ufr_pc_invoke_static(hubClass, "get_instance", {}, ok);
    if (!ok || !out.hub) return false;
    Il2CppObject* implementation = ufr_pc_field_obj(out.hub, "m_impl");
    out.registered = ufr_pc_field_obj(implementation, "m_registeredParameters");
    if (!out.registered) return false;
    bool countOk = false;
    Il2CppObject* boxedCount = ufr_pc_invoke_name(out.registered, "get_Count", {}, countOk);
    void* countBytes = (countOk && boxedCount && f_object_unbox) ? f_object_unbox(boxedCount) : nullptr;
    return countBytes && *reinterpret_cast<const int32_t*>(countBytes) > 0;
}

static Il2CppObject* ufr_pc_scene_features_parameter_list(const UFRPCSceneFeatureHub& hub,
                                                           const char* feature)
{
    auto& api = ufr_pc_il2cpp();
    Il2CppObject* key = api.string_new(feature);
    if (!key) return nullptr;
    bool ok = false;
    Il2CppObject* contains = ufr_pc_invoke_name(hub.registered, "ContainsKey", {key}, ok);
    void* hasBytes = (ok && contains && f_object_unbox) ? f_object_unbox(contains) : nullptr;
    if (!hasBytes || *reinterpret_cast<const uint8_t*>(hasBytes) == 0)
        return nullptr;
    Il2CppObject* list = ufr_pc_invoke_name(hub.registered, "get_Item", {key}, ok);
    return ok ? list : nullptr;
}

static Il2CppObject* ufr_pc_scene_features_parameter(const UFRPCSceneFeatureHub& hub,
                                                      const UFRPCSceneFeatureParameter& definition)
{
    Il2CppObject* list = ufr_pc_scene_features_parameter_list(hub, definition.feature);
    if (!list) return nullptr;
    bool ok = false;
    Il2CppObject* boxedCount = ufr_pc_invoke_name(list, "get_Count", {}, ok);
    void* countBytes = (ok && boxedCount && f_object_unbox) ? f_object_unbox(boxedCount) : nullptr;
    if (!countBytes) return nullptr;
    const int32_t count = *reinterpret_cast<const int32_t*>(countBytes);
    if (count < 0 || count > 300) return nullptr;
    for (int32_t i = 0; i < count; ++i) {
        Il2CppObject* parameter = ufr_pc_invoke_name(list, "get_Item", {&i}, ok);
        if (!ok || !parameter) continue;
        Il2CppObject* name = ufr_pc_invoke_name(parameter, "get_paramName", {}, ok);
        NSString* actual = ok ? ufr_pc_managed_string(name) : nil;
        if (actual && [actual isEqualToString:[NSString stringWithUTF8String:definition.param]])
            return parameter;
    }
    return nullptr;
}

static bool ufr_pc_scene_features_value_to_string(Il2CppObject* value, std::string& out)
{
    if (!value || !f_object_unbox) return false;
    auto& api = ufr_pc_il2cpp();
    Il2CppClass* valueClass = api.object_get_class(value);
    const char* className = valueClass ? api.class_get_name(valueClass) : nullptr;
    if (!className) return false;
    if (!std::strcmp(className, "String")) {
        NSString* text = ufr_pc_managed_string(value);
        const char* utf8 = text ? text.UTF8String : nullptr;
        if (!utf8) return false;
        out = utf8;
        return true;
    }
    void* bytes = f_object_unbox(value);
    if (!bytes) return false;
    char buffer[96];
    if (!std::strcmp(className, "Boolean")) {
        uint8_t flag = 0;
        std::memcpy(&flag, bytes, sizeof(flag));
        out = flag != 0 ? "1" : "0";
        return true;
    }
    if (!std::strcmp(className, "SByte")) {
        std::snprintf(buffer, sizeof(buffer), "%d", int(*reinterpret_cast<const int8_t*>(bytes)));
    } else if (!std::strcmp(className, "Byte")) {
        std::snprintf(buffer, sizeof(buffer), "%u", unsigned(*reinterpret_cast<const uint8_t*>(bytes)));
    } else if (!std::strcmp(className, "Int16")) {
        std::snprintf(buffer, sizeof(buffer), "%d", int(*reinterpret_cast<const int16_t*>(bytes)));
    } else if (!std::strcmp(className, "UInt16")) {
        std::snprintf(buffer, sizeof(buffer), "%u", unsigned(*reinterpret_cast<const uint16_t*>(bytes)));
    } else if (!std::strcmp(className, "Int32")) {
        std::snprintf(buffer, sizeof(buffer), "%d", *reinterpret_cast<const int32_t*>(bytes));
    } else if (!std::strcmp(className, "UInt32")) {
        std::snprintf(buffer, sizeof(buffer), "%u", *reinterpret_cast<const uint32_t*>(bytes));
    } else if (!std::strcmp(className, "Int64")) {
        std::snprintf(buffer, sizeof(buffer), "%lld", (long long)*reinterpret_cast<const int64_t*>(bytes));
    } else if (!std::strcmp(className, "UInt64")) {
        std::snprintf(buffer, sizeof(buffer), "%llu", (unsigned long long)*reinterpret_cast<const uint64_t*>(bytes));
    } else if (!std::strcmp(className, "Single")) {
        std::snprintf(buffer, sizeof(buffer), "%.9g", double(*reinterpret_cast<const float*>(bytes)));
    } else if (!std::strcmp(className, "Double")) {
        std::snprintf(buffer, sizeof(buffer), "%.17g", *reinterpret_cast<const double*>(bytes));
    } else {
        using ClassIsEnum = bool(*)(const Il2CppClass*);
        using ClassEnumBaseType = const Il2CppType*(*)(Il2CppClass*);
        static ClassIsEnum classIsEnum = (ClassIsEnum)dlsym(RTLD_DEFAULT, "il2cpp_class_is_enum");
        static ClassEnumBaseType classEnumBaseType = (ClassEnumBaseType)dlsym(RTLD_DEFAULT, "il2cpp_class_enum_basetype");
        if (!classIsEnum || !classEnumBaseType || !f_type_get_type || !classIsEnum(valueClass))
            return false;
        const Il2CppType* baseType = classEnumBaseType(valueClass);
        if (!baseType) return false;
        switch (f_type_get_type(baseType)) {
            case 4:  std::snprintf(buffer, sizeof(buffer), "%d", int(*reinterpret_cast<const int8_t*>(bytes))); break;
            case 5:  std::snprintf(buffer, sizeof(buffer), "%u", unsigned(*reinterpret_cast<const uint8_t*>(bytes))); break;
            case 6:  std::snprintf(buffer, sizeof(buffer), "%d", int(*reinterpret_cast<const int16_t*>(bytes))); break;
            case 7:  std::snprintf(buffer, sizeof(buffer), "%u", unsigned(*reinterpret_cast<const uint16_t*>(bytes))); break;
            case 8:  std::snprintf(buffer, sizeof(buffer), "%d", *reinterpret_cast<const int32_t*>(bytes)); break;
            case 9:  std::snprintf(buffer, sizeof(buffer), "%u", *reinterpret_cast<const uint32_t*>(bytes)); break;
            case 10: std::snprintf(buffer, sizeof(buffer), "%lld", (long long)*reinterpret_cast<const int64_t*>(bytes)); break;
            case 11: std::snprintf(buffer, sizeof(buffer), "%llu", (unsigned long long)*reinterpret_cast<const uint64_t*>(bytes)); break;
            default: return false;
        }
    }
    out = buffer;
    return true;
}

static bool ufr_pc_scene_features_read_parameter(Il2CppObject* parameter, std::string& out)
{
    bool ok = false;
    Il2CppObject* value = ufr_pc_invoke_name(parameter, "get_paramValue", {}, ok);
    return ok && ufr_pc_scene_features_value_to_string(value, out);
}

static bool ufr_pc_scene_features_override(Il2CppObject* parameter, const char* desired,
                                            bool& invoked)
{
    invoked = false;
    auto& api = ufr_pc_il2cpp();
    Il2CppObject* value = api.string_new(desired);
    if (!value) return false;
    bool ok = false;
    // OverrideWithString returns bool (including false when already equal on some
    // parameters); verify real convergence via get_paramValue() readback after RefreshDirtySettings.
    (void)ufr_pc_invoke_name(parameter, "OverrideWithString", {value}, ok);
    if (!ok) return false;
    invoked = true;
    (void)ufr_pc_invoke_name(parameter, "MarkFeatureDirty", {}, ok);
    return ok;
}

static bool ufr_pc_scene_features_reset(Il2CppObject* parameter, bool& invoked)
{
    invoked = false;
    bool ok = false;
    (void)ufr_pc_invoke_name(parameter, "Reset", {}, ok);
    if (!ok) return false;
    invoked = true;
    (void)ufr_pc_invoke_name(parameter, "MarkFeatureDirty", {}, ok);
    return ok;
}

static bool ufr_pc_scene_features_refresh(UFRPCSceneFeatureHub& hub)
{
    bool ok = false;
    (void)ufr_pc_invoke_name(hub.hub, "RefreshDirtySettings", {}, ok);
    return ok;
}

static bool ufr_pc_scene_features_has_group_action(const UFRPCSceneFeatureSelection& selection,
                                                    uint64_t signature)
{
    for (auto& item : g_ufrPCSceneFeatureItems) {
        const bool enabled = selection.group_enabled(item.definition->group);
        if (item.status == UFRPCSceneFeatureItemStatus::Missing &&
            item.missingSignature == signature && !item.touched)
            continue;
        if ((enabled && (!item.touched ||
                         item.status != UFRPCSceneFeatureItemStatus::Applied)) ||
            (!enabled && item.touched))
            return true;
    }
    return false;
}

struct UFRPCSceneFeatureCounts {
    int applied = 0;
    int missing = 0;
    int missingTouched = 0;
    int readbackMismatch = 0;
    int restoreMismatch = 0;
    int restored = 0;
    int writeFailed = 0;
    int readbackUnavailable = 0;
    int pending = 0;
    int disabled = 0;

    int mismatch_count() const
    {
        return readbackMismatch + restoreMismatch;
    }
};

static UFRPCSceneFeatureCounts ufr_pc_scene_features_counts(void)
{
    UFRPCSceneFeatureCounts counts;
    for (const auto& item : g_ufrPCSceneFeatureItems) {
        switch (item.status) {
            case UFRPCSceneFeatureItemStatus::Applied: ++counts.applied; break;
            case UFRPCSceneFeatureItemStatus::Missing:
                ++counts.missing;
                if (item.touched) ++counts.missingTouched;
                break;
            case UFRPCSceneFeatureItemStatus::ReadbackMismatch: ++counts.readbackMismatch; break;
            case UFRPCSceneFeatureItemStatus::RestoreMismatch: ++counts.restoreMismatch; break;
            case UFRPCSceneFeatureItemStatus::Restored: ++counts.restored; break;
            case UFRPCSceneFeatureItemStatus::WriteFailed: ++counts.writeFailed; break;
            case UFRPCSceneFeatureItemStatus::ReadbackUnavailable: ++counts.readbackUnavailable; break;
            case UFRPCSceneFeatureItemStatus::Pending: ++counts.pending; break;
            case UFRPCSceneFeatureItemStatus::Disabled: ++counts.disabled; break;
        }
    }
    return counts;
}

static bool ufr_pc_scene_features_integer_static_field(Il2CppClass*& outClass, void*& outField)
{
    outClass = nullptr;
    outField = nullptr;
    const char* assembly = "?";
    Il2CppClass* cls = ufr_find_loaded_class("HG.Rendering.Runtime",
                                              "HGCharacterQualitySettings", &assembly);
    if (!cls) return false;
    auto& api = ufr_pc_il2cpp();
    if (!api.ready) return false;
    void* field = api.class_get_field_from_name(cls, "characterShadowTierLevel");
    if (!field || (api.field_get_flags(field) & 0x10u) == 0) return false;
    using FieldGetType = const Il2CppType*(*)(void*);
    static FieldGetType fieldGetType = (FieldGetType)dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    if (!fieldGetType || !f_type_get_type) return false;
    const Il2CppType* fieldType = fieldGetType(field);
    if (!fieldType || f_type_get_type(fieldType) != 8) return false;
    outClass = cls;
    outField = field;
    return true;
}

static bool ufr_pc_scene_features_read_character_shadow(int32_t& out)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.field_static_get_value) return false;
    Il2CppClass* cls = nullptr;
    void* field = nullptr;
    if (!ufr_pc_scene_features_integer_static_field(cls, field)) return false;
    api.field_static_get_value(field, &out);
    return true;
}

static bool ufr_pc_scene_features_write_character_shadow(int32_t value)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.field_static_set_value) return false;
    Il2CppClass* cls = nullptr;
    void* field = nullptr;
    if (!ufr_pc_scene_features_integer_static_field(cls, field)) return false;
    api.field_static_set_value(field, &value);
    return true;
}

static bool ufr_pc_scene_features_character_shadow_available(void)
{
    auto& api = ufr_pc_il2cpp();
    if (!api.field_static_get_value || !api.field_static_set_value) return false;
    Il2CppClass* cls = nullptr;
    void* field = nullptr;
    return ufr_pc_scene_features_integer_static_field(cls, field);
}

// Returns true only for a transient failure that should get a bounded retry.
static bool ufr_pc_scene_features_apply_character_shadow(bool enabled)
{
    if (enabled) {
        g_ufrPCSceneCharacterShadowDesired = 20;
        if (g_ufrPCSceneCharacterShadowTouched &&
            [g_ufrPCSceneCharacterShadowGate isEqualToString:@"applied"])
            return false;
        if (!ufr_pc_scene_features_character_shadow_available()) {
            g_ufrPCSceneCharacterShadowCurrentValid = false;
            g_ufrPCSceneCharacterShadowGate = @"unavailable";
            return true;
        }
        if (!g_ufrPCSceneCharacterShadowCaptured) {
            int32_t baseline = 0;
            if (!ufr_pc_scene_features_read_character_shadow(baseline)) {
                g_ufrPCSceneCharacterShadowGate = @"readback-unavailable";
                return true;
            }
            if (baseline <= 0 || baseline > 100) {
                g_ufrPCSceneCharacterShadowGate = @"baseline-invalid";
                return true;
            }
            g_ufrPCSceneCharacterShadowCaptured = true;
            g_ufrPCSceneCharacterShadowBaseline = baseline;
            g_ufrPCSceneCharacterShadowCurrent = baseline;
            g_ufrPCSceneCharacterShadowCurrentValid = true;
        }
        g_ufrPCSceneCharacterShadowTouched = true;
        g_ufrPCSceneCharacterShadowCurrentValid = false;
        if (!ufr_pc_scene_features_write_character_shadow(20)) {
            g_ufrPCSceneCharacterShadowGate = @"write-failed";
            return true;
        }
        if (!ufr_pc_scene_features_read_character_shadow(g_ufrPCSceneCharacterShadowCurrent)) {
            g_ufrPCSceneCharacterShadowGate = @"readback-unavailable";
            return true;
        }
        g_ufrPCSceneCharacterShadowCurrentValid = true;
        if (g_ufrPCSceneCharacterShadowCurrent == 20) {
            g_ufrPCSceneCharacterShadowGate = @"applied";
            return false;
        }
        g_ufrPCSceneCharacterShadowGate = @"readback-mismatch";
        return true;
    }

    g_ufrPCSceneCharacterShadowDesired = g_ufrPCSceneCharacterShadowCaptured
        ? g_ufrPCSceneCharacterShadowBaseline : 0;
    if (!g_ufrPCSceneCharacterShadowTouched) {
        g_ufrPCSceneCharacterShadowGate = g_ufrPCSceneCharacterShadowCaptured
            ? @"restored" : @"disabled";
        return false;
    }
    if (!ufr_pc_scene_features_character_shadow_available()) {
        g_ufrPCSceneCharacterShadowCurrentValid = false;
        g_ufrPCSceneCharacterShadowGate = @"unavailable";
        return true;
    }
    g_ufrPCSceneCharacterShadowCurrentValid = false;
    if (!ufr_pc_scene_features_write_character_shadow(g_ufrPCSceneCharacterShadowBaseline)) {
        g_ufrPCSceneCharacterShadowGate = @"write-failed";
        return true;
    }
    if (!ufr_pc_scene_features_read_character_shadow(g_ufrPCSceneCharacterShadowCurrent)) {
        g_ufrPCSceneCharacterShadowGate = @"readback-unavailable";
        return true;
    }
    g_ufrPCSceneCharacterShadowCurrentValid = true;
    if (g_ufrPCSceneCharacterShadowCurrent == g_ufrPCSceneCharacterShadowBaseline) {
        g_ufrPCSceneCharacterShadowTouched = false;
        g_ufrPCSceneCharacterShadowGate = @"restored";
        return false;
    }
    g_ufrPCSceneCharacterShadowGate = @"restore-mismatch";
    return true;
}

static void ufr_pc_scene_features_process(const UFRPCSceneFeatureSelection& selection,
                                           uint64_t signature)
{
    const bool wantVolFog = selection.group_enabled(UFRPCSceneFeatureVolFog);
    if (!wantVolFog)
        ufr_pc_scene_features_sync_volfog_support_hook(false);

    const bool characterEnabled = ufr_pc_scene_features_character_shadow_enabled(selection.mode);
    const bool groupAction = ufr_pc_scene_features_has_group_action(selection, signature);
    const bool needsScene = characterEnabled || groupAction || wantVolFog;
    if (needsScene && !ufr_scene_lod_streaming_scene()) {
        const double now = since_start();
        g_ufrPCSceneFeatureGate = @"waiting-scene";
        g_ufrPCSceneFeatureLastAttempt = now;
        if (now - g_ufrPCSceneFeatureLastStatus >= 2.0)
            ufr_pc_scene_features_write_status();
        return;
    }

    const bool needsHub = groupAction;
    UFRPCSceneFeatureHub hub{};
    if (needsHub && !ufr_pc_scene_features_resolve_hub(hub)) {
        const double now = since_start();
        g_ufrPCSceneFeatureGate = @"waiting-hub";
        g_ufrPCSceneFeatureLastAttempt = now;
        if (now - g_ufrPCSceneFeatureLastStatus >= 2.0)
            ufr_pc_scene_features_write_status();
        return;
    }

    bool hubRefreshNeeded = false;
    std::array<bool, kUFRPCSceneFeatureParameterCount> pendingReadback{};
    if (needsHub) {
        for (size_t index = 0; index < kUFRPCSceneFeatureParameterCount; ++index) {
            auto& item = g_ufrPCSceneFeatureItems[index];
            const auto& definition = *item.definition;
            const bool enabled = selection.group_enabled(definition.group);
            if (!enabled) {
                if (!item.touched) {
                    item.status = UFRPCSceneFeatureItemStatus::Disabled;
                    item.after.clear();
                    continue;
                }
                Il2CppObject* parameter = ufr_pc_scene_features_parameter(hub, definition);
                if (!parameter) {
                    item.status = UFRPCSceneFeatureItemStatus::Missing;
                    item.missingSignature = signature;
                    item.after.clear();
                    continue;
                }
                item.missingSignature = 0;
                item.status = UFRPCSceneFeatureItemStatus::Pending;
                item.after.clear();
                bool resetInvoked = false;
                const bool resetOk = ufr_pc_scene_features_reset(parameter, resetInvoked);
                if (resetInvoked) {
                    hubRefreshNeeded = true;
                    pendingReadback[index] = true;
                }
                if (!resetOk) {
                    item.status = UFRPCSceneFeatureItemStatus::WriteFailed;
                }
                continue;
            }

            if (item.status == UFRPCSceneFeatureItemStatus::Missing &&
                item.missingSignature == signature && !item.touched)
                continue;
            if (item.touched &&
                item.status == UFRPCSceneFeatureItemStatus::Applied)
                continue;
            Il2CppObject* parameter = ufr_pc_scene_features_parameter(hub, definition);
            if (!parameter) {
                item.status = UFRPCSceneFeatureItemStatus::Missing;
                item.missingSignature = signature;
                item.after.clear();
                continue;
            }
            item.missingSignature = 0;
            if (!item.touched) {
                std::string before;
                if (!ufr_pc_scene_features_read_parameter(parameter, before)) {
                    item.status = UFRPCSceneFeatureItemStatus::ReadbackUnavailable;
                    continue;
                }
                item.before = before;
                item.beforeCaptured = true;
            }
            item.status = UFRPCSceneFeatureItemStatus::Pending;
            item.after.clear();
            bool overrideInvoked = false;
            const bool overrideOk = ufr_pc_scene_features_override(
                parameter, definition.desired, overrideInvoked);
            if (overrideInvoked) {
                item.touched = true;
                hubRefreshNeeded = true;
                pendingReadback[index] = true;
            }
            if (!overrideOk) {
                item.status = UFRPCSceneFeatureItemStatus::WriteFailed;
            }
        }
    } else {
        for (auto& item : g_ufrPCSceneFeatureItems) {
            if (!selection.group_enabled(item.definition->group) && !item.touched)
                item.status = UFRPCSceneFeatureItemStatus::Disabled;
        }
    }

    g_ufrPCSceneFeatureRefreshFailed = false;
    if (hubRefreshNeeded && !ufr_pc_scene_features_refresh(hub))
        g_ufrPCSceneFeatureRefreshFailed = true;

    if (hubRefreshNeeded) {
        for (size_t index = 0; index < kUFRPCSceneFeatureParameterCount; ++index) {
            if (!pendingReadback[index]) continue;
            auto& item = g_ufrPCSceneFeatureItems[index];
            const auto& definition = *item.definition;
            const bool enabled = selection.group_enabled(definition.group);
            const bool actionFailed =
                item.status == UFRPCSceneFeatureItemStatus::WriteFailed;
            Il2CppObject* parameter = ufr_pc_scene_features_parameter(hub, definition);
            if (!parameter) {
                item.status = UFRPCSceneFeatureItemStatus::Missing;
                item.missingSignature = signature;
                item.after.clear();
                continue;
            }
            std::string after;
            if (!ufr_pc_scene_features_read_parameter(parameter, after)) {
                item.after.clear();
                item.status = UFRPCSceneFeatureItemStatus::ReadbackUnavailable;
                continue;
            }
            item.after = after;
            if (g_ufrPCSceneFeatureRefreshFailed) {
                item.status = UFRPCSceneFeatureItemStatus::WriteFailed;
                continue;
            }
            if (actionFailed) continue;
            if (enabled) {
                item.status = ufr_pc_scene_features_value_equal(
                    definition.type, definition.desired, after.c_str())
                    ? UFRPCSceneFeatureItemStatus::Applied
                    : UFRPCSceneFeatureItemStatus::ReadbackMismatch;
            } else if (item.beforeCaptured &&
                       ufr_pc_scene_features_value_equal(
                           definition.type, item.before.c_str(), after.c_str())) {
                item.status = UFRPCSceneFeatureItemStatus::Restored;
                item.touched = false;
            } else {
                item.status = UFRPCSceneFeatureItemStatus::RestoreMismatch;
            }
        }
    }

    if (wantVolFog)
        ufr_pc_scene_features_sync_volfog_support_hook(true);

    const bool characterTransient =
        ufr_pc_scene_features_apply_character_shadow(characterEnabled);
    const UFRPCSceneFeatureCounts counts = ufr_pc_scene_features_counts();
    const bool characterIssue =
        ![g_ufrPCSceneCharacterShadowGate isEqualToString:@"applied"] &&
        ![g_ufrPCSceneCharacterShadowGate isEqualToString:@"restored"] &&
        ![g_ufrPCSceneCharacterShadowGate isEqualToString:@"disabled"] &&
        ![g_ufrPCSceneCharacterShadowGate isEqualToString:@"not-required"];
    int enabledCount = 0;
    bool allEnabledApplied = true;
    bool touchedDisabled = false;
    for (const auto& item : g_ufrPCSceneFeatureItems) {
        if (selection.group_enabled(item.definition->group)) {
            ++enabledCount;
            if (item.status != UFRPCSceneFeatureItemStatus::Applied)
                allEnabledApplied = false;
        } else if (item.touched) {
            touchedDisabled = true;
        }
    }

    if (g_ufrPCSceneFeatureRefreshFailed) {
        g_ufrPCSceneFeatureGate = @"refresh-failed";
    } else if (counts.readbackMismatch > 0 ||
               [g_ufrPCSceneCharacterShadowGate isEqualToString:@"readback-mismatch"]) {
        g_ufrPCSceneFeatureGate = @"readback-mismatch";
    } else if (counts.writeFailed > 0 ||
               [g_ufrPCSceneCharacterShadowGate isEqualToString:@"write-failed"]) {
        g_ufrPCSceneFeatureGate = @"write-failed";
    } else if (counts.readbackUnavailable > 0 ||
               [g_ufrPCSceneCharacterShadowGate isEqualToString:@"readback-unavailable"]) {
        g_ufrPCSceneFeatureGate = @"readback-unavailable";
    } else if (counts.restoreMismatch > 0 ||
               [g_ufrPCSceneCharacterShadowGate isEqualToString:@"restore-mismatch"]) {
        g_ufrPCSceneFeatureGate = @"restore-mismatch";
    } else if (counts.missing > 0) {
        g_ufrPCSceneFeatureGate = @"missing";
    } else if (characterIssue) {
        g_ufrPCSceneFeatureGate =
            (counts.applied > 0 || counts.restored > 0)
                ? @"partial" : @"character-shadow-unavailable";
    } else if ((enabledCount > 0 && allEnabledApplied && !touchedDisabled) ||
               (enabledCount == 0 && !touchedDisabled && characterEnabled &&
                [g_ufrPCSceneCharacterShadowGate isEqualToString:@"applied"])) {
        g_ufrPCSceneFeatureGate = @"applied";
    } else if (counts.restored > 0) {
        g_ufrPCSceneFeatureGate = @"restored";
    } else if (counts.applied > 0) {
        g_ufrPCSceneFeatureGate = @"partial";
    } else {
        g_ufrPCSceneFeatureGate = @"disabled";
    }

    const bool transientFailure =
        g_ufrPCSceneFeatureRefreshFailed ||
        counts.writeFailed > 0 ||
        counts.readbackUnavailable > 0 ||
        counts.readbackMismatch > 0 ||
        counts.restoreMismatch > 0 ||
        counts.missingTouched > 0 ||
        characterTransient;
    const double now = since_start();
    if (transientFailure && g_ufrPCSceneFeatureRetryCount < kUFRPCSceneFeatureMaxRetries) {
        ++g_ufrPCSceneFeatureRetryCount;
        g_ufrPCSceneFeatureAttempted = false;
        g_ufrPCSceneFeatureNextAttempt = now + 1.0;
        g_ufrPCSceneFeatureGate = @"retrying";
    } else {
        if (!transientFailure) g_ufrPCSceneFeatureRetryCount = 0;
        g_ufrPCSceneFeatureAttempted = true;
        g_ufrPCSceneFeatureAttemptedSignature = signature;
        g_ufrPCSceneFeatureNextAttempt = 0.0;
    }
    g_ufrPCSceneFeatureLastAttempt = now;
    ULog("[PC-scene] mode=%d groups=%d%d%d%d%d gate=%s applied=%d missing=%d mismatch=%d restored=%d failed=%d readUnavailable=%d retry=%u charShadow=%s",
         selection.mode,
         selection.group_enabled(0) ? 1 : 0, selection.group_enabled(1) ? 1 : 0,
         selection.group_enabled(2) ? 1 : 0, selection.group_enabled(3) ? 1 : 0,
         selection.group_enabled(4) ? 1 : 0, g_ufrPCSceneFeatureGate.UTF8String,
         counts.applied, counts.missing, counts.mismatch_count(), counts.restored,
         counts.writeFailed, counts.readbackUnavailable, g_ufrPCSceneFeatureRetryCount,
         g_ufrPCSceneCharacterShadowGate.UTF8String);
    ufr_pc_scene_features_write_status();
}

static NSDictionary* ufr_pc_scene_features_status(void)
{
    const UFRPCSceneFeatureSelection selection = ufr_pc_scene_features_selection();
    const UFRPCSceneFeatureCounts counts = ufr_pc_scene_features_counts();
    NSMutableArray* items = [NSMutableArray arrayWithCapacity:kUFRPCSceneFeatureParameterCount];
    for (const auto& item : g_ufrPCSceneFeatureItems) {
        const auto& definition = *item.definition;
        [items addObject:@{
            @"group": [NSString stringWithUTF8String:ufr_pc_scene_feature_group_id(definition.group)],
            @"feature": [NSString stringWithUTF8String:definition.feature],
            @"param": [NSString stringWithUTF8String:definition.param],
            @"desired": [NSString stringWithUTF8String:definition.desired],
            @"before": item.beforeCaptured
                ? [NSString stringWithUTF8String:item.before.c_str()] : (id)NSNull.null,
            @"after": item.after.empty()
                ? (id)NSNull.null : [NSString stringWithUTF8String:item.after.c_str()],
            @"status": [NSString stringWithUTF8String:ufr_pc_scene_features_item_status(item.status)],
            @"touched": @(item.touched),
        }];
    }
    NSMutableDictionary* groups = [NSMutableDictionary dictionaryWithCapacity:UFRPCSceneFeatureGroupCount];
    for (int group = 0; group < UFRPCSceneFeatureGroupCount; ++group) {
        groups[[NSString stringWithUTF8String:ufr_pc_scene_feature_group_id(group)]] =
            @(selection.group_enabled(group));
    }
    NSDictionary* characterShadow = @{
        @"gate": g_ufrPCSceneCharacterShadowGate ?: @"unknown",
        @"enabled": @(ufr_pc_scene_features_character_shadow_enabled(selection.mode)),
        @"touched": @(g_ufrPCSceneCharacterShadowTouched),
        @"field": @"HG.Rendering.Runtime.HGCharacterQualitySettings.characterShadowTierLevel",
        @"baseline": g_ufrPCSceneCharacterShadowCaptured
            ? @(g_ufrPCSceneCharacterShadowBaseline) : (id)NSNull.null,
        @"current": g_ufrPCSceneCharacterShadowCaptured &&
            g_ufrPCSceneCharacterShadowCurrentValid
            ? @(g_ufrPCSceneCharacterShadowCurrent) : (id)NSNull.null,
        @"currentValid": @(g_ufrPCSceneCharacterShadowCurrentValid),
        @"desired": @(g_ufrPCSceneCharacterShadowDesired),
    };
    return @{
        @"schema": @"ufr-pc-scene-features-status-v1",
        @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"mode": @(selection.mode),
        @"modeName": [NSString stringWithUTF8String:ufr_pc_scene_features_mode_label(selection.mode)],
        @"effectiveGroups": groups,
        @"gate": g_ufrPCSceneFeatureGate ?: @"unknown",
        @"totalCount": @(kUFRPCSceneFeatureParameterCount),
        @"appliedCount": @(counts.applied),
        @"disabledCount": @(counts.disabled),
        @"missingCount": @(counts.missing),
        @"missingTouchedCount": @(counts.missingTouched),
        @"mismatchCount": @(counts.mismatch_count()),
        @"restoredCount": @(counts.restored),
        @"failedCount": @(counts.writeFailed),
        @"readbackUnavailableCount": @(counts.readbackUnavailable),
        @"pendingCount": @(counts.pending),
        @"retryCount": @(g_ufrPCSceneFeatureRetryCount),
        @"retryLimit": @(kUFRPCSceneFeatureMaxRetries),
        @"refreshFailed": @(g_ufrPCSceneFeatureRefreshFailed),
        @"characterShadowTier": characterShadow,
        @"volumetricFogSupportHook": @{
            @"installed": @(g_ufrPCSceneVolFogSupportHooked),
            @"overrideActive": @(g_ufrPCSceneVolFogSupportOverride.load(std::memory_order_acquire)),
            @"hits": @(g_ufrPCSceneVolFogSupportHits.load(std::memory_order_relaxed)),
            @"gate": g_ufrPCSceneVolFogSupportGate ?: @"unknown",
        },
        @"configError": g_ufrPCSceneFeatureConfigInvalid
            ? [NSString stringWithUTF8String:g_ufrPCSceneFeatureConfigError] : (id)NSNull.null,
        @"items": items,
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
    };
}

static void ufr_pc_scene_features_write_status(void)
{
    NSError* jsonError = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:ufr_pc_scene_features_status()
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:&jsonError];
    if (!data) {
        ULog("[PC-scene] status JSON failed: %s", jsonError.description.UTF8String ?: "unknown");
        return;
    }
    NSString* path = [NSTemporaryDirectory()
        stringByAppendingPathComponent:@"ufr-pc-scene-features.status.json"];
    NSError* writeError = nil;
    if (![data writeToFile:path options:NSDataWritingAtomic error:&writeError]) {
        ULog("[PC-scene] status write failed path=%s error=%s",
             path.UTF8String, writeError.description.UTF8String ?: "unknown");
        return;
    }
    g_ufrPCSceneFeatureLastStatus = since_start();
}

static NSString* ufr_pc_scene_features_status_gate(void)
{
    return g_ufrPCSceneFeatureGate ?: @"unknown";
}

static void ufr_pc_scene_features_tick(void)
{
    if (ufr_runtime_stopping() || ![NSThread isMainThread]) return;
    ufr_pc_scene_features_initialize();
    const UFRPCSceneFeatureSelection selection = ufr_pc_scene_features_selection();
    const uint64_t signature = ufr_pc_scene_features_signature(selection);
    const double now = since_start();
    if (signature != g_ufrPCSceneFeatureRetrySignature) {
        g_ufrPCSceneFeatureRetrySignature = signature;
        g_ufrPCSceneFeatureRetryCount = 0;
        g_ufrPCSceneFeatureNextAttempt = 0.0;
    }

    if (cfg_observe()) {
        ufr_pc_scene_features_sync_volfog_support_hook(false);
        g_ufrPCSceneFeatureGate = @"observe-only";
        if (now - g_ufrPCSceneFeatureLastStatus >= 4.0)
            ufr_pc_scene_features_write_status();
        return;
    }
    if (g_ufrPCSceneFeatureConfigInvalid) {
        g_ufrPCSceneFeatureGate = @"invalid-override";
        if (now - g_ufrPCSceneFeatureLastStatus >= 4.0)
            ufr_pc_scene_features_write_status();
        return;
    }
    if (!ufr_pc_scene_features_mode_valid(selection.mode)) {
        g_ufrPCSceneFeatureGate = @"invalid-mode";
        if (now - g_ufrPCSceneFeatureLastStatus >= 4.0)
            ufr_pc_scene_features_write_status();
        return;
    }
    if (g_ufrPCSceneFeatureAttempted &&
        signature == g_ufrPCSceneFeatureAttemptedSignature) {
        if (now - g_ufrPCSceneFeatureLastStatus >= 4.0)
            ufr_pc_scene_features_write_status();
        return;
    }
    if ([g_ufrPCSceneFeatureGate isEqualToString:@"waiting-scene"] ||
        [g_ufrPCSceneFeatureGate isEqualToString:@"waiting-hub"]) {
        if (now - g_ufrPCSceneFeatureLastAttempt < 0.5) return;
    }
    if (g_ufrPCSceneFeatureNextAttempt > now) return;
    ufr_pc_scene_features_process(selection, signature);
}

#endif
