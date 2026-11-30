# Physical CMD bias test: desktop scene upload completed

The user connected a passive divider, initially isolated from CMD, and measured
its unloaded junction as 2.43 V:

| Connection | Value |
| --- | --- |
| Pico 3V3(OUT), physical pin 36 -> junction X | 2.7 kohm |
| Junction X -> Pico GND, physical pin 38 | 8.2 kohm |
| Junction X, joined after measuring and powering both boards | Modem CMD / Pico GP3 / ADC0 GP26 |
| CLK / common ground | Existing GP2 / modem ground wiring |

The measured ADC reference was 3.23 V. Before adding the divider, three windows
of 2048 samples had maxima 3320, 3527 and 3301 (approximately 2.618, 2.781 and
2.603 V with that reference), with means approximately 0.234..0.240 V. Nine
digital response readbacks were all zero versus intended R4 3f10300000ff.

After connecting the bias, with Pico firmware revision 5 and the existing
OEM144 Linux image, direct COM3 capture recorded:

- 1304 response pad readbacks, all exactly matching the intended 48 bits.
- Zero USB parser CRC/header errors.
- No increase in bad command count during the recorded interval; late replies,
  TX aborts and lost trace events stayed zero.
- Desktop packet commit sequence reached 0x29 (41), followed by 258 reads of
  event-state register 0x110. In the Linux app this loop is entered only after
  the initial desktop scene has been submitted and acknowledged successfully.
- A clean 2048-sample ADC window, zero conversion errors/FIFO flags, elapsed
  4097 us. Raw minimum 43, maximum 3343, mean 2623.4: approximately 0.034 V,
  2.636 V and 2.069 V with the measured 3.23 V reference.

The complete recorded interval is approximately 12 seconds. Initialization had
already completed by capture start (ready=1). This proves working command and
response traffic and scene submission in this setup; it is not a sustained
reliability, throughput or graphics frame-rate benchmark. The user subsequently
confirmed operation in the normal viewer and supplied a physical screenshot
showing the 960x540 desktop, both application icons and an opened Hello World
window. This confirms initial scene rendering and application opening on the
hardware. Pi calculation, dragging and reconnect/soak tests are not yet recorded.
The viewer's idle presentation counter is not a rendered-animation benchmark.

The bias corrected the observed return-high failure without enabling Pico
pull-ups or strong-high drive. It does not establish modem 3.3 V tolerance or
prove the exact cause/encoding of the modem's internal pull configuration.
Do not generalize the observed command-high voltage into a pad rating.

The divider is a test fixture, not a regulated power supply or production level
translator. Keep the common ground and both devices powered during this test;
remove X before powering the modem off to avoid feeding it through CMD. A final
hardware interface should have suitable power sequencing and a documented
pull-up supply or proper level translation.

Local evidence: outputs/pico-adc-live.log, outputs/pico-adc-repeat.log and
outputs/pico-biased-live.log in the active workspace. No NAND operations or
physical modem storage writes were performed by the added transport.
