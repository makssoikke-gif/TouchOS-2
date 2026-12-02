/* Settings: brightness, auto-dim, language, display flip, tilt rotation, format drive, reset scores.
 * The list scrolls (swipe up / down). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui_files.h"
#include "fat.h"

#define ROW_X 34
#define ROW_W 172
#define ROW_H 36
#define TOP   56
#define BOT   200
#define NROWS 7

enum { R_BRIGHT, R_DIM, R_LANG, R_FLIP, R_TILT, R_FORMAT, R_RESET };

static scroll_t sc;
static int confirm_row = -1;
static uint32_t confirm_ms;
static bool dirty;
static int touch_mode;            /* 0 undecided, 1 slider, 2 scroll */
static const char *note_en, *note_ru;
static uint32_t note_ms;

static void enter(void) { confirm_row = -1; dirty = false; memset(&sc, 0, sizeof sc); touch_mode = 0; note_en = NULL; }
static void leave(void) { if (dirty) { os_save(); dirty = false; } }

static int row_y(int i) { return TOP + i * ROW_H - (int)sc.pos; }

static bool confirm(int row)
{
    if (confirm_row == row) { confirm_row = -1; return true; }
    confirm_row = row; confirm_ms = hal_ms();
    return false;
}

static void frame(const input_t *in, float dt)
{
    settings_t *c = os_cfg();
    float max = (float)(NROWS * ROW_H - (BOT - TOP));

    /* a touch that starts on the brightness row and moves sideways drags the slider, otherwise it scrolls */
    if (in->pressed) {
        touch_mode = (in->sy >= row_y(R_BRIGHT) && in->sy < row_y(R_BRIGHT) + ROW_H && in->sy >= TOP && in->sy < BOT) ? 0 : 2;
        if (touch_mode == 0 && in->sx < ROW_X) touch_mode = 2;
    }
    if (in->down && touch_mode == 0) {
        int adx = in->dx < 0 ? -in->dx : in->dx, ady = in->dy < 0 ? -in->dy : in->dy;
        if (adx >= 6 && adx >= ady) touch_mode = 1;
        else if (ady >= 8) touch_mode = 2;
    }
    if (touch_mode == 1 && in->down) {
        int v = 5 + (in->x - (ROW_X + 14)) * 95 / (ROW_W - 28);
        if (v < 5) v = 5;
        if (v > 100) v = 100;
        if (v != c->brightness) { c->brightness = (uint8_t)v; dirty = true; }
    }
    input_t sin = *in;
    if (touch_mode != 2 && in->down) { sin.down = false; sin.pressed = false; }     /* not scrolling */
    scroll_update(&sc, &sin, dt, max);
    if (in->released && dirty) { os_save(); dirty = false; }

    if (in->tap && in->y >= TOP && in->y < BOT && in->x >= ROW_X && in->x < ROW_X + ROW_W) {
        int r = (int)((in->y - TOP + sc.pos) / ROW_H);
        switch (r) {
        case R_BRIGHT: {                               /* tap on the slider sets the value */
            int v = 5 + (in->x - (ROW_X + 14)) * 95 / (ROW_W - 28);
            c->brightness = (uint8_t)(v < 5 ? 5 : v > 100 ? 100 : v); os_save(); break;
        }
        case R_DIM:  c->dim_idx = (uint8_t)((c->dim_idx + 1) % 5); os_save(); break;
        case R_LANG: c->lang ^= 1; os_save(); break;
        case R_FLIP: c->mirror ^= 1; os_apply_settings(); os_save(); break;
        case R_TILT: c->imu_rot = (uint8_t)((c->imu_rot + 1) & 3); os_save(); break;
        case R_FORMAT:
            if (hal_usb_host_active()) { note_en = "Drive is in use over USB"; note_ru = "Диск занят по USB"; note_ms = hal_ms(); confirm_row = -1; }
            else if (confirm(R_FORMAT)) { fat_format(); fat_invalidate(); note_en = "Drive formatted"; note_ru = "Диск отформатирован"; note_ms = hal_ms(); }
            break;
        case R_RESET:
            if (confirm(R_RESET)) { memset(c->best, 0, sizeof c->best); os_save(); }
            break;
        default: break;
        }
    }
    if (confirm_row >= 0 && hal_ms() - confirm_ms > 3000) confirm_row = -1;
    if (note_en && hal_ms() - note_ms > 2500) note_en = NULL;

    gfx_clear(C_BG);
    for (int i = 0; i < NROWS; i++) {
        int y = row_y(i);
        if (y + ROW_H < TOP || y > BOT) continue;
        bool conf = confirm_row == i;
        gfx_fill_rrect(ROW_X, y, ROW_W, ROW_H - 4, 8, conf ? C_RED : C_PANEL);
        int ty = y + (ROW_H - 4 - 16) / 2;
        char b[24];
        const char *lab = "", *val = NULL;
        uint16_t vc = C_CYAN;
        switch (i) {
        case R_BRIGHT:
            lab = TT("Brightness", "Яркость");
            snprintf(b, sizeof b, "%d%%", c->brightness); val = b; vc = C_WHITE;
            ty = y + 1;
            break;
        case R_DIM:    lab = TT("Auto-dim", "Затухание"); val = os_dim_label(c->dim_idx); break;
        case R_LANG:   lab = TT("Language", "Язык"); val = c->lang ? "Русский" : "English"; break;
        case R_FLIP:   lab = TT("Flip display", "Отразить экран"); val = c->mirror ? TT("On", "Вкл") : TT("Off", "Выкл"); vc = c->mirror ? C_GREEN : C_GRAY; break;
        case R_TILT:   lab = TT("Tilt rotation", "Поворот наклона"); snprintf(b, sizeof b, "%d\xC2\xB0", c->imu_rot * 90); val = b; break;
        case R_FORMAT: lab = conf ? TT("Tap again: ERASE ALL", "Ещё раз: СТЕРЕТЬ ВСЁ") : TT("Format drive", "Форматировать диск"); break;
        default:       lab = conf ? TT("Tap again to confirm", "Нажми ещё раз") : TT("Reset high scores", "Сбросить рекорды"); break;
        }
        if (val) {
            gfx_text(ROW_X + 10, ty, lab, 1, C_LGRAY, GFX_TRANSPARENT);
            gfx_text(ROW_X + ROW_W - 10 - gfx_text_w(val, 1), ty, val, 1, vc, GFX_TRANSPARENT);
        } else gfx_text_c(CX, ty, lab, 1, conf ? C_WHITE : C_LGRAY);
        if (i == R_BRIGHT) {
            int tx0 = ROW_X + 14, tw = ROW_W - 28;
            gfx_fill_rrect(tx0, y + 22, tw, 4, 2, C_DGRAY);
            int kx = tx0 + (c->brightness - 5) * tw / 95;
            gfx_fill_rrect(tx0, y + 22, kx - tx0, 4, 2, C_CYAN);
            gfx_fill_circle(kx, y + 24, 6, C_WHITE);
        }
    }
    gfx_fill_rect(0, 0, SCR_W, TOP - 2, C_BG);                 /* mask rows that scrolled out */
    gfx_fill_rect(0, BOT, SCR_W, SCR_H - BOT, C_BG);
    gfx_text_c(CX, 18, TT("Settings", "Настройки"), 2, C_WHITE);
    if (note_en) gfx_text_c(CX, 208, TT(note_en, note_ru), 1, C_YELLOW);
    else gfx_text_c(CX, 208, "TouchOS 2.0", 1, C_GRAY);
    if (sc.pos > 2) gfx_fill_tri(CX - 5, 52, CX + 5, 52, CX, 47, C_GRAY);       /* more rows above / below */
    if (sc.pos < max - 2) gfx_fill_tri(CX - 5, 201, CX + 5, 201, CX, 206, C_GRAY);
}

static void icon(int cx, int cy)
{
    for (int i = 0; i < 8; i++) {
        float a = (float)i * 0.785398f;
        gfx_thick_line(cx, cy, cx + (int)(sinf(a) * 22), cy - (int)(cosf(a) * 22), 7, C_WHITE);
    }
    gfx_fill_circle(cx, cy, 16, C_WHITE);
    gfx_fill_circle(cx, cy, 7, RGB(120, 124, 140));
}

const app_t app_settings = { "Settings", "Настройки", RGB(120, 124, 140), 0, icon, enter, frame, leave };
