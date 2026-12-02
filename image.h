/* Photo decoding: streaming JPEG (baseline) and PNG decoders that draw straight into hal_fb,
 * scaled down (never up) so that the picture's corners stay inside the round screen. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    IMG_OK = 0,
    IMG_PARTIAL,            /* data ended or was damaged half way: the part that was decoded is on screen */
    IMG_ERR_FORMAT,         /* not a valid image */
    IMG_ERR_PROGRESSIVE,    /* progressive JPEG */
    IMG_ERR_UNSUPPORTED,    /* interlaced PNG, CMYK JPEG, arithmetic coding, ... */
    IMG_ERR_TOO_BIG,        /* does not fit the working memory */
    IMG_ERR_IO              /* read error / USB host took the drive */
} img_status_t;

typedef struct {
    int (*read)(void *ctx, uint8_t *buf, int n);    /* returns bytes read, 0 at the end or on error */
    void *ctx;
} img_src_t;

img_status_t jpeg_decode(const img_src_t *src);
img_status_t png_decode(const img_src_t *src);

/* ---- shared working memory (one pool, reset before every decode) ---- */
void     img_pool_reset(void);
void    *img_alloc(uint32_t bytes);          /* 8-byte aligned, NULL if exhausted */
uint32_t img_pool_free(void);

/* ---- sink: scaler + painter ---- */
#define SINK_R 119                           /* the half-diagonal of the picture may not exceed this (screen radius 120) */
void sink_plan(int orig_w, int orig_h, int orient, int *tw, int *th);
/* orig_w/h: size of the file's image, dec_w/h: size of what the decoder will deliver (>= target size after orientation).
 * orient: EXIF 1..8. Clears the frame buffer. */
bool sink_begin(int orig_w, int orig_h, int dec_w, int dec_h, int orient);
void sink_row(const uint8_t *rgb);           /* dec_w pixels, RGB888, rows in file order top to bottom */
void sink_end(void);
