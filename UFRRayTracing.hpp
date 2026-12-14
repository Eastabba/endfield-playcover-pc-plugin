// Build- and signature-gated ray-tracing capability and scene hooks.
#pragma once
#include <memory>
#include <mutex>
#include <strings.h>
#include <unordered_map>

static std::atomic<bool> g_rtBootArgInjected{false};
static std::atomic<bool> g_rtBootUnityHooked{false};
static std::atomic<bool> g_rtBootHookArmed{false};
static std::mutex g_rtBootHookMutex;
static std::unordered_map<uintptr_t, IMP> g_rtBootRunUIOrig;
static std::unordered_map<uintptr_t, IMP> g_rtBootRunEmbeddedOrig;
static std::vector<std::unique_ptr<std::vector<char*>>> g_rtBootArgvStorage;
static std::atomic<IMP> g_rtOrigBundleLoad{nullptr};
static std::atomic<IMP> g_rtOrigBundleLoadError{nullptr};

static bool ufr_rt_boot_arg_injected(void)
{
    return g_rtBootArgInjected.load(std::memory_order_acquire);
}

static bool ufr_rt_boot_value_is_false(const char* value)
{
    return value && (strcasecmp(value, "0") == 0 || strcasecmp(value, "false") == 0 ||
                     strcasecmp(value, "no") == 0 || strcasecmp(value, "off") == 0);
}

static bool ufr_rt_argv_has_metal_rt_flag(int argc, char* const* argv, bool* outExplicitEnabled)
{
    static constexpr const char kFlag[] = "-metal-allow-ray-tracing";
    static constexpr size_t kFlagLen = sizeof(kFlag) - 1;
    if (argc <= 0 || !argv) return false;
    for (int i = 0; i < argc; ++i) {
        const char* arg = argv[i];
        if (!arg) continue;
        if (strcmp(arg, kFlag) == 0) {
            bool enabled = true;
            if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-')
                enabled = !ufr_rt_boot_value_is_false(argv[i + 1]);
            if (outExplicitEnabled) *outExplicitEnabled = enabled;
            return true;
        }
        if (strncmp(arg, kFlag, kFlagLen) == 0 && arg[kFlagLen] == '=') {
            if (outExplicitEnabled) *outExplicitEnabled = !ufr_rt_boot_value_is_false(arg + kFlagLen + 1);
            return true;
        }
    }
    return false;
}

static bool ufr_rt_device_supports_raytracing(void)
{
    id<MTLDevice> device = g_metalDevice ?: MTLCreateSystemDefaultDevice();
    return device != nil && device.supportsRaytracing;
}

static bool ufr_rt_prepare_launch_argv(int argc, char** argv, const char* entryLabel, int& outArgc, char**& outArgv)
{
    outArgc = argc;
    outArgv = argv;
    bool explicitEnabled = false;
    if (ufr_rt_argv_has_metal_rt_flag(argc, argv, &explicitEnabled)) {
        if (explicitEnabled) g_rtBootArgInjected.store(true, std::memory_order_release);
        ULog("[RT] startup argument -metal-allow-ray-tracing already present via %s (enabled=%d); preserved",
             entryLabel, explicitEnabled ? 1 : 0);
        return false;
    }
    if (!ufr_pc_rt_startup_enabled()) {
        ULog("[RT] startup -metal-allow-ray-tracing injection skipped via %s (disabled by config/preference)",
             entryLabel);
        return false;
    }
    if (!ufr_rt_device_supports_raytracing()) {
        ULog("[RT] startup -metal-allow-ray-tracing injection skipped via %s (Metal device lacks raytracing)",
             entryLabel);
        return false;
    }
    static char kArgKey[] = "-metal-allow-ray-tracing";
    static char kArgVal[] = "1";
    auto copy = std::make_unique<std::vector<char*>>();
    const int safeArgc = (argc > 0 && argv) ? argc : 0;
    copy->reserve(static_cast<size_t>(safeArgc) + 3);
    for (int i = 0; i < safeArgc; ++i) copy->push_back(argv[i]);
    copy->push_back(kArgKey);
    copy->push_back(kArgVal);
    copy->push_back(nullptr);
    outArgc = static_cast<int>(copy->size() - 1);
    outArgv = copy->data();
    {
        std::lock_guard<std::mutex> lock(g_rtBootHookMutex);
        g_rtBootArgvStorage.push_back(std::move(copy));
    }
    g_rtBootArgInjected.store(true, std::memory_order_release);
    ULog("[RT] injected startup argument -metal-allow-ray-tracing 1 via %s (argc %d -> %d)",
         entryLabel, argc, outArgc);
    return true;
}

static IMP ufr_rt_lookup_orig_imp(Class cls, const std::unordered_map<uintptr_t, IMP>& table)
{
    std::lock_guard<std::mutex> lock(g_rtBootHookMutex);
    for (Class c = cls; c; c = class_getSuperclass(c)) {
        auto it = table.find(reinterpret_cast<uintptr_t>(c));
        if (it != table.end()) return it->second;
    }
    return nullptr;
}

static void ufr_rt_hook_run_ui_app(id self, SEL _cmd, int argc, char** argv)
{
    using RunUIAppIMP = void (*)(id, SEL, int, char**);
    IMP orig = ufr_rt_lookup_orig_imp(object_getClass(self), g_rtBootRunUIOrig);
    if (!orig) return;
    int launchArgc = argc;
    char** launchArgv = argv;
    ufr_rt_prepare_launch_argv(argc, argv, "runUIApplicationMainWithArgc:argv:", launchArgc, launchArgv);
    reinterpret_cast<RunUIAppIMP>(orig)(self, _cmd, launchArgc, launchArgv);
}

static void ufr_rt_hook_run_embedded(id self, SEL _cmd, int argc, char** argv, NSDictionary* launchOpts)
{
    using RunEmbeddedIMP = void (*)(id, SEL, int, char**, NSDictionary*);
    IMP orig = ufr_rt_lookup_orig_imp(object_getClass(self), g_rtBootRunEmbeddedOrig);
    if (!orig) return;
    int launchArgc = argc;
    char** launchArgv = argv;
    ufr_rt_prepare_launch_argv(argc, argv, "runEmbeddedWithArgc:argv:appLaunchOpts:", launchArgc, launchArgv);
    reinterpret_cast<RunEmbeddedIMP>(orig)(self, _cmd, launchArgc, launchArgv, launchOpts);
}

static bool ufr_rt_hook_unity_framework_class(Class ufClass = nil)
{
    Class target = ufClass ?: NSClassFromString(@"UnityFramework");
    if (!target) return false;
    bool hookedUI = false;
    bool hookedEmbedded = false;
    {
        std::lock_guard<std::mutex> lock(g_rtBootHookMutex);
        const uintptr_t key = reinterpret_cast<uintptr_t>(target);
        if (g_rtBootRunUIOrig.find(key) == g_rtBootRunUIOrig.end()) {
            Method m = class_getInstanceMethod(target, sel_registerName("runUIApplicationMainWithArgc:argv:"));
            IMP orig = m ? method_getImplementation(m) : nullptr;
            if (orig && orig != reinterpret_cast<IMP>(ufr_rt_hook_run_ui_app)) {
                g_rtBootRunUIOrig[key] = orig;
                method_setImplementation(m, reinterpret_cast<IMP>(ufr_rt_hook_run_ui_app));
                hookedUI = true;
            }
        }
        if (g_rtBootRunEmbeddedOrig.find(key) == g_rtBootRunEmbeddedOrig.end()) {
            Method m = class_getInstanceMethod(target, sel_registerName("runEmbeddedWithArgc:argv:appLaunchOpts:"));
            IMP orig = m ? method_getImplementation(m) : nullptr;
            if (orig && orig != reinterpret_cast<IMP>(ufr_rt_hook_run_embedded)) {
                g_rtBootRunEmbeddedOrig[key] = orig;
                method_setImplementation(m, reinterpret_cast<IMP>(ufr_rt_hook_run_embedded));
                hookedEmbedded = true;
            }
        }
    }
    if (!hookedUI && !hookedEmbedded) return false;
    if (!ufClass || ufClass == NSClassFromString(@"UnityFramework"))
        g_rtBootUnityHooked.store(true, std::memory_order_release);
    ULog("[RT] startup boot-arg hook installed on %s (runUI=%d runEmbedded=%d)",
         class_getName(target), hookedUI ? 1 : 0, hookedEmbedded ? 1 : 0);
    return true;
}

static BOOL ufr_rt_hook_bundle_load(id self, SEL _cmd)
{
    using BundleLoadIMP = BOOL (*)(id, SEL);
    IMP orig = g_rtOrigBundleLoad.load(std::memory_order_acquire);
    BOOL loaded = orig ? reinterpret_cast<BundleLoadIMP>(orig)(self, _cmd) : NO;
    if (loaded && !g_rtBootUnityHooked.load(std::memory_order_acquire))
        ufr_rt_hook_unity_framework_class(nil);
    return loaded;
}

static BOOL ufr_rt_hook_bundle_load_error(id self, SEL _cmd, NSError* __autoreleasing* error)
{
    using BundleLoadErrIMP = BOOL (*)(id, SEL, NSError* __autoreleasing*);
    IMP orig = g_rtOrigBundleLoadError.load(std::memory_order_acquire);
    BOOL loaded = orig ? reinterpret_cast<BundleLoadErrIMP>(orig)(self, _cmd, error) : NO;
    if (loaded && !g_rtBootUnityHooked.load(std::memory_order_acquire))
        ufr_rt_hook_unity_framework_class(nil);
    return loaded;
}

static bool ufr_rt_install_boot_arg_hook(void)
{
    if (ufr_rt_hook_unity_framework_class(nil)) return true;
    bool expected = false;
    if (!g_rtBootHookArmed.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return false;
    Class bundleClass = [NSBundle class];
    if (!bundleClass) return false;
    bool armed = false;
    if (Method m = class_getInstanceMethod(bundleClass, @selector(load))) {
        IMP orig = method_getImplementation(m);
        if (orig && orig != reinterpret_cast<IMP>(ufr_rt_hook_bundle_load)) {
            g_rtOrigBundleLoad.store(orig, std::memory_order_release);
            method_setImplementation(m, reinterpret_cast<IMP>(ufr_rt_hook_bundle_load));
            armed = true;
        }
    }
    if (Method m = class_getInstanceMethod(bundleClass, @selector(loadAndReturnError:))) {
        IMP orig = method_getImplementation(m);
        if (orig && orig != reinterpret_cast<IMP>(ufr_rt_hook_bundle_load_error)) {
            g_rtOrigBundleLoadError.store(orig, std::memory_order_release);
            method_setImplementation(m, reinterpret_cast<IMP>(ufr_rt_hook_bundle_load_error));
            armed = true;
        }
    }
    if (armed) {
        ULog("[RT] startup boot-arg hook armed (waiting for UnityFramework bundle load)");
        ufr_rt_hook_unity_framework_class(nil);
    } else {
        ULog("[RT] startup boot-arg hook could not arm NSBundle load hooks");
    }
    return armed;
}

static void* g_origShouldShow = nullptr;
static void* g_origApply = nullptr;
static void* g_origInitApply = nullptr;
static std::atomic<uint64_t> g_shouldShowCalls{0}, g_applyCalls{0}, g_initApplyCalls{0};
static void* g_origEnableRT = nullptr;
static void* g_origEnableRTRender = nullptr;
static std::atomic<uint64_t> g_enableRTCalls{0}, g_enableRTRenderCalls{0};
static const MethodInfo* g_engineRTGetters[3] = {};
static std::atomic<bool> g_engineRTReady{false};
static void* g_origPrepareTLAS = nullptr;
static void* g_origSetupGpuScene = nullptr;
static std::atomic<uint64_t> g_prepareTLASCalls{0}, g_setupGpuSceneCalls{0};

__attribute__((noinline))
static uint32_t hook_prepare_tlas(uint32_t cullView, const MethodInfo* method)
{
    void* caller = __builtin_return_address(0);
    auto original = (uint32_t(*)(uint32_t, const MethodInfo*))__atomic_load_n(&g_origPrepareTLAS, __ATOMIC_ACQUIRE);
    uint32_t result = original(cullView, method);
    if (!g_probeInternal) {
        uint64_t call = g_prepareTLASCalls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (call <= 12) {
            ULog("[RT] native HGRayTracingScene.PrepareTLAS call=%llu cullView=%u result=%u",
                 (unsigned long long)call, cullView, result);
            ufr_log_site("HGRayTracingScene.PrepareTLAS", caller);
        }
    }
    return result;
}
__attribute__((noinline))
static void hook_setup_gpu_scene(Il2CppObject* shader, const MethodInfo* method)
{
    void* caller = __builtin_return_address(0);
    auto original = (void(*)(Il2CppObject*, const MethodInfo*))__atomic_load_n(&g_origSetupGpuScene, __ATOMIC_ACQUIRE);
    original(shader, method);
    if (!g_probeInternal) {
        uint64_t call = g_setupGpuSceneCalls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (call <= 12) {
            ULog("[RT] native HGRayTracingScene.SetupGpuSceneUploadCs call=%llu shader=%p",
                 (unsigned long long)call, shader);
            ufr_log_site("HGRayTracingScene.SetupGpuSceneUploadCs", caller);
        }
    }
}

static void ufr_quality_event(const char* label, uint64_t call, void* self, void* caller)
{
    if (g_probeInternal || call > 12) return;
    ULog("[RT] native %s call=%llu this=%p", label, (unsigned long long)call, self);
    ufr_log_site(label, caller);
}
__attribute__((noinline))
static bool hook_should_show(void* self, const MethodInfo* method)
{
    void* caller = __builtin_return_address(0);
    auto original = (bool(*)(void*, const MethodInfo*))__atomic_load_n(&g_origShouldShow, __ATOMIC_ACQUIRE);
    bool result = original(self, method);
    if (!g_probeInternal) {
        uint64_t call = g_shouldShowCalls.fetch_add(1, std::memory_order_relaxed) + 1;
        ufr_quality_event("RayTracingQuality.ShouldShow", call, self, caller);
        if (call <= 12) ULog("[RT] native ShouldShow result=%s", result ? "true" : "false");
    }
    return result;
}
__attribute__((noinline))
static void hook_apply_logged(void* self, const MethodInfo* method)
{
    if (!g_probeInternal)
        ufr_quality_event("RayTracingQuality.Apply", g_applyCalls.fetch_add(1, std::memory_order_relaxed) + 1,
                          self, __builtin_return_address(0));
    auto original = (void(*)(void*, const MethodInfo*))__atomic_load_n(&g_origApply, __ATOMIC_ACQUIRE);
    original(self, method);
}
__attribute__((noinline))
static void hook_initapply_logged(void* self, const MethodInfo* method)
{
    if (!g_probeInternal)
        ufr_quality_event("RayTracingQuality.InitApply", g_initApplyCalls.fetch_add(1, std::memory_order_relaxed) + 1,
                          self, __builtin_return_address(0));
    auto original = (void(*)(void*, const MethodInfo*))__atomic_load_n(&g_origInitApply, __ATOMIC_ACQUIRE);
    original(self, method);
}

static void ufr_engine_set_event(const char* name, uint64_t call, bool enabled, void* caller)
{
    if (call > 12) return;
    ULog("[RT] native HGGraphicsUtils.%s call=%llu requested=%s (original setter executed)",
         name, (unsigned long long)call, enabled ? "true" : "false");
    ufr_log_site(name, caller);
}
__attribute__((noinline))
static void hook_enable_rt(bool enabled, const MethodInfo* method)
{
    void* caller = __builtin_return_address(0);
    auto original = (void(*)(bool, const MethodInfo*))__atomic_load_n(&g_origEnableRT, __ATOMIC_ACQUIRE);
    original(enabled, method);
    if (!g_probeInternal)
        ufr_engine_set_event("set_enableRayTracing", g_enableRTCalls.fetch_add(1, std::memory_order_relaxed) + 1, enabled, caller);
}
__attribute__((noinline))
static void hook_enable_rt_render(bool enabled, const MethodInfo* method)
{
    void* caller = __builtin_return_address(0);
    auto original = (void(*)(bool, const MethodInfo*))__atomic_load_n(&g_origEnableRTRender, __ATOMIC_ACQUIRE);
    original(enabled, method);
    if (!g_probeInternal)
        ufr_engine_set_event("set_enableRayTracingRender", g_enableRTRenderCalls.fetch_add(1, std::memory_order_relaxed) + 1, enabled, caller);
}

static bool ufr_in_unity(void* address)
{
    Dl_info info = {};
    return address && dladdr(address, &info) && info.dli_fname &&
           strstr(info.dli_fname, "/UnityFramework.framework/UnityFramework") != nullptr;
}

// SystemInfo icall -> native getter -> capability provider. Accept only a complete,
// verified ARM64 pattern. Extract the field offset from the ldrb instruction instead
// of writing a version-specific absolute address.
struct UFRNativeCapsLayout {
    void* (*provider)(void) = nullptr;
    unsigned rayTracingOffset = 0;
};
static UFRNativeCapsLayout g_nativeCaps;
static std::atomic<bool> g_nativeCapsReady{false};

static bool ufr_read_code_words(void* address, unsigned count, uint32_t* words)
{
    std::vector<UFRRegion> regions;
    if (!address || ((uintptr_t)address & 3) || !ufr_regions(address, count * 4, regions)) return false;
    for (const auto& region : regions) if (!(region.protection & VM_PROT_EXECUTE)) return false;
    memcpy(words, address, count * 4);
    return true;
}
static void* ufr_decode_bl(void* instructionAddress, uint32_t word)
{
    if ((word & 0xfc000000u) != 0x94000000u) return nullptr;
    int64_t immediate = word & 0x03ffffffu;
    if (immediate & (1LL << 25)) immediate -= 1LL << 26;
    return (void*)((uintptr_t)instructionAddress + immediate * 4);
}
static bool ufr_decode_native_caps(void* icall, UFRNativeCapsLayout& layout,
                                   bool (*acceptAddress)(void*) = ufr_in_unity)
{
    uint32_t entry[5], getter[6], provider[3];
    if (!acceptAddress(icall) || !ufr_read_code_words(icall, 5, entry) ||
        entry[0] != 0xa9bf7bfdu || entry[1] != 0x910003fdu ||
        entry[3] != 0xa8c17bfdu || entry[4] != 0xd65f03c0u) return false;
    void* nativeGetter = ufr_decode_bl((uint8_t*)icall + 8, entry[2]);
    if (!acceptAddress(nativeGetter) || !ufr_read_code_words(nativeGetter, 6, getter) ||
        getter[0] != 0xa9bf7bfdu || getter[1] != 0x910003fdu ||
        (getter[3] & 0xffc003ffu) != 0x39400000u || // ldrb w0,[x0,#imm]
        getter[4] != 0xa8c17bfdu || getter[5] != 0xd65f03c0u) return false;
    void* providerAddress = ufr_decode_bl((uint8_t*)nativeGetter + 8, getter[2]);
    if (!acceptAddress(providerAddress) || !ufr_read_code_words(providerAddress, 3, provider) ||
        (provider[0] & 0x9f00001fu) != 0x90000008u || // adrp x8,page
        (provider[1] & 0xffc003ffu) != 0xf9400100u || // ldr x0,[x8,#imm]
        provider[2] != 0xd65f03c0u) return false;
    unsigned offset = (getter[3] >> 10) & 0xfff;
    if (offset < 64 || offset > 4095) return false;
    layout = {(void*(*)(void))providerAddress, offset};
    return true;
}
static uint8_t* ufr_native_rt_byte(const UFRNativeCapsLayout& layout)
{
    if (!layout.provider) return nullptr;
    void* caps = layout.provider();
    if (!caps || (uintptr_t)caps > UINTPTR_MAX - layout.rayTracingOffset) return nullptr;
    uint8_t* field = (uint8_t*)caps + layout.rayTracingOffset;
    std::vector<UFRRegion> regions;
    return ufr_regions(field, 1, regions) ? field : nullptr;
}
static void ufr_install_native_caps_probe(void* icall)
{
    UFRNativeCapsLayout layout;
    if (!ufr_decode_native_caps(icall, layout)) {
        ULog("[RT] native capability layout not verified; field observation skipped");
        return;
    }
    g_nativeCaps = layout;
    g_nativeCapsReady.store(true, std::memory_order_release);
    ufr_log_site("native capability provider", (void*)layout.provider);
    ULog("[RT] native capability byte offset=0x%X (read-only)", layout.rayTracingOffset);
}
static void ufr_snapshot_native_caps(const char* label)
{
    if (!g_nativeCapsReady.load(std::memory_order_acquire)) return;
    uint8_t* field = ufr_native_rt_byte(g_nativeCaps);
    unsigned value = field ? __atomic_load_n(field, __ATOMIC_ACQUIRE) : 255;
    ULog("[RT] %s native capability supportsRayTracing=%s offset=0x%X override=%d t=%.3fs",
         label, value > 1 ? "unknown" : value ? "true" : "false", g_nativeCaps.rayTracingOffset, cfg_rt_native_cap(), since_start());
}

static void* ufr_method_address(const MethodInfo* method, const char* label)
{
    std::vector<UFRRegion> regions;
    if (!method || !ufr_regions((void*)method, sizeof(void*), regions)) {
        ULog("[RT] %s: no readable MethodInfo", label);
        return nullptr;
    }
    void* address = *(void* const*)method; // The first field of an IL2CPP MethodInfo.
    Dl_info info = {};
    if (!ufr_in_unity(address) || !dladdr(address, &info)) {
        ULog("[RT] %s: address %p outside UnityFramework; skipped", label, address);
        return nullptr;
    }
    ULog("[RT] %s native=%p moduleOffset=0x%llX (not a file offset)", label, address,
         (unsigned long long)((uintptr_t)address - (uintptr_t)info.dli_fbase));
    return address;
}

static bool ufr_method_signature(const MethodInfo* method, int resultType, bool instance)
{
    if (!method || !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type)
        return false;
    uint32_t implementationFlags = 0;
    uint32_t flags = f_method_get_flags(method, &implementationFlags);
    const Il2CppType* returnType = f_method_get_return_type(method);
    // IL2CPP_TYPE_VOID=1, BOOLEAN=2; MethodAttributes.Static=0x10.
    return f_method_get_param_count(method) == 0 &&
           returnType && f_type_get_type(returnType) == resultType &&
           (!instance || (flags & 0x10) == 0);
}

static bool ufr_force_true(void* address, const char* label)
{
    if (!address || !ufr_in_unity(address)) return false;
    static const uint32_t instructions[2] = {0x52800020u, 0xd65f03c0u};
    bool ok = patch_code_bytes(address, instructions, 2);
    ULog("[RT] force %s %s (instruction verification=%s)", label, ok ? "installed" : "skipped",
         ok && memcmp(address, instructions, sizeof(instructions)) == 0 ? "passed" : "not installed");
    return ok;
}

static Il2CppClass* ufr_find_loaded_class(const char* namespc, const char* name, const char** outAssembly)
{
    if (!f_domain_get_assemblies || !f_image_get_name) return nullptr;
    size_t count = 0;
    const Il2CppAssembly** assemblies = f_domain_get_assemblies(f_domain_get(), &count);
    for (size_t i = 0; assemblies && i < count; ++i) {
        const Il2CppImage* image = f_assembly_get_image(assemblies[i]);
        if (!image) continue;
        Il2CppClass* cls = f_class_from_name(image, namespc, name);
        if (cls) { *outAssembly = f_image_get_name(image); return cls; }
    }
    return nullptr;
}

static void ufr_install_engine_trace(void)
{
    if (!cfg_rt_trace()) return;
    const char* assembly = "?";
    Il2CppClass* cls = ufr_find_loaded_class("UnityEngine.HyperGryph", "HGGraphicsUtils", &assembly);
    if (!cls) { ULog("[RT] HGGraphicsUtils unavailable; engine flags remain unknown"); return; }
    ULog("[RT] HGGraphicsUtils assembly=%s (read-only flags and setter observation)", assembly);
    unsigned index = 0;
    for (const char* name : {"get_enableRayTracing", "get_enableRayTracingRender", "get_enableFactoryRayTracing"}) {
        const MethodInfo* method = f_method_from_name(cls, name, 0);
        uint32_t implementation = 0;
        if (ufr_method_signature(method, 2, false) && (f_method_get_flags(method, &implementation) & 0x10) &&
            ufr_method_address(method, name)) g_engineRTGetters[index] = method;
        ++index;
    }
    g_engineRTReady.store(true, std::memory_order_release);
    if (!cfg_rt_code() || !f_method_get_param) return;
    struct Setter { const char* name; void* replacement; void** original; };
    for (const auto& setter : {
        Setter{"set_enableRayTracing", (void*)hook_enable_rt, &g_origEnableRT},
        Setter{"set_enableRayTracingRender", (void*)hook_enable_rt_render, &g_origEnableRTRender}}) {
        const MethodInfo* method = f_method_from_name(cls, setter.name, 1);
        if (!method || !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type) continue;
        if (f_method_get_param_count(method) != 1) continue;
        uint32_t implementation = 0;
        const Il2CppType* result = f_method_get_return_type(method);
        const Il2CppType* argument = f_method_get_param(method, 0);
        if (!(f_method_get_flags(method, &implementation) & 0x10) || f_method_get_param_count(method) != 1 ||
            !result || f_type_get_type(result) != 1 || !argument || f_type_get_type(argument) != 2) {
            ULog("[RT] %s trace skipped: static void(bool) signature not verified", setter.name);
            continue;
        }
        void* address = ufr_method_address(method, setter.name);
        if (address) ufr_trace_entry(address, setter.replacement, setter.original, setter.name);
    }
}

static void ufr_install_rt_scene_trace(void)
{
    if (!cfg_rt_trace() || !cfg_rt_code() || !f_method_get_param) return;
    const char* assembly = "?";
    Il2CppClass* cls = ufr_find_loaded_class("UnityEngine.HyperGryph", "HGRayTracingScene", &assembly);
    if (!cls) { ULog("[RT] HGRayTracingScene unavailable"); return; }
    ULog("[RT] HGRayTracingScene assembly=%s", assembly);
    struct Target { const char* name; int result; int argument; void* hook; void** original; };
    for (const auto& target : {
        Target{"PrepareTLASCreationForCullView", 9, 9, (void*)hook_prepare_tlas, &g_origPrepareTLAS},
        Target{"SetupGpuSceneUploadCs", 1, 18, (void*)hook_setup_gpu_scene, &g_origSetupGpuScene}}) {
        const MethodInfo* method = f_method_from_name(cls, target.name, 1);
        if (!method || !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type) continue;
        uint32_t implementation = 0;
        uint32_t flags = f_method_get_flags(method, &implementation);
        const Il2CppType* result = f_method_get_return_type(method);
        const Il2CppType* argument = f_method_get_param(method, 0);
        int r = result ? f_type_get_type(result) : -1, a = argument ? f_type_get_type(argument) : -1;
        ULog("[RT] %s signature flags=0x%X count=%u result=%d argument=%d", target.name,
             flags, f_method_get_param_count(method), r, a);
        if (!(flags & 0x10) || f_method_get_param_count(method) != 1 || r != target.result || a != target.argument) continue;
        void* address = ufr_method_address(method, target.name);
        if (address) ufr_trace_entry(address, target.hook, target.original, target.name);
    }
}

static int ufr_read_engine_bool(const MethodInfo* method)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return -1;
    Il2CppObject* exception = nullptr;
    Il2CppObject* value = f_runtime_invoke(method, nullptr, nullptr, &exception);
    void* bytes = value && !exception ? f_object_unbox(value) : nullptr;
    return bytes ? (*(const uint8_t*)bytes != 0) : -1;
}

static void ufr_snapshot_engine_flags(const char* label)
{
    if (ufr_runtime_stopping()) return;
    if (!g_engineRTReady.load(std::memory_order_acquire) && !g_nativeCapsReady.load(std::memory_order_acquire)) return;
    NSString* tag = [NSString stringWithUTF8String:label];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool {
        UFRProbeScope internal;
        ufr_snapshot_native_caps(tag.UTF8String);
        if (!g_engineRTReady.load(std::memory_order_acquire)) return;
        const char* values[3];
        for (unsigned i = 0; i < 3; ++i) {
            int result = ufr_read_engine_bool(g_engineRTGetters[i]);
            values[i] = result < 0 ? "unknown" : result ? "true" : "false";
        }
        ULog("[RT] %s HGGraphicsUtils flags enableRayTracing=%s enableRayTracingRender=%s enableFactoryRayTracing=%s t=%.3fs (main-thread getter read)",
             tag.UTF8String, values[0], values[1], values[2], since_start());
    }});
}

static bool install_rt_hook(void)
{
    static bool done = false;
    if (done) return true;
    const char* assembly = "?";
    Il2CppClass* cls = ufr_find_loaded_class("Beyond.Scripts.Quality.Components", "RayTracingQuality", &assembly);
    if (!cls) return false; // An uninitialized assembly may be retried later.
    done = true;
    ULog("[RT] RayTracingQuality assembly=%s force=%d trace=%d code=%d", assembly,
         cfg_rt_force(), cfg_rt_trace(), cfg_rt_code());
    ufr_install_engine_trace();
    ufr_install_rt_scene_trace();
    const MethodInfo* getter = f_method_from_name(cls, "get_supportsRayTracing", 0);
    void* getterAddress = ufr_method_address(getter, "RayTracingQuality.get_supportsRayTracing");
    struct TraceTarget { const char* name; void* replacement; void** original; int returnType; };
    for (const auto& target : {
        TraceTarget{"ShouldShow", (void*)hook_should_show, &g_origShouldShow, 2},
        TraceTarget{"Apply", (void*)hook_apply_logged, &g_origApply, 1},
        TraceTarget{"InitApply", (void*)hook_initapply_logged, &g_origInitApply, 1}}) {
        const MethodInfo* method = f_method_from_name(cls, target.name, 0);
        void* address = ufr_method_address(method, target.name);
        if (!cfg_rt_trace() || !cfg_rt_code()) continue;
        if (!address || !ufr_method_signature(method, target.returnType, true)) {
            ULog("[RT] %s trace skipped: signature not verified; absence of logs is inconclusive", target.name);
            continue;
        }
        ufr_trace_entry(address, target.replacement, target.original, target.name);
    }
    Il2CppClass* systemInfo = get_class("UnityEngine.CoreModule", "UnityEngine", "SystemInfo");
    const MethodInfo* systemGetter = systemInfo ? f_method_from_name(systemInfo, "get_supportsRayTracing", 0) : nullptr;
    void* systemAddress = ufr_method_address(systemGetter, "SystemInfo.get_supportsRayTracing");
    using ResolveIcall = void*(*)(const char*);
    auto resolve = (ResolveIcall)dlsym(RTLD_DEFAULT, "il2cpp_resolve_icall");
    void* icall = resolve ? resolve("UnityEngine.SystemInfo::SupportsRayTracing()") : nullptr;
    if (icall && ufr_in_unity(icall)) ufr_log_site("SystemInfo::SupportsRayTracing icall address", icall);
    // Resolve the original instruction before the outer icall is replaced below.
    if (cfg_rt_trace() || cfg_rt_native_cap()) ufr_install_native_caps_probe(icall);
    if (cfg_rt_force() && cfg_rt_code()) {
        if (ufr_method_signature(getter, 2, false)) ufr_force_true(getterAddress, "RayTracingQuality.get_supportsRayTracing");
        if (ufr_method_signature(systemGetter, 2, false)) ufr_force_true(systemAddress, "SystemInfo.get_supportsRayTracing");
        ufr_force_true(icall, "SystemInfo::SupportsRayTracing");
    }
    ULog("[RT] hooks complete; Apply/InitApply execute original code; Shader LOD is not modified");
    return true;
}

static void dump_native_trace(void)
{
    ULog("[RT] native-entry coverage ShouldShow=%d Apply=%d InitApply=%d; calls=%llu/%llu/%llu",
         __atomic_load_n(&g_origShouldShow, __ATOMIC_ACQUIRE) != nullptr,
         __atomic_load_n(&g_origApply, __ATOMIC_ACQUIRE) != nullptr,
         __atomic_load_n(&g_origInitApply, __ATOMIC_ACQUIRE) != nullptr,
         (unsigned long long)g_shouldShowCalls.load(std::memory_order_relaxed),
         (unsigned long long)g_applyCalls.load(std::memory_order_relaxed),
         (unsigned long long)g_initApplyCalls.load(std::memory_order_relaxed));
    ULog("[RT] zero calls describe the covered entries since installation; inlining, early calls, and hot-update alternatives remain outside coverage");
    ULog("[RT] engine-setter coverage enableRayTracing=%d enableRayTracingRender=%d; calls=%llu/%llu",
         __atomic_load_n(&g_origEnableRT, __ATOMIC_ACQUIRE) != nullptr,
         __atomic_load_n(&g_origEnableRTRender, __ATOMIC_ACQUIRE) != nullptr,
         (unsigned long long)g_enableRTCalls.load(std::memory_order_relaxed),
         (unsigned long long)g_enableRTRenderCalls.load(std::memory_order_relaxed));
    ULog("[RT] RT-scene entry coverage PrepareTLAS=%d SetupGpuScene=%d; calls=%llu/%llu",
         __atomic_load_n(&g_origPrepareTLAS, __ATOMIC_ACQUIRE) != nullptr,
         __atomic_load_n(&g_origSetupGpuScene, __ATOMIC_ACQUIRE) != nullptr,
         (unsigned long long)g_prepareTLASCalls.load(std::memory_order_relaxed),
         (unsigned long long)g_setupGpuSceneCalls.load(std::memory_order_relaxed));
}
