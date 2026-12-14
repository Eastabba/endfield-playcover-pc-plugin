# Endfield PlayCover PC Plugin

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-macOS%20Apple%20Silicon%20(PlayCover)-black.svg)](#requirements--development-environment)
[![Target](https://img.shields.io/badge/Target-Arknights%3A%20Endfield%20iOS-orange.svg)](#requirements--development-environment)

**English** | [简体中文](docs/i18n/README.zh-CN.md) | [繁體中文](docs/i18n/README.zh-TW.md) | [日本語](docs/i18n/README.ja.md) | [한국어](docs/i18n/README.ko.md) | [Español](docs/i18n/README.es.md) | [Português (Brasil)](docs/i18n/README.pt-BR.md) | [Français](docs/i18n/README.fr.md) | [Deutsch](docs/i18n/README.de.md) | [Русский](docs/i18n/README.ru.md) | [Italiano](docs/i18n/README.it.md) | [Bahasa Indonesia](docs/i18n/README.id.md) | [ไทย](docs/i18n/README.th.md) | [Tiếng Việt](docs/i18n/README.vi.md)

> [!WARNING]
> **No Anti-Ban Guarantee:** This plugin injects into the game runtime and modifies rendering, settings, and input behavior. **Using this plugin does NOT guarantee that your account will not be banned, suspended, or otherwise penalized.** Use entirely at your own risk.

> [!NOTE]
> **Project Wrap-Up Notice:** With the official native macOS version of *Arknights: Endfield* launching soon, this PlayCover Mac Catalyst plugin has reached its **feature-complete wrap-up milestone** (finalized and verified on Endfield iOS 1.7.2). The repository remains open as a complete technical archive and usable build for PlayCover users.

A Mac Catalyst enhancement plugin that brings **PC-class graphics, C++ MetalFX Temporal & Spatial upscaling, MetalFX Frame Generation, hardware ray tracing with RT-compatible character snow, DualSense haptics/triggers, native PC settings UI, and desktop controls** to *Arknights: Endfield* (iOS, `com.gryphline.endfield.ios`) running via PlayCover on Apple Silicon Macs.

---

## What It Upgrades Over Stock iOS

The stock iOS client running in PlayCover is capped by mobile rendering budgets, mobile LOD distances, mobile UI options, and limited controller/desktop support. This plugin unlocks the game's hidden high-end paths and ports key PC capabilities onto Apple Silicon:

| Area | Stock iOS on PlayCover | With Endfield PlayCover PC Plugin |
|---|---|---|
| **Frame Rate & Pacing** | Mobile cap (30 / 60 FPS) | **30 / 60 / 90 / 120 FPS** in-game caps (1–240 configurable), **ProMotion absolute-deadline pacer** (prevents 60 FPS 48Hz/40Hz downshifts), background cap & keep-alive |
| **Resolution & Scaling** | Mobile internal scale & dynamic downscaling | **Native Retina resolution** (e.g. `3024×1898`) + **120% supersampling**, **9 render-scale tiers (`50%–100%`)**, dynamic downscale lock |
| **Upscaling & Sharpening** | Basic mobile path | **C++ MetalFX Temporal Graft** (native OnePassDeferred integration + **FidelityFX RCAS** post-tonemap sharpening) & **MetalFX Spatial** |
| **Frame Generation** | Unavailable on iOS | **MetalFX Frame Generation (MetalFG, 60→120 Hz)** — linked Temporal+FG scaler, zero-copy color/motion-vector handoff, overload guard & low-latency pacing controls (macOS 27+, Endfield 1.7.2) |
| **Ray Tracing & Snow** | Disabled (`boot.config` off & MSL 2.3 error); snow breaks under RT compute skinning | **Hardware Metal Ray Tracing** (`metal-allow-ray-tracing=1` + MSL 2.3 → 2.4 upgrade) + **Character Snow V3 RT Dual-Stream** (zero-copy `HGMeshSkinning.compute` Bind-Pose bridge) |
| **Models, LOD & VolFog** | Aggressive mobile LOD & distant pop-in | **Actor LOD0** (characters & enemies + material/brow upgrades), **PC Scene LOD** (up to Very High), expanded streaming radius (up to 512m), PC volumetric fog with **lossless `4×4×4` threadgroup opt** (`MTLB_04766`) |
| **Shadows & Lighting** | Short mobile shadow range | **CSM 2048 / 4096 shadows** (up to 240m), **GTAO**, **Contact Shadows**, PC **Character Snow** textures & dual-stream Metal shaders |
| **Textures & Terrain** | Mobile mip limits & slow streaming | Full mipmaps (`masterTextureLimit=0`, 2048+ MB budget, anisotropic filtering) + **Terrain VT streaming acceleration** |
| **In-Game Settings UI** | Mobile-only menu | **Steam PC-style Graphics & 48-Keybind Menu** injected natively, synced live with all **14 in-game languages** |
| **DualSense Controller** | Basic gamepad input | **PC Wwise 4-ch USB Haptics**, **Controller Speaker**, **PC Adaptive Triggers**, Lightbar/LEDs, Touchpad, IMU & PS5 icons |
| **Mouse, Keyboard & Diagnostics** | Touch-oriented cursor & scaling glitches | **PC Custom Cursor**, Catalyst desktop mode, input-scale guard, **Zero-Overhead Production Probe Mode**, opt-in **Pipeline Timeline** & **Hardware GPU Pass Audit**, **Discord Rich Presence** & **SwiftUI Launcher** |

---

## Recommended Graphics Settings

- **MetalFX Temporal (Recommended on M3/M4 Pro & above):** Enable **MetalFX Temporal** at **`75%` (`2268×1424 → 3024×1898`)** or **`67%`** render scale with full Hardware Ray Tracing, Character Snow V3, Volumetric Fog (`4×4×4`), and PC Very High LOD.
- **MetalFX Frame Generation (Optional, macOS 27+):** Pairs with MetalFX Temporal via linked zero-copy handoff (`60→120 Hz` target). On the author's M4 Pro 48 GB test machine at `3024×1898` (75% Temporal, full RT + Volumetric Fog + Snow V3 + Very High LOD):
  - Heavy volumetric fog & snow (`map02_lv009`): **~86.6 FPS native → ~113.1 FPS with FG**
  - Heavy ray tracing (`indie_dg005`): **~71.0–76.1 FPS native → ~94.2–100.2 FPS with FG**
- **MetalFX Spatial (Lightweight / Older macOS Alternative):** If you prefer lower GPU overhead or do not use macOS 27+ Frame Generation, **MetalFX Spatial** at **120% render resolution + 75% Spatial tier** delivers crisp clarity on MacBook built-in displays.

---

## Requirements & Development Environment

- **Apple Silicon Mac** (M1 / M2 / M3 / M4 series)
- **macOS 14+** (latest macOS & Xcode SDK recommended for Metal 4 / MetalFX features)
- **Xcode Command Line Tools** (`xcrun`, `clang++`, `codesign`) and **Python 3**
- **PlayCover** with *Arknights: Endfield* Global iOS (`com.gryphline.endfield.ios`) installed
- **Author's Development & Test Machine:** This project is developed and verified on a **full-spec MacBook Pro M4 Pro + 48 GB unified memory**. If you are running on lower-tier chips or less RAM, consider lowering resolution scale, CSM shadow resolution, or streaming radius.

---

## Build `.dylib` From Source & Install (Copy-Paste Commands)

> **Important:** Always quit *Arknights: Endfield* completely before installing or changing configuration, and always launch the game from the **PlayCover UI** (never via `open` on the `.app` bundle).

### 1. Clone the Repo & Compile `.dylib`

Copy and run the following commands in Terminal to download the source and build the signed Mac Catalyst `.dylib` files:

```bash
# 1. Install Xcode Command Line Tools (skip if already installed)
xcode-select --install 2>/dev/null || true

# 2. Download this repository
git clone https://github.com/Eastabba/endfield-playcover-pc-plugin.git
cd endfield-playcover-pc-plugin

# 3. Compile the main plugin .dylib (and optional companion input-scale guard .dylib)
./build.sh
./build-resolution-guard.sh

# 4. Verify the compiled .dylib files in the repository root
ls -lh libUnityFPSResolutionUnlocker.dylib libUFRResolutionGuard.dylib
```

> **Note:** On a fresh GitHub clone (without the optional 1.9 GB local `UFRPCTextures.part00..07.bin` files), `./build.sh` automatically produces a standard lightweight `libUnityFPSResolutionUnlocker.dylib` (~55 MB) with all core features enabled. If you place all 8 optional local texture parts beside the source, `./build.sh` embeds them automatically.

### 2. Install Into PlayCover

```bash
# Quit Endfield completely before installing
./install.sh
./install-resolution-guard.sh
```

`install.sh` verifies the build manifest and code signature, backs up your previous plugin into `.ufr-backups/`, and atomically installs `libUnityFPSResolutionUnlocker.dylib` into PlayCover's `UserPlugins` directory (preserving any existing legacy `libUnityDesktopMode.dylib`).

### 3. Apply a Configuration Preset (Optional)

```bash
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
mkdir -p "$GAME_TMP"
cp configs/max-quality.json "$GAME_TMP/ufr-config.json"
```

Common presets in [`configs/`](configs/):
- `configs/max-quality.json` — Recommended high-quality daily preset (120 FPS, clean zero-overhead Metal hooks, C++ MetalFX Temporal Graft, Volumetric Fog `4×4×4`, Character Snow V3 RT dual-stream, ProMotion deadline pacer, Actor LOD0, Scene LOD, extended streaming, CSM shadows, GTAO, contact shadows, DualSense).
- `configs/stable-core.json` — Conservative high-stability baseline.
- `configs/metal-rt-performance.json` — Hardware Metal Ray Tracing performance preset.
- `configs/observe.json` — Read-only diagnostic baseline (makes no gameplay/graphics overrides).

### 4. Enable Hardware Metal Ray Tracing (Optional)

```bash
./metal-rt.sh enable --profile performance --fps 120
./metal-rt.sh status

# Revert boot.config and RT settings to pre-install state:
./metal-rt.sh restore
```

### 5. Build the Native macOS Launcher (Optional)

```bash
./build-launcher.sh
```

Generates a locally signed `UFR Launcher.app` to adjust foreground/background FPS caps, MetalFX, and Frame Generation settings with live runtime telemetry.

---

## Known Limitations & Safety Notes

- **MetalFX Frame Generation (MetalFG):** Requires macOS 27+ MetalFX Frame Interpolation support. At native `3024×1898` output on M4 Pro, FI + presentation carries a ~6.4–6.8 ms GPU baseline cost, so extreme RT scenes at 75% scale stay GPU-bound below 120 FPS. Opt-in latency switches (`UFR_FG_PACER_LEAD=1.0`, `UFR_FG_INFLIGHT_MODE=1`) and the `90 FPS` lock / ProMotion deadline pacer (`UFR_PACED_FPS_LIMITER=1`) are implemented and Metal unit-tested (final live A/B tuning was wrapped up ahead of the native macOS client).
- **Closed / Non-Beneficial Experiments (Default OFF):** TLAS Refit (`UFR_RT_TLAS_REFIT=0`) and `useResources:` deduplication (`UFR_RT_USERESOURCES_DEDUP=0`) were empirically evaluated across 127k+ live frames and A/B/A runs and left disabled by default due to Unity heap aliasing and zero net gain.
- **Keyboard & Mouse Support (Standalone or Coexisting):** Built-in Catalyst keyboard/mouse support (`UFR_DESKTOP=1`, covering Unity Input System, legacy `Input`/`Cursor` hooks, `GCMouse`/`GCKeyboard`, trackpad/mouse scroll, pointer lock, and `Beyond.DeviceInfo` PC mode) is included directly in `libUnityFPSResolutionUnlocker.dylib`—no external `libUnityDesktopMode.dylib` is required. If a legacy `libUnityDesktopMode.dylib` is present in `UserPlugins/`, the plugin automatically defers input ownership to avoid conflicts.
- **SSR (Screen-Space Reflections)** is disabled by default (`UFR_SSR=0`): enabling it on Mac Catalyst triggers a delayed crash on scene exit.
- **Optional PC Texture Pack (`UFRPCTextures.part*.bin`):** Large local payloads exceed GitHub file size limits and are excluded from Git. See [docs/artifacts.md](docs/artifacts.md) for local build instructions and checksums.
- **DualSense Audio Haptics / Speaker:** Requires a USB 4-channel connection; Bluetooth haptics audio and DualSense Edge remain unverified.
- **Game Updates:** Client updates may overwrite `Data/boot.config`; re-run `./metal-rt.sh status` after updating.

---

## Documentation & Community

- **[Technical Reference](docs/TECHNICAL_REFERENCE.md)** — Complete environment variable table, MetalFX/RT diagnostics, DualSense Wwise architecture, texture mip controls, GPU capture guide, and testing commands.
- **[Changelog](CHANGELOG.md)** — Release and feature history.
- **[Contributing Guide](CONTRIBUTING.md)** — Build/test workflow, English-only comment policy, and safety rules.
- **[Security Policy](SECURITY.md)** — Scope and vulnerability reporting.

---

## License & Disclaimer

Licensed under the **[GNU General Public License v3.0](LICENSE)**.

This is an unofficial, independent open-source project and is not affiliated with, endorsed by, or associated with Hypergryph, Gryphline, or Apple. **There is NO guarantee against account bans or penalties**—modifying game runtimes carries inherent risk, and you use this software strictly at your own responsibility.
