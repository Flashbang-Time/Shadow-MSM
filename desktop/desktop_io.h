/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DESKTOP_IO_H
#define SHADOW_DESKTOP_IO_H
#include "desktop_protocol.h"
struct sd_queued {
    uint32_t generation;
    uint8_t size, sequence, data[SD_PACKET_MAX];
};
void desktop_io_init(void);
void desktop_io_session(void); /* SDIO core, on CMD0 */
uint8_t desktop_io_access(uint32_t address, uint8_t write, uint8_t *value);
int desktop_io_next(struct sd_queued *packet); /* renderer core */
void desktop_io_applied(const struct sd_queued *packet);
void desktop_io_presented(uint8_t sequence);
int desktop_io_event(const uint8_t data[12]); /* renderer core producer */
uint32_t desktop_io_event_losses(void);
#endif
