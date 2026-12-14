# Security Policy

## Scope

**Endfield PlayCover PC Plugin** is an open-source runtime enhancement plugin for *Arknights: Endfield* (iOS) running locally under PlayCover on macOS. It operates strictly on the user's local machine and interacts with:

- Local game runtime APIs (IL2CPP / Unity / Metal / Wwise / IOKit HID)
- Local Discord Desktop IPC sockets (optional Rich Presence)
- Local PlayCover app bundle configuration (`Data/boot.config` and `Frameworks/UserPlugins/`)

It does **not** transmit telemetry, credentials, or game account tokens to any external server.

## Reporting a Vulnerability

If you discover a security issue—such as:

- Unsafe file operations that could corrupt the host system or PlayCover game container outside intended plugin paths
- Arbitrary code execution via malformed config/status files or launcher IPC
- Memory safety bugs with security impact in HID / IPC / shader parsers

Please **do not** open a public issue with exploit details. Instead:

1. Report the issue privately via GitHub Security Advisories (**Security -> Advisories -> Report a vulnerability**) on this repository.
2. Include the affected file paths, reproduction steps, macOS / Xcode / game version, and potential impact.

We will acknowledge reports and coordinate a fix before public disclosure.

## Operational Safety

- Never install prebuilt `.dylib` files from untrusted third parties; build from source with `./build.sh` and verify `build-manifest.json` SHA-256 hashes.
- Always keep backups before modifying game bundle files (`install.sh` and `metal-rt.sh` create local backups automatically).
