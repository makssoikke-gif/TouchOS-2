/* Logic tests: calculator and 2048 (included directly to reach static functions). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/app_tools.c"
#include "sim.h"
#include <math.h>

static void keys(const char *seq)
{
    for (const char *p = seq; *p; p++) {
        char k[2] = { *p, 0 };
        const char *kk = k;
        if (*p == '*') kk = "\xC3\x97";
        if (*p == '/') kk = "\xC3\xB7";
        if (*p == '-') kk = "\xE2\x88\x92";
        if (*p == 'N') kk = "\xC2\xB1";
        if (*p == 'B') kk = "\xE2\x8C\xAB";
        cal_press(kk);
    }
}

static void check(const char *seq, const char *expect)
{
    cal_reset();
    keys(seq);
    char out[32];
    if (cal_typing && !cal_err) snprintf(out, sizeof out, "%s", cal_buf[0] ? cal_buf : "0");
    else cal_fmt(out, sizeof out, cal_cur);
    if (strcmp(out, expect)) { printf("FAIL %-14s got %-10s expected %s\n", seq, out, expect); exit(1); }
    printf("ok   %-14s = %s\n", seq, out);
}

int main(void)
{
    check("78*6=", "468");
    check("12+7=", "19");
    check("1/0=", "Error");
    check("1/3=", "0.33333333");
    check("0.1+0.2=", "0.3");
    check("5-8=", "-3");
    check("2*3+4=", "10");
    check("9N*2=", "-18");
    check("12B3+1=", "14");
    check("5+*3=", "15");
    check("50%", "0.5");
    check("1+2=*3=", "9");
    check("007", "7");
    check(".5", "0.5");
    check("999999999999*999999999999=", "Overflow");

    /* IMU rotation: the board reported the tilt turned 90 deg counter-clockwise on screen (x right, y down),
     * i.e. a tilt to the right (1, 0) showed up as "up" (0, -1). The default correction must turn it back. */
    os_init();
    hal_imu_t d;
    os_cfg()->imu_rot = 1;
    sim_imu(0.0f, -1.0f, 0.0f);
    assert(os_imu(&d) && fabsf(d.ax - 1.0f) < 1e-6f && fabsf(d.ay) < 1e-6f);
    sim_imu(1.0f, 0.0f, 0.0f);                       /* raw "right" becomes "down" */
    assert(os_imu(&d) && fabsf(d.ax) < 1e-6f && fabsf(d.ay - 1.0f) < 1e-6f);
    os_cfg()->imu_rot = 0;
    sim_imu(0.3f, 0.4f, 0.9f);
    assert(os_imu(&d) && fabsf(d.ax - 0.3f) < 1e-6f && fabsf(d.ay - 0.4f) < 1e-6f && fabsf(d.az - 0.9f) < 1e-6f);
    os_cfg()->imu_rot = 2;
    assert(os_imu(&d) && fabsf(d.ax + 0.3f) < 1e-6f && fabsf(d.ay + 0.4f) < 1e-6f);
    os_cfg()->imu_rot = 3;
    assert(os_imu(&d) && fabsf(d.ax - 0.4f) < 1e-6f && fabsf(d.ay + 0.3f) < 1e-6f);
    printf("ok   imu rotation steps\n");
    return 0;
}
