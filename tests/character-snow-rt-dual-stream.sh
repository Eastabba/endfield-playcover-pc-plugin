#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."

tmp=$(mktemp -d /tmp/ufr-character-snow-rt-dual-stream.XXXXXX)
trap 'rm -rf "$tmp"' EXIT

xcrun clang++ -std=c++17 -fobjc-arc -fblocks -Wall -Wextra -Werror \
  -Wno-unused-function -I. \
  -framework Foundation -framework Metal \
  tests/character_snow_rt_dual_stream_tests.mm UFRCharacterSnowShaders.S \
  -o "$tmp/rt-dual-stream-tests"

MTL_DEBUG_LAYER=1 "$tmp/rt-dual-stream-tests"
