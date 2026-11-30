/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DESKTOP_PROTOCOL_H
#define SHADOW_DESKTOP_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#define SD_CAP_DESKTOP 2U
#define SD_GPU_INFO 0x100U
#define SD_GPU_RESET 0x101U
#define SD_GPU_DATA 0x102U
#define SD_GPU_COMMIT 0x103U
#define SD_GPU_ACK 0x104U
#define SD_GPU_STATE 0x105U
#define SD_GPU_DONE 0x106U
#define SD_GPU_SESSION 0x107U
#define SD_GPU_PRESENTED 0x108U
#define SD_EVENT_STATE 0x110U
#define SD_EVENT_DATA 0x111U
#define SD_EVENT_POP 0x11dU
#define SD_EVENT_SEQ 0x11eU
#define SD_GPU_VERSION 1U
#define SD_PACKET_MAX 64U
#define SD_OBJECTS 48U
#define SD_GROUPS 4U
#define SD_TEXT_MAX 48U
enum sd_op { SD_CLEAR = 1, SD_GROUP = 2, SD_RECT = 3, SD_TEXT = 4, SD_HIDE = 5, SD_FENCE = 6 };
static inline uint16_t sd_get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static inline void sd_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
uint16_t sd_crc16(uint16_t crc, uint8_t value);
/* Appends big-endian CRC16; complete packet has CCITT residue zero. */
size_t sd_packet_finish(uint8_t packet[SD_PACKET_MAX], size_t size);
int sd_packet_valid(const uint8_t *packet, size_t size);
/* Shape only: payload size excludes CRC. Caller must validate CRC separately. */
int sd_packet_shape(const uint8_t *packet, size_t payload_size);
#endif
