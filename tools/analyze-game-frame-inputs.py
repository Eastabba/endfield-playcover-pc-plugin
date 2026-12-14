#!/usr/bin/env python3
"""Bounded offline comparison of genuine GPU depth/MV and exact Metal-bound camera bytes.

Camera payloads copied on the CPU are explicitly not relabeled GPU readbacks.
Projection against GPU depth/MV is a separate numerical cross-check.
"""
import argparse
import gzip
import json
from pathlib import Path

import numpy as np


def raw(path):
    return gzip.decompress(path.read_bytes())


def matrix(values, byte_offset):
    return values[byte_offset // 4:byte_offset // 4 + 16].reshape(4, 4, order="F").astype(np.float64)


def analyze(prefix, controller):
    messages = json.loads(controller.read_text())["messages"]
    records = next(m["payload"]["records"] for m in messages
                   if m["payload"]["kind"] == "uniform-finished")
    # Actual bound BasicTransform is 1312 B, whereas HGViewConstantsCPP is
    # 1520 B. Establish this mapping using the exact captured payloads; never
    # apply HG object offsets directly to the packed Metal constant buffer.
    layout = [(0, 0), (64, 64), (128, 128), (192, 256),
              (256, 320), (320, 384), (384, 448), (448, 512),
              (512, 576), (576, 640), (720, 768), (784, 832),
              (848, 896), (912, 960), (976, 1024), (1040, 1088),
              (1104, 1152)]
    frames = []
    for i in range(2):
        stem = prefix.parent / (prefix.name + "-" + str(i))
        meta = json.loads(stem.with_suffix(".json").read_text())
        samples = np.frombuffer(raw(stem.with_suffix(".bin.gz")), dtype="<f4").reshape(315, 504, 8)
        uniforms = raw(stem.parent / (stem.name + "-cpu-uniforms.bin.gz"))
        candidates = []
        for binding in meta.get("actualCPUUniformBindings", []):
            if binding["length"] < 1312:
                continue
            start = binding["readbackOffset"]
            values = np.frombuffer(uniforms[start:start + 1312], dtype="<f4")
            v, p = matrix(values, 0), matrix(values, 128)
            if (np.isfinite(v).all() and np.isfinite(p).all() and
                np.max(np.abs(v[3] - [0, 0, 0, 1])) < 1e-5 and
                .1 < p[0, 0] < 4 and -8 < p[1, 1] < -.1 and abs(p[3, 2] + 1) < 1e-5):
                candidates.append((binding, values, v, p))
        out = {"index": i, "completion": meta["completion"],
               "allGPUSamplesFinite": bool(np.isfinite(samples).all()),
               "matrixSource": "CPU exact payload at real Metal producer buffer binding; NOT a direct GPU matrix readback",
               "cameraCandidates": len(candidates)}
        if not candidates:
            frames.append(out)
            continue
        binding, values, view, projection = candidates[0]
        out["actualCameraBinding"] = binding
        out["projectionColumnMajor"] = projection.flatten(order="F").tolist()
        out["viewColumnMajor"] = view.flatten(order="F").tolist()
        matches = sorted((float(np.max(np.abs(values[:48] - r["viewConstants"][:48]))), n)
                         for n, r in enumerate(records))
        match_error, match_index = matches[0]
        record = records[match_index]
        hg = np.array(record["viewConstants"], dtype=np.float64)
        out["matchedCPUSceneFrame"] = record["frame"]
        out["matchedCPUSceneFrameCount"] = record["sceneFrameCount"]
        out["exactCameraPayloadMaxAbsDifference"] = match_error
        out["nextClosestCameraPayloadMaxAbsDifference"] = matches[1][0] if len(matches) > 1 else None
        out["packedLayoutChecks"] = [{"boundByteOffset": b, "HGByteOffset": h,
            "maxAbsDifference": float(np.max(np.abs(matrix(values, b) - matrix(hg, h))))}
            for b, h in layout]
        current_vp = projection @ view
        out["storedViewProjectionMaxAbsDifference"] = float(np.max(np.abs(matrix(values, 256) - current_vp)))
        out["viewInverseMaxAbsDifference"] = float(np.max(np.abs(view @ matrix(values, 64) - np.eye(4))))
        yy, xx = np.mgrid[:315, :504]
        uv = np.stack(((xx * 4 + 2.5) / 2016, (yy * 4 + 2.5) / 1260), axis=-1)
        packed = samples[:, :, 4:6].astype(np.float64)
        signed = 2 * packed - 1
        decoded = 2 * signed * np.abs(signed)
        depth = samples[:, :, 6].astype(np.float64)
        mask = (depth > 1e-7) & (depth < .999) & np.isfinite(depth)
        out["validDepthPixels"] = int(mask.sum())
        out["decodedPixelDisplacementMagnitudeMedianAtHalfColorScale"] = float(np.median(np.linalg.norm(decoded[mask] * [1512, 945], axis=-1)))
        checks = []
        for ysign in [-1, 1]:
            ndc = np.stack((2 * uv[:, :, 0] - 1, ysign * (2 * uv[:, :, 1] - 1), depth, np.ones_like(depth)), axis=-1)
            world = ndc @ np.linalg.inv(current_vp).T
            for name, offset in [("previousVP", 720), ("previousNonJitteredVP", 848)]:
                previous_vp = matrix(values, offset)
                clip = world @ previous_vp.T
                valid = mask & (np.abs(clip[:, :, 3]) > 1e-8)
                previous_ndc = clip[:, :, :2] / np.where(np.abs(clip[:, :, 3:4]) > 1e-8, clip[:, :, 3:4], np.nan)
                delta = (previous_ndc - ndc[:, :, :2]) * [.5, ysign * .5]
                ratios, residual = [], []
                for axis in range(2):
                    ok = valid & (np.abs(decoded[:, :, axis]) > .00005)
                    ratio = float(np.median(delta[:, :, axis][ok] / decoded[:, :, axis][ok])) if ok.any() else None
                    ratios.append(ratio)
                    err = np.abs(delta[:, :, axis] - decoded[:, :, axis] * -.5) * [3024, 1890][axis]
                    residual.append({"medianPixels": float(np.median(err[valid])), "p90Pixels": float(np.quantile(err[valid], .9))})
                checks.append({"previousMatrixCandidate": name, "yNDCSign": ysign,
                               "fittedNormalizedScaleXY": ratios, "atNegativeHalfScale": residual})
        out["reprojectionChecks"] = checks
        # Depth was generated with the jittered projection. Motion encodes
        # nonjittered previous-current clip positions. Reconstruct with the
        # former, then project both endpoints with the latter.
        ndc = np.stack((2 * uv[:, :, 0] - 1, 1 - 2 * uv[:, :, 1], depth,
                        np.ones_like(depth)), axis=-1)
        world = ndc @ np.linalg.inv(matrix(values, 256)).T
        current_clip = world @ matrix(values, 448).T
        previous_clip = world @ matrix(values, 848).T
        delta = (previous_clip[:, :, :2] / previous_clip[:, :, 3:4] -
                 current_clip[:, :, :2] / current_clip[:, :, 3:4]) * [.5, -.5]
        controls = []
        for scale in [-.5, 0, .5, -1]:
            error = np.abs(delta - decoded * scale) * [3024, 1890]
            controls.append({"normalizedScaleXY": [scale, scale],
                "medianErrorPixelsXY": np.median(error[mask], axis=0).tolist(),
                "p90ErrorPixelsXY": np.quantile(error[mask], .9, axis=0).tolist()})
        out["nonJitteredMotionControls"] = controls
        frames.append(out)
    return {"schema": "ufr.game-frame-input-numerical-crosscheck.v2", "sourcePrefix": str(prefix),
            "controller": str(controller), "cameraMatricesDirectGPUReadback": False,
            "provenance": "Exact CPU payloads at genuine Metal bind matched to real HG render inputs; GPU depth/MV numerical cross-check is separate",
            "calibrationVerified": False, "reason": "Evidence supports bounded offscreen testing; post-TAA color jitter and broader motion still require runtime output acceptance",
            "frames": frames}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--controller", required=True, type=Path)
    args = parser.parse_args()
    result = analyze(args.prefix, args.controller)
    args.output.write_text(json.dumps(result, indent=2, allow_nan=False) + "\n")
    for frame in result["frames"]:
        print(json.dumps({k: v for k, v in frame.items() if k not in ["projectionColumnMajor", "viewColumnMajor", "actualCameraBinding"]}))
