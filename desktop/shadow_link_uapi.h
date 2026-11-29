/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHADOW_LINK_UAPI_H
#define SHADOW_LINK_UAPI_H
#ifdef __KERNEL__
#include <linux/types.h>
typedef __u32 sh_u32;
typedef __u8 sh_u8;
#else
#include <stdint.h>
typedef uint32_t sh_u32;
typedef uint8_t sh_u8;
#endif
#define SHADOW_LINK_RESET_IOCTL 0x00005340U
#define SHADOW_LINK_XFER_IOCTL 0xc0705341U
#define SHADOW_XFER_WRITE 1U
#define SHADOW_XFER_INCREMENT 2U
#define SHADOW_XFER_MAX 96U
/* Fixed 112-byte layout, no pointers or native-size members. completed is
 * returned even on transfer error; a partial write must not be committed. */
struct shadow_reg_xfer {
    sh_u32 address, count, flags, completed;
    sh_u8 data[SHADOW_XFER_MAX];
};
#endif
