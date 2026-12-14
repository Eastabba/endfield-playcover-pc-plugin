#!/usr/bin/env python3
"""Build exact-match PC DualSense content replacements from verified PC/iOS banks.

Reads six explicitly named, encrypted VFS packages; never writes game files.
The runtime table matches bank ID, HIRC type, object ID, and every original iOS
payload byte. PC authored metadata is retained. For the 19 streamed WEMs, Sound
source transport becomes Data0 with the full original PC WEM size; these runtime
payloads are separately identified from the original PC HIRC payloads.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
import os
from pathlib import Path
import struct
import sys

try:
    import numpy as np
except ImportError:
    np = None

ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = ROOT / 'validation/20261018-dualsense-pcm/pc-content'
PLUGIN = 0x01990002
VORBIS_PLUGIN = 0x00040001
MEDIA_INDEX = EVIDENCE / 'media/dualsense-media-index.json'
PACKAGE_PATHS = {
    'pc': {
        'initial': ('pc', '07A1BB91/B62A653FA80ABB77F998BDB13476CF59.chk'),
        'audit': ('pc', '24ED34CF/8CFC180D743570123D9C75F8BA6AEE61.chk'),
        'main': ('pc', '24ED34CF/671437AC8A1144F7C9AB67AB073CBCF1.chk'),
    },
    'ios': {
        'initial': ('ios', '07A1BB91/1ECB8B66C1CFFAFC0592888242CA7564.chk'),
        'audit': ('ios', '24ED34CF/B4A74560B8A6FF5162B399CAADEA0CFD.chk'),
        'main': ('documents', '24ED34CF/0FF651625DAAE648CC4F8FD2E339F174.chk'),
    },
}

def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]

def sha256(data):
    return hashlib.sha256(data).hexdigest()

def vfs_key(seed):
    value = (((seed & 255) ^ 0x9c5a0b29) * 81861667) & 0xffffffff
    for shift in (8, 16, 24):
        value = ((value ^ ((seed >> shift) & 255)) * 81861667) & 0xffffffff
    return value

def decrypt_vfs(data, start, length, seed, data_offset=0):
    """Decrypt an owned bytearray; callers only provide in-memory copies."""
    key_index = (seed + (data_offset >> 2)) & 0xffffffff
    pos, remaining = start, length
    alignment = data_offset & 3
    if alignment:
        key = vfs_key(key_index)
        count = min(4 - alignment, remaining)
        for i in range(count):
            data[pos+i] ^= (key >> ((alignment+i) * 8)) & 255
        pos += count
        remaining -= count
        key_index = (key_index + 1) & 0xffffffff
    count = remaining // 4
    if count and np is not None:
        seeds = np.arange(count, dtype=np.uint32) + np.uint32(key_index)
        keys = ((seeds & 255) ^ np.uint32(0x9c5a0b29)) * np.uint32(81861667)
        for shift in (8, 16, 24):
            keys = (keys ^ ((seeds >> shift) & 255)) * np.uint32(81861667)
        np.frombuffer(data, dtype='<u4', count=count, offset=pos)[:] ^= keys
    else:
        for i in range(count):
            offset = pos + i * 4
            struct.pack_into('<I', data, offset, u32(data, offset) ^ vfs_key((key_index+i) & 0xffffffff))
    pos += count * 4
    key_index = (key_index + count) & 0xffffffff
    if remaining & 3:
        key = vfs_key(key_index)
        for i in range(remaining & 3):
            data[pos+i] ^= (key >> (i*8)) & 255

def package_banks(raw):
    data = bytearray(raw)
    if data[:4] == b':)xD':
        header_size = u32(data, 4)
        if not 16 <= header_size <= len(data):
            raise ValueError('Invalid AKPK header size')
        decrypt_vfs(data, 12, header_size - 4, header_size)
        data[:4] = b'AKPK'
        data[8:12] = struct.pack('<I', 1)
    if data[:4] != b'AKPK':
        raise ValueError('Invalid AKPK magic')
    header_size, language_size = u32(data, 4), u32(data, 12)
    banks_size, sounds_size = u32(data, 16), u32(data, 20)
    has_externals = language_size + banks_size + sounds_size + 16 < header_size
    pos = (28 if has_externals else 24) + language_size
    if banks_size < 4 or pos + banks_size > len(data):
        raise ValueError('Invalid AKPK bank table')
    count = u32(data, pos)
    if not count:
        return {}
    entry_size = (banks_size - 4) // count
    if entry_size not in (20, 24) or (banks_size - 4) % count:
        raise ValueError('Unsupported AKPK bank-entry size')
    pos += 4
    result = {}
    for _ in range(count):
        bank_id, alignment = u32(data, pos), u32(data, pos+4)
        if entry_size == 24:
            size, offset = struct.unpack_from('<QI', data, pos+8)
        else:
            size, offset = struct.unpack_from('<II', data, pos+8)
        pos += entry_size
        offset *= alignment or 1
        if size <= 0 or offset + size > len(data):
            raise ValueError('AKPK bank payload outside package')
        bank = bytearray(data[offset:offset+size])
        decrypt_vfs(bank, 0, size, bank_id)
        if bank[:4] != b'BKHD':
            raise ValueError(f'Bank {bank_id:08x} did not decrypt to BKHD')
        if bank_id in result and result[bank_id]['data'] != bank:
            raise ValueError(f'Two different bank entries share ID {bank_id:08x}')
        result[bank_id] = {'data': bytes(bank), 'package_offset': offset}
    return result

def bank_objects(bank):
    pos, objects = 0, {}
    if bank[:4] != b'BKHD' or u32(bank, 8) != 150:
        raise ValueError('Only bank version 150 is supported')
    while pos < len(bank):
        if pos + 8 > len(bank):
            raise ValueError('Truncated bank section header')
        tag, size = bank[pos:pos+4], u32(bank, pos+4)
        begin, end = pos+8, pos+8+size
        if end > len(bank):
            raise ValueError('Truncated bank section')
        pos = end
        if tag != b'HIRC':
            continue
        record = begin + 4
        for _ in range(u32(bank, begin)):
            if record + 9 > end:
                raise ValueError('Truncated HIRC record')
            object_type, length, object_id = struct.unpack_from('<BII', bank, record)
            stop = record + 5 + length
            if length < 4 or stop > end:
                raise ValueError('Invalid HIRC object size')
            key = object_type, object_id
            if key in objects:
                raise ValueError(f'Duplicate HIRC object {key}')
            objects[key] = {'payload': bank[record+9:stop], 'record_offset': record}
            record = stop
        if record != end:
            raise ValueError('Unexpected HIRC trailing bytes')
    return objects

def build_replacements(pc_banks, ios_banks):
    result = []
    for bank_id in sorted(pc_banks.keys() & ios_banks.keys()):
        pc, ios = bank_objects(pc_banks[bank_id]), bank_objects(ios_banks[bank_id])
        for object_type, object_id in sorted(pc.keys() & ios.keys()):
            if object_type not in (2, 17):
                continue
            p, i = pc[object_type, object_id], ios[object_type, object_id]
            pbytes, ibytes = p['payload'], i['payload']
            if len(pbytes) < 4 or len(ibytes) < 4 or u32(pbytes, 0) != PLUGIN or u32(ibytes, 0) != PLUGIN:
                continue
            if pbytes == ibytes:
                continue
            result.append({'bank_id': bank_id, 'type': object_type, 'object_id': object_id,
                           'ios_payload': ibytes, 'pc_payload': pbytes,
                           'ios_record_offset': i['record_offset'], 'pc_record_offset': p['record_offset']})
    return result

def runtime_sound_payload(pc_payload, full_media_size):
    """Convert only v150 stream transport/size; preserve every other PC byte."""
    if len(pc_payload) < 14 or u32(pc_payload, 0) != VORBIS_PLUGIN:
        raise ValueError('Only complete v150 Vorbis source headers may be memory resident')
    if pc_payload[4] not in (1, 2):
        raise ValueError('Only PrefetchStreaming1/Streaming2 sources require transport conversion')
    if full_media_size <= 0 or full_media_size > 0xffffffff:
        raise ValueError('Full PC media size must fit the v150 source header')
    result = bytearray(pc_payload)
    result[4] = 0
    struct.pack_into('<I', result, 9, full_media_size)
    return bytes(result)

def build_file_sound_replacements(index, packages):
    """Select only sounds independently traced to Motion/Speaker top buses."""
    records = {}
    for platform in ('pc', 'ios'):
        records[platform] = {}
        sounds = index['platforms'][platform]['motion_sounds'] + index['platforms'][platform]['speaker_sounds']
        for sound in sounds:
            if sound['plugin_id'] != f'{VORBIS_PLUGIN:08x}':
                continue
            key = int(sound['bank_id'], 16), int(sound['id'], 16)
            if key in records[platform] and records[platform][key] != sound:
                raise ValueError(f'Ambiguous routed Sound {platform}/{key}')
            records[platform][key] = sound
    if records['pc'].keys() != records['ios'].keys():
        raise ValueError('PC/iOS routed Vorbis Sound identities differ')
    parsed, result = {}, []
    differing, streamed = 0, 0
    for (bank_id, object_id), pc_sound in sorted(records['pc'].items()):
        ios_sound = records['ios'][bank_id, object_id]
        if pc_sound['media_id'] != ios_sound['media_id'] or pc_sound['target'] != ios_sound['target']:
            raise ValueError('PC/iOS routed Sound media/target identities differ')
        group = pc_sound['package'].split('/')[-2].lower()
        if ios_sound['package'].split('/')[-2].lower() != group:
            raise ValueError('PC/iOS Sound package groups differ')
        payloads, offsets = {}, {}
        for platform, sound in (('pc', pc_sound), ('ios', ios_sound)):
            cache_key = platform, group, bank_id
            if cache_key not in parsed:
                parsed[cache_key] = bank_objects(packages[platform][group][bank_id]['data'])
            obj = parsed[cache_key][2, object_id]
            payloads[platform], offsets[platform] = obj['payload'], obj['record_offset']
            if sha256(obj['payload']) != sound['payload_sha256'] or obj['record_offset'] != sound['record_offset']:
                raise ValueError(f'Routed Sound index is stale: {platform}/{bank_id:08x}/{object_id:08x}')
            data = obj['payload']
            if u32(data, 0) != VORBIS_PLUGIN or data[4] != sound['stream_type'] or u32(data, 5) != int(sound['media_id'], 16) or u32(data, 9) != sound['in_memory_size']:
                raise ValueError('Sound source header disagrees with independently routed media index')
        pc, ios = payloads['pc'], payloads['ios']
        original_differs = pc != ios
        stream_type = pc_sound['stream_type']
        if stream_type != ios_sound['stream_type']:
            raise ValueError('PC/iOS source stream type differs')
        if not original_differs and not stream_type:
            continue
        media_id = pc_sound['media_id']
        full_media_size = index['platforms']['pc']['media'][media_id]['bytes']
        runtime = runtime_sound_payload(pc, full_media_size) if stream_type else pc
        conversion = None
        if stream_type:
            streamed += 1
            conversion = {
                'reason': 'Register the complete original PC WEM through SetMedia before loading this bank; use memory resident source transport.',
                'bank_version': 150, 'original_stream_type': stream_type, 'runtime_stream_type': 0,
                'original_in_memory_size': u32(pc, 9), 'runtime_in_memory_size': full_media_size,
                'changed_fields': [{'offset': 4, 'bytes': 1, 'field': 'streamType'},
                                   {'offset': 9, 'bytes': 4, 'field': 'uInMemoryMediaSize'}],
                'other_pc_payload_bytes_preserved': True,
                'encoded_pc_media_preserved': True,
            }
        differing += original_differs
        result.append({'bank_id': bank_id, 'type': 2, 'object_id': object_id,
                       'ios_payload': ios, 'pc_original_payload': pc, 'pc_payload': runtime,
                       'ios_record_offset': offsets['ios'], 'pc_record_offset': offsets['pc'],
                       'groups': [group], 'replacement_kind': 'routed_vorbis_sound',
                       'target': pc_sound['target'], 'media_id': media_id,
                       'original_pc_differs_from_ios': original_differs,
                       'transport_conversion': conversion})
    if differing != 3308 or streamed != 22:
        raise ValueError(f'Routed Sound scope changed: {differing} original differences/{streamed} streaming references')
    return result

def bank_sections(bank):
    pos, result = 0, []
    while pos < len(bank):
        if pos + 8 > len(bank):
            raise ValueError('Truncated bank section header')
        tag, size = bank[pos:pos+4], u32(bank, pos+4)
        if pos + 8 + size > len(bank):
            raise ValueError('Truncated bank section')
        result.append(tag.decode('ascii'))
        pos += 8 + size
    return result

def runtime_pc_bank(original, entries):
    """Expected fixture: original PC bank plus explicitly documented transport edits."""
    result = bytearray(original)
    objects = bank_objects(original)
    for entry in entries:
        if not entry.get('transport_conversion'):
            continue
        obj = objects[entry['type'], entry['object_id']]
        if obj['payload'] != entry['pc_original_payload'] or len(obj['payload']) != len(entry['pc_payload']):
            raise ValueError('Cannot apply a fixed-size runtime transport conversion to this PC bank')
        pos = obj['record_offset'] + 9
        result[pos:pos+len(entry['pc_payload'])] = entry['pc_payload']
    return bytes(result)

def find_replacement(entries, bank_id, object_type, object_id, payload):
    matches = [e for e in entries if (e['bank_id'], e['type'], e['object_id'], e['ios_payload']) ==
               (bank_id, object_type, object_id, payload)]
    if not matches or any(e['pc_payload'] != matches[0]['pc_payload'] for e in matches[1:]):
        return None
    return matches[0]

def source_parameters(payload):
    size = u32(payload, 4)
    params = payload[8:8+size]
    if size < 34:
        raise ValueError('Motion Source parameters shorter than common header')
    channels, mode = params[32], params[33]
    if size != 34 + channels * 2:
        raise ValueError('Motion Source channel-map size does not match parameters')
    return {'size': size, 'values': list(struct.unpack_from('<8f', params)), 'channels': channels, 'mode': mode,
            'map': list(struct.unpack_from('<' + 'H' * channels, params, 34)),
            'parameter_hex': params.hex(), 'rtpc_tail_sha256': sha256(payload[8+size:])}

def sound_properties(payload):
    pos = 18 + u32(payload, 14) if (u32(payload, 0) & 15) == 2 else 14
    effects = payload[pos+1]
    pos += 2 + (1 + effects * 6 if effects else 0)
    metadata = payload[pos+1]
    pos += 2 + metadata * 6
    bus, parent = u32(payload, pos), u32(payload, pos+4)
    pos += 9
    start, count = pos, payload[pos]
    ids = payload[pos+1:pos+1+count]
    pos += count + 1
    props = {f'{id:02x}': struct.unpack_from('<f', payload, pos+n*4)[0] for n, id in enumerate(ids)}
    pos += 4 * count
    return {'bus': f'{bus:08x}', 'parent': f'{parent:08x}', 'props': props,
            'property_offset': start, 'without_properties': payload[:start] + payload[pos:]}

def render_header(entries):
    lines = ['#pragma once', '', '// Generated by tools/build_pc_dualsense_content.py. Do not edit.',
             '// Exact bank/type/object/original-payload matching; all other input is rejected.',
             '// pcPayload is the runtime destination: original PC content, with 22 streamed Sound sources converted to Data0.',
             '#include <cstddef>', '#include <cstdint>', '#include <cstring>', '', 'namespace ufrpccontent {',
             'struct Replacement {', '    uint32_t bankId, objectId;', '    uint8_t type;',
             '    const uint8_t* iosPayload;', '    size_t iosSize;', '    const uint8_t* pcPayload;', '    size_t pcSize;', '};', '']
    arrays = {}
    for entry in entries:
        for key in ('ios_payload', 'pc_payload'):
            data = entry[key]
            if data not in arrays:
                name = f'kPayload{len(arrays)}'
                arrays[data] = name
                lines.append(f'inline constexpr uint8_t {name}[] = {{')
                for offset in range(0, len(data), 20):
                    lines.append('    ' + ','.join(f'0x{value:02x}' for value in data[offset:offset+20]) + ',')
                lines.extend(['};', ''])
    lines.append('inline constexpr Replacement kReplacements[] = {')
    for entry in entries:
        ios, pc = arrays[entry['ios_payload']], arrays[entry['pc_payload']]
        lines.append(f'    {{0x{entry["bank_id"]:08x}u,0x{entry["object_id"]:08x}u,{entry["type"]},'
                     f'{ios},sizeof({ios}),{pc},sizeof({pc})}},')
    lines.extend(['};', 'inline constexpr size_t kReplacementCount = sizeof(kReplacements) / sizeof(kReplacements[0]);', '',
                  'inline const Replacement* find(uint32_t bankId, uint8_t type, uint32_t objectId,',
                  '                               const uint8_t* payload, size_t size) {',
                  '    if (!payload) return nullptr;', '    const Replacement* match = nullptr;',
                  '    size_t first = 0, last = kReplacementCount;',
                  '    while (first < last) {',
                  '        const size_t mid = first + (last - first) / 2;',
                  '        if (kReplacements[mid].bankId < bankId) first = mid + 1; else last = mid;',
                  '    }',
                  '    for (size_t index = first; index < kReplacementCount && kReplacements[index].bankId == bankId; ++index) {',
                  '        const auto& candidate = kReplacements[index];',
                  '        if (candidate.bankId != bankId || candidate.type != type || candidate.objectId != objectId ||',
                  '            candidate.iosSize != size || std::memcmp(candidate.iosPayload, payload, size)) continue;',
                  '        if (match && (match->pcSize != candidate.pcSize ||',
                  '                      std::memcmp(match->pcPayload, candidate.pcPayload, candidate.pcSize))) return nullptr;',
                  '        match = &candidate;', '    }', '    return match;', '}', '} // namespace ufrpccontent', ''])
    return '\n'.join(lines)

def export_entry(entry):
    value = {key: val for key, val in entry.items() if key not in ('ios_payload', 'pc_payload', 'pc_original_payload')}
    for platform in ('ios', 'pc'):
        payload = entry[platform+'_payload']
        value[platform+'_payload_hex'] = payload.hex()
        value[platform+'_sha256'] = sha256(payload)
        value[platform+'_size'] = len(payload)
    original = entry.get('pc_original_payload', entry['pc_payload'])
    value['pc_original_payload_hex'] = original.hex()
    value['pc_original_sha256'] = sha256(original)
    value['pc_original_size'] = len(original)
    value['runtime_payload_hex'] = entry['pc_payload'].hex()
    value['runtime_sha256'] = sha256(entry['pc_payload'])
    value['runtime_size'] = len(entry['pc_payload'])
    value['runtime_equals_pc_original'] = original == entry['pc_payload']
    if entry['type'] == 17:
        value['ios_parameters'] = source_parameters(entry['ios_payload'])
        value['pc_parameters'] = source_parameters(entry['pc_payload'])
    else:
        a, b = sound_properties(entry['ios_payload']), sound_properties(entry['pc_payload'])
        value['equal_except_initial_properties'] = a.pop('without_properties') == b.pop('without_properties')
        value['ios_node'], value['pc_node'] = a, b
    return value

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pc-root', type=Path, default=Path(os.environ.get(
        'ENDFIELD_PC_DIR', Path.home() / 'Games/Arknights Endfield')))
    parser.add_argument('--ios-app', type=Path, default=Path.home() /
                        'Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app')
    parser.add_argument('--ios-documents', type=Path, default=Path.home() /
                        'Library/Containers/com.gryphline.endfield.ios/Data/Documents')
    parser.add_argument('--check', action='store_true', help='Verify committed header/report reproduce exactly; do not write')
    args = parser.parse_args()
    roots = {'pc': args.pc_root / 'Endfield_Data/StreamingAssets/VFS', 'ios': args.ios_app / 'Data/Raw/VFS',
             'documents': args.ios_documents / 'VFS'}
    media_index_raw = MEDIA_INDEX.read_bytes()
    media_index = json.loads(media_index_raw)
    packages, inputs, variants, target_records = {}, [], defaultdict(lambda: defaultdict(set)), {}
    target_bank_locations = {'pc': set(), 'ios': set()}
    for platform, groups in PACKAGE_PATHS.items():
        packages[platform], target_records[platform] = {}, Counter()
        for group, (location, relative) in groups.items():
            path = roots[location] / relative
            raw = path.read_bytes()
            contents = package_banks(raw)
            packages[platform][group] = contents
            inputs.append({'platform': platform, 'group': group, 'path': str(path), 'bytes': len(raw),
                           'sha256': sha256(raw), 'banks': len(contents)})
            for bank_id, item in contents.items():
                for (object_type, object_id), obj in bank_objects(item['data']).items():
                    data = obj['payload']
                    if object_type in (2, 17) and len(data) >= 4 and u32(data, 0) == PLUGIN:
                        target_bank_locations[platform].add((group, bank_id))
                        key = platform, object_type, object_id
                        variants[key][sha256(data)].add(f'{group}/{bank_id:08x}')
                        target_records[platform][object_type] += 1
    for platform in ('pc', 'ios'):
        sounds = media_index['platforms'][platform]['motion_sounds'] + media_index['platforms'][platform]['speaker_sounds']
        for sound in sounds:
            group = sound['package'].split('/')[-2].lower()
            target_bank_locations[platform].add((group, int(sound['bank_id'], 16)))
    target_section_records, target_embedded = [], []
    for platform in ('pc', 'ios'):
        for group, bank_id in sorted(target_bank_locations[platform]):
            data = packages[platform][group][bank_id]['data']
            sections = bank_sections(data)
            record = {'platform': platform, 'group': group, 'bank_id': f'{bank_id:08x}',
                      'bytes': len(data), 'sha256': sha256(data), 'sections': sections}
            target_section_records.append(record)
            if any(tag in sections for tag in ('DIDX', 'DATA')):
                target_embedded.append(record)
    if target_embedded:
        raise ValueError(f'Routed target banks contain embedded media sections: {target_embedded}')
    replacements, identities = [], defaultdict(list)
    for group in PACKAGE_PATHS['pc']:
        pc = {i: b['data'] for i, b in packages['pc'][group].items()}
        ios = {i: b['data'] for i, b in packages['ios'][group].items()}
        for entry in build_replacements(pc, ios):
            entry['groups'] = [group]
            entry['replacement_kind'] = 'pc_motion_metadata'
            entry['transport_conversion'] = None
            identities[entry['bank_id'], entry['type'], entry['object_id'], entry['ios_payload']].append(entry)
    metadata_count = len(identities)
    if metadata_count != 125:
        raise ValueError(f'Original PC metadata replacement scope changed: {metadata_count}')
    file_entries = build_file_sound_replacements(media_index, packages)
    for entry in file_entries:
        identities[entry['bank_id'], entry['type'], entry['object_id'], entry['ios_payload']].append(entry)
    ambiguous = []
    for key, values in identities.items():
        if len({entry['pc_payload'] for entry in values}) != 1:
            ambiguous.append({'bank_id': key[0], 'type': key[1], 'object_id': key[2], 'ios_sha256': sha256(key[3]),
                              'pc_sha256': sorted({sha256(entry['pc_payload']) for entry in values})})
            continue
        entry = values[0]
        entry['groups'] = sorted({group for item in values for group in item['groups']})
        replacements.append(entry)
    replacements.sort(key=lambda entry: (entry['bank_id'], entry['type'], entry['object_id'], entry['ios_payload']))
    fixture_outputs, fixture_manifest, fixture_entries = {}, [], defaultdict(list)
    for entry in replacements:
        for group in entry['groups']:
            fixture_entries[group, entry['bank_id']].append(entry)
    embedded_sections = []
    for (group, bank_id), entries in sorted(fixture_entries.items()):
        originals = {p: packages[p][group][bank_id]['data'] for p in ('ios', 'pc')}
        runtime = runtime_pc_bank(originals['pc'], entries)
        record = {'group': group, 'bank_id': f'{bank_id:08x}', 'files': {}}
        for platform, data in dict(originals, runtime=runtime).items():
            path = EVIDENCE / 'banks' / platform / group / f'{bank_id:08x}.bnk'
            fixture_outputs[path] = data
            sections = bank_sections(data)
            record['files'][platform] = {'path': str(path.relative_to(EVIDENCE)), 'bytes': len(data),
                                         'sha256': sha256(data), 'sections': sections}
            if platform != 'runtime' and any(tag in sections for tag in ('DIDX', 'DATA')):
                embedded_sections.append({'platform': platform, 'group': group, 'bank_id': f'{bank_id:08x}',
                                          'sections': sections})
        record['stream_transport_conversions'] = sum(bool(e.get('transport_conversion')) for e in entries)
        fixture_manifest.append(record)
    if embedded_sections:
        raise ValueError(f'Target banks contain embedded media sections; review transport before generating: {embedded_sections}')
    export = [export_entry(entry) for entry in replacements]
    parameter_maps = defaultdict(lambda: defaultdict(set))
    for item in export:
        if item['type'] == 17:
            parameter_maps[item['ios_parameters']['parameter_hex']][tuple(item['pc_parameters']['map'])].add(item['object_id'])
    report = {'schema': 2, 'bank_version': 150, 'inputs': inputs,
              'routed_media_index': {'path': str(MEDIA_INDEX.relative_to(ROOT)), 'sha256': sha256(media_index_raw)},
              'payload_semantics': {'ios_payload_hex': 'Complete original iOS HIRC payload; exact match identity.',
                                    'pc_original_payload_hex': 'Complete original PC HIRC payload, before any transport adaptation.',
                                    'runtime_payload_hex': 'Complete runtime destination; streamType becomes Data0 and full PC WEM size is used for 22 Sound records.',
                                    'pc_payload_hex': 'Alias of runtime_payload_hex, matching the generated C++ pcPayload destination.'},
              'entries': export, 'ambiguous_excluded': ambiguous,
              'summary': {'replacement_records': len(export),
                          'original_pc_metadata_records': metadata_count,
                          'routed_vorbis_sound_records': len(file_entries),
                          'stream_transport_conversion_records': sum(bool(e.get('transport_conversion')) for e in replacements),
                          'stream_transport_media_ids': len({e['media_id'] for e in replacements if e.get('transport_conversion')}),
                          'affected_banks': len({e['bank_id'] for e in replacements}),
                          'bank_fixture_pairs': len(fixture_manifest),
                          'original_banks_checked_for_embedded_media': len(fixture_manifest) * 2,
                          'target_banks_with_DIDX_or_DATA': len(embedded_sections),
                          'all_routed_or_motion_plugin_bank_ids': len({b for p in target_bank_locations.values() for g, b in p}),
                          'all_routed_or_motion_plugin_bank_records_checked': len(target_section_records),
                          'all_routed_or_motion_plugin_banks_with_DIDX_or_DATA': len(target_embedded),
                          'unique_sound_ids': len({e['object_id'] for e in export if e['type'] == 2}),
                          'unique_source_config_ids': len({e['object_id'] for e in export if e['type'] == 17}),
                          'records_by_type': dict(sorted(Counter(e['type'] for e in export).items())),
                          'target_records_per_platform': {p: dict(sorted(c.items())) for p, c in target_records.items()},
                          'target_unique_ids_per_platform': {
                              p: {t: sum(key[0] == p and key[1] == t for key in variants) for t in (2, 17)}
                              for p in ('pc', 'ios')},
                          'different_cross_bank_target_versions': sum(len(data) > 1 for data in variants.values())},
              'all_cross_bank_target_payload_variants': [
                  {'platform': p, 'type': t, 'object_id': object_id,
                   'variants': [{'sha256': digest, 'banks': sorted(banks)} for digest, banks in sorted(data.items())]}
                  for (p, t, object_id), data in sorted(variants.items())],
              'ios_parameter_to_pc_mapping': [
                  {'ios_parameter_hex': ios, 'pc_mappings': [{'map': list(mapping), 'object_ids': sorted(ids)}
                                                           for mapping, ids in sorted(mappings.items())]}
                  for ios, mappings in sorted(parameter_maps.items())]}
    header = render_header(replacements)
    report['header_sha256'] = sha256(header.encode())
    outputs = {ROOT / 'UFRDualSensePCContent.hpp': header,
               EVIDENCE / 'replacements.json': json.dumps(report, ensure_ascii=False, indent=2) + '\n'}
    fixture_report = {'schema': 1,
                      'semantics': {'ios': 'Original iOS bank', 'pc': 'Original PC bank',
                                    'runtime': 'Original PC bank with only the documented 22 stream source transport conversions'},
                      'summary': {'banks': len(fixture_manifest), 'original_banks_checked': len(fixture_manifest) * 2,
                                  'banks_with_DIDX_or_DATA': len(embedded_sections)},
                      'banks': fixture_manifest}
    outputs[EVIDENCE / 'bank-fixtures.json'] = json.dumps(fixture_report, ensure_ascii=False, indent=2) + '\n'
    outputs[EVIDENCE / 'target-bank-sections.json'] = json.dumps({
        'schema': 1,
        'scope': 'Every bank with a routed Motion/Speaker Sound or a Motion plugin Sound/Source configuration, including unchanged records.',
        'summary': {'bank_ids': len({r['bank_id'] for r in target_section_records}),
                    'platform_bank_records': len(target_section_records), 'with_DIDX_or_DATA': len(target_embedded)},
        'banks': target_section_records}, ensure_ascii=False, indent=2) + '\n'
    tsv = ['bank_id\ttype\tobject_id\tgroups\tkind\tios_size\tpc_original_size\truntime_size\tios_sha256\tpc_original_sha256\truntime_sha256\ttransport_conversion']
    for item in export:
        tsv.append(f'{item["bank_id"]:08x}\t{item["type"]}\t{item["object_id"]:08x}\t{",".join(item["groups"])}\t'
                   f'{item["replacement_kind"]}\t{item["ios_size"]}\t{item["pc_original_size"]}\t{item["runtime_size"]}\t'
                   f'{item["ios_sha256"]}\t{item["pc_original_sha256"]}\t{item["runtime_sha256"]}\t{bool(item["transport_conversion"])}')
    outputs[EVIDENCE / 'replacements.tsv'] = '\n'.join(tsv) + '\n'
    outputs = {path: text.encode() for path, text in outputs.items()}
    outputs.update(fixture_outputs)
    for path, data in outputs.items():
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                raise SystemExit(f'Generated output differs: {path}')
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    print(json.dumps(report['summary'], ensure_ascii=False, sort_keys=True))
    print(f'Ambiguous replacements excluded: {len(ambiguous)}')
    print('Verified deterministic outputs' if args.check else f'Generated {ROOT / "UFRDualSensePCContent.hpp"}')
    if ambiguous:
        raise SystemExit('Ambiguous original payloads require an additional version identity; no unsafe entries emitted')

if __name__ == '__main__':
    main()
