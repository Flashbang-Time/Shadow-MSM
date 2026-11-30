// SPDX-License-Identifier: GPL-3.0-only
#include "card.h"
#include <assert.h>
#include <stdio.h>
static uint8_t reference_crc(uint32_t first, uint8_t last)
{
    uint32_t crc = 0;
    for (unsigned i = 0; i < 40; ++i) {
        uint32_t bit = i < 32 ? (first >> (31U - i)) & 1U : (last >> (39U - i)) & 1U;
        uint32_t feedback = (crc >> 6) ^ bit;
        crc = (crc << 1) & 127U;
        if (feedback)
            crc ^= 9U;
    }
    return (uint8_t)crc;
}
static uint32_t command(struct echo_card *c, uint8_t op, uint32_t arg)
{
    uint32_t wire[2];
    assert(echo_card_command(c, (struct probe_frame){.cmd = op, .arg = arg, .valid = true}, wire));
    assert((wire[0] >> 24) == op);
    assert((wire[1] & 1U) &&
           ((wire[1] >> 1) & 127U) == reference_crc(wire[0], (uint8_t)(wire[1] >> 8)));
    return (wire[0] << 8) | (wire[1] >> 8);
}
static uint8_t access(struct echo_card *c, unsigned address, uint8_t write, uint8_t raw,
                      uint8_t data)
{
    uint32_t arg = ((uint32_t)write << 31) | ((uint32_t)raw << 27) | (address << 9) | data;
    uint32_t body = command(c, 52, arg);
    assert(!(body & 0xcb00U));
    assert((body & 0x3000U) == 0x1000U);
    return (uint8_t)body;
}
static void input(struct echo_card *c, uint32_t word)
{
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t byte = (uint8_t)(word >> (8U * i));
        assert(access(c, SL_INPUT0 + i, 1, 0, byte) == byte); // RAW=0 echoes write data.
    }
}
static uint32_t output(struct echo_card *c)
{
    uint32_t word = 0;
    for (unsigned i = 0; i < 4; ++i)
        word |= (uint32_t)access(c, SL_OUTPUT0 + i, 0, 0, 0) << (8U * i);
    return word;
}
int main(void)
{
    struct echo_card c;
    uint32_t wire[2];
    echo_card_reset(&c);
    assert(!echo_card_command(
        &c, (struct probe_frame){.cmd = 52, .arg = SL_MAGIC0 << 9, .valid = true}, wire));
    assert(!echo_card_command(&c, (struct probe_frame){.cmd = 5, .arg = PROBE_OCR, .valid = false},
                              wire));
    assert(!c.ready);
    assert(echo_card_command(&c, (struct probe_frame){.cmd = 5, .arg = 0, .valid = true}, wire));
    assert(wire[0] == 0x3f103000U && wire[1] == 0x00ffU);
    assert(echo_card_command(&c, (struct probe_frame){.cmd = 5, .arg = PROBE_OCR, .valid = true},
                             wire));
    assert(wire[0] == 0x3f903000U && wire[1] == 0x00ffU);
    assert(command(&c, 3, 0) == 0x00010700U);
    assert(command(&c, 7, 0x00010000U) == 0x00000900U);
    assert(access(&c, SL_MAGIC0, 0, 0, 0) == 'S');
    assert(access(&c, SL_MAGIC1, 0, 0, 0) == 'M');
    assert(access(&c, SL_VERSION, 0, 0, 0) == 1);
    assert(access(&c, SL_CAPS, 0, 0, 0) == 1);
    const uint32_t words[] = {0, 0xffffffffU, 0x12345678U, 0xa55a6290U};
    const uint32_t answers[] = {0x62902040U, 0x9d6fdfbfU, 0x241aef42U, 0xc9dc7254U};
    for (unsigned i = 0; i < 4; ++i) {
        input(&c, words[i]);
        assert(access(&c, SL_COMMIT, 1, 0, (uint8_t)(i + 1)) == i + 1);
        assert(shadow_link_echo(words[i]) == answers[i]);
        assert(output(&c) == answers[i]);
        assert(access(&c, SL_ACK, 0, 0, 0) == i + 1);
        assert(access(&c, SL_STATUS, 0, 0, 0) == SHADOW_LINK_VALID);
    }
    uint32_t prior = output(&c);
    access(&c, SL_COMMIT, 1, 0, 4); // Lost-response retry, no duplicate processing.
    assert(output(&c) == prior && !c.link.error);
    input(&c, 0x55U);
    access(&c, SL_COMMIT, 1, 0, 4);
    assert(c.link.error == SHADOW_LINK_SEQUENCE && output(&c) == prior);
    access(&c, SL_COMMIT, 1, 0, 255);
    assert(c.link.sequence == 255 && !c.link.error);
    input(&c, 0xa5U);
    access(&c, SL_COMMIT, 1, 0, 0);
    assert(c.link.sequence == 0 && output(&c) == shadow_link_echo(0xa5U));
    assert(access(&c, SL_INPUT1, 1, 1, 0x33) == 0x33);
    access(&c, SL_COMMIT, 1, 0, 1);
    assert(c.link.error == SHADOW_LINK_INCOMPLETE);
    assert(command(&c, 52, (SL_MAGIC0 << 9) | 0x10000000U) & 0x0200U);
    assert(command(&c, 52, (0xefU << 9)) & 0x0100U);
    assert(command(&c, 52, (SL_MAGIC0 << 9) | 0x80000000U) & 0x0800U);
    assert(access(&c, SL_RESET, 1, 0, SHADOW_LINK_RESET) == SHADOW_LINK_RESET);
    assert(!c.link.valid && !c.link.mask && !c.link.error);
    assert(access(&c, SL_RESET, 1, 1, SHADOW_LINK_RESET) == 0);
    assert(!echo_card_command(&c, (struct probe_frame){.cmd = 0, .arg = 0, .valid = true}, wire));
    assert(!c.ready && !c.selected);
    puts("PASS: SDIO response CRCs, selection, HELLO, four ECHO32 rounds, write echo, RAW, "
         "retries, conflicts, partial commits, wrap, reset and R5 errors");
    return 0;
}
