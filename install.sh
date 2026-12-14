#!/bin/bash
# Install the newly built and signed project plugin. Preserve the optional legacy desktop UI
# plugin because it continues to provide the full desktop keyboard and mouse interface.
set -euo pipefail
cd "$(dirname "$0")"
DEFAULT_GAME_APP="$HOME/Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app"
GAME_APP=${1:-"$DEFAULT_GAME_APP"}
OUT=libUnityFPSResolutionUnlocker.dylib
python3 tools/install_preflight.py "$GAME_APP" --plugin "$OUT"
if [ ! -f "$OUT" ] || [ ! -f build-manifest.json ]; then
  echo "Run ./build.sh first." >&2
  exit 1
fi
EXPECTED_SHA=$(plutil -extract dylibSHA256 raw -o - build-manifest.json)
EXPECTED_SOURCE_SHA=$(plutil -extract sourceSHA256 raw -o - build-manifest.json)
if [ "$(bash build.sh --source-sha)" != "$EXPECTED_SOURCE_SHA" ]; then
  echo "Current build inputs differ from the manifest. Rebuild before the standard installation." >&2
  exit 1
fi
ACTUAL_SHA=$(shasum -a 256 "$OUT" | awk '{print $1}')
if [ "$EXPECTED_SHA" != "$ACTUAL_SHA" ]; then
  echo "Binary does not match build-manifest.json; rebuild before installing." >&2
  exit 1
fi
codesign --verify --strict "$OUT"
PLUGIN_DIR="$GAME_APP/Frameworks/UserPlugins"
ORIGINAL_ID=
ORIGINAL_SHA=
if [ -f "$PLUGIN_DIR/$OUT" ]; then
  ORIGINAL_ID=$(stat -f '%d:%i:%z' "$PLUGIN_DIR/$OUT")
  ORIGINAL_SHA=$(shasum -a 256 "$PLUGIN_DIR/$OUT" | awk '{print $1}')
  BACKUP_DIR=".ufr-backups/installed-$(date +%Y%m%d-%H%M%S)-$$"
  mkdir -p "$BACKUP_DIR"
  # The install is an atomic rename below, so a hard link preserves the
  # previous signed binary while sharing its 1.8 GB data blocks.  Falling
  # back to a copy keeps installs working across filesystems, but reports the
  # storage cost so repeated installs cannot silently consume the disk.
  if ln "$PLUGIN_DIR/$OUT" "$BACKUP_DIR/$OUT" 2>/dev/null; then
    BACKUP_KIND=hardlink
  else
    cp -p "$PLUGIN_DIR/$OUT" "$BACKUP_DIR/$OUT"
    BACKUP_KIND=copy
  fi
  BACKUP_SIZE=$(stat -f '%z' "$BACKUP_DIR/$OUT")
  BACKUP_NLINK=$(stat -f '%l' "$BACKUP_DIR/$OUT")
  if [ "$(shasum -a 256 "$BACKUP_DIR/$OUT" | awk '{print $1}')" != "$ORIGINAL_SHA" ]; then
    echo "Plugin backup differs from the original." >&2
    exit 1
  fi
  echo "Backup: $PWD/$BACKUP_DIR/$OUT kind=$BACKUP_KIND bytes=$BACKUP_SIZE nlink=$BACKUP_NLINK"
fi
python3 tools/install_plugin_transaction.py "$GAME_APP" "$OUT" "$OUT" \
  "$EXPECTED_SHA" "$ORIGINAL_ID" "$ORIGINAL_SHA"
echo "Installed: $PLUGIN_DIR/$OUT"
echo "SHA256: $ACTUAL_SHA"
# Keep at most the 2 most recent 1.9 GB installed plugin backups so repeated
# installs do not silently grow .ufr-backups/ past 10 GB.
if [ -d ".ufr-backups" ]; then
  python3 -c '
import pathlib, shutil
dirs = sorted(
    (p for p in pathlib.Path(".ufr-backups").glob("installed-*") if p.is_dir()),
    key=lambda p: p.name,
    reverse=True,
)
for old in dirs[2:]:
    shutil.rmtree(old)
'
fi

# The game is sandboxed and sees its own redirected TMPDIR.  Discord's IPC
# socket lives in the Darwin user-temp directory, so expose only that socket
# namespace through the already writable container tmp directory.  These are
# symlinks, not sockets, and never touch the game app or VFS.
GAME_TMP="$HOME/Library/Containers/com.gryphline.endfield.ios/Data/tmp"
USER_TMP=$(getconf DARWIN_USER_TEMP_DIR 2>/dev/null || true)
if [ "$GAME_APP" != "$DEFAULT_GAME_APP" ]; then
  echo "Discord IPC links are managed only for the default PlayCover installation."
elif [ ! -d "$GAME_TMP" ]; then
  echo "Warning: game tmp does not exist yet; launch the game through PlayCover, then rerun install.sh to create Discord IPC links." >&2
elif [ -n "$USER_TMP" ]; then
  for i in 0 1 2 3 4 5 6 7 8 9; do
    LINK_PATH="$GAME_TMP/discord-ipc-$i"
    TARGET_PATH="${USER_TMP%/}/discord-ipc-$i"
    if [ -e "$LINK_PATH" ] || [ -L "$LINK_PATH" ]; then
      if [ ! -L "$LINK_PATH" ]; then
        echo "Discord IPC path conflict preserved: $LINK_PATH" >&2
        continue
      fi
      if [ -d "$LINK_PATH" ]; then
        echo "Discord IPC directory symlink conflict preserved: $LINK_PATH" >&2
        continue
      fi
      if [ "$(readlink "$LINK_PATH")" = "$TARGET_PATH" ]; then continue; fi
    fi
    LINK_TMP="$GAME_TMP/.ufr-discord-ipc-$i-$$"
    rm -f "$LINK_TMP"
    if ln -s "$TARGET_PATH" "$LINK_TMP" && mv -f "$LINK_TMP" "$LINK_PATH"; then
      if [ ! -L "$LINK_PATH" ] || [ "$(readlink "$LINK_PATH")" != "$TARGET_PATH" ]; then
        echo "Discord IPC link verification failed: $LINK_PATH" >&2
      fi
    else
      rm -f "$LINK_TMP"
      echo "Could not create Discord IPC link: $LINK_PATH" >&2
    fi
  done
fi
LEGACY_DESKTOP="$PLUGIN_DIR/libUnityDesktopMode.dylib"
if [ -f "$LEGACY_DESKTOP" ]; then
  echo "Preserved existing legacy desktop UI plugin: $LEGACY_DESKTOP"
else
  echo "No legacy desktop UI plugin present; the new project dylib remains independently loadable."
fi
echo "Fully quit and restart the game to load this version."
