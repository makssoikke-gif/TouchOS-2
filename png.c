/* Streaming PNG decoder: own inflate (32 KB window), row by row unfiltering, straight into the scaling sink.
 * No interlace (Adam7), no CRC/Adler checks, alpha is blended over black. */
#include <string.h>
#include "image.h"

#define WIN 32768u

typedef struct {
    uint16_t fast[1024];              /* 10-bit table: (len << 9) | symbol, 0 = longer code */
    uint16_t count[16];
    uint16_t symbol[288];
} huff_t;

static struct {
    const img_src_t *src;
    uint8_t buf[512];
    int pos, len;
    bool eof;
    uint32_t chunk_left;
    bool idat_end;
    /* header */
    uint32_t W, H;
    int depth, ctype, chans, bpp, rowbytes;
    uint8_t pal[256][3];
    /* rows */
    uint8_t *cur, *prev, *rgb;
    int x, filt;
    uint32_t y;
    bool done;
    /* inflate */
    uint32_t bitbuf;
    int bitcnt;
    int pad;
    bool err;
    uint8_t *win;
    uint32_t wpos;
    huff_t *lit, *dst;
} P;

/* ---------------------------------------------------------------- input */

static int getb(void)
{
    if (P.pos >= P.len) {
        if (P.eof) return -1;
        P.len = P.src->read(P.src->ctx, P.buf, sizeof P.buf);
        P.pos = 0;
        if (P.len <= 0) { P.len = 0; P.eof = true; return -1; }
    }
    return P.buf[P.pos++];
}

static void skipb(uint32_t n) { while (n && getb() >= 0) n--; }

static bool get32(uint32_t *v)
{
    uint32_t r = 0;
    for (int i = 0; i < 4; i++) { int b = getb(); if (b < 0) return false; r = (r << 8) | (uint32_t)b; }
    *v = r;
    return true;
}

static int idat_byte(void)
{
    while (P.chunk_left == 0) {
        if (P.idat_end) return -1;
        uint32_t len, type;
        skipb(4);                                    /* CRC of the previous chunk */
        if (!get32(&len) || !get32(&type)) { P.idat_end = true; return -1; }
        if (type == 0x49444154u) P.chunk_left = len;   /* IDAT */
        else { P.idat_end = true; return -1; }
    }
    P.chunk_left--;
    return getb();
}

/* ---------------------------------------------------------------- bits */

static inline void need(int n)
{
    while (P.bitcnt < n) {
        int b = idat_byte();
        if (b < 0) { b = 0; if (++P.pad > 8) P.err = true; }
        P.bitbuf |= (uint32_t)b << P.bitcnt;
        P.bitcnt += 8;
    }
}

static inline uint32_t bits(int n)
{
    if (n == 0) return 0;
    need(n);
    uint32_t v = P.bitbuf & ((1u << n) - 1u);
    P.bitbuf >>= n;
    P.bitcnt -= n;
    return v;
}

/* ---------------------------------------------------------------- huffman */

static bool build(huff_t *h, const uint8_t *len, int n)
{
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    int left = 1;
    for (int l = 1; l < 16; l++) { left <<= 1; left -= h->count[l]; if (left < 0) return false; }
    uint16_t offs[16], next[16];
    offs[1] = 0;
    uint32_t code = 0;
    next[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (uint16_t)(offs[l] + h->count[l]);
    for (int l = 1; l < 16; l++) { code = (code + h->count[l - 1]) << 1; next[l] = (uint16_t)code; }
    for (int i = 0; i < n; i++) {
        int l = len[i];
        if (!l) continue;
        h->symbol[offs[l]++] = (uint16_t)i;
        uint32_t c = next[l]++;
        if (l <= 10) {
            uint32_t r = 0;
            for (int b = 0; b < l; b++) if (c & (1u << b)) r |= 1u << (l - 1 - b);     /* deflate sends codes MSB first */
            for (uint32_t k = r; k < 1024; k += 1u << l) h->fast[k] = (uint16_t)((l << 9) | i);
        }
    }
    return true;
}

static int decode(const huff_t *h)
{
    need(10);
    uint16_t e = h->fast[P.bitbuf & 1023];
    if (e) { int l = e >> 9; P.bitbuf >>= l; P.bitcnt -= l; return e & 511; }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)bits(1);
        int cnt = h->count[l];
        if (code - cnt < first) return h->symbol[index + (code - first)];
        index += cnt; first += cnt; first <<= 1; code <<= 1;
    }
    return -1;
}

/* ---------------------------------------------------------------- pixels */

static void finish_row(void)
{
    uint8_t *c = P.cur, *p = P.prev;
    int n = P.rowbytes, bpp = P.bpp;
    switch (P.filt) {
    case 1: for (int i = bpp; i < n; i++) c[i] = (uint8_t)(c[i] + c[i - bpp]); break;
    case 2: for (int i = 0; i < n; i++) c[i] = (uint8_t)(c[i] + p[i]); break;
    case 3:
        for (int i = 0; i < n; i++) { int a = i >= bpp ? c[i - bpp] : 0; c[i] = (uint8_t)(c[i] + ((a + p[i]) >> 1)); }
        break;
    case 4:
        for (int i = 0; i < n; i++) {
            int a = i >= bpp ? c[i - bpp] : 0, b = p[i], cc = i >= bpp ? p[i - bpp] : 0;
            int pa = b - cc, pb = a - cc, pc = a + b - 2 * cc;
            if (pa < 0) pa = -pa;
            if (pb < 0) pb = -pb;
            if (pc < 0) pc = -pc;
            int pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : cc);
            c[i] = (uint8_t)(c[i] + pr);
        }
        break;
    default: break;
    }

    uint8_t *o = P.rgb;
    const int W = (int)P.W;
    switch (P.ctype) {
    case 0:
        for (int x = 0; x < W; x++) {
            int g;
            if (P.depth == 8) g = c[x];
            else if (P.depth == 16) g = c[2 * x];
            else {
                int per = 8 / P.depth, sh = 8 - P.depth * (x % per + 1);
                int v = (c[x / per] >> sh) & ((1 << P.depth) - 1);
                g = P.depth == 1 ? v * 255 : P.depth == 2 ? v * 85 : v * 17;
            }
            *o++ = (uint8_t)g; *o++ = (uint8_t)g; *o++ = (uint8_t)g;
        }
        break;
    case 2:
        if (P.depth == 8) memcpy(o, c, (size_t)W * 3);
        else for (int x = 0; x < W; x++) { *o++ = c[6 * x]; *o++ = c[6 * x + 2]; *o++ = c[6 * x + 4]; }
        break;
    case 3:
        for (int x = 0; x < W; x++) {
            int idx;
            if (P.depth == 8) idx = c[x];
            else { int per = 8 / P.depth, sh = 8 - P.depth * (x % per + 1); idx = (c[x / per] >> sh) & ((1 << P.depth) - 1); }
            *o++ = P.pal[idx][0]; *o++ = P.pal[idx][1]; *o++ = P.pal[idx][2];
        }
        break;
    case 4:
        for (int x = 0; x < W; x++) {
            int g = P.depth == 8 ? c[2 * x] : c[4 * x], a = P.depth == 8 ? c[2 * x + 1] : c[4 * x + 2];
            g = (g * a + 127) / 255;
            *o++ = (uint8_t)g; *o++ = (uint8_t)g; *o++ = (uint8_t)g;
        }
        break;
    default:
        for (int x = 0; x < W; x++) {
            int st = P.depth == 8 ? 1 : 2, a = c[4 * st * x + 3 * st];
            *o++ = (uint8_t)((c[4 * st * x] * a + 127) / 255);
            *o++ = (uint8_t)((c[4 * st * x + st] * a + 127) / 255);
            *o++ = (uint8_t)((c[4 * st * x + 2 * st] * a + 127) / 255);
        }
    }
    sink_row(P.rgb);
    uint8_t *t = P.cur; P.cur = P.prev; P.prev = t;
    P.y++;
    P.x = -1;
    if (P.y >= P.H) P.done = true;
}

static inline void out_byte(uint8_t b)
{
    P.win[P.wpos++ & (WIN - 1)] = b;
    if (P.x < 0) { P.filt = b; P.x = 0; return; }
    P.cur[P.x++] = b;
    if (P.x == P.rowbytes) finish_row();
}

/* ---------------------------------------------------------------- inflate */

static const uint16_t lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const uint8_t  lext[29]  = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const uint16_t dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const uint8_t  dext[30]  = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

static bool codes(void)
{
    for (;;) {
        if (P.done || P.err) return true;
        int s = decode(P.lit);
        if (s < 0) return false;
        if (s < 256) { out_byte((uint8_t)s); continue; }
        if (s == 256) return true;
        s -= 257;
        if (s >= 29) return false;
        int len = lbase[s] + (int)bits(lext[s]);
        int ds = decode(P.dst);
        if (ds < 0 || ds >= 30) return false;
        uint32_t dist = (uint32_t)dbase[ds] + bits(dext[ds]);
        if (dist > WIN) return false;
        while (len-- > 0) out_byte(P.win[(P.wpos - dist) & (WIN - 1)]);
        if (P.done) return true;
    }
}

static bool fixed_block(void)
{
    uint8_t l[320];
    int i = 0;
    for (; i < 144; i++) l[i] = 8;
    for (; i < 256; i++) l[i] = 9;
    for (; i < 280; i++) l[i] = 7;
    for (; i < 288; i++) l[i] = 8;
    if (!build(P.lit, l, 288)) return false;
    for (i = 0; i < 30; i++) l[i] = 5;
    if (!build(P.dst, l, 30)) return false;
    return codes();
}

static bool dynamic_block(void)
{
    static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    uint8_t lens[320];
    int nlen = (int)bits(5) + 257, ndist = (int)bits(5) + 1, ncode = (int)bits(4) + 4;
    if (nlen > 286 || ndist > 30) return false;
    memset(lens, 0, sizeof lens);
    for (int i = 0; i < ncode; i++) lens[order[i]] = (uint8_t)bits(3);
    if (!build(P.lit, lens, 19)) return false;           /* code length code goes through the literal table for now */
    uint8_t all[320];
    int idx = 0;
    while (idx < nlen + ndist) {
        int s = decode(P.lit);
        if (s < 0 || P.err) return false;
        if (s < 16) all[idx++] = (uint8_t)s;
        else {
            int rep, val = 0;
            if (s == 16) { if (idx == 0) return false; val = all[idx - 1]; rep = 3 + (int)bits(2); }
            else if (s == 17) rep = 3 + (int)bits(3);
            else rep = 11 + (int)bits(7);
            if (idx + rep > nlen + ndist) return false;
            while (rep--) all[idx++] = (uint8_t)val;
        }
    }
    if (all[256] == 0) return false;
    if (!build(P.lit, all, nlen)) return false;
    if (!build(P.dst, all + nlen, ndist)) return false;
    return codes();
}

static bool inflate_all(void)
{
    int cmf = idat_byte(), flg = idat_byte();
    if (cmf < 0 || flg < 0 || (cmf & 15) != 8 || ((cmf << 8) | flg) % 31 || (flg & 0x20)) return false;
    for (;;) {
        int last = (int)bits(1), type = (int)bits(2);
        bool ok;
        if (type == 0) {
            P.bitbuf >>= (P.bitcnt & 7); P.bitcnt -= (P.bitcnt & 7);
            uint32_t len = bits(16), nlen = bits(16);
            if ((len ^ 0xFFFFu) != nlen) return false;
            while (len-- && !P.done) {
                uint32_t b = bits(8);
                if (P.err) return false;
                out_byte((uint8_t)b);
            }
            ok = true;
        } else if (type == 1) ok = fixed_block();
        else if (type == 2) ok = dynamic_block();
        else return false;
        if (!ok || P.err) return false;
        if (last || P.done) return true;
    }
}

/* ---------------------------------------------------------------- main */

img_status_t png_decode(const img_src_t *src)
{
    memset(&P, 0, sizeof P);
    img_pool_reset();
    P.src = src;
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    for (int i = 0; i < 8; i++) if (getb() != sig[i]) return IMG_ERR_FORMAT;

    bool have_hdr = false;
    for (;;) {
        uint32_t len, type;
        if (!get32(&len) || !get32(&type)) return IMG_ERR_FORMAT;
        if (type == 0x49484452u) {                                   /* IHDR */
            if (len != 13) return IMG_ERR_FORMAT;
            uint32_t w, h;
            if (!get32(&w) || !get32(&h)) return IMG_ERR_FORMAT;
            int depth = getb(), ct = getb(), comp = getb(), filt = getb(), inter = getb();
            skipb(4);
            if (w < 1 || h < 1 || w > 16384 || h > 65535) return IMG_ERR_TOO_BIG;
            if (comp != 0 || filt != 0) return IMG_ERR_FORMAT;
            if (inter != 0) return IMG_ERR_UNSUPPORTED;
            bool ok = false;
            switch (ct) {
            case 0: ok = depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16; P.chans = 1; break;
            case 2: ok = depth == 8 || depth == 16; P.chans = 3; break;
            case 3: ok = depth == 1 || depth == 2 || depth == 4 || depth == 8; P.chans = 1; break;
            case 4: ok = depth == 8 || depth == 16; P.chans = 2; break;
            case 6: ok = depth == 8 || depth == 16; P.chans = 4; break;
            }
            if (!ok) return IMG_ERR_FORMAT;
            P.W = w; P.H = h; P.depth = depth; P.ctype = ct;
            P.rowbytes = (int)((w * (uint32_t)P.chans * (uint32_t)depth + 7) / 8);
            P.bpp = (P.chans * depth + 7) / 8;
            have_hdr = true;
        } else if (type == 0x504C5445u) {                             /* PLTE */
            for (uint32_t i = 0; i < len; i++) { int b = getb(); if (b < 0) return IMG_ERR_FORMAT; if (i < 768) P.pal[i / 3][i % 3] = (uint8_t)b; }
            skipb(4);
        } else if (type == 0x49444154u) {                             /* first IDAT */
            if (!have_hdr) return IMG_ERR_FORMAT;
            if (P.ctype == 3 && false) return IMG_ERR_FORMAT;
            P.chunk_left = len;
            break;
        } else if (type == 0x49454E44u) return IMG_ERR_FORMAT;       /* IEND without data */
        else { skipb(len); skipb(4); }
    }

    P.win = img_alloc(WIN);
    P.lit = img_alloc(sizeof(huff_t));
    P.dst = img_alloc(sizeof(huff_t));
    P.cur = img_alloc((uint32_t)P.rowbytes);
    P.prev = img_alloc((uint32_t)P.rowbytes);
    P.rgb = img_alloc(P.W * 3);
    if (!P.win || !P.lit || !P.dst || !P.cur || !P.prev || !P.rgb) return IMG_ERR_TOO_BIG;
    memset(P.prev, 0, (size_t)P.rowbytes);
    memset(P.cur, 0, (size_t)P.rowbytes);
    P.x = -1;
    if (!sink_begin((int)P.W, (int)P.H, (int)P.W, (int)P.H, 1)) return IMG_ERR_FORMAT;
    bool ok = inflate_all();
    sink_end();
    if (P.done) return IMG_OK;
    return P.y > 0 ? IMG_PARTIAL : (ok ? IMG_ERR_FORMAT : IMG_ERR_FORMAT);
}
