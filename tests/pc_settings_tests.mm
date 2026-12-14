#define UFR_PC_SETTINGS_TESTING 1
#include "../UFRPCSettings.hpp"
#include "../UFRHGLODBias.hpp"
#include "../UFRFramePacingPolicy.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

static void require(bool cond, const char* msg)
{
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

static void test_graphics_localization()
{
    NSArray<NSString*>* resolutions = @[@"分辨率", @"Resolution", @"解像度", @"해상도", @"解析度",
        @"Resolución", @"Resolução", @"Résolution", @"Auflösung", @"Разрешение", @"Risoluzione",
        @"Resolusi", @"ความ\u200bละเอียด", @"Độ phân giải"];
    require(resolutions.count == kUFRPCLanguageCount &&
            !ufr_pc_l10n_language(-1) && !ufr_pc_l10n_language(14) && !ufr_pc_l10n_language(99),
            "only the 14 game language values are accepted");
    const char* settings[] = {"ufr_pc_target_resolution", "ufr_metalfx_spatial", "ufr_frame_generation",
        "ufr_pc_render_scale", "ufr_pc_frame_rate", "ufr_pc_background_limit", "ufr_pc_shadow_resolution",
        "ufr_pc_self_shadow", "ufr_pc_gtao", "ufr_pc_scene_lod", "ufr_pc_actor_lod0", "ufr_pc_scene_features",
        "ufr_pc_vegetation_density", "ufr_pc_ray_tracing", "ufr_pc_sharpen", "ufr_pc_contact_shadow",
        "ufr_pc_keyboard_bindings", "ufr_pc_native_settings"};
    constexpr NSUInteger optionCounts[] = {6, 3, 0, 9, 5, 0, 4, 0, 0, 4, 3, 3, 4, 0, 3, 0, 0, 0};
    static_assert(sizeof(settings) / sizeof(*settings) == sizeof(optionCounts) / sizeof(*optionCounts));
    UFRPCGraphicsSettings s;
    s.targetResolution = "super120";
    const auto en = UFRPCLanguage::EN;
    require([ufr_pc_format_setting_label("ufr_pc_target_resolution", s, 3024, 1898, false, 0, 0, en)
                isEqualToString:@"Resolution  Supersampling 120% (3628×2278)"],
            "translated render tier preserves the actual render dimensions");
    for (size_t i = 0; i < kUFRPCLanguageCount; ++i) {
        const auto locale = ufr_pc_l10n_language(static_cast<int32_t>(i)).value();
        for (const auto& terms : kUFRPCStrings) {
            const char* utf8 = terms[i];
            require(utf8 && [NSString stringWithUTF8String:utf8].length > 0, "every UI term has a valid translation");
        }
        require([ufr_pc_format_dropdown_title("ufr_pc_target_resolution", s, 3024, 1898, false, locale)
                    isEqualToString:resolutions[i]] &&
                ufr_pc_l10n_is_duplicate_title(resolutions[i].UTF8String, locale) &&
                !ufr_pc_l10n_is_duplicate_title("Shadow Quality", locale),
                "locale-specific official native labels identify duplicates without hiding other options");
        for (size_t row = 0; row < sizeof(settings) / sizeof(*settings); ++row) {
            const char* setting = settings[row];
            require(ufr_pc_format_setting_label(setting, s, 3024, 1898, false, 3024, 1964, locale).length > 0 &&
                    ufr_pc_format_dropdown_title(setting, s, 3024, 1898, true, locale).length > 0,
                    "each settings row has a localized title and status");
            NSArray<NSString*>* choices = ufr_pc_settings_option_labels(setting, 3024, 1898, 3024, 1964, false, locale);
            require(choices.count == optionCounts[row], "language does not change option indices");
            for (NSString* choice in choices)
                require(choice.length > 0 && [choice rangeOfString:@"(null)"].location == NSNotFound,
                        "every dropdown option is present and readable");
        }
    }
}

int main()
{
    @autoreleasepool {
        test_graphics_localization();
        // 1. Dynamic resolution validation & scaling (no 3024x1890 hardcode)
        require(ufr_pc_settings_valid_resolution(4988, 2806), "5K 4988x2806 is valid");
        require(ufr_pc_settings_valid_resolution(3840, 2160), "4K 3840x2160 is valid");
        require(ufr_pc_settings_valid_resolution(3024, 1890), "3K 3024x1890 is valid");
        require(ufr_pc_settings_valid_resolution(1920, 1080), "1080p is valid");
        require(!ufr_pc_settings_valid_resolution(1920, 1890), "malformed aspect 1920x1890 rejected");
        require(!ufr_pc_settings_valid_resolution(0, 0), "zero resolution rejected");

        int32_t inW = 0, inH = 0;
        ufr_pc_scaled_dimensions(4988, 2806, 75, inW, inH);
        require(inW == 3740 && inH == 2104, "5K 75% scale computes even 3740x2104");
        ufr_pc_scaled_dimensions(3024, 1890, 67, inW, inH);
        require(inW == 2016 && inH == 1260, "3K 66.7% scale computes 2016x1260");
        ufr_pc_scaled_dimensions(3840, 2160, 100, inW, inH);
        require(inW == 3840 && inH == 2160, "4K 100% scale stays native 3840x2160");

        // 1b. Target resolution tier resolution (aspect-preserving 1600p/2K/1K, never upscales past native)
        int32_t outW = 0, outH = 0;
        require(ufr_pc_resolve_target_resolution(3928, 2466, "native", outW, outH) && outW == 3928 && outH == 2466,
                "MBP 16 native tier preserves 3928x2466");
        require(ufr_pc_resolve_target_resolution(3928, 2466, "1600p", outW, outH) && outW == 2548 && outH == 1600,
                "MBP 16 1600p tier resolves aspect-matched even 2548x1600");
        require(ufr_pc_resolve_target_resolution(3928, 2466, "2k", outW, outH) && outW == 2294 && outH == 1440,
                "MBP 16 2K tier resolves aspect-matched even 2294x1440");
        require(ufr_pc_resolve_target_resolution(3928, 2466, "1k", outW, outH) && outW == 1720 && outH == 1080,
                "MBP 16 1K tier resolves aspect-matched even 1720x1080");
        require(ufr_pc_resolve_target_resolution(3024, 1890, "1600p", outW, outH) && outW == 2560 && outH == 1600,
                "MBP 14 16:10 1600p tier resolves exact 2560x1600");
        require(ufr_pc_resolve_target_resolution(3024, 1890, "2k", outW, outH) && outW == 2304 && outH == 1440,
                "MBP 14 16:10 2K tier resolves exact 2304x1440");
        require(ufr_pc_resolve_target_resolution(3024, 1890, "1k", outW, outH) && outW == 1728 && outH == 1080,
                "MBP 14 16:10 1K tier resolves exact 1728x1080");
        require(ufr_pc_resolve_target_resolution(3840, 2160, "1600p", outW, outH) && outW == 2844 && outH == 1600,
                "16:9 4K monitor 1600p tier resolves aspect-matched 2844x1600");
        require(ufr_pc_resolve_target_resolution(3840, 2160, "2k", outW, outH) && outW == 2560 && outH == 1440,
                "16:9 4K monitor 2K tier resolves exact 2560x1440");
        require(ufr_pc_resolve_target_resolution(3840, 2160, "1k", outW, outH) && outW == 1920 && outH == 1080,
                "16:9 4K monitor 1K tier resolves exact 1920x1080");
        require(ufr_pc_resolve_target_resolution(1920, 1200, "1600p", outW, outH) && outW == 1920 && outH == 1200,
                "1600p tier never upscales past smaller 1920x1200 window");
        require(ufr_pc_resolve_target_resolution(1920, 1200, "2k", outW, outH) && outW == 1920 && outH == 1200,
                "2K tier never upscales past smaller 1920x1200 window");
        require(ufr_pc_resolve_target_resolution(1920, 1200, "1k", outW, outH) && outW == 1728 && outH == 1080,
                "1K tier downscales 1920x1200 window to 1728x1080");
        require(ufr_pc_resolve_target_resolution(1920, 1080, "native", outW, outH) && outW == 1920 && outH == 1080,
                "external FHD native tier preserves the full 1920x1080 backing size");
        require(ufr_pc_resolve_target_resolution(3024, 1898, "super120", outW, outH) && outW == 3628 && outH == 2278,
                "MBP 14 super120 tier computes aspect-preserved even 3628x2278");
        require(ufr_pc_resolve_target_resolution(1920, 1080, "super120", outW, outH) && outW == 2304 && outH == 1296,
                "external FHD super120 tier computes exact 2304x1296");
        require(ufr_pc_resolve_target_resolution(7680, 4320, "super120", outW, outH) && outW == 7680 && outH == 4320,
                "super120 tier clamps safely at 7680x4320 upper bound");
        require(!ufr_pc_resolve_target_resolution(3928, 2466, "4k", outW, outH),
                "unknown resolution tier rejected");

        // Relative MetalFX scaling against 1600p/2K/1K target resolution
        ufr_pc_scaled_dimensions(2548, 1600, 75, inW, inH);
        require(inW == 1910 && inH == 1200, "1600p 75% FX input is relative 1910x1200");
        ufr_pc_scaled_dimensions(2294, 1440, 75, inW, inH);
        require(inW == 1720 && inH == 1080, "2K 75% FX input is relative 1720x1080");
        ufr_pc_scaled_dimensions(1720, 1080, 75, inW, inH);
        require(inW == 1290 && inH == 810, "1K 75% FX input is relative 1290x810");

        // 2. Dynamic Chinese labels reflect live screen size (never hardcoded 3024x1890)
        UFRPCGraphicsSettings s;
        s.metalfxMode = "spatial";
        s.renderScalePercent = 75;
        NSString* fxLabel = ufr_pc_format_setting_label("ufr_metalfx_spatial", s, 4988, 2806, true);
        require([fxLabel containsString:@"3740×2104"] && [fxLabel containsString:@"4988×2806"] &&
                ![fxLabel containsString:@"3024"],
                "5K MetalFX label reflects live 3740x2104 -> 4988x2806");
        NSString* rtNoBoot = ufr_pc_format_setting_label("ufr_pc_ray_tracing", s, 4988, 2806, false);
        require([rtNoBoot containsString:@"boot.config"], "RT label warns when boot.config flag is absent");
        NSString* rtReady = ufr_pc_format_setting_label("ufr_pc_ray_tracing", s, 4988, 2806, true);
        require([rtReady containsString:@"MSL 2.4"], "RT label reports ready when boot.config flag is set");
        UFRPCGraphicsSettings taau = s;
        taau.metalfxMode = "off";
        require([ufr_pc_format_metalfx_label(taau, 3024, 1898)
                 isEqualToString:@"原生 TAAU  2268×1424 → 3024×1898"],
                "native TAAU describes source and output when rendering below 100 percent");
        taau.renderScalePercent = 100;
        require([ufr_pc_format_metalfx_label(taau, 3024, 1898)
                 isEqualToString:@"原生 TAAU（3024×1898）"],
                "native TAAU at 100 percent displays just the output");

        // 3. Cycle helpers cover all PC/Metal tiers
        require(ufr_pc_cycle_target_resolution("native") == "1600p" &&
                ufr_pc_cycle_target_resolution("1600p") == "2k" &&
                ufr_pc_cycle_target_resolution("2k") == "1k" &&
                ufr_pc_cycle_target_resolution("1k") == "panel" &&
                ufr_pc_cycle_target_resolution("panel") == "super120" &&
                ufr_pc_cycle_target_resolution("super120") == "native",
                "target resolution cycling includes the panel and super120 tiers");
        require(ufr_pc_cycle_metalfx_mode("off") == "spatial" &&
                ufr_pc_cycle_metalfx_mode("spatial") == "temporal" &&
                ufr_pc_cycle_metalfx_mode("temporal") == "off",
                "MetalFX cycle off->spatial->temporal->off");
        require(ufr_pc_cycle_scene_lod("restore") == "pc-medium" &&
                ufr_pc_cycle_scene_lod("pc-medium") == "pc-high" &&
                ufr_pc_cycle_scene_lod("pc-high") == "pc-very-high" &&
                ufr_pc_cycle_scene_lod("pc-very-high") == "restore",
                "SceneLOD cycle restore->pc-medium->pc-high->pc-very-high->restore");
        require(ufr_pc_cycle_frame_rate(0) == 30 && ufr_pc_cycle_frame_rate(30) == 60 &&
                ufr_pc_cycle_frame_rate(60) == 90 && ufr_pc_cycle_frame_rate(90) == 120 &&
                ufr_pc_cycle_frame_rate(120) == 0,
                "FPS cycle 0->30->60->90->120->0");
        require(ufr_pc_cycle_vegetation_density(-1) == 50 && ufr_pc_cycle_vegetation_density(50) == 70 &&
                ufr_pc_cycle_vegetation_density(70) == 100 && ufr_pc_cycle_vegetation_density(100) == -1,
                "Vegetation cycle default->50->70->100->default");
        require(ufr_pc_cycle_sharpen("original") == "no-taau" &&
                ufr_pc_cycle_sharpen("no-taau") == "off" &&
                ufr_pc_cycle_sharpen("off") == "original", "Sharpen cycle original->no-taau->off->original");

        // 4. Atomic persistence save/load & rejection of invalid/symlinked files
        char tmpl[] = "/private/tmp/ufr-pc-pref-test.XXXXXX";
        char* dir = mkdtemp(tmpl);
        require(dir != nullptr, "mkdtemp succeeded");
        char resolved[PATH_MAX];
        require(realpath(dir, resolved) != nullptr, "realpath succeeded");
        NSString* dirStr = [NSString stringWithUTF8String:resolved];
        NSString* prefPath = [dirStr stringByAppendingPathComponent:@"pc-graphics-settings.json"];

        UFRPCGraphicsSettings saved;
        saved.fullscreen = true;
        saved.targetResolution = "panel";
        saved.metalfxMode = "temporal";
        saved.renderScalePercent = 67;
        saved.frameGen = true;
        saved.rayTracing = false;
        saved.frameRate = 120;
        saved.backgroundLimit = true;
        saved.sceneLOD = "pc-medium";
        saved.actorLOD0 = 2;
        saved.pcSceneFeatures = 2;
        saved.shadowResolution = 4096;
        saved.selfShadow = false;
        saved.gtao = true;
        saved.contactShadow = false;
        saved.vegetationDensity = 70;
        saved.sharpen = "no-taau";
        saved.keyboardBindings = true;
        saved.pcNativeSettings = true;
        require(ufr_pc_settings_preference_save(prefPath, saved), "valid PC settings save succeeds");

        UFRPCGraphicsSettings loaded;
        require(ufr_pc_settings_preference_load(prefPath, loaded), "saved PC settings reload cleanly");
        require(loaded.fullscreen == true && loaded.targetResolution == "panel" &&
                loaded.metalfxMode == "temporal" && loaded.renderScalePercent == 67 &&
                loaded.frameGen == true && loaded.rayTracing == false &&
                loaded.frameRate == 120 && loaded.backgroundLimit == true &&
                loaded.sceneLOD == "pc-medium" && loaded.actorLOD0 == 2 &&
                loaded.pcSceneFeatures == 2 && loaded.shadowResolution == 4096 &&
                loaded.selfShadow == false && loaded.gtao == true && loaded.contactShadow == false &&
                loaded.vegetationDensity == 70 && loaded.sharpen == "no-taau" &&
                loaded.keyboardBindings == true && loaded.pcNativeSettings == true,
                "every persisted PC setting round-trips exactly");
        saved.fullscreen = false;
        require(ufr_pc_settings_preference_save(prefPath, saved) &&
                ufr_pc_settings_preference_load(prefPath, loaded) && loaded.fullscreen == false,
                "a saved windowed startup is distinct from an absent fullscreen preference");

        NSString* lodPrefPath = [dirStr stringByAppendingPathComponent:@"lod-preference.json"];
        NSMutableDictionary* lodPreference = [@{@"schema": @"ufr-pc-graphics-settings-v1"} mutableCopy];
        NSData* legacyPreference = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
        require([legacyPreference writeToFile:lodPrefPath atomically:YES], "write legacy preference fixture");
        UFRPCGraphicsSettings seeded;
        seeded.targetResolution = "1k";
        seeded.metalfxMode = "off";
        seeded.actorLOD0 = 1;
        seeded.pcSceneFeatures = 2;
        require(ufr_pc_settings_preference_load(lodPrefPath, seeded) &&
                seeded.targetResolution == "1k" && seeded.actorLOD0 == 1 && seeded.pcSceneFeatures == 2 &&
                seeded.metalfxMode == "off" && seeded.renderScalePercent == 100 && !seeded.fullscreen,
                "legacy preference preserves startup TAAU at native scale and the other configured seeds");
        for (id invalidRes in @[@"4k", @2, @YES]) {
            lodPreference[@"targetResolution"] = invalidRes;
            NSData* badResPreference = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
            require([badResPreference writeToFile:lodPrefPath atomically:YES], "write invalid resolution fixture");
            require(!ufr_pc_settings_preference_load(lodPrefPath, seeded) && seeded.targetResolution == "1k",
                    "invalid targetResolution fails fast without mutating settings");
        }
        [lodPreference removeObjectForKey:@"targetResolution"];
        for (NSNumber* invalidMode in @[@4294967298LL, @18446744073709551618.0, @1.5, @YES]) {
            lodPreference[@"actorLOD0"] = invalidMode;
            NSData* badLODPreference = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
            require([badLODPreference writeToFile:lodPrefPath atomically:YES], "write invalid mode fixture");
            require(!ufr_pc_settings_preference_load(lodPrefPath, seeded) && seeded.actorLOD0 == 1,
                    "invalid LOD0 mode fails without truncation or a preference mutation");
        }
        lodPreference[@"actorLOD0"] = @1;
        for (NSNumber* invalidMode in @[@3, @-1, @1.5, @YES, @4294967298LL]) {
            lodPreference[@"pcSceneFeatures"] = invalidMode;
            NSData* badScenePreference = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
            require([badScenePreference writeToFile:lodPrefPath atomically:YES], "write invalid scene feature fixture");
            require(!ufr_pc_settings_preference_load(lodPrefPath, seeded) && seeded.pcSceneFeatures == 2,
                    "invalid PC scene feature mode fails without truncation or a preference mutation");
        }
        lodPreference[@"pcSceneFeatures"] = @2;
        lodPreference[@"metalfxMode"] = @"off";
        NSData* legacyTAAU = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
        require([legacyTAAU writeToFile:lodPrefPath atomically:YES] &&
                ufr_pc_settings_preference_load(lodPrefPath, seeded) &&
                seeded.metalfxMode == "off" && seeded.renderScalePercent == 100,
                "legacy TAAU preference without a scale starts at native 100 percent");
        lodPreference[@"metalfxMode"] = @"spatial";
        lodPreference[@"renderScalePercent"] = @85;
        NSData* saved85 = [NSJSONSerialization dataWithJSONObject:lodPreference options:0 error:nil];
        require([saved85 writeToFile:lodPrefPath atomically:YES] &&
                ufr_pc_settings_preference_load(lodPrefPath, seeded) &&
                seeded.metalfxMode == "spatial" && seeded.renderScalePercent == 85,
                "85 percent scale loads cleanly as first-class tier");
        UFRPCGraphicsSettings invalidScaleSave = saved;
        invalidScaleSave.renderScalePercent = 83;
        require(!ufr_pc_settings_preference_save(prefPath, invalidScaleSave),
                "unsupported 83 percent scale is rejected on new save");

        // Reject invalid enum on save (fail fast, preserve previous file)
        UFRPCGraphicsSettings bad = saved;
        bad.metalfxMode = "dlss";
        require(!ufr_pc_settings_preference_save(prefPath, bad), "non-Apple vendor mode 'dlss' rejected");
        bad = saved;
        bad.targetResolution = "8k";
        require(!ufr_pc_settings_preference_save(prefPath, bad), "invalid targetResolution rejected on save");
        bad = saved;
        bad.pcSceneFeatures = 3;
        require(!ufr_pc_settings_preference_save(prefPath, bad), "out-of-range PC scene feature mode rejected on save");
        UFRPCGraphicsSettings stillValid;
        require(ufr_pc_settings_preference_load(prefPath, stillValid) && stillValid.metalfxMode == "temporal",
                "rejected save leaves previous preference untouched");

        // Reject symlink target
        NSString* linkPath = [dirStr stringByAppendingPathComponent:@"symlink.json"];
        require(symlink(prefPath.UTF8String, linkPath.UTF8String) == 0, "create test symlink");
        require(!ufr_pc_settings_preference_load(linkPath, stillValid), "symlink preference read refused");
        require(!ufr_pc_settings_preference_save(linkPath, saved), "symlink preference write refused");

        // 5. Dropdown option lists, index round-trips, and out-of-range rejection
        NSArray<NSString*>* resOpts = ufr_pc_settings_option_labels(
            "ufr_pc_target_resolution", 3024, 1898, 3024, 1964);
        require(resOpts.count == 6 &&
                [resOpts[0] isEqualToString:@"原生（3024×1898）"] &&
                [resOpts[1] hasPrefix:@"1600p（"] &&
                [resOpts[2] hasPrefix:@"2K（"] &&
                [resOpts[3] hasPrefix:@"1K（"] &&
                [resOpts[4] isEqualToString:@"面板最高（3024×1964）"] &&
                [resOpts[5] isEqualToString:@"超采样 120%（3628×2278）"],
                "panel maximum, super120, and window native coexist without shifting resolution indices");
        NSArray<NSString*>* externalResOpts = ufr_pc_settings_option_labels(
            "ufr_pc_target_resolution", 1920, 1080, 1920, 1080);
        require(externalResOpts.count == 6 &&
                [externalResOpts[0] isEqualToString:@"原生（1920×1080）"] &&
                [externalResOpts[4] isEqualToString:@"面板最高（1920×1080）"] &&
                [externalResOpts[5] isEqualToString:@"超采样 120%（2304×1296）"],
                "external FHD dropdown uses the external panel and super120 sizes");
        NSArray<NSString*>* scaleOpts = ufr_pc_settings_option_labels("ufr_pc_render_scale", 3928, 2466);
        require(scaleOpts.count == 9 &&
                [scaleOpts[1] hasPrefix:@"极致 90%"] &&
                [scaleOpts[1] containsString:@"3534×2218"] &&
                [scaleOpts[2] hasPrefix:@"极致 85%"] &&
                [scaleOpts[3] hasPrefix:@"超高 80%"] &&
                [scaleOpts[4] hasPrefix:@"超高 75%"] &&
                [scaleOpts[4] containsString:@"2946×1850"] &&
                [scaleOpts[5] hasPrefix:@"质量 70%"],
                "render scale dropdown builds 9 distinct tiers including 90/85/80/75/70");
        NSArray<NSString*>* scaleOptsNative = ufr_pc_settings_option_labels("ufr_pc_render_scale", 3024, 1898);
        require(scaleOptsNative.count == 9 &&
                [scaleOptsNative[0] containsString:@"3024×1898"] &&
                [scaleOptsNative[1] containsString:@"2722×1708"] &&
                [scaleOptsNative[2] containsString:@"2570×1612"] &&
                [scaleOptsNative[3] containsString:@"2418×1518"] &&
                [scaleOptsNative[4] containsString:@"2268×1424"] &&
                [scaleOptsNative[5] containsString:@"2116×1328"],
                "render scale dropdown computes 100%/90%/85%/80%/75%/70% against native 3024x1898");
        NSArray<NSString*>* scaleOpts2K = ufr_pc_settings_option_labels("ufr_pc_render_scale", 2294, 1440);
        require(scaleOpts2K.count == 9 &&
                [scaleOpts2K[0] containsString:@"2294×1440"] &&
                [scaleOpts2K[1] containsString:@"2064×1296"] &&
                [scaleOpts2K[4] containsString:@"1720×1080"] &&
                [scaleOpts2K[8] containsString:@"1146×720"],
                "render scale dropdown computes relative tiers against 2K target resolution");
        NSString* fx2KTitle = ufr_pc_format_dropdown_title("ufr_metalfx_spatial", s, 2294, 1440, true);
        require([fx2KTitle containsString:@"1720×1080 → 2294×1440"],
                "MetalFX dropdown title updates output and input to 2K target");
        require(ufr_pc_settings_option_labels("ufr_pc_gtao", 3928, 2466) == nil,
                "binary toggle setting returns nil dropdown options");
        UFRPCGraphicsSettings dd = s;
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 1) && dd.targetResolution == "1600p" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_target_resolution") == 1 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 2) && dd.targetResolution == "2k" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_target_resolution") == 2 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 3) && dd.targetResolution == "1k" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_target_resolution") == 3 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 4) && dd.targetResolution == "panel" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_target_resolution") == 4 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 5) && dd.targetResolution == "super120" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_target_resolution") == 5 &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_target_resolution", 6),
                "target resolution dropdown selects 1600p/2K/1K/panel/super120 and rejects out-of-range index");
        require(ufr_pc_settings_apply_index(dd, "ufr_metalfx_spatial", 0) && dd.metalfxMode == "off" &&
                ufr_pc_settings_selected_index(dd, "ufr_metalfx_spatial") == 0, "metalfx dropdown idx 0 -> off");
        require(ufr_pc_settings_apply_index(dd, "ufr_metalfx_spatial", 1) && dd.metalfxMode == "spatial" &&
                ufr_pc_settings_selected_index(dd, "ufr_metalfx_spatial") == 1, "metalfx dropdown idx 1 -> spatial");
        require(ufr_pc_settings_apply_index(dd, "ufr_metalfx_spatial", 2) && dd.metalfxMode == "temporal" &&
                ufr_pc_settings_selected_index(dd, "ufr_metalfx_spatial") == 2 &&
                !ufr_pc_settings_apply_index(dd, "ufr_metalfx_spatial", 3),
                "metalfx dropdown idx 2 -> temporal and rejects out-of-range");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 1) && dd.renderScalePercent == 90 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 1 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 2) && dd.renderScalePercent == 85 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 2 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 3) && dd.renderScalePercent == 80 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 3 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 4) && dd.renderScalePercent == 75 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 4 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 5) && dd.renderScalePercent == 70 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 5 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 6) && dd.renderScalePercent == 67 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_render_scale") == 6 &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_render_scale", 9),
                "scale dropdown selects 90/85/80/75/70/67 and rejects out-of-range");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_frame_rate", 2) && dd.frameRate == 60 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_frame_rate") == 2, "fps dropdown idx 2 -> 60");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_frame_rate", 3) && dd.frameRate == 90 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_frame_rate") == 3 &&
                ufr_pc_settings_apply_index(dd, "ufr_pc_frame_rate", 4) && dd.frameRate == 120 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_frame_rate") == 4 &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_frame_rate", 5), "fps dropdown idx 3/4 -> 90/120");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_scene_lod", 1) && dd.sceneLOD == "pc-medium" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_scene_lod") == 1, "lod dropdown idx 1 -> pc-medium");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_scene_lod", 3) && dd.sceneLOD == "pc-very-high" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_scene_lod") == 3, "lod dropdown idx 3 -> pc-very-high");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_actor_lod0", 2) &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_actor_lod0", 3) &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_actor_lod0") == 2,
                "LOD0 dropdown selects actors and monsters and rejects an out-of-range index");
        NSArray<NSString*>* sceneFeatureOpts = ufr_pc_settings_option_labels("ufr_pc_scene_features", 3928, 2466);
        require(sceneFeatureOpts.count == 3 &&
                [sceneFeatureOpts[0] isEqualToString:@"关闭（手机默认）"] &&
                [sceneFeatureOpts[1] isEqualToString:@"标准 PC（地表/植被/水雨/光影）"] &&
                [sceneFeatureOpts[2] isEqualToString:@"完整 PC（含体积雾）"],
                "PC scene feature dropdown exposes the three audited modes");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_scene_features", 2) &&
                dd.pcSceneFeatures == 2 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_scene_features") == 2 &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_scene_features", 3),
                "PC scene feature dropdown selects full PC and rejects an invalid index");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_shadow_resolution", 3) && dd.shadowResolution == 4096 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_shadow_resolution") == 3, "shadow dropdown idx 3 -> 4096");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_vegetation_density", 1) && dd.vegetationDensity == 50 &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_vegetation_density") == 1, "veg dropdown idx 1 -> 50");
        require(ufr_pc_settings_apply_index(dd, "ufr_pc_sharpen", 2) && dd.sharpen == "off" &&
                ufr_pc_settings_selected_index(dd, "ufr_pc_sharpen") == 2, "sharpen dropdown idx 2 -> off");
        require(!ufr_pc_settings_apply_index(dd, "ufr_pc_sharpen", 3) &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_sharpen", -1) &&
                !ufr_pc_settings_apply_index(dd, "ufr_pc_gtao", 0),
                "out-of-range and non-dropdown indices fail fast");
        NSString* ddTitle = ufr_pc_format_dropdown_title("ufr_pc_scene_lod", dd, 3928, 2466, false);
        require([ddTitle isEqualToString:@"场景 LOD 距离"], "dropdown title omits redundant current tier text");
        NSString* sceneTitle = ufr_pc_format_dropdown_title("ufr_pc_scene_features", dd, 3928, 2466, false);
        require([sceneTitle isEqualToString:@"PC 场景管线增强"], "PC scene feature dropdown uses the requested title");

        // 6. DisplayLink unified pacing policy
        require(UFRFramePacing::DisplayLinkTargetFPS(120, 0, true) == 120, "foreground 120 unlocks DisplayLink");
        require(UFRFramePacing::DisplayLinkTargetFPS(120, 15, true) == 15, "background 15 overrides foreground 120");
        require(UFRFramePacing::DisplayLinkTargetFPS(60, 0, false) == 0, "no foreground override restores original link");
        require(UFRFramePacing::DisplayLinkTargetFPS(0, 0, true) == 0, "game default 0 restores original link");
        require(UFRFramePacing::DisplayLinkTargetFPS(30, 0, true) == 30, "foreground 30 respected");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(120, 40, true) == 80,
                "40->80 FG syncs foreground DisplayLink to 80 Hz");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(120, 30, true) == 60,
                "30->60 FG syncs foreground DisplayLink to 60 Hz");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(120, 60, true) == 120,
                "60->120 FG keeps foreground DisplayLink at 120 Hz");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(60, 60, true) == 120,
                "in-game 60 FPS setting must not cap active 60->120 FG DisplayLink");
        // AbsoluteDeadlinePacer core branches: 60@120 even cadence, 90@120, 60@60 bypass, 120@120 bypass, overload snap
        UFRFramePacing::AbsoluteDeadlinePacer pacer;
        const double d1 = pacer.nextTarget(10.000, 60, 120, 9.992);
        const double d2 = pacer.nextTarget(10.015, 60, 120, 10.0086);
        const double d3 = pacer.nextTarget(10.032, 60, 120, 10.0253);
        require(std::fabs((d2 - d1) - (1.0 / 60.0)) < 1e-6 && std::fabs((d3 - d2) - (1.0 / 60.0)) < 1e-6,
                "60@120 produces monotonic 16.667ms deadlines");
        const double dOver = pacer.nextTarget(10.100, 60, 120, 10.070);
        require(std::fabs(dOver - (10.100 + 1.0 / 60.0)) < 1e-4, "GPU overload snaps cleanly with zero drift");
        require(pacer.nextTarget(10.200, 60, 60) == 0.0, "60Hz external display bypasses sub-native pacer");
        require(pacer.nextTarget(10.200, 120, 120) == 0.0, "120Hz unlocked bypasses sub-native pacer");
        const double d90_1 = pacer.nextTarget(11.000, 90, 120);
        const double d90_2 = pacer.nextTarget(11.010, 90, 120);
        require(std::fabs((d90_2 - d90_1) - (1.0 / 90.0)) < 1e-6, "90@120 paces at 11.111ms");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(120, 40, false) == 120,
                "disabling FG DisplayLink sync preserves foreground 120 Hz");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(120, 0, true) == 120,
                "inactive FG preserves foreground 120 Hz");
        require(UFRFramePacing::ForegroundDisplayLinkFPS(0, 40, true) == 80,
                "game-default foreground target still syncs active 40->80 FG to 80 Hz");

        // 7. Official PC package NPC/Entity visibility profile mapping & baseline floor/restore
        UFRPCEntityVisibilityProfile evProf{};
        require(ufr_pc_scene_lod_tier("restore") == 0 &&
                ufr_pc_scene_lod_tier("pc-medium") == 1 &&
                ufr_pc_scene_lod_tier("pc-high") == 2 &&
                ufr_pc_scene_lod_tier("pc-very-high") == 3 &&
                ufr_pc_scene_lod_tier("invalid") == -1,
                "scene LOD tier mapping validates all PC official tiers and rejects unknown");
        require(ufr_pc_entity_visibility_profile("pc-high", evProf) && !evProf.restore &&
                evProf.enemyLoadRadius == 60.0f && evProf.interactiveLoadRadius == 80.0f &&
                evProf.npcLoadRadius == 60.0f && evProf.atmosphereNpcRadius == 50.0f &&
                evProf.visibleModelDistance.x == 45.0f && evProf.visibleModelDistance.y == 65.0f &&
                evProf.visibleAtmoDistance.x == 65.0f && evProf.visibleAtmoDistance.y == 85.0f &&
                evProf.maxNPCRenderNum == 50 && evProf.shadowLODIdx == 4,
                "pc-high entity visibility profile matches WindowsPlayer_QualityTierComponent.json exact values");
        UFRPCEntityVisibilityProfile vhProf{};
        require(ufr_pc_entity_visibility_profile("pc-very-high", vhProf) && !vhProf.restore &&
                vhProf.enemyLoadRadius == 120.0f && vhProf.interactiveLoadRadius == 140.0f &&
                vhProf.npcLoadRadius == 120.0f && vhProf.atmosphereNpcRadius == 120.0f &&
                vhProf.visibleModelDistance.x == 100.0f && vhProf.visibleModelDistance.y == 120.0f &&
                vhProf.visibleAtmoDistance.x == 100.0f && vhProf.visibleAtmoDistance.y == 120.0f &&
                vhProf.maxNPCRenderNum == 80 && vhProf.shadowLODIdx == 4,
                "pc-very-high extends NPC and interactive load/visible distances past PC 45-65m cap");
        require(ufr_pc_entity_visibility_floor(50.0f, 60.0f, false) == 60.0f &&
                ufr_pc_entity_visibility_floor(90.0f, 60.0f, false) == 90.0f &&
                ufr_pc_entity_visibility_floor(50.0f, 60.0f, true) == 50.0f,
                "enemy radius raises iOS 50m to PC 60m, never lowers larger value, and restores cleanly");
        UFRPCVec2 vAtmo = ufr_pc_entity_visibility_vec2({45.0f, 65.0f}, evProf.visibleAtmoDistance, false);
        UFRPCVec2 vRest = ufr_pc_entity_visibility_vec2({45.0f, 65.0f}, evProf.visibleAtmoDistance, true);
        require(vAtmo.x == 65.0f && vAtmo.y == 85.0f && vRest.x == 45.0f && vRest.y == 65.0f,
                "atmospheric NPC visible distance raises iOS 45/65 to PC 65/85 and restores exact baseline");
        require(ufr_pc_entity_visibility_max_npc(60, 50, false) == 60 &&
                ufr_pc_entity_visibility_max_npc(60, 80, false) == 80 &&
                ufr_pc_entity_visibility_max_npc(25, 50, false) == 50 &&
                ufr_pc_entity_visibility_max_npc(2, 4, false) == 4 &&
                ufr_pc_entity_visibility_max_npc(2, 4, true) == 2,
                "maxNPC raises to 80 in pc-very-high, never lowers iOS 60 in pc-high, and restores");
        require(!ufr_pc_entity_visibility_profile("pc-ultra", evProf),
                "unknown entity visibility profile fails closed");

        // 8. Selective pc-very-high ArtTags small-prop boost protects HLOD/Building/Terrain
        require(ufr_hg_pc_art_tag_bias(3, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(12, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(15, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(28, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(29, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(0, 1.0f, 3) == 0.5f &&
                ufr_hg_pc_art_tag_bias(3, 1e-7f, 3) == 1e-7f,
                "pc-very-high lowers small-prop/NPC/interactive ArtTags bias to 0.5 while preserving ForceLOD0");
        require(ufr_hg_pc_art_tag_bias(1, 1.0f, 3) == 1.0f &&
                ufr_hg_pc_art_tag_bias(2, 1.0f, 3) == 1.0f &&
                ufr_hg_pc_art_tag_bias(4, 1.0f, 3) == 1.0f &&
                ufr_hg_pc_art_tag_bias(31, 1.0f, 3) == 1.0f &&
                ufr_hg_pc_art_tag_bias(34, 1.0f, 3) == 1.0f,
                "pc-very-high never modifies HLOD(1), Terrain(2), Building(4), ShadowProxy(31), FarSceneMod(34)");
        require(ufr_hg_pc_art_tag_bias(3, 1.0f, 2) == 1.0f &&
                ufr_hg_pc_art_tag_bias(3, 1.0f, 1) == 1.0f &&
                ufr_hg_pc_art_tag_bias(3, 1.25f, 0) == 1.25f,
                "pc-high, pc-medium and restore leave ArtTags bias untouched");

        [[NSFileManager defaultManager] removeItemAtPath:dirStr error:nil];
        std::puts("PASS: PC/Metal settings model, dynamic 5K resolution, atomic storage and DisplayLink policy");
    }
    return 0;
}
