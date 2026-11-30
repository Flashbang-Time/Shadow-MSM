# Revision 5: passive CMD voltage capture on GP26 / ADC0

Connection: GP26 (ADC0/A0, Pico physical pin 31) to the existing CMD/GP3 signal.
CLK remains GP2, CMD transport remains GP3 and the shared ground remains in place.
GP26 is configured through SDK adc_gpio_init: no output, no digital input and
no pulls. This build adds no pull-up or strong-high CMD drive. Like GP3, GP26 is
not a 5 V-tolerant input; ADC clipping cannot establish an upper voltage bound.

The normal desktop protocol and current modem RAM image are retained. A trace
request arms one finite ADC FIFO/DMA capture. A host command's first-word PIO
IRQ starts conversion; no DMA setup occurs in that IRQ. The DMA writes 2048
16-bit samples to a fixed 4096-byte buffer. DMA IRQ0 on core 1 stops free running
conversion on completion. PIO IRQs retain higher priority. Analysis happens
outside interrupt handlers; results cross to core 0 with C11 release/acquire.

ADC divider is zero. The SDK documents a 96 ADC-clock-cycle conversion period;
at a reported 48 MHz ADC clock this predicts 500 ksample/s and a 4.096 ms window.
The result includes actual configured ADC-clock metadata, elapsed CPU time,
trigger IRQ flags, min/max/sum, conversion error count, FIFO flags and eight
512-code histogram bins. These rates/durations remain hardware-test targets.

Arm waiting is bounded to five seconds; converting DMA to 20 ms. A stuck ADC
ready check while preparing is bounded to one millisecond. Timeout results are
reported rather than treated as valid samples. The code uses one claimed DMA
channel, DMA IRQ0 on core 1, no heap and no modem register/clock changes.

USB trace kind 3 carries the statistics. Capture revision 5 accepts revisions
1..5, preserves existing logs and has no default time limit. Voltage estimates
are explicitly Vref=3.300 V assumptions, using raw*3.3/4096. They are not
calibrated voltage measurements. Noise/outliers, saturation, ADC error/FIFO
flags and histogram distribution must be examined before choosing an I/O rail.
The analog input adds load and cannot observe every sub-sample transient.

Flash shadow_desktop_adc.uf2 only. Keep the modem running and viewer closed,
then run direct capture. No modem reboot, extra supply or GPIO pull-up is needed.
The existing RX fixes and digital TX pad readback remain included.

Verification: firmware builds with SDK 1.5.1; native statistics tests pass for
min/max, error exclusion, histogram, maximum buffer sum, zero/invalid counts
and null input. Framed USB decoder tests accept the ADC result. These tests do
not establish the actual bus voltage; physical capture is still pending.
