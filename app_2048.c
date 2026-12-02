/* 2048: swipe to slide tiles. */
#include <stdio.h>
#include <string.h>
#include "os.h"

#define TS 36
#define GAP 4
#define BX 42
#define BY 44

static uint8_t g[4][4];     /* exponents: 0 empty, 1 = 2, 2 = 4 ... */
static uint32_t score;
static bool over, won_shown;

static void spawn(void)
{
    int free_n = 0;
    for (int i = 0; i < 16; i++) if (!g[i / 4][i % 4]) free_n++;
    if (!free_n) return;
    int k = (int)(os_rand() % (uint32_t)free_n);
    for (int i = 0; i < 16; i++) {
        if (g[i / 4][i % 4]) continue;
        if (k-- == 0) { g[i / 4][i % 4] = (os_rand() % 10) ? 1 : 2; return; }
    }
}

static void new_game(void)
{
    memset(g, 0, sizeof g);
    score = 0; over = false; won_shown = false;
    spawn(); spawn();
}

static uint8_t *cell(int dir, int i, int j)
{
    switch (dir) {
    case 0:  return &g[i][j];          /* left  */
    case 1:  return &g[i][3 - j];      /* right */
    case 2:  return &g[j][i];          /* up    */
    default: return &g[3 - j][i];      /* down  */
    }
}

static bool slide(int dir)
{
    bool moved = false;
    for (int i = 0; i < 4; i++) {
        uint8_t out[4] = { 0, 0, 0, 0 };
        int n = 0;
        bool merged_last = false;
        for (int j = 0; j < 4; j++) {
            uint8_t v = *cell(dir, i, j);
            if (!v) continue;
            if (n > 0 && out[n - 1] == v && !merged_last) {
                out[n - 1]++;
                score += 1u << out[n - 1];
                merged_last = true;
            } else { out[n++] = v; merged_last = false; }
        }
        for (int j = 0; j < 4; j++) {
            uint8_t *c = cell(dir, i, j);
            if (*c != out[j]) { *c = out[j]; moved = true; }
        }
    }
    return moved;
}

static bool can_move(void)
{
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            if (!g[i][j]) return true;
            if (i < 3 && g[i][j] == g[i + 1][j]) return true;
            if (j < 3 && g[i][j] == g[i][j + 1]) return true;
        }
    return false;
}

static void save_best(void)
{
    settings_t *c = os_cfg();
    if (score > c->best[1]) { c->best[1] = score; os_save(); }
}

static void enter(void) { new_game(); }
static void leave(void) { save_best(); }

static uint16_t tile_color(int e)
{
    static const uint16_t t[] = {
        RGB(48, 52, 66), RGB(238, 228, 218), RGB(237, 224, 200), RGB(242, 177, 121), RGB(245, 149, 99),
        RGB(246, 124, 95), RGB(246, 94, 59), RGB(237, 207, 114), RGB(237, 204, 97), RGB(237, 200, 80),
        RGB(237, 197, 63), RGB(237, 194, 46),
    };
    return e < 12 ? t[e] : RGB(80, 200, 120);
}

static void frame(const input_t *in, float dt)
{
    (void)dt;
    if (!over) {
        int dir = -1;
        if (in->swipe == SW_LEFT) dir = 0;
        else if (in->swipe == SW_RIGHT) dir = 1;
        else if (in->swipe == SW_UP) dir = 2;
        else if (in->swipe == SW_DOWN) dir = 3;
        if (dir >= 0 && slide(dir)) {
            spawn();
            if (!can_move()) { over = true; save_best(); }
        }
    } else if (in->tap) new_game();

    gfx_clear(C_BG);
    char b[32];
    snprintf(b, sizeof b, "%s %u", TT("Score", "Счёт"), (unsigned)score);
    gfx_text_c(CX, 14, b, 1, C_WHITE);

    gfx_fill_rrect(BX - 5, BY - 5, 4 * TS + 3 * GAP + 10, 4 * TS + 3 * GAP + 10, 8, RGB(30, 34, 46));
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            int x = BX + j * (TS + GAP), y = BY + i * (TS + GAP);
            int e = g[i][j];
            gfx_fill_rrect(x, y, TS, TS, 5, tile_color(e));
            if (e) {
                snprintf(b, sizeof b, "%u", 1u << e);
                int sc = 1;
                gfx_text(x + (TS - gfx_text_w(b, sc)) / 2, y + (TS - 16) / 2, b, sc, e <= 2 ? RGB(90, 80, 70) : C_WHITE, GFX_TRANSPARENT);
            }
        }
    snprintf(b, sizeof b, "%s %u", TT("Best", "Рекорд"), (unsigned)os_cfg()->best[1]);
    gfx_text_c(CX, 212, b, 1, C_YELLOW);

    if (over) {
        for (int y = BY; y < BY + 4 * TS + 3 * GAP; y++)
            for (int x = BX; x < BX + 4 * TS + 3 * GAP; x++)
                hal_fb[y * SCR_W + x] = gfx_mix(C_BLACK, hal_fb[y * SCR_W + x], 170);
        gfx_text_c(CX, CY - 22, TT("GAME OVER", "КОНЕЦ"), 2, C_WHITE);
        gfx_text_c(CX, CY + 8, TT("tap to retry", "нажми ещё раз"), 1, C_LGRAY);
    }
}

static void icon(int cx, int cy)
{
    gfx_fill_rrect(cx - 22, cy - 22, 44, 44, 6, C_WHITE);
    gfx_text_c(cx, cy - 8, "2048", 1, RGB(200, 130, 30));
}

const app_t app_2048 = { "2048", "2048", RGB(215, 140, 60), 0, icon, enter, frame, leave };
