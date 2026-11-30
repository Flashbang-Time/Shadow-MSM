# Pico microSD boot: first hardware test

The desktop layout is updated on Linux. The normal desktop firmware remains
usable. `pico_sd_boot.uf2` is a separate experimental firmware that adds a
read-only SPI SD reader while preserving the existing CLK/CMD display link.
Neither a successful SD read nor a Linux boot through this new reader has yet
been demonstrated on physical hardware.

## Two distinct buses

Keep the working modem CLK -> GP2, CMD -> GP3 and common ground, including
the measured 2.7k/8.2k CMD bias fixture. GP26 remains the CMD voltage probe.
Disconnect the bias junction before removing modem power.

Use a **separate microSD socket or adapter**, powered by the Pico's 3.3 V rail:

| microSD electrical contact | Signal in SPI mode | Pico GPIO | Pico physical pin |
|---|---|---|---|
| 2 | DAT3 / chip select | GP17 | 22 |
| 3 | CMD / MOSI | GP19 | 25 |
| 4 | VDD | 3V3 OUT | 36 |
| 5 | CLK | GP18 | 24 |
| 6 | VSS | GND | 23 |
| 7 | DAT0 / MISO | GP16 | 21 |

Contacts 1 and 8 are not used for SPI data. Use the electrical contact numbers,
not a guessed left-to-right view of the socket. Never join this SPI bus to
the modem's native slot bus, and never connect 5 V to the card. A bare socket
needs suitable local supply decoupling; short wiring is strongly preferred.
This code targets a 3.3 V socket, not an unknown level-shifting 5 V module.

Pin functions are from the official
[Pico pinout](https://pip-assets.raspberrypi.com/categories/610-raspberry-pi-pico/documents/RP-008309-DS-1-Pico-R3-A4-Pinout.pdf).
The SD command and CRC behavior follows the
[SD Association physical layer specification](https://www.sdcard.org/cms/wp-content/themes/sdcard-org/dl.php?f=Part1_Physical_Layer_Simplified_Specification_Ver5.10.pdf).

## Test sequence

1. Apply the desktop update to the existing kit. Run `MAKE_PICO_SD_IMAGE.cmd`.
   It checks Image/DTB/BL1 against the kit's pinned payload hashes and creates
   `SHADOW.BIN`. It does not format or write a card.
2. Copy `SHADOW.BIN` to the **root of a FAT32 card**, then safely eject it.
   Existing card contents can remain. FAT16, exFAT, GPT and long-name lookup
   are not implemented in this first boot reader. An 8 GB card is supported
   by the SDHC addressing implementation; physical compatibility is untested.
3. With the added SPI wiring, flash **only `pico_sd_boot.uf2`** to the Pico.
   Insert the card before the Pico starts; restart the Pico after changing it.
   Start the normal viewer on COM3 if desired. It is not required for boot reads.
4. Power up the modem with the working link and bias connected. Close any
   existing modem console and run `PROBE_PICO_SD.cmd`. Only the original
   resident monitor and an approximately 9 KiB reader are uploaded to modem
   RAM through USB. The reader fetches card sectors over CMD52, finds the FAT32
   file, validates its boot header and reports `PICO_BOOT PROBE PASS`.
   Logs are saved under the kit's `logs` folder. The probe allows 120 seconds.
5. After the probe passes, power-cycle the modem following the bias fixture's
   disconnection sequence and run `BOOT_FROM_PICO.cmd`. Image, DTB and the
   existing BL1 are then fetched from the card. Each component must pass CRC32
   before the existing BL1 receives control. Progress is printed every 8 KiB.
   The console has no automatic runtime cutoff; Ctrl+] detaches it.

For explicit modem ports, use `py -3.9 -S boot_pico.py probe --diag-port COMnn`
or `--downloader-port COMnn`. These are **modem** ports, never Pico COM3.

This is boot-image loading from the Pico-attached card. Linux still uses its
built-in RAM root filesystem. It does **not** yet expose the card as a Linux
block device, provide a persistent root filesystem or enable swap.

## Speed and validation limits

The existing native CMD52 link transfers one payload byte per command/response.
A multi-megabyte boot can therefore take tens of minutes or longer. No boot
time, sustained throughput or simultaneous video/SD benchmark is claimed.
The short probe reports transferred sectors and 32768 Hz timer ticks for an
initial real measurement. Do not treat the source table's 144 label as a
measured wire frequency. Bulk DAT0/CMD53 is a separate future transport task.

The SPI side requests 400 kHz initialization and 4 MHz reads at the stock
125 MHz Pico system clock. It uses CMD0/8/55/41/58/16/59/9/17, command CRC7,
data CRC16, single-block reads and bounded response/token waits. There are
no storage write commands. These sequences pass a software SPI card model;
electrical behavior and coexistence with the live CMD responder require testing.

PC-independent cold boot is not established. The stock downloader still needs
the initial RAM bootstrap over USB; original NAND is left unchanged.

## Protocol and RAM layout

Function-zero vendor registers, little-endian multi-byte fields:

| Address | Access | Meaning |
|---|---|---|
| 0x200..203 | R | `BT`, version 1, read-only capability 1 |
| 0x204..207 | R/W | Requested 512-byte sector LBA |
| 0x208 | R/W | Commit sequence, nonzero; duplicate commits are idempotent |
| 0x209 | R | Completed sequence; zero while busy |
| 0x20a | R | 0 starting, 1 ready, 2 busy, 4 failed |
| 0x20b | R | 1 card initialization failed, 2 sector read/range failed |
| 0x20c..20f | R | Card capacity in sectors |
| 0x210..213 | R | CRC32 of completed sector |
| 0x400..5ff | R | Immutable completed 512-byte sector |

Core 1 serves the registers without SPI or filesystem work in the IRQ.
Core 0 performs one pending SD operation and publishes the immutable result
with release/acquire synchronization. Data reads while busy are rejected.
The initial card open happens once; read errors permit a later new sequence.

`SHADOW.BIN` starts with a 512-byte header (`SMPBOOT1`, version 1, three
ordered descriptors), CRC32 at byte 508. Payloads are sector-aligned with
independent size/CRC/address fields. The parser permits only Image at
0x00208000, DTB at 0x01f80000 and the existing BL1 at 0x01000000. Kernel runtime
end must remain <= 0x00780000. These CRCs detect corruption; this is not a
signed or authenticated boot format.

The reader lives at 0x01100000 in a link-time-limited 64 KiB window and uses
stack 0x01ff0000, distinct from BL1's stack. MMU and D-cache must be off;
the existing ARM926 entry code rejects either enabled state. The write buffer
is drained and I-cache invalidated before entering the existing BL1. Resident
monitor reservation 0x00800000..0x008fffff is never a payload destination.
