# Metal binary archive multi-load probe — 2026-10-25

Scope: public Metal API PSO lookup only. No render target or GPU pixel output was tested. The probe creates three PSOs from one vertex library and three distinct fragment libraries, records one fresh archive per PSO, then reloads all three archives and supplies the full `binaryArchives` array to strict lookups. It also checks a fourth, unrecorded fragment function as a strict-miss control. Full JSON, including lookup errors, is in the sibling `native.json` and `catalyst.json` files.

| Check | Native macOS 27.2, Apple M4 Pro | Mac Catalyst 27.2, Apple M4 Pro |
| --- | --- | --- |
| PSO creation, archive add, serialization, reload (3/3) | all succeeded | all succeeded |
| Strict lookup against fresh archive before serialization (3/3) | all hit | all hit |
| Strict lookup against individual reloaded archive (3/3) | all hit | all missed |
| Strict lookup with all 3 reloaded archives supplied (3/3) | all hit | all missed |
| Unrecorded fourth-fragment strict control | missed as expected | missed as expected |

Conclusion: On this macOS runtime, public `MTLRenderPipelineDescriptor.binaryArchives` supports strict lookup across the three independent archives, without requiring a plugin PSO key; the miss control shows the strict option is active. This does not establish Catalyst support: Catalyst allowed creation/add/serialization/reload and pre-serialization lookup, but all reloaded lookups missed. Treat multi-archive reload as native-only evidence until a Catalyst-compatible archive strategy is separately demonstrated. No production change is implied by this probe.

Build/run: one native compile+run and one Catalyst-target compile+run. Both executables exited 0; Catalyst run had empty stderr. See JSON for exact Metal error strings. Temporary executables and archive inputs were removed after copying the JSON evidence into the project.
