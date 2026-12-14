#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

FIXTURE_TMP=$(mktemp -d /tmp/ufr-fg-displaylink.XXXXXX)
trap 'rm -rf "$FIXTURE_TMP"' EXIT
REPORT_PATH="${1:-$FIXTURE_TMP/pacer-report.json}"
mkdir -p "$(dirname "$REPORT_PATH")"
SDKROOT=$(xcrun --sdk macosx --show-sdk-path)

xcrun --sdk macosx clang++ \
  -target arm64-apple-ios17.0-macabi \
  -iframework "$SDKROOT/System/iOSSupport/System/Library/Frameworks" \
  -std=c++17 -fobjc-arc -fblocks -Wall -Wextra -Werror \
  -framework Foundation -framework UIKit -framework Metal -framework QuartzCore \
  tools/fg-displaylink-pacer-fixture.mm -o "$FIXTURE_TMP/fg-displaylink-pacer-fixture"

APP_PATH="$FIXTURE_TMP/FGPacer.app"
mkdir -p "$APP_PATH/Contents/MacOS"
cp -p "$FIXTURE_TMP/fg-displaylink-pacer-fixture" "$APP_PATH/Contents/MacOS/fg-displaylink-pacer-fixture"
cp -p tools/fg-displaylink-pacer-fixture-Info.plist "$APP_PATH/Contents/Info.plist"
codesign --force --sign - --timestamp=none "$APP_PATH"
codesign --verify --strict "$APP_PATH"

set +e
"$APP_PATH/Contents/MacOS/fg-displaylink-pacer-fixture" "$REPORT_PATH" 10 >"$FIXTURE_TMP/fixture.stdout.log" 2>"$FIXTURE_TMP/fixture.stderr.log"
status=$?
set -e
if [ ! -f "$REPORT_PATH" ]; then
  printf '{\n  "schema": "ufr.fg-displaylink-pacer.v1",\n  "status": "fixture-host-start-failed",\n  "durationSeconds": 10,\n  "displayLink": {"available": false, "reachedCallback": false, "preferredMinimum": 120, "preferredMaximum": 120, "preferredPreferred": 120},\n  "failure": "Catalyst UIApplicationMain aborted before window/display-link initialization; see fixture.log and DiagnosticReports",\n  "fixtureExitCode": %s,\n  "presentFPS": 0,\n  "zeroPresentedTimeCount": 0,\n  "emptyQueueCount": 0\n}\n' "$status" > "$REPORT_PATH"
fi
if [ -f "$REPORT_PATH" ]; then
  cp -p "$REPORT_PATH" "$REPORT_PATH.fixture-copy"
fi
cat "$FIXTURE_TMP/fixture.stdout.log"
cat "$FIXTURE_TMP/fixture.stderr.log"
printf 'fixtureExitCode=%s\n' "$status"
exit "$status"
