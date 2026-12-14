#!/usr/bin/env python3
"""Generate the Endfield iOS LOD0 mesh, prefab and material indexes from manifest data."""
from __future__ import annotations

import argparse
import collections
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import re
import sys
import tempfile

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
DOCUMENTS_VFS = (Path.home() / 'Library/Containers/com.gryphline.endfield.ios/'
                 'Data/Documents/VFS')
MANIFEST_BLC = '1CDDBF1F/1CDDBF1F.blc'
MANIFEST_ENTRY = 'Data/Bundles/iOS/manifest.hgmmap'


ACTOR_ROOT = 'assets/beyond/arts/entity/actor/'
LOD_MATERIAL_PREFIX = 'm_actor_lod_'

# PC manifest content version 26781849. Each (full, extra, mesh) was verified
# through both material PPtrs and the one-submesh Mesh PPtr of a tier-0 SMR.
# No verified single-slot tier-0 renderer used any of these same (full, mesh)
# pairs. PC evidence report SHA-256: ddfa0de66c28162c6c3ce89a0baab755c3ff67f1ea21a0970f15a7454efb6fc5.
PC_DUAL_SLOT_EVIDENCE = (
    ('m_actor_aglina_hair_01', 'm_actor_aglina_hairt_01', 's_actor_aglina_hair_01_lod0'),
    ('m_actor_ardelia_hair_01', 'm_actor_ardelia_hairt_01', 's_actor_ardelia_hair_01_lod0'),
    ('m_actor_aurora_hair_01', 'm_actor_aurora_hairt_01', 's_actor_aurora_hair_01_lod0'),
    ('m_actor_avywen_hair_01', 'm_actor_avywen_hairt_01', 's_actor_avywen_hair_01_lod0'),
    ('m_actor_azrila_hair_01', 'm_actor_azrila_hairt_01', 's_actor_azrila_hair_01_lod0'),
    ('m_actor_bounda_hair_01', 'm_actor_bounda_hairt_01', 's_actor_bounda_hair_01_lod0'),
    ('m_actor_camille_hair_01', 'm_actor_camille_hairt_01', 's_actor_camille_hair_01_lod0'),
    ('m_actor_chen_hair_01', 'm_actor_chen_hairt_01', 's_actor_chen_hair_01_lod0'),
    ('m_actor_endminf_hair_01', 'm_actor_endminf_hairt_01', 's_actor_endminf_hair_01_lod0'),
    ('m_actor_endminm_hair_01', 'm_actor_endminm_hairt_01', 's_actor_endminm_hair_01_lod0'),
    ('m_actor_jsspsi_hair_01', 'm_actor_jsspsi_hairt_01', 's_actor_jsspsi_hair_01_lod0'),
    ('m_actor_karin_hair_01', 'm_actor_karin_hairt_01', 's_actor_karin_hair_01_lod0'),
    ('m_actor_laevat_hair_01', 'm_actor_laevat_hairt_01', 's_actor_laevat_hair_01_lod0'),
    ('m_actor_lastrite_hair_01', 'm_actor_lastrite_hairt_01', 's_actor_lastrite_hair_01_lod0'),
    ('m_actor_lifeng_hair_01', 'm_actor_lifeng_hairt_01', 's_actor_lifeng_hair_01_lod0'),
    ('m_actor_liino_hair_01', 'm_actor_liino_hairt_01', 's_actor_liino_hair_01_lod0'),
    ('m_actor_lizhiyan_hair_01', 'm_actor_lizhiyan_hairt_01', 's_actor_lizhiyan_hair_01_lod0'),
    ('m_actor_meurs_hair_01', 'm_actor_meurs_hairt_01', 's_actor_meurs_hair_01_lod0'),
    ('m_actor_mifu_hair_01', 'm_actor_mifu_hairt_01', 's_actor_mifu_hair_01_lod0'),
    ('m_actor_minghe_hair_01', 'm_actor_minghe_hairt_01', 's_actor_minghe_hair_01_lod0'),
    ('m_actor_minghe_hair_02', 'm_actor_minghe_hairt_02', 's_actor_minghe_hair_01_lod0'),
    ('m_actor_pelica_hair_01', 'm_actor_pelica_hairt_01', 's_actor_pelica_hair_01_lod0'),
    ('m_actor_pograni_hair_01', 'm_actor_pograni_hairt_01', 's_actor_pograni_hair_01_lod0'),
    ('m_actor_seraph_hair_01', 'm_actor_seraph_hairt_01', 's_actor_seraph_hair_01_lod0'),
    ('m_actor_tangtang_hair_01', 'm_actor_tangtang_hairt_01', 's_actor_tangtang_hair_01_lod0'),
    ('m_actor_typhoea_hair_01', 'm_actor_typhoea_hairt_01', 's_actor_typhoea_hair_01_lod0'),
    ('m_actor_whiten_hair_01', 'm_actor_whiten_hairt_01', 's_actor_whiten_hair_01_lod0'),
    ('m_actor_wolfgd_hair_01', 'm_actor_wolfgd_hairt_01', 's_actor_wolfgd_hair_01_lod0'),
    ('m_actor_wulfa_hair_01', 'm_actor_wulfa_hairt_01', 's_actor_wulfa_hair_01_lod0'),
    ('m_actor_wulfa_hair_02', 'm_actor_wulfa_hairt_02', 's_actor_wulfa_hair_02_lod0'),
    ('m_actor_yvonne_hair_01', 'm_actor_yvonne_hairt_01', 's_actor_yvonne_hair_01_lod0'),
    ('m_actor_zhuangfy_hair_01', 'm_actor_zhuangfy_hairt_01', 's_actor_zhuangfy_hair_01_lod0'),
    ('m_actor_zhuangfy_hair_02', 'm_actor_zhuangfy_hairt_02', 's_actor_zhuangfy_hair_02_lod0'),
)


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise ValueError(f'Cannot load {path}')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


MANIFEST = load_module('pc_manifest_lookup', ROOT / 'tools/pc_manifest_lookup.py')


def parse_lod0_mesh(name: str) -> tuple[str, int, str] | None:
    key = name.lower()
    body = key
    if body.startswith('sk_'):
        body = body[3:]
    elif body.startswith('s_'):
        body = body[2:]
    prefix = body.split('_', 1)[0]
    if prefix not in ('actor', 'monster'):
        return None
    if len(body) <= len(prefix) + 6 or key[-5:-1] != '_lod' or key[-1] not in '0123':
        return None
    part = body[len(prefix) + 1:len(body) - 6]
    if re.fullmatch(r'[a-z0-9_]+', part) is None:
        return None
    return prefix, int(key[-1]), key


def enumerate_index(manifest) -> tuple[dict[tuple[str, str], int], dict[str, int], set[str], dict]:
    rows: dict[tuple[str, str], int] = {}
    prefabs: dict[str, int] = {}
    materials: dict[str, int] = {}
    manifest_subassets = 0
    matching_subassets = 0
    for slot in range(manifest.asset_capacity):
        start, section_size = manifest.sections['assets']
        offset, count = manifest.unpack('<ii', start + 4 + slot * 8)
        record_start = 4 + manifest.asset_capacity * 8
        if (count < 0 or count > manifest.asset_capacity or
                (count and (offset < record_start or (offset - record_start) % 24 or
                            offset + count * 24 > section_size))):
            raise ValueError('Asset slot outside manifest record region')
        for index in range(count):
            actual, reference, bundle_index, asset_size, padding = manifest.unpack(
                '<Q4i', start + offset + index * 24)
            path = manifest.ref_string(reference, True)
            if MANIFEST.path_hash(path) != actual:
                raise ValueError('Stored manifest path hash mismatch')
            if (path.startswith('assets/beyond/dynamicassets/gameplay/actors/postmodels/') and
                    path.endswith('_postmodel.prefab')):
                if path in prefabs and prefabs[path] != bundle_index:
                    raise ValueError(f'Prefab maps to multiple bundles: {path}')
                prefabs[path] = bundle_index
            if path.startswith(ACTOR_ROOT) and path.endswith('.mat'):
                if materials.setdefault(path, bundle_index) != bundle_index:
                    raise ValueError(f'Material maps to multiple bundles: {path}')
            if '##' not in path:
                continue
            manifest_subassets += 1
            parent, name = path.rsplit('##', 1)
            parsed = parse_lod0_mesh(name)
            parent_name = parent.rsplit('/', 1)[-1]
            allowed_parent = f'sk_{parsed[0]}_' if parsed else ''
            if (not parsed or parsed[1] != 0 or parent != parent.lower() or
                    not parent.endswith('.fbx') or not parent_name.startswith(allowed_parent)):
                continue
            key = (parsed[2], parent)
            if key in rows and rows[key] != bundle_index:
                raise ValueError(f'Asset maps to multiple bundles: {path}')
            rows[key] = bundle_index
            matching_subassets += 1

    stats = dict(manifest_subassets=manifest_subassets,
                 matching_subassets=matching_subassets,
                 rows=len(rows),
                 parents=len({parent for mesh, parent in rows}),
                 meshes=len({mesh for mesh, parent in rows}),
                 actor=sum(mesh.startswith('s_actor_') for mesh, parent in rows),
                 monster=sum(mesh.startswith('s_monster_') for mesh, parent in rows))
    return rows, prefabs, set(materials), stats


def prefab_dependencies(manifest, rows: dict, prefabs: dict) -> list[tuple]:
    """Keep direct dependencies on FBXs whose mesh names need disambiguation."""
    mesh_count = collections.Counter(mesh for mesh, _ in rows)
    parents = collections.defaultdict(set)
    for (mesh, parent), bundle_index in rows.items():
        if mesh_count[mesh] > 1:
            parents[bundle_index].add(parent)

    result = set()
    for path, bundle_index in prefabs.items():
        bundle = manifest.bundle(bundle_index)
        reference = bundle['direct_dependencies_reference']
        if reference < 0:
            continue
        count = manifest.i32(manifest.data_at(reference, 4))
        if not 0 <= count <= manifest.bundle_count:
            raise ValueError(f'Invalid direct dependency count: {path}')
        offset = manifest.data_at(reference + 4, count * 4)
        for index in manifest.unpack(f'<{count}i', offset):
            if index not in parents:
                continue
            dependency = manifest.bundle(index)
            for fbx in parents[index]:
                result.add((Path(path).stem, path, fbx,
                            bundle['hash_version'], dependency['hash_version']))
    return sorted(result)


def material_index(paths: set[str], meshes: dict[tuple[str, str], int]) -> tuple[list[tuple], dict]:
    verified = {full: (extra, mesh) for full, extra, mesh in PC_DUAL_SLOT_EVIDENCE}
    rows = {}
    seen = set()
    unpaired = []
    for path in sorted(paths):
        lod_asset = PurePosixPath(path)
        lod_name = lod_asset.stem
        if not lod_name.startswith(LOD_MATERIAL_PREFIX):
            continue
        if lod_name in seen:
            raise ValueError(f'Ambiguous LOD material name: {lod_name}')
        seen.add(lod_name)
        full_name = 'm_actor_' + lod_name[len(LOD_MATERIAL_PREFIX):]
        full_asset = lod_asset.with_name(full_name + '.mat')
        if str(full_asset) not in paths:
            unpaired.append(path)
            continue
        extra_path = mesh = ''
        if full_name in verified:
            extra_name, mesh = verified.pop(full_name)
            extra_path = str(full_asset.with_name(extra_name + '.mat'))
            model_dir = str(full_asset.parent.parent / 'models') + '/'
            matches = sum(name == mesh and fbx.startswith(model_dir) for name, fbx in meshes)
            if extra_path not in paths or matches != 1:
                raise ValueError(f'PC dual-slot witness does not resolve uniquely in iOS: {full_name}, {mesh}')
        rows[lod_name] = (lod_name, str(full_asset), extra_path, mesh)
    if verified:
        raise ValueError(f'PC dual-slot evidence has no iOS material pair: {sorted(verified)}')
    if not rows:
        raise ValueError('Actor LOD0 material index is empty')
    stats = dict(lod_materials=len(seen), material_rows=len(rows),
                 unpaired_lod_materials=unpaired, dual_slot_evidence=len(PC_DUAL_SLOT_EVIDENCE))
    return sorted(rows.values()), stats


def cpp_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=True)


def display_path(path: str) -> str:
    resolved = Path(path).expanduser()
    try:
        return '~/' + str(resolved.relative_to(Path.home()))
    except ValueError:
        return str(resolved)


def render_header(rows: dict[tuple[str, str], int], dep_rows: list[tuple], material_rows: list[tuple],
                  material_stats: dict, manifest, manifest_catalog,
                  manifest_source: dict, manifest_sha256: str) -> str:
    ordered = sorted(rows)
    stats = {
        'rows': len(ordered),
        'parents': len({parent for mesh, parent in ordered}),
        'meshes': len({mesh for mesh, parent in ordered}),
        'actor': sum(mesh.startswith('s_actor_') for mesh, parent in ordered),
        'monster': sum(mesh.startswith('s_monster_') for mesh, parent in ordered),
    }
    fbx_count = collections.Counter(parent for mesh, parent in ordered)
    mesh_count = collections.Counter(mesh for mesh, parent in ordered)
    stats['multi_parent_meshes'] = sum(value > 1 for value in mesh_count.values())
    stats['duplicate_rows'] = len(ordered) - len(mesh_count)
    stats['duplicate_actor_rows'] = sum(
        value - 1 for mesh, value in mesh_count.items()
        if value > 1 and mesh.startswith('s_actor_'))
    stats['duplicate_monster_rows'] = sum(
        value - 1 for mesh, value in mesh_count.items()
        if value > 1 and mesh.startswith('s_monster_'))
    stats['reused_parents'] = sum(value > 1 for value in fbx_count.values())
    stats['max_meshes_per_parent'] = max(fbx_count.values())

    lines = [
        '// Generated from the local Endfield iOS 1.7.2 BundleManifest.',
        f'// Manifest BLC: {display_path(manifest_catalog["blc_path"])}',
        f'// Manifest BLC SHA-256: {manifest_catalog["blc_sha256"]}',
        f'// Manifest entry: {manifest_source["name"]}',
        (f'// Manifest slice: offset {manifest_source["offset"]}, bytes {manifest_source["bytes"]}, '
         f'MD5 {manifest_source["file_md5"]}, SHA-256 {manifest_sha256}'),
        f'// Decoded manifest SHA-256: {manifest.summary()["decoded_sha256"]}',
        (f'// Manifest content version {manifest_catalog["content_version"]}; '
         f'asset capacity {manifest.asset_capacity}; bundle count {manifest.bundle_count}.'),
        ('// Scope: Mesh names s_actor_*/s_monster_* with _lod0 suffix and parent basenames '
         'sk_actor_*/sk_monster_*.'),
        '// No bundle catalog or non-manifest resource is read by the generator.',
        (f'// Coverage: {stats["rows"]} sorted (mesh, fbx) rows, '
         f'{stats["actor"]} actor and {stats["monster"]} monster; '
         f'{stats["meshes"]} mesh names over {stats["parents"]} parent FBX files.'),
        (f'// Duplicates preserved: {stats["reused_parents"]} parent FBX files hold multiple '
         f'meshes (max {stats["max_meshes_per_parent"]}); '
         f'{stats["multi_parent_meshes"]} mesh names occur in multiple parent FBX files; '
         f'{stats["duplicate_rows"]} extra rows retain those variants '
         f'({stats["duplicate_actor_rows"]} actor, {stats["duplicate_monster_rows"]} monster).'),
        '',
        '#pragma once',
        '',
        '#include <cstdint>',
        '#include <string_view>',
        '',
        'namespace UFRActorLOD0 {',
        '',
        'struct IndexEntry {',
        '    std::string_view mesh;',
        '    std::string_view fbx;',
        '};',
        '',
        'inline constexpr IndexEntry LOD0Index[] = {',
    ]
    lines.extend(f'    {{{cpp_string(mesh)}, {cpp_string(parent)}}},'
                 for mesh, parent in ordered)
    lines.extend([
        '};', '', '// Prefab direct dependencies from this manifest, with both bundle versions.',
        'struct PrefabDependency {',
        '    std::string_view objectName, prefab, fbx;',
        '    uint64_t prefabVersion, fbxVersion;',
        '};', '',
        'inline constexpr PrefabDependency LOD0PrefabDependencies[] = {',
    ])
    lines.extend(
        f'    {{{cpp_string(name)}, {cpp_string(prefab)}, {cpp_string(fbx)}, '
        f'{prefab_version}ull, {fbx_version}ull}},'
        for name, prefab, fbx, prefab_version, fbx_version in dep_rows)
    lines.extend([
        '};', '',
        (f'// Actor materials: {material_stats["material_rows"]} exact iOS pairs; '
         f'{material_stats["dual_slot_evidence"]} PC-verified hair passes.'),
        'struct MaterialIndexEntry {',
        '    std::string_view lodMaterialName, fullMaterialPath, extraMaterialPath, extraMesh;',
        '};', '',
        'inline constexpr MaterialIndexEntry LOD0MaterialIndex[] = {',
    ])
    for row in material_rows:
        lines.append('    {' + ', '.join(cpp_string(value) for value in row) + '},')
    lines.extend(['};', '', '} // namespace UFRActorLOD0', ''])
    return '\n'.join(lines)


def build(vfs: Path, output: Path) -> tuple[str, dict]:
    manifest_blc = vfs / MANIFEST_BLC
    manifest_catalog = MANIFEST.read_catalog(manifest_blc, {MANIFEST_ENTRY})
    if len(manifest_catalog['files']) != 1:
        raise ValueError('Manifest BLC entry is missing')
    manifest_source = manifest_catalog['files'][0]
    compressed = MANIFEST.read_source(manifest_source)
    manifest = MANIFEST.Manifest.from_compressed(compressed)
    rows, prefabs, materials, stats = enumerate_index(manifest)
    if not rows:
        raise ValueError('Actor/monster LOD0 index is empty')

    dep_rows = prefab_dependencies(manifest, rows, prefabs)
    material_rows, material_stats = material_index(materials, rows)
    rendered = render_header(
        rows, dep_rows, material_rows, material_stats, manifest, manifest_catalog, manifest_source,
        hashlib.sha256(compressed).hexdigest())
    stats.update(material_stats)
    stats['prefab_dependencies'] = len(dep_rows)
    stats['output'] = output
    return rendered, stats


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vfs-root', type=Path, default=DOCUMENTS_VFS)
    parser.add_argument('--output', type=Path,
                        default=ROOT / 'UFRActorLOD0Index.hpp')
    parser.add_argument('--check', action='store_true',
                        help='compare the generated index without writing it')
    args = parser.parse_args()

    output = args.output.expanduser().resolve()
    tmp_root = Path('/tmp').resolve()
    temporary_output = (output.is_relative_to(tmp_root) and
                        len(output.relative_to(tmp_root).parts) > 0 and
                        output.relative_to(tmp_root).parts[0].startswith('ufr-'))
    if not args.check and output != ROOT / 'UFRActorLOD0Index.hpp' and not temporary_output:
        parser.error('output must be the project index header or a /tmp/ufr-* path')
    rendered, stats = build(args.vfs_root.expanduser(), output)
    if args.check:
        if not output.is_file() or output.read_text() != rendered:
            print('actor LOD0 index differs from the checked-in header', file=sys.stderr)
            return 1
        print(json.dumps(stats, default=str, sort_keys=True, ensure_ascii=False))
        return 0

    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(
                'w', prefix='ufr-actor-lod0-index.', suffix='.hpp',
                dir='/tmp', delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(rendered)
        temporary.chmod(0o644)
        os.replace(temporary, output)
    finally:
        if temporary is not None and temporary.exists():
            temporary.unlink()
    print(json.dumps(stats, default=str, sort_keys=True, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
