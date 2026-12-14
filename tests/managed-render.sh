#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_RENDER_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-managed-render.XXXXXX")
trap 'rm -rf "$TEST_RENDER_TMP"' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/managed_render_tests.mm UFRDualSensePCMedia.S -o "$TEST_RENDER_TMP/managed-render"
UFR_LOG="$TEST_RENDER_TMP/audit.log" "$TEST_RENDER_TMP/managed-render"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/managed_water_branch_tests.mm UFRDualSensePCMedia.S -o "$TEST_RENDER_TMP/managed-water-branch"
UFR_LOG="$TEST_RENDER_TMP/water.log" "$TEST_RENDER_TMP/managed-water-branch"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/managed_water_far_tests.mm UFRDualSensePCMedia.S -o "$TEST_RENDER_TMP/managed-water-far"
UFR_LOG="$TEST_RENDER_TMP/water-far.log" "$TEST_RENDER_TMP/managed-water-far"
