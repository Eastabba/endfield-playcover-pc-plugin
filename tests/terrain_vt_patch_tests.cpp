#define UFR_TERRAIN_VT_PATCH_TESTING 1
#include "../UFRTerrainVTStreamingPatch.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void require(bool cond, const char* msg)
{
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

int main()
{
    const uint8_t uuid172[16] = {
        0x0f, 0x92, 0x77, 0x0a, 0x69, 0x38, 0x39, 0x7f,
        0xa0, 0xf2, 0x27, 0x2e, 0x99, 0x4b, 0xa2, 0x86
    };
    const UFRTerrainVTProfile* profile = ufr_terrain_vt_find_profile(uuid172);
    require(profile != nullptr && std::strcmp(profile->version, "1.7.2") == 0,
            "1.7.2 UnityFramework UUID resolves");
    require(profile->siteCount == 58, "1.7.2 profile has all 58 V2+V3 submit/poll/backoff/vt_pages sites");
    require(profile->sectorSortSites != nullptr && profile->sectorSortSiteCount == 4,
            "1.7.2 profile has all 4 V2 indirection sector sort hook sites");

    uint8_t wrongUuid[16];
    std::memcpy(wrongUuid, uuid172, 16);
    wrongUuid[15] ^= 0x01;
    require(ufr_terrain_vt_find_profile(wrongUuid) == nullptr,
            "unknown UUID fails closed");

    // Default fast config: atlas=12, splat=12, backoffMaxShift=6 (native 64 frames), vtPagesShift=4 (16 pages/frame)
    UFRTerrainVTConfig fast{};
    require(ufr_terrain_vt_config_valid(fast), "default config is valid");

    uint32_t out[2] = {};
    // 0: v2 submit splat ccmp w26,#11 (0x7a4b1b40)
    require(ufr_terrain_vt_encode_site(profile->sites[0], fast, out) && out[0] == 0x7a4b1b40u,
            "v2 splat ccmp w26,#11 encoding");
    // 1: v2 submit atlas ccmp w22,#11 (0x7a4b1ac0)
    require(ufr_terrain_vt_encode_site(profile->sites[1], fast, out) && out[0] == 0x7a4b1ac0u,
            "v2 atlas ccmp w22,#11 encoding");
    // 2: v2 poll splat cmp w28,#12 (0x7100339f)
    require(ufr_terrain_vt_encode_site(profile->sites[2], fast, out) && out[0] == 0x7100339fu,
            "v2 poll splat cmp w28,#12 encoding");
    // 3: v2 poll atlas cmp w28,#12 (0x7100339f)
    require(ufr_terrain_vt_encode_site(profile->sites[3], fast, out) && out[0] == 0x7100339fu,
            "v2 poll atlas cmp w28,#12 encoding");
    // 4: v2 backoff default preserves native cmp w9,#6 + mov w10,#6
    require(ufr_terrain_vt_encode_site(profile->sites[4], fast, out) &&
                out[0] == 0x7100193fu && out[1] == 0x528000cau,
            "v2 backoff default cmp w9,#6 + mov w10,#6 encoding");
    // 5: v2 alt backoff default preserves native cmp w9,#6 + mov w10,#6
    require(ufr_terrain_vt_encode_site(profile->sites[5], fast, out) &&
                out[0] == 0x7100193fu && out[1] == 0x528000cau,
            "v2 alt backoff default cmp w9,#6 + mov w10,#6 encoding");
    // 6: v3 submit atlas ccmp w9,#11 (0x7a4b1920)
    require(ufr_terrain_vt_encode_site(profile->sites[6], fast, out) && out[0] == 0x7a4b1920u,
            "v3 atlas ccmp w9,#11 encoding");
    // 7: v3 submit splat index ccmp w23,#11 (0x7a4b1ae0)
    require(ufr_terrain_vt_encode_site(profile->sites[7], fast, out) && out[0] == 0x7a4b1ae0u,
            "v3 splat index ccmp w23,#11 encoding");
    // 8: v3 submit splat layer ccmp w26,#11 (0x7a4b1b40)
    require(ufr_terrain_vt_encode_site(profile->sites[8], fast, out) && out[0] == 0x7a4b1b40u,
            "v3 splat layer ccmp w26,#11 encoding");
    // 9: v3 poll atlas cmp w23,#12 (0x710032ff)
    require(ufr_terrain_vt_encode_site(profile->sites[9], fast, out) && out[0] == 0x710032ffu,
            "v3 poll atlas cmp w23,#12 encoding");
    // 10: v3 poll splat index cmp w24,#12 (0x7100331f)
    require(ufr_terrain_vt_encode_site(profile->sites[10], fast, out) && out[0] == 0x7100331fu,
            "v3 poll splat index cmp w24,#12 encoding");
    // 11: v3 poll splat layer cmp w25,#12 (0x7100333f)
    require(ufr_terrain_vt_encode_site(profile->sites[11], fast, out) && out[0] == 0x7100333fu,
            "v3 poll splat layer cmp w25,#12 encoding");
    // 12: v3 backoff default preserves native cmp w9,#6 + mov w10,#6
    require(ufr_terrain_vt_encode_site(profile->sites[12], fast, out) &&
                out[0] == 0x7100193fu && out[1] == 0x528000cau,
            "v3 backoff default cmp w9,#6 + mov w10,#6 encoding");
    // Custom backoffMaxShift=4 still encodes cmp w9,#4 + mov w10,#4 across V2/V3 backoff sites
    UFRTerrainVTConfig fastBackoff4 = fast;
    fastBackoff4.backoffMaxShift = 4;
    for (size_t idx : {size_t(4), size_t(5), size_t(12)}) {
        require(ufr_terrain_vt_encode_site(profile->sites[idx], fastBackoff4, out) &&
                    out[0] == 0x7100113fu && out[1] == 0x5280008au,
                "custom backoffMaxShift=4 encodes cmp w9,#4 + mov w10,#4");
    }
    // 13..22: V3 VT pages per frame (bit #4 => 16 pages/frame)
    require(ufr_terrain_vt_encode_site(profile->sites[13], fast, out) &&
                out[0] == 0xb946f788u && out[1] == 0x37206a08u,
            "v3 path_a stage1 ldr w8,[x28,#0x6f4] + tbnz w8,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[14], fast, out) && out[0] == 0xb40002a8u,
            "v3 path_a stage2_empty cbz x8");
    require(ufr_terrain_vt_encode_site(profile->sites[15], fast, out) &&
                out[0] == 0xb946f789u && out[1] == 0x37200269u,
            "v3 path_a stage2_budget ldr w9,[x28,#0x6f4] + tbnz w9,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[16], fast, out) && out[0] == 0x17fffe87u,
            "v3 path_a stage2_loop b 0x109322d0");
    require(ufr_terrain_vt_encode_site(profile->sites[17], fast, out) &&
                out[0] == 0xb946f788u && out[1] == 0x372021e8u,
            "v3 path_a stage3_budget ldr w8,[x28,#0x6f4] + tbnz w8,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[18], fast, out) &&
                out[0] == 0xb946f6a8u && out[1] == 0x3720ae48u,
            "v3 path_b stage1 ldr w8,[x21,#0x6f4] + tbnz w8,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[19], fast, out) && out[0] == 0xb40020a8u,
            "v3 path_b stage2_empty cbz x8");
    require(ufr_terrain_vt_encode_site(profile->sites[20], fast, out) &&
                out[0] == 0xb946f6a9u && out[1] == 0x37202069u,
            "v3 path_b stage2_budget ldr w9,[x21,#0x6f4] + tbnz w9,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[21], fast, out) && out[0] == 0x17fff2c6u,
            "v3 path_b stage2_loop b 0x10937aa0");
    require(ufr_terrain_vt_encode_site(profile->sites[22], fast, out) &&
                out[0] == 0xb946f688u && out[1] == 0x372023a8u,
            "v3 path_b stage3_budget ldr w8,[x20,#0x6f4] + tbnz w8,#4");
    // 23..57: V2 HGAdaptiveVT::ProcessFeedback PF1..PF4 (bit #4 => 16 pages/frame)
    for (size_t i = 23; i < profile->siteCount; ++i) {
        require(ufr_terrain_vt_encode_site(profile->sites[i], fast, out),
                "every V2 vt_pages site encodes cleanly at vtPagesShift=4");
    }
    require(ufr_terrain_vt_encode_site(profile->sites[23], fast, out) && out[0] == 0x37205e4du,
            "v2 pf1 s1_budget tbnz w13,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[28], fast, out) &&
                out[0] == 0xb9428f0bu && out[1] == 0x3627e6abu,
            "v2 pf1 s2_loop ldr w11,[x24,#0x28c] + tbz w11,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[37], fast, out) &&
                out[0] == 0xb9428e6bu && out[1] == 0x3627e6cbu,
            "v2 pf2 s2_loop ldr w11,[x19,#0x28c] + tbz w11,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[46], fast, out) && out[0] == 0x3627e6ebu,
            "v2 pf3 s2_loop_br tbz w11,#4");
    require(ufr_terrain_vt_encode_site(profile->sites[50], fast, out) &&
                out[0] == 0xf9409ffau && out[1] == 0xb9428f53u,
            "v2 pf4 s1_done swapped ldr x26,[sp,#0x138] + ldr w19,[x26,#0x28c]");
    require(ufr_terrain_vt_encode_site(profile->sites[55], fast, out) &&
                out[0] == 0xb9428f4bu && out[1] == 0x3627e6ebu,
            "v2 pf4 s2_loop ldr w11,[x26,#0x28c] + tbz w11,#4");

    // Native defaults roundtrip on streamer/poll/backoff sites
    UFRTerrainVTConfig nativeDefaults{true, 2, 4, 6, 0};
    for (size_t i = 0; i < 13; ++i) {
        const auto& site = profile->sites[i];
        require(ufr_terrain_vt_encode_site(site, nativeDefaults, out), "native defaults encode");
        if (std::strcmp(site.name, "v2.poll.splat_per_frame") == 0) {
            require(out[0] == 0x7100139fu, "v2 poll splat encodes cmp w28,#4 at splatPerFrame=4");
        } else {
            require(out[0] == site.expected[0] && (site.count == 1 || out[1] == site.expected[1]),
                    "native defaults roundtrip to exact original opcodes");
        }
    }

    // Window match + mismatch fail-closed checks
    const auto& vtGuardSite = profile->sites[13];
    uint32_t goodWin[4] = {
        vtGuardSite.expectedBefore, vtGuardSite.expected[0],
        vtGuardSite.expected[1], vtGuardSite.expectedAfter
    };
    require(ufr_terrain_vt_window_matches(goodWin, vtGuardSite), "exact 4-word window matches");
    for (int k = 0; k < 4; ++k) {
        uint32_t badWin[4];
        std::memcpy(badWin, goodWin, sizeof(goodWin));
        badWin[k] ^= 0x1u;
        require(!ufr_terrain_vt_window_matches(badWin, vtGuardSite),
                "single-bit mismatch in any window word fails closed");
    }

    // Out-of-range config values fail closed
    UFRTerrainVTConfig bad1{true, 1, 8, 2, 4};
    UFRTerrainVTConfig bad2{true, 17, 8, 2, 4};
    UFRTerrainVTConfig bad3{true, 8, 3, 2, 4};
    UFRTerrainVTConfig bad4{true, 8, 8, 0, 4};
    UFRTerrainVTConfig bad5{true, 8, 8, 7, 4};
    UFRTerrainVTConfig bad6{true, 8, 8, 2, -1};
    UFRTerrainVTConfig bad7{true, 8, 8, 2, 6};
    require(!ufr_terrain_vt_encode_site(profile->sites[1], bad1, out), "atlas<2 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[9], bad2, out), "atlas poll >16 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[10], bad3, out), "splat poll <4 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[4], bad4, out), "shift<1 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[5], bad5, out), "shift>6 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[13], bad6, out), "vtPagesShift<0 rejected");
    require(!ufr_terrain_vt_encode_site(profile->sites[18], bad7, out), "vtPagesShift>5 rejected");

    // Indirection sector sort bounds & invariants
    const auto& bounds = ufr_terrain_vt_sector_bounds();
    for (int idx = 0; idx < 256; ++idx) {
        int dx = (idx & 0xf) - 8;
        int dz = (idx >> 4) - 8;
        for (int sx = 0; sx < 64; sx += 7) {
            for (int sz = 0; sz < 64; sz += 7) {
                uint8_t exact = ufr_terrain_vt_sector_target_level(dx, dz, sx, sz);
                require(bounds.minTarget[idx] <= exact && exact <= bounds.maxTarget[idx],
                        "analytic min/max bounds enclose exact target level");
            }
        }
        uint8_t exactCorner = ufr_terrain_vt_sector_target_level(dx, dz, 63, 63);
        require(bounds.minTarget[idx] <= exactCorner && exactCorner <= bounds.maxTarget[idx],
                "analytic min/max bounds enclose corner (63,63)");
    }
    require(bounds.minTarget[8 * 16 + 8] == 8 && bounds.maxTarget[8 * 16 + 8] == 8,
            "camera center sector (8,8) always targets level 8");

    // Downgrade-before-upgrade + empty-last invariants
    uint32_t mixedMap[256] = {};
    uint8_t order[256] = {};
    for (int i = 0; i < 256; ++i) {
        order[i] = (uint8_t)i;
        // Fresh level-0 sectors with arbitrary allocator coordinates (reproducing the engine's bug)
        mixedMap[i] = (i % 17 == 0 && i != (8 * 16 + 8)) ? 0u : (0x40000000u | ((uint32_t)(255 - i) << 1));
    }
    // Put a far sector at level 6 (needs downgrade) and a closer sector at level 7 (needs downgrade)
    const uint8_t farDowngradeIdx = 1 * 16 + 1;   // (-7,-7), minTarget=0
    const uint8_t midDowngradeIdx = 5 * 16 + 5;   // (-3,-3), minTarget=3
    mixedMap[farDowngradeIdx] = 0x40000000u | (6u << 20) | 12u;
    mixedMap[midDowngradeIdx] = 0x40000000u | (7u << 20) | 34u;
    ufr_terrain_vt_sort_sectors(order, 256, mixedMap);
    require(order[0] == midDowngradeIdx, "highest-level downgrade sorts first to free largest buddy block");
    require(order[1] == farDowngradeIdx, "second downgrade sorts before any upgrade");
    require(order[2] == (8 * 16 + 8), "camera center sector (8,8) sorts first among fresh upgrades");
    bool seenEmpty = false;
    for (int i = 0; i < 256; ++i) {
        if (mixedMap[order[i]] == 0u) {
            seenEmpty = true;
        } else {
            require(!seenEmpty, "all empty (entry==0) sectors sort strictly after non-empty entries");
        }
    }

    // Full fresh-teleport simulation: verify core 3x3 stays ahead of the GPU 8-frame mip ladder
    uint32_t tpMap[256] = {};
    for (int i = 0; i < 256; ++i) tpMap[i] = 0x40000000u | ((uint32_t)((i * 73) & 0x3ff));
    int centerLvl1Frame = -1, core9Lvl1Frame = -1, centerLvl8Frame = -1;
    for (int frame = 1; frame <= 80; ++frame) {
        for (int i = 0; i < 256; ++i) order[i] = (uint8_t)i;
        ufr_terrain_vt_sort_sectors(order, 256, tpMap);
        for (int k = 0; k < 256; ++k) {
            uint8_t idx = order[k];
            uint32_t cur = (tpMap[idx] >> 20) & 0x3ffu;
            uint8_t tgt = ufr_terrain_vt_sector_target_level((idx & 0xf) - 8, (idx >> 4) - 8, 32, 32);
            if (cur != tgt) {
                uint32_t next = (cur < tgt) ? (cur + 1u) : tgt;
                tpMap[idx] = 0x40000000u | (next << 20) | (tpMap[idx] & 0xfffffu);
                break;
            }
        }
        uint32_t cLvl = (tpMap[8 * 16 + 8] >> 20) & 0x3ffu;
        uint32_t min3x3 = 99u;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                uint32_t l = (tpMap[(dz + 8) * 16 + (dx + 8)] >> 20) & 0x3ffu;
                if (l < min3x3) min3x3 = l;
            }
        }
        if (centerLvl1Frame < 0 && cLvl >= 1u) centerLvl1Frame = frame;
        if (core9Lvl1Frame < 0 && min3x3 >= 1u) core9Lvl1Frame = frame;
        if (centerLvl8Frame < 0 && cLvl >= 8u) centerLvl8Frame = frame;
    }
    require(centerLvl1Frame == 1, "center sector unlocks mip=7 on frame 1 (was 85..200 frames)");
    require(core9Lvl1Frame <= 9, "all 9 core 3x3 sectors unlock mip=7 within 9 frames");
    require(centerLvl8Frame <= 60, "center sector reaches full level 8 ahead of 64-frame GPU mip ladder");

    std::puts("PASS: terrain VT streaming patch profile, ARM64 encoding, sector sort, and fail-closed guards");
    return 0;
}
