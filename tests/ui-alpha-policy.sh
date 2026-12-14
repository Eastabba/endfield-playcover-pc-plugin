#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TMP=$(mktemp -d /tmp/ufr-ui-alpha-policy.XXXXXX)
trap 'rm -rf "$TMP"' EXIT
xcrun clang++ -std=c++17 -Wall -Wextra -Werror -Itools tests/ui_alpha_policy_tests.cpp -o "$TMP/ui-alpha-policy"
"$TMP/ui-alpha-policy"
