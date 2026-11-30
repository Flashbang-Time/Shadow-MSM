// SPDX-License-Identifier: GPL-3.0-only
#include "probe_io.h"
#include "sdcc_regs.h"
#include "boot_storage.h"
#include "boot_fat32.h"
#include "boot_image.h"
#include <string.h>
static struct sdcc_host host;
static struct sb_fat fat;
static struct sb_image image;
static uint8_t sector[512], sequence;
static uint32_t sector_count;
static uint32_t saved_md, saved_ns, saved_gate;
static unsigned source_saved;
int __aeabi_idiv0(int value)
{
    (void)value;
    print("PICO_BOOT FATAL divide by zero; power-cycle modem\r\n");
    for (;;) service(NULL);
}
static int settle(void)
{
    uint32_t start = ticks(NULL);
    for (unsigned n = 0; n < 1000000; n++) {
        service(NULL); if ((uint32_t)(ticks(NULL) - start) >= 4) return 0;
    }
    return -1;
}
static unsigned settle_error;
static void wr(void *ctx, uintptr_t address, uint32_t value)
{
    write32(ctx, address, value);
    if (address >= SHADOW_SDCC_BASE && address < SHADOW_SDCC_BASE + MCI_FIFO && settle())
        settle_error = 1;
}
static void gate(uint32_t value)
{
    uint32_t r = read32(NULL, SHADOW_CLK_BASE + SHADOW_CLK_GATES);
    write32(NULL, SHADOW_CLK_BASE + SHADOW_CLK_GATES, (r & ~SDCC_BIT(8)) | (value & SDCC_BIT(8)));
}
static void stop(void)
{
    sdcc_shutdown(&host);
    if (source_saved) {
        gate(SDCC_BIT(8));
        write32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_MD, saved_md);
        write32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_NS, saved_ns);
        gate(saved_gate); source_saved = 0;
    }
}
static int cmd(uint32_t op, uint32_t arg, enum sdcc_response type, uint32_t expected)
{
    struct sdcc_command c = {.opcode=op, .argument=arg, .type=type};
    int r = sdcc_request(&host, &c, NULL);
    if (!r && type != SDCC_NONE && c.response[0] != expected) r = SDCC_CARD;
    if (r) { print("PICO_BOOT command failure op/body/status="); hex(op); hex(c.response[0]);
        hex(read32(NULL, SHADOW_SDCC_BASE + MCI_STATUS)); }
    return r || settle_error ? -1 : 0;
}
static int access(uint32_t address, unsigned write, uint8_t *v)
{
    uint8_t original = *v;
    int r = sdio_cmd52(&host, 0, address, (uint8_t)write, 0, v);
    if (r || settle_error || (write && *v != original)) {
        print("PICO_BOOT register failure address="); hex(address); return -1;
    }
    return 0;
}
static int get(uint32_t address, uint8_t *v) { *v = 0; return access(address, 0, v); }
static int put(uint32_t address, uint8_t v) { return access(address, 1, &v); }
static int u32(uint32_t address, uint32_t *value)
{
    uint32_t result = 0;
    for (unsigned i = 0; i < 4; i++) {
        uint8_t v; if (get(address + i, &v)) return -1;
        result |= (uint32_t)v << (8 * i);
    }
    *value = result; return 0;
}
static int read_sector(void *ctx, uint32_t lba, uint8_t out[512])
{
    (void)ctx;
    for (unsigned attempt = 0; attempt < 3; attempt++) {
        for (unsigned i = 0; i < 4; i++) if (put(SB_LBA + i, (uint8_t)(lba >> (8 * i)))) return -1;
        if (++sequence == 0) sequence = 1;
        if (put(SB_REQUEST, sequence)) return -1;
        uint32_t start = ticks(NULL); uint8_t state = 0, ack = 0;
        unsigned n;
        for (n = 0; n < 4096; n++) {
            if (get(SB_STATE, &state)) return -1;
            if (state == SB_READY || state == SB_FAILED) {
                if (get(SB_ACK, &ack)) return -1;
                if (ack == sequence) break;
            }
            if ((uint32_t)(ticks(NULL) - start) >= 32768) return -1;
            service(NULL);
        }
        if (n == 4096) return -1;
        if (state != SB_READY) continue;
        uint32_t crc;
        if (u32(SB_CRC, &crc)) return -1;
        for (unsigned i = 0; i < 512; i++) if (get(SB_DATA + i, out + i)) return -1;
        if (~sb_crc32(UINT32_MAX, out, 512) == crc) { sector_count++; return 0; }
        print("PICO_BOOT sector CRC retry LBA="); hex(lba);
    }
    return -1;
}
static int connect(void)
{
    const struct sdcc_ops ops = {read32, wr, ticks, service, NULL};
    saved_md = read32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_MD);
    saved_ns = read32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_NS);
    saved_gate = read32(NULL, SHADOW_CLK_BASE + SHADOW_CLK_GATES); source_saved = 1;
    if (sdcc_init(&host, &ops, NULL)) return -1;
    wr(NULL, SHADOW_SDCC_BASE + MCI_CLOCK, 0); gate(SDCC_BIT(8));
    if (settle()) return -1;
    /* Exact entry 0 used by the physically working Linux desktop. */
    write32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_MD, UINT32_C(0x0001ff7a));
    write32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_NS, UINT32_C(0xff7b0100));
    gate(0); if (settle()) return -1;
    if (read32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_MD) != UINT32_C(0x0001ff7a) ||
        read32(NULL, SHADOW_CLK_BASE + SHADOW_SDCC0_NS) != UINT32_C(0xff7b0100)) return -1;
    wr(NULL, SHADOW_SDCC_BASE + MCI_CLOCK, 0x9113);
    if (cmd(0, 0, SDCC_NONE, 0) || cmd(5, 0, SDCC_R3, 0x10300000) ||
        cmd(5, 0x00300000, SDCC_R3, 0x90300000) || cmd(3, 0, SDCC_R1, 0x00010700) ||
        cmd(7, 0x00010000, SDCC_R1, 0x00000900)) return -1;
    const uint8_t magic[4] = {'B', 'T', 1, 1};
    for (unsigned i = 0; i < 4; i++) {
        uint8_t value; if (get(SB_BASE + i, &value) || value != magic[i]) return -1;
    }
    uint32_t start = ticks(NULL);
    for (unsigned n = 0; n < 8192; n++) {
        uint8_t state; if (get(SB_STATE, &state)) return -1;
        if (state == SB_FAILED) return -1;
        if (state == SB_READY) {
            if (get(SB_ACK, &sequence)) return -1;
            return 0;
        }
        if ((uint32_t)(ticks(NULL) - start) >= 98304) return -1;
    }
    return -1;
}
uint32_t probe_main(uint32_t mode)
{
    (void)diagnostic; /* Shared helper; do not log every byte transfer. */
    uint32_t midr; __asm__ volatile("mrc p15,0,%0,c0,c0,0" : "=r"(midr));
    if ((midr & 0xff0ffff0U) != 0x41069260U) return UINT32_MAX;
    print("PICO_BOOT_V1 read-only FAT32 / CMD52. No NAND or card writes.\r\n");
    uint32_t started = ticks(NULL);
    int r = connect();
    uint32_t capacity = 0;
    if (!r) r = u32(SB_CAPACITY, &capacity);
    if (!r) r = sb_fat_open(&fat, read_sector, NULL, capacity, "SHADOW  BIN");
    if (!r) r = sb_fat_read(&fat, 0, sector);
    if (!r) r = sb_image_parse(&image, sector, fat.size);
    if (r) { print("PICO_BOOT FAIL initialization/FAT32/header\r\n"); stop(); return UINT32_MAX; }
    print("PICO_BOOT card sectors/file bytes="); hex(capacity); hex(fat.size);
    if (mode != UINT32_C(0x50424f54)) {
        print("PICO_BOOT measured sectors/timer ticks (32768 Hz)=");
        hex(sector_count); hex(ticks(NULL) - started);
        print("PICO_BOOT PROBE PASS: FAT32 and boot header verified; Linux not entered.\r\n");
        stop(); return UINT32_C(0x50425031);
    }
    for (unsigned i = 0; i < 3; i++) {
        const struct sb_image_entry *e = &image.entry[i];
        uint32_t crc = UINT32_MAX;
        print("PICO_BOOT loading component="); hex(i + 1); print("Bytes="); hex(e->size);
        for (uint32_t offset = 0; offset < e->size; offset += 512) {
            if (sb_fat_read(&fat, e->offset + offset, sector)) { r = -1; break; }
            unsigned n = e->size - offset < 512 ? e->size - offset : 512;
            crc = sb_crc32(crc, sector, n);
            memcpy((void *)(uintptr_t)(e->address + offset), sector, n);
            if (!(offset & 0x1fffU)) { print("PICO_BOOT loaded="); hex(offset + n); }
        }
        if (r || ~crc != e->crc) {
            print("PICO_BOOT FAIL payload read/CRC; Linux not entered\r\n"); stop(); return UINT32_MAX;
        }
        print("PICO_BOOT component CRC PASS\r\n");
    }
    stop();
    print("PICO_BOOT PASS: Image, DTB, BL1 verified. Entering existing BL1.\r\n");
    barrier();
    uint32_t zero = 0;
    __asm__ volatile("mcr p15,0,%0,c7,c5,0" :: "r"(zero) : "memory");
    return ((uint32_t (*)(uint32_t,uint32_t,uint32_t))0x01000000U)(
        image.entry[0].size, image.entry[1].size, UINT32_C(0x494d4731));
}
