/* Declarations mirroring the TinyUSB 0.18 device API used by src/usb_*.c (host-side syntax check only). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "tusb_config.h"
#define OPT_MCU_RP2040 1
#define OPT_OS_NONE 1
#define OPT_MODE_DEVICE 1
typedef struct { uint8_t bLength, bDescriptorType; uint16_t bcdUSB; uint8_t bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
                 uint16_t idVendor, idProduct, bcdDevice; uint8_t iManufacturer, iProduct, iSerialNumber, bNumConfigurations; } tusb_desc_device_t;
#define TUSB_DESC_DEVICE 1
#define TUSB_DESC_STRING 3
#define TUD_CONFIG_DESC_LEN 9
#define TUD_MSC_DESC_LEN 23
#define TUD_CONFIG_DESCRIPTOR(a, b, c, d, e, f) 0
#define TUD_MSC_DESCRIPTOR(a, b, c, d, e) 0
#define SCSI_SENSE_NOT_READY 2
#define SCSI_SENSE_ILLEGAL_REQUEST 5
bool tud_init(uint8_t rhport);
void tud_task(void);
bool tud_mounted(void);
bool tud_msc_set_sense(uint8_t lun, uint8_t sense_key, uint8_t add_sense_code, uint8_t add_sense_qualifier);
