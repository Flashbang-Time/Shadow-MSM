// SPDX-License-Identifier: GPL-3.0-only
/* Passive ADC0/GP26 -> finite DMA window, triggered on a host frame prefix. */
#include "adc_probe.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include <stdatomic.h>
#include <string.h>
static uint16_t samples[ADC_PROBE_SAMPLES];
static uint32_t result[ADC_PROBE_WORDS];
static _Atomic uint32_t requests;
static _Atomic bool published;
static uint32_t handled,sequence,armed_at;
static volatile uint32_t started_at,trigger_flags;
static volatile uint32_t ended_at;
static volatile bool finished;
static volatile unsigned phase; /* 0 idle, 1 armed, 2 converting; core 1/its IRQs */
static int channel;
static void dma_done(void)
{
    uint32_t mask=1U<<(unsigned)channel;
    if(!(dma_hw->ints0&mask))return;
    dma_hw->ints0=mask;
    adc_run(false);
    ended_at=time_us_32();
    finished=true;
}
static bool stop_adc(void)
{
    adc_run(false);
    uint32_t start=time_us_32();
    while(!(adc_hw->cs&ADC_CS_READY_BITS))
        if((uint32_t)(time_us_32()-start)>1000U)return false;
    while(!adc_fifo_is_empty())(void)adc_fifo_get();
    return true;
}
void adc_probe_init(void)
{
    adc_init();
    adc_gpio_init(26); /* ADC0: function NULL, digital input/pulls disabled, never output. */
    adc_select_input(0);adc_set_round_robin(0);adc_set_clkdiv(0);
    channel=dma_claim_unused_channel(true);
    irq_set_exclusive_handler(DMA_IRQ_0,dma_done);
    irq_set_priority(DMA_IRQ_0,0x80); /* PIO priority 0 remains higher. */
    irq_set_enabled(DMA_IRQ_0,true);
}
void adc_probe_request(void)
{
    uint32_t n=atomic_load_explicit(&requests,memory_order_relaxed);
    atomic_store_explicit(&requests,n+1U,memory_order_release);
}
void adc_probe_trigger(uint32_t flags)
{
    if(phase!=1)return;
    started_at=time_us_32();trigger_flags=flags;finished=false;phase=2;
    adc_run(true); /* DMA is already armed; no FIFO/configuration work here. */
}
static void complete(uint32_t status,uint32_t count)
{
    memset(result,0,sizeof(result));
    result[0]=sequence;result[1]=status;
    result[7]=adc_hw->fcs&(ADC_FCS_OVER_BITS|ADC_FCS_UNDER_BITS);
    result[8]=clock_get_hz(clk_adc);
    result[9]=status==0?(uint32_t)(ended_at-started_at):0;
    result[10]=started_at;result[11]=trigger_flags;
    __dmb();
    adc_probe_analyze(samples,count,result);
    phase=0;
    atomic_store_explicit(&published,true,memory_order_release);
}
void adc_probe_poll(void)
{
    uint32_t now=time_us_32();
    if(phase==2 && finished) {
        dma_channel_set_irq0_enabled((unsigned)channel,false);
        complete(0,ADC_PROBE_SAMPLES);
        return;
    }
    if((phase==1 && (uint32_t)(now-armed_at)>5000000U) ||
       (phase==2 && (uint32_t)(now-started_at)>20000U)) {
        uint32_t status=phase==1?1U:2U;
        dma_channel_set_irq0_enabled((unsigned)channel,false);
        adc_run(false);dma_channel_abort((unsigned)channel);
        dma_hw->ints0=1U<<(unsigned)channel;
        complete(status,0);
        return;
    }
    uint32_t n=atomic_load_explicit(&requests,memory_order_acquire);
    if(phase || n==handled || atomic_load_explicit(&published,memory_order_acquire))return;
    handled=n;sequence++;started_at=trigger_flags=0;
    if(!stop_adc()) {complete(4,0);return;}
    adc_hw->fcs=ADC_FCS_OVER_BITS|ADC_FCS_UNDER_BITS;
    adc_fifo_setup(true,true,1,true,false);
    dma_channel_config config=dma_channel_get_default_config((unsigned)channel);
    channel_config_set_transfer_data_size(&config,DMA_SIZE_16);
    channel_config_set_read_increment(&config,false);
    channel_config_set_write_increment(&config,true);
    channel_config_set_dreq(&config,DREQ_ADC);
    channel_config_set_high_priority(&config,true);
    dma_hw->ints0=1U<<(unsigned)channel;
    dma_channel_set_irq0_enabled((unsigned)channel,true);
    dma_channel_configure((unsigned)channel,&config,samples,&adc_hw->fifo,ADC_PROBE_SAMPLES,true);
    finished=false;armed_at=now;phase=1;
}
int adc_probe_result(uint32_t out[ADC_PROBE_WORDS])
{
    if(!atomic_load_explicit(&published,memory_order_acquire))return 0;
    memcpy(out,result,sizeof(result));
    atomic_store_explicit(&published,false,memory_order_release);
    return 1;
}
