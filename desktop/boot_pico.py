# SPDX-License-Identifier: GPL-3.0-only
"""Upload only the original RAM monitor and Pico boot reader; Linux comes from SD."""
import argparse
import binascii
from datetime import datetime
import hashlib
import json
from pathlib import Path
import struct
import sys
import time

def main():
    p=argparse.ArgumentParser(__doc__)
    p.add_argument('mode',choices=['probe','boot'],nargs='?',default='probe')
    p.add_argument('--kit',type=Path,default=Path(__file__).resolve().parent)
    p.add_argument('--diag-port')
    p.add_argument('--downloader-port')
    p.add_argument('--dry-run',action='store_true')
    a=p.parse_args();root=a.kit.resolve()
    sys.path.insert(0,str(root))
    import SHADOW_MSM_BOOT as kit
    kit.verify_manifest(root)
    raw=(root/'pico-boot.bin').read_bytes()
    expected=json.loads((root/'pico-boot.json').read_text())
    if expected['entry']!=0x1100000 or not 0<len(raw)<=65536 or expected['size']!=len(raw) or \
       hashlib.sha256(raw).hexdigest()!=expected['sha256'] or \
       (binascii.crc32(raw)&0xffffffff)!=expected['crc32']:
        raise RuntimeError('RAM boot reader hash/range mismatch')
    monitor=(root/'armprg_stage0_monitor.bin').read_bytes()
    if len(monitor)!=105928 or hashlib.sha256(monitor).hexdigest()!= \
       '588e897f46a3d7dfe4f5f989bcc85ab3b4604b4f7ccacd5d802b53be226f4f52':
        raise RuntimeError('Resident monitor mismatch')
    print('RAM upload: original monitor at 00800000; boot reader at 01100000.')
    print('Kernel, DTB and BL1 will be READ FROM THE PICO SD CARD, not uploaded by PC.')
    print('Mode:',a.mode,'; original NAND and SD card are never written.')
    if a.dry_run: return
    logs=root/'logs';logs.mkdir(exist_ok=True)
    stamp=datetime.now().strftime('%Y%m%d_%H%M%S')
    port=kit.select_obvious_downloader(a.downloader_port)
    if not port:
        kit.switch_to_downloader(kit.select_normal_diag(a.diag_port),logs/('pico-switch-'+stamp+'.log'))
        time.sleep(2)
        port=kit.wait_for_downloader(a.downloader_port,30)
    with kit.open_stage0_port(port) as connection:
        kit.pbl_upload(connection,0x800000,monitor,'original RAM monitor')
        kit.pbl_upload(connection,0x1100000,raw,'Pico boot reader')
        response=kit.pbl_execute(connection,0x800000)
        if response and response!=b'\x02': raise RuntimeError('Unexpected GO reply: '+response.hex())
    # COM number can change after GO; retry opening only this modem's candidates.
    deadline=time.monotonic()+10;active=None
    while time.monotonic()<deadline:
        candidates=[x.device for x in kit.downloader_ports()]
        if port not in candidates:candidates.append(port)
        for name in candidates:
            try:
                with kit.open_stage0_port(name) as connection:
                    value=kit.stage0_command(connection,0x0c,struct.pack('<II',0x1100000,len(raw)))
                    if int(value,16)==expected['crc32']:active=name;break
            except (OSError,kit.serial.SerialException,RuntimeError,ValueError):pass
        if active:break
        time.sleep(0.1)
    if not active:raise RuntimeError('Verified RAM reader not found after GO; no boot requested')
    path=logs/('pico-'+a.mode+'-'+stamp+'.log')
    with kit.open_stage0_port(active) as connection,path.open('w',encoding='utf8') as log:
        def emit(text):
            print(text,end='',flush=True);log.write(text);log.flush()
        if a.mode=='probe':
            connection.reset_input_buffer()
            connection.write(kit.stage2_request(0x1100000,0,0,0));connection.flush()
            # Sector reads involve hundreds of CMD52 transactions. The generic
            # register helper's three-second deadline is inappropriate here.
            deadline=time.monotonic()+120;result=None
            while time.monotonic()<deadline:
                response=kit.read_frame(connection,timeout=0.5)
                if response is None:continue
                text=kit.extract_text(response)
                if kit.re.fullmatch(r'[0-9A-Fa-f]{8}',text):result=text;break
                emit(text)
            if result is None:raise RuntimeError('Pico SD probe timed out after 120 seconds')
            if int(result,16)!=0x50425031:raise RuntimeError('Pico boot probe failed: '+result)
            print('PASS: Pico SD sector transport, FAT32 and boot header. Ready for boot test.')
        else:
            kit.follow_linux(connection,0x1100000,0x50424f54,0,0,on_message=emit,
                             max_runtime=0,issue_boot_request=True)

if __name__=='__main__':
    try:main()
    except Exception as exc:raise SystemExit(str(exc))
