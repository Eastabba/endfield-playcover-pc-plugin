#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $# -gt 0 ]]; then
    printf 'Usage: UFR_TEST_LUA=/path/to/lua %s\n' "$0" >&2
    exit 2
fi
python3 - <<'PY'
import os
from pathlib import Path
import shutil
import subprocess

text = Path('UFRFXSettingsLua.hpp').read_text()
required = [
    "ufr_frame_generation",
    "__UFRFGGet",
    "__UFRFGSet",
    "__UFRPCText('frameGeneration')",
]
missing = [needle for needle in required if needle not in text]
if missing:
    raise SystemExit("missing frame-generation settings contract: " + ", ".join(missing))
print("PASS frame-generation settings UI contract")
lua = os.environ.get("UFR_TEST_LUA") or shutil.which("lua")
if not lua:
    raise SystemExit("Lua lifecycle fixture not run: set UFR_TEST_LUA to a Lua 5.2+ interpreter")
adapter = text.split('R"ufrfxlua(', 1)[1].split(')ufrfxlua"', 1)[0]
fixture = Path('tests/fx_settings_ui_fixture.lua').read_text()
marker = '    -- UFR_PRODUCTION_ADAPTER'
if fixture.count(marker) != 1:
    raise SystemExit("Expected one production adapter marker")
subprocess.run([lua, "-"], input=fixture.replace(marker, adapter), text=True, check=True)
PY
