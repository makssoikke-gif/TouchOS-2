#include <math.h>
#include <stdlib.h>
#include "gfx.h"
#include "hal.h"
#include "font.h"

#define FB hal_fb

uint16_t gfx_mix(uint16_t fg, uint16_t bg, uint8_t alpha)
{
    uint32_t f = fg, b = bg;
    f = (f | (f << 16)) & 0x07E0F81Fu;
    b = (b | (b << 16)) & 0x07E0F81Fu;
    uint32_t r = ((((f - b) * (uint32_t)(alpha >> 3)) >> 5) + b) & 0x07E0F81Fu;
    return (uint16_t)((r & 0xFFFFu) | (r >> 16));
}

void gfx_clear(uint16_t c)
{
    uint32_t v = ((uint32_t)c << 16) | c;
    uint32_t *p = (uint32_t *)FB;
    for (int i = 0; i < SCR_W * SCR_H / 2; i++) p[i] = v;
}

void gfx_px(int x, int y, uint16_t c)
{
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) FB[y * SCR_W + x] = c;
}

uint16_t gfx_get(int x, int y)
{
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) return FB[y * SCR_W + x];
    return 0;
}

void gfx_hline(int x, int y, int w, uint16_t c)
{
    if ((unsigned)y >= SCR_H || w <= 0) return;
    int x1 = x + w;
    if (x < 0) x = 0;
    if (x1 > SCR_W) x1 = SCR_W;
    uint16_t *p = &FB[y * SCR_W];
    for (int i = x; i < x1; i++) p[i] = c;
}

void gfx_vline(int x, int y, int h, uint16_t c)
{
    if ((unsigned)x >= SCR_W || h <= 0) return;
    int y1 = y + h;
    if (y < 0) y = 0;
    if (y1 > SCR_H) y1 = SCR_H;
    for (int j = y; j < y1; j++) FB[j * SCR_W + x] = c;
}

void gfx_fill_rect(int x, int y, int w, int h, uint16_t c)
{
    if (w <= 0 || h <= 0) return;
    int y1 = y + h;
    if (y < 0) y = 0;
    if (y1 > SCR_H) y1 = SCR_H;
    for (int j = y; j < y1; j++) gfx_hline(x, j, w, c);
}

void gfx_rect(int x, int y, int w, int h, uint16_t c)
{
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, y, w, c);
    gfx_hline(x, y + h - 1, w, c);
    gfx_vline(x, y, h, c);
    gfx_vline(x + w - 1, y, h, c);
}

void gfx_line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_px(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_thick_line(int x0, int y0, int x1, int y1, int w, uint16_t c)
{
    if (w <= 1) { gfx_line(x0, y0, x1, y1, c); return; }
    int r = w / 2;
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_fill_circle(x0, y0, r, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_circle(int cx, int cy, int r, uint16_t c)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        gfx_px(cx + x, cy + y, c); gfx_px(cx - x, cy + y, c);
        gfx_px(cx + x, cy - y, c); gfx_px(cx - x, cy - y, c);
        gfx_px(cx + y, cy + x, c); gfx_px(cx - y, cy + x, c);
        gfx_px(cx + y, cy - x, c); gfx_px(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

void gfx_fill_circle(int cx, int cy, int r, uint16_t c)
{
    if (r < 0) return;
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        gfx_hline(cx - x, cy + y, 2 * x + 1, c);
        gfx_hline(cx - x, cy - y, 2 * x + 1, c);
        gfx_hline(cx - y, cy + x, 2 * y + 1, c);
        gfx_hline(cx - y, cy - x, 2 * y + 1, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

void gfx_fill_rrect(int x, int y, int w, int h, int r, uint16_t c)
{
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int i = 0; i < h; i++) {
        int inset = 0;
        int d = -1;
        if (i < r) d = r - i;               /* distance from the arc centre line */
        else if (i >= h - r) d = i - (h - r) + 1;
        if (d > 0) {
            float dy = (float)d - 0.5f;
            inset = r - (int)(sqrtf((float)(r * r) - dy * dy) + 0.5f);
            if (inset < 0) inset = 0;
        }
        gfx_hline(x + inset, y + i, w - 2 * inset, c);
    }
}

void gfx_ring(int cx, int cy, int ro, int ri, uint16_t c)
{
    if (ri < 0) ri = 0;
    for (int dy = -ro; dy <= ro; dy++) {
        int xo = (int)(sqrtf((float)(ro * ro - dy * dy)) + 0.5f);
        if (abs(dy) < ri) {
            int xi = (int)(sqrtf((float)(ri * ri - dy * dy)) + 0.5f);
            gfx_hline(cx - xo, cy + dy, xo - xi, c);
            gfx_hline(cx + xi, cy + dy, xo - xi, c);
        } else {
            gfx_hline(cx - xo, cy + dy, 2 * xo + 1, c);
        }
    }
}

float gfx_atan2(float y, float x)
{
    float ax = fabsf(x), ay = fabsf(y);
    float mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
    if (mx == 0.0f) return 0.0f;
    float a = mn / mx, s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0) r = 3.14159274f - r;
    if (y < 0) r = -r;
    return r;
}

void gfx_arc(int cx, int cy, int ro, int ri, float a0, float a1, uint16_t c)
{
    float sweep = a1 - a0;
    if (sweep <= 0) return;
    bool full = sweep >= 359.5f;
    a0 = fmodf(a0, 360.0f);
    if (a0 < 0) a0 += 360.0f;
    if (ri < 0) ri = 0;
    for (int dy = -ro; dy <= ro; dy++) {
        int xo = (int)(sqrtf((float)(ro * ro - dy * dy)) + 0.5f);
        bool hole = abs(dy) < ri;
        int xi = hole ? (int)(sqrtf((float)(ri * ri - dy * dy)) + 0.5f) : 0;
        int spans = hole ? 2 : 1;
        for (int side = 0; side < spans; side++) {
            int xs, xe;
            if (!hole)     { xs = -xo; xe = xo; }
            else if (side) { xs = xi;  xe = xo; }
            else           { xs = -xo; xe = -xi; }
            for (int dx = xs; dx <= xe; dx++) {
                if (!full) {
                    float ang = gfx_atan2((float)dx, (float)-dy) * 57.2957795f;   /* 0 = up, clockwise */
                    if (ang < 0) ang += 360.0f;
                    float d = ang - a0;
                    if (d < 0) d += 360.0f;
                    if (d > sweep) continue;
                }
                gfx_px(cx + dx, cy + dy, c);
            }
        }
    }
}

void gfx_fill_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c)
{
    int t;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y2 == y0) return;
    for (int y = y0; y <= y2; y++) {
        int xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0);
        int xb;
        if (y < y1) xb = (y1 == y0) ? x1 : x0 + (x1 - x0) * (y - y0) / (y1 - y0);
        else        xb = (y2 == y1) ? x1 : x1 + (x2 - x1) * (y - y1) / (y2 - y1);
        if (xa > xb) { t = xa; xa = xb; xb = t; }
        gfx_hline(xa, y, xb - xa + 1, c);
    }
}

/* ---------------------------------------------------------------- text */

static int glyph_index(uint32_t cp)
{
    if (cp >= 32 && cp <= 126) return (int)cp - 32;
    if (cp > 0xFFFF) return '?' - 32;
    int lo = 95, hi = FONT_GLYPHS - 1;               /* sorted table: binary search; ASCII occupies the first 95 slots */
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint16_t c = font_codepoints[mid];
        if (c == cp) return mid;
        if (c < cp) lo = mid + 1; else hi = mid - 1;
    }
    return '?' - 32;                                  /* unsupported character -> question mark */
}

static uint32_t utf8_next(const char **ps)
{
    const uint8_t *s = (const uint8_t *)*ps;
    uint32_t cp = s[0];
    int n = 1;
    if (cp >= 0xF0) { cp &= 0x07; n = 4; }
    else if (cp >= 0xE0) { cp &= 0x0F; n = 3; }
    else if (cp >= 0xC0) { cp &= 0x1F; n = 2; }
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { n = i; break; }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    *ps += n;
    return cp;
}

void gfx_char(int x, int y, uint32_t cp, int scale, uint16_t fg)
{
    const uint8_t *g = font_bitmap[glyph_index(cp)];
    for (int row = 0; row < FONT_H; row++) {
        uint8_t bits = g[row];
        if (!bits) continue;
        for (int col = 0; col < FONT_W; col++) {
            if (bits & (0x80 >> col)) {
                if (scale == 1) gfx_px(x + col, y + row, fg);
                else gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, fg);
            }
        }
    }
}

int gfx_text_w(const char *s, int scale)
{
    int n = 0;
    while (*s) { utf8_next(&s); n++; }
    return n * FONT_W * scale;
}

void gfx_text(int x, int y, const char *s, int scale, uint16_t fg, int32_t bg)
{
    while (*s) {
        uint32_t cp = utf8_next(&s);
        if (bg != GFX_TRANSPARENT) gfx_fill_rect(x, y, FONT_W * scale, FONT_H * scale, (uint16_t)bg);
        gfx_char(x, y, cp, scale, fg);
        x += FONT_W * scale;
    }
}

void gfx_text_c(int cx, int y, const char *s, int scale, uint16_t fg)
{
    gfx_text(cx - gfx_text_w(s, scale) / 2, y, s, scale, fg, GFX_TRANSPARENT);
}
