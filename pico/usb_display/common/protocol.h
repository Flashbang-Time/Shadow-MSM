/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DISPLAY_PROTOCOL_H
#define SHADOW_DISPLAY_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#define SMD_WIDTH 960U
#define SMD_HEIGHT 540U
#define SMD_TILE_W 32U
#define SMD_TILE_H 16U
#define SMD_COLS ((SMD_WIDTH + SMD_TILE_W - 1U) / SMD_TILE_W)
#define SMD_ROWS ((SMD_HEIGHT + SMD_TILE_H - 1U) / SMD_TILE_H)
#define SMD_TILES (SMD_COLS * SMD_ROWS)
#define SMD_HEADER 24U
#define SMD_MAX_PAYLOAD (8U + SMD_TILE_W * SMD_TILE_H * 2U)
#define SMD_MAX_PACKET (SMD_HEADER + SMD_MAX_PAYLOAD)
enum smd_type {
    SMD_HELLO = 1,
    SMD_CLEAR = 2,
    SMD_TILE = 3,
    SMD_PRESENT = 4,
    SMD_ACK = 5,
    SMD_INPUT = 6,
    SMD_RESYNC = 7
};
struct smd_parser {
    uint8_t bytes[SMD_MAX_PACKET];
    size_t used;
    uint32_t errors;
};
typedef void (*smd_receive)(void *, uint8_t, uint32_t, const uint8_t *, uint32_t);
uint16_t smd_get16(const uint8_t *p);
uint32_t smd_get32(const uint8_t *p);
void smd_put16(uint8_t *p, uint16_t v);
void smd_put32(uint8_t *p, uint32_t v);
uint32_t smd_crc32(const void *data, size_t n);
size_t smd_packet(uint8_t *out, size_t capacity, uint8_t type, uint32_t seq, const void *payload,
                  uint32_t size);
/* Caller guarantees payload is unchanged since computing payload_crc. */
size_t smd_packet_cached_crc(uint8_t *out, size_t capacity, uint8_t type, uint32_t seq,
                             const void *payload, uint32_t size, uint32_t payload_crc);
/* One-byte incremental parser; callback payload lifetime ends on return. */
int smd_feed(struct smd_parser *, uint8_t, smd_receive, void *);
#endif
