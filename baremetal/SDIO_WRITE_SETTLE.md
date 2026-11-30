# SDCC write-settling diagnostic

The latest OEM-clock run (probe CRC 6A8CE4A6) timed out on CMD0 with status
02400000. CMD5 was never attempted. The Pico rejected every candidate and
transmitted nothing. Its ~40 us final-16-bit gaps remain consistent with a
slower bus, but no independent waveform was captured: Pico rev3 armed that
capture only after a valid CMD0. This was a diagnostic blind spot.

## Host-side hypothesis

Historical Qualcomm MSM7X00A `msmsdcc_writel` explicitly waits three MCLK cycles
after register writes (plus integer microsecond rounding):
https://android.googlesource.com/kernel/msm/+/f5335159eed416b26b7c8a5a4e8820f97dc1ad19/drivers/mmc/host/msm_sdcc.c

Shadow-MSM's ARMv5 write-buffer drain orders MMIO operations, but provides no
minimum elapsed settling time between writes. At a newly slow source clock,
back-to-back COMMAND disable, CLEAR, ARGUMENT and COMMAND enable writes may
therefore be significant. This is a testable hypothesis, not an established
MSM6290 requirement or a confirmed explanation for the corrupt GPIO frames.

```sh
python baremetal/build.py --probe --mode sdio-echo --echo-oem-400k --echo-write-settle --prefix arm-none-eabi-
```

Output is isolated under `build/sdio-echo-oem400k-settle`. Only the diagnostic
probe changes; the generic driver and Linux behavior remain unchanged.

The new probe uses the same OEM source entry and restores it after shutdown.
Its write callback delays after each SDCC control-register write below FIFO,
including the direct slot-clock changes in the OEM diagnostic. Root clock,
watchdog and GPIO writes are not delayed by this callback. It reuses the
existing four-tick timer helper: depending on tick phase, about 91.5..122 us,
well over three cycles at an assumed 400 kHz. This deliberately conservative
interval is for diagnosis, not a throughput optimization or calibrated delay.

The helper has a one-million-poll limit and services the watchdog. If it
cannot observe timer progress, a sticky failure prevents successful return;
cleanup writes still execute without repeatedly waiting a million polls.
After each CMD0/CMD5 launch, logs report the argument and command-register
readbacks plus STATUS immediately before the write and after settling. These
snapshots distinguish a command that becomes active/completes from a control
write that appears not to launch it, without assuming meanings for unknown bits.
The original exact response, HELLO, sequence and four-echo checks remain required.

## Pico observer change

Pico rev4 arms its finite input-only capture after the first completed candidate,
even if CRC/end checks fail, as well as after valid CMD0. It then waits for CMD
high followed by CMD low. Consequently it no longer requires valid CMD0, but
it still needs candidate activity and a subsequent CMD transition. A glitch
can trigger it; the samples may show noise or idle behavior rather than a
complete host command. They must be interpreted alongside candidate `raw=`
and modem launch snapshots. `next_CMD_after_candidate` identifies this trigger.
Seven PIO instruction-model checks pass; unchanged CPU protocol validation
still rejects bad frames and never treats candidate count as real commands.

Both new targets compile with Wall/Wextra/Werror. They require physical testing;
neither bidirectional communication nor the write-settling hypothesis is verified.
No NAND operation, new hardware register, strong-high CMD drive, response bypass,
or external dependency is introduced.
