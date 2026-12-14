#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d /tmp/ufr-shader-cache-tests.XXXXXX)
trap 'rm -rf "$test_tmp"' EXIT
for test_target in arm64-apple-macos15.0 arm64-apple-ios15.0-macabi; do
    xcrun -sdk macosx clang++ -target "$test_target" -std=c++17 -fobjc-arc -O2 \
        -Wall -Wextra -Werror -framework Foundation -framework Metal \
        tests/shader_cache_tests.mm -o "$test_tmp/$test_target"
    "$test_tmp/$test_target" "$test_tmp/$test_target-data"
done
