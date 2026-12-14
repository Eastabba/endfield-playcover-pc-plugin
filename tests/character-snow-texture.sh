#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
snow_tmp=$(mktemp -d /tmp/ufr-character-snow-texture.XXXXXX)
trap 'rm -rf "$snow_tmp"' EXIT
printf '%s  %s\n' 389ef9f4eeebc938ac692ac90c4df7561b85c96932d153602673543f9c2a39e7 \
  UFRPCCharacterSnowTex.bin | shasum -a 256 -c -
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics \
  tests/character_snow_texture_tests.mm UFRDualSensePCMedia.S UFRPCCharacterSnowTex.S -o "$snow_tmp/character-snow-texture"
TMPDIR="$snow_tmp/" UFR_LOG="$snow_tmp/test.log" "$snow_tmp/character-snow-texture"
