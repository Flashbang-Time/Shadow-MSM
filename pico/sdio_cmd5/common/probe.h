// SPDX-License-Identifier: GPL-3.0-only
#ifndef SHADOW_CMD5_PROBE_H
#define SHADOW_CMD5_PROBE_H
#include <stdbool.h>
#include <stdint.h>
#define PROBE_RESPONSE_LIMIT 8U
#define PROBE_OCR UINT32_C(0x00300000)
struct probe_state {
    bool ready;
    uint32_t attempts;
};
struct probe_frame {
    uint32_t arg;
    uint8_t cmd;
    bool valid;
};
struct probe_frame probe_decode(uint32_t first, uint32_t tail);
uint8_t probe_crc7(uint32_t first, uint8_t last);
// This exact 48-bit comparison validates all query bits, including CRC7=0x2d
// and the end bit. It does not bypass CRC checking for arbitrary commands.
static inline bool probe_is_query(uint32_t first, uint32_t tail)
{
    return first == UINT32_C(0x45000000) && tail == UINT32_C(0x005b);
}
bool probe_response(const struct probe_state *state, struct probe_frame frame, uint32_t *ocr);
void probe_directions(uint32_t ocr, uint32_t words[2]);
#endif
