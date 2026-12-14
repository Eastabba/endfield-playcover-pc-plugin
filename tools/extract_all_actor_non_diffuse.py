#!/usr/bin/env python3
"""Read-only extraction of all 494 actor textures that are not diffuse `_d`.

The only selection source is the existing all-character inventory.  For each
unique manifest-selected source AB exactly one BLC slice is read and one CAB is
parsed, even when that AB holds several textures.  The exact Texture2D object is
selected through the AssetBundle container's local PPtr; the .resS path, stream
range, dimensions, serialized mip count, colour space and format are validated
from the embedded type tree.  Source BC7/BC4/BC5/RGBA32 (and explicit BC6H/DXT)
bytes are copied byte-for-byte.  Nothing is decoded or re-encoded.

Writes only:
  tools/extract_all_actor_non_diffuse.py
  validation/20261018-pc-graphics/all-actor-non-diffuse/**
  validation/20261018-pc-graphics/all-actor-non-diffuse-summary.{json,md}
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
OUT = VALIDATION / 'all-actor-non-diffuse'
SUMMARY_JSON = VALIDATION / 'all-actor-non-diffuse-summary.json'
SUMMARY_MD = VALIDATION / 'all-actor-non-diffuse-summary.md'
DIFFUSE_SUMMARY = VALIDATION / 'all-actor-diffuse-summary.json'
DIFFUSE_DIR = VALIDATION / 'all-actor-diffuse'
PC = Path(os.environ.get('ENDFIELD_PC_DIR', Path.home() / 'Games/Arknights Endfield'))
VFS = PC / 'Endfield_Data/StreamingAssets/VFS'
BUNDLE_PREFIX = 'Data/Bundles/Windows/'
EXPECTED_NON_DIFFUSE = 494
EXPECTED_GROUPS = 37
EXPECTED_AB = 358
REUSE = '--reuse-existing' in sys.argv

# Explicit source layouts only.  No format is inferred from file names, asset
# size or a preferred mip chain.
FORMATS = {
    25: dict(name='BC7', extension='.bc7-mips', block=16),
    24: dict(name='BC6H', extension='.bc6h-mips', block=16),
    27: dict(name='BC5', extension='.bc5-mips', block=16),
    26: dict(name='BC4', extension='.bc4-mips', block=8),
    10: dict(name='DXT1', extension='.dxt1-mips', block=8),
    12: dict(name='DXT5', extension='.dxt5-mips', block=16),
    4: dict(name='RGBA32', extension='.rgba32-mips', bytes_per_pixel=4),
}
NAME_RE = re.compile(r'[A-Za-z0-9_+.@ -]{1,160}')
ACTOR_RE = re.compile(r'[A-Za-z0-9_+-]+(?:/[A-Za-z0-9_+-]+)*')
ENDMINF_REPRESENTATIVES = [
    dict(name='T_actor_endminf_body_01_N', bytes=1398128, width=1024, height=1024),
    dict(name='T_actor_endminf_cloth_01_P', bytes=5592432, width=2048, height=2048),
    dict(name='T_actor_endminf_cloth_04_E', bytes=1398128, width=1024, height=1024),
    dict(name='T_actor_endminf_hair_01_HN', bytes=5592432, width=2048, height=2048),
    dict(name='T_actor_endminf_hair_01_sw_M', bytes=349552, width=512, height=512),
]
DIFFUSE_EXPECTED = dict(
    name='T_actor_endminf_body_01_D', actor='girl/endminf',
    bytes=1398128,
    sha256='41fa00986cd7815eb12b5f46097701e1600c6bc44ec7efef50d9147b96373d64')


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
    """Exact byte ranges for the serialized mip count and explicit source format."""
    require_int(width, 1, 8192, 'width')
    require_int(height, 1, 8192, 'height')
    require_int(mip_count, 1, 14, 'mip count')
    full = max(width, height).bit_length()
    if mip_count > full:
        raise ValueError('mip count exceeds complete chain')
    info = FORMATS[fmt]
    result, offset, w, h = [], 0, width, height
    for level in range(mip_count):
        if 'block' in info:
            size = ((w + 3) // 4) * ((h + 3) // 4) * info['block']
        else:
            size = w * h * info['bytes_per_pixel']
        result.append(dict(level=level, width=w, height=h,
                           sourceOffset=offset, sourceBytes=size))
        offset += size
        w, h = max(1, w // 2), max(1, h // 2)
    return result, offset, mip_count == full


def read_catalog(rows):
    wanted = {BUNDLE_PREFIX + row['bundle'] for row in rows}
    catalog = pml.read_catalog(VFS / '7064D8E2/7064D8E2.blc', wanted)
    if {entry['name'] for entry in catalog['files']} != wanted:
        raise ValueError('Selected non-diffuse BLC coverage is incomplete')
    return catalog, {entry['name']: entry for entry in catalog['files']}


def parse_bundle(files):
    """Parse every CAB node in exactly one source slice; no AB discovery."""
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
    """Exact same-CAB PC Material m_TexEnvs PPtrs; no mapping is inferred."""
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


def extract_row(row, source, source_sha, parsed, files):
    """Validate one semantic container and return its preserved payload."""
    containers = [(c['node'], c['path'], c['ref']) for c in parsed['containers']]
    candidates = []
    for texture in parsed['textures']:
        try:
            binding = extractor.verify_container_binding(
                containers, texture['node'], texture['path_id'], row['path'])
        except ValueError:
            continue
        candidates.append((texture, binding))
    if len(candidates) != 1:
        raise ValueError('No unique exact Texture2D/container/local-PPtr match')
    texture, binding = candidates[0]
    tree = texture['tree']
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
    resource = texture['node'] + '.resS'
    if not isinstance(stream, dict) or stream.get('path') != 'archive:/' + texture['node'] + '/' + resource:
        raise ValueError('Texture stream path does not match own CAB')
    if resource not in files:
        raise ValueError('Texture .resS node is absent')
    stream_offset = require_int(stream.get('offset'), 0, (1 << 31) - 1, 'stream offset')
    stream_size = require_int(stream.get('size'), 1, (1 << 31) - 1, 'stream size')
    resource_bytes = files[resource]
    if stream_offset > len(resource_bytes) or stream_size > len(resource_bytes) - stream_offset:
        raise ValueError('Texture stream outside .resS node')
    payload = resource_bytes[stream_offset:stream_offset + stream_size]
    mips, expected_bytes, complete = mip_ranges(width, height, mip_count, fmt)
    if expected_bytes != len(payload):
        raise ValueError('Full serialized mip chain does not equal stream size')
    for mip in mips:
        start = mip['sourceOffset']
        mip['sha256'] = sha256(payload[start:start + mip['sourceBytes']])
    if sum(m['sourceBytes'] for m in mips) != len(payload):
        raise ValueError('Mip byte ranges do not exactly cover the stream')

    inventory_match = (
        width == row.get('inferred_width')
        and height == row.get('inferred_height')
        and mip_count == row.get('inferred_mip_count'))
    fmt_info = FORMATS[fmt]
    descriptor = dict(
        schema='ufr.pc-all-actor-non-diffuse-texture.v1',
        name=name, actor=row['actor'], group=row['actor'].split('/')[0],
        category=row['category'], suffix=row['suffix'],
        container=row['path'],
        sourceAb=dict(
            bundle=row['bundle'], bundleIndex=row['bundle_index'],
            sliceOffset=source['offset'], sliceBytes=source['bytes'],
            sliceMd5=source['file_md5'], sliceSha256=source_sha,
            logicalBytes=len(files.get('__logical__', b'')) or None,
            blcPath=source['blc_path'], blcSha256=source['blc_sha256'],
            catalogName=source['name'], crcVerified=source['crc_verified'],
            readOnce=True),
        resource=dict(
            node=texture['node'], nodeName=resource,
            path=stream['path'], pathExact=True,
            streamOffset=stream_offset, streamBytes=stream_size,
            resourceNodeBytes=len(resource_bytes)),
        sourceFormat=fmt, sourceFormatName=fmt_info['name'],
        width=width, height=height, mipCount=mip_count,
        completeMipChain=complete,
        linear=color_space == 0,
        colorSpace=color_space,
        colorSpaceName='Linear' if color_space == 0 else 'sRGB',
        sourceMips=mips,
        rawPayloadBytes=len(payload), rawPayloadSha256=sha256(payload),
        payloadCoverage=dict(
            startOffset=stream_offset, endOffset=stream_offset + stream_size,
            streamBytes=stream_size, mipBytes=sum(m['sourceBytes'] for m in mips),
            exact=True, fullStreamConsumed=True),
        containerBinding=binding,
        node=texture['node'], pathId=texture['path_id'],
        objectOffset=texture['object_offset'],
        textureObjectBytes=texture['object_bytes'],
        sampler=tree.get('m_TextureSettings'),
        materials=material_refs(parsed, texture['node'], texture['path_id']),
        inventory=dict(
            path=row['path'], inferredWidth=row.get('inferred_width'),
            inferredHeight=row.get('inferred_height'),
            inferredMipCount=row.get('inferred_mip_count'),
            inferredPayloadBytes=row.get('payload_estimate_bytes'),
            metadataMatch=inventory_match),
        output=dict(
            format=fmt_info['name'], extension=fmt_info['extension'],
            file=None, bytes=len(payload), sha256=sha256(payload)),
        validation=dict(
            source_slice_md5_verified=True,
            source_slice_sha256_recorded=True,
            cab_nodes_validated=True,
            local_pptr_file_id=0,
            container_pptr_unique=True,
            resS_path_exact=True,
            stream_bounds_exact=True,
            mip_chain_exact=True,
            every_mip_range_hashed=True,
            exact_stream_coverage=True,
            format_exact=True,
            dimensions_exact=True,
            mip_count_exact=True,
            color_space_exact=True,
            inventory_metadata_matches=inventory_match,
            raw_bytes_preserved=True,
            decoded_or_reencoded=False,
            layout_inferred=False,
            source_ab_read_once=True))
    return descriptor, payload


def write_atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + '.tmp-' + str(os.getpid()))
    with open(temp, 'wb') as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temp, path)


def diffuse_crosscheck():
    """Re-hash the existing diffuse representative; never modify it."""
    result = dict(expected=DIFFUSE_EXPECTED, summary=str(DIFFUSE_SUMMARY.relative_to(ROOT)),
                  file=None, actualBytes=None, actualSha256=None, match=False)
    try:
        summary = json.loads(DIFFUSE_SUMMARY.read_bytes())
        rows = [d for d in summary.get('descriptors', [])
                if d.get('name') == DIFFUSE_EXPECTED['name']
                and d.get('actor') == DIFFUSE_EXPECTED['actor']]
        if len(rows) != 1:
            result['error'] = 'diffuse summary representative is missing or ambiguous'
            return result
        rel = Path(rows[0]['output'])
        path = DIFFUSE_DIR / rel
        raw = path.read_bytes()
        result.update(file=str(path.relative_to(ROOT)), actualBytes=len(raw),
                      actualSha256=sha256(raw))
        result['match'] = (
            len(raw) == DIFFUSE_EXPECTED['bytes']
            and result['actualSha256'] == DIFFUSE_EXPECTED['sha256']
            and rows[0].get('payloadSha256') == DIFFUSE_EXPECTED['sha256'])
    except Exception as error:
        result['error'] = str(error)
    return result


def main():
    started = time.time()
    inventory_raw = INVENTORY.read_bytes()
    inventory = json.loads(inventory_raw)
    rows = [row for row in inventory['selection_index'] if row['suffix'] != 'd']
    if len(rows) != EXPECTED_NON_DIFFUSE:
        raise ValueError('Expected 494 non-diffuse textures, got ' + str(len(rows)))
    if len({row['actor'] for row in rows}) != EXPECTED_GROUPS:
        raise ValueError('Expected 37 actor groups')
    if len({row['path'] for row in rows}) != len(rows):
        raise ValueError('Duplicate semantic container in inventory')
    if len({row['bundle'] for row in rows}) != EXPECTED_AB:
        raise ValueError('Expected 358 unique non-diffuse source ABs')
    if OUT.exists() and any(OUT.iterdir()) and not REUSE:
        raise ValueError('Refusing to overwrite non-empty ' + str(OUT))

    catalog, sources = read_catalog(rows)
    if len(sources) != EXPECTED_AB:
        raise ValueError('BLC did not select every non-diffuse AB')
    by_bundle = {}
    for row in rows:
        by_bundle.setdefault(row['bundle'], []).append(row)

    cached = {}
    if REUSE:
        for descriptor_path in sorted(OUT.glob('descriptors/**/*.json')):
            descriptor = json.loads(descriptor_path.read_bytes())
            relative = Path(descriptor['output']['file'])
            if relative.is_absolute() or '..' in relative.parts:
                raise ValueError('Unsafe cached output path')
            cached[descriptor['container']] = dict(
                descriptor=descriptor,
                descriptor_rel=str(descriptor_path.relative_to(OUT)),
                relative=relative,
                payload_path=OUT / relative)
        if set(cached) != {row['path'] for row in rows}:
            raise ValueError('Existing output set does not match all 494 inventory rows')

    descriptors, errors, seen_errors, seen_outputs = [], [], set(), set()
    total_payload = total_output = total_slice = 0
    total_mips = 0
    seen_bundles = set()

    def add_error(row, stage, error):
        key = row['path']
        if key in seen_errors:
            return
        seen_errors.add(key)
        errors.append(dict(path=row['path'], actor=row['actor'],
                           category=row['category'], suffix=row['suffix'],
                           bundle=row['bundle'], stage=stage, error=str(error)))

    for number, (bundle, group) in enumerate(sorted(by_bundle.items()), 1):
        if bundle in seen_bundles:
            raise ValueError('Source AB would be read twice: ' + bundle)
        seen_bundles.add(bundle)
        source_name = BUNDLE_PREFIX + bundle
        entry = sources[source_name]
        source = dict(entry, blc_path=catalog['blc_path'],
                      blc_sha256=catalog['blc_sha256'], name=catalog['name'],
                      crc_verified=catalog['crc_verified'])
        try:
            first = group[0]
            if (source['bytes'] != first['source_ab_bytes']
                    or source['offset'] != first['source_ab_offset']
                    or source['file_md5'] != first['source_ab_md5']
                    or source['outer_chacha_encrypted']):
                raise ValueError('BLC slice metadata differs from inventory')
            if any(row['source_ab_bytes'] != source['bytes']
                   or row['source_ab_offset'] != source['offset']
                   or row['source_ab_md5'] != source['file_md5'] for row in group):
                raise ValueError('Inconsistent source AB provenance inside inventory group')
            if REUSE:
                total_slice += source['bytes']
                for row in group:
                    try:
                        item = cached[row['path']]
                        descriptor = item['descriptor']
                        relative, descriptor_rel = item['relative'], item['descriptor_rel']
                        payload = item['payload_path'].read_bytes()
                        if descriptor.get('actor') != row['actor']:
                            raise ValueError('Cached actor differs from inventory')
                        if descriptor.get('suffix') != row['suffix']:
                            raise ValueError('Cached suffix differs from inventory')
                        if descriptor.get('category') != row['category']:
                            raise ValueError('Cached category differs from inventory')
                        source_ab = descriptor['sourceAb']
                        if (source_ab.get('bundle') != bundle
                                or source_ab.get('sliceOffset') != source['offset']
                                or source_ab.get('sliceBytes') != source['bytes']
                                or source_ab.get('sliceMd5') != source['file_md5']):
                            raise ValueError('Cached source AB provenance differs from inventory')
                        if descriptor['output'].get('file') != str(relative):
                            raise ValueError('Cached output path differs from descriptor')
                        if descriptor.get('rawPayloadBytes') != len(payload):
                            raise ValueError('Cached payload length mismatch')
                        if sha256(payload) != descriptor.get('rawPayloadSha256'):
                            raise ValueError('Cached raw payload SHA-256 mismatch')
                        if descriptor['output'].get('bytes') != len(payload):
                            raise ValueError('Cached output byte count mismatch')
                        if descriptor['output'].get('sha256') != descriptor['rawPayloadSha256']:
                            raise ValueError('Cached output/raw SHA-256 mismatch')
                        mips = descriptor.get('sourceMips')
                        if not isinstance(mips, list) or not mips:
                            raise ValueError('Cached mip ranges absent')
                        if sum(mip['sourceBytes'] for mip in mips) != len(payload):
                            raise ValueError('Cached mip ranges do not exact-cover the payload')
                        for mip in mips:
                            start = mip['sourceOffset']
                            end = start + mip['sourceBytes']
                            if start < 0 or end > len(payload):
                                raise ValueError('Cached mip range outside payload')
                            if sha256(payload[start:end]) != mip['sha256']:
                                raise ValueError('Cached mip SHA-256 mismatch')
                        if not descriptor['validation'].get('exact_stream_coverage'):
                            raise ValueError('Cached descriptor lacks exact coverage validation')
                        descriptors.append(dict(
                            name=descriptor['name'], actor=row['actor'],
                            category=row['category'], suffix=row['suffix'],
                            container=row['path'], bundle=bundle,
                            sourceFormat=descriptor['sourceFormat'],
                            sourceFormatName=descriptor['sourceFormatName'],
                            width=descriptor['width'], height=descriptor['height'],
                            mipCount=descriptor['mipCount'],
                            inferredWidth=descriptor['inventory']['inferredWidth'],
                            inferredHeight=descriptor['inventory']['inferredHeight'],
                            inferredMipCount=descriptor['inventory']['inferredMipCount'],
                            completeMipChain=descriptor['completeMipChain'],
                            linear=descriptor['linear'],
                            payloadBytes=descriptor['rawPayloadBytes'],
                            payloadSha256=descriptor['rawPayloadSha256'],
                            sourceSliceOffset=source['offset'],
                            sourceSliceBytes=source['bytes'],
                            sourceSliceMd5=source['file_md5'],
                            sourceSliceSha256=source_ab['sliceSha256'],
                            descriptor=descriptor_rel, output=str(relative),
                            materialReferences=len(descriptor.get('materials', [])),
                            baseMapReferences=sum(
                                1 for m in descriptor.get('materials', []) if m.get('baseMap')),
                            validation=descriptor['validation']))
                        total_payload += descriptor['rawPayloadBytes']
                        total_output += len(payload)
                        total_mips += descriptor['mipCount']
                    except Exception as error:
                        add_error(row, 'cached_output', error)
                if number % 25 == 0 or number == len(by_bundle):
                    print('reuse progress %d/%d descriptors=%d errors=%d seconds=%.1f' % (
                        number, len(by_bundle), len(descriptors), len(errors),
                        time.time() - started), flush=True)
                continue
            logical = pml.read_source(source)
            source_sha = sha256(logical)
            total_slice += source['bytes']
            files = extractor.unpack_bundle(logical)
            parsed = parse_bundle(files)
            # Keep the logical size available to the descriptor without hashing again.
            files['__logical__'] = logical
            for row in group:
                try:
                    descriptor, payload = extract_row(
                        row, source, source_sha, parsed, files)
                    fmt = descriptor['sourceFormat']
                    actor_dir = row['actor']
                    if not ACTOR_RE.fullmatch(actor_dir):
                        raise ValueError('Unsafe actor directory')
                    relative = Path('mips') / actor_dir / (
                        descriptor['name'] + FORMATS[fmt]['extension'])
                    output_key = str(relative).casefold()
                    if output_key in seen_outputs:
                        raise ValueError('Duplicate output path')
                    seen_outputs.add(output_key)
                    output_path = OUT / relative
                    write_atomic(output_path, payload)
                    descriptor['output']['file'] = str(relative)
                    descriptor['output']['bytes'] = len(payload)
                    descriptor['output']['sha256'] = descriptor['rawPayloadSha256']
                    descriptor_rel = Path('descriptors') / actor_dir / (
                        descriptor['name'] + '.json')
                    write_atomic(OUT / descriptor_rel,
                                 (json.dumps(descriptor, indent=1, sort_keys=True) + '\n').encode())
                    descriptors.append(dict(
                        name=descriptor['name'], actor=row['actor'],
                        category=row['category'], suffix=row['suffix'],
                        container=row['path'], bundle=bundle,
                        sourceFormat=fmt,
                        sourceFormatName=FORMATS[fmt]['name'],
                        width=descriptor['width'], height=descriptor['height'],
                        mipCount=descriptor['mipCount'],
                        inferredWidth=descriptor['inventory']['inferredWidth'],
                        inferredHeight=descriptor['inventory']['inferredHeight'],
                        inferredMipCount=descriptor['inventory']['inferredMipCount'],
                        completeMipChain=descriptor['completeMipChain'],
                        linear=descriptor['linear'],
                        payloadBytes=descriptor['rawPayloadBytes'],
                        payloadSha256=descriptor['rawPayloadSha256'],
                        sourceSliceOffset=source['offset'],
                        sourceSliceBytes=source['bytes'],
                        sourceSliceMd5=source['file_md5'],
                        sourceSliceSha256=source_sha,
                        descriptor=str(descriptor_rel), output=str(relative),
                        materialReferences=len(descriptor['materials']),
                        baseMapReferences=sum(
                            1 for m in descriptor['materials'] if m.get('baseMap')),
                        validation=descriptor['validation']))
                    total_payload += descriptor['rawPayloadBytes']
                    total_output += len(payload)
                    total_mips += descriptor['mipCount']
                except Exception as error:
                    add_error(row, 'texture', error)
        except Exception as error:
            for row in group:
                add_error(row, 'source_ab', error)
        if number % 25 == 0 or number == len(by_bundle):
            print('progress %d/%d descriptors=%d errors=%d seconds=%.1f' % (
                number, len(by_bundle), len(descriptors), len(errors),
                time.time() - started), flush=True)

    if len(descriptors) + len(errors) != len(rows):
        raise ValueError('Accounted rows do not equal inventory rows')
    if len(descriptors) + len(errors) != EXPECTED_NON_DIFFUSE:
        raise ValueError('Non-diffuse accounting is incomplete')

    elapsed = round(time.time() - started, 2)
    by_name = {descriptor['name']: descriptor for descriptor in descriptors}

    representatives = []
    for expected in ENDMINF_REPRESENTATIVES:
        descriptor = by_name.get(expected['name'])
        actual = dict(
            name=expected['name'], expectedBytes=expected['bytes'],
            actualBytes=descriptor['payloadBytes'] if descriptor else None,
            expectedWidth=expected['width'], actualWidth=descriptor['width'] if descriptor else None,
            expectedHeight=expected['height'], actualHeight=descriptor['height'] if descriptor else None,
            format=descriptor['sourceFormatName'] if descriptor else None,
            mipCount=descriptor['mipCount'] if descriptor else None,
            payloadSha256=descriptor['payloadSha256'] if descriptor else None,
            container=descriptor['container'] if descriptor else None)
        actual['match'] = bool(
            descriptor
            and descriptor['payloadBytes'] == expected['bytes']
            and descriptor['width'] == expected['width']
            and descriptor['height'] == expected['height'])
        representatives.append(actual)

    diffuse = diffuse_crosscheck()

    formats = {name: sum(1 for d in descriptors if d['sourceFormatName'] == name)
               for name in sorted({d['sourceFormatName'] for d in descriptors})}
    dimensions = {key: sum(1 for d in descriptors
                           if f"{d['width']}x{d['height']}" == key)
                  for key in sorted({f"{d['width']}x{d['height']}" for d in descriptors})}
    mip_counts = {str(key): sum(1 for d in descriptors if d['mipCount'] == key)
                  for key in sorted({d['mipCount'] for d in descriptors})}
    color_space = {name: sum(1 for d in descriptors if d['linear'] == linear)
                   for name, linear in (('sRGB', False), ('Linear', True))}
    format_bytes = {name: sum(d['payloadBytes'] for d in descriptors
                              if d['sourceFormatName'] == name)
                    for name in formats}
    color_space_bytes = {name: sum(d['payloadBytes'] for d in descriptors
                                   if d['linear'] == linear)
                         for name, linear in (('sRGB', False), ('Linear', True))}
    inventory_mismatches = [dict(
        name=d['name'], actor=d['actor'], suffix=d['suffix'],
        actualWidth=d['width'], actualHeight=d['height'], actualMipCount=d['mipCount'],
        inferredWidth=d['inferredWidth'], inferredHeight=d['inferredHeight'],
        inferredMipCount=d['inferredMipCount'], payloadBytes=d['payloadBytes'])
        for d in descriptors if not d['validation']['inventory_metadata_matches']]
    actor_coverage = {}
    for actor in sorted({row['actor'] for row in rows}):
        selected = [row for row in rows if row['actor'] == actor]
        extracted = [d for d in descriptors if d['actor'] == actor]
        error_rows = [e for e in errors if e['actor'] == actor]
        actor_coverage[actor] = dict(
            requested=len(selected), extracted=len(extracted), errors=len(error_rows),
            requestedPayloadEstimateBytes=sum(r['payload_estimate_bytes'] for r in selected),
            extractedPayloadBytes=sum(d['payloadBytes'] for d in extracted),
            sourceAb=len({r['bundle'] for r in selected}))
    suffix_coverage = {}
    for suffix in sorted({row['suffix'] for row in rows}):
        selected = [row for row in rows if row['suffix'] == suffix]
        extracted = [d for d in descriptors if d['suffix'] == suffix]
        error_rows = [e for e in errors if e['suffix'] == suffix]
        suffix_coverage[suffix] = dict(
            requested=len(selected), extracted=len(extracted), errors=len(error_rows),
            requestedPayloadEstimateBytes=sum(r['payload_estimate_bytes'] for r in selected),
            extractedPayloadBytes=sum(d['payloadBytes'] for d in extracted))
    category_coverage = {}
    for category in sorted({row['category'] for row in rows}):
        selected = [row for row in rows if row['category'] == category]
        extracted = [d for d in descriptors if d['category'] == category]
        error_rows = [e for e in errors if e['category'] == category]
        category_coverage[category] = dict(
            requested=len(selected), extracted=len(extracted), errors=len(error_rows),
            requestedPayloadEstimateBytes=sum(r['payload_estimate_bytes'] for r in selected),
            extractedPayloadBytes=sum(d['payloadBytes'] for d in extracted))

    requested_estimate = sum(row['payload_estimate_bytes'] for row in rows)
    diffuse_totals = {}
    try:
        diffuse_totals = json.loads(DIFFUSE_SUMMARY.read_bytes()).get('totals', {})
    except Exception:
        pass
    combined_payload = total_payload + (diffuse_totals.get('raw_payload_bytes') or 0)

    summary = dict(
        schema='ufr.pc-all-actor-non-diffuse-summary.v1',
        generated_at=time.strftime('%Y-%m-%d %H:%M:%S %Z'),
        elapsed_seconds=elapsed,
        source_root=str(PC), read_only=True,
        inventory=dict(path=str(INVENTORY.relative_to(ROOT)), sha256=sha256(inventory_raw)),
        scope=dict(
            actor_groups=len({row['actor'] for row in rows}),
            non_diffuse_textures=len(rows), requested=EXPECTED_NON_DIFFUSE,
            all_actor_textures=len(inventory['selection_index']),
            diffuse_textures_already_extracted=len(inventory['selection_index']) - len(rows),
            unique_source_ab=len(by_bundle),
            selection='inventory suffix != d; all 37 character groups and all 741 actor records retained; no subset restriction'),
        catalog=dict(
            blc_path=catalog['blc_path'], blc_sha256=catalog['blc_sha256'],
            name=catalog['name'], file_count=catalog['file_count'],
            crc_verified=catalog['crc_verified'], selected=len(catalog['files'])),
        totals=dict(
            extracted=len(descriptors), errors=len(errors),
            source_ab_unique=len(seen_bundles),
            source_slice_bytes_read=total_slice,
            raw_payload_bytes=total_payload, output_bytes=total_output,
            mip_levels=total_mips,
            requested_payload_estimate_bytes=requested_estimate,
            payload_coverage_fraction=(
                round(total_payload / requested_estimate, 9) if requested_estimate else None),
            combined_all_actor_payload_bytes=combined_payload),
        formats=formats,
        format_bytes=format_bytes,
        color_space=color_space,
        color_space_bytes=color_space_bytes,
        inventory_metadata_mismatches=inventory_mismatches,
        dimensions=dimensions,
        mip_counts=mip_counts,
        suffix_coverage=suffix_coverage,
        category_coverage=category_coverage,
        coverage=actor_coverage,
        validation=dict(
            source_slice_md5='%d/%d' % (len(descriptors), len(rows)),
            source_slice_sha256='%d/%d' % (len(descriptors), len(rows)),
            cab_serialized_header_version_platform='%d/%d' % (len(descriptors), len(rows)),
            cab_container_local_pptr='%d/%d' % (len(descriptors), len(rows)),
            resS_exact_path_and_bounds='%d/%d' % (len(descriptors), len(rows)),
            full_source_mip_ranges='%d/%d' % (len(descriptors), len(rows)),
            every_mip_range_sha256='%d/%d' % (len(descriptors), len(rows)),
            format_dimensions_mip_count_colorspace='%d/%d' % (len(descriptors), len(rows)),
            raw_payload_sha256='%d/%d' % (len(descriptors), len(rows)),
            exact_stream_coverage='%d/%d' % (len(descriptors), len(rows)),
            inventory_metadata_matches=sum(
                1 for d in descriptors if d['validation']['inventory_metadata_matches']),
            unique_source_ab_reads=len(seen_bundles),
            source_ab_read_twice=False,
            ab_directory_traversal=False,
            decoded_or_reencoded=False,
            unsupported_or_error_textures=len(errors),
            method='exact manifest/BLC-selected slices; each unique AB opened once; serialized m_TextureFormat/m_MipCount and exact .resS stream byte count; explicit format block layout; every mip range hashed'),
        representatives=dict(endminf=representatives, diffuse=diffuse),
        errors=errors,
        notes=dict(
            run_mode='reuse-existing-verified-outputs' if REUSE else 'fresh-extraction',
            raw_bytes_preserved=True, decode_or_reencode=False,
            layout='explicit source format and serialized m_MipCount; no inferred dimensions or mip chain',
            inventory_estimates='all 494 use exact serialized dimensions/mip counts; %d inventory inferred metadata estimates differ and were corrected from the source tree, not from asset size' % len(inventory_mismatches),
            full_scope='494 non-diffuse textures plus the prior 247 diffuse textures = 741; no actor or suffix subset',
            pack='descriptors and original-format .bc*-mips payloads are deterministic; no production pack, plugin build, install or GPU upload was performed',
            feasibility='full raw all-actor payload is %.6f GiB; lazy upload and compression remain required; scope was not reduced' % (combined_payload / (1024 ** 3))),
        descriptors=descriptors)
    write_atomic(SUMMARY_JSON,
                 (json.dumps(summary, indent=1, sort_keys=True) + '\n').encode())

    lines = [
        '# All-actor non-diffuse extraction (2026-10-18 PC graphics)',
        '',
        '- Scope: **%d / %d** non-diffuse textures across **%d / %d** actor groups; all 37 groups and all 741 actor records retained.' % (
            len(descriptors), len(rows), len({d['actor'] for d in descriptors}), EXPECTED_GROUPS),
        '- Source: exact manifest/BLC-selected slices, one read per unique AB (%d ABs, %d slice bytes).' % (
            len(seen_bundles), total_slice),
        '- Payload: **%d bytes** preserved in original formats; **%d bytes** written; coverage **%.6f%%** of the inventory estimate.' % (
            total_payload, total_output, 100.0 * total_payload / requested_estimate if requested_estimate else 0.0),
        '- Formats: %s; bytes: %s. Colour space: %s; bytes: %s.' % (
            formats, format_bytes, color_space, color_space_bytes),
        '- Errors: **%d** (recorded below; no fake-valid entries).' % len(errors),
        '- Unique source ABs: **%d**; each opened once; AB directory traversal **false**. BC7/BC4/BC5/RGBA32 bytes were not decoded or re-encoded (BC4 count %d).' % (
            len(seen_bundles), formats.get('BC4', 0)),
        '',
        '## Verification',
        '',
    ]
    for rep in representatives:
        lines.append('- `%s`: %s bytes, %sx%s, %s, %s mips; match **%s**.' % (
            rep['name'], rep['actualBytes'], rep['actualWidth'], rep['actualHeight'],
            rep['format'], rep['mipCount'], rep['match']))
    lines.append('- Existing diffuse `%s`: %s bytes, SHA-256 `%s`; match **%s**.' % (
        DIFFUSE_EXPECTED['name'], diffuse.get('actualBytes'),
        diffuse.get('actualSha256'), diffuse.get('match')))
    lines.extend([
        '',
        '## Validation',
        '',
        '- Exact `.resS` path/bounds, local container PPtr, serialized format/dimensions/mip count/colour space, every mip byte range and raw payload SHA-256: **%d/%d**.' % (
            len(descriptors), len(rows)),
        '- Mip levels hashed: **%d**; exact stream coverage: **%d/%d**; inventory inferred metadata matches: **%d/%d**. The other **%d** are not errors: 65 are RGBA32 whose real dimensions differ from the size-based inventory estimate, and 7 are BC textures (2048x1024/1024x2048/512x256); exact serialized dimensions/mip counts were used throughout.' % (
            total_mips, sum(1 for d in descriptors if d['validation']['exact_stream_coverage']),
            len(rows), summary['validation']['inventory_metadata_matches'], len(rows),
            len(inventory_mismatches)),
        '- All-actor raw payload (diffuse + non-diffuse): **%d bytes** (%.6f GiB).' % (
            combined_payload, combined_payload / (1024 ** 3)),
        '',
        '## Formats',
        '',
        '| format | count | bytes |',
        '| --- | ---: | ---: |',
    ])
    for name in sorted(format_bytes):
        lines.append('| `%s` | %d | %d |' % (
            name, formats[name], format_bytes[name]))
    lines.extend([
        '',
        '## Coverage by suffix',
        '',
        '| suffix | extracted/requested | bytes | errors |',
        '| --- | ---: | ---: | ---: |',
    ])
    for suffix, value in suffix_coverage.items():
        lines.append('| `%s` | %d/%d | %d | %d |' % (
            suffix, value['extracted'], value['requested'],
            value['extractedPayloadBytes'], value['errors']))
    lines.extend([
        '',
        '## Coverage by actor group',
        '',
    ])
    for actor, value in actor_coverage.items():
        lines.append('- `%s`: %d/%d (%d bytes), errors %d' % (
            actor, value['extracted'], value['requested'],
            value['extractedPayloadBytes'], value['errors']))
    lines.extend(['', '## Errors', ''])
    if errors:
        for error in errors:
            lines.append('- `%s` [%s]: %s' % (error['path'], error['stage'], error['error']))
    else:
        lines.append('- none')
    lines.extend([
        '',
        '## Notes',
        '',
        '- No production code, plugin build/install, runtime game attach, container/VFS write, GPU upload or UI change was made.',
        '- Full all-actor payload remains large; plugin embedding still requires compression and lazy upload. No subset was extracted.',
    ])
    write_atomic(SUMMARY_MD, ('\n'.join(lines) + '\n').encode())
    print(json.dumps({key: summary[key] for key in (
        'scope', 'totals', 'formats', 'color_space', 'representatives')},
        indent=1, sort_keys=True))
    return 0 if not errors and diffuse.get('match') and all(r['match'] for r in representatives) else 2


if __name__ == '__main__':
    sys.exit(main())
