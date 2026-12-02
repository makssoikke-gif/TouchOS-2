/* USB mass storage glue: exposes the flash FAT volume (through the write-back block cache) to a PC / phone.
 * While a host has the drive mounted the firmware must not touch the file system (fat_session() says BUSY). */
#include <string.h>
#include "tusb.h"
#include "hal.h"
#include "blockdev.h"
#include "usb_msc.h"

static volatile bool ejected;

void usb_msc_init(void) { tud_init(0); }

void hal_usb_task(void) { tud_task(); }

bool hal_usb_host_active(void) { return tud_mounted() && !ejected; }

void hal_usb_release(void)
{
    if (tud_mounted() && !ejected) { bd_flush(); ejected = true; }
}

void tud_mount_cb(void) { ejected = false; }
void tud_umount_cb(void) { bd_flush(); ejected = false; }
void tud_suspend_cb(bool remote_wakeup_en) { (void)remote_wakeup_en; bd_flush(); }
void tud_resume_cb(void) {}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4])
{
    (void)lun;
    memcpy(vendor_id, "TouchOS ", 8);
    memcpy(product_id, "Drive           ", 16);
    memcpy(product_rev, "2.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    if (ejected) { tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00); return false; }   /* medium not present */
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    (void)lun;
    *block_count = FS_SECTORS;
    *block_size = FS_SECTOR_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun; (void)power_condition;
    if (load_eject && !start) { bd_flush(); ejected = true; }
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize)
{
    (void)lun;
    if (ejected || offset % FS_SECTOR_SIZE || bufsize % FS_SECTOR_SIZE) return -1;
    uint8_t *p = buffer;
    lba += offset / FS_SECTOR_SIZE;
    for (uint32_t i = 0; i < bufsize / FS_SECTOR_SIZE; i++)
        if (!bd_read(lba + i, p + i * FS_SECTOR_SIZE)) return -1;
    return (int32_t)bufsize;
}

bool tud_msc_is_writable_cb(uint8_t lun) { (void)lun; return !ejected; }

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize)
{
    (void)lun;
    if (ejected || offset % FS_SECTOR_SIZE || bufsize % FS_SECTOR_SIZE) return -1;
    lba += offset / FS_SECTOR_SIZE;
    for (uint32_t i = 0; i < bufsize / FS_SECTOR_SIZE; i++)
        if (!bd_write(lba + i, buffer + i * FS_SECTOR_SIZE)) return -1;
    return (int32_t)bufsize;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize)
{
    (void)buffer; (void)bufsize;
    switch (scsi_cmd[0]) {
    case 0x35: bd_flush(); return 0;                                  /* SYNCHRONIZE CACHE (10) */
    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
        return -1;
    }
}
