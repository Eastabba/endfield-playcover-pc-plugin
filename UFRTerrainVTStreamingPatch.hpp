// Verified terrain virtual-texture streaming patch state.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Bounded, UUID- and opcode-verified runtime micro-patch for Endfield's
// HGTerrainStreamer per-frame dispatch cap and RenderVTPages exponential
// retry backoff. Unknown UnityFramework UUIDs or mismatched instruction
// windows fail closed without modifying any code page.

enum class UFRTerrainVTPatchKind : uint8_t {
    AtlasPerFrame = 0,
    SplatPerFrame = 1,
    BackoffMaxShift = 2,
    AtlasPollPerFrame = 3,
    SplatPollPerFrame = 4,
    VTPagesGuard = 5,     // 2 words: LDR Wt, [Xn, #off] + TBZ/TBNZ Wt, #vtPagesShift, target
    StaticWord = 6,       // 1 word: exact replacement word in param0 (branch / redirect / load)
    VTPagesBitBranch = 7, // 1 word: TBZ/TBNZ Wt, #vtPagesShift, target (base bit #0 in param0)
    StaticTwoWords = 8,   // 2 words: exact replacement pair {param0, param1}
};

struct UFRTerrainVTConfig {
    bool enabled = true;
    int32_t atlasPerFrame = 12;   // native default: 2 (ccmp imm5=1, poll cmp #2)
    int32_t splatPerFrame = 12;   // native default: 4 (ccmp imm5=3, poll cmp #4)
    int32_t backoffMaxShift = 6;  // native default: 6 (1<<6 = 64 frames); initial retries still step 2/4/8/16f without churning distant unloaded tiles
    int32_t vtPagesShift = 4;     // native V3 default: 0 (1 page/frame); 4 => 16 pages/frame (matches V2)
    bool sectorSortPriority = true; // prioritize camera-centered 16x16 indirection sector upgrades (fixes 1-3s mip=8 clamp)
};

struct UFRTerrainVTSectorSortSite {
    const char* name;
    uintptr_t offset;
};

static constexpr uint32_t kUFRTerrainVTSectorSortPrologue[6] = {
    0xa9bb67fau, // stp x26, x25, [sp, #-0x50]!
    0xa9015ff8u, // stp x24, x23, [sp, #0x10]
    0xa90257f6u, // stp x22, x21, [sp, #0x20]
    0xa9034ff4u, // stp x20, x19, [sp, #0x30]
    0xa9047bfdu, // stp x29, x30, [sp, #0x40]
    0x910103fdu, // add x29, sp, #0x40
};

static constexpr UFRTerrainVTSectorSortSite kUFRTerrainVTSectorSorts172[] = {
    {"v2.indirect_sort.pf1", 0x1089a8b0u},
    {"v2.indirect_sort.pf2", 0x1089c560u},
    {"v2.indirect_sort.pf3", 0x1089f7e0u},
    {"v2.indirect_sort.pf4", 0x108a2190u},
};

struct UFRTerrainVTSite {
    const char* name;
    uintptr_t offset;
    uint32_t expectedBefore;
    uint32_t expected[2];
    uint32_t expectedAfter;
    uint8_t count;
    UFRTerrainVTPatchKind kind;
    uint32_t param0 = 0; // StaticWord opcode, or VTPagesGuard replacement word0 (LDR Wt, [Xn, #0x6f4])
    uint32_t param1 = 0; // VTPagesGuard TBNZ base template (bit #0, target & Rt encoded)
};

struct UFRTerrainVTProfile {
    const char* version;
    const char* uuidString;
    uint8_t uuid[16];
    const UFRTerrainVTSite* sites;
    size_t siteCount;
    const UFRTerrainVTSectorSortSite* sectorSortSites;
    size_t sectorSortSiteCount;
};

static constexpr UFRTerrainVTSite kUFRTerrainVTSites172[] = {
    // V2 HGTerrainStreamer::Update (0x1087f10c): splat layer submit cap (default 4/frame)
    {"v2.streamer.splat_per_frame", 0x1087f580,
     0xf100011fu, {0x7a431b40u, 0u}, 0x540015acu, 1, UFRTerrainVTPatchKind::SplatPerFrame},
    // V2 HGTerrainStreamer::Update (0x1087f10c): terrain atlas page submit cap (default 2/frame)
    {"v2.streamer.atlas_per_frame", 0x1087f8b0,
     0xf100011fu, {0x7a411ac0u, 0u}, 0x540025ccu, 1, UFRTerrainVTPatchKind::AtlasPerFrame},
    // V2 HGTerrainStreamer::PollCompleted (0x108805ac): splat completion cap (default 2/frame)
    {"v2.poll.splat_per_frame", 0x10880628,
     0xb4001aa8u, {0x71000b9fu, 0u}, 0x54001a6au, 1, UFRTerrainVTPatchKind::SplatPollPerFrame},
    // V2 HGTerrainStreamer::PollCompleted (0x108805ac): atlas completion cap (default 2/frame)
    {"v2.poll.atlas_per_frame", 0x108809b8,
     0xb4001628u, {0x71000b9fu, 0u}, 0x540015eau, 1, UFRTerrainVTPatchKind::AtlasPollPerFrame},
    // V2 HGTerrainManager::RenderVTPages (0x1088c3ec): retry backoff cap (default 6 => 64 frames)
    {"v2.render_vt.backoff_max_shift", 0x1088cd54,
     0x12001ea9u, {0x7100193fu, 0x528000cau}, 0x1a8a3138u, 2, UFRTerrainVTPatchKind::BackoffMaxShift},
    // V2 HGTerrainManager::RenderVTPages alt path (0x108908a8): retry backoff cap (default 6 => 64 frames)
    {"v2.render_vt_alt.backoff_max_shift", 0x108908a8,
     0x12001ec9u, {0x7100193fu, 0x528000cau}, 0x1a8a3137u, 2, UFRTerrainVTPatchKind::BackoffMaxShift},
    // V3 HGTerrainStreamerV3::Update (0x1094e438): terrain atlas page submit cap (default 2/frame)
    {"v3.streamer.atlas_per_frame", 0x1094e47c,
     0xf100011fu, {0x7a411920u, 0u}, 0x54002d6cu, 1, UFRTerrainVTPatchKind::AtlasPerFrame},
    // V3 HGTerrainStreamerV3::Update (0x1094e438): splat index tile submit cap (default 4/frame)
    {"v3.streamer.splat_index_per_frame", 0x1094ea88,
     0xf100011fu, {0x7a431ae0u, 0u}, 0x5400166cu, 1, UFRTerrainVTPatchKind::SplatPerFrame},
    // V3 HGTerrainStreamerV3::Update (0x1094e438): splat layer submit cap (default 4/frame)
    {"v3.streamer.splat_layer_per_frame", 0x1094eda4,
     0xf100011fu, {0x7a431b40u, 0u}, 0x540015ecu, 1, UFRTerrainVTPatchKind::SplatPerFrame},
    // V3 HGTerrainStreamerV3::PollCompleted (0x1094f350): atlas completion cap (default 2/frame)
    {"v3.poll.atlas_per_frame", 0x1094f3dc,
     0xb4001148u, {0x71000affu, 0u}, 0x5400110au, 1, UFRTerrainVTPatchKind::AtlasPollPerFrame},
    // V3 HGTerrainStreamerV3::PollCompleted (0x1094f350): splat index completion cap (default 4/frame)
    {"v3.poll.splat_index_per_frame", 0x1094f644,
     0xb4001388u, {0x7100131fu, 0u}, 0x5400134au, 1, UFRTerrainVTPatchKind::SplatPollPerFrame},
    // V3 HGTerrainStreamerV3::PollCompleted (0x1094f350): splat layer completion cap (default 4/frame)
    {"v3.poll.splat_layer_per_frame", 0x1094f908,
     0xb4001e48u, {0x7100133fu, 0u}, 0x54001e0au, 1, UFRTerrainVTPatchKind::SplatPollPerFrame},
    // V3 RenderVTPages (0x10a7d7e4): retry backoff cap (default 6 => 64 frames)
    {"v3.render_vt.backoff_max_shift", 0x10a7d7f0,
     0x12001d69u, {0x7100193fu, 0x528000cau}, 0x1a8a3133u, 2, UFRTerrainVTPatchKind::BackoffMaxShift, 0u, 0u},
    // V3 HGAdaptiveVTV3::ProcessFeedback Path A (0x1092f53c): lift hardcoded 1 VT page/frame cap
    // Stage 1 (feedback pages): ldr w8,[x28,#0x6f4]; tbnz w8,#shift,0x10932774 (rel=+0x350)
    {"v3.vt_pages.path_a.stage1", 0x10931a30,
     0x54fff02cu, {0xb94067e8u, 0x35006a08u}, 0xf90063f3u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f788u, 0x37006a08u},
    // Stage 2 (retry deque): empty branch redirects to 0x10932328 (requeue deferred if non-empty)
    {"v3.vt_pages.path_a.stage2_empty", 0x109322d4,
     0xf9439788u, {0xb4002fa8u, 0u}, 0xb94067e9u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb40002a8u, 0u},
    // Stage 2 budget check: ldr w9,[x28,#0x6f4]; tbnz w9,#shift,0x10932328 (rel=+0x13)
    {"v3.vt_pages.path_a.stage2_budget", 0x109322d8,
     0xb4002fa8u, {0xb94067e9u, 0x35002f69u}, 0xf9438789u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f789u, 0x37000269u},
    // Stage 2 loop back-edge after popping 1 ready retry page: b 0x109322d0 (rel=-0x179)
    {"v3.vt_pages.path_a.stage2_loop", 0x109328b4,
     0xf9039388u, {0xf9439788u, 0u}, 0x52800029u, 1, UFRTerrainVTPatchKind::StaticWord,
     0x17fffe87u, 0u},
    // Stage 3 (dirty regions) entry guard: ldr w8,[x28,#0x6f4]; tbnz w8,#shift,0x1093351c (rel=+0x10f)
    {"v3.vt_pages.path_a.stage3_budget", 0x109330dc,
     0x34002235u, {0xb94067e8u, 0x350021e8u}, 0x52800713u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f788u, 0x370021e8u},
    // V3 HGAdaptiveVTV3::ProcessFeedback Path B (0x10934af0): lift hardcoded 1 VT page/frame cap
    // Stage 1 (feedback pages): ldr w8,[x21,#0x6f4]; tbnz w8,#shift,0x109386f4 (rel=+0x572)
    {"v3.vt_pages.path_b.stage1", 0x10937128,
     0x54fff04cu, {0xb9409be8u, 0x3500ae48u}, 0xb900e3fau, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f6a8u, 0x3700ae48u},
    // Stage 2 (retry deque): empty branch redirects to 0x10937eb8 (requeue deferred if non-empty)
    {"v3.vt_pages.path_b.stage2_empty", 0x10937aa4,
     0xf94396a8u, {0xb4002688u, 0u}, 0xb9409be9u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb40020a8u, 0u},
    // Stage 2 budget check: ldr w9,[x21,#0x6f4]; tbnz w9,#shift,0x10937eb8 (rel=+0x103)
    {"v3.vt_pages.path_b.stage2_budget", 0x10937aa8,
     0xb4002688u, {0xb9409be9u, 0x35002649u}, 0xf94386a9u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f6a9u, 0x37002069u},
    // Stage 2 loop back-edge after popping 1 ready retry page: b 0x10937aa0 (rel=-0xd3a)
    {"v3.vt_pages.path_b.stage2_loop", 0x1093af88,
     0xf90392a8u, {0xf94396a8u, 0u}, 0x52800029u, 1, UFRTerrainVTPatchKind::StaticWord,
     0x17fff2c6u, 0u},
    // Stage 3 (dirty regions) entry guard: ldr w8,[x20,#0x6f4]; tbnz w8,#shift,0x10938c1c (rel=+0x11d)
    {"v3.vt_pages.path_b.stage3_budget", 0x109387a4,
     0x340023f7u, {0xb9409be8u, 0x350023a8u}, 0x52800714u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb946f688u, 0x370023a8u},
    // V2 HGAdaptiveVT::ProcessFeedback PF1 (0x10861984): lift hardcoded 1 VT page/frame cap (this=x24, count=[x24,#0x28c])
    {"v2.vt_pages.pf1.s1_budget", 0x10862de0,
     0x54fffd2cu, {0x35005e4du, 0u}, 0xb9008beau, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37005e4du, 0u},
    {"v2.vt_pages.pf1.s1_done", 0x10863638,
     0x17fffff8u, {0x5280002du, 0u}, 0x14000002u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f0du, 0u},
    {"v2.vt_pages.pf1.s2_entry", 0x10863670,
     0xb4001a6au, {0x35001a4du, 0u}, 0x910ae314u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37001a4du, 0u},
    {"v2.vt_pages.pf1.s2_emit_fast", 0x10863914,
     0x540000c2u, {0x5280002du, 0u}, 0xf9406ff6u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f0du, 0u},
    {"v2.vt_pages.pf1.s2_emit_free", 0x10863944,
     0x97cc9d12u, {0x5280002du, 0u}, 0xf9406ff6u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f0du, 0u},
    {"v2.vt_pages.pf1.s2_loop", 0x1086399c,
     0xb400010au, {0xeb15039fu, 0x54ffe7e0u}, 0x14000005u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb9428f0bu, 0x3607e6abu},
    {"v2.vt_pages.pf1.s1_exit_flag", 0x108639a8,
     0x14000005u, {0x5280002du, 0u}, 0xf9406ff6u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f0du, 0u},
    {"v2.vt_pages.pf1.s3_entry", 0x1086450c,
     0x34001196u, {0x34000073u, 0u}, 0x1400008au, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x36000073u, 0u},
    // V2 HGAdaptiveVT::ProcessFeedback PF2 (0x10865cd0): lift hardcoded 1 VT page/frame cap (this=x19, count=[x19,#0x28c])
    {"v2.vt_pages.pf2.s1_budget", 0x108672d4,
     0x54fffd2cu, {0x3500832cu, 0u}, 0x290a2be0u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x3700832cu, 0u},
    {"v2.vt_pages.pf2.s1_done", 0x1086725c,
     0x1400000au, {0x5280002cu, 0u}, 0xf94087fcu, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428e6cu, 0u},
    {"v2.vt_pages.pf2.s1_early", 0x10867ae4,
     0xb9405bedu, {0x37ffbc0fu, 0u}, 0x120025a9u, 1, UFRTerrainVTPatchKind::StaticWord,
     0x37ffbbcfu, 0u},
    {"v2.vt_pages.pf2.s2_entry", 0x10867ec4,
     0xb40019aau, {0x3500198cu, 0u}, 0x910ae275u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x3700198cu, 0u},
    {"v2.vt_pages.pf2.s2_emit_fast", 0x1086815c,
     0x540000e2u, {0x5280002au, 0u}, 0xb9006beau, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428e6au, 0u},
    {"v2.vt_pages.pf2.s2_emit_free", 0x10868190,
     0x97cc8affu, {0x52800028u, 0u}, 0xb9006be8u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428e68u, 0u},
    {"v2.vt_pages.pf2.s2_loop", 0x108681ec,
     0xb400006au, {0xeb1702dfu, 0x54ffe7e0u}, 0xb9402fe8u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb9428e6bu, 0x3607e6cbu},
    {"v2.vt_pages.pf2.s1_exit_flag", 0x10868338,
     0x17ffffccu, {0x52800028u, 0u}, 0xb9006be8u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428e68u, 0u},
    {"v2.vt_pages.pf2.s3_entry", 0x10868dd4,
     0xb9406be8u, {0x34000068u, 0u}, 0x14000087u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x36000068u, 0u},
    // V2 HGAdaptiveVT::ProcessFeedback PF3 (0x1086a8f0): lift hardcoded 1 VT page/frame cap (this=x23, count=[x23,#0x28c])
    {"v2.vt_pages.pf3.s1_budget", 0x1086bdcc,
     0x54fffd2cu, {0x35005e2du, 0u}, 0xb900abeau, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37005e2du, 0u},
    {"v2.vt_pages.pf3.s1_done", 0x1086c61c,
     0x17fffff8u, {0x5280002du, 0u}, 0xf9407becu, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428eedu, 0u},
    {"v2.vt_pages.pf3.s2_entry", 0x1086c660,
     0x910623f6u, {0x35001a0du, 0u}, 0x910ae2f4u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37001a0du, 0u},
    {"v2.vt_pages.pf3.s2_emit_fast", 0x1086c904,
     0x540000a2u, {0x5280002du, 0u}, 0x900173dbu, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428eedu, 0u},
    {"v2.vt_pages.pf3.s2_emit_free", 0x1086c930,
     0x97cc7917u, {0x5280002du, 0u}, 0x1400000bu, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428eedu, 0u},
    {"v2.vt_pages.pf3.s2_loop_load", 0x1086c980,
     0xb40000cau, {0xeb16039fu, 0u}, 0x910623f6u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428eebu, 0u},
    {"v2.vt_pages.pf3.s2_loop_br", 0x1086c988,
     0x910623f6u, {0x54ffe800u, 0u}, 0x14000005u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x3607e6ebu, 0u},
    {"v2.vt_pages.pf3.s1_exit_flag", 0x1086c990,
     0x14000005u, {0x5280002du, 0u}, 0x910623f6u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428eedu, 0u},
    {"v2.vt_pages.pf3.s3_entry", 0x1086d534,
     0xb9403be8u, {0x34000068u, 0u}, 0x14000087u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x36000068u, 0u},
    // V2 HGAdaptiveVT::ProcessFeedback PF4 (0x1086ebe8): lift hardcoded 1 VT page/frame cap (this=x26, count=[x26,#0x28c])
    {"v2.vt_pages.pf4.s1_budget", 0x1087020c,
     0x54fffd2cu, {0x35008213u, 0u}, 0x29052bedu, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37008213u, 0u},
    {"v2.vt_pages.pf4.s1_done", 0x10870190,
     0x1400000bu, {0x52800033u, 0xf9409ffau}, 0xf9408ff8u, 2, UFRTerrainVTPatchKind::StaticTwoWords,
     0xf9409ffau, 0xb9428f53u},
    {"v2.vt_pages.pf4.s1_early", 0x10870a00,
     0x2949b3edu, {0x37ffbcf0u, 0u}, 0xb9402feeu, 1, UFRTerrainVTPatchKind::StaticWord,
     0x37ffbc90u, 0u},
    {"v2.vt_pages.pf4.s2_entry", 0x10870ddc,
     0xb400198au, {0x35001973u, 0u}, 0x910ae354u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x37001973u, 0u},
    {"v2.vt_pages.pf4.s2_emit_fast", 0x1087107c,
     0x540000c2u, {0x52800033u, 0u}, 0xf9408ff8u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f53u, 0u},
    {"v2.vt_pages.pf4.s2_emit_free", 0x108710ac,
     0x97cc6738u, {0x52800033u, 0u}, 0xf9408ff8u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f53u, 0u},
    {"v2.vt_pages.pf4.s2_loop", 0x10871100,
     0xb400006au, {0xeb1502dfu, 0x54ffe800u}, 0xb94023e8u, 2, UFRTerrainVTPatchKind::VTPagesGuard,
     0xb9428f4bu, 0x3607e6ebu},
    {"v2.vt_pages.pf4.s1_exit_flag", 0x1087124c,
     0x17ffffcbu, {0x52800033u, 0u}, 0xb94023e8u, 1, UFRTerrainVTPatchKind::StaticWord,
     0xb9428f53u, 0u},
    {"v2.vt_pages.pf4.s3_entry", 0x10871ce0,
     0x34001136u, {0x34000073u, 0u}, 0x14000087u, 1, UFRTerrainVTPatchKind::VTPagesBitBranch,
     0x36000073u, 0u},
};

static constexpr UFRTerrainVTProfile kUFRTerrainVTProfiles[] = {
    {"1.7.2", "0F92770A-6938-397F-A0F2-272E994BA286",
     {0x0f, 0x92, 0x77, 0x0a, 0x69, 0x38, 0x39, 0x7f,
      0xa0, 0xf2, 0x27, 0x2e, 0x99, 0x4b, 0xa2, 0x86},
     kUFRTerrainVTSites172, sizeof(kUFRTerrainVTSites172) / sizeof(kUFRTerrainVTSites172[0]),
     kUFRTerrainVTSectorSorts172,
     sizeof(kUFRTerrainVTSectorSorts172) / sizeof(kUFRTerrainVTSectorSorts172[0])},
};

static inline bool ufr_terrain_vt_config_valid(const UFRTerrainVTConfig& cfg)
{
    return cfg.atlasPerFrame >= 2 && cfg.atlasPerFrame <= 16 &&
           cfg.splatPerFrame >= 4 && cfg.splatPerFrame <= 16 &&
           cfg.backoffMaxShift >= 1 && cfg.backoffMaxShift <= 6 &&
           cfg.vtPagesShift >= 0 && cfg.vtPagesShift <= 5;
}

static inline const UFRTerrainVTProfile* ufr_terrain_vt_find_profile(const uint8_t uuid[16])
{
    if (!uuid) return nullptr;
    for (const auto& profile : kUFRTerrainVTProfiles) {
        if (std::memcmp(profile.uuid, uuid, 16) == 0) return &profile;
    }
    return nullptr;
}

static inline bool ufr_terrain_vt_encode_site(const UFRTerrainVTSite& site,
                                              const UFRTerrainVTConfig& cfg,
                                              uint32_t out[2])
{
    if (!ufr_terrain_vt_config_valid(cfg)) return false;
    out[0] = 0;
    out[1] = 0;
    if (site.kind == UFRTerrainVTPatchKind::AtlasPerFrame ||
        site.kind == UFRTerrainVTPatchKind::SplatPerFrame) {
        if (site.count != 1) return false;
        // 32-bit CCMP Wn, #imm5, #nzcv, cond: opcode mask 0xffe00c10 == 0x7a400800
        if ((site.expected[0] & 0xffe00c10u) != 0x7a400800u) return false;
        int32_t perFrame = (site.kind == UFRTerrainVTPatchKind::AtlasPerFrame)
            ? cfg.atlasPerFrame : cfg.splatPerFrame;
        uint32_t imm5 = (uint32_t)(perFrame - 1);
        if (imm5 > 31u) return false;
        out[0] = (site.expected[0] & ~(0x1fu << 16)) | (imm5 << 16);
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::AtlasPollPerFrame ||
        site.kind == UFRTerrainVTPatchKind::SplatPollPerFrame) {
        if (site.count != 1) return false;
        // 32-bit SUBS WZR, Wn, #imm12 (CMP Wn, #imm12): opcode mask 0xffc0001f == 0x7100001f
        if ((site.expected[0] & 0xffc0001fu) != 0x7100001fu) return false;
        uint32_t perFrame = (uint32_t)((site.kind == UFRTerrainVTPatchKind::AtlasPollPerFrame)
            ? cfg.atlasPerFrame : cfg.splatPerFrame);
        if (perFrame > 0xfffu) return false;
        out[0] = (site.expected[0] & ~(0xfffu << 10)) | (perFrame << 10);
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::BackoffMaxShift) {
        if (site.count != 2) return false;
        // Pair: SUBS WZR, Wn, #imm12 (0x7100001f) + MOVZ Wd, #imm16 (0x52800000)
        if ((site.expected[0] & 0xffc0001fu) != 0x7100001fu) return false;
        if ((site.expected[1] & 0xffe00000u) != 0x52800000u) return false;
        uint32_t shift = (uint32_t)cfg.backoffMaxShift;
        out[0] = (site.expected[0] & ~(0xfffu << 10)) | (shift << 10);
        out[1] = (site.expected[1] & ~(0xffffu << 5)) | (shift << 5);
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::VTPagesGuard) {
        if (site.count != 2) return false;
        // Word 0: 32-bit unsigned-offset LDR Wt, [Xn, #imm12*4] (mask 0xffc00000 == 0xb9400000)
        if ((site.param0 & 0xffc00000u) != 0xb9400000u) return false;
        // Word 1: 32-bit TBZ/TBNZ Wt, #bit, label (mask 0xfe000000 == 0x36000000, b40 in bits [23:19])
        if ((site.param1 & 0xfe000000u) != 0x36000000u) return false;
        uint32_t bit = (uint32_t)cfg.vtPagesShift;
        if (bit > 5u) return false;
        out[0] = site.param0;
        out[1] = (site.param1 & ~(0x1fu << 19)) | (bit << 19);
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::VTPagesBitBranch) {
        if (site.count != 1) return false;
        if ((site.param0 & 0xfe000000u) != 0x36000000u) return false;
        uint32_t bit = (uint32_t)cfg.vtPagesShift;
        if (bit > 5u) return false;
        out[0] = (site.param0 & ~(0x1fu << 19)) | (bit << 19);
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::StaticWord) {
        if (site.count != 1 || site.param0 == 0) return false;
        out[0] = site.param0;
        return true;
    }
    if (site.kind == UFRTerrainVTPatchKind::StaticTwoWords) {
        if (site.count != 2 || site.param0 == 0 || site.param1 == 0) return false;
        out[0] = site.param0;
        out[1] = site.param1;
        return true;
    }
    return false;
}

static inline bool ufr_terrain_vt_window_matches(const uint32_t* words,
                                                 const UFRTerrainVTSite& site)
{
    if (!words || (site.count != 1 && site.count != 2)) return false;
    if (words[0] != site.expectedBefore) return false;
    for (uint8_t i = 0; i < site.count; ++i) {
        if (words[1 + i] != site.expected[i]) return false;
    }
    return words[1 + site.count] == site.expectedAfter;
}

// Exact target indirection level formula matching HGTerrainManager V2 ProcessFeedback (0x108699ec..0x10869a78).
static inline uint8_t ufr_terrain_vt_sector_target_level(int dx, int dz, int subX, int subZ)
{
    int rx = subX - dx * 64 - 32;
    int rz = subZ - dz * 64 - 32;
    int ax = dx < 0 ? -dx : dx;
    int az = dz < 0 ? -dz : dz;
    int cheb = ax > az ? ax : az;
    float dist = std::sqrt((float)(rx * rx + rz * rz));
    float scale = (float)(1u << cheb) * 0.65f * 0.03125f;
    float val = dist * scale;
    if (val < 1.0f) val = 1.0f;
    float lg = std::log2(val) - 1.1920928955078125e-07f;
    int w8 = (int)std::floor(lg + 0.5f);
    if (w8 > 8) return 0u;
    int lvl = 8 - w8;
    return (uint8_t)(lvl < 0 ? 0 : (lvl > 8 ? 8 : lvl));
}

struct UFRTerrainVTSectorBoundsTable {
    uint8_t minTarget[256];
    uint8_t maxTarget[256];
    uint16_t dist2[256];
};

static inline const UFRTerrainVTSectorBoundsTable& ufr_terrain_vt_sector_bounds()
{
    static const UFRTerrainVTSectorBoundsTable table = [] {
        UFRTerrainVTSectorBoundsTable t{};
        for (int idx = 0; idx < 256; ++idx) {
            int dx = (idx & 0xf) - 8;
            int dz = (idx >> 4) - 8;
            int cx = dx * 64 + 32;
            int cz = dz * 64 + 32;
            int nearX = cx < 0 ? 0 : (cx > 63 ? 63 : cx);
            int nearZ = cz < 0 ? 0 : (cz > 63 ? 63 : cz);
            int farX = (std::abs(63 - cx) >= std::abs(cx)) ? 63 : 0;
            int farZ = (std::abs(63 - cz) >= std::abs(cz)) ? 63 : 0;
            t.minTarget[idx] = ufr_terrain_vt_sector_target_level(dx, dz, farX, farZ);
            t.maxTarget[idx] = ufr_terrain_vt_sector_target_level(dx, dz, nearX, nearZ);
            t.dist2[idx] = (uint16_t)(dx * dx + dz * dz);
        }
        return t;
    }();
    return table;
}

// Strict weak ordering key for the 256 sectors in V2 ProcessFeedback's indirection upgrade loop:
// - Tier 0: level > minTarget (downgrades ALWAYS first, largest & farthest blocks freed first)
// - Tier 1: core 3x3 around camera (dist2 <= 2, 192m x 192m) needing upgrade, level ASC then dist2 ASC
//           (keeps all 9 visible camera sectors ahead of the GPU's 8-frame mip ladder from frame 1)
// - Tier 2: outer rings needing upgrade, dist2 ASC then level DESC
// - Tier 3: non-empty settled sectors
// - Tier 4: empty (entry == 0) ALWAYS last (engine loop stops on first entry == 0)
static inline uint64_t ufr_terrain_vt_sector_sort_key(uint8_t idx, uint32_t entry)
{
    if (entry == 0u) return (4ull << 48) | (uint64_t)idx;
    const auto& tbl = ufr_terrain_vt_sector_bounds();
    uint32_t lvl = (entry >> 20) & 0x3ffu;
    uint32_t d2 = tbl.dist2[idx];
    if (lvl > tbl.minTarget[idx]) {
        uint64_t invLvl = (lvl < 1024u) ? (1023u - lvl) : 0u;
        uint64_t invD2 = (d2 < 256u) ? (255u - d2) : 0u;
        return (0ull << 48) | (invLvl << 32) | (invD2 << 16) | (uint64_t)idx;
    }
    if (d2 <= 2u && lvl < tbl.maxTarget[idx]) {
        return (1ull << 48) | ((uint64_t)lvl << 32) | ((uint64_t)d2 << 16) | (uint64_t)idx;
    }
    if (lvl < tbl.maxTarget[idx]) {
        uint64_t invLvl = (lvl < 1024u) ? (1023u - lvl) : 0u;
        return (2ull << 48) | ((uint64_t)d2 << 32) | (invLvl << 16) | (uint64_t)idx;
    }
    uint64_t invLvl = (lvl < 1024u) ? (1023u - lvl) : 0u;
    return (3ull << 48) | (invLvl << 32) | ((uint64_t)d2 << 16) | (uint64_t)idx;
}

static inline void ufr_terrain_vt_sort_sectors(uint8_t* indices, size_t count,
                                               const uint32_t* indirectionMap)
{
    if (!indices || !indirectionMap || count <= 1u) return;
    std::sort(indices, indices + count, [indirectionMap](uint8_t a, uint8_t b) {
        return ufr_terrain_vt_sector_sort_key(a, indirectionMap[a]) <
               ufr_terrain_vt_sector_sort_key(b, indirectionMap[b]);
    });
}

static std::atomic<uint64_t> g_ufrTerrainVTSectorSortCalls{0};

#ifndef UFR_TERRAIN_VT_PATCH_TESTING

#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <vector>

static bool g_ufrTerrainVTInitialized = false;

static bool ufr_terrain_vt_read_image_uuid(const struct mach_header* header, uint8_t outUuid[16])
{
    if (!header || header->magic != MH_MAGIC_64) return false;
    const auto* h64 = (const struct mach_header_64*)header;
    const uint8_t* cursor = (const uint8_t*)(h64 + 1);
    const uint8_t* end = cursor + h64->sizeofcmds;
    for (uint32_t i = 0; i < h64->ncmds && cursor + sizeof(struct load_command) <= end; ++i) {
        const auto* cmd = (const struct load_command*)cursor;
        if (cmd->cmdsize < sizeof(struct load_command) || cursor + cmd->cmdsize > end) return false;
        if (cmd->cmd == LC_UUID && cmd->cmdsize >= sizeof(struct uuid_command)) {
            const auto* u = (const struct uuid_command*)cursor;
            std::memcpy(outUuid, u->uuid, 16);
            return true;
        }
        cursor += cmd->cmdsize;
    }
    return false;
}

static const struct mach_header* ufr_terrain_vt_find_unity_image(uintptr_t& outBase)
{
    outBase = 0;
    uint32_t count = _dyld_image_count();
    for (uint32_t i = 0; i < count; ++i) {
        const char* name = _dyld_get_image_name(i);
        if (!name || !std::strstr(name, "/UnityFramework.framework/UnityFramework")) continue;
        const struct mach_header* header = _dyld_get_image_header(i);
        if (!header || header->magic != MH_MAGIC_64) continue;
        outBase = (uintptr_t)header;
        return header;
    }
    return nullptr;
}

static NSString* ufr_terrain_vt_format_uuid(const uint8_t uuid[16])
{
    return [NSString stringWithFormat:
        @"%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
        uuid[0], uuid[1], uuid[2], uuid[3], uuid[4], uuid[5], uuid[6], uuid[7],
        uuid[8], uuid[9], uuid[10], uuid[11], uuid[12], uuid[13], uuid[14], uuid[15]];
}

static void* g_ufrTerrainVTSectorSortOrig[4] = {};

__attribute__((noinline))
static void ufr_terrain_vt_sector_sort_hook(uint8_t* first, uint8_t* last,
                                            const uint32_t* const* const* mapPtrPtr,
                                            ptrdiff_t len, uint8_t* /*buf*/, ptrdiff_t /*bufLen*/)
{
    if (!first || !last || !mapPtrPtr || !*mapPtrPtr || !**mapPtrPtr ||
        len <= 1 || (last - first) != len) {
        return;
    }
    const uint32_t* indirectionMap = **mapPtrPtr;
    ufr_terrain_vt_sort_sectors(first, (size_t)len, indirectionMap);
    g_ufrTerrainVTSectorSortCalls.fetch_add(1u, std::memory_order_relaxed);
}

static void ufr_terrain_vt_write_status(const char* gate, const UFRTerrainVTConfig& cfg,
                                        const char* version, NSString* uuidStr,
                                        NSArray* siteRows, size_t patchedCount, size_t totalSites,
                                        size_t sortHooksApplied = 0, size_t sortHooksTotal = 0)
{
    NSDictionary* record = @{
        @"schema": @"ufr-terrain-vt-patch-v1",
        @"pid": @(getpid()),
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
        @"enabled": @(cfg.enabled),
        @"gate": [NSString stringWithUTF8String:gate ?: "unknown"],
        @"version": version ? [NSString stringWithUTF8String:version] : (id)[NSNull null],
        @"uuid": uuidStr ?: (id)[NSNull null],
        @"atlasPerFrame": @(cfg.atlasPerFrame),
        @"splatPerFrame": @(cfg.splatPerFrame),
        @"backoffMaxShift": @(cfg.backoffMaxShift),
        @"backoffMaxFrames": @(1 << cfg.backoffMaxShift),
        @"vtPagesShift": @(cfg.vtPagesShift),
        @"vtPagesPerFrame": @(1 << cfg.vtPagesShift),
        @"sectorSortPriority": @(cfg.sectorSortPriority),
        @"sectorSortHooksApplied": @(sortHooksApplied),
        @"sectorSortHooksTotal": @(sortHooksTotal),
        @"patchedCount": @(patchedCount),
        @"totalSites": @(totalSites),
        @"sites": siteRows ?: @[],
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:record
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory()
        stringByAppendingPathComponent:@"ufr-terrain-vt-patch.status.json"];
    [data writeToFile:path atomically:YES];
}

static void ufr_terrain_vt_initialize(void)
{
    if (g_ufrTerrainVTInitialized) return;
    g_ufrTerrainVTInitialized = true;

    UFRTerrainVTConfig cfg{};
    cfg.enabled = !cfg_observe() && cfg_integer("UFR_TERRAIN_VT_FAST", 1, 0, 1) != 0;
    cfg.atlasPerFrame = cfg_integer("UFR_TERRAIN_VT_ATLAS_PER_FRAME", 12, 2, 16);
    cfg.splatPerFrame = cfg_integer("UFR_TERRAIN_VT_SPLAT_PER_FRAME", 12, 4, 16);
    cfg.backoffMaxShift = cfg_integer("UFR_TERRAIN_VT_BACKOFF_MAX_SHIFT", 6, 1, 6);
    cfg.vtPagesShift = cfg_integer("UFR_TERRAIN_VT_PAGES_SHIFT", 4, 0, 5);
    cfg.sectorSortPriority = cfg_integer("UFR_TERRAIN_VT_SECTOR_SORT", 1, 0, 1) != 0;

    if (!cfg.enabled) {
        ULog("[TERRAIN-VT] disabled by config/observeOnly");
        ufr_terrain_vt_write_status("disabled", cfg, nullptr, nil, @[], 0, 0);
        return;
    }

#if !defined(__arm64__)
    ULog("[TERRAIN-VT] unsupported architecture");
    ufr_terrain_vt_write_status("unsupported-arch", cfg, nullptr, nil, @[], 0, 0);
    return;
#else
    uintptr_t unityBase = 0;
    const struct mach_header* header = ufr_terrain_vt_find_unity_image(unityBase);
    if (!header || !unityBase) {
        ULog("[TERRAIN-VT] UnityFramework image not found; skipped");
        ufr_terrain_vt_write_status("image-not-found", cfg, nullptr, nil, @[], 0, 0);
        return;
    }

    uint8_t uuid[16] = {};
    if (!ufr_terrain_vt_read_image_uuid(header, uuid)) {
        ULog("[TERRAIN-VT] UnityFramework LC_UUID unreadable; skipped");
        ufr_terrain_vt_write_status("uuid-unreadable", cfg, nullptr, nil, @[], 0, 0);
        return;
    }
    NSString* uuidStr = ufr_terrain_vt_format_uuid(uuid);
    const UFRTerrainVTProfile* profile = ufr_terrain_vt_find_profile(uuid);
    if (!profile) {
        ULog("[TERRAIN-VT] UnityFramework UUID=%s not in verified profile table; skipped",
             uuidStr.UTF8String);
        ufr_terrain_vt_write_status("unsupported-uuid", cfg, nullptr, uuidStr, @[], 0, 0);
        return;
    }

    // All-or-nothing pre-validation: verify every site's protection and 3..4 instruction window
    // before modifying any byte in UnityFramework.
    struct PlannedWrite {
        void* addr;
        uint32_t replacement[2];
    };
    std::vector<PlannedWrite> plan(profile->siteCount);
    NSMutableArray* siteRows = [NSMutableArray arrayWithCapacity:profile->siteCount];

    for (size_t i = 0; i < profile->siteCount; ++i) {
        const auto& site = profile->sites[i];
        void* addr = (void*)(unityBase + site.offset);
        void* windowAddr = (void*)(unityBase + site.offset - 4);
        size_t windowBytes = (size_t)(site.count + 2) * sizeof(uint32_t);
        std::vector<UFRRegion> regions;
        bool execOk = ufr_regions(windowAddr, windowBytes, regions);
        for (const auto& r : regions) {
            if (!(r.protection & VM_PROT_EXECUTE)) execOk = false;
        }
        uint32_t words[4] = {};
        if (execOk) std::memcpy(words, windowAddr, windowBytes);
        bool match = execOk && ufr_terrain_vt_window_matches(words, site);
        uint32_t encoded[2] = {};
        bool encOk = match && ufr_terrain_vt_encode_site(site, cfg, encoded);
        if (!encOk) {
            ULog("[TERRAIN-VT] precheck failed site=%s offset=0x%llx exec=%d match=%d "
                 "observed=[0x%08x,0x%08x,0x%08x,0x%08x]",
                 site.name, (unsigned long long)site.offset, execOk, match,
                 words[0], words[1], words[2], words[3]);
            [siteRows addObject:@{
                @"name": [NSString stringWithUTF8String:site.name],
                @"offset": [NSString stringWithFormat:@"0x%llx", (unsigned long long)site.offset],
                @"status": execOk ? @"opcode-mismatch" : @"region-invalid",
            }];
            ufr_terrain_vt_write_status("precheck-failed", cfg, profile->version, uuidStr,
                                        siteRows, 0, profile->siteCount);
            return;
        }
        plan[i].addr = addr;
        plan[i].replacement[0] = encoded[0];
        plan[i].replacement[1] = encoded[1];
    }

    size_t applied = 0;
    for (size_t i = 0; i < profile->siteCount; ++i) {
        const auto& site = profile->sites[i];
        bool ok = patch_code_bytes(plan[i].addr, plan[i].replacement, (int)site.count);
        uint32_t readback[2] = {};
        if (ok) std::memcpy(readback, plan[i].addr, (size_t)site.count * sizeof(uint32_t));
        bool verified = ok && std::memcmp(readback, plan[i].replacement,
                                          (size_t)site.count * sizeof(uint32_t)) == 0;
        if (!verified) {
            ULog("[TERRAIN-VT] write/readback failed at %s (0x%llx); rolling back %zu sites",
                 site.name, (unsigned long long)site.offset, applied);
            for (size_t j = 0; j < applied; ++j) {
                patch_code_bytes(plan[j].addr, profile->sites[j].expected,
                                 (int)profile->sites[j].count);
            }
            [siteRows addObject:@{
                @"name": [NSString stringWithUTF8String:site.name],
                @"offset": [NSString stringWithFormat:@"0x%llx", (unsigned long long)site.offset],
                @"status": @"write-failed",
            }];
            ufr_terrain_vt_write_status("write-failed-rolled-back", cfg, profile->version,
                                        uuidStr, siteRows, 0, profile->siteCount);
            return;
        }
        ++applied;
        NSString* beforeHex = site.count == 2
            ? [NSString stringWithFormat:@"0x%08x,0x%08x", site.expected[0], site.expected[1]]
            : [NSString stringWithFormat:@"0x%08x", site.expected[0]];
        NSString* afterHex = site.count == 2
            ? [NSString stringWithFormat:@"0x%08x,0x%08x", readback[0], readback[1]]
            : [NSString stringWithFormat:@"0x%08x", readback[0]];
        [siteRows addObject:@{
            @"name": [NSString stringWithUTF8String:site.name],
            @"offset": [NSString stringWithFormat:@"0x%llx", (unsigned long long)site.offset],
            @"before": beforeHex,
            @"after": afterHex,
            @"verified": @YES,
        }];
    }

    size_t sortHooksApplied = 0;
    size_t sortHooksTotal = cfg.sectorSortPriority ? profile->sectorSortSiteCount : 0u;
    if (cfg.sectorSortPriority && profile->sectorSortSites && profile->sectorSortSiteCount <= 4u) {
        for (size_t i = 0; i < profile->sectorSortSiteCount; ++i) {
            const auto& ss = profile->sectorSortSites[i];
            void* target = (void*)(unityBase + ss.offset);
            std::vector<UFRRegion> regions;
            bool execOk = ufr_regions(target, sizeof(kUFRTerrainVTSectorSortPrologue), regions);
            for (const auto& r : regions) {
                if (!(r.protection & VM_PROT_EXECUTE)) execOk = false;
            }
            bool match = execOk &&
                std::memcmp(target, kUFRTerrainVTSectorSortPrologue,
                            sizeof(kUFRTerrainVTSectorSortPrologue)) == 0;
            bool installed = match && ufr_trace_entry(target, (void*)ufr_terrain_vt_sector_sort_hook,
                                                      &g_ufrTerrainVTSectorSortOrig[i], ss.name);
            if (installed) {
                ++sortHooksApplied;
            } else {
                ULog("[TERRAIN-VT] sector sort hook skipped site=%s offset=0x%llx exec=%d match=%d",
                     ss.name, (unsigned long long)ss.offset, execOk, match);
            }
            [siteRows addObject:@{
                @"name": [NSString stringWithUTF8String:ss.name],
                @"offset": [NSString stringWithFormat:@"0x%llx", (unsigned long long)ss.offset],
                @"kind": @"sector-sort-hook",
                @"verified": @(installed),
            }];
        }
    }

    ULog("[TERRAIN-VT] applied %zu/%zu sites + %zu/%zu sector-sort hooks on UnityFramework %s (%s): "
         "atlas=%d/frame splat=%d/frame backoffMaxShift=%d (max %d frames) vtPages=%d/frame",
         applied, profile->siteCount, sortHooksApplied, sortHooksTotal,
         profile->version, uuidStr.UTF8String,
         cfg.atlasPerFrame, cfg.splatPerFrame, cfg.backoffMaxShift, 1 << cfg.backoffMaxShift,
         1 << cfg.vtPagesShift);
    ufr_terrain_vt_write_status("applied", cfg, profile->version, uuidStr,
                                siteRows, applied, profile->siteCount,
                                sortHooksApplied, sortHooksTotal);
#endif
}

#endif // !UFR_TERRAIN_VT_PATCH_TESTING
