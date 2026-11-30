// SPDX-License-Identifier: GPL-3.0-only
#include "desktop_io.h"
#include "desktop_scene.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "tusb.h"
#include "trace.h"
#include "adc_probe.h"
#ifdef SHADOW_PICO_BOOT
#include "boot_io.h"
#endif
#include <string.h>
void desktop_sdio_start(void);
void desktop_sdio_poll(void);
static struct sd_scene desired, front;
static struct smd_parser parser;
static uint8_t pending[SMD_TILES], dirty[SMD_TILES], payload[SMD_MAX_PAYLOAD], tx[SMD_MAX_PACKET];
static size_t tx_size, tx_at;
static uint32_t sequence, ack, await, frames, last_present, tiles;
static uint32_t last_motion;
static uint8_t desired_fence, front_fence, buttons;
static unsigned phase, next_tile;
static bool waiting, resync, connected;
static bool trace_mode, trace_was_last;
static uint32_t trace_status_at;
static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }
static void sdio_core(void)
{
    desktop_sdio_start();
    for (;;) {
        desktop_sdio_poll();
        busy_wait_us_32(25);
    }
}
static void receive(void *ctx, uint8_t type, uint32_t seq, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    (void)seq;
    if(type==DESKTOP_TRACE_TYPE && n==10 && !memcmp(p,"LINKTRACE1",10)) {
        trace_mode=true;trace_status_at=now_ms()-1000U;
        adc_probe_request();
    }
    else if (type == SMD_ACK && n == 4)
        ack = smd_get32(p);
    else if (type == SMD_RESYNC && !n)
        resync = true;
    else if (type == SMD_INPUT && n == 12 && p[0] >= 1 && p[0] <= 3 && p[1] <= 1) {
        int x = (int16_t)smd_get16(p + 4), y = (int16_t)smd_get16(p + 6);
        sd_scene_cursor(&desired, x, y, pending);
        if (p[0] == 3) {
            unsigned b = smd_get16(p + 2);
            if (b >= 1 && b <= 3) {
                if (p[1])
                    buttons |= (uint8_t)(1U << (b - 1));
                else
                    buttons &= (uint8_t)~(1U << (b - 1));
            }
        }
        /* Idle pointer moves stay local; send buttons/keys and drag motion. */
        if (p[0] != 2 || (buttons && (uint32_t)(now_ms()-last_motion)>=100U)) {
            desktop_io_event(p);
            if(p[0]==2)last_motion=now_ms();
        }
    }
}
static void packet(uint8_t type, size_t n)
{
    tx_size = smd_packet(tx, sizeof(tx), type, ++sequence, payload, (uint32_t)n);
    tx_at = 0;
}
static bool prepare_trace(void)
{
    uint32_t analog[ADC_PROBE_WORDS];
    if(adc_probe_result(analog)) {
        smd_put32(payload,3);
        for(unsigned i=0;i<ADC_PROBE_WORDS;i++)smd_put32(payload+4+4*i,analog[i]);
        packet(DESKTOP_TRACE_TYPE,4+4*ADC_PROBE_WORDS);
        return true;
    }
    uint32_t words[DESKTOP_TRACE_STATUS_WORDS];
    if((uint32_t)(now_ms()-trace_status_at)>=1000U) {
        trace_status_at=now_ms();desktop_sdio_status(words);
        smd_put32(payload,1);
        for(unsigned i=0;i<DESKTOP_TRACE_STATUS_WORDS;i++)smd_put32(payload+4+4*i,words[i]);
        packet(DESKTOP_TRACE_TYPE,4+4*DESKTOP_TRACE_STATUS_WORDS);
        return true;
    }
    unsigned count=0;
    while(count<16 && desktop_sdio_event(words)) {
        for(unsigned i=0;i<DESKTOP_TRACE_EVENT_WORDS;i++)
            smd_put32(payload+4+count*4*DESKTOP_TRACE_EVENT_WORDS+4*i,words[i]);
        count++;
    }
    if(count) {
        smd_put32(payload,2);packet(DESKTOP_TRACE_TYPE,4+count*4*DESKTOP_TRACE_EVENT_WORDS);
        return true;
    }
    return false;
}
static void new_frame(void)
{
    front = desired;
    memcpy(dirty, pending, sizeof(dirty));
    memset(pending, 0, sizeof(pending));
    front_fence = desired_fence;
    next_tile = tiles = 0;
}
static void restart_usb(void)
{
    phase = 0;
    waiting = false;
    resync = false;
    memset(pending, 1, sizeof(pending));
    new_frame();
}
static void prepare(void)
{
    uint32_t now = now_ms();
    if (resync)
        restart_usb();
    if (waiting) {
        if (ack != await) {
            if ((uint32_t)(now - last_present) > 5000)
                restart_usb();
            else
                return;
        } else {
            desktop_io_presented(front_fence);
            if ((uint32_t)(now - last_present) < 50)
                return;
            waiting = false;
            new_frame();
        }
    }
    if (phase == 0) {
        smd_put16(payload, 960);
        smd_put16(payload + 2, 540);
        smd_put16(payload + 4, 32);
        smd_put16(payload + 6, 16);
        smd_put32(payload + 8, 1);
        packet(SMD_HELLO, 12);
        phase = 1;
        return;
    }
    if (phase == 1) {
        smd_put16(payload, front.background);
        packet(SMD_CLEAR, 2);
        phase = 2;
        return;
    }
    while (next_tile < SMD_TILES) {
        unsigned t = next_tile++;
        if (!dirty[t])
            continue;
        packet(SMD_TILE, sd_scene_tile(&front, t, payload));
        tiles++;
        return;
    }
    smd_put32(payload, frames++);
    smd_put32(payload + 4, now);
    smd_put32(payload + 8, tiles);
    packet(SMD_PRESENT, 12);
    await = sequence;
    last_present = now;
    waiting = true;
}
int main(void)
{
    desktop_io_init();
#ifdef SHADOW_PICO_BOOT
    boot_io_init();
#endif
    sd_scene_init(&desired);
    memset(pending, 1, sizeof(pending));
    multicore_launch_core1(sdio_core);
    tusb_init();
    for (;;) {
        tud_task();
#ifdef SHADOW_PICO_BOOT
        boot_io_poll();
#endif
        struct sd_queued q;
        for (unsigned i = 0; i < 4 && desktop_io_next(&q); i++) {
            if (sd_scene_apply(&desired, q.data, q.size, pending)) {
                desired_fence = q.sequence;
                desktop_io_applied(&q);
            }
        }
        if(!trace_mode) {
            uint32_t discarded[DESKTOP_TRACE_EVENT_WORDS];
            for(unsigned i=0;i<64 && desktop_sdio_event(discarded);i++){}
        }
        if (!tud_cdc_connected()) {
            if(connected && buttons) {
                uint8_t release[12]={3,0};
                smd_put16(release+4,(uint16_t)desired.mouse_x);
                smd_put16(release+6,(uint16_t)desired.mouse_y);
                for(unsigned b=0;b<3;b++)if(buttons&(1U<<b)) {
                    smd_put16(release+2,(uint16_t)(b+1));desktop_io_event(release);
                }
            }
            buttons=0;
            connected = false;
            trace_mode=false;
            trace_was_last=false;
            tx_size = tx_at = 0;
            parser.used = 0;
            continue;
        }
        if (!connected) {
            connected = true;
            sequence = ack = 0;
            restart_usb();
        }
        for (unsigned n = 0; n < 128 && tud_cdc_available(); n++) {
            uint8_t b;
            if (tud_cdc_read(&b, 1) != 1)
                break;
            if (smd_feed(&parser, b, receive, NULL) < 0)
                resync = true;
        }
        if (tx_at == tx_size) {
            bool traced=trace_mode && !trace_was_last && prepare_trace();
            if(!traced)prepare();
            trace_was_last=traced;
        }
        if (tx_at < tx_size) {
            size_t n = tx_size - tx_at;
            uint32_t space = tud_cdc_write_available();
            if (n > space)
                n = space;
            if (n)
                tx_at += tud_cdc_write(tx + tx_at, (uint32_t)n);
            tud_cdc_write_flush();
        }
    }
}
