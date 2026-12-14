#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_CONTROL_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-control.XXXXXX")
trap 'rm -rf "$CPP_CONTROL_TEST_TMP"' EXIT
CPP_CONTROL_DEFINES=(-DUFR_CPP_CONTROL_CPU_HOST=1)
if [ "${1:-}" = --red-baseline ]; then
  CPP_CONTROL_DEFINES+=(-DUFR_CPP_CONTROL_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-control.sh [--red-baseline]" >&2
  exit 2
fi
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=12.0 -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror "${CPP_CONTROL_DEFINES[@]}" -framework Foundation \
  tests/cpp_control_tests.mm -o "$CPP_CONTROL_TEST_TMP/native-cpu-tests"
TMPDIR="$CPP_CONTROL_TEST_TMP/" "$CPP_CONTROL_TEST_TMP/native-cpu-tests"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror "${CPP_CONTROL_DEFINES[@]}" -framework Foundation \
  tests/cpp_control_tests.mm -o "$CPP_CONTROL_TEST_TMP/catalyst-cpu-tests"
TMPDIR="$CPP_CONTROL_TEST_TMP/" "$CPP_CONTROL_TEST_TMP/catalyst-cpu-tests"
