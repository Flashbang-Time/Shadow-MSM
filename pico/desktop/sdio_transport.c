// SPDX-License-Identifier: GPL-3.0-only
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "probe.h"
#include "trace.h"
#include "rx_recovery.h"
#include "adc_probe.h"
#include <stdatomic.h>
#ifdef SHADOW_ECHO_CARD
#include "card.h"

static struct echo_card endpoint;

#else
#endif

#define CLK 2U
#define CMD 3U
#define RX_SM 0U
#define GUARD_SM 1U
#define TX_SM 0U
#define TX_TIMEOUT_US 5000U
#define QUEUE_SIZE 64U
static unsigned rx_offset, guard_offset, tx_offset;
static volatile bool active, tx_busy;
static volatile uint32_t tx_started, received, invalid, sent, completed, late, aborted, dropped;
static struct probe_state card;
static struct desktop_rx_watch rx_watch;
static uint32_t bad_run;
static uint32_t prepared_query_ocr;
static uint32_t tx_enable_mask;
static uint32_t expected_wire[2];
struct event {
    uint32_t first, tail, ocr;
    uint32_t irq_flags, tail_gap_us, work_us;
    uint32_t launch_us;
    bool fast_query;
    uint8_t action;
};
static struct event events[QUEUE_SIZE];
static _Atomic uint32_t event_head, event_tail;
static _Atomic uint32_t trace_status[DESKTOP_TRACE_STATUS_WORDS];

enum { IGNORE, BAD, QUEUED, LATE, DONE, ABORT, RECOVER, PAD };
static uint32_t prefix_seen_us, final_enter_us, final_flags, tail_gap_us;
static bool prefix_seen;
static uint32_t launch_delay_us;
static bool query_launched;

static void publish_event(struct event value)
{
    uint32_t head = atomic_load_explicit(&event_head,memory_order_relaxed);
    if (head - atomic_load_explicit(&event_tail,memory_order_acquire) == QUEUE_SIZE) {
        dropped++;
        return;
    }
    events[head % QUEUE_SIZE] = value;
    atomic_store_explicit(&event_head,head+1U,memory_order_release);
}
static void record(uint32_t first, uint32_t tail, uint32_t ocr, uint8_t action)
{
    publish_event((struct event){
        .first = first, .tail = tail, .ocr = ocr,
        .irq_flags = final_flags, .tail_gap_us = tail_gap_us,
        .work_us = time_us_32() - final_enter_us, .launch_us = launch_delay_us,
        .fast_query = query_launched, .action = action});
}
static void release_cmd(void)
{
    pio_sm_set_enabled(pio1, TX_SM, false);
    pio_sm_set_consecutive_pindirs(pio1, TX_SM, CMD, 1, false);
    tx_busy = false;
}
static void prepare_wire(const uint32_t wire[2])
{
    expected_wire[0]=wire[0];expected_wire[1]=wire[1]&0xffffU;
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
    rx_watch.partial = false;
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
        if (probe_is_query(first, tail) &&
            !pio_interrupt_get(pio0, 2)) {
            hw_set_bits(&pio1->ctrl, tx_enable_mask);
            launch = time_us_32() - entered;
            fast_started = true;
#ifdef SHADOW_ECHO_CARD

#endif
        }
    }
    if (flags & 2U) {
        adc_probe_trigger(flags);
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
    if (!f.valid) {
        invalid++;
        bad_run++;
    } else
        bad_run = 0;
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
    if (!respond) {
#ifdef SHADOW_ECHO_CARD

        /* Preserve the onset of EACH error run, not only lifetime powers of 2. */
        if (f.valid || bad_run <= 4U || !(bad_run & (bad_run - 1U)))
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
    /* Actual digital CMD pad samples at each response rising edge. Input
     * synchronizer/PIO latency is included; this is not an analog measurement. */
    if(pio_sm_get_rx_fifo_level(pio1,TX_SM)==2U) {
        uint32_t first=pio_sm_get(pio1,TX_SM),tail=pio_sm_get(pio1,TX_SM);
        publish_event((struct event){.first=first,.tail=tail&0xffffU,
            .ocr=expected_wire[0],.irq_flags=expected_wire[1],
            .work_us=time_us_32()-tx_started,.action=PAD});
    }
    completed++;
    record(0, 0, 0, DONE);
    receiver_arm();
}
static void init_pio(void)
{
    // PIO0 RX sees pad inputs even though PIO1 owns CMD output enable.
    uint16_t rx[] = {
        /* CMD can remain low while the modem powers its slot down. Waiting
         * asynchronously for CMD=1 loses the next CMD0's zero start bit and
         * can mistake its direction/CRC bits for a new frame. Seek start bits
         * only at host clock edges, including the first edge after a gap. */
        pio_encode_jmp(1),                // 0: clock-aligned start search
        pio_encode_wait_gpio(false, CLK), // 1
        pio_encode_wait_gpio(true, CLK),  // 2
        pio_encode_jmp_pin(1),            // 3: start zero?
        pio_encode_wait_gpio(false, CLK), // 4
        pio_encode_wait_gpio(true, CLK),  // 5
        pio_encode_jmp_pin(8),            // 6: host direction one?
        /* If the direction bit is also zero, it is the next possible start
         * bit. Retain it and test the following bit instead of dropping two
         * zeros at once. Otherwise odd low-idle clocks shift CMD5 by 4 bits. */
        pio_encode_jmp(4),                // 7: sliding 01-prefix search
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
        pio_encode_wait_gpio(true, CLK),  pio_encode_in(pio_pins, 1),
        pio_encode_jmp_x_dec(6),
        pio_encode_pull(false, true),     pio_encode_set(pio_x, 15),
        pio_encode_wait_gpio(false, CLK), pio_encode_out(pio_pindirs, 1),
        pio_encode_wait_gpio(true, CLK),  pio_encode_in(pio_pins, 1),
        pio_encode_jmp_x_dec(13),
        pio_encode_push(false, true), /* remaining 16 pad bits */
        pio_encode_set(pio_pindirs, 0), // explicit final release
        pio_encode_irq_wait(false, 0),
    };
    struct pio_program program = {rx, 26, -1};
    rx_offset = pio_add_program(pio0, &program);
    program = (struct pio_program){guard, 6, -1};
    guard_offset = pio_add_program(pio0, &program);
    program = (struct pio_program){tx, 21, -1};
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
    sm_config_set_wrap(&c, tx_offset, tx_offset + 20);
    sm_config_set_in_pins(&c,CMD);
    sm_config_set_in_shift(&c,false,true,32);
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

#endif
#ifndef SHADOW_ECHO_CARD
    wire_monitor_stop();
#endif
    receiver_arm();
    pio_interrupt_clear(pio1, 0);
    restore_interrupts(saved);
}

/* TX/guard and launch paths derive from the hardware-verified echo transport.
 * RX start search is clock-aligned; stalled candidates have bounded recovery.
 * This core owns SDIO IRQs; core 0 owns USB and rasterization. */
void desktop_sdio_start(void)
{
    adc_probe_init();init_pio(); stop(); card=(struct probe_state){0}; echo_card_reset(&endpoint);
    active=true; receiver_arm();
}
void desktop_sdio_poll(void)
{
    uint32_t saved=save_and_disable_interrupts();
    if(tx_busy && (uint32_t)(time_us_32()-tx_started)>=TX_TIMEOUT_US) {
        uint32_t elapsed=time_us_32()-tx_started;
        record(pio_sm_get_pc(pio1,TX_SM),pio_sm_get_pc(pio0,RX_SM),elapsed,ABORT);
        release_cmd();pio_interrupt_clear(pio1,0);aborted++;receiver_arm();
    }
    uint32_t now=time_us_32(), pc=pio_sm_get_pc(pio0,RX_SM);
    unsigned relative_pc=pc>=rx_offset ? pc-rx_offset : 32U;
    uint32_t partial_since=rx_watch.since;
    if(active && desktop_rx_stalled(&rx_watch,now,relative_pc,tx_busy,
                                    (pio0->irq&1U)!=0)) {
        record(relative_pc,pio0->irq,now-partial_since,RECOVER);
        receiver_arm();
    }
    restore_interrupts(saved);
    adc_probe_poll();
    /* Publish approximate counters outside the interrupt-masked section. */
    static uint32_t last_status;
    if((uint32_t)(time_us_32()-last_status)>=10000U) {
        last_status=time_us_32();
        uint32_t values[DESKTOP_TRACE_STATUS_WORDS]={
            DESKTOP_TRACE_VERSION,received,invalid,sent,completed,late,aborted,dropped,
            tx_busy,pio_sm_get_pc(pio0,RX_SM),pio_sm_get_pc(pio1,TX_SM),pio0->irq,pio1->irq,
            (gpio_get(CLK)?1U:0U)|(gpio_get(CMD)?2U:0U),
            pio_sm_get_rx_fifo_level(pio0,RX_SM),pio_sm_get_tx_fifo_level(pio1,TX_SM),
            endpoint.ready,atomic_load_explicit(&event_head,memory_order_relaxed)-
                           atomic_load_explicit(&event_tail,memory_order_acquire)};
        for(unsigned i=0;i<DESKTOP_TRACE_STATUS_WORDS;i++)
            atomic_store_explicit(&trace_status[i],values[i],memory_order_relaxed);
    }
}
void desktop_sdio_status(uint32_t out[DESKTOP_TRACE_STATUS_WORDS])
{
    for(unsigned i=0;i<DESKTOP_TRACE_STATUS_WORDS;i++)
        out[i]=atomic_load_explicit(&trace_status[i],memory_order_relaxed);
}
int desktop_sdio_event(uint32_t out[DESKTOP_TRACE_EVENT_WORDS])
{
    uint32_t tail=atomic_load_explicit(&event_tail,memory_order_relaxed);
    if(tail==atomic_load_explicit(&event_head,memory_order_acquire))return 0;
    struct event e=events[tail%QUEUE_SIZE];
    out[0]=e.first;out[1]=e.tail;out[2]=e.ocr;out[3]=e.irq_flags;
    out[4]=e.tail_gap_us;out[5]=e.work_us;out[6]=e.launch_us;
    out[7]=e.fast_query;out[8]=e.action;
    atomic_store_explicit(&event_tail,tail+1U,memory_order_release);
    return 1;
}
