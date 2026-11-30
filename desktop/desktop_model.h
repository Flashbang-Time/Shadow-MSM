/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DESKTOP_MODEL_H
#define SHADOW_DESKTOP_MODEL_H
#include "desktop_protocol.h"
typedef int (*sd_send_fn)(void *context, uint8_t *packet, size_t size);
struct sd_window {
    int16_t x, y;
    uint8_t open;
};
struct sd_desktop {
    struct sd_window windows[2];
    int8_t selected, focus, drag;
    int16_t drag_x, drag_y;
    uint8_t menu;
    uint32_t calculations;
    char pi[24];
};
void sd_desktop_init(struct sd_desktop *desktop);
int sd_desktop_publish(struct sd_desktop *, sd_send_fn, void *);
int sd_desktop_input(struct sd_desktop *, const uint8_t event[12], sd_send_fn, void *);
void sd_calculate_pi(char out[24]);
#endif
