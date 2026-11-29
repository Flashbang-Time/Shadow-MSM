# SPDX-License-Identifier: GPL-3.0-only
"""Build the freestanding Linux desktop with an ARM EABI GCC; no device access."""
import argparse
from pathlib import Path
import struct
import subprocess

root=Path(__file__).resolve().parent
parser=argparse.ArgumentParser(__doc__)
parser.add_argument('--prefix',default='arm-linux-gnueabi-')
parser.add_argument('--out',type=Path,default=root.parent/'build/desktop/shadow-desktop')
args=parser.parse_args()
args.out.parent.mkdir(parents=True,exist_ok=True)
command=[args.prefix+'gcc','-march=armv5te','-marm','-mfloat-abi=soft','-Os','-ffreestanding',
 '-fno-builtin','-fno-pic','-fno-pie','-fno-stack-protector','-fno-unwind-tables',
 '-fno-asynchronous-unwind-tables','-ffunction-sections','-fdata-sections',
 '-Wall','-Wextra','-Werror','-nostdlib','-static','-Wl,--gc-sections','-Wl,--build-id=none',
 '-Wl,-z,max-page-size=0x1000','-Wl,-z,noexecstack','-Wl,-Ttext=0x11000','-Wl,-e,_start','-I',str(root)]
command += [str(root/name) for name in ['linux_main.c','linux_start.S','desktop_model.c','desktop_protocol.c']]
command += ['-lgcc','-o',str(args.out)]
subprocess.run(command,check=True)
data=args.out.read_bytes()
if data[:7]!=b'\x7fELF\x01\x01\x01':raise SystemExit('Not little-endian ELF32')
header=struct.unpack_from('<16sHHIIIIIHHHHHH',data)
if header[1]!=2 or header[2]!=40:raise SystemExit('Expected ARM executable')
loads=[]
for i in range(header[10]):
    p=struct.unpack_from('<8I',data,header[5]+i*header[9])
    if p[0]==3:raise SystemExit('Dynamic interpreter forbidden')
    if p[0]==1:
        if p[2]<0x10000:raise SystemExit('Load below ARM userspace floor')
        loads.append(p)
if not loads:raise SystemExit('No ELF load segments')
print('ARM Linux desktop:',len(data),'bytes; static ELF32, first load',hex(min(p[2] for p in loads)))
