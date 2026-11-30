/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DESKTOP_TRACE_H
#define DESKTOP_TRACE_H
#include <stdint.h>
#define DESKTOP_TRACE_TYPE 8U
#define DESKTOP_TRACE_VERSION 0x00010002U
#define DESKTOP_TRACE_STATUS_WORDS 18U
#define DESKTOP_TRACE_EVENT_WORDS 9U
/* Core 0 consumer; core 1 is the sole producer. Snapshots are approximate. */
void desktop_sdio_status(uint32_t out[DESKTOP_TRACE_STATUS_WORDS]);
int desktop_sdio_event(uint32_t out[DESKTOP_TRACE_EVENT_WORDS]);
#endif
