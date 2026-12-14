#!/bin/bash
# Build and ad-hoc sign the isolated native resolution guard.
set -euo pipefail
cd "$(dirname "$0")"
OUT="libUFRResolutionGuard.dylib"
if [ "$#" -gt 1 ] || { [ "$#" -eq 1 ] && [ "$1" != --source-sha ]; }; then
  echo "Usage: $0 [--source-sha]" >&2
  exit 2
fi
SOURCE_SHA=$(shasum -a 256 UFRResolutionGuard.mm UFRNativeBuildProfile.hpp UFRNativeResolutionGuard.hpp UFRNativeWindowGeometry.hpp UFRNativeLODGuard.hpp UFRNativeSceneStreamingGuard.hpp UFRHGLODBias.hpp UFRHGLODStreamingRefresh.hpp UFRLegacyLODDelegation.hpp UFRNativeTrace.hpp build-resolution-guard.sh | shasum -a 256 | awk '{print $1}')
if [ "${1:-}" = --source-sha ]; then
  printf '%s\n' "$SOURCE_SHA"
  exit 0
fi
BUILD_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-resolution-guard.XXXXXX")
cleanup_build_tmp() {
  python3 - "$BUILD_TMP" <<'PY'
import os, shutil, sys, tempfile
path=os.path.realpath(sys.argv[1])
if os.path.dirname(path)!=os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-resolution-guard.'):
    raise SystemExit('Refusing unexpected build temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup_build_tmp EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -fobjc-arc -std=c++17 \
  -Wall -Wextra -Werror -O2 "-DUFR_BUILD_SOURCE_SHA=\"${SOURCE_SHA}\"" \
  -dynamiclib -install_name "@rpath/$OUT" -framework Foundation -framework CoreGraphics \
  UFRResolutionGuard.mm -o "$BUILD_TMP/$OUT"
codesign --force --sign - --timestamp=none "$BUILD_TMP/$OUT"
codesign --verify --strict "$BUILD_TMP/$OUT"
mv -f "$BUILD_TMP/$OUT" "$OUT"
DYLIB_SHA=$(shasum -a 256 "$OUT" | awk '{print $1}')
printf '{\n  "createdAtUTC": "%s",\n  "target": "arm64-apple-ios15.0-macabi",\n  "sourceSHA256": "%s",\n  "dylibSHA256": "%s"\n}\n' \
  "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$SOURCE_SHA" "$DYLIB_SHA" > resolution-guard-build-manifest.json
printf 'Built: %s/%s\nSHA256: %s\n' "$(pwd)" "$OUT" "$DYLIB_SHA"
