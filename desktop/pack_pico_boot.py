# SPDX-License-Identifier: GPL-3.0-only
"""Create SHADOW.BIN from the verified existing RAM boot kit; no device access."""
import argparse
import ast
import binascii
import hashlib
from pathlib import Path
import struct

def kit_payloads(root):
    source = ast.parse((root/'SHADOW_MSM_BOOT.py').read_text(encoding='utf8'))
    fields = {}
    for n in source.body:
        if isinstance(n, ast.Assign):
            for t in n.targets:
                if isinstance(t, ast.Name) and t.id in {'PAYLOADS','IMAGE_RUNTIME_END'}:
                    fields[t.id] = ast.literal_eval(n.value)
    payloads = fields['PAYLOADS']; runtime = fields['IMAGE_RUNTIME_END']
    if not 0x209000 <= runtime <= 0x780000: raise RuntimeError('Invalid kernel runtime RAM boundary')
    data = {}
    for label in ('image','dtb','bl1'):
        entry = payloads[label]; raw = (root/entry['name']).read_bytes()
        if len(raw) != entry['size'] or hashlib.sha256(raw).hexdigest() != entry['sha256']:
            raise RuntimeError('Kit payload mismatch: '+label)
        if (binascii.crc32(raw)&0xffffffff) != entry['crc32']: raise RuntimeError('Kit CRC mismatch: '+label)
        data[label] = raw
    return data, runtime

def bundle(data, runtime):
    header = bytearray(512); header[:8] = b'SMPBOOT1'
    struct.pack_into('<II',header,8,1,3)
    struct.pack_into('<I',header,20,runtime)
    result = bytearray(512)
    for i, (label, address, minimum, maximum) in enumerate([
        ('image',0x208000,4096,runtime-0x208000),('dtb',0x1f80000,40,65536),('bl1',0x1000000,4,65536)]):
        raw = data[label]
        if not minimum <= len(raw) <= maximum: raise RuntimeError('Invalid payload size: '+label)
        if label == 'dtb' and (raw[:4] != b'\xd0\x0d\xfe\xed' or struct.unpack_from('>I',raw,4)[0] != len(raw)):
            raise RuntimeError('Invalid DTB header')
        struct.pack_into('<6I',header,32+i*24,i+1,len(result),len(raw),binascii.crc32(raw)&0xffffffff,address,0)
        result.extend(raw); result.extend(bytes((-len(raw))%512))
    struct.pack_into('<I',header,16,len(result))
    struct.pack_into('<I',header,508,binascii.crc32(header[:508])&0xffffffff)
    result[:512] = header
    return bytes(result)

def main():
    p=argparse.ArgumentParser(__doc__)
    p.add_argument('--kit',type=Path,default=Path(__file__).resolve().parent)
    p.add_argument('--out',type=Path)
    a=p.parse_args(); root=a.kit.resolve()
    data,runtime=kit_payloads(root)
    image=bundle(data,runtime)
    out=a.out or root/'SHADOW.BIN'
    out.write_bytes(image)
    print('Created',out,len(image),'bytes; SHA256',hashlib.sha256(image).hexdigest())
    print('Copy SHADOW.BIN to the ROOT of your FAT32 card, then safely eject it.')
    print('No card formatting, serial access or NAND operations were performed.')

if __name__=='__main__': main()
