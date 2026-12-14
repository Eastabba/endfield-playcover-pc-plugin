#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."

pair_report=${UFR_SNOW_PAIR_REPORT:-/tmp/ufr-snow-prelight-full-20261203/report.json}
original_dir=${UFR_SNOW_ORIGINAL_DIR:-/tmp/ufr-snow-delivery-20261203/original}

for required in "$pair_report" UFRCharacterSnowShaders.bin; do
  if [ ! -f "$required" ]; then
    echo "missing character snow shadow input: $required" >&2
    exit 1
  fi
done
if [ ! -d "$original_dir" ]; then
  echo "missing original metallib directory: $original_dir" >&2
  exit 1
fi

read -r vertex_hash fragment_hash < <(python3 - "$pair_report" <<'PY'
import json
import sys

pairs = json.load(open(sys.argv[1], encoding="utf-8"))["pairs"]
compiled = [pair for pair in pairs if pair.get("status") == "compiled"]
if len(pairs) != 745 or len(compiled) != 745:
    raise SystemExit(
        f"expected 745 compiled pairs, got {len(compiled)}/{len(pairs)}"
    )
print(compiled[0]["vertex"], compiled[0]["fragment"])
PY
)

tmp=$(mktemp -d /tmp/ufr-character-snow-shadow.XXXXXX)
trap 'rm -rf "$tmp"' EXIT

xcrun clang++ -std=c++17 -fobjc-arc -fblocks -Wall -Wextra -Werror \
  -Wno-unused-function -I. \
  -framework Foundation -framework Metal \
  tests/character_snow_shadow_tests.mm UFRCharacterSnowShaders.S \
  -o "$tmp/character-snow-shadow"

"$tmp/character-snow-shadow" "$vertex_hash" "$fragment_hash" "$original_dir"
