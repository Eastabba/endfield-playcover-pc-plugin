from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build_source_hash import source_hash


class BuildSourceHashTests(unittest.TestCase):
    def test_tracks_compiler_headers_and_assembler_payload(self):
        with tempfile.TemporaryDirectory(prefix='ufr-build-hash-test-') as directory:
            root = Path(directory)
            (root / 'main.mm').write_text('#include "header with space.hpp"\n')
            header = root / 'header with space.hpp'
            header.write_text('#define VALUE 1\n')
            (root / 'payload.S').write_text('.incbin "payload.bin"\n')
            payload = root / 'payload.bin'
            payload.write_bytes(b'stock')
            depfile = root / 'source.d'
            depfile.write_text('ufr: main.mm \\' + '\n  header\\ with\\ space.hpp\nufr: payload.S\n')
            inputs = [Path('main.mm'), Path('payload.S')]
            before = source_hash(root, depfile, inputs)
            header.write_text('#define VALUE 2\n')
            after_header = source_hash(root, depfile, inputs)
            self.assertNotEqual(before, after_header)
            payload.write_bytes(b'other')
            self.assertNotEqual(after_header, source_hash(root, depfile, inputs))
            payload.unlink()
            with self.assertRaises(FileNotFoundError):
                source_hash(root, depfile, inputs)


if __name__ == '__main__':
    unittest.main()
