#!/usr/bin/env python3
"""Validate one real game CB's readback and preserve lossless pixel evidence.

Use the bundled NumPy/Pillow runtime. GPU metadata and actual pixels are separate
gates. Difference from a bilinear resize does not establish superiority to native.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path

import numpy as np
from PIL import Image


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load_json(path, limit):
    data = path.read_bytes()
    require(0 < len(data) <= limit, f"Invalid metadata length: {path}")
    return json.loads(data)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def poison_check(before, output):
    """Regenerate every GPU-uploaded pixel in bounded row chunks."""
    height, width = before.shape[:2]
    x = np.arange(width, dtype=np.uint32)[None, :]
    mismatches = retained = retained_rgb = 0
    expected_digest = hashlib.sha256()
    for first in range(0, height, 64):
        last = min(first + 64, height)
        y = np.arange(first, last, dtype=np.uint32)[:, None]
        h = x * np.uint32(0x1F123BB5) ^ y * np.uint32(0x5F356495) ^ np.uint32(0x9E3779B9)
        h ^= h >> 16
        h *= np.uint32(0x7FEB352D)
        h ^= h >> 15
        h *= np.uint32(0x846CA68B)
        h ^= h >> 16
        expected = np.empty((last - first, width, 4), dtype=np.uint8)
        expected[:, :, 0] = h & 255
        expected[:, :, 1] = (h >> 8) & 255
        expected[:, :, 2] = (h >> 16) & 255
        expected[:, :, 3] = np.where(h & 1, 31, 63)
        expected_digest.update(expected.tobytes())
        mismatches += int(np.count_nonzero(np.any(before[first:last] != expected, axis=2)))
        retained += int(np.count_nonzero(np.all(output[first:last] == expected, axis=2)))
        retained_rgb += int(np.count_nonzero(np.all(output[first:last, :, :3] == expected[:, :, :3], axis=2)))
    # A scene pixel can coincidentally match the independent 24-bit hash. Allow
    # up to 32 such pixels and never more than 1e-5 of the image. An Alpha-only
    # write must fail even though every four-channel poison pixel changed.
    rgb_limit = min(32, int(width * height * 1e-5))
    return {"pixels": width * height, "gpuBeforeMismatchPixels": mismatches,
            "outputRetainedWholePoisonPixels": retained,
            "outputRetainedRGBPoisonPixels": retained_rgb,
            "maximumCoincidentalRGBMatches": rgb_limit,
            "expectedRGBA_SHA256": expected_digest.hexdigest(),
            "wholeGPUUploadExact": mismatches == 0,
            "wholePoisonOverwritten": retained == 0,
            "RGBPoisonOverwritten": retained_rgb <= rgb_limit}


def comparison(source, output, drawable):
    height, width = output.shape[:2]
    bilinear = np.asarray(Image.fromarray(source).resize((width, height), Image.Resampling.BILINEAR))
    # This central rectangle avoids corner HUDs in the inspected outdoor scene.
    # Each report includes the coordinates; UI overlap remains a stated limit.
    x0, x1 = round(width * .22), round(width * .78)
    y0, y1 = round(height * .22), round(height * .72)
    selected = matched = whole_matched = 0
    final_sum = bilinear_sum = 0
    for first in range(0, height, 64):
        last = min(first + 64, height)
        result = output[first:last, :, :3].astype(np.int16)
        final_delta = np.abs(result - drawable[first:last, :, :3].astype(np.int16))
        resize_delta = np.abs(result - bilinear[first:last, :, :3].astype(np.int16))
        final_sum += int(final_delta.sum())
        bilinear_sum += int(resize_delta.sum())
        agreement = final_delta.max(axis=2) <= 1
        whole_matched += int(np.count_nonzero(agreement))
        a, b = max(first, y0), min(last, y1)
        if a < b:
            discriminate = resize_delta[a - first:b - first, x0:x1].max(axis=2) > 3
            selected += int(np.count_nonzero(discriminate))
            matched += int(np.count_nonzero(discriminate & agreement[a - first:b - first, x0:x1]))
    fraction = matched / selected if selected else None
    return {"wholeRGB_MAE_FX_vs_drawable": final_sum / (width * height * 3),
            "wholeRGB_MAE_FX_vs_PillowBilinear": bilinear_sum / (width * height * 3),
            "wholeRGB_PixelsWithinOneCodeValue": whole_matched,
            "wholeRGB_AgreementFraction": whole_matched / (width * height),
            "worldROI": [x0, y0, x1, y1], "roiPixelsDifferentFromBilinearByMoreThanThree": selected,
            "roiDiscriminatingPixelsAgreeingWithActualDrawable": matched,
            "roiDiscriminatingAgreementFraction": fraction,
            "supportsFXOutputConsumedInInspectedROI": selected >= 1000 and fraction >= .95,
            "limits": "Pillow resize is a numerical control, not the game scaler or native reference; UI can overlap ROI; no native quality superiority claim"}


def trace_check(trace, evidence):
    require(trace["tag"] == evidence["tag"] and trace["pid"] == evidence["processID"], "Trace tag/PID mismatch")
    require(trace["commandBuffer"] == evidence["commandBuffer"], "Different actual command buffers")
    require(not trace.get("failure"), f"Graft trace failure: {trace.get('failure')}")
    completed = trace["completion"]
    require(completed["status"] == 4 and completed["error"] is None, "Actual graft GPU completion failed")
    require(trace["encode"]["sameActualCommandBuffer"] and trace["encode"]["openEncoders"] == 0, "Unsafe FX boundary")
    require(trace["replacement"]["applied"] and trace["replacement"]["originalBindReturned"], "FX output never reached original bind")
    ordered = [trace["sourceEnd"]["sequence"], trace["beforeFinalFactory"]["sequence"],
               trace["encode"]["sequence"], trace["finalFactory"]["sequence"],
               trace["replacement"]["sequence"], trace["replacement"]["appliedSequence"],
               trace["finalEnd"]["sequence"], trace["commit"]["sequence"], completed["sequence"]]
    require(all(a < b for a, b in zip(ordered, ordered[1:])), "Actual source/encode/factory/bind/end/commit ordering failed")
    for role in ["source", "output", "drawable"]:
        require(trace[role]["object"] == evidence[role]["object"], f"Different actual {role} object")
    return {"actualSequenceOrder": ordered, "actualCommandBuffer": trace["commandBuffer"],
            "sameSourceOutputDrawableObjects": True, "genuineFactory": trace["descriptor"]["factory"],
            "colorProcessingMode": trace["descriptor"]["colorProcessingMode"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("--spatial-trace", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--remove-raw-after-verification", action="store_true")
    args = parser.parse_args()
    metadata_path = args.metadata.resolve(strict=True)
    evidence = load_json(metadata_path, 32 * 1024)
    trace = load_json(args.spatial_trace, 4 * 1024 * 1024)
    require(evidence["schema"] == "ufr-cpp-spatial-pixels-v1", "Unexpected readback schema")
    require(evidence["status"] == "completed" and evidence["completion"]["commandBufferStatus"] == 4 and
            evidence["completion"]["error"] is None, "Readback was not genuinely GPU-completed")
    require(evidence["poisonEncoded"] and evidence["readbackEncoded"], "Missing actual copy stages")
    tag, pid = evidence["tag"], evidence["processID"]
    require(re.fullmatch(r"[A-Za-z0-9_-]{1,40}", tag) and isinstance(pid, int) and pid > 0, "Invalid bounded capture identity")
    execution = trace_check(trace, evidence)
    files = evidence["rawFiles"]
    require(len(files) == 4 and {f["role"] for f in files} == {"poisonBefore", "source", "output", "drawable"}, "Wrong RAW roles")
    require(sum(f["bytes"] for f in files) <= 96 * 1024 * 1024, "RAW budget exceeded")
    destination = args.output_dir.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    pixels, artifacts, consumed = {}, [], []
    for record in files:
        role = record["role"]
        expected_size = (2016, 1260) if role == "source" else (3024, 1890)
        width, height, row = record["width"], record["height"], record["bytesPerRow"]
        require((width, height) == expected_size and row == (width * 4 + 255) // 256 * 256, "Invalid dimensions or row pitch")
        require(record["pixelFormat"] == (80 if role == "drawable" else 70), "Unexpected actual storage channel format")
        path = Path(record["path"]).resolve(strict=True)
        require(path.parent == metadata_path.parent and path.name == f"ufr-cpp-fx-pixels-{tag}-{pid}-{role}.raw", "RAW path escaped owned capture")
        require(not Path(record["path"]).is_symlink(), "RAW symlinks are forbidden")
        raw = path.read_bytes()
        require(len(raw) == record["bytes"] == height * row <= 32 * 1024 * 1024, "Short or excessive actual RAW payload")
        rows = np.frombuffer(raw, dtype=np.uint8).reshape(height, row)
        require(not np.any(rows[:, width * 4:]), "Unexpected nonzero row padding")
        image = rows[:, :width * 4].reshape(height, width, 4).copy()
        if role == "drawable":
            image = image[:, :, [2, 1, 0, 3]].copy()
        png_path = destination / f"{tag}-{pid}-{role}.png"
        Image.fromarray(image).save(png_path, compress_level=6)
        with Image.open(png_path) as decoded:
            require(np.array_equal(np.asarray(decoded.convert("RGBA")), image), "Lossless PNG round-trip differed")
        digest = sha(raw)
        artifacts.append({"role": role, "width": width, "height": height, "bytesPerRow": row,
                          "rawSHA256": digest, "normalizedRGBA_SHA256": sha(image.tobytes()),
                          "png": str(png_path), "pngSHA256": sha(png_path.read_bytes()), "losslessRoundTrip": True})
        pixels[role] = image
        consumed.append((path, digest))
    poison = poison_check(pixels["poisonBefore"], pixels["output"])
    consumer = comparison(pixels["source"], pixels["output"], pixels["drawable"])
    report = {"schema": "ufr.cpp-spatial-pixel-verification.v1", "tag": tag, "pid": pid,
              "execution": execution, "poison": poison, "consumer": consumer, "artifacts": artifacts,
              "GPUWrittenFXPixelsVerified": poison["wholeGPUUploadExact"] and poison["wholePoisonOverwritten"] and
                                            poison["RGBPoisonOverwritten"],
              "nativeQualityComparison": "UNVERIFIED: matched native reference not included",
              "armPower": evidence["armPower"], "completion": evidence["completion"], "removedRAW": []}
    # Retain the original bounded evidence before removing only verified payloads.
    (destination / metadata_path.name).write_bytes(metadata_path.read_bytes())
    (destination / args.spatial_trace.name).write_bytes(args.spatial_trace.read_bytes())
    if args.remove_raw_after_verification:
        for path, digest in consumed:
            require(sha(path.read_bytes()) == digest, "RAW changed after PNG verification")
            path.unlink()
            report["removedRAW"].append(str(path))
    report_path = destination / f"{tag}-{pid}-pixel-verification.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"report": str(report_path), "GPUWrittenFXPixelsVerified": report["GPUWrittenFXPixelsVerified"],
                      "finalROIPixelConsumptionSupported": consumer["supportsFXOutputConsumedInInspectedROI"],
                      "poison": poison, "consumer": consumer}, indent=2))


if __name__ == "__main__":
    main()
