#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d /tmp/ufr-fg-controller.XXXXXX)
trap 'rm -rf "$TEST_TMP"' EXIT
compile_and_run() {
  local include_dir="$1" binary="$2"
  xcrun clang++ -std=c++17 -Wall -Wextra -Werror -framework Foundation -I"$include_dir" -Itools \
    tests/fg_controller_tests.mm -o "$binary"
  "$binary"
}
compile_and_run tools "$TEST_TMP/fg-controller"

# Deliberately broken controller variants must fail the same CPU tests:
# partial input admission, non-inclusive cooldown, Auto pre-enable sampling,
# zero-generation gating/reset/boundaries, and the disabled failure cap. All
# files stay in the temporary test directory; no game/container/VFS path is
# involved.
mutate_expect_fail() {
  local name="$1" old="$2" new="$3"
  mkdir -p "$TEST_TMP/$name"
  cp tools/UFRFrameGenController.hpp "$TEST_TMP/$name/UFRFrameGenController.hpp"
  sed "s/$old/$new/" "$TEST_TMP/$name/UFRFrameGenController.hpp" > "$TEST_TMP/$name/changed.hpp"
  mv "$TEST_TMP/$name/changed.hpp" "$TEST_TMP/$name/UFRFrameGenController.hpp"
  if compile_and_run "$TEST_TMP/$name" "$TEST_TMP/$name/test" >"$TEST_TMP/$name.log" 2>&1; then
    echo "mutation unexpectedly passed: $name" >&2
    return 1
  fi
  echo "PASS mutation negative: $name"
}
mutate_expect_fail partial-input 'input\.inputShapeMatches && input\.cameraMatches' 'input.inputShapeMatches || input.cameraMatches'
mutate_expect_fail cooldown-boundary 'now >= cooldownUntil_' 'now > cooldownUntil_'
mutate_expect_fail auto-high-boundary 'input\.nativeFPS >= kAutoNativeMaximumExclusiveFPS' 'input.nativeFPS > kAutoNativeMaximumExclusiveFPS'
mutate_expect_fail auto-sample-boundary 'now - autoNativeSampleSince_ >= kAutoNativeSampleSeconds' 'now - autoNativeSampleSince_ > kAutoNativeSampleSeconds'
mutate_expect_fail zero-generated-count-boundary 'zeroGeneratedCandidateSources_ >= kGeneratedFrameCandidateThreshold' 'zeroGeneratedCandidateSources_ > kGeneratedFrameCandidateThreshold'
mutate_expect_fail zero-generated-explicit-counter-enable 'input\.generationCountersValid ||' 'false ||'
mutate_expect_fail zero-generated-loading-gate 'input\.warmup || input\.rescan || input\.loading' 'input.warmup || input.rescan'
mutate_expect_fail zero-generated-counter-reset 'input\.candidateSourceCount < lastCandidateSourceCount_ ||' 'false ||'
mutate_expect_fail zero-generated-timeout-boundary 'now - generatedFrameWindowSince_ >= kGeneratedFrameTimeoutSeconds' 'now - generatedFrameWindowSince_ > kGeneratedFrameTimeoutSeconds'
mutate_expect_fail disable-cap 'failureCount_ > config_\.maximumFailures' 'failureCount_ >= config_.maximumFailures'
