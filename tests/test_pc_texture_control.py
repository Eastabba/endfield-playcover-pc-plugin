import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/pc_texture_control.py"
spec = importlib.util.spec_from_file_location("pc_control", SCRIPT)
control = importlib.util.module_from_spec(spec)
spec.loader.exec_module(control)


class ControlSafetyTests(unittest.TestCase):
    def test_source_is_never_an_evidence_destination(self):
        with self.assertRaises(ValueError):
            control.evidence_path(ROOT / "UFRPCTextureObserve.hpp")

    def test_existing_non_status_json_is_never_overwritten(self):
        with tempfile.TemporaryDirectory(prefix="ufr-control-", dir="/tmp") as folder:
            path = Path(folder) / "evidence.json"
            path.write_text('{"important":"user data"}')
            with self.assertRaises(ValueError):
                control.evidence_path(path)
            self.assertEqual(path.read_text(), '{"important":"user data"}')

    def test_game_vfs_is_never_a_request_destination(self):
        forbidden = Path.home() / "Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app/Data/Raw/VFS"
        process = subprocess.run([sys.executable, str(SCRIPT), "observe", "--pid", str(os.getpid()),
                                  "--tmp", str(forbidden)], capture_output=True, text=True)
        self.assertNotEqual(process.returncode, 0)
        self.assertIn("Request channel must", process.stderr)

    def test_observe_scene_outside_selected_entries_is_rejected(self):
        with tempfile.TemporaryDirectory(prefix="ufr-control-", dir="/tmp") as folder:
            channel = Path(folder)
            status = {"schema": "ufr.pc-textures.status.v1", "pid": os.getpid(),
                      "selectedTextureName": "fixture_D", "entries": [{"name": "fixture_D", "phase": "original"}]}
            control.atomic_json(channel / "ufr-pc-textures.status.json", status)
            process = subprocess.run([sys.executable, str(SCRIPT), "observe-scene", "--pid", str(os.getpid()),
                                      "--name", "T_prop_scene_D", "--tmp", folder], capture_output=True, text=True)
            self.assertNotEqual(process.returncode, 0)
            self.assertIn("exact selected entry name", process.stderr)
            self.assertFalse((channel / "ufr-pc-textures.request.json").exists())

    def test_observe_scene_never_uses_the_game_vfs(self):
        forbidden = Path.home() / "Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app/Data/Raw/VFS"
        process = subprocess.run([sys.executable, str(SCRIPT), "observe-scene", "--pid", str(os.getpid()),
                                  "--tmp", str(forbidden)], capture_output=True, text=True)
        self.assertNotEqual(process.returncode, 0)
        self.assertIn("Request channel must", process.stderr)

    def test_reused_token_is_rejected_before_writing(self):
        with tempfile.TemporaryDirectory(prefix="ufr-control-", dir="/tmp") as folder:
            channel = Path(folder)
            status = {"schema": "ufr.pc-textures.status.v1", "pid": os.getpid(),
                      "selectedTextureName": "fixture_D", "entries": [{"name": "fixture_D", "phase": "original"}],
                      "lastControlRequest": {"token": "already-used"}}
            control.atomic_json(channel / "ufr-pc-textures.status.json", status)
            process = subprocess.run([sys.executable, str(SCRIPT), "observe", "--pid", str(os.getpid()),
                                      "--tmp", folder, "--token", "already-used"], capture_output=True, text=True)
            self.assertNotEqual(process.returncode, 0)
            self.assertIn("already used", process.stderr)
            self.assertFalse((channel / "ufr-pc-textures.request.json").exists())

    def test_real_cli_observe_and_stop_correlate_exact_ack(self):
        with tempfile.TemporaryDirectory(prefix="ufr-control-", dir="/tmp") as folder:
            channel = Path(folder)
            status = {"schema": "ufr.pc-textures.status.v1", "pid": os.getpid(),
                      "selectedTextureName": "fixture_D", "entries": [{"name": "fixture_D", "phase": "original"}]}
            status_path = channel / "ufr-pc-textures.status.json"
            control.atomic_json(status_path, status)
            for action in ["observe", "observe-scene", "observe-stop"]:
                request_path = channel / "ufr-pc-textures.request.json"
                def acknowledge():
                    deadline = time.monotonic() + 5
                    while time.monotonic() < deadline:
                        if request_path.exists():
                            request = json.loads(request_path.read_text())
                            request["timeUnixSeconds"] = time.time()
                            status["lastControlRequest"] = request
                            status["originalObservation"] = {
                                "active": action != "observe-stop",
                                "kind": "scene-prop-diffuse" if action == "observe-scene" else "pc-diffuse"}
                            request_path.unlink()
                            control.atomic_json(status_path, status)
                            return
                        time.sleep(.01)
                worker = threading.Thread(target=acknowledge)
                worker.start()
                process = subprocess.run([sys.executable, str(SCRIPT), action, "--pid", str(os.getpid()),
                    "--tmp", folder, "--token", "fixture-" + action, "--evidence", str(channel / (action + ".json"))],
                    capture_output=True, text=True, timeout=8)
                worker.join(6)
                self.assertFalse(worker.is_alive())
                self.assertEqual(process.returncode, 0, process.stderr)
                output = json.loads(process.stdout)
                self.assertEqual(output["lastRequest"]["token"], "fixture-" + action)
                self.assertEqual(output["originalObservation"]["active"], action != "observe-stop")
                if action == "observe-scene":
                    self.assertEqual(output["originalObservation"]["kind"], "scene-prop-diffuse")


if __name__ == "__main__":
    unittest.main()
