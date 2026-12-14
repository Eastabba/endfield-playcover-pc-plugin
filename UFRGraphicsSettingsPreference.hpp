// Unified PC-aligned graphics preference model and persistence helpers.
#pragma once
#import <Foundation/Foundation.h>
#import <CoreFoundation/CoreFoundation.h>
#include "UFRPCSettingsL10n.hpp"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

// Unified PC-aligned + Apple Metal graphics settings model.
// Deliberately excludes non-Apple PC vendor options (DLSS, DLSSG, FSR3, Reflex)
// and known Catalyst-crash options (SSR) unless separately gated by config.
// Persisted PC-aligned settings independent of transient managed UI objects.
struct UFRPCGraphicsSettings {
    std::optional<bool> fullscreen;         // absent in older files: follow the host window
    std::string targetResolution = "native"; // "native" | "1600p" | "2k" | "1k" | "panel" | "super120"
    std::string metalfxMode = "spatial";   // "off" | "spatial" | "temporal"
    int renderScalePercent = 75;           // 100 | 90 | 85 | 80 | 75 | 70 | 67 | 59 | 50
    bool frameGen = false;                 // Apple MetalFX Frame Interpolation (experimental)
    bool rayTracing = true;                // Native Metal Ray Tracing toggle (requires boot.config)
    int frameRate = 120;                   // 0 (game default) | 30 | 60 | 90 | 120
    bool backgroundLimit = true;           // 15 FPS when unfocused
    std::string sceneLOD = "pc-high";      // "restore" | "pc-medium" | "pc-high"
    int actorLOD0 = 0;                      // 0=off, 1=actors, 2=actors and monsters
    int pcSceneFeatures = 1;                // 0=off, 1=standard PC, 2=full PC with volumetric fog
    int shadowResolution = 2048;           // 0 (default) | 1024 | 2048 | 4096
    bool selfShadow = true;                // HGCharacterVolume.charSelfShadowQualityMode
    bool gtao = true;                      // GTAO ambient occlusion
    bool contactShadow = true;             // Contact shadows
    int vegetationDensity = 100;           // -1 (default) | 50 | 70 | 100
    std::string sharpen = "original";      // "original" | "no-taau" | "off"
    bool keyboardBindings = true;          // Native 48-item gameSetting_key_hint tab
    bool pcNativeSettings = true;          // Unlock PC video_resolution & video_rendering_scale_pc, hide DLSS/FSR/mobile scale
};

static constexpr int UFR_PC_PANEL_RESOLUTION_TIER = 4;
static constexpr int UFR_PC_SUPER120_RESOLUTION_TIER = 5;
static constexpr int UFR_PC_MAX_RESOLUTION_TIER = UFR_PC_SUPER120_RESOLUTION_TIER;

static inline int ufr_pc_target_resolution_tier(const std::string& v)
{
    if (v == "native") return 0;
    if (v == "1600p") return 1;
    if (v == "2k") return 2;
    if (v == "1k") return 3;
    if (v == "panel") return UFR_PC_PANEL_RESOLUTION_TIER;
    if (v == "super120") return UFR_PC_SUPER120_RESOLUTION_TIER;
    return -1;
}

static inline bool ufr_pc_valid_target_resolution(const std::string& v)
{
    return ufr_pc_target_resolution_tier(v) >= 0;
}

static inline bool ufr_pc_valid_metalfx_mode(const std::string& v)
{
    return v == "off" || v == "spatial" || v == "temporal";
}

static inline bool ufr_pc_valid_render_scale(int v)
{
    return v == 100 || v == 90 || v == 85 || v == 80 || v == 75 || v == 70 || v == 67 || v == 59 || v == 50;
}

static inline float ufr_pc_render_scale_ratio(int percent, bool nativeTAAU = false)
{
    if (nativeTAAU) return float(percent) / 100.0f;
    switch (percent) {
        case 100: return 1.0f;
        case 90:  return 0.90f;
        case 85:  return 0.85f;
        case 80:  return 0.80f;
        case 75:  return 0.75f;
        case 70:  return 0.70f;
        case 67:  return 2.0f / 3.0f;
        case 59:  return 1.0f / 1.7f;
        case 50:  return 0.5f;
        default:  return 0.75f;
    }
}

static inline bool ufr_pc_valid_frame_rate(int v)
{
    return v == 0 || v == 30 || v == 60 || v == 90 || v == 120;
}

static inline bool ufr_pc_valid_scene_lod(const std::string& v)
{
    return v == "restore" || v == "pc-medium" || v == "pc-high" || v == "pc-very-high";
}

static inline bool ufr_pc_valid_actor_lod0(int v)
{
    return v >= 0 && v <= 2;
}

static inline bool ufr_pc_valid_pc_scene_features(int v)
{
    return v >= 0 && v <= 2;
}

static inline NSString* ufr_pc_l10n_qualify(NSString* title, NSString* qualifier, UFRPCLanguage language)
{
    const bool wide = language == UFRPCLanguage::CN || language == UFRPCLanguage::TC ||
                      language == UFRPCLanguage::JP;
    return wide ? [NSString stringWithFormat:@"%@（%@）", title, qualifier]
                : [NSString stringWithFormat:@"%@ (%@)", title, qualifier];
}

static inline NSArray<NSString*>* ufr_pc_actor_lod0_labels(UFRPCLanguage language = UFRPCLanguage::CN)
{
    return @[ufr_pc_l10n_text(UFRPCText::Off, language),
             ufr_pc_l10n_text(UFRPCText::ActorsOnly, language),
             ufr_pc_l10n_text(UFRPCText::ActorsAndEnemies, language)];
}

static inline NSArray<NSString*>* ufr_pc_scene_features_labels(UFRPCLanguage language = UFRPCLanguage::CN)
{
    return @[ufr_pc_l10n_qualify(ufr_pc_l10n_text(UFRPCText::Off, language),
                                 ufr_pc_l10n_text(UFRPCText::MobileDefault, language), language),
             ufr_pc_l10n_text(UFRPCText::SceneStandard, language),
             ufr_pc_l10n_text(UFRPCText::SceneFull, language)];
}

static inline int ufr_pc_scene_lod_tier(const std::string& lod)
{
    if (lod == "restore") return 0;
    if (lod == "pc-medium") return 1;
    if (lod == "pc-high") return 2;
    if (lod == "pc-very-high") return 3;
    return -1;
}

static inline bool ufr_pc_valid_shadow_resolution(int v)
{
    return v == 0 || v == 1024 || v == 2048 || v == 4096;
}

static inline bool ufr_pc_valid_vegetation_density(int v)
{
    return v == -1 || v == 50 || v == 70 || v == 100;
}

static inline bool ufr_pc_valid_sharpen(const std::string& v)
{
    return v == "original" || v == "no-taau" || v == "off";
}

static inline bool ufr_pc_settings_valid_resolution(int32_t width, int32_t height)
{
    return width >= 640 && width <= 8192 && height >= 360 && height <= 4320 &&
           width * 10 >= height * 12 && width * 10 <= height * 35;
}

static inline void ufr_pc_scaled_dimensions(int32_t outputWidth, int32_t outputHeight,
                                            int renderScalePercent,
                                            int32_t& outInputWidth, int32_t& outInputHeight,
                                            bool nativeTAAU = false)
{
    if (!ufr_pc_settings_valid_resolution(outputWidth, outputHeight)) {
        outInputWidth = 0;
        outInputHeight = 0;
        return;
    }
    const float ratio = ufr_pc_render_scale_ratio(renderScalePercent, nativeTAAU);
    if (ratio >= 0.999f) {
        outInputWidth = outputWidth;
        outInputHeight = outputHeight;
        return;
    }
    int32_t w = static_cast<int32_t>(std::lround(double(outputWidth) * double(ratio))) & ~int32_t(1);
    int32_t h = static_cast<int32_t>(std::lround(double(outputHeight) * double(ratio))) & ~int32_t(1);
    outInputWidth = std::clamp(w, int32_t(64), outputWidth);
    outInputHeight = std::clamp(h, int32_t(64), outputHeight);
}

static inline bool ufr_pc_resolve_target_resolution_tier(int32_t nativeWidth, int32_t nativeHeight,
                                                         int tier,
                                                         int32_t& outWidth, int32_t& outHeight)
{
    outWidth = 0;
    outHeight = 0;
    if (!ufr_pc_settings_valid_resolution(nativeWidth, nativeHeight)) return false;
    const int32_t alignedNativeW = nativeWidth & ~int32_t(1);
    const int32_t alignedNativeH = nativeHeight & ~int32_t(1);
    int32_t maxHeight = 0;
    if (tier == 0) {
        outWidth = alignedNativeW;
        outHeight = alignedNativeH;
        return ufr_pc_settings_valid_resolution(outWidth, outHeight);
    }
    if (tier == UFR_PC_SUPER120_RESOLUTION_TIER) {
        double scale = 1.2;
        if (double(alignedNativeW) * scale > 7680.0)
            scale = std::min(scale, 7680.0 / double(alignedNativeW));
        if (double(alignedNativeH) * scale > 4320.0)
            scale = std::min(scale, 4320.0 / double(alignedNativeH));
        const int32_t w = static_cast<int32_t>(std::lround(double(alignedNativeW) * scale)) & ~int32_t(1);
        const int32_t h = static_cast<int32_t>(std::lround(double(alignedNativeH) * scale)) & ~int32_t(1);
        if (!ufr_pc_settings_valid_resolution(w, h)) return false;
        outWidth = w;
        outHeight = h;
        return true;
    }
    if (tier == 1) maxHeight = 1600;
    else if (tier == 2) maxHeight = 1440;
    else if (tier == 3) maxHeight = 1080;
    else return false;

    if (alignedNativeH <= maxHeight) {
        outWidth = alignedNativeW;
        outHeight = alignedNativeH;
        return ufr_pc_settings_valid_resolution(outWidth, outHeight);
    }
    const int32_t h = maxHeight;
    const int32_t w = std::clamp(
        static_cast<int32_t>(std::lround(double(alignedNativeW) * double(h) / double(alignedNativeH))) & ~int32_t(1),
        int32_t(640), alignedNativeW);
    if (!ufr_pc_settings_valid_resolution(w, h)) return false;
    outWidth = w;
    outHeight = h;
    return true;
}

static inline bool ufr_pc_resolve_target_resolution(int32_t nativeWidth, int32_t nativeHeight,
                                                    const std::string& tierName,
                                                    int32_t& outWidth, int32_t& outHeight)
{
    return ufr_pc_resolve_target_resolution_tier(
        nativeWidth, nativeHeight, ufr_pc_target_resolution_tier(tierName), outWidth, outHeight);
}

static inline std::string ufr_pc_cycle_target_resolution(const std::string& current)
{
    if (current == "native") return "1600p";
    if (current == "1600p") return "2k";
    if (current == "2k") return "1k";
    if (current == "1k") return "panel";
    if (current == "panel") return "super120";
    return "native";
}

static inline std::string ufr_pc_cycle_metalfx_mode(const std::string& current)
{
    if (current == "off") return "spatial";
    if (current == "spatial") return "temporal";
    return "off";
}

static inline int ufr_pc_cycle_render_scale(int current)
{
    switch (current) {
        case 100: return 90;
        case 90:  return 85;
        case 85:  return 80;
        case 80:  return 75;
        case 75:  return 70;
        case 70:  return 67;
        case 67:  return 59;
        case 59:  return 50;
        default:  return 100;
    }
}

static inline int ufr_pc_cycle_frame_rate(int current)
{
    switch (current) {
        case 0:   return 30;
        case 30:  return 60;
        case 60:  return 90;
        case 90:  return 120;
        default:  return 0;
    }
}

static inline std::string ufr_pc_cycle_scene_lod(const std::string& current)
{
    if (current == "restore") return "pc-medium";
    if (current == "pc-medium") return "pc-high";
    if (current == "pc-high") return "pc-very-high";
    return "restore";
}

static inline int ufr_pc_cycle_shadow_resolution(int current)
{
    switch (current) {
        case 0:    return 1024;
        case 1024: return 2048;
        case 2048: return 4096;
        default:   return 0;
    }
}

static inline int ufr_pc_cycle_vegetation_density(int current)
{
    switch (current) {
        case -1: return 50;
        case 50: return 70;
        case 70: return 100;
        default: return -1;
    }
}

static inline std::string ufr_pc_cycle_sharpen(const std::string& current)
{
    if (current == "original") return "no-taau";
    if (current == "no-taau") return "off";
    return "original";
}

static inline NSString* ufr_pc_l10n_fps(int fps, UFRPCLanguage language)
{
    return [NSString stringWithFormat:@"%d %@", fps, ufr_pc_l10n_text(UFRPCText::FPS, language)];
}

static inline NSString* ufr_pc_format_metalfx_label(const UFRPCGraphicsSettings& s,
                                                    int32_t screenWidth, int32_t screenHeight,
                                                    UFRPCLanguage language = UFRPCLanguage::CN)
{
    const bool taau = s.metalfxMode == "off";
    NSString* name = taau
        ? [NSString stringWithFormat:@"%@ TAAU", ufr_pc_l10n_text(UFRPCText::Native, language)]
        : ufr_pc_l10n_text(UFRPCText::SuperResolution, language);
    if (!taau) name = [name stringByAppendingString:s.metalfxMode == "temporal"
                                      ? @"  MetalFX Temporal" : @"  MetalFX Spatial"];
    if (!ufr_pc_settings_valid_resolution(screenWidth, screenHeight)) return name;
    if (taau && s.renderScalePercent == 100)
        return ufr_pc_l10n_qualify(name, [NSString stringWithFormat:@"%d×%d", screenWidth, screenHeight], language);
    int32_t inW = 0, inH = 0;
    ufr_pc_scaled_dimensions(screenWidth, screenHeight, s.renderScalePercent, inW, inH, taau);
    return [NSString stringWithFormat:@"%@  %d×%d → %d×%d", name, inW, inH, screenWidth, screenHeight];
}

static inline NSArray<NSString*>* ufr_pc_render_scale_names(bool nativeTAAU,
                                                            UFRPCLanguage language = UFRPCLanguage::CN)
{
    const auto text = [language](UFRPCText key) { return ufr_pc_l10n_text(key, language); };
    return @[[text(UFRPCText::Native) stringByAppendingString:@" 100%"],
             [text(UFRPCText::Extreme) stringByAppendingString:@" 90%"],
             [text(UFRPCText::Extreme) stringByAppendingString:@" 85%"],
             [text(UFRPCText::Ultra) stringByAppendingString:@" 80%"],
             [text(UFRPCText::Ultra) stringByAppendingString:@" 75%"],
             [text(UFRPCText::Quality) stringByAppendingString:@" 70%"],
             [text(UFRPCText::Quality) stringByAppendingString:nativeTAAU ? @" 67%" : @" 66.7%"],
             [text(UFRPCText::Balanced) stringByAppendingString:nativeTAAU ? @" 59%" : @" 58.8%"],
             [text(UFRPCText::Performance) stringByAppendingString:@" 50%"]];
}

static inline NSString* ufr_pc_format_target_resolution_option(const char* tierName,
                                                               int32_t nativeWidth, int32_t nativeHeight,
                                                               int32_t panelWidth = 0, int32_t panelHeight = 0,
                                                               UFRPCLanguage language = UFRPCLanguage::CN)
{
    NSString* prefix = ufr_pc_l10n_text(UFRPCText::Native, language);
    int32_t w = 0, h = 0;
    if (!std::strcmp(tierName, "panel")) {
        prefix = ufr_pc_l10n_text(UFRPCText::PanelMax, language);
        w = panelWidth;
        h = panelHeight;
    } else {
        if (!std::strcmp(tierName, "1600p")) prefix = @"1600p";
        else if (!std::strcmp(tierName, "2k")) prefix = @"2K";
        else if (!std::strcmp(tierName, "1k")) prefix = @"1K";
        else if (!std::strcmp(tierName, "super120"))
            prefix = [ufr_pc_l10n_text(UFRPCText::Supersampling, language) stringByAppendingString:@" 120%"];
        if (!ufr_pc_resolve_target_resolution(nativeWidth, nativeHeight, tierName, w, h)) {
            if (!std::strcmp(tierName, "2k")) return ufr_pc_l10n_qualify(prefix, @"1440p", language);
            if (!std::strcmp(tierName, "1k")) return ufr_pc_l10n_qualify(prefix, @"1080p", language);
            return prefix;
        }
    }
    if (!ufr_pc_settings_valid_resolution(w, h)) return prefix;
    return ufr_pc_l10n_qualify(prefix, [NSString stringWithFormat:@"%d×%d", w, h], language);
}

static inline NSArray<NSString*>* ufr_pc_lod_option_labels(UFRPCLanguage language)
{
    return @[ufr_pc_l10n_text(UFRPCText::MobileDefault, language),
             ufr_pc_l10n_qualify(ufr_pc_l10n_text(UFRPCText::LODMedium, language), @"128/384m", language),
             ufr_pc_l10n_qualify(ufr_pc_l10n_text(UFRPCText::LODHigh, language), @"160/512m", language),
             ufr_pc_l10n_qualify(ufr_pc_l10n_text(UFRPCText::LODVeryHigh, language), @"256/640m", language)];
}

static inline NSString* ufr_pc_format_render_scale_title(bool nativeTAAU, UFRPCLanguage language)
{
    return ufr_pc_l10n_qualify(ufr_pc_l10n_text(UFRPCText::RenderScale, language),
                              nativeTAAU ? @"TAAU" : @"MetalFX", language);
}

static inline NSString* ufr_pc_format_setting_label(const char* settingId,
                                                    const UFRPCGraphicsSettings& s,
                                                    int32_t screenWidth, int32_t screenHeight,
                                                    bool rtBootReady,
                                                    int32_t panelWidth = 0, int32_t panelHeight = 0,
                                                    UFRPCLanguage language = UFRPCLanguage::CN)
{
    if (!settingId) return @"";
    const std::string_view id(settingId);
    const auto text = [language](UFRPCText key) { return ufr_pc_l10n_text(key, language); };
    const auto qualify = [language](NSString* title, NSString* value) {
        return ufr_pc_l10n_qualify(title, value, language);
    };
    const auto join = [](NSString* title, NSString* value) {
        return [NSString stringWithFormat:@"%@  %@", title, value];
    };
    const auto toggle = [&](NSString* title, bool enabled) {
        return join(title, text(enabled ? UFRPCText::On : UFRPCText::Off));
    };
    if (id == "ufr_pc_target_resolution")
        return join(text(UFRPCText::Resolution), ufr_pc_format_target_resolution_option(
            s.targetResolution.c_str(), screenWidth, screenHeight, panelWidth, panelHeight, language));
    if (id == "ufr_metalfx_spatial" || id == "ufr_pc_metalfx_mode")
        return ufr_pc_format_metalfx_label(s, screenWidth, screenHeight, language);
    if (id == "ufr_pc_render_scale") {
        const bool nativeTAAU = s.metalfxMode == "off";
        NSString* title = ufr_pc_format_render_scale_title(nativeTAAU, language);
        NSUInteger index = 4;
        if (s.renderScalePercent == 100) index = 0;
        else if (s.renderScalePercent == 90) index = 1;
        else if (s.renderScalePercent == 85) index = 2;
        else if (s.renderScalePercent == 80) index = 3;
        else if (s.renderScalePercent == 75) index = 4;
        else if (s.renderScalePercent == 70) index = 5;
        else if (s.renderScalePercent == 67) index = 6;
        else if (s.renderScalePercent == 59) index = 7;
        else if (s.renderScalePercent == 50) index = 8;
        NSString* tier = ufr_pc_render_scale_names(nativeTAAU, language)[index];
        if (ufr_pc_settings_valid_resolution(screenWidth, screenHeight)) {
            int32_t inW = 0, inH = 0;
            ufr_pc_scaled_dimensions(screenWidth, screenHeight, s.renderScalePercent, inW, inH, nativeTAAU);
            tier = qualify(tier, [NSString stringWithFormat:@"%d×%d", inW, inH]);
        }
        return join(title, tier);
    }
    if (id == "ufr_frame_generation") {
        NSString* title = qualify(text(UFRPCText::FrameGeneration), text(UFRPCText::Experimental));
        NSString* target = [NSString stringWithFormat:@"%@ %@", text(UFRPCText::Target),
                            ufr_pc_l10n_fps(120, language)];
        if (ufr_pc_settings_valid_resolution(screenWidth, screenHeight))
            return join(title, [NSString stringWithFormat:@"%d×%d · %@", screenWidth, screenHeight, target]);
        return join(title, [NSString stringWithFormat:@"%@ 60 → %@", text(UFRPCText::Native), target]);
    }
    if (id == "ufr_pc_ray_tracing") {
        NSString* title = text(UFRPCText::RayTracing);
        if (!s.rayTracing) return toggle(title, false);
        return join(title, rtBootReady ? qualify(text(UFRPCText::Ready), @"MSL 2.4")
                                      : text(UFRPCText::RTRequiresRestart));
    }
    if (id == "ufr_pc_frame_rate")
        return join(qualify(text(UFRPCText::FrameRateLimit), @"DisplayLink"),
                    s.frameRate ? ufr_pc_l10n_fps(s.frameRate, language) : text(UFRPCText::GameDefault));
    if (id == "ufr_pc_background_limit") {
        NSString* title = text(UFRPCText::BackgroundLimit);
        return s.backgroundLimit ? join(title, qualify(text(UFRPCText::On), ufr_pc_l10n_fps(15, language)))
                                 : toggle(title, false);
    }
    if (id == "ufr_pc_scene_lod")
        return join(text(UFRPCText::SceneLOD),
                    ufr_pc_lod_option_labels(language)[std::max(0, ufr_pc_scene_lod_tier(s.sceneLOD))]);
    if (id == "ufr_pc_actor_lod0")
        return join(text(UFRPCText::ActorLOD), ufr_pc_actor_lod0_labels(language)[s.actorLOD0]);
    if (id == "ufr_pc_scene_features")
        return join(text(UFRPCText::SceneFeatures), ufr_pc_scene_features_labels(language)[s.pcSceneFeatures]);
    if (id == "ufr_pc_shadow_resolution")
        return join(qualify(text(UFRPCText::ShadowResolution), @"CSM"),
                    s.shadowResolution ? [NSString stringWithFormat:@"%d", s.shadowResolution]
                                       : text(UFRPCText::GameDefault));
    if (id == "ufr_pc_self_shadow")
        return toggle(qualify(text(UFRPCText::SelfShadow), @"PC Volume"), s.selfShadow);
    if (id == "ufr_pc_gtao")
        return toggle(qualify(text(UFRPCText::AmbientOcclusion), @"GTAO"), s.gtao);
    if (id == "ufr_pc_contact_shadow")
        return toggle(text(UFRPCText::ContactShadows), s.contactShadow);
    if (id == "ufr_pc_vegetation_density")
        return join(text(UFRPCText::VegetationDensity), s.vegetationDensity < 0
                    ? text(UFRPCText::GameDefault) : [NSString stringWithFormat:@"%d%%", s.vegetationDensity]);
    if (id == "ufr_pc_sharpen") {
        const auto value = s.sharpen == "no-taau" ? UFRPCText::DisableTAAUSharpen
                         : s.sharpen == "off" ? UFRPCText::DisableAllSharpen : UFRPCText::GameDefault;
        return join(text(UFRPCText::Sharpening), text(value));
    }
    if (id == "ufr_pc_keyboard_bindings") {
        NSString* title = text(UFRPCText::KeyboardBindings);
        return s.keyboardBindings ? join(title, qualify(text(UFRPCText::On), text(UFRPCText::BindingCount)))
                                  : toggle(title, false);
    }
    if (id == "ufr_pc_native_settings")
        return toggle(text(UFRPCText::NativeSettings), s.pcNativeSettings);
    return @"";
}

// The current value appears inside the dropdown pill.
static inline NSString* ufr_pc_format_dropdown_title(const char* settingId,
                                                     const UFRPCGraphicsSettings& s,
                                                     int32_t screenWidth, int32_t screenHeight,
                                                     bool rtBootReady,
                                                     UFRPCLanguage language = UFRPCLanguage::CN)
{
    if (!settingId) return @"";
    const std::string_view id(settingId);
    const auto text = [language](UFRPCText key) { return ufr_pc_l10n_text(key, language); };
    if (id == "ufr_pc_target_resolution") return text(UFRPCText::Resolution);
    if (id == "ufr_metalfx_spatial" || id == "ufr_pc_metalfx_mode") {
        if (s.metalfxMode == "off") return ufr_pc_format_metalfx_label(s, screenWidth, screenHeight, language);
        NSString* title = text(UFRPCText::SuperResolution);
        if (ufr_pc_settings_valid_resolution(screenWidth, screenHeight)) {
            int32_t inW = 0, inH = 0;
            ufr_pc_scaled_dimensions(screenWidth, screenHeight, s.renderScalePercent, inW, inH);
            return [NSString stringWithFormat:@"%@  %d×%d → %d×%d", title, inW, inH, screenWidth, screenHeight];
        }
        return title;
    }
    if (id == "ufr_pc_render_scale") return ufr_pc_format_render_scale_title(s.metalfxMode == "off", language);
    if (id == "ufr_pc_frame_rate") return ufr_pc_l10n_qualify(text(UFRPCText::FrameRateLimit), @"DisplayLink", language);
    if (id == "ufr_pc_scene_lod") return text(UFRPCText::SceneLOD);
    if (id == "ufr_pc_actor_lod0") return text(UFRPCText::ActorLOD);
    if (id == "ufr_pc_scene_features") return text(UFRPCText::SceneFeatures);
    if (id == "ufr_pc_shadow_resolution") return ufr_pc_l10n_qualify(text(UFRPCText::ShadowResolution), @"CSM", language);
    if (id == "ufr_pc_vegetation_density") return text(UFRPCText::VegetationDensity);
    if (id == "ufr_pc_sharpen") return text(UFRPCText::Sharpening);
    return ufr_pc_format_setting_label(settingId, s, screenWidth, screenHeight, rtBootReady, 0, 0, language);
}

static inline NSArray<NSString*>* ufr_pc_settings_option_labels(const char* settingId,
                                                                int32_t screenWidth, int32_t screenHeight,
                                                                int32_t panelWidth = 0, int32_t panelHeight = 0,
                                                                bool nativeTAAU = false,
                                                                UFRPCLanguage language = UFRPCLanguage::CN)
{
    if (!settingId) return nil;
    const std::string_view id(settingId);
    const auto text = [language](UFRPCText key) { return ufr_pc_l10n_text(key, language); };
    if (id == "ufr_pc_target_resolution") {
        NSMutableArray<NSString*>* names = [NSMutableArray arrayWithCapacity:6];
        for (const char* tier : {"native", "1600p", "2k", "1k", "panel", "super120"})
            [names addObject:ufr_pc_format_target_resolution_option(tier, screenWidth, screenHeight,
                                                                    panelWidth, panelHeight, language)];
        return names;
    }
    if (id == "ufr_pc_actor_lod0") return ufr_pc_actor_lod0_labels(language);
    if (id == "ufr_pc_scene_features") return ufr_pc_scene_features_labels(language);
    if (id == "ufr_metalfx_spatial" || id == "ufr_pc_metalfx_mode") {
        NSString* native = [NSString stringWithFormat:@"%@ TAAU", text(UFRPCText::Native)];
        return @[ufr_pc_l10n_qualify(text(UFRPCText::Off), native, language), @"MetalFX Spatial", @"MetalFX Temporal"];
    }
    if (id == "ufr_pc_render_scale") {
        const int scales[9] = {100, 90, 85, 80, 75, 70, 67, 59, 50};
        NSArray<NSString*>* names = ufr_pc_render_scale_names(nativeTAAU, language);
        if (!ufr_pc_settings_valid_resolution(screenWidth, screenHeight)) return names;
        NSMutableArray<NSString*>* out = [NSMutableArray arrayWithCapacity:9];
        for (int i = 0; i < 9; ++i) {
            int32_t inW = 0, inH = 0;
            ufr_pc_scaled_dimensions(screenWidth, screenHeight, scales[i], inW, inH, nativeTAAU);
            [out addObject:[NSString stringWithFormat:@"%@ (%d×%d)", names[i], inW, inH]];
        }
        return out;
    }
    if (id == "ufr_pc_frame_rate")
        return @[text(UFRPCText::GameDefault), ufr_pc_l10n_fps(30, language),
                 ufr_pc_l10n_fps(60, language), ufr_pc_l10n_fps(90, language),
                 ufr_pc_l10n_fps(120, language)];
    if (id == "ufr_pc_scene_lod") return ufr_pc_lod_option_labels(language);
    if (id == "ufr_pc_shadow_resolution") return @[text(UFRPCText::GameDefault), @"1024", @"2048", @"4096"];
    if (id == "ufr_pc_vegetation_density") return @[text(UFRPCText::GameDefault), @"50%", @"70%", @"100%"];
    if (id == "ufr_pc_sharpen")
        return @[text(UFRPCText::GameDefault), text(UFRPCText::DisableTAAUSharpen), text(UFRPCText::DisableAllSharpen)];
    return nil;
}

static inline int ufr_pc_settings_selected_index(const UFRPCGraphicsSettings& s, const char* settingId)
{
    if (!settingId) return -1;
    if (!std::strcmp(settingId, "ufr_pc_target_resolution"))
        return ufr_pc_target_resolution_tier(s.targetResolution);
    if (!std::strcmp(settingId, "ufr_pc_actor_lod0")) return s.actorLOD0;
    if (!std::strcmp(settingId, "ufr_pc_scene_features")) return s.pcSceneFeatures;
    if (!std::strcmp(settingId, "ufr_metalfx_spatial") || !std::strcmp(settingId, "ufr_pc_metalfx_mode")) {
        if (s.metalfxMode == "spatial") return 1;
        if (s.metalfxMode == "temporal") return 2;
        return 0;
    }
    if (!std::strcmp(settingId, "ufr_pc_render_scale")) {
        switch (s.renderScalePercent) {
            case 100: return 0;
            case 90:  return 1;
            case 85:  return 2;
            case 80:  return 3;
            case 75:  return 4;
            case 70:  return 5;
            case 67:  return 6;
            case 59:  return 7;
            case 50:  return 8;
            default:  return 4;
        }
    }
    if (!std::strcmp(settingId, "ufr_pc_frame_rate")) {
        switch (s.frameRate) {
            case 0:   return 0;
            case 30:  return 1;
            case 60:  return 2;
            case 90:  return 3;
            case 120: return 4;
            default:  return 4;
        }
    }
    if (!std::strcmp(settingId, "ufr_pc_scene_lod")) return std::max(0, ufr_pc_scene_lod_tier(s.sceneLOD));
    if (!std::strcmp(settingId, "ufr_pc_shadow_resolution")) {
        switch (s.shadowResolution) {
            case 0:    return 0;
            case 1024: return 1;
            case 2048: return 2;
            case 4096: return 3;
            default:   return 2;
        }
    }
    if (!std::strcmp(settingId, "ufr_pc_vegetation_density")) {
        switch (s.vegetationDensity) {
            case -1:  return 0;
            case 50:  return 1;
            case 70:  return 2;
            case 100: return 3;
            default:  return 3;
        }
    }
    if (!std::strcmp(settingId, "ufr_pc_sharpen")) {
        if (s.sharpen == "no-taau") return 1;
        if (s.sharpen == "off") return 2;
        return 0;
    }
    return -1;
}

static inline bool ufr_pc_settings_apply_index(UFRPCGraphicsSettings& s, const char* settingId, int index)
{
    if (!settingId || index < 0) return false;
    if (!std::strcmp(settingId, "ufr_pc_target_resolution")) {
        static const char* const kResolutions[] = {"native", "1600p", "2k", "1k", "panel", "super120"};
        if (index >= (int)(sizeof(kResolutions) / sizeof(kResolutions[0]))) return false;
        s.targetResolution = kResolutions[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_metalfx_spatial") || !std::strcmp(settingId, "ufr_pc_metalfx_mode")) {
        static const char* const kModes[3] = {"off", "spatial", "temporal"};
        if (index >= 3) return false;
        s.metalfxMode = kModes[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_render_scale")) {
        static const int kScales[9] = {100, 90, 85, 80, 75, 70, 67, 59, 50};
        if (index >= 9) return false;
        s.renderScalePercent = kScales[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_frame_rate")) {
        static const int kRates[5] = {0, 30, 60, 90, 120};
        if (index >= 5) return false;
        s.frameRate = kRates[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_scene_lod")) {
        static const char* const kLods[4] = {"restore", "pc-medium", "pc-high", "pc-very-high"};
        if (index >= 4) return false;
        s.sceneLOD = kLods[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_actor_lod0")) {
        if (!ufr_pc_valid_actor_lod0(index)) return false;
        s.actorLOD0 = index;
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_scene_features")) {
        if (!ufr_pc_valid_pc_scene_features(index)) return false;
        s.pcSceneFeatures = index;
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_shadow_resolution")) {
        static const int kShadows[4] = {0, 1024, 2048, 4096};
        if (index >= 4) return false;
        s.shadowResolution = kShadows[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_vegetation_density")) {
        static const int kVeg[4] = {-1, 50, 70, 100};
        if (index >= 4) return false;
        s.vegetationDensity = kVeg[index];
        return true;
    }
    if (!std::strcmp(settingId, "ufr_pc_sharpen")) {
        static const char* const kSharpen[3] = {"original", "no-taau", "off"};
        if (index >= 3) return false;
        s.sharpen = kSharpen[index];
        return true;
    }
    return false;
}

// Atomic, symlink-free preference storage (same security model as UFRFXPreference.hpp).
static inline int ufr_pc_pref_open_parent(NSString* path, std::string& leaf)
{
    const char* bytes = [path UTF8String];
    if (!bytes || !*bytes || std::strlen(bytes) != [path lengthOfBytesUsingEncoding:NSUTF8StringEncoding])
        return -1;
    const std::string full(bytes);
    const size_t slash = full.rfind('/');
    leaf = slash == std::string::npos ? full : full.substr(slash + 1);
    if (leaf.empty() || leaf == "." || leaf == "..") return -1;
    const std::string parent = slash == std::string::npos ? "." : (slash == 0 ? "/" : full.substr(0, slash));
    return open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY);
}

static inline bool ufr_pc_pref_regular_or_absent(int directory, const char* leaf)
{
    struct stat info{};
    if (fstatat(directory, leaf, &info, AT_SYMLINK_NOFOLLOW) == 0) return S_ISREG(info.st_mode);
    return errno == ENOENT;
}

static inline bool ufr_pc_is_cf_bool(id value)
{
    return value && CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID();
}

static inline bool ufr_pc_is_cf_int(id value)
{
    return value && [value isKindOfClass:[NSNumber class]] && !ufr_pc_is_cf_bool(value);
}

static inline bool ufr_pc_settings_preference_load(NSString* path, UFRPCGraphicsSettings& out)
{
    if (!path.length) return false;
    std::string leaf;
    const int directory = ufr_pc_pref_open_parent(path, leaf);
    if (directory < 0) return false;
    const int file = openat(directory, leaf.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    close(directory);
    if (file < 0) return false;
    struct stat info{};
    bool valid = fstat(file, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= 8192;
    std::string raw;
    if (valid) {
        raw.resize(static_cast<size_t>(info.st_size));
        size_t total = 0;
        while (total < raw.size()) {
            const ssize_t n = read(file, raw.data() + total, raw.size() - total);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { valid = false; break; }
            total += static_cast<size_t>(n);
        }
    }
    close(file);
    if (!valid) return false;
    id parsed = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:raw.data() length:raw.size()]
                                                options:0 error:nil];
    if (![parsed isKindOfClass:[NSDictionary class]]) return false;
    NSDictionary* dict = parsed;
    if (![dict[@"schema"] isKindOfClass:[NSString class]] ||
        ![dict[@"schema"] isEqualToString:@"ufr-pc-graphics-settings-v1"]) return false;

    UFRPCGraphicsSettings candidate;
    candidate.targetResolution = out.targetResolution;
    candidate.metalfxMode = out.metalfxMode;
    candidate.actorLOD0 = out.actorLOD0;
    candidate.pcSceneFeatures = out.pcSceneFeatures;
    if (id value = dict[@"fullscreen"]) {
        if (!ufr_pc_is_cf_bool(value)) return false;
        candidate.fullscreen = [value boolValue];
    }
    if (id value = dict[@"targetResolution"]) {
        if (![value isKindOfClass:[NSString class]]) return false;
        std::string v = [value UTF8String];
        if (!ufr_pc_valid_target_resolution(v)) return false;
        candidate.targetResolution = v;
    }
    if (id value = dict[@"actorLOD0"]) {
        if (!ufr_pc_is_cf_int(value)) return false;
        const double mode = [value doubleValue];
        if (mode != 0.0 && mode != 1.0 && mode != 2.0) return false;
        candidate.actorLOD0 = static_cast<int>(mode);
    }
    if (id value = dict[@"pcSceneFeatures"]) {
        if (!ufr_pc_is_cf_int(value)) return false;
        const double mode = [value doubleValue];
        if (mode != 0.0 && mode != 1.0 && mode != 2.0) return false;
        candidate.pcSceneFeatures = static_cast<int>(mode);
    }
    if ([dict[@"metalfxMode"] isKindOfClass:[NSString class]]) {
        std::string v = [dict[@"metalfxMode"] UTF8String];
        if (!ufr_pc_valid_metalfx_mode(v)) return false;
        candidate.metalfxMode = v;
    }
    if (dict[@"renderScalePercent"]) {
        if (!ufr_pc_is_cf_int(dict[@"renderScalePercent"])) return false;
        int v = [dict[@"renderScalePercent"] intValue];
        if (!ufr_pc_valid_render_scale(v)) return false;
        candidate.renderScalePercent = v;
    } else if (candidate.metalfxMode == "off") {
        candidate.renderScalePercent = 100;
    }
    if (dict[@"frameGen"]) {
        if (!ufr_pc_is_cf_bool(dict[@"frameGen"])) return false;
        candidate.frameGen = [dict[@"frameGen"] boolValue];
    }
    if (dict[@"rayTracing"]) {
        if (!ufr_pc_is_cf_bool(dict[@"rayTracing"])) return false;
        candidate.rayTracing = [dict[@"rayTracing"] boolValue];
    }
    if (dict[@"frameRate"]) {
        if (!ufr_pc_is_cf_int(dict[@"frameRate"])) return false;
        int v = [dict[@"frameRate"] intValue];
        if (!ufr_pc_valid_frame_rate(v)) return false;
        candidate.frameRate = v;
    }
    if (dict[@"backgroundLimit"]) {
        if (!ufr_pc_is_cf_bool(dict[@"backgroundLimit"])) return false;
        candidate.backgroundLimit = [dict[@"backgroundLimit"] boolValue];
    }
    if ([dict[@"sceneLOD"] isKindOfClass:[NSString class]]) {
        std::string v = [dict[@"sceneLOD"] UTF8String];
        if (!ufr_pc_valid_scene_lod(v)) return false;
        candidate.sceneLOD = v;
    }
    if (dict[@"shadowResolution"]) {
        if (!ufr_pc_is_cf_int(dict[@"shadowResolution"])) return false;
        int v = [dict[@"shadowResolution"] intValue];
        if (!ufr_pc_valid_shadow_resolution(v)) return false;
        candidate.shadowResolution = v;
    }
    if (dict[@"selfShadow"]) {
        if (!ufr_pc_is_cf_bool(dict[@"selfShadow"])) return false;
        candidate.selfShadow = [dict[@"selfShadow"] boolValue];
    }
    if (dict[@"gtao"]) {
        if (!ufr_pc_is_cf_bool(dict[@"gtao"])) return false;
        candidate.gtao = [dict[@"gtao"] boolValue];
    }
    if (dict[@"contactShadow"]) {
        if (!ufr_pc_is_cf_bool(dict[@"contactShadow"])) return false;
        candidate.contactShadow = [dict[@"contactShadow"] boolValue];
    }
    if (dict[@"vegetationDensity"]) {
        if (!ufr_pc_is_cf_int(dict[@"vegetationDensity"])) return false;
        int v = [dict[@"vegetationDensity"] intValue];
        if (!ufr_pc_valid_vegetation_density(v)) return false;
        candidate.vegetationDensity = v;
    }
    if ([dict[@"sharpen"] isKindOfClass:[NSString class]]) {
        std::string v = [dict[@"sharpen"] UTF8String];
        if (!ufr_pc_valid_sharpen(v)) return false;
        candidate.sharpen = v;
    }
    if (dict[@"keyboardBindings"]) {
        if (!ufr_pc_is_cf_bool(dict[@"keyboardBindings"])) return false;
        candidate.keyboardBindings = [dict[@"keyboardBindings"] boolValue];
    }
    if (dict[@"pcNativeSettings"]) {
        if (!ufr_pc_is_cf_bool(dict[@"pcNativeSettings"])) return false;
        candidate.pcNativeSettings = [dict[@"pcNativeSettings"] boolValue];
    }
    out = candidate;
    return true;
}

static inline bool ufr_pc_settings_preference_save(NSString* path, const UFRPCGraphicsSettings& s)
{
    if (!path.length ||
        !ufr_pc_valid_target_resolution(s.targetResolution) ||
        !ufr_pc_valid_metalfx_mode(s.metalfxMode) ||
        !ufr_pc_valid_render_scale(s.renderScalePercent) ||
        !ufr_pc_valid_frame_rate(s.frameRate) ||
        !ufr_pc_valid_scene_lod(s.sceneLOD) ||
        !ufr_pc_valid_actor_lod0(s.actorLOD0) ||
        !ufr_pc_valid_pc_scene_features(s.pcSceneFeatures) ||
        !ufr_pc_valid_shadow_resolution(s.shadowResolution) ||
        !ufr_pc_valid_vegetation_density(s.vegetationDensity) ||
        !ufr_pc_valid_sharpen(s.sharpen))
        return false;

    NSMutableDictionary* payload = [@{
        @"schema": @"ufr-pc-graphics-settings-v1",
        @"targetResolution": [NSString stringWithUTF8String:s.targetResolution.c_str()],
        @"metalfxMode": [NSString stringWithUTF8String:s.metalfxMode.c_str()],
        @"renderScalePercent": @(s.renderScalePercent),
        @"frameGen": @(s.frameGen),
        @"rayTracing": @(s.rayTracing),
        @"frameRate": @(s.frameRate),
        @"backgroundLimit": @(s.backgroundLimit),
        @"sceneLOD": [NSString stringWithUTF8String:s.sceneLOD.c_str()],
        @"actorLOD0": @(s.actorLOD0),
        @"pcSceneFeatures": @(s.pcSceneFeatures),
        @"shadowResolution": @(s.shadowResolution),
        @"selfShadow": @(s.selfShadow),
        @"gtao": @(s.gtao),
        @"contactShadow": @(s.contactShadow),
        @"vegetationDensity": @(s.vegetationDensity),
        @"sharpen": [NSString stringWithUTF8String:s.sharpen.c_str()],
        @"keyboardBindings": @(s.keyboardBindings),
        @"pcNativeSettings": @(s.pcNativeSettings),
    } mutableCopy];
    if (s.fullscreen) payload[@"fullscreen"] = @(*s.fullscreen);
    NSData* data = [NSJSONSerialization dataWithJSONObject:payload
                                                   options:NSJSONWritingSortedKeys
                                                     error:nil];
    if (!data || data.length == 0 || data.length > 8192) return false;

    std::string leaf;
    const int directory = ufr_pc_pref_open_parent(path, leaf);
    if (directory < 0) return false;
    if (!ufr_pc_pref_regular_or_absent(directory, leaf.c_str())) { close(directory); return false; }

    char temporary[80];
    int file = -1;
    for (unsigned attempt = 0; attempt < 8 && file < 0; ++attempt) {
        std::snprintf(temporary, sizeof(temporary), ".ufr-pc-pref-%08x-%08x.tmp", arc4random(), arc4random());
        file = openat(directory, temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (file < 0 && errno != EEXIST) break;
    }
    if (file < 0) { close(directory); return false; }

    const unsigned char* bytes = static_cast<const unsigned char*>(data.bytes);
    size_t writtenTotal = 0;
    bool ok = true;
    while (writtenTotal < data.length) {
        const ssize_t n = write(file, bytes + writtenTotal, data.length - writtenTotal);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = false; break; }
        writtenTotal += static_cast<size_t>(n);
    }
    if (ok && write(file, "\n", 1) != 1) ok = false;
    if (ok && fsync(file) != 0) ok = false;
    if (close(file) != 0) ok = false;
    if (ok) ok = ufr_pc_pref_regular_or_absent(directory, leaf.c_str()) &&
                 renameat(directory, temporary, directory, leaf.c_str()) == 0;
    if (!ok) unlinkat(directory, temporary, 0);
    if (ok) (void)fsync(directory);
    close(directory);
    return ok;
}
