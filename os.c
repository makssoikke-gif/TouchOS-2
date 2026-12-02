#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"
#include "blockdev.h"

/* ------------------------------------------------------------------ settings */

#define SETTINGS_MAGIC 0x544F5332u   /* 'TOS2' */
static settings_t cfg;

static uint32_t cfg_sum(const settings_t *s)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t a = 1, b = 0;
    for (uint32_t i = 0; i < offsetof(settings_t, sum); i++) { a = (a + p[i]) % 65521u; b = (b + a) % 65521u; }
    return (b << 16) | a;
}

static void cfg_defaults(void)
{
    memset(&cfg, 0, sizeof cfg);
    cfg.magic = SETTINGS_MAGIC;
    cfg.brightness = 80;
    cfg.dim_idx = 2;      /* 30 s */
    cfg.lang = 1;         /* Russian by default; switch in Settings */
    cfg.mirror = 1;       /* this panel scans mirrored: flip it back by default */
    cfg.imu_rot = 1;      /* IMU axes are 90 deg off relative to the screen */
}

settings_t *os_cfg(void) { return &cfg; }

void os_save(void)
{
    cfg.magic = SETTINGS_MAGIC;
    cfg.sum = cfg_sum(&cfg);
    hal_store_save(&cfg, sizeof cfg);
}

const char *os_tr(const char *en, const char *ru) { return cfg.lang ? ru : en; }

static const uint16_t dim_table[] = { 0, 15, 30, 60, 120 };
#define DIM_N ((int)(sizeof dim_table / sizeof dim_table[0]))

const char *os_dim_label(int idx)
{
    static const char *en[] = { "Never", "15 s", "30 s", "1 min", "2 min" };
    static const char *ru[] = { "Никогда", "15 с", "30 с", "1 мин", "2 мин" };
    if (idx < 0 || idx >= DIM_N) idx = 0;
    return cfg.lang ? ru[idx] : en[idx];
}

/* ------------------------------------------------------------------ random */

static uint32_t rng_state = 0x1234567u;
uint32_t os_rand(void)
{
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}

/* ------------------------------------------------------------------ battery */

int os_battery_pct(void)
{
    int mv = hal_battery_mv();
    if (mv <= 0) return -1;
    static const int tv[] = { 3300, 3500, 3600, 3700, 3800, 3900, 4000, 4100, 4200 };
    static const int tp[] = { 0, 5, 15, 30, 48, 63, 77, 90, 100 };
    if (mv <= tv[0]) return 0;
    if (mv >= tv[8]) return 100;
    for (int i = 1; i < 9; i++)
        if (mv <= tv[i]) return tp[i - 1] + (tp[i] - tp[i - 1]) * (mv - tv[i - 1]) / (tv[i] - tv[i - 1]);
    return 100;
}

bool os_imu(hal_imu_t *d)
{
    if (!hal_imu_read(d)) return false;
    for (int i = 0; i < (cfg.imu_rot & 3); i++) {          /* each step rotates the (x, y) plane by 90 degrees */
        float t = d->ax; d->ax = -d->ay; d->ay = t;
        t = d->gx; d->gx = -d->gy; d->gy = t;
    }
    return true;
}

void os_apply_settings(void) { hal_display_mirror(cfg.mirror != 0); }

void os_fmtf(char *buf, int n, float v, int dec)
{
    static const long p10[] = { 1, 10, 100, 1000 };
    if (dec < 0) dec = 0;
    if (dec > 3) dec = 3;
    long s = lroundf(fabsf(v) * (float)p10[dec]);
    bool neg = v < 0 && s != 0;
    if (dec) snprintf(buf, (size_t)n, "%s%ld.%0*ld", neg ? "-" : "", s / p10[dec], dec, s % p10[dec]);
    else     snprintf(buf, (size_t)n, "%s%ld", neg ? "-" : "", s);
}

/* ------------------------------------------------------------------ ui helpers */

bool ui_in_rect(int px, int py, int x, int y, int w, int h) { return px >= x && py >= y && px < x + w && py < y + h; }
bool ui_in_circle(int px, int py, int cx, int cy, int r)
{
    int dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}
bool ui_tap_rect(const input_t *in, int x, int y, int w, int h) { return in->tap && ui_in_rect(in->x, in->y, x, y, w, h); }
bool ui_tap_circle(const input_t *in, int cx, int cy, int r) { return in->tap && ui_in_circle(in->x, in->y, cx, cy, r); }
bool ui_down_circle(const input_t *in, int cx, int cy, int r)
{
    return in->down && ui_in_circle(in->sx, in->sy, cx, cy, r) && ui_in_circle(in->x, in->y, cx, cy, r);
}

bool ui_repeat_circle(const input_t *in, int cx, int cy, int r)
{
    static uint32_t next_ms;
    if (!ui_in_circle(in->sx, in->sy, cx, cy, r) || !ui_in_circle(in->x, in->y, cx, cy, r)) return false;
    if (in->pressed) { next_ms = 450; return true; }
    if (in->down && in->held_ms >= next_ms) { next_ms += 110; return true; }
    return false;
}

void ui_button_circle(int cx, int cy, int r, const char *label, uint16_t col, bool pressed)
{
    gfx_fill_circle(cx, cy, r, pressed ? gfx_mix(C_WHITE, col, 90) : col);
    gfx_text(cx - gfx_text_w(label, 1) / 2, cy - 8, label, 1, C_WHITE, GFX_TRANSPARENT);
}

void ui_button_rect(int x, int y, int w, int h, const char *label, uint16_t col, bool pressed)
{
    gfx_fill_rrect(x, y, w, h, 6, pressed ? gfx_mix(C_WHITE, col, 90) : col);
    int tw = gfx_text_w(label, 1);
    gfx_text(x + (w - tw) / 2, y + (h - 16) / 2, label, 1, C_WHITE, GFX_TRANSPARENT);
}

/* ------------------------------------------------------------------ app table */

static const app_t *const apps[] = {
    &app_docs, &app_photos, &app_logger, &app_stopwatch, &app_timer, &app_level, &app_calc, &app_sensors,
    &app_flashlight, &app_paint, &app_snake, &app_2048, &app_flap, &app_tilt, &app_settings,
};
#define NAPPS ((int)(sizeof apps / sizeof apps[0]))

int os_app_index(const char *name_en)
{
    for (int i = 0; i < NAPPS; i++) if (strcmp(apps[i]->name_en, name_en) == 0) return i;
    return -1;
}

static const app_t *cur_app;      /* NULL = launcher */
static bool keep_awake;
static int forced_bl = -1;

void os_keep_awake(bool on) { keep_awake = on; }
void os_force_brightness(int pct) { forced_bl = pct; }

/* ------------------------------------------------------------------ launcher */

static int   lau_index;
static float lau_pos;

static void draw_status(void)
{
    int pct = os_battery_pct();
    char b[12];
    if (pct < 0) snprintf(b, sizeof b, "--");
    else snprintf(b, sizeof b, "%d%%", pct);
    gfx_text_c(CX, 20, b, 2, (pct >= 0 && pct < 20) ? C_RED : C_LGRAY);
    if (hal_usb_host_active()) gfx_text_c(CX, 4, "USB", 1, C_CYAN);
}

static void launcher_frame(const input_t *in, float dt)
{
    if (in->swipe == SW_LEFT && lau_index < NAPPS - 1) lau_index++;
    if (in->swipe == SW_RIGHT && lau_index > 0) lau_index--;
    if (in->tap) {
        if (ui_in_circle(in->x, in->y, CX, CY, 58)) {
            cur_app = apps[lau_index];
            keep_awake = false; forced_bl = -1;
            if (cur_app->enter) cur_app->enter();
            return;
        }
        if (in->x > 168 && lau_index < NAPPS - 1) lau_index++;
        else if (in->x < 72 && lau_index > 0) lau_index--;
    }

    float k = dt * 14.0f; if (k > 1) k = 1;
    lau_pos += ((float)lau_index - lau_pos) * k;

    gfx_clear(C_BG);

    draw_status();

    /* carousel: far items first so the centred one is on top */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < NAPPS; i++) {
            float off = (float)i - lau_pos;
            float ao = fabsf(off);
            if (ao > 1.9f) continue;
            bool centre = ao < 0.5f;
            if ((pass == 0) == centre) continue;
            int x = CX + (int)(off * 84.0f);
            int r = (int)(52.0f - 28.0f * (ao > 1.0f ? 1.0f : ao));
            const app_t *a = apps[i];
            uint16_t col = a->color;
            if (!centre) col = gfx_mix(col, C_BG, 150);
            gfx_fill_circle(x, CY + 4, r, col);
            if (centre && ao < 0.2f) {
                gfx_ring(x, CY + 4, r + 5, r + 3, gfx_mix(a->color, C_BG, 120));
                if (a->icon) a->icon(x, CY + 4);
            } else {
                const char *nm = cfg.lang ? a->name_ru : a->name_en;
                char s[5] = { 0 };
                const uint8_t *p = (const uint8_t *)nm;
                int n = (p[0] >= 0xC0) ? 2 : 1;
                memcpy(s, nm, (size_t)n);
                gfx_text_c(x, CY + 4 - 16, s, 2, C_WHITE);
            }
        }
    }

    const app_t *sel = apps[lau_index];
    gfx_text_c(CX, 168, cfg.lang ? sel->name_ru : sel->name_en, 2, C_WHITE);

    /* page dots on the bottom arc */
    for (int i = 0; i < NAPPS; i++) {
        float ang = ((float)i - (float)(NAPPS - 1) / 2.0f) * 6.5f * 0.0174533f;
        int x = CX + (int)(sinf(ang) * 108.0f);
        int y = CY + (int)(cosf(ang) * 108.0f);
        gfx_fill_circle(x, y, i == lau_index ? 3 : 2, i == lau_index ? C_WHITE : C_GRAY);
    }
}

/* ------------------------------------------------------------------ input */

static input_t in_state;
static bool lp_done;
static uint32_t t0_ms;
static int maxd;

static void input_update(uint32_t now)
{
    hal_touch_t t;
    hal_touch_read(&t);
    input_t *in = &in_state;
    in->pressed = in->released = in->tap = false;
    in->swipe = SW_NONE;
    if (t.down) {
        if (!in->down) {
            in->pressed = true;
            in->sx = t.x; in->sy = t.y;
            t0_ms = now; maxd = 0; lp_done = false;
        }
        in->x = t.x; in->y = t.y;
        in->dx = t.x - in->sx; in->dy = t.y - in->sy;
        int m = abs(in->dx) > abs(in->dy) ? abs(in->dx) : abs(in->dy);
        if (m > maxd) maxd = m;
        in->held_ms = now - t0_ms;
        in->down = true;
    } else if (in->down) {
        in->down = false;
        in->released = true;
        uint32_t dur = now - t0_ms;
        if (!lp_done) {
            if (dur < 700 && maxd >= 32) {
                if (abs(in->dx) >= abs(in->dy)) in->swipe = in->dx < 0 ? SW_LEFT : SW_RIGHT;
                else in->swipe = in->dy < 0 ? SW_UP : SW_DOWN;
            } else if (dur < 500 && maxd < 14) {
                in->tap = true;
            }
        }
    }
}

/* ------------------------------------------------------------------ main loop */

static uint32_t last_ms, last_activity_ms, frame_start;
static int bl_cur = 0;
static bool swallow;
static float fps_avg = 30.0f;

void os_home(void)
{
    if (cur_app && cur_app->leave) cur_app->leave();
    cur_app = NULL;
    keep_awake = false; forced_bl = -1;
}

float os_fps(void) { return fps_avg; }

void os_init(void)
{
    hal_init();
    if (!hal_store_load(&cfg, sizeof cfg) || cfg.magic != SETTINGS_MAGIC || cfg.sum != cfg_sum(&cfg)) cfg_defaults();
    if (cfg.brightness < 5 || cfg.brightness > 100) cfg.brightness = 80;
    if (cfg.dim_idx >= DIM_N) cfg.dim_idx = 2;
    cfg.imu_rot &= 3;
    os_apply_settings();
    rng_state ^= hal_ms() * 2654435761u + 1u;
    last_ms = last_activity_ms = hal_ms();
    gfx_clear(C_BG);
    hal_present();
    bl_cur = 0;
}

void os_frame(void)
{
    hal_wait();                                   /* previous frame fully sent */
    uint32_t now = hal_ms();
    frame_start = now;
    float dt = (float)(now - last_ms) / 1000.0f;
    last_ms = now;
    if (dt < 0.001f) dt = 0.001f;
    if (dt > 0.1f) dt = 0.1f;
    fps_avg += (1.0f / dt - fps_avg) * 0.05f;

    input_update(now);
    input_t *in = &in_state;

    /* power management: dim, then switch off, wake on touch */
    uint32_t dim_s = dim_table[cfg.dim_idx];
    if (in->down || in->pressed) {
        bool was_off = dim_s && !keep_awake && (now - last_activity_ms) > dim_s * 2000u;
        last_activity_ms = now;
        if (was_off) swallow = true;
    }
    if (keep_awake) last_activity_ms = now;
    uint32_t idle = now - last_activity_ms;
    int target = forced_bl >= 0 ? forced_bl : cfg.brightness;
    if (dim_s && idle > dim_s * 2000u) target = 0;
    else if (dim_s && idle > dim_s * 1000u) target = target > 12 ? 12 : target;
    bl_cur += (target - bl_cur) / 4 + ((target > bl_cur) - (target < bl_cur));
    if ((target > bl_cur && target - bl_cur < 2) || (target < bl_cur && bl_cur - target < 2)) bl_cur = target;
    hal_backlight(bl_cur);

    if (swallow) {
        if (!in->down) swallow = false;
        memset(in, 0, sizeof *in);
    }

    /* "hold to go home" */
    if (cur_app && in->down && !lp_done && in->held_ms >= 900 && maxd < 14 && !(cur_app->flags & APP_NO_LONGPRESS)) {
        lp_done = true;
        os_home();
        in->down = false; in->pressed = false; in->tap = false; in->swipe = SW_NONE;
        memset(in, 0, sizeof *in);
        swallow = true;
    }

    if (cur_app) {
        if (lp_done) { in->tap = false; in->swipe = SW_NONE; }
        cur_app->frame(in, dt);
    } else {
        launcher_frame(in, dt);
    }

    hal_present();

    /* frame pacing: ~30 fps */
    uint32_t spent = hal_ms() - frame_start;
    if (spent < 33) hal_idle_ms(33 - spent);
    hal_usb_task();
    bd_tick();
}
