/* Shared file-browser UI for Docs and Photos: vertical list with inertia scrolling,
 * plus the "drive is busy / not readable" screens. */
#pragma once
#include "os.h"
#include "fat.h"

typedef struct { float pos, vel; int last_y; bool drag; } scroll_t;
void scroll_update(scroll_t *s, const input_t *in, float dt, float max);

/* Returns true when the file system can be used right now. Otherwise draws the explanation
 * (USB host has the drive / unknown file system) and handles the "take over" button. */
bool uf_ensure(const input_t *in, const char *title_en, const char *title_ru);

void uf_begin(const char *folder, const char *const *exts);
/* Draws the list and returns the tapped index, or -1. Handles loading and the error screens itself. */
int  uf_frame(const input_t *in, float dt, const char *title_en, const char *title_ru, const char *empty_en, const char *empty_ru);
int  uf_count(void);
const fat_entry_t *uf_get(int i);
void uf_truncate(char *dst, int dstsz, const char *src, int max_chars);   /* UTF-8 aware, adds an ellipsis */
