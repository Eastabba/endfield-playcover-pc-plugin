#!/usr/bin/env python3
"""Bounded, read-only extraction of all 247 actor diffuse textures (37 groups).

Provenance is the existing validation/20261018-pc-graphics/all-character-inventory.json
diffuse selection.  Only the exact manifest-selected BLC slices named there are read;
each unique source AB is opened once.  The CAB, semantic container, local PPtr,
.resS path, full source mip chain, dimensions, colour space and format are validated
from the serialized type tree.  Original BC7 bytes are preserved byte-for-byte
(no BC7->RGBA decode).  Actual RGBA32 (format 4) payloads are written as RGBA32.

Writes only:
  tools/extract_all_actor_diffuse.py
  validation/20261018-pc-graphics/all-actor-diffuse/**
  validation/20261018-pc-graphics/all-actor-diffuse-summary.{json,md}

This tool never writes to the game, its container or any VFS path.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import sys
import time

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[1]
VALIDATION = ROOT / 'validation/20261018-pc-graphics'
INVENTORY = VALIDATION / 'all-character-inventory.json'
OUT = VALIDATION / 'all-actor-diffuse'
SUMMARY_JSON = VALIDATION / 'all-actor-diffuse-summary.json'
SUMMARY_MD = VALIDATION / 'all-actor-diffuse-summary.md'
PC = Path(os.environ.get('ENDFIELD_PC_DIR', Path.home() / 'Games/Arknights Endfield'))
VFS = PC / 'Endfield_Data/StreamingAssets/VFS'
BUNDLE_PREFIX = 'Data/Bundles/Windows/'
EXPECTED_TEXTURES = 247
EXPECTED_GROUPS = 37
EXPECTED_FIRST_ENDMIN = dict(
    name='T_actor_endminf_body_01_D',
    payload_bytes=1398128,
    payload_sha256='41fa00986cd7815eb12b5f46097701e1600c6bc44ec7efef50d9147b96373d64')
KNOWN_ENDMIN_BYTES = {
    'T_actor_endminf_body_01_D': 1398128,
    'T_actor_endminf_face_01_D': 1398128,
    'T_actor_endminf_cloth_01_D': 5592432,
    'T_actor_endminf_cloth_03_D': 1398128,
    'T_actor_endminf_cloth_04_D': 1398128,
    'T_actor_endminf_hair_01_D': 5592432,
    'T_actor_endminf_iris_01_D': 349552,
}
FORMATS = {
    25: dict(name='BC7', extension='.bc7-mips', destination=25, destination_name='BC7'),
    4: dict(name='RGBA32', extension='.rgba32-mips', destination=4, destination_name='RGBA32'),
}
NAME_RE = re.compile(r'[A-Za-z0-9_+.@ -]{1,160}')
ACTOR_RE = re.compile(r'[A-Za-z0-9_+-]+(?:/[A-Za-z0-9_+-]+)*')


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pml = load_module('pc_manifest_lookup', ROOT / 'tools/pc_manifest_lookup.py')
extractor = load_module('pc_graphics_extract', ROOT / 'tools/pc_graphics_extract.py')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def require_int(value, low, high, label):
    if type(value) is not int or not low <= value <= high:
        raise ValueError('Invalid ' + label)
    return value


def mip_ranges(width, height, mip_count, fmt):
    """Exact mip byte ranges from the serialized m_MipCount, never inferred."""
    require_int(width, 1, 8192, 'width')
    require_int(height, 1, 8192, 'height')
    require_int(mip_count, 1, 14, 'mip count')
    full = max(width, height).bit_length()
    if mip_count > full:
        raise ValueError('mip count exceeds complete chain')
    result, offset, w, h = [], 0, width, height
    for level in range(mip_count):
        if fmt == 25:
            size = ((w + 3) // 4) * ((h + 3) // 4) * 16
        elif fmt == 4:
            size = w * h * 4
        else:
            raise ValueError('Unsupported source format')
        result.append(dict(level=level, width=w, height=h,
                           sourceOffset=offset, sourceBytes=size))
        offset += size
        w, h = max(1, w // 2), max(1, h // 2)
    return result, offset, mip_count == full


def read_catalog(rows):
    wanted = {BUNDLE_PREFIX + row['bundle'] for row in rows}
    catalog = pml.read_catalog(VFS / '7064D8E2/7064D8E2.blc', wanted)
    if {entry['name'] for entry in catalog['files']} != wanted:
        raise ValueError('Selected diffuse BLC coverage is incomplete')
    return catalog, {entry['name']: entry for entry in catalog['files']}


def parse_bundle(files):
    """Parse exactly the CAB nodes supplied by the validated source slice."""
    import UnityPy

    parsed = dict(cabs=[], containers=[], textures=[], materials=[])
    for node, raw in sorted(files.items()):
        if node.endswith('.resS'):
            continue
        if len(raw) < 64 or int.from_bytes(raw[8:12], 'big') != 22:
            raise ValueError('Unsupported Unity serialized schema in ' + node)
        env = UnityPy.load(raw)
        assets = [f for f in env.files.values() if hasattr(f, 'target_platform')]
        if len(assets) != 1:
            raise ValueError('Expected one serialized file in ' + node)
        version = str(assets[0].unity_version)
        platform = int(assets[0].target_platform)
        if version != '2021.3.34f5' or platform != 19:
            raise ValueError('Unsupported Unity version/platform in ' + node)
        bundle_objects = 0
        for obj in env.objects:
            if obj.type.name not in ('AssetBundle', 'Texture2D', 'Material'):
                continue
            if obj.serialized_type.nodes is None:
                raise ValueError('Embedded type tree required in ' + node)
            tree = obj.read_typetree()
            if obj.type.name == 'AssetBundle':
                bundle_objects += 1
                for path, ref in tree.get('m_Container', []):
                    parsed['containers'].append(dict(
                        node=node, path=path, ref=ref,
                        asset_offset=obj.byte_start, asset_bytes=obj.byte_size))
            elif obj.type.name == 'Texture2D':
                parsed['textures'].append(dict(
                    node=node, path_id=obj.path_id, tree=tree,
                    object_offset=obj.byte_start, object_bytes=obj.byte_size))
            else:
                parsed['materials'].append(dict(
                    node=node, path_id=obj.path_id, tree=tree,
                    object_offset=obj.byte_start, object_bytes=obj.byte_size))
        if bundle_objects != 1:
            raise ValueError('Expected one AssetBundle object in ' + node)
        parsed['cabs'].append(dict(
            node=node, bytes=len(raw), unity_version=version,
            target_platform=platform, bundle_objects=bundle_objects,
            objects=len(env.objects)))
    if not parsed['cabs']:
        raise ValueError('No CAB node in source slice')
    return parsed


def material_refs(parsed, node, texture_path_id):
    """Exact same-CAB PC material slots; no mobile or inferred mapping."""
    result = []
    for material in parsed['materials']:
        if material['node'] != node:
            continue
        saved = material['tree'].get('m_SavedProperties')
        envs = saved.get('m_TexEnvs') if isinstance(saved, dict) else None
        if not isinstance(envs, list):
            continue
        slots = []
        for row in envs:
            if isinstance(row, dict):
                slot, value = row.get('first'), row.get('second')
            elif isinstance(row, (list, tuple)) and len(row) == 2:
                slot, value = row[0], row[1]
            else:
                continue
            if not isinstance(slot, str) or not isinstance(value, dict):
                continue
            ref = value.get('m_Texture')
            if (isinstance(ref, dict) and type(ref.get('m_FileID')) is int
                    and ref['m_FileID'] == 0 and type(ref.get('m_PathID')) is int
                    and ref['m_PathID'] == texture_path_id):
                slots.append(slot)
        if not slots:
            continue
        container = None
        for candidate in parsed['containers']:
            ref = candidate['ref'].get('asset', {}) if isinstance(candidate['ref'], dict) else {}
            if (candidate['node'] == node and type(ref.get('m_FileID')) is int
                    and ref['m_FileID'] == 0 and ref.get('m_PathID') == material['path_id']):
                container = candidate['path']
                break
        result.append(dict(
            name=material['tree'].get('m_Name'), path_id=material['path_id'],
            container=container, slots=sorted(set(slots)),
            baseMap='_BaseMap' in slots,
            mapping_basis='exact same-CAB PC Material m_TexEnvs PPtr; no mobile mapping'))
    return sorted(result, key=lambda m: (str(m['name']), m['path_id']))


def validate_row(row, source, parsed):
    node, path_id, tree, match = None, None, None, None
    expected_stem = Path(row['path']).stem.casefold()
    for texture in parsed['textures']:
        actual_name = texture['tree'].get('m_Name')
        if not isinstance(actual_name, str) or actual_name.casefold() != expected_stem:
            continue
        try:
            binding = extractor.verify_container_binding(
                [(c['node'], c['path'], c['ref']) for c in parsed['containers']],
                texture['node'], texture['path_id'], row['path'])
        except ValueError:
            continue
        if match is not None:
            raise ValueError('Texture/container match is ambiguous')
        node, path_id, tree, match = (
            texture['node'], texture['path_id'], texture['tree'], binding)
    if match is None:
        raise ValueError('No exact Texture2D/container/PPtr match')
    name = tree.get('m_Name')
    if not isinstance(name, str) or not NAME_RE.fullmatch(name):
        raise ValueError('Invalid texture name')
    if name.casefold() != Path(row['path']).stem.casefold():
        raise ValueError('Texture name differs from semantic container')
    fmt = require_int(tree.get('m_TextureFormat'), 0, 1024, 'texture format')
    if fmt not in FORMATS:
        raise ValueError('Unsupported source format ' + str(fmt))
    width = require_int(tree.get('m_Width'), 1, 8192, 'width')
    height = require_int(tree.get('m_Height'), 1, 8192, 'height')
    mip_count = require_int(tree.get('m_MipCount'), 1, 14, 'mip count')
    color_space = require_int(tree.get('m_ColorSpace'), 0, 1, 'colour space')
    if tree.get('m_MipsStripped') != 0:
        raise ValueError('Stripped mip chain is unsupported')
    stream = tree.get('m_StreamData')
    resource = node + '.resS'
    if not isinstance(stream, dict) or stream.get('path') != 'archive:/' + node + '/' + resource:
        raise ValueError('Texture stream path does not match own CAB')
    if resource not in parsed['files']:
        raise ValueError('Texture .resS node is absent')
    offset = require_int(stream.get('offset'), 0, (1 << 31) - 1, 'stream offset')
    size = require_int(stream.get('size'), 1, (1 << 31) - 1, 'stream size')
    resource_bytes = parsed['files'][resource]
    if offset > len(resource_bytes) or size > len(resource_bytes) - offset:
        raise ValueError('Texture stream outside .resS node')
    payload = resource_bytes[offset:offset + size]
    mips, expected_bytes, complete = mip_ranges(width, height, mip_count, fmt)
    if expected_bytes != len(payload):
        raise ValueError('Full serialized mip chain does not equal stream size')
    for mip in mips:
        start = mip['sourceOffset']
        mip['sha256'] = sha256(payload[start:start + mip['sourceBytes']])
    descriptor = dict(
        schema='ufr.pc-all-actor-diffuse-texture.v1',
        name=name, container=row['path'], actor=row['actor'],
        category=row['category'], group=row['actor'].split('/')[0],
        source=source,
        sourceFormat=fmt, sourceFormatName=FORMATS[fmt]['name'],
        width=width, height=height, mipCount=mip_count,
        linear=color_space == 0,
        colorSpace=color_space,
        colorSpaceName='Linear' if color_space == 0 else 'sRGB',
        completeMipChain=complete,
        sourceMips=mips,
        rawPayloadBytes=len(payload), rawPayloadSha256=sha256(payload),
        containerBinding=dict(node=node, file_id=0, path_id=path_id),
        node=node, pathId=path_id,
        objectOffset=None,
        textureObjectBytes=None,
        sampler=tree.get('m_TextureSettings'),
        materials=material_refs(parsed, node, path_id),
        output=dict(
            format=FORMATS[fmt]['name'], extension=FORMATS[fmt]['extension'],
            file=None, bytes=len(payload), sha256=sha256(payload)),
        validation=dict(
            source_slice_md5_verified=True,
            cab_nodes_validated=True,
            local_pptr_file_id=0,
            resS_path_exact=True,
            mip_chain_exact=True,
            format_exact=True,
            dimensions_exact=True,
            color_space_exact=True,
            raw_bytes_preserved=True,
            decoded_rgba=False,
            read_source_ab_once=True))
    descriptor['objectOffset'] = None
    descriptor['textureObjectBytes'] = None
    for texture in parsed['textures']:
        if texture['node'] == node and texture['path_id'] == path_id:
            descriptor['objectOffset'] = texture['object_offset']
            descriptor['textureObjectBytes'] = texture['object_bytes']
            break
    return descriptor, payload


def write_atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + '.tmp-' + str(os.getpid()))
    with open(temp, 'wb') as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temp, path)


def main():
    started = time.time()
    inventory_raw = INVENTORY.read_bytes()
    inventory = json.loads(inventory_raw)
    rows = [row for row in inventory['selection_index'] if row['suffix'] == 'd']
    if len(rows) != EXPECTED_TEXTURES:
        raise ValueError('Expected 247 diffuse textures, got ' + str(len(rows)))
    if len({row['actor'] for row in rows}) != EXPECTED_GROUPS:
        raise ValueError('Expected 37 actor groups')
    if len({row['bundle'] for row in rows}) != len(rows):
        raise ValueError('Diffuse source AB is not unique per texture')
    if OUT.exists() and any(OUT.iterdir()):
        raise ValueError('Refusing to overwrite non-empty ' + str(OUT))
    catalog, sources = read_catalog(rows)
    by_bundle = {}
    for row in rows:
        by_bundle.setdefault(row['bundle'], []).append(row)
    descriptors, errors = [], []
    total_payload = total_slice = total_output = 0
    seen_bundles = set()
    for number, (bundle, group) in enumerate(sorted(by_bundle.items()), 1):
        if bundle in seen_bundles:
            raise ValueError('Source AB would be read twice: ' + bundle)
        seen_bundles.add(bundle)
        source_name = BUNDLE_PREFIX + bundle
        source = dict(sources[source_name], blc_path=catalog['blc_path'],
                      blc_sha256=catalog['blc_sha256'], catalog_name=catalog['name'])
        try:
            first = group[0]
            if (source['bytes'] != first['source_ab_bytes']
                    or source['offset'] != first['source_ab_offset']
                    or source['file_md5'] != first['source_ab_md5']
                    or source['outer_chacha_encrypted']):
                raise ValueError('BLC slice metadata differs from inventory')
            if any(row['source_ab_bytes'] != source['bytes'] for row in group):
                raise ValueError('Inconsistent source AB size in inventory rows')
            logical = pml.read_source(source)
            files = extractor.unpack_bundle(logical)
            parsed = parse_bundle(files)
            parsed['files'] = files
            for row in group:
                descriptor, payload = validate_row(row, source, parsed)
                fmt = descriptor['sourceFormat']
                actor_dir = row['actor']
                if not ACTOR_RE.fullmatch(actor_dir):
                    raise ValueError('Unsafe actor directory')
                stem = descriptor['name']
                relative = Path('mips') / actor_dir / (stem + FORMATS[fmt]['extension'])
                output_path = OUT / relative
                write_atomic(output_path, payload)
                descriptor['output']['file'] = str(relative)
                descriptor['output']['bytes'] = len(payload)
                descriptor['output']['sha256'] = descriptor['rawPayloadSha256']
                descriptor_rel = Path('descriptors') / actor_dir / (stem + '.json')
                write_atomic(OUT / descriptor_rel,
                             (json.dumps(descriptor, indent=1, sort_keys=True) + '\n').encode())
                descriptors.append(dict(
                    name=descriptor['name'], actor=row['actor'],
                    container=row['path'], bundle=bundle,
                    sourceFormat=fmt, width=descriptor['width'],
                    height=descriptor['height'], mipCount=descriptor['mipCount'],
                    linear=descriptor['linear'],
                    payloadBytes=descriptor['rawPayloadBytes'],
                    payloadSha256=descriptor['rawPayloadSha256'],
                    descriptor=str(descriptor_rel), output=str(relative),
                    materialReferences=len(descriptor['materials']),
                    baseMapReferences=sum(1 for m in descriptor['materials'] if m.get('baseMap'))))
                total_payload += descriptor['rawPayloadBytes']
                total_output += len(payload)
                total_slice += source['bytes']
        except Exception as error:
            errors.append(dict(bundle=bundle,
                               paths=[row['path'] for row in group],
                               error=str(error)))
        if number % 20 == 0 or number == len(by_bundle):
            print('progress %d/%d descriptors=%d errors=%d seconds=%.1f' % (
                number, len(by_bundle), len(descriptors), len(errors),
                time.time() - started), flush=True)
    elapsed = round(time.time() - started, 2)
    by_name = {descriptor['name']: descriptor for descriptor in descriptors}
    endmin = by_name.get(EXPECTED_FIRST_ENDMIN['name'])
    endmin_check = dict(
        name=EXPECTED_FIRST_ENDMIN['name'],
        expectedPayloadBytes=EXPECTED_FIRST_ENDMIN['payload_bytes'],
        expectedPayloadSha256=EXPECTED_FIRST_ENDMIN['payload_sha256'],
        actualPayloadBytes=endmin['payloadBytes'] if endmin else None,
        actualPayloadSha256=endmin['payloadSha256'] if endmin else None,
        match=bool(endmin and endmin['payloadBytes'] == EXPECTED_FIRST_ENDMIN['payload_bytes']
                   and endmin['payloadSha256'] == EXPECTED_FIRST_ENDMIN['payload_sha256']))
    known_checks = {}
    for name, expected in KNOWN_ENDMIN_BYTES.items():
        descriptor = by_name.get(name)
        known_checks[name] = dict(
            expectedBytes=expected,
            actualBytes=descriptor['payloadBytes'] if descriptor else None,
            match=bool(descriptor and descriptor['payloadBytes'] == expected))
    summary = dict(
        schema='ufr.pc-all-actor-diffuse-summary.v1',
        generated_at=time.strftime('%Y-%m-%d %H:%M:%S %Z'),
        elapsed_seconds=elapsed,
        source_root=str(PC), read_only=True,
        inventory=dict(path=str(INVENTORY), sha256=sha256(inventory_raw)),
        scope=dict(actor_groups=len({row['actor'] for row in rows}),
                   diffuse_textures=len(rows), requested=EXPECTED_TEXTURES,
                   selection='inventory suffix == d; all characters retained; no subset restriction'),
        catalog=dict(blc_path=catalog['blc_path'], blc_sha256=catalog['blc_sha256'],
                     name=catalog['name'], file_count=catalog['file_count'],
                     crc_verified=catalog['crc_verified'], selected=len(catalog['files'])),
        totals=dict(extracted=len(descriptors), errors=len(errors),
                    source_ab_unique=len(seen_bundles),
                    source_slice_bytes_read=sum(sources[BUNDLE_PREFIX + b]['bytes'] for b in seen_bundles),
                    raw_payload_bytes=total_payload, output_bytes=total_output),
        formats={name: sum(1 for d in descriptors if d['sourceFormat'] == fmt)
                 for fmt, name in ((25, 'BC7'), (4, 'RGBA32'))},
        dimensions={},
        mip_counts={},
        color_space={name: sum(1 for d in descriptors if d['linear'] == linear)
                     for name, linear in (('sRGB', False), ('Linear', True))},
        coverage={},
        first_endminf=endmin_check,
        known_endminf=known_checks,
        materials=dict(base_map_references=None,
                       basis='exact same-CAB PC Material m_TexEnvs PPtr only; no mobile mapping'),
        validation=dict(
            source_slice_md5='%d/%d' % (len(descriptors), len(rows)),
            cab_serialized_header_version_platform='%d/%d' % (len(descriptors), len(rows)),
            cab_container_local_pptr='%d/%d' % (len(descriptors), len(rows)),
            resS_exact_path_and_bounds='%d/%d' % (len(descriptors), len(rows)),
            full_source_mip_ranges='%d/%d' % (len(descriptors), len(rows)),
            format_dimensions_colorspace='%d/%d' % (len(descriptors), len(rows)),
            raw_payload_sha256='%d/%d' % (len(descriptors), len(rows)),
            unique_source_ab_reads=len(seen_bundles),
            ab_directory_traversal=False,
            decoded_rgba=False,
            unsupported_or_error_textures=len(errors),
            method='exact manifest/BLC-selected slices; each unique AB opened once; serialized m_MipCount and exact stream byte count; no inferred layout'),
        errors=errors,
        notes=dict(
            bc7_bytes_preserved=True, rgba_decode=False,
            layout='serialized m_MipCount and exact stream byte count; no inferred dimensions/layout',
            runtime='existing runtime reports BC7 Metal=true and Unity=true; GPU upload remains root-owned and pending',
            feasibility='all 247 diffuse textures retained; earlier subset-only conclusion is unsupported because the 512 MiB limit can be re-engineered; full pack requires compression/lazy upload',
            review_scope='pack format, material mapping and GPU upload tests are root review items'))
    summary['dimensions'] = {key: sum(1 for d in descriptors
                                      if f"{d['width']}x{d['height']}" == key)
                             for key in sorted({f"{d['width']}x{d['height']}" for d in descriptors})}
    summary['mip_counts'] = {str(key): sum(1 for d in descriptors if d['mipCount'] == key)
                             for key in sorted({d['mipCount'] for d in descriptors})}
    summary['coverage'] = {actor: dict(
        requested=sum(1 for row in rows if row['actor'] == actor),
        extracted=sum(1 for d in descriptors if d['actor'] == actor))
        for actor in sorted({row['actor'] for row in rows})}
    summary['materials']['base_map_references'] = sum(
        1 for entry in descriptors if entry.get('baseMapReferences'))
    summary['descriptors'] = descriptors
    write_atomic(SUMMARY_JSON,
                 (json.dumps(summary, indent=1, sort_keys=True) + '\n').encode())
    lines = [
        '# All-actor diffuse extraction (2026-10-18 PC graphics)',
        '',
        '- Scope: **%d / %d** diffuse `_d` textures across **%d / %d** actor groups; no subset restriction.' % (
            len(descriptors), len(rows), len({d['actor'] for d in descriptors}), EXPECTED_GROUPS),
        '- Source: exact manifest/BLC-selected slices, one read per unique AB (%d ABs, %d slice bytes).' % (
            len(seen_bundles), summary['totals']['source_slice_bytes_read']),
        '- Payload: **%d bytes** preserved; **%d bytes** written to `.bc7-mips` / `.rgba32-mips`.' % (
            total_payload, total_output),
        '- Formats: %s. Colour space: %s.' % (summary['formats'], summary['color_space']),
        '- Errors: **%d** (recorded below; no fake-valid entries).' % len(errors),
        '- Representative `T_actor_endminf_body_01_D`: `%s` bytes, SHA-256 `%s`; match **%s**.' % (
            endmin_check['actualPayloadBytes'], endmin_check['actualPayloadSha256'],
            endmin_check['match']),
        '- BC7 bytes were not decoded; %d RGBA32 payloads were present. CAB/PPtr/.resS/mip/dimension/colour-space checks are strict.' % summary['formats']['RGBA32'],
        '- Existing runtime: BC7 Metal=true, Unity=true; GPU upload is root-owned and still pending.',
        '- Pack format, material mapping and upload tests remain root review items. All characters remain in scope; compression/lazy upload is required, and the earlier subset-only conclusion is unsupported.',
        '',
        '## Validation',
        '',
        '- Source-slice MD5, CAB header/version/platform, local container/PPtr, exact `.resS` path/bounds, full mip ranges, format/dimensions/colour space and raw payload SHA-256: %d/%d.' % (len(descriptors), len(rows)),
        '- %d unique source ABs, each opened once; no AB directory traversal; no RGBA decode; %d unsupported/error textures.' % (len(seen_bundles), len(errors)),
        '',
        '## Coverage by actor group',
        '',
    ]
    for actor, counts in summary['coverage'].items():
        lines.append('- `%s`: %d/%d' % (actor, counts['extracted'], counts['requested']))
    lines.extend(['', '## Errors', ''])
    if errors:
        for error in errors:
            lines.append('- `%s`: %s' % (error['bundle'], error['error']))
    else:
        lines.append('- none')
    write_atomic(SUMMARY_MD, ('\n'.join(lines) + '\n').encode())
    print(json.dumps({key: summary[key] for key in ('totals', 'formats', 'first_endminf')},
                     indent=1, sort_keys=True))
    return 0 if not errors and endmin_check['match'] else 2


if __name__ == '__main__':
    sys.exit(main())
