/* Waveshare RP2040-Touch-LCD-1.28 pin map.
 * Source: Waveshare demo DEV_Config.h + schematic (LCD on SPI1, touch+IMU share I2C1). */
#pragma once

/* GC9A01 LCD, SPI1 */
#define LCD_SPI        spi1
#define LCD_PIN_DC     8
#define LCD_PIN_CS     9
#define LCD_PIN_CLK    10
#define LCD_PIN_MOSI   11
#define LCD_PIN_MISO   12      /* not used */
#define LCD_PIN_RST    13
#define LCD_PIN_BL     25      /* backlight, PWM */
#define LCD_SPI_BAUD   (62500000u)   /* max for 125 MHz sys clock; lower to 40000000 if you see noise */
#define LCD_MADCTL     0x08    /* base value (BGR order). 0x08 / 0x68 / 0xC8 / 0xA8 = 4 rotations (Waveshare uses 0x08) */
#define LCD_MADCTL_MX  0x40    /* column order bit: toggled by Settings -> "Flip display" (default ON fixes the horizontal mirror) */

/* I2C1: CST816S touch (0x15) and QMI8658 IMU (0x6B) */
#define SENS_I2C       i2c1
#define SENS_PIN_SDA   6
#define SENS_PIN_SCL   7
#define SENS_I2C_BAUD  400000
#define TOUCH_ADDR     0x15
#define TOUCH_PIN_INT  21
#define TOUCH_PIN_RST  22
#define IMU_ADDR       0x6B
#define IMU_PIN_INT1   23
#define IMU_PIN_INT2   24

/* Battery sense: GPIO29 = ADC3 through a divider */
#define BAT_ADC_PIN    29
#define BAT_ADC_INPUT  3
#define BAT_DIVIDER    2.0f    /* Waveshare MicroPython demo uses x2; verify with a multimeter */

/* ---- Orientation fixups -------------------------------------------------
 * If touch is mirrored/rotated relative to the picture, or the tilt axes feel
 * wrong, change these (Sensors app -> touch test / IMU page helps to check). */
#define TOUCH_SWAP_XY  0
#define TOUCH_FLIP_X   0
#define TOUCH_FLIP_Y   0

#define IMU_SWAP_XY    0
#define IMU_SIGN_X     (+1.0f)
#define IMU_SIGN_Y     (+1.0f)
#define IMU_SIGN_Z     (+1.0f)

/* Flash layout (the board has 16 MB):
 *   0x000000  firmware (must stay below 1 MB)
 *   0x100000  settings sector (4 KB)
 *   0x200000  FAT volume exposed over USB: 8 MB (16384 sectors of 512 bytes) */
#define STORE_FLASH_OFFSET (1024u * 1024u)
#define FS_FLASH_OFFSET    (2u * 1024u * 1024u)
