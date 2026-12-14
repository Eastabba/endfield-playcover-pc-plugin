#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
SCENE_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-scene-stream.XXXXXX")
trap 'rm -rf "$SCENE_TEST_TMP"' EXIT
export TMPDIR="$SCENE_TEST_TMP/"
for target in arm64-apple-macos26.0 arm64-apple-ios15.0-macabi; do
  xcrun -sdk macosx clang++ -target "$target" -std=c++17 -fobjc-arc -O2 \
    -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework CoreGraphics \
    tests/hg_scene_stream_tests.mm -o "$SCENE_TEST_TMP/tests"
  "$SCENE_TEST_TMP/tests"
done
