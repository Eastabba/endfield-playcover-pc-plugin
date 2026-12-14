//
//  UnityFPSUnlocker.mm
//
// Injected into the iOS Unity game running under PlayCover.
//
// Frame rate and vSync are read on Unity’s main thread and restored only when the game changes them.
// Metal RT: metal-rt.sh sets launch options, while the plugin keeps the verified shader compile fix.
// DualSense: with UFR_HID=1, use non-exclusive IOKit access for USB/Bluetooth and forward
// game vibration and ScePad adaptive-trigger requests. Read game switches and release effects
// on focus loss or disconnect.
//  Production configuration is enabled by default. USB reports are verified in the live process,
//  Bluetooth has passed protocol tests, and feel is assessed separately. UFR_OBSERVE_ONLY=1
//  or UFR_HID=0 still disables the feature explicitly.
//  USB controller audio uses the native Wwise Motion/Speaker buses and a four-channel device.
//

#import <Foundation/Foundation.h>
#define UFR_FG_RUNTIME_OVERRIDE_IMPLEMENTATION 1
#include "UFRFramePacingPolicy.hpp"
#include "UFRGraphicsSettingsPreference.hpp"
#if defined(UFR_DESKTOP_UIKIT) && UFR_DESKTOP_UIKIT
#import <GameController/GameController.h>
#import <UIKit/UIKit.h>
#endif
#import <dlfcn.h>
#import <dispatch/dispatch.h>
#import <errno.h>
#import <libkern/OSCacheControl.h>
#import <mach-o/dyld.h>
#import <Metal/Metal.h>
#import <CoreGraphics/CoreGraphics.h>
#import <objc/runtime.h>
#import <objc/message.h>
#import <os/log.h>
#import <pthread.h>
#import <time.h>
#import <CommonCrypto/CommonDigest.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <utility>
#include <vector>
#import <stdio.h>
#import <stdarg.h>
#import <stdlib.h>
#import <string.h>
#import <sys/mman.h>
#import <sys/sysctl.h>
#import <sys/time.h>
#import <sys/utsname.h>
#import <unistd.h>

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
// Environment variables take precedence. GUI-launched PlayCover can also use container tmp/ufr-config.json.
static std::atomic<bool> g_ufrTerminating{false};
static dispatch_source_t g_periodicTimer = nil;
static dispatch_source_t g_diagnosticsTimer = nil;
static bool ufr_runtime_stopping(void) { return g_ufrTerminating.load(std::memory_order_acquire); }
static void ufr_runtime_install_lifecycle(void);
static const char* cfg_value(const char* name)
{
    if (!name || ufr_runtime_stopping()) return nullptr;
    if (const char* value = getenv(name)) return value;
    using Entry = std::pair<std::string, std::string>;
    static std::vector<Entry>* entries = nullptr;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        auto* list = new std::vector<Entry>();
        NSString* path = getenv("UFR_CONFIG") ? [NSString stringWithUTF8String:getenv("UFR_CONFIG")]
            : [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-config.json"];
        NSData* data = [NSData dataWithContentsOfFile:path];
        id parsed = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
        if ([parsed isKindOfClass:[NSDictionary class]]) {
            for (id key in parsed) {
                id value = parsed[key];
                if ([key isKindOfClass:[NSString class]] &&
                    ([value isKindOfClass:[NSString class]] || [value isKindOfClass:[NSNumber class]])) {
                    const char* k = [(NSString*)key UTF8String];
                    const char* v = [[value description] UTF8String];
                    if (k && v) list->emplace_back(k, v);
                }
            }
            std::sort(list->begin(), list->end(),
                      [](const Entry& a, const Entry& b) { return a.first < b.first; });
        }
        entries = list;
    });
    if (!entries || entries->empty()) return nullptr;
    auto it = std::lower_bound(entries->begin(), entries->end(), name,
                               [](const Entry& e, const char* key) { return std::strcmp(e.first.c_str(), key) < 0; });
    if (it != entries->end() && std::strcmp(it->first.c_str(), name) == 0)
        return it->second.c_str();
    return nullptr;
}
static double cfg_number(const char* name, double fallback, double low, double high)
{
    const char* value = cfg_value(name);
    if (!value || !*value) return fallback;
    char* end = nullptr;
    errno = 0;
    double result = strtod(value, &end);
    if (errno || !end || *end || !std::isfinite(result) || result < low || result > high) return fallback;
    return result;
}
static int cfg_integer(const char* name, int fallback, int low, int high)
{
    double value = cfg_number(name, fallback, low, high);
    return std::trunc(value) == value ? (int)value : fallback;
}
static std::atomic<int> g_ufrFGProducerLimit{0};
static std::atomic<int> g_ufrFGVSyncLimit{-1};
static std::atomic<int> g_ufrBackgroundFPS{0};
static std::atomic<int> g_ufrUnityFocus{-1};
static std::atomic<int> g_ufrDirectPacedTargetFPS{0};
static std::atomic<int> g_ufrDirectScreenMaxHz{0};
// -1 follows the startup config; 0/1/2 is a live game-settings override.
static std::atomic<int> g_ufrFGRuntimeMode{-1};
static std::atomic<int> g_ufrPCRuntimeFPS{-1};              // -1=config, 0=game default, 30/60/120
static std::atomic<int> g_ufrPCRuntimeBackgroundLimit{-1};  // -1=config, 0=off, 1=15 FPS
static std::atomic<int> g_ufrPCRuntimeTargetResolution{-1}; // -1=unset, 0=native, 1=1600p, 2=2k, 3=1k, 4=panel
static std::atomic<bool> g_ufrPrecisionSurfaceOverridden{false};
static std::atomic<int> g_ufrPCRuntimeMetalFXMode{-1};      // -1=config, 0=off(TAAU), 1=spatial, 2=temporal
static std::atomic<bool> g_ufrActive3DSceneReady{false};    // true only when a loaded 3D streamingScene is live (false on login/title)
static std::atomic<int> g_ufrPCRuntimeRenderScale{-1};      // -1=config, 50/59/67/75/100
static std::atomic<int> g_ufrPCRuntimeGTAO{-1};             // -1=config, 0=off, 1=on
static std::atomic<int> g_ufrPCRuntimeContactShadow{-1};    // -1=config, 0=off, 1=on
static std::atomic<int> g_ufrPCRuntimeRayTracing{-1};       // -1=config, 0=off, 1=on
static std::atomic<int> g_ufrPCRuntimeVegetation{-2};       // -2=config, -1=game default, 50/70/100
static std::atomic<int> g_ufrPCRuntimeCSMProfile{-1};       // -1=config, 0/1/2
static std::atomic<int> g_ufrPCRuntimeSceneLODTier{-1};     // -1=unset, 0=restore, 1=pc-medium, 2=pc-high, 3=pc-very-high
static std::atomic<int> g_ufrPCRuntimeSharpenMode{-1};      // -1=unset, 0=original, 1=no-taau, 2=off
extern "C" int ufr_fg_runtime_mode_override(void)
{
    return g_ufrFGRuntimeMode.load(std::memory_order_acquire);
}
extern "C" bool ufr_fg_runtime_set_mode(int mode)
{
    if (mode < 0 || mode > 2 || ufr_runtime_stopping()) return false;
    g_ufrFGRuntimeMode.store(mode, std::memory_order_release);
    return true;
}
// Product frame generation is deliberately a separate startup/configuration
// switch.  The request-file experiment below remains available regardless of
// this value, while the product path is completely inert at its default 0.
static int cfg_fg(void) {
    const int override = g_ufrFGRuntimeMode.load(std::memory_order_acquire);
    return override >= 0 && override <= 2 ? override : cfg_integer("UFR_FG", 0, 0, 2);
}
static int cfg_fg_producer_fps(void) { return cfg_integer("UFR_FG_PRODUCER_FPS", 60, 30, 90); }
static bool cfg_fg_sync_displaylink(void) { return cfg_integer("UFR_FG_SYNC_DISPLAYLINK", 1, 0, 1) != 0; }
static bool cfg_paced_fps_limiter(void) { return cfg_integer("UFR_PACED_FPS_LIMITER", 1, 0, 1) != 0; }
static int cfg_fg_hud(void) { return cfg_integer("UFR_FG_HUD", 0, 0, 1); }
static int cfg_foreground_fps(void) {
    const int runtime = g_ufrPCRuntimeFPS.load(std::memory_order_acquire);
    if (runtime > 0) return std::clamp(runtime, 1, 240);
    if (runtime == 0) return 0; // explicit game default
    return cfg_integer("UFR_FPS", 120, 1, 240);
}
static int cfg_fps(void) {
    const int fg = cfg_foreground_fps();
    if (fg == 0) {
        const int bg = g_ufrBackgroundFPS.load(std::memory_order_acquire);
        const int prod = g_ufrFGProducerLimit.load(std::memory_order_acquire);
        if (prod > 0) return prod;
        return bg > 0 ? bg : 0;
    }
    return UFRFramePacing::TargetFPS(fg,
        g_ufrFGProducerLimit.load(std::memory_order_acquire),g_ufrBackgroundFPS.load(std::memory_order_acquire));
}
static int cfg_vsync(void) {
    return UFRFramePacing::VSyncCount(cfg_integer("UFR_VSYNC", 0, 0, 4),
        g_ufrFGVSyncLimit.load(std::memory_order_acquire),g_ufrBackgroundFPS.load(std::memory_order_acquire));
}
static int cfg_debug(void) { return cfg_integer("UFR_DEBUG", 0, 0, 1); }
static int cfg_observe(void) { return ufr_runtime_stopping() ? 1 : cfg_integer("UFR_OBSERVE_ONLY", 0, 0, 1); }
static int cfg_hid(void) { return !cfg_observe() && cfg_integer("UFR_HID", 1, 0, 1); }
// Original game-authored feedback only. USB uses independent Motion PCM and
// Controller_Speaker buses; Bluetooth retains the game's native CoreHaptics.
static int cfg_hid_audio(void) { return cfg_hid() && cfg_integer("UFR_HID_AUDIO", 0, 0, 1); }
static int cfg_hid_audio_route(void) { return cfg_hid_audio() && cfg_integer("UFR_HID_AUDIO_ROUTE", 1, 0, 1); }
static int cfg_hid_audio_motion(void) { return cfg_hid_audio() && cfg_integer("UFR_HID_AUDIO_MOTION", 1, 0, 1); }
static int cfg_hid_speaker(void) { return cfg_hid_audio() && cfg_integer("UFR_HID_SPEAKER", 0, 0, 1); }
static int cfg_hid_haptics_pcm(void) { return cfg_hid_audio() && cfg_integer("UFR_HID_HAPTICS_PCM", 0, 0, 1); }
static int cfg_dev(void) { return cfg_integer("UFR_DEV", 1, 0, 1); }
static int cfg_rt(void) { return cfg_integer("UFR_RT", 1, 0, 1); }
static int cfg_rt_force(void) {
    if (!cfg_rt() || cfg_observe()) return 0;
    const int runtime = g_ufrPCRuntimeRayTracing.load(std::memory_order_acquire);
    if (runtime >= 0) return runtime != 0 ? 1 : 0;
    return cfg_integer("UFR_RT_FORCE", 1, 0, 1);
}
static int cfg_rt_trace(void) { return cfg_rt() && cfg_integer("UFR_RT_TRACE", 1, 0, 1); }
static int cfg_rt_code(void) { return cfg_integer("UFR_RT_CODE", 1, 0, 1); }
// The old runtime capability-byte write missed device initialization. Keep configuration compatibility without writing it.
static int cfg_rt_native_cap(void) { return 0; }
static int cfg_rt_msl(void) { return cfg_rt() && !cfg_observe() && cfg_integer("UFR_RT_MSL", 1, 0, 1); }
static int cfg_mtl(void) { return cfg_integer("UFR_MTL", 1, 0, 1); }
static bool cfg_mtl_audit(void) {
    static std::atomic<int> cached{-1};
    int v = cached.load(std::memory_order_relaxed);
    if (v < 0) {
        v = cfg_mtl() ? cfg_integer("UFR_MTL_AUDIT", 1, 0, 1) : 0;
        cached.store(v, std::memory_order_release);
    }
    return v != 0;
}
static bool cfg_mtl_fast_hooks(void) {
    static std::atomic<int> cached{-1};
    int v = cached.load(std::memory_order_relaxed);
    if (v < 0) {
        v = cfg_integer("UFR_MTL_FAST_HOOKS", 1, 0, 1);
        cached.store(v, std::memory_order_release);
    }
    return v != 0;
}
static double cfg_delay(void) { return cfg_number("UFR_DELAY", 1.5, 1.5, 60.0); }
static double cfg_sample_seconds(void) { return cfg_number("UFR_SAMPLE_SECONDS", 20, 1, 3600); }
static int cfg_capture(void) { return cfg_integer("UFR_CAPTURE", 0, 0, 1); }
// 0=off, 1=read-only observation, 2=use the client’s existing high-resolution mips.
static int cfg_texture(void) { return cfg_integer("UFR_TEXTURE", 0, 0, 2); }
static int cfg_ui(void) { return cfg_integer("UFR_UI", 0, 0, 1); }
static bool cfg_texture_force(void) { return cfg_texture() == 2 && !cfg_observe(); }
static bool cfg_texture_code(void) { return cfg_rt_code() && cfg_integer("UFR_TEXTURE_CODE", 1, 0, 1); }
static bool cfg_texture_all(void) { return cfg_integer("UFR_TEXTURE_FORCE_ALL", 0, 0, 1); }
static float cfg_texture_budget(void) { return (float)cfg_integer("UFR_TEXTURE_BUDGET_MB", 2048, 0, 16384); }
static double cfg_capture_after(void) { return cfg_number("UFR_CAPTURE_AFTER", -1, 0, 86400); }
static double cfg_capture_seconds(void) { return cfg_number("UFR_CAPTURE_SECONDS", 1, 0.05, 10); }
// Diagnostic JSON is useful for acceptance evidence, but it must not become
// a frame pacing dependency while the game is running. Individual writers
// use this shared bounded cadence.
static double cfg_status_interval(void) { return cfg_number("UFR_STATUS_INTERVAL", 300.0, 30.0, 900.0); }
// RuntimeQuality's central setter and the Catalyst desktop bridge are enabled
// by default in the production profile.  Observe-only mode still disables all
// mutations, which keeps the existing diagnostics and fixture tests safe.
static int cfg_quality(void) { return cfg_integer("UFR_QUALITY", 2, 0, 2); }
static bool cfg_quality_force(void) { return cfg_quality() == 2 && !cfg_observe(); }
// 0=off, 1=record the actual internal scale, 2=lock the package’s highest internal render scale and suppress dynamic reduction.
static int cfg_precision(void) { return cfg_integer("UFR_PRECISION", 2, 0, 2); }
static bool cfg_precision_force(void) { return cfg_precision() == 2 && !cfg_observe(); }
// 1 requests the real UnityView pixel size through Screen.SetResolution and
// prevents HGResolutionSettings from immediately restoring its mobile height
// limits. Optional UFR_RENDER_WIDTH/HEIGHT select an explicit test size.
// This never changes Screen getters or writes camera allocation metadata.
static bool cfg_precision_native_res(void)
{
    return cfg_precision_force() && cfg_integer("UFR_PRECISION_NATIVE_RES", 0, 0, 1);
}
static int cfg_precision_target_resolution_tier(void)
{
    const int runtime = g_ufrPCRuntimeTargetResolution.load(std::memory_order_acquire);
    return (runtime >= 0 && runtime <= UFR_PC_MAX_RESOLUTION_TIER) ? runtime : 0;
}
static bool cfg_precision_target_res_active(void)
{
    return cfg_precision_force() &&
           (cfg_precision_native_res() || cfg_precision_target_resolution_tier() != 0 ||
            g_ufrPrecisionSurfaceOverridden.load(std::memory_order_acquire));
}
// The package's DynamicResolutionRequest was tested against live HGCamera and
// Metal targets and did not change the resolved scale or allocations.  Keep
// the readbacks in the status report, but permanently disable this diagnostic
// writer so a config flag cannot ship a no-op mutation as a quality feature.
static bool cfg_precision_dynamic_request(void)
{
    return false;
}
// Upscaling mode: 0=native TAAU, 1=MetalFX Spatial, 2=MetalFX Temporal.
static int cfg_metalfx(void) {
    const int runtime = g_ufrPCRuntimeMetalFXMode.load(std::memory_order_acquire);
    if (runtime >= 0 && runtime <= 2) return runtime;
    return cfg_integer("UFR_METALFX", 0, 0, 2);
}
static bool cfg_metalfx_force(void) { return cfg_metalfx() != 0 && !cfg_observe(); }
// -1 preserves the package's default C++ OnePassDeferred path, 0 selects the
// compiled managed RenderGraph experiment, and 1 forces the native path.
static int cfg_cpp_render_path_override(void)
{
    return cfg_integer("UFR_CPP_RENDER_PATH", -1, -1, 1);
}
static bool cfg_native_taau_scale_override(void)
{
    return g_ufrPCRuntimeMetalFXMode.load(std::memory_order_acquire) == 0 &&
           g_ufrPCRuntimeRenderScale.load(std::memory_order_acquire) > 0;
}
// Spatial mode deliberately renders at a lower real HGCamera scale and lets
// the game-owned MetalFX scaler reconstruct into the native drawable.  This
// value is an input-render scale, not a UI label: the runtime status must show
// the resulting scene RT dimensions and the MetalFX encode probe must count
// actual GPU work.  Keep the default at the requested 75% while allowing a
// bounded override for A/B testing.
static float cfg_metalfx_input_scale(void)
{
    const int mode = cfg_metalfx();
    const int runtimeScale = g_ufrPCRuntimeRenderScale.load(std::memory_order_acquire);
    if (runtimeScale > 0) return ufr_pc_render_scale_ratio(runtimeScale, mode == 0);
    return (mode == 1 || mode == 2)
        ? (float)cfg_number("UFR_METALFX_INPUT_SCALE", 0.75, 0.5, 1.0)
        : 1.0f;
}
// Read-only experiment: compare a color attachment with the actual
// presentDrawable texture in the same command buffer.  No extra GPU work is
// encoded.  The flag is accepted only for explicit Spatial mode and defaults
// to off independently of the game-owned MetalFX selector.
static bool cfg_metalfx_output_audit(void)
{
    return cfg_metalfx() == 1 && !cfg_observe() &&
           cfg_integer("UFR_METALFX_OUTPUT", 0, 0, 1);
}
// Optional override for MetalFX Temporal RCAS post-sharpening:
// -1.0 = auto (0.85 when upscaling, 0.50 at native 100%, disabled when UI sharpen is "off");
//  0.0 = explicitly off; 0.01..1.0 = explicit RCAS strength.
static float cfg_metalfx_sharpen_override(void)
{
    return (float)cfg_number("UFR_METALFX_SHARPEN", -1.0, -1.0, 1.0);
}
// Enable MetalFX Temporal autoExposureEnabled on linear HDR color inputs when
// the game omits both autoExposureEnabled and exposureTexture/preExposure.
static bool cfg_metalfx_auto_exposure(void)
{
    return cfg_integer("UFR_METALFX_AUTO_EXPOSURE", 1, 0, 1) != 0;
}
// Optional constant 1x1 R16Float exposureTexture value for MetalFX Temporal:
// 0.0 = off (keep autoExposure/game default); > 0.0 (e.g. 0.5..4.0) binds a
// constant R16Float exposureTexture and disables autoExposureEnabled to avoid
// per-frame exposure wander in linear HDR temporal accumulation.
static float cfg_metalfx_exposure_value(void)
{
    return (float)cfg_number("UFR_METALFX_EXPOSURE_VALUE", 0.0, 0.0, 64.0);
}
// Optional Apple MetalFX exposure calibration overlay (read by MetalFX at init
// via MTLFX_EXPOSURE_TOOL_ENABLED=1): displays a mid-grey calibration grid.
static bool cfg_metalfx_exposure_tool(void)
{
    return !cfg_observe() && cfg_integer("UFR_METALFX_EXPOSURE_TOOL", 0, 0, 1) != 0;
}
// Optional post-Temporal Rec.709 luma-axis chroma saturation compensation
// fused into the zero-copy RCAS pass (1.0 = neutral/off; 1.03..1.08 counters
// MetalFX temporal neighborhood clamping variance loss without shifting grey).
static float cfg_metalfx_saturation(void)
{
    return (float)cfg_number("UFR_METALFX_SATURATION", 1.0, 0.5, 1.5);
}
// Optional diagnostic sign override for MTLFXTemporalScaler motionVectorScaleX/Y:
// 0 = keep game native (+W, +H), 1 = (-|X|, -|Y|), 2 = (-|X|, +|Y|), 3 = (+|X|, -|Y|).
static int cfg_metalfx_motion_sign(void)
{
    return cfg_integer("UFR_METALFX_MOTION_SIGN", 0, 0, 3);
}
// Optional diagnostic multiplier for MTLFXTemporalScaler motionVectorScaleX/Y
// (relative to inputContentWidth/Height): 1.0 = game native, 0.5 = half-scale
// (for NDC-vs-UV verification: +-0.5W / +-0.5H).
static float cfg_metalfx_motion_scale(void)
{
    return (float)cfg_number("UFR_METALFX_MOTION_SCALE", 1.0, 0.25, 4.0);
}
// Optional opt-in bounded Temporal diagnostic probe (default 0 = zero overhead).
// 1 = capture 32 frames of jitter/CB identity + 64x64 center color/MV pixel
// displacement verification to tmp/ufr-metalfx-temporal-probe.json.
static bool cfg_metalfx_temporal_probe(void)
{
    return !cfg_observe() && cfg_integer("UFR_METALFX_TEMPORAL_PROBE", 0, 0, 1) != 0;
}
// Optional Temporal Global CB mip-bias experiment.  The default zero keeps the
// current production rule.  -0.5 compares the middle candidate and -1.0
// compares Apple's log2(scale)-1 candidate without changing Spatial defaults.
static float cfg_metalfx_mip_bias_offset(void)
{
    return (float)cfg_number("UFR_METALFX_MIP_BIAS_OFFSET", 0.0, -4.0, 4.0);
}
// Optional macOS 27+ descriptor experiment.  -1 preserves the game's value,
// 0 disables jitter subtraction, and 1 enables MetalFX jitter subtraction.
static int cfg_metalfx_jittered_motion_vectors(void)
{
    return cfg_integer("UFR_METALFX_JITTERED_MOTION_VECTORS", -1, -1, 1);
}
// Sign correction for MTLFXTemporalScaler jitterOffsetX/Y:
// Endfield's managed MetalFXTemporalPassConstructor negates Y (+0x6c) but leaves X
// (+0x68) un-negated; live sub-pixel LK probe (PID 76155, 20 static frames) paired
// with Apple M4 Pro silicon verification proved X is inverted (r=+0.9963, slope=+0.894)
// while Y is correct (r=-0.9865, slope=-0.756).
// Default 1 = (-X, +Y) fixes X; 0 = raw game (+X, +Y), 2 = (+X, -Y), 3 = (-X, -Y).
static int cfg_metalfx_jitter_sign(void)
{
    return cfg_integer("UFR_METALFX_JITTER_SIGN", 1, 0, 3);
}
// Optional opt-in Phase 1 read-only C++ OnePassDeferred pass topology probe
// (default 0 = zero overhead). Captures 3 real 3D CBs to tmp/ufr-cpp-temporal-phase1.json.
static bool cfg_cpp_temporal_topology_probe(void)
{
    return !cfg_observe() && cfg_integer("UFR_CPP_TEMPORAL_TOPOLOGY_PROBE", 0, 0, 1) != 0;
}
// Optional opt-in Phase 2 C++ OnePassDeferred MetalFX Temporal Graft (default 0 = off).
// When 1 and user selects MetalFX Temporal (mode=2), keeps native C++ OnePassDeferred (AA=2)
// and grafts MTLFXTemporalScaler + native-resolution Tonemapping + post-tonemap RCAS.
static bool cfg_cpp_temporal_graft(void)
{
    return !cfg_observe() && cfg_integer("UFR_CPP_TEMPORAL_GRAFT", 0, 0, 1) != 0;
}
// Distance quality locks the Unity/HG LOD, shadow, and HLOD retention policy.
// 0=off, 1=record only, 2=force verified distance floors and retention switches to high.
static int cfg_distance(void) { return cfg_integer("UFR_DISTANCE", 2, 0, 2); }
static bool cfg_legacy_aggressive_lod(void)
{
    return cfg_integer("UFR_LEGACY_AGGRESSIVE_LOD", 0, 0, 1) != 0 && !cfg_observe();
}
static bool cfg_distance_force(void) { return cfg_distance() == 2 && cfg_legacy_aggressive_lod(); }
// 0 follows the package, 1 keeps the package-safe profile, and 2 requests
// the existing mobile GTAO/contact-shadow passes through their real
// SettingParameter wrappers. SSR has an additional explicit unsafe-experiment
// gate below because enabling it has a reproducible Catalyst scene-lifecycle
// crash. This policy is independent from RT and texture switches.
static int cfg_effects(void) { return cfg_integer("UFR_EFFECTS", 0, 0, 2); }
static bool cfg_effects_force(void)
{
    return cfg_effects() == 2 && !cfg_observe() && cfg_distance() == 2;
}
static bool cfg_contact_shadow(void)
{
    const int runtime = g_ufrPCRuntimeContactShadow.load(std::memory_order_acquire);
    if (runtime >= 0) return cfg_effects_force() && runtime != 0;
    return cfg_effects_force() && cfg_integer("UFR_CONTACT_SHADOW", 1, 0, 1) != 0;
}
static bool cfg_gtao(void)
{
    const int runtime = g_ufrPCRuntimeGTAO.load(std::memory_order_acquire);
    if (runtime >= 0) return cfg_effects_force() && runtime != 0;
    return cfg_effects_force() && cfg_integer("UFR_GTAO", 1, 0, 1) != 0;
}
static bool cfg_ssr_requested(void)
{
    // SSR is compiled into the client, but the Catalyst package has no
    // evidence that its render-graph resources are initialized safely.  A
    // missing flag must therefore be safe, and the old one-bit opt-in is no
    // longer enough to enter the crash-prone experiment.
    return cfg_integer("UFR_SSR", 0, 0, 1) != 0;
}
static bool cfg_ssr_unsafe_experiment(void)
{
    // Keep the path available for a deliberate A/B run without allowing an
    // old config copied from an earlier experiment to re-enable it by
    // accident.  This flag is intentionally absent from every safe profile.
    return cfg_integer("UFR_SSR_UNSAFE_EXPERIMENT", 0, 0, 1) != 0;
}
static bool cfg_ssr(void)
{
    return cfg_effects_force() && cfg_ssr_requested() && cfg_ssr_unsafe_experiment();
}
static int cfg_ssr_samples(void) { return cfg_integer("UFR_SSR_SAMPLES", 64, 16, 128); }
// The live HGRenderPipeline exposes an explicit ForceLOD0 switch.  Keep it
// separately configurable because it is more aggressive than increasing the
// LOD bias: it keeps the high-detail mesh selected even when the game's HLOD
// streamer would otherwise downgrade a distant object.
static bool cfg_distance_force_lod0(void)
{
    return cfg_distance_force() && cfg_integer("UFR_DISTANCE_FORCE_LOD0", 0, 0, 1);
}
static int cfg_desktop(void) { return cfg_integer("UFR_DESKTOP", 1, 0, 1); }
static bool ufr_legacy_desktop_plugin_present(NSString* bundlePath)
{
    NSString* path = [bundlePath stringByAppendingPathComponent:
        @"Frameworks/UserPlugins/libUnityDesktopMode.dylib"];
    BOOL directory = NO;
    return path && [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&directory] && !directory;
}
static bool cfg_desktop_force(void)
{
    if (cfg_observe() || !cfg_desktop()) return false;
    static const bool legacyInstalled = ufr_legacy_desktop_plugin_present(NSBundle.mainBundle.bundlePath);
    return !legacyInstalled;
}

// Do not count plugin baseline/NSLog queries as game calls.
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };

// ---------------------------------------------------------------------------
// Logging: NSLog plus a file.
//   The game app is sandboxed, so use Foundation’s NSTemporaryDirectory() rather than
//   /tmp or $HOME. In the sandbox it points to the app container’s temporary directory.
// ---------------------------------------------------------------------------
static FILE* ufr_log_file(void)
{
    static FILE* f = NULL;
    static dispatch_once_t once;
    dispatch_once(&once, ^{

    char tmp_buf[1200]  = {0};
    char home_buf[1200] = {0};
    NSString* td = NSTemporaryDirectory();
    if (td) snprintf(tmp_buf, sizeof(tmp_buf), "%s/ufr.log", [td UTF8String]);
    NSString* hd = NSHomeDirectory();
    if (hd) snprintf(home_buf, sizeof(home_buf), "%s/ufr.log", [hd UTF8String]);

    const char* cands[5];
    int n = 0;
    if (cfg_value("UFR_LOG")) cands[n++] = cfg_value("UFR_LOG");
    if (tmp_buf[0])  cands[n++] = tmp_buf;
    if (home_buf[0]) cands[n++] = home_buf;
    cands[n++] = "/tmp/ufr.log";

    for (int i = 0; i < n; i++) {
        FILE* fp = fopen(cands[i], "a");
        if (fp) {
            setvbuf(fp, NULL, _IOLBF, 0);
            f = fp;
            NSLog(@"[UFR] log file = %@", [NSString stringWithUTF8String:cands[i]]);
            break;
        }
    }
    });
    return f;
}

static void UFR_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void UFR_log(const char* fmt, ...)
{
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    NSLog(@"[UFR] %@", [NSString stringWithUTF8String:buf] ?: @"invalid UTF-8 log message");

    FILE* f = ufr_log_file();
    if (f) {
        struct timeval tv; gettimeofday(&tv, NULL);
        struct tm tm; localtime_r(&tv.tv_sec, &tm);
        fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d.%03d pid=%d] %s\n",
                tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                (int)(tv.tv_usec / 1000), (int)getpid(), buf);
    }
}

#define ULog(...)  UFR_log(__VA_ARGS__)
#define ULogD(...) do { if (cfg_debug()) UFR_log(__VA_ARGS__); } while (0)

// Seconds since process start, used throughout the log.
static struct timespec g_startTS;

static double since_start(void)
{
    struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - g_startTS.tv_sec) + (now.tv_nsec - g_startTS.tv_nsec) / 1e9;
}

// Short, bounded breadcrumbs for the login -> scene transition.  These are
// deliberately emitted around the real render paths: a crash in Unity after
// one of these hooks is attributable to the last completed feature stage.
static std::atomic<const char*> g_ufrFeatureStage{nullptr};
static std::atomic<uint64_t> g_ufrFeatureEvents{0};
static bool ufr_feature_logging(void)
{
    return cfg_integer("UFR_FEATURE_LOG", 1, 0, 1) != 0;
}
static bool ufr_ssr_armed(void)
{
    // The mobile package compiles the SSR shaders but does not initialize the
    // render-graph resources until a real scene has settled. Flipping the
    // wrapper during login/loading can fault inside Unity's main thread.
    return since_start() >= cfg_number("UFR_SSR_AFTER", 120.0, 0.0, 600.0);
}
static void ufr_feature_begin(const char* stage)
{
    if (!stage || !ufr_feature_logging()) return;
    g_ufrFeatureStage.store(stage, std::memory_order_release);
    const uint64_t event = g_ufrFeatureEvents.fetch_add(1, std::memory_order_relaxed) + 1;
    ULog("[FEATURE] begin stage=%s event=%llu t=%.3f", stage,
         (unsigned long long)event, since_start());
}
static void ufr_feature_end(const char* stage)
{
    if (!stage || !ufr_feature_logging()) return;
    g_ufrFeatureStage.store(nullptr, std::memory_order_release);
    ULog("[FEATURE] end stage=%s t=%.3f", stage, since_start());
}
struct UFRFeatureScope {
    const char* stage;
    explicit UFRFeatureScope(const char* name) : stage(name) { ufr_feature_begin(stage); }
    ~UFRFeatureScope() { ufr_feature_end(stage); }
};
static void ufr_feature_hook(const char* name, std::atomic<uint64_t>& counter,
                             const char* detail = nullptr)
{
    if (!ufr_feature_logging()) return;
    const uint64_t calls = counter.fetch_add(1, std::memory_order_relaxed) + 1;
    if (calls <= 4 || calls % 256 == 0)
        ULog("[FEATURE] hook=%s calls=%llu%s%s", name, (unsigned long long)calls,
             detail ? " detail=" : "", detail ? detail : "");
}

// ---------------------------------------------------------------------------
// IL2CPP reflection
// ---------------------------------------------------------------------------
typedef struct Il2CppDomain   Il2CppDomain;
typedef struct Il2CppAssembly Il2CppAssembly;
typedef struct Il2CppImage    Il2CppImage;
typedef struct Il2CppClass    Il2CppClass;
typedef struct MethodInfo     MethodInfo;
typedef struct Il2CppObject   Il2CppObject;
typedef struct Il2CppType     Il2CppType;

// Strong managed roots for objects cached across maintenance ticks.  The
// scene transition replaces HGCamera and the render pipeline; retaining raw
// IL2CPP object addresses across that boundary can fault inside Unity while
// the plugin's own frames remain absent from the crash report.
static uint32_t ufr_gc_pin(void* object)
{
    if (!object) return 0;
    using Pin = uint32_t(*)(Il2CppObject*, bool);
    auto pin = (Pin)dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new");
    return pin ? pin((Il2CppObject*)object, true) : 0;
}
static void ufr_gc_unpin(uint32_t handle)
{
    if (!handle) return;
    using Unpin = void(*)(uint32_t);
    auto unpin = (Unpin)dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free");
    if (unpin) unpin(handle);
}
static void ufr_gc_replace(void*& slot, uint32_t& handle, void* object)
{
    if (slot == object) return;
    ufr_gc_unpin(handle);
    slot = object;
    handle = ufr_gc_pin(object);
}

typedef Il2CppDomain*      (*FnDomainGet)(void);
typedef Il2CppAssembly*    (*FnAssemblyOpen)(Il2CppDomain*, const char*);
typedef const Il2CppImage* (*FnAssemblyGetImage)(const Il2CppAssembly*);
typedef Il2CppClass*       (*FnClassFromName)(const Il2CppImage*, const char*, const char*);
typedef const MethodInfo*  (*FnMethodFromName)(Il2CppClass*, const char*, int);
typedef Il2CppObject*      (*FnRuntimeInvoke)(const MethodInfo*, void*, void**, Il2CppObject**);
typedef void*              (*FnObjectUnbox)(Il2CppObject*);
typedef int32_t            (*FnStringLength)(Il2CppObject*);
typedef uint16_t*          (*FnStringChars)(Il2CppObject*);
typedef const Il2CppAssembly** (*FnDomainGetAssemblies)(Il2CppDomain*, size_t*);
typedef const char*        (*FnImageGetName)(const Il2CppImage*);
typedef const MethodInfo*  (*FnClassGetMethods)(Il2CppClass*, void**);
typedef const char*        (*FnMethodGetName)(const MethodInfo*);

static FnDomainGet        f_domain_get;
static const Il2CppImage* (*f_get_corlib)(void);
static FnAssemblyOpen     f_assembly_open;
static FnAssemblyGetImage f_assembly_get_image;
static FnClassFromName    f_class_from_name;
static FnMethodFromName   f_method_from_name;
static FnRuntimeInvoke    f_runtime_invoke;
static FnObjectUnbox      f_object_unbox;
static FnStringLength     f_string_length;
static FnStringChars      f_string_chars;
static FnDomainGetAssemblies f_domain_get_assemblies;
static FnImageGetName     f_image_get_name;
static FnClassGetMethods  f_class_get_methods;
static FnMethodGetName    f_method_get_name;

static uint32_t (*f_method_get_flags)(const MethodInfo*, uint32_t*);
static uint32_t (*f_method_get_param_count)(const MethodInfo*);
static const Il2CppType* (*f_method_get_param)(const MethodInfo*, uint32_t);
static const Il2CppType* (*f_method_get_return_type)(const MethodInfo*);
static int (*f_type_get_type)(const Il2CppType*);
static void* (*f_thread_attach)(Il2CppDomain*);
static void (*f_thread_detach)(void*);
static void* (*f_thread_current)(void);

static bool resolve_il2cpp(void)
{
    if (!f_domain_get)         f_domain_get         = (FnDomainGet)        dlsym(RTLD_DEFAULT, "il2cpp_domain_get");
    if (!f_get_corlib) f_get_corlib = (decltype(f_get_corlib))dlsym(RTLD_DEFAULT, "il2cpp_get_corlib");
    if (!f_assembly_open)      f_assembly_open      = (FnAssemblyOpen)     dlsym(RTLD_DEFAULT, "il2cpp_domain_assembly_open");
    if (!f_assembly_get_image) f_assembly_get_image = (FnAssemblyGetImage) dlsym(RTLD_DEFAULT, "il2cpp_assembly_get_image");
    if (!f_class_from_name)    f_class_from_name    = (FnClassFromName)    dlsym(RTLD_DEFAULT, "il2cpp_class_from_name");
    if (!f_method_from_name)   f_method_from_name   = (FnMethodFromName)   dlsym(RTLD_DEFAULT, "il2cpp_class_get_method_from_name");
    if (!f_runtime_invoke)     f_runtime_invoke     = (FnRuntimeInvoke)    dlsym(RTLD_DEFAULT, "il2cpp_runtime_invoke");
    if (!f_object_unbox)       f_object_unbox       = (FnObjectUnbox)      dlsym(RTLD_DEFAULT, "il2cpp_object_unbox");
    if (!f_string_length)      f_string_length      = (FnStringLength)     dlsym(RTLD_DEFAULT, "il2cpp_string_length");
    if (!f_string_chars)       f_string_chars       = (FnStringChars)      dlsym(RTLD_DEFAULT, "il2cpp_string_chars");
    if (!f_domain_get_assemblies) f_domain_get_assemblies = (FnDomainGetAssemblies) dlsym(RTLD_DEFAULT, "il2cpp_domain_get_assemblies");
    if (!f_image_get_name)     f_image_get_name     = (FnImageGetName)     dlsym(RTLD_DEFAULT, "il2cpp_image_get_name");
    if (!f_class_get_methods)  f_class_get_methods  = (FnClassGetMethods)  dlsym(RTLD_DEFAULT, "il2cpp_class_get_methods");
    if (!f_method_get_name)    f_method_get_name    = (FnMethodGetName)    dlsym(RTLD_DEFAULT, "il2cpp_method_get_name");

    if (!f_method_get_flags) f_method_get_flags = (decltype(f_method_get_flags))dlsym(RTLD_DEFAULT, "il2cpp_method_get_flags");
    if (!f_method_get_param_count) f_method_get_param_count = (decltype(f_method_get_param_count))dlsym(RTLD_DEFAULT, "il2cpp_method_get_param_count");
    if (!f_method_get_param) f_method_get_param = (decltype(f_method_get_param))dlsym(RTLD_DEFAULT, "il2cpp_method_get_param");
    if (!f_method_get_return_type) f_method_get_return_type = (decltype(f_method_get_return_type))dlsym(RTLD_DEFAULT, "il2cpp_method_get_return_type");
    if (!f_type_get_type) f_type_get_type = (decltype(f_type_get_type))dlsym(RTLD_DEFAULT, "il2cpp_type_get_type");
    if (!f_thread_attach) f_thread_attach = (decltype(f_thread_attach))dlsym(RTLD_DEFAULT, "il2cpp_thread_attach");
    if (!f_thread_detach) f_thread_detach = (decltype(f_thread_detach))dlsym(RTLD_DEFAULT, "il2cpp_thread_detach");
    if (!f_thread_current) f_thread_current = (decltype(f_thread_current))dlsym(RTLD_DEFAULT, "il2cpp_thread_current");

    return f_domain_get && f_assembly_open && f_assembly_get_image &&
           f_class_from_name && f_method_from_name && f_runtime_invoke;
}

static Il2CppClass* get_class(const char* asmName, const char* ns, const char* name)
{
    Il2CppDomain* dom = f_domain_get();
    if (!dom) return NULL;
    Il2CppAssembly* a = f_assembly_open(dom, asmName);
    if (!a) return NULL;
    const Il2CppImage* img = f_assembly_get_image(a);
    if (!img) return NULL;
    return f_class_from_name(img, ns, name);
}

static bool invoke(const MethodInfo* m, void* obj, void** args)
{
    if (!m) return false;
    Il2CppObject* exc = NULL;
    f_runtime_invoke(m, obj, args, &exc);
    if (exc) { ULog("il2cpp exception during invoke"); return false; }
    return true;
}

// Call UnityEngine.<cls>.set_<prop>(int).
struct UFRIntegerSetting {
    const MethodInfo* setter = nullptr;
    const MethodInfo* getter = nullptr;
};
static std::atomic<int> g_ufr_target_frame_rate{-1};
static std::atomic<int> g_ufr_vsync_count{-1};
static std::atomic<uint64_t> g_ufr_target_frame_rate_reads{0};
static std::atomic<uint64_t> g_ufr_vsync_reads{0};
static std::atomic<uint64_t> g_ufr_target_frame_rate_writes{0};
static std::atomic<uint64_t> g_ufr_vsync_writes{0};
static NSDictionary* g_ufr_background_fps_write = nil;

static NSNumber* read_int_setting(const UFRIntegerSetting& setting)
{
    if (!setting.getter || !f_object_unbox) return nil;
    Il2CppObject* exception = nullptr;
    Il2CppObject* boxed = f_runtime_invoke(setting.getter, nullptr, nullptr, &exception);
    const auto* value = !exception && boxed ? static_cast<const int32_t*>(f_object_unbox(boxed)) : nullptr;
    return value ? @(*value) : nil;
}
// The main thread owns Unity’s target value. Avoid setters that may rebuild the display chain when the value is unchanged.
static bool enforce_int_setting(UFRIntegerSetting& setting, const char* cls,
                                const char* setter, const char* getter, int v,
                                std::atomic<int>* observed = nullptr,
                                std::atomic<uint64_t>* reads = nullptr,
                                std::atomic<uint64_t>* writes = nullptr,
                                NSDictionary* __strong* writeEvidence = nullptr)
{
    if (!setting.setter) {
        Il2CppClass* c = get_class("UnityEngine.CoreModule", "UnityEngine", cls);
        if (!c) { ULogD("%s class not found", cls); return false; }
        setting.setter = f_method_from_name(c, setter, 1);
        setting.getter = f_method_from_name(c, getter, 0);
    }
    if (!setting.setter) { ULogD("%s.%s not found", cls, setter); return false; }
    NSNumber* before = read_int_setting(setting);
    if (before) {
        const int actual = before.intValue;
        if (observed) observed->store(actual, std::memory_order_relaxed);
        if (reads) reads->fetch_add(1, std::memory_order_relaxed);
        if (actual == v) return true;
    }
    if (setting.getter && f_object_unbox)
        ULogD("%s.%s restoring requested=%d getterAvailable=%d", cls, setter, v, before != nil);
    void* args[1] = { &v };
    bool result = invoke(setting.setter, nullptr, args);
    if (result && writes) writes->fetch_add(1, std::memory_order_relaxed);
    if (writeEvidence) {
        NSNumber* after = result ? read_int_setting(setting) : nil;
        if (result && observed) observed->store(after ? after.intValue : -1, std::memory_order_relaxed);
        if (after && reads) reads->fetch_add(1, std::memory_order_relaxed);
        *writeEvidence = @{@"requested": @(v), @"before": before ?: (id)NSNull.null,
                           @"after": after ?: (id)NSNull.null, @"setterSucceeded": @(result),
                           @"sampleSecondsSincePluginStart": @(since_start())};
    }
    return result;
}

#include "UFRDualSense.hpp"

// ---------------------------------------------------------------------------
// Device capability probe.
//
//   Record the device capabilities seen by the game, including model, GPU identity, and render path.
// ---------------------------------------------------------------------------
static void dev_dump_str(Il2CppClass* c, const char* getter, const char* label)
{
    const MethodInfo* m = f_method_from_name(c, getter, 0);
    if (!m) { ULog("[DEV] %-30s (无此属性)", label); return; }
    Il2CppObject* exc = NULL;
    Il2CppObject* rv = f_runtime_invoke(m, NULL, NULL, &exc);
    if (exc || !rv) { ULog("[DEV] %-30s (读取失败)", label); return; }
    int32_t len = f_string_length ? f_string_length(rv) : 0;
    uint16_t* ch = f_string_chars ? f_string_chars(rv) : NULL;
    if (!ch || len <= 0 || len > 4096) { ULog("[DEV] %-30s (空)", label); return; }
    NSString* s = [[NSString alloc] initWithCharacters:(const unichar*)ch length:(NSUInteger)len];
    ULog("[DEV] %-30s = %s", label, s ? [s UTF8String] : "?");
}

static void dev_dump_num(Il2CppClass* c, const char* getter, const char* label, int isBool)
{
    const MethodInfo* m = f_method_from_name(c, getter, 0);
    if (!m) { ULog("[DEV] %-30s (无此属性)", label); return; }
    Il2CppObject* exc = NULL;
    Il2CppObject* rv = f_runtime_invoke(m, NULL, NULL, &exc);
    if (exc || !rv || !f_object_unbox) { ULog("[DEV] %-30s (读取失败)", label); return; }
    void* unboxed = f_object_unbox(rv);
    if (!unboxed) { ULog("[DEV] %-30s (unbox 失败)", label); return; }
    if (isBool) {
        ULog("[DEV] %-30s = %s", label, (*(uint8_t*)unboxed) ? "true" : "false");
    } else {
        ULog("[DEV] %-30s = %d", label, *(int32_t*)unboxed);
    }
}

static void probe_device_info(void)
{
    UFRProbeScope internal;
    static int done = 0;
    if (done) return;
    done = 1;

    // 1) sysctl — PlayCover device emulation changes these values.
    char buf[256] = {};
    size_t len = sizeof(buf) - 1;
    if (sysctlbyname("hw.machine", buf, &len, NULL, 0) == 0)
        ULog("[DEV] %-30s = %s", "sysctl hw.machine", buf);
    memset(buf, 0, sizeof(buf));
    len = sizeof(buf) - 1;
    if (sysctlbyname("hw.model", buf, &len, NULL, 0) == 0)
        ULog("[DEV] %-30s = %s", "sysctl hw.model", buf);

    // 2) Values seen by Unity.
    Il2CppClass* si = get_class("UnityEngine.CoreModule", "UnityEngine", "SystemInfo");
    if (!si) { ULog("[DEV] 找不到 UnityEngine.SystemInfo"); return; }

    dev_dump_str(si, "get_deviceModel",           "SystemInfo.deviceModel");
    dev_dump_str(si, "get_deviceName",            "SystemInfo.deviceName");
    dev_dump_num(si, "get_deviceType",            "SystemInfo.deviceType", 0);
    dev_dump_str(si, "get_operatingSystem",       "SystemInfo.operatingSystem");
    dev_dump_str(si, "get_processorType",         "SystemInfo.processorType");
    dev_dump_str(si, "get_graphicsDeviceName",    "SystemInfo.graphicsDeviceName");
    dev_dump_str(si, "get_graphicsDeviceVersion", "SystemInfo.graphicsDeviceVersion");
    dev_dump_num(si, "get_processorCount",        "SystemInfo.processorCount", 0);
    dev_dump_num(si, "get_systemMemorySize",      "SystemInfo.systemMemorySize", 0);
    dev_dump_num(si, "get_graphicsMemorySize",    "SystemInfo.graphicsMemorySize", 0);
    dev_dump_num(si, "get_graphicsShaderLevel",   "SystemInfo.graphicsShaderLevel", 0);
    dev_dump_num(si, "get_maxTextureSize",        "SystemInfo.maxTextureSize", 0);

    // 3) Capability bits directly related to ray tracing and HDR.
    dev_dump_num(si, "get_supportsRayTracing",        "supportsRayTracing", 1);
    dev_dump_num(si, "get_supportsComputeShaders",    "supportsComputeShaders", 1);
    dev_dump_num(si, "get_supportsAsyncGPUReadback",  "supportsAsyncGPUReadback", 1);
    dev_dump_num(si, "get_supportsHIROcclusionMask",  "supportsHIROcclusionMask", 1);
    dev_dump_num(si, "get_supportsHDR",               "supportsHDR", 1);

    // 4) iOS device-generation enum, commonly used by the game for device tiers.
    Il2CppClass* iodev = get_class("UnityEngine.CoreModule", "UnityEngine.iOS", "Device");
    if (!iodev) iodev = get_class("UnityEngine.iOSModule", "UnityEngine.iOS", "Device");
    if (iodev) dev_dump_num(iodev, "get_generation", "iOS.Device.generation", 0);
    else      ULog("[DEV] 找不到 UnityEngine.iOS.Device");
}

#include "UFRNativeTrace.hpp"
#include "UFRCPPShaderSource.hpp"
#include "UFRPipelineTimeline.hpp"
#include "tools/game-ui-replay-probe.mm"
#include "UFRCPPControl.hpp"
#include "UFRCPPTemporalGraft.hpp"
#include "tools/game-ui-alpha-probe.mm"
#ifndef UFR_CPP_SPATIAL_TEST_API
#include "tools/UFRGameFrameBridge.hpp"
#endif
static void ufr_pc_texture_commit(id commandBuffer);
#include "UFRPCTextureDraw.hpp"
#include "UFRShaderCacheHooks.hpp"
#include "UFRCPPTemporalTopologyProbe.hpp"
#include "UFRRTAudit.hpp"
#include "UFRNativeRenderOpt.hpp"
#include "UFRMetalProbe.hpp"
#include "UFRMetalFX.hpp"
#ifndef UFR_CPP_NATIVE_EVIDENCE_API
#include "UFRCPPNativeEvidence.hpp"
#endif
#include "UFRCPPColorAudit.hpp"
#ifndef UFR_CPP_SPATIAL_TEST_API
#include "UFRCPPSpatialEvidence.hpp"
#include "UFRCPPSpatial.hpp"
#endif
#include "UFRCPPControl.hpp"
#include "UFRGPUHUD.hpp"
static bool ufr_pc_rt_startup_enabled(void);
#include "UFRRayTracing.hpp"
#include "UFRTextureQuality.hpp"
#include "UFRTerrainVTStreamingPatch.hpp"
#include "UFRQuality.hpp"
#include "UFRRenderPrecision.hpp"
#include "UFRManagedWaterGuard.hpp"
#include "UFRSceneLOD.hpp"
#include "UFRDistanceQuality.hpp"
#include "UFRLightingQuality.hpp"
#include "UFRDesktopMode.hpp"
#include "UFRPCCursor.hpp"
#include "UFRDiagnostics.hpp"
#include "UFRCharacterSnowProbe.hpp"
#include "UFRCharacterSnowTexture.hpp"
#include "UFRStreamingProbe.hpp"
#include "UFRPCTextures.hpp"
#include "UFRUIObserver.hpp"
#include "UFRGamepadBridge.hpp"
#include "UFRPCSettings.hpp"
#include "UFRPCSceneFeatures.hpp"
#include "UFRActorLOD0Runtime.hpp"
#include "UFRFXSettings.hpp"
#include "UFRDiscordPresence.hpp"
#include "UFRDiscordProfile.hpp"

static UFRDiscordPresenceV1::Config ufr_discord_config(void)
{
    UFRDiscordPresenceV1::Config config;
    config.enabled = cfg_integer("UFR_DISCORD", 1, 0, 1) != 0;

    const char* roleName = cfg_value("UFR_DISCORD_ROLE_NAME");
    config.details = roleName && *roleName ? roleName : "Endministrator";

    const char* explicitState = cfg_value("UFR_DISCORD_STATE");
    if (explicitState && *explicitState) {
        config.state = explicitState;
    } else {
        const char* level = cfg_value("UFR_DISCORD_ROLE_LEVEL");
        const char* server = cfg_value("UFR_DISCORD_SERVER_NAME");
        config.state = UFRDiscordPresenceV1::ComposeState(level ? level : "", server ? server : "");
    }

    const char* labels[2] = {
        cfg_value("UFR_DISCORD_BUTTON1_LABEL"),
        cfg_value("UFR_DISCORD_BUTTON2_LABEL")
    };
    const char* urls[2] = {
        cfg_value("UFR_DISCORD_BUTTON1_URL"),
        cfg_value("UFR_DISCORD_BUTTON2_URL")
    };
    for (int i = 0; i < 2; ++i) {
        config.buttons[i].label = labels[i] ? labels[i] : "";
        config.buttons[i].url = urls[i] ? urls[i] : "";
    }
    return config;
}

static void ufr_discord_start(void)
{
    UFRDiscordPresenceV1::Config config = ufr_discord_config();
    if (!config.enabled) ULog("[DISCORD] disabled by UFR_DISCORD=0");
    UFRDiscordPresenceV1::Start(config, UFR_log);
}
static std::atomic<std::mutex*> g_bootMutex{nullptr};
static std::mutex& ufr_boot_mutex(void)
{
    // A late atexit fallback must never lock a destroyed global mutex.
    static std::mutex* const mutex = new std::mutex;
    g_bootMutex.store(mutex, std::memory_order_release);
    return *mutex;
}

#if UFR_DESKTOP_HAS_UI
class UFRBackgroundDisplayLink {
public:
    NSString* update(CADisplayLink* link, int fps, bool limitOnly = true)
    {
        CADisplayLink* owned = link_;
        if (owned && (owned != link || fps == 0)) {
            NSString* state = restore(owned);
            if (fps == 0 || link_) return state;
        }
        if (fps == 0) return @"idle";
        if (!link) return @"unavailable";

        const auto current = link.preferredFrameRateRange;
        const auto requested = CAFrameRateRangeMake(fps, fps, fps);
        const bool hasPrefFPS = [link respondsToSelector:@selector(preferredFramesPerSecond)] &&
                                [link respondsToSelector:@selector(setPreferredFramesPerSecond:)];
        const NSInteger currentPref = hasPrefFPS ? link.preferredFramesPerSecond : 0;
        if (link_ == link && !CAFrameRateRangeIsEqualToRange(current, applied_)) link_ = nil;
        if (limitOnly && current.maximum > 0 && current.maximum <= fps)
            return link_ == link ? @"requested" : @"already-limited";
        if (!limitOnly && CAFrameRateRangeIsEqualToRange(current, requested) && (!hasPrefFPS || currentPref == fps))
            return link_ == link ? @"requested" : @"already-matched";

        if (link_ != link) {
            original_ = current;
            originalPreferred_ = currentPref;
            hasOriginalPreferred_ = hasPrefFPS;
        }
        if (hasPrefFPS) link.preferredFramesPerSecond = fps;
        link.preferredFrameRateRange = requested;
        const auto after = link.preferredFrameRateRange;
        const NSInteger afterPref = hasPrefFPS ? link.preferredFramesPerSecond : 0;
        if (!CAFrameRateRangeIsEqualToRange(after, current) || (hasPrefFPS && afterPref != currentPref)) {
            applied_ = after;
            appliedPreferred_ = afterPref;
            link_ = link;
        }
        if (CAFrameRateRangeIsEqualToRange(after, requested)) return @"requested";
        if (link_ == link) {
            NSString* state = restore(link);
            if (link_) return state;
        }
        return @"request-rejected";
    }

private:
    NSString* restore(CADisplayLink* link)
    {
        if (!CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, applied_)) {
            link_ = nil;
            return @"released";
        }
        const bool hasPrefFPS = hasOriginalPreferred_ &&
                                [link respondsToSelector:@selector(preferredFramesPerSecond)] &&
                                [link respondsToSelector:@selector(setPreferredFramesPerSecond:)];
        if (hasPrefFPS) link.preferredFramesPerSecond = originalPreferred_;
        link.preferredFrameRateRange = original_;
        const auto after = link.preferredFrameRateRange;
        if (!CAFrameRateRangeIsEqualToRange(after, original_)) {
            applied_ = after;
            appliedPreferred_ = hasPrefFPS ? link.preferredFramesPerSecond : 0;
            return @"restore-rejected";
        }
        link_ = nil;
        return @"restored";
    }

    __weak CADisplayLink* link_ = nil;
    CAFrameRateRange original_ = {};
    CAFrameRateRange applied_ = {};
    NSInteger originalPreferred_ = 0;
    NSInteger appliedPreferred_ = 0;
    bool hasOriginalPreferred_ = false;
};

static UFRBackgroundDisplayLink g_ufr_background_display_link;

static CADisplayLink* ufr_unity_display_link(void)
{
    if (!UFRUIRecordV1::UIUnityBuild()) return nil;
    Class controller = NSClassFromString(@"UnityAppController");
    id delegate = UIApplication.sharedApplication.delegate;
    if (!controller || ![delegate isKindOfClass:controller]) return nil;
    Ivar field = class_getInstanceVariable(controller, "_displayLink");
    const char* type = field ? ivar_getTypeEncoding(field) : nullptr;
    if (!type || strcmp(type, "@\"CADisplayLink\"")) return nil;
    id link = object_getIvar(delegate, field);
    return [link isKindOfClass:CADisplayLink.class] ? link : nil;
}
#endif

static NSDictionary* g_ufr_background_display_link_status = nil;
static id g_ufr_background_activity = nil;
static std::atomic<uint64_t> g_ufr_background_pause_suppressed{0};
static NSArray<NSString*>* g_ufr_background_hooked_selectors = nil;
static int g_ufr_run_in_background_state = -1;
static std::atomic<bool> g_ufrQuitRequested{false};

static bool ufr_background_keep_alive_enabled(void)
{
    return !g_ufrQuitRequested.load(std::memory_order_acquire) &&
           !cfg_observe() && cfg_integer("UFR_BACKGROUND_KEEP_ALIVE", 1, 0, 1) != 0;
}

static void ufr_background_keep_alive_install(void)
{
    if (!ufr_background_keep_alive_enabled()) return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_ufr_background_activity = [[NSProcessInfo processInfo]
            beginActivityWithOptions:(NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical)
                              reason:@"UFR keep Unity game loop alive in background"];
#if UFR_DESKTOP_HAS_UI
        NSMutableArray<Class>* classes = [NSMutableArray array];
        auto addClass = ^(Class cls) {
            if (cls && ![classes containsObject:cls]) [classes addObject:cls];
        };
        addClass(NSClassFromString(@"UnityAppController"));
        addClass(NSClassFromString(@"OneChannelScene"));
        id appDelegate = UIApplication.sharedApplication.delegate;
        if (appDelegate) addClass([appDelegate class]);
        if (@available(macOS 10.15, iOS 13.0, macCatalyst 13.1, *)) {
            for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
                if (scene.delegate) addClass([scene.delegate class]);
            }
        }
        SEL selectors[] = {
            @selector(applicationWillResignActive:),
            @selector(applicationDidEnterBackground:),
            @selector(sceneWillResignActive:),
            @selector(sceneDidEnterBackground:)
        };
        NSMutableArray<NSString*>* hooked = [NSMutableArray array];
        for (Class cls in classes) {
            for (SEL sel : selectors) {
                Method method = class_getInstanceMethod(cls, sel);
                if (!method) continue;
                // Only swizzle methods defined directly on this class so we
                // never mutate a superclass twice or touch UIKit internals.
                Class superCls = class_getSuperclass(cls);
                if (superCls && class_getInstanceMethod(superCls, sel) == method) continue;
                IMP original = method_getImplementation(method);
                NSString* label = [NSString stringWithFormat:@"%@.%@", NSStringFromClass(cls), NSStringFromSelector(sel)];
                IMP replacement = imp_implementationWithBlock(^(id selfObj, id arg) {
                    if (!ufr_background_keep_alive_enabled()) {
                        ((void(*)(id, SEL, id))original)(selfObj, sel, arg);
                        return;
                    }
                    uint64_t count = g_ufr_background_pause_suppressed.fetch_add(1, std::memory_order_relaxed) + 1;
                    if (count <= 4 || (count & (count - 1)) == 0)
                        ULog("[BG-KEEPALIVE] suppressed %s count=%llu", label.UTF8String, (unsigned long long)count);
                });
                method_setImplementation(method, replacement);
                [hooked addObject:label];
            }
        }
        g_ufr_background_hooked_selectors = [hooked copy];
        ULog("[BG-KEEPALIVE] installed appNapDisabled=%d hooked=%lu (%s)",
             g_ufr_background_activity != nil ? 1 : 0,
             (unsigned long)hooked.count,
             [hooked componentsJoinedByString:@","].UTF8String ?: "");
#else
        ULog("[BG-KEEPALIVE] installed appNapDisabled=%d (non-UIKit)", g_ufr_background_activity != nil ? 1 : 0);
#endif
    });
}

static void ufr_background_keep_alive_tick(void)
{
    if (!ufr_background_keep_alive_enabled()) return;
    ufr_background_keep_alive_install();
    Il2CppClass* appCls = get_class("UnityEngine.CoreModule", "UnityEngine", "Application");
    if (appCls && f_method_from_name && f_runtime_invoke && f_object_unbox) {
        static const MethodInfo* getRunInBg = f_method_from_name(appCls, "get_runInBackground", 0);
        static const MethodInfo* setRunInBg = f_method_from_name(appCls, "set_runInBackground", 1);
        auto readRunInBg = ^int() {
            if (!getRunInBg) return -1;
            Il2CppObject* exc = nullptr;
            Il2CppObject* res = f_runtime_invoke(getRunInBg, nullptr, nullptr, &exc);
            void* unboxed = (!exc && res) ? f_object_unbox(res) : nullptr;
            return unboxed ? (*(const bool*)unboxed ? 1 : 0) : -1;
        };
        int cur = readRunInBg();
        if (cur != 1 && setRunInBg) {
            bool want = true;
            void* args[1] = {&want};
            Il2CppObject* exc = nullptr;
            f_runtime_invoke(setRunInBg, nullptr, args, &exc);
            cur = readRunInBg();
            if (cur == 1) ULog("[BG-KEEPALIVE] Application.runInBackground set to true");
        }
        g_ufr_run_in_background_state = cur;
    }
#if UFR_DESKTOP_HAS_UI
    if (CADisplayLink* link = ufr_unity_display_link()) {
        if (link.paused) {
            link.paused = NO;
            ULog("[BG-KEEPALIVE] unpaused Unity CADisplayLink");
        }
    }
#endif
}

static void ufr_update_background_display_link(int backgroundFps, int foregroundFps = 0, bool forceForegroundTarget = false)
{
#if UFR_DESKTOP_HAS_UI
    NSDictionary* write = g_ufr_background_fps_write;
    id after = write[@"after"];
    const bool bgFallback = backgroundFps > 0 && [write[@"requested"] isEqual:@(backgroundFps)] &&
        [after isKindOfClass:NSNumber.class] && [after intValue] > backgroundFps &&
        g_ufr_target_frame_rate.load(std::memory_order_relaxed) > backgroundFps;
    // Lift the iOS 60 Hz CADisplayLink cap when an explicit foreground target
    // (such as 120 FPS) or active FrameGen output cadence (such as 60/80/120 Hz)
    // is requested, matching BetterMacField background_perf.inc.
    const bool fgOverride = !bgFallback && foregroundFps > 0 && (forceForegroundTarget || foregroundFps != 60);
    const int desiredLinkFps = UFRFramePacing::DisplayLinkTargetFPS(
        foregroundFps, bgFallback ? backgroundFps : 0, fgOverride);
    // Restoring uses the limiter's owned link, even after Unity has started teardown.
    CADisplayLink* link = desiredLinkFps > 0 ? ufr_unity_display_link() : nil;
    NSString* state = g_ufr_background_display_link.update(link, desiredLinkFps, bgFallback);
    if (link && desiredLinkFps > 0) {
        const auto range = link.preferredFrameRateRange;
        const NSInteger prefFps = [link respondsToSelector:@selector(preferredFramesPerSecond)]
            ? link.preferredFramesPerSecond : 0;
        g_ufr_background_display_link_status = @{
            @"state": state,
            @"mode": bgFallback ? @"background" : @"foreground",
            @"requested": @(desiredLinkFps),
            @"preferredFramesPerSecond": @(prefFps),
            @"preferredRange": @[@(range.minimum), @(range.maximum), @(range.preferred)]
        };
    } else {
        g_ufr_background_display_link_status = [state isEqualToString:@"idle"] ? nil : @{@"state": state};
    }
#else
    (void)backgroundFps;
    (void)foregroundFps;
    (void)forceForegroundTarget;
#endif
}

static void ufr_log_lifecycle(const char* event)
{
    // The regular plugin logger stops at g_ufrTerminating.
    os_log(OS_LOG_DEFAULT, "[UFR][lifecycle] %{public}s", event);
}

#if UFR_DESKTOP_HAS_UI
static void ufr_install_appkit_quit_hook(void)
{
    SEL selector = sel_registerName("terminate:");
    Method method = class_getInstanceMethod(NSClassFromString(@"NSApplication"), selector);
    if (!method) return; // AppKit can still be loading during the dylib constructor.
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        using Terminate = void (*)(id, SEL, id);
        auto original = reinterpret_cast<Terminate>(method_getImplementation(method));
        IMP hook = imp_implementationWithBlock(^(id app, id sender) {
            const bool outerRequest = !ufr_runtime_stopping() &&
                !g_ufrQuitRequested.exchange(true, std::memory_order_acq_rel);
            if (outerRequest) ufr_log_lifecycle("quit-requested background-keep-alive-paused");
            @try {
                // AppKit owns the decision and keeps this call active while its
                // nested event loop waits for the delegate's termination reply.
                original(app, selector, sender);
            } @finally {
                if (outerRequest) {
                    g_ufrQuitRequested.store(false, std::memory_order_release);
                    if (!ufr_runtime_stopping())
                        ufr_log_lifecycle("quit-returned background-keep-alive-resumed");
                }
            }
        });
        method_setImplementation(method, hook);
    });
}
#endif

static constexpr int kUFRDefaultExitWatchdogMs = 3500;
static std::atomic<bool> g_ufrExitWatchdogArmed{false};
static std::atomic<int> g_ufrExitWatchdogConfigMs{kUFRDefaultExitWatchdogMs};

static int ufr_clamp_exit_watchdog_ms(long value)
{
    if (value <= 0) return 0;
    if (value < 100) return 100;
    if (value > 60000) return 60000;
    return static_cast<int>(value);
}

static int ufr_exit_watchdog_timeout_ms(void)
{
    // Read env directly without Foundation so atexit() and post-termination
    // paths never touch Objective-C after g_ufrTerminating is set.
    if (const char* env = getenv("UFR_EXIT_WATCHDOG_MS")) {
        if (*env) {
            char* end = nullptr;
            errno = 0;
            const long parsed = strtol(env, &end, 10);
            if (errno == 0 && end && *end == '\0')
                return ufr_clamp_exit_watchdog_ms(parsed);
        }
    }
    return g_ufrExitWatchdogConfigMs.load(std::memory_order_acquire);
}

static void* ufr_exit_watchdog_main(void* arg)
{
    pthread_setname_np("com.ufr.exit-watchdog");
    const uintptr_t timeoutMs = reinterpret_cast<uintptr_t>(arg);
    struct timespec req;
    req.tv_sec = static_cast<time_t>(timeoutMs / 1000);
    req.tv_nsec = static_cast<long>((timeoutMs % 1000) * 1000000L);
    struct timespec rem = {0, 0};
    // Use nanosleep rather than usleep so PlayTools's pt_usleep interpose is bypassed.
    while (nanosleep(&req, &rem) == -1 && errno == EINTR) {
        req = rem;
    }
    // Committed termination did not complete in time (for example, post-teardown
    // Unity UAF trapped in anort's unaligned signal handler or static destructor
    // deadlock under UIKitMacHelper's exit() watchdog). Terminate immediately.
    _exit(0);
    return nullptr;
}

static void ufr_arm_exit_watchdog(void)
{
    const int timeoutMs = ufr_exit_watchdog_timeout_ms();
    if (timeoutMs <= 0) return;
    if (g_ufrExitWatchdogArmed.exchange(true, std::memory_order_acq_rel)) return;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        g_ufrExitWatchdogArmed.store(false, std::memory_order_release);
        return;
    }
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread{};
    const int rc = pthread_create(&thread, &attr, ufr_exit_watchdog_main,
                                  reinterpret_cast<void*>(static_cast<uintptr_t>(timeoutMs)));
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        g_ufrExitWatchdogArmed.store(false, std::memory_order_release);
        ufr_log_lifecycle("exit-watchdog spawn-failed");
        return;
    }
    ufr_log_lifecycle("exit-watchdog armed");
}

static void ufr_runtime_stop_new_work(void)
{
    // Both notifications can close admission. The AppKit handler returns
    // without waiting for work that UIKit must still be able to finish.
    if (g_ufrTerminating.exchange(true, std::memory_order_acq_rel)) return;
    ufr_log_lifecycle("stop-new-work");
    ufr_arm_exit_watchdog();
}

static void ufr_runtime_finish_shutdown(bool allowFrameworkCleanup)
{
    static std::atomic<bool> started{false};
    if (started.exchange(true, std::memory_order_acq_rel)) return;
    ufr_log_lifecycle(allowFrameworkCleanup ? "framework-cleanup begin" : "atexit-worker-cleanup begin");
    UFRDiscordPresenceV1::Stop(allowFrameworkCleanup);
    UFRShaderTimingV1::Stop();
    if (g_ufr_background_activity) {
        [[NSProcessInfo processInfo] endActivity:g_ufr_background_activity];
        g_ufr_background_activity = nil;
    }
    if (g_periodicTimer) dispatch_source_cancel(g_periodicTimer);
    if (g_diagnosticsTimer) dispatch_source_cancel(g_diagnosticsTimer);
    // Drain any running diagnostics handler and stop owned capture on its queue.
    if (dispatch_queue_t queue = ufr_existing_diagnostics_queue()) {
        auto drain = ^{
            if (allowFrameworkCleanup && g_captureOwned) {
                [[MTLCaptureManager sharedCaptureManager] stopCapture];
                g_captureOwned = false;
            }
        };
        if (dispatch_get_specific(&g_diagnosticsQueueKey)) drain();
        else dispatch_sync(queue, drain);
    }
    // The startup worker never dispatches synchronously to main. Drain it
    // before managed runtime teardown, without invoking recovery setters.
    if (auto* mutex = g_bootMutex.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> drain(*mutex);
    }
    ufr_feedback_shutdown();
    if (!allowFrameworkCleanup) {
        ufr_log_lifecycle("atexit-worker-cleanup complete");
        return;
    }
    if ([NSThread isMainThread]) {
        ufr_pc_cursor_stop();
        ufr_update_background_display_link(0);
    }
#if defined(UFR_GAME_FG_BRIDGE_API)
    UFRGameFrameBridgeV1::Stop();
#endif
    UFRUIRecordV1::ufr_ui_stop();
    UFRUIAlphaV1::Stop();
    UFRUIObserverV1::Stop();
    ufr_log_lifecycle("framework-cleanup complete");
}
static void ufr_runtime_stop_at_exit(void)
{
    // Framework finalizers may already have run. Only finish stopping workers.
    ufr_runtime_stop_new_work();
    ufr_runtime_finish_shutdown(false);
}
static void ufr_runtime_install_lifecycle(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_ufrExitWatchdogConfigMs.store(
            ufr_clamp_exit_watchdog_ms(cfg_integer("UFR_EXIT_WATCHDOG_MS", kUFRDefaultExitWatchdogMs, 0, 60000)),
            std::memory_order_release);
#if defined(UFR_DESKTOP_UIKIT) && UFR_DESKTOP_UIKIT
        ufr_install_appkit_quit_hook();
        // Set up the cursor once UIKit owns its AppKit host, before Unity's boot.
        [[NSNotificationCenter defaultCenter] addObserverForName:UIApplicationDidFinishLaunchingNotification
            object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) {
                ufr_install_appkit_quit_hook();
                ufr_pc_macos_display_mode_tick();
                ufr_pc_cursor_tick();
            }];
        [[NSNotificationCenter defaultCenter] addObserverForName:UIWindowDidBecomeKeyNotification
            object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification*) {
                ufr_pc_macos_display_mode_tick();
            }];
#endif
        // AppKit can notify while Unity still owns presentation resources.
        // UIKit owns framework cleanup even when AppKit has stopped new work.
        auto* notifications = [NSNotificationCenter defaultCenter];
        [notifications addObserverForName:@"NSApplicationWillTerminateNotification"
            object:nil queue:nil usingBlock:^(NSNotification*) {
                ufr_log_lifecycle("notification AppKit will-terminate");
                ufr_runtime_stop_new_work();
            }];
        [notifications addObserverForName:@"UIApplicationWillTerminateNotification"
            object:nil queue:nil usingBlock:^(NSNotification*) {
                ufr_log_lifecycle("notification UIKit will-terminate");
                ufr_runtime_stop_new_work();
                ufr_runtime_finish_shutdown(true);
            }];
        atexit(ufr_runtime_stop_at_exit);
    });
}

static void ufr_frame_status_write(void)
{
    NSDictionary* status = @{
        @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"characterSnowTexture": UFRCharacterSnowTexture::Status(),
        @"characterSnowShader": UFRCharacterSnowShadow::Status(),
        @"targetFrameRateRequested": @(cfg_fps()),
        @"foregroundTargetFrameRate": @(cfg_integer("UFR_FPS", 120, 1, 240)),
        @"backgroundFrameRateLimit": @(g_ufrBackgroundFPS.load(std::memory_order_relaxed)),
        @"backgroundFrameRateWrite": g_ufr_background_fps_write ?: (id)NSNull.null,
        @"backgroundDisplayLink": g_ufr_background_display_link_status ?: (id)NSNull.null,
        @"backgroundKeepAlive": @{
            @"enabled": @(ufr_background_keep_alive_enabled()),
            @"appNapDisabled": @(g_ufr_background_activity != nil),
            @"runInBackground": @(g_ufr_run_in_background_state),
            @"hookedSelectors": g_ufr_background_hooked_selectors ?: @[],
            @"suppressedPauseCalls": @(g_ufr_background_pause_suppressed.load(std::memory_order_relaxed)),
#if UFR_DESKTOP_HAS_UI
            @"displayLinkPaused": ufr_unity_display_link() ? @(ufr_unity_display_link().paused) : (id)NSNull.null
#else
            @"displayLinkPaused": (id)NSNull.null
#endif
        },
        @"unityFocus": @(g_ufrUnityFocus.load(std::memory_order_relaxed)),
        @"targetFrameRateCurrent": @(g_ufr_target_frame_rate.load(std::memory_order_relaxed)),
        @"targetFrameRateGetterReads": @(g_ufr_target_frame_rate_reads.load(std::memory_order_relaxed)),
        @"targetFrameRateSetterWrites": @(g_ufr_target_frame_rate_writes.load(std::memory_order_relaxed)),
        @"vSyncRequested": @(cfg_vsync()),
        @"vSyncCurrent": @(g_ufr_vsync_count.load(std::memory_order_relaxed)),
        @"vSyncGetterReads": @(g_ufr_vsync_reads.load(std::memory_order_relaxed)),
        @"vSyncSetterWrites": @(g_ufr_vsync_writes.load(std::memory_order_relaxed)),
        @"displayPresentation": ufr_drawable_presentation_status(),
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (data) [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-frame.status.json"]
                       options:NSDataWritingAtomic error:nullptr];
}

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------
static void ufr_update_background_pacing(void)
{
    int configuredFPS = cfg_observe() ? 0 : cfg_integer("UFR_BACKGROUND_FPS", 0, 0, 240);
    const int runtimeBG = g_ufrPCRuntimeBackgroundLimit.load(std::memory_order_acquire);
    if (!cfg_observe() && runtimeBG >= 0) configuredFPS = runtimeBG ? 15 : 0;
    if (!configuredFPS) {
        g_ufrBackgroundFPS.store(0, std::memory_order_release);
        g_ufr_background_fps_write = nil;
        g_ufrUnityFocus.store(-1, std::memory_order_relaxed);
        return;
    }
    static const MethodInfo* focusedGetter = ufr_gamepad_method(
        get_class("UnityEngine.CoreModule", "UnityEngine", "Application"), "get_isFocused", 2, {}, true);
    Il2CppObject* boxed = focusedGetter ? ufr_gamepad_invoke(focusedGetter, nullptr) : nullptr;
    const auto* focused = boxed && f_object_unbox ? static_cast<const bool*>(f_object_unbox(boxed)) : nullptr;
    g_ufrUnityFocus.store(focused ? int(*focused) : -1, std::memory_order_relaxed);
    const bool active = focused ? *focused : ufr_application_active();
    g_ufrBackgroundFPS.store(active ? 0 : configuredFPS, std::memory_order_release);
    if (active) g_ufr_background_fps_write = nil;
}

static void apply_all(void)
{
    if (ufr_runtime_stopping()) return;
    ufr_pc_settings_load_if_needed();
    ufr_pc_macos_display_mode_tick();
    ufr_background_keep_alive_tick();
    ufr_update_background_pacing();
    ufr_fg_settings_load_choice();
    { UFRFeatureScope scope("metalfx.tick"); ufr_metalfx_tick(); }
#ifndef UFR_CPP_SPATIAL_TEST_API
    { UFRFeatureScope scope("cpp.ui.poll"); UFRUIRecordV1::UIPoll(&g_ufr_cpp_spatial_frame_key); }
    { UFRFeatureScope scope("cpp.ui.alpha.poll"); UFRUIAlphaV1::Poll(&g_ufr_cpp_spatial_frame_key); }
    { UFRFeatureScope scope("cpp.frame.bridge.poll"); UFRGameFrameBridgeV1::Poll(&g_ufr_cpp_spatial_frame_key); }
#endif
    if (!cfg_observe()) {
        UFRFeatureScope scope("fps.vsync");
        static UFRIntegerSetting fps, vsync;
        static int prevTargetFPS = -1;
        const bool backgroundLimit = g_ufrBackgroundFPS.load(std::memory_order_relaxed) > 0;
        const int fgProdLimit = g_ufrFGProducerLimit.load(std::memory_order_acquire);
        const int targetFPS = cfg_fps();
        int screenMaxHz = 60;
#if UFR_DESKTOP_HAS_UI
        {
            UIScreen* screen = nil;
            for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
                if ([scene isKindOfClass:UIWindowScene.class]) {
                    UIWindowScene* ws = (UIWindowScene*)scene;
                    if (ws.screen) { screen = ws.screen; break; }
                }
            }
            if (!screen) screen = UIScreen.mainScreen;
            if (screen && screen.maximumFramesPerSecond > 0)
                screenMaxHz = std::clamp((int)screen.maximumFramesPerSecond, 30, 240);
        }
#endif
        const bool directPaced = cfg_paced_fps_limiter() && !backgroundLimit && fgProdLimit == 0 &&
                                 targetFPS > 0 && targetFPS < screenMaxHz;
        g_ufrDirectScreenMaxHz.store(screenMaxHz, std::memory_order_release);
        g_ufrDirectPacedTargetFPS.store(directPaced ? targetFPS : 0, std::memory_order_release);
        const int unityTargetFPS = directPaced ? screenMaxHz : targetFPS;
        if (unityTargetFPS > 0) {
            enforce_int_setting(fps, "Application", "set_targetFrameRate", "get_targetFrameRate", unityTargetFPS,
                                &g_ufr_target_frame_rate, &g_ufr_target_frame_rate_reads, &g_ufr_target_frame_rate_writes,
                                backgroundLimit ? &g_ufr_background_fps_write : nullptr);
        } else if (prevTargetFPS > 0) {
            enforce_int_setting(fps, "Application", "set_targetFrameRate", "get_targetFrameRate", -1,
                                &g_ufr_target_frame_rate, &g_ufr_target_frame_rate_reads, &g_ufr_target_frame_rate_writes,
                                nullptr);
        }
        prevTargetFPS = unityTargetFPS;
        enforce_int_setting(vsync, "QualitySettings", "set_vSyncCount", "get_vSyncCount", cfg_vsync(),
                            &g_ufr_vsync_count, &g_ufr_vsync_reads, &g_ufr_vsync_writes);
        const bool fgSyncLink = cfg_fg_sync_displaylink() && fgProdLimit > 0;
        const int displayLinkForegroundFps = directPaced
            ? screenMaxHz
            : UFRFramePacing::ForegroundDisplayLinkFPS(cfg_foreground_fps(), fgProdLimit, fgSyncLink);
        ufr_update_background_display_link(backgroundLimit ? targetFPS : 0, displayLinkForegroundFps, fgSyncLink || directPaced);
        if (UFRPipelineTimeline::Enabled()) {
            int linkPrefFps = 0;
            double lMin = 0, lMax = 0, lPref = 0;
#if UFR_DESKTOP_HAS_UI
            if (CADisplayLink* link = ufr_unity_display_link()) {
                const auto r = link.preferredFrameRateRange;
                lMin = r.minimum; lMax = r.maximum; lPref = r.preferred;
                if ([link respondsToSelector:@selector(preferredFramesPerSecond)])
                    linkPrefFps = (int)link.preferredFramesPerSecond;
            }
#endif
            UFRPipelineTimeline::UpdateLimiterState(
                g_ufr_target_frame_rate.load(std::memory_order_relaxed),
                g_ufr_vsync_count.load(std::memory_order_relaxed),
                fgProdLimit,
                UFRFrameGenControllerV1::RuntimeConfig::maxInFlight(),
                UFRFrameGenControllerV1::RuntimeConfig::pacerLeadPeriods(),
                linkPrefFps, lMin, lMax, lPref);
        }
    }
    UFRPipelineTimeline::TickFlush(2.0);
    { UFRFeatureScope scope("quality.tick"); ufr_quality_tick(); }
    {
        UFRFeatureScope scope("precision.tick");
        ufr_precision_tick(g_ufrPCMacFSPendingWindow && since_start() < g_ufrPCMacFSPendingUntil);
    }
    { UFRFeatureScope scope("scene.lod.tick"); ufr_scene_lod_tick(); }
    { UFRFeatureScope scope("pc.settings.tick"); ufr_pc_settings_tick(); }
    { UFRFeatureScope scope("pc.scene.features.tick"); ufr_pc_scene_features_tick(); }
    UFRActorLOD0::Tick(cfg_observe() ? UFRActorLOD0::Mode::Off :
                       static_cast<UFRActorLOD0::Mode>(g_ufrPCSettings.actorLOD0));
    { UFRFeatureScope scope("fx.settings.tick"); ufr_fx_settings_tick(); }
    { UFRFeatureScope scope("water.tick"); ufr_water_guard_initialize(); }
    { UFRFeatureScope scope("lighting.tick"); ufr_lighting_tick(); }
    // The real tile readback must precede its paired distance expansion.
    { UFRFeatureScope scope("distance.tick"); ufr_distance_tick(); }
    UFRCharacterSnowTexture::Tick();
    UFRCharacterSnowProbe::Tick();
    { UFRFeatureScope scope("desktop.tick"); ufr_desktop_tick(); }
    ufr_pc_cursor_tick();
    { UFRFeatureScope scope("texture.tick"); ufr_texture_tick(); }
    { UFRFeatureScope scope("streaming.probe.tick"); ufr_streaming_probe_tick(); }
    { UFRFeatureScope scope("pc.texture.tick"); ufr_pc_texture_tick(); }
    { UFRFeatureScope scope("ui.observer.tick"); ufr_ui_observer_tick(); }
    { UFRFeatureScope scope("frame.status"); ufr_frame_status_write(); }
    if (cfg_integer("UFR_DISCORD", 1, 0, 1) && !cfg_observe() &&
        cfg_integer("UFR_DISCORD_AUTO_PROFILE", 1, 0, 1))
        UFRDiscordProfileV1::Tick();
    if (cfg_hid()) {
        { UFRFeatureScope scope("dualsense.update"); ufr_gamepad_update_settings(); }
        { UFRFeatureScope scope("dualsense.inspect"); ufr_gamepad_inspect(); }
        { UFRFeatureScope scope("dualsense.lua"); ufr_gamepad_inspect_lua(); }
        { UFRFeatureScope scope("dualsense.feedback"); ufr_gamepad_feedback_trace(); }
    }
}

static void start_periodic(void)
{
    if (ufr_runtime_stopping() || g_periodicTimer) return;
    const bool probeOnly = cfg_observe() && !cfg_texture() && !cfg_ui();
    if (probeOnly && !UFRCharacterSnowProbe::Enabled()) return;
    dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    g_periodicTimer = timer;
    dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, 100 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(timer, ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool {
            if (probeOnly) {
                UFRCharacterSnowProbe::Tick();
                ufr_frame_status_write();
            }
            else apply_all();
        }
    });
    dispatch_resume(timer);
}

static void boot(void)
{
    if (ufr_runtime_stopping()) return;
    std::lock_guard<std::mutex> worker(ufr_boot_mutex());
    if (ufr_runtime_stopping()) return;
    Il2CppDomain* domain = nullptr;
    for (int i = 0; i < 2400; ++i) {
        if (ufr_runtime_stopping()) return;
        if (resolve_il2cpp() && (domain = f_domain_get())) break;
        usleep(25000);
    }
    if (!domain || !f_thread_attach || !f_thread_detach) {
        ULog("il2cpp not ready or native-thread attachment API unavailable; Unity hooks skipped");
        return;
    }
    void* thread = f_thread_current ? f_thread_current() : nullptr;
    bool attachedHere = thread == nullptr;
    if (attachedHere) thread = f_thread_attach(domain);
    if (!thread) { ULog("il2cpp_thread_attach failed; Unity hooks skipped"); return; }
    ULog("il2cpp ready t=%.3fs; native worker attached", since_start());
    if (cfg_rt()) {
        bool installed = false;
        for (int i = 0; i < 400 && !installed; ++i) {
            if (ufr_runtime_stopping()) break;
            installed = install_rt_hook();
            if (!installed) usleep(25000);
        }
        if (!installed) ULog("[RT] RayTracingQuality not found after 10s; Metal probes remain active");
    }
    if (!ufr_runtime_stopping() && cfg_hid()) ufr_install_gamepad_bridge();
    if (attachedHere) f_thread_detach(thread);
    dispatch_async(dispatch_get_main_queue(), ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool {
            UFRProbeScope internal;
            Il2CppClass* application = get_class("UnityEngine.CoreModule", "UnityEngine", "Application");
            if (application) {
                dev_dump_str(application, "get_unityVersion", "Unity version");
                dev_dump_str(application, "get_version", "Application version");
            }
            if (cfg_dev()) probe_device_info();
            ufr_quality_initialize();
            ufr_precision_initialize();
            ufr_water_guard_initialize();
            ufr_desktop_initialize();
            ufr_texture_initialize();
            ufr_terrain_vt_initialize();
            ufr_streaming_probe_initialize();
            ufr_lighting_initialize();
            apply_all();
            start_periodic();
            ufr_gpu_hud_start();
            if (cfg_rt_trace() || cfg_rt_native_cap()) ufr_snapshot_engine_flags("Unity-ready");
            ULog("main-thread initialization complete t=%.3fs observeOnly=%d", since_start(), cfg_observe());
        }
    });
}

static void await_unity_main_ready(unsigned attempts)
{
    if (ufr_runtime_stopping()) return;
    // This client’s domain_get lazily creates the AppDomain and can crash before initialization.
    // Read corlib first, wait for the main thread to register, then access domain/attach.
    if (resolve_il2cpp() && f_get_corlib && f_get_corlib() &&
        f_thread_current && f_thread_current() && f_domain_get()) {
        ULog("il2cpp main thread registered t=%.3fs; corlib ready; native worker may attach", since_start());
        dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { boot(); }
        });
        return;
    }
    if (attempts >= 2400) {
        ULog("il2cpp main thread not registered after 60s; Unity hooks skipped; Metal probes remain active");
        return;
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool { await_unity_main_ready(attempts + 1); }
    });
}

#ifndef UFR_TESTING
__attribute__((constructor))
static void ufr_init(void)
{
    @autoreleasepool {
        UFRUIRecordV1::uiPipelineMetadata=+[](id pipeline)->NSDictionary* {
            // Only cached CPU factory provenance is read here. The exporter
            // queues retained immutable source bytes, never GPU object queries.
            ufr_cpp_shader_pipeline_export(pipeline);
            return objc_getAssociatedObject(pipeline,&g_ufr_cpp_color_pipeline_identity_key);
        };
        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        ufr_runtime_install_lifecycle();
        if (cfg_capture()) {
            setenv("MTL_CAPTURE_ENABLED", "1", 1);
            ULog("[CAPTURE] MTL_CAPTURE_ENABLED=1 set at startup");
        }
        const int rtAuditMode = cfg_integer("UFR_RT_AUDIT", 0, 0, 2);
        if (rtAuditMode > 0) {
            const uint32_t rtAuditStride = static_cast<uint32_t>(cfg_integer("UFR_RT_AUDIT_STRIDE", 0, 0, 64));
            UFRRTAudit::Configure(rtAuditMode, since_start(), rtAuditStride);
            ULog("[RT-AUDIT] enabled mode=%s stride=%u (BLAS/TLAS + direct/indirect AS + stage-boundary GPU pass timestamps -> tmp/ufr-rt-audit.status.json)",
                 rtAuditMode == 2 ? "detailed" : "lightweight",
                 rtAuditStride ? rtAuditStride : (rtAuditMode == 2 ? 1u : 4u));
        }
        const int tlasRefitMode = cfg_integer("UFR_RT_TLAS_REFIT", 0, 0, 2);
        const int tlasRebuildInterval = cfg_integer("UFR_RT_TLAS_REFIT_REBUILD_INTERVAL", 30, 1, 300);
        const bool volFogTGOpt = cfg_integer("UFR_VOLFOG_TG_OPT", 1, 0, 1) != 0;
        const bool useResourcesDedup = cfg_integer("UFR_RT_USERESOURCES_DEDUP", 0, 0, 1) != 0;
        const bool tlasDiag = cfg_integer("UFR_RT_TLAS_DIAG", 0, 0, 1) != 0;
        UFRNativeRenderOpt::Configure(tlasRefitMode, tlasRebuildInterval, volFogTGOpt, useResourcesDedup, tlasDiag);
        if (UFRNativeRenderOpt::AnyEnabled()) {
            ULog("[NATIVE-OPT] configured tlasRefitMode=%d rebuildInterval=%d volFogTGOpt=%d useResourcesDedup=%d tlasDiag=%d (-> tmp/ufr-native-render-opt.status.json)",
                 tlasRefitMode, tlasRebuildInterval, volFogTGOpt ? 1 : 0, useResourcesDedup ? 1 : 0, tlasDiag ? 1 : 0);
        }
        if (cfg_metalfx_exposure_tool()) {
            setenv("MTLFX_EXPOSURE_TOOL_ENABLED", "1", 1);
            ULog("[MTLFX] MTLFX_EXPOSURE_TOOL_ENABLED=1 set at startup (exposure calibration grid)");
        }
        if (cfg_cpp_temporal_topology_probe()) {
            UFRCPPTemporalTopologyProbe::Configure(true);
            ULog("[CPP-TEMPORAL-P1] C++ OnePassDeferred topology probe armed (3 real 3D CBs -> tmp/ufr-cpp-temporal-phase1.json)");
        }
        if (cfg_cpp_temporal_graft()) {
            const bool linkScaler = cfg_integer("UFR_CPP_TEMPORAL_FG_LINK_SCALER", 1, 0, 1) != 0;
            const bool zeroCopyFG = cfg_integer("UFR_CPP_TEMPORAL_FG_ZERO_COPY", 1, 0, 1) != 0;
            const bool elideTaauStore = cfg_integer("UFR_CPP_TEMPORAL_ELIDE_TAAU_STORE", 1, 0, 1) != 0;
            UFRCPPTemporalGraft::Configure(true, cfg_metalfx_motion_sign(), cfg_metalfx_motion_scale(),
                                           cfg_metalfx_jitter_sign(), cfg_metalfx_sharpen_override(),
                                           cfg_metalfx_saturation(), linkScaler, zeroCopyFG, elideTaauStore);
#ifndef UFR_CPP_SPATIAL_TEST_API
            UFRCPPTemporalGraft::SetFGShimKey(&g_ufr_cpp_spatial_frame_key);
#endif
            ULog("[CPP-TEMPORAL-GRAFT] experimental C++ OnePassDeferred Temporal Graft enabled (active when MetalFX=Temporal linkScaler=%d zeroCopyFG=%d elideStore=%d)",
                 linkScaler ? 1 : 0, zeroCopyFG ? 1 : 0, elideTaauStore ? 1 : 0);
        }
        const bool pipelineTimeline = cfg_integer("UFR_PIPELINE_TIMELINE", 0, 0, 1) != 0;
        UFRPipelineTimeline::Configure(pipelineTimeline);
        if (pipelineTimeline) {
            ULog("[TIMELINE] UFR_PIPELINE_TIMELINE=1 enabled (-> tmp/ufr-pipeline-timeline.json)");
        }
        const bool fastHooks = cfg_mtl_fast_hooks();
        UFRCharacterSnowShadow::SetFastHooksEnabled(fastHooks);
        UFRCPPTemporalGraft::SetFastHooksEnabled(fastHooks);
        ULog("[MTL-PROD] mtlAudit=%d fastHooks=%d", cfg_mtl_audit() ? 1 : 0, fastHooks ? 1 : 0);
        ULog("constructor entered (pid=%d, delay=%.1fs)", (int)getpid(), cfg_delay());
        if (cfg_mtl() && cfg_mtl_audit()) install_platform_probe();
        if (ufr_metal_rt_support_requested()) install_metal_rt_support();
        ufr_rt_install_boot_arg_hook();
        ufr_log_baseline();
        start_diagnostics();
        ufr_discord_start();
        if (cfg_hid() && cfg_hid_audio() && cfg_hid_haptics_pcm() && cfg_rt_code())
            ufr_audio_install_pc_init_bank_early();
        if (cfg_hid()) ufr_hid_start();
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(cfg_delay() * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { await_unity_main_ready(0); }
        });
    }
}
#endif
