#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
probe_tmp=$(mktemp -d /tmp/ufr-character-snow-tests.XXXXXX)
trap 'rm -rf "$probe_tmp"' EXIT
xcrun --sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/character_snow_probe_tests.mm UFRDualSensePCMedia.S -o "$probe_tmp/character-snow-probe"
TMPDIR="$probe_tmp/" UFR_LOG="$probe_tmp/test.log" "$probe_tmp/character-snow-probe"
