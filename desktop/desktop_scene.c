// SPDX-License-Identifier: GPL-3.0-only
#include "desktop_scene.h"
#include "font5x7.h"
#include "scene.h"
#include <string.h>
void sd_scene_init(struct sd_scene *s)
{
    memset(s, 0, sizeof(*s));
    s->background = 0x0847;
    s->mouse_x = 480;
    s->mouse_y = 270;
}
static void mark_group(const struct sd_scene *s, unsigned id, uint8_t *dirty)
{
    const struct sd_group *g = &s->groups[id];
    if (g->visible)
        smd_mark(dirty, g->x, g->y, g->w, g->h);
}
static void mark_object(const struct sd_scene *s, unsigned id, uint8_t *dirty)
{
    const struct sd_object *o = &s->objects[id];
    const struct sd_group *g = &s->groups[o->group];
    if (o->visible && g->visible)
        smd_mark(dirty, g->x + o->x, g->y + o->y, o->w, o->h);
}
int sd_scene_apply(struct sd_scene *s, const uint8_t *p, size_t size, uint8_t *dirty)
{
    if (!sd_packet_valid(p, size))
        return 0;
    if (p[0] == SD_CLEAR) {
        sd_scene_init(s);
        s->background = sd_get16(p + 1);
        memset(dirty, 1, SMD_TILES);
        return 1;
    }
    if (p[0] == SD_FENCE)
        return 1;
    unsigned id = p[1];
    if (p[0] == SD_GROUP) {
        mark_group(s, id, dirty);
        struct sd_group *g = &s->groups[id];
        g->visible = p[2];
        g->z = p[3];
        g->x = (int16_t)sd_get16(p + 4);
        g->y = (int16_t)sd_get16(p + 6);
        g->w = sd_get16(p + 8);
        g->h = sd_get16(p + 10);
        if (g->w > SMD_WIDTH)
            g->w = SMD_WIDTH;
        if (g->h > SMD_HEIGHT)
            g->h = SMD_HEIGHT;
        mark_group(s, id, dirty);
        return 1;
    }
    mark_object(s, id, dirty);
    struct sd_object *o = &s->objects[id];
    if (p[0] == SD_HIDE) {
        o->visible = 0;
        return 1;
    }
    o->type = p[0];
    o->group = p[2];
    o->visible = p[3];
    o->x = (int16_t)sd_get16(p + 4);
    o->y = (int16_t)sd_get16(p + 6);
    if (p[0] == SD_RECT) {
        o->w = sd_get16(p + 8);
        o->h = sd_get16(p + 10);
        o->color = sd_get16(p + 12);
    } else {
        o->color = sd_get16(p + 8);
        o->scale = p[10];
        o->length = (uint8_t)(size - 13U);
        memcpy(o->text, p + 11, o->length);
        o->w = (uint16_t)(o->length * 6U * o->scale);
        o->h = 7U * o->scale;
    }
    if (o->w > SMD_WIDTH)
        o->w = SMD_WIDTH;
    if (o->h > SMD_HEIGHT)
        o->h = SMD_HEIGHT;
    mark_object(s, id, dirty);
    return 1;
}
void sd_scene_cursor(struct sd_scene *s, int x, int y, uint8_t *dirty)
{
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x >= 960)
        x = 959;
    if (y >= 540)
        y = 539;
    smd_mark(dirty, s->mouse_x, s->mouse_y, 12, 18);
    s->mouse_x = (int16_t)x;
    s->mouse_y = (int16_t)y;
    smd_mark(dirty, x, y, 12, 18);
}
static uint8_t glyph(unsigned char c, unsigned col)
{
    if (c >= 'a' && c <= 'z')
        c = (unsigned char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z')
        return sd_font[c - 'A'][col];
    if (c >= '0' && c <= '9')
        return sd_font[26U + c - '0'][col];
    switch (c) {
    case '.':
        return col == 2 ? 0x60 : 0;
    case '!':
        return col == 2 ? 0x5f : 0;
    case '-':
        return 8;
    case '+':
        return col == 2 ? 0x3e : 8;
    case '/':
        return (uint8_t)(1U << (5U - col));
    case ':':
        return col == 2 ? 0x24 : 0;
    case '(':
        return col == 2 ? 0x3e : col == 3 ? 0x41 : 0;
    case ')':
        return col == 2 ? 0x3e : col == 1 ? 0x41 : 0;
    case '=':
        return 0x14;
    default:
        return 0;
    }
}
size_t sd_scene_tile(const struct sd_scene *s, unsigned index, uint8_t *out)
{
    if (index >= SMD_TILES)
        return 0;
    int tx = (int)(index % SMD_COLS) * 32, ty = (int)(index / SMD_COLS) * 16;
    int tw = tx + 32 > 960 ? 960 - tx : 32, th = ty + 16 > 540 ? 540 - ty : 16;
    uint16_t pixels[32 * 16];
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++)
            pixels[y * tw + x] = s->background;
    for (unsigned z = 0; z < SD_GROUPS; z++)
        for (unsigned gi = 0; gi < SD_GROUPS; gi++) {
            const struct sd_group *g = &s->groups[gi];
            if (!g->visible || g->z != z)
                continue;
            for (unsigned oi = 0; oi < SD_OBJECTS; oi++) {
                const struct sd_object *o = &s->objects[oi];
                if (!o->visible || o->group != gi)
                    continue;
                int ox = g->x + o->x, oy = g->y + o->y;
                int x0 = ox > tx ? ox : tx, y0 = oy > ty ? oy : ty, x1 = ox + o->w, y1 = oy + o->h;
                if (x0 < g->x)
                    x0 = g->x;
                if (y0 < g->y)
                    y0 = g->y;
                if (x1 > g->x + g->w)
                    x1 = g->x + g->w;
                if (y1 > g->y + g->h)
                    y1 = g->y + g->h;
                if (x1 > tx + tw)
                    x1 = tx + tw;
                if (y1 > ty + th)
                    y1 = ty + th;
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++) {
                        int paint = o->type == SD_RECT;
                        if (o->type == SD_TEXT) {
                            unsigned px = (unsigned)(x - ox) / o->scale,
                                     py = (unsigned)(y - oy) / o->scale;
                            unsigned ch = px / 6U, col = px % 6U;
                            paint = ch < o->length && col < 5 &&
                                    ((glyph((uint8_t)o->text[ch], col) >> py) & 1U);
                        }
                        if (paint)
                            pixels[(y - ty) * tw + x - tx] = o->color;
                    }
            }
        }
    /* Local pointer overlay keeps motion responsive without SDIO round trips. */
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++) {
            int cx = tx + x - s->mouse_x, cy = ty + y - s->mouse_y;
            if (cy >= 0 && cy < 16 && cx >= 0 && cx <= cy / 2)
                pixels[y * tw + x] = (cx == 0 || cx == cy / 2 || cy == 15) ? 0 : 0xffff;
        }
    sd_put16(out, (uint16_t)tx);
    sd_put16(out + 2, (uint16_t)ty);
    sd_put16(out + 4, (uint16_t)tw);
    sd_put16(out + 6, (uint16_t)th);
    for (int i = 0; i < tw * th; i++)
        sd_put16(out + 8 + 2 * i, pixels[i]);
    return 8U + 2U * (unsigned)(tw * th);
}
