#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
LIFECYCLE_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-lifecycle.XXXXXX")
trap 'rm -rf "$LIFECYCLE_TMP"' EXIT
export TMPDIR="$LIFECYCLE_TMP/"
export UFR_TEST_TMP="$LIFECYCLE_TMP/"
SDKROOT=$(xcrun --sdk macosx --show-sdk-path)
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -iframework "$SDKROOT/System/iOSSupport/System/Library/Frameworks" -DUFR_DESKTOP_UIKIT=1 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal -framework CoreGraphics -framework QuartzCore \
  -framework UIKit -framework GameController \
  tests/lifecycle_tests.mm UFRDualSensePCMedia.S UFRCharacterSnowShaders.S UFRPCCharacterSnowTex.S \
  -o "$LIFECYCLE_TMP/main-lifecycle"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework CoreGraphics \
  tests/guard_lifecycle_tests.mm -o "$LIFECYCLE_TMP/guard-lifecycle"
UFR_LOG="$LIFECYCLE_TMP/main.log" "$LIFECYCLE_TMP/main-lifecycle"
UFR_LOG="$LIFECYCLE_TMP/inflight.log" "$LIFECYCLE_TMP/main-lifecycle" --inflight
UFR_LOG="$LIFECYCLE_TMP/feedback.log" "$LIFECYCLE_TMP/main-lifecycle" --feedback
UFR_LOG="$LIFECYCLE_TMP/exit-only.log" "$LIFECYCLE_TMP/main-lifecycle" --exit-only
UFR_LOG="$LIFECYCLE_TMP/appkit-first.log" "$LIFECYCLE_TMP/main-lifecycle" --appkit-first
UFR_LOG="$LIFECYCLE_TMP/uikit-first.log" "$LIFECYCLE_TMP/main-lifecycle" --uikit-first
UFR_LOG="$LIFECYCLE_TMP/quit-cancellation.log" "$LIFECYCLE_TMP/main-lifecycle" --quit-cancellation
UFR_LOG="$LIFECYCLE_TMP/exit-watchdog-disabled.log" "$LIFECYCLE_TMP/main-lifecycle" --exit-watchdog-disabled
python3 - "$LIFECYCLE_TMP/main-lifecycle" "$LIFECYCLE_TMP" <<'PY'
import os, subprocess, sys, time
binary, tmpdir = sys.argv[1], sys.argv[2]
for flag in ("--exit-watchdog-hang", "--exit-watchdog-atexit-deadlock"):
    env = dict(os.environ, UFR_LOG=os.path.join(tmpdir, f"{flag.lstrip('-')}.log"))
    t0 = time.monotonic()
    result = subprocess.run([binary, flag], env=env, timeout=3.0)
    elapsed = time.monotonic() - t0
    if result.returncode != 0:
        raise SystemExit(f"FAIL: {flag} exited with {result.returncode}")
    print(f"PASS: {flag} exited cleanly with 0 in {elapsed:.3f}s")
PY
UFR_LOG="$LIFECYCLE_TMP/snow-metal.log" "$LIFECYCLE_TMP/main-lifecycle" --snow-metal-isolation
UFR_LOG="$LIFECYCLE_TMP/snow-probe.log" "$LIFECYCLE_TMP/main-lifecycle" --snow-probe-isolation
UFR_LOG="$LIFECYCLE_TMP/snow-metal-msl.log" "$LIFECYCLE_TMP/main-lifecycle" --snow-metal-with-msl
UFR_LOG="$LIFECYCLE_TMP/background-display-link.log" "$LIFECYCLE_TMP/main-lifecycle" --background-display-link
UFR_LOG="$LIFECYCLE_TMP/legacy-desktop.log" "$LIFECYCLE_TMP/main-lifecycle" --legacy-desktop
UFR_LOG="$LIFECYCLE_TMP/desktop-focus.log" "$LIFECYCLE_TMP/main-lifecycle" --desktop-focus
UFR_LOG="$LIFECYCLE_TMP/desktop-key-methods.log" "$LIFECYCLE_TMP/main-lifecycle" --desktop-key-methods
UFR_LOG="$LIFECYCLE_TMP/desktop-hooks.log" "$LIFECYCLE_TMP/main-lifecycle" --desktop-hooks
UFR_LOG="$LIFECYCLE_TMP/desktop-readiness.log" "$LIFECYCLE_TMP/main-lifecycle" --desktop-readiness
UFR_LOG="$LIFECYCLE_TMP/desktop-admission.log" "$LIFECYCLE_TMP/main-lifecycle" --desktop-admission
"$LIFECYCLE_TMP/guard-lifecycle"
