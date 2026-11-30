# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the read-only boot filesystem, image bounds and mailbox without hardware."""
import argparse
import os
from pathlib import Path
import subprocess
p=argparse.ArgumentParser(__doc__)
p.add_argument('--zig',type=Path)
p.add_argument('--cc',default='cc')
p.add_argument('--bundle',type=Path)
a=p.parse_args()
root=Path(__file__).resolve().parents[1]
out=root/'build/boot-tests';out.mkdir(parents=True,exist_ok=True)
env=os.environ.copy()
env['ZIG_GLOBAL_CACHE_DIR']=str(root.parent/'zig-global-cache')
env['ZIG_LOCAL_CACHE_DIR']=str(root.parent/'zig-local-cache')
cc=[str(a.zig.resolve()),'cc'] if a.zig else [a.cc]
exe=out/('test_boot.exe' if os.name=='nt' else 'test_boot')
includes=[]
for folder in ['protocol','pico/desktop','desktop','pico/sdio_echo/common','pico/sdio_cmd5/common']:
    includes+=['-I',str(root/folder)]
subprocess.run(cc+['-std=c11','-O2','-Wall','-Wextra','-Werror','-UNDEBUG',
 '-DSHADOW_DESKTOP=1','-DSHADOW_PICO_BOOT=1']+includes+[str(root/f) for f in [
 'protocol/test_boot.c','protocol/boot_fat32.c','protocol/boot_image.c','pico/desktop/boot_io.c',
 'pico/sdio_echo/common/card.c','pico/sdio_cmd5/common/probe.c','protocol/shadow_link.c',
 'desktop/desktop_protocol.c','desktop/desktop_io.c']]+['-o',str(exe)],check=True,env=env)
subprocess.run([str(exe)]+([str(a.bundle)] if a.bundle else []),check=True)
spi=out/('test_sd_spi.exe' if os.name=='nt' else 'test_sd_spi')
subprocess.run(cc+['-std=c11','-O2','-Wall','-Wextra','-Werror','-UNDEBUG','-I',str(root/'pico/desktop'),
 '-I',str(root/'pico/desktop/tests/spi_mock'),str(root/'pico/desktop/sd_spi.c'),
 str(root/'pico/desktop/tests/test_sd_spi.c'),'-o',str(spi)],check=True,env=env)
subprocess.run([str(spi)],check=True)
