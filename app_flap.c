/* Flappy-style game: tap to flap. */
#include <stdio.h>
#include "os.h"

#define NP 3
#define PIPE_W 30
#define PIPE_GAP 78
#define PIPE_SPACING 130
#define BIRD_X 72
#define BIRD_R 7
#define GROUND_Y 214

typedef enum { F_READY, F_PLAY, F_DEAD } fl_state_t;

static float by, vy, speed_px;
static float px[NP];
static int   pgap[NP];
static bool  pscored[NP];
static int   score;
static fl_state_t st;
static uint32_t dead_ms;
static float t_anim;

static void reset(void)
{
    by = 110; vy = 0; score = 0; speed_px = 82.0f;
    for (int i = 0; i < NP; i++) {
        px[i] = 300.0f + (float)i * PIPE_SPACING;
        pgap[i] = 80 + (int)(os_rand() % 80);
        pscored[i] = false;
    }
    st = F_READY;
}

static void enter(void) { reset(); }

static bool hit_rect(float cx, float cy, float r, float rx, float ry, float rw, float rh)
{
    float nx = cx < rx ? rx : (cx > rx + rw ? rx + rw : cx);
    float ny = cy < ry ? ry : (cy > ry + rh ? ry + rh : cy);
    float dx = cx - nx, dy = cy - ny;
    return dx * dx + dy * dy < r * r;
}

static void die(void)
{
    st = F_DEAD;
    dead_ms = hal_ms();
    settings_t *c = os_cfg();
    if ((uint32_t)score > c->best[2]) { c->best[2] = (uint32_t)score; os_save(); }
}

static void frame(const input_t *in, float dt)
{
    t_anim += dt;
    bool flap = in->pressed;

    if (st == F_READY) {
        by = 110 + 6.0f * (float)((int)(t_anim * 6) % 2 ? 1 : -1) * 0.5f;
        if (flap) { st = F_PLAY; vy = -230; }
    } else if (st == F_PLAY) {
        if (flap) vy = -230;
        vy += 720.0f * dt;
        if (vy > 320) vy = 320;
        by += vy * dt;
        if (by < BIRD_R) { by = BIRD_R; vy = 0; }
        if (by > GROUND_Y - BIRD_R) { by = GROUND_Y - BIRD_R; die(); }
        for (int i = 0; i < NP; i++) {
            px[i] -= speed_px * dt;
            if (px[i] < -PIPE_W) {
                px[i] += NP * PIPE_SPACING;
                pgap[i] = 76 + (int)(os_rand() % 88);
                pscored[i] = false;
            }
            if (!pscored[i] && px[i] + PIPE_W < BIRD_X - BIRD_R) { pscored[i] = true; score++; if (speed_px < 120) speed_px += 2.0f; }
            if (hit_rect(BIRD_X, by, BIRD_R - 1, px[i], 0, PIPE_W, (float)(pgap[i] - PIPE_GAP / 2)) ||
                hit_rect(BIRD_X, by, BIRD_R - 1, px[i], (float)(pgap[i] + PIPE_GAP / 2), PIPE_W, 240))
                if (st == F_PLAY) die();
        }
    } else {
        if (by < GROUND_Y - BIRD_R) { vy += 720.0f * dt; by += vy * dt; if (by > GROUND_Y - BIRD_R) by = GROUND_Y - BIRD_R; }
        if (in->pressed && hal_ms() - dead_ms > 450) reset();
    }

    gfx_clear(RGB(80, 180, 235));
    gfx_fill_circle(60, 60, 14, RGB(235, 245, 255)); gfx_fill_circle(78, 64, 12, RGB(235, 245, 255));
    gfx_fill_circle(180, 90, 12, RGB(235, 245, 255)); gfx_fill_circle(196, 94, 9, RGB(235, 245, 255));

    for (int i = 0; i < NP; i++) {
        int x = (int)px[i];
        int top = pgap[i] - PIPE_GAP / 2, bot = pgap[i] + PIPE_GAP / 2;
        uint16_t body = RGB(90, 195, 70), edge = RGB(40, 120, 40);
        gfx_fill_rect(x, 0, PIPE_W, top, body);
        gfx_fill_rect(x - 2, top - 10, PIPE_W + 4, 10, body);
        gfx_rect(x, 0, PIPE_W, top, edge); gfx_rect(x - 2, top - 10, PIPE_W + 4, 10, edge);
        gfx_fill_rect(x, bot, PIPE_W, 240 - bot, body);
        gfx_fill_rect(x - 2, bot, PIPE_W + 4, 10, body);
        gfx_rect(x, bot, PIPE_W, 240 - bot, edge); gfx_rect(x - 2, bot, PIPE_W + 4, 10, edge);
    }
    gfx_fill_rect(0, GROUND_Y, 240, 240 - GROUND_Y, RGB(215, 190, 120));
    gfx_hline(0, GROUND_Y, 240, RGB(90, 160, 60));
    gfx_fill_rect(0, GROUND_Y + 1, 240, 4, RGB(100, 180, 70));

    int bx = BIRD_X, byi = (int)by;
    gfx_fill_circle(bx, byi, BIRD_R, C_YELLOW);
    gfx_fill_circle(bx + 3, byi - 2, 3, C_WHITE);
    gfx_px(bx + 4, byi - 2, C_BLACK);
    gfx_fill_tri(bx + 6, byi, bx + 12, byi + 2, bx + 6, byi + 3, C_ORANGE);
    gfx_fill_circle(bx - 4, byi + 2, 3, RGB(240, 180, 40));

    char b[24];
    snprintf(b, sizeof b, "%d", score);
    gfx_text_c(CX, 24, b, 3, C_WHITE);
    if (st == F_READY) {
        gfx_text_c(CX, 150, TT("tap to flap", "нажми — взлёт"), 1, C_WHITE);
        snprintf(b, sizeof b, "%s %u", TT("Best", "Рекорд"), (unsigned)os_cfg()->best[2]);
        gfx_text_c(CX, 170, b, 1, C_YELLOW);
    } else if (st == F_DEAD) {
        gfx_fill_rrect(CX - 78, 104, 156, 62, 8, C_BLACK);
        gfx_text_c(CX, 110, TT("GAME OVER", "КОНЕЦ"), 2, C_RED);
        snprintf(b, sizeof b, "%s %u", TT("Best", "Рекорд"), (unsigned)os_cfg()->best[2]);
        gfx_text_c(CX, 146, b, 1, C_YELLOW);
    }
}

static void icon(int cx, int cy)
{
    gfx_fill_rect(cx + 8, cy - 24, 12, 18, RGB(90, 195, 70));
    gfx_fill_rect(cx + 8, cy + 8, 12, 16, RGB(90, 195, 70));
    gfx_fill_circle(cx - 8, cy, 10, C_YELLOW);
    gfx_fill_circle(cx - 4, cy - 3, 3, C_WHITE);
    gfx_fill_tri(cx + 1, cy, cx + 8, cy + 2, cx + 1, cy + 4, C_ORANGE);
}

const app_t app_flap = { "Flap", "Птичка", RGB(60, 150, 220), 0, icon, enter, frame, NULL };
