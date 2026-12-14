#include "../UFRCSMPolicy.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void check(bool ok, const char* message)
{
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

int main()
{
    const auto high = ufr_csm_profile(2);
    check(high.tile == 4096 && high.distance == 240.0f, "highest tested profile pairs tile and distance");
    check(ufr_csm_profile(1).tile == 2048 && ufr_csm_profile(1).distance == 160.0f,
          "balanced profile retains its tested pair");
    check(ufr_csm_profile(0).distance == 80.0f && ufr_csm_profile(99).tile == 0,
          "disabled and invalid profiles use baseline");
    UFRCSMTileObservation observed{};
    check(ufr_csm_distance(high, true, true, observed, 11.0) == 80.0f,
          "configuration alone never expands distance");
    observed = {true, 4096, 10.0};
    check(ufr_csm_distance(high, true, true, observed, 11.0) == 240.0f,
          "a fresh real tile readback enables its paired distance");
    check(ufr_csm_distance(high, false, true, observed, 11.0) == 80.0f,
          "unknown build keeps the package distance");
    check(ufr_csm_distance(high, true, false, observed, 11.0) == 80.0f,
          "observe-only or disabled forcing cannot expand distance");
    check(ufr_csm_distance(high, true, true, observed, 19.0) == 80.0f,
          "stale wrapper values do not authorize a new distance");
    check(ufr_csm_distance(high, true, true, observed, 9.0) == 80.0f,
          "invalid clock ordering fails closed");
    observed = {true, 2048, 10.0};
    check(ufr_csm_distance(high, true, true, observed, 11.0) == 80.0f,
          "a lower tile cannot authorize the high distance");
    check(ufr_csm_distance(ufr_csm_profile(1), true, true, observed, 11.0) == 160.0f,
          "a lower validated profile can use its own tile");
    check(ufr_csm_tile(high, 8192) == 8192 && ufr_csm_tile(high, 1024) == 4096,
          "tile policy preserves a higher original setting");
    check(ufr_csm_tile(high, -1) == -1 && ufr_csm_tile(high, 1536) == 1536,
          "unrecognized tile shapes remain untouched");
    observed = {false, 4096, 10.0};
    check(ufr_csm_distance(high, true, true, observed, 11.0) == 80.0f,
          "failed or wrong-type readback cannot authorize distance");
    observed = {true, 5000, 10.0};
    check(ufr_csm_distance(high, true, true, observed, 11.0) == 80.0f,
          "an unrecognized larger tile cannot authorize distance");
    const UFRCSMTileObservation nativeTile{true, 1024, 10.0};
    const UFRCSMTileObservation pcTile{true, 2048, 10.0};
    const UFRCSMTileObservation highTile{true, 4096, 10.0};
    check(ufr_csm_pc_fade_ready(pcTile, 11, 80.0f, 70.0f),
          "the exact 80/70 mobile pair with PC tile can use the Desktop inner fade");
    check(!ufr_csm_pc_fade_ready(nativeTile, 11, 80.0f, 70.0f) &&
          !ufr_csm_pc_fade_ready(pcTile, 11, 40.0f, 30.0f) &&
          !ufr_csm_pc_fade_ready(pcTile, 19, 80.0f, 70.0f),
          "unconfirmed tile, lower mobile tier and stale values cannot authorize a fade change");
    check(!std::strcmp(ufr_csm_settings_gate(4096, false, nativeTile, pcTile, 11.0),
                       "csm-unsupported-build"), "unknown build cannot report a Hub request as applied");
    check(!std::strcmp(ufr_csm_settings_gate(4096, true, pcTile, pcTile, 11.0),
                       "csm-below-request"), "a genuine 2048 tile cannot report 4096 applied");
    check(!std::strcmp(ufr_csm_settings_gate(4096, true, highTile, nativeTile, 11.0),
                       "partial"), "character shadow resolution also requires the expected readback");
    check(!std::strcmp(ufr_csm_settings_gate(2048, true, pcTile, pcTile, 11.0), "applied"),
          "both fresh pipeline values can confirm 2048");
    check(!std::strcmp(ufr_csm_settings_gate(2048, true, highTile, pcTile, 11.0),
                       "csm-above-request"), "a larger retained atlas does not report the smaller selection");
    check(!std::strcmp(ufr_csm_settings_gate(2048, true, pcTile, pcTile, 19.0),
                       "waiting-pipeline-readback"), "stale pipeline snapshots cannot confirm a request");
    std::puts("CSM paired policy tests passed");
}
