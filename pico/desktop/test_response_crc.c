// SPDX-License-Identifier: GPL-3.0-only
#ifdef NDEBUG
#error Tests require assertions
#endif
#include "card.h"
#include <assert.h>
#include <stdio.h>
static uint8_t reference_crc(uint32_t first,uint8_t fifth)
{
    uint8_t bytes[5]={(uint8_t)(first>>24),(uint8_t)(first>>16),
                      (uint8_t)(first>>8),(uint8_t)first,fifth};
    unsigned crc=0;
    for(unsigned i=0;i<5;i++)
        for(int bit=7;bit>=0;bit--) {
            unsigned feedback=((crc>>6)^(bytes[i]>>bit))&1U;
            crc=((crc<<1)&127U)^(feedback?9U:0U);
        }
    return (uint8_t)crc;
}
int main(void)
{
    struct echo_card c={.ready=1,.addressed=1,.selected=1};
    for(unsigned value=0;value<256;value++) {
        struct probe_frame f={.cmd=52,.valid=true,
            .arg=UINT32_C(0x80000000)|(SL_INPUT0<<9)|value};
        uint32_t wire[2];assert(echo_card_command(&c,f,wire));
        assert(wire[0]==UINT32_C(0x34000010));
        assert((wire[1]>>8)==value);
        assert((wire[1]&255U)==((unsigned)reference_crc(wire[0],(uint8_t)value)<<1|1U));
        if(value==0x7c)printf("R5 byte 7c expected wire=%08x%04x\n",wire[0],wire[1]);
    }
    puts("PASS: all 256 CMD52 write echo R5 CRCs against independent bitwise polynomial");
    return 0;
}
