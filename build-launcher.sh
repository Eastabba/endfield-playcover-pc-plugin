#!/bin/bash
# Build the standalone SwiftUI launcher into an app bundle or a caller-provided path.
set -euo pipefail
cd "$(dirname "$0")"
if [ "$#" -gt 1 ]; then
    printf 'Usage: %s [new-app-path]\n' "$0" >&2
    exit 2
fi

if [ "$#" -eq 1 ]; then
    output=$1
else
    output="$(mktemp -d /tmp/ufr-launcher.XXXXXX)/UFR Launcher.app"
fi
case "$output" in
    /*) ;;
    *) output="$PWD/$output" ;;
esac
case "$output" in
    *.app) ;;
    *) printf 'The output path must end in .app\n' >&2; exit 2 ;;
esac
if [ -e "$output" ] || [ -L "$output" ]; then
    printf 'Use a new app path: %s\n' "$output" >&2
    exit 2
fi

parent=$(dirname "$output")
staging=$(mktemp -d "$parent/.ufr-launcher.XXXXXX")
trap 'rm -rf -- "$staging"' EXIT
app="$staging/UFR Launcher.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
xcrun swiftc -target arm64-apple-macos14.0 -O -warnings-as-errors \
    launcher/LauncherApp.swift launcher/LauncherState.swift launcher/ContentView.swift \
    -o "$app/Contents/MacOS/UFRLauncher"
cp -X launcher/Info.plist "$app/Contents/Info.plist"
cp -X tools/launcher_backend.py tools/install_preflight.py "$app/Contents/Resources/"
xattr -rc "$app"
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict "$app"
mv -n "$app" "$output"
if [ -e "$app" ]; then
    printf 'The output path appeared during the build: %s\n' "$output" >&2
    exit 1
fi
codesign --verify --strict "$output"
printf '%s\n' "$output"
