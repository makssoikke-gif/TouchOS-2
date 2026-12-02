/* Host implementation of the HAL: virtual clock, scripted touch / IMU, PPM screenshots. */
#include <stdio.h>
#include <string.h>
#include "../src/hal.h"
#include "sim.h"

uint16_t hal_fb[SCR_W * SCR_H];

static uint32_t now_ms;
static hal_touch_t touch;
static hal_imu_t imu = { .ok = true, .ax = 0, .ay = 0, .az = 1.0f, .temp = 24.5f };
static uint8_t store[256];
static bool store_valid;
int sim_bl, sim_bat = 3950;
unsigned long sim_presents;

static uint8_t sim_flash[FS_SECTORS * FS_SECTOR_SIZE];     /* the data partition; blank = 0xFF */
static bool sim_host, sim_mirror = true;
unsigned long sim_flash_writes;

void hal_init(void) { memset(store, 0xFF, sizeof store); memset(sim_flash, 0xFF, sizeof sim_flash); }
void hal_idle_ms(uint32_t ms) { now_ms += ms; }
void hal_display_mirror(bool m) { sim_mirror = m; }
bool sim_mirror_state(void) { return sim_mirror; }
void hal_usb_task(void) {}
bool hal_usb_host_active(void) { return sim_host; }
void hal_usb_release(void) { sim_host = false; }
void sim_usb_host(bool on) { sim_host = on; }
void hal_fs_read(uint32_t off, void *buf, uint32_t len) { memcpy(buf, sim_flash + off, len); }
void hal_fs_write_sector(uint32_t idx, const uint8_t *d)
{
    if (idx >= sizeof sim_flash / FS_FLASH_SECTOR) return;
    if (memcmp(sim_flash + idx * FS_FLASH_SECTOR, d, FS_FLASH_SECTOR) == 0) return;
    memcpy(sim_flash + idx * FS_FLASH_SECTOR, d, FS_FLASH_SECTOR);
    sim_flash_writes++;
}
uint8_t *sim_flash_ptr(void) { return sim_flash; }
bool sim_flash_save(const char *path)
{
    FILE *f = fopen(path, "wb"); if (!f) return false;
    fwrite(sim_flash, 1, sizeof sim_flash, f); fclose(f); return true;
}
bool sim_flash_load(const char *path)
{
    FILE *f = fopen(path, "rb"); if (!f) return false;
    size_t n = fread(sim_flash, 1, sizeof sim_flash, f); fclose(f); return n == sizeof sim_flash;
}
uint32_t hal_ms(void) { return now_ms; }
void hal_sleep_ms(uint32_t ms) { now_ms += ms; }
bool hal_touch_read(hal_touch_t *t) { *t = touch; return touch.down; }
bool hal_imu_read(hal_imu_t *d) { *d = imu; return imu.ok; }
int hal_battery_mv(void) { return sim_bat; }
void hal_backlight(int pct) { sim_bl = pct; }
void hal_present(void) { sim_presents++; }
void hal_wait(void) {}
bool hal_store_load(void *buf, uint32_t len) { memcpy(buf, store, len); return store_valid; }
void hal_store_save(const void *buf, uint32_t len) { memcpy(store, buf, len); store_valid = true; }

void sim_touch(bool down, int x, int y) { touch.down = down; touch.x = (int16_t)x; touch.y = (int16_t)y; }
void sim_imu(float ax, float ay, float az) { imu.ax = ax; imu.ay = ay; imu.az = az; imu.ok = true; }
void sim_imu_ok(bool ok) { imu.ok = ok; }
void sim_clock_advance(uint32_t ms) { now_ms += ms; }

void sim_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint16_t c = hal_fb[i];
        uint8_t rgb[3] = { (uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)((c << 3) & 0xF8) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
