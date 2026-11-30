// SPDX-License-Identifier: GPL-3.0-only
#include "sd_spi.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static spi_inst_t spi;
spi_inst_t *spi0=&spi;
static uint8_t queue[1024];
static unsigned used,at,legacy,poison,missing,clock_rate,last_arg,last_op,commands;
static uint32_t now;
void gpio_init(unsigned p) { assert(p==17); }
void gpio_put(unsigned p,bool v) { (void)v;assert(p==17); }
void gpio_set_dir(unsigned p,bool v) { assert(p==17 && v); }
void gpio_set_function(unsigned p,unsigned f) { assert((p==16||p==18||p==19)&&f==GPIO_FUNC_SPI); }
void gpio_pull_up(unsigned p) { assert(p==16); }
void sleep_ms(unsigned ms) { now+=ms*1000; }
uint32_t time_us_32(void) { now+=100;return now; }
unsigned spi_init(spi_inst_t *p,unsigned hz) { assert(p==spi0);clock_rate=hz;return hz; }
unsigned spi_set_baudrate(spi_inst_t *p,unsigned hz) { return spi_init(p,hz); }
static uint8_t take(void) { return at<used?queue[at++]:0xff; }
int spi_write_read_blocking(spi_inst_t *p,const uint8_t *out,uint8_t *in,size_t n)
{
    assert(p==spi0 && n==1 && *out==0xff);*in=take();return 1;
}
int spi_read_blocking(spi_inst_t *p,uint8_t fill,uint8_t *in,size_t n)
{
    assert(p==spi0 && fill==0xff);for(size_t i=0;i<n;i++)in[i]=take();return (int)n;
}
static void append_crc(unsigned start)
{
    unsigned crc=0;
    for(unsigned i=start;i<used;i++)for(unsigned bit=0;bit<8;bit++) {
        unsigned fb=((crc>>15)^(queue[i]>>(7-bit)))&1U;
        crc=((crc<<1)^(fb?0x1021U:0U))&0xffffU;
    }
    queue[used++]=(uint8_t)(crc>>8);queue[used++]=(uint8_t)(crc^(poison?1:0));
}
int spi_write_blocking(spi_inst_t *p,const uint8_t *b,size_t n)
{
    assert(p==spi0 && n==6 && at==used);used=at=0;
    unsigned crc=0;
    for(unsigned i=0;i<5;i++)for(unsigned bit=0;bit<8;bit++) {
        crc<<=1;if(((b[i]<<(bit))^(crc))&0x80U)crc^=0x09U;
    }
    assert((uint8_t)((crc<<1)|1)==b[5]);
    last_op=b[0]&63;last_arg=(unsigned)b[1]<<24|(unsigned)b[2]<<16|(unsigned)b[3]<<8|b[4];commands++;
    if(missing)return 6;
    switch(last_op) {
    case 0:assert(b[5]==0x95);queue[used++]=1;break;
    case 8:
        assert(b[5]==0x87);queue[used++]=legacy?5:1;
        if(!legacy){queue[used++]=0;queue[used++]=0;queue[used++]=1;queue[used++]=0xaa;}
        break;
    case 55:queue[used++]=1;break;
    case 41:assert(last_arg==(legacy?0:0x40000000U));queue[used++]=0;break;
    case 58:
        queue[used++]=0;queue[used++]=legacy?0x80:0xc0;
        queue[used++]=0x30;queue[used++]=0;queue[used++]=0;break;
    case 16:assert(legacy&&last_arg==512);queue[used++]=0;break;
    case 59:assert(last_arg==1);queue[used++]=0;break;
    case 9: {
        queue[used++]=0;queue[used++]=0xfe;unsigned start=used;
        memset(queue+used,0,16);used+=16;
        if(legacy){queue[start+5]=9;queue[start+7]=0xff;queue[start+8]=0xc0;}
        else {queue[start]=0x40;queue[start+9]=15;}
        append_crc(start);break;
    }
    case 17: {
        queue[used++]=0;queue[used++]=0xfe;unsigned start=used;
        for(unsigned i=0;i<512;i++)queue[used++]=(uint8_t)i;
        append_crc(start);break;
    }
    default:assert(0);
    }
    return 6;
}
int main(void)
{
    uint32_t sectors;uint8_t block[512];
    for(legacy=0;legacy<2;legacy++) {
        assert(!boot_sd_init(&sectors) && sectors==(legacy?4096U:16384U));
        assert(clock_rate==4000000);
        assert(!boot_sd_read(7,block) && last_op==17 && last_arg==(legacy?3584U:7U));
        for(unsigned i=0;i<512;i++)assert(block[i]==(uint8_t)i);
        poison=1;assert(boot_sd_read(0,block));poison=0;
        unsigned before=commands;assert(boot_sd_read(sectors,block) && commands==before);
    }
    missing=1;assert(boot_sd_init(&sectors) && !sectors);
    assert(boot_sd_read(0,block));
    puts("PASS: SD SPI command CRC7, SDHC/SDSC addressing, CSD capacity, data CRC16, bounds and missing card");
    return 0;
}
