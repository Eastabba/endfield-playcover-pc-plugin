// Existing-mip quality controls and residency evidence collection.
#pragma once

// Change only existing mip residency and quality selection. Do not rewrite bundles,
// texture dimensions, or resource names. Unity 2021.3 Texture.mipMapBias does not
// apply to ordinary Metal sampling, so verify high-resolution mip loading through
// streaming state, loaded mip values, and memory readings.
static bool ufr_texture_signature(const MethodInfo* method, int result, bool instance,
                                  int argument = 0)
{
    if (!method || !f_method_get_flags || !f_method_get_param_count ||
        !f_method_get_return_type || !f_type_get_type) return false;
    uint32_t implementation = 0;
    bool isStatic = (f_method_get_flags(method, &implementation) & 0x10) != 0;
    const Il2CppType* returned = f_method_get_return_type(method);
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    if (isStatic == instance || !returned || !byref || byref(returned) || f_type_get_type(returned) != result ||
        f_method_get_param_count(method) != (argument ? 1u : 0u)) return false;
    if (!argument) return true;
    const Il2CppType* param = f_method_get_param ? f_method_get_param(method, 0) : nullptr;
    return param && byref && !byref(param) && f_type_get_type(param) == argument;
}

static const MethodInfo* ufr_texture_method(Il2CppClass* cls, const char* name,
                                           int result, bool instance, int argument = 0)
{
    const MethodInfo* method = cls ? f_method_from_name(cls, name, argument ? 1 : 0) : nullptr;
    return ufr_texture_signature(method, result, instance, argument) ? method : nullptr;
}

static const MethodInfo* ufr_texture_two_int_method(Il2CppClass* cls, const char* name)
{
    const MethodInfo* method = cls ? f_method_from_name(cls, name, 2) : nullptr;
    if (!method || !f_method_get_flags || !f_method_get_param_count ||
        !f_method_get_return_type || !f_type_get_type || !f_method_get_param) return nullptr;
    uint32_t implementation = 0;
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    const Il2CppType* returned = f_method_get_return_type(method);
    if (!byref || !(f_method_get_flags(method, &implementation) & 0x10) ||
        !returned || byref(returned) || f_type_get_type(returned) != 1 ||
        f_method_get_param_count(method) != 2) return nullptr;
    for (unsigned i = 0; i < 2; ++i) {
        const Il2CppType* param = f_method_get_param(method, i);
        if (!param || byref(param) || f_type_get_type(param) != 8) return nullptr;
    }
    return method;
}

template<typename T>
static bool ufr_texture_read(const MethodInfo* getter, T& value, void* self = nullptr)
{
    if (!getter || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(getter, self, nullptr, &exception);
    void* bytes = !exception && boxed ? f_object_unbox(boxed) : nullptr;
    if (!bytes) return false;
    memcpy(&value, bytes, sizeof(value));
    return true;
}

struct UFRTextureSetting {
    const char* name;
    const MethodInfo* getter = nullptr;
    const MethodInfo* setter = nullptr;
    int type;
    bool rejected = false;
    double rejectedValue = 0;
    uint64_t writes = 0;
};
static UFRTextureSetting g_textureSettings[] = {
    {"masterTextureLimit", nullptr, nullptr, 8},
    {"streamingMipmapsMemoryBudget", nullptr, nullptr, 12},
    {"streamingTextureForceLoadAll", nullptr, nullptr, 2},
    {"streamingMipmapsMaxLevelReduction", nullptr, nullptr, 8},
    {"anisotropicFiltering", nullptr, nullptr, 17}
};
static void* g_textureOriginalLimit = nullptr;
static void* g_textureOriginalBudget = nullptr;
static void* g_textureOriginalAll = nullptr;
static void* g_textureOriginalMipReduction = nullptr;
static void* g_textureOriginalTier = nullptr;
static void* g_textureOriginalQualityAnisotropic = nullptr;
static void* g_textureOriginalTextureAnisotropic = nullptr;
static void* g_textureOriginalGlobalAnisotropicLimits = nullptr;
static std::atomic<uint64_t> g_textureLimitCalls{0}, g_textureBudgetCalls{0},
    g_textureAllCalls{0}, g_textureTierCalls{0}, g_textureMipReductionCalls{0},
    g_textureTextureAnisotropicCalls{0}, g_textureGlobalAnisotropicLimitsCalls{0};
static std::atomic<int32_t> g_textureLastTier{-1};
static int32_t g_textureHighTier = 0;
static Il2CppClass* g_textureClass = nullptr;
static Il2CppClass* g_texture2DClass = nullptr;
static UFRTextureSetting g_textureTextureAnisotropic{"Texture.anisotropicFiltering", nullptr, nullptr, 17};
static const MethodInfo* g_textureGlobalAnisotropicLimitsMethod = nullptr;
static bool g_textureGlobalAnisotropicLimitsApplied = false;
static bool g_textureReady = false;

__attribute__((noinline))
static void ufr_hook_texture_limit(int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalLimit, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() ? 0 : requested, method);
    g_textureLimitCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static void ufr_hook_texture_budget(float requested, const MethodInfo* method)
{
    auto original = (void(*)(float, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalBudget, __ATOMIC_ACQUIRE);
    float floor = cfg_texture_budget();
    // Preserve a higher game-requested budget and pass invalid requests through unchanged.
    original(cfg_texture_force() && floor > 0 && std::isfinite(requested)
        ? std::max(requested, floor) : requested, method);
    g_textureBudgetCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static void ufr_hook_texture_all(bool requested, const MethodInfo* method)
{
    auto original = (void(*)(bool, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalAll, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() && cfg_texture_all() ? true : requested, method);
    g_textureAllCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static void ufr_hook_texture_mip_reduction(int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalMipReduction, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() ? 0 : requested, method);
    g_textureMipReductionCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static void ufr_hook_texture_quality_anisotropic(int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalQualityAnisotropic, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() ? 2 : requested, method);
}
__attribute__((noinline))
static void ufr_hook_texture_instance_anisotropic(int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalTextureAnisotropic, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() ? 2 : requested, method);
    g_textureTextureAnisotropicCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static void ufr_hook_texture_global_anisotropic_limits(int32_t forcedMin, int32_t globalMax,
                                                       const MethodInfo* method)
{
    auto original = (void(*)(int32_t, int32_t, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalGlobalAnisotropicLimits, __ATOMIC_ACQUIRE);
    original(cfg_texture_force() ? 8 : forcedMin,
             cfg_texture_force() ? 16 : globalMax, method);
    g_textureGlobalAnisotropicLimitsCalls.fetch_add(1, std::memory_order_relaxed);
}
__attribute__((noinline))
static int32_t ufr_hook_texture_tier(void* self, const MethodInfo* method)
{
    auto original = (int32_t(*)(void*, const MethodInfo*))
        __atomic_load_n(&g_textureOriginalTier, __ATOMIC_ACQUIRE);
    int32_t requested = original(self, method); // Preserve the IFix/game getter behavior.
    g_textureLastTier.store(requested, std::memory_order_relaxed);
    uint64_t count = g_textureTierCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    int32_t selected = cfg_texture_force() ? std::max(requested, g_textureHighTier) : requested;
    if (count <= 4) ULog("[TEX] HGTextureQuality tier requested=%d selected=%d", requested, selected);
    return selected;
}

// This client maps High/Medium/Low to 3000/2000/1000 and returns Int32.
// Check the complete selection sequence instead of treating enum High=0 as this value.
static bool ufr_texture_decode_tier(void* address, int32_t& high)
{
    std::vector<UFRRegion> regions;
    if (!ufr_regions(address, 160, regions)) return false;
    for (const auto& region : regions) if (!(region.protection & VM_PROT_EXECUTE)) return false;
    static const uint32_t selection[] = {
        0x7100041fu, 0x52817708u, 0x5280fa09u, 0x1a880128u,
        0x7100081fu, 0x52807d09u, 0x1a880120u
    };
    const uint32_t* words = (const uint32_t*)address;
    for (unsigned i = 0; i + 7 <= 40; ++i) {
        if (!memcmp(words + i, selection, sizeof(selection))) { high = 3000; return true; }
    }
    return false;
}

template<typename T>
static void ufr_texture_enforce(UFRTextureSetting& setting, T desired, bool floor = false)
{
    T current{};
    if (!setting.getter || !setting.setter || !ufr_texture_read(setting.getter, current)) return;
    if (!std::isfinite((double)current) || (floor ? current >= desired : current == desired)) return;
    if (setting.rejected && setting.rejectedValue == (double)current) return;
    void* args[] = {&desired};
    if (!invoke(setting.setter, nullptr, args)) {
        setting.rejected = true; setting.rejectedValue = (double)current;
        ULog("[TEX] %s setter failed; unchanged value will not be retried", setting.name);
        return;
    }
    ++setting.writes;
    T actual{};
    bool read = ufr_texture_read(setting.getter, actual);
    bool accepted = read && (floor ? actual >= desired : actual == desired);
    setting.rejected = !accepted;
    setting.rejectedValue = read ? (double)actual : (double)current;
    ULog("[TEX] %s before=%.3f requested=%.3f actual=%.3f read=%d accepted=%d",
         setting.name, (double)current, (double)desired, (double)actual, read, accepted);
}

static void ufr_texture_apply(void)
{
    if (!g_textureReady || !cfg_texture_force()) return;
    UFRFeatureScope scope("texture.apply");
    ufr_texture_enforce(g_textureSettings[0], int32_t{0});
    if (cfg_texture_budget() > 0) ufr_texture_enforce(g_textureSettings[1], cfg_texture_budget(), true);
    // Keep the game's streaming selector so camera-driven mip requests continue after teleport.
    ufr_texture_enforce(g_textureSettings[3], int32_t{0});
    if (cfg_texture_all()) ufr_texture_enforce(g_textureSettings[2], true);
    ufr_texture_enforce(g_textureSettings[4], int32_t{2});
    ufr_texture_enforce(g_textureTextureAnisotropic, int32_t{2});
    if (g_textureGlobalAnisotropicLimitsMethod && !g_textureGlobalAnisotropicLimitsApplied) {
        int32_t forcedMin = 8, globalMax = 16;
        void* args[] = {&forcedMin, &globalMax};
        if (invoke(g_textureGlobalAnisotropicLimitsMethod, nullptr, args)) {
            g_textureGlobalAnisotropicLimitsApplied = true;
            ULog("[TEX] global anisotropic limits requested forcedMin=%d globalMax=%d",
                 forcedMin, globalMax);
        }
    }
}

static NSMutableDictionary* ufr_texture_scalars(void)
{
    NSMutableDictionary* values = [NSMutableDictionary dictionary];
    for (const auto& setting : g_textureSettings) {
        if (setting.type == 8) { int32_t v; if (ufr_texture_read(setting.getter, v)) values[@(setting.name)] = @(v); }
        if (setting.type == 12) { float v; if (ufr_texture_read(setting.getter, v) && std::isfinite(v)) values[@(setting.name)] = @(v); }
        if (setting.type == 2) { bool v; if (ufr_texture_read(setting.getter, v)) values[@(setting.name)] = @(v); }
        if (setting.type == 17) { int32_t v; if (ufr_texture_read(setting.getter, v)) values[@(setting.name)] = @(v); }
        if (!values[@(setting.name)]) values[@(setting.name)] = [NSNull null];
    }
    int32_t textureAnisotropic = 0;
    values[@"textureAnisotropicFiltering"] =
        ufr_texture_read(g_textureTextureAnisotropic.getter, textureAnisotropic)
            ? (id)@(textureAnisotropic) : (id)[NSNull null];
    const char* assembly = "?";
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    const MethodInfo* streaming = ufr_texture_method(quality, "get_streamingMipmapsActive", 2, false);
    bool active = false;
    values[@"streamingMipmapsActive"] = ufr_texture_read(streaming, active) ? (id)@(active) : (id)[NSNull null];
    for (const char* prop : {"totalTextureMemory", "desiredTextureMemory", "targetTextureMemory",
                            "currentTextureMemory", "nonStreamingTextureMemory", "streamingMipmapUploadCount",
                            "streamingTextureCount", "streamingTexturePendingLoadCount", "streamingTextureLoadingCount"}) {
        std::string name = std::string("get_") + prop; uint64_t v = 0;
        const MethodInfo* method = ufr_texture_method(g_textureClass, name.c_str(), 11, false);
        values[@(prop)] = ufr_texture_read(method, v) ? (id)@(v) : (id)[NSNull null];
    }
    return values;
}

// Enumerate only for an explicit snapshot request, never per frame or on a one-second poll.
// Samples retain names, dimensions, and actual loaded/desired levels, never requested values as residency evidence.
static NSDictionary* ufr_texture_samples(void)
{
    auto classType = (const Il2CppType*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_type");
    auto typeObject = (Il2CppObject*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_object");
    auto length = (uintptr_t(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_array_length");
    auto header = (uint32_t(*)(void))dlsym(RTLD_DEFAULT, "il2cpp_array_object_header_size");
    auto pin = (uint32_t(*)(Il2CppObject*, bool))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new");
    auto release = (void(*)(uint32_t))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free");
    const char* assembly = "?";
    Il2CppClass* resources = ufr_find_loaded_class("UnityEngine", "Resources", &assembly);
    const MethodInfo* find = ufr_texture_method(resources, "FindObjectsOfTypeAll", 29, false, 18);
    if (!g_texture2DClass || !find || !classType || !typeObject || !length || !header || !pin || !release)
        return @{@"error": @"texture enumeration API/signature unavailable"};
    const Il2CppType* textureType = classType(g_texture2DClass);
    Il2CppObject* type = textureType ? typeObject(textureType) : nullptr;
    if (!type) return @{@"error": @"Texture2D type object unavailable"};
    void* args[] = {type}; Il2CppObject* exception = nullptr;
    Il2CppObject* array = f_runtime_invoke(find, nullptr, args, &exception);
    if (exception || !array) return @{@"error": @"texture enumeration failed"};
    uint32_t handle = pin(array, true);
    if (!handle) return @{@"error": @"texture array GC handle unavailable"};
    uintptr_t count = length(array), bytes = header();
    std::vector<UFRRegion> regions;
    if (count > 1000000 || bytes < 16 || bytes > 256 ||
        !ufr_regions(array, bytes + count * sizeof(void*), regions)) {
        release(handle); return @{@"error": @"texture array layout invalid"};
    }
    const char* props[] = {"width", "height", "mipmapCount", "loadedMipmapLevel",
                          "desiredMipmapLevel", "requestedMipmapLevel"};
    const MethodInfo* getters[6] = {};
    for (unsigned i = 0; i < 6; ++i) {
        std::string name = std::string("get_") + props[i];
        getters[i] = ufr_texture_method(i < 3 ? g_textureClass : g_texture2DClass, name.c_str(), 8, true);
    }
    const MethodInfo* streaming = ufr_texture_method(g_texture2DClass, "get_streamingMipmaps", 2, true);
    Il2CppClass* objectClass = ufr_find_loaded_class("UnityEngine", "Object", &assembly);
    const MethodInfo* nameGetter = ufr_texture_method(objectClass, "get_name", 14, true);
    NSMutableArray* samples = [NSMutableArray array];
    Il2CppObject** objects = (Il2CppObject**)((uint8_t*)array + bytes);
    uintptr_t stride = std::max(uintptr_t{1}, (count + 255) / 256);
    for (uintptr_t i = 0; i < count && samples.count < 256; i += stride) {
        Il2CppObject* object = objects[i]; if (!object) continue;
        NSMutableDictionary* row = [NSMutableDictionary dictionary]; row[@"index"] = @(i);
        for (unsigned k = 0; k < 6; ++k) {
            int32_t v = 0;
            row[@(props[k])] = ufr_texture_read(getters[k], v, object) ? (id)@(v) : (id)[NSNull null];
        }
        bool active = false;
        row[@"streamingMipmaps"] = ufr_texture_read(streaming, active, object) ? (id)@(active) : (id)[NSNull null];
        Il2CppObject* error = nullptr;
        Il2CppObject* name = nameGetter ? f_runtime_invoke(nameGetter, object, nullptr, &error) : nullptr;
        int32_t n = !error && name && f_string_length ? f_string_length(name) : 0;
        uint16_t* chars = n > 0 && n <= 512 && f_string_chars ? f_string_chars(name) : nullptr;
        row[@"name"] = chars ? [[NSString alloc] initWithCharacters:chars length:(NSUInteger)n] : @"unknown";
        [samples addObject:row];
    }
    release(handle);
    return @{@"totalObjects": @(count), @"sampleStride": @(stride), @"textures": samples};
}

static void ufr_texture_snapshot(NSString* label, bool samples)
{
    NSMutableDictionary* record = [NSMutableDictionary dictionaryWithDictionary:@{
        @"pid": @(getpid()), @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
        @"label": label, @"mode": @(cfg_texture()), @"force": @(cfg_texture_force()),
        @"forceAllRequested": @(cfg_texture_all()), @"budgetFloorMB": @(cfg_texture_budget()),
        @"settings": ufr_texture_scalars(), @"tierHighVerified": @(g_textureHighTier),
        @"tierOriginalLast": @(g_textureLastTier.load()), @"tierCalls": @(g_textureTierCalls.load()),
        @"anisotropicFilteringRequested": cfg_texture_force() ? (id)@2 : (id)[NSNull null],
        @"globalAnisotropicFilteringLimits": @{
            @"forcedMin": @8, @"globalMax": @16,
            @"requested": cfg_texture_force() ? (id)@{ @"forcedMin": @8, @"globalMax": @16 } : (id)[NSNull null],
            @"applied": @(g_textureGlobalAnisotropicLimitsApplied),
            @"setterInstalled": @(g_textureGlobalAnisotropicLimitsMethod != nullptr),
            @"calls": @(g_textureGlobalAnisotropicLimitsCalls.load()),
            @"readback": [NSNull null],
            @"readbackReason": @"UnityEngine.Texture exposes no public getter for the two global limits"
        },
        @"hooks": @{@"limit": @(__atomic_load_n(&g_textureOriginalLimit, __ATOMIC_ACQUIRE) != nullptr),
            @"budget": @(__atomic_load_n(&g_textureOriginalBudget, __ATOMIC_ACQUIRE) != nullptr),
            @"all": @(__atomic_load_n(&g_textureOriginalAll, __ATOMIC_ACQUIRE) != nullptr),
            @"mipReduction": @(__atomic_load_n(&g_textureOriginalMipReduction, __ATOMIC_ACQUIRE) != nullptr),
            @"tier": @(__atomic_load_n(&g_textureOriginalTier, __ATOMIC_ACQUIRE) != nullptr),
            @"qualityAnisotropic": @(__atomic_load_n(&g_textureOriginalQualityAnisotropic, __ATOMIC_ACQUIRE) != nullptr),
            @"textureAnisotropic": @(__atomic_load_n(&g_textureOriginalTextureAnisotropic, __ATOMIC_ACQUIRE) != nullptr)}
    }];
    if (samples) record[@"sample"] = ufr_texture_samples();
    NSString* tmp = NSTemporaryDirectory();
    NSString* archive = [NSString stringWithFormat:@"ufr-textures-%d-%llu.json", getpid(),
        (unsigned long long)(since_start() * 1000000)];
    NSData* data = [NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data || ![data writeToFile:[tmp stringByAppendingPathComponent:archive] atomically:YES]) {
        ULog("[TEX] snapshot write failed"); return;
    }
    [data writeToFile:[tmp stringByAppendingPathComponent:@"ufr-textures.status.json"] atomically:YES];
    ULog("[TEX] snapshot label=%s file=%s limit=%s currentBytes=%s tierCalls=%llu",
         label.UTF8String, archive.UTF8String, [[record[@"settings"][@"masterTextureLimit"] description] UTF8String],
         [[record[@"settings"][@"currentTextureMemory"] description] UTF8String],
         (unsigned long long)g_textureTierCalls.load());
}

static void ufr_texture_initialize(void)
{
    if (!cfg_texture() || g_textureReady) return;
    const char* assembly = "?";
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    g_textureClass = ufr_find_loaded_class("UnityEngine", "Texture", &assembly);
    g_texture2DClass = ufr_find_loaded_class("UnityEngine", "Texture2D", &assembly);
    for (auto& setting : g_textureSettings) {
        Il2CppClass* cls = setting.type == 2 ? g_textureClass : quality;
        std::string get = std::string("get_") + setting.name, set = std::string("set_") + setting.name;
        setting.getter = ufr_texture_method(cls, get.c_str(), setting.type, false);
        setting.setter = ufr_texture_method(cls, set.c_str(), 1, false, setting.type);
        ULog("[TEX] %s getter=%d setter=%d", setting.name, setting.getter != nullptr, setting.setter != nullptr);
    }
    g_textureTextureAnisotropic.getter = ufr_texture_method(g_textureClass, "get_anisotropicFiltering", 17, false);
    g_textureTextureAnisotropic.setter = ufr_texture_method(g_textureClass, "set_anisotropicFiltering", 1, false, 17);
    g_textureGlobalAnisotropicLimitsMethod = ufr_texture_two_int_method(
        g_textureClass, "SetGlobalAnisotropicFilteringLimits");
    ULog("[TEX] Texture.anisotropicFiltering getter=%d setter=%d globalLimits=%d",
         g_textureTextureAnisotropic.getter != nullptr, g_textureTextureAnisotropic.setter != nullptr,
         g_textureGlobalAnisotropicLimitsMethod != nullptr);
    g_textureReady = true;
    ULog("[TEX] mode=%d force=%d all=%d budgetFloorMB=%.0f code=%d (mip0=highest resolution)",
         cfg_texture(), cfg_texture_force(), cfg_texture_all(), cfg_texture_budget(), cfg_texture_code());
    ufr_texture_snapshot(@"before", false);
    if (cfg_texture_force() && cfg_texture_code()) {
        struct Hook { unsigned index; void* replacement; void** original; };
        for (const auto& hook : {Hook{0, (void*)ufr_hook_texture_limit, &g_textureOriginalLimit},
             Hook{1, (void*)ufr_hook_texture_budget, &g_textureOriginalBudget},
             Hook{2, (void*)ufr_hook_texture_all, &g_textureOriginalAll},
             Hook{3, (void*)ufr_hook_texture_mip_reduction, &g_textureOriginalMipReduction},
             Hook{4, (void*)ufr_hook_texture_quality_anisotropic, &g_textureOriginalQualityAnisotropic}}) {
            if (hook.index == 1 && cfg_texture_budget() == 0) continue;
            if (hook.index == 2 && !cfg_texture_all()) continue;
            auto& setting = g_textureSettings[hook.index];
            void* address = setting.setter ? ufr_method_address(setting.setter, setting.name) : nullptr;
            if (address) ufr_trace_entry(address, hook.replacement, hook.original, setting.name);
        }
        void* textureAnisotropicAddress = g_textureTextureAnisotropic.setter
            ? ufr_method_address(g_textureTextureAnisotropic.setter, "Texture.set_anisotropicFiltering") : nullptr;
        if (textureAnisotropicAddress)
            ufr_trace_entry(textureAnisotropicAddress, (void*)ufr_hook_texture_instance_anisotropic,
                            &g_textureOriginalTextureAnisotropic, "Texture.set_anisotropicFiltering");
        void* limitsAddress = g_textureGlobalAnisotropicLimitsMethod
            ? ufr_method_address(g_textureGlobalAnisotropicLimitsMethod,
                                 "Texture.SetGlobalAnisotropicFilteringLimits") : nullptr;
        if (limitsAddress)
            ufr_trace_entry(limitsAddress, (void*)ufr_hook_texture_global_anisotropic_limits,
                            &g_textureOriginalGlobalAnisotropicLimits,
                            "Texture.SetGlobalAnisotropicFilteringLimits");
        Il2CppClass* tierClass = ufr_find_loaded_class("Beyond.Scripts.Quality.Components", "HGTextureQuality", &assembly);
        const MethodInfo* tier = ufr_texture_method(tierClass, "get_textureQualityTier", 8, true);
        void* address = tier ? ufr_method_address(tier, "HGTextureQuality.get_textureQualityTier") : nullptr;
        if (address && ufr_texture_decode_tier(address, g_textureHighTier)) {
            ufr_trace_entry(address, (void*)ufr_hook_texture_tier, &g_textureOriginalTier,
                            "HGTextureQuality.get_textureQualityTier");
        } else ULog("[TEX] HGTextureQuality mapping/signature unverified; tier hook skipped");
    }
    ufr_texture_apply();
    ufr_texture_snapshot(@"after", false);
}

static void ufr_texture_tick(void)
{
    if (!cfg_texture() || !g_textureReady) return;
    ufr_texture_apply();
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-textures.request"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:path]) return;
    NSString* label = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nullptr];
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    label = [label stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (!label.length || label.length > 80) label = @"manual";
    ufr_texture_snapshot(label, true);
}
