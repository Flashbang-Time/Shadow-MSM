/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_LINK_H
#define SHADOW_LINK_H
#include <stdint.h>
#define SHADOW_LINK_BASE 0xf0U
#define SHADOW_LINK_VERSION 1U
#define SHADOW_LINK_CAP_ECHO32 1U
#define SHADOW_LINK_VALID 0x80U
#define SHADOW_LINK_INCOMPLETE 1U
#define SHADOW_LINK_SEQUENCE 2U
#define SHADOW_LINK_RESET 0xa5U
/* Function-0 vendor registers, little-endian words. One outstanding request. */
enum shadow_link_register {
    SL_MAGIC0 = 0xf0,
    SL_MAGIC1,
    SL_VERSION,
    SL_CAPS,
    SL_INPUT0,
    SL_INPUT1,
    SL_INPUT2,
    SL_INPUT3,
    SL_OUTPUT0,
    SL_OUTPUT1,
    SL_OUTPUT2,
    SL_OUTPUT3,
    SL_COMMIT,
    SL_ACK,
    SL_STATUS,
    SL_RESET
};
struct shadow_link {
    uint32_t staging, last_input, output;
    uint8_t mask, sequence, valid, error;
};
static inline uint32_t shadow_link_echo(uint32_t value)
{
    return ((value << 5) | (value >> 27)) ^ UINT32_C(0x62902040);
}
void shadow_link_reset(struct shadow_link *link);
/* Returns zero, or SDIO R5 flag byte ERROR (0x08) / OUT_OF_RANGE (0x01). */
uint8_t shadow_link_access(struct shadow_link *link, uint32_t address, uint8_t write, uint8_t raw,
                           uint8_t *value);
#endif
