/* HAL for Waveshare RP2040-Touch-LCD-1.28: GC9A01 (SPI1+DMA), CST816S touch, QMI8658 IMU, battery ADC, flash store. */
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/i2c.h"
#include "hardware/dma.h"
#include "hardware/pwm.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hal.h"
#include "board.h"
#include "usb_msc.h"

uint16_t hal_fb[SCR_W * SCR_H] __attribute__((aligned(4)));

/* ============================================================== time */

uint32_t hal_ms(void) { return to_ms_since_boot(get_absolute_time()); }
void hal_sleep_ms(uint32_t ms) { sleep_ms(ms); }

void hal_idle_ms(uint32_t ms)
{
    uint32_t t0 = hal_ms();
    do {
        hal_usb_task();
        if (!hal_usb_host_active()) sleep_us(100);      /* a host is copying files: poll flat out */
    } while ((uint32_t)(hal_ms() - t0) < ms);
}

/* ============================================================== LCD (GC9A01) */

static int dma_ch;
static bool frame_busy;
static bool mirror_on = true;       /* horizontal flip of the picture (default ON: this panel is mounted mirrored) */
static bool madctl_dirty = true;

static inline void cs_low(void)  { gpio_put(LCD_PIN_CS, 0); }
static inline void cs_high(void) { gpio_put(LCD_PIN_CS, 1); }

static void lcd_cmd(uint8_t c)
{
    gpio_put(LCD_PIN_DC, 0);
    cs_low();
    spi_write_blocking(LCD_SPI, &c, 1);
    cs_high();
}

static void lcd_data(const uint8_t *d, size_t n)
{
    gpio_put(LCD_PIN_DC, 1);
    cs_low();
    spi_write_blocking(LCD_SPI, d, n);
    cs_high();
}

static void lcd_cmdd(uint8_t c, const uint8_t *d, size_t n)
{
    lcd_cmd(c);
    if (n) lcd_data(d, n);
}

#define C0(cmd)       lcd_cmd(cmd)
#define CD(cmd, ...)  do { static const uint8_t a_[] = { __VA_ARGS__ }; lcd_cmdd(cmd, a_, sizeof a_); } while (0)

static void lcd_init(void)
{
    spi_init(LCD_SPI, LCD_SPI_BAUD);
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(LCD_PIN_CLK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_PIN_MOSI, GPIO_FUNC_SPI);

    gpio_init(LCD_PIN_CS);  gpio_set_dir(LCD_PIN_CS, GPIO_OUT);  gpio_put(LCD_PIN_CS, 1);
    gpio_init(LCD_PIN_DC);  gpio_set_dir(LCD_PIN_DC, GPIO_OUT);  gpio_put(LCD_PIN_DC, 0);
    gpio_init(LCD_PIN_RST); gpio_set_dir(LCD_PIN_RST, GPIO_OUT);

    gpio_put(LCD_PIN_RST, 1); sleep_ms(10);
    gpio_put(LCD_PIN_RST, 0); sleep_ms(20);
    gpio_put(LCD_PIN_RST, 1); sleep_ms(120);

    /* GC9A01 vendor init sequence (as in the well known Waveshare / Arduino_GFX drivers) */
    C0(0xEF);
    CD(0xEB, 0x14);
    C0(0xFE);
    C0(0xEF);
    CD(0xEB, 0x14);
    CD(0x84, 0x40);
    CD(0x85, 0xFF);
    CD(0x86, 0xFF);
    CD(0x87, 0xFF);
    CD(0x88, 0x0A);
    CD(0x89, 0x21);
    CD(0x8A, 0x00);
    CD(0x8B, 0x80);
    CD(0x8C, 0x01);
    CD(0x8D, 0x01);
    CD(0x8E, 0xFF);
    CD(0x8F, 0xFF);
    CD(0xB6, 0x00, 0x00);
    { uint8_t m = (uint8_t)(LCD_MADCTL | (mirror_on ? LCD_MADCTL_MX : 0)); lcd_cmdd(0x36, &m, 1); }
    madctl_dirty = false;
    CD(0x3A, 0x05);                       /* 16 bit / pixel */
    CD(0x90, 0x08, 0x08, 0x08, 0x08);
    CD(0xBD, 0x06);
    CD(0xBC, 0x00);
    CD(0xFF, 0x60, 0x01, 0x04);
    CD(0xC3, 0x13);
    CD(0xC4, 0x13);
    CD(0xC9, 0x22);
    CD(0xBE, 0x11);
    CD(0xE1, 0x10, 0x0E);
    CD(0xDF, 0x21, 0x0C, 0x02);
    CD(0xF0, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A);
    CD(0xF1, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F);
    CD(0xF2, 0x45, 0x09, 0x08, 0x08, 0x26, 0x2A);
    CD(0xF3, 0x43, 0x70, 0x72, 0x36, 0x37, 0x6F);
    CD(0xED, 0x1B, 0x0B);
    CD(0xAE, 0x77);
    CD(0xCD, 0x63);
    CD(0x70, 0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03);
    CD(0xE8, 0x34);
    CD(0x62, 0x18, 0x0D, 0x71, 0xED, 0x70, 0x70, 0x18, 0x0F, 0x71, 0xEF, 0x70, 0x70);
    CD(0x63, 0x18, 0x11, 0x71, 0xF1, 0x70, 0x70, 0x18, 0x13, 0x71, 0xF3, 0x70, 0x70);
    CD(0x64, 0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07);
    CD(0x66, 0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00);
    CD(0x67, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98);
    CD(0x74, 0x10, 0x85, 0x80, 0x00, 0x00, 0x4E, 0x00);
    CD(0x98, 0x3E, 0x07);
    C0(0x35);                             /* tearing effect line on */
    C0(0x21);                             /* display inversion on (IPS panel) */
    C0(0x11);                             /* sleep out */
    sleep_ms(120);
    C0(0x29);                             /* display on */
    sleep_ms(20);

    dma_ch = dma_claim_unused_channel(true);
}

void hal_wait(void)
{
    if (!frame_busy) return;
    dma_channel_wait_for_finish_blocking(dma_ch);
    while (spi_is_busy(LCD_SPI)) tight_loop_contents();
    cs_high();
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    frame_busy = false;
}

void hal_display_mirror(bool mirrored)
{
    if (mirrored != mirror_on) { mirror_on = mirrored; madctl_dirty = true; }
}

void hal_present(void)
{
    hal_wait();
    if (madctl_dirty) {
        uint8_t m = (uint8_t)(LCD_MADCTL | (mirror_on ? LCD_MADCTL_MX : 0));
        lcd_cmdd(0x36, &m, 1);
        madctl_dirty = false;
    }
    static const uint8_t full[] = { 0x00, 0x00, 0x00, SCR_W - 1 };
    lcd_cmdd(0x2A, full, sizeof full);
    lcd_cmdd(0x2B, full, sizeof full);
    lcd_cmd(0x2C);
    gpio_put(LCD_PIN_DC, 1);
    cs_low();
    spi_set_format(LCD_SPI, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);   /* 16-bit frames: MSB first = RGB565 big endian */

    dma_channel_config c = dma_channel_get_default_config(dma_ch);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_dreq(&c, spi_get_dreq(LCD_SPI, true));
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    dma_channel_configure(dma_ch, &c, &spi_get_hw(LCD_SPI)->dr, hal_fb, SCR_W * SCR_H, true);
    frame_busy = true;
}

void hal_backlight(int pct)
{
    static bool inited;
    uint slice = pwm_gpio_to_slice_num(LCD_PIN_BL);
    if (!inited) {
        gpio_set_function(LCD_PIN_BL, GPIO_FUNC_PWM);
        pwm_set_clkdiv(slice, 25.0f);        /* 125 MHz / 25 / 1000 = 5 kHz */
        pwm_set_wrap(slice, 999);
        pwm_set_enabled(slice, true);
        inited = true;
    }
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    uint32_t level = (uint32_t)(pct * pct) / 10;   /* gamma-ish curve: perceived brightness is roughly linear */
    if (level > 999) level = 999;
    pwm_set_gpio_level(LCD_PIN_BL, (uint16_t)level);
}

/* ============================================================== I2C helpers */

static bool reg_read(uint8_t addr, uint8_t reg, uint8_t *buf, size_t n)
{
    if (i2c_write_timeout_us(SENS_I2C, addr, &reg, 1, true, 5000) != 1) return false;
    return i2c_read_timeout_us(SENS_I2C, addr, buf, n, false, 5000) == (int)n;
}

static bool reg_write(uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = { reg, val };
    return i2c_write_timeout_us(SENS_I2C, addr, b, 2, false, 5000) == 2;
}

/* ============================================================== touch (CST816S) */

static hal_touch_t last_touch;

static void touch_init(void)
{
    gpio_init(TOUCH_PIN_RST); gpio_set_dir(TOUCH_PIN_RST, GPIO_OUT);
    gpio_init(TOUCH_PIN_INT); gpio_set_dir(TOUCH_PIN_INT, GPIO_IN);
    gpio_put(TOUCH_PIN_RST, 1); sleep_ms(5);
    gpio_put(TOUCH_PIN_RST, 0); sleep_ms(10);
    gpio_put(TOUCH_PIN_RST, 1); sleep_ms(60);
    reg_write(TOUCH_ADDR, 0xFE, 0x01);     /* DisAutoSleep: we poll over I2C, so keep the chip awake */
}

bool hal_touch_read(hal_touch_t *t)
{
    uint8_t b[6];
    if (reg_read(TOUCH_ADDR, 0x01, b, sizeof b)) {
        int fingers = b[1] & 0x0F;
        if (fingers > 0) {
            int x = ((b[2] & 0x0F) << 8) | b[3];
            int y = ((b[4] & 0x0F) << 8) | b[5];
            if (x > SCR_W - 1) x = SCR_W - 1;
            if (y > SCR_H - 1) y = SCR_H - 1;
#if TOUCH_SWAP_XY
            { int tmp = x; x = y; y = tmp; }
#endif
#if TOUCH_FLIP_X
            x = SCR_W - 1 - x;
#endif
#if TOUCH_FLIP_Y
            y = SCR_H - 1 - y;
#endif
            last_touch.down = true;
            last_touch.x = (int16_t)x;
            last_touch.y = (int16_t)y;
        } else {
            last_touch.down = false;
        }
    } else {
        last_touch.down = false;
    }
    *t = last_touch;
    return last_touch.down;
}

/* ============================================================== IMU (QMI8658) */

static bool imu_present;

static void imu_init(void)
{
    uint8_t id = 0;
    if (!reg_read(IMU_ADDR, 0x00, &id, 1) || id != 0x05) { imu_present = false; return; }
    reg_write(IMU_ADDR, 0x60, 0xB0);       /* soft reset */
    sleep_ms(30);
    reg_write(IMU_ADDR, 0x02, 0x40);       /* CTRL1: address auto-increment, little endian */
    reg_write(IMU_ADDR, 0x03, 0x14);       /* CTRL2: accel +-4 g, 500 Hz */
    reg_write(IMU_ADDR, 0x04, 0x54);       /* CTRL3: gyro 512 dps, 500 Hz */
    reg_write(IMU_ADDR, 0x06, 0x11);       /* CTRL5: low-pass filters on */
    reg_write(IMU_ADDR, 0x08, 0x03);       /* CTRL7: enable accel + gyro */
    sleep_ms(20);
    imu_present = true;
}

bool hal_imu_read(hal_imu_t *d)
{
    uint8_t b[14];
    d->ok = false;
    if (!imu_present || !reg_read(IMU_ADDR, 0x33, b, sizeof b)) return false;
    int16_t v[7];
    for (int i = 0; i < 7; i++) v[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
    float ax = v[1] / 8192.0f, ay = v[2] / 8192.0f, az = v[3] / 8192.0f;
    float gx = v[4] / 64.0f,   gy = v[5] / 64.0f,   gz = v[6] / 64.0f;
#if IMU_SWAP_XY
    { float t = ax; ax = ay; ay = t; t = gx; gx = gy; gy = t; }
#endif
    d->ax = ax * IMU_SIGN_X; d->ay = ay * IMU_SIGN_Y; d->az = az * IMU_SIGN_Z;
    d->gx = gx * IMU_SIGN_X; d->gy = gy * IMU_SIGN_Y; d->gz = gz * IMU_SIGN_Z;
    d->temp = v[0] / 256.0f;
    d->ok = true;
    return true;
}

/* ============================================================== battery */

int hal_battery_mv(void)
{
    adc_select_input(BAT_ADC_INPUT);
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) sum += adc_read();
    float raw = (float)sum / 8.0f;
    return (int)(raw * 3.3f / 4095.0f * BAT_DIVIDER * 1000.0f);
}

/* ============================================================== persistent store (last flash sector at 1 MB) */

bool hal_store_load(void *buf, uint32_t len)
{
    memcpy(buf, (const void *)(XIP_BASE + STORE_FLASH_OFFSET), len);
    return true;
}

void hal_store_save(const void *buf, uint32_t len)
{
    uint8_t page[FLASH_PAGE_SIZE];
    if (len > sizeof page) return;
    memset(page, 0xFF, sizeof page);
    memcpy(page, buf, len);
    hal_wait();
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(STORE_FLASH_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(STORE_FLASH_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
}

/* ============================================================== data partition (FAT volume) in flash */

void hal_fs_read(uint32_t byte_off, void *buf, uint32_t len)
{
    memcpy(buf, (const void *)(XIP_BASE + FS_FLASH_OFFSET + byte_off), len);
}

void hal_fs_write_sector(uint32_t idx, const uint8_t *data4k)
{
    if (idx >= (FS_SECTORS * FS_SECTOR_SIZE) / FS_FLASH_SECTOR) return;
    uint32_t off = FS_FLASH_OFFSET + idx * FS_FLASH_SECTOR;
    if (memcmp((const void *)(XIP_BASE + off), data4k, FS_FLASH_SECTOR) == 0) return;    /* nothing changed: no wear */
    hal_wait();
    uint32_t irq = save_and_disable_interrupts();         /* flash is unreadable while it is erased: no code from XIP may run */
    flash_range_erase(off, FS_FLASH_SECTOR);
    flash_range_program(off, data4k, FS_FLASH_SECTOR);
    restore_interrupts(irq);
}

/* ============================================================== init */

void hal_init(void)
{
    i2c_init(SENS_I2C, SENS_I2C_BAUD);
    gpio_set_function(SENS_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(SENS_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(SENS_PIN_SDA);
    gpio_pull_up(SENS_PIN_SCL);

    adc_init();
    adc_gpio_init(BAT_ADC_PIN);

    hal_backlight(0);
    lcd_init();
    touch_init();
    imu_init();
    usb_msc_init();
}
