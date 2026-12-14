import glob
import sys
from collections import Counter

sys.path.insert(0, '/tmp/endfield_research_kit/scripts')
import build_audio

for path in sorted(glob.glob('/tmp/pc-init-banks.*.bnk')):
    data = open(path, 'rb').read()
    objects = build_audio.parse_hirc_objects(data)
    types = Counter(int(obj.get('type') or 0) for obj in objects.values())
    match = objects.get(0x4F89FAA7)
    if match or not objects:
        print(path, len(data), dict(types), 'MATCH' if match else 'EMPTY')
        if match:
            print('  type', match['type'], 'data', match['data'].hex())
