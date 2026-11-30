// SPDX-License-Identifier: GPL-3.0-only
#include "boot_fat32.h"
#include "boot_image.h"
#include "boot_storage.h"
#include "boot_io.h"
#include "card.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned partitioned, fail_read, reads;
static uint32_t bad_next;
static void p32(uint8_t *p, uint32_t v) { for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(i*8)); }
static void p16(uint8_t *p, unsigned v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static int sector(void *ctx, uint32_t lba, uint8_t b[512])
{
    (void)ctx; reads++; if (fail_read || lba >= 80000) return -1;
    memset(b, 0, 512);
    if (partitioned && !lba) {
        b[510]=0x55;b[511]=0xaa;b[450]=0x0c;p32(b+454,100);p32(b+458,70000);return 0;
    }
    if (partitioned) { if (lba<100) return -1; lba-=100; }
    if (!lba) {
        p16(b+11,512);b[13]=1;p16(b+14,32);b[16]=1;
        p32(b+32,70000);p32(b+36,600);p32(b+44,2);b[510]=0x55;b[511]=0xaa;
    } else if (lba==32) {
        p32(b+8,0x0fffffff);p32(b+12,bad_next?bad_next:5);p32(b+20,0x0fffffff);
    } else if (lba==632) {
        memcpy(b,"SHADOW  BIN",11);b[11]=0x20;p16(b+26,3);p32(b+28,600);
    } else if (lba==633 || lba==635) {
        memset(b,lba==633?0x3c:0xa7,512);
    }
    return 0;
}
int boot_sd_init(uint32_t *capacity) { *capacity=80000;return 0; }
int boot_sd_read(uint32_t lba, uint8_t b[512]) { return sector(NULL,lba,b); }
static uint8_t reg(uint32_t address) { uint8_t b=0;assert(!boot_io_access(address,0,&b));return b; }
static void put(uint32_t address,uint8_t b) { assert(!boot_io_access(address,1,&b)); }
static void request(uint32_t lba,uint8_t seq)
{
    for(unsigned i=0;i<4;i++)put(SB_LBA+i,(uint8_t)(lba>>(8*i)));
    put(SB_REQUEST,seq);
}
int main(int argc, char **argv)
{
    assert(~sb_crc32(UINT32_MAX,(const uint8_t *)"123456789",9)==0xcbf43926U);
    if (argc > 1) {
        FILE *file=fopen(argv[1],"rb");assert(file);
        uint8_t header[512];assert(fread(header,1,512,file)==512);
        assert(!fseek(file,0,SEEK_END));long length=ftell(file);assert(length>512);
        struct sb_image real;assert(!sb_image_parse(&real,header,(uint32_t)length));
        fclose(file);
    }
    struct sb_fat f;uint8_t b[512];
    for(partitioned=0;partitioned<2;partitioned++) {
        assert(!sb_fat_open(&f,sector,NULL,80000,"SHADOW  BIN") && f.size==600);
        assert(!sb_fat_read(&f,0,b) && b[511]==0x3c);
        assert(!sb_fat_read(&f,512,b) && b[0]==0xa7 && b[87]==0xa7 && b[88]==0);
        assert(!sb_fat_read(&f,0,b) && b[0]==0x3c); /* Rewind fragmented file. */
        assert(sb_fat_read(&f,1,b) && sb_fat_read(&f,1024,b));
        bad_next=3;assert(sb_fat_read(&f,512,b));bad_next=0;
        fail_read=1;assert(sb_fat_read(&f,0,b));fail_read=0;
    }
    partitioned=0;
    assert(sb_fat_open(&f,sector,NULL,20,"SHADOW  BIN"));
    assert(sb_fat_open(&f,sector,NULL,80000,"ABSENT  BIN"));
    struct sb_image image;
    memset(b,0,512);memcpy(b,"SMPBOOT1",8);p32(b+8,1);p32(b+12,3);
    p32(b+16,5632);p32(b+20,0x752020);
    const uint32_t offsets[]={512,4608,5120},sizes[]={4096,40,4},addr[]={0x208000,0x1f80000,0x1000000};
    for(unsigned i=0;i<3;i++) {
        uint8_t *p=b+32+24*i;p32(p,i+1);p32(p+4,offsets[i]);p32(p+8,sizes[i]);p32(p+16,addr[i]);
    }
    p32(b+508,~sb_crc32(UINT32_MAX,b,508));assert(!sb_image_parse(&image,b,5632));
    b[34]^=1;assert(sb_image_parse(&image,b,5632));b[34]^=1;
    p32(b+48,0x800000);p32(b+508,~sb_crc32(UINT32_MAX,b,508));
    assert(sb_image_parse(&image,b,5632)); /* Cannot target resident monitor. */
    p32(b+48,addr[0]);p32(b+20,0x800001);p32(b+508,~sb_crc32(UINT32_MAX,b,508));
    assert(sb_image_parse(&image,b,5632));
    boot_io_init();assert(reg(SB_STATE)==0);boot_io_poll();assert(reg(SB_STATE)==SB_READY);
    request(633,1);assert(reg(SB_STATE)==SB_BUSY);
    uint8_t v=0;assert(boot_io_access(SB_DATA,0,&v));
    put(SB_REQUEST,1); /* Duplicate commit while busy. */
    boot_io_poll();assert(reg(SB_ACK)==1 && reg(SB_STATE)==SB_READY && reg(SB_DATA)==0x3c);
    uint32_t crc=0;for(unsigned i=0;i<4;i++)crc|=(uint32_t)reg(SB_CRC+i)<<(i*8);
    memset(b,0x3c,512);assert(crc==~sb_crc32(UINT32_MAX,b,512));
    unsigned before=reads;put(SB_REQUEST,1);boot_io_poll();assert(reads==before);
    request(80000,2);boot_io_poll();assert(reg(SB_STATE)==SB_FAILED && reg(SB_ACK)==2);
    request(635,3);boot_io_poll();assert(reg(SB_STATE)==SB_READY && reg(SB_DATA)==0xa7);
    struct echo_card endpoint={.ready=1,.addressed=1,.selected=1};uint32_t wire[2];
    struct probe_frame frame={.cmd=52,.valid=true,.arg=SB_BASE<<9};
    assert(echo_card_command(&endpoint,frame,wire));
    assert((((wire[0]<<8)|(wire[1]>>8))&0xffffU)==0x1042U);
    frame.arg=0x88000000U|(SB_LBA<<9)|42; /* Standard RAW returns staged byte. */
    assert(echo_card_command(&endpoint,frame,wire));
    assert((((wire[0]<<8)|(wire[1]>>8))&0xffffU)==0x102aU);
    frame.arg=0x100U<<9; /* Desktop remains routed to its own endpoint. */
    assert(echo_card_command(&endpoint,frame,wire));
    assert((((wire[0]<<8)|(wire[1]>>8))&0xcb00U)==0);
    for(unsigned n=4;n<270;n++) { request(633,(uint8_t)(n%255+1));boot_io_poll(); }
    puts("PASS: FAT32 superfloppy/MBR, fragmented reads, EOF padding, faults, image RAM bounds, sector CRC, mailbox retries/wrap");
    return 0;
}
