# SPDX-License-Identifier: GPL-3.0-only
"""Build/run native desktop pipeline and legacy echo regression tests; no ports."""
import argparse
from pathlib import Path
import os
import subprocess
import sys
root=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(__doc__)
p.add_argument('--zig',type=Path)
p.add_argument('--cc',default='cc')
p.add_argument('--png',type=Path)
args=p.parse_args()
out=root/'build/desktop-tests';out.mkdir(parents=True,exist_ok=True)
env=os.environ.copy()
env['ZIG_GLOBAL_CACHE_DIR']=str(root.parent/'zig-global-cache')
env['ZIG_LOCAL_CACHE_DIR']=str(root.parent/'zig-local-cache')
compiler=[str(args.zig.resolve()),'cc'] if args.zig else [args.cc]
flags=['-std=c11','-O2','-Wall','-Wextra','-Werror','-UNDEBUG']
for folder in ['desktop','pico/usb_display/common','pico/sdio_echo/common','pico/sdio_cmd5/common','protocol']:
    flags+=['-I',str(root/folder)]
sources=['desktop/test_desktop.c','desktop/desktop_model.c','desktop/desktop_protocol.c',
 'desktop/desktop_scene.c','desktop/desktop_io.c','pico/usb_display/common/scene.c',
 'pico/usb_display/common/protocol.c','pico/sdio_echo/common/card.c',
 'pico/sdio_cmd5/common/probe.c','protocol/shadow_link.c']
exe=out/('test_desktop.exe' if os.name=='nt' else 'test_desktop')
subprocess.run(compiler+flags+['-DSHADOW_DESKTOP=1']+[str(root/n) for n in sources]+['-o',str(exe)],check=True,env=env)
subprocess.run([str(exe),str(out)],check=True)
legacy=out/('test_legacy_echo.exe' if os.name=='nt' else 'test_legacy_echo')
sources=['pico/sdio_echo/tests/test_echo.c','pico/sdio_echo/common/card.c',
 'pico/sdio_cmd5/common/probe.c','protocol/shadow_link.c']
subprocess.run(compiler+flags+[str(root/n) for n in sources]+['-o',str(legacy)],check=True,env=env)
subprocess.run([str(legacy)],check=True)
command=[sys.executable,str(root/'desktop/test_recording.py')]
if args.png:command+=['--png',str(args.png)]
subprocess.run(command,check=True)
