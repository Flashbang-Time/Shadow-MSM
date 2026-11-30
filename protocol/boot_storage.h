/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_BOOT_STORAGE_H
#define SHADOW_BOOT_STORAGE_H
#include <stdint.h>
#define SB_BASE 0x200U
#define SB_LBA 0x204U
#define SB_REQUEST 0x208U
#define SB_ACK 0x209U
#define SB_STATE 0x20aU
#define SB_ERROR 0x20bU
#define SB_CAPACITY 0x20cU
#define SB_CRC 0x210U
#define SB_DATA 0x400U
#define SB_READY 1U
#define SB_BUSY 2U
#define SB_FAILED 4U
static inline uint32_t sb_crc32(uint32_t crc, const uint8_t *p, unsigned n)
{
    while (n--) {
        crc ^= *p++;
        for (unsigned b = 0; b < 8; b++)
            crc = (crc >> 1) ^ ((0U - (crc & 1U)) & UINT32_C(0xedb88320));
    }
    return crc;
}
static inline uint32_t sb_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
#endif
