# Shadow Linux desktop v1

A small desktop with **Hello World** and **Pi Calculator**, running on the
MSM6290 under Linux. Linux owns application logic, window positions and input
handling; the Pico rasterizes the drawing objects and sends 960 x 540 pixels
to the PC USB viewer. The Pi calculation uses integer Machin arithmetic on
the modem, without floating point. The viewer displays pixels and forwards input.

## Run the complete kit

1. Keep the successful wiring: microSD electrical contact **5 / CLK -> GP2**,
   **3 / CMD -> GP3**, and **6 / GND -> Pico GND**. Remove the real card.
   Both boards use their normal separate USB power. No additional pins are needed.
2. Flash this kit's **shadow_desktop.uf2** to the Pico using BOOTSEL. This is
   the combined SDIO + USB display firmware; neither the old echo-only UF2 nor
   the old standalone USB display UF2 can run the complete desktop.
3. Close the Pico capture terminal so it releases COM3. Run **VERIFY_KIT.cmd**.
4. Physically power-cycle the modem to stock AMSS, then run **BOOT_DESKTOP.cmd**.
   It verifies the exact kernel and monitor, uploads to RAM and opens the existing
   Linux console. Keep that console open. The desktop starts automatically.
5. Run **OPEN_DESKTOP.cmd**, select the Pico port (previously COM3), and click
   **Connect**. The initial complete image can take a few seconds. The modem
   uses its own different COM port; do not select it in the display viewer.

Use the existing signed ZTE downloader driver. No new Pico driver is required.
If Python reports a missing Pillow installation, use your existing viewer
environment or run `py -3.9 -m pip install -r viewer/requirements.txt`.
Pyserial is supplied in `vendor/`. Python 3.9 with Tk is supported.

## Desktop controls

- Click an icon or taskbar label to open an app.
- Drag a title bar to move its window; click **X** to close it.
- In Pi Calculator, click **Calculate**, or press **Space** while it is focused.
- **H** opens Hello World, **P** opens Pi Calculator, **Esc** closes the focused window.
- The pointer is drawn locally by the Pico. Window dragging is intentionally
  limited to ten submitted motion updates per second on this CMD52 baseline.
- **Full refresh** requests a complete image after a display interruption.

**PREVIEW_DESKTOP.cmd** plays an offline recording from the actual C renderer.
It has no live input and does not execute Linux. Use **OPEN_DESKTOP.cmd** for
the real modem/Pico desktop.

## Linux console and recovery

The OEM USB shell remains available while the desktop runs. Useful commands:

```sh
cat /tmp/desktop.log
/usr/bin/shadow-desktop --selftest
dmesg | tail
```

The self-test checks the ARM executable's model, packet builder and integer Pi
without touching the Pico. Normal startup prints a connection message into
`/tmp/desktop.log`. The process retries when the Pico is absent and reconstructs
its desktop after a link reset. If the Pico USB port disappears, reconnect it
in the viewer separately. The window/app state is volatile.

If only the dark blue background and cursor appear, inspect `/tmp/desktop.log`
and `dmesg | tail -20`. The diagnostic update reports the failing stage and
hexadecimal negative Linux errno in the application log. Kernel `shadow-link:`
failures include the actual CMD number, argument, latched status and response
before controller cleanup. Identical failures are suppressed and kernel error
messages are rate limited. This is diagnostic instrumentation, not a verified
fix for a physical link failure; the Pico firmware and timing are unchanged.

The desktop image **does not contain the old MMC/SDCC probing driver** or the
MMC core (`CONFIG_MMC=n`). It uses an exclusive `/dev/shadow-link` command
transport: no card-rescan spam, guessed divider calculation, voltage probing,
or register dumps. It cannot mount a real card through that slot in this image.
Only the desktop process may own `/dev/shadow-link`; close it before using
another command client. The old storage source remains available for separate builds.

No modem NAND operation is implemented. The kernel, applications and filesystem
are RAM-resident; only flashing the Pico changes its own firmware. Power-cycle
the modem to return to its original firmware.

## Build and validation

The kit includes full application/driver sources under `source/`. Kernel source
is based on Linux v6.1; the build script fetches pinned BusyBox/Bash inputs and
verifies hashes. CI builds the kernel and runs the ARM desktop executable under
QEMU. The Windows boot launcher independently pins Image/BL1/DTB/monitor sizes,
SHA256 and CRC values and checks the kernel's runtime-to-monitor RAM guard.

Native desktop tests exercise the Linux model through the actual CMD52 endpoint,
command/event queues and C renderer, then decode its recording through the real
USB viewer and compare pixels. The original ECHO32 regression tests also pass.
See **VALIDATION.md** for evidence and limits and **DESKTOP_PROTOCOL.md** for the API.

The earlier bare-metal CMD52 exchange was verified on the physical hardware.
**This combined Linux desktop has not yet been physically tested.** No frame-rate,
throughput, or long-term reliability result is claimed for it.
