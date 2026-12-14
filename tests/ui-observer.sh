#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
ui_tmp=$(mktemp -d /tmp/ufr-ui-observer.XXXXXX)
trap 'rm -rf "$ui_tmp"' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/ui_observer_tests.mm UFRDualSensePCMedia.S -o "$ui_tmp/ui-observer"
TMPDIR="$ui_tmp/" UFR_LOG="$ui_tmp/test.log" "$ui_tmp/ui-observer"
