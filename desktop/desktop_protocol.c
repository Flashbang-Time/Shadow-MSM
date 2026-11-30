// SPDX-License-Identifier: GPL-3.0-only
#include "desktop_protocol.h"
uint16_t sd_crc16(uint16_t crc, uint8_t value)
{
    static const uint16_t t[16] = {0,      0x1021, 0x2042, 0x3063, 0x4084, 0x50a5, 0x60c6, 0x70e7,
                                   0x8108, 0x9129, 0xa14a, 0xb16b, 0xc18c, 0xd1ad, 0xe1ce, 0xf1ef};
    crc ^= (uint16_t)value << 8;
    crc = (uint16_t)((crc << 4) ^ t[crc >> 12]);
    return (uint16_t)((crc << 4) ^ t[crc >> 12]);
}
size_t sd_packet_finish(uint8_t p[SD_PACKET_MAX], size_t n)
{
    if (!p || !n || n > SD_PACKET_MAX - 2U)
        return 0;
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < n; i++)
        crc = sd_crc16(crc, p[i]);
    p[n++] = (uint8_t)(crc >> 8);
    p[n++] = (uint8_t)crc;
    return n;
}
int sd_packet_valid(const uint8_t *p, size_t n)
{
    if (!p || n < 3 || n > SD_PACKET_MAX)
        return 0;
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < n; i++)
        crc = sd_crc16(crc, p[i]);
    if (crc)
        return 0;
    return sd_packet_shape(p, n - 2);
}
int sd_packet_shape(const uint8_t *p, size_t n)
{
    if (!p || !n || n > SD_PACKET_MAX - 2U)
        return 0;
    switch (p[0]) {
    case SD_CLEAR:
        return n == 3;
    case SD_GROUP:
        return n == 12 && p[1] < SD_GROUPS && p[2] < 2 && p[3] < SD_GROUPS;
    case SD_RECT:
        return n == 14 && p[1] < SD_OBJECTS && p[2] < SD_GROUPS && p[3] < 2;
    case SD_TEXT:
        return n >= 11 && n <= 11 + SD_TEXT_MAX && p[1] < SD_OBJECTS && p[2] < SD_GROUPS &&
               p[3] < 2 && p[10] >= 1 && p[10] <= 4;
    case SD_HIDE:
        return n == 2 && p[1] < SD_OBJECTS;
    case SD_FENCE:
        return n == 1;
    default:
        return 0;
    }
}
