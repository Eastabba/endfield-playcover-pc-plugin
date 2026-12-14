#!/usr/bin/env python3
"""Assemble the verified CharacterNPR snow shader and texture package."""

import argparse
import hashlib
import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path
from typing import Dict, Iterable, List, Sequence, Tuple


MAGIC = b"UFRSNW02"
INDEX_BYTES = 72
ROLE_VERTEX = 1
ROLE_FRAGMENT = 2
TEXTURE_SLOT = 16
SAMPLER_SLOT = 2
POSITION_LOCATION = 10
NORMAL_LOCATION = 11


class BuildError(RuntimeError):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def locate(name: str) -> Path:
    result = subprocess.run(
        ["xcrun", "--find", name],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    path = Path(result.stdout.strip())
    if result.returncode != 0 or not path.is_file():
        raise BuildError(f"xcrun --find {name} failed: {result.stderr.strip()}")
    return path


def run(command: Sequence[str]) -> None:
    result = subprocess.run(
        list(command),
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
        timeout=180,
    )
    if result.returncode != 0:
        raise BuildError(
            f"{' '.join(command)} failed ({result.returncode}): "
            f"{result.stderr.strip()}"
        )


def protocol_id() -> int:
    value = (
        (TEXTURE_SLOT & 0xffff)
        | ((SAMPLER_SLOT & 0xffff) << 16)
        ^ ((POSITION_LOCATION & 0xffff) << 8)
        ^ ((NORMAL_LOCATION & 0xffff) << 24)
    )
    return value & 0xffffffff


def load_pairs(path: Path) -> List[Dict[str, object]]:
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise BuildError(f"cannot read pair report: {error}") from error
    pairs = document.get("pairs")
    if not isinstance(pairs, list):
        raise BuildError("pair report has no pairs array")
    compiled = [pair for pair in pairs if isinstance(pair, dict) and pair.get("status") == "compiled"]
    if len(compiled) != len(pairs):
        raise BuildError(f"pair report contains {len(pairs) - len(compiled)} non-compiled rows")
    if not compiled:
        raise BuildError("pair report contains no compiled pairs")
    return compiled


def role_key(pair: Dict[str, object], role: str) -> str:
    value = pair.get(role)
    if not isinstance(value, str) or len(value) != 64:
        raise BuildError(f"invalid {role} hash in pair report")
    return value


def role_bc_path(pair: Dict[str, object], role: str) -> Path:
    key = "vertexBc" if role == "vertex" else "fragmentBc"
    value = pair.get(key)
    if not isinstance(value, str):
        raise BuildError(f"pair report has no {key}")
    path = Path(value)
    if not path.is_file():
        raise BuildError(f"missing {key}: {path}")
    return path


def compile_role(
    metallib_tool: Path,
    source_hash: str,
    role: str,
    source_bc: Path,
    work_dir: Path,
) -> Path:
    role_dir = work_dir / role
    role_dir.mkdir(parents=True, exist_ok=True)
    patched_hash = sha256_file(source_bc)
    output = role_dir / f"{source_hash}-{patched_hash}.metallib"
    if output.is_file() and output.stat().st_size:
        return output
    run([str(metallib_tool), "-o", str(output), str(source_bc)])
    if not output.is_file() or not output.stat().st_size:
        raise BuildError(f"metallib produced no output for {role} {source_hash}")
    return output


def collect_entries(
    pairs: Sequence[Dict[str, object]],
    original_dir: Path,
    metallib_tool: Path,
    work_dir: Path,
) -> List[Dict[str, object]]:
    entries: Dict[Tuple[str, str], Dict[str, object]] = {}
    patched_by_role: Dict[Tuple[str, str], str] = {}
    for pair in pairs:
        for role, role_id in (("vertex", ROLE_VERTEX), ("fragment", ROLE_FRAGMENT)):
            source_hash = role_key(pair, role)
            key = (role, source_hash)
            patched_hash = sha256_file(role_bc_path(pair, role))
            previous_hash = patched_by_role.setdefault(key, patched_hash)
            if previous_hash != patched_hash:
                raise BuildError(
                    f"inconsistent patched {role} library for {source_hash}: "
                    f"{previous_hash} != {patched_hash}"
                )
            if key in entries:
                continue
            original = original_dir / f"{source_hash}.metallib"
            if not original.is_file():
                raise BuildError(f"missing original {role} library: {original}")
            actual_digest = sha256_file(original)
            if actual_digest != source_hash:
                raise BuildError(
                    f"original {role} digest mismatch: {source_hash} != {actual_digest}"
                )
            patched = compile_role(
                metallib_tool, source_hash, role, role_bc_path(pair, role), work_dir
            )
            entries[key] = {
                "originalSize": original.stat().st_size,
                "role": role_id,
                "roleName": role,
                "texture": TEXTURE_SLOT,
                "sampler": SAMPLER_SLOT,
                "positionLocation": POSITION_LOCATION,
                "normalLocation": NORMAL_LOCATION,
                "protocolId": protocol_id(),
                "digest": bytes.fromhex(source_hash),
                "sourceHash": source_hash,
                "payload": patched.read_bytes(),
                "patchedPath": str(patched),
            }
    result = sorted(
        entries.values(),
        key=lambda entry: (entry["originalSize"], entry["digest"]),
    )
    seen = {}
    for entry in result:
        key = (entry["originalSize"], entry["digest"])
        if key in seen:
            raise BuildError(
                f"duplicate library identity for roles {seen[key]} and {entry['roleName']}"
            )
        seen[key] = entry["roleName"]
    return result


def encode_package(entries: Sequence[Dict[str, object]]) -> Tuple[bytes, List[Dict[str, object]]]:
    header = MAGIC + struct.pack("<II", len(entries), 0)
    offset = len(header) + len(entries) * INDEX_BYTES
    index = bytearray()
    payload = bytearray()
    metadata: List[Dict[str, object]] = []
    for entry in entries:
        compressed = zlib.compress(entry["payload"], 9)
        row = struct.pack(
            "<IHHHHHHI32sQIII",
            entry["originalSize"],
            entry["role"],
            entry["texture"],
            entry["sampler"],
            entry["positionLocation"],
            entry["normalLocation"],
            0,
            entry["protocolId"],
            entry["digest"],
            offset,
            len(compressed),
            len(entry["payload"]),
            0,
        )
        if len(row) != INDEX_BYTES:
            raise BuildError(f"index row has {len(row)} bytes, expected {INDEX_BYTES}")
        index.extend(row)
        payload.extend(compressed)
        offset += len(compressed)
        metadata.append(
            {
                "sourceHash": entry["sourceHash"],
                "role": entry["roleName"],
                "originalSize": entry["originalSize"],
                "rawSize": len(entry["payload"]),
                "patchedSha256": sha256_bytes(entry["payload"]),
                "compressedSize": len(compressed),
                "patchedPath": entry["patchedPath"],
            }
        )
    package = header + bytes(index) + bytes(payload)
    if len(package) != offset:
        raise BuildError(
            f"package length mismatch: encoded={len(package)} expected={offset}"
        )
    return package, metadata


def assembly_source(binary_name: str) -> str:
    return (
        "// Generated by tools/build_character_snow_package.py. Do not edit.\n"
        "// Assemble with the repository root as the working directory.\n"
        ".section __DATA_CONST,__ufrsnowshaders,regular,no_dead_strip\n"
        ".p2align 6\n"
        ".globl _ufr_character_snow_shader_package_begin\n"
        ".globl _ufr_character_snow_shader_package_end\n"
        ".private_extern _ufr_character_snow_shader_package_begin\n"
        ".private_extern _ufr_character_snow_shader_package_end\n"
        "_ufr_character_snow_shader_package_begin:\n"
        f'.incbin "{binary_name}"\n'
        "_ufr_character_snow_shader_package_end:\n"
    )


def parse_args(argv: Sequence[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build UFRSNW02 character snow shader package."
    )
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--original-dir", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=Path("UFRCharacterSnowShaders.bin"))
    parser.add_argument("--assembly", type=Path, default=Path("UFRCharacterSnowShaders.S"))
    parser.add_argument("--report-out", type=Path, default=Path("/tmp/ufr-character-snow-package.json"))
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv or sys.argv[1:])
    pairs = load_pairs(args.report)
    args.work_dir.mkdir(parents=True, exist_ok=True)
    entries = collect_entries(
        pairs, args.original_dir, locate("metallib"), args.work_dir
    )
    package, metadata = encode_package(entries)
    args.output.write_bytes(package)
    args.assembly.write_text(assembly_source(args.output.name), encoding="utf-8")
    by_role = {
        role: sum(1 for entry in entries if entry["roleName"] == role)
        for role in ("vertex", "fragment")
    }
    raw_bytes = sum(entry["rawSize"] for entry in metadata)
    compressed_bytes = sum(entry["compressedSize"] for entry in metadata)
    report = {
        "magic": MAGIC.decode("ascii"),
        "pairs": len(pairs),
        "entries": len(entries),
        "vertexEntries": by_role["vertex"],
        "fragmentEntries": by_role["fragment"],
        "packageBytes": len(package),
        "indexBytes": 16 + len(entries) * INDEX_BYTES,
        "rawBytes": raw_bytes,
        "compressedBytes": compressed_bytes,
        "packageSha256": sha256_bytes(package),
        "assembly": str(args.assembly),
        "output": str(args.output),
        "libraries": sorted(metadata, key=lambda item: (item["role"], item["sourceHash"])),
    }
    args.report_out.write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    print(
        f"package: pairs={len(pairs)} entries={len(entries)} "
        f"vertex={by_role['vertex']} fragment={by_role['fragment']} "
        f"bytes={len(package)} raw={raw_bytes} compressed={compressed_bytes} "
        f"sha256={report['packageSha256']} output={args.output} report={args.report_out}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
