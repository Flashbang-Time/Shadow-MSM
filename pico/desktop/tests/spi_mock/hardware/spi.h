/* SPDX-License-Identifier: GPL-3.0-only */
#include <stddef.h>
#include <stdint.h>
typedef struct { unsigned unused; } spi_inst_t;
extern spi_inst_t *spi0;
unsigned spi_init(spi_inst_t *, unsigned);
unsigned spi_set_baudrate(spi_inst_t *, unsigned);
int spi_write_read_blocking(spi_inst_t *, const uint8_t *, uint8_t *, size_t);
int spi_write_blocking(spi_inst_t *, const uint8_t *, size_t);
int spi_read_blocking(spi_inst_t *, uint8_t, uint8_t *, size_t);
