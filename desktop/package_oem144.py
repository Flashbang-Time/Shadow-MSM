# SPDX-License-Identifier: GPL-3.0-only
"""Package a pinned OEM144 updater from verified CI report fields; no devices."""
import argparse
from pathlib import Path
import re
import zipfile

p=argparse.ArgumentParser(__doc__)
p.add_argument('--commit',required=True)
p.add_argument('--zip-sha',required=True)
p.add_argument('--image-sha',required=True)
p.add_argument('--bl1-sha',required=True)
p.add_argument('--runtime',required=True)
p.add_argument('--url-file',type=Path,required=True)
p.add_argument('--out',type=Path,required=True)
args=p.parse_args()
for value,size in [(args.commit,40),(args.zip_sha,64),(args.image_sha,64),(args.bl1_sha,64)]:
    if not re.fullmatch('[0-9a-f]{'+str(size)+'}',value):p.error('Invalid CI hash field')
runtime=int(args.runtime,16)
if not 0x200000<runtime<=0x780000:p.error('Unexpected runtime RAM boundary')
root=Path(__file__).resolve().parents[1]
profile=f'''# SPDX-License-Identifier: GPL-3.0-only
"""Apply the pinned OEM144 RAM image. No serial ports or device operations."""
import apply_diagnostic as update
update.ZIP_SHA={args.zip_sha!r}
update.COMMIT={args.commit!r}
update.PINS={{
 'Image-k3765-probe':{args.image_sha!r},
 'k3765_bl1_linux_image.bin':{args.bl1_sha!r},
 'k3765-z-probe.dtb':'1025f0a145c4c830b2e7820caea92f2a28d07177665893d172a3c87ab7fdf76e',
}}
update.RUNTIME_END={runtime}
update.ARCHIVE_NAME='desktop-oem144-ci.zip'
update.DOWNLOAD_URL_NAME='oem144-download-url.txt'
update.BUILD_LABEL='Shadow-MSM desktop OEM144 source; physical wire rate unmeasured'
if __name__=='__main__':
    try:update.main()
    except Exception as exc:raise SystemExit(str(exc))
'''
compile(profile,'apply_oem144.py','exec')
args.out.parent.mkdir(parents=True,exist_ok=True)
with zipfile.ZipFile(args.out,'w',zipfile.ZIP_DEFLATED) as z:
    z.write(root/'desktop/apply_diagnostic.py','apply_diagnostic.py')
    z.writestr('apply_oem144.py',profile)
    z.writestr('oem144-download-url.txt',args.url_file.read_text().strip())
    z.writestr('APPLY_OEM144.cmd','@echo off\r\ncd /d "%~dp0"\r\n'
               'py -3.9 -S apply_oem144.py\r\nif errorlevel 1 (pause & exit /b 1)\r\n'
               'py -3.9 -S SHADOW_MSM_BOOT.py --dry-run\r\npause\r\n')
    z.write(root/'desktop/OEM144.md','OEM144_README.md')
    z.write(root/'kernel/drivers/link-shadow-msm.c','source/kernel/drivers/link-shadow-msm.c')
    z.writestr('OEM144_START_HERE.txt',
               'Extract into your EXISTING DESKTOP TEST kit folder.\r\n'
               'Run APPLY_OEM144.cmd; it downloads and verifies the pinned CI archive.\r\n'
               'If downloading fails, put desktop-oem144-ci.zip beside it and retry.\r\n'
               'After verification passes, power-cycle ONLY the modem and run BOOT_DESKTOP.cmd.\r\n'
               'Keep the current Pico RX-fix firmware and connect the normal viewer.\r\n'
               'No Pico reflash, NAND operation or wiring change.\r\n'
               'dmesg should show OEM144 source (wire rate unmeasured).\r\n'
               'This tests a conservative clock setting; physical success is unverified.\r\n')
with zipfile.ZipFile(args.out) as z:
    if z.testzip() is not None:raise SystemExit('Corrupt update ZIP')
print('Pinned OEM144 update:',args.out,args.out.stat().st_size,'bytes')
