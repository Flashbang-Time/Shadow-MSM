// SPDX-License-Identifier: GPL-3.0-only
#include "boot_fat32.h"
#include "boot_storage.h"
#include <string.h>
static unsigned u16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static int valid_cluster(const struct sb_fat *f, uint32_t c)
{
    return c >= 2 && c - 2 < f->clusters;
}
static int read_at(struct sb_fat *f, uint32_t lba)
{
    if (lba < f->base || lba - f->base >= f->total) return -1;
    return f->read(f->context, lba, f->sector);
}
static int next(struct sb_fat *f, uint32_t cluster, uint32_t *out)
{
    if (!valid_cluster(f, cluster) || cluster / 128 >= f->fat_size) return -1;
    if (read_at(f, f->fat + cluster / 128)) return -1;
    *out = sb_u32(f->sector + (cluster % 128) * 4) & 0x0fffffffU;
    return 0;
}
static int bpb(struct sb_fat *f, uint32_t base, uint32_t limit)
{
    const uint8_t *s = f->sector;
    uint32_t total = sb_u32(s + 32), fat = sb_u32(s + 36);
    uint32_t reserved = u16(s + 14), nfats = s[16], spc = s[13];
    if (s[510] != 0x55 || s[511] != 0xaa || u16(s + 11) != 512 ||
        u16(s + 17) || u16(s + 19) || u16(s + 22) || u16(s + 42) ||
        !spc || spc > 128 || (spc & (spc - 1)) || !reserved ||
        !nfats || nfats > 2 || !fat || !total || total > limit ||
        base >= f->capacity || total > f->capacity - base ||
        fat > (total - 1) / nfats || reserved >= total - nfats * fat) return -1;
    uint32_t start = reserved + nfats * fat;
    uint32_t clusters = (total - start) / spc;
    if (clusters < 65525 || clusters > 0x0fffffeeU ||
        fat < (clusters + 2U + 127U) / 128U) return -1;
    uint32_t active = 0, flags = u16(s + 40);
    if (flags & 0x80U) { active = flags & 15U; if (active >= nfats) return -1; }
    f->base = base; f->total = total; f->spc = (uint8_t)spc;
    f->fat = base + reserved + active * fat; f->fat_size = fat;
    f->data = base + start; f->clusters = clusters;
    f->root = sb_u32(s + 44);
    return valid_cluster(f, f->root) ? 0 : -1;
}
int sb_fat_open(struct sb_fat *f, sb_read_sector read, void *ctx, uint32_t capacity,
                const char name[11])
{
    memset(f, 0, sizeof(*f)); f->read = read; f->context = ctx; f->capacity = capacity;
    if (!read || !capacity || read(ctx, 0, f->sector)) return -1;
    if (bpb(f, 0, capacity)) {
        if (f->sector[510] != 0x55 || f->sector[511] != 0xaa) return -1;
        uint32_t part[4], count[4];
        for (unsigned i = 0; i < 4; i++) {
            const uint8_t *p = f->sector + 446 + i * 16;
            part[i] = (p[4] == 0x0b || p[4] == 0x0c) ? sb_u32(p + 8) : 0;
            count[i] = sb_u32(p + 12);
        }
        int found = 0;
        for (unsigned i = 0; i < 4; i++) {
            if (!part[i] || part[i] >= capacity || count[i] > capacity - part[i]) continue;
            if (!read(ctx, part[i], f->sector) && !bpb(f, part[i], count[i])) {
                found = 1; break;
            }
        }
        if (!found) return -1;
    }
    uint32_t cluster = f->root;
    /* Directory scan is bounded even for a cyclic chain. Boot root only. */
    for (unsigned hops = 0; hops < 1024 && valid_cluster(f, cluster); hops++) {
        for (unsigned sector = 0; sector < f->spc; sector++) {
            if (read_at(f, f->data + (cluster - 2) * f->spc + sector)) return -1;
            for (unsigned at = 0; at < 512; at += 32) {
                const uint8_t *p = f->sector + at;
                if (!p[0]) return -1;
                if (p[0] == 0xe5 || (p[11] & 0x18U) || p[11] == 0x0f || memcmp(p, name, 11)) continue;
                f->first = ((uint32_t)u16(p + 20) << 16) | u16(p + 26);
                f->size = sb_u32(p + 28);
                f->current = f->first;
                uint32_t sectors = f->size / 512U + !!(f->size % 512U);
                if (!f->size || !valid_cluster(f, f->first) ||
                    sectors / f->spc + !!(sectors % f->spc) > f->clusters) return -1;
                return 0;
            }
        }
        uint32_t following;
        if (next(f, cluster, &following) || following == cluster) return -1;
        cluster = following;
    }
    return -1;
}
int sb_fat_read(struct sb_fat *f, uint32_t offset, uint8_t out[512])
{
    if ((offset & 511U) || offset >= f->size) return -1;
    uint32_t index = (offset / 512U) / f->spc;
    if (index < f->current_index) { f->current = f->first; f->current_index = 0; }
    while (f->current_index < index) {
        uint32_t following;
        if (next(f, f->current, &following) || !valid_cluster(f, following) ||
            following == f->current) return -1;
        f->current = following; f->current_index++;
    }
    uint32_t lba = f->data + (f->current - 2) * f->spc + (offset / 512U) % f->spc;
    if (read_at(f, lba)) return -1;
    unsigned n = f->size - offset < 512 ? f->size - offset : 512;
    memcpy(out, f->sector, n); memset(out + n, 0, 512 - n);
    return 0;
}
