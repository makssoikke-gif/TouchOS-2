/* USB descriptors: a single mass-storage interface. */
#include <string.h>
#include "tusb.h"
#include "pico/unique_id.h"

static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t), .bDescriptorType = TUSB_DESC_DEVICE, .bcdUSB = 0x0200,
    .bDeviceClass = 0x00, .bDeviceSubClass = 0x00, .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0xCafe, .idProduct = 0x4010, .bcdDevice = 0x0200,      /* TinyUSB test VID: fine for a hobby board */
    .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3, .bNumConfigurations = 1
};

uint8_t const *tud_descriptor_device_cb(void) { return (uint8_t const *)&desc_device; }

#define EPNUM_MSC_OUT 0x01
#define EPNUM_MSC_IN  0x81

static const uint8_t desc_cfg[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN, 0x00, 100),
    TUD_MSC_DESCRIPTOR(0, 0, EPNUM_MSC_OUT, EPNUM_MSC_IN, 64),
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) { (void)index; return desc_cfg; }

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t desc[32];
    static char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *s;
    int n;
    if (index == 0) { desc[1] = 0x0409; n = 1; }
    else {
        switch (index) {
        case 1: s = "TouchOS"; break;
        case 2: s = "TouchOS Drive"; break;
        case 3: pico_get_unique_board_id_string(serial, sizeof serial); s = serial; break;
        default: return NULL;
        }
        n = (int)strlen(s);
        if (n > 31) n = 31;
        for (int i = 0; i < n; i++) desc[1 + i] = (uint8_t)s[i];
    }
    desc[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return desc;
}
