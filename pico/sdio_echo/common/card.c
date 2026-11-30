// SPDX-License-Identifier: GPL-3.0-only
#include "card.h"
#ifdef SHADOW_DESKTOP
#include "desktop_io.h"
#endif
#ifdef SHADOW_PICO_BOOT
#include "boot_io.h"
#include "boot_storage.h"
#endif
static void response(uint8_t command, uint32_t body, uint32_t wire[2])
{
    wire[0] = ((uint32_t)command << 24) | (body >> 8);
    wire[1] = (body & 255U) << 8;
    // R1/R5/R6 carry CRC7 over the first five bytes.
    wire[1] |= (uint32_t)probe_crc7(wire[0], body & 255U) << 1 | 1U;
}
void echo_card_reset(struct echo_card *card) { *card = (struct echo_card){0}; }
void echo_card_query(const struct echo_card *card, uint32_t wire[2])
{
    uint32_t body = UINT32_C(0x10300000) | (card->ready ? UINT32_C(0x80000000) : 0U);
    wire[0] = UINT32_C(0x3f000000) | (body >> 8);
    wire[1] = ((body & 255U) << 8) | 255U;
}
bool echo_card_command(struct echo_card *c, struct probe_frame f, uint32_t wire[2])
{
    if (!f.valid)
        return false;
    if (f.cmd == 0 && f.arg == 0) {
        echo_card_reset(c);
#ifdef SHADOW_DESKTOP
        desktop_io_session();
#endif
        return false;
    }
    if (f.cmd == 5 && !(f.arg & UINT32_C(0xfe000000))) {
        uint32_t voltage = f.arg & UINT32_C(0xffffff);
        if (voltage && !(voltage & PROBE_OCR))
            return false;
        if (voltage)
            c->ready = 1;
        echo_card_query(c, wire);
        return true;
    }
    if (f.cmd == 3 && !f.arg && c->ready) {
        c->addressed = 1;
        response(3, UINT32_C(0x00010700), wire); // Fixed test RCA=1, STBY/ready.
        return true;
    }
    if (f.cmd == 7 && c->addressed && f.arg == UINT32_C(0x00010000)) {
        c->selected = 1;
        response(7, UINT32_C(0x00000900), wire); // TRAN/ready; no DAT busy phase.
        return true;
    }
    if (f.cmd == 52 && c->selected) {
        uint8_t value = (uint8_t)f.arg, flags = 0;
        uint8_t function = (uint8_t)((f.arg >> 28) & 7U);
        if (f.arg & UINT32_C(0x04000100))
            flags = 0x08U;
        else if (function)
            flags = 0x02U;
        else {
#ifdef SHADOW_DESKTOP
            uint32_t address=(f.arg>>9)&0x1ffffU;
            if(address>=SD_GPU_INFO) {
#ifdef SHADOW_PICO_BOOT
                if (address >= SB_BASE) {
                    flags=boot_io_access(address,(uint8_t)(f.arg>>31),&value);
                    if (!flags && (f.arg & UINT32_C(0x88000000)) == UINT32_C(0x88000000))
                        flags=boot_io_access(address,0,&value);
                } else {
#endif
                flags=desktop_io_access(address,(uint8_t)(f.arg>>31),&value);
                if(!flags && (f.arg&UINT32_C(0x80000000)) && (f.arg&UINT32_C(0x08000000)))
                    flags=desktop_io_access(address,0,&value);
#ifdef SHADOW_PICO_BOOT
                }
#endif
            } else {
#endif
            flags = shadow_link_access(&c->link, (f.arg >> 9) & 0x1ffffU, (uint8_t)(f.arg >> 31),
                                       (uint8_t)((f.arg >> 27) & 1U), &value);
#ifdef SHADOW_DESKTOP
                if(!flags && !(f.arg>>31) && address==SL_CAPS)value|=SD_CAP_DESKTOP;
            }
#endif
        }
        response(52, ((uint32_t)(flags | 0x10U) << 8) | value, wire); // CMD state.
        return true;
    }
    return false;
}
