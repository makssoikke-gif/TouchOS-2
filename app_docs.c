/* Docs: text reader for .txt files from the Docs folder.
 * UTF-8 / UTF-16 (BOM) / Windows-1251, colour tags like [green], fixed 20 column wrap, smooth scrolling.
 * Lines are laid out lazily; checkpoints every N lines allow jumping back without keeping the whole file. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui_files.h"

#define COLS     20
#define LINE_H   16
#define TXT_X    40
#define VIEW_T   30
#define VIEW_B   210
#define CACHE_N  48
#define CK_MAX   512

typedef struct { uint32_t off; uint8_t col; } lstate_t;
typedef struct { uint32_t off, end; uint8_t col, ncol; } line_t;

enum { ENC_UTF8, ENC_UTF16LE, ENC_UTF16BE, ENC_CP1251 };

static const uint16_t cp1251_hi[128] = { 0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F, 0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0xFFFD, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F, 0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407, 0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457, 0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F, 0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F, 0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F, 0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F };

static const struct { const char *name; uint16_t color; } tags[] = {
    { "white", C_WHITE }, { "red", C_RED }, { "green", C_GREEN }, { "blue", C_BLUE }, { "yellow", C_YELLOW },
    { "cyan", C_CYAN }, { "orange", C_ORANGE }, { "magenta", C_MAGENTA }, { "gray", C_GRAY }, { "grey", C_GRAY },
};
#define NTAGS ((int)(sizeof tags / sizeof tags[0]))

static const char *const exts[] = { "txt", "md", "log", NULL };

typedef enum { M_LIST, M_READ, M_EMPTY } mode_t_;
static mode_t_ mode;
static fat_file_t file;
static uint32_t fsize, data_start;
static int enc;
static char title[FAT_NAME_MAX];

/* ------------------------------------------------------------------ byte / char access */

static uint8_t wbuf[512];
static uint32_t wbase = 0xFFFFFFFFu;
static int wlen;

static int byte_at(uint32_t off)
{
    if (off >= fsize) return -1;
    if (wbase == 0xFFFFFFFFu || off < wbase || off >= wbase + (uint32_t)wlen) {
        wbase = off & ~511u;
        fat_seek(&file, wbase);
        wlen = fat_read(&file, wbuf, 512);
        if (wlen <= 0) { wlen = 0; wbase = 0xFFFFFFFFu; return -1; }
        if (off - wbase >= (uint32_t)wlen) return -1;
    }
    return wbuf[off - wbase];
}

/* decodes the character at off; *n = bytes used (>= 1 unless at the end) */
static uint32_t cp_at(uint32_t off, int *n)
{
    int b0 = byte_at(off);
    if (b0 < 0) { *n = 0; return 0xFFFFFFFFu; }
    switch (enc) {
    case ENC_CP1251:
        *n = 1;
        return b0 < 0x80 ? (uint32_t)b0 : cp1251_hi[b0 - 0x80];
    case ENC_UTF16LE: case ENC_UTF16BE: {
        int b1 = byte_at(off + 1);
        if (b1 < 0) { *n = 1; return 0xFFFD; }
        uint32_t u = enc == ENC_UTF16LE ? (uint32_t)(b0 | (b1 << 8)) : (uint32_t)((b0 << 8) | b1);
        *n = 2;
        if (u >= 0xD800 && u < 0xDC00) { *n = 4; return 0xFFFD; }      /* astral plane: no glyph anyway */
        if (u >= 0xDC00 && u < 0xE000) return 0xFFFD;
        return u;
    }
    default: break;
    }
    if (b0 < 0x80) { *n = 1; return (uint32_t)b0; }
    int len = b0 >= 0xF0 && b0 < 0xF8 ? 4 : b0 >= 0xE0 ? 3 : b0 >= 0xC2 && b0 < 0xE0 ? 2 : 0;
    if (b0 >= 0xF8 || len == 0) { *n = 1; return 0xFFFD; }
    uint32_t cp = (uint32_t)b0 & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07);
    for (int i = 1; i < len; i++) {
        int b = byte_at(off + (uint32_t)i);
        if (b < 0 || (b & 0xC0) != 0x80) { *n = i; return 0xFFFD; }
        cp = (cp << 6) | (uint32_t)(b & 0x3F);
    }
    *n = len;
    return cp;
}

/* "[name]" at off? returns bytes used (0 = not a tag) and sets *col */
static int parse_tag(uint32_t off, uint16_t *col)
{
    int n;
    uint32_t o = off;
    if (cp_at(o, &n) != '[') return 0;
    o += (uint32_t)n;
    char name[10];
    int k = 0;
    for (;;) {
        uint32_t c = cp_at(o, &n);
        if (!n) return 0;
        o += (uint32_t)n;
        if (c == ']') break;
        if (k >= 7 || c > 127) return 0;
        name[k++] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    }
    name[k] = 0;
    for (int i = 0; i < NTAGS; i++) if (strcmp(name, tags[i].name) == 0) { *col = tags[i].color; return (int)(o - off); }
    return 0;
}

/* ------------------------------------------------------------------ layout */

static uint16_t col_of(uint8_t idx) { return idx < NTAGS ? tags[idx].color : C_WHITE; }

static int tag_index(uint16_t color)
{
    for (int i = 0; i < NTAGS; i++) if (tags[i].color == color) return i;
    return 0;
}

/* lays out one line starting at the given state */
static void layout_line(uint32_t off, uint8_t colidx, line_t *L)
{
    int cols = 0, n;
    uint32_t o = off;
    uint8_t col = colidx;
    bool brk = false;
    uint32_t brk_off = 0;
    uint8_t brk_col = 0;
    L->off = off; L->col = colidx;
    for (;;) {
        uint32_t cp = cp_at(o, &n);
        if (!n) break;                                        /* end of file */
        if (cp == '[') {
            uint16_t tc;
            int tn = parse_tag(o, &tc);
            if (tn) { col = (uint8_t)tag_index(tc); o += (uint32_t)tn; continue; }
        }
        if (cp == '\r') { o += (uint32_t)n; continue; }
        if (cp == '\n') { o += (uint32_t)n; break; }
        if (cp < 32) { o += (uint32_t)n; continue; }          /* other control characters: invisible */
        int w = cp == '\t' ? 4 - (cols & 3) : 1;
        if (cols + w > COLS) {
            if (brk) { o = brk_off; col = brk_col; }
            break;
        }
        cols += w; o += (uint32_t)n;
        if (cp == ' ' || cp == '\t' || cp == '-') { brk = true; brk_off = o; brk_col = col; }
        if (o - off > 240) break;                             /* absurdly many tags in one line */
    }
    if (o == off) { cp_at(o, &n); o += (uint32_t)(n ? n : 0); }
    L->end = o; L->ncol = col;
}

static lstate_t ck[CK_MAX];
static int ck_count, ck_step;
static lstate_t scan;                 /* state at line index scan_line */
static uint32_t scan_line;
static bool total_known;
static uint32_t total_lines;

static line_t cache[CACHE_N];
static uint32_t cbase;
static int ccount;

static void reader_reset(void)
{
    ck_count = 0; ck_step = 32; scan.off = data_start; scan.col = 0; scan_line = 0;
    total_known = false; total_lines = 0; ccount = 0; cbase = 0; wbase = 0xFFFFFFFFu;
    if (fsize <= data_start) { total_known = true; total_lines = 0; }
}

static void scan_ahead(int budget)
{
    while (budget-- > 0 && !total_known) {
        if (scan_line % (uint32_t)ck_step == 0 && (int)(scan_line / (uint32_t)ck_step) == ck_count) {
            if (ck_count == CK_MAX) {                         /* full: keep every other checkpoint, double the spacing */
                for (int i = 0; i < CK_MAX / 2; i++) ck[i] = ck[2 * i];
                ck_count = CK_MAX / 2; ck_step *= 2;
            }
            if (scan_line % (uint32_t)ck_step == 0) ck[ck_count++] = scan;
        }
        if (scan.off >= fsize) { total_known = true; total_lines = scan_line; break; }
        line_t L;
        layout_line(scan.off, scan.col, &L);
        scan.off = L.end; scan.col = L.ncol;
        scan_line++;
        if (scan.off >= fsize) { total_known = true; total_lines = scan_line; }
    }
}

static const line_t *get_line(uint32_t n)
{
    if (total_known && n >= total_lines) return NULL;
    if (n >= cbase && n < cbase + (uint32_t)ccount) return &cache[n - cbase];
    if (n >= cbase + (uint32_t)ccount && n < cbase + (uint32_t)ccount + CACHE_N && ccount > 0) {   /* scrolling forward: extend */
        while (cbase + (uint32_t)ccount <= n) {
            const line_t *last = &cache[ccount - 1];
            if (last->end >= fsize) return NULL;
            if (ccount == CACHE_N) { memmove(cache, cache + 1, sizeof cache - sizeof cache[0]); cbase++; ccount--; }
            layout_line(last->end, last->ncol, &cache[ccount]);
            ccount++;
        }
        return &cache[n - cbase];
    }
    /* jump: rebuild from the nearest checkpoint before n - 8 */
    uint32_t s = n > 8 ? n - 8 : 0;
    while (!total_known && (uint32_t)(s / (uint32_t)ck_step) >= (uint32_t)ck_count) scan_ahead(256);
    if (total_known && n >= total_lines) return NULL;
    int k = (int)(s / (uint32_t)ck_step);
    if (k >= ck_count) k = ck_count - 1;
    if (k < 0) return NULL;
    uint32_t line = (uint32_t)k * (uint32_t)ck_step, off = ck[k].off;
    uint8_t col = ck[k].col;
    ccount = 0; cbase = s;
    while (line < s + CACHE_N) {
        if (off >= fsize) break;
        line_t L;
        layout_line(off, col, &L);
        if (line >= s) cache[ccount++] = L;
        off = L.end; col = L.ncol; line++;
    }
    if (n >= cbase && n < cbase + (uint32_t)ccount) return &cache[n - cbase];
    return NULL;
}

/* ------------------------------------------------------------------ draw */

static void draw_line(const line_t *L, int y)
{
    uint32_t o = L->off;
    uint8_t col = L->col;
    int cols = 0, n;
    while (o < L->end) {
        uint32_t cp = cp_at(o, &n);
        if (!n) break;
        if (cp == '[') {
            uint16_t tc;
            int tn = parse_tag(o, &tc);
            if (tn) { col = (uint8_t)tag_index(tc); o += (uint32_t)tn; continue; }
        }
        o += (uint32_t)n;
        if (cp == '\r' || cp == '\n' || (cp < 32 && cp != '\t')) continue;
        if (cp == '\t') { cols += 4 - (cols & 3); continue; }
        if (cp != ' ') gfx_char(TXT_X + cols * 8, y, cp, 1, col_of(col));
        cols++;
    }
}

static scroll_t sc;

static void fade(int y0, int y1, bool top)
{
    for (int y = y0; y < y1; y++) {
        int t = top ? (y - y0) : (y1 - 1 - y);                 /* 0 = fully hidden */
        uint8_t a = (uint8_t)(t * 255 / (y1 - y0));
        uint16_t *p = &hal_fb[y * SCR_W];
        for (int x = 0; x < SCR_W; x++) p[x] = gfx_mix(p[x], C_BG, a);
    }
}

static void reader_frame(const input_t *in, float dt)
{
    scan_ahead(300);
    float visible = (float)(VIEW_B - VIEW_T);
    float max = total_known ? (float)total_lines * LINE_H - 3 * LINE_H : (float)scan_line * LINE_H;
    if (max < 0) max = 0;
    scroll_update(&sc, in, dt, max);

    gfx_clear(C_BG);
    int n0 = (int)(sc.pos / LINE_H);
    float frac = sc.pos - (float)(n0 * LINE_H);
    for (int i = 0; i * LINE_H - frac < visible + LINE_H; i++) {
        const line_t *L = get_line((uint32_t)(n0 + i));
        if (!L) break;
        draw_line(L, VIEW_T + i * LINE_H - (int)frac);
    }
    gfx_fill_rect(0, 0, SCR_W, VIEW_T, C_BG);
    gfx_fill_rect(0, VIEW_B, SCR_W, SCR_H - VIEW_B, C_BG);
    fade(VIEW_T, VIEW_T + 14, true);
    fade(VIEW_B - 14, VIEW_B, false);                          /* (rows above VIEW_B fade towards the bottom) */

    char nm[FAT_NAME_MAX];
    uf_truncate(nm, sizeof nm, title, 14);
    gfx_text_c(CX, 10, nm, 1, C_GRAY);

    /* position indicator on the right edge */
    gfx_arc(CX, CY, 117, 114, 62.0f, 118.0f, C_DGRAY);
    if (max > 0) {
        float f = sc.pos / max;
        float a = 62.0f + 56.0f * f;
        gfx_arc(CX, CY, 118, 113, a - 3.0f, a + 3.0f, C_CYAN);
    }
    if (total_lines == 0 && total_known) gfx_text_c(CX, 110, TT("(empty file)", "(пустой файл)"), 1, C_GRAY);
}

/* ------------------------------------------------------------------ open */

static int detect_encoding(void)
{
    uint8_t b[1024];
    fat_seek(&file, 0);
    int n = fat_read(&file, b, sizeof b);
    data_start = 0;
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) { data_start = 3; return ENC_UTF8; }
    if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) { data_start = 2; return ENC_UTF16LE; }
    if (n >= 2 && b[0] == 0xFE && b[1] == 0xFF) { data_start = 2; return ENC_UTF16BE; }
    int zeros_odd = 0, zeros_even = 0;
    for (int i = 0; i < n; i++) if (b[i] == 0) { if (i & 1) zeros_odd++; else zeros_even++; }
    if (n >= 8 && zeros_odd * 4 > n) return ENC_UTF16LE;
    if (n >= 8 && zeros_even * 4 > n) return ENC_UTF16BE;
    for (int i = 0; i < n;) {                                  /* valid UTF-8 (a sequence cut by the end of the sample is fine) */
        if (b[i] < 0x80) { i++; continue; }
        int len = b[i] >= 0xF0 && b[i] < 0xF8 ? 4 : b[i] >= 0xE0 && b[i] < 0xF0 ? 3 : b[i] >= 0xC2 && b[i] < 0xE0 ? 2 : 0;
        if (!len) return ENC_CP1251;
        for (int k = 1; k < len; k++) {
            if (i + k >= n) return ENC_UTF8;
            if ((b[i + k] & 0xC0) != 0x80) return ENC_CP1251;
        }
        i += len;
    }
    return ENC_UTF8;
}

static void open_entry(const fat_entry_t *e)
{
    snprintf(title, sizeof title, "%s", e->name);
    if (!fat_open(e, &file)) { mode = M_LIST; return; }
    fsize = e->size;
    enc = detect_encoding();
    reader_reset();
    memset(&sc, 0, sizeof sc);
    mode = M_READ;
}

/* ------------------------------------------------------------------ app */

static void enter(void) { mode = M_LIST; uf_begin("Docs", exts); }
static void leave(void) { mode = M_LIST; }

static void frame(const input_t *in, float dt)
{
    if (mode == M_READ) {
        if (fat_session() != FAT_OK) { mode = M_LIST; uf_begin("Docs", exts); }
        else if (in->swipe == SW_RIGHT) { mode = M_LIST; return; }
        else { reader_frame(in, dt); return; }
    }
    int pick = uf_frame(in, dt, "Documents", "Документы", "No .txt files\nPut them in Docs\nover USB", "Нет файлов .txt\nПоложите их в папку\nDocs по USB");
    if (pick >= 0) open_entry(uf_get(pick));
}

static void icon(int cx, int cy)
{
    gfx_fill_rrect(cx - 15, cy - 22, 30, 42, 4, C_WHITE);
    gfx_fill_tri(cx + 5, cy - 22, cx + 15, cy - 12, cx + 5, cy - 12, RGB(170, 190, 230));
    for (int i = 0; i < 4; i++) gfx_fill_rect(cx - 9, cy - 6 + i * 7, i == 3 ? 12 : 18, 3, RGB(60, 100, 190));
}

const app_t app_docs = { "Docs", "Документы", RGB(50, 110, 220), 0, icon, enter, frame, leave };
