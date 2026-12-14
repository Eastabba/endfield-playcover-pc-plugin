#!/usr/bin/env python3
"""Build a provenance-preserving embedded texture pack.

The payload is copied byte-for-byte from the source descriptor. RGBA32 and
Metal block-compressed Unity formats are accepted; no CPU decode or
re-encoding is performed. The writer streams the payloads so the complete
actor pack does not require a second multi-gigabyte Python allocation.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import tempfile

MAX_PAYLOAD = 4 * 1024 * 1024 * 1024
FORMATS = {4: (1, 1, 4), 25: (4, 4, 16), 26: (4, 4, 8), 27: (4, 4, 16)}


def number(value, low, high, label):
    if type(value) is not int or not low <= value <= high:
        raise ValueError("invalid " + label)
    return value


def text(value, limit, label):
    if not isinstance(value, str) or not 1 <= len(value) <= limit or "\0" in value:
        raise ValueError("invalid " + label)
    if not value.isascii():
        # JSON can carry the original PC path in escaped form, but all fields
        # passed to native APIs must remain ASCII and bounded.
        if label in {"logical source", "semantic container", "name", "material", "shader", "slot"}:
            raise ValueError("non-ASCII " + label)
    return value


def mip_bytes(fmt, width, height):
    block_w, block_h, block_bytes = FORMATS[fmt]
    if fmt == 4:
        return width * height * block_bytes
    return ((width + block_w - 1) // block_w) * ((height + block_h - 1) // block_h) * block_bytes


def source_digest(path):
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
            size += len(chunk)
    return size, digest.hexdigest()


def normalized_mips(sample, fmt):
    mips = sample.get("mips")
    if not isinstance(mips, list) or not 1 <= len(mips) <= 15:
        raise ValueError("invalid mip count")
    width = number(mips[0].get("width"), 1, 16384, "width")
    height = number(mips[0].get("height"), 1, 16384, "height")
    normalized = []
    offset = 0
    current_w, current_h = width, height
    for level, mip in enumerate(mips):
        if not isinstance(mip, dict):
            raise ValueError("invalid mip record")
        stored_offset = mip.get("rgba_offset", mip.get("source_offset", mip.get("offset")))
        stored_bytes = mip.get("rgba_bytes", mip.get("source_bytes", mip.get("bytes")))
        expected = mip_bytes(fmt, current_w, current_h)
        if (mip.get("level"), mip.get("width"), mip.get("height"),
                stored_offset, stored_bytes) != (level, current_w, current_h, offset, expected):
            raise ValueError("inconsistent mip layout")
        normalized.append({
            "level": level,
            "width": current_w,
            "height": current_h,
            "offset": offset,
            "bytes": expected,
        })
        offset += expected
        if level + 1 < len(mips) and current_w == 1 and current_h == 1:
            raise ValueError("too many mips")
        current_w, current_h = max(1, current_w // 2), max(1, current_h // 2)
    return width, height, normalized, offset


def validate_target(raw):
    target = dict(raw or {"mode": "probe"})
    mode = target.get("mode")
    if mode == "material":
        if target.get("verified") is not True:
            raise ValueError("unverified material mapping")
        for key, limit in [("material", 256), ("shader", 256), ("slot", 256), ("evidence", 2048)]:
            text(target.get(key), limit, key)
        for key, maximum in [("width", 16384), ("height", 16384), ("format", 255), ("mip_count", 15)]:
            number(target.get(key), 1, maximum, key)
        additional = target.get("additional_materials")
        if additional is not None:
            if not isinstance(additional, list) or len(additional) > 32:
                raise ValueError("invalid additional materials")
            names = {target["material"]}
            for candidate in additional:
                if not isinstance(candidate, dict):
                    raise ValueError("invalid additional material")
                material = text(candidate.get("material"), 256, "additional material")
                text(candidate.get("shader"), 256, "additional shader")
                if material in names:
                    raise ValueError("ambiguous additional material")
                names.add(material)
    elif mode == "auto":
        text(target.get("evidence"), 2048, "auto target evidence")
        slots = target.get("slots")
        if not isinstance(slots, list) or not 1 <= len(slots) <= 32:
            raise ValueError("invalid auto target slots")
        if len({text(slot, 128, "auto target slot") for slot in slots}) != len(slots):
            raise ValueError("ambiguous auto target slots")
    elif mode != "probe":
        raise ValueError("unsupported target policy")
    return target


def prepare_samples(samples):
    entries = []
    payload_specs = []
    seen = set()
    offset = 0
    for sample in samples:
        if not isinstance(sample, dict):
            raise ValueError("invalid sample")
        if sample.get("schema") not in {None, "ufr.texture-upload-sample.v1"}:
            raise ValueError("unsupported sample schema")
        name = text(sample.get("name"), 256, "name")
        if name in seen:
            raise ValueError("duplicate texture identity: " + name)
        seen.add(name)
        fmt = sample.get("destination_format", sample.get("format", sample.get("source_format")))
        number(fmt, 1, 255, "format")
        if fmt not in FORMATS:
            raise ValueError("unsupported source format: " + str(fmt))
        if type(sample.get("linear")) is not bool:
            raise ValueError("explicit color space required")
        if fmt in {26, 27} and sample["linear"] is not True:
            raise ValueError("BC4/BC5 must be linear")
        width, height, mips, size = normalized_mips(sample, fmt)
        declared = sample.get("payload_bytes", sample.get("raw_payload_bytes", size))
        if declared != size:
            raise ValueError("payload length mismatch")
        if offset + size > MAX_PAYLOAD:
            raise ValueError("payload budget mismatch")
        path = Path(sample["payload_path"]).resolve()
        actual_size, actual_hash = source_digest(path)
        if actual_size != size:
            raise ValueError(f"payload file length mismatch: {path}")
        if actual_hash != sample.get("sha256", sample.get("raw_payload_sha256")):
            raise ValueError(f"payload hash mismatch: {path}")
        source = dict(sample.get("source", {}))
        source["logical_name"] = text(source.get("logical_name", source.get("name")), 1024, "logical source")
        if not re.fullmatch(r"[0-9a-f]{32}", source.get("file_md5", "")):
            raise ValueError("missing logical source MD5")
        source["container"] = text(sample.get("container", source.get("container")), 1024, "semantic container")
        if "container_binding" in sample:
            source["container_binding"] = sample["container_binding"]
        target = validate_target(sample.get("target"))
        entry = {
            "name": name,
            "width": width,
            "height": height,
            "mip_count": len(mips),
            "format": fmt,
            "linear": sample["linear"],
            "offset": offset,
            "bytes": size,
            "sha256": actual_hash,
            "source": source,
            "target": target,
        }
        entries.append(entry)
        payload_specs.append((path, size))
        offset += size
    return entries, payload_specs, offset


def manifest_bytes(entries):
    manifest = json.dumps(
        {"schema": "ufr.pc-texture-pack.v1", "entries": entries},
        sort_keys=True, separators=(",", ":"), ensure_ascii=True,
    ).encode("ascii")
    if len(manifest) > 8 * 1024 * 1024:
        raise ValueError("manifest too large")
    return manifest


def compile_samples(samples):
    """Compatibility helper for small unit fixtures."""
    entries, payload_specs, payload_bytes = prepare_samples(samples)
    if payload_bytes > 256 * 1024 * 1024:
        raise ValueError("compile_samples is for small fixtures; use write_pack")
    manifest = manifest_bytes(entries)
    return struct.pack("<8sIIQQ", b"UFRPTX1\0", 1, len(manifest), payload_bytes, 0) + \
        manifest + b"".join(path.read_bytes() for path, _ in payload_specs)


def write_pack(samples, output):
    entries, payload_specs, payload_bytes = prepare_samples(samples)
    manifest = manifest_bytes(entries)
    output = Path(output).resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=".ufr-pack-", dir=output.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(struct.pack("<8sIIQQ", b"UFRPTX1\0", 1, len(manifest), payload_bytes, 0))
            stream.write(manifest)
            for path, expected in payload_specs:
                copied = 0
                with path.open("rb") as source:
                    while True:
                        chunk = source.read(1024 * 1024)
                        if not chunk:
                            break
                        stream.write(chunk)
                        copied += len(chunk)
                if copied != expected:
                    raise ValueError(f"payload changed during write: {path}")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, output)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)
    digest = hashlib.sha256()
    with output.open("rb") as stream:
        while True:
            chunk = stream.read(1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return {
        "output": str(output),
        "bytes": output.stat().st_size,
        "payloadBytes": payload_bytes,
        "sha256": digest.hexdigest(),
        "entries": len(entries),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("samples", nargs="+", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = args.output.resolve()
    if not output.is_relative_to(root):
        raise ValueError("pack output must stay in this workspace")
    samples = []
    for path in args.samples:
        sample = json.loads(path.read_text(encoding="utf-8"))
        payload = Path(sample["payload_path"])
        if not payload.is_absolute():
            sample["payload_path"] = str((path.parent / payload).resolve())
        samples.append(sample)
    print(json.dumps(write_pack(samples, output), ensure_ascii=False))


if __name__ == "__main__":
    main()
