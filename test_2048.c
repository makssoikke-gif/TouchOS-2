#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "../src/app_2048.c"

static void set_row(int r, int a, int b, int c, int d) { g[r][0] = (uint8_t)a; g[r][1] = (uint8_t)b; g[r][2] = (uint8_t)c; g[r][3] = (uint8_t)d; }
static void expect_row(int r, int a, int b, int c, int d)
{
    if (g[r][0] != a || g[r][1] != b || g[r][2] != c || g[r][3] != d) {
        printf("FAIL row %d: %d %d %d %d (expected %d %d %d %d)\n", r, g[r][0], g[r][1], g[r][2], g[r][3], a, b, c, d); exit(1);
    }
}

int main(void)
{
    memset(g, 0, sizeof g); score = 0;
    set_row(0, 1, 1, 1, 1); set_row(1, 1, 1, 2, 0); set_row(2, 0, 1, 0, 1); set_row(3, 2, 0, 0, 2);
    assert(slide(0));
    expect_row(0, 2, 2, 0, 0); expect_row(1, 2, 2, 0, 0); expect_row(2, 2, 0, 0, 0); expect_row(3, 3, 0, 0, 0);
    printf("ok left, score=%u\n", (unsigned)score);

    memset(g, 0, sizeof g);
    set_row(0, 1, 1, 0, 0); set_row(1, 0, 1, 0, 1); set_row(2, 2, 0, 2, 2); set_row(3, 0, 0, 0, 0);
    assert(slide(1));
    expect_row(0, 0, 0, 0, 2); expect_row(1, 0, 0, 0, 2); expect_row(2, 0, 0, 2, 3); expect_row(3, 0, 0, 0, 0);
    printf("ok right\n");

    memset(g, 0, sizeof g);
    g[0][0] = 1; g[1][0] = 1; g[2][0] = 2; g[3][0] = 2;
    assert(slide(2));
    assert(g[0][0] == 2 && g[1][0] == 3 && g[2][0] == 0 && g[3][0] == 0);
    printf("ok up\n");
    assert(slide(3));
    assert(g[3][0] == 3 && g[2][0] == 2 && g[1][0] == 0 && g[0][0] == 0);
    printf("ok down\n");
    assert(!slide(3));                          /* nothing to move -> returns false */

    memset(g, 0, sizeof g);
    for (int i = 0; i < 16; i++) g[i / 4][i % 4] = (uint8_t)(1 + ((i / 4) + (i % 4)) % 2 + 2 * ((i / 4) % 2));
    printf("can_move on checkerboard-ish full board: %d\n", can_move());
    printf("2048 logic ok\n");
    return 0;
}
