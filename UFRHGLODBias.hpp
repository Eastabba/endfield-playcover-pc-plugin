// Measured HG LOD bias constants and quality-direction helpers.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// HG multiplies geometry screen-size thresholds by requested^2. Its quality
// direction is the reciprocal of Unity QualitySettings.lodBias. Tags 0..34
// are the range used by this game's own EnableForceLOD0 implementation.
static constexpr float UFR_PC_VERY_HIGH_SMALL_PROP_ART_TAG_BIAS = 0.5f;
static constexpr float UFR_PC_VERY_HIGH_LOD_BIAS_FLOOR = 2.0f;

// Verified HG.Rendering.Runtime.ArtTags indices for small props, interactive
// objects, factory modules, characters and NPCs. Strictly excludes HLOD(1),
// Terrain(2), Building(4), Rock(5), Tree(6), Bush(7), Grass(8), ShadowProxy(31)
// and FarSceneMod(34) so distant architecture/HLOD transitions remain intact.
static inline bool ufr_hg_is_small_prop_art_tag(uint32_t tag)
{
    switch (tag) {
        case 0:  // Untagged
        case 3:  // Props (signboards / scene small props)
        case 9:  // Character
        case 10: // Actor
        case 11: // Enemy
        case 12: // NPC
        case 15: // Interactive
        case 16: // Factory
        case 17: // Module
        case 28: // InteractiveProp
        case 29: // InteractiveModule
            return true;
        default:
            return false;
    }
}

static inline float ufr_hg_pc_art_tag_bias(uint32_t tag, float requested, int sceneLodTier)
{
    if (sceneLodTier < 3 || !ufr_hg_is_small_prop_art_tag(tag) ||
        !std::isfinite(requested) || requested <= 0.0f)
        return requested;
    return std::min(requested, UFR_PC_VERY_HIGH_SMALL_PROP_ART_TAG_BIAS);
}

static inline float ufr_hg_art_tag_bias(uint32_t tag,float requested,int quality)
{
    if(quality<1 || tag>=35 || !std::isfinite(requested) || requested<=0) return requested;
    return std::min(requested,quality>=2 ? .125f : .25f);
}
static inline float ufr_hg_parent_bias(float requested)
{
    if(!std::isfinite(requested) || requested<=0) return requested;
    // Restore the game's ordinary parent value; its final selector equation
    // is not established. Preserve lower, deliberate game detail requests.
    return std::min(requested,1.0f);
}
