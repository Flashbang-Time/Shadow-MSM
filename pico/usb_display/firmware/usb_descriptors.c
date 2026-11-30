// SPDX-License-Identifier: GPL-3.0-only
#include "pico/unique_id.h"
#include "tusb.h"
#ifndef SMD_USB_PRODUCT
#define SMD_USB_PRODUCT "Shadow-MSM USB Display Test"
#endif
#include <string.h>
/* SDK's development CDC identity, not a newly allocated production VID/PID. */
static const tusb_desc_device_t device = {.bLength = sizeof(tusb_desc_device_t),
                                          .bDescriptorType = TUSB_DESC_DEVICE,
                                          .bcdUSB = 0x0200,
                                          .bDeviceClass = TUSB_CLASS_MISC,
                                          .bDeviceSubClass = MISC_SUBCLASS_COMMON,
                                          .bDeviceProtocol = MISC_PROTOCOL_IAD,
                                          .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
                                          .idVendor = 0x2e8a,
                                          .idProduct = 0x000a,
                                          .bcdDevice = 0x0100,
                                          .iManufacturer = 1,
                                          .iProduct = 2,
                                          .iSerialNumber = 3,
                                          .bNumConfigurations = 1};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN, 0, 100),
    TUD_CDC_DESCRIPTOR(0, 4, 0x81, 8, 0x02, 0x82, 64)};
const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&device;
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return config;
}
const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t language)
{
    static uint16_t result[33];
    static char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *s;
    size_t n;
    (void)language;
    if (index == 0) {
        result[0] = (TUSB_DESC_STRING << 8) | 4;
        result[1] = 0x0409;
        return result;
    }
    if (index == 1)
        s = "Shadow-MSM development";
    else if (index == 2)
        s = SMD_USB_PRODUCT;
    else if (index == 3) {
        pico_get_unique_board_id_string(serial, sizeof(serial));
        s = serial;
    } else if (index == 4)
        s = "Binary display and input";
    else
        return NULL;
    n = strlen(s);
    if (n > 32)
        n = 32;
    for (size_t i = 0; i < n; i++)
        result[1 + i] = (uint8_t)s[i];
    result[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return result;
}
