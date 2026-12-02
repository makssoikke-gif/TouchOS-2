#pragma once
#include "pico/stdlib.h"
typedef struct i2c_inst i2c_inst_t;
extern i2c_inst_t *i2c1_p;
#define i2c1 i2c1_p
uint i2c_init(i2c_inst_t *i2c, uint baudrate);
int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t addr, const uint8_t *src, size_t len, bool nostop, uint timeout_us);
int i2c_read_timeout_us(i2c_inst_t *i2c, uint8_t addr, uint8_t *dst, size_t len, bool nostop, uint timeout_us);
