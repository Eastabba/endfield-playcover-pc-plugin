#!/usr/bin/env python3
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("texture_mips", Path(__file__).resolve().parents[1] / "tools/texture_mips.py")
texture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(texture)


class TextureConfigTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.config = self.root / "tmp/ufr-config.json"
        self.backups = self.root / "backups"

    def write(self, data):
        self.config.parent.mkdir(parents=True, exist_ok=True)
        self.config.write_text(json.dumps(data))

    def test_merges_existing_rt_hid_and_fps(self):
        old = {"UFR_RT_MSL": 1, "UFR_HID": 1, "UFR_FPS": 120, "unrelated": "keep"}
        self.write(old)
        original = self.config.read_bytes()
        backup = texture.configure(self.config, {"UFR_TEXTURE": 2}, self.backups)
        self.assertEqual(texture.read_object(self.config), {**old, "UFR_TEXTURE": 2})
        self.assertEqual((backup / "ufr-config.json").read_bytes(), original)

    def test_idempotent_and_selective_disable(self):
        self.write({"UFR_TEXTURE": 2, "UFR_TEXTURE_FORCE_ALL": 1, "UFR_RT_MSL": 1})
        self.assertIsNone(texture.configure(self.config, {"UFR_TEXTURE": 2}, self.backups))
        texture.configure(self.config, {"UFR_TEXTURE": 0}, self.backups)
        self.assertEqual(texture.read_object(self.config),
                         {"UFR_TEXTURE": 0, "UFR_TEXTURE_FORCE_ALL": 1, "UFR_RT_MSL": 1})

    def test_invalid_config_not_overwritten(self):
        self.write([1, 2])
        original = self.config.read_bytes()
        with self.assertRaises(ValueError):
            texture.configure(self.config, {"UFR_TEXTURE": 2}, self.backups)
        self.assertEqual(self.config.read_bytes(), original)
        self.assertFalse(self.backups.exists())

    def test_atomic_write_preserves_permissions(self):
        self.write({"UFR_TEXTURE": 0})
        self.config.chmod(0o640)
        texture.configure(self.config, {"UFR_TEXTURE": 1}, self.backups)
        self.assertEqual(self.config.stat().st_mode & 0o777, 0o640)
        self.assertEqual(list(self.config.parent.glob(".ufr-textures-*")), [])

    def test_missing_config_and_backup(self):
        backup = texture.configure(self.config, {"UFR_TEXTURE": 1}, self.backups)
        self.assertEqual(texture.read_object(backup / "ufr-config.json"), {})
        self.assertEqual(texture.read_object(self.config), {"UFR_TEXTURE": 1})

    def test_atomic_failure_keeps_config(self):
        self.write({"UFR_TEXTURE": 0})
        original = self.config.read_bytes()
        with patch.object(os, "replace", side_effect=OSError("test failure")):
            with self.assertRaises(OSError):
                texture.atomic_write(self.config, b'{}')
        self.assertEqual(self.config.read_bytes(), original)
        self.assertEqual(list(self.config.parent.glob(".ufr-textures-*")), [])

    def test_stale_process_snapshot_is_rejected(self):
        self.write({"UFR_TEXTURE": 2})
        status = self.config.parent / "ufr-textures.status.json"
        status.write_text(json.dumps({"pid": 42, "mode": 2}))
        with patch.object(texture, "checked_plugin", return_value=({}, "test")), \
             patch.object(texture, "pids", return_value=[43]), \
             patch.object(texture.sys, "argv", ["texture-mips", "snapshot", "--config", str(self.config)]):
            with self.assertRaises(ValueError):
                texture.main()
        self.assertFalse((self.config.parent / "ufr-textures.request").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
