/* Minimal declarations mirroring the Pico SDK API surface used by src/hal_pico.c.
 * Only for a host-side syntax check (sim/check_pico.sh); not used for real builds. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef unsigned int uint;
typedef struct { uint64_t t; } absolute_time_t;
absolute_time_t get_absolute_time(void);
uint32_t to_ms_since_boot(absolute_time_t t);
void sleep_ms(uint32_t ms);
void sleep_us(uint64_t us);
static inline void tight_loop_contents(void) {}
#define XIP_BASE 0x10000000u
#define GPIO_OUT 1
#define GPIO_IN 0
enum gpio_function { GPIO_FUNC_SPI = 1, GPIO_FUNC_I2C = 3, GPIO_FUNC_PWM = 4 };
void gpio_init(uint gpio);
void gpio_set_dir(uint gpio, bool out);
void gpio_put(uint gpio, bool value);
void gpio_set_function(uint gpio, enum gpio_function fn);
void gpio_pull_up(uint gpio);
