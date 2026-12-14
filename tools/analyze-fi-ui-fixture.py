#!/usr/bin/env python3
"""Independent bounded-sample check of the owned MetalFX UI component test.

The full-frame counters are GPU evidence; CPU checks below independently verify
their region cardinalities and the sampled UI inputs/output. No game acceptance.
"""
import argparse
import array
import gzip
import json
import math
from pathlib import Path
import sys

CW, CH, GW, GH = 3024, 1890, 126, 79
ORIGINAL_NAMES = ("baseline", "pure-premultiplied", "pure-straight", "composited",
                  "negative-composite-as-pure", "composited-no-ui", "negative-flipped-scene")
NAMES = ORIGINAL_NAMES + ("repeat-baseline", "alpha-recovered-overlap")


def known_ui(x, y, frame=4):
    if 120 <= x < 840 and 150 <= y < 420:
        return (.95, .85, .15, 1.) if x // 24 % 3 == 0 or y // 24 % 4 == 0 else (.1, .25, .5, .45)
    if 1000 <= x < 1850 and 650 <= y < 1040:
        return .2, .65, .9, .2 + .6 * (x - 1000) / 850
    dx, dy = x - (1500 + frame * 5), y - 1150
    if abs(dx) < 9 and abs(dy) < 80 or abs(dy) < 9 and abs(dx) < 80:
        return 1., .1, .7, 1.
    return 0., 0., 0., 0.


def ui_for_mode(x, y, index):
    a = known_ui(x, y)
    if index != 8 or not (1400 <= x < 1720 and 800 <= y < 960):
        return a
    # Independent straight-alpha reduction of the two overlapping UI layers.
    b = (.9, .15, .3, .38)
    alpha = b[3] + a[3] * (1 - b[3])
    return tuple((b[c] * b[3] + a[c] * a[3] * (1 - b[3])) / alpha for c in range(3)) + (alpha,)


def region_for(x, y, ui):
    if 650 <= y < 1040 and 0 < ui[3] < 1:
        return 3
    return 0 if ui[3] == 0 else 1 if ui[3] == 1 else 2


def read_samples(path):
    data = path.read_bytes() if path.exists() else gzip.decompress(path.with_suffix(".bin.gz").read_bytes())
    if len(data) != GW * GH * 80:
        raise ValueError("sample layout/extent mismatch")
    values = array.array("f")
    values.frombytes(data)
    if sys.byteorder != "little":
        values.byteswap()
    if not all(math.isfinite(v) and 0 <= v <= 1 for v in values):
        raise ValueError("non-finite or out-of-range sample")
    return values


def analyze(folder):
    summary = json.loads((folder / "summary.json").read_text())
    if summary["schema"] != "ufr.fi-ui-fixture.summary.v1" or summary["gameModified"] or summary["presentedFrames"]:
        raise ValueError("invalid test scope")
    if not 0 < summary["ownedBytes"] <= summary["ownedByteLimit"] == 200 * 1024 * 1024:
        raise ValueError("owned allocation limit")
    names = tuple(m["mode"] for m in summary["modes"])
    if names not in (ORIGINAL_NAMES, NAMES):
        raise ValueError("missing/reordered mode")
    # Independently counted rectangular regions and crosshair union, no GPU data.
    nx = sum(x // 24 % 3 == 0 for x in range(120, 840))
    ny = sum(y // 24 % 4 == 0 for y in range(150, 420))
    glyph_opaque = nx * 270 + (720 - nx) * ny
    counts = [0, glyph_opaque + 2 * 17 * 159 - 17 * 17, 720 * 270 - glyph_opaque, 850 * 390]
    counts[0] = CW * CH - sum(counts)
    modes = {}
    baseline_values = None
    for index, name in enumerate(names):
        meta = json.loads((folder / (name + ".json")).read_text())
        if meta != summary["modes"][index] or meta["sampleGrid"] != [GW, GH] or meta["sampleBytes"] != GW * GH * 80:
            raise ValueError("summary/metadata/sample-grid mismatch")
        if (meta["UIFormat"], meta["sourceFormat"], meta["sourceCount"], meta["interpolations"]) != (80, 70, 5, 4):
            raise ValueError("format/history mismatch")
        if meta["uiTextureComposited"] != (index in (3, 5, 6)):
            raise ValueError("UI composited mode mismatch")
        if [c["source"] for c in meta["completions"]] != list(range(5)) or any(c["status"] != 4 or c["error"] for c in meta["completions"]):
            raise ValueError("incomplete/failed GPU work")
        if [r["region"] for r in meta["regions"]] != list(range(4)) or [r["pixels"] for r in meta["regions"]] != counts:
            raise ValueError("full-frame region coverage mismatch")
        values = read_samples(folder / (name + ".bin"))
        if baseline_values is None:
            baseline_values = values
        error_by_region = [[] for _ in range(4)]
        quantized_by_region = [[] for _ in range(4)]
        input_errors = []
        candidate_changed = 0
        for i in range(GW * GH):
            off = i * 20
            x = (2 * (i % GW) + 1) * CW // (2 * GW)
            y = (2 * (i // GW) + 1) * CH // (2 * GH)
            base, current, actual_ui, out, ui = [values[off + k:off + k + 4] for k in range(0, 20, 4)]
            if base != baseline_values[off:off + 4]:
                raise ValueError("baseline source changed across modes")
            expected_ui = ui_for_mode(x, y, index)
            if max(abs(ui[c] - expected_ui[c]) for c in range(4)) > 1.e-6:
                raise ValueError("independent CPU UI/coordinate mismatch")
            if max(abs(base[c] - current[c]) for c in range(3)) > 2. / 255:
                candidate_changed += 1
            if index in (0, 5, 7):
                expected = base
            else:
                expected = [ui[c] * ui[3] + base[c] * (1. - ui[3]) for c in range(3)]
            region = region_for(x, y, expected_ui)
            error_by_region[region].append(max(abs(out[c] - expected[c]) * 255 for c in range(3)))
            # The full-frame GPU counter compares rounded positive UNORM
            # integers. Recompute those independently rather than trusting the
            # aggregate counter when assessing the sampled output.
            quantized_by_region[region].append(max(abs(math.floor(out[c] * 255 + .5) -
                                                          math.floor(expected[c] * 255 + .5)) for c in range(3)))
            if index != 6:
                if index in (3, 4, 7):
                    expected_input = [ui[c] * ui[3] + current[c] * (1 - ui[3]) for c in range(3)] + [1.]
                elif index == 5:
                    expected_input = current
                elif index in (1, 8):
                    expected_input = [ui[c] * ui[3] for c in range(3)] + [ui[3]]
                else:
                    expected_input = ui
                input_errors.append(max(abs(actual_ui[c] - expected_input[c]) * 255 for c in range(4)))
        # Recovery reads quantized scene/composite/coverage and writes UNORM;
        # its explicitly tested bound is 2 levels rather than a single rounding.
        tolerance = 2.01 if index == 8 else .501
        if input_errors and max(input_errors) > tolerance:
            raise ValueError("provided GPU UI does not match CPU independent construction")
        for region, quantized in enumerate(quantized_by_region):
            full = meta["regions"][region]
            if sum(v > 2 for v in quantized) > full["pixelsOver2UNORM"] or max(quantized, default=0) > full["maxUNORMDelta"]:
                raise ValueError("independent output samples contradict full-frame GPU counters")
        modes[name] = {
            "fullFrame": meta["regions"],
            "samples": [{"region": i, "count": len(a), "over2UNORM": sum(v > 2.01 for v in a),
                         "maxAbsUNORM": max(a, default=0), "meanAbsUNORM": sum(a) / len(a) if a else 0,
                         "quantizedOver2UNORM": sum(v > 2 for v in quantized_by_region[i]),
                         "quantizedMaxUNORM": max(quantized_by_region[i], default=0)}
                        for i, a in enumerate(error_by_region)],
            "UIInputMaxUNORMError": max(input_errors, default=None),
            "baselineDifferentFromCurrentSamples": candidate_changed,
        }
        if index == 8:
            capture = meta["alphaCaptureValidation"]
            if (capture["coveragePixels"], capture["visiblePixels"], capture["overlappingLayers"]) != (CW * CH, CW * CH, 2):
                raise ValueError("alpha capture extent/layer mismatch")
            if capture["coverageOver1UNORM"] or capture["coverageMaxUNORMDelta"] > 1:
                raise ValueError("alpha coverage exceeds one UNORM level")
            if capture["visibleRGBAUnequalPixels"] or capture["visibleMaxUNORMDelta"]:
                raise ValueError("alpha capture changed the visible original RGBA")
            modes[name]["alphaCaptureValidation"] = capture
    def bad(name, regions=range(4)):
        return sum(modes[name]["fullFrame"][i]["pixelsOver2UNORM"] for i in regions)
    if bad("negative-composite-as-pure") < 1000 or bad("negative-flipped-scene") < 1000:
        raise ValueError("negative control failed to discriminate")
    if modes["baseline"]["baselineDifferentFromCurrentSamples"] < 20:
        raise ValueError("baseline is effectively a current-frame copy")
    result = {"schema": "ufr.fi-ui-fixture.analysis.v2", "gameAcceptance": False,
            "ownedBytes": summary["ownedBytes"], "allGPUCompletions": len(names) * 5,
            "fullFrameRegionPixels": counts, "independentUIConstruction": "PASS",
            "negativeControls": "PASS", "modes": modes,
            "compositedExact2UNORM": bad("composited") == 0,
            "compositedUIRegionsExact2UNORM": bad("composited", (1, 2, 3)) == 0,
            "purePremultipliedUIRegionsExact2UNORM": bad("pure-premultiplied", (1, 2, 3)) == 0,
            "noUICompositedExact2UNORM": bad("composited-no-ui") == 0,
            "limitations": ["same SDK/device and synthetic scene only", "UI background equation uses independently warmed nil-UI FI output",
                            "no game transform or source lifetime proof", "no displayed frame generation or cadence measurement"]}
    if names == NAMES:
        result["repeatNilUIBaselineExact2UNORM"] = bad("repeat-baseline") == 0
        result["alphaRecoveredUIRegionsExact2UNORM"] = bad("alpha-recovered-overlap", (1, 2, 3)) == 0
        result["alphaCaptureVisibleRGBAExact"] = True
        result["alphaCoverageExact1UNORM"] = True
        result["limitations"].append("independent repeated nil-UI FI baseline may differ; UI results are scoped to measured regions")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    result = analyze(args.folder)
    (args.folder / "numerical-v2.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({k: v for k, v in result.items() if k != "modes"}, indent=2))
