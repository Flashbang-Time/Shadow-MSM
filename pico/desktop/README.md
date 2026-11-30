# Combined SDIO/display firmware

This RP2040 personality serves the Linux desktop, with the same three modem
connections as the verified echo test. It uses stock125MHz, low-only CMD drive,
no DAT pins, and no serial-terminal session timeout or response quota.

Core1 owns the PIO SDIO command/response engine. Its RX, guard and TX instruction
arrays are reused exactly from the hardware-tested echo personality. Core0 owns
USB, input, the retained-object renderer and dirty-tile generation. It has no
Hello World, Pi algorithm, hit testing or window-management code; those are in
the modem's Linux process under `desktop/desktop_model.c`.

From the repository root with the existing Arm GNU toolchain, Pico SDK1.5.1 and
its pinned TinyUSB submodule:

```sh
cmake -S pico/desktop -B build/desktop-pico -G Ninja -DPICO_SDK_PATH=/path/to/pico-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build/desktop-pico
```

On Windows an existing SDK `elf2uf2` can be supplied through
`-DSMD_ELF2UF2_EXECUTABLE=/path/to/elf2uf2.exe`. Output is
`build/desktop-pico/shadow_desktop.uf2`. Application stacks are explicitly
8192/4096 bytes; the largest recorded local renderer frame is1192 bytes.
All application state and queues are statically bounded. No full framebuffer
or application heap is allocated on the Pico.

Software tests (host C compiler and the viewer's existing Pillow dependency):

```sh
python desktop/run_tests.py --cc cc
# Or: python desktop/run_tests.py --zig /path/to/zig
```

The tests generate a three-frame preview stream. They exercise the actual
endpoint, queues, renderer and Linux desktop model and compare decoded pixels.
They do not emulate pad voltage, bus timing, USB hardware or Linux kernel MMIO.
The integrated firmware still requires its first physical desktop test.

For the matching Linux image, use the build documented in `kernel/README.md`
with `SHADOW_MSM_DESKTOP=1`; this excludes the old MMC host, includes the exclusive
command transport, and auto-starts the freestanding desktop process. The full
protocol is in `desktop/PROTOCOL.md`; ready-to-run instructions are in
`desktop/README.md`.
