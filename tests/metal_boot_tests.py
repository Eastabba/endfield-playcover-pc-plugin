import json
from pathlib import Path
import plistlib
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BootConfigurationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="ufr-rt-boot-test-")
        self.folder = Path(self.temporary.name)
        self.app = self.folder / "Endfield.app"
        self.boot = self.app / "Data/boot.config"
        self.config = self.folder / "ufr-config.json"
        self.backups = self.folder / "backups"
        self.boot.parent.mkdir(parents=True)
        self.original_boot = b"wait-for-native-debugger=0\r\nremoteBoot=https://example.invalid/config package-region=1\r\nmetal-allow-ray-tracing=0\r\nmetal-allow-ray-tracing=0\r\n"
        self.original_config = b'{"UFR_FPS": 90, "CUSTOM": "keep"}\n'
        self.boot.write_bytes(self.original_boot)
        self.boot.chmod(0o640)
        self.config.write_bytes(self.original_config)
        self.config.chmod(0o600)
        (self.app / "Info.plist").write_bytes(plistlib.dumps({"CFBundleIdentifier": "com.gryphline.endfield.ios", "CFBundleExecutable": "Endfield"}))
        self.unity = self.app / "Frameworks/UnityFramework.framework/UnityFramework"
        self.unity.parent.mkdir(parents=True)
        self.unity.write_bytes(b"fixture\0metal-allow-ray-tracing\0")
        plugin = self.app / "Frameworks/UserPlugins/libUnityFPSResolutionUnlocker.dylib"
        plugin.parent.mkdir(parents=True)
        shutil.copy2(ROOT / "libUnityFPSResolutionUnlocker.dylib", plugin)

    def tearDown(self):
        self.temporary.cleanup()

    def run_setup(self, action, success=True, extra=()):
        result = subprocess.run([sys.executable, str(ROOT / "tools/metal_rt_boot.py"), action,
                                 "--app", str(self.app), "--config", str(self.config),
                                 "--backup-dir", str(self.backups), *extra], capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        return result

    def test_enable_repeat_and_exact_restore(self):
        self.run_setup("enable")
        enabled = self.boot.read_bytes()
        self.assertEqual(enabled.count(b"metal-allow-ray-tracing="), 1)
        self.assertIn(b"remoteBoot=https://example.invalid/config package-region=1\r\n", enabled)
        settings = json.loads(self.config.read_bytes())
        self.assertEqual((settings["UFR_RT_MSL"], settings["UFR_RT_NATIVE_CAP"], settings["UFR_FPS"], settings["CUSTOM"]), (1, 0, 90, "keep"))
        self.assertEqual((settings["UFR_MTL"], settings["UFR_CAPTURE"], settings["UFR_RT_TRACE"]), (0, 0, 0))
        state = next(self.backups.glob("metal-rt-state-*.json"))
        before = state.read_bytes()
        self.run_setup("enable")
        self.assertEqual(state.read_bytes(), before)
        self.run_setup("restore")
        self.assertEqual(self.boot.read_bytes(), self.original_boot)
        self.assertEqual(self.config.read_bytes(), self.original_config)
        self.assertEqual(stat.S_IMODE(self.boot.stat().st_mode), 0o640)
        self.assertEqual(stat.S_IMODE(self.config.stat().st_mode), 0o600)

    def test_modified_file_is_preserved_before_any_restore(self):
        self.run_setup("enable")
        enabled_boot = self.boot.read_bytes()
        self.config.write_bytes(b'{"user_edit": true}\n')
        self.run_setup("restore", success=False)
        self.assertEqual(self.boot.read_bytes(), enabled_boot)
        self.assertEqual(self.config.read_bytes(), b'{"user_edit": true}\n')

    def test_unsupported_client_has_no_changes(self):
        self.unity.write_bytes(b"fixture without RT option")
        self.run_setup("enable", success=False)
        self.assertEqual(self.boot.read_bytes(), self.original_boot)
        self.assertEqual(self.config.read_bytes(), self.original_config)
        self.assertFalse(self.backups.exists())

    def test_absent_config_is_removed_on_restore(self):
        self.config.unlink()
        self.run_setup("enable")
        self.run_setup("restore")
        self.assertFalse(self.config.exists())
        self.assertEqual(self.boot.read_bytes(), self.original_boot)

    def test_profile_switch_keeps_original_restore_backup(self):
        self.run_setup("enable")
        state_path = next(self.backups.glob("metal-rt-state-*.json"))
        original_backup = json.loads(state_path.read_bytes())["backup"]
        self.run_setup("enable", extra=("--profile", "diagnostic", "--fps", "120"))
        settings = json.loads(self.config.read_bytes())
        self.assertEqual((settings["UFR_MTL"], settings["UFR_CAPTURE"], settings["UFR_FPS"]), (1, 1, 120))
        self.assertEqual(json.loads(state_path.read_bytes())["backup"], original_backup)
        self.run_setup("enable", extra=("--profile", "performance"))
        self.assertEqual(json.loads(self.config.read_bytes())["UFR_FPS"], 120)
        self.run_setup("restore")
        self.assertEqual(self.boot.read_bytes(), self.original_boot)
        self.assertEqual(self.config.read_bytes(), self.original_config)

    def test_build_identity_refresh_keeps_original_backup(self):
        self.run_setup("enable")
        state_path = next(self.backups.glob("metal-rt-state-*.json"))
        state = json.loads(state_path.read_bytes())
        original_backup = state["backup"]
        state["dylibSHA256"] = "0" * 64
        state_path.write_text(json.dumps(state))
        self.run_setup("enable")
        state = json.loads(state_path.read_bytes())
        self.assertEqual(state["backup"], original_backup)
        self.assertEqual(state["dylibSHA256"], json.loads((ROOT / "build-manifest.json").read_text())["dylibSHA256"])
        self.run_setup("restore")
        self.assertEqual(self.config.read_bytes(), self.original_config)


if __name__ == "__main__":
    unittest.main()
