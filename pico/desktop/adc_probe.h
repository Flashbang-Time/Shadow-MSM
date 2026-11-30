/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DESKTOP_ADC_PROBE_H
#define DESKTOP_ADC_PROBE_H
#include <stdint.h>
#define ADC_PROBE_SAMPLES 2048U
#define ADC_PROBE_WORDS 20U
void adc_probe_init(void); /* core 1, GP26 input only */
void adc_probe_poll(void); /* core 1, no formatting in interrupts */
void adc_probe_trigger(uint32_t irq_flags); /* core 1 PIO prefix IRQ */
void adc_probe_request(void); /* core 0, one capture per request */
int adc_probe_result(uint32_t out[ADC_PROBE_WORDS]); /* core 0 */
void adc_probe_analyze(const uint16_t *samples,uint32_t count,uint32_t out[ADC_PROBE_WORDS]);
#endif
