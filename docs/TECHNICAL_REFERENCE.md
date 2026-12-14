# Technical Reference

This document preserves the detailed configuration keys, runtime architecture notes, diagnostic workflows, and verification commands for **Endfield PlayCover PC Plugin** (`libUnityFPSResolutionUnlocker.dylib` and companion `libUFRResolutionGuard.dylib`).

For a quick user overview and installation guide, see the [main README](../README.md).

---

## 1. Repository Layout & Build Artifacts

The Git repository tracks source code, build/install scripts, configuration presets (`configs/`), regression test suites (`tests/`), helper tools (`tools/`), native launcher sources (`launcher/`), and compact documentation/evidence (`docs/`, `validation/`).

Excluded from Git via `.gitignore`:
- Compiled binaries (`*.dylib`), GPU traces (`*.gputrace`), and local backups (`.ufr-backups/`)
- Optional large local PC texture payloads (`UFRPCTextures.part*.bin`) — see [artifacts.md](artifacts.md)
- PlayCover game bundles, `.ipa`/`.chk` extracts, and local reverse-engineering workspaces (`analysis/`, `tools/il2cppdumper/bin/`)

### Build & Install Targets

```bash
# Main Mac Catalyst arm64 dylib (platform=6, min iOS 15.0 Mac Catalyst, -Wall -Wextra -Werror)
./build.sh
./install.sh

# Companion resolution / input-scale guard plugin
./build-resolution-guard.sh
./install-resolution-guard.sh

# Native SwiftUI launcher app (macOS 14+)
./build-launcher.sh
```

Default install target:
```text
~/Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app/Frameworks/UserPlugins/libUnityFPSResolutionUnlocker.dylib
```

`build.sh` compiles into an isolated temporary directory, verifies strict ad-hoc signing (`codesign --verify --strict`), atomically replaces the output dylib, and records source and binary SHA-256 digests in `build-manifest.json`. `install.sh` checks `build.sh --source-sha` and `dylibSHA256` against `build-manifest.json`, backs up any existing dylib into `.ufr-backups/installed-*` (automatically pruning beyond the 2 most recent backups), preserves any existing legacy `libUnityDesktopMode.dylib`, and sets up Discord IPC symlinks inside the sandboxed container `tmp/`.

---

## 2. Configuration Reference (`ufr-config.json` & Environment Variables)

Configuration is loaded once at plugin initialization. Environment variables take precedence over JSON. The JSON configuration path is:

```text
~/Library/Containers/com.gryphline.endfield.ios/Data/tmp/ufr-config.json
```

Top-level JSON must be an object with numeric or string values. Invalid, NaN, or out-of-range numeric values fall back to safe defaults. Restart the game completely after editing configuration.

| Key | Default | Description |
|---|---|---|
| `UFR_FPS` | `120` | Foreground target frame rate (`1`–`240`). |
| `UFR_BACKGROUND_FPS` | `0` | Unfocused target frame rate cap (`1`–`240`; `0` disables). Pauses Frame Generation and sets vSync `0` while unfocused. |
| `UFR_VSYNC` | `0` | Unity `QualitySettings.vSyncCount` (`0`–`4`). |
| `UFR_DELAY` | `1.5` | Earliest wait before polling IL2CPP readiness (`1.5`–`60` s); also waits for corlib and Unity main thread registration. |
| `UFR_OBSERVE_ONLY` | `0` | When `1`, skips FPS, vSync, RT forcing, texture forcing, and HID hooks; keeps read-only entry/Metal observation active. |
| `UFR_RT` | `1` | Master toggle for ray tracing logic (`0` disables RT discovery, hooks, and tracing). |
| `UFR_RT_FORCE` | `1` | Forces the three validated RT boolean entry points (`0` observes only). |
| `UFR_RT_TRACE` | `1` | Traces quality component ARM64 entry points. |
| `UFR_RT_CODE` | `1` | When `0`, disables all Unity ARM64 instruction patching while keeping address/Metal observation. |
| `UFR_RT_MSL` | `0` | Upgrades Metal shader compilation options from `< 2.4` to MSL `2.4` only when shader source contains `metal_raytracing` and `intersection_query` and device supports hardware RT. |
| `UFR_SHADER_DUMP` | `0` | Dumps up to 16 failed Metal shader sources (max 4 MiB each) into container `tmp/`. |
| `UFR_MTL` | `1` | Master Metal hook layer switch (`0` disables Metal discovery hooks except standalone `UFR_RT_MSL=1`). |
| `UFR_MTL_AUDIT` | `1` | Pure diagnostic Metal audit probes (per-pass shape stats, per-draw counters, per-CB `addCompletedHandler:`). Set `0` in production (`configs/max-quality.json`) for a true zero-overhead off path while keeping all functional features (Temporal, FG, Snow V3, VolFog) active. |
| `UFR_MTL_FAST_HOOKS` | `1` | Lock-free / thread-local hot-path fast filters for Character Snow, Temporal Graft, PC Texture Draw, and UI Alpha hooks (semantically identical). |
| `UFR_CPP_TEMPORAL_GRAFT` | `1` | Enables C++ OnePassDeferred MetalFX Temporal Graft when MetalFX Temporal mode is selected (with post-tonemap RCAS sharpening and zero-copy FG handoff). |
| `UFR_CPP_TEMPORAL_FG_LINK_SCALER` | `1` | Links MetalFX Temporal Scaler with MetalFX Frame Interpolation for shared history/motion-vector processing. |
| `UFR_FG` | `0` | MetalFX Frame Generation mode (`0` off, `1`/`2` product FG on macOS 27+; also controllable live via in-game UI). |
| `UFR_FG_PRODUCER_FPS` | `60` | Frame Generation source producer target FPS (`30`–`90`; 2x output grid up to 120 Hz). |
| `UFR_FG_MAX_INFLIGHT` | `2` | Bounded in-flight source cap (`1`–`3`, or `off`) for FG backpressure control. |
| `UFR_FG_INFLIGHT_MODE` | `0` | In-flight credit accounting (`0`=`slot_borrowed` legacy; `1`=`gpu_producer` decouples producer credit release at `gameCB` GPU completion while `SlotLease` still holds the texture until `realPresentCB` finishes). |
| `UFR_FG_PACER_LEAD` | auto (`2.0` @ 120 Hz) | Opt-in FG Pacer submission lead in output refresh periods (`1.0`–`2.5`; `1.0` reduces WindowServer buffering latency at 120 Hz). |
| `UFR_FG_SYNC_DISPLAYLINK` | `1` | Syncs foreground `CADisplayLink` refresh rate with active 2x FG output cadence (not clamped by a 60 FPS in-game limit). |
| `UFR_PACED_FPS_LIMITER` | `1` | Keeps `CADisplayLink` at active screen max Hz on ProMotion displays and paces sub-native FG OFF caps (`30`/`60`/`90` FPS) via monotonic `presentDrawable:atTime:` deadlines with zero-drift overload recovery. |
| `UFR_CHAR_SNOW_RT_BINDPOSE` | `1` | Enables Character Snow V3 RT Dual-Stream (`HGMeshSkinning.compute` zero-copy Bind-Pose buffer bridge for Hardware Ray Tracing compatibility). |
| `UFR_VOLFOG_TG_OPT` | `1` | Lossless `8×8×1 → 4×4×4` threadgroup reshape for 4-factor verified `MTLB_04766` Volumetric Fog Light Scattering + Temporal compute shader. |
| `UFR_PIPELINE_TIMELINE` | `0` | Opt-in read-only unified same-frame CPU/GPU pipeline timeline (`tmp/ufr-pipeline-timeline.json`); zero GPU stalls and zero overhead when `0`. |
| `UFR_RT_AUDIT` | `0` | Opt-in hardware stage-boundary `MTLCounterSampleBuffer` per-pass GPU profiler (`1` lightweight / `2` detailed → `tmp/ufr-rt-audit.status.json`). |
| `UFR_RT_TLAS_REFIT` / `UFR_RT_TLAS_DIAG` / `UFR_RT_USERESOURCES_DEDUP` | `0` | Archived experimental RT switches; proven non-beneficial on Endfield 1.7.2 (Unity heap aliasing / zero net CPU gain) — keep `0`. |
| `UFR_DEV` | `1` | Logs Unity device capability and version info. |
| `UFR_SAMPLE_SECONDS` | `20` | Background diagnostic sampling interval (`1`–`3600` s). |
| `UFR_CAPTURE` | `0` | Enables manual and optional delayed Metal GPU capture (`.gputrace`). Requires `MTL_CAPTURE_ENABLED=1` in process environment. |
| `UFR_CAPTURE_AFTER` | unset | Optional delay in seconds (`0`–`86400`) before automatic capture trigger. |
| `UFR_CAPTURE_SECONDS` | `1` | GPU capture duration (`0.05`–`10` s). |
| `UFR_CAPTURE_PATH` | auto | Custom `.gputrace` output path; existing files are never overwritten. |
| `UFR_TEXTURE` | `0` | `0` off; `1` observe textures only; `2` force highest available mip levels. |
| `UFR_TEXTURE_CODE` | `1` | Enables texture tier / setter ARM64 hooks (also gated by `UFR_RT_CODE=1`). |
| `UFR_TEXTURE_BUDGET_MB` | `2048` | Minimum streaming texture memory budget (`0`–`16384` MB; never lowers an already higher game budget). |
| `UFR_TEXTURE_FORCE_ALL` | `0` | Sets `Texture.streamingTextureForceLoadAll=true` when `UFR_TEXTURE=2` (increases memory and I/O). |
| `UFR_PC_TEXTURE_EXTERNAL` | `0` | Experimental Unity external-texture wrapper for local PC packs; keep `0` for Catalyst scene-transition stability. |
| `UFR_UI` | `0` | Bounded read-only `Beyond.UI.UIImage` observer writing to `ufr-ui.status.json`. |
| `UFR_QUALITY` | `2` | `0` off; `1` observe `RuntimeQuality.QualityManager`; `2` select highest verified compiled quality tier (`ExHigh`/`Ultra`/`VeryHigh`). |
| `UFR_PRECISION` | `2` | `0` off; `1` observe internal render scale; `2` lock `HGCamera` / TAAU scale up to `1.2` and prevent dynamic downscaling while keeping Unity DPI/buffer floor at `1.0`. |
| `UFR_METALFX` | `0` | `0` follow game/UI preference; `1` plugin MetalFX Spatial path; `2` MetalFX Temporal with synchronized descriptor range & RCAS sharpen support. |
| `UFR_METALFX_INPUT_SCALE` | `0.75` | Spatial scene input scale (`0.5`–`1.0`) while keeping native drawable output. |
| `UFR_METALFX_OUTPUT` | `0` | Read-only output geometry audit (requires `UFR_METALFX=1`). |
| `UFR_DISTANCE` | `2` | `0` off; `1` observe; `2` maintain Unity LOD, CSM, shader LOD=500, streaming, and HG LOD bias caps. |
| `UFR_EFFECTS` | `0` | `0` mobile defaults; `1` safe tier; `2` request GTAO, Contact Shadows, and full-res HDPLS via `SettingParameter` wrappers. |
| `UFR_SSR` | `0` | SSR request toggle. **Keep `0` in daily presets**: enabling SSR on Catalyst causes delayed crashes on scene exit. |
| `UFR_SSR_UNSAFE_EXPERIMENT` | `0` | Must be set alongside `UFR_SSR=1` to run isolated SSR crash experiments. |
| `UFR_SSR_SAMPLES` | `64` | SSR ray-march sample floor (`16`–`128`) when effects tier `2` is active. |
| `UFR_CSM_QUALITY` | `2` | `0` keeps 80m baseline; `1` requests 2048 tile / 160m (4096² atlas); `2` requests 4096 tile / 240m (8192² atlas). |
| `UFR_HG_SCENE_STREAM_FIX` | `1` | Raises Default and chunk streaming radii floor on real Stream commits when `UFR_DISTANCE=2`. |
| `UFR_SCENE_STREAM_RADIUS` | `384` | Streaming radius floor (`128`–`512` m; `max-quality.json` uses `512`). |
| `UFR_SCENE_STREAM_DETAIL_RADIUS` | `0` | Optional detail-layer radius floor (`384` PC medium / `512` PC high); preserves disabled and persistent layers. |
| `UFR_HG_SCENE_STREAM_ALL_LAYERS` | `0` | Experimental: raises all non-persistent enabled detail layers to `UFR_SCENE_STREAM_RADIUS`. |
| `UFR_HG_LOD_FIX` | `1` | Companion `libUFRResolutionGuard.dylib` native HG LOD fix (`UFR_DISTANCE=2`). |
| `UFR_RESOLUTION_GUARD` | `0` | Companion guard Screen platform resolution hook (keep `0` in production while main plugin manages native output). |
| `UFR_INPUT_SCALE_GUARD` | `1` | Fixes UIKit window width vs. Unity `Screen.width` input-scale mismatch when coexisting with legacy `libUnityDesktopMode.dylib`. |
| `UFR_DESKTOP` | `1` | Built-in Catalyst keyboard/mouse bridge (auto-defers or set to `0` when legacy `libUnityDesktopMode.dylib` is present). |
| `UFR_HID` | `1` | DualSense HID driver, rumble, and adaptive trigger bridge. |
| `UFR_HID_AUDIO` | `0` | Master switch for Wwise Motion / `Controller_Speaker` audio routing. |
| `UFR_HID_SPEAKER` | `0` | Routes `Controller_Speaker` bus PCM to USB DualSense front L/R channels (requires `UFR_HID_AUDIO=1`). |
| `UFR_HID_HAPTICS_PCM` | `0` | Routes stereo Wwise Motion PCM to USB DualSense rear L/R haptic channels (requires `UFR_HID_AUDIO=1`). |
| `UFR_DISCORD` | `1` | Publishes official PC-style Discord Rich Presence via local macOS IPC. |
| `UFR_DISCORD_AUTO_PROFILE` | `1` | Reads character name, Authority Level, and server from `ServerZoneData` automatically. |
| `UFR_DISCORD_PROFILE_INTERVAL` | `5` | Auto-profile refresh interval (`2`–`60` s). |
| `UFR_DISCORD_ROLE_NAME` | `Endministrator` | Fallback activity details before login or when auto-profile is disabled. |
| `UFR_DISCORD_ROLE_LEVEL` / `SERVER_NAME` / `STATE` | empty | Manual Discord profile overrides (when `UFR_DISCORD_AUTO_PROFILE=0`). |
| `UFR_DISCORD_BUTTON{1,2}_{LABEL,URL}` | empty | Optional HTTPS Rich Presence buttons. |
| `UFR_DEBUG` | `0` | Verbose Unity setter logging. |
| `UFR_FEATURE_LOG` | `1` | Stage breadcrumb logging (`0` for clean benchmarks). |
| `UFR_LOG` / `UFR_CONFIG` | container `tmp/` | Custom log or config path (`UFR_CONFIG` must be supplied via environment). |

---

## 3. Metal Ray Tracing & Texture Mip CLI Helpers

### Metal RT Boot Config (`metal-rt.sh`)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status
./metal-rt.sh restore
```

- Adds `metal-allow-ray-tracing=1` to `Data/boot.config` and configures `UFR_RT_MSL=1` while preserving all other boot parameters.
- Validates the installed app bundle, UnityFramework symbols, and plugin SHA-256 before writing, backing up originals for hash-verified rollback.
- Use `--profile diagnostic` for detailed tracing. Remember to relaunch without `MTL_CAPTURE_ENABLED=1` to unload the Metal capture layer.

### Texture Mips (`texture-mips.sh`)

```bash
./texture-mips.sh enable --profile high --budget-mb 2048
./texture-mips.sh snapshot --label MIP_HIGH
./texture-mips.sh status
./texture-mips.sh disable
```

- `high` sets `QualitySettings.masterTextureLimit=0`, raises streaming budget to at least `2048 MB`, and requests `HGTextureQuality` tier `3000`.
- `all` additionally enables `Texture.streamingTextureForceLoadAll=true`.
- Snapshots sample up to 256 `Texture2D` instances on demand into `ufr-textures.status.json` (`requested` / `desired` / `loaded` mip levels).

---

## 4. Logging, Snapshots & GPU Capture

Runtime logs and status files live inside the sandboxed container:
```text
~/Library/Containers/com.gryphline.endfield.ios/Data/tmp/
```

Key files:
- `ufr.log` — startup environment, dylib/source SHA-256, Metal capabilities, and runtime events
- `ufr-metal.status.json`, `ufr-render-precision.status.json`, `ufr-quality.status.json`, `ufr-textures.status.json`, `ufr-hid.status.json`, `ufr-discord.status.json`, `ufr-desktop.status.json`

Trigger a diagnostic counter snapshot:
```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
printf '%s\n' RT_ON > "$GAME_TMP/ufr-snapshot.request"
```

Trigger a manual Metal GPU capture (requires `UFR_CAPTURE=1` in config and `export MTL_CAPTURE_ENABLED=1` before launching via PlayCover):
```bash
printf '%s\n' RT_ON > "$GAME_TMP/ufr-capture.request"
```

---

## 5. DualSense Architecture Summary

- **HID Transport**: Non-exclusive IOKit HID access so standard game/Rewired/GameController input remains intact. USB uses 48-byte `0x02` output reports; Bluetooth uses 78-byte `0x31` reports with `0xA2` seed CRC32 (`0xA1` validation on enhanced input reports).
- **Wwise Motion & Speaker**: Mirrors PC `controller_type=PS` behavior, ports PC Wwise Bank metadata/WEM payloads in read-only segments, routes 48 kHz Float32 4-channel USB audio (front L/R = controller speaker, rear L/R = stereo Motion haptics PCM), and synchronizes HAL lifecycle with Wwise producers.
- **Adaptive Triggers & Extras**: Implements all 7 trigger modes with PC priority resolution, plus lightbar, player LEDs, mute LED, IMU, battery/headset status, and two-finger touchpad.
- **Control Requests**: Write `stop`, `inspect`, `inspect-lua`, or `trace-feedback` to `tmp/ufr-hid.request`.

---

## 6. Verification & Offline Test Suites

```bash
bash tests/run.sh
bash tests/ui-observer.sh
./build.sh
bash tests/catalyst.sh
bash tests/dualsense.sh
bash tests/discord-presence.sh
bash tests/lifecycle.sh
python3 tests/metal_boot_tests.py
python3 tests/texture_config_tests.py
```

Offline tests verify ARM64 trampoline patching (near branch and 16-byte absolute branch prologue whitelisting, VM permission restore without persistent RWX), Metal 3/4 ray tracing & MSL 2.4 shader compilation, Catalyst host loading, DualSense protocol/CRC/trigger/Wwise bank ownership, Discord Rich Presence, 14-language PC settings UI fixtures, and boot/config transaction safety. Offline test passes verify mechanics only and do not substitute for live in-game verification on PlayCover.
