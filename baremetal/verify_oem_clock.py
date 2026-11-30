# SPDX-License-Identifier: GPL-3.0-only
"""Read-only verification of the exact OEM input and clock-table evidence.

No device access, code execution, output firmware or nonstandard dependencies.
"""
import argparse
import hashlib
from pathlib import Path
import struct


def verify(path):
    data = path.read_bytes()
    expected = 'a57b673025a47c0f7181ce4b20db251849f3774e328d35e061b5a4d927fa33d2'
    if len(data) != 16073974 or hashlib.sha256(data).hexdigest() != expected:
        raise ValueError('Input differs from the analyzed AMSS ELF')
    if data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('Not a little-endian ELF32 input')
    phoff = struct.unpack_from('<I', data, 28)[0]
    phsize, phnum = struct.unpack_from('<HH', data, 42)
    segments = [struct.unpack_from('<8I', data, phoff + i * phsize)
                for i in range(phnum)]

    def word(address):
        for kind, off, va, _, size, *_ in segments:
            if kind == 1 and va <= address and address + 4 <= va + size:
                return struct.unpack_from('<I', data, off + address - va)[0]
        raise ValueError(f'Unmapped address {address:08x}')

    table = word(0x0022653c)
    if table != 0x00f374d8 or word(0x00226544) != 0xfad000c0:
        raise ValueError('Clock consumer literals differ')
    for index, values in [(0, (0, 0x0001ff7a, 0xff7b0100, 8, 144, 0)),
                          (1, (0, 0x0001ffcf, 0xffd00100, 8, 400, 0)),
                          (5, (4, 0x0002fff0, 0xfff20114, 8, 16000, 0))]:
        actual = tuple(word(table + index * 24 + j * 4) for j in range(6))
        if actual != values:
            raise ValueError(f'Clock table entry {index} differs')
    # Literal and jump-table checks tie the gated clock ID to its two handlers.
    for table_va, expected_target in [(0x0075adfc, 0x0075b32a),
                                       (0x0075ba74, 0x0075c036)]:
        address = table_va + 0x4b * 2
        entry = (word(address & ~3) >> (16 * ((address & 2) // 2))) & 0xffff
        if table_va + 2 * entry != expected_target:
            raise ValueError('Clock gate dispatch differs')
    if word(0x0075b6ac) - 0x80 != 0x0003feff:
        raise ValueError('Enable gate mask differs')
    if word(0x0075c330) - 0xfe != 0x0003feff:
        raise ValueError('Disable gate mask differs')
    print('PASS: exact AMSS SHA256 / ELF mapping / source entries / consumer literals / gate dispatch')
    print('OEM labels: 144 -> MD=0001FF7A NS=FF7B0100; 400 -> MD=0001FFCF NS=FFD00100; 16000 -> MD=0002FFF0 NS=FFF20114')
    print('Static verification only; physical wire frequencies and transport still require testing.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('amss', type=Path)
    verify(parser.parse_args().amss)
