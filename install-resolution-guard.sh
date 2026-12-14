#!/bin/bash
# Install the resolution guard after validating the stopped PlayCover app and manifest.
set -euo pipefail
cd "$(dirname "$0")"
GAME_APP=${1:-"$HOME/Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app"}
OUT=libUFRResolutionGuard.dylib
PLUGIN_DIR="$GAME_APP/Frameworks/UserPlugins"
python3 tools/install_preflight.py "$GAME_APP" --plugin "$OUT"
EXPECTED_SHA=$(plutil -extract dylibSHA256 raw -o - resolution-guard-build-manifest.json)
EXPECTED_SOURCE_SHA=$(plutil -extract sourceSHA256 raw -o - resolution-guard-build-manifest.json)
if [ "$(bash build-resolution-guard.sh --source-sha)" != "$EXPECTED_SOURCE_SHA" ]; then
  echo "Current guard sources differ from the manifest. Rebuild before installation." >&2
  exit 1
fi
ACTUAL_SHA=$(shasum -a 256 "$OUT" | awk '{print $1}')
if [ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]; then echo "Build manifest mismatch" >&2;exit 1;fi
codesign --verify --strict "$OUT"
MAIN_PLUGIN="$PLUGIN_DIR/libUnityFPSResolutionUnlocker.dylib"
LEGACY_PLUGIN="$PLUGIN_DIR/libUnityDesktopMode.dylib"
if [ ! -f "$MAIN_PLUGIN" ]; then
  echo "Install the main plugin before its companion guard." >&2
  exit 1
fi
companion_hashes() {
  if [ -f "$LEGACY_PLUGIN" ]; then
    shasum -a 256 "$MAIN_PLUGIN" "$LEGACY_PLUGIN"
  else
    shasum -a 256 "$MAIN_PLUGIN"
  fi
}
BASELINE=$(companion_hashes)
ORIGINAL_ID=
ORIGINAL_SHA=
if [ -f "$PLUGIN_DIR/$OUT" ]; then
  ORIGINAL_ID=$(stat -f '%d:%i:%z' "$PLUGIN_DIR/$OUT")
  ORIGINAL_SHA=$(shasum -a 256 "$PLUGIN_DIR/$OUT" | awk '{print $1}')
  BACKUP_DIR=".ufr-backups/resolution-guard-$(date +%Y%m%d-%H%M%S)-$$"
  mkdir -p "$BACKUP_DIR"
  cp -p "$PLUGIN_DIR/$OUT" "$BACKUP_DIR/$OUT"
  if [ "$(shasum -a 256 "$BACKUP_DIR/$OUT" | awk '{print $1}')" != "$ORIGINAL_SHA" ]; then
    echo "Companion backup differs from the original." >&2
    exit 1
  fi
fi
python3 tools/install_plugin_transaction.py "$GAME_APP" "$OUT" "$OUT" \
  "$EXPECTED_SHA" "$ORIGINAL_ID" "$ORIGINAL_SHA"
AFTER=$(companion_hashes)
if [ "$BASELINE" != "$AFTER" ]; then echo "Existing plugin hash changed unexpectedly" >&2;exit 1;fi
printf 'Installed companion: %s/%s\nSHA256: %s\nExisting plugin hashes preserved:\n%s\n' "$PLUGIN_DIR" "$OUT" "$ACTUAL_SHA" "$AFTER"
