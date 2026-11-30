# SPDX-License-Identifier: GPL-3.0-only
"""Cycle model of the actual instruction arrays; excludes pad/IRQ latency."""
from pathlib import Path
import re
import unittest

SOURCE = (Path(__file__).resolve().parents[1] / "firmware/main.c").read_text()
MONITOR = (Path(__file__).resolve().parents[1] / "firmware/wire_monitor.c").read_text()
REPLY = (Path(__file__).resolve().parents[2] / "sdio_echo/firmware/reply_capture.c").read_text()

def program(name, source=SOURCE):
    body = re.search(r"uint16_t " + name + r"\[\] = \{(.*?)\};", source, re.S)[1]
    result = []
    for op, args in re.findall(r"pio_encode_(\w+)\(([^)]*)\)", body):
        result.append((op, [x.strip() for x in args.split(",")]))
    return result

class SM:
    def __init__(self, code, autopush=0):
        self.code, self.pc = code, 0
        self.x = self.y = self.isr = self.osr = self.direction = 0
        self.rx, self.tx, self.flags = [], [], set()
        self.wait_irq = False
        self.autopush, self.in_count = autopush, 0

    def tick(self, clk, cmd):
        op, args = self.code[self.pc]
        next_pc = (self.pc + 1) % len(self.code)
        if op == "wait_gpio":
            level = clk if args[1] == "CLK" else cmd
            if level != (args[0] == "true"): return
        elif op == "wait_irq":
            flag = int(args[2])
            if flag not in self.flags: return
            self.flags.remove(flag)
        elif op == "jmp_pin":
            if cmd: next_pc = int(args[0])
        elif op == "jmp": next_pc = int(args[0])
        elif op == "jmp_x_dec":
            old = self.x
            self.x = (self.x - 1) & 0xffffffff
            if old: next_pc = int(args[0])
        elif op == "set":
            value = int(args[1])
            if args[0] == "pio_x": self.x = value
            elif args[0] == "pio_y": self.y = value
            elif args[0] == "pio_pindirs": self.direction = value
            else: raise AssertionError(args)
        elif op == "mov":
            assert args == ["pio_isr", "pio_y"]
            self.isr = self.y
        elif op == "in":
            width = int(args[1])
            value = cmd if width == 1 else (cmd << 1) | clk
            assert width in (1, 2)
            self.isr = ((self.isr << width) | value) & 0xffffffff
            self.in_count += width
            if self.autopush and self.in_count >= self.autopush:
                self.rx.append(self.isr); self.isr = self.in_count = 0
        elif op == "push":
            self.rx.append(self.isr); self.isr = self.in_count = 0
        elif op == "pull":
            if not self.tx: return
            self.osr = self.tx.pop(0)
        elif op == "out":
            if args == ["pio_x", "32"]:
                self.x, self.osr = self.osr, 0
            else:
                assert args == ["pio_pindirs", "1"]
                self.direction = self.osr >> 31
                self.osr = (self.osr << 1) & 0xffffffff
        elif op == "irq_set": self.flags.add(int(args[1]))
        elif op == "irq_clear": self.flags.discard(int(args[1]))
        elif op == "irq_wait":
            flag = int(args[1])
            if not self.wait_irq:
                self.flags.add(flag); self.wait_irq = True
            if flag in self.flags: return
            self.wait_irq = False
        else: raise AssertionError(op)
        self.pc = next_pc

def bits(data):
    return [(byte >> b) & 1 for byte in data for b in range(7, -1, -1)]

class Programs(unittest.TestCase):
    def test_capture_requires_idle_then_cmd_low(self):
        capture = SM(program("code", REPLY), autopush=32)
        capture.tx = [32767]
        for _ in range(100): capture.tick(0, 0)
        self.assertEqual(capture.pc, 0)
        for _ in range(100): capture.tick(1, 1)
        self.assertEqual(capture.pc, 1)
        self.assertEqual(capture.rx, [])
        self.assertEqual(capture.tx, [32767])
        for _ in range(40): capture.tick(0, 0)
        self.assertEqual(len(capture.rx), 1)
        self.assertEqual(capture.direction, 0)

    def test_finite_reply_capture(self):
        capture = SM(program("code", REPLY), autopush=32)
        capture.tx = [32767]
        expected, word = [], 0
        for cycle in range(70000):
            clk = (cycle // 4) & 1
            cmd = 1 if cycle == 0 else 0 if cycle == 1 else (cycle // 17) & 1
            if cycle >= 4 and cycle < 65540 and cycle % 2 == 0:
                word = ((word << 2) | (cmd << 1) | clk) & 0xffffffff
                if (cycle - 4) // 2 % 16 == 15:
                    expected.append(word)
                    word = 0
            capture.tick(clk, cmd)
        self.assertEqual(len(capture.rx), 2048)
        self.assertEqual(capture.rx, expected)
        self.assertEqual(capture.pc, 6)
        self.assertEqual(capture.direction, 0)

    def test_wire_monitor_last_bit(self):
        for period in (8, 16, 32, 312):
            monitor = SM(program("code", MONITOR), autopush=1)
            data = [1] * 5 + bits(bytes.fromhex("3f10300000ff"))
            for bit in data:
                for cycle in range(period):
                    monitor.tick(int(cycle >= period // 2), bit)
            self.assertEqual(monitor.rx, data)
            self.assertEqual(monitor.direction, 0)

    def test_fast_and_slow_clocks(self):
        # Stress uniform clocks down to eight system cycles per host clock.
        # This tests instruction scheduling, not electrical timing margins.
        for period in (8, 16, 32, 312):
            with self.subTest(period=period):
                rx = SM(program("rx"))
                for bit in [1] * 8 + bits(bytes.fromhex("45000000005b")) + [1] * 8:
                    for cycle in range(period):
                        rx.tick(int(cycle >= period // 2), bit)
                self.assertEqual(rx.rx, [0x45000000, 0x005b])
                tx = SM(program("tx"))
                tx.tx = [0xc0efcfff, 0xff000000]
                observed = []
                for _ in range(60):
                    for cycle in range(period):
                        tx.tick(int(cycle >= period // 2), 1)
                        if cycle == period // 2 - 1:
                            observed.append(1 - tx.direction)
                self.assertEqual(observed[4:52], bits(bytes.fromhex("3f10300000ff")))
                self.assertEqual(tx.direction, 0)

    def test_instruction_memory(self):
        self.assertEqual(len(program("rx")) + len(program("guard")), 32)
        self.assertLessEqual(len(program("tx")) + len(program("code", MONITOR)), 32)
        self.assertLessEqual(len(program("tx")) + len(program("code", REPLY)), 32)

    def test_rx_and_deadline(self):
        rx, guard = SM(program("rx")), SM(program("guard"))
        guard.flags = rx.flags
        frame = bytes.fromhex("45000000005b")
        prefix_clock = None
        for index, bit in enumerate([1] * 8 + bits(frame)):
            for cycle in range(312):
                clk = int(cycle >= 156)
                rx.tick(clk, bit); guard.tick(clk, bit)
                if 1 in rx.flags and prefix_clock is None:
                    prefix_clock = index
        self.assertEqual(prefix_clock, 8 + 31)
        self.assertEqual(rx.rx, [0x45000000, 0x005b])
        self.assertIn(0, rx.flags)
        self.assertNotIn(2, rx.flags)
        for _ in range(23):
            for cycle in range(312): guard.tick(int(cycle >= 156), 1)
        self.assertNotIn(2, rx.flags)
        for cycle in range(312): guard.tick(int(cycle >= 156), 1)
        self.assertIn(2, rx.flags)

    def test_tx_ready_r4(self):
        tx = SM(program("tx"))
        tx.tx = [0xc06fcfff, 0xff000000]
        observed = []
        for _ in range(55):
            for cycle in range(312):
                tx.tick(int(cycle >= 156), 1)
                if cycle == 155: observed.append(1 - tx.direction)
        expected = bits(bytes.fromhex("3f90300000ff"))
        self.assertEqual(observed[:4], [1] * 4)
        self.assertEqual(observed[4:52], expected)
        self.assertEqual(tx.direction, 0)
        self.assertIn(0, tx.flags)
        self.assertEqual(tx.tx, [])

if __name__ == "__main__": unittest.main()
