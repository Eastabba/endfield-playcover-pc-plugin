#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
CSM_TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-csm-tests.XXXXXX")
trap 'rm -rf "$CSM_TEST_TMP"' EXIT
fixture=()
if [ -n "${UFR_CSM_172_IMAGE:-}" ]; then fixture+=("$UFR_CSM_172_IMAGE"); fi
for platform in native catalyst; do
  target=(-arch arm64 -mmacosx-version-min=26.0)
  if [ "$platform" = catalyst ]; then target=(-target arm64-apple-ios15.0-macabi); fi
  xcrun -sdk macosx clang++ "${target[@]}" -std=c++17 -O2 -Wall -Wextra -Werror \
    tests/csm_policy_tests.cpp -o "$CSM_TEST_TMP/$platform-policy"
  "$CSM_TEST_TMP/$platform-policy"
  xcrun -sdk macosx clang++ "${target[@]}" -std=c++17 -fobjc-arc -O2 \
    -Wall -Wextra -Werror -Wno-unused-function -framework Foundation -framework Metal \
    -framework CoreGraphics tests/lighting_tests.mm UFRDualSensePCMedia.S -o "$CSM_TEST_TMP/$platform-lighting"
  UFR_LOG="$CSM_TEST_TMP/$platform.log" "$CSM_TEST_TMP/$platform-lighting" ${fixture[@]+"${fixture[@]}"}
  echo "PASS: $platform CSM policy, real lighting invocation and failure recovery fixtures"
done
