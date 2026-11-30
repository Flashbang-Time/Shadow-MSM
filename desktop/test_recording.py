# SPDX-License-Identifier: GPL-3.0-only
"""Decode the C-generated desktop stream through the real USB viewer model."""
import argparse
from pathlib import Path
import sys
from PIL import Image
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'pico/usb_display/viewer'))
from protocol import Parser,DisplayState
parser=argparse.ArgumentParser(__doc__)
parser.add_argument('--directory',type=Path,default=root/'build/desktop-tests')
parser.add_argument('--png',type=Path)
args=parser.parse_args()
decoder=Parser();display=DisplayState();frames=0
with (args.directory/'desktop.smusb').open('rb') as stream:
    while True:
        data=stream.read(4093)
        if not data:break
        for packet in decoder.feed(data):
            if display.apply(packet):frames+=1
raw=(args.directory/'desktop.rgb565').read_bytes()
expected=Image.frombytes('RGB',(960,540),raw,'raw','BGR;16')
assert frames==3 and decoder.errors==0,(frames,decoder.errors)
assert display.front.tobytes()==expected.tobytes(),'Viewer pixels differ from actual C renderer'
if args.png:
    args.png.parent.mkdir(parents=True,exist_ok=True);display.front.save(args.png)
print('PASS: 3 desktop frames, fragmented USB decoding, zero CRC errors, exact final image')
