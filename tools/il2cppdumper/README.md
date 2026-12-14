# Local Il2CppDumper deployment

Built from https://github.com/Perfare/Il2CppDumper, commit and DLL SHA-256 recorded
in `install-manifest.json`. Source checkout: `../Il2CppDumper-src`.
Target: .NET 8, osx-arm64, self-contained. No separate .NET 8 runtime is needed.
`bin/config.json` disables `RequireAnyKey` for unattended use.

From the workspace root:

```sh
python3 tools/il2cpp-dump.py /path/to/UnityFramework /path/to/global-metadata.dat --name unique-run-name
```

Outputs are always placed in `analysis/il2cppdumper/<name>/`. The wrapper refuses
existing output directories, traversal, and redirected output paths. It records
`invocation.json` and `run.log`, closes stdin, and times out after 600 seconds.
It requires nonempty `dump.cs` and `script.json` as well as exit code zero.
Inspect the log for warnings and partial exports even when these checks pass.
Use the wrapper for dumps; direct binary invocation is only needed for `--help`.

The current integration is local CLI, not a registered Il2CppDumper MCP server.
Generated Ghidra scripts and `script.json` support the separate Ghidra workflow;
the available Ghidra MCP can then inspect functions and references in the loaded
program. Importing a script into Ghidra is a separate step, not automatic here.

Rebuild with the installed .NET SDK:

```sh
dotnet publish tools/Il2CppDumper-src/Il2CppDumper/Il2CppDumper.csproj -c Release -f net8.0 -r osx-arm64 --self-contained true -o tools/il2cppdumper/bin -p:TargetFrameworks=net8.0
```

After rebuilding, disable `RequireAnyKey` again and refresh the install manifest.
Keep every extraction and analysis output in the workspace. Do not write into
game applications, PlayCover game containers, or VFS directories.
