/* Photos: JPEG / PNG viewer. The picture is decoded straight into the frame buffer (streaming, so even a
 * 12 MP photo works in the little RAM there is), scaled down so that its corners stay inside the round screen. */
#include <stdio.h>
#include <string.h>
#include "ui_files.h"
#include "image.h"

static const char *const exts[] = { "jpg", "jpeg", "png", NULL };

typedef enum { P_LIST, P_LOAD, P_DECODE, P_SHOW, P_ERR } pmode_t;
static pmode_t mode;
static int cur;
static fat_file_t file;
static img_status_t last_status;
static bool io_abort;
static uint32_t last_present, io_calls;

/* read callback of the decoders: keeps USB alive, shows the picture while it is being built, stops if a host takes the drive */
static int rd(void *ctx, uint8_t *buf, int n)
{
    (void)ctx;
    if (io_abort) return 0;
    if ((++io_calls & 7u) == 0) {
        hal_usb_task();
        if (hal_usb_host_active()) { io_abort = true; return 0; }
        uint32_t now = hal_ms();
        if (now - last_present > 200) { hal_present(); last_present = now; }
    }
    return fat_read(&file, buf, n);
}

static void show_error(img_status_t st)
{
    gfx_clear(C_BG);
    gfx_text_c(CX, 36, TT("Cannot show photo", "Не удалось показать"), 1, C_RED);
    const char *a = "", *b = "", *c = "";
    switch (st) {
    case IMG_ERR_PROGRESSIVE: a = TT("Progressive JPEG", "Прогрессивный JPEG"); b = TT("is not supported.", "не поддерживается."); c = TT("Save it as baseline.", "Сохраните как baseline."); break;
    case IMG_ERR_UNSUPPORTED: a = TT("This variant of the", "Этот вариант формата"); b = TT("format is not supported", "не поддерживается"); c = TT("(interlaced PNG, CMYK...)", "(PNG с чересстр., CMYK)"); break;
    case IMG_ERR_TOO_BIG:     a = TT("Image is too large", "Изображение слишком"); b = TT("for the free memory.", "большое для памяти."); c = TT("Shrink it on the PC.", "Уменьшите его на ПК."); break;
    case IMG_ERR_IO:          a = TT("Read error, or a PC", "Ошибка чтения или"); b = TT("took the drive.", "диск занял ПК."); break;
    default:                  a = TT("The file is damaged or", "Файл повреждён или"); b = TT("is not a JPEG / PNG.", "это не JPEG / PNG."); break;
    }
    gfx_text_c(CX, 84, a, 1, C_LGRAY);
    gfx_text_c(CX, 102, b, 1, C_LGRAY);
    gfx_text_c(CX, 120, c, 1, C_LGRAY);
    char nm[FAT_NAME_MAX];
    uf_truncate(nm, sizeof nm, uf_get(cur) ? uf_get(cur)->name : "", 20);
    gfx_text_c(CX, 156, nm, 1, C_GRAY);
    gfx_text_c(CX, 188, TT("tap: back to the list", "касание: к списку"), 1, C_GRAY);
}

static void decode_current(void)
{
    const fat_entry_t *e = uf_get(cur);
    uint8_t sig[8] = { 0 };
    if (!e || !fat_open(e, &file)) { show_error(IMG_ERR_IO); mode = P_ERR; return; }
    io_abort = false; io_calls = 0; last_present = hal_ms();
    int n = fat_read(&file, sig, 8);
    fat_seek(&file, 0);
    img_src_t src = { rd, NULL };
    img_status_t st;
    img_pool_reset();
    if (n >= 8 && sig[0] == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G') st = png_decode(&src);
    else if (n >= 3 && sig[0] == 0xFF && sig[1] == 0xD8) st = jpeg_decode(&src);
    else st = IMG_ERR_FORMAT;
    if (io_abort) st = IMG_ERR_IO;
    last_status = st;
    if (st == IMG_OK || st == IMG_PARTIAL) mode = P_SHOW;     /* the picture is already in the frame buffer */
    else { show_error(st); mode = P_ERR; }
}

static void open_index(int i)
{
    cur = i;
    gfx_clear(C_BG);
    char nm[FAT_NAME_MAX];
    uf_truncate(nm, sizeof nm, uf_get(i)->name, 20);
    gfx_text_c(CX, 100, TT("Loading...", "Загрузка..."), 2, C_WHITE);
    gfx_text_c(CX, 134, nm, 1, C_GRAY);
    mode = P_LOAD;
}

static void enter(void) { mode = P_LIST; uf_begin("Media", exts); }
static void leave(void) { mode = P_LIST; }

static void frame(const input_t *in, float dt)
{
    switch (mode) {
    case P_LOAD:                       /* one frame to show the "Loading" screen, then the (blocking) decode */
        mode = P_DECODE;
        return;
    case P_DECODE:
        if (fat_session() != FAT_OK) { mode = P_LIST; uf_begin("Media", exts); return; }
        decode_current();
        return;
    case P_SHOW:
    case P_ERR: {
        int n = uf_count();
        if (fat_session() == FAT_BUSY && mode == P_SHOW) { /* nothing is read any more: the picture stays */ }
        if (in->swipe == SW_LEFT && n > 1) { open_index((cur + 1) % n); return; }
        if (in->swipe == SW_RIGHT && n > 1) { open_index((cur + n - 1) % n); return; }
        if (in->tap || in->swipe == SW_UP || in->swipe == SW_DOWN) { mode = P_LIST; }
        else return;                  /* keep the frame buffer as it is */
        input_t none = *in;               /* the tap that closed the picture must not also pick a list row */
        none.tap = false; none.swipe = SW_NONE; none.down = false; none.pressed = false;
        uf_frame(&none, dt, "Photos", "Фото", "", "");
        return;
    }
    case P_LIST: {
        int pick = uf_frame(in, dt, "Photos", "Фото", "No photos\nPut .jpg / .png in\nMedia over USB", "Нет фото\nПоложите .jpg / .png\nв папку Media по USB");
        if (pick >= 0) open_index(pick);
        break;
    }
    }
}

static void icon(int cx, int cy)
{
    gfx_fill_rrect(cx - 24, cy - 17, 48, 36, 6, C_WHITE);
    gfx_fill_rect(cx - 20, cy - 13, 40, 28, RGB(70, 140, 220));
    gfx_fill_circle(cx + 10, cy - 5, 5, C_YELLOW);
    gfx_fill_tri(cx - 20, cy + 15, cx - 6, cy - 3, cx + 8, cy + 15, RGB(40, 150, 90));
    gfx_fill_tri(cx - 2, cy + 15, cx + 9, cy + 3, cx + 20, cy + 15, RGB(30, 120, 70));
}

const app_t app_photos = { "Photos", "Фото", RGB(220, 90, 150), 0, icon, enter, frame, leave };
