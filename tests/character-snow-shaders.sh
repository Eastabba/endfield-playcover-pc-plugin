#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."

default_asset_dir=/tmp/ufr-snow-prelight-full-20261203
pair_report=${UFR_SNOW_PAIR_REPORT:-}
pair_report=${pair_report:-"$default_asset_dir/report.json"}
package_report=${UFR_SNOW_PACKAGE_REPORT:-"$default_asset_dir/package.json"}
original_dir=${UFR_SNOW_ORIGINAL_DIR:-/tmp/ufr-snow-delivery-20261203/original}

for required in "$pair_report" "$package_report" UFRCharacterSnowShaders.bin UFRPCCharacterSnowTex.bin; do
  if [ ! -f "$required" ]; then
    echo "missing character snow shader input: $required" >&2
    exit 1
  fi
done
if [ ! -d "$original_dir" ]; then
  echo "missing original metallib directory: $original_dir" >&2
  exit 1
fi

tmp=$(mktemp -d /tmp/ufr-character-snow-shaders.XXXXXX)
cleanup() {
  rc=$?
  trap - EXIT
  if [ "$rc" -ne 0 ]; then
    echo "character snow shader test failed with exit=$rc; diagnostic log tails follow" >&2
    for log in "$tmp/metal.log" "$tmp/pixel.log"; do
      if [ -s "$log" ]; then
        echo "===== tail -n 240 $log =====" >&2
        tail -n 240 "$log" >&2
        echo "===== end $log tail =====" >&2
      fi
    done
    echo "full diagnostic logs kept under: $tmp" >&2
  else
    rm -rf "$tmp"
  fi
}
trap cleanup EXIT

xcrun clang++ -std=c++17 -fobjc-arc -fblocks \
  -framework Foundation -framework Metal \
  tools/character-snow-metal-validate.mm -o "$tmp/metal-validate"
xcrun clang++ -std=c++17 -fobjc-arc -fblocks \
  -framework Foundation -framework Metal \
  tools/character-snow-pixel-validate.mm -o "$tmp/pixel-validate"

python3 tools/validate_character_snow_package.py \
  --package UFRCharacterSnowShaders.bin \
  --package-report "$package_report" \
  --pair-report "$pair_report" \
  --original-dir "$original_dir" \
  --work-dir "$tmp/package" \
  --report-out "$tmp/package-validation.json"

if ! "$tmp/metal-validate" "$tmp/package/variants.tsv" > "$tmp/metal.log" 2>&1; then
  echo "Metal validator exited nonzero before count validation" >&2
  exit 1
fi
loads=$(grep -c '^LOAD ' "$tmp/metal.log" || true)
passes=$(grep -c '^PASS ' "$tmp/metal.log" || true)
if [ "$loads" -ne 857 ] || [ "$passes" -ne 1490 ] ||
   ! grep -q '^SUMMARY rows=745 passed=745 failed=0 parse_failures=0 row_errors=0 warnings=0 exit=0$' "$tmp/metal.log"; then
  echo "Metal shader validation counts failed: loads=$loads passes=$passes" >&2
  exit 1
fi

read -r vertex_hash fragment_hash < <(python3 - "$pair_report" <<'PY'
import json
import sys

pair = json.load(open(sys.argv[1], encoding="utf-8"))["pairs"][0]
print(pair["vertex"], pair["fragment"])
PY
)

if ! "$tmp/pixel-validate" \
  "$original_dir/$vertex_hash.metallib" \
  "$original_dir/$fragment_hash.metallib" \
  "$tmp/package/patched/vertex-$vertex_hash.metallib" \
  "$tmp/package/patched/fragment-$fragment_hash.metallib" \
  UFRPCCharacterSnowTex.bin > "$tmp/pixel.log" 2>&1; then
  echo "character snow pixel validator exited nonzero" >&2
  exit 1
fi
if ! grep -q '^PASS character snow pixels:' "$tmp/pixel.log"; then
  echo "character snow pixel regression failed" >&2
  exit 1
fi

pixel_line=$(grep '^PIXEL ' "$tmp/pixel.log" | tail -1)
echo "PASS character snow shaders: loads=$loads passes=$passes $pixel_line"
