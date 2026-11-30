// SPDX-License-Identifier: GPL-3.0-only
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "probe.h"
#include "tusb.h"
#include "wire_monitor.h"
#ifdef SHADOW_ECHO_CARD
#include "card.h"
#include "reply_capture.h"
#define RESPONSE_LIMIT 256U
static struct echo_card endpoint;
static uint32_t prepared_query_wire[2];
#else
#define RESPONSE_LIMIT PROBE_RESPONSE_LIMIT
#endif
#include <stdarg.h>
#include <stdio.h>

#define CLK 2U
#define CMD 3U
#define RX_SM 0U
#define GUARD_SM 1U
#define TX_SM 0U
#define SESSION_MS 60000U
#define TX_TIMEOUT_US 5000U
#define QUEUE_SIZE 64U
static unsigned rx_offset, guard_offset, tx_offset;
static volatile bool active, tx_busy;
static volatile uint32_t tx_started, received, invalid, sent, completed, late, aborted, dropped;
static struct probe_state card;
static uint32_t prepared_query_ocr;
static uint32_t tx_enable_mask;
struct event {
    uint32_t first, tail, ocr;
    uint32_t irq_flags, tail_gap_us, work_us;
    uint32_t launch_us;
    bool fast_query;
    uint8_t action;
};
static struct event events[QUEUE_SIZE];
static volatile uint32_t event_head, event_tail;
static char lines[QUEUE_SIZE][192];
static uint16_t lengths[QUEUE_SIZE], line_at;
static uint32_t line_head, line_tail, log_dropped;
enum { IGNORE, BAD, QUEUED, LATE, DONE, ABORT };
static uint32_t prefix_seen_us, final_enter_us, final_flags, tail_gap_us;
static bool prefix_seen;
static uint32_t launch_delay_us;
static bool query_launched;

static void record(uint32_t first, uint32_t tail, uint32_t ocr, uint8_t action)
{
    uint32_t head = event_head;
    if (head - event_tail == QUEUE_SIZE) {
        dropped++;
        return;
    }
    events[head % QUEUE_SIZE] = (struct event){
        .first = first, .tail = tail, .ocr = ocr,
        .irq_flags = final_flags, .tail_gap_us = tail_gap_us,
        .work_us = time_us_32() - final_enter_us, .launch_us = launch_delay_us,
        .fast_query = query_launched, .action = action};
    __dmb();
    event_head = head + 1U;
}
static void emit(const char *format, ...)
{
    if (line_head - line_tail == QUEUE_SIZE) {
        log_dropped++;
        return;
    }
    unsigned slot = line_head % QUEUE_SIZE;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(lines[slot], sizeof(lines[slot]), format, args);
    va_end(args);
    if (n < 0)
        return;
    lengths[slot] = (uint16_t)((n >= 192) ? 191 : n);
    line_head++;
}
static void release_cmd(void)
{
    pio_sm_set_enabled(pio1, TX_SM, false);
    pio_sm_set_consecutive_pindirs(pio1, TX_SM, CMD, 1, false);
    tx_busy = false;
}
static void prepare_wire(const uint32_t wire[2])
{
    uint32_t words[2] = {~wire[0], (~wire[1] & 0xffffU) << 16};
    pio_sm_clear_fifos(pio1, TX_SM);
    pio_sm_restart(pio1, TX_SM);
    pio_interrupt_clear(pio1, 0);
    pio_sm_exec(pio1, TX_SM, pio_encode_jmp(tx_offset));
    pio_sm_put(pio1, TX_SM, words[0]);
    pio_sm_put(pio1, TX_SM, words[1]);
}
// Called with CPU interrupts masked, or from either equal-priority PIO handler.
static void receiver_arm(void)
{
    pio_sm_set_enabled(pio0, RX_SM, false);
    pio_sm_set_enabled(pio0, GUARD_SM, false);
    pio_sm_clear_fifos(pio0, RX_SM);
    pio_sm_restart(pio0, RX_SM);
    pio_sm_restart(pio0, GUARD_SM);
    pio0->irq = 0xfU;
    prefix_seen = false;
    pio_sm_exec(pio0, RX_SM, pio_encode_jmp(rx_offset));
    pio_sm_exec(pio0, GUARD_SM, pio_encode_jmp(guard_offset));
    // Prepare the known CMD5(arg=0) response while the bus is idle. The final
    // IRQ need only compare its complete 48-bit frame, check budget/deadline
    // and enable the preloaded SM. No FIFO reset or CRC loop on that path.
    uint32_t wire[2];
#ifdef SHADOW_ECHO_CARD
    echo_card_query(&endpoint, wire);
    prepared_query_ocr = (wire[0] << 8) | (wire[1] >> 8);
#else
    prepared_query_ocr = PROBE_OCR | UINT32_C(0x10000000) |
                         (card.ready ? UINT32_C(0x80000000) : 0);
    wire[0] = UINT32_C(0x3f000000) | (prepared_query_ocr >> 8);
    wire[1] = ((prepared_query_ocr & 255U) << 8) | 255U;
#endif
    prepare_wire(wire);
    tx_enable_mask = 1U << TX_SM;
#ifdef SHADOW_ECHO_CARD
    prepared_query_wire[0] = wire[0];
    prepared_query_wire[1] = wire[1];
    if (active) tx_enable_mask |= reply_capture_prepare();
#endif
    if (active)
        pio_enable_sm_mask_in_sync(pio0, (1U << RX_SM) | (1U << GUARD_SM));
}
static void rx_irq(void)
{
    uint32_t entered = time_us_32();
    uint32_t flags = pio0->irq;
    uint32_t first = 0, tail = 0, launch = UINT32_MAX;
    bool have_frame = false, fast_started = false;
    // Keep this before telemetry and generic decoding. The RX SM is stalled
    // at its final IRQ, and both words must be present before touching TX.
    if ((flags & 1U) && active && pio_sm_get_rx_fifo_level(pio0, RX_SM) == 2U) {
        first = pio_sm_get(pio0, RX_SM);
        tail = pio_sm_get(pio0, RX_SM);
        have_frame = true;
        if (probe_is_query(first, tail) && card.attempts < RESPONSE_LIMIT &&
            !pio_interrupt_get(pio0, 2)) {
            hw_set_bits(&pio1->ctrl, tx_enable_mask);
            launch = time_us_32() - entered;
            fast_started = true;
#ifdef SHADOW_ECHO_CARD
            reply_capture_launched(prepared_query_wire);
#endif
        }
    }
    if (flags & 2U) {
        prefix_seen_us = entered;
        prefix_seen = true;
        pio_interrupt_clear(pio0, 1);
    }
    if (!(flags & 1U))
        return;
    final_enter_us = entered;
    final_flags = flags;
    launch_delay_us = launch;
    query_launched = fast_started;
    tail_gap_us = prefix_seen ? entered - prefix_seen_us : 0;
    pio_sm_set_enabled(pio0, RX_SM, false);
    pio_interrupt_clear(pio0, 0);
    if (!have_frame) {
        receiver_arm();
        return;
    }
    received++;
    if (fast_started) {
        tx_started = entered;
        tx_busy = true;
        card.attempts++;
        sent++;
        record(first, tail, prepared_query_ocr, QUEUED);
        return;
    }
    struct probe_frame f = probe_decode(first, tail);
    uint32_t ocr = 0;
    uint32_t wire[2];
    bool respond;
    if (!f.valid)
        invalid++;
#ifdef SHADOW_ECHO_CARD
    respond = echo_card_command(&endpoint, f, wire);
    if (respond) ocr = (wire[0] << 8) | (wire[1] >> 8);
#else
    if (f.valid && f.cmd == 0 && f.arg == 0)
        card.ready = false;
    respond = probe_response(&card, f, &ocr);
    wire[0] = UINT32_C(0x3f000000) | (ocr >> 8);
    wire[1] = ((ocr & 255U) << 8) | 255U;
#endif
    if (!respond || card.attempts >= RESPONSE_LIMIT) {
#ifdef SHADOW_ECHO_CARD
        if (received == 1U || (f.valid && f.cmd == 0 && f.arg == 0)) {
            uint32_t query[2];
            echo_card_query(&endpoint, query);
            reply_capture_arm_next_command(query);
        }
        /* Count every rejected candidate, log only initial/power-of-two ones. */
        if (f.valid || invalid <= 4U || !(invalid & (invalid - 1U)))
#endif
        record(first, tail, 0, f.valid ? IGNORE : BAD);
        receiver_arm();
        return;
    }
    prepare_wire(wire);
    // The guard counts 24 host clock edges from the command end. Decline
    // stale frames. This is intended only for the 400 kHz identification bus.
    if (pio_interrupt_get(pio0, 2)) {
        late++;
        record(first, tail, ocr, LATE);
        receiver_arm();
        return;
    }
    tx_started = time_us_32();
    tx_busy = true;
    hw_set_bits(&pio1->ctrl, tx_enable_mask);
    launch_delay_us = time_us_32() - entered;
#ifdef SHADOW_ECHO_CARD
    reply_capture_launched(wire);
#endif
    card.attempts++;
#ifndef SHADOW_ECHO_CARD
    card.ready = (ocr >> 31) != 0;
#endif
    sent++;
    record(first, tail, ocr, QUEUED);
}
static void tx_irq(void)
{
    if (!pio_interrupt_get(pio1, 0))
        return;
    release_cmd();
    pio_interrupt_clear(pio1, 0);
    completed++;
    record(0, 0, 0, DONE);
    receiver_arm();
}
static void init_pio(void)
{
    // PIO0 RX sees pad inputs even though PIO1 owns CMD output enable.
    uint16_t rx[] = {
        pio_encode_wait_gpio(true, CMD),  // 0: require idle
        pio_encode_wait_gpio(false, CLK), // 1
        pio_encode_wait_gpio(true, CLK),  // 2
        pio_encode_jmp_pin(1),            // 3: start zero?
        pio_encode_wait_gpio(false, CLK), // 4
        pio_encode_wait_gpio(true, CLK),  // 5
        pio_encode_jmp_pin(8),            // 6: host direction one?
        pio_encode_jmp(0),                // 7
        pio_encode_set(pio_y, 1),         // 8
        pio_encode_mov(pio_isr, pio_y),   // 9: seed prefix 01
        pio_encode_set(pio_x, 29),        // 10
        pio_encode_wait_gpio(false, CLK), // 11
        pio_encode_wait_gpio(true, CLK),  // 12
        pio_encode_in(pio_pins, 1),       // 13
        pio_encode_jmp_x_dec(11),         // 14: remaining 30 bits
        pio_encode_push(false, true),     // 15
        pio_encode_irq_set(false, 1),     // 16: timestamp first 32 bits
        pio_encode_set(pio_x, 15),        // 17
        pio_encode_wait_gpio(false, CLK), // 18
        pio_encode_wait_gpio(true, CLK),  // 19
        pio_encode_in(pio_pins, 1),       // 20
        pio_encode_jmp_x_dec(18),         // 21: remaining 16 bits
        pio_encode_push(false, true),     // 22
        pio_encode_irq_clear(false, 2),   // 23
        pio_encode_irq_set(false, 3),     // 24: start deadline
        pio_encode_irq_wait(false, 0),    // 25: request CPU
    };
    uint16_t guard[] = {
        pio_encode_wait_irq(true, false, 3),
        pio_encode_set(pio_x, 23),
        pio_encode_wait_gpio(false, CLK),
        pio_encode_wait_gpio(true, CLK),
        pio_encode_jmp_x_dec(2),
        pio_encode_irq_set(false, 2),
    };
    uint16_t tx[] = {
        pio_encode_set(pio_x, 3), // four idle clocks
        pio_encode_wait_gpio(false, CLK), pio_encode_wait_gpio(true, CLK),
        pio_encode_jmp_x_dec(1),          pio_encode_pull(false, true),
        pio_encode_set(pio_x, 31),        pio_encode_wait_gpio(false, CLK),
        pio_encode_out(pio_pindirs, 1), // latch is always zero
        pio_encode_wait_gpio(true, CLK),  pio_encode_jmp_x_dec(6),
        pio_encode_pull(false, true),     pio_encode_set(pio_x, 15),
        pio_encode_wait_gpio(false, CLK), pio_encode_out(pio_pindirs, 1),
        pio_encode_wait_gpio(true, CLK),  pio_encode_jmp_x_dec(12),
        pio_encode_set(pio_pindirs, 0), // explicit final release
        pio_encode_irq_wait(false, 0),
    };
    struct pio_program program = {rx, 26, -1};
    rx_offset = pio_add_program(pio0, &program);
    program = (struct pio_program){guard, 6, -1};
    guard_offset = pio_add_program(pio0, &program);
    program = (struct pio_program){tx, 18, -1};
    tx_offset = pio_add_program(pio1, &program);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, rx_offset, rx_offset + 25);
    sm_config_set_in_pins(&c, CMD);
    sm_config_set_jmp_pin(&c, CMD);
    sm_config_set_in_shift(&c, false, false, 32);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    pio_sm_init(pio0, RX_SM, rx_offset, &c);
    c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, guard_offset, guard_offset + 5);
    pio_sm_init(pio0, GUARD_SM, guard_offset, &c);
    c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, tx_offset, tx_offset + 17);
    sm_config_set_out_pins(&c, CMD, 1);
    sm_config_set_set_pins(&c, CMD, 1);
    sm_config_set_out_shift(&c, false, false, 32);
    pio_sm_init(pio1, TX_SM, tx_offset, &c);
    gpio_init(CLK);
    gpio_init(CMD);
    gpio_disable_pulls(CLK);
    gpio_disable_pulls(CMD);
    pio_sm_set_pins_with_mask(pio1, TX_SM, 0, 1U << CMD);
    pio_sm_set_consecutive_pindirs(pio1, TX_SM, CMD, 1, false);
    gpio_set_function(CLK, GPIO_FUNC_PIO0);
    gpio_set_function(CMD, GPIO_FUNC_PIO1);
    pio_set_irq0_source_enabled(pio0, pis_interrupt0, true);
    pio_set_irq0_source_enabled(pio0, pis_interrupt1, true);
    pio_set_irq0_source_enabled(pio1, pis_interrupt0, true);
    irq_set_exclusive_handler(PIO0_IRQ_0, rx_irq);
    irq_set_exclusive_handler(PIO1_IRQ_0, tx_irq);
    irq_set_priority(PIO0_IRQ_0, 0);
    irq_set_priority(PIO1_IRQ_0, 0);
    irq_set_enabled(PIO0_IRQ_0, true);
    irq_set_enabled(PIO1_IRQ_0, true);
}
static void stop(void)
{
    uint32_t saved = save_and_disable_interrupts();
    active = false;
    release_cmd();
#ifdef SHADOW_ECHO_CARD
    reply_capture_stop();
#endif
#ifndef SHADOW_ECHO_CARD
    wire_monitor_stop();
#endif
    receiver_arm();
    pio_interrupt_clear(pio1, 0);
    restore_interrupts(saved);
}
int main(void)
{
    tusb_init();
    init_pio();
#ifdef SHADOW_ECHO_CARD
    reply_capture_init(emit);
#endif
#ifndef SHADOW_ECHO_CARD
    wire_monitor_init(emit);
#endif
    bool connected_before = false;
    uint32_t start = 0, status = 0;
    for (;;) {
        uint32_t saved = save_and_disable_interrupts();
        if (tx_busy && (uint32_t)(time_us_32() - tx_started) >= TX_TIMEOUT_US) {
            release_cmd();
            pio_interrupt_clear(pio1, 0);
            aborted++;
            record(0, 0, 0, ABORT);
            receiver_arm();
        }
        restore_interrupts(saved);
        tud_task();
        if (!tud_cdc_connected()) {
            stop();
            connected_before = false;
            continue;
        }
        if (!connected_before) {
            stop();
            card = (struct probe_state){0};
#ifdef SHADOW_ECHO_CARD
            echo_card_reset(&endpoint);
            reply_capture_reset();
#endif
            received = invalid = sent = completed = late = aborted = dropped = 0;
            event_head = event_tail = 0;
            line_head = line_tail = log_dropped = line_at = 0;
            start = status = to_ms_since_boot(get_absolute_time());
            connected_before = true;
#ifdef SHADOW_ECHO_CARD
            emit("SDIO_MONITOR_V1 SHADOW_LINK_V1 rev=4 capture_without_CMD0=1 sram=1 clk=GP2 cmd=GP3 low_only=1 limit=256 capture_ms=60000\r\n");
            emit("CMD5/3/7/52 vendor mailbox. Real card removed. Native echo host required.\r\n");
#else
            emit("SDIO_MONITOR_V1 CMD5_RESPONDER rev=4 sram=1 fast_query=1 wire_monitor=1 clk=GP2 cmd=GP3 low_only=1 limit=8 "
                 "capture_ms=60000\r\n");
            emit("Remove real card. CMD5 only; no storage, DAT outputs or full enumeration.\r\n");
            wire_monitor_start();
#endif
            saved = save_and_disable_interrupts();
            active = true;
            receiver_arm();
            restore_interrupts(saved);
        }
        while (tud_cdc_available()) {
            uint8_t discard[32];
            tud_cdc_read(discard, sizeof(discard));
        }
        for (unsigned n = 0; n < 8 && event_head != event_tail; ++n) {
            __dmb();
            struct event e = events[event_tail % QUEUE_SIZE];
            __dmb();
            event_tail++;
            if (e.action == DONE)
                emit("TX_DONE CMD released; host acceptance unverified\r\n");
            else if (e.action == ABORT)
                emit("TX_ABORT clock stalled or transfer exceeded 5ms; CMD released\r\n");
            else {
                struct probe_frame f = probe_decode(e.first, e.tail);
#ifdef SHADOW_ECHO_CARD
                const char *names[] = {"IGNORE", "BAD", "REPLY_QUEUED", "LATE"};
#else
                const char *names[] = {"IGNORE", "BAD", "R4_QUEUED", "LATE"};
#endif
                emit("CMD cmd=%u arg=%08lx %s reply=%08lx irq_flags=%02lx tail_gap_us=%lu work_us=%lu raw=%08lx%04lx\r\n",
                     f.cmd, (unsigned long)f.arg, names[e.action], (unsigned long)e.ocr,
                     (unsigned long)e.irq_flags, (unsigned long)e.tail_gap_us,
                     (unsigned long)e.work_us, (unsigned long)e.first,
                     (unsigned long)(e.tail & 0xffffU));
                if (e.action == QUEUED)
                    emit("TX_START fast_query=%u launch_us=%lu (CPU timing; not CMD edge)\r\n",
                         e.fast_query, (unsigned long)e.launch_us);
            }
        }
#ifndef SHADOW_ECHO_CARD
        wire_monitor_poll();
#else
        reply_capture_poll();
#endif
        uint32_t now = to_ms_since_boot(get_absolute_time());
        if (active && (uint32_t)(now - status) >= 1000U) {
            emit("STATUS ms=%lu cmd=%lu bad=%lu tx=%lu done=%lu late=%lu abort=%lu event_lost=%lu "
                 "log_lost=%lu clk=%u cmd_level=%u\r\n",
                 (unsigned long)(now - start), (unsigned long)received, (unsigned long)invalid,
                 (unsigned long)sent, (unsigned long)completed, (unsigned long)late,
                 (unsigned long)aborted, (unsigned long)dropped, (unsigned long)log_dropped,
                 gpio_get(CLK), gpio_get(CMD));
#ifndef SHADOW_ECHO_CARD
            wire_monitor_report();
#endif
            status = now;
        }
        if (active && (uint32_t)(now - start) >= SESSION_MS) {
#ifndef SHADOW_ECHO_CARD
            wire_monitor_report();
#endif
            stop();
            emit("END CMD released; reconnect COM port to arm again\r\n");
        }
        if (line_head != line_tail) {
            unsigned slot = line_tail % QUEUE_SIZE;
            uint32_t n = lengths[slot] - line_at, space = tud_cdc_write_available();
            if (n > space)
                n = space;
            if (n)
                line_at += (uint16_t)tud_cdc_write(lines[slot] + line_at, n);
            if (line_at == lengths[slot]) {
                line_at = 0;
                line_tail++;
            }
            tud_cdc_write_flush();
        }
    }
}
