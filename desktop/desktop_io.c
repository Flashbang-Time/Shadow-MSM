// SPDX-License-Identifier: GPL-3.0-only
#include "desktop_io.h"
#include <stdatomic.h>
#include <string.h>
#define COMMANDS 8U
#define EVENTS 32U
static struct sd_queued commands[COMMANDS];
struct event {
    uint32_t generation;
    uint8_t data[12];
};
static struct event events[EVENTS];
static _Atomic uint32_t cmd_head, cmd_tail, event_head, event_tail, generation, losses;
static _Atomic uint32_t applied, presented;
static uint8_t staging[SD_PACKET_MAX], last[SD_PACKET_MAX], used, last_size, last_sequence, valid,
    error;
static uint16_t staging_crc;
void desktop_io_init(void)
{
    atomic_init(&cmd_head, 0);
    atomic_init(&cmd_tail, 0);
    atomic_init(&event_head, 0);
    atomic_init(&event_tail, 0);
    atomic_init(&generation, 1);
    atomic_init(&losses, 0);
    atomic_init(&applied, 0);
    atomic_init(&presented, 0);
    used = last_size = last_sequence = valid = error = 0;
    staging_crc = 0xffff;
}
void desktop_io_session(void)
{
    used = last_size = last_sequence = valid = error = 0;
    staging_crc = 0xffff;
    atomic_store_explicit(&generation, atomic_load_explicit(&generation, memory_order_relaxed) + 1U,
                          memory_order_release);
    atomic_store(&applied, 0);
    atomic_store(&presented, 0);
}
static void skip_old_events(void)
{
    uint32_t t = atomic_load_explicit(&event_tail, memory_order_relaxed);
    uint32_t h = atomic_load_explicit(&event_head, memory_order_acquire),
             g = atomic_load(&generation);
    while (t != h && events[t % EVENTS].generation != g)
        t++;
    atomic_store_explicit(&event_tail, t, memory_order_release);
}
uint8_t desktop_io_access(uint32_t a, uint8_t write, uint8_t *v)
{
    uint32_t h, t;
    if (a == SD_GPU_RESET && write) {
        if (*v != 0xa5)
            return 8;
        used = error = 0;
        staging_crc = 0xffff;
        return 0;
    }
    if (a == SD_GPU_DATA && write) {
        if (used == SD_PACKET_MAX) {
            error = 1;
            return 8;
        }
        staging[used++] = *v;
        /* Spread CRC work over byte writes, outside the commit deadline. */
        staging_crc = sd_crc16(staging_crc, *v);
        return 0;
    }
    if (a == SD_GPU_COMMIT && write) {
        if (used < 3 || staging_crc || !sd_packet_shape(staging, used - 2U)) {
            error = 1;
            return 8;
        }
        if (valid && *v == last_sequence) {
            if (used != last_size || memcmp(last, staging, used)) {
                error = 1;
                return 8;
            }
            used = 0;
            staging_crc = 0xffff;
            return 0;
        }
        h = atomic_load_explicit(&cmd_head, memory_order_relaxed);
        t = atomic_load_explicit(&cmd_tail, memory_order_acquire);
        if (h - t == COMMANDS) {
            error = 1;
            return 8;
        }
        struct sd_queued *q = &commands[h % COMMANDS];
        q->generation = atomic_load(&generation);
        q->size = used;
        q->sequence = *v;
        memcpy(q->data, staging, used);
        memcpy(last, staging, used);
        last_size = used;
        last_sequence = *v;
        valid = 1;
        used = error = 0;
        staging_crc = 0xffff;
        atomic_store_explicit(&cmd_head, h + 1, memory_order_release);
        return 0;
    }
    skip_old_events();
    t = atomic_load_explicit(&event_tail, memory_order_relaxed);
    h = atomic_load_explicit(&event_head, memory_order_acquire);
    if (a == SD_EVENT_POP && write) {
        if (*v == 0xa5 && h == t) {
            atomic_store(&losses, 0);
            return 0;
        }
        if (h != t && *v == (uint8_t)t) {
            atomic_store_explicit(&event_tail, t + 1, memory_order_release);
            return 0;
        }
        if (*v == (uint8_t)(t - 1U))
            return 0;
        return 8;
    }
    if (write)
        return 8;
    switch (a) {
    case SD_GPU_INFO:
        *v = SD_GPU_VERSION;
        return 0;
    case SD_GPU_RESET:
        *v=error;
        return 0;
    case SD_GPU_DATA:
        *v = used;
        return 0;
    case SD_GPU_COMMIT:
    case SD_GPU_ACK:
        *v = valid ? last_sequence : 0;
        return 0;
    case SD_GPU_STATE:
        *v = (atomic_load(&cmd_head) - atomic_load(&cmd_tail) < COMMANDS ? 1U : 0U) |
             (error ? 2U : 0U);
        return 0;
    case SD_GPU_DONE:
        *v = (uint8_t)atomic_load_explicit(&applied, memory_order_acquire);
        return 0;
    case SD_GPU_SESSION:
        *v = (uint8_t)atomic_load(&generation);
        return 0;
    case SD_GPU_PRESENTED:
        *v = (uint8_t)atomic_load(&presented);
        return 0;
    case SD_EVENT_STATE:
        *v = (h != t ? 1U : 0U) | (atomic_load(&losses) ? 0x80U : 0);
        return 0;
    case SD_EVENT_SEQ:
    case SD_EVENT_POP:
        *v = (uint8_t)t;
        return 0;
    default:
        if (a >= SD_EVENT_DATA && a < SD_EVENT_DATA + 12) {
            *v = h != t ? events[t % EVENTS].data[a - SD_EVENT_DATA] : 0;
            return 0;
        }
        return 1;
    }
}
int desktop_io_next(struct sd_queued *p)
{
    uint32_t t = atomic_load_explicit(&cmd_tail, memory_order_relaxed);
    uint32_t h = atomic_load_explicit(&cmd_head, memory_order_acquire);
    while (t != h) {
        *p = commands[t % COMMANDS];
        t++;
        atomic_store_explicit(&cmd_tail, t, memory_order_release);
        if (p->generation == atomic_load_explicit(&generation, memory_order_acquire))
            return 1;
    }
    return 0;
}
void desktop_io_applied(const struct sd_queued *p)
{
    if (p->generation == atomic_load(&generation))
        atomic_store_explicit(&applied, p->sequence, memory_order_release);
}
void desktop_io_presented(uint8_t sequence) { atomic_store(&presented, sequence); }
int desktop_io_event(const uint8_t data[12])
{
    uint32_t h = atomic_load_explicit(&event_head, memory_order_relaxed),
             t = atomic_load_explicit(&event_tail, memory_order_acquire);
    if (h - t >= EVENTS) {
        atomic_store(&losses, atomic_load(&losses) + 1U);
        return 0;
    }
    events[h % EVENTS].generation = atomic_load(&generation);
    memcpy(events[h % EVENTS].data, data, 12);
    atomic_store_explicit(&event_head, h + 1, memory_order_release);
    return 1;
}
uint32_t desktop_io_event_losses(void) { return atomic_load(&losses); }
