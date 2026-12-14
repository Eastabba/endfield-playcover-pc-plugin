import sys

sys.path.insert(0, '/tmp/endfield_research_kit/scripts')
import build_audio

source = sys.argv[1]
output = sys.argv[2]
raw = open(source, 'rb').read()
decoded = build_audio.decrypt_akpk_bytes(raw, source)
open(output + '.pck', 'wb').write(decoded)
banks = build_audio.iter_akpk_bank_payloads_from_bytes(raw, source)
print('decoded', len(decoded), 'banks', len(banks))
for identifier, payload in banks:
    path = f'{output}.{identifier:08x}.bnk'
    open(path, 'wb').write(payload)
    print(path, len(payload), payload[:4])
