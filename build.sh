#!/bin/bash
# Build the arm64 dylib injected into PlayCover’s iOS-on-Mac environment.
#
# Compile for Mac Catalyst (platform=6), not plain iOS (platform=2).
# An injected dylib for an iOS app running under PlayCover on macOS must use the
# Catalyst platform or dyld rejects it. libUnityDesktopMode.dylib uses platform=6.
set -euo pipefail

cd "$(dirname "$0")"
if [ "$#" -gt 1 ] || { [ "$#" -eq 1 ] && [ "$1" != --source-sha ]; }; then
  echo "Usage: $0 [--source-sha]" >&2
  exit 2
fi

OUT="libUnityFPSResolutionUnlocker.dylib"
SDKROOT=$(xcrun --sdk macosx --show-sdk-path)
IOS_SUPPORT="$SDKROOT/System/iOSSupport/System/Library/Frameworks"
BUILD_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-build.XXXXXX")
cleanup_build_tmp() {
  python3 - "$BUILD_TMP" <<'PY'
import os, shutil, sys, tempfile
path=os.path.realpath(sys.argv[1])
if os.path.dirname(path)!=os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith('ufr-build.'):
    raise SystemExit('Refusing unexpected build temporary directory')
shutil.rmtree(path)
PY
}
trap cleanup_build_tmp EXIT

COMPILE_FLAGS=(-target arm64-apple-ios15.0-macabi -iframework "$IOS_SUPPORT"
  -fobjc-arc -std=c++17 -DUFR_DESKTOP_UIKIT=1)
ENTRY=UnityFPSResolutionUnlocker.mm
PC_TEX_FOUND=0
PC_TEX_MISSING=()
for part in 00 01 02 03 04 05 06 07; do
  if [ -f "UFRPCTextures.part${part}.bin" ]; then
    PC_TEX_FOUND=$((PC_TEX_FOUND + 1))
  else
    PC_TEX_MISSING+=("UFRPCTextures.part${part}.bin")
  fi
done
if [ "$PC_TEX_FOUND" -eq 8 ]; then
  PC_TEX_ASM="UFRPCTextures.S"
  PC_TEX_LINK_FLAGS=(
    -Wl,-segprot,__UFRP00,r,r -Wl,-segprot,__UFRP01,r,r
    -Wl,-segprot,__UFRP02,r,r -Wl,-segprot,__UFRP03,r,r
    -Wl,-segprot,__UFRP04,r,r -Wl,-segprot,__UFRP05,r,r
    -Wl,-segprot,__UFRP06,r,r -Wl,-segprot,__UFRP07,r,r
  )
elif [ "$PC_TEX_FOUND" -eq 0 ]; then
  PC_TEX_ASM="UFRPCTexturesEmpty.S"
  PC_TEX_LINK_FLAGS=()
else
  echo "Incomplete local PC texture pack ($PC_TEX_FOUND/8 parts present); missing: ${PC_TEX_MISSING[*]}" >&2
  exit 1
fi
ASSEMBLY=(UFRDualSensePCMedia.S UFRDualSensePCFileBanks.S "$PC_TEX_ASM" UFRPCCharacterSnowTex.S UFRCharacterSnowShaders.S)
source_fingerprint() {
  xcrun -sdk macosx clang++ "${COMPILE_FLAGS[@]}" -MM -MT ufr "$ENTRY" "${ASSEMBLY[@]}" > "$BUILD_TMP/source.d" || return
  python3 tools/build_source_hash.py "$BUILD_TMP/source.d" "$ENTRY" "${ASSEMBLY[@]}" build.sh tools/build_source_hash.py
}
SOURCE_SHA=$(source_fingerprint)
if [ "${1:-}" = --source-sha ]; then
  printf '%s\n' "$SOURCE_SHA"
  exit 0
fi
xcrun -sdk macosx clang++ "${COMPILE_FLAGS[@]}" \
  -Wall -Wextra -Werror \
  "-DUFR_BUILD_SOURCE_SHA=\"${SOURCE_SHA}\"" \
  -O2 \
  -dynamiclib \
  -Wl,-w \
  "${PC_TEX_LINK_FLAGS[@]+"${PC_TEX_LINK_FLAGS[@]}"}" \
  -install_name "@rpath/${OUT}" \
  -framework Foundation \
  -framework Metal \
  -weak_framework MetalFX \
  -framework QuartzCore \
  -framework CoreGraphics \
  -framework GameController \
  -framework UIKit \
  "$ENTRY" "${ASSEMBLY[@]}" \
  -o "$BUILD_TMP/$OUT"

RECHECKED_SHA=$(source_fingerprint)
if [ "$RECHECKED_SHA" != "$SOURCE_SHA" ]; then
  echo "Build inputs changed during compilation. Retry the build." >&2
  exit 1
fi

# Ad-hoc signing is required by the fakesigned PlayCover app.
codesign --force --sign - --timestamp=none "$BUILD_TMP/$OUT"
codesign --verify --strict "$BUILD_TMP/$OUT"
mv -f "$BUILD_TMP/$OUT" "$OUT"
DYLIB_SHA=$(shasum -a 256 "$OUT" | awk '{print $1}')
BUILD_TIME=$(date -u +%Y-%m-%dT%H:%M:%SZ)
SDK_VERSION=$(xcrun -sdk macosx --show-sdk-version)
manifest_asset() {
  local path=$1
  local sha bytes
  sha=$(shasum -a 256 "$path" | awk '{print $1}')
  bytes=$(stat -f %z "$path")
  printf '    {"path": "%s", "bytes": %s, "sha256": "%s"}' "$path" "$bytes" "$sha"
}
{
  printf '{\n'
  printf '  "createdAtUTC": "%s",\n' "$BUILD_TIME"
  printf '  "target": "arm64-apple-ios15.0-macabi",\n'
  printf '  "sdkVersion": "%s",\n' "$SDK_VERSION"
  printf '  "sourceSHA256": "%s",\n' "$SOURCE_SHA"
  printf '  "dylibSHA256": "%s",\n' "$DYLIB_SHA"
  printf '  "embeddedAssets": [\n'
  manifest_asset UFRCharacterSnowShaders.S; printf ',\n'
  manifest_asset UFRCharacterSnowShaders.bin; printf ',\n'
  manifest_asset UFRPCCharacterSnowTex.S; printf ',\n'
  manifest_asset UFRPCCharacterSnowTex.bin; printf '\n'
  printf '  ]\n'
  printf '}\n'
} > build-manifest.json

echo "Built: $(pwd)/$OUT"
file "$OUT"
otool -l "$OUT" | grep -A3 LC_BUILD_VERSION | head -5
otool -L "$OUT"
echo "SHA256: $DYLIB_SHA"
