#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
python3 - <<'PY'
import json
config = json.load(open("configs/max-quality.json"))
assert config["UFR_SCENE_LOD"] == "pc-high"
assert config["UFR_DISTANCE_FORCE_LOD0"] == 0
assert config["UFR_LEGACY_AGGRESSIVE_LOD"] == 0
assert config["UFR_HG_SCENE_STREAM_FIX"] == 0
print("PASS: max-quality selects safe PC-high SceneLOD and disables legacy aggressive LOD")
PY
TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-scene-lod.XXXXXX")
trap 'python3 - "$TMP" <<'PY'
import os, shutil, sys, tempfile
path = os.path.realpath(sys.argv[1])
if os.path.dirname(path) != os.path.realpath(tempfile.gettempdir()) or not os.path.basename(path).startswith("ufr-scene-lod."):
    raise SystemExit("refusing unexpected temporary path")
shutil.rmtree(path)
PY' EXIT
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -O2 \
  -Wall -Wextra -Werror -Wno-unused-function tests/scene_lod_tests.mm -o "$TMP/scene-lod"
"$TMP/scene-lod"
