// Bounded scheduling state for character-snow observation probes.
#pragma once

namespace UFRCharacterSnowProbe {

static constexpr size_t ObjectHeader = 2 * sizeof(void*);

static bool Enabled() { return cfg_integer("UFR_CHAR_SNOW_PROBE", 0, 0, 1) != 0; }

struct Schedule {
    double next = 0;
    double sceneReadyAt = 0;
    bool scenePending = false;
    void SceneChanged(double now) {
        scenePending = true;
        sceneReadyAt = now + 0.5;
    }
    NSString* Take(double now, bool manual) {
        // Publish the scene change after the next observation window. A
        // manual request can still inspect the transition immediately.
        if (!manual && (scenePending ? now < sceneReadyAt : now < next)) return nil;
        NSString* trigger = manual ? @"manual" : scenePending ? @"scene-change" : @"periodic";
        if (scenePending && now >= sceneReadyAt) scenePending = false;
        next = now + 15;
        return trigger;
    }
};

struct BindingRetry {
    unsigned attempts = 0;
    double next = 0;
    bool Due(double now) const { return attempts < 4 && now >= next; }
    void Bound(double now, bool missingClasses) {
        attempts = missingClasses ? attempts + 1 : 4;
        next = now + 10;
    }
};

static bool FieldFits(size_t offset, size_t width, size_t start, size_t size)
{
    return offset >= start && offset <= size && width <= size - offset;
}

static NSDictionary* Available(id value) { return @{@"status": @"available", @"value": value}; }
static NSDictionary* Unavailable(NSString* reason) { return @{@"status": @"unavailable", @"reason": reason}; }

struct Reflection {
    char* (*typeName)(const Il2CppType*);
    void (*freeName)(void*);
    bool (*byref)(const Il2CppType*);
    bool (*isValueType)(Il2CppClass*);
    int32_t (*instanceSize)(Il2CppClass*);
    int32_t (*valueSize)(Il2CppClass*, uint32_t*);
    void* (*field)(Il2CppClass*, const char*);
    const Il2CppType* (*fieldType)(void*);
    Il2CppClass* (*fieldParent)(void*);
    uint32_t (*fieldFlags)(void*);
    size_t (*fieldOffset)(void*);
    const void* (*staticData)(Il2CppClass*);
    Il2CppObject* (*stringNew)(const char*);
    const MethodInfo* (*virtualMethod)(Il2CppObject*, const MethodInfo*);
    uint32_t (*weakNew)(Il2CppObject*, bool);
    Il2CppObject* (*weakTarget)(uint32_t);
    void (*weakFree)(uint32_t);
    Il2CppClass* (*classFromType)(const Il2CppType*);
    void* (*classGetFields)(Il2CppClass*, void**);
    const char* (*fieldName)(void*);
    void (*fieldStaticGetValue)(void*, void*);
};

static const Reflection& API()
{
#define UFR_SNOW_SYM(member, name) reinterpret_cast<decltype(Reflection::member)>(dlsym(RTLD_DEFAULT, "il2cpp_" name))
    static const Reflection api = {
        UFR_SNOW_SYM(typeName, "type_get_name"), UFR_SNOW_SYM(freeName, "free"),
        UFR_SNOW_SYM(byref, "type_is_byref"),
        UFR_SNOW_SYM(isValueType, "class_is_valuetype"), UFR_SNOW_SYM(instanceSize, "class_instance_size"),
        UFR_SNOW_SYM(valueSize, "class_value_size"), UFR_SNOW_SYM(field, "class_get_field_from_name"),
        UFR_SNOW_SYM(fieldType, "field_get_type"), UFR_SNOW_SYM(fieldParent, "field_get_parent"),
        UFR_SNOW_SYM(fieldFlags, "field_get_flags"), UFR_SNOW_SYM(fieldOffset, "field_get_offset"),
        UFR_SNOW_SYM(staticData, "class_get_static_field_data"), UFR_SNOW_SYM(stringNew, "string_new"),
        UFR_SNOW_SYM(virtualMethod, "object_get_virtual_method"),
        UFR_SNOW_SYM(weakNew, "gchandle_new_weakref"), UFR_SNOW_SYM(weakTarget, "gchandle_get_target"),
        UFR_SNOW_SYM(weakFree, "gchandle_free"),
        UFR_SNOW_SYM(classFromType, "class_from_type"), UFR_SNOW_SYM(classGetFields, "class_get_fields"),
        UFR_SNOW_SYM(fieldName, "field_get_name"), UFR_SNOW_SYM(fieldStaticGetValue, "field_static_get_value")
    };
#undef UFR_SNOW_SYM
    return api;
}

struct Type { const char* name; int kind; bool byref = false; };
static constexpr Type Void{"System.Void", 1}, Bool{"System.Boolean", 2}, Int{"System.Int32", 8},
    UInt{"System.UInt32", 9}, Float{"System.Single", 12}, String{"System.String", 14},
    Scene{"UnityEngine.SceneManagement.Scene", 0x11}, Object{"UnityEngine.Object", 0x12},
    Texture{"UnityEngine.Texture", 0x12}, Texture2D{"UnityEngine.Texture2D", 0x12},
    Shader{"UnityEngine.Shader", 0x12}, Material{"UnityEngine.Material", 0x12},
    Vector4{"UnityEngine.Vector4", 0x11},
    PerDrawType{"Beyond.Rendering.EntityRenderHelperCustomPerDrawType", 0x11},
    RendererMask{"Beyond.Rendering.EntityVFXRendererMask", 0x11},
    SnowCommonRenderingParam{"HG.Rendering.Runtime.Snow.SnowCommonRenderingParam", 0x12},
    SnowCommonRenderingParamRef{"HG.Rendering.Runtime.Snow.SnowCommonRenderingParam", 0x12, true},
    SnowCommonPreSettingParam{"HG.Rendering.Runtime.Snow.SnowCommonPreSettingParam", 0x12},
    HGCamera{"HG.Rendering.Runtime.HGCamera", 0x12};

static bool Matches(const Il2CppType* type, Type expected)
{
    const auto& api = API();
    if (!type || !api.typeName || !api.freeName || !api.byref || !f_type_get_type ||
        api.byref(type) != expected.byref || f_type_get_type(type) != expected.kind) return false;
    char* name = api.typeName(type);
    if (!name) return false;
    const size_t length = strlen(expected.name);
    const bool match = strcmp(name, expected.name) == 0 ||
        (expected.byref && strncmp(name, expected.name, length) == 0 && strcmp(name + length, "&") == 0);
    api.freeName(name);
    return match;
}

struct Method { const MethodInfo* value = nullptr; NSString* reason = @"class-unavailable"; };
static Method Find(Il2CppClass* cls, const char* name, bool isStatic, Type result,
                   std::initializer_list<Type> parameters = {})
{
    if (!cls) return {};
    if (!f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_return_type || !f_method_get_param ||
        !API().typeName || !API().freeName || !API().byref || !f_type_get_type)
        return {nullptr, @"method-reflection-unavailable"};
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        uint32_t implementation = 0;
        if (strcmp(f_method_get_name(method), name) || f_method_get_param_count(method) != parameters.size() ||
            bool(f_method_get_flags(method, &implementation) & 0x10u) != isStatic ||
            !Matches(f_method_get_return_type(method), result)) continue;
        unsigned index = 0;
        bool match = true;
        for (Type type : parameters)
            if (!Matches(f_method_get_param(method, index++), type)) { match = false; break; }
        if (match) return {method, nil};
    }
    return {nullptr, @"method-signature-unavailable"};
}

static bool ResolveEnumValue(const Il2CppType* type, Type expected, const char* fieldName, int32_t& value)
{
    const auto& api = API();
    if (!Matches(type, expected) || !api.classFromType || !api.classGetFields || !api.fieldName ||
        !api.fieldStaticGetValue || !api.fieldFlags || !api.field || !api.fieldType)
        return false;
    auto* cls = api.classFromType(type);
    if (!cls) return false;
    void* underlying = api.field(cls, "value__");
    if (!underlying || !Matches(api.fieldType(underlying), Int)) return false;
    void* iterator = nullptr;
    while (void* field = api.classGetFields(cls, &iterator)) {
        if (strcmp(api.fieldName(field), fieldName) || !(api.fieldFlags(field) & 0x10u)) continue;
        api.fieldStaticGetValue(field, &value);
        return true;
    }
    return false;
}

static bool ValidateVector4Type(const Il2CppType* type)
{
    const auto& api = API();
    if (!Matches(type, Vector4) || !api.classFromType || !api.valueSize || !api.field || !api.fieldOffset)
        return false;
    auto* cls = api.classFromType(type);
    uint32_t alignment = 0;
    if (!cls || api.valueSize(cls, &alignment) != sizeof(float) * 4 || alignment != alignof(float))
        return false;
    for (const auto& entry : {std::pair{"x", ObjectHeader}, std::pair{"y", ObjectHeader + sizeof(float)},
                              std::pair{"z", ObjectHeader + sizeof(float) * 2},
                              std::pair{"w", ObjectHeader + sizeof(float) * 3}}) {
        void* field = api.field(cls, entry.first);
        if (!field || api.fieldOffset(field) != entry.second) return false;
    }
    return true;
}

static Il2CppObject* Invoke(Method method, void* self, NSString* __strong& reason, void** args = nullptr)
{
    if (!method.value) { reason = method.reason; return nullptr; }
    if (!f_runtime_invoke) { reason = @"runtime-invoke-unavailable"; return nullptr; }
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method.value, self, args, &exception);
    reason = exception ? @"managed-exception" : nil;
    return exception ? nullptr : result;
}

template<typename T>
static bool Scalar(Method method, void* self, T& out, NSString* __strong& reason, void** args = nullptr)
{
    Il2CppObject* boxed = Invoke(method, self, reason, args);
    if (reason) return false;
    if (!boxed || !f_object_unbox) { reason = @"boxed-result-unavailable"; return false; }
    const void* raw = f_object_unbox(boxed);
    if (!raw) { reason = @"unbox-failed"; return false; }
    memcpy(&out, raw, sizeof(out));
    return true;
}

static NSString* CopyString(Il2CppObject* value)
{
    if (!value || !f_string_length || !f_string_chars) return nil;
    return [[NSString alloc] initWithCharacters:f_string_chars(value) length:f_string_length(value)];
}

struct Field { void* value = nullptr; size_t offset = 0; NSString* reason = @"class-unavailable"; };
static Field FindField(Il2CppClass* cls, const char* name, Type type, bool isStatic, size_t width)
{
    if (!cls) return {};
    const auto& api = API();
    if (!api.field || !api.fieldType || !api.fieldParent || !api.fieldFlags || !api.fieldOffset ||
        (!isStatic && !api.instanceSize))
        return {nullptr, 0, @"field-reflection-unavailable"};
    void* field = api.field(cls, name);
    if (!field || api.fieldParent(field) != cls || !Matches(api.fieldType(field), type) ||
        (api.fieldFlags(field) & 0x40u) || bool(api.fieldFlags(field) & 0x10u) != isStatic)
        return {nullptr, 0, @"field-signature-unavailable"};
    const size_t offset = api.fieldOffset(field);
    if (!isStatic) {
        int32_t size = api.instanceSize(cls);
        if (size < 0 || !FieldFits(offset, width, ObjectHeader, size))
            return {nullptr, 0, @"field-offset-outside-instance"};
    }
    return {field, offset, nil};
}

template<typename T>
static T Read(const void* address, size_t offset)
{
    T value;
    memcpy(&value, static_cast<const uint8_t*>(address) + offset, sizeof(value));
    return value;
}

static constexpr const char* QualityNames[] = {
    "characterSelfShadowOffLodQuality", "characterShadowTierLevel", "characterOutlineTierLevel"
};
struct InputField { const char* name; Type type; };
static constexpr InputField SnowFields[] = {
    {"enable", Int}, {"intensity", Float}, {"maxSnowHeight", Float}, {"snowRange", Float},
    {"snowTemporalTimeThreshold", Float}
};
static constexpr InputField RainFields[] = {
    {"enable", Int}, {"enableWetness", Int}, {"enableWetnessAffectSSR", Int}, {"intensity", Float},
    {"wetness", Float}, {"rainOcclusionMapRange", Float}
};
static constexpr const char* TextureNames[] = {"_CharacterSnowEffectTex", "_SnowDetailNormalTex", "_WetnessAtlas"};
static constexpr const char* KeywordNames[] = {
    "SNOW_FLAKE", "SNOW_COLLISION", "HG_ENABLE_WETNESS", "HG_RAIN_WETNESS_HIGH_QUALITY"
};

struct Observation {
    NSString* gate = @"observation-not-installed";
    bool armed = false;
    double at = -1;
    bool Take() {
        if (!armed) return false;
        armed = false;
        at = since_start();
        return true;
    }
    NSString* Missing(double now) const {
        if (gate) return gate;
        if (at < 0) return @"no-main-thread-call-observed";
        if (now - at > 3) return @"no-recent-main-thread-call";
        return nil;
    }
};

template<size_t N>
struct InputObservation {
    Observation recent;
    bool hasInput = false;
    size_t offsets[N]{};
    double values[N]{};

    void Capture(const void* input, const InputField (&fields)[N]) {
        if (!recent.Take()) return;
        hasInput = input != nullptr;
        if (!input) return;
        for (size_t i = 0; i < N; ++i)
            values[i] = fields[i].type.kind == Int.kind ? double(Read<int32_t>(input, offsets[i]))
                                                       : double(Read<float>(input, offsets[i]));
    }

    NSDictionary* Result(double now, const InputField (&fields)[N]) const {
        NSString* reason = recent.Missing(now);
        if (reason || !hasInput) return Unavailable(reason ?: @"native-returned-null");
        NSMutableDictionary* result = [@{@"observedAtSeconds": @(recent.at)} mutableCopy];
        for (size_t i = 0; i < N; ++i)
            result[@(fields[i].name)] = std::isfinite(values[i]) ? Available(@(values[i])) : Unavailable(@"non-finite-input");
        return Available([result copy]);
    }
};

struct CallEvidence {
    NSString* gate = @"observation-not-installed";
    uint64_t calls = 0;
    double windowAt = -1;
    double lastAt = -1;

    void BeginWindow(double now) { calls = 0; windowAt = now; lastAt = -1; }
    void Observe(double now) { ++calls; lastAt = now; }
    NSDictionary* Result() const {
        if (gate) return Unavailable(gate);
        NSMutableDictionary* value = [@{ @"calls": @(calls),
                            @"windowStartedAtSeconds": windowAt >= 0 ? Available(@(windowAt))
                                                                       : Unavailable(@"no-window-started"),
                            @"lastObservedAtSeconds": lastAt >= 0 ? Available(@(lastAt))
                                                                    : Unavailable(@"no-call-observed") } mutableCopy];
        return Available([value copy]);
    }
};

struct PerDrawObservation {
    NSString* gate = @"observation-not-installed";
    NSString* tryGate = @"observation-not-installed";
    int32_t channel = INT32_MIN;
    uint64_t setFloatCalls = 0;
    uint64_t snowEffectIntensityCalls = 0;
    uint64_t trySetSuccessCalls = 0;
    uint64_t trySetFailureCalls = 0;
    double windowAt = -1;
    double lastAt = -1;
    float last = 0;
    float max = 0;
    bool hasFiniteValue = false;
    bool allZero = true;
    bool nonFiniteValue = false;

    void BeginWindow(double now) {
        setFloatCalls = snowEffectIntensityCalls = trySetSuccessCalls = trySetFailureCalls = 0;
        windowAt = now;
        lastAt = -1;
        last = max = 0;
        hasFiniteValue = false;
        allZero = true;
        nonFiniteValue = false;
    }

    void ObserveSet(int32_t type, float value, double now) {
        if (windowAt < 0) BeginWindow(now);
        ++setFloatCalls;
        if (type != channel) return;
        ++snowEffectIntensityCalls;
        lastAt = now;
        if (!std::isfinite(value)) {
            nonFiniteValue = true;
            return;
        }
        last = value;
        if (!hasFiniteValue || value > max) max = value;
        hasFiniteValue = true;
        if (value != 0) allZero = false;
    }

    void ObserveTry(bool accepted, double now) {
        if (accepted) ++trySetSuccessCalls;
        else ++trySetFailureCalls;
        lastAt = now;
    }

    NSDictionary* Result(double now) const {
        if (gate) return Unavailable(gate);
        (void)now;
        NSMutableDictionary* value = [@{
            @"setFloatCalls": @(setFloatCalls),
            @"snowEffectIntensityCalls": @(snowEffectIntensityCalls),
            @"allZero": snowEffectIntensityCalls ? Available(@(allZero))
                                                   : Unavailable(@"no-snow-effect-intensity-call"),
            @"nonFiniteValue": @(nonFiniteValue),
            @"last": hasFiniteValue ? Available(@(last))
                                     : Unavailable(nonFiniteValue ? @"non-finite-snow-intensity"
                                                                  : @"no-finite-snow-intensity"),
            @"max": hasFiniteValue ? Available(@(max))
                                    : Unavailable(nonFiniteValue ? @"non-finite-snow-intensity"
                                                                 : @"no-finite-snow-intensity")
        } mutableCopy];
        value[@"trySetCharacterPerDrawData"] = tryGate ? Unavailable(tryGate) : Available(@{
            @"successCalls": @(trySetSuccessCalls), @"failureCalls": @(trySetFailureCalls)
        });
        value[@"windowStartedAtSeconds"] = windowAt >= 0 ? Available(@(windowAt))
                                                          : Unavailable(@"no-window-started");
        if (lastAt >= 0) value[@"lastObservedAtSeconds"] = Available(@(lastAt));
        return Available([value copy]);
    }
};

struct TextureBindingObservation {
    NSString* gate = @"observation-not-installed";
    bool armed = false;
    bool observed = false;
    bool bound = false;
    double windowAt = -1;
    double observedAt = -1;
    uint32_t weakHandle = 0;

    void BeginWindow(double now = -1) { observed = false; bound = false; windowAt = now; observedAt = -1; }
    bool Take() {
        if (!armed) return false;
        armed = false;
        return true;
    }
    void Observe(bool isBound, double now) {
        observed = true;
        bound = isBound;
        observedAt = now;
    }
    NSDictionary* Result(double now) const {
        if (gate) return Unavailable(gate);
        if (!observed || observedAt < 0 || now - observedAt > 3)
            return Unavailable(@"no-recent-character-snow-texture-binding");
        return Available(@{ @"bound": @(bound), @"windowStartedAtSeconds": windowAt >= 0 ? Available(@(windowAt))
                                                                                          : Unavailable(@"no-window-started"),
                            @"observedAtSeconds": @(observedAt) });
    }
};

struct State {
    Schedule schedule;
    BindingRetry bindings;
    bool pendingManual = false, levelChanged = false;
    NSString* requestPath = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-character-snow-probe.request"];
    NSString* statusPath = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-character-snow-probe.json"];
    int32_t sceneHandle = 0;
    bool hasScene = false;
    Method activeScene, sceneValid, sceneName, sceneID, lod, getTexture, keyword, objectAlive, objectName, width, height;
    Method snowControllerTick, snowControllerApply, perDrawSet, perDrawTry;
    Field sceneShader, sceneMaterial, snowCommonPreSettingParam, characterSnowTexture;
    Field effectiveQuality[3], configuredQuality[3];
    Il2CppClass* qualityStatics = nullptr;
    NSString* staticQualityGate = @"static-storage-accessor-unavailable";
    Observation snowEnabled, sceneEffect, coverageActive;
    InputObservation<std::size(SnowFields)> snowInput;
    InputObservation<std::size(RainFields)> rainInput;
    CallEvidence snowControllerTickCalls, snowControllerApplyCalls;
    PerDrawObservation perDraw;
    TextureBindingObservation characterSnowTextureBinding;
    int32_t snowEffectIntensityChannel = INT32_MIN;
    NSString* perDrawEnumGate = @"enum-value-unavailable";
    NSString* levelGate = @"observation-not-installed";
    NSString* qualityGate = @"observation-not-installed";
    uint32_t sceneRenderer = 0;
    bool renderingEnabled = false, coverage = false, levelEnabled = false;
    double levelAt = -1, qualityAt = -1;
    NSString* levelID = nil;
    uint32_t entityIndex = 0, entityVersion = 0;
    int32_t appliedQuality[3]{};
    std::atomic<bool> ioPending{false}, requestPending{false};
    int lastRequestError = 0; // diagnostics queue only
};
static State& Current() { static auto* state = new State; return *state; }

static void* g_originalEnabled;
static void* g_originalSnow;
static void* g_originalRain;
static void* g_originalSceneEffect;
static void* g_originalLevel;
static void* g_originalCoverage;
static void* g_originalQuality;
static void* g_originalSnowControllerTick;
static void* g_originalSnowControllerApply;
static void* g_originalPerDrawSet;
static void* g_originalPerDrawTry;
static thread_local PerDrawObservation* g_activePerDraw;

static bool ObserveHere() { return pthread_main_np() && !ufr_runtime_stopping(); }

static bool OnEnabled(void* self, void* camera, const MethodInfo* method)
{
    using Original = bool(*)(void*, void*, const MethodInfo*);
    const bool result = reinterpret_cast<Original>(__atomic_load_n(&g_originalEnabled, __ATOMIC_ACQUIRE))(self, camera, method);
    if (ObserveHere() && Current().snowEnabled.Take()) Current().renderingEnabled = result;
    return result;
}

static const void* OnSnow(void* self, void* camera, const MethodInfo* method)
{
    using Original = const void*(*)(void*, void*, const MethodInfo*);
    const void* result = reinterpret_cast<Original>(__atomic_load_n(&g_originalSnow, __ATOMIC_ACQUIRE))(self, camera, method);
    if (ObserveHere()) Current().snowInput.Capture(result, SnowFields);
    return result;
}

static const void* OnRain(void* self, void* camera, void* occlusion, const MethodInfo* method)
{
    using Original = const void*(*)(void*, void*, void*, const MethodInfo*);
    const void* result = reinterpret_cast<Original>(__atomic_load_n(&g_originalRain, __ATOMIC_ACQUIRE))
        (self, camera, occlusion, method);
    if (ObserveHere()) Current().rainInput.Capture(result, RainFields);
    return result;
}

static void OnSnowControllerTick(void* self, float deltaTime, const MethodInfo* method)
{
    using Original = void(*)(void*, float, const MethodInfo*);
    reinterpret_cast<Original>(__atomic_load_n(&g_originalSnowControllerTick, __ATOMIC_ACQUIRE))
        (self, deltaTime, method);
    if (ObserveHere()) Current().snowControllerTickCalls.Observe(since_start());
}

static void OnSnowControllerApply(void* self, const MethodInfo* method)
{
    using Original = void(*)(void*, const MethodInfo*);
    reinterpret_cast<Original>(__atomic_load_n(&g_originalSnowControllerApply, __ATOMIC_ACQUIRE))(self, method);
    if (ObserveHere()) Current().snowControllerApplyCalls.Observe(since_start());
}

struct SnowVector4 { float x, y, z, w; };
static_assert(sizeof(SnowVector4) == sizeof(float) * 4 && alignof(SnowVector4) == alignof(float));

static bool OnPerDrawTry(void* self, SnowVector4 value, const MethodInfo* method)
{
    using Original = bool(*)(void*, SnowVector4, const MethodInfo*);
    const bool result = reinterpret_cast<Original>(__atomic_load_n(&g_originalPerDrawTry, __ATOMIC_ACQUIRE))
        (self, value, method);
    if (ObserveHere() && g_activePerDraw) g_activePerDraw->ObserveTry(result, since_start());
    return result;
}

static void OnPerDrawSet(void* self, int32_t type, float value, int32_t rendererMask, const MethodInfo* method)
{
    using Original = void(*)(void*, int32_t, float, int32_t, const MethodInfo*);
    auto original = reinterpret_cast<Original>(__atomic_load_n(&g_originalPerDrawSet, __ATOMIC_ACQUIRE));
    auto& state = Current();
    const bool observe = ObserveHere();
    PerDrawObservation* previous = g_activePerDraw;
    if (observe) {
        const double now = since_start();
        state.perDraw.ObserveSet(type, value, now);
        if (type == state.perDraw.channel) g_activePerDraw = &state.perDraw;
    }
    original(self, type, value, rendererMask, method);
    if (observe) g_activePerDraw = previous;
}

static void OnSceneEffect(Il2CppObject* self, void* parameters, void* context, const MethodInfo* method)
{
    using Original = void(*)(Il2CppObject*, void*, void*, const MethodInfo*);
    reinterpret_cast<Original>(__atomic_load_n(&g_originalSceneEffect, __ATOMIC_ACQUIRE))(self, parameters, context, method);
    if (!ObserveHere()) return;
    auto& state = Current();
    const auto& api = API();
    auto& texture = state.characterSnowTextureBinding;
    if (!texture.gate && texture.Take()) {
        auto* renderingObj = parameters ? *reinterpret_cast<Il2CppObject* const*>(parameters) : nullptr;
        auto* preSettingObj = renderingObj ? Read<Il2CppObject*>(renderingObj, state.snowCommonPreSettingParam.offset) : nullptr;
        auto* object = preSettingObj ? Read<Il2CppObject*>(preSettingObj, state.characterSnowTexture.offset) : nullptr;
        if (texture.weakHandle) api.weakFree(texture.weakHandle);
        texture.weakHandle = object ? api.weakNew(object, false) : 0;
        texture.Observe(object != nullptr, since_start());
    }
    if (!state.sceneEffect.Take()) return;
    auto& handle = state.sceneRenderer;
    if (handle && api.weakTarget(handle) == self) return;
    if (handle) api.weakFree(handle);
    handle = api.weakNew(self, false);
}

static bool OnLevel(Il2CppObject* level, const MethodInfo* method)
{
    using Original = bool(*)(Il2CppObject*, const MethodInfo*);
    const bool result = reinterpret_cast<Original>(__atomic_load_n(&g_originalLevel, __ATOMIC_ACQUIRE))(level, method);
    if (ObserveHere()) {
        auto& state = Current();
        NSString* name = CopyString(level);
        state.levelChanged |= name != state.levelID && ![name isEqualToString:state.levelID];
        state.levelID = name;
        state.levelEnabled = result;
        state.levelAt = since_start();
    }
    return result;
}

struct Entity { uint32_t index, version; };
static_assert(sizeof(Entity) == 8 && offsetof(Entity, version) == 4);

static bool OnCoverage(void* manager, Entity entity, const MethodInfo* method)
{
    using Original = bool(*)(void*, Entity, const MethodInfo*);
    const bool result = reinterpret_cast<Original>(__atomic_load_n(&g_originalCoverage, __ATOMIC_ACQUIRE))(manager, entity, method);
    if (ObserveHere() && Current().coverageActive.Take()) {
        auto& state = Current();
        state.coverage = result;
        state.entityIndex = entity.index;
        state.entityVersion = entity.version;
    }
    return result;
}

static void OnQuality(Il2CppObject* self, const MethodInfo* method)
{
    using Original = void(*)(Il2CppObject*, const MethodInfo*);
    reinterpret_cast<Original>(__atomic_load_n(&g_originalQuality, __ATOMIC_ACQUIRE))(self, method);
    if (!ObserveHere()) return;
    auto& state = Current();
    state.qualityAt = since_start();
    for (size_t i = 0; i < std::size(QualityNames); ++i)
        if (state.configuredQuality[i].value)
            state.appliedQuality[i] = Read<int32_t>(self, state.configuredQuality[i].offset);
}

static NSString* Hook(Method method, void* replacement, void** original, const char* label)
{
    if (__atomic_load_n(original, __ATOMIC_ACQUIRE)) return nil;
    if (!method.value) return method.reason;
    if (!cfg_rt_code()) return @"runtime-code-hooks-disabled";
    void* address = ufr_method_address(method.value, label);
    return ufr_trace_entry(address, replacement, original, label) ? nil : @"native-entry-verification-failed";
}

template<size_t N>
static NSString* BindInput(InputObservation<N>& input, Il2CppClass* cls, const InputField (&fields)[N])
{
    if (!cls) return @"input-class-unavailable";
    const auto& api = API();
    uint32_t alignment = 0;
    const int32_t size = api.valueSize && api.isValueType && api.isValueType(cls)
        ? api.valueSize(cls, &alignment) : 0;
    if (size <= 0 || alignment < alignof(float)) return @"input-value-layout-unavailable";
    for (size_t i = 0; i < N; ++i) {
        const auto field = FindField(cls, fields[i].name, fields[i].type, false, sizeof(int32_t));
        if (!field.value) return field.reason;
        const size_t offset = field.offset - ObjectHeader;
        if (!FieldFits(offset, sizeof(int32_t), 0, size) || offset % alignof(int32_t))
            return @"input-value-offset-unavailable";
        input.offsets[i] = offset;
    }
    return nil;
}

static Il2CppClass* Class(const char* image, const char* ns, const char* name)
{
    // Search already-loaded images. Do not open an assembly as a side effect of a probe.
    size_t count = 0;
    if (!f_domain_get || !f_domain_get_assemblies || !f_image_get_name || !f_assembly_get_image ||
        !f_class_from_name) return nullptr;
    const auto** assemblies = f_domain_get_assemblies(f_domain_get(), &count);
    for (size_t i = 0; assemblies && i < count; ++i) {
        const auto* loaded = f_assembly_get_image(assemblies[i]);
        if (loaded && strcmp(f_image_get_name(loaded), image) == 0)
            return f_class_from_name(loaded, ns, name);
    }
    return nullptr;
}

static bool ReadOnlyStaticAccessor()
{
    auto* address = reinterpret_cast<void*>(API().staticData);
    std::vector<UFRRegion> regions;
    if (!ufr_in_unity(address) || !ufr_regions(address, 8, regions)) return false;
    // The installed IL2CPP export is a raw storage accessor: ldr x0,[x0,#imm]; ret.
    // A different implementation may initialize the class, so skip that build.
    return (Read<uint32_t>(address, 0) & 0xffc003ffu) == 0xf9400000u &&
        Read<uint32_t>(address, 4) == 0xd65f03c0u;
}

static bool Bind(State& state)
{
    const auto& api = API();
    constexpr auto core = "UnityEngine.CoreModule.dll";
    constexpr auto hg = "HG.RenderPipelines.Runtime.dll";
    constexpr auto hgNamespace = "HG.Rendering.Runtime";
    constexpr auto cpp = "UnityEngine.HGGraphicsCPPModule.dll";
    constexpr auto cppNamespace = "UnityEngine.HyperGryphEngineCode";
    constexpr auto sceneNamespace = "UnityEngine.SceneManagement";
    bool missingClasses = false;
    auto findClass = [&](const char* image, const char* ns, const char* name) {
        auto* cls = Class(image, ns, name);
        if (!cls) missingClasses = true;
        return cls;
    };

    auto* scenes = findClass(core, sceneNamespace, "SceneManager");
    auto* scene = findClass(core, sceneNamespace, "Scene");
    state.activeScene = Find(scenes, "GetActiveScene", true, Scene);
    state.sceneValid = Find(scene, "IsValid", false, Bool);
    state.sceneName = Find(scene, "get_name", false, String);
    state.sceneID = Find(scene, "get_handle", false, Int);
    auto* shader = findClass(core, "UnityEngine", "Shader");
    auto* texture = findClass(core, "UnityEngine", "Texture");
    auto* object = findClass(core, "UnityEngine", "Object");
    state.lod = Find(shader, "get_globalMaximumLOD", true, Int);
    state.getTexture = Find(shader, "GetGlobalTexture", true, Texture, {String});
    state.keyword = Find(shader, "IsKeywordEnabled", true, Bool, {String});
    if ([state.getTexture.reason isEqual:@"method-signature-unavailable"])
        state.getTexture.reason = @"Shader.GetGlobalTexture(System.String)-signature-unavailable";
    if ([state.keyword.reason isEqual:@"method-signature-unavailable"])
        state.keyword.reason = @"Shader.IsKeywordEnabled(System.String)-signature-unavailable";
    state.objectAlive = Find(object, "op_Implicit", true, Bool, {Object});
    state.objectName = Find(object, "get_name", false, String);
    state.width = Find(texture, "get_width", false, Int);
    state.height = Find(texture, "get_height", false, Int);

    auto* snow = findClass(hg, hgNamespace, "HGSnowRenderer");
    state.snowEnabled.gate = Hook(Find(snow, "IsSnowRenderingEnabled", false, Bool, {HGCamera}),
        (void*)OnEnabled, &g_originalEnabled, "SnowProbe.IsSnowRenderingEnabled");
    state.snowInput.recent.gate = BindInput(state.snowInput, findClass(cpp, cppNamespace, "HGSnowRendererInputCPP"), SnowFields);
    if (!state.snowInput.recent.gate)
        state.snowInput.recent.gate = Hook(Find(snow, "PrepareCppInput", false,
            {"UnityEngine.HyperGryphEngineCode.HGSnowRendererInputCPP*", 0x0f}, {HGCamera}),
            (void*)OnSnow, &g_originalSnow, "SnowProbe.PrepareCppInput");
    auto* rain = findClass(hg, hgNamespace, "HGRainRenderer");
    state.rainInput.recent.gate = BindInput(state.rainInput, findClass(cpp, cppNamespace, "HGRainWetnessRendererInputCPP"), RainFields);
    if (!state.rainInput.recent.gate)
        state.rainInput.recent.gate = Hook(Find(rain, "PrepareCppInput", false,
            {"UnityEngine.HyperGryphEngineCode.HGRainWetnessRendererInputCPP*", 0x0f},
            {HGCamera, {"HG.Rendering.Runtime.HGVerticalOcclusionMapSettingParameters", 0x12}}),
            (void*)OnRain, &g_originalRain, "SnowProbe.Rain.PrepareCppInput");

    auto* snowController = findClass("Gameplay.Beyond.dll", "Beyond.Gameplay.Water", "SnowController");
    state.snowControllerTick = Find(snowController, "Tick", false, Void, {Float});
    state.snowControllerApply = Find(snowController, "ApplySnowIntensityToRenderers", false, Void);
    state.snowControllerTickCalls.gate = Hook(state.snowControllerTick, (void*)OnSnowControllerTick,
        &g_originalSnowControllerTick, "SnowProbe.SnowController.Tick");
    state.snowControllerApplyCalls.gate = Hook(state.snowControllerApply, (void*)OnSnowControllerApply,
        &g_originalSnowControllerApply, "SnowProbe.SnowController.ApplySnowIntensityToRenderers");

    auto* renderHelper = findClass("Gameplay.Beyond.dll", "Beyond.Gameplay.View", "EntityRenderHelper");
    state.perDrawSet = Find(renderHelper, "SetFloatToCustomPerDraw", false, Void,
                            {PerDrawType, Float, RendererMask});
    if (!state.perDrawSet.value) state.perDrawEnumGate = state.perDrawSet.reason;
    else if (!ResolveEnumValue(f_method_get_param(state.perDrawSet.value, 0), PerDrawType,
                               "SnowEffectIntensity", state.snowEffectIntensityChannel))
        state.perDrawEnumGate = @"SnowEffectIntensity-enum-value-unavailable";
    else state.perDrawEnumGate = nil;
    state.perDraw.channel = state.snowEffectIntensityChannel;
    state.perDraw.gate = state.perDrawEnumGate ? state.perDrawEnumGate :
        Hook(state.perDrawSet, (void*)OnPerDrawSet, &g_originalPerDrawSet,
             "SnowProbe.EntityRenderHelper.SetFloatToCustomPerDraw");

    auto* rendererInfo = findClass("Rendering.Beyond.dll", "", "RendererInfo");
    state.perDrawTry = Find(rendererInfo, "TrySetCharacterPerDrawData", false, Bool, {Vector4});
    if (state.perDraw.gate) state.perDraw.tryGate = state.perDraw.gate;
    else if (!state.perDrawTry.value || !ValidateVector4Type(f_method_get_param(state.perDrawTry.value, 0)))
        state.perDraw.tryGate = state.perDrawTry.value ? @"Vector4-layout-unavailable" : state.perDrawTry.reason;
    else state.perDraw.tryGate = Hook(state.perDrawTry, (void*)OnPerDrawTry, &g_originalPerDrawTry,
                                      "SnowProbe.RendererInfo.TrySetCharacterPerDrawData");

    auto* sceneEffect = findClass(hg, "HG.Rendering.Runtime.Snow", "HGSceneEffectSnowRenderer");
    state.sceneShader = FindField(sceneEffect, "m_snowShader", Shader, false, sizeof(void*));
    state.sceneMaterial = FindField(sceneEffect, "m_snowMat", Material, false, sizeof(void*));
    auto* renderingParam = findClass(hg, "HG.Rendering.Runtime.Snow", "SnowCommonRenderingParam");
    auto* preSettingParam = findClass(hg, "HG.Rendering.Runtime.Snow", "SnowCommonPreSettingParam");
    state.snowCommonPreSettingParam = FindField(renderingParam, "snowCommonPreSettingParam",
                                                SnowCommonPreSettingParam, false, sizeof(void*));
    state.characterSnowTexture = FindField(preSettingParam, "characterSnowTexture", Texture2D,
                                           false, sizeof(void*));
    NSString* nestedFieldGate = !state.snowCommonPreSettingParam.value
        ? state.snowCommonPreSettingParam.reason
        : (!api.isValueType || api.isValueType(renderingParam) ? @"snow-rendering-param-not-class" : nil);
    NSString* textureFieldGate = !state.characterSnowTexture.value
        ? state.characterSnowTexture.reason
        : (!api.isValueType || api.isValueType(preSettingParam)
            ? @"snow-pre-setting-param-not-class"
            : (state.characterSnowTexture.offset == 0x40 ? nil : @"character-snow-texture-offset-mismatch"));
    state.characterSnowTextureBinding.gate = textureFieldGate;
    Method setMaterialData = Find(sceneEffect, "SetMaterialData", false, Void,
        {SnowCommonRenderingParamRef, {"UnityEngine.Rendering.ScriptableRenderContext", 0x11, true}});
    if (api.weakNew && api.weakTarget && api.weakFree &&
        (state.sceneShader.value || state.sceneMaterial.value || !textureFieldGate)) {
        NSString* hookGate = Hook(setMaterialData, (void*)OnSceneEffect, &g_originalSceneEffect,
                                   "SnowProbe.SceneEffect.SetMaterialData");
        state.sceneEffect.gate = state.sceneShader.value || state.sceneMaterial.value
            ? hookGate : @"snow-resource-fields-unavailable";
        if (!textureFieldGate) state.characterSnowTextureBinding.gate = hookGate;
    } else {
        state.sceneEffect.gate = state.sceneShader.value || state.sceneMaterial.value
            ? @"weak-handle-api-unavailable" : @"snow-resource-fields-unavailable";
        if (!textureFieldGate) state.characterSnowTextureBinding.gate = @"weak-handle-api-unavailable";
    }
    if (nestedFieldGate) state.characterSnowTextureBinding.gate = nestedFieldGate;

    auto* coverage = findClass("Gameplay.Beyond.dll", "Beyond.Gameplay.Factory", "BuildingSnowCoverageProcessor");
    state.levelGate = Hook(Find(coverage, "_IsSnowCoverageEnabledForCurrentLevel", true, Bool, {String}),
        (void*)OnLevel, &g_originalLevel, "SnowProbe.BuildingLevel");
    auto* entity = findClass("UnityEngine.HGGraphicsModule.dll", "UnityEngine.HyperGryph.ECS", "Entity");
    const auto index = FindField(entity, "globalIndex", UInt, false, sizeof(uint32_t));
    const auto version = FindField(entity, "version", UInt, false, sizeof(uint32_t));
    uint32_t alignment = 0;
    if (index.value && version.value && api.isValueType && api.isValueType(entity) && api.valueSize &&
        api.valueSize(entity, &alignment) == sizeof(Entity) && alignment == alignof(Entity) &&
        index.offset == ObjectHeader && version.offset == ObjectHeader + offsetof(Entity, version))
        state.coverageActive.gate = Hook(Find(coverage, "_IsSnowCoverageActive", true, Bool,
            {{"UnityEngine.HyperGryph.ECS.EntityManager", 0x11, true},
             {"UnityEngine.HyperGryph.ECS.Entity", 0x11}}), (void*)OnCoverage, &g_originalCoverage,
            "SnowProbe.BuildingActive");
    else state.coverageActive.gate = @"ecs-entity-abi-unavailable";

    auto* configured = findClass("RuntimeQuality.dll", "Beyond.Scripts.Quality.Components", "CharacterRenderFeatureQuality");
    auto* effective = findClass(hg, hgNamespace, "HGCharacterQualitySettings");
    state.qualityStatics = effective;
    if (api.staticData)
        state.staticQualityGate = ReadOnlyStaticAccessor() ? nil : @"static-storage-accessor-verification-failed";
    for (size_t i = 0; i < std::size(QualityNames); ++i) {
        state.configuredQuality[i] = FindField(configured, QualityNames[i], Int, false, sizeof(int32_t));
        state.effectiveQuality[i] = FindField(effective, QualityNames[i], Int, true, sizeof(int32_t));
        // The audited static block holds these three Int32 fields at 0/4/8.
        if (state.effectiveQuality[i].value && state.effectiveQuality[i].offset != i * sizeof(int32_t))
            state.effectiveQuality[i] = {nullptr, 0, @"static-field-offset-mismatch"};
    }
    state.qualityGate = Hook(Find(configured, "Apply", false, Void), (void*)OnQuality,
        &g_originalQuality, "SnowProbe.CharacterQuality.Apply");
    return missingClasses;
}

static NSDictionary* ActiveScene(const State& state, int32_t& handle)
{
    NSString* reason = nil;
    auto* boxed = Invoke(state.activeScene, nullptr, reason);
    if (reason) return Unavailable(reason);
    if (!boxed || !f_object_unbox) return Unavailable(@"active-scene-box-unavailable");
    auto* scene = f_object_unbox(boxed);
    bool valid;
    if (!Scalar(state.sceneValid, scene, valid, reason)) return Unavailable(reason);
    if (!valid) return Unavailable(@"no-valid-active-scene");
    if (!Scalar(state.sceneID, scene, handle, reason)) return Unavailable(reason);
    auto* name = CopyString(Invoke(state.sceneName, scene, reason));
    return name ? Available(@{@"name": name, @"handle": @(handle)}) :
                  Unavailable(reason ?: @"scene-name-unavailable");
}

static NSDictionary* Resource(const State& state, Il2CppObject* object, bool texture)
{
    if (!object) return Available(@{@"bound": @NO, @"managedWrapperPresent": @NO});
    NSString* reason = nil;
    void* args[] = {object};
    bool alive;
    if (!Scalar(state.objectAlive, nullptr, alive, reason, args)) return Unavailable(reason);
    if (!alive) return Available(@{@"bound": @NO, @"managedWrapperPresent": @YES});
    auto* name = CopyString(Invoke(state.objectName, object, reason));
    NSMutableDictionary* info = [@{@"bound": @YES, @"managedWrapperPresent": @YES,
        @"name": name ? Available(name) : Unavailable(reason ?: @"object-name-unavailable")} mutableCopy];
    if (texture) {
        auto dimension = [&](Method getter) {
            if (!getter.value) return Unavailable(getter.reason);
            if (!API().virtualMethod) return Unavailable(@"virtual-method-api-unavailable");
            Method concrete{API().virtualMethod(object, getter.value), @"virtual-getter-unavailable"};
            int32_t result;
            return Scalar(concrete, object, result, reason) ? Available(@(result)) : Unavailable(reason);
        };
        info[@"width"] = dimension(state.width);
        info[@"height"] = dimension(state.height);
    }
    return Available([info copy]);
}

static NSDictionary* Snapshot(const State& state, NSDictionary* scene, double now, NSString* trigger)
{
    NSString* reason = nil;
    int32_t lod;
    auto* lodResult = Scalar(state.lod, nullptr, lod, reason) ? Available(@(lod)) : Unavailable(reason);
    NSMutableDictionary* textures = [NSMutableDictionary dictionary], *keywords = [NSMutableDictionary dictionary];
    auto queryString = [&](Method method, const char* name, bool texture) {
        if (!method.value) return Unavailable(method.reason);
        if (!API().stringNew) return Unavailable(@"managed-string-api-unavailable");
        auto* value = API().stringNew(name);
        if (!value) return Unavailable(@"managed-string-allocation-failed");
        void* args[] = {value};
        if (texture) {
            auto* object = Invoke(method, nullptr, reason, args);
            return reason ? Unavailable(reason) : Resource(state, object, true);
        }
        bool enabled;
        return Scalar(method, nullptr, enabled, reason, args) ? Available(@(enabled)) : Unavailable(reason);
    };
    for (auto* name : TextureNames) textures[@(name)] = queryString(state.getTexture, name, true);
    for (auto* name : KeywordNames) keywords[@(name)] = queryString(state.keyword, name, false);

    auto* snowInput = state.snowInput.Result(now, SnowFields);
    reason = state.snowEnabled.Missing(now);
    auto* enabled = reason ? Unavailable(reason) :
        Available(@{@"enabled": @(state.renderingEnabled), @"observedAtSeconds": @(state.snowEnabled.at)});

    reason = state.sceneEffect.Missing(now);
    Il2CppObject* renderer = !reason && state.sceneRenderer ? API().weakTarget(state.sceneRenderer) : nullptr;
    auto sceneResource = [&](Field field) {
        if (!field.value) return Unavailable(field.reason);
        if (!renderer) return Unavailable(reason ?: @"renderer-instance-unavailable");
        return Resource(state, Read<Il2CppObject*>(renderer, field.offset), false);
    };
    auto* sceneEffect = @{@"m_snowShader": sceneResource(state.sceneShader),
                         @"m_snowMat": sceneResource(state.sceneMaterial)};

    NSDictionary* characterTextureBinding = state.characterSnowTextureBinding.Result(now);
    if ([characterTextureBinding[@"status"] isEqual:@"available"]) {
        NSMutableDictionary* bindingValue = [characterTextureBinding[@"value"] mutableCopy];
        if ([bindingValue[@"bound"] boolValue]) {
            Il2CppObject* texture = state.characterSnowTextureBinding.weakHandle
                ? API().weakTarget(state.characterSnowTextureBinding.weakHandle) : nullptr;
            bindingValue[@"managedTargetPresent"] = @(texture != nullptr);
            bindingValue[@"resource"] = texture ? Resource(state, texture, true)
                                                 : Unavailable(@"weak-target-unavailable-after-observation");
        }
        characterTextureBinding = Available([bindingValue copy]);
    }

    reason = state.coverageActive.Missing(now);
    auto* coverage = reason ? Unavailable(reason) :
        Available(@{@"active": @(state.coverage), @"entityIndex": @(state.entityIndex),
                    @"entityVersion": @(state.entityVersion), @"observedAtSeconds": @(state.coverageActive.at)});
    auto* level = state.levelAt < 0 ? Unavailable(state.levelGate ?: @"no-main-thread-call-observed") :
        Available(@{@"enabled": @(state.levelEnabled), @"observedAtSeconds": @(state.levelAt),
                    @"scope": @"last-observed-level-query",
                    @"levelId": state.levelID ? Available(state.levelID) : Unavailable(@"level-id-unavailable")});

    NSMutableDictionary* configured = [NSMutableDictionary dictionary], *effective = [NSMutableDictionary dictionary];
    const void* statics = state.qualityStatics && !state.staticQualityGate ? API().staticData(state.qualityStatics) : nullptr;
    for (size_t i = 0; i < std::size(QualityNames); ++i) {
        NSString* key = @(QualityNames[i]);
        const auto& member = state.effectiveQuality[i];
        effective[key] = member.value && statics ? Available(@(Read<int32_t>(statics, member.offset))) :
            Unavailable(member.reason ?: state.staticQualityGate ?: @"live-static-storage-unavailable");
        const auto& field = state.configuredQuality[i];
        if (!field.value || state.qualityAt < 0)
            configured[key] = Unavailable(field.reason ?: state.qualityGate ?: @"no-main-thread-apply-observed");
        else configured[key] = Available(@{@"value": @(state.appliedQuality[i]), @"observedAtSeconds": @(state.qualityAt)});
    }

    return @{@"schema": @1, @"pid": @(getpid()), @"uptimeSeconds": @(now), @"trigger": trigger,
             @"scene": scene, @"globalMaximumLOD": lodResult,
             @"HGSnowRenderer": @{@"IsSnowRenderingEnabled": enabled, @"PrepareCppInput": snowInput},
             @"SnowController": @{@"Tick": state.snowControllerTickCalls.Result(),
                                  @"ApplySnowIntensityToRenderers": state.snowControllerApplyCalls.Result()},
             @"CharacterSnowPerDraw": state.perDraw.Result(now),
             @"HGSceneEffectSnowRenderer": sceneEffect,
             @"BuildingSnowCoverageProcessor": @{@"_IsSnowCoverageEnabledForCurrentLevel": level, @"_IsSnowCoverageActive": coverage},
             @"HGRainWetnessRendererInputCPP": state.rainInput.Result(now, RainFields),
             @"HGCharacterShadowInputsCPP": Unavailable(@"no-verified-live-input-observation-point"),
             @"CharacterRenderFeatureQuality": [configured copy], @"HGCharacterQualitySettings": [effective copy],
             @"textures": [textures copy], @"keywords": [keywords copy],
             @"characterSnowTextureBinding": characterTextureBinding};
}

static void LogSnapshot(NSData* data, NSDictionary* snapshot)
{
    // ULog has a 1024-byte buffer. Split at UTF-8 boundaries so all fields
    // remain visible, including long or non-ASCII resource names.
    const auto* bytes = static_cast<const uint8_t*>(data.bytes);
    for (size_t begin = 0, part = 1; begin < data.length; ++part) {
        size_t end = std::min(begin + 860, data.length);
        while (end < data.length && (bytes[end] & 0xc0) == 0x80) --end;
        ULog("[CHAR-SNOW] t=%.3f part=%zu %.*s", [snapshot[@"uptimeSeconds"] doubleValue],
             part, int(end - begin), reinterpret_cast<const char*>(bytes + begin));
        begin = end;
    }
}

static void Publish(State& state, NSDictionary* snapshot)
{
    // Queue only copied Foundation values. Neither this worker nor the manual
    // request reader touches Unity or retains managed objects.
    auto* statePtr = &state;
    dispatch_async(ufr_diagnostics_queue(), ^{
        @autoreleasepool {
            if (!ufr_runtime_stopping()) {
                int requestError = 0;
                if (unlink(statePtr->requestPath.fileSystemRepresentation) == 0)
                    statePtr->requestPending.store(true, std::memory_order_release);
                else if (errno != ENOENT) requestError = errno;
                if (requestError && statePtr->lastRequestError != requestError)
                    ULog("[CHAR-SNOW] request consume failed errno=%d", requestError);
                statePtr->lastRequestError = requestError;
                if (snapshot) {
                    NSError* error = nil;
                    NSData* data = [NSJSONSerialization dataWithJSONObject:snapshot options:NSJSONWritingSortedKeys error:&error];
                    if (data) {
                        LogSnapshot(data, snapshot);
                        if (![data writeToFile:statePtr->statusPath options:NSDataWritingAtomic error:&error])
                            ULog("[CHAR-SNOW] atomic write failed path=%s error=%s",
                                 statePtr->statusPath.fileSystemRepresentation, error.localizedDescription.UTF8String);
                    } else ULog("[CHAR-SNOW] serialization failed error=%s", error.localizedDescription.UTF8String);
                }
            }
            statePtr->ioPending.store(false, std::memory_order_release);
        }
    });
}

static void Tick()
{
    if (!ObserveHere() || !Enabled() || !f_thread_current || !f_thread_current()) return;
    auto& state = Current();
    const double now = since_start();
    if (state.bindings.Due(now)) {
        if (!state.bindings.attempts)
            ULog("[CHAR-SNOW] request=%s status=%s",
                 state.requestPath.fileSystemRepresentation, state.statusPath.fileSystemRepresentation);
        state.bindings.Bound(now, Bind(state));
    }
    Observation* const observations[] = {&state.snowEnabled, &state.snowInput.recent, &state.rainInput.recent,
                                         &state.sceneEffect, &state.coverageActive};
    int32_t handle;
    auto* scene = ActiveScene(state, handle);
    const bool hasScene = scene[@"value"] != nil;
    if (hasScene != state.hasScene || (hasScene && handle != state.sceneHandle) || state.levelChanged) {
        state.hasScene = hasScene;
        if (hasScene) state.sceneHandle = handle;
        state.schedule.SceneChanged(now);
        state.levelChanged = false;
        state.qualityAt = -1;
        for (auto* observation : observations) observation->at = -1;
        state.snowControllerTickCalls.BeginWindow(now);
        state.snowControllerApplyCalls.BeginWindow(now);
        state.perDraw.BeginWindow(now);
        if (state.characterSnowTextureBinding.weakHandle) {
            API().weakFree(state.characterSnowTextureBinding.weakHandle);
            state.characterSnowTextureBinding.weakHandle = 0;
        }
        state.characterSnowTextureBinding.BeginWindow(now);
    }
    if (state.snowControllerTickCalls.windowAt < 0) state.snowControllerTickCalls.BeginWindow(now);
    if (state.snowControllerApplyCalls.windowAt < 0) state.snowControllerApplyCalls.BeginWindow(now);
    if (state.perDraw.windowAt < 0) state.perDraw.BeginWindow(now);
    if (state.characterSnowTextureBinding.windowAt < 0) state.characterSnowTextureBinding.BeginWindow(now);
    for (auto* observation : observations) observation->armed = observation->gate == nil;
    state.characterSnowTextureBinding.armed = state.characterSnowTextureBinding.gate == nil;

    state.pendingManual |= state.requestPending.exchange(false, std::memory_order_acq_rel);
    if (state.ioPending.exchange(true, std::memory_order_acq_rel)) return;
    NSString* trigger = state.schedule.Take(now, state.pendingManual);
    NSDictionary* snapshot = trigger ? Snapshot(state, scene, now, trigger) : nil;
    if (trigger) state.pendingManual = false;
    Publish(state, snapshot);
    if (trigger) {
        state.snowControllerTickCalls.BeginWindow(now);
        state.snowControllerApplyCalls.BeginWindow(now);
        state.perDraw.BeginWindow(now);
        if (state.characterSnowTextureBinding.weakHandle) {
            API().weakFree(state.characterSnowTextureBinding.weakHandle);
            state.characterSnowTextureBinding.weakHandle = 0;
        }
        state.characterSnowTextureBinding.BeginWindow(now);
    }
}

} // namespace UFRCharacterSnowProbe
