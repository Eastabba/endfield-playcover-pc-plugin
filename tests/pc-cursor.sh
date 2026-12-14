#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

PC_CURSOR_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-pc-cursor.XXXXXX")
trap 'rm -rf "$PC_CURSOR_TMP"' EXIT

TARGET_ARCH=$(uname -m)
xcrun -sdk macosx clang++ \
  -target "${TARGET_ARCH}-apple-ios15.0-macabi" \
  -std=c++17 -fobjc-arc -O2 -Wall -Wextra -Werror -Wno-unused-function \
  -framework Foundation -framework CoreGraphics \
  tests/pc_cursor_tests.mm -o "$PC_CURSOR_TMP/pc-cursor-tests"

"$PC_CURSOR_TMP/pc-cursor-tests"
