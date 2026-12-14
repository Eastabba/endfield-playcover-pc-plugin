#!/bin/bash
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-desktop-input.XXXXXX")
cleanup() {
  python3 - "$TMP" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
tmp = os.path.realpath(tempfile.gettempdir())
if os.path.dirname(path) != tmp or not os.path.basename(path).startswith('ufr-desktop-input.'):
    raise SystemExit('Refusing unexpected test temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup EXIT

xcrun -sdk macosx clang++ -std=c++17 -Wall -Wextra -Werror -O2 \
  -I"$ROOT" "$ROOT/tests/desktop_input_tests.cpp" -o "$TMP/desktop-input"
"$TMP/desktop-input"
