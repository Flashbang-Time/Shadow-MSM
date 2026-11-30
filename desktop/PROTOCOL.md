# Desktop protocol v1

## Ownership and transport

MSM6290 Linux owns SDCC0 through `/dev/shadow-link`. It uses the hardware-tested
CMD0/5/3/7 selection sequence and command-only CMD52 in one-bit identification
mode. No DAT pin, CMD53, SDIO interrupt, DMA or native modem USB implementation
is required. The Pico remains responsive independently of USB DTR or a console
session. It is a minimal custom endpoint, not a generally enumerable SDIO card:
CCCR/CIS and ordinary Linux SDIO bus enumeration are not implemented.

Original function-0 vendor registers F0..FF and ECHO32 semantics remain intact.
Version is still 1; CAPS bit0 advertises ECHO32, bit1 the desktop stream.
Software must test capability bits rather than require an exact CAPS byte.

The ioctl ABI is in `shadow_link_uapi.h`: RESET (`0x5340`) initializes/selects
the endpoint and checks its identity. XFER (`0xC0705341`) is a fixed 112-byte
structure, with four u32 fields (address, count, flags, completed), then 96 bytes.
Flag1 writes; flag2 increments addresses. Each batch is serialized and bounded.
Access is restricted to F0..11F, one exclusive process, no user MMIO mapping.

The kernel follows the successful native initial-source/power sequence, then
selects the recovered AMSS MD/NS identification entry. It explicitly drains
ARM926 writes before a conservative 100us delay. Source registers are restored
on close. Command waits service the existing watchdog and have time/poll bounds.
No source-frequency/divider formula is used to claim a measured bus speed.

## Streaming registers

All values are bytes. Read/write defaults below use CMD52 RAW=0; RAW=1 writes
return the defined post-write readback. Original F0..FF RAW behavior is unchanged.

| Address | Meaning |
| --- | --- |
| 100 | Read stream version, 1 |
| 101 | Write A5 to reset packet staging/error; read error byte |
| 102 | Write the next staged byte; read staged length (0..64) |
| 103 | Write commit sequence; read most recently accepted sequence |
| 104 | Read most recently accepted sequence (queue acknowledgement) |
| 105 | Read bit0 queue has room, bit1 packet/staging error |
| 106 | Read most recently applied sequence (renderer fence) |
| 107 | Read low byte of endpoint session generation |
| 108 | Read most recently viewer-acknowledged sequence (presentation fence) |
| 110 | Read bit0 event available, bit7 overflow occurred |
| 111..11C | Read the current event's twelve bytes, stable until popped |
| 11D | Write current event sequence to pop; read next event sequence |
| 11E | Read current event sequence |

Write A5 to 11D while the event queue is empty to clear the overflow indicator.
A duplicate previous pop is harmless. On overflow, Linux cancels a drag and
drains the queue. USB disconnect generates button releases where possible.
Idle mouse motion remains local; drag motion is rate-limited, with keys and
buttons forwarded immediately. Event bytes match existing USB INPUT payloads:
kind/down u8, code u16, x/y signed16, then a u32 input serial (all little endian).

## Command packets

Packets have 1..62 content bytes followed by big-endian CRC16-CCITT (initial
FFFF, polynomial1021). The complete packet's CRC residue is zero. Maximum
size is 64. Linux checks queue room, resets staging, writes all bytes, commits
a sequence, and verifies the acknowledgement. It does not commit partial writes.

One sender has at most one outstanding commit. Identical duplicate sequence
and packet are acknowledged without replay; changed data with the same sequence
is an error. Eight complete packets may queue. Session generations invalidate
old queued work after CMD0. Cross-core SPSC queues use C11 acquire/release loads
and stores; no heap allocation or renderer work occurs in the SDIO IRQ handler.

| Opcode | Content layout, excluding CRC |
| --- | --- |
| 1 CLEAR | op u8, background RGB565 u16 |
| 2 GROUP | op,id,visible,z u8; x,y signed16; width,height u16 |
| 3 RECT | op,id,group,visible u8; x,y signed16; width,height,color u16 |
| 4 TEXT | op,id,group,visible u8; x,y signed16; color u16; scale u8; 0..48 ASCII bytes |
| 5 HIDE | op,id u8 |
| 6 FENCE | op u8 |

Multibyte content values are little endian. There are 48 objects and four
groups; text scales are 1..4. Groups clip their objects and establish z order.
Coordinates/dimensions are bounded before rasterization. Original 5x7 glyphs
are reused; lowercase maps to uppercase glyphs. There are no texture pools or
unbounded compression assumptions in this first version.

## Display synchronization

The Pico retains desired and front object scenes, not a pixel framebuffer.
Front state is frozen while sending one frame; changes accumulate a bounded
dirty tile map for the next frame. RGB565 pixels are rendered into a 32x16
tile buffer and carried by the existing CRC32-protected SMSD USB protocol.
Only completed PRESENT frames update the viewer. ACK/backpressure and a bounded
timeout recover display state without treating an attempted TX as reception.

DONE means model application, not physical scanout. PRESENTED means the viewer
acknowledged the corresponding frame. The current Linux apps require packet
queue acknowledgement; they do not equate it with visible presentation. Frame
rate depends on dirty area, rendering, USB and host scheduling and is unmeasured.
