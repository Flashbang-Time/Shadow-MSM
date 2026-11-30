# SPDX-License-Identifier: GPL-3.0-only
"""Package clean desktop update and isolated Pico SD boot experiment. No devices."""
import argparse
import json
from pathlib import Path
import zipfile

p=argparse.ArgumentParser(__doc__)
p.add_argument('--url-file',type=Path,required=True)
p.add_argument('--out',type=Path,required=True)
a=p.parse_args()
root=Path(__file__).resolve().parents[1]
profile='''# SPDX-License-Identifier: GPL-3.0-only
import apply_diagnostic as update
update.COMMIT='799dba6edd4ebd98b4e2850a02fd7fa8464c56b5'
update.ZIP_SHA='df65d4c002dc594d23574d56c3d34dbd26a4fac2558431f2a72faa3d354a681b'
update.PINS={
 'Image-k3765-probe':'fd7b147cc780f9161ee238126624d827cc944761f72f51237d80c26ca6201ea7',
 'k3765_bl1_linux_image.bin':'60f6edecdce5ffdeb49b3303d291b3f570445f3bb96fdda5fb1a7e0f69f82b6a',
 'k3765-z-probe.dtb':'1025f0a145c4c830b2e7820caea92f2a28d07177665893d172a3c87ab7fdf76e',
}
update.RUNTIME_END=0x752020
update.ARCHIVE_NAME='desktop-clean-ci.zip'
update.DOWNLOAD_URL_NAME='desktop-clean-download-url.txt'
update.BUILD_LABEL='Clean Linux desktop with Apps menu and interactive taskbar'
if __name__=='__main__':
    try:update.main()
    except Exception as exc:raise SystemExit(str(exc))
'''
compile(profile,'apply_desktop.py','exec')
boot=root/'build/pico-boot'
report=json.loads((boot/'pico-boot.json').read_text())
if report['entry']!=0x1100000:raise RuntimeError('Wrong boot reader entry')
a.out.parent.mkdir(parents=True,exist_ok=True)
with zipfile.ZipFile(a.out,'w',zipfile.ZIP_DEFLATED) as z:
    z.writestr('apply_desktop.py',profile)
    z.write(root/'desktop/apply_diagnostic.py','apply_diagnostic.py')
    z.writestr('desktop-clean-download-url.txt',a.url_file.read_text().strip())
    z.write(root/'pico/desktop/viewer.py','viewer/viewer.py')
    z.write(root/'build/desktop-tests/desktop.smusb','assets/demo.smusb')
    z.write(root/'pico/desktop/PICO_SD_BOOT.md','PICO_SD_BOOT.md')
    for name in ['boot_pico.py','pack_pico_boot.py']:
        z.write(root/'desktop'/name,name)
    for name in ['pico-boot.bin','pico-boot.json']:
        z.write(boot/name,name)
    z.write(root/'build/pico-boot-display/shadow_desktop.uf2','pico_sd_boot.uf2')
    for name,command in {
        'APPLY_DESKTOP.cmd':'py -3.9 -S apply_desktop.py\nif errorlevel 1 (pause & exit /b 1)\npy -3.9 -S SHADOW_MSM_BOOT.py --dry-run',
        'MAKE_PICO_SD_IMAGE.cmd':'py -3.9 -S pack_pico_boot.py',
        'PROBE_PICO_SD.cmd':'py -3.9 -S boot_pico.py probe',
        'BOOT_FROM_PICO.cmd':'py -3.9 -S boot_pico.py boot',
    }.items():
        z.writestr(name,('@echo off\ncd /d "%~dp0"\n'+command+'\npause\n').replace('\n','\r\n'))
    z.writestr('DESKTOP_UPDATE.txt',
        'Extract this update into the EXISTING DESKTOP TEST kit.\r\n'
        'Save desktop-clean-ci.zip beside APPLY_DESKTOP.cmd if automatic download fails.\r\n'
        'Run APPLY_DESKTOP.cmd and check verification passes before booting.\r\n'
        'Use BOOT_DESKTOP.cmd and OPEN_DESKTOP.cmd as before. No Pico reflash for the UI update.\r\n'
        'Banner/instructions removed; Apps menu and focus/minimize/restore taskbar added.\r\n'
        'Follow the established CMD bias power-disconnection sequence when restarting the modem.\r\n'
        '\r\nOPTIONAL PICO SD BOOT EXPERIMENT\r\n'
        'Needs a separate SD socket and GP16..19 wiring; see PICO_SD_BOOT.md first.\r\n'
        'pico_sd_boot.uf2 adds the SD reader. The normal shadow_desktop.uf2 is not replaced.\r\n'
        'Run the short PROBE_PICO_SD test before attempting a slow full boot.\r\n'
        'Physical SD-over-Pico boot is not yet verified. No NAND/card writes implemented.\r\n')
    for folder in ['desktop','protocol','pico/desktop']:
        for path in (root/folder).rglob('*'):
            if path.is_file() and path.suffix in {'.c','.h','.py','.md','.txt'} and '__pycache__' not in path.parts:
                z.write(path,'source/'+path.relative_to(root).as_posix())
    for name in ['baremetal/build_pico_boot.py','baremetal/msm6290/pico_boot.c']:
        z.write(root/name,'source/'+name)
with zipfile.ZipFile(a.out) as z:
    if z.testzip():raise RuntimeError('Corrupt package')
print('Desktop update + experimental Pico SD boot:',a.out,a.out.stat().st_size,'bytes')
