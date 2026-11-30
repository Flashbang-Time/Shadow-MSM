// SPDX-License-Identifier: GPL-3.0-only
#include "shadow_link.h"
void shadow_link_reset(struct shadow_link *link) { *link = (struct shadow_link){0}; }
static uint8_t read_register(const struct shadow_link *s, uint32_t address)
{
    if (address >= SL_INPUT0 && address <= SL_INPUT3)
        return (uint8_t)(s->staging >> (8U * (address - SL_INPUT0)));
    if (address >= SL_OUTPUT0 && address <= SL_OUTPUT3)
        return (uint8_t)(s->output >> (8U * (address - SL_OUTPUT0)));
    switch (address) {
    case SL_MAGIC0:
        return 'S';
    case SL_MAGIC1:
        return 'M';
    case SL_VERSION:
        return SHADOW_LINK_VERSION;
    case SL_CAPS:
        return SHADOW_LINK_CAP_ECHO32;
    case SL_COMMIT:
    case SL_ACK:
        return s->sequence;
    case SL_STATUS:
        return (uint8_t)((s->valid ? SHADOW_LINK_VALID : 0U) | s->error);
    default:
        return 0;
    }
}
uint8_t shadow_link_access(struct shadow_link *s, uint32_t address, uint8_t write, uint8_t raw,
                           uint8_t *value)
{
    if (!s || !value || write > 1U || raw > 1U || (raw && !write))
        return 0x08U;
    if (address < SHADOW_LINK_BASE || address > SL_RESET)
        return 0x01U;
    uint8_t input = *value;
    if (write) {
        if (address >= SL_INPUT0 && address <= SL_INPUT3) {
            unsigned byte = address - SL_INPUT0;
            s->staging =
                (s->staging & ~(UINT32_C(255) << (8U * byte))) | ((uint32_t)input << (8U * byte));
            s->mask |= (uint8_t)(1U << byte);
        } else if (address == SL_COMMIT) {
            if (s->valid && input == s->sequence && !s->mask) {
                s->error = 0; // Duplicate commit after a lost response.
            } else if (s->mask != 15U) {
                s->error = SHADOW_LINK_INCOMPLETE;
            } else if (s->valid && input == s->sequence && s->staging != s->last_input) {
                s->error = SHADOW_LINK_SEQUENCE;
            } else {
                s->last_input = s->staging;
                s->output = shadow_link_echo(s->staging);
                s->sequence = input;
                s->mask = s->error = 0;
                s->valid = 1;
            }
        } else if (address == SL_RESET && input == SHADOW_LINK_RESET) {
            shadow_link_reset(s);
        } else
            return 0x08U;
    }
    *value = write && !raw ? input : read_register(s, address);
    return 0;
}
