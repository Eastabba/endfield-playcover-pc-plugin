#!/bin/bash
# Compile and, unless --build-only is specified, explicitly run the standalone probe.
# Runtime --fixture stationary (default) or translation selects the bounded fixture.
# The temporary executable is removed on success, compile failure, or interruption.
set -euo pipefail

probe_dir=$(cd -- "$(dirname -- "$0")" && pwd)
probe_tmp=$(mktemp -d "${TMPDIR:-/tmp}/ufr-frameinterp-probe.XXXXXX")
cleanup_probe() { rm -rf -- "$probe_tmp"; }
trap cleanup_probe EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

probe_build_only=0
if [[ "${1:-}" == "--build-only" ]]; then
    probe_build_only=1
    shift
fi
if [[ "$probe_build_only" == 1 && "$#" != 0 ]]; then
    printf '%s\n' '--build-only accepts no runtime arguments' >&2
    exit 2
fi
probe_sdk_version=$(xcrun --sdk macosx --show-sdk-version)
probe_source_sha=$(shasum -a 256 "$probe_dir/metalfx-frameinterp-probe.mm")
probe_source_sha=${probe_source_sha%% *}

xcrun --sdk macosx clang++ \
    -target arm64-apple-ios15.0-macabi \
    -std=c++17 -fobjc-arc -Wall -Wextra -Werror -O2 \
    "-DUFR_PROBE_SDK_VERSION=\"$probe_sdk_version\"" \
    "-DUFR_PROBE_SOURCE_SHA256=\"$probe_source_sha\"" \
    -framework Foundation -framework Metal -weak_framework MetalFX \
    "$probe_dir/metalfx-frameinterp-probe.mm" -o "$probe_tmp/metalfx-frameinterp-probe"

printf 'Strict arm64 Mac Catalyst build passed (SDK %s).\n' "$probe_sdk_version" >&2
if [[ "$probe_build_only" == 1 ]]; then
    printf '%s\n' 'Build only: no executable/GPU work launched; temporary binary will be removed.' >&2
    exit 0
fi
"$probe_tmp/metalfx-frameinterp-probe" "$@"
