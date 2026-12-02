/* usage: img_test <file> <out.ppm>   -> decodes jpg/png with the firmware decoders into the frame buffer */
#include <stdio.h>
#include <string.h>
#include "../src/image.h"
#include "../src/hal.h"
#include "sim.h"

static int rd(void *ctx, uint8_t *buf, int n) { return (int)fread(buf, 1, (size_t)n, (FILE *)ctx); }

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    hal_init();
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("nofile\n"); return 2; }
    img_src_t s = { rd, f };
    img_status_t r;
    size_t n = strlen(argv[1]);
    if (n > 4 && strcmp(argv[1] + n - 4, ".png") == 0) r = png_decode(&s);
    else r = jpeg_decode(&s);
    fclose(f);
    printf("status=%d pool_free=%u\n", (int)r, img_pool_free());
    sim_save_ppm(argv[2]);
    return 0;
}
