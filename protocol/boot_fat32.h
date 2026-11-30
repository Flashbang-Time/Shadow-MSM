/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_BOOT_FAT32_H
#define SHADOW_BOOT_FAT32_H
#include <stdint.h>
typedef int (*sb_read_sector)(void *, uint32_t, uint8_t [512]);
/* Read-only, 512-byte sectors, FAT32 root, short filenames. No allocator. */
struct sb_fat {
    sb_read_sector read;
    void *context;
    uint32_t capacity, base, total, fat, fat_size, data, clusters, root;
    uint32_t first, size, current, current_index;
    uint8_t spc;
    uint8_t sector[512];
};
int sb_fat_open(struct sb_fat *, sb_read_sector, void *, uint32_t capacity,
                const char name[11]);
/* Offset must be sector-aligned. Last sector is zero-padded past EOF. */
int sb_fat_read(struct sb_fat *, uint32_t offset, uint8_t out[512]);
#endif
