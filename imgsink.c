#include <math.h>
#include <string.h>
#include "image.h"
#include "hal.h"

/* ---------------------------------------------------------------- pool */

#define POOL_SIZE (72u * 1024u)             /* RP2040 has 264 KB: frame buffer 115 KB + this + FAT cache 16 KB + the rest must fit */
static uint8_t pool[POOL_SIZE] __attribute__((aligned(8)));
static uint32_t pool_used;

void img_pool_reset(void) { pool_used = 0; }
uint32_t img_pool_free(void) { return POOL_SIZE - pool_used; }
void *img_alloc(uint32_t n)
{
    n = (n + 7u) & ~7u;
    if (n > POOL_SIZE - pool_used) return NULL;
    void *p = pool + pool_used;
    pool_used += n;
    return p;
}

/* ---------------------------------------------------------------- sink */

#define MAXT 240

static struct {
    bool swap, slow_flip, fast_flip;
    int dw, dh;                       /* decoder output size (file orientation) */
    int tw, th, x0, y0;               /* target size / position on screen (oriented) */
    int slow_len, slow_t, fast_len, fast_t;
    uint16_t edge[MAXT + 1];          /* fast-axis bin edges in oriented pixel positions */
    uint32_t acc[MAXT][3];
    int row, cur_bin;
    uint32_t rows_in_bin;
} S;

void sink_plan(int ow, int oh, int orient, int *tw, int *th)
{
    if (orient >= 5 && orient <= 8) { int t = ow; ow = oh; oh = t; }
    double hyp = sqrt((double)ow * ow + (double)oh * oh);
    if (hyp <= 2.0 * SINK_R) { *tw = ow; *th = oh; return; }
    double s = 2.0 * SINK_R / hyp;
    int w = (int)(ow * s), h = (int)(oh * s);
    *tw = w < 1 ? 1 : w;
    *th = h < 1 ? 1 : h;
}

bool sink_begin(int orig_w, int orig_h, int dec_w, int dec_h, int orient)
{
    memset(&S, 0, sizeof S);
    memset(hal_fb, 0, sizeof hal_fb);
    if (orient < 1 || orient > 8) orient = 1;
    if (dec_w < 1 || dec_h < 1) return false;
    S.swap = orient >= 5;
    switch (orient) {
        case 2: S.fast_flip = true; break;
        case 3: S.fast_flip = S.slow_flip = true; break;
        case 4: S.slow_flip = true; break;
        case 6: S.slow_flip = true; break;
        case 7: S.slow_flip = S.fast_flip = true; break;
        case 8: S.fast_flip = true; break;
        default: break;
    }
    S.dw = dec_w; S.dh = dec_h;
    sink_plan(orig_w, orig_h, orient, &S.tw, &S.th);
    S.x0 = (SCR_W - S.tw) / 2;
    S.y0 = (SCR_H - S.th) / 2;
    S.slow_len = dec_h; S.fast_len = dec_w;
    S.slow_t = S.swap ? S.tw : S.th;
    S.fast_t = S.swap ? S.th : S.tw;
    if (S.slow_t > dec_h || S.fast_t > dec_w || S.fast_t > MAXT || S.tw > MAXT || S.th > MAXT) return false;
    for (int f = 0; f <= S.fast_t; f++) S.edge[f] = (uint16_t)(((uint32_t)f * (uint32_t)dec_w + (uint32_t)S.fast_t - 1) / (uint32_t)S.fast_t);
    S.edge[S.fast_t] = (uint16_t)dec_w;
    S.cur_bin = -1;
    return true;
}

static void emit(void)
{
    if (S.cur_bin < 0 || S.rows_in_bin == 0) return;
    for (int f = 0; f < S.fast_t; f++) {
        uint32_t cnt = (uint32_t)(S.edge[f + 1] - S.edge[f]) * S.rows_in_bin;
        if (!cnt) continue;
        uint32_t r = S.acc[f][0] / cnt, g = S.acc[f][1] / cnt, b = S.acc[f][2] / cnt;
        uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        int x = S.swap ? S.x0 + S.cur_bin : S.x0 + f;
        int y = S.swap ? S.y0 + f : S.y0 + S.cur_bin;
        if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) hal_fb[y * SCR_W + x] = c;
        S.acc[f][0] = S.acc[f][1] = S.acc[f][2] = 0;
    }
    S.rows_in_bin = 0;
}

void sink_row(const uint8_t *rgb)
{
    if (S.row >= S.slow_len) return;
    int pos = S.slow_flip ? S.slow_len - 1 - S.row : S.row;
    int bin = (int)(((uint32_t)pos * (uint32_t)S.slow_t) / (uint32_t)S.slow_len);
    S.row++;
    if (bin != S.cur_bin) { emit(); S.cur_bin = bin; }
    for (int f = 0; f < S.fast_t; f++) {
        uint32_t r = 0, g = 0, b = 0;
        for (int p = S.edge[f]; p < S.edge[f + 1]; p++) {
            const uint8_t *q = rgb + (S.fast_flip ? S.dw - 1 - p : p) * 3;
            r += q[0]; g += q[1]; b += q[2];
        }
        S.acc[f][0] += r; S.acc[f][1] += g; S.acc[f][2] += b;
    }
    S.rows_in_bin++;
}

void sink_end(void) { emit(); S.cur_bin = -1; }
