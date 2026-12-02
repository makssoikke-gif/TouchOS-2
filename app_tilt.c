/* Tilt: roll the ball with the board (IMU). Collect gold, avoid holes. 30 seconds.
 * Without an IMU the ball follows your finger. */
#include <math.h>
#include <stdio.h>
#include "os.h"

#define ARENA_R 108
#define BALL_R 8
#define TGT_R 8
#define HOLE_R 12
#define NHOLES 3
#define GAME_SECONDS 30.0f

typedef enum { T_READY, T_PLAY, T_DONE } tl_state_t;

static float bx, by, vx, vy;       /* relative to centre */
static float tx, ty;
static float hx[NHOLES], hy[NHOLES];
static float time_left;
static int score;
static tl_state_t st;

static void rand_pos(float *x, float *y, float rmax)
{
    for (int i = 0; i < 100; i++) {
        float a = (float)((int)(os_rand() % 161) - 80), b = (float)((int)(os_rand() % 161) - 80);
        if (a * a + b * b <= rmax * rmax) { *x = a; *y = b; return; }
    }
    *x = *y = 0;
}

static float dist2(float x0, float y0, float x1, float y1) { return (x0 - x1) * (x0 - x1) + (y0 - y1) * (y0 - y1); }

static void place_target(void)
{
    for (int i = 0; i < 50; i++) {
        rand_pos(&tx, &ty, 84);
        bool ok = dist2(tx, ty, bx, by) > 50.0f * 50.0f;
        for (int h = 0; h < NHOLES; h++) if (dist2(tx, ty, hx[h], hy[h]) < 30.0f * 30.0f) ok = false;
        if (ok) return;
    }
}

static void place_holes(void)
{
    for (int h = 0; h < NHOLES; h++) {
        for (int i = 0; i < 50; i++) {
            rand_pos(&hx[h], &hy[h], 84);
            if (dist2(hx[h], hy[h], bx, by) > 45.0f * 45.0f) break;
        }
    }
}

static void new_game(void)
{
    bx = by = vx = vy = 0;
    score = 0; time_left = GAME_SECONDS; st = T_READY;
    place_holes();
    place_target();
}

static void enter(void) { new_game(); }

static void finish(void)
{
    st = T_DONE;
    settings_t *c = os_cfg();
    if ((uint32_t)score > c->best[3]) { c->best[3] = (uint32_t)score; os_save(); }
}

static void frame(const input_t *in, float dt)
{
    hal_imu_t d;
    bool imu = os_imu(&d);

    if (st == T_READY) {
        if (in->tap) st = T_PLAY;
    } else if (st == T_DONE) {
        if (in->tap) new_game();
    } else {
        float ax = 0, ay = 0;
        if (imu) { ax = -d.ax * 900.0f; ay = -d.ay * 900.0f; }    /* ball rolls to the low side */
        else if (in->down) { ax = ((float)in->x - CX - bx) * 6.0f; ay = ((float)in->y - CY - by) * 6.0f; }
        vx += ax * dt; vy += ay * dt;
        float fr = 1.0f - 0.9f * dt; if (fr < 0) fr = 0;
        vx *= fr; vy *= fr;
        bx += vx * dt; by += vy * dt;
        float dd = sqrtf(bx * bx + by * by);
        float lim = ARENA_R - BALL_R;
        if (dd > lim) {
            float nx = bx / dd, ny = by / dd;
            bx = nx * lim; by = ny * lim;
            float vn = vx * nx + vy * ny;
            if (vn > 0) { vx -= 1.5f * vn * nx; vy -= 1.5f * vn * ny; }
        }
        time_left -= dt;
        if (dist2(bx, by, tx, ty) < (float)((BALL_R + TGT_R - 2) * (BALL_R + TGT_R - 2))) {
            score++;
            time_left += 1.0f;
            if (score % 5 == 0) place_holes();
            place_target();
        }
        for (int h = 0; h < NHOLES; h++)
            if (dist2(bx, by, hx[h], hy[h]) < (float)((HOLE_R - 3) * (HOLE_R - 3))) {
                time_left -= 3.0f;
                bx = by = vx = vy = 0;
                place_holes();
                break;
            }
        if (time_left <= 0) { time_left = 0; finish(); }
    }

    gfx_clear(C_BG);
    gfx_fill_circle(CX, CY, ARENA_R, RGB(26, 30, 44));
    gfx_ring(CX, CY, ARENA_R + 4, ARENA_R, C_GRAY);
    for (int h = 0; h < NHOLES; h++) {
        gfx_fill_circle(CX + (int)hx[h], CY + (int)hy[h], HOLE_R, C_BLACK);
        gfx_ring(CX + (int)hx[h], CY + (int)hy[h], HOLE_R, HOLE_R - 2, C_DGRAY);
    }
    gfx_fill_circle(CX + (int)tx, CY + (int)ty, TGT_R, C_YELLOW);
    gfx_fill_circle(CX + (int)tx - 2, CY + (int)ty - 2, 2, C_WHITE);
    int ix = CX + (int)bx, iy = CY + (int)by;
    gfx_fill_circle(ix + 2, iy + 3, BALL_R, RGB(10, 12, 18));
    gfx_fill_circle(ix, iy, BALL_R, C_LGRAY);
    gfx_fill_circle(ix - 3, iy - 3, 3, C_WHITE);

    char b[40];
    snprintf(b, sizeof b, "%d   %ds", score, (int)ceilf(time_left));
    gfx_text_c(CX, 20, b, 1, C_GRAY);

    if (st != T_PLAY) {
        gfx_fill_rrect(CX - 64, CY - 34, 128, 68, 8, C_BLACK);
        gfx_rect(CX - 64, CY - 34, 128, 68, C_GRAY);
        if (st == T_READY) {
            gfx_text_c(CX, CY - 28, TT("TILT", "ШАРИК"), 2, C_YELLOW);
            gfx_text_c(CX, CY - 2, imu ? TT("tilt the board", "наклоняй плату") : TT("drag your finger", "води пальцем"), 1, C_LGRAY);
            gfx_text_c(CX, CY + 14, TT("tap to start", "нажми — старт"), 1, C_GRAY);
        } else {
            gfx_text_c(CX, CY - 28, TT("TIME UP", "ВРЕМЯ"), 2, C_RED);
            snprintf(b, sizeof b, "%s %d", TT("Score", "Счёт"), score);
            gfx_text_c(CX, CY - 2, b, 1, C_WHITE);
            snprintf(b, sizeof b, "%s %u", TT("Best", "Рекорд"), (unsigned)os_cfg()->best[3]);
            gfx_text_c(CX, CY + 14, b, 1, C_YELLOW);
        }
    }
}

static void icon(int cx, int cy)
{
    gfx_fill_circle(cx + 10, cy - 8, 8, C_BLACK);
    gfx_fill_circle(cx - 12, cy + 10, 6, C_YELLOW);
    gfx_fill_circle(cx, cy, 9, C_WHITE);
    gfx_fill_circle(cx - 3, cy - 3, 3, C_LGRAY);
}

const app_t app_tilt = { "Tilt", "Шарик", RGB(100, 110, 230), 0, icon, enter, frame, NULL };
