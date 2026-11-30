/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_BOOT_IMAGE_H
#define SHADOW_BOOT_IMAGE_H
#include <stdint.h>
struct sb_image_entry { uint32_t offset, size, crc, address; };
struct sb_image { struct sb_image_entry entry[3]; uint32_t total, runtime_end; };
int sb_image_parse(struct sb_image *, const uint8_t header[512], uint32_t file_size);
#endif
