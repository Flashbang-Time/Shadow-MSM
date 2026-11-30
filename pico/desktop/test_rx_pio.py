# SPDX-License-Identifier: GPL-3.0-only
"""Model the shipped PIO arrays; no pad/IRQ latency or hardware claim."""
import importlib.util
from pathlib import Path
import unittest

here=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('pio_model',here.parent/'sdio_cmd5/tests/pio_model.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
source=(here/'sdio_transport.c').read_text()

def capture(code,frame,idle_cmd=1,idle_clk=0,period=312):
    sm=m.SM(code)
    for _ in range(1000):sm.tick(idle_clk,idle_cmd)
    for bit in m.bits(bytes.fromhex(frame))+[1]*8:
        for cycle in range(period):sm.tick(int(cycle>=period//2),bit)
    return sm

class Recovery(unittest.TestCase):
    def test_live_four_bit_shift_reproduced_and_fixed(self):
        fixed=m.program('rx',source)
        previous=list(fixed);previous[7]=('jmp',['0'])
        def run(code,zeros):
            sm=m.SM(code)
            for bit in [0]*zeros+m.bits(bytes.fromhex('45000000005b'))+[0]*8:
                for cycle in range(312):sm.tick(int(cycle>=156),bit)
            return sm.rx
        # Exact bad raw frame observed on live COM3, not a guessed pattern.
        self.assertEqual(run(previous,1),[0x50000000,0x05b0])
        for zeros in range(33):
            self.assertEqual(run(fixed,zeros),[0x45000000,0x005b],zeros)

    def test_command_boundaries_after_clocked_low_idle(self):
        for frame in ('400000000095','45000000005b','748002047c45',
                      '74800206035d','7400020800dd'):
            data=bytes.fromhex(frame)
            expected=[int.from_bytes(data[:4],'big'),int.from_bytes(data[4:],'big')]
            for zeros in range(17):
                for period in (16,32,312,868):
                    with self.subTest(frame=frame,zeros=zeros,period=period):
                        sm=m.SM(m.program('rx',source))
                        for bit in [0]*zeros+m.bits(data)+[0]*8:
                            for cycle in range(period):sm.tick(int(cycle>=period//2),bit)
                        self.assertEqual(sm.rx,expected)

    def test_all_r5_output_bytes(self):
        # Independent bitwise CRC and wire-level output model, including 0x7c.
        for value in range(256):
            data=bytes((0x34,0,0,0x10,value))
            crc=0
            for byte in data:
                for bit in range(7,-1,-1):
                    feedback=((crc>>6)^(byte>>bit))&1
                    crc=((crc<<1)&127)^(9 if feedback else 0)
            frame=data+bytes(((crc<<1)|1,))
            wire=int.from_bytes(frame,'big')
            tx=m.SM(m.program('tx',source),autopush=32)
            tx.tx=[(~(wire>>16))&0xffffffff,((~wire)&65535)<<16]
            observed=[]
            for _ in range(56):
                for cycle in range(312):
                    tx.tick(int(cycle>=156),1-tx.direction)
                    if cycle==156:observed.append(1-tx.direction)
            self.assertEqual(observed[4:52],m.bits(frame),hex(value))
            self.assertEqual(tx.direction,0)
            self.assertEqual(tx.rx,[int.from_bytes(frame[:4],'big'),int.from_bytes(frame[4:],'big')])

    def test_r4_pad_readback_and_stuck_low_detection(self):
        frame=bytes.fromhex('3f10300000ff');wire=int.from_bytes(frame,'big')
        for period in (32,312,868):
            for stuck in (False,True):
                tx=m.SM(m.program('tx',source),autopush=32)
                tx.tx=[(~(wire>>16))&0xffffffff,((~wire)&65535)<<16]
                for _ in range(56):
                    for cycle in range(period):
                        tx.tick(int(cycle>=period//2),0 if stuck else 1-tx.direction)
                expected=[0,0] if stuck else [0x3f103000,0xff]
                self.assertEqual(tx.rx,expected)
                self.assertEqual(tx.direction,0)

    def test_original_wait_loses_first_cmd0_after_low_idle(self):
        frame='400000000095'
        old=capture(m.program('rx'),frame,idle_cmd=0)
        self.assertNotEqual(old.rx,[0x40000000,0x95])
        fixed=capture(m.program('rx',source),frame,idle_cmd=0)
        self.assertEqual(fixed.rx,[0x40000000,0x95])

    def test_all_initial_levels_and_identification_frames(self):
        for frame in ('400000000095','45000000005b','748002047c45',
                      '74800206035d','7400020800dd'):
            raw=bytes.fromhex(frame)
            expected=[int.from_bytes(raw[:4],'big'),int.from_bytes(raw[4:],'big')]
            for cmd in (0,1):
                for clk in (0,1):
                    for period in (16,32,312):
                        with self.subTest(frame=frame,cmd=cmd,clk=clk,period=period):
                            sm=capture(m.program('rx',source),frame,cmd,clk,period)
                            self.assertEqual(sm.rx,expected)
                            self.assertEqual(sm.direction,0)

    def test_instruction_memory_and_guard(self):
        self.assertEqual(len(m.program('rx',source))+len(m.program('guard',source)),32)
        self.assertLessEqual(len(m.program('tx',source)),32)
        self.assertEqual(m.program('guard',source),m.program('guard'))

    def test_reset_discards_partial_frame_before_next_command(self):
        sm=m.SM(m.program('rx',source))
        # A reset/power transition can leave an unfinished candidate in ISR.
        for bit in m.bits(bytes.fromhex('748002')):
            for cycle in range(312):sm.tick(int(cycle>=156),bit)
        self.assertNotEqual(sm.pc,0)
        # Model receiver_arm's SM restart, FIFO clear and explicit PC reset.
        sm=m.SM(m.program('rx',source))
        for _ in range(1000):sm.tick(0,0)
        for bit in m.bits(bytes.fromhex('400000000095'))+[1]*8:
            for cycle in range(312):sm.tick(int(cycle>=156),bit)
        self.assertEqual(sm.rx,[0x40000000,0x95])

if __name__=='__main__':unittest.main()
