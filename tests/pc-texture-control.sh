#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
pc_control_tmp=$(mktemp -d /tmp/ufr-pc-control.XXXXXX)
trap 'rm -rf "$pc_control_tmp"' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/pc_texture_control_tests.mm UFRDualSensePCMedia.S -o "$pc_control_tmp/pc-control"
TMPDIR="$pc_control_tmp/" UFR_LOG="$pc_control_tmp/test.log" "$pc_control_tmp/pc-control"
