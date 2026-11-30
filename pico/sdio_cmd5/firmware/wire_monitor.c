// SPDX-License-Identifier: GPL-3.0-only
#include "wire_monitor.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/regs/pio.h"
#include "hardware/sync.h"
#include "probe.h"
#include "wire_decode.h"
#include <stdio.h>
#include <string.h>

#define CLK 2U
#define CMD 3U
#define MONITOR_SM 1U
#define RING_WORDS 4096U
static uint32_t ring[RING_WORDS] __attribute__((aligned(16384)));
static struct wire_decoder decoder;
static wire_log_fn log_line;
static unsigned offset;
static int channel;
static bool running;
static uint32_t consumed, lost, stalls, hosts, responses, invalid_words;
static uint8_t raw[64];
static unsigned raw_bits;
static uint32_t raw_omitted;

static void observe(const struct wire_frame *f)
{
    uint32_t first = (uint32_t)(f->bits >> 16), tail = (uint16_t)f->bits;
    if (f->r4) {
        responses++;
        log_line("WIRE_R4 sample=%lu bits=%08lx%04lx ocr=%08lx MATCH (GPIO readback only)\r\n",
                 (unsigned long)f->sample, (unsigned long)first, (unsigned long)tail,
                 (unsigned long)(uint32_t)(f->bits >> 8));
    } else {
        struct probe_frame host = probe_decode(first, tail);
        hosts++;
        log_line("WIRE_CMD sample=%lu cmd=%u arg=%08lx CRC_OK\r\n", (unsigned long)f->sample,
                 host.cmd, (unsigned long)host.arg);
    }
}
void wire_monitor_init(wire_log_fn log)
{
    log_line = log;
    uint16_t code[] = {pio_encode_wait_gpio(false, CLK), pio_encode_wait_gpio(true, CLK),
                       pio_encode_in(pio_pins, 1)};
    struct pio_program program = {code, 3, -1};
    offset = pio_add_program(pio1, &program);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset, offset + 2U);
    sm_config_set_in_pins(&c, CMD);
    // One bit per FIFO word avoids losing the final 1..7 bits when the host
    // stops clocking. This increases DMA traffic; it is a short-burst analyzer.
    sm_config_set_in_shift(&c, false, true, 1);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    pio_sm_init(pio1, MONITOR_SM, offset, &c);
    // No GPIO mux, output latch, pull or direction writes in this observer.
    channel = dma_claim_unused_channel(true);
}
void wire_monitor_stop(void)
{
    if (!running)
        return;
    pio_sm_set_enabled(pio1, MONITOR_SM, false);
    dma_channel_abort((uint)channel);
    running = false;
}
void wire_monitor_start(void)
{
    wire_monitor_stop();
    pio_sm_clear_fifos(pio1, MONITOR_SM);
    pio_sm_restart(pio1, MONITOR_SM);
    pio_sm_exec(pio1, MONITOR_SM, pio_encode_jmp(offset));
    decoder = (struct wire_decoder){0};
    consumed = lost = stalls = hosts = responses = invalid_words = raw_omitted = 0;
    raw_bits = 0;
    memset(raw, 0, sizeof(raw));
    pio1->fdebug = 1U << (PIO_FDEBUG_RXSTALL_LSB + MONITOR_SM);
    dma_channel_config c = dma_channel_get_default_config((uint)channel);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(pio1, MONITOR_SM, false));
    channel_config_set_ring(&c, true, 14);
    dma_channel_configure((uint)channel, &c, ring, &pio1->rxf[MONITOR_SM], UINT32_MAX, true);
    running = true;
    pio_sm_set_enabled(pio1, MONITOR_SM, true);
}
void wire_monitor_poll(void)
{
    if (!running)
        return;
    uint32_t before = dma_hw->ch[channel].transfer_count;
    uint32_t cursor = dma_hw->ch[channel].write_addr;
    uint32_t after = dma_hw->ch[channel].transfer_count;
    uint32_t produced = UINT32_MAX - before;
    if (before != after ||
        ((cursor - (uint32_t)(uintptr_t)ring) & 16383U) != ((produced * sizeof(uint32_t)) & 16383U))
        return;
    uint32_t stall = 1U << (PIO_FDEBUG_RXSTALL_LSB + MONITOR_SM);
    if (pio1->fdebug & stall) {
        pio1->fdebug = stall;
        stalls++;
        decoder.bits = 0;
        decoder.shift = 0;
    }
    if (produced - consumed > RING_WORDS) {
        uint32_t missing = produced - consumed - RING_WORDS;
        consumed += missing;
        lost += missing;
        decoder.samples += missing;
        decoder.bits = 0;
        decoder.shift = 0;
    }
    for (unsigned i = 0; i < 256 && consumed != produced; ++i) {
        __dmb();
        uint32_t sample = ring[consumed % RING_WORDS];
        // DMA continues while decoding. Recheck after the SRAM read so a
        // long CPU pause cannot silently turn overwritten data into a frame.
        uint32_t current = UINT32_MAX - dma_hw->ch[channel].transfer_count;
        if (current - consumed >= RING_WORDS) {
            uint32_t missing = current - consumed - RING_WORDS + 1U;
            consumed += missing;
            lost += missing;
            decoder.samples += missing;
            decoder.bits = 0;
            decoder.shift = 0;
            break;
        }
        consumed++;
        if (sample & ~1U)
            invalid_words++;
        unsigned bit = sample & 1U;
        if (raw_bits < sizeof(raw) * 8U) {
            raw[raw_bits / 8U] |= (uint8_t)(bit << (7U - raw_bits % 8U));
            raw_bits++;
        } else
            raw_omitted++;
        wire_decode_bit(&decoder, bit, observe);
    }
}
void wire_monitor_report(void)
{
    log_line("WIRE_STATUS samples=%lu host=%lu r4=%lu dma_lost=%lu pio_stalls=%lu "
             "invalid_words=%lu raw_omitted=%lu\r\n",
             (unsigned long)decoder.samples, (unsigned long)hosts, (unsigned long)responses,
             (unsigned long)lost, (unsigned long)stalls, (unsigned long)invalid_words,
             (unsigned long)raw_omitted);
    if (raw_bits) {
        char hex[129];
        unsigned count = (raw_bits + 7U) / 8U;
        for (unsigned i = 0; i < count; ++i)
            snprintf(hex + i * 2U, 3, "%02x", raw[i]);
        log_line("WIRE_RAW bits=%u msb_first=%s (last byte zero padded)\r\n", raw_bits, hex);
        raw_bits = 0;
        memset(raw, 0, sizeof(raw));
    }
}
