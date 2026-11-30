/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DISPLAY_SCENE_H
#define SHADOW_DISPLAY_SCENE_H
#include "protocol.h"
struct smd_scene {
    uint32_t frame, inputs;
    uint16_t box_x, box_y, key;
    int16_t mouse_x, mouse_y;
    uint8_t buttons;
    char info[64];
};
void smd_scene_init(struct smd_scene *);
void smd_scene_info(struct smd_scene *);
void smd_scene_step(struct smd_scene *, uint8_t dirty[SMD_TILES]);
void smd_mark(uint8_t dirty[SMD_TILES], int x, int y, int w, int h);
uint16_t smd_pixel(const struct smd_scene *, unsigned x, unsigned y);
size_t smd_render_tile(const struct smd_scene *, unsigned index, uint8_t *out);
#endif
