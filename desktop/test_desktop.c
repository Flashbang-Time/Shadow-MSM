// SPDX-License-Identifier: GPL-3.0-only
#ifdef NDEBUG
#error Tests require assertions
#endif
#include "desktop_io.h"
#include "desktop_model.h"
#include "desktop_scene.h"
#include "card.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static struct sd_scene scene;
static struct echo_card endpoint;
static uint8_t dirty[SMD_TILES],seq;
static uint32_t usb_seq;
static uint8_t access(uint32_t address,int write,uint8_t *value)
{
    uint32_t wire[2];
    struct probe_frame f={.cmd=52,.arg=(write?UINT32_C(0x80000000):0)|(address<<9)|(write?*value:0),.valid=true};
    assert(echo_card_command(&endpoint,f,wire));
    assert((wire[0]>>24)==52);
    assert(((wire[1]>>1)&127U)==probe_crc7(wire[0],wire[1]>>8));
    uint32_t body=(wire[0]<<8)|(wire[1]>>8);*value=(uint8_t)body;
    return (uint8_t)((body>>8)&0xcbU);
}
static void write_reg(uint32_t a,uint8_t v) {uint8_t original=v;assert(!access(a,1,&v));assert(v==original);}
static uint8_t read_reg(uint32_t a) {uint8_t v=0;assert(!access(a,0,&v));return v;}
static void drain(void)
{
    struct sd_queued q;
    while(desktop_io_next(&q)){assert(sd_scene_apply(&scene,q.data,q.size,dirty));desktop_io_applied(&q);}
}
static void stage(const uint8_t *p,size_t n) {write_reg(SD_GPU_RESET,0xa5);for(size_t i=0;i<n;i++)write_reg(SD_GPU_DATA,p[i]);}
static int send(void *ctx,uint8_t *p,size_t n)
{
    (void)ctx;assert(sd_packet_valid(p,n));assert(read_reg(SD_GPU_STATE)&1U);stage(p,n);
    write_reg(SD_GPU_COMMIT,++seq);assert(read_reg(SD_GPU_ACK)==seq);drain();assert(read_reg(SD_GPU_DONE)==seq);return 0;
}
static void setup(void)
{
    desktop_io_init();echo_card_reset(&endpoint);sd_scene_init(&scene);
    uint32_t wire[2];struct probe_frame f={.cmd=0,.valid=true};assert(!echo_card_command(&endpoint,f,wire));
    f.cmd=5;f.arg=0;assert(echo_card_command(&endpoint,f,wire));
    assert(((wire[0]<<8)|(wire[1]>>8))==0x10300000);
    f.arg=0x00300000;assert(echo_card_command(&endpoint,f,wire));
    f.cmd=3;f.arg=0;assert(echo_card_command(&endpoint,f,wire));
    f.cmd=7;f.arg=0x00010000;assert(echo_card_command(&endpoint,f,wire));
    assert(read_reg(0xf0)=='S' && read_reg(0xf1)=='M' && read_reg(0xf3)==3);
}
static void commit_validation(void)
{
    uint8_t text[SD_PACKET_MAX]={SD_TEXT,0,0,1};
    text[10]=1;memset(text+11,'A',SD_TEXT_MAX);
    size_t n=sd_packet_finish(text,11+SD_TEXT_MAX);
    assert(n==61 && sd_packet_valid(text,n));
    /* Reject a changed byte at every position, including both CRC bytes. */
    for(size_t i=0;i<n;i++){
        text[i]^=1;stage(text,n);uint8_t v=1;
        assert(access(SD_GPU_COMMIT,1,&v)==8);text[i]^=1;
    }
    stage(text,n);write_reg(SD_GPU_COMMIT,1);
    struct sd_queued q;assert(desktop_io_next(&q));
    assert(q.size==n && !memcmp(q.data,text,n));
    /* A valid CRC cannot legalize malformed packet fields. */
    text[10]=0;n=sd_packet_finish(text,11+SD_TEXT_MAX);
    stage(text,n);uint8_t v=2;assert(access(SD_GPU_COMMIT,1,&v)==8);
    /* Reset discards a partial packet and its running CRC. */
    write_reg(SD_GPU_RESET,0xa5);write_reg(SD_GPU_DATA,0xff);
    uint8_t fence[SD_PACKET_MAX]={SD_FENCE};n=sd_packet_finish(fence,1);
    stage(fence,n);write_reg(SD_GPU_COMMIT,2);assert(desktop_io_next(&q));
    assert(q.size==n && !memcmp(q.data,fence,n));
    desktop_io_session();stage(fence,n);write_reg(SD_GPU_COMMIT,3);
    assert(desktop_io_next(&q));assert(!desktop_io_next(&q));
}
static void event(struct sd_desktop *m,unsigned kind,unsigned down,unsigned key,int x,int y)
{
    uint8_t e[12]={(uint8_t)kind,(uint8_t)down};sd_put16(e+2,(uint16_t)key);sd_put16(e+4,(uint16_t)x);sd_put16(e+6,(uint16_t)y);
    assert(!sd_desktop_input(m,e,send,NULL));
}
static void packet(FILE *f,uint8_t type,uint8_t *p,size_t n)
{
    uint8_t bytes[SMD_MAX_PACKET];size_t size=smd_packet(bytes,sizeof(bytes),type,++usb_seq,p,(uint32_t)n);
    assert(size && fwrite(bytes,1,size,f)==size);
}
static void frame(FILE *f,unsigned id)
{
    uint8_t p[SMD_MAX_PAYLOAD];
    if(!id){sd_put16(p,960);sd_put16(p+2,540);sd_put16(p+4,32);sd_put16(p+6,16);smd_put32(p+8,1);packet(f,SMD_HELLO,p,12);}
    sd_put16(p,scene.background);packet(f,SMD_CLEAR,p,2);
    for(unsigned i=0;i<SMD_TILES;i++){size_t n=sd_scene_tile(&scene,i,p);assert(n>=8&&n<=sizeof(p));packet(f,SMD_TILE,p,n);}
    smd_put32(p,id);smd_put32(p+4,id*1000);smd_put32(p+8,SMD_TILES);packet(f,SMD_PRESENT,p,12);
}
static void raw_image(FILE *f)
{
    static uint8_t image[960*540*2];uint8_t p[SMD_MAX_PAYLOAD];
    for(unsigned i=0;i<SMD_TILES;i++){
        sd_scene_tile(&scene,i,p);unsigned x=sd_get16(p),y=sd_get16(p+2),w=sd_get16(p+4),h=sd_get16(p+6);
        for(unsigned row=0;row<h;row++)memcpy(image+2*((y+row)*960+x),p+8+row*w*2,w*2);
    }
    assert(fwrite(image,1,sizeof(image),f)==sizeof(image));
}
int main(int argc,char **argv)
{
    uint16_t crc=0xffff;const char *vector="123456789";for(unsigned i=0;i<9;i++)crc=sd_crc16(crc,(uint8_t)vector[i]);assert(crc==0x29b1);
    setup();commit_validation();setup();char pi[24];sd_calculate_pi(pi);assert(!strcmp(pi,"3.141592653589"));
    /* The streaming extension retains standard CMD52 read-after-write. */
    uint32_t raw_wire[2];
    struct probe_frame raw_frame={.cmd=52,.valid=true,
        .arg=UINT32_C(0x88000000)|(SD_GPU_DATA<<9)|SD_FENCE};
    assert(echo_card_command(&endpoint,raw_frame,raw_wire));
    assert((((raw_wire[0]<<8)|(raw_wire[1]>>8))&0xffffU)==0x1001U);
    write_reg(SD_GPU_RESET,0xa5);
    uint8_t p[SD_PACKET_MAX]={SD_FENCE};size_t n=sd_packet_finish(p,1);assert(sd_packet_valid(p,n));
    p[1]^=1;assert(!sd_packet_valid(p,n));p[1]^=1;
    for(unsigned i=0;i<8;i++){stage(p,n);write_reg(SD_GPU_COMMIT,(uint8_t)(100+i));}
    assert(!(read_reg(SD_GPU_STATE)&1U));stage(p,n);uint8_t v=108;assert(access(SD_GPU_COMMIT,1,&v)==8);
    desktop_io_session();struct sd_queued q;assert(!desktop_io_next(&q));
    stage(p,n);write_reg(SD_GPU_COMMIT,109);stage(p,n);write_reg(SD_GPU_COMMIT,109);
    assert(desktop_io_next(&q));assert(!desktop_io_next(&q));
    uint8_t conflict[SD_PACKET_MAX]={SD_CLEAR,0,0};size_t cn=sd_packet_finish(conflict,3);stage(conflict,cn);v=109;assert(access(SD_GPU_COMMIT,1,&v)==8);
    write_reg(SD_GPU_RESET,0xa5);
    uint8_t e[12]={3,1,1};
    for(unsigned i=0;i<32;i++){e[4]=(uint8_t)i;assert(desktop_io_event(e));}assert(!desktop_io_event(e));
    assert((read_reg(SD_EVENT_STATE)&0x81U)==0x81U);
    for(unsigned i=0;i<32;i++){
        assert(read_reg(SD_EVENT_DATA+4)==i);uint8_t es=read_reg(SD_EVENT_SEQ);write_reg(SD_EVENT_POP,es);write_reg(SD_EVENT_POP,es);
    }
    write_reg(SD_EVENT_POP,0xa5);assert(!read_reg(SD_EVENT_STATE));
    struct sd_desktop m;sd_desktop_init(&m);assert(!sd_desktop_publish(&m,send,NULL));
    assert(scene.groups[0].visible && !scene.groups[1].visible && !scene.groups[2].visible);
    char name[512];FILE *record=NULL;
    if(argc>1){snprintf(name,sizeof(name),"%s/desktop.smusb",argv[1]);record=fopen(name,"wb");assert(record);frame(record,0);}
    event(&m,3,1,1,70,140);assert(m.windows[0].open && scene.groups[1].visible);event(&m,3,0,1,70,140);
    if(record)frame(record,1);
    event(&m,3,1,1,240,130);event(&m,2,0,0,300,230);event(&m,3,0,1,300,230);assert(m.windows[0].x==280 && m.windows[0].y==220);
    event(&m,1,1,'P',0,0);event(&m,1,1,32,0,0);assert(m.calculations==1 && !strcmp(m.pi,pi));
    assert(scene.objects[28].length==14 && !memcmp(scene.objects[28].text,pi,14));
    event(&m,3,1,1,820,195);assert(!m.windows[1].open);event(&m,3,0,1,820,195);
    event(&m,3,1,1,430,520);assert(m.windows[1].open);event(&m,3,0,1,430,520);
    event(&m,3,1,1,300,230);event(&m,2,0,0,190,110);event(&m,3,0,1,190,110);
    event(&m,1,1,'P',0,0);event(&m,3,1,1,340,190);event(&m,2,0,0,390,230);event(&m,3,0,1,390,230);
    assert(m.windows[0].x==170 && m.windows[0].y==100 && m.windows[1].x==370 && m.windows[1].y==220);
    if(record){frame(record,2);fclose(record);snprintf(name,sizeof(name),"%s/desktop.rgb565",argv[1]);FILE *raw=fopen(name,"wb");assert(raw);raw_image(raw);fclose(raw);}
    /* Taskbar actions must change app state, not just decorate the scene. */
    event(&m,3,1,1,190,522); assert(m.windows[0].open && m.focus==0);
    event(&m,3,1,1,190,522); assert(!m.windows[0].open && !scene.groups[1].visible);
    event(&m,3,1,1,190,522); assert(m.windows[0].open && scene.groups[1].visible);
    assert(scene.objects[2].color==0x1b18);
    event(&m,3,1,1,30,522); assert(m.menu && scene.groups[3].visible);
    event(&m,3,1,1,40,470); assert(!m.menu && m.windows[1].open && m.focus==1);
    assert(!scene.groups[3].visible && scene.objects[3].color==0x1b18);
    event(&m,3,1,1,30,522); event(&m,1,1,27,0,0);
    assert(!m.menu && m.windows[1].open);
    event(&m,1,1,27,0,0); assert(!m.windows[1].open && m.focus==0);
    event(&m,3,1,1,m.windows[0].x+10,m.windows[0].y+10);
    event(&m,2,0,0,20,12); event(&m,3,0,1,20,12);
    assert(m.windows[0].y==2); /* No obsolete banner exclusion zone. */
    uint8_t guarded[SMD_MAX_PAYLOAD+32];memset(guarded,0xa5,sizeof(guarded));
    assert(sd_scene_tile(&scene,SMD_TILES-1,guarded+16)==776);
    for(unsigned i=0;i<16;i++)assert(guarded[i]==0xa5 && guarded[SMD_MAX_PAYLOAD+16+i]==0xa5);
    puts("PASS: CMD52 endpoint + command CRC/backpressure/idempotence + event FIFO/overflow + desktop apps/drag/close + integer Pi + tile bounds");
    return 0;
}
