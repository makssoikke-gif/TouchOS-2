#pragma once
#include <stdbool.h>
#include <stdint.h>
void sim_touch(bool down, int x, int y);
void sim_imu(float ax, float ay, float az);
void sim_imu_ok(bool ok);
void sim_clock_advance(uint32_t ms);
void sim_save_ppm(const char *path);
extern int sim_bl, sim_bat;
extern unsigned long sim_presents;
void sim_usb_host(bool on);
bool sim_mirror_state(void);
uint8_t *sim_flash_ptr(void);
bool sim_flash_save(const char *path);
bool sim_flash_load(const char *path);
extern unsigned long sim_flash_writes;
