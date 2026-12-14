#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
pc_stage_tmp=$(mktemp -d /tmp/ufr-pc-draw-stages.XXXXXX)
trap 'rm -rf "$pc_stage_tmp"' EXIT
xcrun clang++ -std=c++17 -fobjc-arc -O2 -Wall -Wextra -Werror -pthread \
  -framework Foundation -framework Metal tests/pc_texture_draw_stage_tests.mm -o "$pc_stage_tmp/stages"
"$pc_stage_tmp/stages"
