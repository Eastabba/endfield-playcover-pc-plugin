# Local artifacts

The source repository intentionally excludes game packages, VFS data, rollback backups, signed dylibs, runtime logs, and the optional PC texture payload. These files are machine-local and either contain user-owned game data or exceed GitHub's ordinary file limits.

The full PC-texture build embeds `UFRPCTextures.part00.bin` through `part07.bin`. Keep those files beside the source. `UFRPCTextures.bin` is the aggregate used by local pack tools. Before use, verify the local SHA-256 values recorded in the private validation manifest.

A source-only checkout can run fixture tests whose inputs are included in Git. The full build requires the local payloads named by the assembler's `.incbin` directives and the Apple Silicon Catalyst toolchain. Its source fingerprint covers the local compiler dependencies, assembler inputs and build driver.

The current installed production artifact is deliberately not committed. Its SHA-256 and the runtime evidence are recorded in `docs/2026-10-24-quality-enhancement-acceptance.md` and `validation/20261025-fx-off-native-3024/`.
