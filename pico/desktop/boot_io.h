/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_BOOT_IO_H
#define SHADOW_BOOT_IO_H
#include <stdint.h>
void boot_io_init(void);
void boot_io_poll(void);
uint8_t boot_io_access(uint32_t address, uint8_t write, uint8_t *value);
#endif
