# SPDX-License-Identifier: GPL-3.0-only
"""Build the isolated ARM926 SD-over-Pico RAM loader. No hardware access."""
import argparse
import binascii
import hashlib
import json
from pathlib import Path
import subprocess

def main():
    p = argparse.ArgumentParser(__doc__)
    p.add_argument('--prefix', default='arm-none-eabi-')
    p.add_argument('--out', type=Path)
    a = p.parse_args()
    root = Path(__file__).resolve().parent
    out = a.out or root.parent / 'build/pico-boot'
    out.mkdir(parents=True, exist_ok=True)
    # BL1 keeps its existing absolute address 0x01000000. Loader is separate.
    linker = (root / 'msm6290/ram.ld').read_text().replace('0x01000000', '0x01100000').replace('0x01010000', '0x01110000')
    (out / 'boot.ld').write_text(linker)
    start = (root / 'msm6290/start.S').read_text().replace('0x01fff000', '0x01ff0000')
    (out / 'start.S').write_text(start)
    cc = a.prefix + 'gcc'
    flags = ['-mcpu=arm926ej-s', '-marm', '-mfloat-abi=soft', '-Os', '-Wall', '-Wextra', '-Werror',
             '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-ffunction-sections',
             '-fdata-sections', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
             '-I', str(root / 'include'), '-I', str(root / 'msm6290'), '-I', str(root.parent / 'protocol')]
    sources = [root / 'sdcc.c', root / 'sdio.c', root / 'msm6290/runtime.c',
               root / 'msm6290/pico_boot.c', root.parent / 'protocol/boot_fat32.c',
               root.parent / 'protocol/boot_image.c', out / 'start.S']
    elf = out / 'pico-boot.elf'
    subprocess.run([cc] + flags + [str(s) for s in sources] + ['-nostdlib', '-Wl,--gc-sections',
        '-Wl,--build-id=none', '-Wl,-z,noexecstack', '-Wl,-T,' + str(out / 'boot.ld'), '-lgcc', '-o', str(elf)], check=True)
    binary = out / 'pico-boot.bin'
    subprocess.run([a.prefix + 'objcopy', '-O', 'binary', str(elf), str(binary)], check=True)
    data = binary.read_bytes()
    if not 0 < len(data) <= 65536: raise RuntimeError('Loader outside 64 KiB window')
    report = dict(entry=0x01100000, size=len(data), sha256=hashlib.sha256(data).hexdigest(),
                  crc32=binascii.crc32(data) & 0xffffffff)
    (out / 'pico-boot.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))

if __name__ == '__main__': main()
