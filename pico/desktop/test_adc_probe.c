// SPDX-License-Identifier: GPL-3.0-only
#ifdef NDEBUG
#error Tests require assertions
#endif
#include "adc_probe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    uint32_t out[ADC_PROBE_WORDS]={123,0};
    uint16_t mixed[]={0,2048,4095,0x8000,1024};
    adc_probe_analyze(mixed,5,out);
    assert(out[0]==123 && out[1]==0 && out[2]==5);
    assert(out[3]==0 && out[4]==4095 && out[5]==7167 && out[6]==1);
    assert(out[12]==1 && out[14]==1 && out[16]==1 && out[19]==1);
    uint16_t errors[]={0x8000,0x8fff};
    adc_probe_analyze(errors,2,out);
    assert(out[3]==0 && out[4]==0 && out[5]==0 && out[6]==2);
    for(unsigned i=12;i<ADC_PROBE_WORDS;i++)assert(!out[i]);
    static uint16_t maximum[ADC_PROBE_SAMPLES];
    for(unsigned i=0;i<ADC_PROBE_SAMPLES;i++)maximum[i]=4095;
    adc_probe_analyze(maximum,ADC_PROBE_SAMPLES,out);
    assert(out[3]==4095 && out[4]==4095 && out[5]==ADC_PROBE_SAMPLES*4095U);
    assert(out[19]==ADC_PROBE_SAMPLES && out[6]==0);
    adc_probe_analyze(mixed,ADC_PROBE_SAMPLES+1,out);
    assert(out[1]==3 && out[2]==0);
    out[1]=0;adc_probe_analyze(NULL,0,out);assert(!out[1] && !out[2]);
    adc_probe_analyze(NULL,1,out);assert(out[1]==3 && out[2]==0);
    puts("PASS: ADC min/max/sum/error exclusion/histogram/bounds; no hardware accessed");
    return 0;
}
