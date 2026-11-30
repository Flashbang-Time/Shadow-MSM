# OEM source-clock diagnostic

## Confirmed physical observations

Both baseline and divider-255 Pico rev2 captures recorded 8589 rising edges
in a nominal 524.288 us finite GPIO sample window, `stall=0`, edge intervals
3..5 samples at 16 ns/sample. CMD0/CMD5 decoded correctly; the return frame
did not match `3f10300000ff`, and the modem read a zero body. The second host
log identifies probe CRC `5B61FCE0`, with MCI_CLOCK readback `0x000091ff` after
writing it from `0x00009113`. MD/NS readbacks stayed `0002fff0/fff20114`.

Changing that low byte did not change the captured CLK activity in these tests.
This disproves the current calculation as a usable wire-frequency estimate;
it does not establish the cause of response corruption or an analog voltage fault.

## Static OEM evidence

Read-only input: extracted AMSS ELF `SOURCEMBN_164_2052.bin`, 16073974 bytes,
SHA256 `a57b673025a47c0f7181ce4b20db251849f3774e328d35e061b5a4d927fa33d2`.
No OEM image is included in this source or uploaded to the public repository.

ELF PT_LOAD covering the table: file `0x005c0000`, VA `0x00759000`;
file-to-VA delta `0x00199000`. Table base VA `0x00f374d8`, file `0x00d9e4d8`.
Entries have a 24-byte stride, confirmed by Thumb consumer `0x00226208`.

| Field | Offset | Entry 1 | Entry 5 |
| --- | --- | --- | --- |
| Source selector byte | +0 | 0 | 4 |
| MD word | +4 | `0001ffcf` | `0002fff0` |
| NS word | +8 | `ffd00100` | `fff20114` |
| Clock-off NS word | +12 | `00000008` | `00000008` |
| Rate label | +16 | 400 | 16000 |
| Trailing word | +20 | 0 | 0 |

The two entries start at file `0x00d9e4f0` and `0x00d9e550` respectively.
Rate units of kHz are inferred from the table and its users, not independently
measured. The latter pair is exactly the existing native/Linux source setup.

Consumer evidence:

- Thumb `0x00226230..0x00226238`: index multiplied by 24; literal at
  `0x0022653c` points to table `0x00f374d8`.
- `0x0022624c..0x00226258`: reads entry +4/+8 and writes base +0x34/+0x38;
  base literal `0x00226544` is `0xfad000c0`, hence virtual clock offsets
  `0xf4/0xf8`. Existing Shadow-MSM mapping supplies physical clock base
  `0x80000000`; no new MMIO mapping is inferred for this experiment.
- Function queries clock ID `0x4b`, disables it if running, calls the existing
  delay helper with `0x64`, writes MD then NS, and re-enables if previously on.
  It manages upstream source requests separately; this test deliberately does
  not modify shared PLL/source enable state.
- Disable veneer `0x00439bcc` targets `0x0075ba47` (Thumb).
  Clock-ID-0x4b dispatch at `0x0075c036` updates gate base +4 using
  `(old & 0x0003feff) + 0x100`, setting gate bit 8.
- Enable veneer `0x00439bd8` targets `0x0075adb1`; dispatch `0x0075b32a`
  updates the same gate register using `old & 0x0003feff`, clearing bit 8.
  It then writes the selected entry's NS word at +0xf8.

The experiment preserves the existing mapping, toggles only gate bit 8 while
preserving all unrelated bits (including interface bit 7), and reuses only the
recovered MD/NS words. It does not assign new meanings to unknown bits.

For architectural comparison only, Google's historical MSM7X00A driver changes
the upstream rate with `clk_set_rate(host->clk, ios->clock)` and uses MCI_CLOCK
for enable/width/flow/feedback controls:
https://android.googlesource.com/kernel/msm/+/f5335159eed416b26b7c8a5a4e8820f97dc1ad19/drivers/mmc/host/msm_sdcc.c
This is supporting precedent, not proof of MSM6290 register compatibility.

## Isolated compiled experiment

```sh
python baremetal/build.py --probe --mode sdio-echo --echo-oem-400k --prefix arm-none-eabi-
```

Output: `build/sdio-echo-oem400k`. Default builds and the Linux driver retain
their original behavior until this source configuration is physically verified.

The variant initializes normally, saves MD/NS and gate state, stops slot output
through the already-used MCI_CLOCK register, gates source bit 8, waits four
existing 32768 Hz timer ticks (about 122 us, with a bounded poll loop), writes
the OEM MD then NS, restores gate bit 8, waits again, verifies MD/NS readbacks,
and restores the original MCI_CLOCK word. It then performs the same strict
initialization, HELLO and four-round echo test. No relaxed response acceptance,
strong-high CMD drive, DAT output, NAND operation, or shared PLL write is added.

After shutdown on success or failure, it restores the previous source MD/NS
with the peripheral gated and restores gate bit 8. Each invocation saves fresh
state, so the same loaded image may be called again through the resident monitor.

Keep Pico rev2 for comparison. Its finite sampler should observe a much longer
CLK period if the recovered entry works; a nominal 400 kHz period corresponds
to about 156 samples. This is a prediction, not a claimed outcome. Check the
modem's exact responses and all four echo rounds as well as the Pico waveform.
Even a perfect waveform at the Pico is not proof of signal integrity at the host.

Hardware validation of this source-clock variant is pending.
