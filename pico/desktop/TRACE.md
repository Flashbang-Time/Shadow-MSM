# Linux desktop transport trace

The next fresh hardware boot timed out on DATA register 0x102, after 15 byte
transactions completed, rather than on COMMIT. The failed CMD52 argument was
0x8002047c; status 0x00400004 indicates the host command timeout. A later CMD5
returned zero and failed strict initialization. This rules out attributing all
failures specifically to whole-packet commit validation. The wire-level cause
is still unresolved.

This firmware retains the current desktop and incremental CRC implementation,
and includes opt-in framed USB diagnostics. RX fixes are described in
RX_FIX_README.md. Revision 4 adds digital TX pad readback (PAD_READBACK_README.md)
and revision 5 adds passive GP26 ADC capture (ADC_CAPTURE_README.md), without
changing clock, voltage or response deadline. Core 1 publishes approximate status snapshots and writes
events to a bounded 64-entry single-producer/single-consumer ring. Core 0 reads
the ring using C11 acquire/release ordering and formats USB packets. No USB
formatting occurs in a PIO interrupt handler. Lost events are counted.

Normal desktop viewers never request tracing and retain the existing packet
types. The capture client explicitly sends packet type 8 with `LINKTRACE1`.
While opted in, type 8 status/events interleave with display packets. The capture
client consumes the display stream and acknowledges PRESENT, keeping Pico
rasterization and USB video active, but does not display the pixels. It reports
USB framing errors separately. Tracing still perturbs timing and USB traffic;
compare results cautiously. Disconnecting exits trace mode.

## Run

1. Close the viewer and any older Pico capture process.
2. Flash `shadow_desktop_adc.uf2` to the Pico (GP26 connects to CMD for ADC capture).
3. In the existing desktop kit folder, extract the trace update ZIP. Run
   `TRACE_LINK.cmd` (defaults to COM3), or run:

   `py -3.9 link-trace/capture_link.py --port COM3 --log pico-link-trace.log`

   Capture waits indefinitely until Ctrl+C by default and appends to an existing
   log. An explicit `--seconds` limit is optional; boot preparation does not
   consume an automatic capture deadline.

4. After STATUS shows `firmware=LINK_TRACE_V1`, power-cycle ONLY the modem and
   boot the unchanged diagnostic Linux image with `BOOT_DESKTOP.cmd`.
5. After the application succeeds or fails, stop capture with Ctrl+C and retain
   `pico-link-trace.log`, `/tmp/desktop.log`, and `dmesg | tail -15`.
6. The UF2 also works with the normal viewer after capture exits. Trace is
   enabled only by the capture request, not by opening the normal viewer.

`QUEUED` means the TX PIO was enabled, not that the host accepted its reply.
`TX_DONE` means the PIO released CMD, also without implying host acceptance.
`LATE` reports rejection by the existing 24-clock deadline guard. `TX_ABORT`
records RX/TX program counters and elapsed CPU microseconds before recovery.
`RX_RECOVER` reports a stalled partial candidate discarded after 5 ms; the
current host's captured commands take approximately 120 us without such gaps.
Raw command frames and handler timings help distinguish CRC rejection,
receiver desynchronization, late launches and incomplete transmissions.

The snapshot PC values and counter fields are approximate asynchronous reads.
They are not a logic-analyzer clock measurement. Physical testing remains
required; no successful exchange is claimed for this trace build.
