#!/usr/bin/env python3
"""Preserve GPU-completed lossless texture A/B frames without asserting a quality gain."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re

import numpy as np
from PIL import Image


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--remove-raw-after-verification", action="store_true")
    args = parser.parse_args()
    output = args.output_dir.resolve()
    project, temporary = Path(__file__).resolve().parents[1], Path("/tmp").resolve()
    temporary_parts = output.relative_to(temporary).parts if output.is_relative_to(temporary) else ()
    require(output.is_relative_to(project) or (temporary_parts and temporary_parts[0].startswith("ufr-")),
            "Evidence must stay in this project or /tmp/ufr-*; game resources are read-only")
    metadata = args.metadata.resolve(strict=True)
    document = metadata.read_bytes()
    require(0 < len(document) < 32768, "Metadata size bound")
    data = json.loads(document)
    require(data["schema"] == "ufr-cpp-spatial-pixels-v1" and data["status"] == "completed", "Completed capture required")
    require(data["completion"]["commandBufferStatus"] == 4 and data["completion"]["error"] is None, "Actual GPU completion required")
    require(data["poisonEncoded"] and data["readbackEncoded"], "Both GPU stages required")
    tag, pid = data["tag"], data["processID"]
    require(isinstance(pid, int) and pid > 0 and re.fullmatch(r"[A-Za-z0-9_-]{1,40}", tag), "Bounded identity")
    require(metadata.name == f"ufr-cpp-fx-pixels-{tag}-{pid}-metadata.json", "Metadata identity mismatch")
    files = data["rawFiles"]
    require(len(files) == 4 and {f["role"] for f in files} == {"source", "output", "drawable", "poisonBefore"}, "Exactly four roles required")
    require(sum(f["bytes"] for f in files) <= 96 * 1024 * 1024, "Capture byte bound")
    spec = importlib.util.spec_from_file_location("spatial_pixel_checks", Path(__file__).with_name("verify-cpp-spatial-pixels.py"))
    checks = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(checks)
    require(not output.exists() or not any(output.iterdir()), "Refuse to overwrite prior frame evidence")
    output.mkdir(parents=True, exist_ok=True)
    (output / metadata.name).write_bytes(document)
    pixels, artifacts = {}, []
    for record in files:
        role, width, height, pitch = (record[k] for k in ("role", "width", "height", "bytesPerRow"))
        require((width, height) == ((2016, 1260) if role == "source" else (3024, 1890)), "Exact image dimensions")
        require(pitch == (width * 4 + 255) // 256 * 256 and record["bytes"] == pitch * height, "Exact row layout")
        raw = Path(record["path"]).resolve(strict=True)
        require(raw.parent == metadata.parent and raw.name == f"ufr-cpp-fx-pixels-{tag}-{pid}-{role}.raw", "RAW escaped capture identity")
        content = raw.read_bytes()
        require(len(content) == record["bytes"], "RAW file size differs")
        image = np.frombuffer(content, dtype=np.uint8).reshape(height, pitch)[:, :width * 4].reshape(height, width, 4).copy()
        require(record["pixelFormat"] == (80 if role == "drawable" else 70), "Actual RGBA/BGRA storage format")
        if role == "drawable":
            image = image[:, :, [2, 1, 0, 3]].copy()
        pixels[role] = image
        artifact = {"role": role, "rawPath": str(raw), "rawBytes": len(content), "rawSHA256": hashlib.sha256(content).hexdigest(),
                    "rgbaSHA256": hashlib.sha256(image.tobytes()).hexdigest()}
        if role != "poisonBefore":
            png = output / (role + ".png")
            Image.fromarray(image).save(png, compress_level=6)
            require(np.array_equal(np.array(Image.open(png).convert("RGBA")), image), "Lossless PNG round trip")
            artifact["losslessPNG"] = str(png)
        artifacts.append(artifact)
    poison = checks.poison_check(pixels["poisonBefore"], pixels["output"])
    require(poison["wholeGPUUploadExact"] and poison["wholePoisonOverwritten"] and poison["RGBPoisonOverwritten"], "GPU poison validation failed")
    orientations = {"storedRows": checks.comparison(pixels["source"], pixels["output"], pixels["drawable"]),
                    "verticalReindexNoInterpolation": checks.comparison(pixels["source"][::-1], pixels["output"][::-1], pixels["drawable"])}
    report = {"schema": "ufr.pc-texture-frame-capture.v1", "pid": pid, "tag": tag, "gpuCompleted": True,
              "completion": data["completion"], "poison": poison, "orientationControls": orientations, "artifacts": artifacts,
              "sameFrameSpatialSequenceTraceVerified": False,
              "scope": "GPU-completed exact frames for texture A/B. Both row orders reported; original PNGs unchanged. Texture quality, shader sampling and independent Spatial sequence trace need separate evidence.", "removedRaw": []}
    if args.remove_raw_after_verification:
        for artifact in artifacts:
            raw = Path(artifact["rawPath"])
            require(hashlib.sha256(raw.read_bytes()).hexdigest() == artifact["rawSHA256"], "RAW changed since verification")
            raw.unlink()
            report["removedRaw"].append(str(raw))
    result = output / "frame-evidence.json"
    result.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"report": str(result), "gpuCompleted": True, "poisonVerified": True,
                      "orientationControls": orientations, "removedRawBytes": sum(a["rawBytes"] for a in artifacts) if report["removedRaw"] else 0}, indent=2))


if __name__ == "__main__":
    main()
