// SPDX-License-Identifier: GPL-3.0-only
#include "boot_io.h"
#include "boot_storage.h"
#include "sd_spi.h"
#include <string.h>
/* Core 1 IRQ owns staging/register access. Core 0 owns SPI and buffer writes.
 * Release/acquire on phase publishes immutable request/response contents.
 * No locks, SPI calls, CRC loops or filesystem work in the SDIO IRQ. */
static uint32_t phase, capacity, staged, requested, result_crc;
static uint8_t request_seq, ack, error, available;
static uint8_t block[512];
static unsigned state(void) { return __atomic_load_n(&phase, __ATOMIC_ACQUIRE); }
static void publish(unsigned s) { __atomic_store_n(&phase, s, __ATOMIC_RELEASE); }
void boot_io_init(void)
{
    capacity = staged = requested = result_crc = 0;
    request_seq = ack = error = available = 0;
    memset(block, 0, sizeof(block)); publish(0);
}
void boot_io_poll(void)
{
    unsigned s = state();
    if (!s) {
        uint32_t sectors = 0;
        int r = boot_sd_init(&sectors);
        capacity = sectors; available = r ? 0 : 1; error = r ? 1 : 0;
        publish(r ? SB_FAILED : SB_READY);
    } else if (s == SB_BUSY) {
        int r = requested >= capacity ? -1 : boot_sd_read(requested, block);
        result_crc = r ? 0 : ~sb_crc32(UINT32_MAX, block, 512);
        error = r ? 2 : 0; ack = request_seq;
        publish(r ? SB_FAILED : SB_READY);
    }
}
uint8_t boot_io_access(uint32_t address, uint8_t write, uint8_t *value)
{
    unsigned s = state();
    if (write) {
        if (!s) return 8;
        if (address >= SB_LBA && address < SB_LBA + 4) {
            if (s == SB_BUSY || !available) return 8;
            unsigned shift = (address - SB_LBA) * 8;
            staged = (staged & ~(UINT32_C(255) << shift)) | (uint32_t)*value << shift;
        } else if (address == SB_REQUEST) {
            if (!*value || !available) return 8;
            if (s == SB_BUSY) return *value == request_seq ? 0 : 8;
            if (*value == ack) return staged == requested ? 0 : 8;
            requested = staged; request_seq = *value; publish(SB_BUSY);
        } else return 8;
        return 0;
    }
    if (address >= SB_BASE && address < SB_BASE + 4) {
        const uint8_t identity[4] = {'B', 'T', 1, 1}; *value = identity[address - SB_BASE];
    } else if (address >= SB_LBA && address < SB_LBA + 4)
        *value = (uint8_t)(staged >> ((address - SB_LBA) * 8));
    else if (address == SB_REQUEST) *value = request_seq;
    else if (address == SB_STATE) *value = (uint8_t)s;
    else if (address == SB_ACK) *value = s == SB_BUSY || !s ? 0 : ack;
    else if (address == SB_ERROR) *value = s == SB_FAILED ? error : 0;
    else if (address >= SB_CAPACITY && address < SB_CAPACITY + 4) {
        if (!s) return 8;
        *value = (uint8_t)(capacity >> ((address - SB_CAPACITY) * 8));
    } else if (address >= SB_CRC && address < SB_CRC + 4 && s == SB_READY)
        *value = (uint8_t)(result_crc >> ((address - SB_CRC) * 8));
    else if (address >= SB_DATA && address < SB_DATA + 512 && s == SB_READY && ack)
        *value = block[address - SB_DATA];
    else return 8;
    return 0;
}
