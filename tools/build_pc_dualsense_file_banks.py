#!/usr/bin/env python3
"""Build the host-compatible PC file-bank table and its iOS Init runtime bank.

The committed 1834-bank blob is an immutable prefix. This tool verifies that
prefix, builds a v150 0x50c63a23 runtime Init bank from the read-only PC and iOS
packages, and appends only the ten approved PC bus payloads. The iOS
No_Output speaker bus and every non-HIRC section remain byte-exact.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct

import build_pc_dualsense_content as content


ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = ROOT / "validation/20261018-dualsense-pcm/pc-content"
BASE_MANIFEST = EVIDENCE / "base-pc-file-bank-manifest.json"
BASE_BLOB = ROOT / "UFRDualSensePCFileBanks.bin"
FINAL_MANIFEST = EVIDENCE / "pc-file-bank-manifest.json"
INIT_MANIFEST = EVIDENCE / "init-bank-manifest.json"

DEFAULT_PC_ROOT = Path(os.environ.get(
    "ENDFIELD_PC_DIR", Path.home() / "Games/Arknights Endfield"))
DEFAULT_IOS_APP = Path.home() / "Library/Containers/io.playcover.PlayCover/Applications/" \
    "com.gryphline.endfield.ios.app"
DEFAULT_IOS_DOCUMENTS = Path.home() / "Library/Containers/com.gryphline.endfield.ios/Data/Documents"

BASE_BANK_COUNT = 1834
FINAL_BANK_COUNT = 1835
INIT_BANK_ID = 0x50C63A23
MOTION_ROOT_ID = 0x44ECA6CD
MOTION_CHILD_ID = 0x78EB87F0
SPEAKER_BUS_ID = 0x4F89FAA7
TOUCH_BUS_ID = 0xD52A4A8D
SYSTEM_BUS_ID = 0x4A8DDF5D
MOTION_BUS_IDS = (
    0x0D2CCCAA,
    0x2E85D0BE,
    0x639BD07B,
    0x752D301B,
    0x7AC758C8,
    0xA5C1977C,
    0xC1873270,
    0xF09D1DED,
    0xF74DB46D,
)
PC_REPLACEMENT_BUS_IDS = MOTION_BUS_IDS + (TOUCH_BUS_ID,)
GROUPS = ("initial", "audit", "main")

INIT_PACKAGE_SPECS = {
    "pc": {
        "platform": "pc",
        "group": "initial",
        "relative": "07A1BB91/B62A653FA80ABB77F998BDB13476CF59.chk",
        "bytes": 100412,
        "sha256": "0bd2e09979e184d4857f27d68275338c666a86830b7cf5d1cb50c569c437d65e",
        "bank_offset": 0x60F0,
        "bank_bytes": 75596,
        "bank_sha256": "f16576179c44d8d54208b9339a80da2ab0dd3855e87e1a36a7bb88bea3ee0080",
    },
    "ios": {
        "platform": "ios",
        "group": "initial",
        "relative": "07A1BB91/1ECB8B66C1CFFAFC0592888242CA7564.chk",
        "bytes": 99058,
        "sha256": "d42c9c5c2f43188c841e875b76055f1795a33602a17f33949b38047f15cf01f8",
        "bank_offset": 0x60EC,
        "bank_bytes": 74246,
        "bank_sha256": "83e379e9a62a12d0980e111627edcbda7c47a9cad2d44d9087a0cbb684ac7506",
    },
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def digest(value):
    return "{" + ",".join("0x" + value[index : index + 2] for index in range(0, 64, 2)) + "}"


def load_json(path):
    return json.loads(path.read_bytes())


def verify_package(path, source):
    raw = path.read_bytes()
    expected_bytes = source["bytes"] if "bytes" in source else source["size"]
    if len(raw) != expected_bytes or sha(raw) != source["sha256"]:
        raise ValueError(f"Source package changed: {path}")
    return raw


def load_base_snapshot():
    manifest = load_json(BASE_MANIFEST)
    current = BASE_BLOB.read_bytes()
    if manifest.get("schema") != 1:
        raise ValueError("Unexpected base bank manifest schema")
    base_bytes = manifest["blob_bytes"]
    if base_bytes > len(current):
        raise ValueError("Current bank blob is shorter than its base snapshot")
    base_blob = current[:base_bytes]
    if sha(base_blob) != manifest["blob_sha256"]:
        raise ValueError("Current bank blob does not preserve the 1834-bank base")
    banks = manifest["banks"]
    bank_ids = [bank["id"] for bank in banks]
    if len(banks) != BASE_BANK_COUNT or len(set(bank_ids)) != BASE_BANK_COUNT:
        raise ValueError("Base bank count or identity changed")
    if bank_ids != sorted(bank_ids):
        raise ValueError("Base bank table is no longer sorted by ID")
    for bank in banks:
        start = bank["pc_offset"]
        end = start + bank["pc_size"]
        if start < 0 or end > base_bytes:
            raise ValueError("Base bank lies outside the immutable blob prefix")
        if sha(base_blob[start:end]) != bank["pc_sha256"]:
            raise ValueError(f"Base bank changed: {bank['id']:08x}")
        if content.u32(base_blob, start + 12) != bank["id"]:
            raise ValueError(f"Base bank ID differs at its blob offset: {bank['id']:08x}")
        if content.u32(base_blob, start + 28) != bank["type"]:
            raise ValueError(f"Base bank type differs at its blob offset: {bank['id']:08x}")
    return manifest, base_blob


def load_motion_bank(path, source):
    raw = verify_package(path, source)
    banks = content.package_banks(raw)
    if INIT_BANK_ID not in banks:
        raise ValueError(f"Init bank {INIT_BANK_ID:08x} is absent from {path}")
    bank = banks[INIT_BANK_ID]
    if bank["package_offset"] != source["bank_offset"]:
        raise ValueError(f"Init package offset changed: {path}")
    if len(bank["data"]) != source["bank_bytes"] or sha(bank["data"]) != source["bank_sha256"]:
        raise ValueError(f"Init bank identity changed: {path}")
    return raw, bank["data"], bank["package_offset"]


def validate_bus_replacements(entries):
    expected = set(PC_REPLACEMENT_BUS_IDS)
    identities = []
    for entry in entries:
        if not isinstance(entry, dict):
            raise ValueError("Bus replacement must be an object")
        object_type = entry.get("type")
        object_id = entry.get("object_id")
        if object_type != 8 or not isinstance(object_id, int):
            raise ValueError("Only exact type=8 bus object IDs may be replaced")
        identities.append((object_type, object_id))
    if len(identities) != len(set(identities)):
        raise ValueError("Duplicate bus replacement")
    if set(identities) != {(8, object_id) for object_id in expected}:
        missing = sorted(object_id for object_id in expected if (8, object_id) not in identities)
        extra = sorted(set(identities) - {(8, object_id) for object_id in expected})
        raise ValueError(
            f"Incomplete or unexpected bus replacements: missing={missing!r} extra={extra!r}"
        )
    return {(object_type, object_id) for object_type, object_id in identities}


def default_bus_replacements():
    return [
        {"type": 8, "object_id": object_id}
        for object_id in PC_REPLACEMENT_BUS_IDS
    ]


def bank_sections(data):
    result = []
    pos = 0
    while pos < len(data):
        if pos + 8 > len(data):
            raise ValueError("Truncated bank section header")
        tag = data[pos : pos + 4]
        size = content.u32(data, pos + 4)
        end = pos + 8 + size
        if end > len(data):
            raise ValueError("Truncated bank section")
        result.append((tag, pos, end))
        pos = end
    if pos != len(data):
        raise ValueError("Bank sections do not consume the complete file")
    return result


def verify_motion_bus_relationships(ios_objects, pc_objects):
    required_keys = [
        (8, MOTION_ROOT_ID),
        (8, MOTION_CHILD_ID),
        (8, SPEAKER_BUS_ID),
        (8, SYSTEM_BUS_ID),
        *((8, object_id) for object_id in PC_REPLACEMENT_BUS_IDS),
    ]
    for key in required_keys:
        if key not in ios_objects or key not in pc_objects:
            raise ValueError(f"Required Init bus is absent: {key[1]:08x}")
    root = ios_objects[8, MOTION_ROOT_ID]["payload"]
    child = ios_objects[8, MOTION_CHILD_ID]["payload"]
    if content.u32(root, 0) != 0 or content.u32(root, 4) != MOTION_ROOT_ID:
        raise ValueError("iOS Motion root is not the expected top-level ShareSet bus")
    if content.u32(child, 0) != MOTION_ROOT_ID:
        raise ValueError("iOS Motion child no longer routes to the Motion root")
    for object_id in MOTION_BUS_IDS:
        payload = ios_objects[8, object_id]["payload"]
        if content.u32(payload, 0) != MOTION_CHILD_ID:
            raise ValueError(f"Motion bus {object_id:08x} has an unexpected parent")
    touch = ios_objects[8, TOUCH_BUS_ID]["payload"]
    if content.u32(touch, 0) != MOTION_CHILD_ID:
        raise ValueError("Touch controller bus is not attached to the Motion hierarchy")
    speaker = ios_objects[8, SPEAKER_BUS_ID]["payload"]
    if content.u32(speaker, 0) != 0 or content.u32(speaker, 4) != 0x8A218EF8:
        raise ValueError("iOS speaker bus no longer binds No_Output ShareSet 0x8a218ef8")
    if content.u32(ios_objects[8, SYSTEM_BUS_ID]["payload"], 0) != 0x05174939:
        raise ValueError("iOS system bus parent changed")


def replace_init_hirc(ios_bank, pc_bank, entries):
    approved = validate_bus_replacements(entries)
    ios_objects = content.bank_objects(ios_bank)
    pc_objects = content.bank_objects(pc_bank)
    verify_motion_bus_relationships(ios_objects, pc_objects)
    result = bytearray()
    saw_hirc = False
    for tag, start, end in bank_sections(ios_bank):
        if tag != b"HIRC":
            result.extend(ios_bank[start:end])
            continue
        if saw_hirc:
            raise ValueError("Multiple HIRC sections are not supported")
        saw_hirc = True
        payload = bytearray(ios_bank[start + 8 : start + 12])
        record = start + 12
        for _ in range(content.u32(ios_bank, start + 8)):
            if record + 9 > end:
                raise ValueError("Truncated HIRC record")
            object_type, length, object_id = struct.unpack_from("<BII", ios_bank, record)
            stop = record + 5 + length
            if length < 4 or stop > end:
                raise ValueError("Invalid iOS HIRC record size")
            key = object_type, object_id
            if key in approved:
                target = pc_objects[key]["payload"]
                payload.extend(struct.pack("<BII", object_type, len(target) + 4, object_id))
                payload.extend(target)
            else:
                payload.extend(ios_bank[record:stop])
            record = stop
        if record != end:
            raise ValueError("Unexpected HIRC trailing bytes")
        result.extend(b"HIRC")
        result.extend(struct.pack("<I", len(payload)))
        result.extend(payload)
    if not saw_hirc:
        raise ValueError("Init bank has no HIRC section")

    runtime = bytes(result)
    runtime_objects = content.bank_objects(runtime)
    if set(runtime_objects) != set(ios_objects):
        raise ValueError("Init runtime changed unapproved object identities")
    for key, original in ios_objects.items():
        expected = pc_objects[key]["payload"] if key in approved else original["payload"]
        if runtime_objects[key]["payload"] != expected:
            raise ValueError(f"Init runtime payload differs for {key[0]}/{key[1]:08x}")
    ios_non_hirc = [
        (tag, ios_bank[start:end])
        for tag, start, end in bank_sections(ios_bank)
        if tag != b"HIRC"
    ]
    runtime_non_hirc = [
        (tag, runtime[start:end])
        for tag, start, end in bank_sections(runtime)
        if tag != b"HIRC"
    ]
    if ios_non_hirc != runtime_non_hirc:
        raise ValueError("Init build changed a non-HIRC section")
    if any(tag in (b"DIDX", b"DATA") for tag, _, _ in bank_sections(runtime)):
        raise ValueError("Init runtime contains a WEM dependency")
    return runtime


def selected_bus_evidence(ios_objects, pc_objects):
    replacements = []
    for object_id in PC_REPLACEMENT_BUS_IDS:
        key = 8, object_id
        ios_payload = ios_objects[key]["payload"]
        pc_payload = pc_objects[key]["payload"]
        if ios_payload == pc_payload:
            raise ValueError(f"Approved PC bus payload is unchanged: {object_id:08x}")
        replacements.append(
            {
                "type": 8,
                "object_id": f"{object_id:08x}",
                "kind": (
                    "pc_motion_bus_unmuted"
                    if object_id in MOTION_BUS_IDS
                    else "pc_touchscreen_mute"
                ),
                "runtime_source": "pc",
                "ios_payload_hex": ios_payload.hex(),
                "ios_payload_size": len(ios_payload),
                "ios_payload_sha256": sha(ios_payload),
                "pc_payload_hex": pc_payload.hex(),
                "pc_payload_size": len(pc_payload),
                "pc_payload_sha256": sha(pc_payload),
                "runtime_payload_size": len(pc_payload),
                "runtime_payload_sha256": sha(pc_payload),
                "changed": True,
            }
        )
    speaker = ios_objects[8, SPEAKER_BUS_ID]["payload"]
    pc_speaker = pc_objects[8, SPEAKER_BUS_ID]["payload"]
    preserved = [
        {
            "type": 8,
            "object_id": f"{SPEAKER_BUS_ID:08x}",
            "kind": "ios_no_output_speaker_bus_preserved",
            "runtime_source": "ios",
            "ios_payload_hex": speaker.hex(),
            "ios_payload_size": len(speaker),
            "ios_payload_sha256": sha(speaker),
            "pc_payload_hex": pc_speaker.hex(),
            "pc_payload_size": len(pc_speaker),
            "pc_payload_sha256": sha(pc_speaker),
            "runtime_payload_size": len(speaker),
            "runtime_payload_sha256": sha(speaker),
            "changed": False,
        }
    ]
    return replacements, preserved


def section_evidence(bank):
    return [
        {
            "tag": tag.decode("ascii"),
            "bytes": end - start,
            "start": start,
            "sha256": sha(bank[start:end]),
        }
        for tag, start, end in bank_sections(bank)
    ]


def resolve_init_paths(pc_root, ios_app, pc_package=None, ios_package=None):
    return {
        "pc": pc_package
        or pc_root / "Endfield_Data/StreamingAssets/VFS" / INIT_PACKAGE_SPECS["pc"]["relative"],
        "ios": ios_package
        or ios_app / "Data/Raw/VFS" / INIT_PACKAGE_SPECS["ios"]["relative"],
    }


def verify_base_inputs(base_manifest, ios_app, ios_documents):
    inputs = []
    package_by_group = {
        group: base_manifest["packages"][index]
        for index, group in enumerate(GROUPS)
    }
    for group in GROUPS:
        package = package_by_group[group]
        root = ios_documents / "VFS" if package["documents"] else ios_app / "Data/Raw/VFS"
        path = root / package["relative"]
        verify_package(path, package)
        inputs.append(
            {
                "platform": "ios",
                "group": group,
                "path": str(path),
                "bytes": package["size"],
                "sha256": package["sha256"],
            }
        )
    return inputs


def render_header(banks, packages, blob_bytes):
    lines = [
        "#pragma once",
        "// Generated by tools/build_pc_dualsense_file_banks.py. Do not edit.",
        "#include <algorithm>",
        "#include <cstddef>",
        "#include <cstdint>",
        'extern "C" const uint8_t ufr_pc_file_bank_blob[];',
        "namespace ufrpcfilebank {",
        "struct Bank { uint32_t id, type, group, iosOffset, iosSize, pcOffset, pcSize, changes; uint8_t iosSHA[32], pcSHA[32]; };",
        "struct Package { const char* relative; uint64_t size; bool documents; uint8_t sha[32]; };",
        "inline constexpr Package kPackages[] = {",
    ]
    for package in packages:
        lines.append(
            '    {"'
            + package["relative"]
            + '",'
            + str(package["size"])
            + ","
            + str(package["documents"]).lower()
            + ","
            + digest(package["sha256"])
            + "},"
        )
    lines.extend(
        [
            "};",
            f"inline constexpr size_t kBlobSize = {blob_bytes};",
            "inline constexpr Bank kBanks[] = {",
        ]
    )
    for bank in banks:
        values = [f'0x{bank["id"]:08x}u'] + [
            str(bank[field]) + "u"
            for field in (
                "type",
                "group",
                "ios_offset",
                "ios_size",
                "pc_offset",
                "pc_size",
                "changes",
            )
        ]
        lines.append(
            "    {"
            + ",".join(values)
            + ","
            + digest(bank["ios_sha256"])
            + ","
            + digest(bank["pc_sha256"])
            + "},"
        )
    lines.extend(
        [
            "};",
            "inline constexpr size_t kBankCount = sizeof(kBanks)/sizeof(kBanks[0]);",
            "inline const Bank* find(uint32_t id) {",
            "    const auto* end=kBanks+kBankCount;",
            "    const auto* bank=std::lower_bound(kBanks,end,id,[](const Bank& b,uint32_t key){return b.id<key;});",
            "    return bank!=end && bank->id==id?bank:nullptr;",
            "}",
            "} // namespace ufrpcfilebank",
            "",
        ]
    )
    return "\n".join(lines).encode()


def build_outputs(
    pc_root=DEFAULT_PC_ROOT,
    ios_app=DEFAULT_IOS_APP,
    ios_documents=DEFAULT_IOS_DOCUMENTS,
    pc_package=None,
    ios_package=None,
):
    base_manifest, base_blob = load_base_snapshot()
    source_paths = resolve_init_paths(pc_root, ios_app, pc_package, ios_package)
    pc_raw, pc_bank, pc_offset = load_motion_bank(
        source_paths["pc"], INIT_PACKAGE_SPECS["pc"]
    )
    ios_raw, ios_bank, ios_offset = load_motion_bank(
        source_paths["ios"], INIT_PACKAGE_SPECS["ios"]
    )
    if content.u32(pc_bank, 28) != content.u32(ios_bank, 28):
        raise ValueError("PC/iOS Init bank types differ")
    runtime_bank = replace_init_hirc(ios_bank, pc_bank, default_bus_replacements())

    blob = bytearray(base_blob)
    init_offset = (len(blob) + 63) & ~63
    blob.extend(bytes(init_offset - len(blob)))
    blob.extend(runtime_bank)
    blob.extend(bytes((-len(blob)) % 64))

    init_entry = {
        "id": INIT_BANK_ID,
        "type": content.u32(runtime_bank, 28),
        "group": GROUPS.index("initial"),
        "ios_offset": ios_offset,
        "ios_size": len(ios_bank),
        "ios_sha256": sha(ios_bank),
        "pc_offset": init_offset,
        "pc_size": len(runtime_bank),
        "pc_original_sha256": sha(pc_bank),
        "pc_sha256": sha(runtime_bank),
        "changes": len(PC_REPLACEMENT_BUS_IDS),
        "transport_changes": 0,
    }
    final_banks = sorted(
        base_manifest["banks"] + [init_entry],
        key=lambda bank: bank["id"],
    )
    if (
        len(final_banks) != FINAL_BANK_COUNT
        or len({bank["id"] for bank in final_banks}) != FINAL_BANK_COUNT
        or blob[: len(base_blob)] != base_blob
    ):
        raise ValueError("Final 1835-bank table changed the preserved base scope")

    ios_objects = content.bank_objects(ios_bank)
    pc_objects = content.bank_objects(pc_bank)
    runtime_objects = content.bank_objects(runtime_bank)
    replacement_buses, preserved_buses = selected_bus_evidence(ios_objects, pc_objects)
    init_inputs = [
        {
            "platform": "pc",
            "group": "initial",
            "path": str(source_paths["pc"]),
            "bytes": len(pc_raw),
            "sha256": sha(pc_raw),
            "bank_offset": pc_offset,
            "bank_bytes": len(pc_bank),
            "bank_sha256": sha(pc_bank),
        },
        {
            "platform": "ios",
            "group": "initial",
            "path": str(source_paths["ios"]),
            "bytes": len(ios_raw),
            "sha256": sha(ios_raw),
            "bank_offset": ios_offset,
            "bank_bytes": len(ios_bank),
            "bank_sha256": sha(ios_bank),
        },
    ]
    base_inputs = verify_base_inputs(base_manifest, ios_app, ios_documents)
    init_evidence = {
        "schema": 1,
        "bank_id": f"{INIT_BANK_ID:08x}",
        "bank_version": 150,
        "inputs": init_inputs,
        "source_sections": {
            "pc": section_evidence(pc_bank),
            "ios": section_evidence(ios_bank),
        },
        "selection_rule": {
            "runtime_base": "iOS Init",
            "replacements": "Exactly ten common type=8 buses: nine Motion buses use PC payloads, 0xd52a4a8d uses the PC touchscreen-muted payload.",
            "preserved": "0x4f89faa7 retains the iOS No_Output payload. All other objects and BKHD/INIT/STMG/ENVS/PLAT sections retain iOS bytes.",
        },
        "replacement_buses": replacement_buses,
        "preserved_buses": preserved_buses,
        "untouched_differing_buses": [
            {
                "object_id": f"{SYSTEM_BUS_ID:08x}",
                "runtime_source": "ios",
                "ios_payload_sha256": sha(ios_objects[8, SYSTEM_BUS_ID]["payload"]),
                "pc_payload_sha256": sha(pc_objects[8, SYSTEM_BUS_ID]["payload"]),
            }
        ],
        "runtime": {
            "bytes": len(runtime_bank),
            "sha256": sha(runtime_bank),
            "sections": section_evidence(runtime_bank),
            "object_records": len(runtime_objects),
            "type8_bus_records": sum(
                object_type == 8 for object_type, _ in runtime_objects
            ),
            "pc_bus_payload_replacements": len(PC_REPLACEMENT_BUS_IDS),
            "motion_bus_replacements": len(MOTION_BUS_IDS),
            "touchscreen_bus_replacements": 1,
            "ios_no_output_bus_preserved": True,
            "non_hirc_sections_preserved": True,
            "unselected_object_payloads_preserved": True,
            "wem_dependency_sections": [
                tag
                for tag, _, _ in bank_sections(runtime_bank)
                if tag in (b"DIDX", b"DATA")
            ],
            "embedded_media_sections": 0,
        },
    }
    final_manifest = {
        "schema": 3,
        "summary": {
            "banks": len(final_banks),
            "blob_bytes": len(blob),
            "blob_sha256": sha(blob),
            "base_banks_preserved": BASE_BANK_COUNT,
            "init_banks_added": 1,
            "init_pc_bus_replacements": len(PC_REPLACEMENT_BUS_IDS),
            "init_motion_bus_replacements": len(MOTION_BUS_IDS),
            "init_touchscreen_bus_replacements": 1,
            "init_ios_no_output_bus_preserved": True,
            "init_wem_dependencies": 0,
        },
        "base": {
            "manifest": str(BASE_MANIFEST.relative_to(ROOT)),
            "blob_bytes": len(base_blob),
            "blob_sha256": sha(base_blob),
            "banks": BASE_BANK_COUNT,
        },
        "inputs": [*init_inputs, *base_inputs[1:]],
        "packages": base_manifest["packages"],
        "banks": final_banks,
    }
    header = render_header(final_banks, base_manifest["packages"], len(blob))
    assembly = "\n".join(
        [
            "// Generated by tools/build_pc_dualsense_file_banks.py. Do not edit.",
            ".section __DATA_CONST,__ufrpcbanks,regular,no_dead_strip",
            ".p2align 6",
            ".globl _ufr_pc_file_bank_blob",
            ".private_extern _ufr_pc_file_bank_blob",
            "_ufr_pc_file_bank_blob:",
            '.incbin "UFRDualSensePCFileBanks.bin"',
            "",
        ]
    )
    outputs = {
        ROOT / "UFRDualSensePCFileBanks.hpp": header,
        ROOT / "UFRDualSensePCFileBanks.S": assembly.encode(),
        ROOT / "UFRDualSensePCFileBanks.bin": bytes(blob),
        FINAL_MANIFEST: (
            json.dumps(final_manifest, ensure_ascii=False, indent=2) + "\n"
        ).encode(),
        INIT_MANIFEST: (
            json.dumps(init_evidence, ensure_ascii=False, indent=2) + "\n"
        ).encode(),
    }
    return outputs, {
        "bank_count": len(final_banks),
        "init_offset": init_offset,
        "init_bytes": len(runtime_bank),
        "blob_bytes": len(blob),
        "blob_sha256": sha(blob),
    }


def build(
    pc_root=DEFAULT_PC_ROOT,
    ios_app=DEFAULT_IOS_APP,
    ios_documents=DEFAULT_IOS_DOCUMENTS,
    pc_package=None,
    ios_package=None,
):
    outputs, _ = build_outputs(
        pc_root,
        ios_app,
        ios_documents,
        pc_package,
        ios_package,
    )
    return outputs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pc-root", type=Path, default=DEFAULT_PC_ROOT)
    parser.add_argument("--ios-app", type=Path, default=DEFAULT_IOS_APP)
    parser.add_argument("--ios-documents", type=Path, default=DEFAULT_IOS_DOCUMENTS)
    parser.add_argument("--pc-package", type=Path)
    parser.add_argument("--ios-package", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    outputs, summary = build_outputs(
        args.pc_root,
        args.ios_app,
        args.ios_documents,
        args.pc_package,
        args.ios_package,
    )
    for path, data in outputs.items():
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                raise SystemExit(f"Generated file differs: {path}")
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    action = "Verified deterministic outputs" if args.check else "Generated outputs"
    print(
        f"PASS: {action}; {summary['bank_count']} banks; "
        f"Init 0x{INIT_BANK_ID:08x} at {summary['init_offset']} "
        f"({summary['init_bytes']} bytes); blob {summary['blob_bytes']} bytes "
        f"sha256={summary['blob_sha256']}; 10 PC type=8 bus payloads; "
        "iOS No_Output preserved; no WEM dependencies"
    )


if __name__ == "__main__":
    main()
