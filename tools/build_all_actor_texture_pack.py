#!/usr/bin/env python3
"""Build the self-contained all-character PC texture pack.

The PC package is read only during extraction.  This command copies the
already validated BC4/BC5/BC7/RGBA32 mip streams into UFRPCTextures.bin and
stores only bounded provenance in the manifest.  The runtime never opens the
PC package or a descriptor; it consumes this embedded pack through the dylib.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GRAPHICS = ROOT / "validation/20261018-pc-graphics"
DIFFUSE = GRAPHICS / "all-actor-diffuse"
NON_DIFFUSE = GRAPHICS / "all-actor-non-diffuse"
SLOTS = [
    "_BaseMap", "_MainTex", "_BumpMap", "_NormalMap", "_EmissionMap",
    "_MetallicGlossMap", "_SpecGlossMap", "_OcclusionMap", "_DetailAlbedoMap",
]
TARGET = {
    "mode": "auto",
    "evidence": "all-actor descriptor exact name plus live shader texture property reflection; runtime binding remains reversible",
    "slots": SLOTS,
}


def load_builder():
    path = ROOT / "tools/build_pc_texture_pack.py"
    spec = importlib.util.spec_from_file_location("ufr_pc_pack_builder", path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


def source_provenance(descriptor: dict) -> dict:
    source = descriptor.get("source")
    if isinstance(source, dict):
        logical = source["name"]
        file_md5 = source["file_md5"]
        binding = descriptor.get("containerBinding")
    else:
        # Non-diffuse extraction records the exact source AB slice.  Its
        # slice MD5 is the source identity used by the pack, while the
        # descriptor retains full BLC/CAB/resS provenance for audit files.
        source = descriptor["sourceAb"]
        logical = "Data/Bundles/Windows/" + source["bundle"]
        file_md5 = source["sliceMd5"]
        binding = descriptor.get("containerBinding")
    result = {
        "logical_name": logical,
        "file_md5": file_md5,
        "container": descriptor["container"],
    }
    if binding is not None:
        result["container_binding"] = binding
    return result


def make_sample(root: Path, descriptor_path: Path) -> dict:
    descriptor = json.loads(descriptor_path.read_text(encoding="utf-8"))
    output = descriptor["output"]
    output_file = output["file"] if isinstance(output, dict) else output
    payload = (root / output_file).resolve()
    if not payload.is_file():
        raise ValueError(f"missing payload for {descriptor_path}: {payload}")
    source_mips = descriptor.get("sourceMips")
    if not isinstance(source_mips, list) or not source_mips:
        raise ValueError(f"missing exact source mip layout: {descriptor_path}")
    mips = []
    for mip in source_mips:
        mips.append({
            "level": mip["level"],
            "width": mip["width"],
            "height": mip["height"],
            "source_offset": mip["sourceOffset"],
            "source_bytes": mip["sourceBytes"],
        })
    fmt = descriptor["sourceFormat"]
    return {
        "schema": "ufr.texture-upload-sample.v1",
        "name": descriptor["name"],
        "destination_format": fmt,
        "linear": descriptor["linear"],
        "payload_path": str(payload),
        "payload_bytes": descriptor["rawPayloadBytes"],
        "sha256": descriptor["rawPayloadSha256"],
        "source": source_provenance(descriptor),
        "container": descriptor["container"],
        "mips": mips,
        "target": dict(TARGET),
    }


def collect():
    samples = []
    excluded = []
    seen = {}
    for root in (DIFFUSE, NON_DIFFUSE):
        paths = sorted((root / "descriptors").rglob("*.json"))
        if not paths:
            raise ValueError(f"no descriptors under {root}")
        for path in paths:
            sample = make_sample(root, path)
            previous = seen.get(sample["name"])
            if previous is not None:
                # Unity's global Texture.name is the only identity available
                # to the reversible auto binder.  Two different payloads
                # with the same live name cannot be safely selected by actor
                # path, so retain the first and record the excluded variant
                # instead of silently binding the wrong image.
                excluded.append({
                    "name": sample["name"],
                    "kept": previous,
                    "excluded": str(path),
                    "reason": "duplicate live Unity Texture.name with different payload",
                })
                continue
            seen[sample["name"]] = str(path)
            samples.append(sample)
    if len(samples) != 740 or len(excluded) != 1:
        raise ValueError(f"expected 740 unique entries and one collision, got {len(samples)} and {len(excluded)}")
    return samples, excluded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "UFRPCTextures.bin")
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()
    output = args.output.resolve()
    if not output.is_relative_to(ROOT):
        raise ValueError("pack output must stay in this workspace")
    builder = load_builder()
    samples, excluded = collect()
    entries, _, payload_bytes = builder.prepare_samples(samples)
    manifest = builder.manifest_bytes(entries)
    summary = {
        "entries": len(entries),
        "inputDescriptors": len(entries) + len(excluded),
        "excludedAmbiguous": excluded,
        "payloadBytes": payload_bytes,
        "manifestBytes": len(manifest),
        "formats": {str(fmt): sum(1 for entry in entries if entry["format"] == fmt)
                    for fmt in sorted({entry["format"] for entry in entries})},
        "output": str(output),
        "runtimeSource": "embedded-only; PC package is not opened by the dylib",
    }
    if not args.check_only:
        summary.update(builder.write_pack(samples, output))
    print(json.dumps(summary, ensure_ascii=False, sort_keys=True))


if __name__ == "__main__":
    main()
