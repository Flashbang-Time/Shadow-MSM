# Revision 4: transmitted CMD pad readback

RX3 live retries now decode CMD0 and CMD5 and queue the expected R4 body
0x10300000, with no late reply or abort, while Linux still reports a mismatch.
The command-event log describes the intended reply and cannot establish that
the expected bits appeared electrically on CMD.

This build adds IN PINS to each existing TX bit loop, sampling GP3 after the
host CLK rising-edge wait. TX SM input autopush captures the first 32 bits and
an explicit PUSH captures the final 16. Its RX FIFO has four slots; only two
are needed per response and it is cleared before each transmission. No DMA,
additional GPIO, pull configuration, strong-high drive or clock change is added.
The low-only output and falling-edge output updates remain. TX uses 21 PIO
instructions instead of 18; RX+guard remains 32 on the other PIO block.

After transmission, core 1 publishes the expected and sampled 48-bit values
through the bounded existing event queue. The capture script reports TX_PAD,
bit errors and elapsed CPU time. Revision 4 capture accepts earlier revisions
too. Normal viewers do not request trace packets and keep the same interface.

This samples the Pico's digital input path, including synchronizer/PIO latency.
It cannot measure voltage, slew, ringing or prove what the modem sampled.
The extra IN instructions perturb execution by one PIO instruction per bit.
The output still changes after falling-edge waits; no analog inference should
be made from a perfect software model alone.

PIO cycle-model tests cover every R5 write-echo byte with an independent CRC,
exact output bits and captured pad words. R4 readback is checked at multiple
model periods, including an externally forced-low input that must be reported
as differing from the intended frame. Firmware build and trace decoder tests
pass. Hardware pad results are pending.

Flash shadow_desktop_padcheck.uf2 only. Keep the modem and its current Linux
image running, leave the viewer closed, then let the direct COM3 capture inspect
the existing retry loop. No modem reboot or extra wire is needed.
