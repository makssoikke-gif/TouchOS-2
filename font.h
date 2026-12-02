#pragma once
#include <stdint.h>
#include "font_count.h"

#define FONT_W 8
#define FONT_H 16

extern const uint16_t font_codepoints[FONT_GLYPHS];
extern const uint8_t  font_bitmap[FONT_GLYPHS][16];
