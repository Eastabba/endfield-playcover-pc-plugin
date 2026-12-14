#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-discord-presence-tests.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
export TMPDIR="$TEST_TMP/"
xcrun clang++ -std=c++17 -fobjc-arc -O2 -Wall -Wextra -Werror \
  -framework Foundation -I. tests/discord_presence_tests.mm -o "$TEST_TMP/discord-presence-tests"
"$TEST_TMP/discord-presence-tests"
