# Desktop validation

## Physical evidence already available

The prior native RAM-only probe passed four calculated ECHO32 rounds on the
real modem/Pico. Pico capture showed exact CMD5 query and R4 bits, period_samples
156..157 at nominal 16ns samples, and no sampler stalls. This established the
CMD52 return path with the recovered AMSS clock source plus write settling.
It did not establish operation under Linux, simultaneous USB graphics, or bulk SDIO.

## Checks for this implementation

- Pico SDK1.5.1 / Arm GNU13.2 builds the combined firmware with Wall/Wextra/Werror.
  It runs at stock125MHz. RX/guard/TX PIO instructions were compared exactly
  with the physical echo build; the desktop personality removes its diagnostic
  response/time limits and adds the stream registers.
- Pico has no application heap or full framebuffer. The renderer uses 48 objects,
  four groups, desired/front scenes, dirty maps and a 32x16 RGB565 tile. The
  largest recorded application stack frame is 1192 bytes (tile renderer).
  Core0/core1 stacks are explicitly reserved at8192/4096 bytes. Final ELF/map
  are included for precise section measurements.
- The native C test drives the actual command endpoint, command queues, GPU
  renderer and Linux desktop model. It checks CRC16, malformed packets, queue
  saturation, duplicate/conflicting commits, session invalidation, event FIFO
  overflow and idempotent pop, opening/dragging/closing, integer Pi and tile bounds.
- The original ECHO32 test suite passes without the desktop compile definition.
- The C-generated three-frame desktop stream passes fragmented decoding through
  the real Python viewer model with zero CRC errors and byte-exact final pixels.
  The supplied preview is from that renderer, not a hardware screenshot.
- CI compiles the Linux kernel and freestanding ARMv5 desktop app and runs that
  ARM executable's self-test under QEMU: Pi=3.141592653589, valid model packets.
  This tests software/ABI execution, not the MSM6290 hardware or RP2040 timing.
- CI validates kernel Image/DTB/BL1 and runtime RAM bounds. The desktop image's
  System.map contains the new transport and excludes old shadow_sdcc_init and
  mmc_rescan; CONFIG_MMC is disabled. Kernel/source hashes and runtime end are
  reported in ARTIFACTS.txt / BUILD_INFO.txt.
- The complete distribution has relative SHA256SUMS. The boot script pins the
  exact Image, rebuilt BL1, DTB and known resident monitor. Its dry run opens
  no port and performs no install, download-mode switch or hardware operation.

## Remaining hardware validation

The first integrated hardware attempt booted Linux, registered `/dev/shadow-link`
and started the desktop process. The viewer showed the Pico's default dark blue
background and local cursor; the process reported waiting for the link. This
does not establish successful Linux-to-Pico communication. A diagnostic update
adds application stage/errno logging and preserves failing controller command,
status and response before cleanup. It changes no transport timing or Pico code.

Successful integrated desktop operation remains unverified. First check Linux boot
and /tmp/desktop.log, then both icons, Calculate, dragging, close, keyboard,
USB reconnect/full refresh and repeated use. Record failures and timestamps
before changing clocks or timing. No throughput, frame-rate, DMA, interrupt,
four-bit mode or sustained-reliability result is claimed for this build.

The original NAND is not mapped or modified by the added transport. No agent
verification opened a serial port, invoked a driver installer or operated the
modem/Pico; physical flashing and booting remain user actions.
