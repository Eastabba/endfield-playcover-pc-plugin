#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-pc-settings.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=14.0 -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror \
  -framework Foundation \
  tests/pc_settings_tests.mm -o "$TEST_TMP/pc_settings_tests"
"$TEST_TMP/pc_settings_tests"

LUA_BIN="${UFR_TEST_LUA:-$(command -v lua || command -v /opt/homebrew/bin/lua || true)}"
if [[ -n "$LUA_BIN" ]]; then
  python3 - "$LUA_BIN" <<'PY'
import sys, subprocess
from pathlib import Path
lua = sys.argv[1]
text = Path('UFRFXSettingsLua.hpp').read_text()
adapter = text.split('R"ufrfxlua(', 1)[1].split(')ufrfxlua"', 1)[0]
fixture = Path('tests/pc_settings_ui_fixture.lua').read_text()
marker = '    -- UFR_PRODUCTION_ADAPTER'
assert fixture.count(marker) == 1
subprocess.run([lua, '-'], input=fixture.replace(marker, adapter), text=True, check=True)
PY
else
  echo "NOTE: lua binary not installed; skipped optional Lua interpreter execution for pc_settings_ui_fixture.lua"
fi
