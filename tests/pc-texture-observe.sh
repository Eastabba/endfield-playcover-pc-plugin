#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
pc_observe_tmp=$(mktemp -d /tmp/ufr-pc-observe.XXXXXX)
trap 'rm -rf "$pc_observe_tmp"' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/pc_texture_observe_tests.mm UFRDualSensePCMedia.S -o "$pc_observe_tmp/observe"
TMPDIR="$pc_observe_tmp/" UFR_LOG="$pc_observe_tmp/test.log" "$pc_observe_tmp/observe"
