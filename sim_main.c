/* Scenario runner: drives the real OS + apps with scripted input and writes screenshots to out/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/os.h"
#include "../src/fat.h"
#include "sim.h"

static const char *outdir = "out";

static void frames(int n) { while (n-- > 0) os_frame(); }
static void tap(int x, int y) { sim_touch(1, x, y); frames(2); sim_touch(0, x, y); frames(3); }
static void swipe(int x0, int y0, int x1, int y1)
{
    for (int i = 0; i <= 7; i++) { sim_touch(1, x0 + (x1 - x0) * i / 7, y0 + (y1 - y0) * i / 7); os_frame(); }
    sim_touch(0, x1, y1); frames(4);
}
static void hold(int x, int y, int n) { sim_touch(1, x, y); frames(n); sim_touch(0, x, y); frames(3); }
static void drag(int x0, int y0, int x1, int y1, int steps)
{
    for (int i = 0; i <= steps; i++) { sim_touch(1, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps); os_frame(); }
    sim_touch(0, x1, y1); frames(3);
}
static void shot(const char *name)
{
    char p[256];
    snprintf(p, sizeof p, "%s/%s.ppm", outdir, name);
    sim_save_ppm(p);
}
static void home(void) { hold(120, 120, 34); frames(10); }

static int cur_idx;
static void open_app_i(int i)
{
    while (cur_idx < i) { swipe(180, 120, 60, 120); cur_idx++; }
    while (cur_idx > i) { swipe(60, 120, 180, 120); cur_idx--; }
    frames(12);
    tap(120, 120);
    frames(3);
}

#define open_app(name) open_app_i(os_app_index(name))
static void calc_key(int r, int c) { tap(48 + c * 36 + 18, 60 + r * 30 + 15); }

static void fuzz(unsigned seed, int nframes)
{
    srand(seed);
    int mode = 0, left = 0, x = 120, y = 120, dx = 0, dy = 0;
    for (int f = 0; f < nframes; f++) {
        if (left <= 0) {
            mode = rand() % 6;
            left = 2 + rand() % 40;
            x = rand() % 240; y = rand() % 240; dx = rand() % 21 - 10; dy = rand() % 21 - 10;
            if (rand() % 50 == 0) left = 60;
        }
        left--;
        if (mode == 0) sim_touch(0, x, y);
        else if (mode == 5) { x += dx; y += dy; if (x < 0 || x > 239) dx = -dx; if (y < 0 || y > 239) dy = -dy; sim_touch(1, x < 0 ? 0 : x > 239 ? 239 : x, y < 0 ? 0 : y > 239 ? 239 : y); }
        else if (mode == 1) sim_touch(left > 1, x, y);
        else sim_touch(1, x, y);
        sim_imu((float)(rand() % 200 - 100) / 60.0f, (float)(rand() % 200 - 100) / 60.0f, (float)(rand() % 200 - 100) / 60.0f);
        if (rand() % 700 == 0) sim_imu_ok(false); else if (rand() % 50 == 0) sim_imu_ok(true);
        if (rand() % 5000 == 0) sim_clock_advance(3000);
        os_frame();
    }
}

static void check(bool ok, const char *what) { if (!ok) { printf("SCENARIO CHECK FAILED: %s\n", what); exit(1); } }

int main(int argc, char **argv)
{
    const char *fs_image = NULL;
    if (argc > 2 && strcmp(argv[1], "fuzz") == 0) {
        if (argc > 3) fs_image = argv[3];
        os_init();
        if (fs_image) check(sim_flash_load(fs_image), "load fs image");
        for (unsigned s = 1; s <= (unsigned)atoi(argv[2]); s++) fuzz(s, 30000);
        printf("fuzz ok\n");
        return 0;
    }
    if (argc > 1) outdir = argv[1];
    if (argc > 2) fs_image = argv[2];
    os_init();
    if (fs_image) check(sim_flash_load(fs_image), "load fs image");
    os_cfg()->lang = 0;          /* English screenshots first */
    frames(20);
    shot("00_launcher");
    check(sim_mirror_state(), "display mirror defaults to ON");

    /* Docs */
    open_app("Docs"); frames(4); shot("01_docs_list");
    tap(120, 70); frames(4); shot("01_docs_readme");
    swipe(60, 120, 180, 120); frames(4);
    tap(120, 160); frames(4); shot("01_docs_read");
    drag(120, 190, 120, 40, 8); frames(30); shot("01_docs_scrolled");
    for (int i = 0; i < 3; i++) { drag(120, 190, 120, 50, 6); frames(40); }
    shot("01_docs_deep");
    for (int i = 0; i < 40; i++) { drag(120, 190, 120, 50, 6); frames(40); }
    shot("01_docs_end");
    drag(120, 50, 120, 200, 6); frames(40); shot("01_docs_up");
    swipe(60, 120, 180, 120); frames(4); shot("01_docs_back");
    home();

    /* Photos */
    open_app("Photos"); frames(4); shot("02_photos_list");
    tap(120, 70); frames(6); shot("02_photo_1_broken");
    swipe(180, 120, 60, 120); frames(6); shot("02_photo_2_landscape");
    swipe(180, 120, 60, 120); frames(6); shot("02_photo_3_portrait");
    swipe(180, 120, 60, 120); frames(6); shot("02_photo_4_progressive");
    swipe(180, 120, 60, 120); frames(6); shot("02_photo_5_small");
    tap(120, 120); frames(3); shot("02_photos_back");
    home();

    /* Logger: record 20 s at 2 Hz and verify the CSV on the drive */
    open_app("Logger"); frames(3); shot("03_logger_idle");
    tap(120, 190); frames(2);
    for (int i = 0; i < 600; i++) { sim_imu(0.1f * (float)(i % 7), -0.05f * (float)(i % 5), 0.98f); os_frame(); }
    shot("03_logger_rec");
    tap(120, 190); frames(3); shot("03_logger_stopped");
    {
        static fat_entry_t e[FAT_LIST_MAX];
        const char *ex[] = { "csv", NULL };
        check(fat_session() == FAT_OK, "mount after logging");
        int n = fat_list("Logs", e, FAT_LIST_MAX, ex);
        check(n >= 1, "log file exists");
        fat_file_t f; fat_open(&e[n - 1], &f);
        char b[200]; int r = fat_read(&f, b, sizeof b - 1); b[r > 0 ? r : 0] = 0;
        check(strncmp(b, "ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,temp_c,batt_mv\n", 20) == 0, "log header");
        check(e[n - 1].size > 800, "log has data");
        printf("log %s: %u bytes, first rows:\n%.150s\n", e[n - 1].name, e[n - 1].size, b + 56);
    }
    home();

    /* a PC takes the drive: apps must say so, and Take over must work */
    sim_usb_host(true); frames(3);
    open_app("Docs"); frames(4); shot("04_usb_busy_docs");
    tap(120, 181); frames(4); check(!hal_usb_host_active(), "Take over releases the drive");
    shot("04_usb_taken_over");
    home();

    /* Stopwatch */
    open_app("Stopwatch"); tap(158, 194); frames(45); tap(82, 194); frames(30); tap(82, 194); frames(40); shot("05_stopwatch_run");
    tap(158, 194); frames(3); shot("05_stopwatch_stop");
    home();

    /* Timer */
    open_app("Timer"); frames(3); shot("06_timer_set");
    for (int i = 0; i < 5; i++) tap(60, 150);
    tap(180, 150); tap(180, 150);
    tap(120, 200); frames(100); shot("06_timer_run");
    tap(156, 188); frames(5); shot("06_timer_pause");
    tap(156, 188); frames(700); shot("06_timer_done");
    tap(120, 120); frames(3);
    home();

    /* Level */
    open_app("Level"); sim_imu(0.12f, -0.08f, 0.99f); frames(30); shot("07_level_tilted");
    tap(120, 120); frames(10); sim_imu(0.0f, 0.0f, 1.0f); frames(30); shot("07_level_flat");
    home();

    /* Calculator */
    open_app("Calculator"); frames(3);
    calc_key(1, 0); calc_key(1, 1); calc_key(1, 3); calc_key(2, 2); calc_key(4, 3); frames(2); shot("08_calc_78x6");
    calc_key(0, 0); calc_key(1, 0); calc_key(0, 3); calc_key(4, 0); calc_key(4, 3); frames(2); shot("08_calc_div0");
    home();

    /* Sensors */
    open_app("Sensors"); sim_imu(0.3f, -0.2f, 0.9f); frames(10); shot("09_sensors_imu");
    swipe(180, 120, 60, 120); sim_touch(1, 150, 90); frames(3); shot("09_sensors_touch"); sim_touch(0, 0, 0); frames(2);
    swipe(180, 120, 60, 120); frames(3); shot("09_sensors_system");
    home();

    /* Flashlight */
    open_app("Flashlight"); frames(5); shot("10_flashlight_hint"); frames(90); swipe(180, 120, 60, 120); swipe(120, 180, 120, 60); frames(3); shot("10_flashlight_warm");
    home();

    /* Paint */
    open_app("Paint"); frames(3);
    drag(60, 90, 180, 150, 12);
    tap(76, 209); drag(70, 160, 170, 80, 12);
    tap(156, 34); tap(164, 209);
    drag(60, 130, 190, 130, 12);
    tap(120, 34);
    frames(5); shot("11_paint_exit_to_home");
    open_app("Paint"); frames(2); drag(50, 100, 190, 100, 10); tap(76, 209); drag(50, 130, 190, 130, 10); tap(104, 213); drag(50, 160, 190, 160, 10); shot("11_paint");
    tap(84, 34); frames(2); shot("11_paint_cleared");
    tap(120, 34); frames(5);

    /* Snake */
    open_app("Snake"); frames(3); shot("12_snake_ready");
    tap(120, 120); frames(2);
    for (int i = 0; i < 40; i++) {
        switch (i % 4) { case 0: swipe(120, 150, 120, 90); break; case 1: swipe(90, 120, 150, 120); break; case 2: swipe(120, 90, 120, 150); break; default: swipe(150, 120, 90, 120); break; }
        frames(6);
    }
    shot("12_snake_play");
    frames(400); shot("12_snake_over");
    tap(120, 120); frames(2);
    home();

    /* 2048 */
    open_app("2048"); frames(3);
    for (int i = 0; i < 160; i++) {
        switch ((int)(os_rand() % 4)) { case 0: swipe(150, 120, 80, 120); break; case 1: swipe(80, 120, 150, 120); break; case 2: swipe(120, 150, 120, 80); break; default: swipe(120, 80, 120, 150); break; }
        if (i == 60) shot("13_2048_mid");
    }
    shot("13_2048_late");
    home();

    /* Flap */
    open_app("Flap"); frames(3); shot("14_flap_ready");
    tap(120, 120);
    for (int i = 0; i < 60; i++) { frames(10); tap(120, 120); }
    shot("14_flap_play");
    frames(200); shot("14_flap_dead");
    home();

    /* Tilt */
    open_app("Tilt"); frames(3); shot("15_tilt_ready");
    tap(120, 120);
    for (int i = 0; i < 90; i++) { sim_imu(0.35f * ((i / 15) % 2 ? 1 : -1), 0.25f * ((i / 20) % 2 ? -1 : 1), 0.9f); frames(4); }
    shot("15_tilt_play");
    sim_imu(0, 0, 1); frames(600); shot("15_tilt_done");
    home();

    /* Settings */
    open_app("Settings"); frames(3); shot("16_settings_top");
    tap(120, 178); frames(2); check(!sim_mirror_state(), "Flip display toggles the mirror off"); shot("16_settings_flip_off");
    tap(120, 178); frames(2); check(sim_mirror_state(), "Flip display toggles the mirror on");
    int rot0 = os_cfg()->imu_rot;
    drag(120, 180, 120, 60, 10); frames(30); shot("16_settings_bottom");
    tap(120, 108); frames(2); check(os_cfg()->imu_rot == ((rot0 + 1) & 3), "Tilt rotation steps by 90 degrees"); shot("16_settings_tilt");
    tap(120, 144); frames(2); shot("16_settings_format_confirm");
    tap(120, 144); frames(2); shot("16_settings_formatted");
    {
        static fat_entry_t e[FAT_LIST_MAX];
        check(fat_session() == FAT_OK, "mount after format");
        check(fat_list("Docs", e, FAT_LIST_MAX, NULL) == 1, "format leaves README only");
        check(fat_list("Logs", e, FAT_LIST_MAX, NULL) == 0, "format empties Logs");
    }
    home();

    /* Russian UI */
    os_cfg()->lang = 1;
    frames(5); shot("20_ru_launcher");
    const char *ru[] = { "Docs", "Photos", "Logger", "Stopwatch", "Timer", "Calculator", "Snake", "Settings" };
    for (unsigned k = 0; k < sizeof ru / sizeof ru[0]; k++) { open_app(ru[k]); frames(5); char nm[32]; snprintf(nm, sizeof nm, "20_ru_%u", k); shot(nm); home(); }
    sim_usb_host(true); frames(2); open_app("Logger"); frames(3); shot("20_ru_usb_busy"); home();
    printf("scenario done: %lu frames presented\n", sim_presents);
    return 0;
}
