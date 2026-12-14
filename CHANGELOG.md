# Changelog

All notable changes to **Endfield PlayCover PC Plugin** are documented in this file.

## [2026-12-14] — Final PlayCover Wrap-Up Milestone (Endfield 1.7.2)

> With the official native macOS version of *Arknights: Endfield* launching soon, this release marks the feature-complete wrap-up of the PlayCover Mac Catalyst plugin.

### Added
- **C++ OnePassDeferred MetalFX Temporal Graft + Linked Zero-Copy MetalFX Frame Generation**: Production MetalFX Temporal upscaling with 9 render-scale tiers (`50%–100%`), post-tonemap FidelityFX RCAS sharpening, zero-copy color & motion-vector handoff to MetalFX FI (`60→120 Hz`), overload guard, and low-latency telemetry (`UFRCPPTemporalGraft.hpp`, `tools/UFRGameFrameBridge.hpp`, `tools/UFROffscreenPresent.hpp`).
- **Character Snow V3 RT Dual-Stream (`UFR_CHAR_SNOW_RT_BINDPOSE=1`)**: Upgraded all 112 character snow vertex shaders (`UFRCharacterSnowShaders.bin`, `tools/upgrade_character_snow_dual_stream.py`) and added a zero-copy `HGMeshSkinning.compute` Bind-Pose vertex buffer tracker (`UFRCharacterSnowShadow.hpp`), resolving broken character snow attachment under Hardware Ray Tracing with Metal API Validation GPU equivalence tests (`tests/character-snow-rt-dual-stream.sh`).
- **Volumetric Fog `4×4×4` Threadgroup Optimization (`UFR_VOLFOG_TG_OPT=1`)**: Lossless `8×8×1 → 4×4×4` dispatch reshape gated by 4-factor identity matching (SHA-256 metallib + PSO + 3D layout + dispatch shape) for `MTLB_04766` (`UFRNativeRenderOpt.hpp`).
- **90 FPS Frame Rate Cap & ProMotion Absolute-Deadline Pacer (`UFR_PACED_FPS_LIMITER=1`)**: Added `90 FPS` to the in-game PC settings dropdown (`0 / 30 / 60 / 90 / 120 FPS`) and implemented `UFRFramePacing::AbsoluteDeadlinePacer` to keep ProMotion `CADisplayLink` at native refresh rate and eliminate 60 FPS 48Hz/40Hz downshifts; fixed `ForegroundDisplayLinkFPS` so a 60 FPS in-game limit no longer caps active `60→120 Hz` FG output (`UFRFramePacingPolicy.hpp`, `UFRMetalProbe.hpp`, `UnityFPSResolutionUnlocker.mm`).
- **FG Latency Decoupling Controls**: Added opt-in `UFR_FG_INFLIGHT_MODE=1` (`gpu_producer`) decoupling producer in-flight credit from `SlotLease` texture lifetime alongside `UFR_FG_PACER_LEAD` (`tools/UFROffscreenPresent.hpp`, `tools/UFRFrameGenController.hpp`).
- **Zero-Overhead Production Probe Mode & Hardware Profilers**: Separated pure diagnostic Metal audits (`UFR_MTL_AUDIT=0`) and lock-free/thread-local hot-path fast filters (`UFR_MTL_FAST_HOOKS=1`) from functional Metal hooks; added opt-in unified same-frame CPU/GPU pipeline timeline (`UFRPipelineTimeline.hpp`, `UFR_PIPELINE_TIMELINE`) and extended hardware stage-boundary GPU pass profiler (`UFRRTAudit.hpp`, `UFR_RT_AUDIT`).

### Verified & Archived (Default OFF)
- Completed 127,140-frame live cross-frame TLAS diagnostics (`UFR_RT_TLAS_DIAG`) and A1→B→A2 `useResources:` deduplication ablation (`UFR_RT_USERESOURCES_DEDUP`); formally closed both tracks as default `0` due to Unity heap aliasing (97.94% same-offset reuse) and zero net CPU/FPS gain.

---

## [Unreleased]

### Added
- Official GNU GPL-3.0 license, `CONTRIBUTING.md`, `SECURITY.md`, `CODE_OF_CONDUCT.md`, and GitHub issue/PR templates.
- User-facing English `README.md` with 14-language localized editions matching *Arknights: Endfield*'s official in-game languages (`docs/i18n/`).
- Dedicated English [Technical Reference](docs/TECHNICAL_REFERENCE.md) for environment variables, Metal diagnostics, and DualSense internals.

### Changed
- Standardized source code comments to English across the repository and added missing module/function documentation.
- Removed hardcoded machine-specific paths across source files, tools, tests, and documentation.

---

## [2026-12-03] — Endfield 1.7.2 Graphics, Snow & Stability

### Added
- Support for Endfield 1.7.2 CSM 2048/4096 shadow resolution tiers and multi-slot Actor LOD0 brow material upgrades (`51545f1`).
- Validated PC-style character snow textures and paired Metal shaders (`a5cff54`).
- PC adaptive trigger config restoration via C++ hints and Rewired trigger hooks (`2ae9a8f`).

### Fixed
- Hardened character snow and application exit lifecycle handling (`51545f1`).

---

## [2026-12-02] — MetalFX Temporal RCAS, 14-Language UI & Startup Polish

### Added
- MetalFX Temporal HDR FidelityFX RCAS sharpening (`UFRMetalFXSharpen.hpp`) and 120% supersampling tier (`4f8e07b`).
- Steam PC-aligned graphics settings sort order with MetalFX slots and live 14-language localization synced with `Beyond.I18n.I18nUtils.get_curEnvLang()` (`4f8e07b`).

### Fixed
- Fixed settings-open fullscreen bounce, persisted startup fullscreen with Mac Catalyst active-window settle guard, and corrected legacy `libUnityDesktopMode.dylib` pointer offset (`4f8e07b`).
- Optimized plugin startup time via async disk SHA-256 and coarse-stride ARM64 trampoline allocation (`4f8e07b`).

---

## [2026-11-27 – 2026-12-01] — Live MetalFX Frame Generation, Actor LOD0 & Terrain VT

### Added
- Live MetalFX Frame Generation on Endfield 1.7.2 with offscreen RGBA8 composite support for FX + FG (`36c74b0`, `7da680d`).
- Background execution continuity and configurable background frame-rate limiting (`7da680d`).
- Actor LOD0 upgrade pipeline, PC scene features / volumetric fog unlock, and 2K/1K relative MetalFX resolutions (`3230bfd`).
- Terrain Virtual Texture (VT) streaming sector-priority acceleration (`709a30e`, `c0fab8f`).
- PC custom cursor porting with runtime drift and override protection (`e17416e`).

### Fixed
- Kept Frame Generation active during 3D cutscenes, occluded launches, and manual re-enable (`5580ddd`).
- Restored DualSense Wwise feedback and PC-aligned speaker output on Endfield 1.7.2 (`14f33e9`, `1ca0ae3`).
- Disabled GPU HUD by default and added automatic pruning for `.ufr-backups/installed-*` (`c0fab8f`).

---

## [2026-11-24 – 2026-11-25] — PC Settings UI, SceneLOD Streaming & DualSense

### Added
- Native-style PC graphics settings dropdown polish and PC streaming/NPC visibility alignment (`53ed7b4`).
- Official Streaming SceneLOD distant-model fix and PC/Metal settings alignment (`e708c25`).
- PC `Init.bnk` DualSense haptics port, PS5 controller button icons, and Lua GC guard (`ed18e09`).

---

## [2026-10-25] — Initial Public Baseline

### Added
- Initial Mac Catalyst plugin architecture for *Arknights: Endfield* (`com.gryphline.endfield.ios`): 120 FPS unlock, native resolution / MetalFX Spatial path, Metal hardware Ray Tracing (`boot.config` + MSL 2.4 upgrade), RuntimeQuality highest-tier selection, texture mip/budget controls, DualSense USB/Bluetooth HID + Wwise Motion PCM bridge, Discord Rich Presence, and native SwiftUI launcher (`4d2490e`, `a8f83fe`).
