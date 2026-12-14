#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-shader-timing.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT

xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=26.0 -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function \
  -framework Foundation -framework Metal -framework QuartzCore \
  tests/shader_timing_tests.mm UFRCharacterSnowShaders.S \
  -o "$TEST_TMP/shader-timing-tests"

UFR_MTL=0 UFR_RT=0 UFR_HID=0 UFR_CHAR_SNOW_SHADER=0 UFR_LOG="$TEST_TMP/ufr.log" UFR_SHADER_TIMING_ENABLE=1 \
UFR_SHADER_TIMING_SECONDS=120 \
UFR_SHADER_TIMING_CAPACITY=512 \
"$TEST_TMP/shader-timing-tests"
