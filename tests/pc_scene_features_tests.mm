#define UFR_PC_SCENE_FEATURES_TESTING 1
#include "../UFRPCSceneFeatures.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static bool has_parameter(const char* feature, const char* param, const char* desired)
{
    for (const auto& entry : kUFRPCSceneFeatureParameters) {
        if (!std::strcmp(entry.feature, feature) &&
            !std::strcmp(entry.param, param) &&
            !std::strcmp(entry.desired, desired))
            return true;
    }
    return false;
}

int main()
{
    int perGroup[UFRPCSceneFeatureGroupCount] = {};
    for (const auto& entry : kUFRPCSceneFeatureParameters) {
        require(entry.group >= 0 && entry.group < UFRPCSceneFeatureGroupCount,
                "every official parameter belongs to one of five groups");
        ++perGroup[entry.group];
    }
    require(kUFRPCSceneFeatureParameterCount == 38 &&
                perGroup[UFRPCSceneFeatureTerrain] == 3 &&
                perGroup[UFRPCSceneFeatureInteract] == 10 &&
                perGroup[UFRPCSceneFeatureLighting] == 13 &&
                perGroup[UFRPCSceneFeatureAtmosphere] == 5 &&
                perGroup[UFRPCSceneFeatureVolFog] == 7,
            "official DesktopSettings mapping keeps 3/10/13/5/7 parameters");

    require(has_parameter("Terrain", "TerrainPOM", "1") &&
                has_parameter("Foliage", "foliageInteractiveEnable", "1") &&
                has_parameter("Snow", "EnableSnownLighting", "1") &&
                has_parameter("Water", "waterPrepassTextureSize", "1024.0") &&
                has_parameter("VolumetricCloud", "marchStepScale", "3.0") &&
                has_parameter("LightShaft", "lightShaftDownSampleFactor", "2.0") &&
                has_parameter("VolumetricFog", "maxSourceRTWidth", "2560") &&
                has_parameter("VolumetricFog", "maxSourceRTHeight", "1440") &&
                has_parameter("VolumetricFog", "enablePunctualLightShadow", "1"),
            "exact audited feature/parameter/value spellings are preserved");

    const char* forbidden[][2] = {
        {"Water", "waterSectorRendering"},
        {"ShadowMap", "EnableScreenSpaceShadowMask"},
        {"ShadowMap", "ASMShadowMapTileResolution"},
        {"ShadowMap", "csmStopRenderCharacterCascade"},
        {"Terrain", "TerrainCompressUseBuffer"},
        {"GTAO", "GTAOQualityLevel"},
    };
    for (const auto& entry : kUFRPCSceneFeatureParameters) {
        require(std::strcmp(entry.feature, "SSR") != 0,
                "SSR feature namespace is outside every PC scene gray-box group");
        require(std::strcmp(entry.param, "ShaderLodQuality") != 0,
                "ShaderLodQuality=600 is explicitly forbidden");
    }
    for (const auto& pair : forbidden) {
        for (const auto& entry : kUFRPCSceneFeatureParameters)
            require(std::strcmp(entry.feature, pair[0]) != 0 || std::strcmp(entry.param, pair[1]) != 0,
                    "forbidden render parameter is never part of the PC scene feature plan");
    }

    require(!ufr_pc_scene_features_group_enabled(0, -1, UFRPCSceneFeatureTerrain) &&
                !ufr_pc_scene_features_group_enabled(0, -1, UFRPCSceneFeatureVolFog),
            "mode 0 is phone default and disables every group");
    require(ufr_pc_scene_features_group_enabled(1, -1, UFRPCSceneFeatureTerrain) &&
                ufr_pc_scene_features_group_enabled(1, -1, UFRPCSceneFeatureInteract) &&
                ufr_pc_scene_features_group_enabled(1, -1, UFRPCSceneFeatureLighting) &&
                ufr_pc_scene_features_group_enabled(1, -1, UFRPCSceneFeatureAtmosphere) &&
                !ufr_pc_scene_features_group_enabled(1, -1, UFRPCSceneFeatureVolFog),
            "mode 1 enables groups 1-4 and leaves volumetric fog opt-in");
    for (int group = 0; group < UFRPCSceneFeatureGroupCount; ++group)
        require(ufr_pc_scene_features_group_enabled(2, -1, group),
                "mode 2 enables all five groups");
    require(ufr_pc_scene_features_group_enabled(0, 1, UFRPCSceneFeatureVolFog) &&
                !ufr_pc_scene_features_group_enabled(2, 0, UFRPCSceneFeatureAtmosphere) &&
                !ufr_pc_scene_features_group_enabled(1, -2, UFRPCSceneFeatureTerrain) &&
                !ufr_pc_scene_features_group_enabled(3, -1, UFRPCSceneFeatureTerrain),
            "per-group overrides force on/off while invalid modes and overrides fail closed");
    int parsedOverride = -9;
    require(ufr_pc_scene_features_parse_override("-1", parsedOverride) && parsedOverride == -1 &&
                ufr_pc_scene_features_parse_override(" 0 ", parsedOverride) && parsedOverride == 0 &&
                ufr_pc_scene_features_parse_override("1", parsedOverride) && parsedOverride == 1 &&
                !ufr_pc_scene_features_parse_override("2", parsedOverride) &&
                !ufr_pc_scene_features_parse_override("true", parsedOverride),
            "gray-box environment values accept only exact -1/0/1 overrides");

    require(ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "1", "True") &&
                ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "1", "1.0") &&
                ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "0", "False") &&
                !ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "1", "0") &&
                !ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "1", "2") &&
                !ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Bool, "1", "truex"),
            "boolean readback accepts True/1.0 and rejects false or malformed values");
    require(ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Int, "256", "256.0") &&
                !ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Int, "2", "2.0000005") &&
                ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Float, "1024.0", "1024") &&
                ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Float, "0.5", "0.5000001") &&
                !ufr_pc_scene_features_value_equal(UFRPCSceneFeatureValueType::Float, "3.0", "3.01"),
            "numeric readback treats equivalent int/float strings semantically");

    require(ufr_pc_scene_features_character_shadow_enabled(1) &&
                ufr_pc_scene_features_character_shadow_enabled(2) &&
                !ufr_pc_scene_features_character_shadow_enabled(0),
            "character shadow tier follows standard/full PC mode");

    std::puts("PASS: PC scene feature mapping, five-group gray-box gates, override policy and semantic readback");
    return 0;
}
