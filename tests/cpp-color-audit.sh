#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_AUDIT_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-color-tests.XXXXXX")
trap 'rm -rf "$CPP_AUDIT_TEST_TMP"' EXIT
CPP_AUDIT_DEFINES=(-DUFR_CPP_COLOR_AUDIT_CPU_HOST=1)
if [ "${1:-}" = --red-baseline ]; then
  CPP_AUDIT_DEFINES+=(-DUFR_CPP_COLOR_AUDIT_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-color-audit.sh [--red-baseline]" >&2
  exit 2
fi
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=12.0 -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function "${CPP_AUDIT_DEFINES[@]}" \
  -framework Foundation -framework Metal tests/cpp_color_audit_tests.mm -o "$CPP_AUDIT_TEST_TMP/native-cpu-tests"
TMPDIR="$CPP_AUDIT_TEST_TMP/" "$CPP_AUDIT_TEST_TMP/native-cpu-tests"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O1 \
  -Wall -Wextra -Werror -Wno-unused-function \
  -framework Foundation -framework Metal tests/cpp_color_audit_tests.mm -o "$CPP_AUDIT_TEST_TMP/catalyst-cpu-tests"
TMPDIR="$CPP_AUDIT_TEST_TMP/" "$CPP_AUDIT_TEST_TMP/catalyst-cpu-tests"
