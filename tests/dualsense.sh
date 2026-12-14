#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-dualsense-tests.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
export TMPDIR="$TEST_TMP/"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal \
  tests/dualsense_tests.mm UFRDualSensePCMedia.S UFRDualSensePCFileBanks.S -o "$TEST_TMP/dualsense-tests"
UFR_LOG="$TEST_TMP/ufr.log" "$TEST_TMP/dualsense-tests"
