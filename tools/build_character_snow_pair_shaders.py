#!/usr/bin/env python3
"""Build paired CharacterNPR snow Vertex+Fragment Metal libraries.

The input is the read-only AIR delivery produced for the Endfield character
snow experiment.  This tool performs four steps:

1. Scan every delivered Vertex output and Fragment input location.
2. Select the 745 unified CharacterNPR material anchors.
3. Add a binding-pose position and decoded half3 normal to each Vertex,
   and matching inputs plus a dynamic texture/sampler pair to each Fragment.
   Composite snow into the five original material inputs before lighting.
4. Assemble every generated AIR with ``air-as`` and link each Vertex+Fragment
   pair into one ``.metallib`` with ``metallib``.

All generated files are written under the output directory. Inputs are read-only.
The build stops if a selected fragment fails its material or SSA checks.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import dataclasses
import datetime
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple


DEFAULT_INPUT_DIR = Path("/tmp/ufr-snow-delivery-20261203/original")
DEFAULT_TARGETS = Path("/tmp/ufr-snow-delivery-20261203/targets.json")
DEFAULT_OUTPUT_DIR = Path("/tmp/ufr-snow-pair-20261203")

REPRESENTATIVE_FRAGMENT = (
    "faf27a5f6aa961d2d0bfa83408e2cab5b7837f3ecd7fd478f432741aab5242e3"
)
EXPECTED_ANCHOR_COUNT = 745
VERTEX_FUNCTION = "ufr_snow_vertex"
FRAGMENT_FUNCTION = "ufr_snow_fragment"

HEX_DIGEST_RE = re.compile(r"^[0-9a-f]{64}$")
DEFINE_FRAGMENT_RE = re.compile(
    r"^define <\{ <4 x float>, <4 x float> \}> @xlatMtlMain\(", re.MULTILINE
)
RET_FRAGMENT_RE = re.compile(
    r"^  ret <\{ <4 x float>, <4 x float> \}> (%[-A-Za-z$._0-9]+)$",
    re.MULTILINE,
)
FRAGMENT_INPUT_RE = re.compile(
    r'i32 (?P<arg>\d+), !"air\.fragment_input", !"user\(locn(?P<locn>\d+)\)"'
    r'[^\n]+?!"air\.arg_type_name", !"(?P<type>[^"]+)", '
    r'!"air\.arg_name", !"(?P<name>[^"]+)"'
)
VERTEX_OUTPUT_RE = re.compile(
    r'!"air\.vertex_output", !"user\(locn(?P<locn>\d+)\)", '
    r'!"air\.arg_type_name", !"(?P<type>[^"]+)", '
    r'!"air\.arg_name", !"(?P<name>[^"]+)"'
)
VERTEX_INPUT_RE = re.compile(
    r'i32 (?P<arg>\d+), !"air\.vertex_input", '
    r'!"air\.location_index", i32 (?P<slot>\d+), i32 1, '
    r'!"air\.arg_type_name", !"(?P<type>[^"]+)", '
    r'!"air\.arg_name", !"(?P<name>[^"]+)"'
)
PACKED_MARKER_RE = re.compile(
    r"^  (?P<cast>%[-A-Za-z$._0-9]+) = bitcast float "
    r"(?P<float>%[-A-Za-z$._0-9]+) to i32\n"
    r"  (?P<mask>%[-A-Za-z$._0-9]+) = and i32 (?P=cast), 255$",
    re.MULTILINE,
)
TEXTURE_METADATA_RE = re.compile(
    r'!"air\.texture"[^\n]+?!"air\.location_index", i32 (?P<slot>\d+)'
)
SAMPLER_METADATA_RE = re.compile(
    r'!"air\.sampler"[^\n]+?!"air\.location_index", i32 (?P<slot>\d+)'
)
LOCN_RE = re.compile(r'!"user\(locn(?P<slot>\d+)\)"')
RAIN_PHI_RE = re.compile(
    r"^  %[-A-Za-z$._0-9]+ = phi (?:<3 x half>|half) [^\n]*$", re.MULTILINE
)


class BuildError(RuntimeError):
    """A top-level precondition failed."""


class StructureSkip(RuntimeError):
    """A generated pair is unsafe because an expected structure did not match."""

    def __init__(self, stage: str, reason: str, details: str):
        super().__init__(f"{stage}: {reason}: {details}")
        self.stage = stage
        self.reason = reason
        self.details = details


@dataclasses.dataclass(frozen=True)
class Anchor:
    fragment_hash: str
    vertex_hash: str
    variant_count: int
    keywords: Tuple[str, ...]


@dataclasses.dataclass(frozen=True)
class Toolchain:
    air_as: Path
    metallib: Path


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def llvm_f32(value: float) -> str:
    rounded = struct.unpack("<f", struct.pack("<f", value))[0]
    bits = struct.unpack("<Q", struct.pack("<d", rounded))[0]
    return f"float 0x{bits:016X}"


def atomic_write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(text, encoding="utf-8")
    os.replace(temporary, path)


def atomic_write_json(path: Path, value: object) -> None:
    atomic_write_text(path, json.dumps(value, ensure_ascii=False, indent=2) + "\n")


def split_top_level(text: str, delimiter: str = ",") -> List[str]:
    parts: List[str] = []
    start = 0
    round_depth = 0
    square_depth = 0
    curly_depth = 0
    angle_depth = 0
    quoted = False
    escaped = False
    for index, char in enumerate(text):
        if quoted:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
        elif char == "(":
            round_depth += 1
        elif char == ")":
            round_depth -= 1
        elif char == "[":
            square_depth += 1
        elif char == "]":
            square_depth -= 1
        elif char == "{":
            curly_depth += 1
        elif char == "}":
            curly_depth -= 1
        elif char == "<":
            angle_depth += 1
        elif char == ">":
            angle_depth -= 1
        elif (
            char == delimiter
            and round_depth == 0
            and square_depth == 0
            and curly_depth == 0
            and angle_depth == 0
        ):
            parts.append(text[start:index].strip())
            start = index + 1
    parts.append(text[start:].strip())
    return parts


def find_matching_paren(text: str, opening: int) -> int:
    depth = 0
    quoted = False
    escaped = False
    for index in range(opening, len(text)):
        char = text[index]
        if quoted:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                return index
    raise StructureSkip("ir", "unbalanced-function-arguments", "missing closing ')'")


def parse_entry_definition(text: str) -> Tuple[str, str, str, int, int]:
    matches = list(
        re.finditer(r"^define\s+(.+?)\s+@xlatMtlMain\(", text, re.MULTILINE)
    )
    if len(matches) != 1:
        raise StructureSkip(
            "ir", "entry-definition-count", f"expected one, found {len(matches)}"
        )
    match = matches[0]
    opening = text.find("(", match.start(), text.find("\n", match.start()))
    if opening < 0:
        raise StructureSkip("ir", "entry-arguments", "opening parenthesis missing")
    closing = find_matching_paren(text, opening)
    line_end = text.find("\n", closing)
    if line_end < 0:
        line_end = len(text)
    suffix = text[closing + 1 : line_end]
    if not re.match(r"^\s+local_unnamed_addr\s+#\d+\s*\{\s*$", suffix):
        raise StructureSkip(
            "ir", "entry-definition-suffix", suffix.strip()[:200]
        )
    params = text[opening + 1 : closing]
    return match.group(1), params, suffix, opening, closing


def parameter_names(params: str) -> List[str]:
    if not params.strip():
        return []
    names: List[str] = []
    for segment in split_top_level(params):
        identifiers = re.findall(r"%[-A-Za-z$._0-9]+", segment)
        if not identifiers:
            raise StructureSkip(
                "ir", "unnamed-function-argument", segment[:200]
            )
        names.append(identifiers[-1])
    return names


def metadata_id(text: str, name: str) -> int:
    matches = list(
        re.finditer(
            r"^!" + re.escape(name) + r"\s*=\s*!\{!(\d+)\}\s*$",
            text,
            re.MULTILINE,
        )
    )
    if len(matches) != 1:
        raise StructureSkip(
            "metadata", "node-count", f"{name}: expected one, found {len(matches)}"
        )
    return int(matches[0].group(1))


def node_line(text: str, node_id: int) -> Tuple[str, int, int]:
    prefix = f"!{node_id} = !{{"
    start = text.find(prefix)
    if start < 0:
        raise StructureSkip("metadata", "missing-node", f"!{node_id}")
    end = text.find("\n", start)
    if end < 0:
        end = len(text)
    return text[start:end], start, end


def node_list_references(text: str, node_id: int) -> List[int]:
    line, _, _ = node_line(text, node_id)
    definition, separator, body = line.partition("=")
    if not separator:
        raise StructureSkip("metadata", "malformed-node", line[:200])
    references = [int(value) for value in re.findall(r"!(\d+)", body)]
    references = [value for value in references if value != node_id]
    if not references:
        raise StructureSkip("metadata", "empty-node-list", f"!{node_id}")
    return references


def append_node_references(text: str, node_id: int, new_ids: Sequence[int]) -> str:
    line, start, end = node_line(text, node_id)
    if not line.endswith("}"):
        raise StructureSkip("metadata", "malformed-node-list", line[:200])
    insertion = ", " + ", ".join(f"!{node_id_value}" for node_id_value in new_ids)
    replacement = line[:-1] + insertion + "}"
    return text[:start] + replacement + text[end:]


def node_items(text: str, node_id: int) -> List[Tuple[int, str]]:
    items: List[Tuple[int, str]] = []
    for reference in node_list_references(text, node_id):
        line, _, _ = node_line(text, reference)
        items.append((reference, line))
    return items


def maximum_metadata_id(text: str) -> int:
    values = [int(value) for value in re.findall(r"^!(\d+)\s*=", text, re.MULTILINE)]
    return max(values, default=-1)


def append_metadata(text: str, definitions: Sequence[Tuple[int, str]]) -> str:
    if not text.endswith("\n"):
        text += "\n"
    additions = "".join(f"!{node_id} = {body}\n" for node_id, body in definitions)
    return text + additions


def unique_prefix(text: str, base: str, suffixes: Iterable[str]) -> Dict[str, str]:
    suffix_list = list(suffixes)
    candidate = base
    counter = 0
    while any(f"%{candidate}_{suffix}" in text for suffix in suffix_list):
        counter += 1
        candidate = f"{base}_{counter}"
    return {suffix: f"{candidate}_{suffix}" for suffix in suffix_list}


def replace_once(text: str, old: str, new: str, reason: str) -> str:
    count = text.count(old)
    if count != 1:
        raise StructureSkip("ir", reason, f"expected one occurrence, found {count}")
    return text.replace(old, new, 1)


def has_rain_phi_block(text: str) -> bool:
    blocks = re.split(r"\n\d+:\s+; preds =", text)
    matches = 0
    for block in blocks:
        phis = [match.group(0) for match in RAIN_PHI_RE.finditer(block)]
        if (
            len(phis) >= 5
            and sum("phi <3 x half>" in line for line in phis) >= 2
            and any("0xH211F" in line for line in phis)
        ):
            matches += 1
    return matches == 1


def anchor_reason(fragment_text: str) -> Optional[str]:
    inputs = list(FRAGMENT_INPUT_RE.finditer(fragment_text))
    packed = PACKED_MARKER_RE.findall(fragment_text)
    if len(packed) != 1:
        return f"packed-marker-count={len(packed)}"
    if not has_rain_phi_block(fragment_text):
        return "rain-phi-block-mismatch"
    if not any(
        match.group("type") == "float3"
        and match.group("name") == "in_var_TEXCOORD1"
        for match in inputs
    ):
        return "missing-float3-TEXCOORD1"
    if not any(
        match.group("name") == "in_var_TEXCOORD2" for match in inputs
    ):
        return "missing-TEXCOORD2"
    return None


def load_and_select_anchors(
    targets_path: Path, input_dir: Path
) -> Tuple[List[Anchor], Dict[str, object]]:
    try:
        payload = json.loads(targets_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise BuildError(f"cannot read targets.json: {error}") from error
    if not isinstance(payload, dict) or "" not in payload:
        raise BuildError("targets.json must be an object with a top-level empty suffix")
    material = payload[""]
    if not isinstance(material, dict):
        raise BuildError("targets.json top-level empty suffix must be an object")

    selection = Counter()
    anchors: List[Anchor] = []
    mapping_failures: List[Dict[str, object]] = []
    for fragment_hash, records in sorted(material.items()):
        if not isinstance(fragment_hash, str) or not HEX_DIGEST_RE.fullmatch(
            fragment_hash
        ):
            selection["invalid-fragment-name"] += 1
            continue
        if not isinstance(records, list) or not records:
            selection["empty-record-list"] += 1
            continue
        fragment_path = input_dir / f"{fragment_hash}.ll"
        if not fragment_path.is_file():
            selection["missing-fragment-air"] += 1
            continue
        try:
            text = fragment_path.read_text(encoding="utf-8")
        except OSError:
            selection["unreadable-fragment-air"] += 1
            continue
        reason = anchor_reason(text)
        if reason:
            selection[reason] += 1
            continue

        vertex_hashes: Set[str] = set()
        keywords: Set[str] = set()
        malformed = False
        for record in records:
            if not isinstance(record, list) or len(record) < 3:
                malformed = True
                break
            vertex_hash = record[0]
            variant_keywords = record[2]
            if (
                not isinstance(vertex_hash, str)
                or not HEX_DIGEST_RE.fullmatch(vertex_hash)
                or not isinstance(variant_keywords, list)
                or not all(isinstance(value, str) for value in variant_keywords)
            ):
                malformed = True
                break
            vertex_hashes.add(vertex_hash)
            keywords.update(variant_keywords)
        if malformed:
            selection["malformed-variant-record"] += 1
            continue
        if len(vertex_hashes) != 1:
            selection["fragment-multi-vertex"] += 1
            mapping_failures.append(
                {
                    "fragment": fragment_hash,
                    "reason": "fragment-multi-vertex",
                    "vertexHashes": sorted(vertex_hashes),
                }
            )
            continue
        vertex_hash = next(iter(vertex_hashes))
        vertex_path = input_dir / f"{vertex_hash}.ll"
        if not vertex_path.is_file():
            selection["missing-vertex-air"] += 1
            mapping_failures.append(
                {
                    "fragment": fragment_hash,
                    "reason": "missing-vertex-air",
                    "vertexHashes": [vertex_hash],
                }
            )
            continue
        anchors.append(
            Anchor(
                fragment_hash=fragment_hash,
                vertex_hash=vertex_hash,
                variant_count=len(records),
                keywords=tuple(sorted(keywords)),
            )
        )
        selection["selected"] += 1

    anchors.sort(key=lambda item: item.fragment_hash)
    summary: Dict[str, object] = {
        "targetFragmentRecords": len(material),
        "selectedAnchorFragments": len(anchors),
        "expectedAnchorFragments": EXPECTED_ANCHOR_COUNT,
        "selectedVariantRows": sum(anchor.variant_count for anchor in anchors),
        "uniqueSelectedVertexModules": len(
            {anchor.vertex_hash for anchor in anchors}
        ),
        "selectionCounts": dict(sorted(selection.items())),
        "mappingFailures": mapping_failures,
    }
    if len(anchors) != EXPECTED_ANCHOR_COUNT:
        raise BuildError(
            f"expected {EXPECTED_ANCHOR_COUNT} CharacterNPR anchors, found {len(anchors)}: {dict(selection)}"
        )
    return anchors, summary


def free_slots(used: Iterable[int], count: int) -> List[int]:
    used_set = set(used)
    selected: List[int] = []
    candidate = 0
    while len(selected) < count:
        if candidate not in used_set:
            selected.append(candidate)
        candidate += 1
    return selected


def scan_global_slots(input_dir: Path) -> Dict[str, object]:
    vertex_locns: Set[int] = set()
    fragment_locns: Set[int] = set()
    texture_slots: Set[int] = set()
    sampler_slots: Set[int] = set()
    vertex_modules = 0
    fragment_modules = 0
    ll_files = sorted(input_dir.glob("*.ll"))
    for path in ll_files:
        try:
            text = path.read_text(encoding="utf-8")
        except OSError as error:
            raise BuildError(f"cannot scan {path}: {error}") from error
        if re.search(r"^!air\.vertex\s*=", text, re.MULTILINE):
            vertex_modules += 1
            vertex_locns.update(
                int(match.group("locn"))
                for match in VERTEX_OUTPUT_RE.finditer(text)
            )
        if re.search(r"^!air\.fragment\s*=", text, re.MULTILINE):
            fragment_modules += 1
            fragment_locns.update(
                int(match.group("locn"))
                for match in FRAGMENT_INPUT_RE.finditer(text)
            )
        texture_slots.update(
            int(match.group("slot")) for match in TEXTURE_METADATA_RE.finditer(text)
        )
        sampler_slots.update(
            int(match.group("slot")) for match in SAMPLER_METADATA_RE.finditer(text)
        )

    locn_union = vertex_locns | fragment_locns
    selected_locns = free_slots(locn_union, 2)
    texture_slot = free_slots(texture_slots, 1)[0]
    sampler_slot = free_slots(sampler_slots, 1)[0]
    return {
        "filesScanned": len(ll_files),
        "vertexModules": vertex_modules,
        "fragmentModules": fragment_modules,
        "vertexOutputLocns": sorted(vertex_locns),
        "fragmentInputLocns": sorted(fragment_locns),
        "allUserLocns": sorted(locn_union),
        "selectedPairLocns": selected_locns,
        "textureLocations": sorted(texture_slots),
        "selectedTextureLocation": texture_slot,
        "samplerLocations": sorted(sampler_slots),
        "selectedSamplerLocation": sampler_slot,
    }


def validate_position_input(text: str, first_arg: str) -> None:
    if first_arg != "%0":
        raise StructureSkip(
            "vertex", "binding-position-argument", f"expected %0, found {first_arg}"
        )
    metadata_name = metadata_id(text, "air.vertex")
    node_refs = node_list_references(text, metadata_name)
    if len(node_refs) != 2:
        raise StructureSkip(
            "vertex", "air-vertex-reference-count", str(node_refs)
        )
    matches = [
        match
        for _, line in node_items(text, node_refs[1])
        for match in VERTEX_INPUT_RE.finditer(line)
    ]
    position = [
        match
        for match in matches
        if match.group("arg") == "0"
        and match.group("slot") == "0"
        and match.group("type") == "float3"
        and match.group("name") == "in_var_POSITION"
    ]
    if len(position) != 1:
        raise StructureSkip(
            "vertex",
            "binding-position-metadata",
            "expected arg 0, location 0, float3, in_var_POSITION",
        )


def validate_vertex_per_instance_flag(text: str) -> str:
    matches = list(re.finditer(r"^  (%[-A-Za-z$._0-9]+) = and i32 "
                               r"(%[-A-Za-z$._0-9]+), 32$", text, re.MULTILINE))
    if len(matches) != 1:
        raise StructureSkip(
            "vertex", "per-instance-flag-mask32-count", str(len(matches))
        )
    flag_source = matches[0].group(2)
    definition = re.search(
        r"^  " + re.escape(flag_source)
        + r" = extractelement <4 x i32> "
        r"(%[-A-Za-z$._0-9]+), i64 3$",
        text,
        re.MULTILINE,
    )
    if not definition:
        raise StructureSkip(
            "vertex",
            "per-instance-flag-source",
            f"{flag_source} is not extractelement-index-3",
        )
    load_name = definition.group(1)
    if not re.search(
        r"^  " + re.escape(load_name)
        + r" = load <4 x i32>, <4 x i32> addrspace\(2\)\*",
        text,
        re.MULTILINE,
    ):
        raise StructureSkip(
            "vertex", "per-instance-flag-load", f"{load_name} is not an i32x4 load"
        )
    if not re.search(r'!"air\.instance_id"', text):
        raise StructureSkip(
            "vertex", "per-instance-id-metadata", "air.instance_id missing"
        )
    return flag_source


def validate_binding_pose_normal(text: str) -> str:
    candidates = []
    for line_number, match in enumerate(
        re.finditer(
            r"^  (%[-A-Za-z$._0-9]+) = phi <3 x half> [^\n]+$",
            text,
            re.MULTILINE,
        ),
        start=1,
    ):
        phi = match.group(1)
        converted = re.search(
            r"^  (%[-A-Za-z$._0-9]+) = tail call [^\n]*<3 x float> "
            r"@air\.convert\.f\.v3f32\.f\.v3f16\(<3 x half> "
            + re.escape(phi)
            + r"\)",
            text,
            re.MULTILINE,
        )
        if not converted:
            continue
        converted_value = converted.group(1)
        right_operand_dots = re.findall(
            r"@air\.dot\.v3f32\(<3 x float> [^,\n]+, "
            r"<3 x float> "
            + re.escape(converted_value)
            + r"\)",
            text,
        )
        if len(right_operand_dots) == 3:
            numeric = int(phi[1:]) if phi[1:].isdigit() else 1 << 30
            candidates.append((numeric, line_number, phi, converted_value))
    if not candidates:
        raise StructureSkip(
            "vertex",
            "binding-pose-normal",
            "no decoded half3 phi consumed as three dot right operands",
        )
    candidates.sort()
    return candidates[0][2].removeprefix("%")


def add_vertex_outputs(
    text: str, selected_locns: Sequence[int]
) -> Tuple[str, Dict[str, object]]:
    return_type, params, _, _, _ = parse_entry_definition(text)
    args = parameter_names(params)
    if not args:
        raise StructureSkip("vertex", "empty-entry-arguments", "no position argument")
    validate_position_input(text, args[0])

    if not (
        return_type.startswith("<{ <2 x float>, <3 x float>, <3 x half>, <4 x half>,")
        and return_type.endswith(" }>")
    ):
        raise StructureSkip(
            "vertex", "return-prefix", return_type[:250]
        )
    fields = split_top_level(return_type[2:-2])
    if len(fields) not in (8, 9, 10):
        raise StructureSkip("vertex", "return-field-count", str(len(fields)))
    new_return_type = return_type[:-2] + ", <3 x float>, <3 x half> }>"
    flag_source = validate_vertex_per_instance_flag(text)
    binding_pose_normal = validate_binding_pose_normal(text)

    vertex_metadata = metadata_id(text, "air.vertex")
    node_refs = node_list_references(text, vertex_metadata)
    if len(node_refs) != 2:
        raise StructureSkip(
            "vertex", "air-vertex-reference-count", str(node_refs)
        )
    output_list_id, inputs_list_id = node_refs
    outputs = [
        match
        for _, line in node_items(text, output_list_id)
        for match in VERTEX_OUTPUT_RE.finditer(line)
    ]
    if [int(match.group("locn")) for match in outputs] != [0, 1, 2, 3, *range(4, 4 + len(outputs) - 4)]:
        raise StructureSkip(
            "vertex",
            "output-location-sequence",
            str([(int(match.group("locn")), match.group("type")) for match in outputs]),
        )
    if outputs[0].group("type") != "float2" or outputs[1].group("type") != "float3" or outputs[2].group("type") != "half3":
        raise StructureSkip(
            "vertex",
            "output-type-prefix",
            [(match.group("locn"), match.group("type")) for match in outputs[:3]],
        )
    existing_output_locns = {int(match.group("locn")) for match in outputs}
    if set(selected_locns) & existing_output_locns:
        raise StructureSkip(
            "vertex", "selected-locn-collision", str(sorted(selected_locns))
        )

    text = text.replace(return_type, new_return_type)
    final_return = list(
        re.finditer(
            r"^  ret " + re.escape(new_return_type) + r" (%[-A-Za-z$._0-9]+)$",
            text,
            re.MULTILINE,
        )
    )
    if len(final_return) != 1:
        raise StructureSkip("vertex", "return-count", str(len(final_return)))
    final_value = final_return[0].group(1)

    names = unique_prefix(
        text,
        "ufr_snow",
        (
            "mask",
            "active",
            "position_xzy",
            "position_neg_y",
            "position",
            "normal_raw",
            "normal_xzy",
            "normal",
            "return_position",
            "return_normal",
        ),
    )
    mask_and = re.search(
        r"^  %[-A-Za-z$._0-9]+ = and i32 "
        + re.escape(flag_source)
        + r", 32$",
        text,
        re.MULTILINE,
    )
    if not mask_and:
        raise StructureSkip("vertex", "flag-mask32-insertion", flag_source)
    inserted_flag = (
        f"  %{names['mask']} = and i32 {flag_source}, 16\n"
        f"  %{names['active']} = icmp ne i32 %{names['mask']}, 0\n"
    )
    text = (
        text[: mask_and.end()]
        + "\n"
        + inserted_flag.rstrip("\n")
        + text[mask_and.end() :]
    )

    before_return = (
        f"  %{names['position_xzy']} = shufflevector <3 x float> %0, "
        f"<3 x float> undef, <3 x i32> <i32 0, i32 2, i32 1>\n"
        f"  %{names['position_neg_y']} = fmul fast <3 x float> "
        f"%{names['position_xzy']}, <float 1.000000e+00, float 1.000000e+00, "
        f"float -1.000000e+00>\n"
        f"  %{names['position']} = select i1 %{names['active']}, "
        f"<3 x float> %{names['position_neg_y']}, <3 x float> %0\n"
        f"  %{names['normal_xzy']} = shufflevector <3 x half> "
        f"%{binding_pose_normal}, <3 x half> undef, "
        f"<3 x i32> <i32 0, i32 2, i32 1>\n"
        f"  %{names['normal']} = select i1 %{names['active']}, "
        f"<3 x half> %{names['normal_xzy']}, <3 x half> %{binding_pose_normal}\n"
        f"  %{names['return_position']} = insertvalue {new_return_type} "
        f"{final_value}, <3 x float> %{names['position']}, {len(fields)}\n"
        f"  %{names['return_normal']} = insertvalue {new_return_type} "
        f"%{names['return_position']}, <3 x half> %{names['normal']}, {len(fields) + 1}\n"
    )
    old_return_line = final_return[0].group(0)
    text = text.replace(
        old_return_line,
        before_return
        + f"  ret {new_return_type} %{names['return_normal']}",
        1,
    )

    maximum_id = maximum_metadata_id(text)
    position_output_id = maximum_id + 1
    normal_output_id = maximum_id + 2
    output_descriptors = [
        (
            position_output_id,
            f'!{{!"air.vertex_output", !"user(locn{selected_locns[0]})", '
            f'!"air.arg_type_name", !"float3", !"air.arg_name", '
            f'!"out_var_UFR_SNOW_POSITION"}}',
        ),
        (
            normal_output_id,
            f'!{{!"air.vertex_output", !"user(locn{selected_locns[1]})", '
            f'!"air.arg_type_name", !"half3", !"air.arg_name", '
            f'!"out_var_UFR_SNOW_NORMAL"}}',
        ),
    ]
    text = append_node_references(
        text, output_list_id, [position_output_id, normal_output_id]
    )
    text = append_metadata(text, output_descriptors)
    text = text.replace("@xlatMtlMain", f"@{VERTEX_FUNCTION}")
    return text, {
        "function": VERTEX_FUNCTION,
        "returnFieldCount": len(fields) + 2,
        "positionSource": args[0],
        "bindingPoseNormalSource": binding_pose_normal,
        "normalReturnField": len(fields) + 1,
        "flagSource": flag_source,
        "flagMaskHex": "0x10",
    }


def validate_fragment_inputs(text: str) -> List[Dict[str, object]]:
    inputs = []
    for match in FRAGMENT_INPUT_RE.finditer(text):
        inputs.append(
            {
                "arg": int(match.group("arg")),
                "locn": int(match.group("locn")),
                "type": match.group("type"),
                "name": match.group("name"),
            }
        )
    if not inputs:
        raise StructureSkip("fragment", "fragment-input-count", "0")
    return inputs


def validate_fragment_mrt(text: str) -> None:
    definitions = list(DEFINE_FRAGMENT_RE.finditer(text))
    if len(definitions) != 1:
        raise StructureSkip(
            "fragment", "dual-mrt-entry-count", str(len(definitions))
        )
    if len(RET_FRAGMENT_RE.findall(text)) != 1:
        raise StructureSkip(
            "fragment", "dual-mrt-return-count", "expected one"
        )
    targets = [
        (int(index), int(slot))
        for index, slot in re.findall(
            r'!\{!"air\.render_target", i32 (\d+), i32 (\d+),', text
        )
    ]
    if targets != [(0, 0), (1, 0)]:
        raise StructureSkip("fragment", "render-target-contract", str(targets))


SSA = r"%[-A-Za-z$._0-9]+"
SSA_RE = re.compile(SSA)
AIR_RESULT_RE = re.compile(rf"  ({SSA}) = (.+)")
AIR_BLOCK_RE = re.compile(r"([-A-Za-z$._0-9]+):(?:\s*;.*)?")
RAIN_INCOMING_RE = re.compile(rf"\[ ([^,]+), ({SSA}) \]")


def resolve_snow_lighting(text: str, entry: str, packed: str, globals_arg: str) -> Dict[str, object]:
    """Bind the original lighting operands before generating any replacement AIR."""
    lines = text.splitlines()
    start = next(i for i, line in enumerate(lines) if line.startswith("define "))
    end = lines.index("}", start)
    instructions = {}
    uses = {}
    blocks = {entry: []}
    block = entry
    block_at = {}
    for index in range(start + 1, end):
        line = lines[index]
        label = AIR_BLOCK_RE.fullmatch(line)
        if label:
            block = "%" + label[1]
            blocks[block] = []
        elif line.startswith("  "):
            blocks[block].append(index)
            block_at[index] = block
            result = AIR_RESULT_RE.fullmatch(line)
            operands = line
            if result:
                instructions[result[1]] = (index, result[2])
                operands = result[2]
            for operand in set(SSA_RE.findall(operands)):
                uses.setdefault(operand, []).append(index)

    def checked(condition: bool, reason: str, details: object) -> None:
        if not condition:
            raise StructureSkip("fragment", reason, str(details))

    def unique(matches: Iterable, reason: str):
        found = list(matches)
        checked(len(found) == 1, reason, found[:8])
        return found[0]

    def definition(value: str) -> str:
        return instructions.get(value, (None, ""))[1]

    def rhs(index: int) -> str:
        return lines[index].split(" = ", 1)[-1]

    edges = {}
    for label, indices in blocks.items():
        # A branch is a single line. A switch has a default and a list of cases.
        terminator = next(
            (index for index in reversed(indices)
             if lines[index].lstrip().startswith(("br ", "switch ", "ret ", "unreachable"))),
            None,
        )
        checked(terminator is not None, "missing-cfg-terminator", label)
        edges[label] = set(re.findall(rf"\blabel ({SSA})", "\n".join(lines[terminator:indices[-1] + 1])))
        checked(edges[label] <= blocks.keys(), "invalid-cfg-successor", (label, edges[label]))

    def reachable_without(excluded: str) -> Set[str]:
        pending = [entry]
        visited = {excluded}
        while pending:
            label = pending.pop()
            if label not in visited:
                visited.add(label)
                pending.extend(edges[label] - visited)
        return visited - {excluded}

    def dominates(index: int, sites: Iterable[int]) -> bool:
        source = block_at[index]
        reachable = reachable_without(source)
        return all(index <= site if block_at[site] == source else block_at[site] not in reachable
                   for site in sites)

    merge, rain_indices = unique(
        (
            (label, material_phis)
            for label, indices in blocks.items()
            if (material_phis := [
                i for i in indices if re.fullmatch(rf"{SSA} = phi (?:<3 x half>|half) .+", lines[i].strip())
            ]) and any("0xH211F" in lines[i] for i in material_phis)
            and any("0xH0000" in lines[i] for i in material_phis)
            and sum(" = phi <3 x half>" in lines[i] for i in material_phis) >= 2
        ),
        "rain-merge-count",
    )
    checked(len(rain_indices) == 6, "rain-material-phi-count", rain_indices)
    phis = {AIR_RESULT_RE.fullmatch(lines[index])[1]: RAIN_INCOMING_RE.findall(lines[index])
            for index in rain_indices}
    wet_amount, wet_roughness = (
        unique((value for value, incoming in phis.items()
                if any(v == constant for v, _ in incoming)), "rain-wet-phi")
        for constant in ("0xH0000", "0xH211F")
    )
    dry = unique((pred for v, pred in phis[wet_roughness] if v == "0xH211F"), "rain-dry-predecessor")
    wet = unique((pred for _, pred in phis[wet_roughness] if pred != dry), "rain-wet-predecessor")
    checked(
        all(len(incoming) == 2 and {pred for _, pred in incoming} == {dry, wet} for incoming in phis.values())
        and {label for label, targets in edges.items() if merge in targets} == {dry, wet}
        and ("0xH0000", dry) in phis[wet_amount],
        "rain-merge-predecessors", phis,
    )

    vectors = {v for v in phis if definition(v).startswith("phi <3 x half>")}
    roughness = unique(set(phis) - vectors - {wet_amount, wet_roughness}, "rain-roughness-phi")

    def splat_source(value: str) -> str:
        shuffle = re.fullmatch(
            rf"shufflevector <3 x half> ({SSA}), <3 x half> undef, <3 x i32> zeroinitializer",
            definition(value),
        )
        lane = re.fullmatch(rf"insertelement <3 x half> undef, half ({SSA}), i64 0",
                            definition(shuffle[1])) if shuffle else None
        return lane[1] if lane else ""

    # The same .96 * (1 - metallic) splat multiplies diffuse and shadow tint.
    # F0 mixes the dielectric color and the albedo using that exact metallic.
    multiplications = []
    for value in vectors:
        for index in uses[value]:
            mul = re.fullmatch(rf"fmul fast <3 x half> ({SSA}), ({SSA})", rhs(index))
            if mul:
                factor = mul[2] if mul[1] == value else mul[1]
                difference = re.fullmatch(rf"fsub fast half 0xH3BAE, ({SSA})",
                                          definition(splat_source(factor)))
                if difference:
                    product = re.fullmatch(rf"fmul fast half ({SSA}), 0xH3BAE", definition(difference[1]))
                    if product:
                        multiplications.append((value, factor, product[1], instructions[difference[1]][0], index))
    checked(len(multiplications) == 2, "lighting-diffuse-shadow-count", multiplications)
    one, two = sorted(multiplications)
    checked(one[0] != two[0] and one[1:4] == two[1:4], "lighting-diffuse-shadow-factor", multiplications)
    metallic, metallic_product = one[2:4]
    packed_lane = re.fullmatch(rf"extractelement <4 x half> ({SSA}), i64 0", definition(metallic))

    def is_metallic_splat(value: str) -> bool:
        if not packed_lane:
            return splat_source(value) == metallic
        return definition(value) == (
            f"shufflevector <4 x half> {packed_lane[1]}, <4 x half> undef, <3 x i32> zeroinitializer"
        )

    albedo, f0_index, f0_weight = unique(
        (
            (value, index, mix[1])
            for value in (one[0], two[0])
            for index in uses[value]
            if (mix := re.fullmatch(
                rf"tail call fast <3 x half> @air.mix.v3f16\(<3 x half> .+, <3 x half> {re.escape(value)}, "
                rf"<3 x half> ({SSA})\) #1", rhs(index)
            )) and is_metallic_splat(mix[1])
        ),
        "lighting-f0-metallic",
    )
    shadow = unique({one[0], two[0]} - {albedo}, "lighting-shadow-tint")
    normal = unique(vectors - {albedo, shadow}, "lighting-normal")
    normal_base = unique((v for v, pred in phis[normal] if pred == dry), "lighting-base-normal")

    roughness_square = unique(
        (index for index in uses[roughness] if rhs(index) == f"fmul fast half {roughness}, {roughness}"),
        "lighting-perceptual-roughness",
    )
    squared = AIR_RESULT_RE.fullmatch(lines[roughness_square])[1]
    unique((index for index in uses[squared]
            if re.fullmatch(rf"tail call fast half @air.fmax.f16\(half {squared}, half 0xH2000\) #1", rhs(index))),
           "lighting-roughness-minimum")
    unique((index for index in uses[roughness]
            if rhs(index) == f"tail call fast half @air.mix.f16(half {roughness}, half {wet_roughness}, half {wet_amount}) #1"),
           "lighting-wet-roughness-consumer")

    def global_load(index: int, ty: str) -> str:
        pointer = unique(
            (value for value in instructions if definition(value) ==
             f"getelementptr inbounds %struct.type_cbuffer_1, %struct.type_cbuffer_1 addrspace(2)* "
             f"{globals_arg}, i64 0, i32 {index}"),
            f"global-member-{index}-pointer",
        )
        return unique(
            (AIR_RESULT_RE.fullmatch(lines[site])[1] for site in uses[pointer]
             if rhs(site).startswith(f"load {ty}, {ty} addrspace(2)* {pointer},")),
            f"global-member-{index}-load",
        )

    scale, bias = global_load(92, "<4 x float>"), global_load(16, "float")
    unique(
        (
            index for index in uses[bias]
            if block_at[index] == wet and "@air.sample_texture_2d.v4f32(" in rhs(index)
            and re.search(
                rf", <2 x float> {SSA}, i1 true, <2 x i32> zeroinitializer, "
                rf"i1 false, float {bias}, float 0\.000000e\+00, i32 0\)", rhs(index)
            )
        ),
        "rain-sample-global-bias-signature",
    )

    # Keep the albedo use that feeds the separate emission material path.
    # Replace the F0 weight at its lighting call, including packed-vector variants.
    replacements = {
        (one[-1], one[0]): one[0],
        (two[-1], two[0]): two[0],
        (f0_index, albedo): albedo,
        (f0_index, f0_weight): "metallic_splat",
        (metallic_product, metallic): metallic,
    }
    for role, value, consumers in (
        ("roughness", roughness, (
            rf"fadd fast half {roughness}, 0xHAA66",
            rf"fmul fast half (?:{roughness}, {SSA}|{SSA}, {roughness})",
            rf"tail call fast half @air\.mix\.f16\(half {roughness}, half {wet_roughness}, half {wet_amount}\) #1",
        )),
        ("normal", normal, (
            rf"fmul fast <3 x half> {SSA}, {normal}",
            rf"tail call fast half @air\.dot\.v3f16\(<3 x half> {normal}, <3 x half> {SSA}\) #1",
            rf"tail call fast <3 x float> @air\.convert\.f\.v3f32\.f\.v3f16\(<3 x half> {normal}\) #1",
            rf"tail call fast <3 x half> @air\.mix\.v3f16\(<3 x half> {normal}, <3 x half> {SSA}, <3 x half> {SSA}\) #1",
        )),
    ):
        for index in uses[value]:
            checked(any(re.fullmatch(pattern, rhs(index)) for pattern in consumers),
                    f"unexpected-lighting-{role}-consumer", (index + 1, lines[index]))
            replacements[index, value] = value

    for value in (albedo, shadow):
        for index in uses[value]:
            if (index, value) not in replacements:
                checked(value == albedo and rhs(index) == (
                    f"shufflevector <3 x half> {albedo}, <3 x half> undef, "
                    "<4 x i32> <i32 0, i32 1, i32 2, i32 undef>"
                ), "unexpected-diffuse-shadow-consumer", (index + 1, lines[index]))

    merge_start = blocks[merge][0]
    for index in uses[metallic]:
        if index < merge_start or (index, metallic) in replacements:
            continue
        expression = rhs(index)
        if expression in (f"fsub fast half 0xH3C00, {metallic}", f"fcmp fast oge half {metallic}, 0xH3800"):
            replacements[index, metallic] = metallic
        else:
            # Scalar F0 splats remain untouched for any unrelated consumers.
            # The lighting mix has its own replacement weight.
            checked(expression == f"insertelement <3 x half> undef, half {metallic}, i64 0"
                    and f0_weight in instructions,
                    "unexpected-lighting-metallic-consumer", (index + 1, lines[index]))

    first_non_phi = next(index for index in blocks[merge] if " = phi " not in lines[index])
    metallic_index = instructions[metallic][0]
    insertion = first_non_phi if metallic_index < first_non_phi else metallic_index + 1
    insertion_block = block_at[insertion]
    checked(dominates(first_non_phi, [insertion]), "rain-merge-dominance", (merge, insertion_block))
    for source in (normal_base, scale, bias, packed, metallic):
        checked(source in instructions and dominates(instructions[source][0], [insertion])
                and instructions[source][0] < insertion, "snow-input-dominance", (source, insertion + 1))
    for index, value in replacements:
        checked(" = phi " not in lines[index] and dominates(insertion, [index]),
                "snow-lighting-consumer-dominance", (value, index + 1, lines[index]))

    return {
        "insertion": insertion,
        "block": insertion_block,
        "successors": edges[insertion_block],
        "blockAt": block_at,
        "replacements": replacements,
        "albedo": albedo,
        "shadow": shadow,
        "roughness": roughness,
        "metallic": metallic,
        "normal": normal,
        "normalBase": normal_base,
        "scale": scale,
        "bias": bias,
        "metallicBeforeMerge": metallic_index < merge_start,
    }


def add_fragment_inputs_and_sampler(
    text: str,
    selected_locns: Sequence[int],
    texture_slot: int,
    sampler_slot: int,
) -> Tuple[str, Dict[str, object]]:
    validate_fragment_mrt(text)
    inputs = validate_fragment_inputs(text)
    existing_locns = {int(item["locn"]) for item in inputs}
    if set(selected_locns) & existing_locns:
        raise StructureSkip(
            "fragment", "selected-locn-collision", str(sorted(selected_locns))
        )
    if not re.search(r"declare \{[^\n]+@air\.sample_texture_2d\.v4f32\(", text):
        raise StructureSkip(
            "fragment",
            "sample-declaration",
            "air.sample_texture_2d.v4f32 is missing",
        )
    if "%struct._texture_2d_t = type opaque" not in text:
        raise StructureSkip(
            "fragment", "texture-type", "%struct._texture_2d_t is missing"
        )
    if "%struct._sampler_t = type opaque" not in text:
        raise StructureSkip(
            "fragment", "sampler-type", "%struct._sampler_t is missing"
        )
    packed = PACKED_MARKER_RE.findall(text)
    if len(packed) != 1:
        raise StructureSkip(
            "fragment", "packed-marker-count", str(len(packed))
        )

    return_type, params, _, _, _ = parse_entry_definition(text)
    if return_type != "<{ <4 x float>, <4 x float> }>":
        raise StructureSkip("fragment", "return-type", return_type)
    args = parameter_names(params)
    parameter_segments = split_top_level(params)
    cbuffer_1 = [
        match.group(1)
        for segment in parameter_segments
        for match in [
            re.search(
                r"%struct\.type_cbuffer_1 addrspace\(2\)\*[^,]*?(%[-A-Za-z$._0-9]+)$",
                segment,
            )
        ]
        if match
    ]
    cbuffer_6 = [
        match.group(1)
        for segment in parameter_segments
        for match in [
            re.search(
                r"%struct\.type_cbuffer_6 addrspace\(2\)\*[^,]*?(%[-A-Za-z$._0-9]+)$",
                segment,
            )
        ]
        if match
    ]
    front_facing = [
        match.group(1)
        for segment in parameter_segments
        for match in [re.match(r"^i1 (%[-A-Za-z$._0-9]+)$", segment)]
        if match
    ]
    if len(cbuffer_1) != 1:
        raise StructureSkip(
            "fragment", "character-params-cbuffer", str(cbuffer_1)
        )
    if len(cbuffer_6) != 1:
        raise StructureSkip(
            "fragment", "material-cbuffer", str(cbuffer_6)
        )
    if len(front_facing) != 1:
        raise StructureSkip(
            "fragment", "front-facing-argument", str(front_facing)
        )
    packed_value = packed[0][0]
    lighting = resolve_snow_lighting(text, f"%{len(args)}", packed_value, cbuffer_1[0])
    names = unique_prefix(text, "ufr_snow", ("position", "normal", "texture", "sampler"))
    appended_parameters = (
        f"<3 x float> %{names['position']}, "
        f"<3 x half> %{names['normal']}, "
        f"%struct._texture_2d_t addrspace(1)* %{names['texture']}, "
        f"%struct._sampler_t addrspace(2)* %{names['sampler']}"
    )

    function_opening = text.find("(", text.find("@xlatMtlMain"))
    function_closing = find_matching_paren(text, function_opening)
    text = (
        text[:function_closing]
        + (", " if params.strip() else "")
        + appended_parameters
        + text[function_closing:]
    )

    fragment_metadata = metadata_id(text, "air.fragment")
    node_refs = node_list_references(text, fragment_metadata)
    if len(node_refs) != 2:
        raise StructureSkip(
            "fragment", "air-fragment-reference-count", str(node_refs)
        )
    output_list_id, resource_list_id = node_refs
    fragment_line, line_start, line_end = node_line(text, fragment_metadata)
    at_name = fragment_line.find("@xlatMtlMain")
    if at_name < 0:
        raise StructureSkip(
            "fragment", "air-fragment-function", fragment_line[:250]
        )
    signature_close = fragment_line.rfind(")", 0, at_name)
    if signature_close < 0:
        raise StructureSkip(
            "fragment", "air-fragment-signature", fragment_line[:250]
        )
    updated_node_line = (
        fragment_line[:signature_close]
        + ", <3 x float>, <3 x half>, %struct._texture_2d_t addrspace(1)*, "
        + "%struct._sampler_t addrspace(2)*"
        + fragment_line[signature_close:]
    )
    text = (
        text[:line_start]
        + updated_node_line
        + text[line_end:]
    )

    first_arg_index = len(args)
    maximum_id = maximum_metadata_id(text)
    position_input_id = maximum_id + 1
    normal_input_id = maximum_id + 2
    texture_id = maximum_id + 3
    sampler_id = maximum_id + 4
    new_definitions = [
        (
            position_input_id,
            f'!{{i32 {first_arg_index}, !"air.fragment_input", '
            f'!"user(locn{selected_locns[0]})", !"air.center", '
            f'!"air.perspective", !"air.arg_type_name", !"float3", '
            f'!"air.arg_name", !"in_var_UFR_SNOW_POSITION"}}',
        ),
        (
            normal_input_id,
            f'!{{i32 {first_arg_index + 1}, !"air.fragment_input", '
            f'!"user(locn{selected_locns[1]})", !"air.center", '
            f'!"air.perspective", !"air.arg_type_name", !"half3", '
            f'!"air.arg_name", !"in_var_UFR_SNOW_NORMAL"}}',
        ),
        (
            texture_id,
            f'!{{i32 {first_arg_index + 2}, !"air.texture", '
            f'!"air.location_index", i32 {texture_slot}, i32 1, '
            f'!"air.sample", !"air.arg_type_name", '
            f'!"texture2d<float, sample>", !"air.arg_name", '
            f'!"ufr_snow_texture"}}',
        ),
        (
            sampler_id,
            f'!{{i32 {first_arg_index + 3}, !"air.sampler", '
            f'!"air.location_index", i32 {sampler_slot}, i32 1, '
            f'!"air.arg_type_name", !"sampler", !"air.arg_name", '
            f'!"ufr_snow_sampler"}}',
        ),
    ]
    text = append_node_references(
        text, resource_list_id, [position_input_id, normal_input_id, texture_id, sampler_id]
    )
    text = append_metadata(text, new_definitions)

    # Named instructions and blocks leave the original numbered AIR values intact.
    calc_base = "ufr_snow_calc"
    if f"%{calc_base}_" in text or f"\n{calc_base}_" in text:
        raise StructureSkip("fragment", "snow-ssa-prefix-collision", calc_base)
    sequence = 0
    instructions: List[str] = []

    def emit(expression: str) -> str:
        nonlocal sequence
        sequence += 1
        value = f"%{calc_base}_{sequence}"
        instructions.append(f"  {value} = {expression}")
        return value

    scalar, vec = "float", "<3 x float>"

    def f32(value: float) -> str:
        return llvm_f32(value).removeprefix("float ")

    def f32v(*values: float) -> str:
        return "<" + ", ".join(llvm_f32(value) for value in values) + ">"

    def binary(op: str, left: str, right: str, ty: str = scalar) -> str:
        return emit(f"{op} fast {ty} {left}, {right}")

    def add(left: str, right: str, ty: str = scalar) -> str:
        return binary("fadd", left, right, ty)

    def sub(left: str, right: str, ty: str = scalar) -> str:
        return binary("fsub", left, right, ty)

    def mul(left: str, right: str, ty: str = scalar) -> str:
        return binary("fmul", left, right, ty)

    def div(left: str, right: str) -> str:
        return binary("fdiv", left, right)

    def compare(predicate: str, left: str, right: str) -> str:
        return emit(f"fcmp {predicate} float {left}, {right}")

    def select(condition: str, ty: str, yes: str, no: str) -> str:
        return emit(f"select i1 {condition}, {ty} {yes}, {ty} {no}")

    def maximum(left: str, right: str) -> str:
        return select(compare("ogt", left, right), scalar, left, right)

    def clamp01(value: str) -> str:
        hi = select(compare("olt", value, f32(1.0)), scalar, value, f32(1.0))
        return maximum(hi, f32(0.0))

    def hermite(t: str) -> str:
        return mul(mul(t, t), sub(f32(3.0), mul(f32(2.0), t)))

    def smoothstep(edge0: float, edge1: float, value: str) -> str:
        return hermite(clamp01(div(sub(value, f32(edge0)), f32(edge1 - edge0))))

    def extract(ty: str, value: str, index: int) -> str:
        return emit(f"extractelement {ty} {value}, i64 {index}")

    def shuffle(ty: str, value: str, *lanes: int) -> str:
        mask = ", ".join(f"i32 {lane}" for lane in lanes)
        return emit(f"shufflevector {ty} {value}, {ty} undef, <{len(lanes)} x i32> <{mask}>")

    def splat(value: str) -> str:
        lane = emit(f"insertelement {vec} undef, float {value}, i64 0")
        return shuffle(vec, lane, 0, 0, 0)

    def vector(x: str, y: str, z: str) -> str:
        value = "undef"
        for i, lane in enumerate((x, y, z)):
            value = emit(f"insertelement {vec} {value}, float {lane}, i64 {i}")
        return value

    def scale(value: str, factor: str) -> str:
        return mul(value, splat(factor), vec)

    def mix(base: str, target: str, weight: str, ty: str = scalar) -> str:
        factor = splat(weight) if ty == vec else weight
        return add(base, mul(sub(target, base, ty), factor, ty), ty)

    def dot(left: str, right: str) -> str:
        return emit(f"tail call fast float @air.dot.v3f32({vec} {left}, {vec} {right}) #1")

    def cross(left: str, right: str) -> str:
        lhs = mul(shuffle(vec, left, 1, 2, 0), shuffle(vec, right, 2, 0, 1), vec)
        rhs = mul(shuffle(vec, left, 2, 0, 1), shuffle(vec, right, 1, 2, 0), vec)
        return sub(lhs, rhs, vec)

    def unary(name: str, value: str) -> str:
        return emit(f"tail call fast float @air.{name}.f32(float {value}) #1")

    def sample(uv: str) -> str:
        sampled = emit(
            "tail call { <4 x float>, i8 } @air.sample_texture_2d.v4f32("
            f"%struct._texture_2d_t addrspace(1)* %{names['texture']}, "
            f"%struct._sampler_t addrspace(2)* %{names['sampler']}, "
            f"<2 x float> {uv}, i1 true, <2 x i32> zeroinitializer, "
            f"i1 false, float {lighting['bias']}, float 0.000000e+00, i32 0) #2"
        )
        return emit(f"extractvalue {{ <4 x float>, i8 }} {sampled}, 0")

    def extend(role: str, ty: str = scalar) -> str:
        original_ty = "half" if ty == scalar else "<3 x half>"
        return emit(f"fpext {original_ty} {lighting[role]} to {ty}")

    packed_shift = emit(f"lshr i32 {packed_value}, 24")
    packed_byte = emit(f"and i32 {packed_shift}, 255")
    packed_float = emit(f"uitofp i32 {packed_byte} to float")
    snow = mul(packed_float, f32(1.0 / 255.0))
    threshold_gep = emit(
        "getelementptr inbounds %struct.type_cbuffer_6, "
        "%struct.type_cbuffer_6 addrspace(2)* "
        f"{cbuffer_6[0]}, i64 0, i32 20"
    )
    threshold = emit(f"load float, float addrspace(2)* {threshold_gep}, align 4")
    above_threshold = compare("ogt", snow, add(threshold, f32(0.01)))
    nonzero = emit(f"icmp ne i32 {packed_byte}, 0")
    enabled = emit(f"and i1 {above_threshold}, {nonzero}")
    active = f"{calc_base}_active"
    join = f"{calc_base}_join"
    instructions.extend([f"  br i1 {enabled}, label %{active}, label %{join}", "", f"{active}:"])

    position = f"%{names['position']}"
    bind_normal = emit(f"fpext <3 x half> %{names['normal']} to {vec}")
    nx, ny, nz = (extract(vec, bind_normal, axis) for axis in range(3))
    base_height = extract(vec, position, 1)
    foot = sub(f32(1.0), smoothstep(0.20, 0.35, base_height))
    intensity = clamp01(add(snow, mul(foot, clamp01(mul(snow, f32(3.0))))))

    tiling = extract("<4 x float>", lighting["scale"], 2)
    tiling = select(compare("oeq", tiling, f32(0.0)), scalar, f32(2.25), tiling)
    projected = scale(position, tiling)
    samples = [sample(shuffle(vec, projected, *axes)) for axes in ((0, 2), (0, 1), (2, 1))]

    # Axis order is XZ/Y, XY/Z, ZY/X in the PC texture blend.
    weights = []
    for component in (ny, nz, nx):
        absolute = select(compare("olt", component, f32(0.0)), scalar, sub(f32(0.0), component), component)
        weight = sub(absolute, f32(0.2))
        weights.append(maximum(mul(mul(weight, weight), weight), f32(2.0 ** -14)))
    weight_sum = add(add(weights[0], weights[1]), weights[2])
    texels = []
    for sample_value, weight in zip(samples, weights):
        lane = emit(f"insertelement <4 x float> undef, float {div(weight, weight_sum)}, i64 0")
        factor = shuffle("<4 x float>", lane, 0, 0, 0, 0)
        texels.append(mul(sample_value, factor, "<4 x float>"))
    snow_texel = add(add(texels[0], texels[1], "<4 x float>"), texels[2], "<4 x float>")
    red, green, blue, alpha = (extract("<4 x float>", snow_texel, axis) for axis in range(4))

    albedo = extend("albedo", vec)
    shadow = extend("shadow", vec)
    roughness = extend("roughness")
    metallic = extend("metallic")
    diffuse = scale(albedo, sub(f32(1.0), metallic))
    luma = dot(diffuse, f32v(0.2126729, 0.7151522, 0.0721750))
    luma_mask = smoothstep(0.10, 0.35, luma)
    angle = add(mul(ny, f32(0.25)), f32(0.75))
    darken = mul(mul(mul(intensity, luma_mask), alpha), angle)
    base_scale = mix(f32(1.0), f32(0.5), darken)

    edge_shift = mul(intensity, sub(f32(2.0), intensity))
    coverage_input = add(add(mul(ny, f32(0.65)), f32(0.35)), blue)
    edge0, edge1 = sub(f32(2.0), edge_shift), sub(f32(2.35), edge_shift)
    coverage = hermite(clamp01(div(sub(coverage_input, edge0), sub(edge1, edge0))))
    coverage = select(front_facing[0], scalar, coverage, f32(0.0))

    # PC decodes twice in XY: from texture encoding to signed coordinates,
    # then doubles XY after reconstructing Z. Blend and normalize in that basis.
    rg_x, rg_y = (sub(mul(channel, f32(2.0)), f32(1.0)) for channel in (red, green))
    local_z = maximum(f32(1.0e-16), unary("sqrt", sub(f32(1.0), clamp01(add(mul(rg_x, rg_x), mul(rg_y, rg_y))))))
    local = mix(f32v(0.0, 0.0, 1.0), vector(mul(rg_x, f32(2.0)), mul(rg_y, f32(2.0)), local_z), coverage, vec)
    local = scale(local, unary("rsqrt", maximum(f32(2.0 ** -14), dot(local, local))))

    # The PC active path builds an orthonormal frame from the dry material normal.
    # The disabled edge below keeps the original, possibly wet normal verbatim.
    normal = extend("normalBase", vec)
    normal_y, normal_z = extract(vec, normal, 1), extract(vec, normal, 2)
    use_y = compare("oge", sub(f32(1.0), mul(normal_y, normal_y)), f32(0.01))
    projected_axis = select(use_y, scalar, normal_y, normal_z)
    up = select(use_y, vec, f32v(0.0, 1.0, 0.0), f32v(0.0, 0.0, 1.0))
    up_ortho = sub(up, scale(normal, projected_axis), vec)
    up_ortho = scale(up_ortho, unary("rsqrt", maximum(f32(1.0e-4), sub(f32(1.0), mul(projected_axis, projected_axis)))))
    side = cross(up_ortho, normal)
    snow_normal = add(
        add(scale(side, extract(vec, local, 0)), scale(up_ortho, extract(vec, local, 1)), vec),
        scale(normal, extract(vec, local, 2)), vec,
    )

    material = {
        "albedo": (vec, "<3 x half>", mix(scale(albedo, base_scale), f32v(0.88, 0.88, 0.88), coverage, vec)),
        "shadow": (vec, "<3 x half>", mix(scale(shadow, base_scale), f32v(0.308, 0.308, 0.308), coverage, vec)),
        "roughness": (scalar, "half", mix(roughness, f32(0.9), clamp01(mul(coverage, f32(4.0))))),
        "metallic": (scalar, "half", mix(metallic, f32(0.0), coverage)),
        "normal": (vec, "<3 x half>", snow_normal),
    }
    emissions = {lighting[role]: (role, target_ty, emit(f"fptrunc {ty} {value} to {target_ty}"))
                 for role, (ty, target_ty, value) in material.items()}
    instructions.extend([f"  br label %{join}", "", f"{join}:"])
    patched = {}
    for source, (role, ty, value) in emissions.items():
        result = f"%{calc_base}_{role}"
        instructions.append(f"  {result} = phi {ty} [ {source}, {lighting['block']} ], [ {value}, %{active} ]")
        patched[source] = result
    metallic_lane = emit(f"insertelement <3 x half> undef, half {patched[lighting['metallic']]}, i64 0")
    patched["metallic_splat"] = shuffle("<3 x half>", metallic_lane, 0, 0, 0)

    lines = text.splitlines()
    by_line = {}
    for (index, source), replacement in lighting["replacements"].items():
        by_line.setdefault(index, {})[source] = patched[replacement]
    for index, replacements in by_line.items():
        name, expression = lines[index].split(" = ", 1)
        lines[index] = name + " = " + SSA_RE.sub(lambda match: replacements.get(match[0], match[0]), expression)

    old_predecessor = re.compile(rf"(, ){re.escape(lighting['block'])}( \])")
    for index, block in lighting["blockAt"].items():
        if block in lighting["successors"] and " = phi " in lines[index]:
            lines[index] = old_predecessor.sub(rf"\g<1>%{join}\g<2>", lines[index])
    lines[lighting["insertion"]:lighting["insertion"]] = instructions
    text = "\n".join(lines) + "\n"
    for intrinsic in ("sqrt", "rsqrt"):
        symbol = f"@air.{intrinsic}.f32"
        if not re.search(rf"^declare float {re.escape(symbol)}\(float\)", text, re.MULTILINE):
            end = text.index("\n}\n") + len("\n}\n")
            text = text[:end] + f"\ndeclare float {symbol}(float) local_unnamed_addr #1\n" + text[end:]
    text = text.replace("@xlatMtlMain", f"@{FRAGMENT_FUNCTION}")
    return text, {
        "function": FRAGMENT_FUNCTION,
        "argumentCount": len(args) + 4,
        "newInputLocns": list(selected_locns),
        "textureLocation": texture_slot,
        "samplerLocation": sampler_slot,
        "renderTargetsPreserved": [0, 1],
        "positionUsesBindingPose": True,
        "normalUsesDecodedHalf3": True,
        "dynamicSampler": True,
        "lightingInputs": list(material),
        "metallicBeforeRainMerge": lighting["metallicBeforeMerge"],
        "projectionScaleGlobalMember": "92.z",
        "mipBiasGlobalMember": 16,
    }


def locate_tool(name: str) -> Path:
    result = subprocess.run(
        ["xcrun", "--find", name],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if result.returncode != 0 or not result.stdout.strip():
        raise BuildError(
            f"xcrun --find {name} failed ({result.returncode}): "
            f"{result.stderr.strip()}"
        )
    path = Path(result.stdout.strip())
    if not path.is_file():
        raise BuildError(f"{name} resolved to a missing file: {path}")
    return path


def run_command(command: Sequence[str]) -> Dict[str, object]:
    try:
        result = subprocess.run(
            list(command),
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
            timeout=180,
        )
        return {
            "command": list(command),
            "returncode": result.returncode,
            "stdout": result.stdout,
            "stderr": result.stderr,
        }
    except subprocess.TimeoutExpired as error:
        return {
            "command": list(command),
            "returncode": None,
            "stdout": error.stdout or "",
            "stderr": (error.stderr or "") + "\ntimeout after 180 seconds",
        }
    except OSError as error:
        return {
            "command": list(command),
            "returncode": None,
            "stdout": "",
            "stderr": str(error),
        }


def write_command_log(path: Path, result: Dict[str, object]) -> None:
    atomic_write_text(
        path,
        "command: "
        + json.dumps(result["command"], ensure_ascii=False)
        + "\nreturncode: "
        + str(result["returncode"])
        + "\n\nstdout:\n"
        + str(result["stdout"])
        + "\n\nstderr:\n"
        + str(result["stderr"])
        + "\n",
    )


def compile_pair(
    pair_dir: Path,
    vertex_text: str,
    fragment_text: str,
    toolchain: Toolchain,
) -> Dict[str, object]:
    pair_dir.mkdir(parents=True, exist_ok=True)
    vertex_ll = pair_dir / "vertex.ll"
    fragment_ll = pair_dir / "fragment.ll"
    vertex_bc = pair_dir / "vertex.bc"
    fragment_bc = pair_dir / "fragment.bc"
    metallib = pair_dir / "pair.metallib"
    atomic_write_text(vertex_ll, vertex_text)
    atomic_write_text(fragment_ll, fragment_text)
    for stale in (vertex_bc, fragment_bc, metallib):
        try:
            stale.unlink()
        except FileNotFoundError:
            pass

    vertex_assembly = run_command(
        [str(toolchain.air_as), str(vertex_ll), f"-o={vertex_bc}"]
    )
    write_command_log(pair_dir / "vertex.air-as.log", vertex_assembly)
    if vertex_assembly["returncode"] != 0 or not vertex_bc.is_file():
        return {
            "status": "failed",
            "stage": "vertex-air-as",
            "returncode": vertex_assembly["returncode"],
            "stderr": str(vertex_assembly["stderr"])[-4000:],
            "vertexLl": str(vertex_ll),
            "fragmentLl": str(fragment_ll),
        }

    fragment_assembly = run_command(
        [str(toolchain.air_as), str(fragment_ll), f"-o={fragment_bc}"]
    )
    write_command_log(pair_dir / "fragment.air-as.log", fragment_assembly)
    if fragment_assembly["returncode"] != 0 or not fragment_bc.is_file():
        return {
            "status": "failed",
            "stage": "fragment-air-as",
            "returncode": fragment_assembly["returncode"],
            "stderr": str(fragment_assembly["stderr"])[-4000:],
            "vertexLl": str(vertex_ll),
            "fragmentLl": str(fragment_ll),
        }

    link = run_command(
        [
            str(toolchain.metallib),
            "-o",
            str(metallib),
            str(vertex_bc),
            str(fragment_bc),
        ]
    )
    write_command_log(pair_dir / "metallib.log", link)
    if link["returncode"] != 0 or not metallib.is_file():
        return {
            "status": "failed",
            "stage": "metallib",
            "returncode": link["returncode"],
            "stderr": str(link["stderr"])[-4000:],
            "vertexLl": str(vertex_ll),
            "fragmentLl": str(fragment_ll),
        }

    return {
        "status": "compiled",
        "stage": "complete",
        "returncode": 0,
        "vertexLl": str(vertex_ll),
        "fragmentLl": str(fragment_ll),
        "vertexBc": str(vertex_bc),
        "fragmentBc": str(fragment_bc),
        "metallib": str(metallib),
        "vertexBcBytes": vertex_bc.stat().st_size,
        "fragmentBcBytes": fragment_bc.stat().st_size,
        "metallibBytes": metallib.stat().st_size,
        "metallibSha256": sha256_file(metallib),
    }


def pair_directory_name(anchor: Anchor) -> str:
    return f"{anchor.fragment_hash}__{anchor.vertex_hash}"


def build_one(
    index: int,
    total: int,
    anchor: Anchor,
    input_dir: Path,
    output_dir: Path,
    selected_locns: Sequence[int],
    texture_slot: int,
    sampler_slot: int,
    toolchain: Toolchain,
) -> Dict[str, object]:
    record: Dict[str, object] = {
        "index": index,
        "fragment": anchor.fragment_hash,
        "vertex": anchor.vertex_hash,
        "variantRows": anchor.variant_count,
        "keywords": list(anchor.keywords),
    }
    pair_dir = output_dir / "pairs" / pair_directory_name(anchor)
    try:
        vertex_text = (input_dir / f"{anchor.vertex_hash}.ll").read_text(
            encoding="utf-8"
        )
        fragment_text = (input_dir / f"{anchor.fragment_hash}.ll").read_text(
            encoding="utf-8"
        )
        patched_vertex, vertex_info = add_vertex_outputs(
            vertex_text, selected_locns
        )
    except StructureSkip as error:
        record.update(
            {
                "status": "skipped",
                "stage": error.stage,
                "reason": error.reason,
                "details": error.details,
            }
        )
        return record
    except OSError as error:
        record.update(
            {
                "status": "skipped",
                "stage": "io",
                "reason": "input-read-failed",
                "details": str(error),
            }
        )
        return record

    try:
        patched_fragment, fragment_info = add_fragment_inputs_and_sampler(
            fragment_text, selected_locns, texture_slot, sampler_slot
        )
    except StructureSkip as error:
        raise BuildError(f"{anchor.fragment_hash}: {error}") from error

    record["generation"] = {
        "vertex": vertex_info,
        "fragment": fragment_info,
        "pairDirectory": str(pair_dir),
    }
    try:
        compile_info = compile_pair(
            pair_dir, patched_vertex, patched_fragment, toolchain
        )
    except OSError as error:
        compile_info = {
            "status": "failed",
            "stage": "output-write",
            "returncode": None,
            "stderr": str(error),
        }
    record.update(compile_info)
    return record


def report_markdown(report: Dict[str, object]) -> str:
    scan = report["scan"]
    anchors = report["anchors"]
    stats = report["statistics"]
    lines = [
        "# CharacterNPR snow paired shader build",
        "",
        f"- Input: `{report['inputDirectory']}`",
        f"- Output: `{report['outputDirectory']}`",
        f"- Scanned LLVM AIR modules: {scan['filesScanned']}",
        f"- Vertex/Fragment modules: {scan['vertexModules']}/{scan['fragmentModules']}",
        f"- Selected pair locns: {scan['selectedPairLocns']}",
        f"- Selected texture/sampler locations: "
        f"{scan['selectedTextureLocation']}/{scan['selectedSamplerLocation']}",
        f"- CharacterNPR anchors: {anchors['selectedAnchorFragments']}",
        f"- Variant rows represented: {anchors['selectedVariantRows']}",
        f"- Unique Vertex modules: {anchors['uniqueSelectedVertexModules']}",
        f"- Pairs selected this run: {stats['pairsSelected']}",
        f"- Pairs compiled: {stats['pairsCompiled']}",
        f"- Pairs skipped structurally: {stats['pairsSkipped']}",
        f"- Pairs failed in compilation/output: {stats['pairsFailed']}",
        f"- `air-as` exit code: {report['exitCode']}",
        "",
        "## Compile statistics",
        "",
        f"- Vertex `air-as`: {stats['vertexAirAsSucceeded']}/"
        f"{stats['pairsSelected']} succeeded",
        f"- Fragment `air-as`: {stats['fragmentAirAsSucceeded']}/"
        f"{stats['pairsSelected']} succeeded",
        f"- `metallib`: {stats['metallibSucceeded']}/"
        f"{stats['pairsSelected']} succeeded",
        "",
        "## Structured skip/failure reasons",
        "",
    ]
    reasons = report["failureReasonCounts"]
    if reasons:
        for reason, count in sorted(reasons.items()):
            lines.append(f"- `{reason}`: {count}")
    else:
        lines.append("- None")
    lines.extend(
        [
            "",
            "## Files",
            "",
            f"- JSON report: `{report['jsonReport']}`",
            f"- Pairs: `{Path(report['outputDirectory']) / 'pairs'}`",
            "",
        ]
    )
    return "\n".join(lines)


def parse_arguments(argv: Optional[Sequence[str]]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Build paired CharacterNPR snow Vertex+Fragment AIR libraries from "
            "the read-only UFR snow delivery."
        )
    )
    parser.add_argument("--input-dir", type=Path, default=DEFAULT_INPUT_DIR)
    parser.add_argument("--targets", type=Path, default=DEFAULT_TARGETS)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT_DIR)
    parser.add_argument(
        "--limit",
        type=int,
        default=None,
        help=(
            "Build only the first N selected pairs. The representative anchor "
            "is always ordered first."
        ),
    )
    parser.add_argument(
        "--jobs",
        type=int,
        default=min(8, os.cpu_count() or 1),
        help="Parallel pair build count (default: min(8, CPU count)).",
    )
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_arguments(argv)
    if args.limit is not None and args.limit <= 0:
        print("error: --limit must be greater than zero", file=sys.stderr)
        return 2
    if args.jobs <= 0:
        print("error: --jobs must be greater than zero", file=sys.stderr)
        return 2
    if not args.input_dir.is_dir():
        print(f"error: input directory missing: {args.input_dir}", file=sys.stderr)
        return 2
    if not args.targets.is_file():
        print(f"error: targets file missing: {args.targets}", file=sys.stderr)
        return 2

    try:
        toolchain = Toolchain(
            air_as=locate_tool("air-as"), metallib=locate_tool("metallib")
        )
        anchors, anchor_summary = load_and_select_anchors(
            args.targets, args.input_dir
        )
        scan = scan_global_slots(args.input_dir)
    except BuildError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    selected_locns = list(scan["selectedPairLocns"])
    texture_slot = int(scan["selectedTextureLocation"])
    sampler_slot = int(scan["selectedSamplerLocation"])
    anchors.sort(
        key=lambda anchor: (
            0 if anchor.fragment_hash == REPRESENTATIVE_FRAGMENT else 1,
            anchor.fragment_hash,
        )
    )
    if args.limit is not None:
        anchors = anchors[: args.limit]

    args.output_dir.mkdir(parents=True, exist_ok=True)
    print(
        f"character snow pair: {len(anchors)} pair(s); "
        f"locns={selected_locns}; texture={texture_slot}; sampler={sampler_slot}"
    )

    records: List[Dict[str, object]] = []
    completed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as executor:
        futures = {
            executor.submit(
                build_one,
                index,
                len(anchors),
                anchor,
                args.input_dir,
                args.output_dir,
                selected_locns,
                texture_slot,
                sampler_slot,
                toolchain,
            )
            for index, anchor in enumerate(anchors, 1)
        }
        for future in concurrent.futures.as_completed(futures):
            try:
                records.append(future.result())
            except BuildError as error:
                for pending in futures:
                    pending.cancel()
                print(f"error: {error}", file=sys.stderr)
                return 2
            completed += 1
            if completed == len(anchors) or completed % max(1, min(25, len(anchors) // 10)) == 0:
                print(f"progress: {completed}/{len(anchors)}")

    records.sort(key=lambda record: int(record["index"]))
    status_counts = Counter(str(record["status"]) for record in records)
    reason_counts = Counter(
        f"{record.get('stage', 'unknown')}:{record.get('reason', 'failed')}"
        for record in records
        if record["status"] != "compiled"
    )
    stats = {
        "pairsSelected": len(records),
        "pairsCompiled": status_counts.get("compiled", 0),
        "pairsSkipped": status_counts.get("skipped", 0),
        "pairsFailed": status_counts.get("failed", 0),
        "vertexAirAsSucceeded": sum(
            record["status"] == "compiled"
            or (
                record["status"] == "failed"
                and record.get("stage") not in ("vertex-air-as", "output-write")
                and record.get("stage") != "generation"
            )
            for record in records
        ),
        "fragmentAirAsSucceeded": sum(
            record["status"] == "compiled"
            or (
                record["status"] == "failed"
                and record.get("stage") == "metallib"
            )
            for record in records
        ),
        "metallibSucceeded": status_counts.get("compiled", 0),
    }
    exit_code = 0 if stats["pairsCompiled"] == stats["pairsSelected"] else 1
    timestamp = datetime.datetime.now(datetime.timezone.utc).isoformat()
    json_report_path = args.output_dir / "report.json"
    markdown_report_path = args.output_dir / "report.md"
    report: Dict[str, object] = {
        "schema": "ufr.character-snow-pair-shaders.v1",
        "generatedAtUtc": timestamp,
        "inputDirectory": str(args.input_dir),
        "targetsFile": str(args.targets),
        "outputDirectory": str(args.output_dir),
        "toolchain": {
            "airAs": str(toolchain.air_as),
            "metallib": str(toolchain.metallib),
        },
        "scan": scan,
        "anchors": anchor_summary,
        "statistics": stats,
        "failureReasonCounts": dict(sorted(reason_counts.items())),
        "pairs": records,
        "jsonReport": str(json_report_path),
        "markdownReport": str(markdown_report_path),
        "exitCode": exit_code,
    }
    atomic_write_json(json_report_path, report)
    atomic_write_text(markdown_report_path, report_markdown(report))
    print(
        "complete: "
        f"compiled={stats['pairsCompiled']} "
        f"skipped={stats['pairsSkipped']} failed={stats['pairsFailed']} "
        f"report={json_report_path} exit={exit_code}"
    )
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
