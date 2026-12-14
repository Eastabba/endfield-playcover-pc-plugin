#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash tests/scene-lod.sh
bash tests/pc-settings.sh
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-tests.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
xcrun -sdk macosx clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
  tests/pc_scene_features_tests.mm -o "$TEST_TMP/pc-scene-features-tests"
"$TEST_TMP/pc-scene-features-tests"
xcrun -sdk macosx clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
  tests/actor_lod0_tests.cpp -o "$TEST_TMP/actor-lod0-tests"
"$TEST_TMP/actor-lod0-tests"
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=26.0 -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function \
  -framework Foundation -framework Metal -framework CoreGraphics -framework QuartzCore \
  tests/native_probe_tests.mm UFRDualSensePCMedia.S UFRCharacterSnowShaders.S UFRPCCharacterSnowTex.S -o "$TEST_TMP/probe-tests"
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=26.0 -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function \
  -framework Foundation -framework Metal tests/lighting_tests.mm UFRDualSensePCMedia.S -o "$TEST_TMP/lighting-tests"
"$TEST_TMP/lighting-tests"
MTL_CAPTURE_ENABLED=1 MTL_DEBUG_LAYER=1 UFR_LOG="$TEST_TMP/ufr.log" \
  UFR_TEST_CAPTURE_PATH="$TEST_TMP/test.gputrace" "$TEST_TMP/probe-tests"
env -u MTL_CAPTURE_ENABLED -u MTL_DEBUG_LAYER UFR_CHAR_SNOW_SHADER=0 UFR_LOG="$TEST_TMP/msl-only.log" \
  "$TEST_TMP/probe-tests" --msl-only

bash tests/discord-presence.sh
PYTHONDONTWRITEBYTECODE=1 python3 -O tests/test_install_candidate.py
PYTHONDONTWRITEBYTECODE=1 python3 tests/test_build_source_hash.py
