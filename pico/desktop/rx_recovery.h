/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DESKTOP_RX_RECOVERY_H
#define DESKTOP_RX_RECOVERY_H
#include <stdbool.h>
#include <stdint.h>
/* Identification-mode recovery bound, not an SDIO protocol timing limit.
 * The captured host needs ~120 us for a 48-bit command. A partial frame must
 * not survive the host's timeout/power-cycle and consume its next command. */
#define DESKTOP_RX_STALL_US 5000U
struct desktop_rx_watch { uint32_t since; bool partial; };
static inline bool desktop_rx_stalled(struct desktop_rx_watch *watch,
                                      uint32_t now, unsigned relative_pc,
                                      bool transmitting, bool final_irq)
{
    /* Instructions 0..3 only seek the start bit; 4..25 have a candidate. */
    if (transmitting || final_irq || relative_pc < 4U || relative_pc > 25U) {
        watch->partial = false;
        return false;
    }
    if (!watch->partial) {
        watch->partial = true;
        watch->since = now;
        return false;
    }
    if ((uint32_t)(now-watch->since) < DESKTOP_RX_STALL_US)
        return false;
    watch->partial = false;
    return true;
}
#endif
