#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
touchpad_tmp=$(mktemp -d /tmp/ufr-dualsense-touchpad.XXXXXX)
trap 'rm -rf "$touchpad_tmp"' EXIT

# Encode fixtures independently of the C++ input parser, including BT CRC.
python3 - "$touchpad_tmp/dualsense_touchpad_golden.hpp" <<'PY'
from pathlib import Path
import sys
import zlib

def point(identity, active, x, y):
    assert 0 <= identity < 128 and 0 <= x < 4096 and 0 <= y < 4096
    return bytes([identity | (0 if active else 128), x & 255,
                  (x >> 8) | ((y & 15) << 4), y >> 4])

def packet(bt, points, pressed=False):
    data = bytearray(78 if bt else 64)
    common = 2 if bt else 1
    data[0] = 0x31 if bt else 1
    data[common] = data[0]  # Joystick byte intentionally equals the report ID.
    data[common+4:common+6] = bytes([64, 192])
    data[common+7] = 0x2f
    data[common+8] = 0x30
    data[common+9] = 0x05 | (2 if pressed else 0)
    data[common+31] = 0x55  # Adjacent bytes are not contact counters.
    data[common+32:common+40] = b''.join(points)
    data[common+40] = 0x66
    data[common+53] = 0x09
    if bt:
        data[74:] = zlib.crc32(b'\xa1'+data[:74]).to_bytes(4, 'little')
    return data

fixtures = {}
for bt, prefix in [(False, 'usb'), (True, 'bluetooth')]:
    fixtures[prefix+'Two'] = packet(bt, [point(42, True, 0xabc, 0xdef), point(127, True, 1919, 1079)], True)
    fixtures[prefix+'Inactive'] = packet(bt, [point(42, False, 0xabc, 0xdef), point(127, False, 2048, 4095)])
    fixtures[prefix+'Boundaries'] = packet(bt, [point(0, True, 0, 0), point(127, True, 4095, 4095)])
    fixtures[prefix+'IndexOne'] = packet(bt, [point(0, False, 0, 0), point(71, True, 960, 540)])
fixtures['simple'] = bytes([1, 1, 2, 3, 4, 0x2f, 0x30, 7, 64, 192])
lines = ['#pragma once', '#include <cstdint>', 'namespace golden {']
for name, raw in fixtures.items():
    lines.append('inline constexpr uint8_t '+name+'[] = {'+','.join(str(x) for x in raw)+'};')
lines.append('}')
Path(sys.argv[1]).write_text('\n'.join(lines)+'\n')
PY

xcrun -sdk macosx clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
    -I"$touchpad_tmp" tests/dualsense_touchpad_tests.cpp -o "$touchpad_tmp/tests"
"$touchpad_tmp/tests"
