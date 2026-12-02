/* Level, Calculator, Sensors, Flashlight, Paint */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "os.h"

#define DEG2RAD 0.0174532925f

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ------------------------------------------------------------------ Level */

static float lv_fx, lv_fy, lv_ox, lv_oy;
static bool lv_init;

static void lv_enter(void) { lv_init = false; }

static void lv_frame(const input_t *in, float dt)
{
    (void)dt;
    hal_imu_t d;
    bool ok = os_imu(&d);
    if (ok) {
        if (!lv_init) { lv_fx = d.ax; lv_fy = d.ay; lv_init = true; }
        lv_fx += (d.ax - lv_fx) * 0.2f;
        lv_fy += (d.ay - lv_fy) * 0.2f;
    }
    if (in->tap) { lv_ox = lv_fx; lv_oy = lv_fy; }
    if (in->swipe == SW_DOWN) { lv_ox = lv_oy = 0; }

    float gx = lv_fx - lv_ox, gy = lv_fy - lv_oy;
    float ax_deg = asinf(clampf(gx, -1, 1)) / DEG2RAD;
    float ay_deg = asinf(clampf(gy, -1, 1)) / DEG2RAD;
    bool level = fabsf(ax_deg) < 1.0f && fabsf(ay_deg) < 1.0f;

    gfx_clear(C_BG);
    gfx_ring(CX, CY, 104, 101, C_GRAY);
    gfx_circle(CX, CY, 60, C_DGRAY);
    gfx_circle(CX, CY, 30, C_DGRAY);
    gfx_hline(CX - 104, CY, 208, C_DGRAY);
    gfx_vline(CX, CY - 104, 208, C_DGRAY);
    gfx_circle(CX, CY, 14, level ? C_GREEN : C_GRAY);

    /* the bubble moves towards the high side */
    float bx = clampf(gx * 120.0f, -80, 80), by = clampf(gy * 120.0f, -80, 80);
    float len = sqrtf(bx * bx + by * by);
    if (len > 82.0f) { bx *= 82.0f / len; by *= 82.0f / len; }
    gfx_fill_circle(CX + (int)bx, CY + (int)by, 13, level ? C_GREEN : C_YELLOW);
    gfx_fill_circle(CX + (int)bx - 4, CY + (int)by - 4, 3, gfx_mix(C_WHITE, level ? C_GREEN : C_YELLOW, 140));

    char a[16], b[16], t[64];
    os_fmtf(a, sizeof a, ax_deg, 1);
    os_fmtf(b, sizeof b, ay_deg, 1);
    if (!ok) snprintf(t, sizeof t, "%s", TT("No IMU", "Нет IMU"));
    else snprintf(t, sizeof t, "X %s\xC2\xB0  Y %s\xC2\xB0", a, b);
    gfx_text_c(CX, 34, t, 1, C_LGRAY);
    gfx_text_c(CX, 196, TT("tap: zero here", "тап: обнулить"), 1, C_GRAY);
}

static void lv_icon(int cx, int cy)
{
    gfx_ring(cx, cy, 24, 21, C_WHITE);
    gfx_hline(cx - 24, cy, 48, C_WHITE);
    gfx_vline(cx, cy - 24, 48, C_WHITE);
    gfx_fill_circle(cx + 8, cy - 6, 7, C_YELLOW);
}

const app_t app_level = { "Level", "Уровень", RGB(40, 170, 120), 0, lv_icon, lv_enter, lv_frame, NULL };

/* ------------------------------------------------------------------ Calculator */

static char  cal_buf[20];       /* number being typed */
static bool  cal_typing;
static double cal_acc, cal_cur;
static char  cal_op;
static bool  cal_err;

#define CAL_COLS 4
#define CAL_ROWS 5
#define CAL_X0 48
#define CAL_Y0 60
#define CAL_BW 36
#define CAL_BH 30

static const char *cal_keys[CAL_ROWS][CAL_COLS] = {
    { "C", "\xC2\xB1", "%", "\xC3\xB7" },
    { "7", "8", "9", "\xC3\x97" },
    { "4", "5", "6", "\xE2\x88\x92" },
    { "1", "2", "3", "+" },
    { "0", ".", "\xE2\x8C\xAB", "=" },
};

static void cal_reset(void)
{
    cal_buf[0] = 0; cal_typing = false; cal_acc = 0; cal_cur = 0; cal_op = 0; cal_err = false;
}

static void cal_enter(void) { cal_reset(); }

static void cal_fmt(char *out, size_t n, double v)
{
    if (cal_err || v != v) { snprintf(out, n, "Error"); return; }
    bool neg = v < 0;
    double a = neg ? -v : v;
    if (a >= 9.0e10) {
        if (a < 9.0e17) snprintf(out, n, "%s%llu", neg ? "-" : "", (unsigned long long)a);
        else snprintf(out, n, "Overflow");
        return;
    }
    unsigned long long r = (unsigned long long)(a * 1e8 + 0.5);
    unsigned long long ip = r / 100000000ULL, fp = r % 100000000ULL;
    char frac[12] = "";
    if (fp) {
        snprintf(frac, sizeof frac, "%08llu", fp);
        for (int i = (int)strlen(frac) - 1; i >= 0 && frac[i] == '0'; i--) frac[i] = 0;
    }
    if (neg && r == 0) neg = false;
    snprintf(out, n, "%s%llu%s%s", neg ? "-" : "", ip, frac[0] ? "." : "", frac);
}

static double cal_value(void) { return cal_typing ? atof(cal_buf) : cal_cur; }

static void cal_apply(void)
{
    double v = cal_value();
    if (cal_op) {
        switch (cal_op) {
        case '+': cal_acc += v; break;
        case '-': cal_acc -= v; break;
        case '*': cal_acc *= v; break;
        case '/': if (v == 0) cal_err = true; else cal_acc /= v; break;
        }
    } else cal_acc = v;
    cal_cur = cal_acc;
    cal_typing = false;
}

static void cal_set_op(char o)
{
    if (cal_op && !cal_typing) { cal_op = o; return; }   /* just changing the operator */
    cal_apply();
    cal_op = o;
}

static void cal_press(const char *k)
{
    if (cal_err && k[0] != 'C') return;
    unsigned char c0 = (unsigned char)k[0], c1 = (unsigned char)k[1];
    if ((c0 >= '0' && c0 <= '9') || c0 == '.') {
        if (!cal_typing) { cal_buf[0] = 0; cal_typing = true; if (!cal_op) cal_acc = 0; }
        size_t l = strlen(cal_buf);
        if (c0 == '.' && strchr(cal_buf, '.')) return;
        if (l >= 12) return;
        if (c0 == '.' && (l == 0 || (l == 1 && cal_buf[0] == '-'))) cal_buf[l++] = '0';
        if (l == 1 && cal_buf[0] == '0' && c0 != '.') l = 0;      /* no leading zeros */
        cal_buf[l] = (char)c0; cal_buf[l + 1] = 0;
        return;
    }
    if (c0 == 'C') { cal_reset(); return; }
    if (c0 == '=') { if (cal_op || cal_typing) { cal_apply(); cal_op = 0; } return; }
    if (c0 == '+') { cal_set_op('+'); return; }
    if (c0 == 0xC3 && c1 == 0xB7) { cal_set_op('/'); return; }
    if (c0 == 0xC3 && c1 == 0x97) { cal_set_op('*'); return; }
    if (c0 == 0xE2 && c1 == 0x88) { cal_set_op('-'); return; }
    if (c0 == 0xC2) {                                            /* +/- */
        if (cal_typing) {
            if (cal_buf[0] == '-') memmove(cal_buf, cal_buf + 1, strlen(cal_buf));
            else if (cal_buf[0]) { memmove(cal_buf + 1, cal_buf, strlen(cal_buf) + 1); cal_buf[0] = '-'; }
        } else if (!cal_op) { cal_cur = -cal_cur; cal_acc = cal_cur; }
        return;
    }
    if (c0 == '%') { double v = cal_value() / 100.0; cal_typing = false; cal_cur = v; if (!cal_op) cal_acc = v; return; }
    if (c0 == 0xE2 && c1 == 0x8C) {                              /* backspace */
        if (cal_typing) { size_t l = strlen(cal_buf); if (l) cal_buf[l - 1] = 0; if (!cal_buf[0] || strcmp(cal_buf, "-") == 0) { cal_buf[0] = 0; } }
        return;
    }
}

static void cal_frame(const input_t *in, float dt)
{
    (void)dt;
    for (int r = 0; r < CAL_ROWS; r++)
        for (int c = 0; c < CAL_COLS; c++) {
            int x = CAL_X0 + c * (CAL_BW);
            int y = CAL_Y0 + r * CAL_BH;
            if (ui_tap_rect(in, x, y, CAL_BW, CAL_BH)) cal_press(cal_keys[r][c]);
        }

    gfx_clear(C_BG);
    char out[32];
    if (cal_typing && !cal_err) snprintf(out, sizeof out, "%s", cal_buf[0] ? cal_buf : "0");
    else cal_fmt(out, sizeof out, cal_cur);
    gfx_fill_rrect(CAL_X0, 24, CAL_BW * 4, 32, 6, C_PANEL);
    int sc = gfx_text_w(out, 2) <= CAL_BW * 4 - 10 ? 2 : 1;
    int tw = gfx_text_w(out, sc);
    gfx_text(CAL_X0 + CAL_BW * 4 - 6 - tw, 24 + (32 - 16 * sc) / 2, out, sc, cal_err ? C_RED : C_WHITE, GFX_TRANSPARENT);
    if (cal_op) {
        const char *o = cal_op == '*' ? "\xC3\x97" : cal_op == '/' ? "\xC3\xB7" : cal_op == '-' ? "\xE2\x88\x92" : "+";
        gfx_text(CAL_X0 + 4, 24 + 8, o, 1, C_ORANGE, GFX_TRANSPARENT);
    }
    for (int r = 0; r < CAL_ROWS; r++)
        for (int c = 0; c < CAL_COLS; c++) {
            int x = CAL_X0 + c * CAL_BW, y = CAL_Y0 + r * CAL_BH;
            const char *k = cal_keys[r][c];
            uint16_t col = C_PANEL;
            if (c == 3) col = RGB(220, 130, 40);
            if (r == 0 && c < 3) col = RGB(90, 94, 110);
            if (k[0] == '=') col = C_GREEN;
            ui_button_rect(x + 1, y + 1, CAL_BW - 2, CAL_BH - 2, k, col, in->down && ui_in_rect(in->x, in->y, x, y, CAL_BW, CAL_BH));
        }
}

static void cal_icon(int cx, int cy)
{
    gfx_fill_rrect(cx - 20, cy - 24, 40, 12, 3, C_WHITE);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            gfx_fill_rrect(cx - 20 + c * 15, cy - 7 + r * 12, 10, 8, 2, c == 2 ? C_ORANGE : C_WHITE);
}

const app_t app_calc = { "Calculator", "Калькулятор", RGB(230, 90, 90), 0, cal_icon, cal_enter, cal_frame, NULL };

/* ------------------------------------------------------------------ Sensors */

static int sen_page;
#define SEN_PAGES 3

static void sen_enter(void) { sen_page = 0; }

static void sen_row(int y, const char *label, float v, int dec, float range, uint16_t col)
{
    char n[16], t[24];
    os_fmtf(n, sizeof n, v, dec);
    snprintf(t, sizeof t, "%s", label);
    gfx_text(40, y, t, 1, C_GRAY, GFX_TRANSPARENT);
    gfx_text(64, y, n, 1, C_WHITE, GFX_TRANSPARENT);
    gfx_fill_rect(140, y + 6, 60, 4, C_DGRAY);
    float f = clampf(v / range, -1, 1);
    if (f >= 0) gfx_fill_rect(170, y + 5, (int)(f * 30), 6, col);
    else gfx_fill_rect(170 + (int)(f * 30), y + 5, (int)(-f * 30), 6, col);
}

static void sen_frame(const input_t *in, float dt)
{
    (void)dt;
    if (in->swipe == SW_LEFT && sen_page < SEN_PAGES - 1) sen_page++;
    if (in->swipe == SW_RIGHT && sen_page > 0) sen_page--;
    if (in->tap && sen_page != 1) sen_page = (sen_page + 1) % SEN_PAGES;

    gfx_clear(C_BG);
    char t[40];

    if (sen_page == 0) {
        hal_imu_t d;
        bool ok = os_imu(&d);
        gfx_text_c(CX, 22, TT("IMU", "Гироскоп"), 1, C_CYAN);
        if (!ok) { gfx_text_c(CX, 100, TT("no data", "нет данных"), 2, C_RED); }
        else {
            sen_row(44, "AX", d.ax, 2, 2.0f, C_RED);
            sen_row(62, "AY", d.ay, 2, 2.0f, C_GREEN);
            sen_row(80, "AZ", d.az, 2, 2.0f, C_BLUE);
            sen_row(106, "GX", d.gx, 0, 300.0f, C_RED);
            sen_row(124, "GY", d.gy, 0, 300.0f, C_GREEN);
            sen_row(142, "GZ", d.gz, 0, 300.0f, C_BLUE);
            char tt[16];
            os_fmtf(tt, sizeof tt, d.temp, 1);
            snprintf(t, sizeof t, "%s %s\xC2\xB0""C", TT("Temp", "Темп."), tt);
            gfx_text_c(CX, 168, t, 1, C_ORANGE);
        }
    } else if (sen_page == 1) {
        gfx_text_c(CX, 22, TT("Touch test", "Тест тача"), 1, C_CYAN);
        gfx_circle(CX, CY, 118, C_DGRAY);
        gfx_circle(CX, CY, 60, C_DGRAY);
        gfx_hline(0, CY, 240, C_DGRAY);
        gfx_vline(CX, 0, 240, C_DGRAY);
        gfx_text(100, 36, "^", 1, C_GRAY, GFX_TRANSPARENT);
        if (in->down) {
            gfx_hline(0, in->y, 240, C_YELLOW);
            gfx_vline(in->x, 0, 240, C_YELLOW);
            gfx_fill_circle(in->x, in->y, 6, C_RED);
            snprintf(t, sizeof t, "X:%d Y:%d", in->x, in->y);
            gfx_text_c(CX, 150, t, 2, C_WHITE);
        } else {
            gfx_text_c(CX, 100, TT("touch the screen", "коснись экрана"), 1, C_GRAY);
        }
    } else {
        int mv = hal_battery_mv();
        int pct = os_battery_pct();
        gfx_text_c(CX, 22, TT("System", "Система"), 1, C_CYAN);
        snprintf(t, sizeof t, "%s %d.%03d V", TT("Battery", "Батарея"), mv / 1000, mv % 1000);
        gfx_text_c(CX, 58, t, 1, C_WHITE);
        if (pct >= 0) {
            snprintf(t, sizeof t, "%d%%", pct);
            gfx_text_c(CX, 82, t, 3, pct < 20 ? C_RED : C_GREEN);
        }
        char f[12];
        os_fmtf(f, sizeof f, os_fps(), 1);
        snprintf(t, sizeof t, "FPS %s", f);
        gfx_text_c(CX, 128, t, 1, C_LGRAY);
        uint32_t s = hal_ms() / 1000;
        snprintf(t, sizeof t, "%s %02u:%02u:%02u", TT("Uptime", "Аптайм"), (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
        gfx_text_c(CX, 148, t, 1, C_LGRAY);
        gfx_text_c(CX, 176, "RP2040  240x240  GC9A01", 1, C_DGRAY);
    }

    for (int i = 0; i < SEN_PAGES; i++) gfx_fill_circle(CX - 10 + i * 10, 212, i == sen_page ? 3 : 2, i == sen_page ? C_WHITE : C_GRAY);
}

static void sen_icon(int cx, int cy)
{
    int px = cx - 22, py = cy;
    static const int8_t wave[] = { 0, -8, -16, -8, 8, 16, 8, -4, -10, -4, 0, 6, 10, 6, 0, -4 };
    for (int i = 0; i < 15; i++) gfx_thick_line(px + i * 3, py + wave[i] / 2 + 0, px + (i + 1) * 3, py + wave[i + 1] / 2, 3, C_WHITE);
}

const app_t app_sensors = { "Sensors", "Датчики", RGB(30, 150, 190), 0, sen_icon, sen_enter, sen_frame, NULL };

/* ------------------------------------------------------------------ Flashlight */

static int fl_color, fl_level = 100;
static uint32_t fl_t0;
static const uint16_t fl_cols[] = { 0xFFFF, RGB(255, 200, 120), RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 100, 255), RGB(255, 0, 255) };
#define FL_N ((int)(sizeof fl_cols / sizeof fl_cols[0]))

static void fl_enter(void) { fl_t0 = hal_ms(); os_keep_awake(true); os_force_brightness(100); }
static void fl_leave(void) { os_keep_awake(false); os_force_brightness(-1); }

static void fl_frame(const input_t *in, float dt)
{
    (void)dt;
    if (in->swipe == SW_LEFT)  fl_color = (fl_color + 1) % FL_N;
    if (in->swipe == SW_RIGHT) fl_color = (fl_color + FL_N - 1) % FL_N;
    if (in->swipe == SW_UP && fl_level < 100)  fl_level += 20;
    if (in->swipe == SW_DOWN && fl_level > 20) fl_level -= 20;
    if (fl_level > 100) fl_level = 100;
    gfx_clear(gfx_mix(fl_cols[fl_color], C_BLACK, (uint8_t)(fl_level * 255 / 100)));
    if (hal_ms() - fl_t0 < 2500) {
        uint16_t tc = fl_color == 0 || fl_color == 1 || fl_color == 3 ? C_BLACK : C_WHITE;
        gfx_text_c(CX, 100, TT("swipe: colour / level", "свайп: цвет / яркость"), 1, tc);
        gfx_text_c(CX, 120, TT("hold: exit", "удерживай: выход"), 1, tc);
    }
}

static void fl_icon(int cx, int cy)
{
    gfx_fill_circle(cx, cy, 11, C_WHITE);
    for (int i = 0; i < 8; i++) {
        float a = (float)i * 45.0f * DEG2RAD;
        gfx_thick_line(cx + (int)(sinf(a) * 16), cy - (int)(cosf(a) * 16), cx + (int)(sinf(a) * 24), cy - (int)(cosf(a) * 24), 3, C_WHITE);
    }
}

const app_t app_flashlight = { "Flashlight", "Фонарик", RGB(200, 180, 40), 0, fl_icon, fl_enter, fl_frame, fl_leave };

/* ------------------------------------------------------------------ Paint */

#define PT_TOP 52
#define PT_BOT 184
static int pt_col, pt_size;
static bool pt_have;
static int pt_lx, pt_ly;
static const uint16_t pt_cols[6] = { C_WHITE, C_RED, C_ORANGE, C_YELLOW, C_GREEN, C_BLUE };
static const int pt_sizes[3] = { 3, 7, 14 };

static void pt_dot_pos(int i, int *x, int *y)
{
    float a = ((float)i - 3.0f) * 13.0f * DEG2RAD;
    *x = CX + (int)(sinf(a) * 100.0f);
    *y = CY + (int)(cosf(a) * 100.0f);
}

static void pt_enter(void) { gfx_clear(C_BLACK); pt_have = false; if (pt_size > 2) pt_size = 1; }

static bool pt_in_canvas(int x, int y) { return y >= PT_TOP && y < PT_BOT && ui_in_circle(x, y, CX, CY, 116); }

static void pt_frame(const input_t *in, float dt)
{
    (void)dt;
    uint16_t pen = pt_col == 6 ? C_BLACK : pt_cols[pt_col];

    if (in->pressed) {
        for (int i = 0; i < 7; i++) {
            int x, y;
            pt_dot_pos(i, &x, &y);
            if (ui_in_circle(in->x, in->y, x, y, 14)) pt_col = i;
        }
        if (ui_in_circle(in->x, in->y, 84, 34, 16)) gfx_fill_rect(0, PT_TOP, 240, PT_BOT - PT_TOP, C_BLACK);
        if (ui_in_circle(in->x, in->y, 120, 34, 16)) { os_home(); return; }
        if (ui_in_circle(in->x, in->y, 156, 34, 16)) pt_size = (pt_size + 1) % 3;
        pen = pt_col == 6 ? C_BLACK : pt_cols[pt_col];
    }

    if (in->down && pt_in_canvas(in->x, in->y) && (pt_have || pt_in_canvas(in->sx, in->sy))) {
        int r = pt_sizes[pt_size] / 2;
        if (pt_have) gfx_thick_line(pt_lx, pt_ly, in->x, in->y, pt_sizes[pt_size], pen);
        else gfx_fill_circle(in->x, in->y, r, pen);
        pt_lx = in->x; pt_ly = in->y; pt_have = true;
    } else {
        pt_have = false;
    }

    /* toolbars are redrawn every frame; the canvas itself lives in the framebuffer */
    gfx_fill_rect(0, 0, 240, PT_TOP, C_BLACK);
    gfx_fill_rect(0, PT_BOT, 240, 240 - PT_BOT, C_BLACK);
    ui_button_circle(84, 34, 16, "C", C_PANEL, false);
    ui_button_circle(120, 34, 16, "X", C_RED, false);
    char s[8];
    snprintf(s, sizeof s, "%d", pt_sizes[pt_size]);
    ui_button_circle(156, 34, 16, s, C_PANEL, false);
    for (int i = 0; i < 7; i++) {
        int x, y;
        pt_dot_pos(i, &x, &y);
        uint16_t c = i == 6 ? C_DGRAY : pt_cols[i];
        gfx_fill_circle(x, y, 10, c);
        if (i == 6) { gfx_line(x - 4, y - 4, x + 4, y + 4, C_WHITE); gfx_line(x - 4, y + 4, x + 4, y - 4, C_WHITE); }
        if (i == pt_col) gfx_ring(x, y, 14, 12, C_WHITE);
    }
}

static void pt_icon(int cx, int cy)
{
    gfx_fill_circle(cx - 10, cy - 8, 8, C_RED);
    gfx_fill_circle(cx + 8, cy - 10, 8, C_YELLOW);
    gfx_fill_circle(cx - 8, cy + 10, 8, C_GREEN);
    gfx_fill_circle(cx + 10, cy + 8, 8, C_BLUE);
}

const app_t app_paint = { "Paint", "Рисовалка", RGB(190, 70, 170), APP_NO_LONGPRESS, pt_icon, pt_enter, pt_frame, NULL };
