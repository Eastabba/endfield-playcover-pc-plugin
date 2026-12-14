#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CPP_SHADER_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-cpp-shader-tests.XXXXXX")
trap 'rm -rf "$CPP_SHADER_TEST_TMP"' EXIT
CPP_SHADER_DEFINES=(-DUFR_CPP_SHADER_SOURCE_CPU_HOST=1)
if [ "${1:-}" = --red-baseline ]; then
  CPP_SHADER_DEFINES+=(-DUFR_CPP_SHADER_SOURCE_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/cpp-shader-source.sh [--red-baseline]" >&2
  exit 2
fi
CPP_SHADER_CASES=(binary-input immutable real-options disabled live-gates missing-nil same-name lifetime source-bounds macros-names admission-cap byte-cap function-cap export-count export-bytes queued-stop failed-write)
for CPP_SHADER_TARGET in native catalyst; do
  CPP_SHADER_ARCH=(-arch arm64 -mmacosx-version-min=12.0)
  if [ "$CPP_SHADER_TARGET" = catalyst ]; then CPP_SHADER_ARCH=(-target arm64-apple-ios15.0-macabi); fi
  xcrun -sdk macosx clang++ "${CPP_SHADER_ARCH[@]}" -std=c++17 -fobjc-arc -O1 \
    -Wall -Wextra -Werror -Wno-unused-function "${CPP_SHADER_DEFINES[@]}" \
    -framework Foundation -framework Metal tests/cpp_shader_source_tests.mm -o "$CPP_SHADER_TEST_TMP/$CPP_SHADER_TARGET-cpu-tests"
  for CPP_SHADER_CASE in "${CPP_SHADER_CASES[@]}"; do
    CPP_SHADER_CASE_TMP="$CPP_SHADER_TEST_TMP/$CPP_SHADER_TARGET-$CPP_SHADER_CASE"
    mkdir "$CPP_SHADER_CASE_TMP"
    TMPDIR="$CPP_SHADER_CASE_TMP/" "$CPP_SHADER_TEST_TMP/$CPP_SHADER_TARGET-cpu-tests" "$CPP_SHADER_CASE"
  done
  echo "GREEN: $CPP_SHADER_TARGET ${#CPP_SHADER_CASES[@]} isolated CPU contracts"
done
