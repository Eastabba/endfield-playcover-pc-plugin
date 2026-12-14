// Test-only entry into the exact compiled production observer/override/distance
// functions. No constructor, hooks, timers, renderer changes or dlclose. The
// bounded external controller invokes this only on the game's Unity main thread.
#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

static Il2CppObject* g_csmLiveWrapper = nullptr;
static bool g_csmLiveSnapshot = false;

extern "C" __attribute__((visibility("default"))) int
ufr_csm_live_tick(void* settings, void* camera, int enabled)
{
    @autoreleasepool {
        if (!pthread_main_np() || ufr_runtime_stopping() || !ufr_csm_build_supported() ||
            ![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"] ||
            !settings || !camera || !resolve_il2cpp()) return -1;
        ufr_quality_resolve_api();
        if (!q_object_get_class || !q_class_get_name) return -2;
        auto* settingsClass = q_object_get_class((Il2CppObject*)settings);
        auto* cameraClass = q_object_get_class((Il2CppObject*)camera);
        if (!settingsClass || !cameraClass ||
            strcmp(q_class_get_name(settingsClass), "HGSettingParameters") ||
            strcmp(q_class_get_name(cameraClass), "HGCamera")) return -3;
        g_lightingSettingsClass = settingsClass;
        g_lightingSettingsObject = settings;
        UFRLightingGenericEntry* tile = nullptr;
        for (auto& entry : g_lightingGeneric) {
            if (strcmp(entry.name, "csmShadowMapTileResolution")) continue;
            tile = &entry;
            if (!entry.getter) {
                entry.getter = ufr_lighting_find_generic_getter(settingsClass, entry.name);
                if (entry.getter) entry.returnType = f_method_get_return_type(entry.getter);
            }
        }
        g_precisionLiveHGCamera = camera;
        g_distanceCsmDistanceMethod = ufr_precision_find_method(cameraClass,
            "ForceOverrideCsmDistance", UFR_PRECISION_VOID, true, {UFR_PRECISION_FLOAT});
        g_distanceCsmDistanceStatic = false;
        if (!tile || !tile->getter || !g_distanceCsmDistanceMethod) return -4;
        ufr_lighting_observe_generics();
        if (!tile->valueRead || tile->valueKind != UFR_PRECISION_INT ||
            tile->wrapperIsValueType || !tile->objectClassMatchesWrapper) return -5;
        if (enabled > 0) {
            if (!g_csmLiveSnapshot) {
                if (tile->intValue != 1024 || !tile->defaultRead || tile->defaultIntValue != 1024 ||
                    tile->overrideRead || tile->isFromCodeRead) return -6;
                g_csmLiveSnapshot = true;
                g_csmLiveWrapper = tile->lastWrapperObject;
            }
            if (tile->lastWrapperObject != g_csmLiveWrapper) return -7;
            ufr_lighting_apply_generic_overrides();
            ufr_lighting_observe_generics();
            ufr_lighting_verify_generic_overrides();
        } else if (enabled == 0 && g_csmLiveSnapshot) {
            if (tile->lastWrapperObject != g_csmLiveWrapper) return -8;
            const MethodInfo* reset = nullptr;
            auto parent = (Il2CppClass*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_parent");
            for (Il2CppClass* cls = tile->wrapperClass; cls && !reset; cls = parent ? parent(cls) : nullptr)
                reset = ufr_precision_find_method(cls, "Reset", UFR_PRECISION_VOID, true, {});
            if (!reset || !ufr_precision_invoke_instance(reset, g_csmLiveWrapper, {})) return -9;
            if (!ufr_lighting_mark_generic_dirty(*tile, g_csmLiveWrapper)) return -10;
            ufr_lighting_observe_generics();
            g_csmTileObservation = {};
        }
        if (enabled >= 0) {
            g_distanceReady.store(true);
            g_distanceLastApply = -1000;
            ufr_distance_apply();
        }
        NSDictionary* status = @{@"pid":@(getpid()),
            @"driver":@"test-only exact production functions; no constructor/hooks/timers",
            @"timeUTC":[[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
            @"enabled":@(enabled),@"profile":@(cfg_csm_quality()),
            @"tile":@(tile->intValue),@"tileValid":@(tile->valueRead),
            @"tileOverrideCalls":@(tile->overrideCalls),@"dirtyCalls":@(tile->markFeatureDirtyCalls),
            @"tileOverrideVerified":@(tile->overrideVerified),
            @"distanceInput":@(g_distanceLastCsmDistance),
            @"distanceCalls":@(g_distanceCsmApplyCalls.load()),
            @"distanceFailures":@(g_distanceInvokeFailures.load()),
            @"instanceInvokeFailures":@(g_precisionInvokeFailures.load()),
            @"lightingFailures":@(g_lightingInvokeFailures.load())};
        NSData* data=[NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
        [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-csm-live.status.json"]
            options:NSDataWritingAtomic error:nullptr];
        return tile->intValue;
    }
}
