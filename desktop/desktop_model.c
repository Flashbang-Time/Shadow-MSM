// SPDX-License-Identifier: GPL-3.0-only
#include "desktop_model.h"
#include <string.h>
#define WHITE 0xffff
#define INK 0x1084
#define BLUE 0x1b18
#define GOLD 0xfd86
#define TRY(expr)                                                                                  \
    do {                                                                                           \
        int r = (expr);                                                                            \
        if (r)                                                                                     \
            return r;                                                                              \
    } while (0)
static int send_packet(sd_send_fn send, void *ctx, uint8_t *p, size_t n)
{
    n = sd_packet_finish(p, n);
    return n ? send(ctx, p, n) : -1;
}
static int rect(sd_send_fn send, void *ctx, unsigned id, unsigned g, int x, int y, int w, int h,
                unsigned color, int visible)
{
    uint8_t p[SD_PACKET_MAX] = {SD_RECT, (uint8_t)id, (uint8_t)g, (uint8_t)visible};
    sd_put16(p + 4, (uint16_t)x);
    sd_put16(p + 6, (uint16_t)y);
    sd_put16(p + 8, (uint16_t)w);
    sd_put16(p + 10, (uint16_t)h);
    sd_put16(p + 12, (uint16_t)color);
    return send_packet(send, ctx, p, 14);
}
static int text(sd_send_fn send, void *ctx, unsigned id, unsigned g, int x, int y, unsigned color,
                unsigned scale, const char *s)
{
    uint8_t p[SD_PACKET_MAX] = {SD_TEXT, (uint8_t)id, (uint8_t)g, 1};
    size_t n = 0;
    sd_put16(p + 4, (uint16_t)x);
    sd_put16(p + 6, (uint16_t)y);
    sd_put16(p + 8, (uint16_t)color);
    p[10] = (uint8_t)scale;
    while (s[n] && n < SD_TEXT_MAX) {
        p[11 + n] = (uint8_t)s[n];
        n++;
    }
    return send_packet(send, ctx, p, 11 + n);
}
static int group(struct sd_desktop *m, unsigned which, sd_send_fn send, void *ctx)
{
    uint8_t p[SD_PACKET_MAX] = {SD_GROUP, (uint8_t)(which + 1), m->windows[which].open,
                                (uint8_t)(m->focus == (int)which ? 2 : 1)};
    sd_put16(p + 4, (uint16_t)m->windows[which].x);
    sd_put16(p + 6, (uint16_t)m->windows[which].y);
    sd_put16(p + 8, which ? 520 : 420);
    sd_put16(p + 10, which ? 260 : 210);
    return send_packet(send, ctx, p, 12);
}
void sd_desktop_init(struct sd_desktop *m)
{
    memset(m, 0, sizeof(*m));
    m->windows[0].x = 220;
    m->windows[0].y = 120;
    m->windows[1].x = 320;
    m->windows[1].y = 180;
    m->selected = -1;
    m->drag = -1;
    memcpy(m->pi, "Press Calculate", 16);
}
static int menu(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    uint8_t p[SD_PACKET_MAX] = {SD_GROUP, 3, m->menu, 3};
    sd_put16(p + 4, 8); sd_put16(p + 6, 404);
    sd_put16(p + 8, 200); sd_put16(p + 10, 96);
    return send_packet(send, ctx, p, 12);
}
static int taskbar(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    for (unsigned id = 0; id < 2; id++) {
        unsigned color = !m->windows[id].open ? 0x2104 :
                         m->focus == (int)id ? BLUE : 0x39e7;
        TRY(rect(send, ctx, 2 + id, 0, id ? 360 : 170, 510,
                 id ? 210 : 180, 26, color, 1));
    }
    return 0;
}
static int windows_changed(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    TRY(group(m, 0, send, ctx));
    TRY(group(m, 1, send, ctx));
    return taskbar(m, send, ctx);
}
static int focus(struct sd_desktop *m, unsigned id, sd_send_fn send, void *ctx)
{
    m->focus = (int8_t)id;
    m->windows[id].open = 1;
    if (m->menu) { m->menu = 0; TRY(menu(m, send, ctx)); }
    return windows_changed(m, send, ctx);
}
static int minimize(struct sd_desktop *m, unsigned id, sd_send_fn send, void *ctx)
{
    m->windows[id].open = 0;
    m->drag = -1;
    if (m->focus == (int)id) m->focus = (int8_t)(1U - id);
    return windows_changed(m, send, ctx);
}
static int selection(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    return rect(send, ctx, 0, 0, 24, m->selected == 1 ? 218 : 100, 102, 104, 0x2250,
                m->selected >= 0);
}
int sd_desktop_publish(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    uint8_t p[SD_PACKET_MAX] = {SD_CLEAR};
    sd_put16(p + 1, 0x1290);
    TRY(send_packet(send, ctx, p, 3));
    /* Group zero remains hidden until its full initial object set is defined. */
    TRY(selection(m, send, ctx));
    TRY(rect(send, ctx, 1, 0, 0, 506, 960, 34, 0x18c6, 1));
    TRY(taskbar(m, send, ctx));
    TRY(rect(send, ctx, 4, 0, 42, 110, 64, 56, 0xffff, 1));
    TRY(rect(send, ctx, 5, 0, 47, 115, 54, 46, BLUE, 1));
    TRY(text(send, ctx, 6, 0, 55, 126, WHITE, 3, "HI"));
    TRY(text(send, ctx, 7, 0, 36, 178, WHITE, 1, "HELLO WORLD"));
    TRY(rect(send, ctx, 8, 0, 42, 228, 64, 56, GOLD, 1));
    TRY(text(send, ctx, 9, 0, 54, 244, INK, 3, "PI"));
    TRY(text(send, ctx, 10, 0, 33, 296, WHITE, 1, "PI CALCULATOR"));
    TRY(rect(send, ctx, 11, 0, 0, 506, 960, 2, 0x7bef, 1));
    TRY(rect(send, ctx, 12, 1, 0, 0, 420, 210, 0x8c71, 1));
    TRY(rect(send, ctx, 13, 1, 2, 2, 416, 206, 0xef7d, 1));
    TRY(rect(send, ctx, 14, 1, 3, 3, 414, 28, BLUE, 1));
    TRY(text(send, ctx, 15, 1, 12, 10, WHITE, 2, "HELLO WORLD"));
    TRY(rect(send, ctx, 16, 1, 390, 7, 22, 20, 0xce59, 1));
    TRY(text(send, ctx, 17, 1, 396, 10, INK, 2, "X"));
    TRY(text(send, ctx, 18, 1, 24, 62, INK, 3, "Hello world!"));
    TRY(text(send, ctx, 19, 1, 24, 118, BLUE, 1, "WELCOME TO YOUR DESKTOP"));
    TRY(text(send, ctx, 20, 1, 24, 143, INK, 1, "HELLO FROM THE MODEM."));
    TRY(rect(send, ctx, 21, 2, 0, 0, 520, 260, 0x8c71, 1));
    TRY(rect(send, ctx, 22, 2, 2, 2, 516, 256, 0xef7d, 1));
    TRY(rect(send, ctx, 23, 2, 3, 3, 514, 28, BLUE, 1));
    TRY(text(send, ctx, 24, 2, 12, 10, WHITE, 2, "PI CALCULATOR"));
    TRY(rect(send, ctx, 25, 2, 490, 7, 22, 20, 0xce59, 1));
    TRY(text(send, ctx, 26, 2, 496, 10, INK, 2, "X"));
    TRY(text(send, ctx, 27, 2, 24, 57, BLUE, 1, "PI TO 12 DECIMAL PLACES"));
    TRY(text(send, ctx, 28, 2, 24, 88, INK, 3, m->pi));
    TRY(rect(send, ctx, 29, 2, 24, 138, 192, 36, GOLD, 1));
    TRY(text(send, ctx, 30, 2, 44, 149, INK, 2, "CALCULATE"));
    TRY(text(send, ctx, 31, 2, 24, 198, INK, 1, "16 ATAN(1/5) - 4 ATAN(1/239)"));
    TRY(text(send, ctx, 32, 2, 24, 224, BLUE, 1, "READY"));
    TRY(text(send, ctx, 33, 0, 16, 518, WHITE, 2, "APPS"));
    TRY(text(send, ctx, 34, 0, 180, 518, WHITE, 1, "HELLO WORLD"));
    TRY(text(send, ctx, 35, 0, 370, 518, WHITE, 1, "PI CALCULATOR"));
    TRY(text(send, ctx, 36, 0, 884, 518, 0x7dff, 1, "LINUX"));
    TRY(rect(send, ctx, 37, 3, 0, 0, 200, 96, 0x18c6, 1));
    TRY(rect(send, ctx, 38, 3, 4, 4, 192, 42, 0x39e7, 1));
    TRY(text(send, ctx, 39, 3, 16, 20, WHITE, 1, "HELLO WORLD"));
    TRY(rect(send, ctx, 40, 3, 4, 50, 192, 42, 0x39e7, 1));
    TRY(text(send, ctx, 41, 3, 16, 66, WHITE, 1, "PI CALCULATOR"));
    TRY(menu(m, send, ctx));
    TRY(group(m, 0, send, ctx));
    TRY(group(m, 1, send, ctx));
    memset(p, 0, sizeof(p));
    p[0] = SD_GROUP;
    p[2] = 1;
    sd_put16(p + 8, 960);
    sd_put16(p + 10, 540);
    return send_packet(send, ctx, p, 12);
}
static int64_t arctan(unsigned q)
{
    uint64_t power = UINT64_C(100000000000000000) / q;
    int64_t sum = 0;
    for (unsigned n = 0; power && n < 64; n++) {
        int64_t term = (int64_t)(power / (2U * n + 1U));
        sum += (n & 1U) ? -term : term;
        power /= (q * q);
    }
    return sum;
}
void sd_calculate_pi(char out[24])
{
    uint64_t pi = (uint64_t)(16 * arctan(5) - 4 * arctan(239));
    out[0] = (char)('0'+pi/UINT64_C(100000000000000000));
    out[1] = '.';
    uint64_t place = UINT64_C(10000000000000000);
    for (unsigned i = 0; i < 12; i++) {
        out[2 + i] = (char)('0' + (pi / place) % 10U);
        place /= 10U;
    }
    out[14] = 0;
}
static int calculate(struct sd_desktop *m, sd_send_fn send, void *ctx)
{
    sd_calculate_pi(m->pi);
    m->calculations++;
    return text(send, ctx, 28, 2, 24, 88, INK, 3, m->pi);
}
static int hit(int x, int y, int l, int t, int w, int h)
{
    return x >= l && y >= t && x < l + w && y < t + h;
}
int sd_desktop_input(struct sd_desktop *m, const uint8_t e[12], sd_send_fn send, void *ctx)
{
    int x = (int16_t)sd_get16(e + 4), y = (int16_t)sd_get16(e + 6);
    unsigned key = sd_get16(e + 2);
    if (e[0] == 1 && e[1]) {
        if (key == 'h' || key == 'H')
            return focus(m, 0, send, ctx);
        if (key == 'p' || key == 'P')
            return focus(m, 1, send, ctx);
        if (key == 13 && m->selected >= 0)
            return focus(m, (unsigned)m->selected, send, ctx);
        if (key == 32 && m->windows[1].open && m->focus == 1)
            return calculate(m, send, ctx);
        if (key == 27) {
            if (m->menu) { m->menu = 0; return menu(m, send, ctx); }
            return minimize(m, (unsigned)m->focus, send, ctx);
        }
        return 0;
    }
    if (e[0] == 2 && m->drag >= 0) {
        unsigned id = (unsigned)m->drag;
        int nx = x - m->drag_x, ny = y - m->drag_y, w = id ? 520 : 420, h = id ? 260 : 210;
        if (nx < 0)
            nx = 0;
        if (ny < 0)
            ny = 0;
        if (nx > 960 - w)
            nx = 960 - w;
        if (ny > 500 - h)
            ny = 500 - h;
        if (nx == m->windows[id].x && ny == m->windows[id].y)
            return 0;
        m->windows[id].x = (int16_t)nx;
        m->windows[id].y = (int16_t)ny;
        return group(m, id, send, ctx);
    }
    if (e[0] != 3 || key != 1)
        return 0;
    if (!e[1]) {
        m->drag = -1;
        return 0;
    }
    if (y >= 506) {
        if (x < 100) { m->menu ^= 1U; return menu(m, send, ctx); }
        for (unsigned id = 0; id < 2; id++) {
            if (hit(x, y, id ? 360 : 170, 510, id ? 210 : 180, 26)) {
                if (m->menu) { m->menu = 0; TRY(menu(m, send, ctx)); }
                return m->windows[id].open && m->focus == (int)id ?
                       minimize(m, id, send, ctx) : focus(m, id, send, ctx);
            }
        }
        return 0;
    }
    if (m->menu) {
        m->menu = 0;
        TRY(menu(m, send, ctx));
        if (hit(x, y, 12, 408, 192, 42)) return focus(m, 0, send, ctx);
        if (hit(x, y, 12, 454, 192, 42)) return focus(m, 1, send, ctx);
        return 0;
    }
    for (unsigned pass = 0; pass < 2; pass++) {
        unsigned id = pass ? (unsigned)(1 - m->focus) : (unsigned)m->focus;
        struct sd_window *w = &m->windows[id];
        int ww = id ? 520 : 420, hh = id ? 260 : 210;
        if (!w->open || !hit(x, y, w->x, w->y, ww, hh))
            continue;
        TRY(focus(m, id, send, ctx));
        int lx = x - w->x, ly = y - w->y;
        if (hit(lx, ly, ww - 30, 7, 22, 20)) {
            return minimize(m, id, send, ctx);
        }
        if (ly < 31) {
            m->drag = (int8_t)id;
            m->drag_x = (int16_t)lx;
            m->drag_y = (int16_t)ly;
            return 0;
        }
        if (id == 1 && hit(lx, ly, 24, 138, 192, 36))
            return calculate(m, send, ctx);
        return 0;
    }
    if (hit(x, y, 24, 100, 102, 104))
        m->selected = 0;
    else if (hit(x, y, 24, 218, 102, 104))
        m->selected = 1;
    else
        m->selected = -1;
    TRY(selection(m, send, ctx));
    return m->selected >= 0 ? focus(m, (unsigned)m->selected, send, ctx) : 0;
}
