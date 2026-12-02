/* Logger: records IMU, temperature and battery voltage to Logs/LOGnnnn.CSV on the drive.
 * Flash friendly: samples are collected in RAM, written to the cache in blocks, the cache reaches the flash
 * only every 30 s (and on stop). Leaving the app or plugging in a PC stops and closes the file. */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "ui_files.h"
#include "blockdev.h"

static const struct { int hz; uint16_t ms; } rates[] = { { 1, 1000 }, { 2, 500 }, { 5, 200 }, { 10, 100 } };
#define NRATES 4
static int rate_idx = 1;

static bool rec;
static fat_wfile_t wf;
static char fname[20];
static char next_name[20];
static bool next_valid;
static uint32_t start_ms, next_sample_ms, last_flush_ms, samples;
static const char *err_en, *err_ru;
static char buf[1536];
static int blen;

static const char *const csv_ext[] = { "csv", NULL };

static void find_next_name(void)
{
    static fat_entry_t e[FAT_LIST_MAX];
    int n = fat_list("Logs", e, FAT_LIST_MAX, csv_ext), top = 0;
    for (int i = 0; i < n; i++) {
        int v;
        if (strlen(e[i].name) == 11 && strncasecmp(e[i].name, "LOG", 3) == 0 && sscanf(e[i].name + 3, "%4d", &v) == 1 && v > top) top = v;
    }
    snprintf(next_name, sizeof next_name, "LOG%04d.CSV", top + 1 > 9999 ? 9999 : top + 1);
    next_valid = n >= 0;
}

static bool write_out(void)
{
    if (blen && !fat_append(&wf, buf, (uint32_t)blen)) { blen = 0; return false; }
    blen = 0;
    return true;
}

static void stop_rec(const char *en, const char *ru)
{
    if (!rec) return;
    write_out();
    fat_close(&wf);
    bd_auto_flush(true);
    bd_flush();
    rec = false;
    err_en = en; err_ru = ru;
    next_valid = false;
}

static void start_rec(void)
{
    if (!next_valid) find_next_name();
    if (!next_valid || !fat_create("Logs", next_name, &wf)) { err_en = "Cannot create file"; err_ru = "Не создать файл"; return; }
    snprintf(fname, sizeof fname, "%s", next_name);
    const char *hdr = "ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,temp_c,batt_mv\n";
    blen = 0;
    if (!fat_append(&wf, hdr, (uint32_t)strlen(hdr))) { fat_close(&wf); err_en = "Disk full"; err_ru = "Диск заполнен"; return; }
    bd_auto_flush(false);
    rec = true; samples = 0; err_en = err_ru = NULL;
    start_ms = hal_ms(); next_sample_ms = start_ms; last_flush_ms = start_ms;
}

static void sample(uint32_t now)
{
    hal_imu_t d;
    if (!os_imu(&d)) { memset(&d, 0, sizeof d); }
    char v[7][12];
    os_fmtf(v[0], 12, d.ax, 3); os_fmtf(v[1], 12, d.ay, 3); os_fmtf(v[2], 12, d.az, 3);
    os_fmtf(v[3], 12, d.gx, 1); os_fmtf(v[4], 12, d.gy, 1); os_fmtf(v[5], 12, d.gz, 1);
    os_fmtf(v[6], 12, d.temp, 1);
    if (blen > (int)sizeof buf - 120 && !write_out()) { stop_rec("Disk full", "Диск заполнен"); return; }
    blen += snprintf(buf + blen, sizeof buf - (size_t)blen, "%lu,%s,%s,%s,%s,%s,%s,%s,%d\n", (unsigned long)(now - start_ms),
                     v[0], v[1], v[2], v[3], v[4], v[5], v[6], hal_battery_mv());
    samples++;
}

static void enter(void) { rec = false; next_valid = false; err_en = err_ru = NULL; }
static void leave(void) { stop_rec(NULL, NULL); }

static void frame(const input_t *in, float dt)
{
    (void)dt;
    uint32_t now = hal_ms();
    if (rec) {
        if (hal_usb_host_active()) stop_rec("A PC took the drive", "Диск занял ПК");
        else {
            os_keep_awake(true);
            while ((int32_t)(now - next_sample_ms) >= 0 && rec) {
                sample(next_sample_ms);
                next_sample_ms += rates[rate_idx].ms;
                if ((int32_t)(now - next_sample_ms) > 1000) next_sample_ms = now;     /* never burst after a stall */
            }
            if (rec && now - last_flush_ms >= 30000) { write_out(); fat_sync(&wf); bd_flush(); last_flush_ms = now; }
        }
    } else os_keep_awake(false);

    if (!rec && !uf_ensure(in, "Logger", "Журнал")) return;

    gfx_clear(C_BG);
    gfx_text_c(CX, 20, TT("Logger", "Журнал"), 2, C_WHITE);
    if (!rec) {
        if (!next_valid) find_next_name();
        bool hot = in->down && ui_in_rect(in->x, in->y, 40, 56, 160, 34);
        gfx_fill_rrect(40, 56, 160, 34, 8, hot ? C_DGRAY : C_PANEL);
        char r[24];
        snprintf(r, sizeof r, "%d %s", rates[rate_idx].hz, TT("Hz", "Гц"));
        gfx_text(52, 65, TT("Rate", "Частота"), 1, C_LGRAY, GFX_TRANSPARENT);
        gfx_text(188 - gfx_text_w(r, 1), 65, r, 1, C_CYAN, GFX_TRANSPARENT);
        if (ui_tap_rect(in, 40, 56, 160, 34)) rate_idx = (rate_idx + 1) % NRATES;
        gfx_text_c(CX, 104, TT("Saves IMU, temperature", "Пишет IMU, температуру"), 1, C_GRAY);
        gfx_text_c(CX, 120, TT("and battery to", "и батарею в"), 1, C_GRAY);
        char p[32];
        snprintf(p, sizeof p, "Logs/%s", next_valid ? next_name : "LOG0001.CSV");
        gfx_text_c(CX, 138, p, 1, C_LGRAY);
        if (err_en) gfx_text_c(CX, 160, TT(err_en, err_ru), 1, C_RED);
        bool pr = in->down && ui_in_circle(in->x, in->y, CX, 190, 26);
        ui_button_circle(CX, 190, 26, "REC", C_RED, pr);
        if (ui_tap_circle(in, CX, 190, 30)) start_rec();
    } else {
        uint32_t el = (now - start_ms) / 1000;
        char t[16];
        snprintf(t, sizeof t, "%lu:%02lu", (unsigned long)(el / 60), (unsigned long)(el % 60));
        if ((now / 500) % 2 == 0) gfx_fill_circle(CX - 50, 76, 6, C_RED);
        gfx_text_c(CX + 10, 62, t, 3, C_WHITE);
        char s[40];
        snprintf(s, sizeof s, "%lu %s", (unsigned long)samples, TT("samples", "записей"));
        gfx_text_c(CX, 106, s, 1, C_LGRAY);
        snprintf(s, sizeof s, "%lu KB   %d %s", (unsigned long)(wf.size / 1024), rates[rate_idx].hz, TT("Hz", "Гц"));
        gfx_text_c(CX, 124, s, 1, C_GRAY);
        snprintf(s, sizeof s, "Logs/%s", fname);
        gfx_text_c(CX, 142, s, 1, C_GRAY);
        bool pr = in->down && ui_in_circle(in->x, in->y, CX, 190, 26);
        ui_button_circle(CX, 190, 26, "STOP", RGB(90, 96, 112), pr);
        if (ui_tap_circle(in, CX, 190, 30)) stop_rec(NULL, NULL);
    }
}

static void icon(int cx, int cy)
{
    gfx_fill_rrect(cx - 18, cy - 22, 36, 44, 5, C_WHITE);
    int xs[5] = { cx - 11, cx - 6, cx - 1, cx + 4, cx + 9 }, hs[5] = { 8, 18, 11, 22, 14 };
    for (int i = 0; i < 5; i++) gfx_fill_rect(xs[i] - 1, cy + 14 - hs[i], 3, hs[i], RGB(40, 170, 120));
    gfx_fill_circle(cx + 10, cy - 14, 4, C_RED);
}

const app_t app_logger = { "Logger", "Журнал", RGB(40, 170, 120), 0, icon, enter, frame, leave };
