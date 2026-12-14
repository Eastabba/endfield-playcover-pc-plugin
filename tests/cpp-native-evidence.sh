#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_NATIVE_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-native-evidence.XXXXXX")
trap 'rm -rf "$CPP_NATIVE_TEST_TMP"' EXIT
CPP_NATIVE_DEFINES=()
if [ "${1:-}" = --red-baseline ]; then
  CPP_NATIVE_DEFINES+=(-DUFR_CPP_NATIVE_EVIDENCE_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-native-evidence.sh [--red-baseline]" >&2
  exit 2
fi
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=12.0 -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function ${CPP_NATIVE_DEFINES[@]+"${CPP_NATIVE_DEFINES[@]}"} \
  -framework Foundation -framework Metal tests/cpp_native_evidence_tests.mm \
  -o "$CPP_NATIVE_TEST_TMP/native-cpu-tests"
UFR_CPP_NATIVE_TEST_TMP="$CPP_NATIVE_TEST_TMP" TMPDIR="$CPP_NATIVE_TEST_TMP/" "$CPP_NATIVE_TEST_TMP/native-cpu-tests"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function ${CPP_NATIVE_DEFINES[@]+"${CPP_NATIVE_DEFINES[@]}"} \
  -framework Foundation -framework Metal tests/cpp_native_evidence_tests.mm \
  -o "$CPP_NATIVE_TEST_TMP/catalyst-cpu-tests"
UFR_CPP_NATIVE_TEST_TMP="$CPP_NATIVE_TEST_TMP" TMPDIR="$CPP_NATIVE_TEST_TMP/" "$CPP_NATIVE_TEST_TMP/catalyst-cpu-tests"
