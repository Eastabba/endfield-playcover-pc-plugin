#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_EVIDENCE_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-evidence.XXXXXX")
trap 'rm -rf "$CPP_EVIDENCE_TEST_TMP"' EXIT
CPP_EVIDENCE_DEFINES=()
if [ "${1:-}" = --red-baseline ]; then
  CPP_EVIDENCE_DEFINES+=(-DUFR_CPP_SPATIAL_EVIDENCE_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-spatial-evidence.sh [--red-baseline]" >&2
  exit 2
fi
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=12.0 -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function ${CPP_EVIDENCE_DEFINES[@]+"${CPP_EVIDENCE_DEFINES[@]}"} \
  -framework Foundation -framework Metal tests/cpp_spatial_evidence_tests.mm \
  -o "$CPP_EVIDENCE_TEST_TMP/native-cpu-tests"
UFR_CPP_EVIDENCE_TEST_TMP="$CPP_EVIDENCE_TEST_TMP" TMPDIR="$CPP_EVIDENCE_TEST_TMP/" "$CPP_EVIDENCE_TEST_TMP/native-cpu-tests"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function ${CPP_EVIDENCE_DEFINES[@]+"${CPP_EVIDENCE_DEFINES[@]}"} \
  -framework Foundation -framework Metal tests/cpp_spatial_evidence_tests.mm \
  -o "$CPP_EVIDENCE_TEST_TMP/catalyst-cpu-tests"
UFR_CPP_EVIDENCE_TEST_TMP="$CPP_EVIDENCE_TEST_TMP" TMPDIR="$CPP_EVIDENCE_TEST_TMP/" "$CPP_EVIDENCE_TEST_TMP/catalyst-cpu-tests"
