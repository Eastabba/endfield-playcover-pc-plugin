#!/usr/bin/env python3
"""Bounded Endfield PC BC7/RGBA32 sample extractor; no catalog discovery or runtime work.

Usage: python3 tools/pc_graphics_extract.py --selection selection.json --output-dir /tmp/ufr-pc-assets-export --deps /path/to/site-packages
Dependencies: UnityPy==1.25.4, lz4, texture2ddecoder. Install separately; this tool
never installs packages. Only provenance-selected unencrypted CHK slices and the
observed front-metadata headers flags576/579, encFlags8 are supported. The header
size scramble remains unknown and is never used; BLC slice MD5 + exact block/node
bounds are authoritative. Refuse all other schemas/headers/texture formats.

VFS transform derived from Variante/AnimeStudio (MIT), Crypto/VFSUtils.cs,
VFSFile.cs, LZ4/LZ4Inv.cs. This is not a general game asset extractor.
"""
# Upstream license for the adapted VFS transform:
# MIT License
#
# Copyright (c) 2016 Radu
# Copyright (c) 2016-2020 Perfare
# Copyright (c) 2022-2024 Razmoth
# Copyright (c) 2024-2026 Escartem
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import tempfile

MAX_SOURCE = 64 * 1024 * 1024
MAX_DECODED = 128 * 1024 * 1024
MAX_RGBA = 96 * 1024 * 1024
ROOT = Path(__file__).resolve().parents[1]


def integer(value, low, high, label):
    if type(value) is not int or not low <= value <= high:
        raise ValueError(f"Invalid {label}")
    return value


def digest(value, length, label):
    if not isinstance(value, str) or re.fullmatch(r"[0-9a-f]{" + str(length) + r"}", value) is None:
        raise ValueError(f"Invalid {label}")
    return value


def mip_layout(width, height, mip_count, source_format=25):
    integer(width, 1, 8192, "width"); integer(height, 1, 8192, "height")
    integer(mip_count, 1, 14, "mip count")
    if type(source_format) is not int or source_format not in (4, 25):
        raise ValueError("Only proven BC7(25) or RGBA32(4) source formats are supported")
    if mip_count not in (1, max(width, height).bit_length()):
        raise ValueError("Only complete mip chains are supported")
    result, src, dst = [], 0, 0
    for level in range(mip_count):
        size = width * height * 4 if source_format == 4 else ((width + 3) // 4) * ((height + 3) // 4) * 16
        pixels = width * height * 4
        result.append(dict(level=level, width=width, height=height, source_offset=src,
                           source_bytes=size, rgba_offset=dst, rgba_bytes=pixels))
        src += size; dst += pixels
        width, height = max(1, width // 2), max(1, height // 2)
    if dst > MAX_RGBA:
        raise ValueError("RGBA output exceeds bounded sample limit")
    return result


def validate_selection(selection):
    if not isinstance(selection, dict) or selection.get("schema") != "ufr.pc-graphics-selection.v1":
        raise ValueError("Unsupported selection schema")
    texture = selection.get("texture")
    if not isinstance(selection.get("source"), dict) or not isinstance(texture, dict):
        raise ValueError("Missing source/texture provenance")
    if 'container_binding' in selection and 'external_material_binding' in selection:
        raise ValueError('Local and external material selections are mutually exclusive')
    name = texture.get("name")
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_+.@ -]{1,160}", name):
        raise ValueError("Invalid texture name")
    source_format = texture.get("format")
    if type(source_format) is not int or source_format not in (4, 25):
        raise ValueError("Only proven BC7(25) or RGBA32(4) color samples are supported")
    integer(texture.get("color_space"), 0, 1, "color space")
    mip_layout(texture.get("width"), texture.get("height"), texture.get("mip_count"), source_format)
    digest(texture.get("payload_sha256"), 64, "source texture payload SHA256")
    container = selection.get("container")
    if not isinstance(container, str) or not container.startswith(("assets/", "packages/")) or any(p in ("", ".", "..") for p in container.split("/")) or "\\" in container:
        raise ValueError("Invalid semantic container path")


def read_source(source):
    offset = integer(source.get("offset"), 0, (1 << 63)-1, "source offset")
    size = integer(source.get("bytes"), 1, MAX_SOURCE, "source length")
    expected = digest(source.get("file_md5"), 32, "logical source MD5")
    if source.get("outer_chacha_encrypted") is not False:
        raise ValueError("Encrypted outer slices are unsupported")
    value = source.get("source_path")
    if not isinstance(value, str) or not Path(value).is_absolute() or Path(value).suffix != ".chk":
        raise ValueError("Expected absolute .chk source path")
    with open(value, "rb") as stream:
        stat = os.fstat(stream.fileno())
        import stat as stat_module
        if not stat_module.S_ISREG(stat.st_mode) or offset > stat.st_size or size > stat.st_size - offset:
            raise ValueError("Source slice out of bounds")
        stream.seek(offset); data = stream.read(size)
    if len(data) != size or hashlib.md5(data).hexdigest() != expected:
        raise ValueError("Source slice MD5 mismatch or short read")
    return data


S = bytes.fromhex('E4B9450792822F43F5C92225A94F466D4A718B6C8CEBB2ACCF0C9E013832D3939863DA96E5C4C36B7F2672D797D580BC5DBB55671073B38DE2352947A8603FC5EF68ECBEABC6B85CD8150954F37A40A2300ADC53FADBF178DEADF0B5C1819F3E839031F2FB21288506CACD1ED43CA0C823166E891DE7EE5E42BDCB1350A64E4958DF2C8487B69152DD19F92B4D77BA04A541CE943D5FFC9B799A7E655AB1663456A71ABFEA7D270B592EAE1433C05139C73A2A9DF47CCCD1D670370E75021BE3E9480D242DF7D2B7AFA3A1647BEDF805953B74FD62D00FFF4BAA885B03B4E89CB0171C7657E0A44420D98E11866936FE4C6F616A8FE1188A1299E61F0008F6C2')
K = bytes.fromhex('3AF18C47B2096DEE5124907C18D3A462')
IV = bytes.fromhex('C7125EA904DB3388F20E774965BA1C93')
# AES-like transform uses the game's substituted S-box, not standard AES.
cols = [list(K[i:i + 4]) for i in range(0, 16, 4)]
rc = 1
while len(cols) < 44:
    word = cols[-1].copy()
    if len(cols) % 4 == 0:
        word = [S[x] for x in word[1:] + word[:1]]
        word[0] ^= rc
        rc = ((rc << 1) ^ (0x11B if rc & 128 else 0)) & 255
    cols.append([x ^ y for x, y in zip(word, cols[-4])])


def xt(value):
    return ((value << 1) ^ (0x11B if value & 128 else 0)) & 255


def encrypt(block):
    state = list(block)
    for rnd in range(11):
        if rnd:
            state = [S[x] for x in state]
            state = [state[((c + row) % 4) * 4 + row] for c in range(4) for row in range(4)]
            if rnd < 10:
                for c in range(4):
                    column = state[c * 4:c * 4 + 4]
                    total = column[0] ^ column[1] ^ column[2] ^ column[3]
                    state[c * 4:c * 4 + 4] = [
                        column[i] ^ total ^ xt(column[i] ^ column[(i + 1) % 4]) for i in range(4)]
        state = [x ^ cols[rnd * 4 + i // 4][i % 4] for i, x in enumerate(state)]
    return bytes(state)


def dec(data):
    """Transform at most 256 sampled bytes of a compressed VFS block."""
    result = bytearray(data)
    count = len(data) // 16
    step = 1 if count > 256 else 256 // count if count else 1
    selected = result if len(data) <= 256 else bytearray(
        value for i in range(min(count, 256)) for value in result[i * 16:i * 16 + step])
    previous, output = IV, bytearray()
    for offset in range(0, len(selected), 16):
        keystream = encrypt(previous)
        output.extend(a ^ z for a, z in zip(selected[offset:offset + 16], keystream))
        feedback = [keystream[i] ^ (31 * i & 255) ^
                    ((0xF19AB7752CDD0196 >> (8 * i % 64)) & 255) for i in range(16)]
        previous = bytes(S[((z >> 5) | (z << 3)) & 255] for z in feedback)
    if len(data) <= 256:
        return bytes(output)
    for i in range(min(count, 256)):
        result[i * 16:i * 16 + step] = output[i * step:i * step + step]
    return bytes(result)


def rr(value, count, width=32):
    return ((value >> count) | (value << (width - count))) & ((1 << width) - 1)


def rl(value, count, width=32):
    return rr(value, width - count, width)


def cat(high, low, width=16):
    return (high << width) | low


class Reader:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def take(self, count):
        if count < 0 or count > len(self.data) - self.pos:
            raise ValueError('Truncated VFS structure')
        out = self.data[self.pos:self.pos + count]; self.pos += count
        return out

    def u(self, count):
        return int.from_bytes(self.take(count), 'big')


def lz4inv(data, expected):
    integer(expected, 1, MAX_DECODED, 'LZ4 output length')
    reader, out = Reader(data), bytearray()

    def extended(length):
        if length == 15:
            while True:
                value = reader.u(1); length += value
                if length > expected:
                    raise ValueError('LZ4 length exceeds output')
                if value != 255:
                    break
        return length

    while reader.pos < len(data):
        token = reader.u(1)
        lit, enc = token & 0x33, (token & 0xCC) >> 2
        literal = extended((lit & 3) | (lit >> 2))
        if literal > expected - len(out):
            raise ValueError('LZ4 literal exceeds output')
        out.extend(reader.take(literal))
        if reader.pos == len(data):
            break
        back = reader.u(2)
        count = extended((enc & 3) | (enc >> 2)) + 4
        if not back or back > len(out) or count > expected - len(out):
            raise ValueError('Invalid LZ4 backreference/output length')
        # Overlap-safe repeat, avoids one Python operation per output byte.
        pattern = out[-back:]
        out.extend((pattern * ((count + back - 1) // back))[:count])
    if len(out) != expected:
        raise ValueError('LZ4 decoded size mismatch')
    return bytes(out)


def unpack_bundle(data):
    """Strict subset: flags576/579, encFlags8; no end-relative size assumption."""
    integer(len(data), 48, MAX_SOURCE, 'bundle length')
    r = Reader(data)
    a, signature = r.u(4), r.u(4)
    if signature != (((a ^ 0x4A92F0CD) * 4 & 0xFFFF0000) ^ rr(a ^ 0x4A92F0CD, 14) ^ 0xD8B1E637):
        raise ValueError('Unsupported Endfield VFS magic')
    c2, f2, ef = r.u(2), r.u(4), r.u(4)
    r.u(4)  # Encoded size2: deliberately unused, not understood for this build.
    f1, u1 = r.u(4), r.u(2)
    r.u(4)
    u2 = r.u(2)
    r.u(4)  # Encoded size1: deliberately unused.
    c1 = r.u(2); r.u(1)
    compressed = rr(cat(c1 ^ c2 ^ 0xA121, c2), 18) ^ 0xF74324EE
    uncompressed = rr(cat(u1 ^ u2 ^ 0xA121, u2), 18) ^ 0xF74324EE
    flags, encryption = f1 ^ f2 ^ 0xA7F49310, ef ^ f2
    if flags not in (576, 579) or encryption != 8:
        raise ValueError('Unsupported VFS flags/encryption/header placement')
    integer(compressed, 1, min(MAX_SOURCE, len(data) - 48), 'metadata compressed size')
    integer(uncompressed, 1, 4 * 1024 * 1024, 'metadata decoded size')
    info = data[48:48 + compressed]
    if flags == 579:
        import lz4.block
        try:
            info = lz4.block.decompress(dec(info), uncompressed_size=uncompressed)
        except Exception as error:
            raise ValueError('Invalid compressed VFS metadata') from error
    if len(info) != uncompressed:
        raise ValueError('VFS metadata size mismatch')
    r = Reader(info)

    def count(xor, finish, maximum):
        value = int.from_bytes(r.take(4), 'little') ^ xor
        value = int.from_bytes(value.to_bytes(4, 'little'), 'big')
        value = rr(cat((value & 65535) ^ (value >> 16), value & 65535), 18) ^ finish
        return integer(value, 1, maximum, 'VFS table count')

    block_count = count(0x8A7BF723, 0x91CE0A4F, 512)
    blocks, total = [], 0
    for _ in range(block_count):
        a, b, c, enc_flags, d = [r.u(2) for _ in range(5)]
        enc_flags ^= 0x9CD6
        flag = (c ^ rl(cat((enc_flags & 255) ^ (enc_flags >> 8), enc_flags & 255, 8), 14, 16) ^ 0x523F) & 65535
        size = rr(cat(a ^ c ^ 0xA121, c), 18) ^ 0xF74324EE
        packed = rr(cat(b ^ d ^ 0xA121, d), 18) ^ 0xF74324EE
        if flag not in (0, 5):
            raise ValueError('Unsupported VFS block compression')
        integer(size, 1, MAX_DECODED, 'block decoded size')
        integer(packed, 1, MAX_SOURCE, 'block packed size')
        if flag == 0 and packed != size:
            raise ValueError('Uncompressed VFS block size mismatch')
        total += size
        if total > MAX_DECODED:
            raise ValueError('VFS decoded bundle exceeds bound')
        blocks.append((size, packed, flag))
    nodes = []
    for _ in range(count(0x5DE50A6B, 0xE4C1D9F2, 16)):
        a, b, c, d = r.u(4) ^ 0x8E06A9F8, r.u(4), r.u(4), r.u(4)
        name = bytearray()
        while True:
            byte = r.u(1)
            if byte == 0:
                break
            if len(name) >= 64:
                raise ValueError('VFS node name too long')
            name.append(byte ^ ((len(name) ^ 0x97) & 255))
        e = r.u(4)
        offset = rl(cat(d ^ c ^ 0xDAD76848, c, 32), 14, 64) ^ 0xA4F1A11747816520
        size = rl(cat(b ^ e ^ 0xDAD76848, e, 32), 14, 64) ^ 0xA4F1A11747816520
        try:
            name = name.decode('ascii')
        except UnicodeError as error:
            raise ValueError('Non-ASCII CAB node') from error
        if re.fullmatch(r'CAB-[0-9a-f]{32}(?:\.resS)?', name) is None or size <= 0 or offset > total or size > total - offset:
            raise ValueError('Invalid CAB node name/range')
        nodes.append((name, offset, size))
    if r.pos != len(info):
        raise ValueError('Unconsumed VFS metadata')
    ordered = sorted(nodes, key=lambda n: n[1])
    cursor = 0
    for _, offset, size in ordered:
        if offset != cursor:
            raise ValueError('Overlapping or non-contiguous CAB nodes')
        cursor += size
    # Observed CAB data has up to 15 trailing alignment bytes.
    if not 0 <= total - cursor <= 15 or len(set(n[0] for n in nodes)) != len(nodes):
        raise ValueError('Invalid CAB coverage/duplicate names')
    pos = 48 + ((compressed + 15) & ~15)
    if sum(packed for _, packed, _ in blocks) != len(data) - pos:
        raise ValueError('VFS blocks do not consume exact provenance slice')
    decoded = bytearray()
    for size, packed, flag in blocks:
        block = data[pos:pos + packed]; pos += packed
        decoded.extend(block if flag == 0 else lz4inv(dec(block), size))
    if any(decoded[cursor:]):
        raise ValueError('Nonzero unassigned CAB tail')
    return {name: bytes(decoded[offset:offset + size]) for name, offset, size in nodes}


def decode_mips(payload, width, height, mip_count, source_format=25):
    mips = mip_layout(width, height, mip_count, source_format)
    if sum(m['source_bytes'] for m in mips) != len(payload):
        raise ValueError('Source mip chain byte count mismatch')
    output = bytearray()
    if source_format == 4:
        for mip in mips:
            start = mip['source_offset']
            output.extend(payload[start:start + mip['source_bytes']])
        return bytes(output), mips
    import texture2ddecoder
    for mip in mips:
        start = mip['source_offset']; end = start + mip['source_bytes']
        bgra = texture2ddecoder.decode_bc7(payload[start:end], mip['width'], mip['height'])
        if len(bgra) != mip['rgba_bytes']:
            raise ValueError('BC7 decoder returned invalid byte count')
        rgba = bytearray(bgra)
        rgba[0::4], rgba[2::4] = bgra[2::4], bgra[0::4]
        output.extend(rgba)
    return bytes(output), mips


def verify_container_binding(containers, node, path_id, container):
    """A name in an AssetBundle is provenance only for its actual local PPtr."""
    matches = []
    for bundle_node, path, info in containers:
        if bundle_node != node or path != container or not isinstance(info, dict):
            continue
        asset = info.get('asset')
        if not isinstance(asset, dict):
            continue
        file_id, object_id = asset.get('m_FileID'), asset.get('m_PathID')
        if type(file_id) is int and file_id == 0 and type(object_id) is int and object_id == path_id:
            matches.append(dict(node=node, file_id=0, path_id=path_id))
    if len(matches) != 1:
        raise ValueError('Semantic container does not uniquely reference selected texture in own CAB')
    return matches[0]


def verify_material_binding(containers, materials, node, path_id, container, selected):
    """Prove the explicit AssetBundle -> Material -> named texture-slot PPtrs."""
    if not isinstance(selected, dict) or selected.get('kind') != 'material-texture':
        raise ValueError('Explicit material-texture provenance required')
    material_id = integer(selected.get('material_path_id'), -(1 << 63), (1 << 63)-1, 'material PathID')
    material_name, slot = selected.get('material_name'), selected.get('slot')
    if not material_id or not isinstance(material_name, str) or not material_name or not isinstance(slot, str) or re.fullmatch(r'_[A-Za-z0-9_]{1,127}', slot) is None:
        raise ValueError('Invalid material/slot provenance')
    verify_container_binding(containers, node, material_id, container)
    matches = [tree for own_node, own_id, tree in materials
               if own_node == node and own_id == material_id and tree.get('m_Name') == material_name]
    if len(matches) != 1:
        raise ValueError('Material PPtr/name is absent or ambiguous in own CAB')
    saved = matches[0].get('m_SavedProperties')
    envs = saved.get('m_TexEnvs') if isinstance(saved, dict) else None
    if not isinstance(envs, list):
        raise ValueError('Material texture properties unavailable')
    slots = [row[1] for row in envs if isinstance(row, (list, tuple)) and len(row) == 2 and row[0] == slot]
    if len(slots) != 1 or not isinstance(slots[0], dict):
        raise ValueError('Material texture slot is absent or ambiguous')
    texture = slots[0].get('m_Texture')
    if not isinstance(texture, dict) or type(texture.get('m_FileID')) is not int or texture['m_FileID'] != 0 or type(texture.get('m_PathID')) is not int or texture['m_PathID'] != path_id:
        raise ValueError('Material slot does not reference selected local texture')
    return dict(kind='material-texture', node=node, file_id=0, path_id=path_id,
                material_path_id=material_id, material_name=material_name, slot=slot)


def verify_external_material_binding(containers, materials, externals, texture_node, path_id, container, selected):
    """Prove a separately selected material's serialized external CAB reference."""
    if not isinstance(selected, dict) or selected.get('kind') != 'external-material-texture':
        raise ValueError('Explicit external material-texture provenance required')
    material_node = selected.get('material_node')
    if any(not isinstance(n, str) or re.fullmatch(r'CAB-[0-9a-f]{32}', n) is None
           for n in (texture_node, material_node)) or material_node == texture_node:
        raise ValueError('Distinct canonical texture/material CAB nodes required')
    material_id = integer(selected.get('material_path_id'), -(1 << 63), (1 << 63)-1, 'external material PathID')
    texture_id = integer(path_id, -(1 << 63), (1 << 63)-1, 'external texture PathID')
    file_id = integer(selected.get('external_file_id'), 1, 256, 'external file index')
    material_name, slot, material_container = (selected.get(k) for k in ('material_name', 'slot', 'material_container'))
    if not material_id or not texture_id or not isinstance(material_name, str) or not material_name or \
       not isinstance(slot, str) or re.fullmatch(r'_[A-Za-z0-9_]{1,127}', slot) is None or \
       not isinstance(material_container, str) or not material_container.startswith(('assets/', 'packages/')) or \
       any(p in ('', '.', '..') for p in material_container.split('/')) or '\\' in material_container:
        raise ValueError('Invalid external material identity/slot/container')
    verify_container_binding(containers, texture_node, texture_id, container)
    verify_container_binding(containers, material_node, material_id, material_container)
    matches = [(own_id, tree) for node, own_id, tree in materials if node == material_node and own_id == material_id]
    if len(matches) != 1 or type(matches[0][0]) is not int or matches[0][1].get('m_Name') != material_name:
        raise ValueError('External material PPtr/name is absent or ambiguous')
    saved = matches[0][1].get('m_SavedProperties')
    envs = saved.get('m_TexEnvs') if isinstance(saved, dict) else None
    slots = [r[1] for r in envs if isinstance(r, (list, tuple)) and len(r) == 2 and r[0] == slot] if isinstance(envs, list) else []
    texture = slots[0].get('m_Texture') if len(slots) == 1 and isinstance(slots[0], dict) else None
    if not isinstance(texture, dict) or type(texture.get('m_FileID')) is not int or texture['m_FileID'] != file_id or \
       type(texture.get('m_PathID')) is not int or texture['m_PathID'] != texture_id:
        raise ValueError('Material slot does not reference selected external texture')
    tables = [files for node, files in externals if node == material_node]
    if len(tables) != 1 or not isinstance(tables[0], list) or not file_id <= len(tables[0]) <= 256:
        raise ValueError('External file table absent, ambiguous or index out of bounds')
    reference = tables[0][file_id-1]
    expected = f'archive:/{texture_node}/{texture_node}'
    if not isinstance(reference, dict) or reference.get('path') != expected:
        raise ValueError('External file index does not resolve to selected texture CAB')
    return dict(kind='external-material-texture', texture_node=texture_node, path_id=texture_id,
                file_id=file_id, material_node=material_node, material_path_id=material_id,
                material_name=material_name, material_container=material_container, slot=slot,
                external_path=expected)


def verify_external_material_source(containers, texture_node, path_id, container, selected):
    """Read only the explicitly selected, MD5-verified PC material bundle."""
    if not isinstance(selected, dict) or selected.get('kind') != 'external-material-texture' or \
       not isinstance(selected.get('source'), dict):
        raise ValueError('Explicit bounded external material source required')
    files = unpack_bundle(read_source(selected['source']))
    import UnityPy
    materials, externals, material_containers = [], [], []
    material_node = selected.get('material_node')
    found = 0
    for node, raw in files.items():
        if node.endswith('.resS'):
            continue
        if len(raw) < 64 or int.from_bytes(raw[8:12], 'big') != 22:
            raise ValueError('Unsupported external material serialized schema')
        env = UnityPy.load(raw)
        assets = [f for f in env.files.values() if hasattr(f, 'target_platform')]
        if len(assets) != 1 or str(assets[0].unity_version) != '2021.3.34f5' or int(assets[0].target_platform) != 19:
            raise ValueError('Unsupported external material Unity version/platform')
        if node != material_node:
            continue
        found += 1
        externals.append((node, [dict(path=e.path) for e in assets[0].externals]))
        for obj in env.objects:
            if obj.type.name not in ('AssetBundle', 'Material'):
                continue
            if obj.serialized_type.nodes is None:
                raise ValueError('External material embedded type tree required')
            tree = obj.read_typetree()
            if obj.type.name == 'AssetBundle':
                material_containers.extend((node, path, ref) for path, ref in tree.get('m_Container', []))
            else:
                materials.append((node, obj.path_id, tree))
    if found != 1:
        raise ValueError('Selected external material CAB absent or ambiguous')
    result = verify_external_material_binding([*containers, *material_containers], materials, externals,
                                             texture_node, path_id, container, selected)
    return dict(result, source=selected['source'])


def verify_mobile_target(target, name, container):
    if not isinstance(target, dict) or target.get('name') != name:
        raise ValueError('Mobile target must name the selected texture')
    for field in ('width', 'height', 'format', 'mip_count'):
        integer(target.get(field), 1, 16384, 'mobile '+field)
    value = target.get('evidence_path')
    if not isinstance(value, str):
        raise ValueError('Mobile evidence path required')
    path = Path(value).resolve()
    evidence_root = (ROOT/'validation/20261018-pc-graphics').resolve()
    temporary_root = Path('/tmp').resolve()
    in_temporary_fixture = any(
        item.parent == temporary_root and item.name.startswith('ufr-')
        for item in (path, *path.parents))
    if ((evidence_root not in path.parents and not in_temporary_fixture) or
            path.stat().st_size > 8*1024*1024):
        raise ValueError('Mobile evidence outside bounded validation directory')
    expected = digest(target.get('evidence_sha256'), 64, 'mobile evidence SHA256')
    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != expected:
        raise ValueError('Mobile semantic evidence hash mismatch')
    data = json.loads(raw)
    wanted = (name, target['width'], target['height'], target['format'], target['mip_count'])
    kind = target.get('evidence_kind')
    if kind == 'captured-texture-name' and data.get('schema') == 'ufr.pc-graphics-baseline.v1':
        matches = [t for t in data.get('textures', []) if t.get('name') == name]
        if len(matches) != 1 or tuple(matches[0].get(k) for k in ('name','width','height','format','mipmapCount')) != wanted:
            raise ValueError('Captured mobile semantic match is absent/ambiguous')
        verified = dict(target, evidence_schema=data['schema'], evidence_index=matches[0].get('index'),
                        confidence='exact texture name and captured dimensions; material binding not proven')
    elif kind == 'offline-paired-material' and data.get('schema') == 'ufr.pc-mobile.graphics-asset-inventory.v1':
        selected_id = integer(target.get('path_id'), -(1 << 63), (1 << 63)-1, 'mobile texture PathID')
        color_space = integer(target.get('color_space'), 0, 1, 'mobile color space')
        if not selected_id or target.get('container') != container:
            raise ValueError('Mobile material container/texture identity mismatch')
        matches = []
        for row in data.get('representatives', []):
            if row.get('side') != 'mobile':
                continue
            objects = row.get('objects', [])
            refs = [(o.get('node'), p, ref) for o in objects if o.get('type') == 'AssetBundle'
                    for p, ref in o.get('container', [])]
            materials = [(o.get('node'), o.get('path_id'), {'m_Name':o.get('name'),
                          'm_SavedProperties':o.get('savedProperties')})
                         for o in objects if o.get('type') == 'Material']
            for obj in objects:
                texture = obj.get('texture', {})
                actual = (obj.get('name'), texture.get('m_Width'), texture.get('m_Height'),
                          texture.get('m_TextureFormat'), texture.get('m_MipCount'))
                if obj.get('type') != 'Texture2D' or actual != wanted or obj.get('path_id') != selected_id:
                    continue
                if texture.get('m_ColorSpace') != color_space:
                    raise ValueError('Mobile material texture color space mismatch')
                versions = [v for v in data.get('versions', []) if v.get('node') == obj.get('node')]
                if len(versions) != 1 or versions[0].get('targetPlatform') != 9 or versions[0].get('unityVersion') != '2021.3.34f5':
                    raise ValueError('Unsupported paired mobile Unity platform/version')
                binding = verify_material_binding(refs, materials, obj.get('node'), selected_id,
                                                  container, target.get('container_binding'))
                matches.append(binding)
        if len(matches) != 1:
            raise ValueError('Offline mobile material provenance absent or ambiguous')
        verified = dict(target, evidence_schema=data['schema'], container_binding=matches[0],
                        confidence='exact container -> named material -> local texture slot; offline provenance only')
    elif kind == 'offline-paired-external-material' and data.get('schema') == 'ufr.pc-mobile.external-material-inventory.v1':
        selected_id = integer(target.get('path_id'), -(1 << 63), (1 << 63)-1, 'external mobile texture PathID')
        color_space = integer(target.get('color_space'), 0, 1, 'external mobile color space')
        if not selected_id or target.get('container') != container:
            raise ValueError('External mobile semantic texture identity mismatch')
        matches = []
        for row in data.get('representatives', []):
            if row.get('side') != 'mobile':
                continue
            objects = row.get('objects', [])
            refs = [(o.get('node'), p, ref) for o in objects if o.get('type') == 'AssetBundle'
                    for p, ref in o.get('container', [])]
            materials = [(o.get('node'), o.get('path_id'), {'m_Name':o.get('name'),
                          'm_SavedProperties':o.get('savedProperties')})
                         for o in objects if o.get('type') == 'Material']
            externals = [(e.get('node'), e.get('files')) for e in row.get('externals', [])]
            for obj in objects:
                texture = obj.get('texture', {})
                actual = (obj.get('name'), texture.get('m_Width'), texture.get('m_Height'),
                          texture.get('m_TextureFormat'), texture.get('m_MipCount'))
                if obj.get('type') != 'Texture2D' or actual != wanted or obj.get('path_id') != selected_id:
                    continue
                if type(obj.get('path_id')) is not int or any(type(texture.get(k)) is not int for k in
                        ('m_Width', 'm_Height', 'm_TextureFormat', 'm_MipCount', 'm_ColorSpace')):
                    raise ValueError('External mobile texture fields require strict integers')
                if texture.get('m_ColorSpace') != color_space:
                    raise ValueError('External mobile texture color space mismatch')
                binding = verify_external_material_binding(refs, materials, externals, obj.get('node'),
                                                          selected_id, container, target.get('container_binding'))
                for node in (binding['texture_node'], binding['material_node']):
                    versions = [v for v in row.get('versions', []) if v.get('node') == node]
                    if len(versions) != 1 or type(versions[0].get('targetPlatform')) is not int or \
                       versions[0]['targetPlatform'] != 9 or versions[0].get('unityVersion') != '2021.3.34f5':
                        raise ValueError('Unsupported external mobile Unity platform/version')
                matches.append(binding)
        if len(matches) != 1:
            raise ValueError('External mobile material provenance absent or ambiguous')
        verified = dict(target, evidence_schema=data['schema'], container_binding=matches[0],
                        confidence='exact texture/material containers and external CAB slot; offline provenance only')
    elif kind == 'offline-paired-asset' and data.get('schema') == 'ufr.pc-mobile.graphics-asset-inventory.v1':
        matches = []
        for row in data.get('representatives', []):
            if row.get('side') != 'mobile':
                continue
            refs = [(o.get('node'), p, ref) for o in row.get('objects', [])
                    if o.get('type') == 'AssetBundle' for p, ref in o.get('container', [])]
            for obj in row.get('objects', []):
                t = obj.get('texture', {})
                actual = (obj.get('name'), t.get('m_Width'), t.get('m_Height'), t.get('m_TextureFormat'), t.get('m_MipCount'))
                if actual == wanted and obj.get('path_id') == target.get('path_id'):
                    try:
                        verify_container_binding(refs, obj.get('node'), obj.get('path_id'), container)
                    except ValueError:
                        continue
                    matches.append(obj)
        if len(matches) != 1 or target.get('container') != container:
            raise ValueError('Offline mobile semantic provenance mismatch')
        verified = dict(target, evidence_schema=data['schema'], confidence='same container path, name and PathID')
    else:
        raise ValueError('Unsupported mobile evidence schema/kind')
    return verified


def extract(selection):
    validate_selection(selection)
    source, want = selection['source'], selection['texture']
    logical = read_source(source)
    files = unpack_bundle(logical)
    import UnityPy
    textures, containers, materials = [], [], []
    for name, raw in files.items():
        if name.endswith('.resS'):
            continue
        if len(raw) < 64 or int.from_bytes(raw[8:12], 'big') != 22:
            raise ValueError('Unsupported Unity serialized schema')
        env = UnityPy.load(raw)
        assets = [f for f in env.files.values() if hasattr(f, 'target_platform')]
        if len(assets) != 1 or str(assets[0].unity_version) != '2021.3.34f5' or int(assets[0].target_platform) != 19:
            raise ValueError('Unsupported Unity version/platform')
        for obj in env.objects:
            if obj.type.name not in ('Texture2D', 'AssetBundle', 'Material'):
                continue
            if obj.serialized_type.nodes is None:
                raise ValueError('Embedded type tree required')
            tree = obj.read_typetree()
            if obj.type.name == 'AssetBundle':
                containers.extend((name, path, ref) for path, ref in tree.get('m_Container', []))
            elif obj.type.name == 'Material':
                materials.append((name, obj.path_id, tree))
            elif tree.get('m_Name') == want['name']:
                textures.append((name, obj.path_id, tree, obj.byte_start, obj.byte_size))
    if len(textures) != 1:
        raise ValueError('Texture/container semantic provenance mismatch')
    node, path_id, tree, object_offset, object_bytes = textures[0]
    if 'external_material_binding' in selection:
        binding = verify_external_material_source(containers, node, path_id, selection['container'], selection['external_material_binding'])
    elif 'container_binding' in selection:
        binding = verify_material_binding(containers, materials, node, path_id, selection['container'], selection['container_binding'])
    else:
        binding = verify_container_binding(containers, node, path_id, selection['container'])
    for key, actual in [('width','m_Width'),('height','m_Height'),('format','m_TextureFormat'),('mip_count','m_MipCount'),('color_space','m_ColorSpace')]:
        if type(tree.get(actual)) is not int or tree[actual] != want[key]:
            raise ValueError(f'Texture schema differs from selected {key}')
    if tree.get('m_MipsStripped') != 0:
        raise ValueError('Stripped mip chains unsupported')
    stream = tree.get('m_StreamData')
    if not isinstance(stream, dict) or not isinstance(stream.get('path'), str):
        raise ValueError('External CAB resource stream required')
    resource = node + '.resS'
    if stream['path'] != f'archive:/{node}/{resource}' or resource not in files:
        raise ValueError('Resource path does not match own CAB')
    offset = integer(stream.get('offset'), 0, MAX_DECODED, 'texture stream offset')
    size = integer(stream.get('size'), 1, MAX_DECODED, 'texture stream size')
    if offset > len(files[resource]) or size > len(files[resource]) - offset:
        raise ValueError('Texture resource slice outside CAB')
    payload = files[resource][offset:offset + size]
    if hashlib.sha256(payload).hexdigest() != want['payload_sha256']:
        raise ValueError('Selected texture payload SHA256 mismatch')
    rgba, mips = decode_mips(payload, want['width'], want['height'], want['mip_count'], want['format'])
    descriptor = dict(schema='ufr.texture-upload-sample.v1', name=want['name'], source=source,
                      source_md5=source['file_md5'], source_payload_sha256=want['payload_sha256'],
                      source_format=want['format'], destination_format=4, destination_format_name='RGBA32',
                      container=selection['container'], container_binding=binding, path_id=path_id, node=node,
                      object_offset=object_offset, object_bytes=object_bytes,
                      width=want['width'], height=want['height'], mip_count=want['mip_count'],
                      color_space=want['color_space'], linear=want['color_space'] == 0,
                      orientation='decoder native; no vertical flip applied; verify against mobile UV',
                      sampler=tree.get('m_TextureSettings'), payload_bytes=len(rgba),
                      sha256=hashlib.sha256(rgba).hexdigest(), mips=mips)
    if 'mobile_target' in selection:
        descriptor['mobile_target'] = verify_mobile_target(selection['mobile_target'], want['name'], selection['container'])
    return descriptor, rgba


def output_directory(path):
    resolved = path.resolve()
    allowed = (ROOT / 'validation/20261018-pc-graphics').resolve()
    tmp = Path(tempfile.gettempdir()).resolve()
    in_validation = resolved == allowed or allowed in resolved.parents
    in_tmp = any(p.parent == tmp and p.name.startswith('ufr-pc-assets-') for p in (resolved, *resolved.parents))
    if not (in_validation or in_tmp) or any(p.lower() in ('vfs', 'containers') or p.lower().endswith('.app') for p in resolved.parts):
        raise ValueError('Output restricted to validation evidence or /tmp/ufr-pc-assets-*')
    return resolved


def write_result(descriptor, payload, directory):
    name = descriptor.get('name')
    if not isinstance(name, str) or re.fullmatch(r'[A-Za-z0-9_+.@ -]{1,160}', name) is None:
        raise ValueError('Invalid output basename')
    if descriptor.get('schema') != 'ufr.texture-upload-sample.v1' or descriptor.get('payload_bytes') != len(payload) or descriptor.get('sha256') != hashlib.sha256(payload).hexdigest():
        raise ValueError('Output descriptor/payload mismatch')
    directory = output_directory(directory)
    directory.mkdir(parents=True, exist_ok=True)
    raw, meta = directory / (name + '.rgba-mips'), directory / (name + '.json')
    if raw.exists() or meta.exists():
        raise ValueError('Refusing to overwrite existing result')
    descriptor = dict(descriptor, payload_path=str(raw))
    # Exclusive creation; paths never originate from container/node metadata.
    created = []
    try:
        with raw.open('xb') as stream:
            created.append(raw); stream.write(payload)
        with meta.open('x') as stream:
            created.append(meta); json.dump(descriptor, stream, ensure_ascii=False, indent=2); stream.write('\n')
    except Exception:
        for path in reversed(created):
            path.unlink(missing_ok=True)
        raise
    return meta


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--selection', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--deps', type=Path, help='Existing dependency site-packages directory')
    args = parser.parse_args()
    output_directory(args.output_dir)  # Reject unsafe destination before reading source.
    if args.deps:
        sys.path.insert(0, str(args.deps.resolve()))
    if args.selection.stat().st_size > 128 * 1024:
        raise ValueError('Selection manifest too large')
    selection = json.loads(args.selection.read_text())
    descriptor, payload = extract(selection)
    result = write_result(descriptor, payload, args.output_dir)
    print(json.dumps(dict(descriptor=str(result), bytes=len(payload), sha256=descriptor['sha256'])))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, ImportError, KeyError, TypeError) as error:
        print(f'pc_graphics_extract: {error}', file=sys.stderr)
        raise SystemExit(1)
