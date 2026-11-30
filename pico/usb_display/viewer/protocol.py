# SPDX-License-Identifier: GPL-3.0-only
"""Bounded, little-endian Shadow-MSM USB display protocol v1."""
import struct
import zlib
from dataclasses import dataclass
from PIL import Image

MAGIC = b"SMSD"
HEADER = struct.Struct("<4sBBHIIII")
MAX_PAYLOAD = 1032
WIDTH, HEIGHT = 960, 540
HELLO, CLEAR, TILE, PRESENT, ACK, INPUT, RESYNC = range(1, 8)

@dataclass(frozen=True)
class Packet:
    kind: int
    sequence: int
    payload: bytes

class ProtocolError(ValueError):
    pass

def encode(kind, sequence, payload=b""):
    if len(payload) > MAX_PAYLOAD:
        raise ProtocolError("payload too large")
    prefix = struct.pack("<4sBBHIII", MAGIC, 1, kind, 0, sequence & 0xffffffff,
                         len(payload), zlib.crc32(payload))
    return prefix + struct.pack("<I", zlib.crc32(prefix)) + payload

class Parser:
    def __init__(self):
        self.buffer = bytearray()
        self.errors = 0

    def feed(self, data):
        # Process bounded slices, even if a caller supplies a huge chunk.
        packets = []
        for offset in range(0, len(data), 4096):
            self.buffer.extend(data[offset:offset + 4096])
            while True:
                pos = self.buffer.find(MAGIC)
                if pos < 0:
                    self.buffer[:] = self.buffer[-3:]
                    break
                if pos:
                    del self.buffer[:pos]
                if len(self.buffer) < HEADER.size:
                    break
                _, version, kind, flags, sequence, length, crc, hcrc = HEADER.unpack_from(self.buffer)
                if (version != 1 or flags or length > MAX_PAYLOAD or
                        zlib.crc32(self.buffer[:20]) != hcrc):
                    self.errors += 1
                    del self.buffer[0]
                    continue
                total = HEADER.size + length
                if len(self.buffer) < total:
                    break
                payload = bytes(self.buffer[HEADER.size:total])
                del self.buffer[:total]
                if zlib.crc32(payload) != crc:
                    self.errors += 1
                    continue
                packets.append(Packet(kind, sequence, payload))
        return packets

class DisplayState:
    """Apply finished pixels only; front changes atomically on PRESENT."""
    def __init__(self):
        self.front = Image.new("RGB", (WIDTH, HEIGHT), "black")
        self.back = None
        self.expected = None
        self.tiles = 0
        self.frame = self.device_ms = self.last_tiles = 0

    def invalidate(self):
        self.back = None
        self.expected = None
        self.tiles = 0

    def apply(self, packet):
        kind, seq, payload = packet.kind, packet.sequence, packet.payload
        if kind == HELLO:
            if len(payload) != 12:
                raise ProtocolError("bad HELLO length")
            width, height, tw, th, _ = struct.unpack("<HHHHI", payload)
            if (width, height, tw, th) != (WIDTH, HEIGHT, 32, 16):
                raise ProtocolError("unsupported canvas or tile size")
            self.back = Image.new("RGB", (WIDTH, HEIGHT), "black")
            self.expected = (seq + 1) & 0xffffffff
            self.tiles = 0
            return False
        if self.back is None:
            return False
        if seq != self.expected:
            raise ProtocolError("packet sequence gap")
        self.expected = (seq + 1) & 0xffffffff
        if kind == CLEAR:
            if len(payload) != 2:
                raise ProtocolError("bad CLEAR")
            color = Image.frombytes("RGB", (1, 1), payload, "raw", "BGR;16").getpixel((0, 0))
            self.back.paste(color, (0, 0, WIDTH, HEIGHT))
        elif kind == TILE:
            if len(payload) < 8:
                raise ProtocolError("short TILE")
            x, y, w, h = struct.unpack_from("<4H", payload)
            if not (0 < w <= 32 and 0 < h <= 16 and x + w <= WIDTH and y + h <= HEIGHT):
                raise ProtocolError("TILE outside canvas")
            if len(payload) != 8 + w * h * 2:
                raise ProtocolError("bad TILE pixel count")
            tile = Image.frombytes("RGB", (w, h), payload[8:], "raw", "BGR;16")
            self.back.paste(tile, (x, y))
            self.tiles += 1
        elif kind == PRESENT:
            if len(payload) != 12:
                raise ProtocolError("bad PRESENT")
            frame, device_ms, tiles = struct.unpack("<III", payload)
            if tiles != self.tiles:
                raise ProtocolError("frame tile count mismatch")
            self.front = self.back.copy()
            self.frame, self.device_ms, self.last_tiles = frame, device_ms, tiles
            self.tiles = 0
            return True
        else:
            raise ProtocolError("unexpected device packet")
        return False
