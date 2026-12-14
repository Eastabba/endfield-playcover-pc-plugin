#!/usr/bin/env python3
"""Upgrade all 112 vertex entries in UFRCharacterSnowShaders.bin to dual-stream Bind-Pose inputs.

Adds vertex input attributes:
  - location 14: float3 in_var_UFR_BIND_POSITION
  - location 15: float3 in_var_UFR_BIND_NORMAL

Decodes in_var_UFR_BIND_NORMAL identically to Unity's bit-30 octahedral/float3
normal path (branchlessly) and feeds the static bind-pose position and normal
exclusively into out_var_UFR_SNOW_POSITION / out_var_UFR_SNOW_NORMAL while
preserving real-time geometry, skinning, lighting normal/tangent, world-space
coordinates, and motion vectors on the original %0 / %2 inputs.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Dict, List, Tuple


BIND_POS_LOC = 14
BIND_NRM_LOC = 15
INDEX_BYTES = 72


def find_matching_paren(text: str, opening: int) -> int:
    depth = 0
    for index in range(opening, len(text)):
        ch = text[index]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return index
    raise RuntimeError("unmatched parenthesis in AIR")


def split_top_level(text: str, delimiter: str = ",") -> List[str]:
    parts: List[str] = []
    start = 0
    angle = paren = brace = bracket = 0
    in_string = False
    for i, ch in enumerate(text):
        if ch == '"' and (i == 0 or text[i - 1] != "\\"):
            in_string = not in_string
        elif not in_string:
            if ch == "<":
                angle += 1
            elif ch == ">":
                angle -= 1
            elif ch == "(":
                paren += 1
            elif ch == ")":
                paren -= 1
            elif ch == "{":
                brace += 1
            elif ch == "}":
                brace -= 1
            elif ch == "[":
                bracket += 1
            elif ch == "]":
                bracket -= 1
            elif ch == delimiter and angle == paren == brace == bracket == 0:
                parts.append(text[start:i].strip())
                start = i + 1
    tail = text[start:].strip()
    if tail:
        parts.append(tail)
    return parts


def metadata_id(text: str, name: str) -> int:
    m = re.search(rf"^!{re.escape(name)} = !\{{\s*!(\d+)\s*\}}$", text, re.MULTILINE)
    if not m:
        raise RuntimeError(f"missing metadata !{name}")
    return int(m.group(1))


def node_line(text: str, node_id: int) -> Tuple[str, int, int]:
    m = re.search(rf"^!{node_id} = !.+?$", text, re.MULTILINE)
    if not m:
        raise RuntimeError(f"missing metadata node !{node_id}")
    return m.group(0), m.start(), m.end()


def node_list_references(text: str, node_id: int) -> List[int]:
    line, _, _ = node_line(text, node_id)
    rhs = line.split("=", 1)[1]
    return [int(x) for x in re.findall(r"!(\d+)", rhs)]


def maximum_metadata_id(text: str) -> int:
    ids = [int(x) for x in re.findall(r"^!(\d+) = ", text, re.MULTILINE)]
    if not ids:
        raise RuntimeError("no numbered metadata nodes found")
    return max(ids)


def patch_vertex_air(text: str) -> str:
    if "in_var_UFR_BIND_POSITION" in text:
        raise RuntimeError("vertex AIR already upgraded with in_var_UFR_BIND_POSITION")
    if f'!"air.location_index", i32 {BIND_POS_LOC},' in text:
        raise RuntimeError(f"vertex input location {BIND_POS_LOC} already in use")
    if f'!"air.location_index", i32 {BIND_NRM_LOC},' in text:
        raise RuntimeError(f"vertex input location {BIND_NRM_LOC} already in use")

    fn_pos = text.find("@ufr_snow_vertex(")
    if fn_pos < 0:
        raise RuntimeError("missing @ufr_snow_vertex definition")
    open_paren = text.find("(", fn_pos)
    close_paren = find_matching_paren(text, open_paren)
    params_str = text[open_paren + 1 : close_paren]
    existing_args = split_top_level(params_str)
    first_new_arg = len(existing_args)

    # 1. Append two float3 vertex input arguments to @ufr_snow_vertex(...)
    appended_params = ", <3 x float> %ufr_bind_pos, <3 x float> %ufr_bind_nrm"
    text = text[:close_paren] + appended_params + text[close_paren:]

    # 2. Update !air.vertex function signature and append two air.vertex_input metadata nodes
    v_meta = metadata_id(text, "air.vertex")
    refs = node_list_references(text, v_meta)
    if len(refs) != 2:
        raise RuntimeError(f"expected 2 metadata lists on !air.vertex, got {refs}")
    _, inputs_list_id = refs
    v_line, v_start, v_end = node_line(text, v_meta)
    at_fn = v_line.find("@ufr_snow_vertex")
    if at_fn < 0:
        raise RuntimeError("missing @ufr_snow_vertex in !air.vertex metadata")
    sig_close = v_line.rfind(")", 0, at_fn)
    if sig_close < 0:
        raise RuntimeError("missing function type closing paren in !air.vertex")
    new_v_line = (
        v_line[:sig_close] + ", <3 x float>, <3 x float>" + v_line[sig_close:]
    )
    text = text[:v_start] + new_v_line + text[v_end:]

    max_id = maximum_metadata_id(text)
    bind_pos_id = max_id + 1
    bind_nrm_id = max_id + 2

    in_line, in_start, in_end = node_line(text, inputs_list_id)
    in_brace = in_line.rfind("}")
    if in_brace < 0:
        raise RuntimeError("malformed vertex inputs metadata list")
    sep = ", " if not in_line[:in_brace].rstrip().endswith("{") else ""
    new_in_line = (
        in_line[:in_brace]
        + f"{sep}!{bind_pos_id}, !{bind_nrm_id}"
        + in_line[in_brace:]
    )
    text = text[:in_start] + new_in_line + text[in_end:]

    new_meta_lines = (
        f'!{bind_pos_id} = !{{i32 {first_new_arg}, !"air.vertex_input", '
        f'!"air.location_index", i32 {BIND_POS_LOC}, i32 1, '
        f'!"air.arg_type_name", !"float3", !"air.arg_name", !"in_var_UFR_BIND_POSITION"}}\n'
        f'!{bind_nrm_id} = !{{i32 {first_new_arg + 1}, !"air.vertex_input", '
        f'!"air.location_index", i32 {BIND_NRM_LOC}, i32 1, '
        f'!"air.arg_type_name", !"float3", !"air.arg_name", !"in_var_UFR_BIND_NORMAL"}}\n'
    )
    if not text.endswith("\n"):
        text += "\n"
    text += new_meta_lines

    # 3. Replace snow position/normal computation to read %ufr_bind_pos & decoded %ufr_bind_nrm
    tail_re = re.compile(
        r"  (?P<neg>%[-A-Za-z0-9_.]+) = fmul fast <3 x float> %0, "
        r"<float 1\.000000e\+00, float -1\.000000e\+00, float 1\.000000e\+00>\n"
        r"  %ufr_snow_position_neg_y = shufflevector <3 x float> (?P=neg), "
        r"<3 x float> undef, <3 x i32> <i32 0, i32 2, i32 1>\n"
        r"  %ufr_snow_position = select i1 %ufr_snow_active, "
        r"<3 x float> %ufr_snow_position_neg_y, <3 x float> %0\n"
        r"  %ufr_snow_normal_xzy = shufflevector <3 x half> (?P<nrm>%[-A-Za-z0-9_.]+), "
        r"<3 x half> undef, <3 x i32> <i32 0, i32 2, i32 1>\n"
        r"  %ufr_snow_normal = select i1 %ufr_snow_active, "
        r"<3 x half> %ufr_snow_normal_xzy, <3 x half> (?P=nrm)\n"
    )
    matches = list(tail_re.finditer(text))
    if len(matches) != 1:
        raise RuntimeError(f"expected 1 snow tail block, found {len(matches)}")

    replacement = (
        "  %ufr_bind_bits = bitcast <3 x float> %ufr_bind_nrm to <3 x i32>\n"
        "  %ufr_bind_raw = extractelement <3 x i32> %ufr_bind_bits, i64 0\n"
        "  %ufr_bind_pbit = and i32 %ufr_bind_raw, 1073741824\n"
        "  %ufr_bind_packed = icmp ne i32 %ufr_bind_pbit, 0\n"
        "  %ufr_bind_xi = and i32 %ufr_bind_raw, 1023\n"
        "  %ufr_bind_xf = tail call fast float @air.convert.f.f32.u.i32(i32 %ufr_bind_xi)\n"
        "  %ufr_bind_xge = fcmp fast oge float %ufr_bind_xf, 5.120000e+02\n"
        "  %ufr_bind_xsub = fadd fast float %ufr_bind_xf, -1.024000e+03\n"
        "  %ufr_bind_xs = select fast i1 %ufr_bind_xge, float %ufr_bind_xsub, float %ufr_bind_xf\n"
        "  %ufr_bind_xh = fptrunc float %ufr_bind_xs to half\n"
        "  %ufr_bind_v0 = insertelement <3 x half> undef, half %ufr_bind_xh, i64 0\n"
        "  %ufr_bind_yshr = lshr i32 %ufr_bind_raw, 10\n"
        "  %ufr_bind_yi = and i32 %ufr_bind_yshr, 1023\n"
        "  %ufr_bind_yf = tail call fast float @air.convert.f.f32.u.i32(i32 %ufr_bind_yi)\n"
        "  %ufr_bind_yge = fcmp fast oge float %ufr_bind_yf, 5.120000e+02\n"
        "  %ufr_bind_ysub = fadd fast float %ufr_bind_yf, -1.024000e+03\n"
        "  %ufr_bind_ys = select fast i1 %ufr_bind_yge, float %ufr_bind_ysub, float %ufr_bind_yf\n"
        "  %ufr_bind_yh = fptrunc float %ufr_bind_ys to half\n"
        "  %ufr_bind_v1 = insertelement <3 x half> %ufr_bind_v0, half %ufr_bind_yh, i64 1\n"
        "  %ufr_bind_xy = fmul fast <3 x half> %ufr_bind_v1, <half 0xH1802, half 0xH1802, half undef>\n"
        "  %ufr_bind_xy0 = extractelement <3 x half> %ufr_bind_xy, i64 0\n"
        "  %ufr_bind_ax = tail call fast half @air.fabs.f16(half %ufr_bind_xy0)\n"
        "  %ufr_bind_1mx = fsub fast half 0xH3C00, %ufr_bind_ax\n"
        "  %ufr_bind_xy1 = extractelement <3 x half> %ufr_bind_xy, i64 1\n"
        "  %ufr_bind_ay = tail call fast half @air.fabs.f16(half %ufr_bind_xy1)\n"
        "  %ufr_bind_z = fsub fast half %ufr_bind_1mx, %ufr_bind_ay\n"
        "  %ufr_bind_zneg = fcmp fast olt half %ufr_bind_z, 0xH0000\n"
        "  %ufr_bind_zneg0 = insertelement <2 x i1> undef, i1 %ufr_bind_zneg, i64 0\n"
        "  %ufr_bind_zneg2 = shufflevector <2 x i1> %ufr_bind_zneg0, <2 x i1> undef, <2 x i32> zeroinitializer\n"
        "  %ufr_bind_yx = shufflevector <3 x half> %ufr_bind_xy, <3 x half> undef, <2 x i32> <i32 1, i32 0>\n"
        "  %ufr_bind_abyx = tail call fast <2 x half> @air.fabs.v2f16(<2 x half> %ufr_bind_yx)\n"
        "  %ufr_bind_fold = fsub fast <2 x half> <half 0xH3C00, half 0xH3C00>, %ufr_bind_abyx\n"
        "  %ufr_bind_xy2 = shufflevector <3 x half> %ufr_bind_xy, <3 x half> undef, <2 x i32> <i32 0, i32 1>\n"
        "  %ufr_bind_ge0 = fcmp fast oge <2 x half> %ufr_bind_xy2, zeroinitializer\n"
        "  %ufr_bind_step = tail call fast <2 x half> @air.convert.f.v2f16.u.v2i1(<2 x i1> %ufr_bind_ge0)\n"
        "  %ufr_bind_sgn = tail call fast <2 x half> @llvm.fmuladd.v2f16(<2 x half> %ufr_bind_step, <2 x half> <half 0xH4000, half 0xH4000>, <2 x half> <half 0xHBC00, half 0xHBC00>)\n"
        "  %ufr_bind_folds = fmul fast <2 x half> %ufr_bind_fold, %ufr_bind_sgn\n"
        "  %ufr_bind_xyf = select fast <2 x i1> %ufr_bind_zneg2, <2 x half> %ufr_bind_folds, <2 x half> %ufr_bind_xy2\n"
        "  %ufr_bind_fx = extractelement <2 x half> %ufr_bind_xyf, i64 0\n"
        "  %ufr_bind_nv0 = insertelement <3 x half> undef, half %ufr_bind_fx, i64 0\n"
        "  %ufr_bind_fy = extractelement <2 x half> %ufr_bind_xyf, i64 1\n"
        "  %ufr_bind_nv1 = insertelement <3 x half> %ufr_bind_nv0, half %ufr_bind_fy, i64 1\n"
        "  %ufr_bind_nv2 = insertelement <3 x half> %ufr_bind_nv1, half %ufr_bind_z, i64 2\n"
        "  %ufr_bind_dot = tail call fast half @air.dot.v3f16(<3 x half> %ufr_bind_nv2, <3 x half> %ufr_bind_nv2)\n"
        "  %ufr_bind_dok = fcmp fast ogt half %ufr_bind_dot, 0xH0400\n"
        "  %ufr_bind_dsafe = select fast i1 %ufr_bind_dok, half %ufr_bind_dot, half 0xH0400\n"
        "  %ufr_bind_inv = tail call fast half @air.rsqrt.f16(half %ufr_bind_dsafe)\n"
        "  %ufr_bind_inv0 = insertelement <3 x half> undef, half %ufr_bind_inv, i64 0\n"
        "  %ufr_bind_inv3 = shufflevector <3 x half> %ufr_bind_inv0, <3 x half> undef, <3 x i32> zeroinitializer\n"
        "  %ufr_bind_np = fmul fast <3 x half> %ufr_bind_inv3, %ufr_bind_nv2\n"
        "  %ufr_bind_nu = tail call fast <3 x half> @air.convert.f.v3f16.f.v3f32(<3 x float> %ufr_bind_nrm)\n"
        "  %ufr_bind_nh3 = select i1 %ufr_bind_packed, <3 x half> %ufr_bind_np, <3 x half> %ufr_bind_nu\n"
        "  %ufr_bind_pos_neg = fmul fast <3 x float> %ufr_bind_pos, <float 1.000000e+00, float -1.000000e+00, float 1.000000e+00>\n"
        "  %ufr_snow_position_neg_y = shufflevector <3 x float> %ufr_bind_pos_neg, <3 x float> undef, <3 x i32> <i32 0, i32 2, i32 1>\n"
        "  %ufr_snow_position = select i1 %ufr_snow_active, <3 x float> %ufr_snow_position_neg_y, <3 x float> %ufr_bind_pos\n"
        "  %ufr_snow_normal_xzy = shufflevector <3 x half> %ufr_bind_nh3, <3 x half> undef, <3 x i32> <i32 0, i32 2, i32 1>\n"
        "  %ufr_snow_normal = select i1 %ufr_snow_active, <3 x half> %ufr_snow_normal_xzy, <3 x half> %ufr_bind_nh3\n"
    )
    m = matches[0]
    text = text[: m.start()] + replacement + text[m.end() :]
    return text


def upgrade_one_vertex(args: Tuple[int, bytes, str, str, str]) -> Tuple[int, bytes]:
    idx, raw_metallib, objdump_bin, air_as_bin, metallib_bin = args
    with tempfile.TemporaryDirectory(prefix="ufr-snow-v-") as td:
        in_ml = os.path.join(td, "in.metallib")
        ll_p = os.path.join(td, "patched.ll")
        air_p = os.path.join(td, "patched.air")
        out_ml = os.path.join(td, "out.metallib")
        Path(in_ml).write_bytes(raw_metallib)
        dis = subprocess.check_output(
            [objdump_bin, "--disassemble", in_ml], stderr=subprocess.PIPE
        ).decode("utf-8")
        start = dis.find("source_filename =")
        if start < 0:
            raise RuntimeError(f"entry {idx}: missing source_filename in disassembly")
        patched_ll = patch_vertex_air(dis[start:])
        Path(ll_p).write_text(patched_ll, encoding="utf-8")
        subprocess.check_call([air_as_bin, ll_p, "-o", air_p], stderr=subprocess.PIPE)
        subprocess.check_call([metallib_bin, air_p, "-o", out_ml], stderr=subprocess.PIPE)
        out_bytes = Path(out_ml).read_bytes()
        if not out_bytes.startswith(b"MTLB"):
            raise RuntimeError(f"entry {idx}: invalid metallib header")
        return idx, out_bytes


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--jobs", type=int, default=max(1, os.cpu_count() or 4))
    args = parser.parse_args()

    objdump_bin = subprocess.check_output(["xcrun", "-f", "metal-objdump"]).decode().strip()
    air_as_bin = subprocess.check_output(["xcrun", "-f", "air-as"]).decode().strip()
    metallib_bin = subprocess.check_output(["xcrun", "-f", "metallib"]).decode().strip()

    pkg = Path(args.input).read_bytes()
    if len(pkg) < 16 or pkg[:8] != b"UFRSNW02":
        raise SystemExit("invalid UFRSNW02 package header")
    count = struct.unpack_from("<I", pkg, 8)[0]
    reserved = struct.unpack_from("<I", pkg, 12)[0]
    index_end = 16 + count * INDEX_BYTES
    if index_end > len(pkg):
        raise SystemExit("truncated index")

    rows: List[Dict[str, object]] = []
    vertex_jobs: List[Tuple[int, bytes, str, str, str]] = []
    for i in range(count):
        off = 16 + i * INDEX_BYTES
        orig_size, role, tex, samp, pos_loc, nrm_loc, pad, proto = struct.unpack_from(
            "<IHHHHHHI", pkg, off
        )
        digest = pkg[off + 20 : off + 52]
        data_off, comp_size, raw_size, tail_pad = struct.unpack_from("<QIII", pkg, off + 52)
        comp_bytes = pkg[data_off : data_off + comp_size]
        rows.append(
            {
                "orig_size": orig_size,
                "role": role,
                "tex": tex,
                "samp": samp,
                "pos_loc": pos_loc,
                "nrm_loc": nrm_loc,
                "pad": pad,
                "proto": proto,
                "digest": digest,
                "comp": comp_bytes,
                "raw_size": raw_size,
                "tail_pad": tail_pad,
            }
        )
        if role == 1:
            raw = zlib.decompress(comp_bytes)
            if len(raw) != raw_size:
                raise SystemExit(f"entry {i}: raw size mismatch")
            vertex_jobs.append((i, raw, objdump_bin, air_as_bin, metallib_bin))

    print(f"Upgrading {len(vertex_jobs)} vertex entries (preserving {count - len(vertex_jobs)} fragment entries)...")
    upgraded_count = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for idx, new_raw in pool.map(upgrade_one_vertex, vertex_jobs):
            new_comp = zlib.compress(new_raw, level=9)
            rows[idx]["comp"] = new_comp
            rows[idx]["raw_size"] = len(new_raw)
            upgraded_count += 1

    out_header = bytearray(struct.pack("<8sII", b"UFRSNW02", count, reserved))
    out_index = bytearray()
    out_payload = bytearray()
    cursor = index_end
    for r in rows:
        comp_bytes = r["comp"]
        assert isinstance(comp_bytes, bytes)
        digest = r["digest"]
        assert isinstance(digest, bytes)
        out_index += struct.pack(
            "<IHHHHHHI",
            r["orig_size"],
            r["role"],
            r["tex"],
            r["samp"],
            r["pos_loc"],
            r["nrm_loc"],
            r["pad"],
            r["proto"],
        )
        out_index += digest
        out_index += struct.pack(
            "<QIII", cursor, len(comp_bytes), r["raw_size"], r["tail_pad"]
        )
        out_payload += comp_bytes
        cursor += len(comp_bytes)

    final_bytes = bytes(out_header) + bytes(out_index) + bytes(out_payload)
    out_path = Path(args.output)
    tmp_path = out_path.with_name(out_path.name + ".tmp")
    tmp_path.write_bytes(final_bytes)
    os.replace(tmp_path, out_path)
    print(f"Wrote {out_path} ({len(final_bytes)} bytes, upgraded {upgraded_count} vertex entries)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
