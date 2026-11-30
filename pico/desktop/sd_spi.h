/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_SD_SPI_H
#define SHADOW_SD_SPI_H
#include <stdint.h>
int boot_sd_init(uint32_t *sectors);
int boot_sd_read(uint32_t lba, uint8_t out[512]);
#endif
