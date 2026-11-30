# SPDX-License-Identifier: GPL-3.0-only
"""Package the built Pico trace UF2; no network or device operations."""
from pathlib import Path
import hashlib
import py_compile
import zipfile

root=Path(__file__).resolve().parents[2]
out=root.parents[1]/'outputs/shadow-desktop-adc.zip'
fw=root/'build/desktop-pico/shadow_desktop.uf2'
py_compile.compile(str(root/'pico/desktop/capture_link.py'),doraise=True)
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED) as z:
    z.write(fw,'shadow_desktop_adc.uf2')
    z.write(root/'pico/desktop/capture_link.py','link-trace/capture_link.py')
    z.write(root/'pico/usb_display/viewer/protocol.py','link-trace/protocol.py')
    z.write(root/'pico/desktop/TRACE.md','LINK_TRACE_README.md')
    z.write(root/'pico/desktop/RX_FIX.md','RX_FIX_README.md')
    z.write(root/'pico/desktop/PAD_READBACK.md','PAD_READBACK_README.md')
    z.write(root/'pico/desktop/ADC_CAPTURE.md','ADC_CAPTURE_README.md')
    for name in ['main.c','sdio_transport.c','trace.h','rx_recovery.h',
                 'test_rx_pio.py','test_rx_recovery.c','CMakeLists.txt',
                 'adc_probe.c','adc_probe.h','adc_probe_stats.c','test_adc_probe.c']:
        path='pico/desktop/'+name
        z.write(root/path,'link-trace/source/'+path)
    # The cycle model reads the prior proven arrays for regression comparison.
    for path in ['pico/sdio_cmd5/tests/pio_model.py',
                 'pico/sdio_cmd5/firmware/main.c','pico/sdio_cmd5/firmware/wire_monitor.c',
                 'pico/sdio_echo/firmware/reply_capture.c']:
        z.write(root/path,'link-trace/source/'+path)
    z.writestr('TRACE_LINK.cmd','@echo off\r\ncd /d "%~dp0"\r\n'
               'py -3.9 link-trace\\capture_link.py --port COM3 '
               '--log pico-link-trace.log %*\r\npause\r\n')
    z.writestr('link-trace/BUILD_INFO.txt',
               'Revision 5: passive GP26/ADC0 finite DMA capture plus digital CMD readback.\n'
               'Stock 125 MHz; low-only drive, clock source and response guard retained.\n'
               'Pico UF2 SHA256: '+hashlib.sha256(fw.read_bytes()).hexdigest()+'\n'
               'Build and capture parser self-test passed. Hardware capture pending.\n')
with zipfile.ZipFile(out) as z:
    assert z.testzip() is None
    # This update must not replace files covered by the existing kit manifest.
    old=root/'build/shadow-linux-desktop-kit/SHA256SUMS'
    tracked={line.split('  ',1)[1] for line in old.read_text().splitlines()}
    assert not (set(z.namelist())&tracked)
(out.parent/'shadow_desktop_adc.uf2').write_bytes(fw.read_bytes())
print('Verified trace archive:',out,out.stat().st_size,'bytes; no existing kit file replaced')
