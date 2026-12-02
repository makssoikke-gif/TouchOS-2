/* Small FAT12/FAT16 driver (sector size 512): long file names (read), listing, reading,
 * appending to files, formatting. Single threaded, not reentrant (static scratch buffers). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define FAT_NAME_MAX 64                 /* UTF-8 bytes incl. NUL */
#define FAT_LIST_MAX 64

typedef struct {
    char     name[FAT_NAME_MAX];
    uint32_t size;
    uint32_t cluster;
} fat_entry_t;

typedef struct { uint32_t first, cur, cur_idx, pos, size; } fat_file_t;

typedef struct {
    uint32_t first, last, size;
    uint32_t dir_lba;
    uint16_t dir_off;
    uint32_t unsynced;
} fat_wfile_t;

typedef enum { FAT_OK = 0, FAT_BUSY, FAT_UNSUPPORTED } fat_status_t;

/* Call before touching the file system (cheap). FAT_BUSY while a USB host has the drive.
 * Re-mounts after the host let go, formats a blank flash. */
fat_status_t fat_session(void);
void         fat_invalidate(void);        /* force re-mount at the next fat_session() */
void         fat_format(void);            /* new 8 MB FAT16 volume with Docs / Media / Logs */

/* Files directly inside a top-level folder; `exts` = NULL-terminated lower-case list ("txt", ...).
 * Sorted by name. Returns count, or -1 if the folder does not exist. */
int          fat_list(const char *folder, fat_entry_t *out, int max, const char *const *exts);
bool         fat_open(const fat_entry_t *e, fat_file_t *f);
int          fat_read(fat_file_t *f, void *buf, int n);
bool         fat_seek(fat_file_t *f, uint32_t pos);

bool         fat_create(const char *folder, const char *name83, fat_wfile_t *f);   /* "LOG0001.CSV" */
bool         fat_append(fat_wfile_t *f, const void *data, uint32_t n);
bool         fat_sync(fat_wfile_t *f);            /* write the directory entry (size, first cluster) */
bool         fat_close(fat_wfile_t *f);
uint32_t     fat_free_bytes(void);
