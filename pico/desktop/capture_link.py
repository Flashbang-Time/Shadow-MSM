# SPDX-License-Identifier: GPL-3.0-only
"""Capture framed desktop transport diagnostics from the explicitly selected Pico."""
import argparse
from datetime import datetime
from pathlib import Path
import struct
import sys
import time

here=Path(__file__).resolve()
shared=here.parents[1]/'usb_display/viewer'
if shared.is_dir():sys.path.insert(0,str(shared))
for root in list(here.parents)[:3]:
    if (root/'vendor').is_dir():sys.path.insert(0,str(root/'vendor'))
from protocol import Parser, encode, ACK, PRESENT, RESYNC

TRACE=8
VERSION=0x10005
ACTIONS=('IGNORE','BAD','QUEUED','LATE','DONE','ABORT','RECOVER','PAD')

def describe(payload):
    if len(payload)<4:raise ValueError('short trace packet')
    kind=struct.unpack_from('<I',payload)[0]
    if kind==1:
        if len(payload)!=76:raise ValueError('bad status length')
        v,rx,bad,tx,done,late,abort,lost,busy,rpc,tpc,ri,ti,pins,rf,tf,ready,queued=struct.unpack_from('<18I',payload,4)
        if not 0x10001<=v<=VERSION:raise ValueError('unsupported trace version')
        return [f'STATUS firmware=LINK_TRACE_V1 revision={v&65535} rx={rx} bad={bad} tx={tx} done={done} '
                f'late={late} abort={abort} lost={lost} busy={busy} '
                f'rx_pc={rpc} tx_pc={tpc} irq={ri:02x}/{ti:02x} '
                f'clk={pins&1} cmd={(pins>>1)&1} fifo={rf}/{tf} ready={ready} queued={queued}']
    if kind==3:
        if len(payload)!=84:raise ValueError('bad ADC capture length')
        seq,status,count,low,high,total,errors,fcs,hz,elapsed,started,flags,*hist=struct.unpack_from('<20I',payload,4)
        if count>2048 or low>4095 or high>4095 or errors>count or sum(hist)!=count-errors:
            raise ValueError('invalid ADC capture statistics')
        mean=total/(count-errors) if count>errors else 0
        return [f'ADC_CAPTURE seq={seq} status={status} input=GP26/ADC0 samples={count} '
                f'min_raw={low} max_raw={high} mean_raw={mean:.1f} errors={errors} '
                f'fifo_flags={fcs:08x} adc_hz={hz} elapsed_us={elapsed} trigger_us={started} '
                f'prefix_irq={flags:02x}',
                f'ADC_ESTIMATE assumed_vref=3.300V min={low*3.3/4096:.3f}V '
                f'max={high*3.3/4096:.3f}V mean={mean*3.3/4096:.3f}V '
                f'histogram_raw_bins_512={hist}; not a calibrated voltage or overvoltage detector']
    if kind!=2 or (len(payload)-4)%36:raise ValueError('bad event packet')
    lines=[]
    for first,tail,body,irq,gap,work,launch,fast,action in struct.iter_unpack('<9I',payload[4:]):
        if action>=len(ACTIONS):raise ValueError('unknown event')
        if action==4:lines.append('TX_DONE CMD released; host acceptance unverified')
        elif action==5:lines.append(f'TX_ABORT tx_pc={first} rx_pc={tail} elapsed_us={body}')
        elif action==6:lines.append(f'RX_RECOVER relative_pc={first} irq={tail:02x} stalled_us={body}')
        elif action==7:
            expected=(body<<16)|(irq&65535)
            actual=(first<<16)|(tail&65535)
            errors=bin(expected^actual).count('1')
            lines.append(f'TX_PAD expected={expected:012x} actual={actual:012x} '
                         f'bit_errors={errors} elapsed_us={work} sample=rising_plus_PIO_latency')
        else:
            cmd=(first>>24)&63;arg=((first&0xffffff)<<8)|((tail>>8)&255)
            launch_text='-' if launch==0xffffffff else str(launch)
            lines.append(f'CMD{cmd} arg={arg:08x} {ACTIONS[action]} body={body:08x} '
                         f'raw={first:08x}{tail&65535:04x} irq={irq:02x} '
                         f'gap_us={gap} work_us={work} launch_us={launch_text} fast={fast}')
    return lines

def selftest():
    status=struct.pack('<19I',1,VERSION,2,0,1,1,0,0,0,0,1,17,0,0,3,0,2,0,0)
    event=struct.pack('<10I',2,0x74800204,0x7c01,0x107c,1,40,2,3,0,2)
    packets=encode(TRACE,1,status)+encode(TRACE,2,event)
    parser=Parser();decoded=[]
    for i in range(0,len(packets),7):
        for packet in parser.feed(packets[i:i+7]):decoded.extend(describe(packet.payload))
    assert not parser.errors and len(decoded)==2
    assert 'LINK_TRACE_V1' in decoded[0] and 'CMD52 arg=8002047c QUEUED' in decoded[1]
    recovery=struct.pack('<10I',2,18,0,5000,0,0,0,0,0,6)
    assert describe(recovery)==['RX_RECOVER relative_pc=18 irq=00 stalled_us=5000']
    pad=struct.pack('<10I',2,0x3f103000,0xff,0x3f103000,0xff,0,400,0,0,7)
    assert 'bit_errors=0' in describe(pad)[0]
    pad=struct.pack('<10I',2,0,0,0x3f103000,0xff,0,400,0,0,7)
    assert 'bit_errors=0 ' not in describe(pad)[0]
    analog=struct.pack('<21I',3,1,0,4,0,4095,7167,0,0,48000000,8,123,2,
                       1,0,1,0,1,0,0,1)
    described=describe(analog)
    assert 'max_raw=4095' in described[0] and '3.299V' in described[1]
    legacy=bytearray(status);struct.pack_into('<I',legacy,4,0x10001)
    assert 'revision=1' in describe(legacy)[0]
    bad=bytearray(encode(TRACE,3,event));bad[-1]^=1
    assert not parser.feed(bad) and parser.errors==1
    print('PASS: fragmented trace framing, status/event decoding and CRC rejection; no port opened')

def main():
    p=argparse.ArgumentParser(__doc__)
    p.add_argument('--port',help='Pico port, previously COM3; never the modem port')
    p.add_argument('--seconds',type=float,default=0,
                   help='optional time limit; 0 (default) captures until Ctrl+C')
    p.add_argument('--log',type=Path,default=Path('pico-link-trace.log'))
    p.add_argument('--selftest',action='store_true')
    args=p.parse_args()
    if args.selftest:selftest();return
    if not args.port:p.error('--port is required')
    if not 0<=args.seconds<=86400:p.error('--seconds must be between 0 and 86400; 0 means unlimited')
    import serial
    with args.log.open('a',encoding='utf8') as log:
        with serial.Serial(args.port,115200,timeout=0.1,write_timeout=2,
                           xonxoff=False,rtscts=False,dsrdtr=False) as port:
            port.dtr=True;port.reset_input_buffer()
            request=encode(TRACE,0,b'LINKTRACE1')
            if port.write(request)!=len(request):raise RuntimeError('short trace request')
            parser=Parser();start=time.monotonic();seen=False;warned=False
            print('Capture active until Ctrl+C (unless --seconds was specified). Existing log is preserved.',flush=True)
            log.write('\nPico desktop LINK_TRACE_V1 '+datetime.now().isoformat()+'\n');log.flush()
            try:
                while not args.seconds or time.monotonic()-start<args.seconds:
                    data=port.read(min(8192,max(1,port.in_waiting)))
                    for packet in parser.feed(data):
                        if packet.kind==PRESENT:
                            response=encode(ACK,0,struct.pack('<I',packet.sequence))
                            if port.write(response)!=len(response):raise RuntimeError('short ACK')
                        if packet.kind!=TRACE:continue
                        for line in describe(packet.payload):
                            seen=True;text=f'{time.monotonic()-start:8.3f} {line}'
                            print(text,flush=True);log.write(text+'\n')
                        log.flush()
                    if not seen and not warned and time.monotonic()-start>5:
                        print('Waiting for LINK_TRACE_V1 status; check trace UF2 and selected Pico port. Capture stays open.',flush=True)
                        warned=True
            except KeyboardInterrupt:pass
            finally:
                log.write(f'USB parser CRC/header errors: {parser.errors}\n')
    print('Saved '+str(args.log.resolve()))

if __name__=='__main__':
    main()
