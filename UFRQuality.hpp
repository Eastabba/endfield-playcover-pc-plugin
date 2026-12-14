// Shared quality-policy types and runtime quality selection helpers.
#pragma once

// RuntimeQuality is the game's real quality controller.  Unity's
// QualitySettings only covers a small part of the client (most visibly
// texture streaming); the other settings are selected by QualityManager and
// its enum components.  This module deliberately discovers methods, enum
// values and instances at runtime so a client update cannot turn a guessed
// address or enum literal into a crash.

using UFRQualityClassGetFields = void*(*)(Il2CppClass*, void**);
using UFRQualityFieldGetName = const char*(*)(void*);
using UFRQualityFieldGetType = const Il2CppType*(*)(void*);
using UFRQualityFieldGetFlags = uint32_t(*)(void*);
using UFRQualityFieldStaticGetValue = void(*)(void*, void*);
using UFRQualityClassFromType = Il2CppClass*(*)(const Il2CppType*);
using UFRQualityClassGetName = const char*(*)(Il2CppClass*);
using UFRQualityClassGetNamespace = const char*(*)(Il2CppClass*);
using UFRQualityObjectGetClass = Il2CppClass*(*)(Il2CppObject*);

static UFRQualityClassGetFields q_class_get_fields = nullptr;
static UFRQualityFieldGetName q_field_get_name = nullptr;
static UFRQualityFieldGetType q_field_get_type = nullptr;
static UFRQualityFieldGetFlags q_field_get_flags = nullptr;
static UFRQualityFieldStaticGetValue q_field_static_get_value = nullptr;
static UFRQualityClassFromType q_class_from_type = nullptr;
static UFRQualityClassGetName q_class_get_name = nullptr;
static UFRQualityClassGetNamespace q_class_get_namespace = nullptr;
static UFRQualityObjectGetClass q_object_get_class = nullptr;

static std::atomic<bool> g_qualityReady{false};
static std::atomic<bool> g_qualityApplied{false};
static std::atomic<bool> g_qualityHookInstalled{false};
static std::atomic<uint64_t> g_qualityApplyCalls{0};
static std::atomic<uint64_t> g_qualityHookCalls{0};
static std::atomic<bool> g_qualityStatusQueued{false};
static std::atomic<bool> g_qualityNeedsRead{false};
static std::atomic<uint64_t> g_qualityInvokeFailures{0};
static bool g_qualityMissingLogged = false;
static bool g_qualityStatusWritten = false;
static Il2CppClass* g_qualityManager = nullptr;
static const char* g_qualityAssembly = "?";
static const MethodInfo* g_qualitySetter = nullptr;
static const MethodInfo* g_qualityCurrentGetter = nullptr;
static const MethodInfo* g_qualityDefaultGetter = nullptr;
static const MethodInfo* g_qualityCurrentVideoGetter = nullptr;
static const MethodInfo* g_qualityDefaultVideoGetter = nullptr;
static const MethodInfo* g_qualityInstanceGetter = nullptr;
static void* g_qualityInstance = nullptr;
static bool g_qualitySetterStatic = false;
static int32_t g_qualityDesiredValue = 0;
static const char* g_qualityDesiredName = "";
static int32_t g_qualityCurrentValue = INT32_MIN;
static int32_t g_qualityDefaultValue = INT32_MIN;
static int32_t g_qualityCurrentVideoValue = INT32_MIN;
static int32_t g_qualityDefaultVideoValue = INT32_MIN;
static double g_qualityLastApply = -1000.0;
static void* g_qualityOriginalSetter = nullptr;
static std::string g_qualityEnumEvidence;

// The instance hook is declared before the hook body so the post-call
// refresh can be deferred to the normal Unity-main-thread tick.  Calling an
// IL2CPP getter from inside a patched setter is needlessly re-entrant on some
// client builds; the atomic flag keeps the evidence read real without making
// the setter hook itself recursive.
static void ufr_quality_read_values(void* instance);

static void ufr_quality_resolve_api(void)
{
    if (!q_class_get_fields) q_class_get_fields = (UFRQualityClassGetFields)dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    if (!q_field_get_name) q_field_get_name = (UFRQualityFieldGetName)dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    if (!q_field_get_type) q_field_get_type = (UFRQualityFieldGetType)dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    if (!q_field_get_flags) q_field_get_flags = (UFRQualityFieldGetFlags)dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    if (!q_field_static_get_value) q_field_static_get_value = (UFRQualityFieldStaticGetValue)dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    if (!q_class_from_type) q_class_from_type = (UFRQualityClassFromType)dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    if (!q_class_get_name) q_class_get_name = (UFRQualityClassGetName)dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    if (!q_class_get_namespace) q_class_get_namespace = (UFRQualityClassGetNamespace)dlsym(RTLD_DEFAULT, "il2cpp_class_get_namespace");
    if (!q_object_get_class) q_object_get_class = (UFRQualityObjectGetClass)dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
}

static bool ufr_quality_method_is_static(const MethodInfo* method)
{
    if (!method || !f_method_get_flags) return false;
    uint32_t implementation = 0;
    return (f_method_get_flags(method, &implementation) & 0x10) != 0;
}

static int ufr_quality_type_code(const Il2CppType* type)
{
    return type && f_type_get_type ? f_type_get_type(type) : -1;
}

static const MethodInfo* ufr_quality_find_method(Il2CppClass* cls, const char* name, unsigned parameters,
                                                  int returnType = -1, bool staticOnly = false)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count ||
        !f_method_get_return_type || !f_type_get_type) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        const char* methodName = f_method_get_name(method);
        if (!methodName || strcmp(methodName, name) || f_method_get_param_count(method) != parameters) continue;
        if (staticOnly && !ufr_quality_method_is_static(method)) continue;
        if (returnType >= 0 && ufr_quality_type_code(f_method_get_return_type(method)) != returnType) continue;
        return method;
    }
    return nullptr;
}

static bool ufr_quality_read_boxed_int(const MethodInfo* method, void* instance, int32_t& result)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, instance, nullptr, &exception);
    void* value = boxed && !exception ? f_object_unbox(boxed) : nullptr;
    if (!value) return false;
    int type = ufr_quality_type_code(f_method_get_return_type(method));
    if (type != 2 && type != 8 && type != 9 && type != 17 && type != 20) return false;
    memcpy(&result, value, sizeof(result));
    return true;
}

static bool ufr_quality_call_value(const MethodInfo* method, void* instance, int32_t value)
{
    if (!method || !f_runtime_invoke) return false;
    void* args[1] = {&value};
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(method, instance, args, &exception);
    if (exception) {
        g_qualityInvokeFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

static bool ufr_quality_enum_value(const Il2CppType* type, const char* const* candidates,
                                   size_t candidateCount, int32_t& value, const char*& selected)
{
    ufr_quality_resolve_api();
    if (!type || !q_class_from_type || !q_class_get_fields || !q_field_get_name || !q_field_static_get_value)
        return false;
    Il2CppClass* enumClass = q_class_from_type(type);
    if (!enumClass) return false;
    void* iterator = nullptr;
    struct Candidate { const char* name; int rank; };
    std::vector<Candidate> found;
    std::vector<std::pair<std::string, int32_t>> allFields;
    while (void* field = q_class_get_fields(enumClass, &iterator)) {
        const char* fieldName = q_field_get_name(field);
        if (!fieldName) continue;
        if (q_field_get_flags && !(q_field_get_flags(field) & 0x10)) continue;
        int32_t raw = 0;
        q_field_static_get_value(field, &raw);
        if (allFields.size() < 64) allFields.emplace_back(fieldName, raw);
        for (size_t i = 0; i < candidateCount; ++i) {
            if (!strcmp(fieldName, candidates[i])) {
                found.push_back({fieldName, (int)i});
                break;
            }
        }
    }
    if (found.empty()) return false;
    auto best = std::min_element(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        return a.rank < b.rank;
    });
    void* field = nullptr;
    iterator = nullptr;
    while ((field = q_class_get_fields(enumClass, &iterator))) {
        const char* fieldName = q_field_get_name(field);
        if (fieldName && !strcmp(fieldName, best->name)) break;
    }
    if (!field) return false;
    int32_t raw = 0;
    q_field_static_get_value(field, &raw);
    value = raw;
    selected = best->name;
    const char* ns = q_class_get_namespace ? q_class_get_namespace(enumClass) : "";
    const char* cls = q_class_get_name ? q_class_get_name(enumClass) : "?";
    g_qualityEnumEvidence.clear();
    for (size_t i = 0; i < allFields.size(); ++i) {
        if (i) g_qualityEnumEvidence += ",";
        g_qualityEnumEvidence += allFields[i].first;
        g_qualityEnumEvidence += "=";
        g_qualityEnumEvidence += std::to_string(allFields[i].second);
    }
    ULog("[QUALITY] enum %s.%s fields=[%s] selected %s=%d", ns ?: "", cls ?: "?",
         g_qualityEnumEvidence.c_str(), selected, value);
    return true;
}

static void* ufr_quality_find_instance(Il2CppClass* cls)
{
    if (!cls || !f_runtime_invoke) return nullptr;
    for (const char* name : {"get_Instance", "get_instance", "get_Current", "get_current"}) {
        const MethodInfo* getter = ufr_quality_find_method(cls, name, 0, 18, true);
        if (!getter) continue;
        Il2CppObject* exception = nullptr;
        Il2CppObject* result = f_runtime_invoke(getter, nullptr, nullptr, &exception);
        if (result && !exception) {
            ULog("[QUALITY] manager instance via %s = %p", name, result);
            return result;
        }
    }
    return nullptr;
}

static void ufr_quality_write_status(void)
{
    NSMutableDictionary* status = [NSMutableDictionary dictionaryWithDictionary:@{
        @"enabled": @(cfg_quality() != 0),
        @"forceRequested": @(cfg_quality_force()),
        @"classFound": @(g_qualityManager != nullptr),
        @"assembly": [NSString stringWithUTF8String:g_qualityAssembly ?: "?"],
        @"setterFound": @(g_qualitySetter != nullptr),
        @"setterStatic": @(g_qualitySetterStatic),
        @"hookInstalled": @(g_qualityHookInstalled.load(std::memory_order_acquire)),
        @"instanceFound": @(g_qualityInstance != nullptr),
        @"desiredName": [NSString stringWithUTF8String:g_qualityDesiredName ?: ""],
        @"desiredValue": @(g_qualityDesiredValue),
        @"applied": @(g_qualityApplied.load(std::memory_order_acquire)),
        @"applyCalls": @(g_qualityApplyCalls.load(std::memory_order_relaxed)),
        @"hookCalls": @(g_qualityHookCalls.load(std::memory_order_relaxed)),
        @"invokeFailures": @(g_qualityInvokeFailures.load(std::memory_order_relaxed)),
        @"currentTier": g_qualityCurrentValue == INT32_MIN ? (id)[NSNull null] : @(g_qualityCurrentValue),
        @"defaultTier": g_qualityDefaultValue == INT32_MIN ? (id)[NSNull null] : @(g_qualityDefaultValue),
        @"currentVideoQuality": g_qualityCurrentVideoValue == INT32_MIN ? (id)[NSNull null] : @(g_qualityCurrentVideoValue),
        @"defaultVideoQuality": g_qualityDefaultVideoValue == INT32_MIN ? (id)[NSNull null] : @(g_qualityDefaultVideoValue),
        @"enumEvidence": [NSString stringWithUTF8String:g_qualityEnumEvidence.c_str()],
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    }];
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-quality.status.json"];
    if (![data writeToFile:path atomically:YES]) ULog("[QUALITY] status write failed");
}

static void ufr_quality_setter_instance_hook(void* self, int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(void*, int32_t, const MethodInfo*))
        __atomic_load_n(&g_qualityOriginalSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    if (ufr_runtime_stopping()) { original(self, requested, method); return; }
    int32_t selected = cfg_quality_force() ? g_qualityDesiredValue : requested;
    if (self) {
        g_qualityInstance = self;
        g_qualityNeedsRead.store(true, std::memory_order_release);
    }
    original(self, selected, method);
    uint64_t count = g_qualityHookCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    g_qualityApplied.store(cfg_quality_force(), std::memory_order_release);
    if (count <= 8 || cfg_debug())
        ULog("[QUALITY] setQualityTier instance requested=%d selected=%d call=%llu", requested, selected,
             (unsigned long long)count);
    if (count == 1 && !g_qualityStatusQueued.exchange(true, std::memory_order_acq_rel))
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { ufr_quality_write_status(); }
        });
}

static void ufr_quality_setter_static_hook(int32_t requested, const MethodInfo* method)
{
    auto original = (void(*)(int32_t, const MethodInfo*))
        __atomic_load_n(&g_qualityOriginalSetter, __ATOMIC_ACQUIRE);
    if (!original) return;
    if (ufr_runtime_stopping()) { original(requested, method); return; }
    int32_t selected = cfg_quality_force() ? g_qualityDesiredValue : requested;
    original(selected, method);
    uint64_t count = g_qualityHookCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    g_qualityApplied.store(cfg_quality_force(), std::memory_order_release);
    if (count <= 8 || cfg_debug())
        ULog("[QUALITY] SetQualityTier static requested=%d selected=%d call=%llu", requested, selected,
             (unsigned long long)count);
    if (count == 1 && !g_qualityStatusQueued.exchange(true, std::memory_order_acq_rel))
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { ufr_quality_write_status(); }
        });
}

static void ufr_quality_read_values(void* instance)
{
    g_qualityCurrentValue = INT32_MIN;
    g_qualityDefaultValue = INT32_MIN;
    g_qualityCurrentVideoValue = INT32_MIN;
    g_qualityDefaultVideoValue = INT32_MIN;
    if (g_qualityCurrentGetter && (ufr_quality_method_is_static(g_qualityCurrentGetter) || instance))
        ufr_quality_read_boxed_int(g_qualityCurrentGetter,
            ufr_quality_method_is_static(g_qualityCurrentGetter) ? nullptr : instance, g_qualityCurrentValue);
    if (g_qualityDefaultGetter && (ufr_quality_method_is_static(g_qualityDefaultGetter) || instance))
        ufr_quality_read_boxed_int(g_qualityDefaultGetter,
            ufr_quality_method_is_static(g_qualityDefaultGetter) ? nullptr : instance, g_qualityDefaultValue);
    if (g_qualityCurrentVideoGetter && (ufr_quality_method_is_static(g_qualityCurrentVideoGetter) || instance))
        ufr_quality_read_boxed_int(g_qualityCurrentVideoGetter,
            ufr_quality_method_is_static(g_qualityCurrentVideoGetter) ? nullptr : instance, g_qualityCurrentVideoValue);
    if (g_qualityDefaultVideoGetter && (ufr_quality_method_is_static(g_qualityDefaultVideoGetter) || instance))
        ufr_quality_read_boxed_int(g_qualityDefaultVideoGetter,
            ufr_quality_method_is_static(g_qualityDefaultVideoGetter) ? nullptr : instance, g_qualityDefaultVideoValue);
}

static bool ufr_quality_initialize(void)
{
    if (!cfg_quality() || g_qualityReady.load(std::memory_order_acquire)) return g_qualityReady.load(std::memory_order_acquire);
    ufr_quality_resolve_api();
    const char* assembly = "?";
    Il2CppClass* manager = ufr_find_loaded_class("Beyond.Scripts.Quality", "QualityManager", &assembly);
    if (!manager) {
        if (!g_qualityMissingLogged) { ULog("[QUALITY] RuntimeQuality QualityManager not loaded yet"); g_qualityMissingLogged = true; }
        return false;
    }
    g_qualityManager = manager;
    g_qualityAssembly = assembly ?: "?";
    g_qualityInstance = ufr_quality_find_instance(manager);
    g_qualityCurrentGetter = ufr_quality_find_method(manager, "get_currentTier", 0, -1, false);
    g_qualityDefaultGetter = ufr_quality_find_method(manager, "get_defaultTier", 0, -1, false);
    g_qualityCurrentVideoGetter = ufr_quality_find_method(manager, "GetCurrentVideoQuality", 0, -1, false);
    g_qualityDefaultVideoGetter = ufr_quality_find_method(manager, "GetDefaultVideoQuality", 0, -1, false);
    if (!g_qualityCurrentVideoGetter) g_qualityCurrentVideoGetter = ufr_quality_find_method(manager, "get_videoQuality", 0, -1, false);
    const char* videoCandidates[] = {"ExHigh", "Ultra", "VeryVeryHigh", "VeryHigh", "High", "Middle", "Medium", "Low"};
    const char* tierCandidates[] = {"Ultra", "VeryVeryHigh", "VeryHigh", "VeryHighPC", "PC600", "Percent100", "High", "Middle", "Medium", "Low"};
    for (const char* name : {"SetQualityTierByVideoQuality", "setQualityTier"}) {
        const MethodInfo* candidate = ufr_quality_find_method(manager, name, 1, 1, false);
        if (!candidate) continue;
        const Il2CppType* parameter = f_method_get_param ? f_method_get_param(candidate, 0) : nullptr;
        int32_t desired = 0; const char* selected = "";
        bool isVideo = !strcmp(name, "SetQualityTierByVideoQuality");
        const char* const* list = isVideo ? videoCandidates : tierCandidates;
        size_t count = isVideo ? sizeof(videoCandidates) / sizeof(videoCandidates[0]) : sizeof(tierCandidates) / sizeof(tierCandidates[0]);
        if (!ufr_quality_enum_value(parameter, list, count, desired, selected)) {
            ULog("[QUALITY] %s found but its parameter enum has no known high value; skipped", name);
            continue;
        }
        g_qualitySetter = candidate;
        g_qualitySetterStatic = ufr_quality_method_is_static(candidate);
        g_qualityDesiredValue = desired;
        g_qualityDesiredName = selected;
        break;
    }
    if (!g_qualitySetter) {
        // A client update may expose the central setter as an integer.  Keep
        // the status useful while refusing to guess a value or mutate it.
        const MethodInfo* integerSetter = ufr_quality_find_method(manager, "setQualityTier", 1, 1, false);
        if (integerSetter && f_method_get_param && ufr_quality_type_code(f_method_get_param(integerSetter, 0)) == 8)
            ULog("[QUALITY] setQualityTier(int) present; value intentionally not guessed");
    }
    ufr_quality_read_values(g_qualityInstance);
    g_qualityReady.store(true, std::memory_order_release);
    ULog("[QUALITY] manager assembly=%s setter=%s static=%d instance=%p desired=%s(%d) currentTier=%d defaultTier=%d currentVideo=%d defaultVideo=%d force=%d",
         g_qualityAssembly, g_qualitySetter ? "yes" : "no", g_qualitySetterStatic, g_qualityInstance,
         g_qualityDesiredName, g_qualityDesiredValue, g_qualityCurrentValue, g_qualityDefaultValue,
         g_qualityCurrentVideoValue, g_qualityDefaultVideoValue, cfg_quality_force());
    if (g_qualitySetter && cfg_rt_code()) {
        void* address = ufr_method_address(g_qualitySetter, "QualityManager.SetQualityTierByVideoQuality");
        void* replacement = g_qualitySetterStatic ? (void*)ufr_quality_setter_static_hook
                                                  : (void*)ufr_quality_setter_instance_hook;
        if (address && ufr_trace_entry(address, replacement, &g_qualityOriginalSetter,
                                       "QualityManager.SetQualityTierByVideoQuality")) {
            g_qualityHookInstalled.store(true, std::memory_order_release);
            ULog("[QUALITY] central setter hook installed; force is applied to every subsequent quality change");
        } else {
            ULog("[QUALITY] central setter hook skipped; value cannot be forced without a verified entry");
        }
    }
    // Apply once immediately after the verified hook is installed.  This
    // covers clients that set their quality tier before the plugin's first
    // periodic tick and makes the production profile a real runtime change,
    // rather than an option-only status entry.
    if (g_qualitySetter && cfg_quality_force()) {
        void* target = g_qualitySetterStatic ? nullptr : g_qualityInstance;
        if (g_qualitySetterStatic || target) {
            if (ufr_quality_call_value(g_qualitySetter, target, g_qualityDesiredValue)) {
                g_qualityApplied.store(true, std::memory_order_release);
                g_qualityApplyCalls.fetch_add(1, std::memory_order_relaxed);
                g_qualityNeedsRead.store(true, std::memory_order_release);
            }
        }
    }
    ufr_quality_write_status();
    return true;
}

static void ufr_quality_apply(void)
{
    if (!cfg_quality_force() || !g_qualityReady.load(std::memory_order_acquire) || !g_qualitySetter ||
        g_qualityHookInstalled.load(std::memory_order_acquire)) return;
    void* target = g_qualitySetterStatic ? nullptr : g_qualityInstance;
    if (!g_qualitySetterStatic && !target) return;
    double now = since_start();
    if (now - g_qualityLastApply < 4.0) return;
    g_qualityLastApply = now;
    if (ufr_quality_call_value(g_qualitySetter, target, g_qualityDesiredValue)) {
        g_qualityApplied.store(true, std::memory_order_release);
        g_qualityApplyCalls.fetch_add(1, std::memory_order_relaxed);
        ufr_quality_read_values(g_qualityInstance);
        ULog("[QUALITY] forced %s=%d applyCalls=%llu currentTier=%d currentVideo=%d",
             g_qualityDesiredName, g_qualityDesiredValue,
             (unsigned long long)g_qualityApplyCalls.load(std::memory_order_relaxed),
             g_qualityCurrentValue, g_qualityCurrentVideoValue);
        ufr_quality_write_status();
    }
}

static void ufr_quality_tick(void)
{
    if (!cfg_quality()) return;
    if (!g_qualityReady.load(std::memory_order_acquire)) ufr_quality_initialize();
    if (g_qualityReady.load(std::memory_order_acquire)) {
        if (!g_qualityInstance) g_qualityInstance = ufr_quality_find_instance(g_qualityManager);
        if (g_qualityNeedsRead.exchange(false, std::memory_order_acq_rel))
            ufr_quality_read_values(g_qualityInstance);
    }
    ufr_quality_apply();
    if (g_qualityReady.load(std::memory_order_acquire) && !g_qualityStatusWritten) {
        ufr_quality_write_status();
        g_qualityStatusWritten = true;
    }
}
