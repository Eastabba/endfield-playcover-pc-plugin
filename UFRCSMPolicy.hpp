// Screen-space shadow quality profiles measured from the client CSM path.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Measured pairs in client 1.6.3's CPP CSM path. Actual atlas side = 2*tile.
struct UFRCSMProfile { int32_t tile; float distance; };
struct UFRCSMTileObservation { bool valid = false; int32_t tile = 0; double at = 0; };
static constexpr UFRCSMProfile ufr_csm_profile(int quality)
{
    return quality == 2 ? UFRCSMProfile{4096, 240.0f} :
           quality == 1 ? UFRCSMProfile{2048, 160.0f} : UFRCSMProfile{0, 80.0f};
}
static constexpr bool ufr_csm_valid_tile(int32_t tile)
{
    return tile >= 16 && tile <= 8192 && !(tile & (tile - 1));
}
static constexpr int32_t ufr_csm_tile(UFRCSMProfile profile, int32_t current)
{
    // Preserve higher game settings; unrecognized layouts remain untouched.
    return profile.tile && ufr_csm_valid_tile(current)
        ? std::max(current, profile.tile) : current;
}
static inline bool ufr_csm_tile_fresh(UFRCSMTileObservation observed, double now)
{
    return observed.valid && ufr_csm_valid_tile(observed.tile) &&
           std::isfinite(now) && std::isfinite(observed.at) &&
           now >= observed.at && now - observed.at <= 8.0;
}

static inline bool ufr_csm_tile_reached(int32_t requested, UFRCSMTileObservation observed, double now)
{
    return requested > 0 && ufr_csm_tile_fresh(observed, now) && observed.tile >= requested;
}

static inline float ufr_csm_distance(UFRCSMProfile profile, bool buildSupported,
                                     bool force, UFRCSMTileObservation observed, double now)
{
    return buildSupported && force && ufr_csm_tile_reached(profile.tile, observed, now)
        ? profile.distance : 80.0f;
}

// PC Desktop @3500 pairs the @3000 tile with an 80 m range and 60 m
// inner fade. Match only the observed 1.7.2 mobile 70/80 pair.
static inline bool ufr_csm_pc_fade_ready(UFRCSMTileObservation csm, double now,
                                         float range, float currentFade)
{
    return ufr_csm_tile_fresh(csm, now) && csm.tile == 2048 &&
           range == 80.0f && currentFade == 70.0f;
}

static inline const char* ufr_csm_settings_gate(int32_t requested, bool buildSupported,
                                               UFRCSMTileObservation csm, UFRCSMTileObservation character,
                                               double now)
{
    if (!buildSupported) return "csm-unsupported-build";
    if (!ufr_csm_tile_fresh(csm, now)) return "waiting-pipeline-readback";
    if (csm.tile != requested)
        return csm.tile < requested ? "csm-below-request" : "csm-above-request";
    if (!ufr_csm_tile_fresh(character, now)) return "waiting-character-readback";
    return character.tile == std::min(requested, 2048) ? "applied" : "partial";
}
