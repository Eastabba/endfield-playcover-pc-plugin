#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

FIXTURE_TMP=$(mktemp -d /tmp/ufr-fg-fi-timing.XXXXXX)
trap 'rm -rf "$FIXTURE_TMP"' EXIT
REPORT_PATH="${1:-$FIXTURE_TMP/fi-timing.json}"
mkdir -p "$(dirname "$REPORT_PATH")"

xcrun --sdk macosx clang++ \
  -target arm64-apple-macos27.0 \
  -std=c++17 -fobjc-arc -fblocks -Wall -Wextra -Werror \
  -framework Foundation -framework Metal -framework MetalFX \
  tools/fg-fi-timing-fixture.mm -o "$FIXTURE_TMP/fg-fi-timing-fixture"

set +e
"$FIXTURE_TMP/fg-fi-timing-fixture" "$REPORT_PATH" >"$FIXTURE_TMP/fixture.stdout.log" 2>"$FIXTURE_TMP/fixture.stderr.log"
status=$?
set -e
if [ -f "$REPORT_PATH" ]; then
  cp -p "$REPORT_PATH" "$REPORT_PATH.fixture-copy"
fi
cat "$FIXTURE_TMP/fixture.stdout.log"
cat "$FIXTURE_TMP/fixture.stderr.log"
printf 'fixtureExitCode=%s\n' "$status"
exit "$status"
