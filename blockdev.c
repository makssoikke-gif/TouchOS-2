#include <string.h>
#include "blockdev.h"
#include "hal.h"

/* 4 write-back slots of one flash sector (4 KB) each: the FAT (two copies), the file data and the
 * directory are all being written at the same time during a copy / logging, and a single slot would
 * erase flash several times for every kilobyte. Only dirty slots reach the flash, and only when evicted,
 * after ~1.5 s of quiet, or on flush. */
#define SLOTS 4
#define PER   (FS_FLASH_SECTOR / FS_SECTOR_SIZE)

static struct { uint8_t data[FS_FLASH_SECTOR]; int32_t idx; bool dirty; uint32_t used; } slot[SLOTS];
static uint32_t tick_no, last_write_ms;
static bool inited, auto_flush = true;

static void init_once(void)
{
    if (inited) return;
    for (int i = 0; i < SLOTS; i++) slot[i].idx = -1;
    inited = true;
}

static int find(uint32_t s)
{
    for (int i = 0; i < SLOTS; i++) if (slot[i].idx == (int32_t)s) return i;
    return -1;
}

static void flush_slot(int i)
{
    if (slot[i].idx >= 0 && slot[i].dirty) {
        hal_fs_write_sector((uint32_t)slot[i].idx, slot[i].data);
        slot[i].dirty = false;
    }
}

void bd_flush(void)
{
    init_once();
    for (int i = 0; i < SLOTS; i++) flush_slot(i);
}

bool bd_read(uint32_t lba, uint8_t *buf)
{
    init_once();
    if (lba >= FS_SECTORS) return false;
    int i = find(lba / PER);
    if (i >= 0) { memcpy(buf, slot[i].data + (lba % PER) * FS_SECTOR_SIZE, FS_SECTOR_SIZE); slot[i].used = ++tick_no; }
    else hal_fs_read(lba * FS_SECTOR_SIZE, buf, FS_SECTOR_SIZE);
    return true;
}

bool bd_write(uint32_t lba, const uint8_t *buf)
{
    init_once();
    if (lba >= FS_SECTORS) return false;
    uint32_t s = lba / PER;
    int i = find(s);
    if (i < 0) {
        /* no need to bother the flash when the sector already holds this data */
        uint8_t cur[FS_SECTOR_SIZE];
        hal_fs_read(lba * FS_SECTOR_SIZE, cur, FS_SECTOR_SIZE);
        if (memcmp(cur, buf, FS_SECTOR_SIZE) == 0) return true;
        int v = 0;
        for (int k = 0; k < SLOTS; k++) {                     /* free slot, else least recently used */
            if (slot[k].idx < 0) { v = k; break; }
            if (slot[k].used < slot[v].used) v = k;
        }
        flush_slot(v);
        hal_fs_read(s * FS_FLASH_SECTOR, slot[v].data, FS_FLASH_SECTOR);
        slot[v].idx = (int32_t)s;
        slot[v].dirty = false;
        i = v;
    }
    uint8_t *dst = slot[i].data + (lba % PER) * FS_SECTOR_SIZE;
    slot[i].used = ++tick_no;
    if (memcmp(dst, buf, FS_SECTOR_SIZE) == 0) return true;
    memcpy(dst, buf, FS_SECTOR_SIZE);
    slot[i].dirty = true;
    last_write_ms = hal_ms();
    return true;
}

void bd_auto_flush(bool on) { auto_flush = on; }

void bd_tick(void)
{
    if (!inited || !auto_flush) return;
    bool any = false;
    for (int i = 0; i < SLOTS; i++) any |= slot[i].dirty;
    if (any && (uint32_t)(hal_ms() - last_write_ms) > 1500) bd_flush();
}
