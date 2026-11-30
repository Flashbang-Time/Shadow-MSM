# SPDX-License-Identifier: GPL-3.0-only
"""Assemble a private RAM boot kit from verified CI artifacts and a local base.

The original monitor/Windows driver are local inputs, never uploaded by this
script. Payload pins and every relative distribution checksum are regenerated.
No serial port, installer or flash operation is invoked.
"""
import argparse
import ast
import binascii
import hashlib
from pathlib import Path
import pprint
import re
import shutil
import zipfile

root=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(__doc__)
p.add_argument('--boot-base',type=Path,required=True)
p.add_argument('--artifacts',type=Path,required=True)
p.add_argument('--pico-build',type=Path,default=root/'build/desktop-pico')
p.add_argument('--out',type=Path,default=root/'build/shadow-linux-desktop-kit')
p.add_argument('--zip',type=Path)
p.add_argument('--kernel-commit',required=True)
args=p.parse_args()
if args.out.resolve()==args.boot_base.resolve():raise SystemExit('Use a separate output directory')
args.out.mkdir(parents=True,exist_ok=True)
shutil.copytree(args.boot_base,args.out,dirs_exist_ok=True,ignore=shutil.ignore_patterns('__pycache__','logs'))
for f in args.artifacts.iterdir():
    if f.is_file():shutil.copyfile(f,args.out/f.name)
monitor=args.out/'armprg_stage0_monitor.bin'
if hashlib.sha256(monitor.read_bytes()).hexdigest()!='588e897f46a3d7dfe4f5f989bcc85ab3b4604b4f7ccacd5d802b53be226f4f52':
    raise SystemExit('Wrong local resident monitor')
launcher=args.out/'SHADOW_MSM_BOOT.py'
source=launcher.read_text();tree=ast.parse(source);assignment=next(n for n in tree.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='PAYLOADS' for t in n.targets))
payloads=ast.literal_eval(assignment.value)
for info in payloads.values():
    data=(args.out/info['name']).read_bytes()
    info.update(size=len(data),sha256=hashlib.sha256(data).hexdigest(),crc32=binascii.crc32(data)&0xffffffff)
lines=source.splitlines(keepends=True)
lines[assignment.lineno-1:assignment.end_lineno]=['PAYLOADS = '+pprint.pformat(payloads,width=100,sort_dicts=False)+'\n']
source=''.join(lines)
report=(args.out/'ARTIFACTS.txt').read_text()
runtime=int(re.search(r'^Linux runtime end: ([0-9A-Fa-f]+)$',report,re.M)[1],16)
if runtime>0x780000:raise SystemExit('Kernel runtime exceeds reserved RAM guard')
source,count=re.subn(r'^IMAGE_RUNTIME_END = 0x[0-9a-fA-F]+$',f'IMAGE_RUNTIME_END = 0x{runtime:08X}',source,flags=re.M)
if count!=1:raise SystemExit('Runtime-bound assignment not found')
launcher.write_text(source)
for name in ['shadow_desktop.uf2','shadow_desktop.elf','shadow_desktop.elf.map']:
    shutil.copyfile(args.pico_build/name,args.out/name)
viewer=args.out/'viewer';viewer.mkdir(exist_ok=True)
shutil.copyfile(root/'pico/desktop/viewer.py',viewer/'viewer.py')
for name in ['protocol.py','requirements.txt']:
    shutil.copyfile(root/'pico/usb_display/viewer'/name,viewer/name)
assets=args.out/'assets';assets.mkdir(exist_ok=True)
shutil.copyfile(root/'build/desktop-tests/desktop.smusb',assets/'demo.smusb')
shutil.copyfile(root/'build/desktop-tests/desktop.rgb565',assets/'desktop.rgb565')
source_out=args.out/'source'
allowed={'.c','.h','.S','.py','.md','.txt','.cmd','.yml','.config','.patch','.dts','.sh'}
for folder in ['desktop','pico','protocol','kernel']:
    for f in (root/folder).rglob('*'):
        if not f.is_file() or f.suffix not in allowed:continue
        if any(part in {'build','__pycache__','.git'} for part in f.relative_to(root/folder).parts):continue
        dest=source_out/f.relative_to(root);dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,dest)
for name in ['requirements.txt','LICENSE','work/build_linux_image_bl1.py','.github/workflows/build-k3765-probe.yml']:
    dest=source_out/name;dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(root/name,dest)
for name in ['SDIO_OEM_CLOCK.md','SDIO_WRITE_SETTLE.md']:
    dest=source_out/'baremetal'/name;dest.parent.mkdir(exist_ok=True);shutil.copyfile(root/'baremetal'/name,dest)
for name,command in {'BOOT_DESKTOP.cmd':'py -3.9 SHADOW_MSM_BOOT.py',
                     'OPEN_DESKTOP.cmd':'py -3.9 viewer\\viewer.py',
                     'PREVIEW_DESKTOP.cmd':'py -3.9 viewer\\viewer.py --demo'}.items():
    with (args.out/name).open('w',newline='\r\n') as f:f.write('@echo off\ncd /d "%~dp0"\n'+command+'\nif errorlevel 1 pause\n')
shutil.copyfile(root/'desktop/README.md',args.out/'README.md')
shutil.copyfile(root/'desktop/PROTOCOL.md',args.out/'DESKTOP_PROTOCOL.md')
shutil.copyfile(root/'desktop/VALIDATION.md',args.out/'VALIDATION.md')
(args.out/'BUILD_INFO.txt').write_text(
    'Shadow-MSM Linux desktop v1\nKernel commit: '+args.kernel_commit+'\n'
    'Source: https://github.com/Flashbang-Time/Shadow-MSM/tree/feature/linux-pico-desktop-v1\n'
    f'Image runtime end: {runtime:08X}\nPico clock: stock 125 MHz\n'
    'Applications run on modem Linux; Pico rasterizes retained objects.\n'
    'No MMC probing driver in this image. No NAND command implemented.\n'
    'Integrated physical hardware validation pending.\n')
files=sorted(f for f in args.out.rglob('*') if f.is_file() and f.name!='SHA256SUMS' and '__pycache__' not in f.parts)
with (args.out/'SHA256SUMS').open('w',newline='\n') as out:
    for f in files:out.write(hashlib.sha256(f.read_bytes()).hexdigest()+'  '+f.relative_to(args.out).as_posix()+'\n')
if args.zip:
    args.zip.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(args.zip,'w',zipfile.ZIP_DEFLATED) as z:
        for f in files+[args.out/'SHA256SUMS']:z.write(f,f.relative_to(args.out).as_posix())
    with zipfile.ZipFile(args.zip) as z:
        for line in z.read('SHA256SUMS').decode().splitlines():
            digest,name=line.split('  ',1)
            if hashlib.sha256(z.read(name)).hexdigest()!=digest:raise SystemExit('ZIP checksum mismatch: '+name)
    print('Verified archive:',args.zip,'bytes:',args.zip.stat().st_size)
print('Kit:',args.out,'files:',len(files),'runtime end:',hex(runtime))
