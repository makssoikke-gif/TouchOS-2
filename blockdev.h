/* 512-byte block device on top of the flash data partition, with a 4 KB write-back cache
 * (flash erases whole 4 KB sectors, the USB host writes 512 bytes at a time). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

bool bd_read(uint32_t lba, uint8_t *buf);          /* 512 bytes */
bool bd_write(uint32_t lba, const uint8_t *buf);   /* 512 bytes */
void bd_flush(void);                               /* write the dirty cache sector to flash */
void bd_tick(void);                                /* flush after ~1.5 s without writes (call regularly) */
void bd_auto_flush(bool on);                       /* default on; the logger turns it off and flushes by itself every 30 s */
