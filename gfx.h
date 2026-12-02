/* Tiny software renderer on top of the RGB565 framebuffer hal_fb. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define CX 120
#define CY 120

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xFF) >> 3)))

#define C_BLACK   ((uint16_t)0x0000)
#define C_WHITE   ((uint16_t)0xFFFF)
#define C_RED     RGB(240, 70, 70)
#define C_GREEN   RGB(70, 210, 110)
#define C_BLUE    RGB(70, 130, 255)
#define C_YELLOW  RGB(250, 210, 60)
#define C_ORANGE  RGB(255, 150, 50)
#define C_CYAN    RGB(70, 220, 230)
#define C_MAGENTA RGB(220, 90, 220)
#define C_GRAY    RGB(130, 136, 150)
#define C_LGRAY   RGB(200, 204, 214)
#define C_DGRAY   RGB(52, 56, 68)
#define C_BG      RGB(14, 16, 24)
#define C_PANEL   RGB(34, 38, 52)

#define GFX_TRANSPARENT (-1)

uint16_t gfx_mix(uint16_t fg, uint16_t bg, uint8_t alpha);   /* alpha = weight of fg, 0..255 */

void gfx_clear(uint16_t c);
void gfx_px(int x, int y, uint16_t c);
uint16_t gfx_get(int x, int y);
void gfx_hline(int x, int y, int w, uint16_t c);
void gfx_vline(int x, int y, int h, uint16_t c);
void gfx_line(int x0, int y0, int x1, int y1, uint16_t c);
void gfx_thick_line(int x0, int y0, int x1, int y1, int w, uint16_t c);
void gfx_rect(int x, int y, int w, int h, uint16_t c);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t c);
void gfx_fill_rrect(int x, int y, int w, int h, int r, uint16_t c);
void gfx_circle(int cx, int cy, int r, uint16_t c);
void gfx_fill_circle(int cx, int cy, int r, uint16_t c);
void gfx_ring(int cx, int cy, int r_out, int r_in, uint16_t c);
/* angles in degrees, 0 = up, clockwise. */
void gfx_arc(int cx, int cy, int r_out, int r_in, float a0, float a1, uint16_t c);
void gfx_fill_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c);

/* Text: UTF-8, 8x16 font scaled by `scale`. bg = GFX_TRANSPARENT for no background. */
void gfx_text(int x, int y, const char *s, int scale, uint16_t fg, int32_t bg);
void gfx_text_c(int cx, int y, const char *s, int scale, uint16_t fg);   /* horizontally centred on cx */
int  gfx_text_w(const char *s, int scale);
void gfx_char(int x, int y, uint32_t cp, int scale, uint16_t fg);

/* Cheap trig helpers (degrees, 0 = up, clockwise) */
float gfx_atan2(float y, float x);   /* radians */
