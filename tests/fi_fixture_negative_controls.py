#!/usr/bin/env python3
"""Exercise the FI numerical validator with a supplied real GPU fixture.

Altered CPU samples below are deliberate validator controls, never evidence of
GPU frame generation. The old centroid/MAE-only validator accepted biased blend.
"""
import array
import importlib.util
import json
from pathlib import Path
import shutil
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("fi_analysis", root / "tools/analyze-game-fi-core-fixture.py")
analysis = importlib.util.module_from_spec(spec)
spec.loader.exec_module(analysis)
folder = Path(sys.argv[1])
meta_path = next(p for p in folder.glob("source-*.json")
                 if json.loads(p.read_text())["kind"] == "FI-validation-candidate")
original = analysis.floats(meta_path.with_suffix(".bin"))
midpoint = analysis.floats(folder / "reference-phase-50.bin")
with tempfile.TemporaryDirectory(prefix="ufr-fi-validator-controls-") as temporary:
    target = Path(temporary)
    shutil.copy2(meta_path, target / meta_path.name)
    for source in folder.glob("reference-phase-*"):
        shutil.copy2(source, target / source.name)
    # History corruption must invalidate the overall verdict even when the
    # final candidate pixels are otherwise good. CPU validator controls only.
    for source in folder.glob("source-*"):
        shutil.copy2(source, target / source.name)
    if (folder / "summary.json").exists():
        shutil.copy2(folder / "summary.json", target / "summary.json")
    originals = {p.name: p.read_bytes() for p in target.glob("source-*.json")}
    candidate = json.loads(meta_path.read_text())
    for control in ("failedWarmup", "resetCandidate", "firstSubmissionCandidate", "skippedOrdinal"):
        for name, content in originals.items():
            (target / name).write_bytes(content)
        if control == "failedWarmup":
            path = next(p for p in target.glob("source-*.json")
                        if "warmup" in json.loads(p.read_text())["kind"])
            changed = json.loads(path.read_text())
            changed["completion"].update(status=5, error="deliberate CPU validator control", gpuSucceeded=False)
        else:
            path = target / meta_path.name
            changed = dict(candidate)
            changed[{"resetCandidate":"shouldResetHistory", "firstSubmissionCandidate":"fiSubmissionIndex",
                     "skippedOrdinal":"previousSceneOrdinal"}[control]] = {
                         "resetCandidate": True, "firstSubmissionCandidate": 0, "skippedOrdinal": 0}[control]
        path.write_text(json.dumps(changed))
        assert not analysis.analyze(target)["passed"], control
        print(f"PASS validator rejects {control}; CPU corruption only")
    for name, content in originals.items():
        (target / name).write_bytes(content)
    reference_name="reference-phase-50.json"
    reference_original=(target/reference_name).read_bytes()
    summary_original=(target/"summary.json").read_bytes()
    for control in ("transposedReferenceGrid", "transposedCandidateGrid", "missingSummary"):
        (target/reference_name).write_bytes(reference_original)
        (target/meta_path.name).write_bytes(originals[meta_path.name])
        (target/"summary.json").write_bytes(summary_original)
        if control == "missingSummary":
            (target/"summary.json").unlink()
        else:
            path=target/(reference_name if control == "transposedReferenceGrid" else meta_path.name)
            changed=json.loads(path.read_text());changed["sampleGrid"]=[79,126];path.write_text(json.dumps(changed))
        try:
            rejected=not analysis.analyze(target)["passed"]
        except ValueError:
            rejected=True
        assert rejected,control
        print(f"PASS validator rejects {control}; CPU corruption only")
    (target/reference_name).write_bytes(reference_original)
    (target/meta_path.name).write_bytes(originals[meta_path.name])
    (target/"summary.json").write_bytes(summary_original)
    for control in ("previous", "current", "biasedHalfBlend", "exactReferenceOracle"):
        changed = array.array("f", original)
        for j in range(len(changed) // 20):
            for c in range(4):
                a, b = changed[j*20+c], changed[j*20+4+c]
                if control == "previous":
                    value = a
                elif control == "current":
                    value = b
                elif control == "biasedHalfBlend":
                    value = min(1, round((.5*(a+b)+(1/255 if c < 3 else 0))*255)/255)
                else:
                    value = midpoint[j*4+c]
                changed[j*20+8+c] = value
        if sys.byteorder != "little":
            changed.byteswap()
        (target / meta_path.with_suffix(".bin").name).write_bytes(changed.tobytes())
        result = analysis.analyze(target)
        assert result["passed"] == (control == "exactReferenceOracle"), (control, result)
        if control == "biasedHalfBlend":
            row=next(r for r in result["records"] if r["kind"]=="FI-validation-candidate")
            assert not row["checks"]["movingRMSEImprovesAllNegativeControlsByThirtyPercent"]
        print(f"PASS validator control: {control}; CPU alteration only, not GPU acceptance")
