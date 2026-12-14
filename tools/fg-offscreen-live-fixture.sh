#!/bin/bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 ]] ||
   [[ "$1" != appkit && "$1" != catalyst ]] ||
   [[ $# -eq 3 && "$3" != product ]]; then
    printf 'Usage: %s appkit|catalyst NEW_REPORT.json [product]\n' "$0" >&2
    exit 2
fi
platform=$1
report=$(python3 -c 'import os, sys; print(os.path.abspath(sys.argv[1]))' "$2")
mode=${3:-}
if [[ -e "$report" || -L "$report" ]]; then
    printf 'Choose a new report path: %s\n' "$report" >&2
    exit 2
fi
mkdir -p "$(dirname "$report")"
cd "$(dirname "$0")/.."

fixture_tmp=$(mktemp -d /tmp/ufr-offscreen-live.XXXXXX)
printf 'Fixture binary and build evidence: %s\n' "$fixture_tmp"
flags=(-std=c++17 -fobjc-arc -O2 -Wall -Wextra -Werror
    -DUFR_OFFSCREEN_FIXTURE_REAL_FI -DUFR_FI_TIMING_SOURCE_ONLY
    -framework Foundation -framework Metal -framework MetalFX -framework QuartzCore)
sources=(tools/offscreen-display-gpu-fixture.mm tools/fg-fi-timing-fixture.mm)
if [[ "$platform" == catalyst ]]; then
    sdk=$(xcrun --sdk macosx --show-sdk-path)
    app="$fixture_tmp/OffscreenLiveFI.app"
    binary="$app/Contents/MacOS/fg-displaylink-pacer-fixture"
    plist="$app/Contents/Info.plist"
    mkdir -p "$(dirname "$binary")"
    cp tools/fg-displaylink-pacer-fixture-Info.plist "$plist"
    plutil -replace CFBundleIdentifier -string org.ufr.validation.offscreen-live-fi "$plist"
    plutil -replace CFBundleDisplayName -string 'Offscreen MetalFX Fixture' "$plist"
    plutil -replace UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication.0.UISceneDelegateClassName \
        -string UFRDisplayFixtureSceneDelegate "$plist"
    xcrun --sdk macosx clang++ -target arm64-apple-ios17.0-macabi \
        -iframework "$sdk/System/iOSSupport/System/Library/Frameworks" \
        "${flags[@]}" -framework UIKit "${sources[@]}" -o "$binary"
    codesign --force --sign - --timestamp=none "$app"
    codesign --verify --strict "$app"
    launch=(/usr/bin/open -n -W "$app" --args --ufr-output "$report")
    if [[ "$mode" == product ]]; then launch+=(--ufr-product); fi
else
    binary="$fixture_tmp/offscreen-live-fixture"
    xcrun --sdk macosx clang++ -target arm64-apple-macos27.0 \
        "${flags[@]}" -framework AppKit "${sources[@]}" -o "$binary"
    launch=("$binary" "$report")
    if [[ "$mode" == product ]]; then launch+=(product 240); fi
fi
shasum -a 256 "${sources[@]}" tools/UFROffscreenPresent.hpp tools/UFRFramePacer.hpp "$binary" > "$fixture_tmp/build.sha256"

status=0
"${launch[@]}" || status=$?
if [[ ! -s "$report" ]]; then
    printf 'Fixture produced no report. Launch status %d.\n' "$status" >&2
    exit 1
fi
python3 - "$report" <<'PY'
import json
import sys

with open(sys.argv[1]) as report:
    result = json.load(report)
keys = ("fixtureIntegrationPassed", "fixtureScreenMaximumFPS", "fixtureLiveFISuccessfulTimingCount",
        "actualPresentedHz", "presentedRealFrames", "presentedGeneratedFrames", "timingFailures", "failure")
print(json.dumps({key: result.get(key) for key in keys}))
sys.exit(0 if result.get("fixtureIntegrationPassed") is True else 1)
PY
exit "$status"
