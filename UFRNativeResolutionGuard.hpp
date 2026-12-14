// Native resolution guard and transaction state for Catalyst output.
#pragma once

#include <mach-o/loader.h>
#include <mach-o/dyld.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <dlfcn.h>
#include <objc/runtime.h>
#include <objc/message.h>
#include "UFRNativeBuildProfile.hpp"
#include "UFRNativeWindowGeometry.hpp"

// The entries and input layout below are gated to inspected Mach-O UUIDs.
// This header requires the existing UFRNativeTrace.hpp and ULog. It installs
// only real platform requests and the old input cache refresh, so the main
// plugin can keep its metadata-resolved HG policy hook independently.
using UFRGuardPlatformSet = void(*)(void*, int32_t, int32_t, int32_t, int32_t);
using UFRGuardReadInt = int32_t(*)();
static std::atomic<bool> g_resolutionGuardEnabled{false};
static std::atomic<bool> g_resolutionGuardInputEnabled{false};
static std::atomic<uint64_t> g_resolutionGuardTarget{0};
static std::atomic<uint64_t> g_resolutionGuardCalls{0}, g_resolutionGuardRaised{0};
static std::atomic<uint64_t> g_resolutionGuardInputCalls{0}, g_resolutionGuardInputRefreshes{0};
static std::atomic<uint64_t> g_resolutionGuardInputDirectRefreshes{0};
static void* g_resolutionGuardOriginalPlatform = nullptr;
static void* g_resolutionGuardOriginalInput = nullptr;
static UFRGuardReadInt g_resolutionGuardWidth = nullptr, g_resolutionGuardHeight = nullptr;
static uintptr_t g_resolutionGuardUnityBase = 0;
static const UFRNativeBuildProfile* g_resolutionGuardProfile = nullptr;
static const char* g_resolutionGuardGate = "waiting for UnityFramework";
static const char* g_resolutionGuardInputGate = "waiting for UnityFramework";
static bool g_resolutionGuardPlatformInstalled = false, g_resolutionGuardInputInstalled = false;

static bool ufr_guard_valid_size(int32_t w, int32_t h);
// Limit continuous failure, never the lifetime of the request protection.
// A confirmed surface or a new real target resets the recovery budget.
struct UFRGuardRecovery {
    unsigned failures = 0;
    uint64_t lastTarget = 0;
    bool request(bool enabled, bool active, int32_t width, int32_t height, uint64_t target)
    {
        int32_t tw=(int32_t)(target>>32), th=(int32_t)target;
        if (!enabled || !ufr_guard_valid_size(tw,th)) return false;
        if (lastTarget != target) { lastTarget=target; failures=0; }
        if (width == tw && height == th) { failures=0; return false; }
        if (!active || width <= 0 || height <= 0 || failures >= 3) return false;
        ++failures;
        return true;
    }
};

static bool ufr_guard_valid_size(int32_t w, int32_t h)
{
    return w >= 64 && h >= 64 && w <= 8192 && h <= 8192 && !(w & 1) && !(h & 1);
}
static uint64_t ufr_guard_pack(int32_t w, int32_t h)
{
    return (uint64_t)(uint32_t)w << 32 | (uint32_t)h;
}
static bool ufr_guard_raise_pair(int32_t& w, int32_t& h, uint64_t target)
{
    int32_t tw = (int32_t)(target >> 32), th = (int32_t)target;
    if (!ufr_guard_valid_size(tw, th) || w < 64 || h < 64 || w > tw || h > th ||
        (w == tw && h == th)) return false;
    // Allow at most one target-pixel rounding error. Mixed orientation,
    // larger requests, native-size sentinels and a different aspect pass on.
    int64_t error = (int64_t)w * th - (int64_t)h * tw;
    if (std::abs(error) > std::max(tw, th)) return false;
    w = tw; h = th;
    return true;
}
static bool ufr_guard_input_stale(float scale, int32_t windowWidth, int32_t screenWidth)
{
    return std::isfinite(scale) && scale > 0 && windowWidth > 0 && windowWidth <= 8192 &&
        screenWidth >= 64 && screenWidth <= 8192 &&
        std::abs((double)scale * windowWidth - screenWidth) > 1.0;
}
// The inspected desktop input build sometimes stops entering CheckScaleFactor
// after the Catalyst view has changed size. In that state an entry hook alone
// cannot repair the already-cached ratio. The global/block/source chain and
// offsets below are accepted only for the exact UUID and method identity that
// were disassembled in the input report. The caller runs on the guard's main
// queue, so the original UIKit method is invoked in its normal UI context.
static bool ufr_guard_refresh_input_cache(const mach_header* input)
{
    if (!input || !g_resolutionGuardWidth || !g_resolutionGuardOriginalInput) return false;
    const uintptr_t base=(uintptr_t)input;
    auto global=(void**)(base+0x1c9c8); // update_mouse_position_
    std::vector<UFRRegion> regions;
    if (!ufr_regions(global,sizeof(void*),regions)) return false;
    void* block=nullptr;memcpy(&block,global,sizeof(block));
    if (!block || !ufr_regions((uint8_t*)block+0x20,sizeof(void*),regions)) return false;
    void* source=nullptr;memcpy(&source,(uint8_t*)block+0x20,sizeof(source));
    if (!source || !ufr_regions((uint8_t*)source+0x10,0x08,regions)) return false;
    bool writable=false;
    for(const auto& region:regions) if(region.protection&VM_PROT_WRITE) { writable=true;break; }
    if(!writable) return false;
    float scale=0;int32_t windowWidth=0;memcpy(&scale,(uint8_t*)source+0x10,sizeof(scale));
    memcpy(&windowWidth,(uint8_t*)source+0x14,sizeof(windowWidth));
    const int32_t screenWidth=g_resolutionGuardWidth();
    if(!ufr_guard_input_stale(scale,windowWidth,screenWidth)) return false;
    int32_t invalid=0;
    __atomic_store_n((int32_t*)((uint8_t*)source+0x14),invalid,__ATOMIC_RELEASE);
    auto original=(void(*)(void*))__atomic_load_n(&g_resolutionGuardOriginalInput,__ATOMIC_ACQUIRE);
    if(!original) return false;
    original(source);
    g_resolutionGuardInputRefreshes.fetch_add(1,std::memory_order_relaxed);
    g_resolutionGuardInputDirectRefreshes.fetch_add(1,std::memory_order_relaxed);
    return true;
}
static bool ufr_guard_image_uuid(const mach_header* header, const uint8_t (&expected)[16])
{
    if (!header || header->magic != MH_MAGIC_64) return false;
    const auto* h = (const mach_header_64*)header;
    if (h->ncmds > 512 || h->sizeofcmds > 1024 * 1024) return false;
    const uint8_t* command = (const uint8_t*)(h + 1);
    const uint8_t* end = command + h->sizeofcmds;
    for (uint32_t i = 0; i < h->ncmds; ++i) {
        if (command + sizeof(load_command) > end) return false;
        const auto* load = (const load_command*)command;
        if (load->cmdsize < sizeof(load_command) || command + load->cmdsize > end) return false;
        if (load->cmd == LC_UUID && load->cmdsize >= sizeof(uuid_command))
            return !memcmp(((const uuid_command*)load)->uuid, expected, 16);
        command += load->cmdsize;
    }
    return false;
}
static const mach_header* ufr_guard_image(const char* basename)
{
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* name = _dyld_get_image_name(i);
        const char* slash = name ? strrchr(name, '/') : nullptr;
        if (name && !strcmp(slash ? slash + 1 : name, basename)) return _dyld_get_image_header(i);
    }
    return nullptr;
}
static const UFRNativeBuildProfile* ufr_guard_build_profile(const mach_header* image)
{
    for(const auto& profile:kUFRNativeBuildProfiles)
        if(ufr_guard_image_uuid(image,profile.uuid)) return &profile;
    return nullptr;
}
static void ufr_guard_platform_hook(void* self, int32_t w, int32_t h, int32_t mode, int32_t refresh)
{
    auto original = (UFRGuardPlatformSet)__atomic_load_n(&g_resolutionGuardOriginalPlatform, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_resolutionGuardCalls.fetch_add(1, std::memory_order_relaxed);
    int32_t beforeW = w, beforeH = h;
    if (g_resolutionGuardEnabled.load(std::memory_order_acquire) &&
        ufr_guard_raise_pair(w, h, g_resolutionGuardTarget.load(std::memory_order_acquire))) {
        if (g_resolutionGuardRaised.fetch_add(1, std::memory_order_relaxed) < 32)
            ULog("[RESOLUTION-GUARD] platform request %dx%d -> %dx%d mode=%d refresh=%d", beforeW, beforeH, w, h, mode, refresh);
    }
    original(self, w, h, mode, refresh);
}
static void ufr_guard_input_hook(void* self)
{
    auto original = (void(*)(void*))__atomic_load_n(&g_resolutionGuardOriginalInput, __ATOMIC_ACQUIRE);
    if (!original) return;
    g_resolutionGuardInputCalls.fetch_add(1, std::memory_order_relaxed);
    if (self && g_resolutionGuardInputEnabled.load(std::memory_order_acquire) && g_resolutionGuardWidth) {
        auto* bytes = (uint8_t*)self;
        float scale; int32_t windowWidth;
        memcpy(&scale, bytes + 0x10, sizeof(scale));
        memcpy(&windowWidth, bytes + 0x14, sizeof(windowWidth));
        int32_t screenWidth = g_resolutionGuardWidth();
        if (ufr_guard_input_stale(scale, windowWidth, screenWidth)) {
            // Zero is the original constructor's invalid cache key. The
            // original function queries the real active window and Screen.
            int32_t invalid = 0;
            memcpy(bytes + 0x14, &invalid, sizeof(invalid));
            g_resolutionGuardInputRefreshes.fetch_add(1, std::memory_order_relaxed);
        }
    }
    original(self);
}
static bool ufr_guard_install(void)
{
    static const uint8_t inputUUID[16] = {0x18,0x0e,0xc7,0x8b,0xea,0x7f,0x3c,0xbb,0x86,0xff,0x09,0x05,0xf9,0x66,0xa0,0xc8};
    const auto* unity = ufr_guard_image("UnityFramework");
    if (!unity) return false;
    const auto* profile=ufr_guard_build_profile(unity);
    if (!profile) { g_resolutionGuardGate = "UnityFramework UUID mismatch"; return false; }
    uintptr_t base = (uintptr_t)unity;
    auto resolve = (void*(*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_resolve_icall");
    if (!resolve) { g_resolutionGuardGate = "il2cpp_resolve_icall unavailable"; return false; }
    void* setter = resolve("UnityEngine.Screen::SetResolution(System.Int32,System.Int32,UnityEngine.FullScreenMode,System.Int32)");
    auto width = (UFRGuardReadInt)resolve("UnityEngine.Screen::get_width()");
    auto height = (UFRGuardReadInt)resolve("UnityEngine.Screen::get_height()");
    if ((uintptr_t)setter != base + profile->screenSet || (uintptr_t)width != base + profile->screenWidth || (uintptr_t)height != base + profile->screenHeight) {
        g_resolutionGuardGate = "Screen icall identity mismatch"; return false;
    }
    void* self = *(void**)(base + profile->screenSingleton);
    if (!self) { g_resolutionGuardGate = "waiting for Screen singleton"; return false; }
    void* platform = (*(void***)self)[2];
    if ((uintptr_t)platform != base + profile->screenPlatform) { g_resolutionGuardGate = "platform vtable mismatch"; return false; }
    g_resolutionGuardWidth = width; g_resolutionGuardHeight = height; g_resolutionGuardUnityBase = base;
    g_resolutionGuardProfile=profile;
    if (!g_resolutionGuardPlatformInstalled)
        g_resolutionGuardPlatformInstalled = ufr_trace_entry(platform, (void*)ufr_guard_platform_hook,
            &g_resolutionGuardOriginalPlatform, "Screen platform request guard");
    const auto* input = ufr_guard_image("libUnityDesktopMode.dylib");
    if (input && ufr_guard_image_uuid(input, inputUUID) && !g_resolutionGuardInputInstalled) {
        void* method = dlsym(RTLD_DEFAULT, "_ZN16unitydesktopmode21NativeInputDataSource16CheckScaleFactorEv");
        if ((uintptr_t)method == (uintptr_t)input + 0x773c)
            g_resolutionGuardInputInstalled = ufr_trace_entry(method, (void*)ufr_guard_input_hook,
                &g_resolutionGuardOriginalInput, "UnityDesktopMode real input scale refresh");
    }
    g_resolutionGuardGate = g_resolutionGuardPlatformInstalled ? "validated inspected build" : "platform prologue hook refused";
    return g_resolutionGuardPlatformInstalled;
}
// Repairing the legacy UIKit-to-Unity scale cache is intentionally separate
// from the full resolution guard. This path validates the inspected Unity and
// libUnityDesktopMode identities, then installs only CheckScaleFactor; it does
// not touch Screen's platform vtable or the HG resolution policy.
static bool ufr_guard_install_input_only(void)
{
    static const uint8_t inputUUID[16] = {0x18,0x0e,0xc7,0x8b,0xea,0x7f,0x3c,0xbb,0x86,0xff,0x09,0x05,0xf9,0x66,0xa0,0xc8};
    const auto* unity = ufr_guard_image("UnityFramework");
    if (!unity) { g_resolutionGuardInputGate = "waiting for UnityFramework"; return false; }
    const auto* profile = ufr_guard_build_profile(unity);
    if (!profile) { g_resolutionGuardInputGate = "UnityFramework UUID mismatch"; return false; }
    uintptr_t base = (uintptr_t)unity;
    auto resolve = (void*(*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_resolve_icall");
    if (!resolve) { g_resolutionGuardInputGate = "il2cpp_resolve_icall unavailable"; return false; }
    auto width = (UFRGuardReadInt)resolve("UnityEngine.Screen::get_width()");
    auto height = (UFRGuardReadInt)resolve("UnityEngine.Screen::get_height()");
    if ((uintptr_t)width != base + profile->screenWidth ||
        (uintptr_t)height != base + profile->screenHeight) {
        g_resolutionGuardInputGate = "Screen size icall identity mismatch";
        return false;
    }
    const auto* input = ufr_guard_image("libUnityDesktopMode.dylib");
    if (!input) { g_resolutionGuardInputGate = "libUnityDesktopMode unavailable"; return false; }
    if (!ufr_guard_image_uuid(input, inputUUID)) {
        g_resolutionGuardInputGate = "libUnityDesktopMode UUID mismatch";
        return false;
    }
    void* method = dlsym(RTLD_DEFAULT, "_ZN16unitydesktopmode21NativeInputDataSource16CheckScaleFactorEv");
    if ((uintptr_t)method != (uintptr_t)input + 0x773c) {
        g_resolutionGuardInputGate = "input CheckScaleFactor identity mismatch";
        return false;
    }
    g_resolutionGuardWidth = width;
    g_resolutionGuardHeight = height;
    g_resolutionGuardUnityBase = base;
    g_resolutionGuardProfile = profile;
    if (!g_resolutionGuardInputInstalled)
        g_resolutionGuardInputInstalled = ufr_trace_entry(method, (void*)ufr_guard_input_hook,
            &g_resolutionGuardOriginalInput, "UnityDesktopMode real input scale refresh");
    if (g_resolutionGuardInputInstalled && ufr_guard_refresh_input_cache(input))
        g_resolutionGuardInputGate = "validated inspected input-only build; cache refreshed";
    g_resolutionGuardInputGate = g_resolutionGuardInputInstalled ?
        (strstr(g_resolutionGuardInputGate,"cache refreshed") ? g_resolutionGuardInputGate : "validated inspected input-only build")
        : "input prologue hook refused";
    return g_resolutionGuardInputInstalled;
}
static id ufr_guard_unity_view(void)
{
    Class viewClass = NSClassFromString(@"UnityView");
    if (!viewClass) return nil;
    auto getView = (id(*)())dlsym(RTLD_DEFAULT, "UnityGetGLView");
    id view = getView ? getView() : nil;
    if ([view isKindOfClass:viewClass]) return view;
    Class appClass = NSClassFromString(@"UIApplication");
    SEL shared = sel_registerName("sharedApplication"), windowsSel = sel_registerName("windows");
    if (![appClass respondsToSelector:shared]) return nil;
    id app = ((id(*)(id,SEL))objc_msgSend)((id)appClass, shared);
    NSMutableArray* queue = [NSMutableArray array];
    SEL scenesSel = sel_registerName("connectedScenes");
    if ([app respondsToSelector:scenesSel]) {
        for (id scene in ((id(*)(id,SEL))objc_msgSend)(app,scenesSel)) {
            if ([scene respondsToSelector:windowsSel]) [queue addObjectsFromArray:((id(*)(id,SEL))objc_msgSend)(scene,windowsSel)];
        }
    }
    unsigned count = 0;
    SEL hiddenSel = sel_registerName("isHidden"), subviewsSel = sel_registerName("subviews");
    while (queue.count && count++ < 1024) {
        id object = queue.lastObject; [queue removeLastObject];
        if ([object respondsToSelector:hiddenSel] && ((BOOL(*)(id,SEL))objc_msgSend)(object,hiddenSel)) continue;
        if ([object isKindOfClass:viewClass]) return object;
        if ([object respondsToSelector:subviewsSel]) [queue addObjectsFromArray:((id(*)(id,SEL))objc_msgSend)(object,subviewsSel)];
    }
    return nil;
}
static bool ufr_guard_view_target(int32_t& w, int32_t& h)
{
    if (![NSThread isMainThread]) return false;
    int32_t backingWidth = 0, backingHeight = 0;
    CGFloat backingScale = 0.0;
    if (ufr_native_window_backing_size(backingWidth, backingHeight, backingScale)) {
        w = backingWidth;
        h = backingHeight;
        return true;
    }
    id view = ufr_guard_unity_view();
    SEL boundsSel = sel_registerName("bounds"), scaleSel = sel_registerName("contentScaleFactor");
    if (![view respondsToSelector:boundsSel] || ![view respondsToSelector:scaleSel]) return false;
    CGRect bounds = ((CGRect(*)(id,SEL))objc_msgSend)(view,boundsSel);
    CGFloat scale = ((CGFloat(*)(id,SEL))objc_msgSend)(view,scaleSel);
    double width = bounds.size.width * scale, height = bounds.size.height * scale;
    if (!std::isfinite(width) || !std::isfinite(height) || width < 64 || height < 64 || width > 8192 || height > 8192) return false;
    w = (int32_t)std::lround(width) & ~1; h = (int32_t)std::lround(height) & ~1;
    return ufr_guard_valid_size(w,h);
}
static void ufr_guard_tick(bool enabled, int32_t targetWidth, int32_t targetHeight)
{
    if (![NSThread isMainThread]) return;
    // Preserve a known real target across transient inactive/zero bounds.
    if (ufr_guard_valid_size(targetWidth,targetHeight))
        g_resolutionGuardTarget.store(ufr_guard_pack(targetWidth,targetHeight),std::memory_order_release);
    g_resolutionGuardEnabled.store(enabled,std::memory_order_release);
    if (enabled) ufr_guard_install();
}
