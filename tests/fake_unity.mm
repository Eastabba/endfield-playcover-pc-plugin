#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>
#include <cstring>
#include <atomic>
#include <initializer_list>
#include <cstddef>

// Use the same Catalyst/UnityFramework loading layout to verify the production dylib constructor,
// IL2CPP API bindings, and code-page changes without running the game or accessing an account.
struct Il2CppDomain {};
struct Il2CppAssembly { const char* name; };
struct Il2CppImage { const char* name; };
struct Il2CppClass { int kind; };
struct Il2CppType { int type; };
struct Il2CppObject { union { int32_t value; uint64_t wide; float real; }; };
struct MethodInfo { void* methodPointer; const char* name; int result; uint32_t flags; int parameters = 0; int argument = 2; };
static Il2CppDomain domain;
static Il2CppAssembly runtimeAssembly{"RuntimeQuality.dll"}, coreAssembly{"UnityEngine.CoreModule.dll"};
static Il2CppImage runtimeImage{"RuntimeQuality.dll"}, coreImage{"UnityEngine.CoreModule.dll"};
static Il2CppClass qualityClass{1}, systemClass{2}, applicationClass{3}, settingsClass{4}, engineClass{5}, rtSceneClass{6};
static Il2CppClass textureClass{7}, texture2DClass{8}, textureQualityClass{9}, resourcesClass{10}, objectClass{11};
static Il2CppType voidType{1}, boolType{2}, intType{8}, uintType{9}, ulongType{11}, floatType{12}, valueType{17}, stringType{14}, classType{18}, arrayType{29};
static std::atomic<int> applyCalls{0}, initCalls{0}, attachments{0}, fps{0}, vsync{-1};
static std::atomic<int> fpsSets{0}, vsyncSets{0};
static std::atomic<bool> engineEnabled{false}, engineRender{false};
static std::atomic<int> engineSets{0}, engineRenderSets{0};
static std::atomic<bool> runtimeReady{false};
static std::atomic<int> totalAttachments{0};
static int textureLimit = 2, textureLimitSets = 0, textureBudgetSets = 0, textureAllSets = 0;
static float textureBudget = 512;
static bool textureAll = false;
static int textureMipReduction = 2, textureMipReductionSets = 0;
static int qualityAnisotropic = 0, qualityAnisotropicSets = 0;
static int textureAnisotropic = 0, textureAnisotropicSets = 0;
static int globalAnisotropicMin = 1, globalAnisotropicMax = 16, globalAnisotropicSets = 0;
static Il2CppObject textureObjects[2], textureTypeObject, textureNameObject;
struct FakeTextureArray { void* klass; void* monitor; void* bounds; uintptr_t count; Il2CppObject* items[2]; };
static FakeTextureArray textureArray{nullptr,nullptr,nullptr,2,{&textureObjects[0],&textureObjects[1]}};
static int texturePins = 0;
static const uint16_t textureName[] = {'T','e','x','t','u','r','e','-','f','i','x','t','u','r','e'};
extern "C" void fake_texture_limit_body(int value, const MethodInfo*)
{ textureLimit = getenv("UFR_FAKE_TEXTURE_STRIPPED") && value == 0 ? 1 : value; ++textureLimitSets; }
extern "C" void fake_texture_budget_body(float value, const MethodInfo*) { textureBudget = value; ++textureBudgetSets; }
extern "C" void fake_texture_all_body(bool value, const MethodInfo*) { textureAll = value; ++textureAllSets; }
extern "C" void fake_texture_mip_reduction_body(int value, const MethodInfo*)
{ textureMipReduction = value; ++textureMipReductionSets; }
extern "C" void fake_quality_anisotropic_body(int value, const MethodInfo*)
{ qualityAnisotropic = value; ++qualityAnisotropicSets; }
extern "C" void fake_texture_anisotropic_body(int value, const MethodInfo*)
{ textureAnisotropic = value; ++textureAnisotropicSets; }
extern "C" void fake_global_anisotropic_body(int forcedMin, int globalMax, const MethodInfo*)
{ globalAnisotropicMin = forcedMin; globalAnisotropicMax = globalMax; ++globalAnisotropicSets; }
extern "C" __attribute__((naked)) void fake_texture_limit(int, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_texture_limit_body"); }
extern "C" __attribute__((naked)) void fake_texture_budget(float, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_texture_budget_body"); }
extern "C" __attribute__((naked)) void fake_texture_all(bool, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_texture_all_body"); }
extern "C" __attribute__((naked)) void fake_texture_mip_reduction(int, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_texture_mip_reduction_body"); }
extern "C" __attribute__((naked)) void fake_quality_anisotropic(int, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_quality_anisotropic_body"); }
extern "C" __attribute__((naked)) void fake_texture_anisotropic(int, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_texture_anisotropic_body"); }
extern "C" __attribute__((naked)) void fake_global_anisotropic(int, int, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_global_anisotropic_body"); }
extern "C" __attribute__((naked)) int fake_texture_tier(void*, const MethodInfo*)
{
    __asm__("stp x20,x19,[sp,#-32]!\n stp x29,x30,[sp,#16]\n add x29,sp,#16\n mov x19,x0\n"
            "ldr w0,[x19]\n cmp w0,#1\n mov w8,#3000\n mov w9,#2000\n csel w8,w9,w8,eq\n"
            "cmp w0,#2\n mov w9,#1000\n csel w0,w9,w8,eq\n"
            "ldp x29,x30,[sp,#16]\n ldp x20,x19,[sp],#32\n ret");
}
static char mainQueueKey;
extern "C" void fake_mark_runtime_ready(void)
{
    dispatch_queue_set_specific(dispatch_get_main_queue(), &mainQueueKey, &domain, nullptr);
    runtimeReady = true;
}
static std::atomic<int> tlasCalls{0}, setupCalls{0};
static Il2CppObject* lastShader = nullptr;
static uint8_t nativeCaps[0x520];
extern "C" { void* fake_caps_pointer = nativeCaps; }
extern "C" __attribute__((naked)) void* fake_caps_provider(void)
{ __asm__("adrp x8, _fake_caps_pointer@PAGE\n ldr x0, [x8, _fake_caps_pointer@PAGEOFF]\n ret"); }
extern "C" __attribute__((naked)) bool fake_native_support(void)
{ __asm__("stp x29,x30,[sp,#-16]!\n mov x29,sp\n bl _fake_caps_provider\n ldrb w0,[x0,#0x4a4]\n ldp x29,x30,[sp],#16\n ret"); }

extern "C" bool fake_rt_support(void*, const MethodInfo*) { return false; }
extern "C" bool fake_system_support(void) { return false; }
extern "C" __attribute__((naked)) bool fake_icall_support(void)
{ __asm__("stp x29,x30,[sp,#-16]!\n mov x29,sp\n bl _fake_native_support\n ldp x29,x30,[sp],#16\n ret"); }
extern "C" uint32_t fake_prepare_body(uint32_t view, const MethodInfo* method)
{ ++tlasCalls; return !strcmp(method->name,"PrepareTLASCreationForCullView") ? view + 71 : 0; }
extern "C" void fake_setup_body(Il2CppObject* shader, const MethodInfo*) { ++setupCalls; lastShader=shader; }
extern "C" __attribute__((naked)) uint32_t fake_prepare(uint32_t, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_prepare_body"); }
extern "C" __attribute__((naked)) void fake_setup(Il2CppObject*, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_setup_body"); }
extern "C" bool fake_engine_enabled(const MethodInfo*) { return engineEnabled.load(); }
extern "C" bool fake_engine_render(const MethodInfo*) { return engineRender.load(); }
extern "C" bool fake_engine_factory(const MethodInfo*) { return false; }
extern "C" void fake_engine_set_body(bool value, const MethodInfo*) { engineEnabled = value; ++engineSets; }
extern "C" void fake_engine_render_set_body(bool value, const MethodInfo*) { engineRender = value; ++engineRenderSets; }
extern "C" __attribute__((naked)) void fake_engine_set(bool, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_engine_set_body"); }
extern "C" __attribute__((naked)) void fake_engine_render_set(bool, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_engine_render_set_body"); }
extern "C" void fake_apply_body(void*, const MethodInfo*) { ++applyCalls; }
extern "C" void fake_init_body(void*, const MethodInfo*) { ++initCalls; }
extern "C" __attribute__((naked)) bool fake_shouldshow(void*, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_rt_support"); }
extern "C" __attribute__((naked)) void fake_apply(void*, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_apply_body"); }
extern "C" __attribute__((naked)) void fake_initapply(void*, const MethodInfo*)
{ __asm__("nop\n nop\n nop\n nop\n b _fake_init_body"); }
static MethodInfo getter{(void*)fake_rt_support,"get_supportsRayTracing",2,0x10};
static MethodInfo shouldShow{(void*)fake_shouldshow,"ShouldShow",2,0};
static MethodInfo apply{(void*)fake_apply,"Apply",1,0};
static MethodInfo initApply{(void*)fake_initapply,"InitApply",1,0};
static MethodInfo systemGetter{(void*)fake_system_support,"get_supportsRayTracing",2,0x10};
static MethodInfo fpsSetter{nullptr,"set_targetFrameRate",1,0x10};
static MethodInfo vsyncSetter{nullptr,"set_vSyncCount",1,0x10};
static MethodInfo fpsGetter{nullptr,"get_targetFrameRate",8,0x10};
static MethodInfo vsyncGetter{nullptr,"get_vSyncCount",8,0x10};
static MethodInfo focusGetter{nullptr,"get_isFocused",2,0x10};
static std::atomic<bool> fixtureUnityFocus{true};
static MethodInfo engineGetter{(void*)fake_engine_enabled,"get_enableRayTracing",2,0x10};
static MethodInfo renderGetter{(void*)fake_engine_render,"get_enableRayTracingRender",2,0x10};
static MethodInfo factoryGetter{(void*)fake_engine_factory,"get_enableFactoryRayTracing",2,0x10};
static MethodInfo engineSetter{(void*)fake_engine_set,"set_enableRayTracing",1,0x10,1};
static MethodInfo renderSetter{(void*)fake_engine_render_set,"set_enableRayTracingRender",1,0x10,1};
static MethodInfo prepareMethod{(void*)fake_prepare,"PrepareTLASCreationForCullView",9,0x10,1,9};
static MethodInfo setupMethod{(void*)fake_setup,"SetupGpuSceneUploadCs",1,0x10,1,18};
static MethodInfo textureLimitGet{nullptr,"get_masterTextureLimit",8,0x10};
static MethodInfo textureLimitSet{(void*)fake_texture_limit,"set_masterTextureLimit",1,0x10,1,8};
static MethodInfo textureBudgetGet{nullptr,"get_streamingMipmapsMemoryBudget",12,0x10};
static MethodInfo textureBudgetSet{(void*)fake_texture_budget,"set_streamingMipmapsMemoryBudget",1,0x10,1,12};
static MethodInfo textureAllGet{nullptr,"get_streamingTextureForceLoadAll",2,0x10};
static MethodInfo textureAllSet{(void*)fake_texture_all,"set_streamingTextureForceLoadAll",1,0x10,1,2};
static MethodInfo textureMipReductionGet{nullptr,"get_streamingMipmapsMaxLevelReduction",8,0x10};
static MethodInfo textureMipReductionSet{(void*)fake_texture_mip_reduction,"set_streamingMipmapsMaxLevelReduction",1,0x10,1,8};
static MethodInfo qualityAnisotropicGet{nullptr,"get_anisotropicFiltering",17,0x10};
static MethodInfo qualityAnisotropicSet{(void*)fake_quality_anisotropic,"set_anisotropicFiltering",1,0x10,1,17};
static MethodInfo textureAnisotropicGet{nullptr,"get_anisotropicFiltering",17,0x10};
static MethodInfo textureAnisotropicSet{(void*)fake_texture_anisotropic,"set_anisotropicFiltering",1,0x10,1,17};
static MethodInfo globalAnisotropicSet{(void*)fake_global_anisotropic,"SetGlobalAnisotropicFilteringLimits",1,0x10,2,8};
static MethodInfo textureTierGet{(void*)fake_texture_tier,"get_textureQualityTier",8,0};
static MethodInfo textureMemory{nullptr,"get_currentTextureMemory",11,0x10};
static MethodInfo textureFind{nullptr,"FindObjectsOfTypeAll",29,0x10,1,18};
static MethodInfo textureNameGet{nullptr,"get_name",14,0};
static MethodInfo textureSampleGetters[] = {{nullptr,"get_width",8,0}, {nullptr,"get_height",8,0},
    {nullptr,"get_mipmapCount",8,0}, {nullptr,"get_loadedMipmapLevel",8,0},
    {nullptr,"get_desiredMipmapLevel",8,0}, {nullptr,"get_requestedMipmapLevel",8,0},
    {nullptr,"get_streamingMipmaps",2,0}};

extern "C" Il2CppDomain* il2cpp_domain_get(void)
{ if (!runtimeReady) { fputs("FAIL: domain_get attempted before runtime initialization\n",stderr); abort(); } return &domain; }
extern "C" const Il2CppImage* il2cpp_get_corlib(void) { return runtimeReady ? &coreImage : nullptr; }
extern "C" const Il2CppAssembly** il2cpp_domain_get_assemblies(Il2CppDomain*, size_t* count)
{
    static const Il2CppAssembly* assemblies[] = {&runtimeAssembly, &coreAssembly};
    *count = 2; return assemblies;
}
extern "C" Il2CppAssembly* il2cpp_domain_assembly_open(Il2CppDomain*, const char* name)
{ return strstr(name,"CoreModule") ? &coreAssembly : &runtimeAssembly; }
extern "C" const Il2CppImage* il2cpp_assembly_get_image(const Il2CppAssembly* assembly)
{ return assembly == &coreAssembly ? &coreImage : &runtimeImage; }
extern "C" const char* il2cpp_image_get_name(const Il2CppImage* image) { return image->name; }
extern "C" Il2CppClass* il2cpp_class_from_name(const Il2CppImage*, const char*, const char* name)
{
    if (!strcmp(name,"RayTracingQuality")) return &qualityClass;
    if (!strcmp(name,"SystemInfo")) return &systemClass;
    if (!strcmp(name,"Application")) return &applicationClass;
    if (!strcmp(name,"QualitySettings")) return &settingsClass;
    if (!strcmp(name,"HGGraphicsUtils")) return &engineClass;
    if (!strcmp(name,"HGRayTracingScene")) return &rtSceneClass;
    if (!strcmp(name,"Texture")) return &textureClass;
    if (!strcmp(name,"Texture2D")) return &texture2DClass;
    if (!strcmp(name,"HGTextureQuality")) return &textureQualityClass;
    if (!strcmp(name,"Resources")) return &resourcesClass;
    if (!strcmp(name,"Object")) return &objectClass;
    return nullptr;
}
extern "C" const MethodInfo* il2cpp_class_get_method_from_name(Il2CppClass* cls, const char* name, int count)
{
    if (cls == &qualityClass && count == 0) {
        for (const MethodInfo* method : {&getter,&shouldShow,&apply,&initApply}) if (!strcmp(name,method->name)) return method;
    }
    if (cls == &systemClass && !strcmp(name,getter.name)) return &systemGetter;
    if (cls == &applicationClass && !strcmp(name,fpsSetter.name)) return &fpsSetter;
    if (cls == &settingsClass && !strcmp(name,vsyncSetter.name)) return &vsyncSetter;
    if (cls == &applicationClass && !strcmp(name,fpsGetter.name)) return &fpsGetter;
    if (cls == &settingsClass && !strcmp(name,vsyncGetter.name)) return &vsyncGetter;
    if (cls == &engineClass) {
        for (const MethodInfo* method : {&engineGetter,&renderGetter,&factoryGetter,&engineSetter,&renderSetter})
            if (!strcmp(name,method->name) && count == method->parameters) return method;
    }
    if (cls == &rtSceneClass) {
        for (const MethodInfo* method : {&prepareMethod,&setupMethod})
            if (!strcmp(name,method->name) && count == method->parameters) return method;
    }
    if (cls == &settingsClass) {
        for (const MethodInfo* method : {&textureLimitGet,&textureLimitSet,&textureBudgetGet,&textureBudgetSet,
                                         &textureMipReductionGet,&textureMipReductionSet,
                                         &qualityAnisotropicGet,&qualityAnisotropicSet})
            if (!strcmp(name,method->name) && count == method->parameters) return method;
    }
    if (cls == &textureClass) {
        for (const MethodInfo* method : {&textureAllGet,&textureAllSet,&textureMemory,
                                         &textureAnisotropicGet,&textureAnisotropicSet,&globalAnisotropicSet})
            if (!strcmp(name,method->name) && count == method->parameters) return method;
    }
    if (cls == &textureQualityClass && !strcmp(name,textureTierGet.name) && !count) return &textureTierGet;
    if (cls == &resourcesClass && !strcmp(name,textureFind.name) && count == 1) return &textureFind;
    if (cls == &objectClass && !strcmp(name,textureNameGet.name) && !count) return &textureNameGet;
    if ((cls == &textureClass || cls == &texture2DClass) && !count)
        for (const auto& method : textureSampleGetters) if (!strcmp(name,method.name)) return &method;
    return nullptr;
}
extern "C" void* il2cpp_runtime_invoke(const MethodInfo* method, void* self, void** args, void** exception)
{
    *exception = nullptr;
    if (method == &fpsSetter) {
        const int value = *(int*)args[0];
        fps = value == 15 && getenv("UFR_FAKE_BACKGROUND_FPS_CLAMP") ? 60 : value;
        ++fpsSets;
    }
    if (method == &vsyncSetter) { vsync = *(int*)args[0]; ++vsyncSets; }
    static Il2CppObject boxed;
    if (method == &focusGetter) { boxed.value = fixtureUnityFocus.load(); return &boxed; }
    if (method == &textureFind) {
        if (getenv("UFR_FAKE_TEXTURE_ENUM_EXCEPTION") || !args || args[0] != &textureTypeObject) {
            *exception = &textureTypeObject; return nullptr;
        }
        return &textureArray;
    }
    if (method == &textureNameGet) return &textureNameObject;
    for (unsigned i=0; i<7; ++i) if (method == &textureSampleGetters[i]) {
        bool second = self == &textureObjects[1];
        int values[] = {4096,4096,13,second ? 2 : 0,second ? 1 : 0,0,1};
        boxed.value = values[i]; return &boxed;
    }
    if (method == &textureLimitSet) fake_texture_limit(*(int*)args[0], method);
    if (method == &textureBudgetSet) fake_texture_budget(*(float*)args[0], method);
    if (method == &textureAllSet) fake_texture_all(*(bool*)args[0], method);
    if (method == &textureMipReductionSet) fake_texture_mip_reduction(*(int*)args[0], method);
    if (method == &qualityAnisotropicSet) fake_quality_anisotropic(*(int*)args[0], method);
    if (method == &textureAnisotropicSet) fake_texture_anisotropic(*(int*)args[0], method);
    if (method == &globalAnisotropicSet) fake_global_anisotropic(*(int*)args[0], *(int*)args[1], method);
    if (method == &textureLimitGet) { boxed.value = textureLimit; return &boxed; }
    if (method == &textureBudgetGet) { boxed.real = textureBudget; return &boxed; }
    if (method == &textureAllGet) { boxed.value = textureAll; return &boxed; }
    if (method == &textureMipReductionGet) { boxed.value = textureMipReduction; return &boxed; }
    if (method == &qualityAnisotropicGet) { boxed.value = qualityAnisotropic; return &boxed; }
    if (method == &textureAnisotropicGet) { boxed.value = textureAnisotropic; return &boxed; }
    if (method == &textureMemory) { boxed.wide = 0x123456789abcdef0ULL; return &boxed; }
    if (method == &fpsGetter || method == &vsyncGetter) {
        boxed.value = method == &fpsGetter ? fps.load() : vsync.load();
        return &boxed;
    }
    if (method == &engineGetter || method == &renderGetter || method == &factoryGetter) {
        boxed.value = ((bool(*)(const MethodInfo*))method->methodPointer)(method);
        return &boxed;
    }
    return nullptr;
}
extern "C" uint32_t il2cpp_method_get_flags(const MethodInfo* method, uint32_t* implementation) { *implementation=0; return method->flags; }
extern "C" const MethodInfo* il2cpp_class_get_methods(Il2CppClass* cls, void** iterator)
{
    const char* mode = getenv("UFR_FAKE_UNITY_FOCUS");
    if (cls != &applicationClass || *iterator || !mode ||
        (strcmp(mode, "unity-focus-pacing") && strcmp(mode, "unity-clamped-pacing"))) return nullptr;
    *iterator = &focusGetter;
    return &focusGetter;
}
extern "C" const char* il2cpp_method_get_name(const MethodInfo* method) { return method->name; }
extern "C" void fake_unity_set_focus(bool focused) { fixtureUnityFocus = focused; }
extern "C" uint32_t il2cpp_method_get_param_count(const MethodInfo* method) { return method->parameters; }
extern "C" const Il2CppType* il2cpp_method_get_param(const MethodInfo* method, uint32_t index)
{
    if (method == &textureLimitSet && getenv("UFR_FAKE_TEXTURE_BAD_SIGNATURE")) return &boolType;
    if (index >= (uint32_t)method->parameters) return nullptr;
    switch (method->argument) { case 8: return &intType; case 9: return &uintType;
        case 12: return &floatType; case 17: return &valueType; case 18: return &classType; default: return &boolType; }
}
extern "C" bool il2cpp_type_is_byref(const Il2CppType*) { return false; }
extern "C" void* il2cpp_object_unbox(Il2CppObject* object) { return &object->value; }
extern "C" const Il2CppType* il2cpp_method_get_return_type(const MethodInfo* method)
{
    switch (method->result) { case 2: return &boolType; case 8: return &intType;
        case 9: return &uintType; case 11: return &ulongType; case 12: return &floatType;
        case 14: return &stringType; case 17: return &valueType; case 29: return &arrayType; default: return &voidType; }
}
extern "C" const Il2CppType* il2cpp_class_get_type(Il2CppClass*) { return &classType; }
extern "C" Il2CppObject* il2cpp_type_get_object(const Il2CppType*) { return &textureTypeObject; }
extern "C" uintptr_t il2cpp_array_length(Il2CppObject*) { return textureArray.count; }
extern "C" uint32_t il2cpp_array_object_header_size(void) { return offsetof(FakeTextureArray,items); }
extern "C" uint32_t il2cpp_gchandle_new(Il2CppObject*, bool pinned) { if (pinned) ++texturePins; return 123; }
extern "C" void il2cpp_gchandle_free(uint32_t) { --texturePins; }
extern "C" int32_t il2cpp_string_length(Il2CppObject*) { return sizeof(textureName)/sizeof(textureName[0]); }
extern "C" const uint16_t* il2cpp_string_chars(Il2CppObject*) { return textureName; }
extern "C" int il2cpp_type_get_type(const Il2CppType* type) { return type->type; }
extern "C" void* il2cpp_thread_attach(Il2CppDomain*)
{ if (!runtimeReady) { fputs("FAIL: attachment attempted before runtime initialization\n",stderr); abort(); } ++attachments; ++totalAttachments; return &domain; }
extern "C" void il2cpp_thread_detach(void*) { --attachments; }
extern "C" void* il2cpp_thread_current(void) { return runtimeReady ? dispatch_get_specific(&mainQueueKey) : nullptr; }
extern "C" void* il2cpp_resolve_icall(const char*) { return (void*)fake_icall_support; }
static bool (*volatile systemCaller)(void) = fake_system_support;
static bool (*volatile icallCaller)(void) = fake_icall_support;
extern "C" bool fake_texture_before_override(const char* mode)
{
    if (strncmp(mode,"textures-",9)) return textureLimitSets == 0 && textureBudgetSets == 0 && textureAllSets == 0;
    bool force = strcmp(mode,"textures-observe") && strcmp(mode,"textures-global-observe");
    bool bad = !strcmp(mode,"textures-mismatch"), stripped = !strcmp(mode,"textures-stripped");
    bool all = !strcmp(mode,"textures-all");
    int limit = force && !bad ? (stripped ? 1 : 0) : 2;
    bool ok = textureLimit == limit && textureBudget == (force ? 2048 : 512) && textureAll == all &&
              textureMipReduction == (force ? 0 : 2) &&
              qualityAnisotropic == (force ? 2 : 0) && textureAnisotropic == (force ? 2 : 0) &&
              globalAnisotropicMin == (force ? 8 : 1) && globalAnisotropicMax == 16 &&
              textureLimitSets == (force && !bad ? 1 : 0) && textureBudgetSets == (force ? 1 : 0) &&
              textureAllSets == (all ? 1 : 0) && textureMipReductionSets == (force ? 1 : 0);
    printf("fixture textures unchanged limit=%d budget=%.0f all=%d mipReduction=%d writes=%d/%d/%d/%d\n",
           textureLimit, textureBudget, textureAll, textureMipReduction, textureLimitSets, textureBudgetSets,
           textureAllSets, textureMipReductionSets);
    // The real BL call replaces the game setter; the next main-thread tick restores it when code is off.
    if (force) {
        fake_texture_limit(2, &textureLimitSet); fake_texture_budget(256, &textureBudgetSet);
        fake_texture_all(false, &textureAllSet);
        fake_texture_mip_reduction(3, &textureMipReductionSet);
    }
    @autoreleasepool {
        NSString* request = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-textures.request"];
        [@"fixture-textures" writeToFile:request atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
    }
    return ok;
}
extern "C" bool fake_texture_after_override(const char* mode)
{
    if (strncmp(mode,"textures-",9)) return textureLimitSets == 0 && textureBudgetSets == 0 && textureAllSets == 0;
    bool force = strcmp(mode,"textures-observe") && strcmp(mode,"textures-global-observe");
    bool code = strcmp(mode,"textures-code-off") && strcmp(mode,"textures-master-code-off");
    bool bad = !strcmp(mode,"textures-mismatch"), stripped = !strcmp(mode,"textures-stripped");
    bool all = !strcmp(mode,"textures-all");
    int limit = force && !bad ? (stripped ? 1 : 0) : 2;
    bool ok = textureLimit == limit && textureBudget == (force ? 2048 : 512) && textureAll == all &&
              textureMipReduction == (force ? 0 : 2) &&
              qualityAnisotropic == (force ? 2 : 0) && textureAnisotropic == (force ? 2 : 0) &&
              globalAnisotropicMin == (force ? 8 : 1) && globalAnisotropicMax == 16;
    if (force && stripped) ok = ok && textureLimitSets == 2; // A rejected value must not be uploaded again every second.
    int expectedTier[] = {3000, force && code ? 3000 : 2000, force && code ? 3000 : 1000};
    for (int tier = 0; tier < 3; ++tier) ok = ok && fake_texture_tier(&tier, &textureTierGet) == expectedTier[tier];
    if (force && code) {
        fake_texture_budget(4096, &textureBudgetSet);
        ok = ok && textureBudget == 4096; // Do not reduce a budget already raised by the game.
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-textures.status.json"]];
        NSDictionary* status = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
        bool failed = !strcmp(mode,"textures-enum-failure");
        NSArray* samples = status[@"sample"][@"textures"];
        ok = ok && [status[@"pid"] intValue] == getpid() && [status[@"label"] isEqual:@"fixture-textures"] &&
            [status[@"settings"][@"currentTextureMemory"] unsignedLongLongValue] == 0x123456789abcdef0ULL &&
            texturePins == 0;
        if (failed) ok = ok && [status[@"sample"][@"error"] isEqual:@"texture enumeration failed"];
        else ok = ok && samples.count == 2 && [samples[0][@"name"] isEqual:@"Texture-fixture"] &&
            [samples[1][@"loadedMipmapLevel"] intValue] == 2 && [samples[1][@"requestedMipmapLevel"] intValue] == 0;
    }
    return ok;
}
extern "C" bool fake_frame_rate_before_override(bool observe)
{
    bool ok = observe ? fpsSets == 0 && vsyncSets == 0 : fpsSets == 1 && vsyncSets == 1;
    printf("fixture unchanged FPS setter calls=%d vSync calls=%d\n", fpsSets.load(), vsyncSets.load());
    if (!observe) { fps = 30; vsync = 2; }
    return ok;
}
extern "C" bool fake_frame_rate_after_override(bool observe)
{
    return observe ? fpsSets == 0 && vsyncSets == 0 :
        fps == 120 && vsync == 0 && fpsSets == 2 && vsyncSets == 2;
}
extern "C" bool fake_frame_pacing_matches(int expectedFPS, int expectedVSync)
{
    printf("fixture frame pace FPS=%d vSync=%d expected=%d/%d\n",
           fps.load(), vsync.load(), expectedFPS, expectedVSync);
    return fps == expectedFPS && vsync == expectedVSync;
}
extern "C" int fake_verify(bool force, bool observe)
{
    // The compiler emits the real BL call here; the MethodInfo pointer is never modified.
    bool result = fake_shouldshow((void*)0x12340, &shouldShow);
    fake_apply((void*)0x12340, &apply);
    fake_initapply((void*)0x12340, &initApply);
    bool systemResult = systemCaller(), icallResult = icallCaller();
    fake_engine_set(true, &engineSetter); fake_engine_render_set(true, &renderSetter);
    bool engineOn = engineEnabled && engineRender;
    fake_engine_set(false, &engineSetter); fake_engine_render_set(false, &renderSetter);
    bool enginePreserved = engineOn && !engineEnabled && !engineRender && engineSets == 2 && engineRenderSets == 2;
    bool rtScenePreserved = fake_prepare(19,&prepareMethod)==90;
    fake_setup((Il2CppObject*)0x34560,&setupMethod);
    rtScenePreserved = rtScenePreserved && tlasCalls==1 && setupCalls==1 && lastShader==(Il2CppObject*)0x34560;
    bool expectedCap=false; // The legacy configuration key must not write the native capability byte.
    bool actualCap=fake_native_support();
    printf("fixture result=%d system=%d icall=%d apply=%d init=%d attach=%d fps=%d vsync=%d\n", result, systemResult, icallResult,
           applyCalls.load(), initCalls.load(), attachments.load(), fps.load(), vsync.load());
    printf("fixture native capability=%d expected=%d\n",actualCap,expectedCap);
    return enginePreserved && rtScenePreserved && actualCap==expectedCap && result == force && systemResult == force && icallResult == force &&
           applyCalls == 1 && initCalls == 1 && attachments == 0 && totalAttachments == 1 &&
           (observe ? fps == 0 && vsync == -1 : fps == 120 && vsync == 0);
}
