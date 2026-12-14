#define UFR_SCENE_LOD_TESTING 1
#include "../UFRSceneLOD.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>

static void check(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static bool same(float left, float right)
{
    return std::fabs(left - right) < 0.0001f;
}

static int g_fakeObj = 0x1111;
static int g_fakeClass = 0x2222;
static int g_fakeField = 0x3333;
static int g_fakeTarget = 0x4444;
static void* g_recordedObj = nullptr;
static void* g_recordedField = nullptr;
static bool g_staticCalled = false;
static uint32_t g_fakeFlags = 0;

static void* fake_object_class(void* obj) { return obj == &g_fakeObj ? &g_fakeClass : nullptr; }
static void* fake_field_from_name(void* cls, const char* name)
{
    return (cls == &g_fakeClass && name && (!std::strcmp(name, "m_impl") || !std::strcmp(name, "s_impl")))
        ? &g_fakeField : nullptr;
}
static uint32_t fake_field_flags(void* fld) { return fld == &g_fakeField ? g_fakeFlags : 0u; }
static void fake_field_get(void* obj, void* fld, void* out)
{
    g_recordedObj = obj;
    g_recordedField = fld;
    if (obj == &g_fakeObj && fld == &g_fakeField) *(void**)out = &g_fakeTarget;
}
static void fake_field_static_get(void* fld, void* out)
{
    g_staticCalled = true;
    if (fld == &g_fakeField) *(void**)out = &g_fakeTarget;
}

int main()
{
    UFRSceneLODProfile medium{};
    UFRSceneLODProfile high{};
    UFRSceneLODProfile veryHigh{};
    UFRSceneLODProfile restore{};
    check(ufr_scene_lod_profile("pc-medium", medium) &&
              medium.chunkLoadRadius == 128 && medium.defaultLayerLoadRadius == 128 &&
              medium.hlod0LayerLoadRadius == 384 && medium.tinyLayerLoadRadius == 128 &&
              medium.lightingLayerLoadRadius == 128,
          "pc-medium uses the audited PC @3000 128/128/384/128/128 Streaming profile");
    check(ufr_scene_lod_profile("pc-high", high) &&
              high.chunkLoadRadius == 160 && high.defaultLayerLoadRadius == 160 &&
              high.hlod0LayerLoadRadius == 512 && high.tinyLayerLoadRadius == 128 &&
              high.lightingLayerLoadRadius == 128,
          "pc-high uses the audited PC @4000 160/160/512/128/128 Streaming profile");
    check(ufr_scene_lod_profile("pc-very-high", veryHigh) &&
              veryHigh.chunkLoadRadius == 256 && veryHigh.defaultLayerLoadRadius == 256 &&
              veryHigh.hlod0LayerLoadRadius == 640 && veryHigh.tinyLayerLoadRadius == 128 &&
              veryHigh.lightingLayerLoadRadius == 128,
          "pc-very-high uses the audited PC @5000 256/256/640/128/128 Streaming profile");
    check(ufr_scene_lod_profile("restore", restore) &&
              restore.chunkLoadRadius == 0 && restore.defaultLayerLoadRadius == 0 &&
              restore.hlod0LayerLoadRadius == 0 && restore.tinyLayerLoadRadius == 0 &&
              restore.lightingLayerLoadRadius == 0,
          "restore is represented explicitly instead of inventing a radius");
    UFRSceneLODRadii current{64, 96, 384, 16, 64};
    UFRSceneLODRadii original = current;
    check(ufr_scene_lod_apply_values(current, medium) &&
              same(current.chunkLoadRadius, 128) && same(current.defaultLayerLoadRadius, 128) &&
              same(current.hlod0LayerLoadRadius, 384) && same(current.tinyLayerLoadRadius, 128) &&
              same(current.lightingLayerLoadRadius, 128),
          "medium applies all five Streaming values");
    current = {512, 512, 1024, 256, 256};
    check(ufr_scene_lod_apply_values(current, veryHigh) &&
              same(current.chunkLoadRadius, 512) && same(current.defaultLayerLoadRadius, 512) &&
              same(current.hlod0LayerLoadRadius, 1024) && same(current.tinyLayerLoadRadius, 256) &&
              same(current.lightingLayerLoadRadius, 256),
          "profile application never lowers a larger native value");
    current = original;
    check(!ufr_scene_lod_apply_values(current, restore) && current.chunkLoadRadius == original.chunkLoadRadius,
          "restore does not overwrite values without a captured native baseline");
    UFRSceneLODProfile invalid{};
    check(!ufr_scene_lod_profile("pc-ultra", invalid), "unknown profile fails closed");
    // Baseline-driven bidirectional switching: pc-very-high -> pc-high -> pc-medium -> restore
    UFRSceneLODRadii baseline{128, 96, 256, 96, 96};
    UFRSceneLODRadii target{};
    check(ufr_scene_lod_target_from_baseline(baseline, veryHigh, target) &&
              same(target.chunkLoadRadius, 256) && same(target.defaultLayerLoadRadius, 256) &&
              same(target.hlod0LayerLoadRadius, 640) && same(target.tinyLayerLoadRadius, 128) &&
              same(target.lightingLayerLoadRadius, 128),
          "pc-very-high computes 256/256/640/128/128 from mobile baseline");
    check(ufr_scene_lod_target_from_baseline(baseline, high, target) &&
              same(target.chunkLoadRadius, 160) && same(target.defaultLayerLoadRadius, 160) &&
              same(target.hlod0LayerLoadRadius, 512) && same(target.tinyLayerLoadRadius, 128) &&
              same(target.lightingLayerLoadRadius, 128),
          "pc-high computes 160/160/512/128/128 from mobile baseline");
    check(ufr_scene_lod_target_from_baseline(baseline, medium, target) &&
              same(target.chunkLoadRadius, 128) && same(target.defaultLayerLoadRadius, 128) &&
              same(target.hlod0LayerLoadRadius, 384) && same(target.tinyLayerLoadRadius, 128) &&
              same(target.lightingLayerLoadRadius, 128),
          "pc-medium can step down cleanly from pc-high using captured baseline");
    check(ufr_scene_lod_target_from_baseline(baseline, restore, target) &&
              same(target.chunkLoadRadius, 128) && same(target.defaultLayerLoadRadius, 96) &&
              same(target.hlod0LayerLoadRadius, 256) && same(target.tinyLayerLoadRadius, 96) &&
              same(target.lightingLayerLoadRadius, 96),
          "restore returns exact captured baseline");
    UFRSceneLODRadii emptyBaseline{};
    check(!ufr_scene_lod_target_from_baseline(emptyBaseline, restore, target),
          "restore rejects uncaptured zero baseline");

    // Regression lock for 2026-11-24 SIGSEGV: il2cpp_field_get_value takes
    // (Il2CppObject* obj, FieldInfo* field, void* value), NOT (field, obj, value).
    g_fakeFlags = 0u;
    g_recordedObj = nullptr;
    g_recordedField = nullptr;
    g_staticCalled = false;
    void* readVal = ufr_scene_lod_read_field_abi(
        &g_fakeObj, "m_impl", fake_object_class, fake_field_from_name,
        fake_field_flags, fake_field_get, fake_field_static_get);
    check(readVal == &g_fakeTarget && g_recordedObj == &g_fakeObj &&
              g_recordedField == &g_fakeField && !g_staticCalled,
          "instance field read passes (object, fieldInfo, out) in exact IL2CPP ABI order");

    g_fakeFlags = 0x10u;
    g_recordedObj = nullptr;
    g_recordedField = nullptr;
    g_staticCalled = false;
    void* staticVal = ufr_scene_lod_read_field_abi(
        &g_fakeObj, "s_impl", fake_object_class, fake_field_from_name,
        fake_field_flags, fake_field_get, fake_field_static_get);
    check(staticVal == &g_fakeTarget && g_staticCalled && g_recordedObj == nullptr,
          "static field read uses il2cpp_field_static_get_value");

    // Regression lock for 2026-11-24 teleport SIGSEGV at 0x2c: disposed
    // StreamingSceneV2 handles (0 or low-page sentinel) must be rejected before
    // UpdateNeedProcessChunkGridSet is ever invoked.
    check(!ufr_scene_lod_native_ptr_valid(0), "null StreamingScene native handle is rejected");
    check(!ufr_scene_lod_native_ptr_valid(0x2c), "low-page invalid handle is rejected");
    check(ufr_scene_lod_native_ptr_valid(0x13a0f2d28ull), "real native pointer is accepted");

    // Cold-start regression: a persisted explicit request arrives before the
    // first tick. UFR_SCENE_LOD must not overwrite it during config seeding.
    UFRSceneLODRequestState requestState{};
    check(ufr_scene_lod_set_request(requestState, "pc-very-high") &&
              requestState.explicitRequest &&
              !std::strcmp(requestState.requested, "pc-very-high"),
          "explicit pc-very-high request is recorded before the first tick");
    check(ufr_scene_lod_initial_request(requestState, "pc-high", "pc-high") == nullptr &&
              requestState.initializedFromConfig &&
              !std::strcmp(requestState.requested, "pc-very-high"),
          "explicit pc-very-high request survives UFR_SCENE_LOD=pc-high first tick");
    check(ufr_scene_lod_initial_request(requestState, "pc-medium", "pc-high") == nullptr,
          "config seeding runs only once after an explicit request");
    UFRSceneLODRequestState configuredState{};
    const char* configured = ufr_scene_lod_initial_request(configuredState, "pc-medium", "pc-high");
    check(configured && !std::strcmp(configured, "pc-medium") &&
              !std::strcmp(configuredState.requested, "pc-medium"),
          "without an explicit request the first tick uses UFR_SCENE_LOD");
    UFRSceneLODRequestState fallbackState{};
    const char* fallback = ufr_scene_lod_initial_request(fallbackState, "invalid", "pc-high");
    check(fallback && !std::strcmp(fallback, "pc-high") &&
              !std::strcmp(fallbackState.requested, "pc-high"),
          "without an explicit request an invalid config falls back to pc-high");

    std::puts("PASS: SceneLOD official profiles, explicit cold-start request, bounded application, ABI field order, handle guard and invalid-profile gates");
    return 0;
}
