import re

data = open('/tmp/blc-dec.bin', 'rb').read()
for match in re.finditer(rb'Data/Audio/PCK[^\x00]*', data):
    print(hex(match.start()), len(match.group(0)), match.group(0))
    start = max(0, match.start() - 32)
    end = min(len(data), match.end() + 96)
    for offset in range(start, end, 16):
        chunk = data[offset:offset + 16]
        text = ''.join(chr(c) if 32 <= c < 127 else '.' for c in chunk)
        print(f'{offset:04x}: {chunk.hex(" ")}  {text}')

for offset in range(0x98, 0xe2):
    print(f'{offset:04x}={data[offset]:02x}')

for offset in range(0x0c, 0x74):
    print(f'{offset:04x}={data[offset]:02x} {chr(data[offset]) if 32 <= data[offset] < 127 else "."}')
