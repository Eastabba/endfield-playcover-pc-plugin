#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d /tmp/ufr-wwise-clear-relay.XXXXXX)
trap 'rm -rf "$test_tmp"' EXIT
xcrun -sdk macosx clang++ -arch arm64 -std=c++17 -fobjc-arc -O2 \
    -Wall -Wextra -Werror -Wno-unused-function -framework Foundation \
    tests/wwise_clear_relay.mm -o "$test_tmp/wwise-clear-relay"
"$test_tmp/wwise-clear-relay"
