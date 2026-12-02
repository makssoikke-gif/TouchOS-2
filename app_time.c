/* Stopwatch, Timer */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "os.h"

/* ------------------------------------------------------------------ Stopwatch */

static bool sw_run;
static uint32_t sw_start, sw_acc;
static uint32_t laps[3];
static int nlaps;

static uint32_t sw_elapsed(void) { return sw_acc + (sw_run ? hal_ms() - sw_start : 0); }

static void fmt_ms(char *b, int n, uint32_t ms)
{
    snprintf(b, (size_t)n, "%02u:%02u.%02u", (unsigned)(ms / 60000 % 100), (unsigned)(ms / 1000 % 60), (unsigned)(ms / 10 % 100));
}

static void sw_frame(const input_t *in, float dt)
{
    (void)dt;
    const int ly = 194, lx = 82, rx = 158, r = 24;
    if (ui_tap_circle(in, rx, ly, r)) {
        if (sw_run) { sw_acc += hal_ms() - sw_start; sw_run = false; }
        else { sw_start = hal_ms(); sw_run = true; }
    }
    if (ui_tap_circle(in, lx, ly, r)) {
        if (sw_run) {
            for (int i = 2; i > 0; i--) laps[i] = laps[i - 1];
            laps[0] = sw_elapsed();
            if (nlaps < 3) nlaps++;
        } else { sw_acc = 0; nlaps = 0; }
    }

    gfx_clear(C_BG);
    uint32_t ms = sw_elapsed();
    char b[24];
    snprintf(b, sizeof b, "%02u:%02u", (unsigned)(ms / 60000 % 100), (unsigned)(ms / 1000 % 60));
    gfx_text_c(CX, 48, b, 4, C_WHITE);
    snprintf(b, sizeof b, ".%02u", (unsigned)(ms / 10 % 100));
    gfx_text_c(CX, 112, b, 2, C_ORANGE);
    for (int i = 0; i < nlaps && i < 2; i++) {
        char l[32], t[16];
        fmt_ms(t, sizeof t, laps[i]);
        snprintf(l, sizeof l, "%s %d  %s", TT("Lap", "Круг"), nlaps - i, t);
        gfx_text_c(CX, 140 + i * 17, l, 1, i ? C_GRAY : C_LGRAY);
    }
    ui_button_circle(lx, ly, r, sw_run ? TT("LAP", "КРУГ") : TT("RESET", "СБРОС"), C_PANEL,
                     ui_down_circle(in, lx, ly, r));
    ui_button_circle(rx, ly, r, sw_run ? TT("STOP", "СТОП") : TT("START", "СТАРТ"), sw_run ? C_RED : C_GREEN,
                     ui_down_circle(in, rx, ly, r));
}

static void sw_icon(int cx, int cy)
{
    gfx_ring(cx, cy + 3, 21, 18, C_WHITE);
    gfx_fill_rect(cx - 4, cy - 24, 8, 5, C_WHITE);
    gfx_fill_rect(cx - 1, cy - 20, 3, 5, C_WHITE);
    gfx_thick_line(cx, cy + 3, cx + 9, cy - 8, 3, C_WHITE);
}

const app_t app_stopwatch = { "Stopwatch", "Секундомер", RGB(240, 140, 40), 0, sw_icon, NULL, sw_frame, NULL };

/* ------------------------------------------------------------------ Timer */

typedef enum { TM_SET, TM_RUN, TM_PAUSE, TM_DONE } tm_state_t;
static tm_state_t tm_st = TM_SET;
static int tm_total = 300;          /* seconds */
static uint32_t tm_end_ms;          /* when running */
static float tm_rem = 300;          /* seconds left (paused) */

static float tm_left(void)
{
    if (tm_st == TM_RUN) {
        int32_t d = (int32_t)(tm_end_ms - hal_ms());
        return d > 0 ? (float)d / 1000.0f : 0.0f;
    }
    return tm_rem;
}

static void tm_enter(void)
{
    if (tm_st == TM_DONE) tm_st = TM_SET;
}

static void tm_leave(void) { os_force_brightness(-1); os_keep_awake(false); }

static void tm_frame(const input_t *in, float dt)
{
    (void)dt;
    char b[24];
    if (tm_st == TM_SET) {
        os_force_brightness(-1);
        if (ui_repeat_circle(in, 60, 150, 19))  { tm_total -= 60; }
        if (ui_repeat_circle(in, 100, 150, 19)) { tm_total += 60; }
        if (ui_repeat_circle(in, 140, 150, 19)) { tm_total -= 10; }
        if (ui_repeat_circle(in, 180, 150, 19)) { tm_total += 10; }
        if (tm_total < 10) tm_total = 10;
        if (tm_total > 99 * 60 + 59) tm_total = 99 * 60 + 59;
        if (ui_tap_circle(in, 120, 200, 24)) {
            tm_rem = (float)tm_total;
            tm_end_ms = hal_ms() + (uint32_t)tm_total * 1000u;
            tm_st = TM_RUN;
        }
        gfx_clear(C_BG);
        gfx_text_c(CX, 24, TT("Timer", "Таймер"), 2, C_WHITE);
        snprintf(b, sizeof b, "%02d:%02d", tm_total / 60, tm_total % 60);
        gfx_text_c(CX, 70, b, 4, C_WHITE);
        static const char *lab[] = { "-1m", "+1m", "-10s", "+10s" };
        static const char *labr[] = { "-1м", "+1м", "-10с", "+10с" };
        for (int i = 0; i < 4; i++)
            ui_button_circle(60 + i * 40, 150, 19, os_cfg()->lang ? labr[i] : lab[i], C_BLUE, ui_down_circle(in, 60 + i * 40, 150, 19));
        ui_button_circle(120, 200, 24, TT("START", "СТАРТ"), C_GREEN, ui_down_circle(in, 120, 200, 24));
        return;
    }

    float left = tm_left();
    if (tm_st == TM_RUN && left <= 0.0f) { tm_st = TM_DONE; tm_rem = 0; }

    if (tm_st == TM_DONE) {
        os_keep_awake(true);
        os_force_brightness(100);
        bool flash = (hal_ms() / 350) & 1;
        gfx_clear(flash ? C_RED : C_BLACK);
        gfx_text_c(CX, 70, "00:00", 4, C_WHITE);
        gfx_text_c(CX, 128, TT("TIME'S UP!", "ВРЕМЯ!"), 2, C_WHITE);
        gfx_text_c(CX, 178, TT("tap to dismiss", "нажми, чтобы закрыть"), 1, C_LGRAY);
        if (in->tap || in->pressed) { tm_st = TM_SET; os_keep_awake(false); os_force_brightness(-1); }
        return;
    }

    gfx_clear(C_BG);
    gfx_ring(CX, CY, 114, 106, C_DGRAY);
    float frac = left / (float)tm_total;
    if (frac > 1) frac = 1;
    gfx_arc(CX, CY, 114, 106, 0.0f, 360.0f * frac, tm_st == TM_RUN ? C_CYAN : C_ORANGE);
    int sec = (int)ceilf(left);
    snprintf(b, sizeof b, "%02d:%02d", sec / 60, sec % 60);
    gfx_text_c(CX, 84, b, 4, C_WHITE);
    if (tm_st == TM_PAUSE) gfx_text_c(CX, 56, TT("PAUSED", "ПАУЗА"), 1, C_ORANGE);

    const int ly = 188, lx = 84, rx = 156, r = 24;
    if (ui_tap_circle(in, lx, ly, r)) { tm_st = TM_SET; return; }
    if (ui_tap_circle(in, rx, ly, r)) {
        if (tm_st == TM_RUN) { tm_rem = left; tm_st = TM_PAUSE; }
        else { tm_end_ms = hal_ms() + (uint32_t)(tm_rem * 1000.0f); tm_st = TM_RUN; }
    }
    ui_button_circle(lx, ly, r, TT("STOP", "СТОП"), C_RED, ui_down_circle(in, lx, ly, r));
    ui_button_circle(rx, ly, r, tm_st == TM_RUN ? TT("PAUSE", "ПАУЗА") : TT("PLAY", "ПУСК"), C_GREEN, ui_down_circle(in, rx, ly, r));
}

static void tm_icon(int cx, int cy)
{
    gfx_fill_rect(cx - 17, cy - 24, 34, 4, C_WHITE);
    gfx_fill_rect(cx - 17, cy + 20, 34, 4, C_WHITE);
    gfx_fill_tri(cx - 14, cy - 20, cx + 14, cy - 20, cx, cy, C_WHITE);
    gfx_fill_tri(cx, cy, cx - 14, cy + 20, cx + 14, cy + 20, C_WHITE);
    gfx_fill_tri(cx - 7, cy + 18, cx + 7, cy + 18, cx, cy + 8, RGB(240, 200, 90));
}

const app_t app_timer = { "Timer", "Таймер", RGB(150, 90, 220), 0, tm_icon, tm_enter, tm_frame, tm_leave };
