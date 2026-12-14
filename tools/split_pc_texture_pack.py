#!/usr/bin/env python3
"""Split the embedded pack at texture boundaries for ld64's section limits."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def boundaries(pack: Path, maximum: int):
    with pack.open("rb") as stream:
        header = stream.read(32)
        if len(header) != 32:
            raise ValueError("truncated pack header")
        magic, version, manifest_bytes, payload_bytes, reserved = struct.unpack("<8sIIQQ", header)
        if magic != b"UFRPTX1\0" or version != 1 or reserved != 0:
            raise ValueError("unsupported pack header")
        manifest = json.loads(stream.read(manifest_bytes))
    data_start = 32 + manifest_bytes
    file_bytes = pack.stat().st_size
    if data_start + payload_bytes != file_bytes:
        raise ValueError("pack length mismatch")
    starts = [0]
    start = 0
    for entry in manifest["entries"]:
        entry_start = data_start + entry["offset"]
        entry_end = entry_start + entry["bytes"]
        if entry_end - start > maximum and entry_start > start:
            starts.append(entry_start)
            start = entry_start
        if entry_end - start > maximum:
            raise ValueError(f"entry larger than part limit: {entry['name']}")
    starts.append(file_bytes)
    return starts, manifest_bytes, payload_bytes


def copy_range(source, target, start: int, end: int):
    source.seek(start)
    remaining = end - start
    with target.open("wb") as out:
        while remaining:
            chunk = source.read(min(8 * 1024 * 1024, remaining))
            if not chunk:
                raise ValueError("source ended during split")
            out.write(chunk)
            remaining -= len(chunk)
        out.flush()
        os.fsync(out.fileno())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path)
    parser.add_argument("--max-part-mib", type=int, default=256)
    parser.add_argument("--prefix", type=Path, default=ROOT / "UFRPCTextures.part")
    args = parser.parse_args()
    pack = args.pack.resolve()
    prefix = args.prefix.resolve()
    if not pack.is_relative_to(ROOT) or not prefix.parent.is_relative_to(ROOT):
        raise ValueError("split inputs and outputs must stay in this workspace")
    starts, manifest_bytes, payload_bytes = boundaries(pack, args.max_part_mib * 1024 * 1024)
    temp_dir = Path(tempfile.mkdtemp(prefix=".ufr-pack-parts-", dir=ROOT))
    generated = []
    try:
        with pack.open("rb") as source:
            for index, (start, end) in enumerate(zip(starts, starts[1:])):
                temp = temp_dir / f"part{index:02d}.bin"
                copy_range(source, temp, start, end)
                generated.append((temp, prefix.parent / f"{prefix.name}{index:02d}.bin"))
        old = sorted(prefix.parent.glob(f"{prefix.name}*.bin"))
        for source, target in generated:
            os.replace(source, target)
        for stale in old:
            if stale not in [target for _, target in generated]:
                stale.unlink()
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)
    digest = hashlib.sha256()
    total = 0
    sizes = []
    for _, target in generated:
        sizes.append(target.stat().st_size)
        total += sizes[-1]
        with target.open("rb") as stream:
            while True:
                chunk = stream.read(8 * 1024 * 1024)
                if not chunk:
                    break
                digest.update(chunk)
    source_digest = hashlib.sha256()
    with pack.open("rb") as stream:
        while True:
            chunk = stream.read(8 * 1024 * 1024)
            if not chunk:
                break
            source_digest.update(chunk)
    original = source_digest.hexdigest()
    if total != pack.stat().st_size or digest.hexdigest() != original:
        raise ValueError("split parts do not concatenate to the source pack")
    print(json.dumps({"parts": len(generated), "sizes": sizes, "manifestBytes": manifest_bytes,
                      "payloadBytes": payload_bytes, "sha256": original}, sort_keys=True))


if __name__ == "__main__":
    main()
