#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_tmp=$(mktemp -d /tmp/ufr-dualsense-audio-protocol.XXXXXX)
trap 'rm -rf "$test_tmp"' EXIT

# Golden tables come from the checked native extraction. Report/CRC fixtures
# are independently assembled in Python, without executing the C++ serializer.
python3 - "$test_tmp/dualsense_audio_protocol_golden.hpp" <<'PY'
import hashlib
import json
import pathlib
import sys
import zlib

evidence = json.loads(pathlib.Path("validation/20261018-dualsense-pcm/pc-speaker-volume.json").read_text())
fixtures = {}
for name in ("speaker", "headphone", "microphone"):
    table = evidence["tables"][name]
    raw = bytes(table["values"])
    assert len(raw) == 128 and raw.hex() == table["hex"]
    assert hashlib.sha256(raw).hexdigest() == table["sha256"]
    fixtures[name] = raw

right_trigger = bytes([0x25, 0x44, 0, 2, 0, 0, 0, 0, 0, 0, 0])
left_trigger = bytes([0x21, 0xfe, 3, 0x48, 0x92, 0x24, 9, 0, 0, 0, 0])

def checksum(packet, seed):
    packet[74:78] = zlib.crc32(bytes([seed]) + packet[:74]).to_bytes(4, "little")
    return bytes(packet)

def output(bt=False, sequence=0, combined=False, update_motors=False,
           flags=0xf0, speaker=100, headphone=99, microphone=0, control=0x30):
    packet = bytearray(78 if bt else 63)
    common = 3 if bt else 1
    packet[0] = 0x31 if bt else 2
    if bt:
        packet[1:3] = bytes([(sequence & 15) << 4, 0x10])
    packet[common] = flags | ((15 if update_motors else 12) if combined else 0)
    packet[common + 4:common + 8] = bytes([headphone, speaker, microphone, control])
    if combined:
        packet[common + 2:common + 4] = bytes([44, 88])
        packet[common + 10:common + 21] = right_trigger
        packet[common + 21:common + 32] = left_trigger
    return checksum(packet, 0xa2) if bt else bytes(packet)

fixtures.update({
    "usbSpeaker": output(),
    "bluetoothSpeaker": output(bt=True, sequence=15),
    "usbCombined": output(combined=True, update_motors=True),
    "bluetoothCombined": output(bt=True, sequence=15, combined=True),
    "usbCustomAudio": output(speaker=fixtures["speaker"][14], headphone=fixtures["headphone"][9],
                             microphone=fixtures["microphone"][127], control=0x85),
    "bluetoothPartial": output(bt=True, sequence=7, flags=0x20, speaker=61, headphone=0,
                               microphone=0, control=0),
})

def input_packet(bt, connected):
    packet = bytearray(78 if bt else 64)
    common = 2 if bt else 1
    packet[0] = 0x31 if bt else 1
    packet[common + 4:common + 6] = bytes([64, 192])
    packet[common + 52] = 1  # Adjacent battery byte cannot be the jack byte.
    packet[common + 53] = 0x09 if connected else 0x08
    packet[common + 54] = 1  # Nor can the byte following ucConnectState.
    return checksum(packet, 0xa1) if bt else bytes(packet)

for bt, prefix in ((False, "usb"), (True, "bluetooth")):
    for connected, suffix in ((True, "Connected"), (False, "Disconnected")):
        fixtures[prefix + "Jack" + suffix] = input_packet(bt, connected)

lines = ["#pragma once", "#include <cstdint>", "namespace golden {"]
for name, raw in fixtures.items():
    lines.append("inline constexpr uint8_t " + name + "[] = {" + ",".join(str(b) for b in raw) + "};")
lines.append("}")
pathlib.Path(sys.argv[1]).write_text("\n".join(lines) + "\n")
PY

xcrun -sdk macosx clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
    -I"$test_tmp" tests/dualsense_audio_protocol_tests.cpp -o "$test_tmp/tests"
"$test_tmp/tests"
