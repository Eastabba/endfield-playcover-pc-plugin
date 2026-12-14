#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-scene-detail.XXXXXX")
trap 'python3 -c '\''import shutil,sys; shutil.rmtree(sys.argv[1],ignore_errors=True)'\'' "$TMP"' EXIT
for target in arm64-apple-macos26.0 arm64-apple-ios15.0-macabi; do
  xcrun -sdk macosx clang++ -target "$target" -std=c++17 -fobjc-arc -O2 \
    -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework CoreGraphics \
    tests/hg_scene_detail_tests.mm -o "$TMP/tests"
  "$TMP/tests"
done
