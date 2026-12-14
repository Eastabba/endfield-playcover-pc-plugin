"""CPU controls for pixel-evidence acceptance; these do not verify a GPU."""
import importlib.util
from pathlib import Path
import unittest

import numpy as np
from PIL import Image


SPEC = importlib.util.spec_from_file_location(
    "pixel_verification", Path(__file__).resolve().parents[1] / "tools/verify-cpp-spatial-pixels.py"
)
VERIFY = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VERIFY)


class PixelEvidenceControls(unittest.TestCase):
    def setUp(self):
        # Independently computed fixed integer-hash vectors, not a call to the
        # implementation being tested.
        self.before = np.array([
            [[82, 229, 252, 63], [24, 159, 162, 63]],
            [[45, 168, 255, 31], [179, 125, 194, 31]],
        ], dtype=np.uint8)

    def test_alpha_only_writes_cannot_verify_scene_rgb(self):
        output = self.before.copy()
        output[:, :, 3] = 255
        result = VERIFY.poison_check(self.before, output)
        rgb_gate = result.get("RGBPoisonOverwritten", result["wholePoisonOverwritten"])
        self.assertFalse(result["wholeGPUUploadExact"] and rgb_gate)

    def test_real_rgb_changes_accept_and_retained_rgb_rejects(self):
        output = np.full_like(self.before, 255)
        result = VERIFY.poison_check(self.before, output)
        self.assertTrue(result["wholeGPUUploadExact"])
        self.assertTrue(result.get("RGBPoisonOverwritten", result["wholePoisonOverwritten"]))
        output[1, 1, :3] = self.before[1, 1, :3]
        result = VERIFY.poison_check(self.before, output)
        self.assertFalse(result.get("RGBPoisonOverwritten", result["wholePoisonOverwritten"]))

    def test_bad_gpu_upload_rejects(self):
        self.before[0, 0, 0] ^= 1
        result = VERIFY.poison_check(self.before, np.full_like(self.before, 255))
        self.assertFalse(result["wholeGPUUploadExact"])

    def test_actual_consumer_matching_rejects_bilinear_negative_control(self):
        rng = np.random.default_rng(13014)
        source = rng.integers(0, 256, (24, 32, 4), dtype=np.uint8)
        source[:, :, 3] = 255
        output = np.asarray(Image.fromarray(source).resize((128, 96), Image.Resampling.NEAREST))
        matched = VERIFY.comparison(source, output, output)
        self.assertTrue(matched["supportsFXOutputConsumedInInspectedROI"])
        bilinear = np.asarray(Image.fromarray(source).resize((128, 96), Image.Resampling.BILINEAR))
        negative = VERIFY.comparison(source, output, bilinear)
        self.assertFalse(negative["supportsFXOutputConsumedInInspectedROI"])


if __name__ == "__main__":
    unittest.main()
