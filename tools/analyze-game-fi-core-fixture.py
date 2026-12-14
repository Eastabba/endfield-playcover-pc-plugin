#!/usr/bin/env python3
"""Numerical gate for the small, GPU-written FI component sample grid.

This tests the known moving red plane, not Endfield or display cadence. A
completed GPU buffer or an output copy of a source is explicitly insufficient.
"""
import argparse
import array
import gzip
import json
import math
from pathlib import Path
import sys


def floats(path):
    path = Path(path)
    data = path.read_bytes() if path.exists() else gzip.decompress(path.with_suffix(path.suffix + ".gz").read_bytes())
    values = array.array("f")
    values.frombytes(data)
    if sys.byteorder != "little":
        values.byteswap()
    return values


def reference_comparison(folder, meta, values):
    reference = {}
    for percent in (25, 50, 75):
        path = folder / f"reference-phase-{percent}.json"
        if not path.exists():
            return None
        info = json.loads(path.read_text())
        if info.get("sampleGrid") != [126,79] or info["sampleGrid"] != meta["sampleGrid"]:
            raise ValueError("Reference and candidate must use the exact 126x79 coordinate grid")
        if info["status"] != 4 or info["error"] or info["phaseFromPreviousToCurrent"] != percent / 100:
            raise ValueError("Reference is not the independently GPU-rendered expected phase")
        if abs(info["sourceFramePhase"] - (meta["sourceIndex"] - 1 + percent/100)) > 1e-5:
            return None  # References describe a different source-frame pair.
        if info.get("sampleRegionColorPixels", [0,0,3024,1890]) != meta.get("sampleRegionColorPixels", [0,0,3024,1890]):
            raise ValueError("Reference and candidate sample different pixel regions")
        reference[percent] = floats(path.with_suffix(".bin"))
    count = len(values) // 20
    if any(len(v) != count * 4 or not all(math.isfinite(x) for x in v) for v in reference.values()):
        raise ValueError("Reference sample grid invalid")
    def metric(left, right, pixels):
        errors = [left(j, c) - right(j, c) for j in pixels for c in range(3)]
        return {"samplePixels": len(pixels), "mae": sum(map(abs, errors)) / len(errors),
                "rmse": math.sqrt(sum(e*e for e in errors) / len(errors))} if errors else None
    output = lambda j, c: values[j*20+8+c]
    current = lambda j, c: values[j*20+4+c]
    previous = lambda j, c: values[j*20+c]
    blend = lambda j, c: .5*(previous(j,c)+current(j,c))
    half = lambda j, c: reference[50][j*4+c]
    red = lambda rgb: rgb[0] > .55 and rgb[1] < .3
    regions = {"movingInterior": [], "movingBoundaryOrDisocclusion": [], "staticBackground": [], "movingUnion": []}
    for j in range(count):
        masks = [red([f(j,c) for c in range(3)]) for f in (previous, half, current)]
        key = "movingInterior" if all(masks) else "movingBoundaryOrDisocclusion" if any(masks) else "staticBackground"
        regions[key].append(j)
        if any(masks):
            regions["movingUnion"].append(j)
    region_errors = {name: {label: metric(source, half, pixels) for label, source in
                           (("FI", output), ("previous", previous), ("current", current), ("unwarpedHalfBlend", blend))}
                     for name, pixels in regions.items()}
    phase_errors = {str(p/100): metric(output, lambda j,c,p=p: reference[p][j*4+c], range(count))
                    for p in reference}
    return {"referenceMethod": "independent GPU scene render + identical Apple Spatial", "regions": region_errors,
            "phaseReferenceErrors": phase_errors,
            "bestReferencePhase": min(phase_errors, key=lambda p: phase_errors[p]["rmse"])}


def analyze(folder):
    folder = Path(folder)
    records = []
    sources = sorted(((p, json.loads(p.read_text())) for p in folder.glob("source-*.json")),
                     key=lambda pair: pair[1]["sourceIndex"])
    history = {"seedThenConsecutiveSourceIndices": bool(sources) and [m["sourceIndex"] for _,m in sources] == list(range(len(sources))),
               "allSourceGPUCommandsCompleted": bool(sources), "consecutiveSceneOrdinalsAndNativeTimes": True,
               "coherentSubmissionResetAndWarmup": True}
    previous = None
    for name,meta in sources:
        completion=meta["completion"]
        history["allSourceGPUCommandsCompleted"] &= completion["status"] == 4 and not completion["error"] and not completion["encodeError"] and completion["gpuSucceeded"]
        index=meta["sourceIndex"]
        if previous is not None:
            delta=meta["monotonicSeconds"]-previous["monotonicSeconds"]
            history["consecutiveSceneOrdinalsAndNativeTimes"] &= (
                meta["sceneOrdinal"] == previous["sceneOrdinal"]+1 and meta["previousSceneOrdinal"] == previous["sceneOrdinal"]
                and 0 < delta <= .05 and abs(meta["deltaTimeSeconds"]-delta)<1e-9)
        elif index != 0 or meta["previousSceneOrdinal"] is not None:
            history["consecutiveSceneOrdinalsAndNativeTimes"]=False
        minimum=meta.get("minimumWarmupFISubmissions", 2)
        expected = "seed-copy-only" if index == 0 else "first-FI-reset-warmup" if index == 1 else "FI-history-warmup" if index-1 < minimum else "FI-validation-candidate"
        history["coherentSubmissionResetAndWarmup"] &= (
            meta["kind"] == expected and meta["fiSubmissionIndex"] == (None if index == 0 else index-1)
            and meta["shouldResetHistory"] == (index == 1) and minimum >= 2)
        previous=meta
        if meta["kind"] == "seed-copy-only":
            continue
        values = floats(name.with_suffix(".bin"))
        width, height = meta["sampleGrid"]
        if [width,height] != [126,79]:
            raise ValueError("Core schema requires the exact 126x79 coordinate grid")
        if len(values) != width * height * 20:
            raise ValueError("Unexpected GPU sample size")
        finite = all(math.isfinite(v) for v in values)
        depth_error, motion_error = 0.0, 0.0
        mae = {"previous": 0.0, "current": 0.0, "unwarpedHalfBlend": 0.0, "endpoints": 0.0}
        centroids = []
        region=meta.get("sampleRegionColorPixels", [0,0,3024,1890])
        vertical=meta.get("fixtureMotionAxis", "x") == "y"
        for component in (0, 4, 8):
            coordinates = [(region[1]+(2*(j//width)+1)*region[3]//(2*height)) if vertical else
                           (region[0]+(2*(j%width)+1)*region[2]//(2*width)) for j in range(width * height)
                           if values[j * 20 + component] > .55 and values[j * 20 + component + 1] < .3]
            centroids.append(sum(coordinates) / len(coordinates) if coordinates else None)
        for j in range(width * height):
            v = values[j * 20:(j + 1) * 20]
            depth_error = max(depth_error, abs(v[14] - v[15]))
            for c, scale in enumerate(meta.get("signedDecodeScale", meta.get("signedDecodeToColorPixelScale"))):
                s = 2 * v[16 + c] - 1
                motion_error = max(motion_error, abs(v[12 + c] - 2 * s * abs(s) * scale))
            for c in range(3):
                mae["previous"] += abs(v[8+c] - v[c])
                mae["current"] += abs(v[8+c] - v[4+c])
                mae["unwarpedHalfBlend"] += abs(v[8+c] - .5 * (v[c] + v[4+c]))
                mae["endpoints"] += abs(v[c] - v[4+c])
        mae = {k: v / (width * height * 3) for k, v in mae.items()}
        phase = None
        if all(c is not None for c in centroids) and abs(centroids[1] - centroids[0]) >= 12:
            phase = (centroids[2] - centroids[0]) / (centroids[1] - centroids[0])
        checks = {
            "gpuCompletedWithoutError": meta["completion"]["status"] == 4 and not meta["completion"]["error"]
                and meta["completion"]["gpuSucceeded"] and not meta["completion"]["encodeError"],
            "allSamplesFinite": finite,
            "extractedDepthMatchesSource": depth_error <= 1e-7,
            "packedDecodeMatchesHalfPrecision": motion_error < .07,
            "poisonAlphaOverwritten": all(abs(values[j * 20 + 11] - 1) <= .004 for j in range(width * height)),
        }
        if meta["kind"] == "FI-validation-candidate":
            checks.update({"motionEndpointsAreDistinct": mae["endpoints"] > 1e-4,
                "rejectsCopyPrevious": mae["previous"] > 1e-4, "rejectsCopyCurrent": mae["current"] > 1e-4,
                "rejectsUnwarpedHalfBlend": mae["unwarpedHalfBlend"] > 1e-4})
        # At 24 pixels per grid column a 16-pixel translation cannot support a
        # centroid phase test. The independent rendered phase references remain
        # mandatory and are more discriminating than this coarse diagnostic.
        if meta["kind"] == "FI-validation-candidate" and meta.get("fixtureColorPixelStep", 102) >= 48:
            checks["movingPlaneIsAtMidpoint"] = phase is not None and abs(phase - .5) <= .15
        comparison = reference_comparison(folder, meta, values) if meta["kind"] == "FI-validation-candidate" else None
        if meta["kind"] == "FI-validation-candidate":
            checks["hasIndependentGPUReference"] = comparison is not None
        if comparison:
            r = comparison["regions"]
            union = r["movingUnion"]
            checks.update({
                "bestReferenceIsMidpoint": comparison["bestReferencePhase"] == "0.5",
                "movingRMSEUnderEightPercent": union["FI"]["rmse"] < .08,
                "movingRMSEImprovesAllNegativeControlsByThirtyPercent": union["FI"]["rmse"] < .7 * min(
                    union[label]["rmse"] for label in ("previous", "current", "unwarpedHalfBlend")),
                "staticBackgroundRMSEUnderTwoUNORMCodes": r["staticBackground"]["FI"]["rmse"] < 2/255,
            })
        records.append({"source": meta["sourceIndex"], "kind": meta["kind"],
                        "deltaTimeSeconds": meta["deltaTimeSeconds"], "centroidX": centroids,
                        "phaseFromPreviousToCurrent": phase, "rgbMAE": mae,
                        "depthMaxAbsoluteError": depth_error, "motionDecodeMaxAbsoluteErrorPixels": motion_error,
                        "independentGPUReference": comparison, "checks": checks, "passed": all(checks.values())})
    records.sort(key=lambda r: r["source"])
    candidates = [r for r in records if r["kind"] == "FI-validation-candidate"]
    summary_path=folder/"summary.json"
    history["summaryMatchesCompletedSources"]=False
    if summary_path.exists():
        summary=json.loads(summary_path.read_text())
        history["summaryMatchesCompletedSources"] = bool(summary["encodeOK"] and summary["complete"] and
            summary["accepted"]==len(sources) and summary.get("sourceCount",len(sources))==len(sources))
    return {"schema": "ufr.game-format-core-fixture.numerical.v3", "fixtureOnly": True,
            "gameAcceptance": False, "historyChecks": history,
            "passed": bool(candidates) and all(history.values()) and all(r["passed"] for r in records),
            "records": records}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = analyze(args.directory)
    text = json.dumps(result, indent=2, allow_nan=False) + "\n"
    if args.output:
        args.output.write_text(text)
    print(text, end="")
    sys.exit(0 if result["passed"] else 1)
