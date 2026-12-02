/* Streaming baseline JPEG decoder with DCT-domain downscaling (1/1, 1/2, 1/4, 1/8).
 * Memory: a few KB of tables plus one MCU row of samples; the image never exists in RAM as a whole. */
#include <math.h>
#include <string.h>
#include "image.h"

#define M_PI_F 3.14159265358979f

static const uint8_t zz[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

typedef struct {
    uint16_t lut[512];                /* 9-bit fast table: (len << 8) | symbol, 0 = not found */
    int32_t  maxcode[18];
    int32_t  mincode[17];
    int16_t  valptr[17];
    uint8_t  vals[256];
    bool     ok;
} huff_t;

typedef struct {
    uint8_t id, h, v, tq, td, ta;
    int pred;
    uint8_t *plane;
    int pw, ph;                       /* plane size (one MCU row) */
    int sx, sy;                       /* log2 of the chroma subsampling */
} comp_t;

static struct {
    const img_src_t *src;
    uint8_t buf[1024];
    int pos, len;
    bool eof;
    /* bit reader */
    uint32_t bits;
    int nbits;
    int marker;                       /* marker met inside entropy data (0 = none) */
    int zfeed;
    /* image */
    int W, H, ncomp, hmax, vmax, N;
    uint16_t qt[4][64];
    huff_t *hf[4];                    /* dc0 dc1 ac0 ac1 */
    comp_t c[3];
    int dri;
    int orient;
    int16_t M[8][8];                  /* scaled IDCT basis, Q13: M[x][u] */
} J;

/* ---------------------------------------------------------------- byte / bit input */

static int getb(void)
{
    if (J.pos >= J.len) {
        if (J.eof) return -1;
        J.len = J.src->read(J.src->ctx, J.buf, sizeof J.buf);
        J.pos = 0;
        if (J.len <= 0) { J.len = 0; J.eof = true; return -1; }
    }
    return J.buf[J.pos++];
}

static void skipb(uint32_t n) { while (n && getb() >= 0) n--; }

static void fill(void)
{
    while (J.nbits <= 24) {
        int b = 0;
        if (J.marker || J.eof) { J.zfeed++; }
        else {
            b = getb();
            if (b < 0) { b = 0; J.zfeed++; }
            else if (b == 0xFF) {
                int n = getb();
                while (n == 0xFF) n = getb();
                if (n == 0x00) b = 0xFF;
                else { J.marker = n < 0 ? 0xD9 : n; b = 0; J.zfeed++; }
            }
        }
        J.bits |= (uint32_t)b << (24 - J.nbits);
        J.nbits += 8;
    }
}

static inline uint32_t getbits(int n)
{
    if (n == 0) return 0;
    if (J.nbits < n) fill();
    uint32_t v = J.bits >> (32 - n);
    J.bits <<= n; J.nbits -= n;
    return v;
}

static int decode_sym(const huff_t *h)
{
    if (J.nbits < 16) fill();
    uint32_t e = h->lut[J.bits >> 23];
    if (e) { int l = (int)(e >> 8); J.bits <<= l; J.nbits -= l; return (int)(e & 255); }
    for (int l = 10; l <= 16; l++) {
        int32_t code = (int32_t)(J.bits >> (32 - l));
        if (code <= h->maxcode[l]) {
            J.bits <<= l; J.nbits -= l;
            return h->vals[h->valptr[l] + code - h->mincode[l]];
        }
    }
    J.bits <<= 16; J.nbits -= 16;
    return -1;
}

static inline int extend(int v, int t) { return v < (1 << (t - 1)) ? v - (1 << t) + 1 : v; }

/* ---------------------------------------------------------------- tables */

static bool build_huff(huff_t *h, const uint8_t counts[16], const uint8_t *vals, int nvals)
{
    memset(h, 0, sizeof *h);
    if (nvals > 256) return false;
    memcpy(h->vals, vals, (size_t)nvals);
    int32_t code = 0;
    int k = 0;
    for (int l = 1; l <= 16; l++) {
        h->valptr[l] = (int16_t)k;
        h->mincode[l] = code;
        for (int i = 0; i < counts[l - 1]; i++, k++, code++) {
            if (l <= 9) {
                int shift = 9 - l;
                uint32_t base = (uint32_t)code << shift;
                if (base + (1u << shift) > 512) return false;
                for (uint32_t f = 0; f < (1u << shift); f++) h->lut[base + f] = (uint16_t)((l << 8) | h->vals[k]);
            }
        }
        h->maxcode[l] = counts[l - 1] ? code - 1 : -1;
        if (code > (1 << l)) return false;
        code <<= 1;
    }
    h->maxcode[17] = 0x7FFFFFFF;
    h->ok = true;
    return true;
}

static void build_idct(int N)
{
    float sc = sqrtf((float)N / 8.0f);
    for (int x = 0; x < N; x++)
        for (int u = 0; u < N; u++) {
            float a = (u == 0) ? sqrtf(1.0f / (float)N) : sqrtf(2.0f / (float)N);
            float v = sc * a * cosf((float)(2 * x + 1) * (float)u * M_PI_F / (float)(2 * N));
            J.M[x][u] = (int16_t)lroundf(v * 8192.0f);
        }
}

/* one block: coefficients in blk[row*8+col] (dequantised), n x n output samples */
static void idct_block(const int32_t *blk, int maxu, int maxv, uint8_t *out, int stride)
{
    const int N = J.N;
    if (N == 1) {
        int v = (((blk[0] * J.M[0][0] + (1 << 12)) >> 13) * J.M[0][0] + (1 << 12)) >> 13;
        v += 128;
        out[0] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        return;
    }
    int32_t tmp[8][8];                 /* tmp[v][x] */
    for (int v = 0; v <= maxv; v++)
        for (int x = 0; x < N; x++) {
            int32_t s = 0;
            for (int u = 0; u <= maxu; u++) s += J.M[x][u] * blk[v * 8 + u];
            tmp[v][x] = s >> 13;
        }
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int32_t s = 0;
            for (int v = 0; v <= maxv; v++) s += J.M[y][v] * tmp[v][x];
            s = ((s + (1 << 12)) >> 13) + 128;
            out[y * stride + x] = (uint8_t)(s < 0 ? 0 : s > 255 ? 255 : s);
        }
}

/* ---------------------------------------------------------------- block decode */

static bool decode_block(comp_t *c, uint8_t *out, int stride)
{
    int32_t blk[64];
    const int N = J.N;
    const huff_t *dc = J.hf[c->td], *ac = J.hf[2 + c->ta];
    const uint16_t *q = J.qt[c->tq];
    int maxu = 0, maxv = 0;
    if (N > 1) memset(blk, 0, sizeof blk); else blk[0] = 0;

    int t = decode_sym(dc);
    if (t < 0 || t > 16) return false;
    int diff = t ? extend((int)getbits(t), t) : 0;
    c->pred += diff;
    if (c->pred > 4096) c->pred = 4096; else if (c->pred < -4096) c->pred = -4096;
    int d = c->pred * q[0];
    blk[0] = d < -16320 ? -16320 : d > 16320 ? 16320 : d;   /* sane range: protects the fixed-point maths */

    for (int k = 1; k < 64;) {
        int rs = decode_sym(ac);
        if (rs < 0) return false;
        int r = rs >> 4, s = rs & 15;
        if (s == 0) { if (r == 15) { k += 16; continue; } break; }
        k += r;
        if (k > 63) return false;
        int v = extend((int)getbits(s), s);
        int idx = zz[k];
        int row = idx >> 3, col = idx & 7;
        if (row < N && col < N) {
            int dq = v * q[k];
            blk[idx] = dq < -4080 ? -4080 : dq > 4080 ? 4080 : dq;
            if (col > maxu) maxu = col;
            if (row > maxv) maxv = row;
        }
        k++;
    }
    idct_block(blk, maxu, maxv, out, stride);
    return true;
}

/* ---------------------------------------------------------------- restart */

static void restart(void)
{
    J.bits = 0; J.nbits = 0; J.zfeed = 0;
    if (!J.marker) {                                    /* look for the marker in the byte stream */
        int b;
        while ((b = getb()) >= 0) {
            if (b == 0xFF) {
                int n = getb();
                while (n == 0xFF) n = getb();
                if (n >= 0xD0 && n <= 0xD7) break;
                if (n == 0xD9 || n < 0) { J.marker = 0xD9; return; }
            }
        }
    }
    if (J.marker >= 0xD0 && J.marker <= 0xD7) J.marker = 0;
    for (int i = 0; i < 3; i++) J.c[i].pred = 0;
}

/* ---------------------------------------------------------------- EXIF */

static int exif_orientation(const uint8_t *p, int n)
{
    if (n < 14 || memcmp(p, "Exif\0\0", 6) != 0) return 0;
    const uint8_t *t = p + 6;
    int tn = n - 6;
    bool le = t[0] == 'I';
    if (!(le || t[0] == 'M')) return 0;
#define R16(o) (le ? (t[o] | (t[(o) + 1] << 8)) : ((t[o] << 8) | t[(o) + 1]))
#define R32(o) (le ? ((uint32_t)t[o] | ((uint32_t)t[(o)+1] << 8) | ((uint32_t)t[(o)+2] << 16) | ((uint32_t)t[(o)+3] << 24)) \
                   : (((uint32_t)t[o] << 24) | ((uint32_t)t[(o)+1] << 16) | ((uint32_t)t[(o)+2] << 8) | (uint32_t)t[(o)+3]))
    uint32_t ifd = R32(4);
    if (ifd + 2 > (uint32_t)tn) return 0;
    int cnt = R16(ifd);
    for (int i = 0; i < cnt; i++) {
        uint32_t e = ifd + 2 + (uint32_t)i * 12;
        if (e + 12 > (uint32_t)tn) break;
        if (R16(e) == 0x0112) {
            int v = R16(e + 8);
            return v >= 1 && v <= 8 ? v : 0;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- main */

static int seg_len(void)
{
    int a = getb(), b = getb();
    if (a < 0 || b < 0) return -1;
    int l = (a << 8) | b;
    return l < 2 ? -1 : l - 2;
}

static inline uint8_t clamp8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

img_status_t jpeg_decode(const img_src_t *src)
{
    memset(&J, 0, sizeof J);
    img_pool_reset();
    J.src = src;
    J.orient = 1;

    if (getb() != 0xFF || getb() != 0xD8) return IMG_ERR_FORMAT;

    huff_t *ht = img_alloc(4 * sizeof(huff_t));
    if (!ht) return IMG_ERR_TOO_BIG;
    for (int i = 0; i < 4; i++) { ht[i].ok = false; J.hf[i] = &ht[i]; }
    bool have_sof = false;
    uint8_t *exif_tmp = NULL;

    for (;;) {
        int b = getb();
        if (b < 0) return IMG_ERR_FORMAT;
        if (b != 0xFF) continue;
        int m = getb();
        while (m == 0xFF) m = getb();
        if (m < 0) return IMG_ERR_FORMAT;
        if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD8)) continue;
        if (m == 0xD9) return IMG_ERR_FORMAT;                     /* EOI before any scan */

        if (m == 0xDA) {
            if (!have_sof) return IMG_ERR_FORMAT;
            int len = seg_len();
            if (len < 1) return IMG_ERR_FORMAT;
            int ns = getb();
            if (ns != J.ncomp || len != 4 + 2 * ns) return IMG_ERR_UNSUPPORTED;    /* only a single interleaved scan */
            for (int i = 0; i < ns; i++) {
                int id = getb(), t = getb();
                int k;
                for (k = 0; k < ns; k++) if (J.c[k].id == id) break;
                if (k == ns || t < 0) return IMG_ERR_FORMAT;
                J.c[k].td = (uint8_t)((t >> 4) & 15); J.c[k].ta = (uint8_t)(t & 15);
                if (J.c[k].td > 1 || J.c[k].ta > 1) return IMG_ERR_UNSUPPORTED;
            }
            skipb(3);
            for (int i = 0; i < ns; i++) if (!J.hf[J.c[i].td]->ok || !J.hf[2 + J.c[i].ta]->ok) return IMG_ERR_FORMAT;

            /* ---- plan ---- */
            int tw, th;
            sink_plan(J.W, J.H, J.orient, &tw, &th);
            int N = 8;                                       /* smallest block size that still covers the target */
            for (int cand = 1; cand <= 8; cand <<= 1) {
                int wc = (J.W * cand + 7) / 8, hc = (J.H * cand + 7) / 8;
                int ow = J.orient >= 5 ? hc : wc, oh = J.orient >= 5 ? wc : hc;
                if (ow >= tw && oh >= th) { N = cand; break; }
            }
            J.N = N;
            build_idct(N);
            int wd = (J.W * N + 7) / 8, hd = (J.H * N + 7) / 8;
            if (wd > 8192) return IMG_ERR_TOO_BIG;
            int mcux = (J.W + 8 * J.hmax - 1) / (8 * J.hmax), mcuy = (J.H + 8 * J.vmax - 1) / (8 * J.vmax);
            for (int i = 0; i < ns; i++) {
                comp_t *c = &J.c[i];
                c->pw = mcux * c->h * N; c->ph = c->v * N;
                c->plane = img_alloc((uint32_t)(c->pw * c->ph));
                if (!c->plane) return IMG_ERR_TOO_BIG;
            }
            uint8_t *row = img_alloc((uint32_t)wd * 3);
            if (!row) return IMG_ERR_TOO_BIG;
            if (!sink_begin(J.W, J.H, wd, hd, J.orient)) return IMG_ERR_FORMAT;

            /* ---- decode ---- */
            img_status_t res = IMG_OK;
            int mcu_count = 0, rows_done = 0;
            for (int my = 0; my < mcuy && res == IMG_OK; my++) {
                for (int mx = 0; mx < mcux; mx++) {
                    if (J.dri && mcu_count && mcu_count % J.dri == 0) restart();
                    if (J.zfeed > 16) { res = IMG_PARTIAL; break; }       /* ran into the end of the data */
                    for (int ci = 0; ci < ns; ci++) {
                        comp_t *c = &J.c[ci];
                        for (int by = 0; by < c->v; by++)
                            for (int bx = 0; bx < c->h; bx++)
                                if (!decode_block(c, c->plane + (by * N) * c->pw + (mx * c->h + bx) * N, c->pw)) { res = IMG_PARTIAL; goto band_done; }
                    }
                    mcu_count++;
                }
band_done:
                if (res == IMG_PARTIAL && rows_done == 0 && my == 0 && mcu_count == 0) return IMG_ERR_FORMAT;
                /* convert the finished band (even a damaged last band is shown) */
                int band_h = J.vmax * N;
                for (int yy = 0; yy < band_h; yy++) {
                    if (my * band_h + yy >= hd) break;
                    uint8_t *o = row;
                    if (ns == 1) {
                        const uint8_t *y = J.c[0].plane + yy * J.c[0].pw;
                        for (int x = 0; x < wd; x++) { uint8_t g = y[x]; *o++ = g; *o++ = g; *o++ = g; }
                    } else {
                        const uint8_t *py = J.c[0].plane + (yy >> J.c[0].sy) * J.c[0].pw;
                        const uint8_t *pb = J.c[1].plane + (yy >> J.c[1].sy) * J.c[1].pw;
                        const uint8_t *pr = J.c[2].plane + (yy >> J.c[2].sy) * J.c[2].pw;
                        for (int x = 0; x < wd; x++) {
                            int Y = py[x >> J.c[0].sx], cb = pb[x >> J.c[1].sx] - 128, cr = pr[x >> J.c[2].sx] - 128;
                            *o++ = clamp8(Y + ((cr * 91881 + 32768) >> 16));
                            *o++ = clamp8(Y - ((cb * 22554 + cr * 46802 + 32768) >> 16));
                            *o++ = clamp8(Y + ((cb * 116130 + 32768) >> 16));
                        }
                    }
                    sink_row(row);
                    rows_done++;
                }
                if (res == IMG_PARTIAL) break;
            }
            sink_end();
            return res;
        }

        int len = seg_len();
        if (len < 0) return IMG_ERR_FORMAT;

        switch (m) {
        case 0xC0: case 0xC1: {                                     /* baseline / extended sequential, Huffman */
            if (len < 6 + 3) return IMG_ERR_FORMAT;
            int p = getb(), hh = getb(), hl = getb(), wh = getb(), wl = getb(), nc = getb();
            if ((p | hh | hl | wh | wl | nc) < 0) return IMG_ERR_FORMAT;                 /* data ended */
            int h = (hh << 8) | hl, w = (wh << 8) | wl;
            if (p != 8) return IMG_ERR_UNSUPPORTED;
            if ((nc != 1 && nc != 3) || len != 6 + 3 * nc) return IMG_ERR_UNSUPPORTED;
            if (w < 1 || h < 1) return IMG_ERR_UNSUPPORTED;
            J.W = w; J.H = h; J.ncomp = nc;
            for (int i = 0; i < nc; i++) {
                int id = getb(), hv = getb(), tq = getb();
                if (tq < 0 || tq > 3) return IMG_ERR_FORMAT;
                J.c[i].id = (uint8_t)id; J.c[i].h = (uint8_t)(hv >> 4); J.c[i].v = (uint8_t)(hv & 15); J.c[i].tq = (uint8_t)tq;
                if (nc == 1) J.c[i].h = J.c[i].v = 1;                    /* single component: one block per MCU */
                if (J.c[i].h < 1 || J.c[i].h > 4 || J.c[i].v < 1 || J.c[i].v > 4) return IMG_ERR_UNSUPPORTED;
                if (J.c[i].h > J.hmax) J.hmax = J.c[i].h;
                if (J.c[i].v > J.vmax) J.vmax = J.c[i].v;
            }
            for (int i = 0; i < nc; i++) {
                int rh = J.hmax / J.c[i].h, rv = J.vmax / J.c[i].v;
                if (J.hmax % J.c[i].h || J.vmax % J.c[i].v || (rh & (rh - 1)) || (rv & (rv - 1))) return IMG_ERR_UNSUPPORTED;
                J.c[i].sx = rh == 4 ? 2 : rh == 2 ? 1 : 0;
                J.c[i].sy = rv == 4 ? 2 : rv == 2 ? 1 : 0;
            }
            have_sof = true;
            break;
        }
        case 0xC2: case 0xC6: case 0xCA: case 0xCE: return IMG_ERR_PROGRESSIVE;      /* progressive */
        case 0xC3: case 0xC5: case 0xC7: case 0xC9: case 0xCB: case 0xCD: case 0xCF: return IMG_ERR_UNSUPPORTED;
        case 0xC4: {                                                /* DHT */
            while (len >= 17) {
                int tc = getb();
                uint8_t counts[16];
                int total = 0;
                for (int i = 0; i < 16; i++) { int c = getb(); if (c < 0) return IMG_ERR_FORMAT; counts[i] = (uint8_t)c; total += c; }
                len -= 17;
                if (total > 256 || total > len) return IMG_ERR_FORMAT;
                uint8_t vals[256];
                for (int i = 0; i < total; i++) { int v = getb(); if (v < 0) return IMG_ERR_FORMAT; vals[i] = (uint8_t)v; }
                len -= total;
                int cls = (tc >> 4) & 15, id = tc & 15;
                if (cls > 1 || id > 1) continue;                    /* tables we never use */
                if (!build_huff(J.hf[cls * 2 + id], counts, vals, total)) return IMG_ERR_FORMAT;
            }
            skipb((uint32_t)len);
            break;
        }
        case 0xDB: {                                                /* DQT */
            while (len >= 65) {
                int pq = getb();
                int prec = pq >> 4, id = pq & 15;
                len -= 1;
                if (id > 3 || prec > 1) return IMG_ERR_FORMAT;
                if (len < 64 * (prec + 1)) return IMG_ERR_FORMAT;
                for (int i = 0; i < 64; i++) {
                    int v = getb(), v2 = prec ? getb() : 0;
                    if (v < 0 || v2 < 0) return IMG_ERR_FORMAT;
                    J.qt[id][i] = (uint16_t)(prec ? (v << 8) | v2 : v);
                }
                len -= 64 * (prec + 1);
            }
            skipb((uint32_t)len);
            break;
        }
        case 0xDD:                                                  /* DRI */
            if (len < 2) return IMG_ERR_FORMAT;
            { int dh = getb(), dl = getb(); if (dh < 0 || dl < 0) return IMG_ERR_FORMAT; J.dri = (dh << 8) | dl; }
            skipb((uint32_t)(len - 2));
            break;
        case 0xE1: {                                                /* APP1: EXIF orientation */
            if (!exif_tmp) exif_tmp = img_alloc(512);
            if (!exif_tmp) { skipb((uint32_t)len); break; }
            int take = len < 512 ? len : 512, n = 0;
            for (; n < take; n++) { int v = getb(); if (v < 0) break; exif_tmp[n] = (uint8_t)v; }
            int o = exif_orientation(exif_tmp, n);
            if (o) J.orient = o;
            skipb((uint32_t)(len - n));
            break;
        }
        default:
            skipb((uint32_t)len);
        }
    }
}
