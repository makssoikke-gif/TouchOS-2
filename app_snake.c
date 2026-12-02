/* Snake on a round board. Swipe to steer (or tap left/right half to turn). */
#include <stdio.h>
#include <string.h>
#include "os.h"

#define GS 20
#define CELL 12
#define VALID_R2 (86 * 86)
#define MAXLEN 400

typedef enum { S_READY, S_PLAY, S_DEAD } sn_state_t;

static uint8_t seg_x[MAXLEN], seg_y[MAXLEN];
static int len, dir, next_dir, score, fx, fy;
static float acc;
static sn_state_t st;

static bool valid_cell(int cx, int cy)
{
    int dx = cx * CELL + CELL / 2 - CX, dy = cy * CELL + CELL / 2 - CY;
    return cx >= 0 && cy >= 0 && cx < GS && cy < GS && dx * dx + dy * dy <= VALID_R2;
}

static bool on_snake(int x, int y, int skip_tail)
{
    for (int i = 0; i < len - skip_tail; i++)
        if (seg_x[i] == x && seg_y[i] == y) return true;
    return false;
}

static void place_food(void)
{
    for (int tries = 0; tries < 500; tries++) {
        int x = (int)(os_rand() % GS), y = (int)(os_rand() % GS);
        if (valid_cell(x, y) && !on_snake(x, y, 0)) { fx = x; fy = y; return; }
    }
    fx = fy = -1;
}

static void new_game(void)
{
    len = 3; dir = next_dir = 1; score = 0; acc = 0;
    int sx = GS / 2 - 1, sy = GS / 2;
    for (int i = 0; i < len; i++) { seg_x[i] = (uint8_t)(sx - i); seg_y[i] = (uint8_t)sy; }
    place_food();
    st = S_READY;
}

static void sn_enter(void) { new_game(); }

static void game_over(void)
{
    st = S_DEAD;
    settings_t *c = os_cfg();
    if ((uint32_t)score > c->best[0]) { c->best[0] = (uint32_t)score; os_save(); }
}

static void step(void)
{
    static const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    dir = next_dir;
    int nx = seg_x[0] + ddx[dir], ny = seg_y[0] + ddy[dir];
    bool eat = (nx == fx && ny == fy);
    if (!valid_cell(nx, ny) || on_snake(nx, ny, eat ? 0 : 1)) { game_over(); return; }
    if (eat) { if (len < MAXLEN - 1) len++; score++; }
    memmove(&seg_x[1], &seg_x[0], (size_t)len - 1);
    memmove(&seg_y[1], &seg_y[0], (size_t)len - 1);
    seg_x[0] = (uint8_t)nx; seg_y[0] = (uint8_t)ny;
    if (eat) place_food();
}

static void sn_frame(const input_t *in, float dt)
{
    int turn = -1;
    if (in->swipe == SW_UP) turn = 0;
    else if (in->swipe == SW_RIGHT) turn = 1;
    else if (in->swipe == SW_DOWN) turn = 2;
    else if (in->swipe == SW_LEFT) turn = 3;
    else if (in->tap && st == S_PLAY) turn = in->x < CX ? (dir + 3) % 4 : (dir + 1) % 4;

    if (st == S_READY) {
        if (in->tap || turn >= 0) { st = S_PLAY; acc = 0; if (turn >= 0 && turn != 3) next_dir = turn; }
    } else if (st == S_DEAD) {
        if (in->tap) new_game();
    } else {
        if (turn >= 0 && turn != (dir + 2) % 4) next_dir = turn;
        acc += dt;
        float interval = 0.17f - (float)score * 0.004f;
        if (interval < 0.07f) interval = 0.07f;
        while (acc >= interval && st == S_PLAY) { acc -= interval; step(); }
    }

    gfx_clear(C_BG);
    gfx_fill_circle(CX, CY, 97, RGB(18, 26, 28));
    gfx_ring(CX, CY, 99, 95, C_DGRAY);

    if (fx >= 0) {
        int px = fx * CELL + CELL / 2, py = fy * CELL + CELL / 2;
        gfx_fill_circle(px, py, 4, C_RED);
        gfx_px(px - 1, py - 2, C_WHITE);
    }
    for (int i = len - 1; i >= 0; i--) {
        int x = seg_x[i] * CELL, y = seg_y[i] * CELL;
        uint16_t col = i == 0 ? RGB(130, 255, 130) : gfx_mix(C_GREEN, RGB(20, 90, 50), (uint8_t)(255 - i * 200 / (len + 1)));
        if (st == S_DEAD && i == 0) col = C_RED;
        gfx_fill_rrect(x + 1, y + 1, CELL - 2, CELL - 2, 3, col);
    }
    if (len > 0) {
        int hx = seg_x[0] * CELL + CELL / 2, hy = seg_y[0] * CELL + CELL / 2;
        gfx_px(hx - 2, hy - 1, C_BLACK); gfx_px(hx + 2, hy - 1, C_BLACK);
    }

    char b[32];
    snprintf(b, sizeof b, "%d", score);
    gfx_text_c(CX, 4, b, 1, C_WHITE);
    if (st != S_PLAY) {
        gfx_fill_rrect(CX - 78, CY - 30, 156, 72, 8, RGB(0, 0, 0));
        gfx_rect(CX - 78, CY - 30, 156, 72, C_GRAY);
        if (st == S_READY) {
            gfx_text_c(CX, CY - 22, TT("SNAKE", "ЗМЕЙКА"), 2, C_GREEN);
            gfx_text_c(CX, CY + 4, TT("swipe to start", "свайп = старт"), 1, C_LGRAY);
            snprintf(b, sizeof b, "%s %u", TT("Best", "Рекорд"), (unsigned)os_cfg()->best[0]);
            gfx_text_c(CX, CY + 20, b, 1, C_YELLOW);
        } else {
            gfx_text_c(CX, CY - 24, TT("GAME OVER", "КОНЕЦ"), 2, C_RED);
            snprintf(b, sizeof b, "%s %d  %s %u", TT("Score", "Счёт"), score, TT("Best", "Рек"), (unsigned)os_cfg()->best[0]);
            gfx_text_c(CX, CY + 4, b, 1, C_LGRAY);
            gfx_text_c(CX, CY + 20, TT("tap to retry", "нажми ещё раз"), 1, C_GRAY);
        }
    }
}

static void sn_icon(int cx, int cy)
{
    static const int8_t p[][2] = { { -18, 10 }, { -6, 10 }, { -6, -2 }, { 6, -2 }, { 6, -14 }, { 18, -14 } };
    for (int i = 0; i < 5; i++) gfx_thick_line(cx + p[i][0], cy + p[i][1], cx + p[i + 1][0], cy + p[i + 1][1], 8, C_WHITE);
    gfx_fill_circle(cx + 18, cy - 14, 6, C_YELLOW);
    gfx_fill_circle(cx - 18, cy + 18, 4, C_RED);
}

const app_t app_snake = { "Snake", "Змейка", RGB(40, 160, 70), 0, sn_icon, sn_enter, sn_frame, NULL };
