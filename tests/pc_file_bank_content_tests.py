#!/usr/bin/env python3
"""Independently verify the 1835-bank blob and all Init bus substitutions."""
from __future__ import annotations

import hashlib
from pathlib import Path
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_pc_dualsense_content as content
import build_pc_dualsense_file_banks as builder


def check(condition, message):
    if not condition:
        raise SystemExit(f"FAIL: {message}")


def expect_error(call, text):
    try:
        call()
    except ValueError as error:
        check(text in str(error), f"unexpected rejection reason: {error}")
        return
    raise SystemExit(f"FAIL: expected rejection containing {text!r}")


def load_init_banks():
    paths = builder.resolve_init_paths(
        builder.DEFAULT_PC_ROOT,
        builder.DEFAULT_IOS_APP,
    )
    pc_raw, pc_bank, pc_offset = builder.load_motion_bank(
        paths["pc"],
        builder.INIT_PACKAGE_SPECS["pc"],
    )
    ios_raw, ios_bank, ios_offset = builder.load_motion_bank(
        paths["ios"],
        builder.INIT_PACKAGE_SPECS["ios"],
    )
    return {
        "paths": paths,
        "pc_raw": pc_raw,
        "ios_raw": ios_raw,
        "pc": pc_bank,
        "ios": ios_bank,
        "pc_offset": pc_offset,
        "ios_offset": ios_offset,
    }


def test_wrong_source_sha_rejected(sources):
    source = builder.INIT_PACKAGE_SPECS["pc"]
    raw = sources["pc_raw"]
    with tempfile.TemporaryDirectory(prefix="ufr-init-sha-") as temporary:
        path = Path(temporary) / "changed.chk"
        changed = bytearray(raw)
        changed[0] ^= 1
        path.write_bytes(changed)
        expect_error(
            lambda: builder.verify_package(path, source),
            "Source package changed",
        )


def test_duplicate_and_wrong_replacements_rejected(sources):
    entries = builder.default_bus_replacements()
    expect_error(
        lambda: builder.replace_init_hirc(
            sources["ios"],
            sources["pc"],
            entries + [entries[0]],
        ),
        "Duplicate bus replacement",
    )
    expect_error(
        lambda: builder.replace_init_hirc(
            sources["ios"],
            sources["pc"],
            entries[:-1],
        ),
        "Incomplete or unexpected bus replacements",
    )
    wrong = [dict(entry) for entry in entries]
    wrong[0]["type"] = 21
    expect_error(
        lambda: builder.replace_init_hirc(sources["ios"], sources["pc"], wrong),
        "Only exact type=8",
    )


def test_generated_content(sources):
    base = builder.load_json(builder.BASE_MANIFEST)
    final = builder.load_json(builder.FINAL_MANIFEST)
    init_manifest = builder.load_json(builder.INIT_MANIFEST)
    blob = builder.BASE_BLOB.read_bytes()
    base_blob = blob[: base["blob_bytes"]]
    check(
        hashlib.sha256(base_blob).hexdigest() == base["blob_sha256"],
        "the final blob no longer preserves the exact 1834-bank baseline prefix",
    )
    check(
        final["banks"] == sorted(final["banks"], key=lambda bank: bank["id"]),
        "the generated bank table is not sorted for runtime lookup",
    )
    check(
        [bank for bank in final["banks"] if bank["id"] != builder.INIT_BANK_ID]
        == base["banks"],
        "existing bank records changed or lost their relative order",
    )
    check(
        len(final["banks"]) == builder.FINAL_BANK_COUNT
        and len({bank["id"] for bank in final["banks"]})
        == builder.FINAL_BANK_COUNT,
        "the final table is not exactly 1835 unique banks",
    )
    init_entry = next(
        bank for bank in final["banks"] if bank["id"] == builder.INIT_BANK_ID
    )
    runtime = blob[
        init_entry["pc_offset"] : init_entry["pc_offset"] + init_entry["pc_size"]
    ]
    check(
        init_entry["pc_offset"] % 64 == 0 and len(blob) % 64 == 0,
        "the Init bank or final blob is not aligned to the assembly contract",
    )
    check(
        init_entry["type"] == content.u32(runtime, 28),
        "the Init table type differs from its BKHD header",
    )
    check(
        len(blob) == final["summary"]["blob_bytes"]
        and hashlib.sha256(blob).hexdigest() == final["summary"]["blob_sha256"],
        "the final blob size or SHA differs from its manifest",
    )
    check(
        hashlib.sha256(runtime).hexdigest()
        == init_entry["pc_sha256"]
        == init_manifest["runtime"]["sha256"],
        "the generated Init bank SHA differs from its manifests",
    )
    for bank in base["banks"]:
        start = bank["pc_offset"]
        end = start + bank["pc_size"]
        check(
            blob[start:end] == base_blob[start:end],
            f"existing bank bytes changed at {bank['id']:08x}",
        )

    ios_objects = content.bank_objects(sources["ios"])
    pc_objects = content.bank_objects(sources["pc"])
    runtime_objects = content.bank_objects(runtime)
    check(
        set(runtime_objects) == set(ios_objects),
        "Init changed host object identities",
    )
    for object_id in builder.PC_REPLACEMENT_BUS_IDS:
        check(
            runtime_objects[8, object_id]["payload"]
            == pc_objects[8, object_id]["payload"],
            f"PC bus payload is missing for {object_id:08x}",
        )
    check(
        runtime_objects[8, builder.SPEAKER_BUS_ID]["payload"]
        == ios_objects[8, builder.SPEAKER_BUS_ID]["payload"],
        "speaker bus no longer preserves the iOS No_Output payload",
    )
    for key, original in ios_objects.items():
        if key[0] == 8 and key[1] in builder.PC_REPLACEMENT_BUS_IDS:
            continue
        check(
            runtime_objects[key]["payload"] == original["payload"],
            f"unselected Init payload changed for type={key[0]} id={key[1]:08x}",
        )

    ios_non_hirc = [
        (tag, sources["ios"][start:end])
        for tag, start, end in builder.bank_sections(sources["ios"])
        if tag != b"HIRC"
    ]
    runtime_non_hirc = [
        (tag, runtime[start:end])
        for tag, start, end in builder.bank_sections(runtime)
        if tag != b"HIRC"
    ]
    check(
        ios_non_hirc == runtime_non_hirc,
        "a non-HIRC Init section changed",
    )
    runtime_tags = [
        tag for tag, _, _ in builder.bank_sections(runtime)
    ]
    check(
        b"DIDX" not in runtime_tags and b"DATA" not in runtime_tags,
        "Init contains a WEM dependency",
    )
    check(
        init_manifest["runtime"]["wem_dependency_sections"] == []
        and final["summary"]["init_wem_dependencies"] == 0,
        "manifest does not prove the Init bank is WEM-free",
    )
    check(
        init_manifest["runtime"]["motion_bus_replacements"] == 9
        and init_manifest["runtime"]["touchscreen_bus_replacements"] == 1
        and init_manifest["runtime"]["ios_no_output_bus_preserved"],
        "Init selection summary differs from the audited 9/1/1 rule",
    )
    check(
        len(init_manifest["replacement_buses"]) == 10
        and len(init_manifest["preserved_buses"]) == 1
        and init_manifest["preserved_buses"][0]["object_id"] == "4f89faa7",
        "manifest does not distinguish ten replacements from the preserved speaker bus",
    )


def test_generator_reproduces_outputs():
    outputs = builder.build()
    for path, expected in outputs.items():
        check(
            path.is_file() and path.read_bytes() == expected,
            f"generator output differs: {path}",
        )


def main():
    sources = load_init_banks()
    test_wrong_source_sha_rejected(sources)
    test_duplicate_and_wrong_replacements_rejected(sources)
    test_generated_content(sources)
    test_generator_reproduces_outputs()
    final = builder.load_json(builder.FINAL_MANIFEST)
    print(
        f"PASS: {len(final['banks'])} banks; exact 1834-bank prefix preserved; "
        "9 PC Motion + 1 PC touchscreen bus payloads selected; "
        "iOS No_Output preserved; all other objects/sections unchanged; "
        "wrong SHA and duplicate/incorrect inputs rejected; no WEM dependencies"
    )


if __name__ == "__main__":
    main()
