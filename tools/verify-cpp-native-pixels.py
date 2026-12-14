#!/usr/bin/env python3
"""Preserve one actual native game CB's two GPU readbacks as lossless PNGs.

This validates capture identity and pixel integrity. It does not establish native
quality superiority, runtime stability, or 120 FPS. Use the bundled NumPy/Pillow
runtime; retain original pixels and remove only exact, twice-hashed owned RAWs.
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


def sha(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--remove-raw-after-verification", action="store_true")
    args = parser.parse_args()
    metadata_path = args.metadata.resolve(strict=True)
    metadata_bytes = metadata_path.read_bytes()
    require(0 < len(metadata_bytes) <= 64 * 1024, "Invalid native metadata length")
    evidence = json.loads(metadata_bytes)
    require(evidence["schema"] == "ufr-cpp-native-pixels-v1", "Unexpected native schema")
    completion = evidence["completion"]
    require(evidence["status"] == "completed" and completion["commandBufferStatus"] == 4 and
            completion["error"] is None and evidence["readbackEncoded"], "Missing successful real GPU readback")
    tag, pid = evidence["tag"], evidence["processID"]
    require(isinstance(tag, str) and re.fullmatch(r"[A-Za-z0-9_-]{1,40}", tag) and
            type(pid) is int and pid > 0, "Invalid capture identity")
    closure = evidence["closure"]
    for key in ["allEncodersClosed", "endReturned", "bindReturned", "firstDrawReturned", "producerEndReturned"]:
        require(closure[key] is True, f"Unclosed actual original-call boundary: {key}")
    require((closure["slot"], closure["vertices"], closure["primitiveType"], closure["vertexStart"],
             closure["instanceCount"], closure["baseInstance"]) == (0, 3, 3, 0, 1, 0), "Wrong actual first draw")
    sequence = [closure["producerEndSequence"], closure["sourceBindSequence"],
                closure["firstDrawSequence"], closure["endSequence"]]
    require(all(type(value) is int and value > 0 for value in sequence) and
            all(a < b for a, b in zip(sequence, sequence[1:])), "Source/bind/draw/end ordering failed")
    require(closure["source"]["object"] != closure["drawable"]["object"], "Aliased native resources")
    files = evidence["rawFiles"]
    require(len(files) == 2 and {record["role"] for record in files} == {"source", "drawable"}, "Wrong native RAW roles")
    require(sum(record["bytes"] for record in files) == 46448640, "Wrong bounded native readback footprint")
    destination = args.output_dir.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    artifacts, consumed = [], []
    for record in files:
        role = record["role"]
        width, height, row = record["width"], record["height"], record["bytesPerRow"]
        require((width, height, row, record["bytes"]) == (3024, 1890, 12288, 23224320), "Wrong actual native dimensions")
        require(record["pixelFormat"] == (70 if role == "source" else 80), "Wrong actual channel format")
        raw_path = Path(record["path"])
        require(not raw_path.is_symlink(), "RAW symlinks are forbidden")
        path = raw_path.resolve(strict=True)
        require(path.parent == metadata_path.parent and path.name == f"ufr-cpp-native-pixels-{tag}-{pid}-{role}.raw",
                "RAW path escaped the owned capture")
        raw = path.read_bytes()
        digest = sha(raw)
        require(len(raw) == record["bytes"] and digest == record["sha256"], "RAW size or saved SHA mismatch")
        rows = np.frombuffer(raw, dtype=np.uint8).reshape(height, row)
        require(not np.any(rows[:, width * 4:]), "Unexpected nonzero row padding")
        pixels = rows[:, :width * 4].reshape(height, width, 4).copy()
        if role == "drawable":
            pixels = pixels[:, :, [2, 1, 0, 3]].copy()
        png = destination / f"{tag}-{pid}-{role}.png"
        Image.fromarray(pixels).save(png, compress_level=6)
        with Image.open(png) as decoded:
            require(np.array_equal(np.asarray(decoded.convert("RGBA")), pixels), "Lossless native PNG round trip differed")
        artifacts.append({"role": role, "width": width, "height": height, "bytesPerRow": row,
                          "rawSHA256": digest, "normalizedRGBA_SHA256": sha(pixels.tobytes()),
                          "png": str(png), "pngSHA256": sha(png.read_bytes()), "losslessRoundTrip": True})
        consumed.append((path, digest))
    (destination / metadata_path.name).write_bytes(metadata_bytes)
    report = {"schema": "ufr.cpp-native-pixel-integrity.v1", "pid": pid, "tag": tag,
              "commandBuffer": evidence["commandBuffer"], "actualSequenceOrder": sequence,
              "artifacts": artifacts, "completion": completion, "removedRAW": [],
              "limits": "GPU-completed readback and pixel integrity only; no matched FX/native or performance acceptance"}
    if args.remove_raw_after_verification:
        for path, digest in consumed:
            require(sha(path.read_bytes()) == digest, "RAW changed after lossless PNG verification")
            path.unlink()
            report["removedRAW"].append(str(path))
    report_path = destination / f"{tag}-{pid}-native-pixel-integrity.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"report": str(report_path), "artifacts": artifacts, "removedRAW": report["removedRAW"]}, indent=2))


if __name__ == "__main__":
    main()
