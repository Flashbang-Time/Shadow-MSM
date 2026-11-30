// SPDX-License-Identifier: GPL-3.0-only
/* SD memory SPI only. Separate socket; NEVER wire this bus to the modem. */
#include "sd_spi.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"
#ifndef SHADOW_SD_RX
#define SHADOW_SD_RX 16
#define SHADOW_SD_CS 17
#define SHADOW_SD_SCK 18
#define SHADOW_SD_TX 19
#endif
static uint32_t capacity;
static bool block_addressed;
static uint8_t byte(uint8_t out)
{
    uint8_t in;
    spi_write_read_blocking(spi0, &out, &in, 1);
    return in;
}
static uint16_t crc16(uint16_t c, uint8_t b)
{
    c ^= (uint16_t)b << 8;
    for (unsigned i = 0; i < 8; i++) c = (uint16_t)((c << 1) ^ ((c & 0x8000) ? 0x1021 : 0));
    return c;
}
static void release(void) { gpio_put(SHADOW_SD_CS, 1); (void)byte(0xff); }
static int command(uint8_t op, uint32_t arg)
{
    release(); gpio_put(SHADOW_SD_CS, 0);
    uint32_t start = time_us_32();
    while (byte(0xff) != 0xff) if ((uint32_t)(time_us_32() - start) > 250000) return -1;
    uint8_t p[6] = {(uint8_t)(0x40 | op), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
                    (uint8_t)(arg >> 8), (uint8_t)arg, 0};
    uint8_t crc = 0;
    for (unsigned i = 0; i < 5; i++) for (unsigned b = 0; b < 8; b++) {
        unsigned feedback = ((crc >> 6) ^ (p[i] >> (7 - b))) & 1U;
        crc = (uint8_t)(((crc << 1) ^ (feedback ? 0x09 : 0)) & 0x7f);
    }
    p[5] = (uint8_t)((crc << 1) | 1);
    spi_write_blocking(spi0, p, sizeof(p));
    for (unsigned n = 0; n < 16; n++) { int r = byte(0xff); if (!(r & 0x80)) return r; }
    return -1;
}
static int data(uint8_t *out, unsigned count)
{
    uint32_t start = time_us_32();
    uint8_t token;
    do {
        token = byte(0xff);
        if ((uint32_t)(time_us_32() - start) > 250000) return -1;
    } while (token == 0xff);
    if (token != 0xfe) return -1;
    spi_read_blocking(spi0, 0xff, out, count);
    uint16_t received = (uint16_t)byte(0xff) << 8;
    received |= byte(0xff);
    uint16_t crc = 0;
    for (unsigned i = 0; i < count; i++) crc = crc16(crc, out[i]);
    return received == crc ? 0 : -1;
}
int boot_sd_init(uint32_t *sectors)
{
    capacity = 0; *sectors = 0;
    gpio_init(SHADOW_SD_CS); gpio_put(SHADOW_SD_CS, 1); gpio_set_dir(SHADOW_SD_CS, GPIO_OUT);
    spi_init(spi0, 400000);
    gpio_set_function(SHADOW_SD_RX, GPIO_FUNC_SPI);
    gpio_set_function(SHADOW_SD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(SHADOW_SD_TX, GPIO_FUNC_SPI);
    gpio_pull_up(SHADOW_SD_RX); /* Separate 3.3 V SD bus, NOT modem CMD. */
    sleep_ms(2);
    for (unsigned i = 0; i < 10; i++) (void)byte(0xff);
    if (command(0, 0) != 1) goto fail;
    int r = command(8, 0x1aa);
    bool v2 = r == 1;
    if (v2) {
        uint32_t v = 0; for (unsigned i = 0; i < 4; i++) v = (v << 8) | byte(0xff);
        if (v != 0x1aa) goto fail;
    } else if (r != 5) goto fail;
    uint32_t start = time_us_32();
    do {
        r = command(55, 0); if (r != 0 && r != 1) goto fail;
        r = command(41, v2 ? UINT32_C(0x40000000) : 0);
        if (r != 0 && r != 1) goto fail;
        if ((uint32_t)(time_us_32() - start) > 1500000) goto fail;
    } while (r);
    if (command(58, 0)) goto fail;
    uint32_t ocr = 0; for (unsigned i = 0; i < 4; i++) ocr = (ocr << 8) | byte(0xff);
    if (!(ocr & UINT32_C(0x80000000)) || !(ocr & UINT32_C(0x00300000))) goto fail;
    block_addressed = v2 && (ocr & UINT32_C(0x40000000));
    if ((!block_addressed && command(16, 512)) || command(59, 1)) goto fail;
    uint8_t csd[16];
    if (command(9, 0) || data(csd, 16)) goto fail;
    if ((csd[0] >> 6) == 1 && block_addressed) {
        uint32_t csize = ((uint32_t)(csd[7] & 63) << 16) | (uint32_t)csd[8] << 8 | csd[9];
        if (csize >= 0x3fffffU) goto fail; /* u32 sector count cannot represent 2 TiB. */
        capacity = (csize + 1) * 1024;
    } else if (!(csd[0] >> 6) && !block_addressed) {
        unsigned exponent = (csd[5] & 15) + ((csd[9] & 3) << 1 | csd[10] >> 7) + 2;
        uint32_t csize = ((uint32_t)(csd[6] & 3) << 10) | (uint32_t)csd[7] << 2 | csd[8] >> 6;
        if (exponent < 9 || exponent > 21) goto fail;
        capacity = (csize + 1) << (exponent - 9);
    } else goto fail;
    release(); spi_set_baudrate(spi0, 4000000); *sectors = capacity; return 0;
fail:
    release(); capacity = 0; return -1;
}
int boot_sd_read(uint32_t lba, uint8_t out[512])
{
    if (!capacity || lba >= capacity || (!block_addressed && lba > UINT32_MAX / 512U)) return -1;
    int result = command(17, block_addressed ? lba : lba * 512U);
    if (!result) result = data(out, 512);
    release(); return result ? -1 : 0;
}
