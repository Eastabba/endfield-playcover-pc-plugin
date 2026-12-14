from contextlib import redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import launcher_backend as backend


class LauncherBackendTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="ufr-launcher-backend-")
        self.addCleanup(temporary.cleanup)
        self.home = Path(temporary.name)
        self.app = backend.app_path(self.home)
        self.plugins = self.app / "Frameworks/UserPlugins"
        self.plugins.mkdir(parents=True)
        (self.app / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundleIdentifier": "com.gryphline.endfield.ios",
            "CFBundleShortVersionString": "1.6.3",
            "CFBundleExecutable": "Endfield",
        }))
        (self.app / "Endfield").touch()

        validate = patch.object(
            backend,
            "validate_client",
            return_value=(
                "com.gryphline.endfield.ios",
                "1.6.3",
                "40B9C954-0207-3FD5-9E81-E387D087D480",
            ),
        )
        self.validate_client = validate.start()
        self.addCleanup(validate.stop)
        running = patch.object(backend, "running_game_processes", return_value=[])
        self.running_game_processes = running.start()
        self.addCleanup(running.stop)
        started = patch.object(backend, "process_start_epoch", return_value=1000.0)
        self.process_start_epoch = started.start()
        self.addCleanup(started.stop)

    @staticmethod
    def digest(data):
        return hashlib.sha256(data).hexdigest()

    def write_json(self, path, value):
        path.parent.mkdir(parents=True, exist_ok=True)
        data = (json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        path.write_bytes(data)
        return data

    def status(self, now=2000.0):
        return backend.status(self.home, now=now)

    def test_missing_client_returns_full_contract_with_safe_defaults(self):
        shutil.rmtree(self.app)

        result = self.status()

        self.assertEqual(
            set(result),
            {"client", "plugin", "game", "configuration", "fxPreference",
             "fgPreference", "runtime"},
        )
        self.assertEqual(result["client"]["state"], "missing")
        self.assertIsNone(result["client"]["version"])
        self.assertEqual(result["plugin"], {
            "present": False,
            "legacyInputInstalled": False,
        })
        self.assertEqual(result["game"], {"state": "stopped", "pid": None})
        self.assertEqual(result["configuration"]["state"], "missing")
        self.assertEqual(result["configuration"]["values"], {
            "foregroundFPS": 120,
            "backgroundFPS": 0,
            "producerFPS": 60,
            "frameGeneration": 0,
        })
        self.assertEqual(result["fxPreference"]["state"], "missing")
        self.assertEqual(result["fgPreference"]["state"], "missing")
        self.assertIsNone(result["runtime"]["frame"])
        self.assertIsNone(result["runtime"]["settings"])

    def test_supported_status_uses_shared_plugin_preflight(self):
        backend.plugin_target(self.app, "libUnityFPSResolutionUnlocker.dylib").write_bytes(b"plugin")
        (self.plugins / "libUnityDesktopMode.dylib").write_bytes(b"legacy")

        result = self.status()

        self.assertEqual(result["client"], {
            "state": "supported",
            "version": "1.6.3",
            "detail": "Endfield 1.6.3 international client",
        })
        self.assertEqual(result["plugin"], {
            "present": True,
            "legacyInputInstalled": True,
        })
        self.validate_client.assert_called_with(self.app, timeout=5)

    def test_save_merges_subset_and_preserves_unknown_keys(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {
            "UFR_FPS": 120,
            "UFR_BACKGROUND_FPS": 30,
            "UFR_FG_PRODUCER_FPS": 60,
            "UFR_FG": 0,
            "UNKNOWN_LAYER": {"keep": True},
        })
        revision = self.digest(original)

        result = backend.save_config(self.home, {
            "revision": revision,
            "foregroundFPS": 90,
            "frameGeneration": 2,
        })

        saved = json.loads(config.read_text())
        self.assertEqual(saved["UFR_FPS"], 90)
        self.assertEqual(saved["UFR_BACKGROUND_FPS"], 30)
        self.assertEqual(saved["UFR_FG_PRODUCER_FPS"], 60)
        self.assertEqual(saved["UFR_FG"], 2)
        self.assertEqual(saved["UNKNOWN_LAYER"], {"keep": True})
        self.assertEqual(result["configuration"]["values"], {
            "foregroundFPS": 90,
            "backgroundFPS": 30,
            "producerFPS": 60,
            "frameGeneration": 2,
        })
        self.assertEqual(result["configuration"]["revision"], self.digest(config.read_bytes()))
        self.assertEqual(list(config.parent.glob(".ufr-launcher-*")), [])

    def test_save_can_create_missing_config_with_status_revision(self):
        revision = self.status()["configuration"]["revision"]

        result = backend.save_config(self.home, {
            "revision": revision,
            "backgroundFPS": 45,
        })

        self.assertTrue(backend.config_path(self.home).is_file())
        self.assertEqual(result["configuration"]["state"], "ready")
        self.assertEqual(result["configuration"]["values"]["backgroundFPS"], 45)
        self.assertEqual(result["configuration"]["values"]["foregroundFPS"], 120)

    def test_save_large_configuration_keeps_result_readable(self):
        path = backend.config_path(self.home)
        path.parent.mkdir(parents=True, exist_ok=True)
        original = {"UFR_FPS": 120, "unrelated": [[0] for _ in range(200)]}
        path.write_bytes(json.dumps(original, separators=(",", ":")).encode())
        with patch.object(backend, "MAX_JSON_BYTES", 2000):
            revision = self.status()["configuration"]["revision"]
            result = backend.save_config(self.home, {"revision": revision, "foregroundFPS": 119})
        self.assertEqual(result["configuration"]["state"], "ready")
        self.assertEqual(json.loads(path.read_bytes())["unrelated"], original["unrelated"])

    def test_save_rejects_stale_revision_without_changing_configuration(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 60, "UNKNOWN": 7})

        with self.assertRaisesRegex(backend.LauncherError, "revision"):
            backend.save_config(self.home, {
                "revision": "0" * 64,
                "foregroundFPS": 120,
            })

        self.assertEqual(config.read_bytes(), original)

    def test_save_rejects_any_shared_bundle_instance(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120, "UNKNOWN": 7})
        revision = self.digest(original)
        self.running_game_processes.return_value = self.external_processes(os.getpid())

        with self.assertRaisesRegex(backend.LauncherError, "running"):
            backend.save_config(self.home, {
                "revision": revision,
                "foregroundFPS": 90,
            })

        self.assertEqual(config.read_bytes(), original)

    def test_save_checks_running_instances_even_for_an_unchanged_subset(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120})
        revision = self.digest(original)
        self.running_game_processes.return_value = self.external_processes(os.getpid())

        with self.assertRaisesRegex(backend.LauncherError, "running"):
            backend.save_config(self.home, {
                "revision": revision,
                "foregroundFPS": 120,
            })

        self.assertEqual(config.read_bytes(), original)

    def test_save_rejects_configuration_changed_after_revision_check(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120})
        revision = self.digest(original)
        concurrent = b'{"UFR_FPS": 60, "CONCURRENT": true}\n'

        def change_configuration(home):
            config.write_bytes(concurrent)

        with patch.object(backend, "_require_stopped", side_effect=change_configuration):
            with self.assertRaisesRegex(backend.LauncherError, "changed"):
                backend.save_config(self.home, {
                    "revision": revision,
                    "foregroundFPS": 90,
                })

        self.assertEqual(config.read_bytes(), concurrent)

    def test_save_rechecks_running_state_before_rename(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120})
        revision = self.digest(original)

        with patch.object(
            backend,
            "_require_stopped",
            side_effect=[None, backend.LauncherError("running game appeared")],
        ):
            with self.assertRaisesRegex(backend.LauncherError, "running"):
                backend.save_config(self.home, {
                    "revision": revision,
                    "foregroundFPS": 90,
                })

        self.assertEqual(config.read_bytes(), original)

    def test_save_rechecks_configuration_after_final_process_gate(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120})
        revision = self.digest(original)
        concurrent = b'{"UFR_FPS": 45, "CONCURRENT": true}\n'
        checks = {"count": 0}

        def change_configuration(home):
            checks["count"] += 1
            if checks["count"] == 2:
                config.write_bytes(concurrent)

        with patch.object(
            backend,
            "_require_stopped",
            side_effect=change_configuration,
        ):
            with self.assertRaisesRegex(backend.LauncherError, "changed"):
                backend.save_config(self.home, {
                    "revision": revision,
                    "foregroundFPS": 90,
                })

        self.assertEqual(config.read_bytes(), concurrent)

    def test_save_rejects_symlinked_configuration(self):
        external = self.home / "external-config.json"
        external.write_text('{"UFR_FPS": 60}\n')
        config = backend.config_path(self.home)
        config.parent.mkdir(parents=True)
        config.symlink_to(external)

        revision = self.status()["configuration"]["revision"]
        with self.assertRaisesRegex(backend.LauncherError, "symlink"):
            backend.save_config(self.home, {
                "revision": revision,
                "foregroundFPS": 120,
            })

        self.assertEqual(json.loads(external.read_text()), {"UFR_FPS": 60})

    def test_invalid_known_configuration_values_are_reported_with_raw_revision(self):
        config = backend.config_path(self.home)
        raw = self.write_json(config, {
            "UFR_FPS": True,
            "UFR_BACKGROUND_FPS": 30,
            "UFR_FG_PRODUCER_FPS": 60,
            "UFR_FG": 0,
        })

        result = self.status()["configuration"]

        self.assertEqual(result["state"], "invalid")
        self.assertEqual(result["revision"], self.digest(raw))
        self.assertEqual(result["values"]["foregroundFPS"], 120)

    def test_runtime_requires_exact_current_process_and_source_hash(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        self.running_game_processes.return_value = self.expected_processes(777)
        common = {"pid": 777, "sourceSHA256": "a" * 64}
        self.write_json(frame_path, {
            **common,
            "foregroundTargetFrameRate": 120,
            "targetFrameRateRequested": 60,
            "targetFrameRateCurrent": 33,
            "unityFocus": 1,
            "backgroundFrameRateLimit": 0,
            "displayPresentation": [
                {
                    "presentedFrames": 100,
                    "recentIntervalCount": 20,
                    "recentWindowSeconds": 1.0,
                    "recentRateHz": 77.0,
                    "lifetimeRateHz": 999.0,
                },
                {
                    "presentedFrames": 1000,
                    "recentIntervalCount": 300,
                    "recentWindowSeconds": 5.0,
                    "recentRateHz": 59.5,
                    "lifetimeRateHz": 9999.0,
                },
            ],
        })
        self.write_json(settings_path, {
            **common,
            "requestedEnabled": True,
            "controllerActive": False,
            "frameGenerationEnabled": True,
            "frameGenerationControllerMode": 1,
            "page": "graphics",
        })
        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1999.0, 1999.0))

        result = self.status()

        self.assertEqual(result["game"], {"state": "running", "pid": 777})
        self.assertEqual(result["runtime"]["frame"], {
            "sourceSHA256": "a" * 64,
            "foregroundFPS": 120,
            "targetFPS": 33,
            "unityFocus": 1,
            "backgroundLimit": 0,
            "presentedHz": 59.5,
        })
        self.assertEqual(result["runtime"]["settings"], {
            "spatialRequested": True,
            "spatialActive": False,
            "frameGenerationRequested": True,
            "frameGenerationMode": 1,
            "page": "graphics",
        })

    def test_runtime_mismatched_hashes_clear_both_snapshots(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        self.running_game_processes.return_value = self.expected_processes(777)
        self.write_json(frame_path, {"pid": 777, "sourceSHA256": "a" * 64})
        self.write_json(settings_path, {"pid": 777, "sourceSHA256": "b" * 64})
        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1999.0, 1999.0))

        result = self.status()

        self.assertIsNone(result["runtime"]["frame"])
        self.assertIsNone(result["runtime"]["settings"])

    def test_legacy_frame_without_source_hash_clears_both_snapshots(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        self.running_game_processes.return_value = self.expected_processes(777)
        self.write_json(frame_path, {"pid": 777})
        self.write_json(settings_path, {
            "pid": 777,
            "sourceSHA256": "a" * 64,
            "requestedEnabled": False,
        })
        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1999.0, 1999.0))

        result = self.status()

        self.assertIsNone(result["runtime"]["frame"])
        self.assertIsNone(result["runtime"]["settings"])

    def test_runtime_file_before_process_start_or_stale_is_empty(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        self.running_game_processes.return_value = self.expected_processes(777)
        common = {"pid": 777, "sourceSHA256": "a" * 64}
        self.write_json(frame_path, common)
        self.write_json(settings_path, common)
        os.utime(frame_path, (999.0, 999.0))
        os.utime(settings_path, (1999.0, 1999.0))
        self.assertIsNone(self.status()["runtime"]["frame"])

        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1500.0, 1500.0))
        self.assertIsNone(self.status(now=2010.0)["runtime"]["frame"])

    def test_runtime_parent_symlink_clears_both_snapshots(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        external = self.home / "external-runtime"
        external.mkdir()
        common = {"pid": 777, "sourceSHA256": "a" * 64}
        for path in (external / frame_path.name, external / settings_path.name):
            self.write_json(path, common)
            os.utime(path, (1999.0, 1999.0))
        frame_path.parent.parent.mkdir(parents=True)
        frame_path.parent.symlink_to(external, target_is_directory=True)
        self.running_game_processes.return_value = self.expected_processes(777)

        result = self.status()

        self.assertIsNone(result["runtime"]["frame"])
        self.assertIsNone(result["runtime"]["settings"])

    def test_untrusted_largest_presentation_layer_has_no_hz(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        self.running_game_processes.return_value = self.expected_processes(777)
        common = {"pid": 777, "sourceSHA256": "a" * 64}
        self.write_json(frame_path, {
            **common,
            "displayPresentation": [
                {
                    "presentedFrames": 50,
                    "recentIntervalCount": 20,
                    "recentWindowSeconds": 1.0,
                    "recentRateHz": 70.0,
                },
                {
                    "presentedFrames": 500,
                    "recentIntervalCount": 0,
                    "recentWindowSeconds": 0.0,
                    "recentRateHz": 120.0,
                },
            ],
        })
        self.write_json(settings_path, common)
        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1999.0, 1999.0))

        result = self.status()

        self.assertIsNotNone(result["runtime"]["frame"])
        self.assertIsNone(result["runtime"]["frame"]["presentedHz"])

    def test_runtime_is_empty_for_external_bundle_process_and_ambiguous_multiple(self):
        frame_path, settings_path = backend.runtime_paths(self.home)
        common = {"pid": 777, "sourceSHA256": "a" * 64}
        self.write_json(frame_path, common)
        self.write_json(settings_path, common)
        os.utime(frame_path, (1999.0, 1999.0))
        os.utime(settings_path, (1999.0, 1999.0))
        self.running_game_processes.return_value = self.external_processes(777)

        external = self.status()

        self.assertEqual(external["game"], {"state": "running", "pid": 777})
        self.assertIsNone(external["runtime"]["frame"])
        self.assertIsNone(external["runtime"]["settings"])

        self.running_game_processes.return_value = (
            self.expected_processes(777) + self.external_processes(888)
        )
        ambiguous = self.status()
        self.assertEqual(ambiguous["game"], {"state": "ambiguous", "pid": None})
        self.assertIsNone(ambiguous["runtime"]["frame"])

    def test_game_state_unknown_when_process_scan_fails(self):
        self.running_game_processes.side_effect = OSError("ps unavailable")

        result = self.status()

        self.assertEqual(result["game"], {"state": "unknown", "pid": None})
        self.assertIsNone(result["runtime"]["frame"])

    def test_running_scan_validates_real_app_info_for_all_shared_paths(self):
        external_app = self.home / "Applications/Endfield.app"
        external_executable = external_app / "Contents/MacOS/Endfield"
        external_executable.parent.mkdir(parents=True)
        external_executable.touch()
        (external_app / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundleIdentifier": backend.BUNDLE_ID,
            "CFBundleExecutable": "Endfield",
        }))
        foreign_app = self.home / "Applications/Foreign.app"
        foreign_executable = foreign_app / "Contents/MacOS/Foreign"
        foreign_executable.parent.mkdir(parents=True)
        foreign_executable.touch()
        (foreign_app / "Info.plist").write_bytes(plistlib.dumps({
            "CFBundleIdentifier": "com.example.foreign",
            "CFBundleExecutable": "Foreign",
        }))
        expected_executable = self.app / "Endfield"
        completed = subprocess.CompletedProcess(
            ["ps"],
            0,
            stdout=(
                "111 {}\n"
                "222 {}\n"
                "333 {}\n"
                "444 /bin/zsh\n"
            ).format(external_executable, self.app / "Endfield", foreign_executable),
            stderr="",
        )

        with patch.object(backend.subprocess, "run", return_value=completed):
            processes = backend._scan_running_game_processes(self.home)

        self.assertEqual([item["pid"] for item in processes], [111, 222])
        self.assertEqual(
            [item["expected"] for item in processes],
            [False, True],
        )
        self.assertEqual(
            os.path.realpath(processes[1]["executable"]),
            os.path.realpath(expected_executable),
        )

    def test_preference_save_writes_only_one_file_and_uses_revision(self):
        status = self.status()
        fx_revision = status["fxPreference"]["revision"]
        fg_path = backend.preference_path(self.home, "fg")

        result = backend.save_preference(self.home, {
            "feature": "fx",
            "enabled": True,
            "revision": fx_revision,
        })

        fx_path = backend.preference_path(self.home, "fx")
        self.assertEqual(fx_path.read_text(),
                         '{"schema":"ufr-fx-preference-v1","enabled":true}\n')
        self.assertFalse(fg_path.exists())
        self.assertEqual(result["fxPreference"]["state"], "saved")
        self.assertTrue(result["fxPreference"]["enabled"])
        self.assertEqual(result["fgPreference"]["state"], "missing")
        self.assertIsNone(result["fgPreference"]["enabled"])

        with self.assertRaisesRegex(backend.LauncherError, "revision"):
            backend.save_preference(self.home, {
                "feature": "fx",
                "enabled": False,
                "revision": fx_revision,
            })
        self.assertTrue(json.loads(fx_path.read_text())["enabled"])

    def test_preference_rejects_symlink_and_invalid_schema(self):
        path = backend.preference_path(self.home, "fg")
        path.parent.mkdir(parents=True)
        external = self.home / "external-preference.json"
        external.write_text('{"schema":"ufr-fg-preference-v1","enabled":false}\n')
        path.symlink_to(external)

        self.assertEqual(self.status()["fgPreference"]["state"], "invalid")
        with self.assertRaisesRegex(backend.LauncherError, "symlink"):
            backend.save_preference(self.home, {
                "feature": "fg",
                "enabled": True,
                "revision": self.status()["fgPreference"]["revision"],
            })
        self.assertFalse(json.loads(external.read_text())["enabled"])

    def test_preference_save_requires_stopped_and_rechecks_before_rename(self):
        self.running_game_processes.return_value = self.external_processes(1234)
        revision = self.status()["fxPreference"]["revision"]
        with self.assertRaisesRegex(backend.LauncherError, "running"):
            backend.save_preference(self.home, {
                "feature": "fx",
                "enabled": True,
                "revision": revision,
            })
        self.assertFalse(backend.preference_path(self.home, "fx").exists())

    def test_preference_can_return_to_startup_mode(self):
        saved = self.status()["fgPreference"]
        backend.save_preference(self.home, {"feature": "fg", "enabled": False, "revision": saved["revision"]})
        current = self.status()["fgPreference"]
        result = backend.save_preference(self.home, {
            "feature": "fg", "enabled": None, "revision": current["revision"],
        })
        self.assertEqual(result["fgPreference"]["state"], "missing")
        self.assertFalse(backend.preference_path(self.home, "fg").exists())

        self.running_game_processes.return_value = []
        revision = self.status()["fxPreference"]["revision"]
        with patch.object(
            backend,
            "_require_stopped",
            side_effect=[None, backend.LauncherError("running game appeared")],
        ):
            with self.assertRaisesRegex(backend.LauncherError, "running"):
                backend.save_preference(self.home, {
                    "feature": "fx",
                    "enabled": True,
                    "revision": revision,
                })
        self.assertFalse(backend.preference_path(self.home, "fx").exists())

    def test_cli_status_and_save_emit_json_contract(self):
        config = backend.config_path(self.home)
        original = self.write_json(config, {"UFR_FPS": 120})
        revision = self.digest(original)

        output = io.StringIO()
        with redirect_stdout(output):
            backend.main(["--home", str(self.home), "status"])
        self.assertEqual(json.loads(output.getvalue())["client"]["state"], "supported")

        output = io.StringIO()
        with patch.object(sys, "stdin", io.StringIO(json.dumps({
            "revision": revision,
            "foregroundFPS": 60,
        }))), redirect_stdout(output):
            backend.main(["--home", str(self.home), "save"])
        result = json.loads(output.getvalue())
        self.assertEqual(result["configuration"]["values"]["foregroundFPS"], 60)

    def expected_processes(self, pid):
        return [{
            "pid": pid,
            "executable": str(self.app / "Endfield"),
            "expected": True,
        }]

    def external_processes(self, pid):
        return [{
            "pid": pid,
            "executable": "/Applications/Endfield.app/Contents/MacOS/Endfield",
            "expected": False,
        }]


if __name__ == "__main__":
    unittest.main()
