// SPDX-License-Identifier: GPL-3.0-only
#include "adc_probe.h"
void adc_probe_analyze(const uint16_t *samples,uint32_t count,uint32_t out[ADC_PROBE_WORDS])
{
    out[2]=out[3]=out[4]=out[5]=out[6]=0;
    for(unsigned i=12;i<ADC_PROBE_WORDS;i++)out[i]=0;
    if(count>ADC_PROBE_SAMPLES || (count && !samples)) {out[1]=3;return;}
    out[2]=count;
    uint32_t minimum=4095,maximum=0,sum=0,errors=0;
    for(uint32_t i=0;i<count;i++) {
        if(samples[i]&0x8000U) {errors++;continue;}
        uint32_t raw=samples[i]&4095U;
        if(raw<minimum)minimum=raw;
        if(raw>maximum)maximum=raw;
        sum+=raw;
        out[12+(raw>>9)]++;
    }
    out[3]=count>errors?minimum:0;out[4]=maximum;out[5]=sum;out[6]=errors;
}
