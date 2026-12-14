#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d /tmp/ufr-pc-media-tests.XXXXXX)
trap 'rm -rf "$test_tmp"' EXIT
xcrun clang++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread \
    tests/pc_media.cpp -o "$test_tmp/pc-media-tests"
"$test_tmp/pc-media-tests"
