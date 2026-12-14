#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-pc-bank-tests.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
xcrun clang++ -std=c++17 -O2 -Wall -Wextra -Werror tests/pc_bank_synthetic_tests.cpp -o "$TEST_TMP/pc-bank-synthetic-tests"
"$TEST_TMP/pc-bank-synthetic-tests"
if [[ "${1:-}" == --synthetic-only ]]; then
  exit 0
fi
if [[ ! -f validation/20261018-dualsense-pcm/pc-content/replacements.json ]]; then
  printf '%s\n' 'INFO: historical private controller provenance is absent; running the committed 1835-bank and Init provenance test.'
  python3 tests/pc_file_bank_content_tests.py
  exit 0
fi
xcrun clang++ -std=c++17 -O2 -Wall -Wextra -Werror tests/pc_bank_content_tests.cpp -o "$TEST_TMP/pc-bank-tests"
"$TEST_TMP/pc-bank-tests" validation/20261018-dualsense-pcm/pc-content/banks

python3 tests/pc_file_bank_content_tests.py
