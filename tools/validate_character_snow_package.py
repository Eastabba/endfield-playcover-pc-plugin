#!/usr/bin/env python3
"""Validate package protocol, role entries, hashes, and embedded payload bounds."""

import argparse
import hashlib
import json
import struct
import sys
import zlib
from collections import Counter
from pathlib import Path
from typing import Dict, List, Sequence


MAGIC = b"UFRSNW02"
INDEX_BYTES = 72
ROLE_NAMES = {1: "vertex", 2: "fragment"}
TEXTURE_SLOT = 16
SAMPLER_SLOT = 2
POSITION_LOCATION = 10
NORMAL_LOCATION = 11
INDEX_STRUCT = struct.Struct("<IHHHHHHI32sQIII")


class ValidationError(RuntimeError):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_json(path: Path) -> dict:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValidationError(f"cannot read {path}: {error}") from error
    if not isinstance(value, dict):
        raise ValidationError(f"{path} did not contain a JSON object")
    return value


def protocol_id() -> int:
    value = (
        (TEXTURE_SLOT & 0xFFFF)
        | ((SAMPLER_SLOT & 0xFFFF) << 16)
        ^ ((POSITION_LOCATION & 0xFFFF) << 8)
        ^ ((NORMAL_LOCATION & 0xFFFF) << 24)
    )
    return value & 0xFFFFFFFF


def parse_package(path: Path) -> tuple[bytes, List[dict]]:
    data = path.read_bytes()
    if len(data) < 16 or data[:8] != MAGIC:
        raise ValidationError(f"{path}: invalid UFRSNW02 header")
    count, reserved = struct.unpack_from("<II", data, 8)
    if reserved != 0 or not count or count > (len(data) - 16) // INDEX_BYTES:
        raise ValidationError(f"{path}: invalid entry count/reserved field")
    index_end = 16 + count * INDEX_BYTES
    if index_end > len(data):
        raise ValidationError(f"{path}: truncated index")

    entries: List[dict] = []
    cursor = index_end
    previous = None
    for index in range(count):
        row = data[16 + index * INDEX_BYTES : 16 + (index + 1) * INDEX_BYTES]
        values = INDEX_STRUCT.unpack(row)
        (
            original_size,
            role,
            texture,
            sampler,
            position_location,
            normal_location,
            flags,
            entry_protocol,
            digest,
            offset,
            compressed_size,
            raw_size,
            tail,
        ) = values
        if role not in ROLE_NAMES:
            raise ValidationError(f"entry {index}: invalid role {role}")
        if (texture, sampler, position_location, normal_location) != (
            TEXTURE_SLOT,
            SAMPLER_SLOT,
            POSITION_LOCATION,
            NORMAL_LOCATION,
        ):
            raise ValidationError(f"entry {index}: unexpected binding protocol")
        if entry_protocol != protocol_id() or flags != 0 or tail != 0:
            raise ValidationError(f"entry {index}: unexpected protocol metadata")
        if not original_size or not compressed_size or not raw_size:
            raise ValidationError(f"entry {index}: zero-sized field")
        if raw_size > 64 * 1024 * 1024:
            raise ValidationError(f"entry {index}: raw payload exceeds runtime bound")
        if offset != cursor:
            raise ValidationError(
                f"entry {index}: non-contiguous offset {offset} != {cursor}"
            )
        if offset + compressed_size > len(data):
            raise ValidationError(f"entry {index}: payload exceeds package")
        identity = (original_size, digest)
        if previous is not None and identity <= previous:
            raise ValidationError(f"entry {index}: index is not strictly sorted")
        previous = identity
        entries.append(
            {
                "index": index,
                "originalSize": original_size,
                "role": role,
                "roleName": ROLE_NAMES[role],
                "texture": texture,
                "sampler": sampler,
                "positionLocation": position_location,
                "normalLocation": normal_location,
                "protocolId": entry_protocol,
                "sourceHash": digest.hex(),
                "offset": offset,
                "compressedSize": compressed_size,
                "rawSize": raw_size,
            }
        )
        cursor = offset + compressed_size
    if cursor != len(data):
        raise ValidationError(f"{path}: trailing bytes after payload table")
    return data, entries


def validate(args: argparse.Namespace) -> dict:
    package_bytes, entries = parse_package(args.package)
    package_report = read_json(args.package_report)
    pair_report = read_json(args.pair_report)

    expected = {
        "magic": MAGIC.decode("ascii"),
        "pairs": 745,
        "entries": 857,
        "vertexEntries": 112,
        "fragmentEntries": 745,
    }
    actual = {
        "magic": package_report.get("magic"),
        "pairs": package_report.get("pairs"),
        "entries": package_report.get("entries"),
        "vertexEntries": package_report.get("vertexEntries"),
        "fragmentEntries": package_report.get("fragmentEntries"),
    }
    if actual != expected:
        raise ValidationError(f"package report counts differ: {actual} != {expected}")
    if package_report.get("packageSha256") != sha256_bytes(package_bytes):
        raise ValidationError("package SHA-256 differs from build report")
    if package_report.get("packageBytes") != len(package_bytes):
        raise ValidationError("package byte count differs from build report")
    if len(entries) != expected["entries"]:
        raise ValidationError(f"parsed {len(entries)} entries, expected {expected['entries']}")

    role_counts = Counter(entry["roleName"] for entry in entries)
    if role_counts != Counter({"vertex": 112, "fragment": 745}):
        raise ValidationError(f"unexpected role entries: {role_counts}")

    library_metadata = {
        (item["role"], item["sourceHash"]): item
        for item in package_report.get("libraries", [])
        if isinstance(item, dict)
    }
    if len(library_metadata) != len(entries):
        raise ValidationError("package report library table is incomplete")

    args.work_dir.mkdir(parents=True, exist_ok=True)
    patched_dir = args.work_dir / "patched"
    patched_dir.mkdir(exist_ok=True)
    by_identity: Dict[tuple[str, str], dict] = {}
    extracted_bytes = 0
    for entry in entries:
        key = (entry["roleName"], entry["sourceHash"])
        metadata = library_metadata.get(key)
        if metadata is None:
            raise ValidationError(f"missing library metadata for {key}")
        if metadata.get("originalSize") != entry["originalSize"]:
            raise ValidationError(f"original size mismatch for {key}")
        if metadata.get("rawSize") != entry["rawSize"]:
            raise ValidationError(f"patched raw size mismatch for {key}")
        compressed = package_bytes[
            entry["offset"] : entry["offset"] + entry["compressedSize"]
        ]
        try:
            payload = zlib.decompress(compressed)
        except zlib.error as error:
            raise ValidationError(f"zlib inflate failed for {key}: {error}") from error
        if len(payload) != entry["rawSize"]:
            raise ValidationError(f"inflated size mismatch for {key}")
        payload_hash = sha256_bytes(payload)
        if metadata.get("patchedSha256") != payload_hash:
            raise ValidationError(f"patched SHA-256 mismatch for {key}")

        original = args.original_dir / f"{entry['sourceHash']}.metallib"
        try:
            original_bytes = original.read_bytes()
        except OSError as error:
            raise ValidationError(f"cannot read original {original}: {error}") from error
        if len(original_bytes) != entry["originalSize"]:
            raise ValidationError(f"original size mismatch for {key}")
        if sha256_bytes(original_bytes) != entry["sourceHash"]:
            raise ValidationError(f"original SHA-256 mismatch for {key}")

        extracted = patched_dir / f"{entry['roleName']}-{entry['sourceHash']}.metallib"
        extracted.write_bytes(payload)
        entry["patchedPath"] = str(extracted)
        entry["patchedSha256"] = payload_hash
        by_identity[key] = entry
        extracted_bytes += len(payload)

    pairs = pair_report.get("pairs")
    if not isinstance(pairs, list) or len(pairs) != 745:
        raise ValidationError("pair report does not contain exactly 745 pairs")
    rows: List[dict] = []
    used_entries = set()
    seen_fragments = set()
    for index, pair in enumerate(pairs):
        if not isinstance(pair, dict) or pair.get("status") != "compiled":
            raise ValidationError(f"pair {index}: not compiled")
        vertex_hash = pair.get("vertex")
        fragment_hash = pair.get("fragment")
        if not isinstance(vertex_hash, str) or not isinstance(fragment_hash, str):
            raise ValidationError(f"pair {index}: malformed source hashes")
        vertex = by_identity.get(("vertex", vertex_hash))
        fragment = by_identity.get(("fragment", fragment_hash))
        if vertex is None or fragment is None:
            raise ValidationError(f"pair {index}: source library absent from package")
        if fragment_hash in seen_fragments:
            raise ValidationError(f"pair {index}: duplicate fragment library")
        seen_fragments.add(fragment_hash)
        used_entries.update({(vertex["roleName"], vertex["sourceHash"]),
                             (fragment["roleName"], fragment["sourceHash"])})
        rows.append(
            {
                "line": len(rows) + 2,
                "signature": f"{vertex_hash[:12]}:{fragment_hash[:12]}",
                "vertexPath": vertex["patchedPath"],
                "fragmentPath": fragment["patchedPath"],
                "texture": TEXTURE_SLOT,
                "sampler": SAMPLER_SLOT,
            }
        )
    if len(used_entries) != len(entries):
        missing = sorted(set(by_identity) - used_entries)
        raise ValidationError(f"package contains entries not used by report pairs: {missing[:4]}")

    tsv = args.work_dir / "variants.tsv"
    with tsv.open("w", encoding="utf-8") as stream:
        stream.write(
            "signature\tpatched_vertex_mtlb\tpatched_fragment_mtlb\t"
            "expected_texture_slot\texpected_sampler_slot\n"
        )
        for row in rows:
            stream.write(
                f"{row['signature']}\t{row['vertexPath']}\t{row['fragmentPath']}\t"
                f"{row['texture']}\t{row['sampler']}\n"
            )

    result = {
        "package": str(args.package),
        "packageBytes": len(package_bytes),
        "packageSha256": sha256_bytes(package_bytes),
        "entries": len(entries),
        "vertexEntries": role_counts["vertex"],
        "fragmentEntries": role_counts["fragment"],
        "extractedRawBytes": extracted_bytes,
        "pairs": len(rows),
        "allEntriesReferencedByPairs": True,
        "textureSlot": TEXTURE_SLOT,
        "samplerSlot": SAMPLER_SLOT,
        "positionLocation": POSITION_LOCATION,
        "normalLocation": NORMAL_LOCATION,
        "tsv": str(tsv),
    }
    args.report_out.write_text(
        json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(
        f"package-ok entries={len(entries)} vertex={role_counts['vertex']} "
        f"fragment={role_counts['fragment']} pairs={len(rows)} "
        f"bytes={len(package_bytes)} sha256={result['packageSha256']} tsv={tsv}"
    )
    return result


def parse_args(argv: Sequence[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Validate and extract a UFRSNW02 character snow shader package."
    )
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--package-report", type=Path, required=True)
    parser.add_argument("--pair-report", type=Path, required=True)
    parser.add_argument("--original-dir", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--report-out", type=Path, required=True)
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv or sys.argv[1:])
    try:
        validate(args)
    except ValidationError as error:
        print(f"FAIL character snow package: {error}", file=sys.stderr)
        return 65
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
