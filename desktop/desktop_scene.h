/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_DESKTOP_SCENE_H
#define SHADOW_DESKTOP_SCENE_H
#include "desktop_protocol.h"
#include "protocol.h"
struct sd_group {
    int16_t x, y;
    uint16_t w, h;
    uint8_t visible, z;
};
struct sd_object {
    int16_t x, y;
    uint16_t w, h, color;
    uint8_t type, group, visible, scale, length;
    char text[SD_TEXT_MAX];
};
struct sd_scene {
    struct sd_group groups[SD_GROUPS];
    struct sd_object objects[SD_OBJECTS];
    uint16_t background;
    int16_t mouse_x, mouse_y;
};
void sd_scene_init(struct sd_scene *scene);
int sd_scene_apply(struct sd_scene *scene, const uint8_t *packet, size_t size, uint8_t *dirty);
void sd_scene_cursor(struct sd_scene *scene, int x, int y, uint8_t *dirty);
size_t sd_scene_tile(const struct sd_scene *scene, unsigned index, uint8_t *out);
#endif
