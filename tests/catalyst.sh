#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
plugin="$PWD/libUnityFPSResolutionUnlocker.dylib"
if [[ ! -f "$plugin" || ! -f build-manifest.json ]]; then
  printf 'Catalyst tests require a signed plugin and its build manifest.\n' >&2
  exit 1
fi
expected_source=$(plutil -extract sourceSHA256 raw -o - build-manifest.json)
expected_binary=$(plutil -extract dylibSHA256 raw -o - build-manifest.json)
actual_source=$(bash build.sh --source-sha)
if [[ "$actual_source" != "$expected_source" ]]; then
  printf 'Catalyst tests found a stale build. Build the current source in the workspace or an isolated copy.\n' >&2
  exit 1
fi
actual_binary=$(shasum -a 256 "$plugin" | awk '{print $1}')
if [[ "$actual_binary" != "$expected_binary" ]]; then
  printf 'Catalyst plugin SHA-256 differs from the build manifest.\n' >&2
  exit 1
fi
codesign --verify --strict "$plugin"
export UFR_FIXTURE_SOURCE_SHA="$expected_source"
TEST_TMP=$(mktemp -d "${TMPDIR:-/tmp}/ufr-catalyst.XXXXXX")
trap 'rm -rf "$TEST_TMP"' EXIT
export TMPDIR="$TEST_TMP/"
mkdir -p "$TEST_TMP/UnityFramework.framework"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -dynamiclib -framework Foundation tests/fake_unity.mm \
  -install_name @rpath/UnityFramework.framework/UnityFramework -o "$TEST_TMP/UnityFramework.framework/UnityFramework"
xcrun -sdk macosx clang++ -target arm64-apple-ios15.0-macabi -std=c++17 -fobjc-arc -O2 \
  -Wall -Wextra -Werror -framework Foundation tests/catalyst_host.mm \
  "$TEST_TMP/UnityFramework.framework/UnityFramework" -Wl,-rpath,"$TEST_TMP" -o "$TEST_TMP/catalyst-host"
for test_mode in observe force code-off native-cap; do
  task_observe=0
  task_code=1
  task_native=1
  if [ "$test_mode" = force ]; then task_native=0; fi
  if [ "$test_mode" = observe ]; then task_observe=1; fi
  if [ "$test_mode" = code-off ]; then task_code=0; fi
  UFR_TEXTURE=0 UFR_HID=0 UFR_OBSERVE_ONLY="$task_observe" UFR_RT_CODE="$task_code" UFR_RT_FORCE=1 UFR_RT_TRACE=1 UFR_RT_NATIVE_CAP="$task_native" \
    UFR_CONFIG="$PWD/configs/observe.json" \
    UFR_DEV=0 UFR_CAPTURE=0 UFR_DELAY=1.5 UFR_LOG="$TEST_TMP/$test_mode.log" \
    DYLD_INSERT_LIBRARIES="$plugin" \
    "$TEST_TMP/catalyst-host" "$test_mode"
  if [ "$task_code" = 1 ]; then
    rg -q 'native RayTracingQuality.Apply call=1' "$TEST_TMP/$test_mode.log"
    rg -q 'native RayTracingQuality.InitApply call=1' "$TEST_TMP/$test_mode.log"
    rg -q 'native HGGraphicsUtils.set_enableRayTracing call=2 requested=false' "$TEST_TMP/$test_mode.log"
    rg -q 'native HGGraphicsUtils.set_enableRayTracingRender call=2 requested=false' "$TEST_TMP/$test_mode.log"
    rg -q 'native HGRayTracingScene.PrepareTLAS call=1 cullView=19 result=90' "$TEST_TMP/$test_mode.log"
    rg -q 'native HGRayTracingScene.SetupGpuSceneUploadCs call=1 shader=0x34560' "$TEST_TMP/$test_mode.log"
  fi
  rg -q 'HGGraphicsUtils flags enableRayTracing=false enableRayTracingRender=false enableFactoryRayTracing=false' "$TEST_TMP/$test_mode.log"
  rg -q 'il2cpp main thread registered' "$TEST_TMP/$test_mode.log"
done
env -u UFR_OBSERVE_ONLY -u UFR_RT_FORCE UFR_TEXTURE=0 UFR_CONFIG="$PWD/configs/observe.json" \
  UFR_DEV=0 UFR_CAPTURE=0 UFR_DELAY=1.5 UFR_LOG="$TEST_TMP/json.log" \
  DYLD_INSERT_LIBRARIES="$plugin" "$TEST_TMP/catalyst-host" json-config
rg -q 'observeOnly=1 RT=1 force=0 trace=1' "$TEST_TMP/json.log"
for texture_mode in textures-observe textures-force textures-all textures-code-off textures-master-code-off textures-global-observe textures-stripped textures-mismatch textures-enum-failure; do
  texture_observe=0 texture_force=2 texture_code=1 texture_all=0
  texture_stripped= texture_mismatch= texture_exception= texture_master_code=1
  case "$texture_mode" in
    textures-observe) texture_force=1 ;;
    textures-all) texture_all=1 ;;
    textures-code-off) texture_code=0 ;;
    textures-master-code-off) texture_master_code=0 ;;
    textures-global-observe) texture_observe=1 ;;
    textures-stripped) texture_stripped=1 ;;
    textures-mismatch) texture_mismatch=1 ;;
    textures-enum-failure) texture_exception=1 ;;
  esac
  # An empty environment value is not a fixture switch; remove unused variables from the environment.
  env -u UFR_FAKE_TEXTURE_STRIPPED -u UFR_FAKE_TEXTURE_BAD_SIGNATURE -u UFR_FAKE_TEXTURE_ENUM_EXCEPTION \
    ${texture_stripped:+UFR_FAKE_TEXTURE_STRIPPED=1} ${texture_mismatch:+UFR_FAKE_TEXTURE_BAD_SIGNATURE=1} \
    ${texture_exception:+UFR_FAKE_TEXTURE_ENUM_EXCEPTION=1} UFR_RT_CODE="$texture_master_code" \
    UFR_TEXTURE="$texture_force" UFR_TEXTURE_CODE="$texture_code" UFR_TEXTURE_FORCE_ALL="$texture_all" \
    UFR_TEXTURE_BUDGET_MB=2048 UFR_OBSERVE_ONLY="$texture_observe" UFR_RT=0 UFR_MTL=0 UFR_HID=0 \
    UFR_CONFIG="$PWD/configs/observe.json" UFR_DEV=0 UFR_CAPTURE=0 UFR_DELAY=1.5 \
    UFR_LOG="$TEST_TMP/$texture_mode.log" DYLD_INSERT_LIBRARIES="$plugin" \
    "$TEST_TMP/catalyst-host" "$texture_mode"
  rg -q '\[TEX\] snapshot label=after' "$TEST_TMP/$texture_mode.log"
done
for pacing_mode in background-pacing unity-focus-pacing unity-clamped-pacing; do
  clamp_background=
  if [ "$pacing_mode" = unity-clamped-pacing ]; then clamp_background=1; fi
  env -u UFR_FAKE_BACKGROUND_FPS_CLAMP ${clamp_background:+UFR_FAKE_BACKGROUND_FPS_CLAMP=1} \
    UFR_FAKE_UNITY_FOCUS="$pacing_mode" UFR_BACKGROUND_FPS=15 UFR_FPS=120 UFR_VSYNC=2 UFR_OBSERVE_ONLY=0 \
    UFR_FG=0 UFR_TEXTURE=0 UFR_RT=0 UFR_MTL=0 UFR_HID=0 \
    UFR_CONFIG="$PWD/configs/observe.json" UFR_DEV=0 UFR_CAPTURE=0 UFR_DELAY=1.5 \
    UFR_LOG="$TEST_TMP/$pacing_mode.log" \
    DYLD_INSERT_LIBRARIES="$plugin" \
    "$TEST_TMP/catalyst-host" "$pacing_mode"
done
