#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui_files.h"

/* ------------------------------------------------------------------ scrolling */

void scroll_update(scroll_t *s, const input_t *in, float dt, float max)
{
    if (max < 0) max = 0;
    if (in->down) {
        if (in->pressed || !s->drag) { s->drag = true; s->last_y = in->y; s->vel = 0; }
        else {
            float d = (float)(in->y - s->last_y);
            s->last_y = in->y;
            s->pos -= d;
            float v = -d / (dt > 0.001f ? dt : 0.001f);
            s->vel = s->vel * 0.6f + v * 0.4f;
        }
    } else {
        s->drag = false;
        s->pos += s->vel * dt;
        s->vel *= expf(-4.5f * dt);
        if (fabsf(s->vel) < 8.0f) s->vel = 0;
    }
    if (s->vel > 3500.0f) s->vel = 3500.0f;
    if (s->vel < -3500.0f) s->vel = -3500.0f;
    if (s->pos < 0) { s->pos = 0; if (!s->drag) s->vel = 0; }
    if (s->pos > max) { s->pos = max; if (!s->drag) s->vel = 0; }
}

/* ------------------------------------------------------------------ helpers */

void uf_truncate(char *dst, int dstsz, const char *src, int max_chars)
{
    int chars = 0;
    for (const char *p = src; *p; p++) if (((unsigned char)*p & 0xC0) != 0x80) chars++;
    if (chars <= max_chars) { snprintf(dst, (size_t)dstsz, "%s", src); return; }
    int keep = max_chars - 1, n = 0, c = 0;
    const char *p = src;
    while (*p && c < keep) {
        p++;
        while (((unsigned char)*p & 0xC0) == 0x80) p++;
        c++;
    }
    n = (int)(p - src);
    if (n > dstsz - 4) n = dstsz - 4;
    memcpy(dst, src, (size_t)n);
    memcpy(dst + n, "\xE2\x80\xA6", 4);              /* "…" + NUL */
}

static void centered(int y, const char *s, uint16_t col) { gfx_text_c(CX, y, s, 1, col); }

bool uf_ensure(const input_t *in, const char *title_en, const char *title_ru)
{
    fat_status_t st = fat_session();
    if (st == FAT_OK) return true;
    gfx_clear(C_BG);
    gfx_text_c(CX, 24, TT(title_en, title_ru), 2, C_WHITE);
    if (st == FAT_BUSY) {
        gfx_fill_circle(CX, 74, 4, C_CYAN);
        centered(88, TT("USB drive in use", "Диск занят по USB"), C_CYAN);
        centered(110, TT("Eject the drive on the", "Извлеките диск на"), C_LGRAY);
        centered(126, TT("computer, or take over", "компьютере или заберите"), C_LGRAY);
        centered(142, TT("here (unplug to restore)", "его здесь"), C_LGRAY);
        bool pr = in->down && ui_in_rect(in->x, in->y, 56, 164, 128, 34);
        ui_button_rect(56, 164, 128, 34, TT("Take over", "Забрать диск"), RGB(40, 120, 200), pr);
        if (ui_tap_rect(in, 56, 164, 128, 34)) hal_usb_release();
    } else {
        centered(92, TT("Drive not readable", "Диск не читается"), C_RED);
        centered(114, TT("Settings > Format drive", "Настройки > Форматировать"), C_LGRAY);
        centered(130, TT("creates a new volume", "создаст новый том"), C_LGRAY);
    }
    return false;
}

/* ------------------------------------------------------------------ list */

#define ROW_X 30
#define ROW_W 180
#define ROW_H 35
#define LIST_T 52
#define LIST_B 192

static fat_entry_t list[FAT_LIST_MAX];
static int nlist = -1;                  /* -1 = needs loading */
static const char *folder_name;
static const char *const *ext_list;
static scroll_t sc;

void uf_begin(const char *folder, const char *const *exts)
{
    folder_name = folder; ext_list = exts; nlist = -1; memset(&sc, 0, sizeof sc);
}

int uf_count(void) { return nlist < 0 ? 0 : nlist; }
const fat_entry_t *uf_get(int i) { return (i >= 0 && i < nlist) ? &list[i] : NULL; }

int uf_frame(const input_t *in, float dt, const char *ten, const char *tru, const char *een, const char *eru)
{
    if (!uf_ensure(in, ten, tru)) { nlist = -1; return -1; }
    if (nlist < 0) {
        nlist = fat_list(folder_name, list, FAT_LIST_MAX, ext_list);
        if (nlist < 0) nlist = 0;
        memset(&sc, 0, sizeof sc);
    }
    int picked = -1;
    float max = (float)(nlist * ROW_H - (LIST_B - LIST_T));
    scroll_update(&sc, in, dt, max);
    if (in->tap && in->y >= LIST_T && in->y < LIST_B) {
        int i = (int)((in->y - LIST_T + sc.pos) / ROW_H);
        if (i >= 0 && i < nlist && in->x >= ROW_X && in->x < ROW_X + ROW_W) picked = i;
    }

    gfx_clear(C_BG);
    int first = (int)(sc.pos / ROW_H);
    for (int i = first; i < nlist && i <= first + (LIST_B - LIST_T) / ROW_H + 1; i++) {
        int y = LIST_T + i * ROW_H - (int)sc.pos;
        bool hot = in->down && !sc.drag && false;
        gfx_fill_rrect(ROW_X, y, ROW_W, ROW_H - 4, 8, hot ? C_DGRAY : C_PANEL);
        char nm[FAT_NAME_MAX];
        uf_truncate(nm, sizeof nm, list[i].name, 19);
        gfx_text(ROW_X + 10, y + (ROW_H - 4 - 16) / 2, nm, 1, C_WHITE, GFX_TRANSPARENT);
    }
    gfx_fill_rect(0, 0, SCR_W, LIST_T - 2, C_BG);               /* mask what scrolled out of the window */
    gfx_fill_rect(0, LIST_B, SCR_W, SCR_H - LIST_B, C_BG);
    gfx_text_c(CX, 20, TT(ten, tru), 2, C_WHITE);
    if (nlist == 0) {
        const char *m = TT(een, eru);
        for (int y = 88; *m; y += 18) {                          /* '\n' separates lines */
            char ln[48];
            int n = 0;
            while (m[n] && m[n] != '\n' && n < (int)sizeof ln - 1) { ln[n] = m[n]; n++; }
            ln[n] = 0;
            gfx_text_c(CX, y, ln, 1, C_LGRAY);
            m += n;
            if (*m == '\n') m++;
        }
    } else {
        char c[16];
        snprintf(c, sizeof c, "%d / %d", (int)(sc.pos / ROW_H) + 1 > nlist ? nlist : (int)(sc.pos / ROW_H) + 1, nlist);
        gfx_text_c(CX, 200, c, 1, C_GRAY);
    }
    return picked;
}
