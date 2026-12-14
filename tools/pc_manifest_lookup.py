#!/usr/bin/env python3
"""Read-only, bounded Endfield PC hgmmap -> BLC -> selected texture lookup.

No AB discovery/iteration: only the requested manifest hash slots and their exact
BLC-selected slices are opened. Optional inspection imports the existing bounded
pc_graphics_extract reader without modifying it. All game inputs use rb; the only
permitted output file is validation/20261018-pc-graphics/pc-manifest-lookup.json.
Requires brotli, cryptography; --inspect also requires UnityPy and lz4.
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import struct
import sys
import zlib

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / 'validation/20261018-pc-graphics/pc-manifest-lookup.json'
DEFAULT_PC = Path(os.environ.get(
    'ENDFIELD_PC_DIR', Path.home() / 'Games/Arknights Endfield'))
MAX_INPUT = 64 * 1024 * 1024
MAX_MANIFEST = 256 * 1024 * 1024
MASK64 = (1 << 64) - 1
KEY = base64.b64decode('6VsxesT4KFadI6hr8nHctT6Eb6dckk1nHbqOOPTKUuE=')
TARGETS = [f'assets/beyond/arts/entity/actor/girl/endminf/textures/t_actor_endminf_{part}_d.tga'
           for part in ('body_01', 'face_01', 'cloth_01', 'cloth_03', 'cloth_04', 'hair_01', 'iris_01')]
CONTROLS = ['assets/beyond/arts/entity/actor/lady/zhuangfy/textures/t_actor_zhuangfy_body_01_d.tga',
            'assets/beyond/initialassets/ui/sprites/inputmanager/icon_virtualmouse.png']


def path_hash(path: str | None) -> int:
    """GetABStringPathHashWithoutBurst: alternating signed UTF16 DJB2-XOR, ASCII lower.

    iOS 0x3184fac..0x3185034; PC managed wrapper RVA 0x8bb8ee0.
    Empty/null wrapper inputs return zero (the raw pointer hash of empty differs).
    """
    if not path:
        return 0
    encoded = path.encode('utf-16le', 'surrogatepass')
    hashes = [5381, 5381]
    for j, (unit,) in enumerate(struct.iter_unpack('<H', encoded)):
        if unit == 0:
            break
        if 65 <= unit <= 90:
            unit += 32
        if unit >= 32768:
            unit -= 65536
        lane = j & 1
        hashes[lane] = ((hashes[lane] * 33) ^ unit) & MASK64
    return (hashes[0] + hashes[1] * 0x5D588B65) & ((1 << 60) - 1)


def decompress(data: bytes, maximum: int) -> bytes:
    import brotli
    decoder = brotli.Decompressor()
    output = bytearray()
    try:
        for p in range(0, len(data), 4096):
            output.extend(decoder.process(data[p:p + 4096]))
            if len(output) > maximum:
                raise ValueError('Brotli output exceeds bound')
        if not decoder.is_finished():
            raise ValueError('Truncated Brotli stream')
    except brotli.error as exc:
        raise ValueError('Invalid Brotli stream') from exc
    return bytes(output)


class Buffer:
    def __init__(self, data: bytes):
        self.data = data

    def take(self, offset: int, length: int) -> bytes:
        if offset < 0 or length < 0 or offset > len(self.data) or length > len(self.data) - offset:
            raise ValueError('Binary range outside input')
        return self.data[offset:offset + length]

    def unpack(self, fmt: str, offset: int):
        return struct.unpack(fmt, self.take(offset, struct.calcsize(fmt)))

    def i32(self, offset: int) -> int:
        return self.unpack('<i', offset)[0]


class Manifest(Buffer):
    """Observed manifest schema; offsets are decoded-file-relative unless noted."""
    def __init__(self, data: bytes):
        super().__init__(data)
        if len(data) > MAX_MANIFEST or self.unpack('<I', 0)[0] != 0xFF11FF11:
            raise ValueError('Unsupported manifest head/size')
        pos = 4

        def utf16():
            nonlocal pos
            count = self.i32(pos)
            if not 0 <= count <= 4096:
                raise ValueError('Invalid manifest header string')
            value = self.take(pos + 4, count * 2).decode('utf-16le')
            pos += 4 + count * 2
            return value

        self.version = utf16()
        if self.unpack('<I', pos)[0] != 0xF1F2F3F4:
            raise ValueError('Unsupported second manifest head')
        pos += 4
        self.hash = utf16()
        self.perforce_cl = utf16()
        self.sections = {}
        for name in ('assets', 'bundle_table', 'bundle_array', 'data'):
            size = self.i32(pos)
            pos += 4
            self.take(pos, size)
            self.sections[name] = (pos, size)
            pos += size
        # Four trailing bytes are observed, with unknown semantics. Do not call CRC.
        self.trailer = self.take(pos, 4).hex()
        if pos + 4 != len(data):
            raise ValueError('Unconsumed manifest bytes')
        self.asset_capacity = self.i32(self.sections['assets'][0])
        self.bundle_capacity = self.i32(self.sections['bundle_table'][0])
        self.bundle_count = self.i32(self.sections['bundle_array'][0])
        if (not 0 < self.asset_capacity <= 2_000_000 or
                self.sections['assets'][1] != 4 + self.asset_capacity * 32 or
                not 0 < self.bundle_capacity <= 1_000_000 or
                self.sections['bundle_table'][1] != 4 + self.bundle_capacity * 56 or
                self.bundle_count != self.bundle_capacity or
                self.sections['bundle_array'][1] != 4 + self.bundle_count * 48):
            raise ValueError('Unsupported manifest table geometry')

    @classmethod
    def from_compressed(cls, data: bytes):
        if len(data) > MAX_INPUT:
            raise ValueError('Compressed manifest exceeds bound')
        return cls(decompress(data, MAX_MANIFEST))

    def data_at(self, relative: int, size: int) -> int:
        start, count = self.sections['data']
        if relative < 0 or size < 0 or relative > count or size > count - relative:
            raise ValueError('Reference outside shared data section')
        return start + relative

    def ref_string(self, relative: int, compressed: bool) -> str:
        pos = self.data_at(relative, 4)
        size = self.i32(pos)
        if not 0 <= size <= 16384:
            raise ValueError('Unsupported referenced string size')
        self.data_at(relative + 4, size)
        data = self.take(pos + 4, size)
        if compressed:
            data = decompress(data, 8192)
        return data.decode('utf-16le')

    def bundle(self, index: int) -> dict:
        if not 0 <= index < self.bundle_count:
            raise ValueError('Bundle index outside array')
        pos = self.sections['bundle_array'][0] + 4 + index * 48
        number, name, deps, reverse, direct, flags, hash_name, hash_version, category, pad = self.unpack('<6i2Q2i', pos)
        if number != index:
            raise ValueError('Bundle array index mismatch')
        return dict(index=index, record_offset=pos, name=self.ref_string(name, False),
                    name_reference=name, dependencies_reference=deps, reverse_dependencies_reference=reverse,
                    direct_dependencies_reference=direct, flags=flags, hash_name=hex(hash_name),
                    hash_version=hex(hash_version), category=category)

    def lookup(self, path: str) -> dict | None:
        value = path_hash(path)
        start, size = self.sections['assets']
        slot = value % self.asset_capacity
        slot_pos = start + 4 + slot * 8
        offset, count = self.unpack('<ii', slot_pos)
        record_start = 4 + self.asset_capacity * 8
        if count < 0 or count > self.asset_capacity:
            raise ValueError('Invalid slot count')
        if count and (offset < record_start or (offset - record_start) % 24 or offset + count * 24 > size):
            raise ValueError('Asset slot outside record region')
        matches = []
        for j in range(count):
            pos = start + offset + j * 24
            actual, reference, index, asset_size, padding = self.unpack('<Q4i', pos)
            if actual != value:
                continue
            stored = self.ref_string(reference, True)
            # Guard collisions: a matching 60-bit head is insufficient provenance.
            if path_hash(stored) != actual:
                raise ValueError('Stored path hash mismatch')
            if stored != path.lower():
                raise ValueError('Hash collision or unsupported path normalization')
            matches.append(dict(path=stored, path_hash=f'0x{value:015x}', slot=slot,
                                slot_offset=slot_pos, slot_bucket_count=count, record_offset=pos,
                                path_reference=reference, asset_size=asset_size, bundle=self.bundle(index)))
        if len(matches) > 1:
            raise ValueError('Ambiguous duplicate asset path')
        return matches[0] if matches else None

    def summary(self) -> dict:
        return dict(decoded_bytes=len(self.data), decoded_sha256=hashlib.sha256(self.data).hexdigest(),
                    version=self.version, hash=self.hash, perforce_cl=self.perforce_cl,
                    sections={k: dict(offset=v[0], bytes=v[1]) for k, v in self.sections.items()},
                    asset_capacity=self.asset_capacity, bundle_count=self.bundle_count,
                    trailer_hex=self.trailer, trailer_meaning='UNKNOWN')


def chacha(data: bytes, nonce: bytes) -> bytes:
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms
    # Original ChaCha20 layout equals IETF counter1 for this bounded (<2^32 blocks) input.
    return Cipher(algorithms.ChaCha20(KEY, struct.pack('<I', 1) + nonce), mode=None).decryptor().update(data)


class Cursor(Buffer):
    def __init__(self, data):
        super().__init__(data)
        self.pos = 0

    def read(self, size):
        value = self.take(self.pos, size)
        self.pos += size
        return value

    def number(self, fmt):
        return struct.unpack(fmt, self.read(struct.calcsize(fmt)))[0]

    def string(self):
        return self.read(self.number('<H')).decode('utf-8')


def read_catalog(path: Path, wanted: set[str]) -> dict:
    if not 16 <= path.stat().st_size <= MAX_INPUT:
        raise ValueError('BLC size outside bound')
    raw = path.read_bytes()
    if raw[:4] != struct.pack('<i', 3):
        raise ValueError('Unsupported BLC nonce protocol')
    plain = chacha(raw[12:], raw[:12])
    if zlib.crc32(plain[:-4]) & 0xffffffff != struct.unpack('<I', plain[-4:])[0]:
        raise ValueError('BLC CRC mismatch')
    r = Cursor(plain[:-4])
    code_version, version = r.number('<i'), r.number('<i')
    if code_version != 5:
        raise ValueError('Only proven BLC v5 supported')
    group = r.string()
    r.read(8)
    file_count, total = r.number('<i'), r.number('<q')
    r.read(1)
    chunks = r.number('<i')
    if not 0 <= file_count <= 1_000_000 or not 0 <= chunks <= 10000:
        raise ValueError('Invalid BLC counts')
    selected, seen = [], 0
    for _ in range(chunks):
        chunk = r.read(16).hex().upper() + '.chk'
        chunk_md5 = r.read(16).hex()
        chunk_size = r.number('<q')
        r.read(9)
        count = r.number('<i')
        if not 0 <= count <= file_count - seen:
            raise ValueError('Invalid chunk file count')
        for _ in range(count):
            name = r.string()
            r.read(8)
            file_chunk, md5 = r.read(16).hex().upper() + '.chk', r.read(16).hex()
            offset, length = r.number('<q'), r.number('<q')
            r.read(1)
            encryption = r.number('<B')
            if encryption not in (0, 1):
                raise ValueError('Unknown outer encryption')
            seed = r.number('<q') if encryption else 0
            r.read(8)
            if file_chunk != chunk or offset < 0 or length <= 0 or length > chunk_size - offset:
                raise ValueError('BLC slice outside declared chunk')
            if name in wanted:
                selected.append(dict(name=name, source_path=str(path.parent / chunk), offset=offset,
                                     bytes=length, file_md5=md5, outer_chacha_encrypted=bool(encryption),
                                     iv_seed=seed, chunk=dict(name=chunk, bytes=chunk_size, content_md5=chunk_md5)))
            seen += 1
    if seen != file_count or len(selected) != len({s['name'] for s in selected}):
        raise ValueError('BLC counts or selected names inconsistent')
    return dict(blc_path=str(path), blc_sha256=hashlib.sha256(raw).hexdigest(), crc_verified=True,
                name=group, code_version=code_version, content_version=version, file_count=file_count,
                chunks_bytes=total, trailer_hex=r.read(len(r.data) - r.pos).hex(), files=selected)


def read_source(entry: dict) -> bytes:
    length, offset = entry['bytes'], entry['offset']
    if type(length) is not int or type(offset) is not int or not 0 < length <= MAX_INPUT or offset < 0:
        raise ValueError('Invalid selected slice bounds')
    path = Path(entry['source_path'])
    with path.open('rb') as stream:
        stream.seek(0, 2)
        if offset + length > stream.tell():
            raise ValueError('Selected slice outside physical CHK')
        stream.seek(offset)
        data = stream.read(length)
    if entry['outer_chacha_encrypted']:
        data = chacha(data, struct.pack('<iq', 3, entry['iv_seed']))
    if len(data) != length or hashlib.md5(data).hexdigest() != entry['file_md5']:
        raise ValueError('Selected logical slice MD5 mismatch')
    return data


def inspect_bundle(source: dict, rows: list[dict]) -> list[dict]:
    """Validate exact CAB/PPtr/container identities; no RGBA or GPU work."""
    import UnityPy
    spec = importlib.util.spec_from_file_location('pc_graphics_extract', ROOT / 'tools/pc_graphics_extract.py')
    ex = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ex)
    files = ex.unpack_bundle(ex.read_source(source))
    containers, textures, results = [], [], []
    for node, raw in files.items():
        if node.endswith('.resS'):
            continue
        env = UnityPy.load(raw)
        assets = [f for f in env.files.values() if hasattr(f, 'target_platform')]
        if len(assets) != 1 or int(assets[0].target_platform) != 19 or str(assets[0].unity_version) != '2021.3.34f5':
            raise ValueError('Unsupported serialized platform/version')
        for obj in env.objects:
            if obj.type.name not in ('AssetBundle', 'Texture2D'):
                continue
            if obj.serialized_type.nodes is None:
                raise ValueError('Embedded type tree required')
            tree = obj.read_typetree()
            if obj.type.name == 'AssetBundle':
                containers.extend((node, path, ref) for path, ref in tree.get('m_Container', []))
            else:
                textures.append((node, obj.path_id, tree, obj.byte_start, obj.byte_size))
    for row in rows:
        matched = []
        for node, path_id, tree, object_offset, object_bytes in textures:
            binding = [(n, p, ref) for n, p, ref in containers if n == node and p == row['path'] and
                       ref.get('asset', {}).get('m_FileID') == 0 and ref.get('asset', {}).get('m_PathID') == path_id]
            if not binding:
                continue
            ex.verify_container_binding(containers, node, path_id, row['path'])
            stream = tree.get('m_StreamData', {})
            resource = node + '.resS'
            if resource not in files or stream.get('path') != f'archive:/{node}/{resource}':
                raise ValueError('Texture stream not in own CAB')
            start, length = stream['offset'], stream['size']
            if start < 0 or length <= 0 or length > len(files[resource]) - start:
                raise ValueError('Texture payload outside resource node')
            payload = files[resource][start:start + length]
            texture = dict(name=tree['m_Name'], width=tree['m_Width'], height=tree['m_Height'],
                           format=tree['m_TextureFormat'], mip_count=tree['m_MipCount'],
                           color_space=tree['m_ColorSpace'], payload_sha256=hashlib.sha256(payload).hexdigest())
            selection = dict(schema='ufr.pc-graphics-selection.v1', source=source,
                             container=row['path'], texture=texture)
            ex.validate_selection(selection)
            if tree.get('m_MipsStripped') != 0 or sum(m['source_bytes'] for m in ex.mip_layout(texture['width'], texture['height'], texture['mip_count'])) != length:
                raise ValueError('Incomplete BC7 mip chain')
            matched.append(dict(selection=selection, node=node, path_id=path_id,
                                object_offset=object_offset, object_bytes=object_bytes,
                                resource_stream=stream, mips_stripped=tree['m_MipsStripped'],
                                sampler=tree.get('m_TextureSettings'), slice_md5_verified=True))
        if len(matched) != 1:
            raise ValueError('Requested container has no unique Texture2D')
        results.extend(matched)
    return results


def run(pc_root: Path, paths: list[str], inspect: bool = False) -> dict:
    if not 0 < len(paths) <= 32 or len(set(paths)) != len(paths):
        raise ValueError('Require 1..32 unique logical paths')
    vfs = pc_root.resolve() / 'Endfield_Data/StreamingAssets/VFS'
    manifest_catalog = read_catalog(vfs / '1CDDBF1F/1CDDBF1F.blc', {'Data/Bundles/Windows/manifest.hgmmap'})
    if len(manifest_catalog['files']) != 1:
        raise ValueError('Manifest BLC entry missing')
    raw = read_source(manifest_catalog['files'][0])
    manifest = Manifest.from_compressed(raw)
    lookups = [dict(requested_path=p, hit=manifest.lookup(p)) for p in paths]
    wanted = {'Data/Bundles/Windows/' + r['hit']['bundle']['name'] for r in lookups if r['hit']}
    catalogs, sources = [], {}
    for group in ('0CE8FA57', '7064D8E2'):
        prefix = 'initial/' if group == '0CE8FA57' else 'main/'
        names = {p for p in wanted if p.startswith('Data/Bundles/Windows/' + prefix)}
        if not names:
            continue
        catalog = read_catalog(vfs / group / (group + '.blc'), names)
        if {x['name'] for x in catalog['files']} != names:
            raise ValueError('Manifest -> BLC selected entries incomplete')
        catalogs.append(catalog)
        sources.update({x['name']: x for x in catalog['files']})
    selected, inspected = {}, []
    for row in lookups:
        if not row['hit']:
            continue
        name = 'Data/Bundles/Windows/' + row['hit']['bundle']['name']
        source = sources[name]
        row['source'] = source
        selected.setdefault(name, []).append(row['hit'])
    for name, rows in selected.items():
        if inspect:
            inspected.extend(inspect_bundle(sources[name], rows))
        else:
            read_source(sources[name])
    return dict(schema='ufr.pc-manifest-lookup.v1', source_root=str(pc_root.resolve()),
                manifest_catalog=manifest_catalog, manifest=manifest.summary(), catalogs=catalogs,
                lookups=lookups, inspected_textures=inspected,
                bounds=dict(requested_paths=len(paths), selected_ab_slices=len(selected),
                            selected_ab_bytes=sum(sources[n]['bytes'] for n in selected),
                            ab_directory_traversal=False, runtime_or_gpu_used=False))


def output_path(path: Path) -> Path:
    resolved = path.resolve()
    if resolved != REPORT.resolve() or path.is_symlink() or resolved.exists():
        raise ValueError('Output must be the new workspace pc-manifest-lookup.json')
    return resolved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pc-root', type=Path, default=DEFAULT_PC)
    parser.add_argument('--path', action='append', dest='paths')
    parser.add_argument('--controls', action='store_true')
    parser.add_argument('--inspect', action='store_true')
    parser.add_argument('--deps', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    target = output_path(args.output) if args.output else None
    if args.deps:
        sys.path.insert(0, str(args.deps.resolve()))
    result = run(args.pc_root, (args.paths or TARGETS) + (CONTROLS if args.controls else []), args.inspect)
    encoded = json.dumps(result, ensure_ascii=False, indent=2) + '\n'
    if target:
        with target.open('x') as stream:
            stream.write(encoded)
        print(json.dumps(dict(output=str(target), bounds=result['bounds'], hits=sum(bool(x['hit']) for x in result['lookups']),
                              textures=len(result['inspected_textures'])), ensure_ascii=False))
    else:
        print(encoded, end='')


if __name__ == '__main__':
    main()
