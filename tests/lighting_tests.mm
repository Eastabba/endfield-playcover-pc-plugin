#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

static void require_lighting(bool condition, const char* message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

struct UFRLightingTestBox {
    bool value;
};

static UFRLightingTestBox g_actualBox{false};
static UFRLightingTestBox g_defaultBox{true};
static const MethodInfo* g_actualMethod = reinterpret_cast<const MethodInfo*>(0x1001);
static const MethodInfo* g_defaultMethod = reinterpret_cast<const MethodInfo*>(0x1002);
static const MethodInfo* g_overrideMethod = reinterpret_cast<const MethodInfo*>(0x1003);
static Il2CppType* g_boolType = reinterpret_cast<Il2CppType*>(0x2001);

static const MethodInfo* g_dirtyMethod = reinterpret_cast<const MethodInfo*>(0x1007);
static bool g_dirtyThrows = false;

static Il2CppObject* lighting_test_invoke(const MethodInfo* method, void*, void** arguments, Il2CppObject** exception)
{
    *exception = nullptr;
    if (method == g_actualMethod) return reinterpret_cast<Il2CppObject*>(&g_actualBox);
    if (method == g_defaultMethod) return reinterpret_cast<Il2CppObject*>(&g_defaultBox);
    if (method == g_overrideMethod) {
        if (arguments && arguments[0]) g_actualBox.value = *(const bool*)arguments[0];
        return nullptr;
    }
    if (method == g_dirtyMethod) {
        if (g_dirtyThrows) *exception = reinterpret_cast<Il2CppObject*>(0xdead);
        return nullptr;
    }
    *exception = reinterpret_cast<Il2CppObject*>(0xdead);
    return nullptr;
}

static void* lighting_test_unbox(Il2CppObject* object)
{
    return object;
}

static const Il2CppType* lighting_test_return_type(const MethodInfo*)
{
    return g_boolType;
}

static int lighting_test_type_code(const Il2CppType*)
{
    return UFR_PRECISION_BOOL;
}

static void verify_endfield172_image(const char* path)
{
    const int fd = open(path, O_RDONLY);
    require_lighting(fd >= 0, "open Endfield 1.7.2 UnityFramework read-only");
    struct stat info{};
    require_lighting(fstat(fd, &info) == 0 && info.st_size > 0, "stat fixture Mach-O");
    const size_t size = static_cast<size_t>(info.st_size);
    const void* data = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    require_lighting(data != MAP_FAILED, "map fixture Mach-O read-only");
    auto* header = static_cast<const mach_header_64*>(data);
    require_lighting(ufr_csm_image_build(header, size) == UFRCSMBuild::Endfield172,
                     "the real 1.7.2 UUID and all inspected ARM64 getters match");
    require_lighting(ufr_csm_image_build(header, 0x0b3a3fcc) == UFRCSMBuild::Unsupported,
                     "a matching UUID cannot admit a truncated signature range");
    struct { mach_header_64 header; uuid_command uuid; } unknown{};
    unknown.header.magic = MH_MAGIC_64;
    unknown.header.cputype = CPU_TYPE_ARM64;
    unknown.header.ncmds = 1;
    unknown.header.sizeofcmds = sizeof(unknown.uuid);
    unknown.uuid.cmd = LC_UUID;
    unknown.uuid.cmdsize = sizeof(unknown.uuid);
    require_lighting(ufr_csm_image_build(&unknown.header, sizeof(unknown)) == UFRCSMBuild::Unsupported,
                     "unknown UUID cannot admit a shadow layout");
    munmap(const_cast<void*>(data), size);
    const auto profile = ufr_csm_build_profile(UFRCSMBuild::Endfield172, 2);
    require_lighting(ufr_csm_tile(profile, 1024) == 2048 && ufr_csm_tile(profile, 4096) == 4096 &&
                     ufr_csm_distance(profile, true, true, {true, 2048, 10}, 11) == 80.0f,
                     "1.7.2 guarantees the PC tile floor and keeps native-range policy");
    puts("PASS: real 1.7.2 Mach-O signatures, UUID fail-closed, PC tile cap and native range");
}

int main(int argc, char** argv)
{
    if (argc == 2) verify_endfield172_image(argv[1]);
    f_runtime_invoke = lighting_test_invoke;
    f_object_unbox = lighting_test_unbox;
    f_method_get_return_type = lighting_test_return_type;
    f_type_get_type = lighting_test_type_code;

    UFRLightingGenericEntry entry("csmEnabled");
    UFRLightingGenericMethodShape actual{};
    actual.method = g_actualMethod;
    snprintf(actual.name, sizeof(actual.name), "get_paramValue");
    actual.returnType = UFR_PRECISION_BOOL;
    actual.parameterCount = 0;
    actual.isStatic = false;
    UFRLightingGenericMethodShape defaultValue{};
    defaultValue.method = g_defaultMethod;
    snprintf(defaultValue.name, sizeof(defaultValue.name), "get_defaultValue");
    defaultValue.returnType = UFR_PRECISION_BOOL;
    defaultValue.parameterCount = 0;
    defaultValue.isStatic = false;

    require_lighting(ufr_lighting_generic_read_method(entry, actual, reinterpret_cast<Il2CppObject*>(&g_actualBox)),
                     "current SettingParameter value can be read");
    require_lighting(!entry.boolValue, "current value starts false");
    require_lighting(ufr_lighting_generic_read_method(entry, defaultValue, reinterpret_cast<Il2CppObject*>(&g_actualBox)),
                     "default SettingParameter value can be read");
    require_lighting(!entry.boolValue, "reading the default does not overwrite the current value");

    UFRLightingGenericMethodShape overrideValue{};
    overrideValue.method = g_overrideMethod;
    snprintf(overrideValue.name, sizeof(overrideValue.name), "Override");
    overrideValue.returnType = UFR_PRECISION_VOID;
    overrideValue.parameterCount = 1;
    overrideValue.parameterTypes[0] = UFR_PRECISION_BOOL;
    overrideValue.isStatic = false;
    entry.methods[entry.methodCount++] = overrideValue;
    entry.wrapperIsValueType = false;
    entry.objectClassMatchesWrapper = true;
    bool requested = true;
    require_lighting(ufr_lighting_invoke_scalar_override(
                         entry, reinterpret_cast<Il2CppObject*>(&g_actualBox), UFR_PRECISION_BOOL, &requested),
                     "verified Override(bool) is invoked through runtime metadata");
    require_lighting(entry.overrideCalls == 1 && entry.overrideAttempted,
                     "override call is recorded");
    require_lighting(g_actualBox.value, "override scalar argument reaches the runtime invoke");
    int32_t cascadeDesired = 2;
    require_lighting(!ufr_lighting_generic_desired_int(
                         "csmStopRenderCharacterCascade", 2, cascadeDesired) && cascadeDesired == 2,
                     "the native int cascade setting remains read-only until a GPU pass is verified");
    bool gtaoDesired = false;
    require_lighting(ufr_lighting_generic_desired_bool("gtaoEnable", gtaoDesired) && !gtaoDesired,
                     "GTAO preserves the native package value until a compatible pass is verified");
    setenv("UFR_DISTANCE", "2", 1);
    setenv("UFR_EFFECTS", "2", 1);
    bool effectDesired = false;
    require_lighting(ufr_lighting_generic_desired_bool("gtaoEnable", effectDesired) && effectDesired,
                     "effect level 2 requests the real GTAO SettingParameter");
    require_lighting(ufr_lighting_generic_desired_bool("ssrEnable", effectDesired) && !effectDesired,
                     "SSR stays blocked unless the explicit unsafe experiment gate is present");
    setenv("UFR_SSR", "1", 1);
    setenv("UFR_SSR_UNSAFE_EXPERIMENT", "1", 1);
    require_lighting(ufr_lighting_generic_desired_bool("ssrEnable", effectDesired) && effectDesired,
                     "the deliberate SSR experiment reaches the real SettingParameter");
    int32_t ssrSamples = 32;
    require_lighting(ufr_lighting_generic_desired_int("ssrRayMarchingSampleCount", 32, ssrSamples) &&
                         ssrSamples == 64,
                     "effect level 2 raises SSR samples to the bounded cap");
    ssrSamples = 96;
    require_lighting(!ufr_lighting_generic_desired_int("ssrRayMarchingSampleCount", 96, ssrSamples) &&
                         ssrSamples == 96,
                     "SSR sample policy never lowers an existing higher value");
    unsetenv("UFR_EFFECTS");
    unsetenv("UFR_DISTANCE");
    unsetenv("UFR_SSR");
    unsetenv("UFR_SSR_UNSAFE_EXPERIMENT");
    int32_t asmTileDesired = 128;
    require_lighting(!ufr_lighting_generic_desired_int(
                         "asmShadowMapTileResolution", 128, asmTileDesired) && asmTileDesired == 128,
                     "the native ASM shadow tile remains read-only until a compatible pass is verified");
    asmTileDesired = 512;
    require_lighting(!ufr_lighting_generic_desired_int(
                         "asmShadowMapTileResolution", 512, asmTileDesired) && asmTileDesired == 512,
                     "an existing higher ASM shadow tile remains untouched");
    g_lightingPipelineObject = reinterpret_cast<void*>(0x3001);
    g_lightingSettingsObject = reinterpret_cast<void*>(0x3002);
    g_lightingCurrentPipelineMethod = reinterpret_cast<const MethodInfo*>(0x1005);
    g_lightingSettingParametersMethod = reinterpret_cast<const MethodInfo*>(0x1006);
    g_csmTileObservation = {true, 4096, since_start()};
    ufr_lighting_refresh_objects(); // mock returns a managed exception
    require_lighting(!g_lightingPipelineObject && !g_lightingSettingsObject && !g_csmTileObservation.valid,
                     "failed current-pipeline lookup invalidates old settings and CSM readiness");
    UFRLightingGenericEntry csmTile("csmShadowMapTileResolution");
    csmTile.markFeatureDirtyMethod = g_dirtyMethod;
    auto* wrapperA = reinterpret_cast<Il2CppObject*>(0x4001);
    auto* wrapperB = reinterpret_cast<Il2CppObject*>(0x4002);
    g_dirtyThrows = true;
    require_lighting(!ufr_lighting_mark_generic_dirty(csmTile, wrapperA) && !ufr_csm_dirty_ready(wrapperA),
                     "a real dirty exception blocks that CSM wrapper");
    g_dirtyThrows = false;
    require_lighting(ufr_lighting_mark_generic_dirty(csmTile, wrapperB) &&
                     ufr_csm_dirty_ready(wrapperB) && !ufr_csm_dirty_ready(wrapperA),
                     "successful pipeline B cannot authorize still-failed pipeline A");
    require_lighting(ufr_lighting_mark_generic_dirty(csmTile, wrapperA) && ufr_csm_dirty_ready(wrapperA),
                     "only successful notification on A clears its own failure");
    entry.wrapperIsValueType = true;
    requested = false;
    require_lighting(!ufr_lighting_invoke_scalar_override(
                         entry, reinterpret_cast<Il2CppObject*>(&g_actualBox), UFR_PRECISION_BOOL, &requested),
                     "boxed value-type wrappers are rejected instead of mutating a copy");

    return 0;
}
