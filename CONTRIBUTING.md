# Contributing to Endfield PlayCover PC Plugin

Thank you for your interest in contributing to **Endfield PlayCover PC Plugin**. This project brings verified PC-class rendering, upscaling, frame generation, DualSense, desktop controls, and native macOS quality-of-life features to *Arknights: Endfield* (iOS) running under PlayCover on Apple Silicon Macs.

## Development Prerequisites

- Apple Silicon Mac running macOS 14+ (macOS 26/27 SDK recommended for Metal 4 / MetalFX Frame Interpolation checks)
- Xcode Command Line Tools (`xcrun`, `clang++`, `codesign`)
- Python 3.10+
- PlayCover with *Arknights: Endfield* (`com.gryphline.endfield.ios`) installed locally for live testing

## Building and Testing Locally

```bash
# Build the main Mac Catalyst plugin dylib (enforces -Wall -Wextra -Werror)
./build.sh

# Build the companion resolution/input-scale guard dylib
./build-resolution-guard.sh

# Build the native SwiftUI launcher (optional)
./build-launcher.sh

# Run offline regression test suites
bash tests/run.sh
bash tests/catalyst.sh
bash tests/dualsense.sh
bash tests/discord-presence.sh
bash tests/lifecycle.sh
python3 tests/metal_boot_tests.py
python3 tests/texture_config_tests.py
```

## Coding & Documentation Standards

1. **English-Only Code Comments**: All source comments across `.mm`, `.hpp`, `.cpp`, `.swift`, `.py`, `.sh`, `.S`, `.lua`, and `.js` files must be written in clear, concise English. (In-game localization string tables such as `UFRPCSettingsL10n.hpp` naturally retain their localized UI strings.)
2. **Fail Fast & Minimal Changes**:
   - Validate external boundaries (IL2CPP metadata signatures, Mach-O/ARM64 instructions, disk I/O, IPC, Metal errors) strictly and report actionable errors.
   - Never silently swallow errors with empty `catch` blocks or fake defaults.
   - Keep pull requests focused; avoid unrelated refactors.
3. **No Machine-Specific Paths or Personal Data**:
   - Never hardcode personal paths (such as `/Users/<name>/...` or external disk volume names) in code, scripts, tests, or documentation. Use `$HOME` / `~`, `Path.home()`, or explicit CLI flags/environment variables.
   - Do not commit game binaries, `.ipa` files, `.dylib` build outputs, local `.ufr-backups/`, or unredacted runtime logs.
4. **Repository Safety Rules**:
   - Never redirect shell command output into the game `.app` bundle, PlayCover container, or any game `VFS` directory.
   - Write all extraction, probe, and temporary test artifacts only to `/tmp/ufr-*` or local ignored scratch directories.
   - Always launch the game through the PlayCover UI rather than invoking `open` directly on the `.app`.
   - Always quit the game completely before running `./install.sh` or `./metal-rt.sh`.

## Pull Request Process

1. Fork the repository and create a topic branch from `dev` (or the default branch).
2. Keep commits clean and descriptive (Conventional Commits style preferred, e.g. `feat(graphics): ...`, `fix(dualsense): ...`).
3. Ensure `./build.sh` compiles cleanly under `-Wall -Wextra -Werror` and relevant regression tests pass.
4. Clearly separate **verified runtime evidence** from **offline test results** in your PR description; never claim visual or in-game verification without actually running it.

## License

By contributing to this project, you agree that your contributions will be licensed under the [GNU General Public License v3.0](LICENSE).
