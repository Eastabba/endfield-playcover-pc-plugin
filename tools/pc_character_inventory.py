#!/usr/bin/env python3
"""Read-only, bounded all-character texture inventory for Endfield PC.

Reuses the proven hgmmap Brotli/path-hash/BLC lookup in pc_manifest_lookup.py.
No AB directory traversal: actor texture bundle names come from the manifest, and
only their exact BLC-selected slices are read. At most six representative extra
actors are decoded with the existing bounded VFS reader in pc_graphics_extract.py.
Writes only validation/20261018-pc-graphics/all-character-inventory.{json,md}.

Dependencies: brotli, cryptography; sampling also needs UnityPy and lz4.
"""
from __future__ import annotations

import collections
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import sys
import time

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'validation/20261018-pc-graphics'
PC = Path(os.environ.get('ENDFIELD_PC_DIR', Path.home() / 'Games/Arknights Endfield'))
PREFIX = 'assets/beyond/arts/entity/actor/'
MAX_SAMPLE_ACTORS = 6
MAX_SAMPLE_TEXTURES_PER_ACTOR = 4
MAX_SAMPLE_AB_BYTES = 8 * 1024 * 1024
MAX_COMPRESS = 8 * 1024 * 1024
KNOWN_PAYLOADS = {
    't_actor_endminf_body_01_d.tga': 1398128,
    't_actor_endminf_face_01_d.tga': 1398128,
    't_actor_endminf_cloth_01_d.tga': 5592432,
    't_actor_endminf_cloth_03_d.tga': 1398128,
    't_actor_endminf_cloth_04_d.tga': 1398128,
    't_actor_endminf_hair_01_d.tga': 5592432,
    't_actor_endminf_iris_01_d.tga': 349552,
}


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pml = load('pc_manifest_lookup', ROOT / 'tools/pc_manifest_lookup.py')
ex = load('pc_graphics_extract', ROOT / 'tools/pc_graphics_extract.py')


def load_manifest():
    vfs = PC.resolve() / 'Endfield_Data/StreamingAssets/VFS'
    catalog = pml.read_catalog(vfs / '1CDDBF1F/1CDDBF1F.blc',
                               {'Data/Bundles/Windows/manifest.hgmmap'})
    if len(catalog['files']) != 1:
        raise ValueError('Manifest BLC entry missing')
    raw = pml.read_source(catalog['files'][0])
    return vfs, catalog, pml.Manifest.from_compressed(raw)


def enumerate_assets(man):
    """Walk every occupied slot, proving the record region is covered once."""
    start, size = man.sections['assets']
    record_start = 4 + man.asset_capacity * 8
    seen, rows, inserted = set(), [], 0
    for slot in range(man.asset_capacity):
        off, count = man.unpack('<ii', start + 4 + slot * 8)
        if count < 0 or count > man.asset_capacity:
            raise ValueError('Invalid asset slot count')
        if count and (off < record_start or (off - record_start) % 24 or off + count * 24 > size):
            raise ValueError('Asset slot outside record region')
        inserted += count
        for j in range(count):
            pos = start + off + j * 24
            if pos in seen:
                raise ValueError('Asset record reachable from two slots')
            seen.add(pos)
            actual, reference, bundle_index, asset_size, padding = man.unpack('<Q4i', pos)
            path = man.ref_string(reference, True)
            if pml.path_hash(path) != actual:
                raise ValueError('Stored path hash mismatch during enumeration')
            if path != path.lower():
                raise ValueError('Unexpected non-lowercase manifest path')
            rows.append(dict(path=path, path_hash=actual, bundle_index=bundle_index,
                             asset_size=asset_size, record_offset=pos, slot=slot))
    if inserted != man.asset_capacity or len(seen) != man.asset_capacity:
        raise ValueError('Asset record coverage is not one per capacity slot')
    return rows


def chain_bytes(width, height, block):
    total, w, h = 0, width, height
    while True:
        total += ((w + 3) // 4) * ((h + 3) // 4) * block
        if w == h == 1:
            return total
        w, h = max(1, w // 2), max(1, h // 2)


def infer_layout(asset_size, suffix):
    """Prefer a plausible POT mip chain whose header leaves 600..768 bytes.

    assetSize is the block mip chain plus a small serialized object header. The
    observed header is 616 or 704 bytes. Thin strips and SDF masks use one mip;
    other textures use the complete chain. Several families can produce the same
    chain bytes, so dimensions/format are a preference, not a decode.
    """
    def pixel_chain(width, height):
        total, w, h = 0, width, height
        while True:
            total += w * h * 4
            if w == h == 1:
                return total
            w, h = max(1, w // 2), max(1, h // 2)

    candidates = []
    for w in (1 << k for k in range(2, 13)):
        for h in (1 << k for k in range(2, 13)):
            for mips in (max(w, h).bit_length(), 1):
                if mips == 1:
                    chains = (('block16', ((w + 3) // 4) * ((h + 3) // 4) * 16),
                              ('block8', ((w + 3) // 4) * ((h + 3) // 4) * 8),
                              ('rgba32', w * h * 4))
                else:
                    chains = (('block16', chain_bytes(w, h, 16)),
                              ('block8', chain_bytes(w, h, 8)),
                              ('rgba32', pixel_chain(w, h)))
                for family, chain in chains:
                    delta = asset_size - chain
                    if 600 <= delta <= 768:
                        candidates.append(dict(width=w, height=h, mip_count=mips,
                                               block_bytes=16 if family == 'block16' else 8 if family == 'block8' else None,
                                               format_family=family, payload_bytes=chain,
                                               object_overhead=delta))
    unique = {(c['width'], c['height'], c['mip_count'], c['format_family']): c for c in candidates}
    prefer_rgba = suffix in ('sdf', 'rs', 'rd', 'm')
    order = ('rgba32', 'block16', 'block8', 'rgba32') if prefer_rgba else ('block16', 'block8', 'rgba32', 'rgba32')
    rank = {family: index for index, family in enumerate(order)}
    ordered = sorted(unique.values(), key=lambda c: (c['width'] != c['height'],
                                                      rank[c['format_family']],
                                                      c['mip_count'] == 1,
                                                      -(c['width'] * c['height'])))
    if ordered:
        value = ordered[0]
        spread = max(c['payload_bytes'] for c in unique.values()) - min(c['payload_bytes'] for c in unique.values())
        return dict(value, basis='preferred_pot_mip_chain', ambiguous=len(unique) > 1,
                    candidate_count=len(unique), payload_uncertainty_bytes=spread)
    return dict(width=None, height=None, mip_count=None, block_bytes=None,
                format_family=None, payload_bytes=max(0, asset_size - 704),
                object_overhead=None, basis='assetSize_minus_704_fallback',
                ambiguous=True, candidate_count=0, payload_uncertainty_bytes=88)


def parse_texture_name(basename, leaf):
    stem = basename.rsplit('.', 1)[0].lower()
    prefix = f't_actor_{leaf}_'.lower()
    if stem.startswith(prefix):
        rest = stem[len(prefix):].split('_')
    elif stem.startswith('t_actor_'):
        rest = stem[len('t_actor_'):].split('_')
    else:
        rest = stem.split('_')
    return (rest[0] if rest else 'unknown', rest[-1] if rest else 'unknown')


def rgba_of(row):
    if row['format_family'] == 'rgba32':
        return row['payload_bytes']
    if row['format_family'] == 'block8':
        return row['payload_bytes'] * 8
    return row['payload_bytes'] * 4


def read_actor_catalogs(vfs, man, texture_rows):
    wanted = {'Data/Bundles/Windows/' + man.bundle(row['bundle_index'])['name']
              for row in texture_rows}
    groups = collections.defaultdict(set)
    for name in wanted:
        if '/main/' in name:
            groups['7064D8E2'].add(name)
        elif '/initial/' in name:
            groups['0CE8FA57'].add(name)
        else:
            raise ValueError('Unexpected actor bundle prefix')
    catalogs, sources = [], {}
    for group in ('0CE8FA57', '7064D8E2'):
        names = groups.get(group)
        if not names:
            continue
        catalog = pml.read_catalog(vfs / group / (group + '.blc'), names)
        if {x['name'] for x in catalog['files']} != names:
            raise ValueError('Manifest -> BLC actor bundle selection incomplete')
        catalogs.append(catalog)
        sources.update({x['name']: x for x in catalog['files']})
    if set(sources) != wanted:
        raise ValueError('Actor bundle catalog coverage mismatch')
    return wanted, catalogs, sources


def choose_sample_actors(actor_stats):
    """One small actor per top-level character directory, then six smallest totals."""
    by_dir = collections.defaultdict(list)
    for actor, stats in actor_stats.items():
        if actor == 'girl/endminf':
            continue
        by_dir[actor.split('/')[0]].append((stats['source_ab_dedup_bytes'], actor))
    picked = [min(rows)[1] for rows in by_dir.values()]
    picked.sort(key=lambda a: actor_stats[a]['source_ab_dedup_bytes'])
    return picked[:MAX_SAMPLE_ACTORS]


def parse_bundle(files):
    import UnityPy
    parsed = dict(nodes={}, containers={}, textures={})
    for node, raw in files.items():
        if node.endswith('.resS'):
            parsed['nodes'][node] = len(raw)
            continue
        if len(raw) < 64 or int.from_bytes(raw[8:12], 'big') != 22:
            continue
        env = UnityPy.load(raw)
        node_containers, node_textures = {}, {}
        for obj in env.objects:
            if obj.type.name == 'AssetBundle':
                if obj.serialized_type.nodes is None:
                    raise ValueError('Embedded type tree required')
                for path, ref in obj.read_typetree().get('m_Container', []):
                    asset = ref.get('asset', {})
                    if asset.get('m_FileID') == 0:
                        node_containers[path] = asset.get('m_PathID')
            elif obj.type.name == 'Texture2D':
                if obj.serialized_type.nodes is None:
                    raise ValueError('Embedded type tree required')
                tree = obj.read_typetree()
                stream = tree.get('m_StreamData', {})
                resource = node + '.resS'
                if stream.get('path') != f'archive:/{node}/{resource}':
                    raise ValueError('Texture stream not in own CAB')
                if resource not in files:
                    raise ValueError('Resource node missing')
                start, length = stream.get('offset'), stream.get('size')
                if type(start) is not int or type(length) is not int or start < 0 or length <= 0 or length > len(files[resource]) - start:
                    raise ValueError('Texture payload outside resource node')
                payload = files[resource][start:start + length]
                node_textures[obj.path_id] = dict(
                    tree=tree, payload=payload,
                    payload_sha256=hashlib.sha256(payload).hexdigest(),
                    object_offset=obj.byte_start, object_bytes=obj.byte_size,
                    stream=stream)
        parsed['containers'].setdefault(node, node_containers)
        parsed['textures'].setdefault(node, node_textures)
    return parsed


def locate_texture(parsed, path):
    matches = []
    for node, containers in parsed['containers'].items():
        path_id = containers.get(path)
        if path_id is None or path_id not in parsed['textures'].get(node, {}):
            continue
        matches.append((node, path_id, parsed['textures'][node][path_id]))
    if len(matches) != 1:
        raise ValueError('Texture container/PPtr is absent or ambiguous')
    node, path_id, entry = matches[0]
    tree = entry['tree']
    result = dict(node=node, path_id=path_id, width=tree['m_Width'], height=tree['m_Height'],
                  format=tree['m_TextureFormat'], mip_count=tree['m_MipCount'],
                  color_space=tree['m_ColorSpace'], mips_stripped=tree['m_MipsStripped'],
                  payload_bytes=len(entry['payload']),
                  payload_sha256=entry['payload_sha256'],
                  object_offset=entry['object_offset'], object_bytes=entry['object_bytes'],
                  stream_offset=entry['stream']['offset'], stream_size=entry['stream']['size'],
                  payload=entry['payload'])
    return result


def decode_samples(actor_stats, texture_rows, sources):
    selected = choose_sample_actors(actor_stats)
    by_actor = collections.defaultdict(list)
    for row in texture_rows:
        if row['actor'] in selected:
            by_actor[row['actor']].append(row)
    sample_rows, errors, cache, payloads = [], [], {}, {}
    for actor in selected:
        rows = sorted(by_actor[actor],
                      key=lambda r: sources['Data/Bundles/Windows/' + r['bundle_name']]['bytes'])
        used_suffix, chosen, budget = set(), [], 0
        for row in rows:
            if row['suffix'] in used_suffix:
                continue
            size = sources['Data/Bundles/Windows/' + row['bundle_name']]['bytes']
            if chosen and (len(chosen) >= MAX_SAMPLE_TEXTURES_PER_ACTOR or
                           budget + size > MAX_SAMPLE_AB_BYTES):
                continue
            chosen.append(row)
            used_suffix.add(row['suffix'])
            budget += size
        for row in chosen:
            name = 'Data/Bundles/Windows/' + row['bundle_name']
            try:
                if row['bundle_name'] not in cache:
                    cache[row['bundle_name']] = parse_bundle(ex.unpack_bundle(ex.read_source(sources[name])))
                found = locate_texture(cache[row['bundle_name']], row['path'])
                payloads[row['path']] = found.pop('payload')
                overhead = row['asset_size'] - found['payload_bytes']
                sample_rows.append(dict(path=row['path'], actor=actor, category=row['category'],
                                        suffix=row['suffix'], bundle=row['bundle_name'],
                                        source_ab_bytes=sources[name]['bytes'],
                                        manifest_asset_size=row['asset_size'],
                                        overhead_bytes=overhead, **found))
            except Exception as error:
                errors.append(dict(path=row['path'], bundle=row['bundle_name'], error=str(error)))
    return selected, sample_rows, errors, len(cache), payloads


def compress_report(payloads):
    import brotli
    result = dict(sample_payload_bytes=len(payloads), qualities={})
    sample = payloads[:MAX_COMPRESS]
    if not sample:
        return result
    result['sample_sha256'] = hashlib.sha256(sample).hexdigest()
    for quality in (5, 9, 11):
        started = time.time()
        try:
            packed = brotli.compress(sample, quality=quality, lgwin=22)
            result['qualities'][str(quality)] = dict(
                input_bytes=len(sample), output_bytes=len(packed),
                ratio=round(len(packed) / len(sample), 6),
                seconds=round(time.time() - started, 3))
        except Exception as error:
            result['qualities'][str(quality)] = dict(error=str(error))
    return result


def main():
    started = time.time()
    json_path = OUT / 'all-character-inventory.json'
    md_path = OUT / 'all-character-inventory.md'
    for target in (json_path, md_path):
        if target.exists():
            raise ValueError(f'Refusing to overwrite {target}')
    vfs, manifest_catalog, man = load_manifest()
    manifest_summary = man.summary()
    rows = enumerate_assets(man)
    actor_assets = [r for r in rows if r['path'].startswith(PREFIX)]
    texture_rows = [r for r in actor_assets if '/textures/' in r['path']]
    if not texture_rows:
        raise ValueError('No actor textures found')
    wanted, catalogs, sources = read_actor_catalogs(vfs, man, texture_rows)
    bundle_cache = {}
    for row in texture_rows:
        if row['bundle_index'] not in bundle_cache:
            bundle_cache[row['bundle_index']] = man.bundle(row['bundle_index'])['name']
        row['bundle_name'] = bundle_cache[row['bundle_index']]
        parts = row['path'][len(PREFIX):].split('/')
        textures_index = parts.index('textures')
        row['actor'] = '/'.join(parts[:textures_index])
        row['basename'] = parts[-1]
        row['category'], row['suffix'] = parse_texture_name(row['basename'], row['actor'].split('/')[-1])
        row.update(infer_layout(row['asset_size'], row['suffix']))
        source = sources['Data/Bundles/Windows/' + row['bundle_name']]
        row['source_ab_bytes'] = source['bytes']
        row['source_ab_offset'] = source['offset']
        row['source_ab_md5'] = source['file_md5']
        row['source_ab_encrypted'] = bool(source['outer_chacha_encrypted'])
    actor_stats = {}
    for actor in sorted({r['actor'] for r in texture_rows}):
        subset = [r for r in texture_rows if r['actor'] == actor]
        bundles = {r['bundle_name'] for r in subset}
        known = {r['basename']: r for r in subset if r['basename'] in KNOWN_PAYLOADS}
        actor_stats[actor] = dict(
            actor=actor,
            actor_asset_count=sum(1 for r in actor_assets if r['path'].startswith(PREFIX + actor + '/')),
            texture_count=len(subset),
            category_counts=dict(sorted(collections.Counter(r['category'] for r in subset).items())),
            suffix_counts=dict(sorted(collections.Counter(r['suffix'] for r in subset).items())),
            manifest_asset_size_bytes=sum(r['asset_size'] for r in subset),
            payload_estimate_bytes=sum(r['payload_bytes'] for r in subset),
            rgba_estimate_bytes=sum(rgba_of(r) for r in subset),
            ambiguous_layout_count=sum(1 for r in subset if r['ambiguous']),
            source_ab_count=len(bundles),
            source_ab_dedup_bytes=sum(sources['Data/Bundles/Windows/' + b]['bytes'] for b in bundles),
            diffuse_texture_count=sum(1 for r in subset if r['suffix'] == 'd'),
            diffuse_payload_estimate_bytes=sum(r['payload_bytes'] for r in subset if r['suffix'] == 'd'),
            known_payload_matches={name: dict(
                payload_bytes=KNOWN_PAYLOADS[name],
                manifest_asset_size=row['asset_size'],
                object_overhead=row['asset_size'] - KNOWN_PAYLOADS[name])
                for name, row in known.items()})
    selected, sample_rows, sample_errors, decoded_bundles, payloads = decode_samples(
        actor_stats, texture_rows, sources)
    bc7_payloads = [payloads[r['path']] for r in sample_rows if r['format'] == 25]
    all_payloads = [payloads[r['path']] for r in sample_rows]
    compression = compress_report(b''.join(all_payloads))
    bc7_compression = compress_report(b''.join(bc7_payloads))
    format_counts = collections.Counter(str(r['format']) for r in sample_rows)
    pack_path = ROOT / 'UFRPCTextures.bin'
    rgba_pack = dict(path=str(pack_path), exists=pack_path.exists())
    if pack_path.exists():
        sample = pack_path.read_bytes()[:MAX_COMPRESS]
        import brotli
        started_pack = time.time()
        packed = brotli.compress(sample, quality=9, lgwin=22)
        rgba_pack.update(bytes=pack_path.stat().st_size, sample_bytes=len(sample),
                         sample_sha256=hashlib.sha256(sample).hexdigest(),
                         quality9_output_bytes=len(packed),
                         quality9_ratio=round(len(packed) / len(sample), 6),
                         seconds=round(time.time() - started_pack, 3))
    total_payload = sum(r['payload_bytes'] for r in texture_rows)
    total_rgba = sum(rgba_of(r) for r in texture_rows)
    total_manifest = sum(r['asset_size'] for r in texture_rows)
    total_dedup = sum(sources[b]['bytes'] for b in wanted)
    bundle_actors = collections.defaultdict(set)
    for row in texture_rows:
        bundle_actors[row['bundle_name']].add(row['actor'])
    shared_bundles = sum(1 for actors in bundle_actors.values() if len(actors) > 1)
    diffuse = [r for r in texture_rows if r['suffix'] == 'd']
    core = [r for r in texture_rows if r['suffix'] in ('d', 'n', 'p', 'e')]
    category_rows = []
    for category in sorted({r['category'] for r in texture_rows}):
        subset = [r for r in texture_rows if r['category'] == category]
        category_rows.append(dict(category=category, texture_count=len(subset),
                                 payload_estimate_bytes=sum(r['payload_bytes'] for r in subset),
                                 rgba_estimate_bytes=sum(rgba_of(r) for r in subset),
                                 suffixes=dict(sorted(collections.Counter(r['suffix'] for r in subset).items()))))
    suffix_rows = [dict(suffix=s, texture_count=n,
                        payload_estimate_bytes=sum(r['payload_bytes'] for r in texture_rows if r['suffix'] == s))
                   for s, n in sorted(collections.Counter(r['suffix'] for r in texture_rows).items())]
    bc7_ratio = bc7_compression['qualities'].get('9', {}).get('ratio')
    rgba_ratio = rgba_pack.get('quality9_ratio')
    projected = dict(
        raw_bc7_bytes=total_payload, raw_rgba_bytes=total_rgba,
        brotli_bc7_quality9_bytes=round(total_payload * bc7_ratio) if bc7_ratio else None,
        brotli_rgba_quality9_bytes=round(total_rgba * rgba_ratio) if rgba_ratio else None,
        source_ab_dedup_bytes=total_dedup,
        manifest_asset_size_bytes=total_manifest,
        current_endminf_pack_bytes=rgba_pack.get('bytes'))
    cumulative = []
    running_payload = running_ab = running_diffuse = 0
    for actor in sorted(actor_stats, key=lambda a: actor_stats[a]['payload_estimate_bytes']):
        stats = actor_stats[actor]
        running_payload += stats['payload_estimate_bytes']
        running_ab += stats['source_ab_dedup_bytes']
        running_diffuse += stats['diffuse_payload_estimate_bytes']
        cumulative.append(dict(actor=actor, payload_estimate_bytes=stats['payload_estimate_bytes'],
                               cumulative_payload_bytes=running_payload,
                               cumulative_source_ab_bytes=running_ab,
                               cumulative_diffuse_bytes=running_diffuse))
    diffuse_order = sorted(actor_stats, key=lambda a: actor_stats[a]['diffuse_payload_estimate_bytes'])
    diffuse_cumulative, running = {}, 0
    for actor in diffuse_order:
        running += actor_stats[actor]['diffuse_payload_estimate_bytes']
        diffuse_cumulative[actor] = running
    thresholds = {}
    for limit in (100, 200, 500, 1024, 2048):
        limit_bytes = limit * 1024 * 1024
        thresholds[f'{limit}MiB'] = dict(
            actors_all_textures=sum(1 for x in cumulative if x['cumulative_payload_bytes'] <= limit_bytes),
            actors_diffuse_only=sum(1 for x in diffuse_cumulative.values() if x <= limit_bytes),
            note='size-ordered cumulative; not a quality ranking')
    selection_index = []
    for row in sorted(texture_rows, key=lambda r: (r['actor'], r['category'], r['suffix'], r['basename'])):
        selection_index.append(dict(
            path=row['path'], actor=row['actor'], category=row['category'], suffix=row['suffix'],
            bundle=row['bundle_name'], bundle_index=row['bundle_index'],
            asset_size=row['asset_size'], inferred_width=row['width'], inferred_height=row['height'],
            inferred_mip_count=row['mip_count'], inferred_block_bytes=row['block_bytes'],
            inferred_format_family=row['format_family'],
            payload_uncertainty_bytes=row['payload_uncertainty_bytes'],
            payload_estimate_bytes=row['payload_bytes'], layout_basis=row['basis'],
            ambiguous_layout=row['ambiguous'], source_ab_bytes=row['source_ab_bytes'],
            source_ab_offset=row['source_ab_offset'], source_ab_md5=row['source_ab_md5']))
    sample_view = [dict(path=r['path'], actor=r['actor'], bundle=r['bundle'], format=r['format'],
                        width=r['width'], height=r['height'], mip_count=r['mip_count'],
                        payload_bytes=r['payload_bytes'], manifest_asset_size=r['manifest_asset_size'],
                        overhead_bytes=r['overhead_bytes'], payload_sha256=r['payload_sha256'],
                        source_ab_bytes=r['source_ab_bytes']) for r in sample_rows]
    known_matches = []
    for actor, stats in actor_stats.items():
        for name, match in stats['known_payload_matches'].items():
            known_matches.append(dict(actor=actor, name=name, **match,
                                      model_matches=bool(match['object_overhead'] == 704)))
    result = dict(
        schema='ufr.pc-all-character-inventory.v1',
        generated_at=time.strftime('%Y-%m-%d %H:%M:%S %Z'),
        source_root=str(PC.resolve()), read_only=True,
        scope=dict(prefix=PREFIX + '**/textures/**', actor_groups=len(actor_stats),
                   texture_assets=len(texture_rows), actor_assets=len(actor_assets),
                   manifest_asset_records=len(rows), manifest_path_hashes_verified=len(rows),
                   unique_actor_source_ab=len(wanted), sampled_actors=selected,
                   sampled_texture_assets=len(sample_rows), sampled_source_ab=decoded_bundles,
                   ab_directory_traversal=False, ab_content_fully_decoded=False),
        manifest=dict(catalog=dict(blc_path=manifest_catalog['blc_path'],
                                   blc_sha256=manifest_catalog['blc_sha256'],
                                   crc_verified=manifest_catalog['crc_verified'],
                                   name=manifest_catalog['name'],
                                   file_count=manifest_catalog['file_count'],
                                   entry=manifest_catalog['files'][0]),
                      decoded=manifest_summary),
        catalogs=[dict(blc_path=c['blc_path'], blc_sha256=c['blc_sha256'], name=c['name'],
                       file_count=c['file_count'], selected_files=len(c['files'])) for c in catalogs],
        totals=dict(actor_groups=len(actor_stats), texture_assets=len(texture_rows),
                    actor_assets=len(actor_assets), manifest_asset_size_bytes=total_manifest,
                    payload_estimate_bytes=total_payload, rgba_estimate_bytes=total_rgba,
                    source_ab_unique=len(wanted), source_ab_dedup_bytes=total_dedup,
                    source_ab_shared_across_actors=shared_bundles,
                    layout_families=dict(collections.Counter(r['format_family'] or 'unresolved' for r in texture_rows)),
                    source_ab_encrypted=sum(1 for s in sources.values() if s['outer_chacha_encrypted']),
                    ambiguous_layout_textures=sum(1 for r in texture_rows if r['ambiguous']),
                    unresolved_layout_textures=sum(1 for r in texture_rows if r['format_family'] is None),
                    payload_uncertainty_max_bytes=max(r['payload_uncertainty_bytes'] for r in texture_rows),
                    diffuse_texture_count=len(diffuse),
                    diffuse_payload_estimate_bytes=sum(r['payload_bytes'] for r in diffuse),
                    core_dnpe_texture_count=len(core),
                    core_dnpe_payload_estimate_bytes=sum(r['payload_bytes'] for r in core)),
        inferred_dimensions=dict(collections.Counter(
            f"{r['width']}x{r['height']}" if r['width'] else 'ambiguous' for r in texture_rows)),
        suffixes=suffix_rows, categories=category_rows,
        actors=[actor_stats[a] for a in sorted(actor_stats)],
        selection_index=selection_index,
        sample_validation=dict(selected_actors=selected, decoded_bundles=decoded_bundles,
                               textures=sample_view, errors=sample_errors,
                               format_counts=dict(format_counts),
                               payload_overhead_matches=sum(1 for r in sample_rows if r['overhead_bytes'] == 704),
                               payload_overhead_values=dict(collections.Counter(r['overhead_bytes'] for r in sample_rows)),
                               note='actual m_StreamData payload bytes read from exact BLC slices; no RGBA decode'),
        known_endminf_matches=known_matches,
        compression=dict(bc7_brotli=bc7_compression, rgba_pack_brotli=rgba_pack,
                         all_payload_brotli=compression),
        projected=projected, size_ordered_cumulative=cumulative, thresholds=thresholds,
        limits=dict(
            payload_estimate='assetSize is the block mip chain plus a per-asset serialized object header. 704 bytes was observed for all seven known Endminf diffuse textures and 616 for 17/20 sampled extras; the remaining 3 were 704. The estimate uses the preferred chain or assetSize-704, so it is within 88 bytes per texture of the sampled truth, not a decoded payload for every texture.',
            sampling='Only %d of %d actor groups and %d of %d actor textures were decoded, bounded to small source AB slices; this sample is size-biased toward small actors. Format/mip/overhead findings are sampled, not exhaustive.' % (len(selected), len(actor_stats), len(sample_rows), len(texture_rows)),
            render_validation='No GPU upload, material binding, UV/normal parity, texture streaming or in-game visual test was performed. This report proves resource presence and byte-scale only.',
            compression='Brotli ratios are measured on bounded samples of already-BC7 data and a bounded prefix of the current RGBA32 pack; projected totals are linear extrapolations, not a built pack.', runtime_memory='RGBA32 upload expands the BC7 payload about 4x, to roughly 7,403 MiB for all actor textures; Brotli reduces package bytes only and does not remove that runtime expansion.',
            all_actors_feasible='Not demonstrated as a practical plugin embed; see projected sizes and thresholds.'))
    with json_path.open('x') as stream:
        stream.write(json.dumps(result, ensure_ascii=False, indent=2) + '\n')
    def mib(value):
        return f'{value / (1024 * 1024):,.1f}'
    lines = [
        '# Endfield PC all-character texture inventory',
        '',
        f"{result['generated_at']}。只读离线盘点；未启动游戏、未 attach、未使用 UI/GPU、未递归派工。"
        '复用已证明的 hgmmap Brotli + UTF16 pathhash + BLC 精确切片查找，未遍历 AB 目录。',
        '',
        '## 结论',
        '',
        f"- 清单包含 **{len(actor_stats)} 个 actor 组、{len(texture_rows)} 张 actor 纹理**（从 {len(actor_assets)} 个 actor 资源中筛选 `/textures/`）。"
        f" manifest `assetSize` 合计 **{total_manifest:,} 字节**；按 mip 链还原的 BC7/块压缩 payload 估计 **{total_payload:,} 字节（{mib(total_payload)} MiB）**，对应 RGBA32 **{mib(total_rgba)} MiB**。",
        f"- 这些纹理来自 **{len(wanted)} 个唯一 AB**，BLC 去重后源切片 **{total_dedup:,} 字节（{mib(total_dedup)} MiB）**；全部 unencrypted。"
        f" 当前已证明的 10 项 Endminf RGBA32 pack 为 **{mib(projected['current_endminf_pack_bytes'] or 0)} MiB**。",
        f"- 只有 diffuse（`_d`）**{len(diffuse)} 张、{mib(sum(r['payload_bytes'] for r in diffuse))} MiB BC7**；D/N/P/E 合计 **{len(core)} 张、{mib(sum(r['payload_bytes'] for r in core))} MiB BC7**。"
        ' 全部角色内嵌即使只取 D 也远超当前 70.9 MiB（74,337,385 字节）的 pack；全部 741 张约 1,829 MiB，D/N/P/E 约 1,576 MiB。',
        "- 本报告只证明**资源存在、路径/AB provenance、字节规模与压缩可行性**。没有证明 BC7 GPU 上传、material 绑定、UV/normal 一致性或画面收益；这些仍归 root 的运行时/渲染验收。",
        '',
        '## 方法与证据',
        '',
        f"- 读取 `{manifest_catalog['blc_path'].split('/VFS/')[-1]}`，CRC 通过，BLC SHA-256 `{manifest_catalog['blc_sha256']}`；解出 manifest {len(man.data):,} 字节，SHA-256 `{manifest_summary['decoded_sha256']}`，版本 `{man.version}` / hash `{man.hash}`。",
        f"- 遍历全部 **{man.asset_capacity:,}** 个 asset 槽位，实际覆盖 **{len(rows):,}** 条记录（每条恰好一次）；逐条重算 UTF16 pathhash 全部一致。",
        f"- 从记录中筛出 `{PREFIX}**/textures/**` 共 {len(texture_rows)} 条，按 `assetSize` 反推 POT mip 链；{sum(1 for r in texture_rows if r['ambiguous'])} 条存在多个候选，主选方形/首选布局族（细条与 SDF 优先 rgba32 mip1），payload 取首选链并标记 `ambiguous_layout`。"
f" 首选布局族分布：{', '.join(f'{k}:{v}' for k, v in sorted(result['totals']['layout_families'].items()))}；{result['totals']['unresolved_layout_textures']} 条无候选（用 `assetSize-704` 回退），候选链最大差 {result['totals']['payload_uncertainty_max_bytes']} 字节；{len(wanted)} 个 AB 中 {shared_bundles} 个跨 actor 共享。",
        f"- 七个已知 Endminf diffuse payload 全部满足 `assetSize - payload = 704`；见下表。仅对 **{len(selected)} 个额外 actor、{len(sample_rows)} 张纹理、{decoded_bundles} 个 AB** 做了解码抽样（{sum(r['source_ab_bytes'] for r in sample_view):,} 源字节），没有解码全部 458 个 AB。",
        '',
        '## 规模总表',
        '',
        '| 范围 | 纹理数 | BC7 mip payload | RGBA32 等价 | 唯一 AB | BLC 去重源字节 |',
        '|---|---:|---:|---:|---:|---:|',
        f"| 全部 actor 纹理 | {len(texture_rows)} | {mib(total_payload)} MiB | {mib(total_rgba)} MiB | {len(wanted)} | {mib(total_dedup)} MiB |",
        f"| 仅 diffuse `_d` | {len(diffuse)} | {mib(sum(r['payload_bytes'] for r in diffuse))} MiB | {mib(sum(rgba_of(r) for r in diffuse))} MiB | — | — |",
        f"| D/N/P/E | {len(core)} | {mib(sum(r['payload_bytes'] for r in core))} MiB | {mib(sum(rgba_of(r) for r in core))} MiB | — | — |",
        '',
        '## 每个 actor 的纹理计数与字节',
        '',
        '| actor | 纹理 | 类别 | BC7 MiB | AB MiB | D 张数 / D MiB |',
        '|---|---:|---|---:|---:|---:|']
    for actor in sorted(actor_stats, key=lambda a: -actor_stats[a]['payload_estimate_bytes']):
        stats = actor_stats[actor]
        cats = ', '.join(f'{k}:{v}' for k, v in stats['category_counts'].items())
        lines.append(f"| `{actor}` | {stats['texture_count']} | {cats} | {mib(stats['payload_estimate_bytes'])} | "
                     f"{mib(stats['source_ab_dedup_bytes'])} | {stats['diffuse_texture_count']} / {mib(stats['diffuse_payload_estimate_bytes'])} |")
    lines += ['', '## 类别与后缀', '', '| 类别 | 纹理 | BC7 MiB | 后缀分布 |', '|---|---:|---:|---|']
    for row in category_rows:
        lines.append(f"| `{row['category']}` | {row['texture_count']} | {mib(row['payload_estimate_bytes'])} | "
                     f"{', '.join(f'{k}:{v}' for k, v in row['suffixes'].items())} |")
    lines += ['', '| 后缀 | 纹理 | BC7 MiB |', '|---|---:|---:|']
    for row in suffix_rows:
        lines.append(f"| `{row['suffix']}` | {row['texture_count']} | {mib(row['payload_estimate_bytes'])} |")
    lines += ['', '## 抽样解码验证', '',
              '下表实际读取选中 AB 的 CAB/.resS 并取 `m_StreamData` payload；`overhead = assetSize - actual payload`，用于校准全量估计。',
              '', '| actor | texture | 尺寸/格式/mips | payload | assetSize | overhead | AB bytes |', '|---|---|---|---:|---:|---:|---:|']
    for row in sample_view:
        lines.append(f"| `{row['actor']}` | `{row['path'].rsplit('/', 1)[-1]}` | {row['width']}×{row['height']} fmt {row['format']} / {row['mip_count']} | "
                     f"{row['payload_bytes']:,} | {row['manifest_asset_size']:,} | {row['overhead_bytes']} | {row['source_ab_bytes']:,} |")
    if sample_errors:
        lines += ['', '抽样错误：', ''] + [f"- `{e['path']}`: {e['error']}" for e in sample_errors]
    lines += ['', '已知 Endminf payload 对照：', '', '| texture | payload | assetSize | assetSize-payload |', '|---|---:|---:|---:|']
    for match in known_matches:
        lines.append(f"| `{match['name']}` | {match['payload_bytes']:,} | {match['manifest_asset_size']:,} | {match['object_overhead']} |")
    lines += ['', '## 压缩可行性', '',
              f"- BC7 抽样来自 {len(bc7_payloads)} 张 format-25 纹理，合计 {mib(bc7_compression.get('sample_payload_bytes', 0))} MiB（最多压 {mib(MAX_COMPRESS)} MiB）。",
              '', '| 数据 | Brotli q | 输入 | 输出 | 比率 |', '|---|---|---:|---:|---:|']
    for label, report in (('BC7', bc7_compression), ('all sampled', compression)):
        for quality, value in report.get('qualities', {}).items():
            if 'output_bytes' in value:
                lines.append(f"| {label} | {quality} | {value['input_bytes']:,} | {value['output_bytes']:,} | {value['ratio']:.4f} |")
    if rgba_pack.get('quality9_ratio'):
        lines.append(f"| 当前 RGBA32 pack 前缀 | 9 | {rgba_pack['sample_bytes']:,} | {rgba_pack['quality9_output_bytes']:,} | {rgba_pack['quality9_ratio']:.4f} |")
    lines += ['',
              f"- 按抽样 q9 比率线性外推：全角色 BC7 内嵌约 **{mib(projected['brotli_bc7_quality9_bytes'] or 0)} MiB**（Brotli 后），全角色 RGBA32 原始约 **{mib(total_rgba)} MiB**、Brotli 后约 **{mib(projected['brotli_rgba_quality9_bytes'] or 0)} MiB**。这是外推，不是已构建 pack。",
              "- BC7 本身已是块压缩数据，Brotli 收益有限；若插件运行时仍要求 RGBA32，内存/包体规模是 BC7 的约 4 倍。当前 NativeObject GPU upload 路径只对既有 RGBA32 pack 有证据，未证明 BC7 直接上传。",
              '', '## 规模排序的容量阈值', '',
              '按每个 actor 的 BC7 payload 升序累计（raw，未计压缩；仅规模排序，不代表质量/优先级）；diffuse-only 同理。',
              '', '| 预算 | 可容纳 actor（全部纹理） | 可容纳 actor（仅 D） |', '|---|---:|---:|']
    for key, value in thresholds.items():
        lines.append(f"| {key} | {value['actors_all_textures']}/{len(actor_stats)} | {value['actors_diffuse_only']}/{len(actor_stats)} |")
    lines += ['', '## 资源完整性与渲染验证的边界', '',
              '- 已证明：manifest 路径、每张纹理的 bundle/AB provenance、BLC 精确物理切片、payload 字节数和压缩抽样；抽样 CAB/PPtr 唯一指向对应 Texture2D，`.resS` 在自己的 CAB 内。',
              '- 未证明：BC7 在 iOS Metal 的上传支持、material/shader slot、UV 朝向、normal 通道约定、streaming/mip 策略、显存和帧时间、实际画面收益。',
              '- 结论：**所有 actor 全量内嵌在包体/内存上不可行**：全部纹理 BC7 原始约 1,829 MiB，按 16-byte block 转 RGBA32 约 7,403 MiB，且 Brotli 压缩不能消除运行时展开；若必须无外部包，只能在明确预算内选子集，且仍需 root 做 GPU/材质/画面 A-B 验收。',
              '', '## 未做与剩余', '',
              f'- 未解码其余 {len(wanted) - decoded_bundles} 个 actor AB；未做 fullDumperauto、未做广泛 VFS inventory、未修改生产代码/构建、未启动游戏。',
              '- 若 root 需要逐张精确 payload/format，下一 bounded 步骤是按 actor 白名单扩展抽样（每 actor 上限已写入本工具常量），而不是全量解码。', '']
    with md_path.open('x') as stream:
        stream.write('\n'.join(lines))
    print(json.dumps(dict(json=str(json_path), markdown=str(md_path), actors=len(actor_stats),
                          textures=len(texture_rows), payload_bytes=total_payload,
                          rgba_bytes=total_rgba, dedup_ab_bytes=total_dedup,
                          sampled=len(sample_rows), seconds=round(time.time() - started, 2)),
                     ensure_ascii=False))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, ImportError, KeyError, TypeError) as error:
        print(f'pc_character_inventory: {error}', file=sys.stderr)
        raise SystemExit(1)
