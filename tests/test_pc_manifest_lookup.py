"""Independent known hash vectors, collision slots, bad references and I/O gates."""
import importlib.util
import io
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('pc_manifest_lookup', ROOT / 'tools/pc_manifest_lookup.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
import brotli

BODY = m.TARGETS[0]
HAIR = m.TARGETS[5]
BODY_HASH = 0x6EA94CF04FD5581
HAIR_HASH = 0x571416AE7BFA46F


def fixture():
    """Two different keys collide in slot1; records deliberately in reverse order."""
    shared = bytearray()

    def string(text, compress=False):
        offset = len(shared)
        raw = text.encode('utf-16le')
        if compress:
            raw = brotli.compress(raw)
        shared.extend(struct.pack('<i', len(raw)) + raw)
        return offset

    body_ref, hair_ref = string(BODY, True), string(HAIR, True)
    bn = [string('main/body.ab'), string('main/hair.ab')]
    assets = struct.pack('<I4i', 2, 0, 0, 20, 2)
    assets += struct.pack('<Q4i', HAIR_HASH, hair_ref, 1, 200, 0)
    assets += struct.pack('<Q4i', BODY_HASH, body_ref, 0, 100, 0)
    bundles = struct.pack('<I', 2) + bytes(112)
    array = struct.pack('<I', 2)
    for i in range(2):
        array += struct.pack('<6i2Q2i', i, bn[i], 0, 0, 0, 0, 11, 22, 0, 0)

    def header_string(text):
        return struct.pack('<i', len(text)) + text.encode('utf-16le')

    data = struct.pack('<I', 0xFF11FF11) + header_string('v')
    data += struct.pack('<I', 0xF1F2F3F4) + header_string('h') + header_string('')
    for section in (assets, bundles, array, shared):
        data += struct.pack('<i', len(section)) + section
    return data + b'????'


class ManifestTests(unittest.TestCase):
    def test_hash_known_cross_bundle_vectors(self):
        vectors = {
            BODY: BODY_HASH,
            HAIR: HAIR_HASH,
            m.TARGETS[1]: 0x599B5BA5782067C,
            m.TARGETS[2]: 0x3F9AC57A958655,
            m.CONTROLS[0]: 0xCD9E1BE5332A7ED,
            m.CONTROLS[1]: 0x27EE8F3DAF6A305,
        }
        for path, expected in vectors.items():
            with self.subTest(path=path):
                self.assertEqual(m.path_hash(path), expected)
                self.assertEqual(m.path_hash(path.upper()), expected)

    def test_hash_wrapper_and_signed_utf16_semantics(self):
        self.assertEqual(m.path_hash(None), 0)
        self.assertEqual(m.path_hash(''), 0)
        self.assertEqual(m.path_hash('\0ignored'), 0x7AA162A16FE)
        self.assertEqual(m.path_hash('a\0ignored'), m.path_hash('a'))
        # One signed UTF16 unit -1, from SXTH in the actual native routine.
        expected = (((5381 * 33) ^ -1) + 5381 * 0x5D588B65) & ((1 << 60) - 1)
        self.assertEqual(m.path_hash('\uffff'), expected)

    def test_lookup_walks_collision_bucket_and_compares_full_head(self):
        obj = m.Manifest(fixture())
        body = obj.lookup(BODY.upper())
        self.assertEqual(body['path'], BODY)
        self.assertEqual(body['slot_bucket_count'], 2)
        self.assertEqual(body['bundle']['name'], 'main/body.ab')
        self.assertEqual(obj.lookup(HAIR)['bundle']['index'], 1)
        self.assertIsNone(obj.lookup('assets/missing.tga'))
        self.assertEqual(obj.trailer, '3f3f3f3f')

    def test_rejects_out_of_section_slots_and_negative_counts(self):
        original = fixture()
        obj = m.Manifest(original)
        slot = obj.sections['assets'][0] + 12
        for off, count in [(0, 2), (20, -1), (20, 3), (21, 1), (len(original), 1)]:
            bad = bytearray(original)
            struct.pack_into('<ii', bad, slot, off, count)
            with self.subTest(off=off, count=count), self.assertRaises(ValueError):
                m.Manifest(bytes(bad)).lookup(BODY)

    def test_rejects_wrong_stored_path_even_when_head_matches(self):
        bad = bytearray(fixture())
        obj = m.Manifest(bad)
        first = obj.sections['assets'][0] + 20
        # Replace hair's head with body's head; decoded text must still be checked.
        struct.pack_into('<Q', bad, first, BODY_HASH)
        with self.assertRaisesRegex(ValueError, 'Stored path hash mismatch'):
            m.Manifest(bytes(bad)).lookup(BODY)

    def test_reference_and_bundle_index_cannot_escape_tables(self):
        original = fixture()
        obj = m.Manifest(original)
        record = obj.lookup(BODY)['record_offset']
        for field, value in [(8, -1), (8, obj.sections['data'][1]), (12, -1), (12, 2)]:
            bad = bytearray(original)
            struct.pack_into('<i', bad, record + field, value)
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                m.Manifest(bytes(bad)).lookup(BODY)

    def test_truncated_and_unknown_headers_and_trailing_data(self):
        original = fixture()
        for data in [b'', bytes(128), original[:20], original[:-1], original + b'x']:
            with self.subTest(size=len(data)), self.assertRaises(ValueError):
                m.Manifest(data)

    def test_brotli_bounds_and_complete_stream(self):
        raw = fixture()
        self.assertEqual(m.Manifest.from_compressed(brotli.compress(raw)).lookup(BODY)['path'], BODY)
        for data in [b'bad', brotli.compress(raw)[:-2]]:
            with self.assertRaises(ValueError):
                m.Manifest.from_compressed(data)
        with self.assertRaisesRegex(ValueError, 'bound'):
            m.decompress(brotli.compress(b'abcdef'), 3)

    def test_selected_slice_is_read_only_bounded_and_md5_checked(self):
        source = dict(source_path='/unused/sample.chk', offset=2, bytes=3,
                      outer_chacha_encrypted=False, file_md5='900150983cd24fb0d6963f7d28e17f72')
        with patch.object(Path, 'open', return_value=io.BytesIO(b'xxabczz')) as op:
            self.assertEqual(m.read_source(source), b'abc')
            op.assert_called_once_with('rb')
        for change in [dict(offset=-1), dict(bytes=True), dict(bytes=8), dict(file_md5='0' * 32)]:
            with self.subTest(change=change), patch.object(Path, 'open', return_value=io.BytesIO(b'xxabczz')):
                with self.assertRaises(ValueError):
                    m.read_source(dict(source, **change))

    def test_output_cannot_touch_game_or_overwrite_report(self):
        for path in [Path('/tmp/ufr-else.json'), m.DEFAULT_PC / 'manifest.json', ROOT / 'tools/else.json']:
            with self.assertRaises(ValueError):
                m.output_path(path)
        with patch.object(Path, 'is_symlink', return_value=False), patch.object(Path, 'exists', return_value=True):
            with self.assertRaises(ValueError):
                m.output_path(m.REPORT)


if __name__ == '__main__':
    unittest.main()
