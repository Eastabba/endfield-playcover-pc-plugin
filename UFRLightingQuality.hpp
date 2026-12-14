// Build-verified lighting quality hooks and restoration policy.
#pragma once

#include <unordered_map>
#include <array>

// The mobile package keeps most shadow decisions in the HG render-pipeline
// setting object. Unity QualitySettings.shadowDistance alone cannot bring a
// shadow back when the package has disabled the CSM / character / punctual
// shadow passes. The HG properties return constructed SettingParameter<T>
// objects in the live client. They are inspected through metadata and
// runtime-invoke only; no field offsets or guessed native generic ABI hooks are
// used. A write path is added only after the live object kind and the exact
// setter/refresh signatures have been verified.

struct UFRLightingGenericMethodShape {
    const MethodInfo* method;
    char name[96];
    char returnTypeName[160];
    char parameterTypeNames[4][160];
    int returnType;
    int parameterTypes[4];
    uint32_t parameterCount;
    uint32_t flags;
    bool isStatic;
    bool candidateValueSetter;
};

struct UFRLightingGenericFieldShape {
    char name[96];
    char typeName[160];
    int type;
    int32_t offset;
    uint32_t flags;
};

struct UFRLightingGenericEntry {
    const char* name;
    const MethodInfo* getter;
    const Il2CppType* returnType;
    Il2CppClass* wrapperClass;
    char returnTypeName[160];
    bool boxedRead;
    bool valueRead;
    int valueKind;
    int32_t intValue;
    float floatValue;
    bool boolValue;
    bool defaultRead;
    int defaultKind;
    int32_t defaultIntValue;
    float defaultFloatValue;
    bool defaultBoolValue;
    int32_t lastIntRequested;
    int32_t lastIntSelected;
    float lastFloatRequested;
    float lastFloatSelected;
    int lastBoolRequested;
    int lastBoolSelected;
    bool overrideRead;
    bool isFromCodeRead;
    bool shouldRefreshRead;
    char valueString[192];
    char defaultValueString[192];
    bool wrapperIsValueType;
    bool objectClassMatchesWrapper;
    bool wrapperReferenceStable;
    Il2CppObject* lastWrapperObject;
    uint64_t wrapperIdentityChanges;
    uint32_t methodCount;
    uint32_t fieldCount;
    uint64_t valueGetterCalls;
    UFRLightingGenericMethodShape methods[48];
    UFRLightingGenericFieldShape fields[32];
    bool shapeLogged;
    const MethodInfo* overrideMethod;
    const MethodInfo* markFeatureDirtyMethod;
    int overrideParameterType;
    bool overrideMethodFound;
    bool overrideAttempted;
    bool overrideVerified;
    int overrideValueKind;
    bool overrideBoolValue;
    int32_t overrideIntValue;
    float overrideFloatValue;
    uint64_t overrideCalls;
    uint64_t markFeatureDirtyCalls;

    UFRLightingGenericEntry(const char* value)
        : name(value), getter(nullptr), returnType(nullptr), wrapperClass(nullptr),
          boxedRead(false), valueRead(false), valueKind(-1), intValue(0), floatValue(NAN),
          boolValue(false), defaultRead(false), defaultKind(-1), defaultIntValue(0),
          defaultFloatValue(NAN), defaultBoolValue(false), lastIntRequested(INT32_MIN),
          lastIntSelected(INT32_MIN),
          lastFloatRequested(NAN), lastFloatSelected(NAN), lastBoolRequested(-1), lastBoolSelected(-1),
          overrideRead(false), isFromCodeRead(false), shouldRefreshRead(false),
          wrapperIsValueType(false),
          objectClassMatchesWrapper(false), wrapperReferenceStable(false), lastWrapperObject(nullptr),
          wrapperIdentityChanges(0), methodCount(0), fieldCount(0), valueGetterCalls(0), shapeLogged(false),
          overrideMethod(nullptr), markFeatureDirtyMethod(nullptr), overrideParameterType(-1),
          overrideMethodFound(false), overrideAttempted(false), overrideVerified(false),
          overrideValueKind(-1), overrideBoolValue(false), overrideIntValue(0),
          overrideFloatValue(NAN), overrideCalls(0), markFeatureDirtyCalls(0) {
        memset(returnTypeName, 0, sizeof(returnTypeName));
        memset(valueString, 0, sizeof(valueString));
        memset(defaultValueString, 0, sizeof(defaultValueString));
        memset(methods, 0, sizeof(methods));
        memset(fields, 0, sizeof(fields));
    }
};

struct UFRLightingBoolEntry {
    const char* name;
    bool desired;
    const MethodInfo* method;
    void* original;
    bool installed;
    int lastOriginal;
    int lastSelected;
    uint64_t calls;
};

struct UFRLightingFloatEntry {
    const char* name;
    float floorValue;
    float capValue;
    const MethodInfo* method;
    void* original;
    bool installed;
    float lastOriginal;
    float lastSelected;
    uint64_t calls;
};

struct UFRLightingQualityEntry {
    const char* name;
    int32_t desired;
    const MethodInfo* getter;
    const MethodInfo* setter;
    void* originalSetter;
    bool installed;
    int32_t lastValue;
    uint64_t calls;
};

static std::atomic<bool> g_lightingReady{false};
static std::atomic<bool> g_lightingPipelineFound{false};
static std::atomic<bool> g_lightingSettingsFound{false};
static std::atomic<uint64_t> g_lightingApplyCalls{0};
static std::atomic<uint64_t> g_lightingInvokeFailures{0};
static std::atomic<uint64_t> g_lightingHookCalls{0};
static bool g_lightingMissingLogged = false;
static bool g_lightingStatusWritten = false;
// The generic HG setting reflection is intentionally detailed for offline
// diagnosis and can produce a large JSON document.  Serializing it on the
// one-second main-queue maintenance timer created visible frame hitches, so
// keep the runtime status cadence independent from the quality setter cadence.
static double g_lightingLastStatusWrite = -1000.0;
static std::atomic<uint64_t> g_lightingStatusWriteGateNs{0};
static double g_lightingLastApply = -1000.0;
static void* g_lightingPipelineObject = nullptr;
static void* g_lightingSettingsObject = nullptr;
static uint32_t g_lightingPipelineHandle = 0;
static uint32_t g_lightingSettingsHandle = 0;
static const MethodInfo* g_lightingCurrentPipelineMethod = nullptr;
static const MethodInfo* g_lightingSettingParametersMethod = nullptr;
static const MethodInfo* g_lightingForceLOD0Method = nullptr;
static bool g_lightingForceLOD0Static = false;
static std::atomic<uint64_t> g_lightingForceLOD0Calls{0};
static std::atomic<uint64_t> g_lightingForceLOD0Failures{0};
static bool g_lightingForceLOD0Logged = false;
static Il2CppClass* g_lightingPipelineClass = nullptr;
static Il2CppClass* g_lightingSettingsClass = nullptr;

// These names are all present in the current HGSettingParameters metadata.
// The two cascade-occlusion switches are deliberately forced off: they are
// culling optimisations and can discard a valid cascade even while CSM is on.
static UFRLightingBoolEntry g_lightingBools[] = {
    {"csmEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    {"enableShadowProxy", true, nullptr, nullptr, false, -1, -1, 0},
    // Native high profile is false; enabling the mask without observing its
    // render target caused the outdoor sun projection to disappear.
    {"enableScreenSpaceShadowMask", false, nullptr, nullptr, false, -1, -1, 0},
    {"characterShadowEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    {"punctualLightShadowEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    {"hdplsCharacterShadowEnabled", false, nullptr, nullptr, false, -1, -1, 0},
    {"asmEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    {"shadowDecalProjectorEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    // The live package exposed this exact shadow-related switch as false even
    // after CSM and QualitySettings were forced to their highest values.  It
    // controls the short-range contact-shadow contribution, so force the
    // actual SettingParameter rather than merely recording the option.
    // The default policy leaves contact shadows at the package value. Effect
    // level 2 opts in through the same wrapper, while GPU pass evidence stays
    // separate from this CPU parameter write.
    {"contactShadowEnableParam", false, nullptr, nullptr, false, -1, -1, 0},
    {"visSHEnabled", true, nullptr, nullptr, false, -1, -1, 0},
    // These two mobile-profile switches were observed as the remaining
    // lighting regressions: ambient occlusion was false and the HDPLS path
    // could request a reduced-resolution buffer.  Both have exact Bool
    // SettingParameter wrappers in the live client.
    {"gtaoEnable", false, nullptr, nullptr, false, -1, -1, 0},
    // SSR is an existing mobile HG pass. It is opt-in because the package
    // ships it disabled and setter/readback evidence is not GPU evidence.
    {"ssrEnable", false, nullptr, nullptr, false, -1, -1, 0},
    {"hdplsScreenSpaceReduceResolution", false, nullptr, nullptr, false, -1, -1, 0},
    {"csmStopRenderCharacterCascade", false, nullptr, nullptr, false, -1, -1, 0},
    {"csmEnableOcclusionCulling0", false, nullptr, nullptr, false, -1, -1, 0},
    {"csmEnableOcclusionCulling1", false, nullptr, nullptr, false, -1, -1, 0},
    {"csmEnableOcclusionCulling2", false, nullptr, nullptr, false, -1, -1, 0},
    {"csmEnableOcclusionCulling3", false, nullptr, nullptr, false, -1, -1, 0}
};

// Screen-size thresholds are minimum visible screen sizes.  Zero keeps a
// shadow caster eligible at any screen size. Constructed generic float
// wrappers remain read-only; the tested CSM tile/range pair is handled below.
static UFRLightingFloatEntry g_lightingFloats[] = {
    {"csmMaxDistance", 80.0f, NAN, nullptr, nullptr, false, NAN, NAN, 0},
    {"csmScreenSizeMin0", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0},
    {"csmScreenSizeMin1", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0},
    {"csmScreenSizeMin2", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0},
    {"csmScreenSizeMin3", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0},
    {"punctualLightShadowScreenSizeMin", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0},
    {"asmMaxDistance", 400.0f, NAN, nullptr, nullptr, false, NAN, NAN, 0},
    {"asmScreenSizeMin", NAN, 0.0f, nullptr, nullptr, false, NAN, NAN, 0}
};

static UFRLightingGenericEntry g_lightingGeneric[] = {
    {"csmEnabled"},
    {"enableShadowProxy"},
    {"enableScreenSpaceShadowMask"},
    {"characterShadowEnabled"},
    {"punctualLightShadowEnabled"},
    {"hdplsCharacterShadowEnabled"},
    {"asmEnabled"},
    {"shadowDecalProjectorEnabled"},
    {"visSHEnabled"},
    {"csmStopRenderCharacterCascade"},
    {"csmEnableOcclusionCulling0"},
    {"csmEnableOcclusionCulling1"},
    {"csmEnableOcclusionCulling2"},
    {"csmEnableOcclusionCulling3"},
    {"csmMaxDistance"},
    {"csmScreenSizeMin0"},
    {"csmScreenSizeMin1"},
    {"csmScreenSizeMin2"},
    {"csmScreenSizeMin3"},
    {"punctualLightShadowScreenSizeMin"},
    {"asmMaxDistance"},
    {"asmScreenSizeMin"},
    // Observe the actual HG shadow precision and PC light-effect settings.
    // Names outside the force lists below remain read-only until verified.
    {"csmShadowMapTileResolution"},
    {"csmSplitCount"},
    {"csmSplit0"},
    {"csmSplit1"},
    {"csmSplit2"},
    {"csmSplit3"},
    {"csmFadeInnerDistance"},
    {"characterShadowMapResolution"},
    {"hdplsAtlasHeight"},
    {"hdplsScreenSpaceReduceResolution"},
    {"asmShadowMapTileResolution"},
    {"contactShadowEnableParam"},
    {"gtaoEnable"},
    {"gtaoQualityLevel"},
    {"ssrEnable"},
    {"ssrRayMarchingSampleCount"},
    {"visSHHalfRez"},
    {"volumetricCloud"},
    {"lightShaft"},
    {"bloomEnabled"},
    {"bloomQuality"},
    {"reflectionProbeUseRGBAHalf"}
};

// Unity's enum ABI is a 32-bit scalar.  These are the documented enum values
// for ShadowQuality.All, ShadowResolution.VeryHigh, ShadowCascades.Four and
// ShadowProjection.StableFit; the setter is still resolved by its live
// signature before any value is sent.
static UFRLightingQualityEntry g_lightingQuality[] = {
    {"shadows", 2, nullptr, nullptr, nullptr, false, INT32_MIN, 0},
    // The Catalyst package's native high profile reads High / Two cascades.
    // VeryHigh / Four cascades are valid Unity enum values but produced no
    // sun projection in the live client, so keep the package-observed values.
    {"shadowResolution", 1, nullptr, nullptr, nullptr, false, INT32_MIN, 0},
    {"shadowCascades", 2, nullptr, nullptr, nullptr, false, INT32_MIN, 0},
    {"shadowProjection", 1, nullptr, nullptr, nullptr, false, INT32_MIN, 0}
};

static constexpr size_t UFR_LIGHTING_BOOL_COUNT = sizeof(g_lightingBools) / sizeof(g_lightingBools[0]);
static constexpr size_t UFR_LIGHTING_FLOAT_COUNT = sizeof(g_lightingFloats) / sizeof(g_lightingFloats[0]);
static constexpr size_t UFR_LIGHTING_QUALITY_COUNT = sizeof(g_lightingQuality) / sizeof(g_lightingQuality[0]);
static constexpr size_t UFR_LIGHTING_GENERIC_COUNT = sizeof(g_lightingGeneric) / sizeof(g_lightingGeneric[0]);

static void ufr_lighting_update_effect_desires(void)
{
    static std::atomic<bool> ssrSafetyLogged{false};
    if (cfg_ssr_requested() && !cfg_ssr_unsafe_experiment() &&
        !ssrSafetyLogged.exchange(true, std::memory_order_acq_rel)) {
        ULog("[LIGHT] SSR requested but blocked by safety gate; set UFR_SSR_UNSAFE_EXPERIMENT=1 only for an explicit crash audit");
    }
    for (auto& entry : g_lightingBools) {
        if (!strcmp(entry.name, "contactShadowEnableParam")) {
            entry.desired = cfg_contact_shadow();
        } else if (!strcmp(entry.name, "gtaoEnable")) {
            entry.desired = cfg_gtao();
        } else if (!strcmp(entry.name, "ssrEnable")) {
            entry.desired = cfg_ssr() && ufr_ssr_armed();
        } else if (!strcmp(entry.name, "hdplsScreenSpaceReduceResolution")) {
            entry.desired = false;
        }
    }
}

static bool ufr_lighting_bool_getter_hook(void* self, const MethodInfo* method);
static float ufr_lighting_float_getter_hook(void* self, const MethodInfo* method);
static void ufr_lighting_quality_setter_hook(int32_t requested, const MethodInfo* method);

static bool ufr_lighting_force(void)
{
    return cfg_effects_force();
}

static void ufr_lighting_note_exception(void)
{
    g_lightingInvokeFailures.fetch_add(1, std::memory_order_relaxed);
}

static const MethodInfo* ufr_lighting_find_quality_method(Il2CppClass* cls, const char* name,
                                                            bool setter)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type ||
        !f_type_get_type || !f_method_get_param) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), name)) continue;
        uint32_t implementation = 0;
        if (!(f_method_get_flags(method, &implementation) & 0x10)) continue;
        uint32_t count = f_method_get_param_count(method);
        int returnType = f_type_get_type(f_method_get_return_type(method));
        if ((!setter && count != 0) || (setter && count != 1)) continue;
        if (!setter) {
            // QualitySettings enum getters have appeared as both enum and
            // value-type codes across Unity 2021/2022 AOT builds.  The name
            // is unique, so accept any non-void scalar/value return and read
            // its boxed 32-bit payload below.
            if (returnType == UFR_PRECISION_VOID) continue;
        } else {
            if (returnType != UFR_PRECISION_VOID) continue;
            const Il2CppType* parameter = f_method_get_param(method, 0);
            int parameterType = parameter ? f_type_get_type(parameter) : -1;
            if (parameterType < 0 || ufr_precision_is_byref(parameter)) continue;
        }
        return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_lighting_find_setting_method(Il2CppClass* cls, const char* name,
                                                           int returnType)
{
    char getterName[96];
    snprintf(getterName, sizeof(getterName), "get_%s", name);
    const MethodInfo* exact = ufr_precision_find_method(cls, getterName, returnType, true, {});
    if (exact) return exact;
    // HGSettingParameters is a value type in this package.  A few Unity AOT
    // revisions report its property return as a value-type code even when the
    // source property is bool/float; log the live shape and accept only the
    // expected semantic kind.
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_return_type || !f_type_get_type) return nullptr;
    using TypeNameFn = const char*(*)(const Il2CppType*);
    static TypeNameFn typeName = (TypeNameFn)dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), getterName) || f_method_get_param_count(method) != 0) continue;
        uint32_t implementation = 0;
        int actual = f_type_get_type(f_method_get_return_type(method));
        const Il2CppType* resultType = f_method_get_return_type(method);
        ULog("[LIGHT] HGSettingParameters.%s shape static=%d returnType=%d type=%s", getterName,
             (f_method_get_flags(method, &implementation) & 0x10) != 0, actual,
             typeName && resultType && typeName(resultType) ? typeName(resultType) : "?");
        if ((f_method_get_flags(method, &implementation) & 0x10) == 0 && actual == returnType)
            return method;
    }
    return nullptr;
}

static const char* ufr_lighting_type_name(const Il2CppType* type)
{
    using TypeNameFn = const char*(*)(const Il2CppType*);
    static TypeNameFn fn = (TypeNameFn)dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    return fn && type && fn(type) ? fn(type) : "?";
}

static void ufr_lighting_copy_text(char* destination, size_t capacity, const char* value)
{
    if (!destination || capacity == 0) return;
    snprintf(destination, capacity, "%s", value ?: "?");
}

static bool ufr_lighting_is_value_setter(const char* name)
{
    return name && (!strcmp(name, "set_paramValue") || !strcmp(name, "ChangeParamValue") ||
                    !strcmp(name, "OverrideWithString") || !strcmp(name, "markOverrided"));
}

static const MethodInfo* ufr_lighting_find_generic_getter(Il2CppClass* cls, const char* name)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type ||
        !f_type_get_type) return nullptr;
    char getterName[96];
    snprintf(getterName, sizeof(getterName), "get_%s", name);
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), getterName) || f_method_get_param_count(method) != 0) continue;
        uint32_t implementation = 0;
        if (f_method_get_flags(method, &implementation) & 0x10) continue;
        int returnType = f_type_get_type(f_method_get_return_type(method));
        if (returnType == 21) return method; // IL2CPP_TYPE_GENERICINST
    }
    return nullptr;
}

static void ufr_lighting_record_generic_shape(UFRLightingGenericEntry& entry, Il2CppClass* cls)
{
    if (!cls || entry.shapeLogged || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_param ||
        !f_method_get_return_type || !f_type_get_type) return;
    using ParentFn = Il2CppClass*(*)(Il2CppClass*);
    using ClassGetFieldsFn = void*(*)(Il2CppClass*, void**);
    using FieldGetNameFn = const char*(*)(void*);
    using FieldGetTypeFn = const Il2CppType*(*)(void*);
    using FieldGetFlagsFn = uint32_t(*)(void*);
    using FieldGetOffsetFn = int32_t(*)(void*);
    static ParentFn parent = (ParentFn)dlsym(RTLD_DEFAULT, "il2cpp_class_get_parent");
    static ClassGetFieldsFn classGetFields = (ClassGetFieldsFn)dlsym(RTLD_DEFAULT, "il2cpp_class_get_fields");
    static FieldGetNameFn fieldGetName = (FieldGetNameFn)dlsym(RTLD_DEFAULT, "il2cpp_field_get_name");
    static FieldGetTypeFn fieldGetType = (FieldGetTypeFn)dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    static FieldGetFlagsFn fieldGetFlags = (FieldGetFlagsFn)dlsym(RTLD_DEFAULT, "il2cpp_field_get_flags");
    static FieldGetOffsetFn fieldGetOffset = (FieldGetOffsetFn)dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");

    for (Il2CppClass* current = cls; current; current = parent ? parent(current) : nullptr) {
        void* iterator = nullptr;
        while (const MethodInfo* method = f_class_get_methods(current, &iterator)) {
            if (entry.methodCount >= sizeof(entry.methods) / sizeof(entry.methods[0])) break;
            const char* name = f_method_get_name(method);
            if (!name) continue;
            // The runtime can expose inherited methods again on a constructed
            // class. Keep one metadata row per method name/signature.
            bool duplicate = false;
            uint32_t params = f_method_get_param_count(method);
            int result = f_type_get_type(f_method_get_return_type(method));
            for (uint32_t i = 0; i < entry.methodCount; ++i) {
                if (!strcmp(entry.methods[i].name, name) && entry.methods[i].parameterCount == params &&
                    entry.methods[i].returnType == result) { duplicate = true; break; }
            }
            if (duplicate) continue;
            auto& shape = entry.methods[entry.methodCount++];
            memset(&shape, 0, sizeof(shape));
            shape.method = method;
            ufr_lighting_copy_text(shape.name, sizeof(shape.name), name);
            shape.returnType = result;
            shape.parameterCount = std::min<uint32_t>(params, 4);
            uint32_t implementation = 0;
            shape.flags = f_method_get_flags(method, &implementation);
            shape.isStatic = (shape.flags & 0x10) != 0;
            ufr_lighting_copy_text(shape.returnTypeName, sizeof(shape.returnTypeName),
                                   ufr_lighting_type_name(f_method_get_return_type(method)));
            shape.candidateValueSetter = ufr_lighting_is_value_setter(name);
            for (uint32_t p = 0; p < shape.parameterCount; ++p) {
                const Il2CppType* parameter = f_method_get_param(method, p);
                shape.parameterTypes[p] = parameter ? f_type_get_type(parameter) : -1;
                ufr_lighting_copy_text(shape.parameterTypeNames[p], sizeof(shape.parameterTypeNames[p]),
                                       ufr_lighting_type_name(parameter));
            }
            ULog("[LIGHT] SettingParameter<%s>.%s static=%d return=%d/%s params=%u setterCandidate=%d",
                 entry.name, shape.name, shape.isStatic, shape.returnType, shape.returnTypeName,
                 shape.parameterCount, shape.candidateValueSetter);
        }
        if (!classGetFields || !fieldGetName || !fieldGetType) continue;
        void* fieldIterator = nullptr;
        while (void* field = classGetFields(current, &fieldIterator)) {
            if (entry.fieldCount >= sizeof(entry.fields) / sizeof(entry.fields[0])) break;
            const char* name = fieldGetName(field);
            if (!name) continue;
            bool duplicate = false;
            for (uint32_t i = 0; i < entry.fieldCount; ++i)
                if (!strcmp(entry.fields[i].name, name)) { duplicate = true; break; }
            if (duplicate) continue;
            auto& shape = entry.fields[entry.fieldCount++];
            memset(&shape, 0, sizeof(shape));
            ufr_lighting_copy_text(shape.name, sizeof(shape.name), name);
            const Il2CppType* type = fieldGetType(field);
            shape.type = type ? f_type_get_type(type) : -1;
            ufr_lighting_copy_text(shape.typeName, sizeof(shape.typeName), ufr_lighting_type_name(type));
            shape.offset = fieldGetOffset ? fieldGetOffset(field) : -1;
            shape.flags = fieldGetFlags ? fieldGetFlags(field) : 0;
            ULog("[LIGHT] SettingParameter<%s> field=%s type=%d/%s offset=%d flags=0x%x",
                 entry.name, shape.name, shape.type, shape.typeName, shape.offset, shape.flags);
        }
        if (!parent) break;
    }
    entry.shapeLogged = true;
}

static void ufr_lighting_bind_generic_getters(void)
{
    if (!g_lightingSettingsClass) return;
    for (auto& entry : g_lightingGeneric) {
        if (entry.getter) continue;
        entry.getter = ufr_lighting_find_generic_getter(g_lightingSettingsClass, entry.name);
        if (!entry.getter) continue;
        entry.returnType = f_method_get_return_type ? f_method_get_return_type(entry.getter) : nullptr;
        ufr_lighting_copy_text(entry.returnTypeName, sizeof(entry.returnTypeName),
                               ufr_lighting_type_name(entry.returnType));
        ULog("[LIGHT] generic getter get_%s returnType=21 type=%s method=%p",
             entry.name, entry.returnTypeName, entry.getter);
    }
}

static bool ufr_lighting_generic_read_method(UFRLightingGenericEntry& entry,
                                             const UFRLightingGenericMethodShape& shape,
                                             Il2CppObject* boxed)
{
    if (!boxed || !f_runtime_invoke || !f_object_unbox || shape.parameterCount != 0 || shape.isStatic)
        return false;
    const MethodInfo* method = shape.method;
    if (!method) return false;
    // Only invoke no-argument accessors that are known to be observational.
    bool valueAccessor = !strcmp(shape.name, "get_paramValue") || !strcmp(shape.name, "get_value") ||
                         !strcmp(shape.name, "get_defaultValue") || !strcmp(shape.name, "get_overrided") ||
                         !strcmp(shape.name, "get_isFromCode") || !strcmp(shape.name, "get_shouldRefresh") ||
                         !strcmp(shape.name, "IsOverrided") || !strcmp(shape.name, "IsFromCode") ||
                         !strcmp(shape.name, "get_valueString");
    if (!valueAccessor) return false;
    const bool isDefault = !strcmp(shape.name, "get_defaultValue");
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, boxed, nullptr, &exception);
    if (exception || !result) { if (exception) ufr_lighting_note_exception(); return false; }
    void* bytes = f_object_unbox(result);
    int resultType = f_type_get_type ? f_type_get_type(f_method_get_return_type(method)) : -1;
    if (resultType == UFR_PRECISION_BOOL && bytes) {
        bool value = *(const bool*)bytes;
        if (!strcmp(shape.name, "get_overrided") || !strcmp(shape.name, "IsOverrided")) entry.overrideRead = value;
        else if (!strcmp(shape.name, "get_isFromCode") || !strcmp(shape.name, "IsFromCode")) entry.isFromCodeRead = value;
        else if (!strcmp(shape.name, "get_shouldRefresh")) entry.shouldRefreshRead = value;
        else if (isDefault) {
            entry.defaultBoolValue = value;
            entry.defaultKind = UFR_PRECISION_BOOL;
            entry.defaultRead = true;
        } else {
            entry.boolValue = value;
            entry.valueKind = UFR_PRECISION_BOOL;
            entry.valueRead = true;
        }
        return true;
    }
    if (resultType == UFR_PRECISION_INT && bytes) {
        if (isDefault) {
            memcpy(&entry.defaultIntValue, bytes, sizeof(entry.defaultIntValue));
            entry.defaultKind = UFR_PRECISION_INT;
            entry.defaultRead = true;
        } else {
            memcpy(&entry.intValue, bytes, sizeof(entry.intValue));
            entry.valueKind = UFR_PRECISION_INT;
            entry.valueRead = true;
        }
        return true;
    }
    if (resultType == UFR_PRECISION_FLOAT && bytes) {
        if (isDefault) {
            memcpy(&entry.defaultFloatValue, bytes, sizeof(entry.defaultFloatValue));
            entry.defaultKind = UFR_PRECISION_FLOAT;
            entry.defaultRead = std::isfinite(entry.defaultFloatValue);
            return entry.defaultRead;
        }
        memcpy(&entry.floatValue, bytes, sizeof(entry.floatValue));
        entry.valueKind = UFR_PRECISION_FLOAT;
        entry.valueRead = std::isfinite(entry.floatValue);
        return entry.valueRead;
    }
    if (resultType == 14 && result && f_string_length && f_string_chars) {
        int32_t length = f_string_length(result);
        const uint16_t* chars = f_string_chars(result);
        if (length >= 0 && length < (int32_t)sizeof(entry.valueString) / 2 && chars) {
            NSString* string = [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
            if (string) {
                char* destination = isDefault ? entry.defaultValueString : entry.valueString;
                size_t capacity = isDefault ? sizeof(entry.defaultValueString) : sizeof(entry.valueString);
                snprintf(destination, capacity, "%s", string.UTF8String ?: "");
                if (isDefault) entry.defaultRead = true;
                return true;
            }
        }
    }
    return false;
}

static const UFRLightingGenericMethodShape* ufr_lighting_find_generic_override_shape(
    UFRLightingGenericEntry& entry, int valueKind)
{
    for (uint32_t i = 0; i < entry.methodCount; ++i) {
        const auto& shape = entry.methods[i];
        if (strcmp(shape.name, "Override") || shape.isStatic || shape.parameterCount != 1 ||
            shape.returnType != UFR_PRECISION_VOID || shape.parameterTypes[0] != valueKind)
            continue;
        entry.overrideMethod = shape.method;
        entry.overrideParameterType = shape.parameterTypes[0];
        entry.overrideMethodFound = true;
        return &shape;
    }
    return nullptr;
}

static void ufr_lighting_bind_generic_mutators(UFRLightingGenericEntry& entry)
{
    // Bind the exact scalar Override(T) and no-argument dirty notification
    // methods from the constructed generic class.  The parameter type is
    // checked again at the call site; this prevents an overload or an
    // unrelated generic instantiation from receiving the wrong ABI payload.
    for (uint32_t i = 0; i < entry.methodCount; ++i) {
        const auto& shape = entry.methods[i];
        if (!entry.overrideMethod && !strcmp(shape.name, "Override") && !shape.isStatic &&
            shape.parameterCount == 1 && shape.returnType == UFR_PRECISION_VOID &&
            (shape.parameterTypes[0] == UFR_PRECISION_BOOL ||
             shape.parameterTypes[0] == UFR_PRECISION_INT ||
             shape.parameterTypes[0] == UFR_PRECISION_FLOAT)) {
            entry.overrideMethod = shape.method;
            entry.overrideParameterType = shape.parameterTypes[0];
            entry.overrideMethodFound = true;
        }
        if (!entry.markFeatureDirtyMethod && !strcmp(shape.name, "MarkFeatureDirty") &&
            !shape.isStatic && shape.parameterCount == 0 && shape.returnType == UFR_PRECISION_VOID)
            entry.markFeatureDirtyMethod = shape.method;
    }
}

static bool ufr_lighting_invoke_scalar_override(UFRLightingGenericEntry& entry,
                                                Il2CppObject* wrapper,
                                                int valueKind,
                                                const void* value)
{
    if (!wrapper || !value || entry.wrapperIsValueType || !entry.objectClassMatchesWrapper ||
        !f_runtime_invoke)
        return false;
    const UFRLightingGenericMethodShape* shape =
        ufr_lighting_find_generic_override_shape(entry, valueKind);
    if (!shape || !shape->method || shape->isStatic || shape->parameterCount != 1 ||
        shape->returnType != UFR_PRECISION_VOID || shape->parameterTypes[0] != valueKind)
        return false;
    void* arguments[1] = {const_cast<void*>(value)};
    Il2CppObject* exception = nullptr;
    entry.overrideAttempted = true;
    entry.overrideValueKind = valueKind;
    if (valueKind == UFR_PRECISION_BOOL) entry.overrideBoolValue = *(const bool*)value;
    else if (valueKind == UFR_PRECISION_INT) memcpy(&entry.overrideIntValue, value, sizeof(entry.overrideIntValue));
    else if (valueKind == UFR_PRECISION_FLOAT) memcpy(&entry.overrideFloatValue, value, sizeof(entry.overrideFloatValue));
    f_runtime_invoke(shape->method, wrapper, arguments, &exception);
    if (exception) {
        ufr_lighting_note_exception();
        return false;
    }
    entry.overrideCalls++;
    return true;
}

static bool ufr_lighting_mark_generic_dirty(UFRLightingGenericEntry& entry, Il2CppObject* wrapper)
{
    if (!wrapper || !entry.markFeatureDirtyMethod || !f_runtime_invoke) return false;
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(entry.markFeatureDirtyMethod, wrapper, nullptr, &exception);
    if (!strcmp(entry.name, "csmShadowMapTileResolution") ||
        !strcmp(entry.name, "csmFadeInnerDistance")) {
        if (exception) g_csmDirtyFailedWrappers.insert(wrapper);
        else g_csmDirtyFailedWrappers.erase(wrapper);
    }
    if (exception) {
        ufr_lighting_note_exception();
        return false;
    }
    entry.markFeatureDirtyCalls++;
    return true;
}

static void ufr_lighting_observe_generics(void)
{
    g_csmTileObservation = {};
    g_characterShadowObservation = {};
    g_csmRangeReadback = g_csmInnerFadeReadback = NAN;
    if (!g_lightingSettingsObject || !f_runtime_invoke || !f_method_get_return_type) return;
    using TypeGetClassFn = Il2CppClass*(*)(const Il2CppType*);
    using ClassIsValueTypeFn = bool(*)(Il2CppClass*);
    using ObjectGetClassFn = Il2CppClass*(*)(Il2CppObject*);
    static TypeGetClassFn typeGetClass = (TypeGetClassFn)dlsym(RTLD_DEFAULT, "il2cpp_type_get_class_or_element_class");
    static ClassIsValueTypeFn classIsValueType = (ClassIsValueTypeFn)dlsym(RTLD_DEFAULT, "il2cpp_class_is_valuetype");
    static ObjectGetClassFn objectGetClass = (ObjectGetClassFn)dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    for (auto& entry : g_lightingGeneric) {
        // A missing/throwing getter must not retain a previous wrapper's
        // authorization for a subsequent write or distance expansion.
        entry.valueRead = false;
        entry.defaultRead = false;
        entry.objectClassMatchesWrapper = false;
        if (!entry.getter) continue;
        Il2CppObject* exception = nullptr;
        Il2CppObject* boxed = f_runtime_invoke(entry.getter, g_lightingSettingsObject, nullptr, &exception);
        if (exception || !boxed) { if (exception) ufr_lighting_note_exception(); continue; }
        entry.boxedRead = true;
        if (!entry.wrapperClass && typeGetClass && entry.returnType)
            entry.wrapperClass = typeGetClass(entry.returnType);
        if (!entry.wrapperClass) continue;
        entry.wrapperIsValueType = classIsValueType && classIsValueType(entry.wrapperClass);
        Il2CppClass* objectClass = objectGetClass ? objectGetClass(boxed) : nullptr;
        entry.objectClassMatchesWrapper = objectClass && objectClass == entry.wrapperClass;
        if (entry.lastWrapperObject && entry.lastWrapperObject != boxed) entry.wrapperIdentityChanges++;
        if (entry.lastWrapperObject && entry.lastWrapperObject == boxed) entry.wrapperReferenceStable = true;
        entry.lastWrapperObject = boxed;
        ufr_lighting_record_generic_shape(entry, entry.wrapperClass);
        ufr_lighting_bind_generic_mutators(entry);
        entry.valueRead = false;
        entry.defaultRead = false;
        entry.valueKind = -1;
        entry.defaultKind = -1;
        memset(entry.valueString, 0, sizeof(entry.valueString));
        memset(entry.defaultValueString, 0, sizeof(entry.defaultValueString));
        for (uint32_t i = 0; i < entry.methodCount; ++i)
            ufr_lighting_generic_read_method(entry, entry.methods[i], boxed);
        if (classIsValueType && !entry.wrapperIsValueType && entry.objectClassMatchesWrapper &&
            entry.valueRead && entry.valueKind == UFR_PRECISION_INT) {
            if (!strcmp(entry.name, "csmShadowMapTileResolution") && ufr_csm_dirty_ready(boxed))
                g_csmTileObservation = {true, entry.intValue, since_start()};
            if (!strcmp(entry.name, "characterShadowMapResolution"))
                g_characterShadowObservation = {true, entry.intValue, since_start()};
        }
        if (classIsValueType && !entry.wrapperIsValueType && entry.objectClassMatchesWrapper &&
            entry.valueRead && entry.valueKind == UFR_PRECISION_FLOAT) {
            if (!strcmp(entry.name, "csmMaxDistance")) g_csmRangeReadback = entry.floatValue;
            if (!strcmp(entry.name, "csmFadeInnerDistance") && ufr_csm_dirty_ready(boxed))
                g_csmInnerFadeReadback = entry.floatValue;
        }
    }
}

static void ufr_lighting_install_bool(UFRLightingBoolEntry& entry)
{
    if (!entry.method || entry.installed || !cfg_rt_code() || cfg_observe()) return;
    void* address = ufr_method_address(entry.method, entry.name);
    if (address && ufr_trace_entry(address, (void*)ufr_lighting_bool_getter_hook,
                                   &entry.original, entry.name)) {
        entry.installed = true;
        ULog("[LIGHT] HGSettingParameters.%s hook installed", entry.name);
    } else if (address) {
        ULog("[LIGHT] HGSettingParameters.%s hook skipped by native prologue/signature guard", entry.name);
    }
}

static void ufr_lighting_install_float(UFRLightingFloatEntry& entry)
{
    if (!entry.method || entry.installed || !cfg_rt_code() || cfg_observe()) return;
    void* address = ufr_method_address(entry.method, entry.name);
    if (address && ufr_trace_entry(address, (void*)ufr_lighting_float_getter_hook,
                                   &entry.original, entry.name)) {
        entry.installed = true;
        ULog("[LIGHT] HGSettingParameters.%s hook installed", entry.name);
    } else if (address) {
        ULog("[LIGHT] HGSettingParameters.%s hook skipped by native prologue/signature guard", entry.name);
    }
}

static void ufr_lighting_install_quality(UFRLightingQualityEntry& entry)
{
    if (!entry.setter || entry.installed || !cfg_rt_code() || cfg_observe()) return;
    void* address = ufr_method_address(entry.setter, entry.name);
    if (address && ufr_trace_entry(address, (void*)ufr_lighting_quality_setter_hook,
                                   &entry.originalSetter, entry.name)) {
        entry.installed = true;
        ULog("[LIGHT] QualitySettings.set_%s hook installed", entry.name);
    } else if (address) {
        ULog("[LIGHT] QualitySettings.set_%s hook skipped by native prologue/signature guard", entry.name);
    }
}

__attribute__((noinline))
static bool ufr_lighting_bool_getter_hook(void* self, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("lighting.bool_getter", hookCalls);
    for (auto& entry : g_lightingBools) {
        if (method != entry.method) continue;
        auto original = (bool(*)(void*, const MethodInfo*))
            __atomic_load_n(&entry.original, __ATOMIC_ACQUIRE);
        if (!original) return entry.desired;
        bool requested = original(self, method);
        bool selected = ufr_lighting_force() ? entry.desired : requested;
        entry.lastOriginal = requested ? 1 : 0;
        entry.lastSelected = selected ? 1 : 0;
        entry.calls++;
        g_lightingHookCalls.fetch_add(1, std::memory_order_relaxed);
        return selected;
    }
    return false;
}

__attribute__((noinline))
static float ufr_lighting_float_getter_hook(void* self, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("lighting.float_getter", hookCalls);
    for (auto& entry : g_lightingFloats) {
        if (method != entry.method) continue;
        auto original = (float(*)(void*, const MethodInfo*))
            __atomic_load_n(&entry.original, __ATOMIC_ACQUIRE);
        if (!original) return std::isfinite(entry.floorValue) ? entry.floorValue :
            (std::isfinite(entry.capValue) ? entry.capValue : 0.0f);
        float requested = original(self, method);
        float selected = requested;
        if (ufr_lighting_force()) {
            if (std::isfinite(entry.floorValue)) selected = std::max(selected, entry.floorValue);
            if (std::isfinite(entry.capValue)) selected = std::min(selected, entry.capValue);
        }
        entry.lastOriginal = requested;
        entry.lastSelected = selected;
        entry.calls++;
        g_lightingHookCalls.fetch_add(1, std::memory_order_relaxed);
        return selected;
    }
    return 0.0f;
}

__attribute__((noinline))
static void ufr_lighting_quality_setter_hook(int32_t requested, const MethodInfo* method)
{
    static std::atomic<uint64_t> hookCalls{0}; ufr_feature_hook("lighting.quality_setter", hookCalls);
    for (auto& entry : g_lightingQuality) {
        if (method != entry.setter) continue;
        auto original = (void(*)(int32_t, const MethodInfo*))
            __atomic_load_n(&entry.originalSetter, __ATOMIC_ACQUIRE);
        if (!original) return;
        int32_t selected = ufr_lighting_force() ? entry.desired : requested;
        entry.lastValue = selected;
        entry.calls++;
        g_lightingHookCalls.fetch_add(1, std::memory_order_relaxed);
        original(selected, method);
        return;
    }
}

static bool ufr_lighting_read_bool(const MethodInfo* method, void* object, bool& value)
{
    if (!method || !object || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, object, nullptr, &exception);
    void* bytes = boxed && !exception ? f_object_unbox(boxed) : nullptr;
    if (!bytes) { if (exception) ufr_lighting_note_exception(); return false; }
    value = *(const bool*)bytes;
    return true;
}

static bool ufr_lighting_read_float(const MethodInfo* method, void* object, float& value)
{
    if (!method || !object || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, object, nullptr, &exception);
    void* bytes = boxed && !exception ? f_object_unbox(boxed) : nullptr;
    if (!bytes) { if (exception) ufr_lighting_note_exception(); return false; }
    memcpy(&value, bytes, sizeof(value));
    return std::isfinite(value);
}

static bool ufr_lighting_read_int(const MethodInfo* method, void* object, int32_t& value)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(method, object, nullptr, &exception);
    void* bytes = boxed && !exception ? f_object_unbox(boxed) : nullptr;
    if (!bytes) { if (exception) ufr_lighting_note_exception(); return false; }
    memcpy(&value, bytes, sizeof(value));
    return true;
}

static Il2CppObject* ufr_lighting_invoke_object(const MethodInfo* method, void* object)
{
    if (!method || !f_runtime_invoke) return nullptr;
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, object, nullptr, &exception);
    if (exception) { ufr_lighting_note_exception(); return nullptr; }
    return result;
}

static void ufr_lighting_refresh_objects(void)
{
    void* previousSettings = g_lightingSettingsObject;
    ufr_gc_replace(g_lightingPipelineObject, g_lightingPipelineHandle, nullptr);
    ufr_gc_replace(g_lightingSettingsObject, g_lightingSettingsHandle, nullptr);
    for (auto& entry : g_lightingGeneric) {
        entry.lastWrapperObject = nullptr;
        entry.wrapperReferenceStable = false;
        entry.objectClassMatchesWrapper = false;
        entry.valueRead = false;
        entry.defaultRead = false;
    }
    g_csmTileObservation = {};
    g_characterShadowObservation = {};
    g_csmRangeReadback = g_csmInnerFadeReadback = NAN;
    if (!g_lightingCurrentPipelineMethod || !g_lightingSettingParametersMethod) return;
    Il2CppObject* pipeline = ufr_lighting_invoke_object(g_lightingCurrentPipelineMethod, nullptr);
    if (!pipeline) return;
    Il2CppObject* settings = ufr_lighting_invoke_object(g_lightingSettingParametersMethod, pipeline);
    if (!settings) return;
    ufr_gc_replace(g_lightingPipelineObject, g_lightingPipelineHandle, pipeline);
    ufr_gc_replace(g_lightingSettingsObject, g_lightingSettingsHandle, settings);
    if (settings != previousSettings) {
        ULog("[LIGHT] live HGRenderPipeline.settingParameters=%p", settings);
    }
}

// HGRenderPipeline owns a package-level switch that bypasses the HLOD
// selector and keeps the highest mesh.  This is the real far-model path: the
// Unity LOD bias hooks below can only influence callers that still consult
// QualitySettings.  Invoke the exact managed method on the live pipeline
// object, and expose the result in the status file instead of treating the
// presence of the method as proof that it ran.
static void ufr_lighting_force_lod0(void)
{
    if (!cfg_distance_force_lod0() || !g_lightingForceLOD0Method ||
        !g_lightingPipelineObject || !f_runtime_invoke)
        return;
    Il2CppObject* exception = nullptr;
    void* object = g_lightingForceLOD0Static ? nullptr : g_lightingPipelineObject;
    f_runtime_invoke(g_lightingForceLOD0Method, object, nullptr, &exception);
    if (exception) {
        g_lightingForceLOD0Failures.fetch_add(1, std::memory_order_relaxed);
        if (!g_lightingForceLOD0Logged) {
            ULog("[DISTANCE] HGRenderPipeline.EnableForceLOD0 invoke raised an exception");
            g_lightingForceLOD0Logged = true;
        }
        return;
    }
    g_lightingForceLOD0Calls.fetch_add(1, std::memory_order_relaxed);
    if (!g_lightingForceLOD0Logged) {
        ULog("[DISTANCE] HGRenderPipeline.EnableForceLOD0 invoked on live pipeline");
        g_lightingForceLOD0Logged = true;
    }
}

static bool ufr_lighting_generic_desired_bool(const char* name, bool& desired)
{
    if (!strcmp(name, "contactShadowEnableParam")) {
        desired = cfg_contact_shadow();
        return true;
    }
    if (!strcmp(name, "gtaoEnable")) {
        desired = cfg_gtao();
        return true;
    }
    if (!strcmp(name, "ssrEnable")) {
        desired = cfg_ssr() && ufr_ssr_armed();
        return true;
    }
    if (!strcmp(name, "hdplsScreenSpaceReduceResolution")) {
        desired = false;
        return true;
    }
    for (const auto& entry : g_lightingBools) {
        if (!strcmp(entry.name, name)) {
            desired = entry.desired;
            return true;
        }
    }
    return false;
}

static bool ufr_lighting_generic_desired_float(const char* name, float current, float& desired)
{
    // Change only the PC inner fade. Split, distance, culling and ASM
    // values keep the native pipeline's coupled configuration.
    if (strcmp(name, "csmFadeInnerDistance") || cfg_csm_quality() == 0 ||
        !ufr_csm_force_enabled() || ufr_csm_build() != UFRCSMBuild::Endfield172 ||
        !ufr_csm_pc_fade_ready(g_csmTileObservation, since_start(), g_csmRangeReadback, current))
        return false;
    desired = 60.0f;
    return true;
}

static bool ufr_lighting_generic_desired_int(const char* name, int32_t current, int32_t& desired)
{
    if (!strcmp(name, "csmShadowMapTileResolution") && ufr_csm_force_enabled()) {
        const auto build = ufr_csm_build();
        if (build == UFRCSMBuild::Unsupported) return false;
        desired = ufr_csm_tile(ufr_csm_build_profile(build, cfg_csm_quality()), current);
        return desired != current;
    }
    if (cfg_ssr() && ufr_ssr_armed() && !strcmp(name, "ssrRayMarchingSampleCount")) {
        const int32_t cap = cfg_ssr_samples();
        if (current < cap) { desired = cap; return true; }
        desired = current;
        return false;
    }
    // Native high profile is csmStopRenderCharacterCascade=2 and
    // asmShadowMapTileResolution=128 on this Catalyst package.  The earlier
    // 0/256 override removed the live sun-shadow path, so these parameters
    // stay read-only pending GPU evidence.
    (void)name;
    (void)current;
    desired = current;
    return false;
}

static bool ufr_lighting_generic_value_matches_override(const UFRLightingGenericEntry& entry)
{
    if (!entry.overrideAttempted || !entry.valueRead || entry.valueKind != entry.overrideValueKind)
        return false;
    if (entry.overrideValueKind == UFR_PRECISION_BOOL)
        return entry.boolValue == entry.overrideBoolValue;
    if (entry.overrideValueKind == UFR_PRECISION_INT)
        return entry.intValue == entry.overrideIntValue;
    if (entry.overrideValueKind == UFR_PRECISION_FLOAT)
        return std::isfinite(entry.floatValue) &&
               std::fabs(entry.floatValue - entry.overrideFloatValue) <= 0.0001f;
    return false;
}

static bool ufr_lighting_apply_generic_overrides(void)
{
    if (!ufr_lighting_force() || !g_lightingSettingsObject) return false;
    bool wrote = false;
    for (auto& entry : g_lightingGeneric) {
        Il2CppObject* wrapper = entry.lastWrapperObject;
        if (!wrapper || entry.wrapperIsValueType || !entry.objectClassMatchesWrapper ||
            !entry.overrideMethodFound || !entry.valueRead)
            continue;
        if (entry.valueKind == UFR_PRECISION_BOOL) {
            bool desired = false;
            if (!ufr_lighting_generic_desired_bool(entry.name, desired) || entry.boolValue == desired)
                continue;
            if (ufr_lighting_invoke_scalar_override(entry, wrapper, UFR_PRECISION_BOOL, &desired)) {
                // SSR's render-graph resources are created lazily by the
                // package. MarkFeatureDirty immediately after enabling the
                // wrapper can rebuild the graph before those resources exist
                // and crashes the Unity main thread on the login transition.
                // Let the engine consume the wrapper on its normal next-frame
                // refresh; an explicit opt-in can still force the dirty path
                // for diagnosis.
                const bool dirty = strcmp(entry.name, "ssrEnable") != 0 ||
                    cfg_integer("UFR_SSR_MARK_DIRTY", 0, 0, 1) != 0;
                if (dirty) ufr_lighting_mark_generic_dirty(entry, wrapper);
                else ULog("[LIGHT] ssrEnable override accepted; deferred MarkFeatureDirty");
                wrote = true;
            }
        } else if (entry.valueKind == UFR_PRECISION_FLOAT) {
            const bool csmFade = !strcmp(entry.name, "csmFadeInnerDistance");
            if (csmFade && !entry.markFeatureDirtyMethod) continue;
            if (csmFade && !ufr_csm_dirty_ready(wrapper)) {
                ufr_lighting_mark_generic_dirty(entry, wrapper);
                wrote = true;
                continue;
            }
            float desired = NAN;
            if (!ufr_lighting_generic_desired_float(entry.name, entry.floatValue, desired) ||
                !std::isfinite(desired) || std::fabs(entry.floatValue - desired) <= 0.0001f)
                continue;
            if (ufr_lighting_invoke_scalar_override(entry, wrapper, UFR_PRECISION_FLOAT, &desired)) {
                if (csmFade) g_csmFadeOverrideTouched = true;
                ufr_lighting_mark_generic_dirty(entry, wrapper);
                wrote = true;
            }
        } else if (entry.valueKind == UFR_PRECISION_INT) {
            const bool csmTile = !strcmp(entry.name, "csmShadowMapTileResolution");
            if (csmTile && !entry.markFeatureDirtyMethod) continue;
            if (csmTile && !ufr_csm_dirty_ready(wrapper)) {
                // Retry notification without trusting our partially completed
                // previous write. Until it succeeds this wrapper stays blocked.
                ufr_lighting_mark_generic_dirty(entry, wrapper);
                wrote = true;
                continue;
            }
            int32_t desired = entry.intValue;
            if (!ufr_lighting_generic_desired_int(entry.name, entry.intValue, desired) ||
                entry.intValue == desired)
                continue;
            if (ufr_lighting_invoke_scalar_override(entry, wrapper, UFR_PRECISION_INT, &desired)) {
                if (csmTile) g_csmTileOverrideTouched = true;
                ufr_lighting_mark_generic_dirty(entry, wrapper);
                wrote = true;
            }
        }
    }
    return wrote;
}

static void ufr_lighting_verify_generic_overrides(void)
{
    for (auto& entry : g_lightingGeneric)
        if (entry.overrideAttempted) entry.overrideVerified = ufr_lighting_generic_value_matches_override(entry);
}

static void ufr_lighting_log_changes(void)
{
    for (const auto& entry : g_lightingBools) {
        if (entry.lastOriginal < 0) continue;
        static std::unordered_map<const char*, int> last;
        auto it = last.find(entry.name);
        if (it == last.end() || it->second != entry.lastOriginal) {
            ULog("[LIGHT] %s original=%s selected=%s calls=%llu",
                 entry.name, entry.lastOriginal ? "true" : "false",
                 entry.lastSelected ? "true" : "false",
                 (unsigned long long)entry.calls);
            last[entry.name] = entry.lastOriginal;
        }
    }
    for (const auto& entry : g_lightingFloats) {
        if (!std::isfinite(entry.lastOriginal)) continue;
        static std::unordered_map<const char*, float> last;
        auto it = last.find(entry.name);
        if (it == last.end() || std::fabs(it->second - entry.lastOriginal) > 0.0001f) {
            ULog("[LIGHT] %s original=%.4f selected=%.4f calls=%llu",
                 entry.name, entry.lastOriginal, entry.lastSelected,
                 (unsigned long long)entry.calls);
            last[entry.name] = entry.lastOriginal;
        }
    }
}

static NSDictionary* ufr_lighting_generic_status(void)
{
    NSMutableDictionary* status = [NSMutableDictionary dictionary];
    for (const auto& entry : g_lightingGeneric) {
        NSMutableArray* methods = [NSMutableArray array];
        NSMutableArray* fields = [NSMutableArray array];
        NSMutableArray* setters = [NSMutableArray array];
        for (uint32_t i = 0; i < entry.methodCount; ++i) {
            const auto& shape = entry.methods[i];
            NSMutableDictionary* method = [NSMutableDictionary dictionaryWithDictionary:@{
                @"name": [NSString stringWithUTF8String:shape.name] ?: @"?",
                @"returnType": @(shape.returnType),
                @"returnTypeName": [NSString stringWithUTF8String:shape.returnTypeName] ?: @"?",
                @"parameterCount": @(shape.parameterCount),
                @"static": @(shape.isStatic),
                @"candidateValueSetter": @(shape.candidateValueSetter)
            }];
            NSMutableArray* parameters = [NSMutableArray array];
            for (uint32_t p = 0; p < shape.parameterCount; ++p)
                [parameters addObject:@{ @"type": @(shape.parameterTypes[p]),
                                         @"typeName": [NSString stringWithUTF8String:shape.parameterTypeNames[p]] ?: @"?" }];
            method[@"parameters"] = parameters;
            [methods addObject:method];
            if (shape.candidateValueSetter) [setters addObject:method];
        }
        for (uint32_t i = 0; i < entry.fieldCount; ++i) {
            const auto& shape = entry.fields[i];
            [fields addObject:@{
                @"name": [NSString stringWithUTF8String:shape.name] ?: @"?",
                @"type": @(shape.type),
                @"typeName": [NSString stringWithUTF8String:shape.typeName] ?: @"?",
                @"offset": @(shape.offset),
                @"flags": @(shape.flags)
            }];
        }
        id value = [NSNull null];
        if (entry.valueRead) {
            if (entry.valueKind == UFR_PRECISION_BOOL) value = @(entry.boolValue);
            else if (entry.valueKind == UFR_PRECISION_INT) value = @(entry.intValue);
            else if (entry.valueKind == UFR_PRECISION_FLOAT) value = @(entry.floatValue);
        } else if (entry.valueString[0]) value = [NSString stringWithUTF8String:entry.valueString] ?: [NSNull null];
        id defaultValue = [NSNull null];
        if (entry.defaultRead) {
            if (entry.defaultKind == UFR_PRECISION_BOOL) defaultValue = @(entry.defaultBoolValue);
            else if (entry.defaultKind == UFR_PRECISION_INT) defaultValue = @(entry.defaultIntValue);
            else if (entry.defaultKind == UFR_PRECISION_FLOAT) defaultValue = @(entry.defaultFloatValue);
        } else if (entry.defaultValueString[0]) {
            defaultValue = [NSString stringWithUTF8String:entry.defaultValueString] ?: [NSNull null];
        }
        status[[NSString stringWithUTF8String:entry.name]] = @{
            @"getterFound": @(entry.getter != nullptr),
            @"boxedRead": @(entry.boxedRead),
            @"returnType": [NSString stringWithUTF8String:entry.returnTypeName] ?: @"?",
            @"wrapperClass": entry.wrapperClass ? @YES : @NO,
            @"wrapperIsValueType": @(entry.wrapperIsValueType),
            @"objectClassMatchesWrapper": @(entry.objectClassMatchesWrapper),
            @"wrapperReferenceStable": @(entry.wrapperReferenceStable),
            @"wrapperIdentityChanges": @(entry.wrapperIdentityChanges),
            @"currentValue": value,
            @"valueKind": @(entry.valueKind),
            @"defaultValue": defaultValue,
            @"defaultValueKind": @(entry.defaultKind),
            @"overrided": entry.overrideRead ? @YES : @NO,
            @"isFromCode": entry.isFromCodeRead ? @YES : @NO,
            @"shouldRefresh": entry.shouldRefreshRead ? @YES : @NO,
            @"overrideMethodFound": @(entry.overrideMethodFound),
            @"overrideParameterType": @(entry.overrideParameterType),
            @"overrideAttempted": @(entry.overrideAttempted),
            @"overrideVerified": @(entry.overrideVerified),
            @"overrideCalls": @(entry.overrideCalls),
            @"markFeatureDirtyFound": @(entry.markFeatureDirtyMethod != nullptr),
            @"markFeatureDirtyCalls": @(entry.markFeatureDirtyCalls),
            @"methods": methods,
            @"candidateSetters": setters,
            @"fields": fields
        };
    }
    return status;
}

static void ufr_lighting_write_status(void)
{
    // This is the single expensive diagnostics path: the generated document
    // is roughly 700 KB and NSData's atomic write includes fsync.  Keep the
    // guard at the writer itself because initialization, the periodic apply
    // path, and late object discovery can all request a status snapshot.
    // The maintenance path must never turn a diagnostic file into a frame
    // pacing dependency.
    struct timespec nowTS;
    if (clock_gettime(CLOCK_MONOTONIC, &nowTS) != 0) return;
    const uint64_t nowNs = uint64_t(nowTS.tv_sec) * 1000000000ull + uint64_t(nowTS.tv_nsec);
    uint64_t previousNs = g_lightingStatusWriteGateNs.load(std::memory_order_acquire);
    for (;;) {
        const uint64_t intervalNs = (uint64_t)(cfg_status_interval() * 1000000000.0);
        if (previousNs != 0 && nowNs >= previousNs && nowNs - previousNs < intervalNs)
            return;
        if (g_lightingStatusWriteGateNs.compare_exchange_weak(
                previousNs, nowNs, std::memory_order_acq_rel, std::memory_order_acquire))
            break;
    }
    NSMutableDictionary* bools = [NSMutableDictionary dictionary];
    for (const auto& entry : g_lightingBools) {
        bools[[NSString stringWithUTF8String:entry.name]] = @{
            @"installed": @(entry.installed),
            @"original": entry.lastOriginal < 0 ? (id)[NSNull null] : @(entry.lastOriginal != 0),
            @"selected": entry.lastSelected < 0 ? (id)[NSNull null] : @(entry.lastSelected != 0),
            @"desired": @(entry.desired),
            @"calls": @(entry.calls)
        };
    }
    NSMutableDictionary* floats = [NSMutableDictionary dictionary];
    for (const auto& entry : g_lightingFloats) {
        floats[[NSString stringWithUTF8String:entry.name]] = @{
            @"installed": @(entry.installed),
            @"original": std::isfinite(entry.lastOriginal) ? @(entry.lastOriginal) : (id)[NSNull null],
            @"selected": std::isfinite(entry.lastSelected) ? @(entry.lastSelected) : (id)[NSNull null],
            @"floor": std::isfinite(entry.floorValue) ? @(entry.floorValue) : (id)[NSNull null],
            @"cap": std::isfinite(entry.capValue) ? @(entry.capValue) : (id)[NSNull null],
            @"calls": @(entry.calls)
        };
    }
    NSMutableDictionary* quality = [NSMutableDictionary dictionary];
    for (const auto& entry : g_lightingQuality) {
        quality[[NSString stringWithUTF8String:entry.name]] = @{
            @"getterFound": @(entry.getter != nullptr),
            @"setterFound": @(entry.setter != nullptr),
            @"installed": @(entry.installed),
            @"desired": @(entry.desired),
            @"current": entry.lastValue == INT32_MIN ? (id)[NSNull null] : @(entry.lastValue),
            @"calls": @(entry.calls)
        };
    }
    NSDictionary* status = @{
        @"enabled": @(cfg_distance() != 0),
        @"forceRequested": @(ufr_lighting_force()),
        @"effectPolicy": @{
            @"level": @(cfg_effects()),
            @"forceRequested": @(cfg_effects_force()),
            @"ssrRequested": @(cfg_ssr_requested()),
            @"ssrUnsafeExperiment": @(cfg_ssr_unsafe_experiment()),
            @"ssrEnabledByPolicy": @(cfg_ssr()),
            @"ssrSampleCap": @(cfg_ssr_samples()),
            @"cpuSettingEvidence": @"wrapper Override/readback only; GPU pass and visible image require separate evidence",
            @"gpuPassEvidence": @"unobserved by this policy writer"
        },
        @"ready": @(g_lightingReady.load(std::memory_order_acquire)),
        @"pipelineFound": @(g_lightingPipelineFound.load(std::memory_order_acquire)),
        @"settingsFound": @(g_lightingSettingsFound.load(std::memory_order_acquire)),
        @"livePipelineObject": g_lightingPipelineObject ? @YES : @NO,
        @"liveSettingsObject": g_lightingSettingsObject ? @YES : @NO,
        @"forceLOD0": @{
            @"methodFound": @(g_lightingForceLOD0Method != nullptr),
            @"static": @(g_lightingForceLOD0Static),
            @"requested": @(cfg_distance_force_lod0()),
            @"calls": @(g_lightingForceLOD0Calls.load(std::memory_order_relaxed)),
            @"failures": @(g_lightingForceLOD0Failures.load(std::memory_order_relaxed))
        },
        @"applyCalls": @(g_lightingApplyCalls.load(std::memory_order_relaxed)),
        @"hookCalls": @(g_lightingHookCalls.load(std::memory_order_relaxed)),
        @"invokeFailures": @(g_lightingInvokeFailures.load(std::memory_order_relaxed)),
        @"hgSettingParameters": bools,
        @"genericSettingParameters": ufr_lighting_generic_status(),
        @"qualitySettings": quality,
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-lighting.status.json"];
    if (![data writeToFile:path atomically:YES]) ULog("[LIGHT] status write failed");
}

static bool ufr_lighting_initialize(void)
{
    if (!cfg_distance() || g_lightingReady.load(std::memory_order_acquire))
        return g_lightingReady.load(std::memory_order_acquire);
    ufr_lighting_update_effect_desires();
    const char* assembly = "?";
    g_lightingPipelineClass = ufr_precision_find_class("HGRenderPipeline", &assembly);
    g_lightingSettingsClass = ufr_precision_find_class("HGSettingParameters", &assembly);
    if (!g_lightingPipelineClass && !g_lightingSettingsClass) {
        if (!g_lightingMissingLogged) {
            ULog("[LIGHT] HGRenderPipeline/HGSettingParameters not loaded yet");
            g_lightingMissingLogged = true;
        }
        return false;
    }
    g_lightingPipelineFound.store(g_lightingPipelineClass != nullptr, std::memory_order_release);
    g_lightingSettingsFound.store(g_lightingSettingsClass != nullptr, std::memory_order_release);
    if (g_lightingPipelineClass) {
        ufr_precision_log_shapes(g_lightingPipelineClass, "HGRenderPipeline", "get_currentPipeline");
        ufr_precision_log_shapes(g_lightingPipelineClass, "HGRenderPipeline", "get_settingParameters");
        ufr_precision_log_shapes(g_lightingPipelineClass, "HGRenderPipeline", "EnableForceLOD0");
        g_lightingCurrentPipelineMethod = ufr_precision_find_method(
            g_lightingPipelineClass, "get_currentPipeline", UFR_PRECISION_CLASS, false, {});
        g_lightingSettingParametersMethod = ufr_precision_find_method(
            g_lightingPipelineClass, "get_settingParameters", UFR_PRECISION_CLASS, true, {});
        if (!g_lightingSettingParametersMethod)
            g_lightingSettingParametersMethod = ufr_precision_find_method(
                g_lightingPipelineClass, "get_settingParameters", UFR_PRECISION_VALUETYPE, true, {});
        g_lightingForceLOD0Method = ufr_precision_find_method(
            g_lightingPipelineClass, "EnableForceLOD0", UFR_PRECISION_VOID, false, {});
        if (g_lightingForceLOD0Method) {
            g_lightingForceLOD0Static = true;
        } else {
            g_lightingForceLOD0Method = ufr_precision_find_method(
                g_lightingPipelineClass, "EnableForceLOD0", UFR_PRECISION_VOID, true, {});
        }
    }
    if (g_lightingSettingsClass) {
        // The live package exposes these as SettingParameter<T> generic
        // instantiations, so bind them separately for metadata-only probing.
        ufr_lighting_bind_generic_getters();
        for (auto& entry : g_lightingBools) {
            entry.method = ufr_lighting_find_setting_method(g_lightingSettingsClass, entry.name,
                                                             UFR_PRECISION_BOOL);
            ufr_lighting_install_bool(entry);
        }
        for (auto& entry : g_lightingFloats) {
            entry.method = ufr_lighting_find_setting_method(g_lightingSettingsClass, entry.name,
                                                             UFR_PRECISION_FLOAT);
            ufr_lighting_install_float(entry);
        }
    }
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    if (quality) {
        for (auto& entry : g_lightingQuality) {
            char setterName[64];
            snprintf(setterName, sizeof(setterName), "set_%s", entry.name);
            char getterName[64];
            snprintf(getterName, sizeof(getterName), "get_%s", entry.name);
            entry.getter = ufr_lighting_find_quality_method(quality, getterName, false);
            entry.setter = ufr_lighting_find_quality_method(quality, setterName, true);
            ufr_lighting_install_quality(entry);
        }
    }
    bool any = g_lightingPipelineClass || g_lightingSettingsClass || quality;
    g_lightingReady.store(any, std::memory_order_release);
    ULog("[LIGHT] ready pipeline=%d settings=%d currentPipeline=%d settingParameters=%d quality=%d force=%d",
         g_lightingPipelineClass != nullptr, g_lightingSettingsClass != nullptr,
         g_lightingCurrentPipelineMethod != nullptr, g_lightingSettingParametersMethod != nullptr,
         quality != nullptr, ufr_lighting_force());
    return any;
}

static void ufr_lighting_apply_quality(void)
{
    if (!ufr_lighting_force() || !g_lightingReady.load(std::memory_order_acquire)) return;
    ufr_lighting_update_effect_desires();
    for (auto& entry : g_lightingQuality) {
        if (!entry.setter || !f_runtime_invoke) continue;
        void* args[] = {&entry.desired};
        Il2CppObject* exception = nullptr;
        f_runtime_invoke(entry.setter, nullptr, args, &exception);
        if (exception) { ufr_lighting_note_exception(); continue; }
        entry.lastValue = entry.desired;
        entry.calls++;
        g_lightingApplyCalls.fetch_add(1, std::memory_order_relaxed);
    }
}

static void ufr_lighting_apply(void)
{
    if (!cfg_distance() || !g_lightingReady.load(std::memory_order_acquire)) return;
    ufr_lighting_update_effect_desires();
    static int s_lastGtao = -2;
    static int s_lastContact = -2;
    const int curGtao = cfg_gtao() ? 1 : 0;
    const int curContact = cfg_contact_shadow() ? 1 : 0;
    const bool effectChanged = (s_lastGtao != curGtao) || (s_lastContact != curContact);
    double now = since_start();
    if (!effectChanged && now - g_lightingLastApply < 4.0) return;
    s_lastGtao = curGtao;
    s_lastContact = curContact;
    g_lightingLastApply = now;
    { UFRFeatureScope scope("lighting.refresh"); ufr_lighting_refresh_objects(); }
    { UFRFeatureScope scope("lighting.force_lod0"); ufr_lighting_force_lod0(); }
    { UFRFeatureScope scope("lighting.observe_generics"); ufr_lighting_observe_generics(); }
    bool genericWrites = false;
    { UFRFeatureScope scope("lighting.apply_generic"); genericWrites = ufr_lighting_apply_generic_overrides(); }
    if (genericWrites) {
        // Override(T) mutates the live reference wrapper.  Re-read the same
        // objects through their public accessors and only call the write
        // verified when the scalar actually changed to the requested value.
        { UFRFeatureScope scope("lighting.observe_generics.again"); ufr_lighting_observe_generics(); }
        { UFRFeatureScope scope("lighting.verify_generic.again"); ufr_lighting_verify_generic_overrides(); }
    } else {
        UFRFeatureScope scope("lighting.verify_generic");
        ufr_lighting_verify_generic_overrides();
    }
    { UFRFeatureScope scope("lighting.quality"); ufr_lighting_apply_quality(); }
    if (g_lightingSettingsObject) {
        for (auto& entry : g_lightingBools) {
            if (!entry.method) continue;
            bool value = false;
            if (entry.installed && entry.original) {
                auto original = (bool(*)(void*, const MethodInfo*))entry.original;
                value = original(g_lightingSettingsObject, entry.method);
            } else if (!ufr_lighting_read_bool(entry.method, g_lightingSettingsObject, value)) continue;
            entry.lastOriginal = value ? 1 : 0;
            entry.lastSelected = ufr_lighting_force() ? (entry.desired ? 1 : 0) : entry.lastOriginal;
        }
        for (auto& entry : g_lightingFloats) {
            if (!entry.method) continue;
            float value = NAN;
            if (entry.installed && entry.original) {
                auto original = (float(*)(void*, const MethodInfo*))entry.original;
                value = original(g_lightingSettingsObject, entry.method);
            } else if (!ufr_lighting_read_float(entry.method, g_lightingSettingsObject, value)) continue;
            entry.lastOriginal = value;
            entry.lastSelected = value;
            if (ufr_lighting_force()) {
                if (std::isfinite(entry.floorValue)) entry.lastSelected = std::max(entry.lastSelected, entry.floorValue);
                if (std::isfinite(entry.capValue)) entry.lastSelected = std::min(entry.lastSelected, entry.capValue);
            }
        }
    }
    for (auto& entry : g_lightingQuality) {
        if (!entry.getter || !f_runtime_invoke) continue;
        int32_t value = INT32_MIN;
        if (ufr_lighting_read_int(entry.getter, nullptr, value)) entry.lastValue = value;
    }
    g_lightingApplyCalls.fetch_add(1, std::memory_order_relaxed);
    ufr_lighting_log_changes();
    const double statusNow = since_start();
    if (statusNow - g_lightingLastStatusWrite >= cfg_status_interval()) {
        ufr_lighting_write_status();
        g_lightingLastStatusWrite = statusNow;
    }
}

static void ufr_lighting_tick(void)
{
    if (!cfg_distance()) return;
    if (!g_lightingReady.load(std::memory_order_acquire)) ufr_lighting_initialize();
    ufr_lighting_apply();
    if (g_lightingReady.load(std::memory_order_acquire) && !g_lightingStatusWritten) {
        ufr_lighting_write_status();
        g_lightingLastStatusWrite = since_start();
        g_lightingStatusWritten = true;
    }
}
