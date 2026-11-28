# SDCC response diagnostics v1

This change records controller state around the first 32 setup commands.
It changes no command flags, clock divisor, voltage mask, GPIO mux, timeout,
response acceptance decision, or storage operation. It adds console output
after the response registers have been captured and terminal flags acknowledged.
The extra reads and subsequent logging can affect inter-command timing.

The motivating capture reports `ok ... resp=00000000` for CMD52, CMD8, CMD55
and CMD1, although the attached Pico responder implements only CMD5. CMD5 also
returns zero instead of its intended OCR `10300000`. These logs do not identify
whether the cause is signal integrity, controller state or response handling.
The purpose of this patch is to expose those distinctions, not fix them by
changing command or voltage semantics.

## Captured values

The startup `diag-v1` line identifies the build, diagnostic limit, assumed
source frequency and readback of the existing MD, NS and clock gate registers.
`hz_calc_is_measurement=0` explicitly labels the frequency as a calculation.

Each selected command emits three lines sharing `diag#N CMDx`:

| Field | Capture point |
| --- | --- |
| `pre` | Status before disabling the command state machine and clearing flags. |
| `cleared` | Status readback after those writes, before writing the new argument/command. |
| `launched` | Status immediately after command-register readback. |
| `done` | Terminal or error status returned by the existing polling loop. |
| `ack` | Status readback after acknowledging that command's terminal flags. |
| `cmd_wr/rd` | Requested command-register value and immediate readback. Hardware may clear state bits as execution progresses. |
| `arg_wr/rd` | Requested argument and pre-launch argument-register readback. |
| `flags`, `want`, `err` | Linux command flags, expected completion mask and existing driver result. |
| `respcmd` | Raw response-command register, read before acknowledgement. No new index validation is imposed. |
| `resp` | All four raw response registers before acknowledgement, including on errors. These may contain stale values; printing them does not establish validity. |
| `clock`, `power`, `hz_calc` | Existing clock/power register readback and software-calculated clock rate. |

No console calls are added between command launch and response capture.
No new register addresses or undocumented bit meanings are introduced.
Status snapshots are separate reads, not atomic observations of the hardware.

The existing quiet-opcode policy excludes CMD13, CMD17 and CMD24 from these
snapshots. Existing driver messages remain available after the snapshot budget
is exhausted. `diag_limit=0` disables added snapshots. The runtime parameter is
normally available as `/sys/module/sdcc_shadow_msm/parameters/diag_limit` when
sysfs is enabled. Increasing it above the number already captured permits more
snapshots; it does not reset the counter. Default 32 needs no boot-argument change.

## Apply and rebuild

The download contains the complete updated `sdcc-shadow-msm.c` and two patches.
Use only the patch matching your tree:

* `shadow-msm-sdcc-diag.patch`: apply at the Shadow-MSM repository root. Changes
  `kernel/drivers/sdcc-shadow-msm.c`.
* `linux61-sdcc-diag.patch`: apply at the root of the already prepared Linux tree.
  Changes `drivers/clocksource/sdcc-shadow-msm.c`, matching this repository's
  staging script. This expects the original Shadow-MSM driver, not upstream Linux.

Run `git apply --check PATCH` before `git apply PATCH`. A mismatch means the
local source needs comparison; do not force the patch or replace unrelated code.
The complete source is also provided for inspection or staging through the
existing build script.

The repository's existing build entry point rebuilds the kernel, initramfs,
DTB and matching RAM launcher, then checks their memory bounds:

```sh
./kernel/build-k3765-probe.sh \
  /path/to/linux-v6.1 /path/to/busybox-1.36.1 \
  ./build/k3765-diag /path/to/bash-static-armel
```

Use the same existing toolchain, patched source trees and pinned inputs used
for the working image. The existing `Build K3765-Z probe kernel` workflow is
another build entry point. This package does not push changes or trigger it.

For an incremental build, stage the updated driver at the same path, rebuild
the existing configured kernel with `ARCH=arm CROSS_COMPILE=arm-linux-gnueabi-`,
and retain the existing artifact verification and launcher regeneration steps.
The RAM launcher contains Image fingerprints: an old launcher must not be
paired with a newly rebuilt Image. Keep each build's verified artifacts together.

## Hardware test

Keep the real card removed. First capture the diagnostic Linux boot with the
Pico running the existing input-only monitor (or with the Pico CMD wire
disconnected while both boards are powered off). This provides a no-responder
control. Then repeat with the existing v4 CMD5 responder and unchanged modem
image. Do not flash NAND; use the established RAM boot procedure and the rebuilt
matching artifact set.

Keep the startup `diag-v1` line and all three lines for the earliest CMD52,
CMD8 and CMD5. Compare:

* Do terminal flags remain set in `cleared` before a command starts?
* Do command and argument readbacks match their requested values?
* Does a no-responder control still produce response-complete with zero data?
* Does adding the responder change RESPCMD or any response word?

The v4 Pico analyzer overflowed under continuous Linux clocks in the previous
capture. Its `r4=0` cannot establish an absent response when loss counters are
nonzero. These host diagnostics do not rely on that analyzer being complete.

## Validation limits

This environment cannot access WSL (`Wsl/E_ACCESSDENIED`) and has no usable
Linux kernel build environment. No compiled kernel or new launcher is included.
Patch application and source-style checks are recorded in `VALIDATION.json`.
They are not substitutes for a Linux ARM build, artifact-bound checks or a
physical test. This diagnostic is untested on hardware.
