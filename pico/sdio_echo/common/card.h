// SPDX-License-Identifier: GPL-3.0-only
#ifndef SHADOW_ECHO_CARD_H
#define SHADOW_ECHO_CARD_H
#include "probe.h"
#include "shadow_link.h"
struct echo_card {
    struct shadow_link link;
    uint8_t ready, addressed, selected;
};
void echo_card_reset(struct echo_card *card);
/* Complete 48-bit wire response, first 32 bits and final 16 bits in low bits. */
bool echo_card_command(struct echo_card *card, struct probe_frame frame, uint32_t wire[2]);
void echo_card_query(const struct echo_card *card, uint32_t wire[2]);
#endif
