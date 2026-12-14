// Verified Unity and HG distance-quality hooks with restore state.
#pragma once
#include "UFRHGLODBias.hpp"
#include "UFRCSMQuality.hpp"

// Endfield distance quality is primarily controlled by HG culling and LOD systems.
// Unity QualitySettings is a safe reinforcement layer, but does not by itself prove
// that the HG pipeline uses it. Only statically verified setter signatures are used,
// and every call is recorded.

struct UFRDistanceHookState {
    const char* label;
    bool installed = false;
};

static std::atomic<bool> g_distanceReady{false};
static std::atomic<uint64_t> g_distanceApplyCalls{0};
static std::atomic<uint64_t> g_distanceHookCalls{0};
static std::atomic<uint64_t> g_distanceInvokeFailures{0};
static std::atomic<uint64_t> g_distanceCsmApplyCalls{0};
static std::atomic<uint64_t> g_distanceGrassSparsityCalls{0};
static std::atomic<float> g_distanceLastGrassSparsity{-1.0f};
static std::atomic<float> g_distanceObservedArtTagBias[35]{};
static std::atomic<float> g_distanceObservedLodBias{-1.0f};
static std::atomic<bool> g_distanceLodBiasBaseCaptured{false};
static std::atomic<float> g_distanceBaseLodBias{1.0f};
static int g_distanceAppliedPCSceneLodTier = -1;
static bool g_distancePCVeryHighTouched = false;
static bool g_distanceMissingLogged = false;
static bool g_distanceStatusWritten = false;
static double g_distanceLastApply = -1000.0;
static double g_distanceLastDiscovery = -1000.0;
static double g_distanceLastStatusWrite = -1000.0;

static UFRDistanceHookState g_distanceShadow{"QualitySettings.set_shadowDistance"};
static UFRDistanceHookState g_distanceLodBias{"QualitySettings.set_lodBias"};
static UFRDistanceHookState g_distanceMaxLod{"QualitySettings.set_maximumLODLevel"};
static UFRDistanceHookState g_distanceSoftVegetation{"QualitySettings.set_softVegetation"};
static UFRDistanceHookState g_distanceShaderMaxLod{"Shader.set_globalMaximumLOD"};
static UFRDistanceHookState g_distanceParentLodBias{"HGCullingSystem.set_parentLODBias"};
static UFRDistanceHookState g_distanceArtTagLodBias{"HGCullingSystem.SetArtTagLODBias"};
static UFRDistanceHookState g_distanceKeepLastLod{"HGLODStreamingSystem.set_enableLODStreamingKeepLastLODResource"};
static UFRDistanceHookState g_distanceEnableLodStreaming{"HGLODStreamingSystem.set_enableLODStreaming"};
static UFRDistanceHookState g_distanceHlodUnload{"HGLODStreamingSystem.SetHLODUnloadDistance"};
static UFRDistanceHookState g_distanceCsmDistance{"HGCamera.ForceOverrideCsmDistance"};
static UFRDistanceHookState g_distanceGrassSparsity{"HGGrassRender.set_grassGlobalSparsity"};

static void* g_distanceOriginalShadow = nullptr;
static void* g_distanceOriginalLodBias = nullptr;
static void* g_distanceOriginalMaxLod = nullptr;
static void* g_distanceOriginalSoftVegetation = nullptr;
static void* g_distanceOriginalShaderMaxLod = nullptr;
static void* g_distanceOriginalParentLodBias = nullptr;
static void* g_distanceOriginalArtTagLodBias = nullptr;
static void* g_distanceOriginalKeepLastLod = nullptr;
static void* g_distanceOriginalEnableLodStreaming = nullptr;
static void* g_distanceOriginalHlodUnload = nullptr;
static void* g_distanceOriginalGrassSparsity = nullptr;

static const MethodInfo* g_distanceShadowMethod = nullptr;
static const MethodInfo* g_distanceLodBiasMethod = nullptr;
static const MethodInfo* g_distanceGetLodBiasMethod = nullptr;
static const MethodInfo* g_distanceMaxLodMethod = nullptr;
static const MethodInfo* g_distanceSoftVegetationMethod = nullptr;
static const MethodInfo* g_distanceShaderMaxLodMethod = nullptr;
static const MethodInfo* g_distanceParentLodBiasMethod = nullptr;
static const MethodInfo* g_distanceArtTagLodBiasMethod = nullptr;
static const MethodInfo* g_distanceKeepLastLodMethod = nullptr;
static const MethodInfo* g_distanceEnableLodStreamingMethod = nullptr;
static const MethodInfo* g_distanceCsmDistanceMethod = nullptr;
static const MethodInfo* g_distanceGrassSparsityMethod = nullptr;
static bool g_distanceCsmDistanceStatic = false;

// Shader.globalMaximumLOD is an upper LOD quality cap.  This is an iOS/mobile
// package, whose highest compatible table entry is 500.  The desktop-only 600
// entry is present in metadata but selecting it can request an incompatible
// mobile vertex layout during shader pipeline creation.
static constexpr int32_t UFR_DISTANCE_SHADER_MAX_LOD = 500;
// HGCamera owns the CPP CSM range; expansion requires its matching real tile
// readback. Keep the independent Unity shadowDistance floor at 80.
static float g_distanceLastCsmDistance = 80.0f;

static void ufr_distance_install(const MethodInfo* method, void* replacement, void** original,
                                 UFRDistanceHookState& state)
{
    if (!method || state.installed) return;
    void* address = ufr_method_address(method, state.label);
    if (address && ufr_trace_entry(address, replacement, original, state.label)) {
        state.installed = true;
        ULog("[DISTANCE] %s hook installed", state.label);
    } else if (address) {
        ULog("[DISTANCE] %s hook skipped by native prologue/signature guard", state.label);
    }
}

static float ufr_distance_float(float requested, float floor)
{
    return std::isfinite(requested) ? std::max(requested, floor) : floor;
}

static bool ufr_distance_hg_native_owner(void)
{
    // Delegate as soon as the companion is present, including its waiting or
    // refused gate. Capping before native readiness would hide the game's
    // original request from its first bootstrap/restore cache.
    auto owner=(bool(*)(void))dlsym(RTLD_DEFAULT,"ufr_hg_lod_policy_owner");
    return owner!=nullptr;
}

// Companion compatibility contract, not a graphics-support getter. Version1
// identifies the source-built hooks below: they forward exact raw HG requests
// whenever the native owner export is present and emit no periodic parent8.
extern "C" __attribute__((visibility("default"))) uint32_t ufr_hg_lod_managed_bridge_version(void)
{
    return 1;
}

__attribute__((noinline))
static void ufr_distance_shadow_hook(float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.shadow", calls);
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalShadow, __ATOMIC_ACQUIRE);
    if (!original) return;
    // Keep QualitySettings.shadowDistance aligned with the package CSM range.
    // A much larger Unity distance does not create additional HG cascades and
    // can select an incompatible mobile shadow path.
    float selected = cfg_distance_force() ? ufr_distance_float(requested, 80.0f) : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_lod_bias_hook(float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.lod_bias", calls);
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalLodBias, __ATOMIC_ACQUIRE);
    if (!original) return;
    if (std::isfinite(requested) && requested > 0.0f &&
        !g_distanceLodBiasBaseCaptured.load(std::memory_order_acquire)) {
        g_distanceBaseLodBias.store(requested, std::memory_order_relaxed);
        g_distanceLodBiasBaseCaptured.store(true, std::memory_order_release);
    }
    float selected = requested;
    if (cfg_distance_force()) {
        selected = ufr_distance_float(requested, 8.0f);
    } else if (g_ufrPCRuntimeSceneLODTier.load(std::memory_order_acquire) >= 3) {
        selected = ufr_distance_float(requested, UFR_PC_VERY_HIGH_LOD_BIAS_FLOOR);
    }
    if (std::isfinite(selected))
        g_distanceObservedLodBias.store(selected, std::memory_order_relaxed);
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_parent_lod_bias_hook(float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.parent_lod_bias", calls);
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalParentLodBias, __ATOMIC_ACQUIRE);
    if (!original) return;
    float selected = cfg_distance_force() && !ufr_distance_hg_native_owner() ? ufr_hg_parent_bias(requested) : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_art_tag_lod_bias_hook(uint32_t tag, float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.art_tag_lod_bias", calls);
    auto original = (void(*)(uint32_t, float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalArtTagLodBias, __ATOMIC_ACQUIRE);
    if (!original) return;
    float selected = requested;
    if (cfg_distance_force() && !ufr_distance_hg_native_owner()) {
        selected = ufr_hg_art_tag_bias(tag, requested, cfg_distance());
    } else if (!cfg_distance_force()) {
        selected = ufr_hg_pc_art_tag_bias(
            tag, requested, g_ufrPCRuntimeSceneLODTier.load(std::memory_order_acquire));
    }
    if (tag < 35 && std::isfinite(selected))
        g_distanceObservedArtTagBias[tag].store(selected, std::memory_order_relaxed);
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(tag, selected, method);
}

__attribute__((noinline))
static void ufr_distance_max_lod_hook(int32_t requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.max_lod", calls);
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalMaxLod, __ATOMIC_ACQUIRE);
    if (!original) return;
    int32_t selected = cfg_distance_force() ? std::min(requested, int32_t{0}) : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_shader_max_lod_hook(int32_t requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.shader_max_lod", calls);
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalShaderMaxLod, __ATOMIC_ACQUIRE);
    if (!original) return;
    int32_t selected = cfg_distance_force() ? std::max(requested, UFR_DISTANCE_SHADER_MAX_LOD) : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_soft_vegetation_hook(bool requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.soft_vegetation", calls);
    auto original = (void(*)(bool, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalSoftVegetation, __ATOMIC_ACQUIRE);
    if (!original) return;
    bool selected = cfg_distance_force() ? true : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_keep_last_lod_hook(bool requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.keep_last_lod", calls);
    auto original = (void(*)(bool, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalKeepLastLod, __ATOMIC_ACQUIRE);
    if (!original) return;
    bool selected = cfg_distance_force() ? true : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_enable_lod_streaming_hook(bool requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.enable_streaming", calls);
    auto original = (void(*)(bool, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalEnableLodStreaming, __ATOMIC_ACQUIRE);
    if (!original) return;
    // Keep the streamer alive so the high LOD resource can be requested; the
    // companion KeepLastLODResource hook prevents it being evicted immediately.
    bool selected = cfg_distance_force() ? true : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(selected, method);
}

__attribute__((noinline))
static void ufr_distance_hlod_unload_hook(int32_t level, float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.hlod_unload", calls);
    auto original = (void(*)(int32_t, float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalHlodUnload, __ATOMIC_ACQUIRE);
    if (!original) return;
    float selected = cfg_distance_force() ? ufr_distance_float(requested, 10000.0f) : requested;
    g_distanceHookCalls.fetch_add(1, std::memory_order_relaxed);
    original(level, selected, method);
}

__attribute__((noinline))
static void ufr_distance_grass_sparsity_hook(float requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> calls{0}; ufr_feature_hook("distance.grass", calls);
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_distanceOriginalGrassSparsity, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_distanceGrassSparsityCalls.fetch_add(1, std::memory_order_relaxed);
    float previous = g_distanceLastGrassSparsity.load(std::memory_order_relaxed);
    float selected = requested;
    const int vegOverride = g_ufrPCRuntimeVegetation.load(std::memory_order_acquire);
    if (vegOverride == 50 || vegOverride == 70 || vegOverride == 100)
        selected = float(vegOverride) / 100.0f;
    else if (vegOverride == -2 && cfg_distance_force())
        selected = 1.0f;
    if (previous < 0.0f || std::fabs(previous - selected) > 0.0005f) {
        g_distanceLastGrassSparsity.store(selected, std::memory_order_relaxed);
        ULog("[DISTANCE] HGGrassRender.grassGlobalSparsity requested=%.4f selected=%.4f",
             requested, selected);
    }
    original(selected, method);
}

static void ufr_distance_write_status(void)
{
    NSMutableDictionary* artBias = [NSMutableDictionary dictionary];
    for (uint32_t t = 0; t < 35; ++t) {
        float v = g_distanceObservedArtTagBias[t].load(std::memory_order_relaxed);
        if (v > 0.0f) artBias[[NSString stringWithFormat:@"tag%u", t]] = @(v);
    }
    NSDictionary* status = @{
        @"enabled": @(cfg_distance() != 0),
        @"forceRequested": @(cfg_distance_force()),
        @"ready": @(g_distanceReady.load(std::memory_order_acquire)),
        @"applyCalls": @(g_distanceApplyCalls.load(std::memory_order_relaxed)),
        @"hookCalls": @(g_distanceHookCalls.load(std::memory_order_relaxed)),
        @"invokeFailures": @(g_distanceInvokeFailures.load(std::memory_order_relaxed)),
        @"csmApplyCalls": @(g_distanceCsmApplyCalls.load(std::memory_order_relaxed)),
        @"grassSparsityCalls": @(g_distanceGrassSparsityCalls.load(std::memory_order_relaxed)),
        @"lastGrassSparsity": g_distanceLastGrassSparsity.load(std::memory_order_relaxed) < 0.0f
            ? (id)[NSNull null] : @(g_distanceLastGrassSparsity.load(std::memory_order_relaxed)),
        @"observedLodBias": g_distanceObservedLodBias.load(std::memory_order_relaxed) < 0.0f
            ? (id)[NSNull null] : @(g_distanceObservedLodBias.load(std::memory_order_relaxed)),
        @"pcVeryHighSmallPropBiasActive": @(g_ufrPCRuntimeSceneLODTier.load(std::memory_order_acquire) >= 3 && !cfg_distance_force()),
        @"observedArtTagBias": artBias,
        @"csmQuality": @{@"requestedProfile": @(cfg_csm_quality()),
                         @"buildSupported": @(ufr_csm_build_supported()),
                         @"tileReadbackValid": @(g_csmTileObservation.valid),
                         @"tileReadback": @(g_csmTileObservation.tile),
                         @"measurement": @"managed CSM input; GPU execution requires separate evidence"},
        @"values": @{@"shadowDistanceFloor": @80.0, @"csmDistance": @(g_distanceLastCsmDistance),
                     @"lodBiasFloor": @8.0, @"maximumLODLevel": @0,
                     @"hgParentBiasCeiling": @1.0, @"hgArtTagBiasCeiling": @0.125,
                     @"shaderMaximumLOD": @(UFR_DISTANCE_SHADER_MAX_LOD),
                     @"hlodUnloadDistanceFloor": @10000.0},
        @"hooks": @{
            @"shadowDistance": @(g_distanceShadow.installed),
            @"lodBias": @(g_distanceLodBias.installed),
            @"maximumLODLevel": @(g_distanceMaxLod.installed),
            @"softVegetation": @(g_distanceSoftVegetation.installed),
            @"shaderMaximumLOD": @(g_distanceShaderMaxLod.installed),
            @"parentLODBias": @(g_distanceParentLodBias.installed),
            @"artTagLODBias": @(g_distanceArtTagLodBias.installed),
            @"keepLastLODResource": @(g_distanceKeepLastLod.installed),
            @"enableLODStreaming": @(g_distanceEnableLodStreaming.installed),
            @"hlodUnloadDistance": @(g_distanceHlodUnload.installed),
            @"csmDistance": @(g_distanceCsmDistanceMethod != nullptr),
            @"csmDistanceStatic": @(g_distanceCsmDistanceStatic),
            @"grassSparsity": @(g_distanceGrassSparsity.installed)
        },
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-distance.status.json"];
    if (![data writeToFile:path atomically:YES]) ULog("[DISTANCE] status write failed");
}

static bool ufr_distance_invoke(const MethodInfo* method, std::initializer_list<void*> values)
{
    if (!method || !f_runtime_invoke) return false;
    std::vector<void*> args(values);
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(method, nullptr, args.empty() ? nullptr : args.data(), &exception);
    if (exception) {
        g_distanceInvokeFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

static bool ufr_distance_initialize(void)
{
    if (!cfg_distance())
        return g_distanceReady.load(std::memory_order_acquire);
    double now = since_start();
    // Unity loads RuntimeQuality/HG streaming assemblies lazily.  The first
    // pass can therefore see only QualitySettings; retry discovery after a
    // short interval instead of permanently treating that partial pass as
    // ready.  Each individual method is still installed at most once.
    if (g_distanceReady.load(std::memory_order_acquire) &&
        now - g_distanceLastDiscovery < 4.0)
        return true;
    g_distanceLastDiscovery = now;
    const char* assembly = "?";
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    Il2CppClass* shader = ufr_find_loaded_class("UnityEngine", "Shader", &assembly);
    Il2CppClass* culling = ufr_find_loaded_class("UnityEngine.HyperGryph", "HGCullingSystem", &assembly);
    Il2CppClass* streaming = ufr_find_loaded_class("UnityEngine.HyperGryph", "HGLODStreamingSystem", &assembly);
    Il2CppClass* grass = ufr_find_loaded_class("UnityEngine.HyperGryph", "HGGrassRender", &assembly);
    if (!quality && !shader && !culling && !streaming && !grass) {
        if (!g_distanceMissingLogged) {
            ULog("[DISTANCE] LOD/culling classes are not loaded yet");
            g_distanceMissingLogged = true;
        }
        return false;
    }
    if (quality) {
        g_distanceShadowMethod = ufr_precision_find_method(quality, "set_shadowDistance", UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT});
        g_distanceLodBiasMethod = ufr_precision_find_method(quality, "set_lodBias", UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT});
        g_distanceGetLodBiasMethod = ufr_precision_find_method(quality, "get_lodBias", UFR_PRECISION_FLOAT, false, {});
        g_distanceMaxLodMethod = ufr_precision_find_method(quality, "set_maximumLODLevel", UFR_PRECISION_VOID, false, {UFR_PRECISION_INT});
        g_distanceSoftVegetationMethod = ufr_precision_find_method(quality, "set_softVegetation", UFR_PRECISION_VOID, false, {UFR_PRECISION_BOOL});
        if (g_distanceGetLodBiasMethod && !g_distanceLodBiasBaseCaptured.load(std::memory_order_acquire) &&
            f_runtime_invoke && f_object_unbox) {
            Il2CppObject* exc = nullptr;
            Il2CppObject* boxed = f_runtime_invoke(g_distanceGetLodBiasMethod, nullptr, nullptr, &exc);
            if (!exc && boxed) {
                float cur = *(float*)f_object_unbox(boxed);
                if (std::isfinite(cur) && cur > 0.0f && cur <= 16.0f) {
                    g_distanceBaseLodBias.store(cur, std::memory_order_relaxed);
                    g_distanceObservedLodBias.store(cur, std::memory_order_relaxed);
                    g_distanceLodBiasBaseCaptured.store(true, std::memory_order_release);
                }
            }
        }
        ufr_distance_install(g_distanceShadowMethod, (void*)ufr_distance_shadow_hook, &g_distanceOriginalShadow, g_distanceShadow);
        ufr_distance_install(g_distanceLodBiasMethod, (void*)ufr_distance_lod_bias_hook, &g_distanceOriginalLodBias, g_distanceLodBias);
        ufr_distance_install(g_distanceMaxLodMethod, (void*)ufr_distance_max_lod_hook, &g_distanceOriginalMaxLod, g_distanceMaxLod);
        ufr_distance_install(g_distanceSoftVegetationMethod, (void*)ufr_distance_soft_vegetation_hook, &g_distanceOriginalSoftVegetation, g_distanceSoftVegetation);
    }
    if (shader) {
        g_distanceShaderMaxLodMethod = ufr_precision_find_method(shader, "set_globalMaximumLOD", UFR_PRECISION_VOID, false, {UFR_PRECISION_INT});
        ufr_distance_install(g_distanceShaderMaxLodMethod, (void*)ufr_distance_shader_max_lod_hook, &g_distanceOriginalShaderMaxLod, g_distanceShaderMaxLod);
    }
    if (culling) {
        g_distanceParentLodBiasMethod = ufr_precision_find_method(culling, "set_parentLODBias", UFR_PRECISION_VOID, false, {UFR_PRECISION_FLOAT});
        g_distanceArtTagLodBiasMethod = ufr_precision_find_method(culling, "SetArtTagLODBias", UFR_PRECISION_VOID, false, {9, UFR_PRECISION_FLOAT});
        ufr_distance_install(g_distanceParentLodBiasMethod, (void*)ufr_distance_parent_lod_bias_hook, &g_distanceOriginalParentLodBias, g_distanceParentLodBias);
        ufr_distance_install(g_distanceArtTagLodBiasMethod, (void*)ufr_distance_art_tag_lod_bias_hook, &g_distanceOriginalArtTagLodBias, g_distanceArtTagLodBias);
    }
    if (streaming) {
        g_distanceKeepLastLodMethod = ufr_precision_find_method(streaming, "set_enableLODStreamingKeepLastLODResource", UFR_PRECISION_VOID, false, {UFR_PRECISION_BOOL});
        g_distanceEnableLodStreamingMethod = ufr_precision_find_method(streaming, "set_enableLODStreaming", UFR_PRECISION_VOID, false, {UFR_PRECISION_BOOL});
        const MethodInfo* unload = ufr_precision_find_method(streaming, "SetHLODUnloadDistance", UFR_PRECISION_VOID, false, {UFR_PRECISION_INT, UFR_PRECISION_FLOAT});
        ufr_distance_install(g_distanceKeepLastLodMethod, (void*)ufr_distance_keep_last_lod_hook, &g_distanceOriginalKeepLastLod, g_distanceKeepLastLod);
        ufr_distance_install(g_distanceEnableLodStreamingMethod, (void*)ufr_distance_enable_lod_streaming_hook, &g_distanceOriginalEnableLodStreaming, g_distanceEnableLodStreaming);
        ufr_distance_install(unload, (void*)ufr_distance_hlod_unload_hook, &g_distanceOriginalHlodUnload, g_distanceHlodUnload);
    }
    // HGCamera owns the actual cascaded-shadow distance.  Prefer the verified
    // static writer used by the game's own camera behaviour; retain an
    // instance fallback for older revisions.
    Il2CppClass* hgCamera = ufr_precision_find_class("HGCamera", &assembly);
    if (hgCamera) {
        ufr_precision_log_shapes(hgCamera, "HGCamera", "ForceOverrideCsmDistance");
        g_distanceCsmDistanceMethod = ufr_precision_find_method(
            hgCamera, "ForceOverrideCsmDistance", UFR_PRECISION_VOID, false,
            {UFR_PRECISION_FLOAT});
        if (g_distanceCsmDistanceMethod) {
            g_distanceCsmDistanceStatic = true;
        } else {
            g_distanceCsmDistanceMethod = ufr_precision_find_method(
                hgCamera, "ForceOverrideCsmDistance", UFR_PRECISION_VOID, true,
                {UFR_PRECISION_FLOAT});
        }
    }
    if (grass) {
        g_distanceGrassSparsityMethod = ufr_precision_find_method(
            grass, "set_grassGlobalSparsity", UFR_PRECISION_VOID, false,
            {UFR_PRECISION_FLOAT});
        ufr_distance_install(g_distanceGrassSparsityMethod,
                             (void*)ufr_distance_grass_sparsity_hook,
                             &g_distanceOriginalGrassSparsity,
                             g_distanceGrassSparsity);
    }
    g_distanceReady.store(true, std::memory_order_release);
    ULog("[DISTANCE] ready quality=%d shader=%d culling=%d streaming=%d grass=%d force=%d",
         quality != nullptr, shader != nullptr, culling != nullptr, streaming != nullptr,
         grass != nullptr, cfg_distance_force());
    ufr_distance_write_status();
    g_distanceLastStatusWrite = since_start();
    return true;
}

static void ufr_distance_apply(void)
{
    if (!g_distanceReady.load(std::memory_order_acquire)) return;
    const bool legacyForce = cfg_distance_force();
    const bool csmRequested = !cfg_observe() && cfg_csm_quality() > 0;
    if (!legacyForce && !csmRequested) return;
    double now = since_start();
    if (now - g_distanceLastApply < 4.0) return;
    g_distanceLastApply = now;
    UFRFeatureScope scope("distance.apply");
    bool any = false;
    if (legacyForce) {
        float shadow = 80.0f, lodBias = 8.0f;
        int32_t maxLod = 0;
        int32_t shaderMaxLod = UFR_DISTANCE_SHADER_MAX_LOD;
        bool soft = true, keep = true, streaming = true;
        if (g_distanceShadowMethod) any = ufr_distance_invoke(g_distanceShadowMethod, {&shadow}) || any;
        if (g_distanceLodBiasMethod) any = ufr_distance_invoke(g_distanceLodBiasMethod, {&lodBias}) || any;
        if (g_distanceMaxLodMethod) any = ufr_distance_invoke(g_distanceMaxLodMethod, {&maxLod}) || any;
        if (g_distanceSoftVegetationMethod) any = ufr_distance_invoke(g_distanceSoftVegetationMethod, {&soft}) || any;
        if (g_distanceShaderMaxLodMethod) any = ufr_distance_invoke(g_distanceShaderMaxLodMethod, {&shaderMaxLod}) || any;
        // HG parent follows actual game requests through its hook. A periodic
        // ordinary1 would erase a smaller game ForceLOD0 request after four seconds.
        if (g_distanceKeepLastLodMethod) any = ufr_distance_invoke(g_distanceKeepLastLodMethod, {&keep}) || any;
        if (g_distanceEnableLodStreamingMethod) any = ufr_distance_invoke(g_distanceEnableLodStreamingMethod, {&streaming}) || any;
    }
    bool csmApplied = false;
    float csmDistance = ufr_csm_selected_distance();
    if (g_distanceCsmDistanceMethod && g_distanceCsmDistanceStatic) {
        csmApplied = ufr_distance_invoke(g_distanceCsmDistanceMethod,
                                         {&csmDistance});
    } else if (g_distanceCsmDistanceMethod && g_precisionLiveHGCamera) {
        csmApplied = ufr_precision_invoke_instance(g_distanceCsmDistanceMethod,
                                                   g_precisionLiveHGCamera,
                                                   {&csmDistance});
    }
    if (csmApplied) {
        g_distanceLastCsmDistance = csmDistance;
        g_distanceCsmApplyCalls.fetch_add(1, std::memory_order_relaxed);
        any = true;
    }
    if (any) g_distanceApplyCalls.fetch_add(1, std::memory_order_relaxed);
}

static void ufr_distance_apply_pc_scene_lod(int tier, bool force = false)
{
    if (!g_distanceReady.load(std::memory_order_acquire) ||
        cfg_distance_force() || cfg_observe() || tier < 0)
        return;
    if (!force && tier == g_distanceAppliedPCSceneLodTier)
        return;
    const float baseLod = g_distanceBaseLodBias.load(std::memory_order_relaxed);
    if (tier >= 3) {
        if (g_distanceArtTagLodBiasMethod) {
            for (uint32_t tag = 0; tag < 35; ++tag) {
                if (!ufr_hg_is_small_prop_art_tag(tag)) continue;
                uint32_t t = tag;
                float b = UFR_PC_VERY_HIGH_SMALL_PROP_ART_TAG_BIAS;
                (void)ufr_distance_invoke(g_distanceArtTagLodBiasMethod, {&t, &b});
            }
        }
        if (g_distanceLodBiasMethod) {
            float targetLod = std::max(baseLod, UFR_PC_VERY_HIGH_LOD_BIAS_FLOOR);
            (void)ufr_distance_invoke(g_distanceLodBiasMethod, {&targetLod});
        }
        g_distancePCVeryHighTouched = true;
        ULog("[DISTANCE] pc-very-high small-prop boost applied artTagBias=%.2f lodBias=%.2f (base=%.2f)",
             UFR_PC_VERY_HIGH_SMALL_PROP_ART_TAG_BIAS,
             std::max(baseLod, UFR_PC_VERY_HIGH_LOD_BIAS_FLOOR), baseLod);
    } else if (g_distancePCVeryHighTouched) {
        if ((tier == 1 || tier == 2) && g_distanceArtTagLodBiasMethod) {
            for (uint32_t tag = 0; tag < 35; ++tag) {
                if (!ufr_hg_is_small_prop_art_tag(tag)) continue;
                uint32_t t = tag;
                float b = 1.0f;
                (void)ufr_distance_invoke(g_distanceArtTagLodBiasMethod, {&t, &b});
            }
        }
        if (g_distanceLodBiasMethod) {
            float restoreLod = baseLod;
            (void)ufr_distance_invoke(g_distanceLodBiasMethod, {&restoreLod});
        }
        g_distancePCVeryHighTouched = false;
        ULog("[DISTANCE] pc-very-high small-prop boost reverted tier=%d lodBias=%.2f", tier, baseLod);
    }
    g_distanceAppliedPCSceneLodTier = tier;
}

static void ufr_distance_tick(void)
{
    if (!cfg_distance()) return;
    bool ready = g_distanceReady.load(std::memory_order_acquire);
    bool missingLateHooks = !g_distanceShaderMaxLodMethod ||
        !g_distanceParentLodBiasMethod || !g_distanceKeepLastLodMethod ||
        !g_distanceEnableLodStreamingMethod || !g_distanceGrassSparsityMethod;
    if (!ready || (missingLateHooks && since_start() - g_distanceLastDiscovery >= 4.0))
        ufr_distance_initialize();
    ufr_distance_apply();
    ufr_distance_apply_pc_scene_lod(g_ufrPCRuntimeSceneLODTier.load(std::memory_order_acquire), false);
    const double now = since_start();
    if (g_distanceReady.load(std::memory_order_acquire) &&
        (!g_distanceStatusWritten || now - g_distanceLastStatusWrite >= cfg_status_interval())) {
        ufr_distance_write_status();
        g_distanceLastStatusWrite = now;
        g_distanceStatusWritten = true;
    }
}
