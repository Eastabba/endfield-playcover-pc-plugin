// Embedded character-snow texture package access and validation.
#pragma once
#include "UFRPCTextureGPU.hpp"
#include "UFRCharacterSnowShadow.hpp"

// Other test binaries include the plugin translation unit without its payloads.
extern "C" const uint8_t ufr_pc_character_snow_tex_begin[] __attribute__((weak_import));
extern "C" const uint8_t ufr_pc_character_snow_tex_end[] __attribute__((weak_import));

namespace UFRCharacterSnowTexture {
namespace Reflection = UFRCharacterSnowProbe;

static constexpr char Name[] = "T_actor_common_snow_01_M";
static constexpr int32_t Size = 2048, Mips = 12, Format = 25;
static constexpr size_t Bytes = 5592432;
static constexpr size_t TextureOffset = 0x40;

static bool Enabled()
{
    return !cfg_observe() && cfg_integer("UFR_PC_CHAR_SNOW_TEX", 1, 0, 1);
}

enum class Admission { Skip, Replace, AlreadyFullSize };
static Admission Admit(bool enabled, NSString* name, int32_t width, int32_t height)
{
    if (!enabled || ![name isEqualToString:@(Name)]) return Admission::Skip;
    if (width == Size && height == Size) return Admission::AlreadyFullSize;
    return width > 0 && height > 0 && width <= 64 && height <= 64 ? Admission::Replace : Admission::Skip;
}

static size_t EmbeddedBytes()
{
    const auto begin = reinterpret_cast<uintptr_t>(ufr_pc_character_snow_tex_begin);
    const auto end = reinterpret_cast<uintptr_t>(ufr_pc_character_snow_tex_end);
    return begin && end > begin ? end - begin : 0;
}

static NSDictionary* Layout()
{
    return @{@"width": @(Size), @"height": @(Size), @"mip_count": @(Mips),
             @"format": @(Format), @"linear": @YES};
}

static id<MTLTexture> Upload(id<MTLDevice> device, NSString* __strong& error)
{
    if (EmbeddedBytes() != Bytes) { error = @"embedded-payload-size-mismatch"; return nil; }
    id<MTLTexture> texture = UFRPCTextureGPUV1::Upload(device, Layout(), Bytes,
        [](size_t offset, size_t) { return ufr_pc_character_snow_tex_begin + offset; }, error);
    texture.label = @(Name);
    return texture;
}

struct State {
    Reflection::Field preset, characterTexture;
    Reflection::Method create, getName, width, height, mips, format, getNative, setName, setFilter, setAniso, setWrap, setFlags;
    uint32_t (*hold)(Il2CppObject*, bool) = nullptr;
    void (*release)(uint32_t) = nullptr;
    Il2CppObject* (*target)(uint32_t) = nullptr;
    void (*assignReference)(Il2CppObject*, void**, void*) = nullptr;
    // Unity presets borrow this external object and its Metal allocation. They
    // remain process-lifetime state, independently of the currently published
    // native/external texture.
    id<MTLTexture> externalMetal = nil;
    uint32_t externalRoot = 0;
    Il2CppObject* boundOriginal = nullptr;
    std::atomic<bool> creationAttempted{false}, ready{false};
    std::atomic<bool> nativePublished{false};
    std::mutex mutex;
    NSString* phase = @"waiting-for-hook";
    std::atomic<int32_t> verifiedWidth{0}, verifiedHeight{0};
    std::atomic<unsigned> replacements{0};
};
static State& Current() { static auto* state = new State; return *state; }

static void Report(State& state, NSString* phase)
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if ([state.phase isEqualToString:phase]) return;
        state.phase = phase;
    }
    ULog("[CHAR-SNOW-TEX] %s", phase.UTF8String);
}

static NSDictionary* Status()
{
    if (!Enabled()) return @{@"enabled": @NO, @"phase": cfg_observe() ? @"observe-only" : @"disabled"};
    auto& state = Current();
    NSString* phase = nil;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        phase = state.phase;
    }
    return @{@"enabled": @YES, @"phase": phase, @"name": @(Name), @"targetLinear": @YES,
             @"ready": @(state.ready.load()), @"nativePublished": @(state.nativePublished.load()),
             @"width": @(state.verifiedWidth.load()), @"height": @(state.verifiedHeight.load()),
             @"replacements": @(state.replacements.load()), @"embeddedBytes": @(EmbeddedBytes())};
}

static NSString* BindTextureAPI(State& state, Il2CppClass* renderer)
{
    using namespace Reflection;
    constexpr auto core = "UnityEngine.CoreModule.dll";
    constexpr auto hg = "HG.RenderPipelines.Runtime.dll";
    auto* preset = Reflection::Class(hg, "HG.Rendering.Runtime.Snow", "SnowCommonPreSettingParam");
    auto* texture2D = Reflection::Class(core, "UnityEngine", "Texture2D");
    auto* texture = Reflection::Class(core, "UnityEngine", "Texture");
    auto* object = Reflection::Class(core, "UnityEngine", "Object");
    state.preset = FindField(renderer, "m_snowCommonPreSettingParam", SnowCommonPreSettingParam, false, sizeof(void*));
    if (!state.preset.value) return [@"m_snowCommonPreSettingParam: " stringByAppendingString:state.preset.reason];
    if (state.preset.offset != 0x18) return @"m_snowCommonPreSettingParam-offset-mismatch";
    state.characterTexture = FindField(preset, "characterSnowTexture", Texture2D, false, sizeof(void*));
    if (!state.characterTexture.value)
        return [@"characterSnowTexture: " stringByAppendingString:state.characterTexture.reason];
    if (state.characterTexture.offset != TextureOffset) return @"characterSnowTexture-offset-mismatch";

    constexpr Type textureFormat{"UnityEngine.TextureFormat", 0x11};
    constexpr Type intPtr{"System.IntPtr", 0x18};
    state.create = Find(texture2D, "CreateExternalTexture", true, Texture2D, {Int, Int, textureFormat, Bool, Bool, intPtr});
    state.getName = Find(object, "get_name", false, String);
    state.width = Find(texture, "get_width", false, Int);
    state.height = Find(texture, "get_height", false, Int);
    state.mips = Find(texture, "get_mipmapCount", false, Int);
    state.format = Find(texture2D, "get_format", false, textureFormat);
    state.getNative = Find(texture, "GetNativeTexturePtr", false, intPtr);
    state.setName = Find(object, "set_name", false, Void, {String});
    state.setFilter = Find(texture, "set_filterMode", false, Void, {{"UnityEngine.FilterMode", 0x11}});
    state.setAniso = Find(texture, "set_anisoLevel", false, Void, {Int});
    state.setWrap = Find(texture, "set_wrapMode", false, Void, {{"UnityEngine.TextureWrapMode", 0x11}});
    state.setFlags = Find(object, "set_hideFlags", false, Void, {{"UnityEngine.HideFlags", 0x11}});
    for (const auto& [label, method] : {std::pair{"CreateExternalTexture", state.create},
        {"get_name", state.getName}, {"get_width", state.width}, {"get_height", state.height},
        {"get_mipmapCount", state.mips}, {"get_format", state.format}, {"set_name", state.setName},
        {"set_filterMode", state.setFilter}, {"set_anisoLevel", state.setAniso}, {"set_wrapMode", state.setWrap},
        {"GetNativeTexturePtr", state.getNative}, {"set_hideFlags", state.setFlags}}) {
        if (!method.value) return [NSString stringWithFormat:@"%s: %@", label, method.reason];
    }
    state.hold = reinterpret_cast<decltype(state.hold)>(dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new"));
    state.release = reinterpret_cast<decltype(state.release)>(dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free"));
    state.target = reinterpret_cast<decltype(state.target)>(dlsym(RTLD_DEFAULT, "il2cpp_gchandle_get_target"));
    state.assignReference = reinterpret_cast<decltype(state.assignReference)>(dlsym(RTLD_DEFAULT, "il2cpp_gc_wbarrier_set_field"));
    if (!state.hold || !state.target || !state.assignReference || !API().stringNew || !API().virtualMethod || !f_runtime_invoke ||
        !f_object_unbox || !f_string_length || !f_string_chars) return @"il2cpp-texture-exports-unavailable";
    return nil;
}

static bool Dimensions(const State& state, Il2CppObject* texture, int32_t& width, int32_t& height,
                       NSString* __strong& reason)
{
    const auto resolve = Reflection::API().virtualMethod;
    const Reflection::Method getWidth{resolve(texture, state.width.value), @"virtual-get_width-unavailable"};
    const Reflection::Method getHeight{resolve(texture, state.height.value), @"virtual-get_height-unavailable"};
    return Reflection::Scalar(getWidth, texture, width, reason) && Reflection::Scalar(getHeight, texture, height, reason);
}

static bool NativeLayout(int32_t width, int32_t height, void* native)
{
    if (!native || width != Size || height != Size) return false;
    id<MTLTexture> texture = (__bridge id<MTLTexture>)native;
    if (texture.width != Size || texture.height != Size ||
        texture.textureType != MTLTextureType2D ||
        texture.sampleCount != 1)
        return false;
    switch (texture.pixelFormat) {
        case MTLPixelFormatBC7_RGBAUnorm:
        case MTLPixelFormatASTC_4x4_LDR:
        case MTLPixelFormatASTC_5x4_LDR:
        case MTLPixelFormatASTC_5x5_LDR:
        case MTLPixelFormatASTC_6x5_LDR:
        case MTLPixelFormatASTC_6x6_LDR:
        case MTLPixelFormatASTC_8x5_LDR:
        case MTLPixelFormatASTC_8x6_LDR:
        case MTLPixelFormatASTC_8x8_LDR:
        case MTLPixelFormatASTC_10x5_LDR:
        case MTLPixelFormatASTC_10x6_LDR:
        case MTLPixelFormatASTC_10x8_LDR:
        case MTLPixelFormatASTC_10x10_LDR:
        case MTLPixelFormatASTC_12x10_LDR:
        case MTLPixelFormatASTC_12x12_LDR:
        case MTLPixelFormatRGBA8Unorm:
        case MTLPixelFormatBGRA8Unorm:
        case MTLPixelFormatRGBA16Float:
            return true;
        default:
            return false;
    }
}

static void ReleaseRoot(State& state, uint32_t root)
{
    if (root && state.release) state.release(root);
}

static void Unpublish(State& state)
{
    UFRCharacterSnowShadow::PublishTexture(nil);
    state.boundOriginal = nullptr;
    state.nativePublished.store(false, std::memory_order_release);
    state.ready.store(false, std::memory_order_release);
    state.verifiedWidth.store(0, std::memory_order_relaxed);
    state.verifiedHeight.store(0, std::memory_order_relaxed);
}

static bool PublishNativeTexture(
    State& state, Il2CppObject* original, int32_t width, int32_t height,
    id<MTLTexture> texture, NSString* __strong& reason)
{
    if (!texture ||
        !NativeLayout(width, height, (__bridge void*)texture)) {
        Unpublish(state);
        reason = [NSString stringWithFormat:
            @"native-2048-layout-mismatch unity=%dx%d metal=%lux%lu mips=%lu format=%lu",
            width, height,
            texture ? texture.width : 0, texture ? texture.height : 0,
            texture ? texture.mipmapLevelCount : 0,
            texture ? texture.pixelFormat : MTLPixelFormatInvalid];
        return false;
    }
    if (!UFRCharacterSnowShadow::PublishTexture(texture)) {
        Unpublish(state);
        reason = @"native-2048-publication-failed";
        return false;
    }
    state.boundOriginal = original;
    if (!state.externalRoot)
        state.creationAttempted.store(false, std::memory_order_release);
    state.nativePublished.store(true, std::memory_order_release);
    state.verifiedWidth.store(width, std::memory_order_relaxed);
    state.verifiedHeight.store(height, std::memory_order_relaxed);
    state.ready.store(true, std::memory_order_release);
    return true;
}

static bool PublishNative(
    State& state, Il2CppObject* original, int32_t width, int32_t height,
    NSString* __strong& reason)
{
    void* native = nullptr;
    if (!Reflection::Scalar(state.getNative, original, native, reason)) {
        reason = [@"native-2048-layout: " stringByAppendingString:reason ?: @"unavailable"];
        return false;
    }
    return PublishNativeTexture(
        state, original, width, height,
        (__bridge id<MTLTexture>)native, reason);
}

static NSString* Create(State& state)
{
    using namespace Reflection;
    state.creationAttempted.store(true, std::memory_order_release);
    NSString* reason = nil;
    UFRProbeScope internal;
    id<MTLTexture> texture =
        Upload(g_metalDevice ?: MTLCreateSystemDefaultDevice(), reason);
    if (!texture) return reason;

    int32_t width = Size, height = Size, format = Format;
    bool mipChain = true, linear = true;
    void* native = (__bridge void*)texture;
    void* args[] = {&width, &height, &format, &mipChain, &linear, &native};
    Il2CppObject* object = Invoke(state.create, nullptr, reason, args);
    if (!object) return [NSString stringWithFormat:@"CreateExternalTexture: %@", reason ?: @"null-result"];
    uint32_t root = state.hold(object, false);
    if (!root) return @"il2cpp_gchandle_new failed for external Texture2D";
    auto fail = [&](NSString* message) -> NSString* {
        ReleaseRoot(state, root);
        return message;
    };

    Il2CppObject* name = API().stringNew(Name);
    if (!name) return fail(@"il2cpp_string_new failed for texture name");
    void* named[] = {name};
    int32_t filter = 1, aniso = 1, wrap = 0, flags = 32; // UnityEngine.HideFlags.DontUnloadUnusedAsset
    void* filterArgs[] = {&filter};
    void* anisoArgs[] = {&aniso};
    void* wrapArgs[] = {&wrap};
    void* flagArgs[] = {&flags};
    struct Setter { const char* name; Reflection::Method method; void** arguments; };
    const Setter setters[] = {
        {"set_name", state.setName, named}, {"set_filterMode", state.setFilter, filterArgs},
        {"set_anisoLevel", state.setAniso, anisoArgs}, {"set_wrapMode", state.setWrap, wrapArgs},
        {"set_hideFlags", state.setFlags, flagArgs}
    };
    for (const auto& [label, method, arguments] : setters) {
        Invoke(method, object, reason, arguments);
        if (reason)
            return fail([NSString stringWithFormat:@"%s: %@", label, reason]);
    }
    int32_t actualWidth, actualHeight, actualMips, actualFormat;
    void* actualNative;
    if (!Dimensions(state, object, actualWidth, actualHeight, reason) || !Scalar(state.mips, object, actualMips, reason) ||
        !Scalar(state.format, object, actualFormat, reason) ||
        !Scalar(state.getNative, object, actualNative, reason))
        return fail([@"external Texture2D layout: " stringByAppendingString:reason]);
    if (actualWidth != Size || actualHeight != Size || actualMips != Mips || actualFormat != Format || actualNative != native)
        return fail([NSString stringWithFormat:@"external Texture2D unexpected layout %dx%d mips=%d format=%d nativeMatch=%d",
                     actualWidth, actualHeight, actualMips, actualFormat, actualNative == native]);
    state.externalMetal = texture;
    state.externalRoot = root;
    state.nativePublished.store(false, std::memory_order_release);
    return nil;
}

static bool PublishExternal(
    State& state, Il2CppObject* original, int32_t width, int32_t height,
    NSString* __strong& reason)
{
    if (!state.externalMetal || !state.externalRoot) {
        reason = @"external-texture-retention-missing";
        return false;
    }
    if (!UFRCharacterSnowShadow::PublishTexture(state.externalMetal)) {
        Unpublish(state);
        reason = @"external-2048-publication-failed";
        return false;
    }
    state.boundOriginal = original;
    state.nativePublished.store(false, std::memory_order_release);
    state.verifiedWidth.store(width, std::memory_order_relaxed);
    state.verifiedHeight.store(height, std::memory_order_relaxed);
    state.ready.store(true, std::memory_order_release);
    return true;
}

static void Replace(Il2CppObject* renderer)
{
    using namespace Reflection;
    auto& state = Current();
    auto* preset = Read<Il2CppObject*>(renderer, state.preset.offset);
    if (!preset) return;
    auto* original = Read<Il2CppObject*>(preset, state.characterTexture.offset);
    if (!original) return;
    const bool ready = state.ready.load(std::memory_order_acquire);
    const bool ownedReplacement =
        state.externalRoot && original == state.target(state.externalRoot);
    const bool publishedNative =
        ready && state.nativePublished.load(std::memory_order_acquire) &&
        original == state.boundOriginal;
    if (ownedReplacement) {
        if (ready && !state.nativePublished.load(std::memory_order_acquire))
            return;
        NSString* reason = nil;
        if (PublishExternal(state, original, Size, Size, reason)) {
            Report(state, @"recovered-external-2048x2048");
        } else {
            Report(state, reason ?: @"external-recovery-publication-failed");
        }
        return;
    }
    if (publishedNative) return;

    NSString* reason = nil;
    NSString* name = CopyString(Invoke(state.getName, original, reason));
    if (!name) { Report(state, reason ?: @"original-texture-name-unavailable"); return; }
    if (![name isEqualToString:@(Name)]) return;
    int32_t width, height;
    if (!Dimensions(state, original, width, height, reason)) {
        Report(state, [@"original Texture2D layout: " stringByAppendingString:reason]);
        return;
    }
    switch (Admit(true, name, width, height)) {
        case Admission::Skip:
            return;
        case Admission::AlreadyFullSize:
            if (PublishNative(state, original, width, height, reason)) {
                Report(state, @"published-native-2048x2048");
                ULog("[CHAR-SNOW-TEX] %s native %dx%d layout=verified",
                     Name, width, height);
            } else {
                Report(state, reason ?: @"native-2048-publication-failed");
            }
            return;
        case Admission::Replace:
            break;
    }
    if (!state.creationAttempted.load(std::memory_order_acquire) &&
        (reason = Create(state))) {
        Report(state, reason);
        return;
    }
    if (!state.externalRoot || !state.externalMetal) {
        Report(state, @"external texture not published");
        return;
    }
    const bool stableExternalPublication =
        ready && !state.nativePublished.load(std::memory_order_acquire);
    auto* replacement = state.target(state.externalRoot);
    auto** slot = reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(preset) + state.characterTexture.offset);
    state.assignReference(preset, slot, replacement);
    auto* actual = Read<Il2CppObject*>(preset, state.characterTexture.offset);
    int32_t actualWidth = 0, actualHeight = 0;
    if (actual != replacement || !Dimensions(state, actual, actualWidth, actualHeight, reason) ||
        actualWidth != Size || actualHeight != Size) {
        state.assignReference(preset, slot, original);
        if (!stableExternalPublication) Unpublish(state);
        Report(state, [NSString stringWithFormat:@"binding-readback-failed (%dx%d, %@)", actualWidth, actualHeight,
                       reason ?: @"unexpected-field-or-dimensions"]);
        return;
    }
    if (!stableExternalPublication &&
        !PublishExternal(state, original, actualWidth, actualHeight, reason)) {
        state.assignReference(preset, slot, original);
        Report(state, reason ?: @"bound-2048x2048 publication failed");
        return;
    }
    state.boundOriginal = original;
    state.nativePublished.store(false, std::memory_order_release);
    state.verifiedWidth.store(actualWidth, std::memory_order_relaxed);
    state.verifiedHeight.store(actualHeight, std::memory_order_relaxed);
    state.replacements.fetch_add(1, std::memory_order_relaxed);
    state.ready.store(true, std::memory_order_release);
    Report(state, @"bound-2048x2048");
    ULog("[CHAR-SNOW-TEX] %s %dx%d -> %dx%d BC7 linear mips=%d bytes=%zu",
         Name, width, height, actualWidth, actualHeight, Mips, Bytes);
}

static void* g_originalPipelineUpdate;

static void OnPipelineUpdate(Il2CppObject* renderer, Il2CppObject* settings, const MethodInfo* method)
{
    using Original = void(*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
    auto original = reinterpret_cast<Original>(__atomic_load_n(&g_originalPipelineUpdate, __ATOMIC_ACQUIRE));
    if (pthread_main_np() && Enabled()) Replace(renderer);
    original(renderer, settings, method);
}

static void Tick()
{
    if (!Enabled() || !f_thread_current || !f_thread_current()) return;
    static Reflection::BindingRetry retry;
    const double now = since_start();
    if (!retry.Due(now)) return;
    auto& state = Current();
    auto* snow = Reflection::Class("HG.RenderPipelines.Runtime.dll", "HG.Rendering.Runtime", "HGSnowRenderer");
    retry.Bound(now, !snow);
    if (!snow) { Report(state, @"HGSnowRenderer class unavailable"); return; }
    if (NSString* error = BindTextureAPI(state, snow)) { Report(state, error); return; }
    // HGRenderPipeline.Render calls PipelineUpdate before per-camera update and
    // culling. UpdateSnowData shares this preset with SetMaterialData, while
    // ExecuteRenderRequestCPP reads the same asset's preset directly at +0x18.
    const auto update = Reflection::Find(snow, "SnowPipelineUpdate", false, Reflection::Void,
        {{"HG.Rendering.Runtime.HGSettingParameters", 0x12}});
    NSString* error = Reflection::Hook(update, (void*)OnPipelineUpdate, &g_originalPipelineUpdate,
                                       "CharSnowTexture.SnowPipelineUpdate");
    Report(state, error ? [@"SnowPipelineUpdate: " stringByAppendingString:error] : @"hook-installed");
}
}
