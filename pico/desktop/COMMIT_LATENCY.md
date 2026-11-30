# Commit-path candidate: incremental packet CRC

The first diagnostic Linux run reached `publish scene` and returned errno -110
on register 0x103 (GPU_COMMIT). This means initialization, identity, desktop
capability/version and at least the preceding byte writes succeeded on that
attempt. A later initialization returned -71 (protocol mismatch). The kernel's
captured CMD/status/response is still needed; these application logs do not
establish whether the commit request or its response failed on the wire.

The Pico previously scanned up to 64 packet bytes for CRC during COMMIT, before
arming its response PIO. This candidate calculates CRC incrementally during DATA
writes and performs only residue/shape checks at COMMIT. CRC protection, sequence
handling, queue backpressure and the existing wire format remain unchanged.
No clock, voltage, deadline guard, pin mapping or Linux image change is required.
Packet copying and duplicate comparison remain bounded by 64 bytes.

Software tests pass for maximum-length text, every single-byte corruption in
that packet (including CRC bytes), invalid fields with a valid CRC, partial
packet reset, session reset, backpressure, duplicate/conflicting commits, legacy
echo and exact viewer pixels. The Pico binary builds with SDK 1.5.1 at stock
125 MHz. No physical response-time measurement or successful desktop operation
is claimed for this candidate.

Before reflashing, preserve `cat /tmp/desktop.log` and `dmesg | tail -30` from
the failing boot. If trying the candidate, flash only its UF2 to the Pico, close
BOOTSEL, reconnect the viewer and let the Linux desktop retry. No modem kernel
update is needed. Preserve the new logs if it still fails.
