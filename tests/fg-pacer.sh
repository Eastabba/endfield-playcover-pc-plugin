#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
TEST_TMP=$(mktemp -d /tmp/ufr-fg-pacer.XXXXXX)
trap 'rm -rf "$TEST_TMP"' EXIT
compile_and_run() {
  local include_dir="$1" binary="$2"
  xcrun clang++ -std=c++17 -Wall -Wextra -Werror -I"$include_dir" -Itools tests/fg_pacer_tests.mm -o "$binary"
  "$binary"
}
compile_and_run tools "$TEST_TMP/fg-pacer"
mutate_expect_fail() {
  local name="$1" old="$2" new="$3"
  mkdir -p "$TEST_TMP/$name"
  cp tools/UFRFramePacer.hpp "$TEST_TMP/$name/UFRFramePacer.hpp"
  sed "s/$old/$new/" "$TEST_TMP/$name/UFRFramePacer.hpp" > "$TEST_TMP/$name/changed.hpp"
  mv "$TEST_TMP/$name/changed.hpp" "$TEST_TMP/$name/UFRFramePacer.hpp"
  xcrun clang++ -std=c++17 -Wall -Wextra -Werror -I"$TEST_TMP/$name" -Itools \
    tests/fg_pacer_tests.mm -o "$TEST_TMP/$name/test"
  if "$TEST_TMP/$name/test" >"$TEST_TMP/$name.log" 2>&1; then
    echo "mutation unexpectedly passed: $name" >&2; return 1
  fi
  echo "PASS mutation negative: $name"
}
mutate_expect_fail fi-gate 'front\.candidate \&\& !front\.generatedDone' 'front.candidate \&\& front.generatedDone'
mutate_expect_fail fi-ready-window 'kCandidateReadyWindowPeriods = 2\.0' 'kCandidateReadyWindowPeriods = 1.0'
mutate_expect_fail queue-boundary 'queue_\.size() >= kMaximumEntries' 'queue_.size() > kMaximumEntries'
mutate_expect_fail empty-count '\+\+repeatOrMissedVsyncs_' 'repeatOrMissedVsyncs_ += 0'
