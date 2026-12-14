#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
pc_ids_tmp=$(mktemp -d /tmp/ufr-pc-ids.XXXXXX)
trap 'rm -rf "$pc_ids_tmp"' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/pc_texture_property_id_tests.mm UFRDualSensePCMedia.S -o "$pc_ids_tmp/pc-ids"
UFR_LOG="$pc_ids_tmp/test.log" "$pc_ids_tmp/pc-ids"
