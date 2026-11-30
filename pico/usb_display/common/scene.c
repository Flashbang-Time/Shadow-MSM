// SPDX-License-Identifier: GPL-3.0-only
#include "scene.h"
#include <stdio.h>
#include <string.h>
/* Original 5x7 column bitmaps, uppercase and digits. Bit 0 is the top row. */
static const uint8_t glyphs[36][5] = {{0x7e, 9, 9, 9, 0x7e},
                                      {0x7f, 0x49, 0x49, 0x49, 0x36},
                                      {0x3e, 0x41, 0x41, 0x41, 0x22},
                                      {0x7f, 0x41, 0x41, 0x22, 0x1c},
                                      {0x7f, 0x49, 0x49, 0x49, 0x41},
                                      {0x7f, 9, 9, 9, 1},
                                      {0x3e, 0x41, 0x49, 0x49, 0x7a},
                                      {0x7f, 8, 8, 8, 0x7f},
                                      {0x41, 0x41, 0x7f, 0x41, 0x41},
                                      {0x20, 0x40, 0x41, 0x3f, 1},
                                      {0x7f, 8, 0x14, 0x22, 0x41},
                                      {0x7f, 0x40, 0x40, 0x40, 0x40},
                                      {0x7f, 2, 0x0c, 2, 0x7f},
                                      {0x7f, 4, 8, 0x10, 0x7f},
                                      {0x3e, 0x41, 0x41, 0x41, 0x3e},
                                      {0x7f, 9, 9, 9, 6},
                                      {0x3e, 0x41, 0x51, 0x21, 0x5e},
                                      {0x7f, 9, 0x19, 0x29, 0x46},
                                      {0x46, 0x49, 0x49, 0x49, 0x31},
                                      {1, 1, 0x7f, 1, 1},
                                      {0x3f, 0x40, 0x40, 0x40, 0x3f},
                                      {0x1f, 0x20, 0x40, 0x20, 0x1f},
                                      {0x3f, 0x40, 0x38, 0x40, 0x3f},
                                      {0x63, 0x14, 8, 0x14, 0x63},
                                      {3, 4, 0x78, 4, 3},
                                      {0x61, 0x51, 0x49, 0x45, 0x43},
                                      {0x3e, 0x51, 0x49, 0x45, 0x3e},
                                      {0, 0x42, 0x7f, 0x40, 0},
                                      {0x42, 0x61, 0x51, 0x49, 0x46},
                                      {0x21, 0x41, 0x45, 0x4b, 0x31},
                                      {0x18, 0x14, 0x12, 0x7f, 0x10},
                                      {0x27, 0x45, 0x45, 0x45, 0x39},
                                      {0x3c, 0x4a, 0x49, 0x49, 0x30},
                                      {1, 0x71, 9, 5, 3},
                                      {0x36, 0x49, 0x49, 0x49, 0x36},
                                      {6, 0x49, 0x49, 0x29, 0x1e}};
static int text(unsigned x, unsigned y, unsigned ox, unsigned oy, unsigned scale, const char *s)
{
    unsigned pos, col, row, index;
    unsigned char ch;
    if (x < ox || y < oy || y >= oy + 7U * scale)
        return 0;
    pos = (x - ox) / (6U * scale);
    if (pos >= strlen(s))
        return 0;
    col = ((x - ox) / scale) % 6U;
    row = (y - oy) / scale;
    if (col >= 5U)
        return 0;
    ch = (unsigned char)s[pos];
    if (ch >= 'A' && ch <= 'Z')
        index = ch - 'A';
    else if (ch >= '0' && ch <= '9')
        index = 26U + ch - '0';
    else
        return 0;
    return (glyphs[index][col] >> row) & 1U;
}
void smd_scene_init(struct smd_scene *s)
{
    memset(s, 0, sizeof(*s));
    s->box_x = 40;
    s->box_y = 260;
    s->mouse_x = 480;
    s->mouse_y = 360;
    smd_scene_info(s);
}
void smd_scene_info(struct smd_scene *s)
{
    (void)snprintf(s->info, sizeof(s->info), "FRAME %06lu   INPUT %06lu   KEY %05u",
                   (unsigned long)(s->frame % 1000000U), (unsigned long)(s->inputs % 1000000U), (unsigned)s->key);
}
void smd_mark(uint8_t dirty[SMD_TILES], int x, int y, int w, int h)
{
    int x0, y0, x1, y1, tx, ty;
    if (w <= 0 || h <= 0 || x >= (int)SMD_WIDTH || y >= (int)SMD_HEIGHT || x + w <= 0 || y + h <= 0)
        return;
    x0 = x < 0 ? 0 : x;
    y0 = y < 0 ? 0 : y;
    x1 = x + w - 1;
    y1 = y + h - 1;
    if (x1 >= (int)SMD_WIDTH)
        x1 = SMD_WIDTH - 1;
    if (y1 >= (int)SMD_HEIGHT)
        y1 = SMD_HEIGHT - 1;
    for (ty = y0 / (int)SMD_TILE_H; ty <= y1 / (int)SMD_TILE_H; ty++)
        for (tx = x0 / (int)SMD_TILE_W; tx <= x1 / (int)SMD_TILE_W; tx++)
            dirty[ty * SMD_COLS + tx] = 1;
}
void smd_scene_step(struct smd_scene *s, uint8_t dirty[SMD_TILES])
{
    smd_mark(dirty, s->box_x, s->box_y, 64, 48);
    s->frame++;
    s->box_x = (uint16_t)(32U + (s->frame * 7U) % 832U);
    s->box_y = (uint16_t)(240U + (s->frame * 3U) % 208U);
    smd_mark(dirty, s->box_x, s->box_y, 64, 48);
    smd_mark(dirty, 96, 500, 72, 14);
    smd_scene_info(s);
}
uint16_t smd_pixel(const struct smd_scene *s, unsigned x, unsigned y)
{
    static const uint16_t bars[8] = {0xffff, 0xffe0, 0x07ff, 0x07e0,
                                     0xf81f, 0xf800, 0x001f, 0x0000};
    uint16_t c;
    if (x >= SMD_WIDTH || y >= SMD_HEIGHT)
        return 0;
    c = ((x / 32U + y / 32U) & 1U) ? 0x1084 : 0x0842;
    if (y < 88)
        c = 0x0823;
    if (text(x, y, 24, 18, 3, "SHADOW MSM") || text(x, y, 24, 54, 2, "PICO USB DISPLAY TEST"))
        c = 0xffff;
    if (text(x, y, 650, 24, 2, "960 X 540") || text(x, y, 650, 52, 2, "RGB565"))
        c = 0x07ff;
    if (x >= 24 && x < 936 && y >= 112 && y < 192)
        c = bars[((x - 24) * 8U) / 912U];
    if (text(x, y, 24, 208, 2, "MOVE MOUSE AND PRESS KEYS"))
        c = 0x07ff;
    if (x >= s->box_x && x < (unsigned)s->box_x + 64U && y >= s->box_y &&
        y < (unsigned)s->box_y + 48U)
        c = 0xf980;
    if ((x == (unsigned)s->mouse_x && y + 8U >= (unsigned)s->mouse_y &&
         y <= (unsigned)s->mouse_y + 8U) ||
        (y == (unsigned)s->mouse_y && x + 8U >= (unsigned)s->mouse_x &&
         x <= (unsigned)s->mouse_x + 8U))
        c = s->buttons ? 0xf81f : 0xffff;
    if (y >= 492 && y < 524) {
        c = 0x0823;
        if (text(x, y, 24, 500, 2, s->info))
            c = 0xffff;
    }
    return c;
}
size_t smd_render_tile(const struct smd_scene *s, unsigned index, uint8_t *out)
{
    unsigned x0, y0, w, h, x, y;
    size_t at = 8;
    if (index >= SMD_TILES || !out)
        return 0;
    x0 = (index % SMD_COLS) * SMD_TILE_W;
    y0 = (index / SMD_COLS) * SMD_TILE_H;
    w = SMD_WIDTH - x0;
    if (w > SMD_TILE_W)
        w = SMD_TILE_W;
    h = SMD_HEIGHT - y0;
    if (h > SMD_TILE_H)
        h = SMD_TILE_H;
    smd_put16(out, (uint16_t)x0);
    smd_put16(out + 2, (uint16_t)y0);
    smd_put16(out + 4, (uint16_t)w);
    smd_put16(out + 6, (uint16_t)h);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            smd_put16(out + at, smd_pixel(s, x0 + x, y0 + y));
            at += 2;
        }
    return at;
}
