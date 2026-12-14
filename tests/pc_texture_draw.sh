#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d /tmp/ufr-pc-texture-draw-tests.XXXXXX)
trap 'rm -rf "$test_tmp"' EXIT
xcrun clang++ -std=c++17 -fobjc-arc -O2 -Wall -Wextra -Werror -pthread \
    -framework Foundation -framework Metal tests/pc_texture_draw_tests.mm \
    -o "$test_tmp/pc-texture-draw-tests"
"$test_tmp/pc-texture-draw-tests"
