#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_SCALE_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-scale.XXXXXX")
export UFR_TEST_TMP="$CPP_SCALE_TMP"
cleanup_scale_tmp() {
  python3 - "$CPP_SCALE_TMP" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
if os.path.dirname(path) != os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-cpp-scale.'):
    raise SystemExit('Refusing unexpected test temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup_scale_tmp EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/cpp_fx_scale_tests.mm UFRDualSensePCMedia.S -o "$CPP_SCALE_TMP/cpp-scale"
UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/disabled.request" UFR_CPP_FX_RESEARCH=0 \
  UFR_LOG="$CPP_SCALE_TMP/disabled.log" "$CPP_SCALE_TMP/cpp-scale" --disabled
TMPDIR="$CPP_SCALE_TMP/" UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/enabled.request" UFR_CPP_FX_RESEARCH=1 \
  UFR_LOG="$CPP_SCALE_TMP/enabled.log" "$CPP_SCALE_TMP/cpp-scale"
UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/stopped.request" UFR_CPP_FX_RESEARCH=1 \
  UFR_LOG="$CPP_SCALE_TMP/stopped.log" "$CPP_SCALE_TMP/cpp-scale" --stopped
UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/observe.request" UFR_CPP_FX_RESEARCH=1 UFR_OBSERVE_ONLY=1 \
  UFR_LOG="$CPP_SCALE_TMP/observe.log" "$CPP_SCALE_TMP/cpp-scale" --observing
UFR_CPP_RENDER_PATH=0 UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/managed-path.request" \
  UFR_LOG="$CPP_SCALE_TMP/managed-path.log" "$CPP_SCALE_TMP/cpp-scale" --managed-path
printf '{"schema":"ufr-cpp-control-v1","research":1,"hud":1}\n' > "$CPP_SCALE_TMP/control.json"
env -u UFR_CPP_FX_RESEARCH UFR_CPP_CONTROL_FILE="$CPP_SCALE_TMP/control.json" \
  UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/file.request" UFR_LOG="$CPP_SCALE_TMP/file.log" \
  TMPDIR="$CPP_SCALE_TMP/" "$CPP_SCALE_TMP/cpp-scale" --file-control
UFR_CPP_FX_RESEARCH=0 UFR_CPP_CONTROL_FILE="$CPP_SCALE_TMP/control.json" \
  UFR_CPP_FX_REQUEST="$CPP_SCALE_TMP/file-disabled.request" UFR_LOG="$CPP_SCALE_TMP/file-disabled.log" \
  TMPDIR="$CPP_SCALE_TMP/" "$CPP_SCALE_TMP/cpp-scale" --file-disabled
