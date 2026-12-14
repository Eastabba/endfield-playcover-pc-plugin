#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
FX_PREFERENCE_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-fx-preference.XXXXXX")
FX_PREFERENCE_TEST_TMP=$(python3 -c 'import os, sys; print(os.path.realpath(sys.argv[1]))' "$FX_PREFERENCE_TEST_TMP")
cleanup_fx_preference_tmp() {
  python3 - "$FX_PREFERENCE_TEST_TMP" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
if os.path.dirname(path) != os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-fx-preference.'):
    raise SystemExit('Refusing unexpected test temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup_fx_preference_tmp EXIT
FX_PREFERENCE_DEFINES=(-DUFR_FX_PREFERENCE_CPU_HOST=1)
if [ "${1:-}" = --red-baseline ]; then
  FX_PREFERENCE_DEFINES+=(-DUFR_FX_PREFERENCE_RED_BASELINE=1)
elif [ "$#" -ne 0 ]; then
  echo "Usage: tests/fx-preference.sh [--red-baseline]" >&2
  exit 2
fi
FX_PREFERENCE_STATUS=0
for platform in native catalyst; do
  mkdir "$FX_PREFERENCE_TEST_TMP/$platform"
  if [ "$platform" = native ]; then
    FX_PREFERENCE_TARGET=(-arch arm64 -mmacosx-version-min=12.0)
  else
    FX_PREFERENCE_TARGET=(-target arm64-apple-ios15.0-macabi)
  fi
  xcrun -sdk macosx clang++ "${FX_PREFERENCE_TARGET[@]}" -std=c++17 -fobjc-arc -O1 \
    -Wall -Wextra -Werror "${FX_PREFERENCE_DEFINES[@]}" -framework Foundation \
    tests/fx_preference_tests.mm -o "$FX_PREFERENCE_TEST_TMP/$platform-tests"
  echo "fx preference platform: $platform"
  if UFR_FX_TEST_DIR="$FX_PREFERENCE_TEST_TMP/$platform" "$FX_PREFERENCE_TEST_TMP/$platform-tests"; then
    :
  else
    FX_PREFERENCE_STATUS=1
  fi
  xcrun -sdk macosx clang++ "${FX_PREFERENCE_TARGET[@]}" -std=c++17 -fobjc-arc -O1 \
    -Wall -Wextra -Werror -framework Foundation tests/fx_preference_sandbox.mm \
    -o "$FX_PREFERENCE_TEST_TMP/$platform-sandbox-tests"
  FX_PREFERENCE_ANCESTOR=/private/var
  if UFR_FX_TEST_DIR="$FX_PREFERENCE_TEST_TMP/$platform" UFR_FX_BLOCKED_ANCESTOR="$FX_PREFERENCE_ANCESTOR" \
    sandbox-exec -p '(version 1) (allow default) (deny file-read* (literal "/private/var"))' \
    "$FX_PREFERENCE_TEST_TMP/$platform-sandbox-tests"; then
    :
  else
    FX_PREFERENCE_STATUS=1
  fi
done
exit "$FX_PREFERENCE_STATUS"
