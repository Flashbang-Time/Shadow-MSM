// SPDX-License-Identifier: GPL-3.0-only
#include "boot_image.h"
#include "boot_storage.h"
#include <string.h>
int sb_image_parse(struct sb_image *out, const uint8_t h[512], uint32_t file_size)
{
    if (memcmp(h, "SMPBOOT1", 8) || sb_u32(h + 8) != 1 || sb_u32(h + 12) != 3 ||
        ~sb_crc32(UINT32_MAX, h, 508) != sb_u32(h + 508)) return -1;
    struct sb_image m = {0};
    m.total = sb_u32(h + 16); m.runtime_end = sb_u32(h + 20);
    if (m.total != file_size || m.total > 0x600000U || m.runtime_end > 0x780000U ||
        m.runtime_end < 0x209000U) return -1;
    uint32_t previous = 512;
    const uint32_t addresses[3] = {0x208000U, 0x1f80000U, 0x1000000U};
    const uint32_t limits[3] = {m.runtime_end - 0x208000U, 0x10000U, 0x10000U};
    const uint32_t minimum[3] = {0x1000U, 40U, 4U};
    for (unsigned i = 0; i < 3; i++) {
        const uint8_t *p = h + 32 + i * 24;
        struct sb_image_entry *e = &m.entry[i];
        e->offset = sb_u32(p + 4); e->size = sb_u32(p + 8);
        e->crc = sb_u32(p + 12); e->address = sb_u32(p + 16);
        if (sb_u32(p) != i + 1 || sb_u32(p + 20) || e->address != addresses[i] ||
            (e->offset & 511U) || e->offset != previous || e->size < minimum[i] ||
            e->size > limits[i] || e->offset > m.total || e->size > m.total - e->offset) return -1;
        previous = e->offset + ((e->size + 511U) & ~511U);
    }
    if (previous != m.total) return -1;
    *out = m; return 0;
}
