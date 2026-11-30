// SPDX-License-Identifier: GPL-3.0-only
#include "protocol.h"
#include <string.h>
uint16_t smd_get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
uint32_t smd_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
void smd_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
void smd_put32(uint8_t *p, uint32_t v)
{
    unsigned i;
    for (i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (i * 8));
}
uint32_t smd_crc32(const void *data, size_t n)
{
    static const uint32_t table[16] = {0,           0x1db71064U, 0x3b6e20c8U, 0x26d930acU,
                                       0x76dc4190U, 0x6b6b51f4U, 0x4db26158U, 0x5005713cU,
                                       0xedb88320U, 0xf00f9344U, 0xd6d6a3e8U, 0xcb61b38cU,
                                       0x9b64c2b0U, 0x86d3d2d4U, 0xa00ae278U, 0xbdbdf21cU};
    const uint8_t *p = data;
    uint32_t crc = 0xffffffffU;
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15U];
        crc = (crc >> 4) ^ table[crc & 15U];
    }
    return crc ^ 0xffffffffU;
}
size_t smd_packet_cached_crc(uint8_t *out, size_t capacity, uint8_t type, uint32_t seq,
                             const void *payload, uint32_t n, uint32_t payload_crc)
{
    if (!out || n > SMD_MAX_PAYLOAD || capacity < SMD_HEADER + n || (n && !payload))
        return 0;
    memcpy(out, "SMSD", 4);
    out[4] = 1;
    out[5] = type;
    smd_put16(out + 6, 0);
    smd_put32(out + 8, seq);
    smd_put32(out + 12, n);
    smd_put32(out + 16, payload_crc);
    smd_put32(out + 20, smd_crc32(out, 20));
    if (n)
        memmove(out + SMD_HEADER, payload, n);
    return SMD_HEADER + n;
}
size_t smd_packet(uint8_t *out, size_t capacity, uint8_t type, uint32_t seq, const void *payload,
                  uint32_t n)
{
    if (!out || n > SMD_MAX_PAYLOAD || capacity < SMD_HEADER + n || (n && !payload))
        return 0;
    return smd_packet_cached_crc(out, capacity, type, seq, payload, n, smd_crc32(payload, n));
}
int smd_feed(struct smd_parser *p, uint8_t byte, smd_receive cb, void *context)
{
    uint32_t n;
    if (!p || !cb)
        return -1;
    if (p->used >= sizeof(p->bytes))
        p->used = 0;
    p->bytes[p->used++] = byte;
    while (p->used >= 4U && memcmp(p->bytes, "SMSD", 4)) {
        memmove(p->bytes, p->bytes + 1, --p->used);
    }
    if (p->used < SMD_HEADER)
        return 0;
    n = smd_get32(p->bytes + 12);
    if (p->bytes[4] != 1 || smd_get16(p->bytes + 6) || n > SMD_MAX_PAYLOAD ||
        smd_crc32(p->bytes, 20) != smd_get32(p->bytes + 20)) {
        p->errors++;
        memmove(p->bytes, p->bytes + 1, --p->used);
        return -1;
    }
    if (p->used < SMD_HEADER + n)
        return 0;
    if (smd_crc32(p->bytes + SMD_HEADER, n) != smd_get32(p->bytes + 16)) {
        p->used = 0;
        p->errors++;
        return -1;
    }
    cb(context, p->bytes[5], smd_get32(p->bytes + 8), p->bytes + SMD_HEADER, n);
    p->used = 0;
    return 1;
}
