#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d "${TMPDIR:-/tmp}/ufr-metalfx-temporal.XXXXXX")
cleanup() {
  python3 - "$test_tmp" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
if os.path.dirname(path) != os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-metalfx-temporal.'):
    raise SystemExit('Refusing unexpected MetalFX fixture directory')
shutil.rmtree(path)
PY
}
trap cleanup EXIT
xcrun -sdk macosx clang++ -arch arm64 -mmacosx-version-min=14.0 -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -framework Foundation -framework Metal -framework MetalFX \
  tests/metalfx_temporal_fixture.mm -o "$test_tmp/metalfx-temporal"
"$test_tmp/metalfx-temporal"
