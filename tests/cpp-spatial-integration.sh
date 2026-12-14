#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_INTEGRATION_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-integration.XXXXXX")
cleanup_integration_tmp() {
  python3 - "$CPP_INTEGRATION_TMP" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
if os.path.dirname(path) != os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-cpp-integration.'):
    raise SystemExit('Refusing unexpected test temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup_integration_tmp EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/cpp_spatial_integration_tests.mm UFRDualSensePCMedia.S -o "$CPP_INTEGRATION_TMP/integration"
for CPP_RESEARCH_CASE in 1 0; do
  for CPP_SOURCE_CASE in 1 0; do
    UFR_CPP_FX_RESEARCH="$CPP_RESEARCH_CASE" UFR_CPP_SHADER_SOURCE="$CPP_SOURCE_CASE" \
      TMPDIR="$CPP_INTEGRATION_TMP/" \
      UFR_LOG="$CPP_INTEGRATION_TMP/integration-$CPP_RESEARCH_CASE-$CPP_SOURCE_CASE.log" \
      "$CPP_INTEGRATION_TMP/integration"
  done
done
printf '{"schema":"ufr-cpp-control-v1","research":1,"hud":1}\n' > "$CPP_INTEGRATION_TMP/control.json"
for CPP_SOURCE_CASE in 1 0; do
  env -u UFR_CPP_FX_RESEARCH UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" \
    UFR_CPP_SHADER_SOURCE="$CPP_SOURCE_CASE" TMPDIR="$CPP_INTEGRATION_TMP/" \
    UFR_LOG="$CPP_INTEGRATION_TMP/file-$CPP_SOURCE_CASE.log" \
    "$CPP_INTEGRATION_TMP/integration" --file-research
done
UFR_CPP_FX_RESEARCH=0 UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" \
  UFR_CPP_SHADER_SOURCE=1 TMPDIR="$CPP_INTEGRATION_TMP/" \
  UFR_LOG="$CPP_INTEGRATION_TMP/file-disabled.log" \
  "$CPP_INTEGRATION_TMP/integration" --file-disabled
printf '{"schema":"ufr-cpp-control-v1","research":0,"hud":1}\n' > "$CPP_INTEGRATION_TMP/control.json"
env -u UFR_CPP_FX_RESEARCH UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" \
  UFR_CPP_SHADER_SOURCE=1 TMPDIR="$CPP_INTEGRATION_TMP/" \
  UFR_LOG="$CPP_INTEGRATION_TMP/file-off.log" \
  "$CPP_INTEGRATION_TMP/integration" --file-disabled
UFR_CPP_FX_RESEARCH=1 UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" \
  UFR_CPP_SHADER_SOURCE=1 TMPDIR="$CPP_INTEGRATION_TMP/" \
  UFR_LOG="$CPP_INTEGRATION_TMP/env-on.log" \
  "$CPP_INTEGRATION_TMP/integration" --file-research
printf '{"schema":"ufr-cpp-control-v1","research":1,"hud":1,"shaderSource":1}\n' > "$CPP_INTEGRATION_TMP/control.json"
env -u UFR_CPP_FX_RESEARCH -u UFR_CPP_SHADER_SOURCE \
  UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" TMPDIR="$CPP_INTEGRATION_TMP/" \
  UFR_LOG="$CPP_INTEGRATION_TMP/profile-sources.log" \
  "$CPP_INTEGRATION_TMP/integration" --file-sources
env -u UFR_CPP_FX_RESEARCH UFR_CPP_SHADER_SOURCE=0 \
  UFR_CPP_CONTROL_FILE="$CPP_INTEGRATION_TMP/control.json" TMPDIR="$CPP_INTEGRATION_TMP/" \
  UFR_LOG="$CPP_INTEGRATION_TMP/profile-sources-disabled.log" \
  "$CPP_INTEGRATION_TMP/integration" --file-research
