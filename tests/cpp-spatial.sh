#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_SPATIAL_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-spatial.XXXXXX")
trap 'rm -rf "$CPP_SPATIAL_TEST_TMP"' EXIT
CPP_SPATIAL_DEFINES=(-DUFR_CPP_SPATIAL_CPU_HOST=1)
if [ "${1:-}" = --red-baseline ]; then
  CPP_SPATIAL_DEFINES+=(-DUFR_CPP_SPATIAL_RED_BASELINE=1)
elif [ "${1:-}" = --red-continuous ]; then
  CPP_SPATIAL_DEFINES+=(-DUFR_CPP_SPATIAL_RED_CONTINUOUS=1)
elif [ "${1:-}" = --red-persistent ]; then
  CPP_SPATIAL_DEFINES+=(-DUFR_CPP_SPATIAL_RED_PERSISTENT=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-spatial.sh [--red-baseline|--red-continuous|--red-persistent]" >&2
  exit 2
fi
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=12.0 -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function "${CPP_SPATIAL_DEFINES[@]}" \
  -framework Foundation -framework Metal -weak_framework MetalFX \
  tests/cpp_spatial_tests.mm -o "$CPP_SPATIAL_TEST_TMP/native-cpu-tests"
UFR_TEST_TMP="$CPP_SPATIAL_TEST_TMP/" "$CPP_SPATIAL_TEST_TMP/native-cpu-tests"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function "${CPP_SPATIAL_DEFINES[@]}" \
  -framework Foundation -framework Metal \
  tests/cpp_spatial_tests.mm -o "$CPP_SPATIAL_TEST_TMP/catalyst-cpu-tests"
UFR_TEST_TMP="$CPP_SPATIAL_TEST_TMP/" "$CPP_SPATIAL_TEST_TMP/catalyst-cpu-tests"
