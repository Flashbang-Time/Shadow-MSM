// SPDX-License-Identifier: GPL-3.0-only
#include "reply_capture.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/regs/pio.h"
#include "hardware/sync.h"
#include "reply_trace.h"
#include <stdbool.h>
#include <stdio.h>
#define CAPTURE_SM 1U
#define WORDS 2048U
/* 32768 samples, two system clocks per sample: 524.288us at 125MHz.
 * One finite DMA transfer, no ring, no decoding in timing-critical IRQs.
 * SM stops itself after exactly WORDS * 16 samples; no post-capture FIFO stall. */
static uint32_t samples[WORDS];
static unsigned offset;
static int channel;
static volatile bool prepared, started;
static bool reported;
static bool arm_reported;
static bool command_triggered;
static uint64_t expected;
static reply_log_fn log_line;
void reply_capture_init(reply_log_fn log)
{
    log_line = log;
    uint16_t code[] = {pio_encode_wait_gpio(true, 3), pio_encode_wait_gpio(false, 3),
                       pio_encode_pull(false, true), pio_encode_out(pio_x, 32),
                       pio_encode_in(pio_pins, 2), pio_encode_jmp_x_dec(4), pio_encode_jmp(6)};
    struct pio_program program = {code, 7, -1};
    offset = pio_add_program(pio1, &program);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset, offset + 6U);
    sm_config_set_in_pins(&c, 2); /* GP2 CLK, GP3 CMD; input only */
    sm_config_set_in_shift(&c, false, true, 32);
    sm_config_set_out_shift(&c, false, false, 32);
    pio_sm_init(pio1, CAPTURE_SM, offset, &c);
    channel = dma_claim_unused_channel(true);
}
void reply_capture_stop(void)
{
    pio_sm_set_enabled(pio1, CAPTURE_SM, false);
    dma_channel_abort((uint)channel);
}
void reply_capture_reset(void)
{
    reply_capture_stop();
    prepared = started = reported = false;
    arm_reported = false;
    command_triggered = false;
}
uint32_t reply_capture_prepare(void)
{
    if (started)
        return 0;
    if (!prepared) {
        pio_sm_clear_fifos(pio1, CAPTURE_SM);
        pio_sm_restart(pio1, CAPTURE_SM);
        pio_sm_exec(pio1, CAPTURE_SM, pio_encode_jmp(offset));
        pio_sm_put(pio1, CAPTURE_SM, WORDS * 16U - 1U);
        pio1->fdebug = 1U << (PIO_FDEBUG_RXSTALL_LSB + CAPTURE_SM);
        dma_channel_config c = dma_channel_get_default_config((uint)channel);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
        channel_config_set_read_increment(&c, false);
        channel_config_set_write_increment(&c, true);
        channel_config_set_dreq(&c, pio_get_dreq(pio1, CAPTURE_SM, false));
        dma_channel_configure((uint)channel, &c, samples, &pio1->rxf[CAPTURE_SM], WORDS, true);
        prepared = true;
    }
    return 1U << CAPTURE_SM;
}
void reply_capture_launched(const uint32_t wire[2])
{
    if (started)
        return;
    expected = ((uint64_t)wire[0] << 16U) | (wire[1] & 0xffffU);
    __dmb();
    started = true;
}
void reply_capture_arm_next_command(const uint32_t wire[2])
{
    if (started || !prepared)
        return;
    /* Idle-high then next CMD-low, independent of command decoding success.
     * This observer never changes GPIO mux, latch, pulls or direction. */
    reply_capture_launched(wire);
    command_triggered = true;
    hw_set_bits(&pio1->ctrl, 1U << CAPTURE_SM);
}
void reply_capture_poll(void)
{
    if (!started || reported)
        return;
    if (!arm_reported) {
        log_line("TX_WIRE armed=1 trigger=%s remaining_words=%lu\r\n",
                 command_triggered ? "next_CMD_after_candidate" : "first_reply_CMD_low",
                 (unsigned long)dma_hw->ch[channel].transfer_count);
        arm_reported = true;
    }
    if (dma_channel_is_busy((uint)channel))
        return;
    if (dma_hw->ch[channel].transfer_count)
        return; /* Stopped/aborted, not complete. */
    __dmb();
    pio_sm_set_enabled(pio1, CAPTURE_SM, false);
    reported = true;
    struct reply_trace trace;
    reply_trace_analyze(samples, WORDS, expected, &trace);
    log_line("TX_WIRE trigger=%s input_only=1 capture_includes_host_command\r\n",
             command_triggered ? "next_CMD_after_candidate" : "first_reply_CMD_low");
    if (command_triggered) {
        struct reply_trace query;
        reply_trace_analyze(samples, WORDS, UINT64_C(0x45000000005b), &query);
        log_line("TX_WIRE CMD5_query best_rising_at=%lu bit_errors=%lu expected=45000000005b\r\n",
                 (unsigned long)query.best_at, (unsigned long)query.best_errors);
    }
    log_line(
        "TX_WIRE samples=32768 sys_hz=%lu clocks_per_sample=2 stall=%u rises=%lu falls=%lu\r\n",
        (unsigned long)clock_get_hz(clk_sys),
        !!(pio1->fdebug & (1U << (PIO_FDEBUG_RXSTALL_LSB + CAPTURE_SM))),
        (unsigned long)trace.rises, (unsigned long)trace.falls);
    log_line(
        "TX_WIRE expected=%08lx%04lx best_rising_at=%lu bit_errors=%lu period_samples=%lu..%lu\r\n",
        (unsigned long)(uint32_t)(expected >> 16), (unsigned long)(expected & 0xffffU),
        (unsigned long)trace.best_at, (unsigned long)trace.best_errors,
        (unsigned long)trace.period_min, (unsigned long)trace.period_max);
    const uint8_t *bits[] = {trace.rising, trace.falling};
    uint32_t counts[] = {trace.rises, trace.falls};
    for (unsigned edge = 0; edge < 2; ++edge) {
        char hex[33];
        uint32_t count = counts[edge] < REPLY_TRACE_BITS ? counts[edge] : REPLY_TRACE_BITS;
        for (uint32_t i = 0; i < (count + 7U) / 8U; ++i)
            snprintf(hex + 2U * i, 3, "%02x", bits[edge][i]);
        hex[2U * ((count + 7U) / 8U)] = 0;
        log_line("TX_WIRE %s bits=%lu msb_first=%s (last byte zero padded)\r\n",
                 edge ? "falling" : "rising", (unsigned long)count, hex);
    }
}
