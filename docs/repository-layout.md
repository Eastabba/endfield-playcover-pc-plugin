# Repository layout

- Root `UFR*.hpp`, `*.mm`, `*.S`: injected runtime and feature modules.
- `configs/`: checked-in configuration templates; production-safe defaults keep SSR, PC payload replacement and risky native-surface experiments isolated.
- `tests/`: fixture and Catalyst validation scripts. `./tests/run.sh` is the broad local gate.
- `tools/`: source-side analysis, pack-building and evidence helpers. External Il2CppDumper source is local-only.
- `docs/`: acceptance records, artifact requirements and repository policy.
- `validation/20261025-fx-off-native-3024/`: the one compact runtime snapshot included in Git; all other validation material remains local-only.
- `libUnityFPSResolutionUnlocker.dylib`, `libUFRResolutionGuard.dylib`, PC texture payloads and rollback backups: generated or machine-local artifacts, ignored by Git.

The compatibility product name remains `libUnityFPSResolutionUnlocker.dylib` because PlayCover loads that exact path. The project and repository identity are `Endfield PlayCover PC Plugin` / `endfield-playcover-pc-plugin`.
