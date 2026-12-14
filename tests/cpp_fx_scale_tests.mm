#define UFR_TESTING 1
#define UFR_CPP_SPATIAL_TEST_API 1
#define UFR_CPP_NATIVE_EVIDENCE_API 1
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <atomic>
#include <limits.h>
#include <objc/runtime.h>
#include "fixture_temp_directory.hpp"

// Exercise the production controller and original managed setter while its
// GPU helpers are explicit CPU API doubles. The separate native/Spatial helper
// fixtures verify resource ownership and GPU-call order. No GPU is created here.
static std::atomic<uint64_t> g_ufr_cpp_spatial_generation{0}, g_ufr_cpp_evidence_generation{0};
static std::atomic<bool> g_ufr_cpp_spatial_failed{false};
static NSString* continuousTag = nil;
static bool persistentArm = false;
static unsigned persistentArmCalls = 0, mockedBundleReads = 0;
static NSString* test_bundle_identifier(id, SEL) { ++mockedBundleReads; return @"com.gryphline.endfield.ios"; }
static bool nativeArm = false;
static double nativeNotBefore = 0, nativeUntil = 0;
static void ufr_cpp_spatial_arm(NSString* tag, unsigned frames, double, double)
{ persistentArm = false; continuousTag = nil; g_ufr_cpp_spatial_generation.store(tag && frames ? 1 : 0); g_ufr_cpp_spatial_failed.store(false); }
static void ufr_cpp_spatial_arm_continuous(NSString* tag, double, double)
{ persistentArm = false; continuousTag = [tag copy]; g_ufr_cpp_spatial_generation.store(tag ? 2 : 0); }
[[maybe_unused]] static void ufr_cpp_spatial_arm_persistent(NSString* tag, double)
{ ++persistentArmCalls; persistentArm = tag != nil; continuousTag = [tag copy]; g_ufr_cpp_spatial_generation.store(tag ? 3 : 0); }
static NSDictionary* ufr_cpp_spatial_continuous_status()
{ return continuousTag ? @{@"tag": continuousTag, @"persistent": @(persistentArm)} : nil; }
static bool ufr_cpp_spatial_failed() { return g_ufr_cpp_spatial_failed.load(); }
static void ufr_cpp_spatial_created(id) {}
static void ufr_cpp_spatial_drawable(id) {}
static void ufr_cpp_spatial_before_render(id, MTLRenderPassDescriptor*) {}
static void ufr_cpp_spatial_begin(id, id, MTLRenderPassDescriptor*) {}
static void ufr_cpp_spatial_aux_begin(id, id) {}
static void ufr_cpp_spatial_aux_end(id) {}
static void ufr_cpp_spatial_end(id, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) {}
static id<MTLTexture> ufr_cpp_spatial_fragment(id, id<MTLTexture> texture, NSUInteger) { return texture; }
static bool ufr_cpp_spatial_fragments(id, const id<MTLTexture> __unsafe_unretained*, NSRange,
                                    id<MTLTexture> __unsafe_unretained*, size_t) { return false; }
static void ufr_cpp_spatial_fragment_applied(id, id<MTLTexture>, NSUInteger) {}
static void ufr_cpp_spatial_commit(id) {}
static void ufr_cpp_spatial_set_dimensions(NSUInteger, NSUInteger, NSUInteger, NSUInteger) {}
static bool ufr_cpp_spatial_evidence_textures(id, id<MTLTexture>*, id<MTLTexture>*, id<MTLTexture>*) { return false; }
static void ufr_cpp_spatial_evidence_arm(NSString* tag, double, double)
{ g_ufr_cpp_evidence_generation.store(tag ? 1 : 0); }
static bool ufr_cpp_spatial_poison_output(id, id<MTLTexture>) { return true; }
static void ufr_cpp_spatial_evidence_commit(id) {}
static void ufr_cpp_native_evidence_commit(id) {}
static bool ufr_cpp_native_evidence_requested();
static void ufr_cpp_native_evidence_note_final(id, id<MTLTexture>, id<MTLTexture>, NSDictionary*) {}
static void ufr_cpp_native_pixels_arm(NSString* tag, double notBefore, double until)
{ nativeArm = tag != nil; nativeNotBefore = notBefore; nativeUntil = until; }
#include "../UnityFPSResolutionUnlocker.mm"
static bool ufr_cpp_native_evidence_requested()
{ return nativeArm && !g_probeInternal && !ufr_runtime_stopping() && since_start() >= nativeNotBefore && since_start() <= nativeUntil; }

static unsigned char cameraObject, pipelineObject, settingsObject, displayObject;
static unsigned char methodTokens[20];
static int32_t actualWidth = 3024, actualHeight = 1890, renderPath = 0;
static int32_t displayHeight = 1890;
static int32_t mockHGAntialiasing = 4;
static unsigned hgAASetterCalls = 0;
static float sharedScale = 1.2f;
static unsigned setterCalls = 0;
static void* forwardedSelf = nullptr;
static const MethodInfo* forwardedMethod = nullptr;
static bool setterThrows = false;
static bool overrideRemappedScale = false, remapReturnsNull = false, remapThrows = false;
static float remappedScale = 2.0f / 3.0f;
static bool mockCppRenderPath = true;
static float mockGlobalMipBias = NAN;
static float mockExpectedGlobalMipBias = 0;
static int mockGlobalCBCallOrder = 0;
static bool mockGlobalSawTarget = false;

static const MethodInfo* token(unsigned index)
{ return reinterpret_cast<const MethodInfo*>(&methodTokens[index]); }
static Il2CppObject* box(void* value)
{ return reinterpret_cast<Il2CppObject*>(value); }
static void require(bool ok, const char* message)
{
    if (!ok) { fprintf(stderr, "FAIL: %s (sharedScale=%.9f)\n", message, sharedScale); exit(1); }
}
static void original_setter(void* self, float value, const MethodInfo* method)
{
    ++setterCalls; sharedScale = value; forwardedSelf = self; forwardedMethod = method;
}
static float original_getter(void*, const MethodInfo*) { return sharedScale; }
static bool original_cpp_render_path(const MethodInfo*) { return mockCppRenderPath; }
static void mock_global_mip_bias_setter(void*, float value, const MethodInfo*)
{
    require(mockGlobalCBCallOrder == 0, "Global CB target is written before the original CB update");
    mockGlobalMipBias = value;
    mockGlobalCBCallOrder = 1;
}
static float mock_global_mip_bias_getter(void*, const MethodInfo*)
{
    require(mockGlobalCBCallOrder == 2, "Global CB readback happens after the original CB update");
    mockGlobalCBCallOrder = 3;
    return mockGlobalMipBias;
}
static void mock_global_cb(void* self, void* cb, void* basicTransformConstants,
                           const void* preTransform, const MethodInfo*)
{
    require(self == &cameraObject && cb && basicTransformConstants && preTransform,
            "Global CB ABI forwards the three data arguments as addresses");
    require(mockGlobalCBCallOrder == 1, "original Global CB observes the scalar write in the same call");
    mockGlobalSawTarget = std::fabs(mockGlobalMipBias - mockExpectedGlobalMipBias) < 1.e-6f;
    mockGlobalCBCallOrder = 2;
}
static Il2CppObject* managed_invoke(const MethodInfo* method, void* self,
                                  void** args, Il2CppObject** exception)
{
    *exception = nullptr;
    if (method == token(0)) return box(&cameraObject);
    if (method == token(1)) return box(&cameraObject);
    if (method == token(2)) return box(&pipelineObject);
    if (method == token(3)) return box(&settingsObject);
    if (method == token(4)) return box(&renderPath);
    if (method == token(5) || method == token(7)) return box(&actualWidth);
    if (method == token(6) || method == token(8)) return box(&actualHeight);
    if (method == token(9)) {
        if (setterThrows) { *exception = box(&methodTokens[15]); return nullptr; }
        ufr_precision_scale_setter_hook(self, *static_cast<float*>(args[0]), method);
        return nullptr;
    }
    if (method == token(10)) {
        ufr_precision_scale_setter_hook(&cameraObject, *static_cast<float*>(args[1]), token(9));
        return nullptr;
    }
    if (method == token(11)) return box(&displayObject);
    if (method == token(12)) return box(&displayHeight);
    if (method == token(13)) {
        require(self == &pipelineObject, "effective scale is read from the current pipeline instance");
        if (remapThrows) { *exception = box(&methodTokens[15]); return nullptr; }
        if (remapReturnsNull) return nullptr;
        return box(overrideRemappedScale ? &remappedScale : &sharedScale);
    }
    if (method == token(16)) return box(&mockHGAntialiasing);
    if (method == token(17)) {
        mockHGAntialiasing = *static_cast<int32_t*>(args[0]);
        ++hgAASetterCalls;
        return nullptr;
    }
    return nullptr;
}
static bool fxLuaGCActive = false;
static unsigned fxRawLuaCalls = 0;
static Il2CppObject* fx_gc_invoke(const MethodInfo*, void*, void**, Il2CppObject** exception)
{
    *exception = nullptr;
    return reinterpret_cast<Il2CppObject*>(&fxLuaGCActive);
}

// File-only startup must run the real initializer, rather than injecting the
// Display methods the controller needs. Only the external IL2CPP registry is a
// fixture; no fixture method has a native entry or installs a hook.
static void initialize_file_control_metadata()
{
    static unsigned char registry[6];
    f_domain_get = [] { return reinterpret_cast<Il2CppDomain*>(&registry[0]); };
    f_domain_get_assemblies = [](Il2CppDomain*, size_t* count) {
        static const Il2CppAssembly* assemblies[] = {
            reinterpret_cast<const Il2CppAssembly*>(&registry[1])};
        *count = 1; return assemblies;
    };
    f_assembly_get_image = [](const Il2CppAssembly*) {
        return reinterpret_cast<const Il2CppImage*>(&registry[2]);
    };
    f_image_get_name = [](const Il2CppImage*) { return "Fixture.CoreModule"; };
    f_class_from_name = [](const Il2CppImage*, const char* ns, const char* name) -> Il2CppClass* {
        if (!strcmp(ns, "Beyond.Scripts.Quality.Components") && !strcmp(name, "RenderingScaleQualityPC"))
            return reinterpret_cast<Il2CppClass*>(&registry[3]);
        if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Display"))
            return reinterpret_cast<Il2CppClass*>(&registry[4]);
        return nullptr;
    };
    f_class_get_methods = [](Il2CppClass* cls, void** iterator) -> const MethodInfo* {
        if (cls != reinterpret_cast<Il2CppClass*>(&registry[4])) return nullptr;
        uintptr_t index = reinterpret_cast<uintptr_t>(*iterator);
        *iterator = reinterpret_cast<void*>(index + 1);
        return index < 2 ? token(11 + (unsigned)index) : nullptr;
    };
    f_method_get_name = [](const MethodInfo* method) {
        return method == token(11) ? "get_main" : "get_renderingHeight";
    };
    f_method_get_flags = [](const MethodInfo* method, uint32_t* implementation) -> uint32_t {
        *implementation = 0; return method == token(11) ? 0x10u : 0u;
    };
    f_method_get_param_count = [](const MethodInfo*) -> uint32_t { return 0; };
    f_method_get_param = [](const MethodInfo*, uint32_t) -> const Il2CppType* { return nullptr; };
    f_method_get_return_type = [](const MethodInfo* method) {
        return reinterpret_cast<const Il2CppType*>(method);
    };
    f_type_get_type = [](const Il2CppType* type) {
        return type == reinterpret_cast<const Il2CppType*>(token(11)) ? UFR_PRECISION_CLASS : UFR_PRECISION_INT;
    };
    require(ufr_precision_initialize(), "production initializer accepts a loaded registry");
}

static void write_request(NSString* scale, double duration = 5, NSString* tag = @"scale_fixture", NSDictionary* extra = nil)
{
    NSMutableDictionary* request = [@{@"scale": scale, @"tag": tag,
                                     @"durationSeconds": @(duration), @"frames": @1} mutableCopy];
    if (extra) [request addEntriesFromDictionary:extra];
    NSData* data = [NSJSONSerialization dataWithJSONObject:request options:0 error:nullptr];
    const char* path = getenv("UFR_CPP_FX_REQUEST");
    require(path && data && [data writeToFile:[NSString stringWithUTF8String:path] atomically:YES],
            "isolated request is written");
}
static void tick(void)
{
    g_precisionLastApply = -1000.0;
    ufr_precision_tick();
}
int main(int argc, char** argv)
{
    @autoreleasepool {
        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        require(std::fabs(ufr_precision_mip_bias_for_scale(1.0f) - 0.0f) < 1.e-6f,
                "native render scale keeps zero mip bias");
        require(std::fabs(ufr_precision_mip_bias_for_scale(.75f) - std::log2(.75f)) < 1.e-6f,
                "75 percent render scale uses the negative log2 mip bias");
        require(std::fabs(ufr_precision_mip_bias_for_scale(.5f) + 1.0f) < 1.e-6f,
                "50 percent render scale clamps at the supported negative mip bias limit");
        require(std::fabs(ufr_precision_mip_bias_for_scale(1.2f) - 0.0f) < 1.e-6f,
                "supersampled render scale does not select a positive mip bias");
        require(ufr_precision_target_antialiasing(0) == 2,
                "off mode selects temporal antialiasing instead of leaving the game default");
        require(ufr_precision_target_antialiasing(1) == 4,
                "Spatial mode stays on pure MetalFX Spatial because AA6 double-scales");
        require(ufr_precision_target_antialiasing(2) == 8,
                "Temporal mode selects native MetalFX Temporal");
        require(std::fabs(ufr_precision_mip_bias_for_mode(.75f, 4) - (0.5f * std::log2(.75f))) < 1.e-6f,
                "pure Spatial uses the half-strength mip bias at 75 percent");
        require(std::fabs(ufr_precision_mip_bias_for_mode(.75f, 6) - std::log2(.75f)) < 1.e-6f,
                "temporal Spatial uses the full mip bias at 75 percent");
        require(std::fabs(ufr_precision_mip_bias_for_mode(.67f, 4) - (0.5f * std::log2(.67f))) < 1.e-6f,
                "pure Spatial keeps the half-strength rule across the 67 percent tier");
        require(std::fabs(ufr_precision_mip_bias_for_mode(.75f, 8) - std::log2(.75f)) < 1.e-6f,
                "native MetalFX Temporal uses the full mip bias at 75 percent");
        unsetenv("UFR_METALFX_MIP_BIAS_OFFSET");
        require(std::fabs(ufr_precision_effective_mip_bias(.90f, 8) - std::log2(.90f)) < 1.e-6f,
                "default effective mip bias preserves the production temporal rule");
        setenv("UFR_METALFX_MIP_BIAS_OFFSET", "-0.5", 1);
        require(std::fabs(ufr_precision_effective_mip_bias(.90f, 8) - (std::log2(.90f) - 0.5f)) < 1.e-6f,
                "mip bias offset selects the middle temporal comparison");
        setenv("UFR_METALFX_MIP_BIAS_OFFSET", "-1.0", 1);
        require(std::fabs(ufr_precision_effective_mip_bias(.90f, 8) - (std::log2(.90f) - 1.0f)) < 1.e-6f,
                "mip bias offset selects the log2 scale minus one comparison");
        unsetenv("UFR_METALFX_MIP_BIAS_OFFSET");
        f_runtime_invoke = managed_invoke;
        f_object_unbox = [](Il2CppObject* value) { return static_cast<void*>(value); };
        g_precisionHGAAGetterMethod = token(16);
        g_precisionHGAASetterMethod = token(17);
        mockHGAntialiasing = 4;
        hgAASetterCalls = 0;
        require(!ufr_precision_sync_hg_antialiasing(&cameraObject, 4, 4) &&
                hgAASetterCalls == 0,
                "stable antialiasing does not invoke the managed setter");
        require(ufr_precision_sync_hg_antialiasing(&cameraObject, 4, 2),
                "antialiasing state change invokes the managed setter");
        require(mockHGAntialiasing == 2 && hgAASetterCalls == 1,
                "antialiasing changes through the managed setter exactly once");
        require(!ufr_precision_sync_hg_antialiasing(&cameraObject, 2, 2) &&
                hgAASetterCalls == 1,
                "repeated apply after convergence is idempotent");
        g_precisionHGAAGetterMethod = nullptr;
        g_precisionHGAASetterMethod = nullptr;
        g_precisionLastHGAA = -1;
        g_precisionLastRequestedHGAA = -1;
        f_runtime_invoke = managed_invoke;
        f_object_unbox = [](Il2CppObject* value) { return static_cast<void*>(value); };
        g_precisionStatusWritten = true;
        g_precisionStatusQueued.store(false);
        bool fileStartup = argc > 1 && (!strcmp(argv[1], "--file-control") || !strcmp(argv[1], "--file-disabled"));
        if (fileStartup) initialize_file_control_metadata();
        g_precisionReady.store(true);
        g_precisionCameraMainMethod = token(0);
        g_precisionHGTryGetMethod = token(1);
        g_precisionHGCurrentPipelineMethod = token(2);
        g_precisionHGSettingParametersMethod = token(3);
        g_precisionHGRenderPathGetterMethod = token(4);
        g_precisionHGActualWidthGetterMethod = token(5);
        g_precisionHGActualHeightGetterMethod = token(6);
        g_precisionScreenWidthGetterMethod = token(7);
        g_precisionScreenHeightGetterMethod = token(8);
        g_precisionCameraSetScaleMethod = token(9);
        g_precisionBridgeScaleMethod = token(10);
        g_precisionLiveHGCamera = &cameraObject;
        g_precisionOriginalScaleSetter = reinterpret_cast<void*>(original_setter);
        g_precisionOriginalMobileScaleGetter = reinterpret_cast<void*>(original_getter);
        g_precisionOriginalPCScaleGetter = reinterpret_cast<void*>(original_getter);
        g_precisionOriginalTAAUScaleGetter = reinterpret_cast<void*>(original_getter);
        g_precisionOriginalTAAUScaleSetter = reinterpret_cast<void*>(original_setter);
#ifdef UFR_CPP_FX_RESEARCH_CONTROLLER
        if (!fileStartup) {
            g_precisionCppDisplayMainMethod = token(11);
            g_precisionCppDisplayHeightMethod = token(12);
        }
        g_precisionHGRemappedScaleGetterMethod = token(13);
#endif
        bool disabled = argc > 1 && (!strcmp(argv[1], "--disabled") || !strcmp(argv[1], "--file-disabled"));
        bool stopped = argc > 1 && strcmp(argv[1], "--stopped") == 0;
        bool observing = argc > 1 && strcmp(argv[1], "--observing") == 0;
        bool managedPath = argc > 1 && strcmp(argv[1], "--managed-path") == 0;
        g_precisionOriginalCppRenderPath = reinterpret_cast<void*>(original_cpp_render_path);
        if (managedPath) {
            g_precisionCppRenderPathCalls.store(0);
            g_precisionCppRenderPathForcedFalse.store(0);
            g_precisionCppRenderPathDeferredForScene.store(0);
            g_precisionLastObservedCppRenderPath.store(-1);
            g_precisionCppRenderPathOverrideLogged = false;
            g_ufrActive3DSceneReady.store(false, std::memory_order_release);
            g_ufrPCRuntimeMetalFXMode.store(2, std::memory_order_release);
            require(cfg_cpp_render_path_override() == 0,
                    "explicit cppRenderPath fixture reads the managed-path override");
            require(ufr_precision_cpp_render_path_getter_hook(token(18)) &&
                    g_precisionCppRenderPathCalls.load() == 1 &&
                    g_precisionCppRenderPathForcedFalse.load() == 0 &&
                    g_precisionCppRenderPathDeferredForScene.load() == 1 &&
                    g_precisionLastObservedCppRenderPath.load() == 1,
                    "login/title screen defers managed cppRenderPath override and preserves native C++ path");
            g_ufrActive3DSceneReady.store(true, std::memory_order_release);
            g_ufrPCRuntimeMetalFXMode.store(0, std::memory_order_release);
            require(ufr_precision_cpp_render_path_getter_hook(token(18)) &&
                    g_precisionCppRenderPathForcedFalse.load() == 0 &&
                    g_precisionCppRenderPathDeferredForScene.load() == 2,
                    "native TAAU mode stays on C++ OnePassDeferred even when cppRenderPath=0 is configured");
            g_ufrPCRuntimeMetalFXMode.store(2, std::memory_order_release);
            require(!ufr_precision_cpp_render_path_getter_hook(token(18)) &&
                    g_precisionCppRenderPathCalls.load() == 3 &&
                    g_precisionCppRenderPathForcedFalse.load() == 1 &&
                    g_precisionLastObservedCppRenderPath.load() == 1 &&
                    g_ufr_cpp_spatial_generation.load() == 0,
                    "active 3D scene with MetalFX Temporal forces managed RenderGraph false and disarms Spatial");
            g_precisionLastApply = 42.0;
            g_precisionStatusQueued.store(false, std::memory_order_release);
            require(!ufr_precision_cpp_render_path_getter_hook(token(18)) &&
                    g_precisionCppRenderPathCalls.load() == 4 &&
                    g_precisionCppRenderPathForcedFalse.load() == 2 &&
                    g_precisionLastApply == 42.0 &&
                    !g_precisionStatusQueued.load(std::memory_order_acquire),
                    "steady-state managed cppRenderPath calls do not re-trigger per-frame disarm or status spam");
            g_ufrPCRuntimeMetalFXMode.store(-1, std::memory_order_release);
            puts("PASS: explicit cppRenderPath=0 defers on login/TAAU, selects managed RenderGraph for Temporal in 3D scene, and disarms CPP Spatial research");
            return 0;
        }
        require(cfg_cpp_render_path_override() == -1,
                "unset cppRenderPath keeps the package default native path");
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == (observing ? .5f : 1.2f), "no request preserves production or observe-only policy");
        write_request(@"two_thirds");
        if (stopped) g_ufrTerminating.store(true);
        tick();
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        if (disabled || stopped || observing) {
            require(sharedScale == (stopped || observing ? .5f : 1.2f),
                    "disabled research, observe-only or termination cannot activate lower scene scale");
            puts("PASS: default/termination preserve original rendering policy");
            return 0;
        }
        require(sharedScale == 2.0f / 3.0f,
                "explicit bounded CPP request reaches real scale setter despite precision force");
        require(forwardedSelf == &cameraObject && forwardedMethod == token(9) && setterCalls > 1,
                "setter preserves real instance, MethodInfo and call path");
        require(ufr_precision_mobile_scale_getter_hook(&cameraObject, token(9)) == sharedScale &&
                ufr_precision_pc_scale_getter_hook(&cameraObject, token(9)) == sharedScale &&
                ufr_precision_taau_scale_getter_hook(&cameraObject, token(9)) == sharedScale,
                "mobile, PC and TAAU requests cannot contradict active native scene scale");
        require(actualWidth == 3024 && actualHeight == 1890,
                "experiment does not change Screen, camera size or pointer coordinates");
        // Simulate expiration, without sleeping or submitting any GPU work.
        g_startTS.tv_sec -= 60;
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == 1.2f, "deadline restores normal scale even before next periodic tick");
        tick();
        write_request(@"two_thirds", 31); tick();
        require(sharedScale == 1.2f, "requests beyond bounded duration fail closed");

        g_ufrPCRuntimeMetalFXMode.store(2, std::memory_order_release);
        g_ufrPCRuntimeRenderScale.store(75, std::memory_order_release);
        g_precisionLastHGRenderingScale = NAN;
        g_precisionLastSelectedScale = 1.2f;
        require(std::fabs(ufr_precision_selected_scale(1.2f) - .75f) < 1.e-6f,
                "Temporal mode applies the configured 75 percent input scale");
        require(std::fabs(ufr_precision_global_mip_bias_scale() - .75f) < 1.e-6f &&
                std::fabs(ufr_precision_mip_bias_for_mode(.75f, 8) - std::log2(.75f)) < 1.e-6f,
                "Temporal mode keeps Global CB mip bias aligned with the real input scale");
        g_precisionOriginalHGGlobalCB = reinterpret_cast<void*>(mock_global_cb);
        g_precisionHGGlobalMipBiasSetter = reinterpret_cast<void*>(mock_global_mip_bias_setter);
        g_precisionHGGlobalMipBiasGetter = reinterpret_cast<void*>(mock_global_mip_bias_getter);
        g_precisionHGGlobalMipBiasSetterMethod = token(9);
        g_precisionHGGlobalMipBiasGetterMethod = token(9);
        mockExpectedGlobalMipBias = std::log2(.75f);
        alignas(16) unsigned char globalConstants[64] = {};
        alignas(16) unsigned char basicTransformConstants[64] = {};
        alignas(16) unsigned char preTransform[64] = {};
        ufr_precision_hg_global_cb_hook(&cameraObject, globalConstants,
                                        basicTransformConstants, preTransform, token(9));
        require(mockGlobalCBCallOrder == 3 && mockGlobalSawTarget &&
                std::fabs(g_precisionTargetHGGlobalMipBias - std::log2(.75f)) < 1.e-6f,
                "Global CB hook writes and reads back the scalar before submission");
        ufr_precision_write_status();
        NSString* statusPath = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-render-precision.status.json"];
        NSData* statusData = [NSData dataWithContentsOfFile:statusPath];
        NSDictionary* status = statusData
            ? [NSJSONSerialization JSONObjectWithData:statusData options:0 error:nullptr] : nil;
        NSNumber* statusTarget = status[@"targetHGGlobalMipBias"];
        NSNumber* statusLive = status[@"liveHGGlobalCBReadback"];
        NSNumber* statusOffset = status[@"mipBiasOffset"];
        NSNumber* statusEffective = status[@"mipBiasEffective"];
        require([status[@"globalMipBiasWrites"] unsignedLongLongValue] >= 1 &&
                statusTarget && statusLive &&
                std::fabs(statusTarget.floatValue - std::log2(.75f)) < 1.e-6f &&
                std::fabs(statusLive.floatValue - std::log2(.75f)) < 1.e-6f &&
                statusOffset && std::fabs(statusOffset.floatValue) < 1.e-6f &&
                statusEffective && std::fabs(statusEffective.floatValue - std::log2(.75f)) < 1.e-6f,
                "status JSON publishes Global CB target, live readback, effective bias and write count");
        require([status[@"targetHGAntialiasing"] intValue] == 8 &&
                [status[@"targetHGAntialiasingName"] isEqualToString:@"MetalFXTemporal"] &&
                [status[@"targetHGAntialiasingIsTemporal"] boolValue] &&
                ![status[@"taaQualityLevelAvailable"] boolValue] &&
                [status[@"taaQualityLevel"] isKindOfClass:[NSNull class]] &&
                [status[@"mipBiasSourceMode"] intValue] == 2 &&
                [status[@"mipBiasRule"] isEqualToString:@"log2(scale) + UFR_METALFX_MIP_BIAS_OFFSET for temporal AA paths"],
                "status JSON publishes AA target, temporal state, unavailable TAA quality and mip-bias rule");
        for (int percent : {100, 75, 67, 59, 50}) {
            g_ufrPCRuntimeRenderScale.store(percent, std::memory_order_release);
            const float expectedScale = ufr_pc_render_scale_ratio(percent, false);
            require(std::fabs(ufr_precision_selected_scale(1.2f) - expectedScale) < 1.e-6f &&
                    std::fabs(ufr_precision_global_mip_bias_scale() - expectedScale) < 1.e-6f &&
                    std::fabs(ufr_precision_mip_bias_for_mode(expectedScale, 8) -
                              (expectedScale < 1.0f ? std::log2(expectedScale) : 0.0f)) < 1.e-6f,
                    "MetalFX Temporal applies every configured input tier and full temporal mip bias");
        }
        g_ufrPCRuntimeRenderScale.store(75, std::memory_order_release);
        g_ufrPCRuntimeMetalFXMode.store(1, std::memory_order_release);
        require(std::fabs(ufr_precision_selected_scale(1.2f) - .75f) < 1.e-6f,
                "Spatial mode keeps the configured MetalFX input scale");
        g_ufrPCRuntimeMetalFXMode.store(0, std::memory_order_release);
        g_precisionLastSelectedScale = 1.2f;
        g_precisionCppResearchUntil.store(since_start() + 30.0, std::memory_order_release);
        g_precisionCppResearchPersistent.store(true, std::memory_order_release);
        require(std::fabs(ufr_precision_selected_scale(1.2f) - .75f) < 1.e-6f,
                "an explicit native TAAU choice takes precedence over a legacy research scale");
        ufr_precision_cpp_research_tick();
        require(!ufr_precision_cpp_research_active() &&
                !g_precisionCppResearchPersistent.load(std::memory_order_acquire),
                "an explicit native TAAU choice clears the old persistent CPP Spatial request");
        require(std::fabs(ufr_precision_global_mip_bias_scale() - .75f) < 1.e-6f &&
                std::fabs(ufr_precision_mip_bias_for_mode(.75f, 2) - std::log2(.75f)) < 1.e-6f,
                "low-scale native TAAU uses the full temporal Global CB mip bias");
        for (int percent : {75, 67, 59, 50, 100, -1}) {
            g_ufrPCRuntimeRenderScale.store(percent, std::memory_order_release);
            const float expectedScale = percent > 0
                ? (percent == 100 ? 1.2f : ufr_pc_render_scale_ratio(percent, true)) : 1.2f;
            ufr_precision_scale_setter_hook(&cameraObject, 1.2f, token(9));
            require(std::fabs(sharedScale - expectedScale) < 1.e-6f,
                    "HG scale setter applies the literal TAAU ratio or package maximum");
            mockGlobalCBCallOrder = 0;
            mockExpectedGlobalMipBias = expectedScale < 1.0f ? std::log2(expectedScale) : 0.f;
            ufr_precision_hg_global_cb_hook(&cameraObject, globalConstants,
                                            basicTransformConstants, preTransform, token(9));
            require(mockGlobalSawTarget && mockGlobalCBCallOrder == 3,
                    "Global CB receives full TAAU bias and clears it when scale returns to native");
        }
        g_precisionOriginalHGGlobalCB = nullptr;
        g_precisionHGGlobalMipBiasSetter = nullptr;
        g_precisionHGGlobalMipBiasGetter = nullptr;
        g_precisionHGGlobalMipBiasSetterMethod = nullptr;
        g_precisionHGGlobalMipBiasGetterMethod = nullptr;
        g_ufrPCRuntimeMetalFXMode.store(-1, std::memory_order_release);
        g_ufrPCRuntimeRenderScale.store(-1, std::memory_order_release);
        write_request(@"two_thirds", 5, @"../escape"); tick();
        require(sharedScale == 1.2f, "invalid tag cannot activate research");
        // The actual engine helper, rather than Display.renderingHeight, is
        // the authority for remapping. A raw setter value can succeed while
        // system dimensions/orientation yield a different effective scale.
        overrideRemappedScale = true;
        for (float mismatch : {.5f, 1.0f, 1.2f, NAN, INFINITY}) {
            remappedScale = mismatch;
            write_request(@"two_thirds", 5, @"remap_mismatch",
                          @{@"fx": @"spatial", @"continuous": @1, @"persistent": @1}); tick();
            require(sharedScale == 1.2f && !ufr_precision_cpp_research_active() &&
                    !persistentArm && !g_ufr_cpp_spatial_generation.load(),
                    "nonexact or nonfinite engine scale restores the actual setter without arming Spatial");
        }
        overrideRemappedScale = false;
        for (unsigned failure = 0; failure < 3; ++failure) {
            g_precisionHGRemappedScaleGetterMethod = failure == 0 ? nullptr : token(13);
            remapReturnsNull = failure == 1; remapThrows = failure == 2;
            write_request(@"two_thirds", 5, @"remap_unavailable", @{@"fx": @"spatial"}); tick();
            require(sharedScale == 1.2f && !ufr_precision_cpp_research_active() &&
                    !g_ufr_cpp_spatial_generation.load(),
                    "missing, null or throwing effective scale getter cannot arm reduced rendering");
            write_request(@"native"); tick();
            require(sharedScale == 1.2f, "native cancellation does not depend on the effective scale getter");
        }
        remapReturnsNull = remapThrows = false;
        g_precisionHGRemappedScaleGetterMethod = token(13);
        displayHeight = 945;
        write_request(@"two_thirds"); tick();
        require(sharedScale == 2.0f / 3.0f && ufr_precision_cpp_research_active(),
                "logical Display height cannot reject a verified exact engine scale");
        write_request(@"native"); tick();
        require(sharedScale == 1.2f, "native restoration remains available after low logical display height");
        displayHeight = 1890; renderPath = 1;
        write_request(@"two_thirds"); tick();
        require(sharedScale == 1.2f, "unsupported native renderPath leaves production rendering intact");
        renderPath = 0; setterThrows = true;
        write_request(@"two_thirds"); tick();
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == 1.2f, "managed setter exception cannot leave an active research override");
        setterThrows = false;
        renderPath = 0; write_request(@"two_thirds"); tick();
        require(sharedScale == 2.0f / 3.0f, "later valid request is usable after rejection");
        write_request(@"native"); tick();
        require(sharedScale == 1.2f, "explicit native request restores through the original setter");
        for (NSDictionary* invalid : @[
            @{@"fx": @"temporal"}, @{@"fx": @1}, @{@"readback": @1},
            @{@"fx": @"spatial", @"readback": @2},
            @{@"fx": @"spatial", @"readback": @"1"}]) {
            write_request(@"two_thirds", 5, @"invalid_fx", invalid); tick();
            require(sharedScale == 1.2f && !g_ufr_cpp_spatial_generation.load() &&
                    !g_ufr_cpp_evidence_generation.load(), "invalid FX/readback requests cancel both arms and restore native policy");
        }
        write_request(@"native", 5, @"invalid_native_fx", @{@"fx": @"spatial"}); tick();
        require(sharedScale == 1.2f && !g_ufr_cpp_spatial_generation.load(), "native scale cannot arm the two-thirds graft");
        renderPath = 3;
        write_request(@"two_thirds", 3, @"spatial_minimum", @{@"fx": @"spatial", @"readback": @1}); tick();
        require(sharedScale == 2.0f / 3.0f && g_ufr_cpp_spatial_generation.load() &&
                g_ufr_cpp_evidence_generation.load(), "minimum three-second CPP request arms FX and readback after the same stabilization delay");
        // Simulated genuine-helper failure must restore all actual scale hooks
        // immediately, including before the controller's next periodic tick.
        g_ufr_cpp_spatial_failed.store(true);
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == 1.2f, "Spatial failure restores original resolution policy before the next tick");
        tick(); require(!ufr_precision_cpp_research_active(), "failed graft cannot leave reduced rendering active");
        write_request(@"native"); tick();
        require(!g_ufr_cpp_spatial_generation.load() && !g_ufr_cpp_evidence_generation.load(), "native restoration also disarms experimental GPU resources");

        write_request(@"two_thirds", 5, @"continuous_fixture", @{@"fx": @"spatial", @"continuous": @1}); tick();
        NSDictionary* continuous = ufr_cpp_spatial_continuous_status();
        require(sharedScale == 2.0f / 3.0f && g_ufr_cpp_spatial_generation.load() &&
                [continuous[@"tag"] isEqualToString:@"continuous_fixture"] && !g_ufr_cpp_evidence_generation.load(),
                "explicit continuous request selects real two-thirds scale and continuous arm without pixel instrumentation");
        for (NSDictionary* invalid : @[
            @{@"fx": @"spatial", @"continuous": @1, @"readback": @1},
            @{@"fx": @"spatial", @"continuous": @2},
            @{@"fx": @"spatial", @"continuous": @"1"},
            @{@"fx": @"none", @"continuous": @1}]) {
            write_request(@"two_thirds", 5, @"continuous_invalid", invalid); tick();
            require(sharedScale == 1.2f && !g_ufr_cpp_spatial_generation.load() &&
                    !g_ufr_cpp_evidence_generation.load() && !ufr_cpp_native_evidence_requested(),
                    "invalid continuous mode cancels all helpers and restores native scale");
        }
        write_request(@"native", 5, @"continuous_native_invalid", @{@"continuous": @1}); tick();
        require(sharedScale == 1.2f && !g_ufr_cpp_spatial_generation.load(),
                "continuous upscaling cannot be requested with native source resolution");
        write_request(@"two_thirds", 5, @"persistent_fixture",
                      @{@"fx": @"spatial", @"continuous": @1, @"persistent": @1}); tick();
        require(sharedScale == 2.0f / 3.0f && persistentArm &&
                g_ufr_cpp_spatial_generation.load() == 3,
                "explicit persistent request selects the persistent helper rather than a bounded arm");
        g_startTS.tv_sec -= 45; tick();
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == 2.0f / 3.0f && persistentArm &&
                g_ufr_cpp_spatial_generation.load() == 3 && ufr_precision_cpp_research_active() &&
                std::isfinite(g_precisionCppResearchUntil.load()),
                "persistent scene scale and one helper generation survive the ordinary 30-second deadline");
        write_request(@"native", 5, @"persistent_cancel"); tick();
        require(sharedScale == 1.2f && !persistentArm && !g_ufr_cpp_spatial_generation.load(),
                "explicit native request cancels persistent work and restores the actual managed setter");
        for (NSDictionary* invalid : @[
            @{@"fx": @"spatial", @"continuous": @1, @"persistent": @2},
            @{@"fx": @"spatial", @"continuous": @1, @"persistent": @"1"},
            @{@"fx": @"spatial", @"persistent": @1},
            @{@"fx": @"none", @"continuous": @1, @"persistent": @1},
            @{@"fx": @"spatial", @"continuous": @1, @"persistent": @1, @"readback": @1}]) {
            write_request(@"two_thirds", 5, @"persistent_invalid", invalid); tick();
            require(sharedScale == 1.2f && !persistentArm && !g_ufr_cpp_spatial_generation.load() &&
                    !g_ufr_cpp_evidence_generation.load() && !ufr_cpp_native_evidence_requested(),
                    "malformed or incompatible persistent requests cancel all helpers and restore native");
        }
        write_request(@"native", 5, @"persistent_native_invalid",
                      @{@"fx": @"spatial", @"continuous": @1, @"persistent": @1}); tick();
        require(sharedScale == 1.2f && !persistentArm && !g_ufr_cpp_spatial_generation.load(),
                "persistent upscaling cannot be requested with a native source");
        write_request(@"two_thirds", 5, @"persistent_failure",
                      @{@"fx": @"spatial", @"continuous": @1, @"persistent": @1}); tick();
        g_ufr_cpp_spatial_failed.store(true);
        ufr_precision_scale_setter_hook(&cameraObject, .5f, token(9));
        require(sharedScale == 1.2f, "persistent helper failure restores original scale before the periodic tick");
        tick();
        require(!persistentArm && !ufr_precision_cpp_research_active(),
                "persistent helper failure cannot leave an indefinite reduced-resolution arm");
        write_request(@"native", 5, @"native_pixels_fixture", @{@"fx": @"none", @"readback": @1, @"frames": @3}); tick();
        require(sharedScale == 1.2f && !g_ufr_cpp_spatial_generation.load() && !g_ufr_cpp_evidence_generation.load(),
                "native readback preserves real native scale and does not arm Spatial or poison instrumentation");
        g_startTS.tv_sec -= 3;
        require(ufr_cpp_native_evidence_requested(), "native pixel helper is armed after the same stabilization delay");
        write_request(@"native", 5, @"native_cancel"); tick();
        require(!ufr_cpp_native_evidence_requested(), "ordinary native restoration cancels the pixel helper");
        write_request(@"native", 5, @"native_pixels_fixture_2", @{@"readback": @1}); tick();
        g_startTS.tv_sec -= 3;
        require(ufr_cpp_native_evidence_requested(), "native pixel helper can be rearmed after cancellation");
        write_request(@"native", 5, @"native_pixels_bad", @{@"readback": @2}); tick();
        require(!ufr_cpp_native_evidence_requested() && sharedScale == 1.2f,
                "malformed new request cannot prolong a native pixel arm");
        NSDictionary* userOn = @{@"tag": @"settings_on", @"scale": @"two_thirds", @"fx": @"spatial",
                                 @"continuous": @1, @"persistent": @1, @"readback": @0,
                                 @"frames": @3, @"durationSeconds": @12};
        require(ufr_precision_cpp_apply_request(userOn, since_start()) && persistentArm &&
                sharedScale == 2.0f / 3.0f && actualWidth == 3024 && actualHeight == 1890,
                "settings ON uses the original exact-scale setter and persistent Spatial arm");
        require(ufr_precision_cpp_apply_request(@{@"tag": @"settings_off", @"scale": @"native", @"fx": @"none"}, since_start()) &&
                !persistentArm && !g_ufr_cpp_spatial_generation.load() && sharedScale == 1.2f,
                "settings OFF cancels GPU helpers and restores native through the original setter");
        actualWidth = 1920;
        require(!ufr_precision_cpp_apply_request(userOn, since_start()) && !persistentArm && sharedScale == 1.2f,
                "settings cannot bypass actual 3K output prerequisites");
        actualWidth = 3024;
        // Reproduce the startup callback scope: matching game bundle, loaded
        // persistent ON choice, real production tick, and internal probe guard.
        Method bundleMethod = class_getInstanceMethod(object_getClass([NSBundle mainBundle]), @selector(bundleIdentifier));
        IMP originalBundle = method_setImplementation(bundleMethod, (IMP)test_bundle_identifier);
        require(ufr_precision_cpp_enable_user_control(), "user settings controller is available for startup deferral fixture");
        g_fxChoiceLoaded = true; g_fxChoiceKnown = true; g_fxChoice = true; g_fxChoicePending = true;
        g_fgChoiceLoaded = true; // The unrelated Spatial fixture does not read the user's FG file.
        continuousTag = nil; persistentArm = false; persistentArmCalls = 0;
        g_ufr_cpp_spatial_generation.store(0); sharedScale = 1.2f;
        g_probeInternal++;
        ufr_fx_settings_tick();
        g_probeInternal--;
        fprintf(stderr,"startup deferral state: bundleReads=%u pending=%d armCalls=%u generation=%llu active=%d\n",
                mockedBundleReads,g_fxChoicePending,persistentArmCalls,(unsigned long long)g_ufr_cpp_spatial_generation.load(),ufr_precision_cpp_research_active());
        require(mockedBundleReads == 0 && g_fxChoicePending && sharedScale == 1.2f &&
                !persistentArm && persistentArmCalls == 0,
                "startup probe scope defers matching-bundle persisted FX choice without consuming or arming it");
        ufr_fx_settings_tick();
        require(mockedBundleReads > 0 && !g_fxChoicePending && sharedScale == 2.0f / 3.0f && persistentArm &&
                persistentArmCalls == 1 && g_ufr_cpp_spatial_generation.load() == 3,
                "first ordinary main-thread tick applies deferred choice and arms persistent Spatial exactly once");
        ufr_fx_settings_tick();
        require(persistentArmCalls == 1,
                "later ordinary tick does not rearm the already applied persistent choice");
        NSDictionary* fxStatus = [NSJSONSerialization JSONObjectWithData:
            [NSData dataWithContentsOfFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-fx-settings.status.json"]]
            options:0 error:nullptr];
        require([fxStatus[@"pid"] intValue] == getpid() &&
                [fxStatus[@"sourceSHA256"] isEqualToString:@UFR_BUILD_SOURCE_SHA] &&
                fxStatus[@"frameGenerationControllerMode"] && fxStatus[@"frameGenerationPending"],
                "settings status carries build identity and distinct controller fields");
        NSString* requestPath = [NSString stringWithUTF8String:getenv("UFR_CPP_FX_REQUEST")];
        char resolvedDirectory[PATH_MAX];
        require(realpath(requestPath.stringByDeletingLastPathComponent.fileSystemRepresentation, resolvedDirectory),
                "resolve the isolated fixture directory without symlink aliases");
        NSString* fixtureDirectory = [NSString stringWithUTF8String:resolvedDirectory];
        NSString* fgPath = [fixtureDirectory stringByAppendingPathComponent:@"fg-choice-fixture.json"];
        require(ufr_fg_runtime_set_mode(0), "fixture starts with the product controller off");
        g_ufrTerminating.store(true);
        require(ufr_fg_settings_save_choice(fgPath, true),
                "an accepted preference write is shown even when shutdown rejects the live override");
        bool savedChoice = false;
        require(ufr_fg_preference_load(fgPath, &savedChoice) && savedChoice &&
                g_fgChoiceKnown && g_fgChoicePending && ufr_fg_settings_desired() && ufr_fg_runtime_mode_override() == 0 &&
                [g_fgChoiceError isEqualToString:@"runtime-override-rejected"],
                "readback preserves the saved request and reports the live override separately");
        g_fgChoiceLoaded = false;
        ufr_fg_settings_load_choice(fgPath);
        require(!g_fgChoiceLoaded && ufr_fg_runtime_mode_override() == 0,
                "startup settings loader does not consume the preference during termination");
        g_ufrTerminating.store(false);
        g_fgChoiceKnown = false;
        g_fgChoicePending = false;
        g_fgChoiceError = nil;
        require(ufr_fg_runtime_set_mode(2) && ufr_fg_settings_desired() && cfg_fg() == 2,
                "auto remains the controller mode before loading a saved override");
        ufr_fg_settings_load_choice(fgPath);
        require(g_fgChoiceLoaded && g_fgChoiceKnown && !g_fgChoicePending && !g_fgChoiceError &&
                ufr_fg_runtime_mode_override() == 1,
                "reopening the saved preference applies it through the runtime setter");
        NSString* unavailable = [fixtureDirectory stringByAppendingPathComponent:@"missing-dir/fg.json"];
        require(!ufr_fg_settings_save_choice(unavailable, false) &&
                ufr_fg_runtime_mode_override() == 1 && ufr_fg_settings_desired() &&
                [g_fgChoiceError isEqualToString:@"preference-save-failed"],
                "a failed disk write preserves the current request");
        require(ufr_fg_settings_save_choice(fgPath, false) && !ufr_fg_settings_desired() &&
                !g_fgChoicePending && !g_fgChoiceError && ufr_fg_runtime_mode_override() == 0 &&
                ufr_fg_preference_load(fgPath, &savedChoice) && !savedChoice,
                "a successful off toggle agrees with on-disk and runtime values");
        f_runtime_invoke = fx_gc_invoke;
        f_object_unbox = [](Il2CppObject* object) { return static_cast<void*>(object); };
        g_fxLuaManagerGetInstance = token(0);
        g_fxLuaGCingMethod = token(14); g_fxLuaGCingStatic = true;
        g_fxLuaGCGuardReady = true; g_fxLuaGCGuardUnavailable = false;
        fxLuaGCActive = true;
        const uint64_t skipsBefore = g_fxUILuaGCSkips.load();
        require(!ufr_fx_settings_lua_gc_gate(nullptr) && g_fxUILuaGCSkips.load() == skipsBefore + 1 &&
                [g_fxUIState isEqualToString:@"lua-gc-active"],
                "IsLuaGCing=true skips the raw Lua state path and records a recoverable guard state");
        fxRawLuaCalls = 0;
        f_fxLuaGetTop = [](void*) { ++fxRawLuaCalls; return 0; };
        ufr_fx_settings_update_ui();
        require(fxRawLuaCalls == 0 && [g_fxUIState isEqualToString:@"lua-gc-active"],
                "an active Lua GC tick returns before lua_gettop and every raw Lua API call");
        g_fxLuaGCGuardReady = false; g_fxLuaGCGuardUnavailable = true;
        ufr_fx_settings_update_ui();
        require(fxRawLuaCalls == 0 && [g_fxUIState isEqualToString:@"lua-gc-guard-unavailable"],
                "missing IsLuaGCing reflection fails closed before lua_gettop");
        method_setImplementation(bundleMethod, originalBundle);
        puts("PASS: CPP native setter/getters, bounded restoration, invalid requests and unchanged screen size; CPU only");
    }
    return 0;
}
