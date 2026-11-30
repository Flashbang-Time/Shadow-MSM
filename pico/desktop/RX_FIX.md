# Pico desktop RX recovery fix

The supplied hardware trace captured initialization and 49 responses before a
run of invalid command candidates. That run added no late responses, TX aborts
or lost events. It does not identify the first physical corruption. It does
show why an exclusively commit-CRC explanation was insufficient.

A reproducible software defect exists in RX start search: its first instruction
waited asynchronously for CMD=1 before it watched CLK. The modem can leave CMD
low with the slot powered down. When a command begins from that state, its zero
start bit does not release the wait. Its later direction/CRC bits can instead
trigger capture partway through a frame. Starting from that state, the old PIO
program fails to capture CMD0 in the cycle model.

The fix replaces that asynchronous wait with a jump into the clock-aligned
start-bit search. The remaining frame capture, TX response program, deadline
guard, voltages and clocks are unchanged. The firmware uses stock 125 MHz.

A partial candidate may also span a stopped host clock and consume a later
retry. A core-1 watchdog now discards partial candidates that remain incomplete
for 5 ms. It never resets the receiver while transmitting, while final-frame
IRQ is pending, or while simply waiting for a start bit. This is a recovery
policy for the captured identification-mode host, not a claim that generic SDIO
forbids longer mid-command clock pauses. RX recovery is logged when tracing.
Error tracing now records the beginning of each error run even when counters
already contain failures from an earlier session.

## Use

Flash `shadow_desktop_rx_fix.uf2` to the Pico. Keep the existing modem Linux
image, wiring and real-card-removed setup. For a controlled first test, leave
the new Pico firmware running, power-cycle only the modem, boot with the same
BOOT_DESKTOP.cmd and connect the normal USB viewer. No diagnostic capture is
required to try the desktop.

The included optional capture script understands trace revision 2, runs until
Ctrl+C by default and preserves the existing log. Replace its files only if
using capture again. Trace files do not replace files in the original boot
manifest. Do not select the modem COM port in the Pico viewer/capture script.

## Verification and limits

- The old PIO program fails a regression case with CMD low before CMD0; the new
  program captures the exact 48-bit CMD0 frame.
- The actual new instruction array captures CMD0/CMD5/CMD52 across all four
  initial CLK/CMD levels and model periods of 16, 32 and 312 system cycles.
- RX+guard still occupies exactly 32 PIO instructions. TX and guard instruction
  arrays are byte-for-byte equivalent to the prior model inputs.
- Partial-frame recovery tests cover idle waiting, successful completion,
  active TX, final IRQ exclusion, deadline boundaries and timer wrap.
- Firmware builds and framed trace decoder tests pass. These are software
  checks, not measurements of pads, interrupt latency or graphics performance.

The fix addresses demonstrated receiver state/recovery defects. Whether it
also removes the original transfer failure needs a physical test; electrical
errors or a different host-side problem are not excluded by this capture.
