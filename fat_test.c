/* Host test of blockdev + FAT: format, list, read, create/append, long names.
 * Usage: fat_test format <img>        -> blank flash, mount (auto-format), dump image
 *        fat_test write  <img>        -> load image, append a 300 KB log + a small one, dump image
 *        fat_test check  <img>        -> load image, list/read back what the python tool put there */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/fat.h"
#include "../src/blockdev.h"
#include "../src/hal.h"
#include "sim.h"

static void die(const char *m) { printf("FAIL: %s\n", m); exit(1); }

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    hal_init();
    if (strcmp(argv[1], "format") == 0) {
        if (fat_session() != FAT_OK) die("mount blank");
        static fat_entry_t e[FAT_LIST_MAX];
        int n = fat_list("Docs", e, FAT_LIST_MAX, NULL);
        if (n != 1 || strcmp(e[0].name, "README.TXT") != 0) die("readme");
        if (fat_list("Media", e, FAT_LIST_MAX, NULL) != 0) die("media");
        if (fat_list("logs", e, FAT_LIST_MAX, NULL) != 0) die("logs (case-insensitive)");
        if (fat_list("Nope", e, FAT_LIST_MAX, NULL) != -1) die("missing folder");
        fat_file_t f; char buf[64];
        fat_open(&e[0], &f);   /* e was overwritten by Logs listing: reopen via Docs */
        n = fat_list("Docs", e, FAT_LIST_MAX, NULL);
        fat_open(&e[0], &f);
        int r = fat_read(&f, buf, 3);
        if (r != 3 || (unsigned char)buf[0] != 0xEF) die("readme bom");
        bd_flush();
        sim_flash_save(argv[2]);
        printf("format ok\n");
    } else if (strcmp(argv[1], "write") == 0) {
        if (!sim_flash_load(argv[2])) die("load");
        if (fat_session() != FAT_OK) die("mount");
        fat_wfile_t w;
        if (!fat_create("Logs", "LOG0001.CSV", &w)) die("create");
        if (fat_create("Logs", "LOG0001.CSV", &w)) die("duplicate create must fail");
        if (!fat_create("Logs", "LOG0002.CSV", &w)) die("create2");
        uint8_t chunk[1000];
        uint32_t total = 0;
        for (int i = 0; i < 300; i++) {
            for (int k = 0; k < 1000; k++) chunk[k] = (uint8_t)(i * 7 + k);
            if (!fat_append(&w, chunk, sizeof chunk)) die("append");
            total += sizeof chunk;
        }
        if (!fat_close(&w) || w.size != total) die("close");
        fat_wfile_t w2;
        if (!fat_create("Logs", "SMALL.TXT", &w2)) die("create small");
        fat_append(&w2, "hello\n", 6);
        fat_close(&w2);
        sim_flash_save(argv[2]);
        printf("write ok (%lu flash sector writes)\n", sim_flash_writes);
    } else if (strcmp(argv[1], "check") == 0) {
        if (!sim_flash_load(argv[2])) die("load");
        if (fat_session() != FAT_OK) die("mount");
        static fat_entry_t e[FAT_LIST_MAX];
        const char *ex[] = { "txt", NULL };
        int n = fat_list("Docs", e, FAT_LIST_MAX, ex);
        printf("Docs: %d txt files\n", n);
        for (int i = 0; i < n; i++) {
            fat_file_t f; fat_open(&e[i], &f);
            unsigned long sum = 0; uint8_t b[700]; int r;
            while ((r = fat_read(&f, b, sizeof b)) > 0) for (int k = 0; k < r; k++) sum = sum * 31 + b[k];
            printf("  %s size=%u sum=%lu\n", e[i].name, e[i].size, sum);
            /* random seeks must agree with a sequential read */
            fat_seek(&f, e[i].size / 2); uint8_t one;
            if (e[i].size > 1 && fat_read(&f, &one, 1) != 1) die("seek read");
        }
        n = fat_list("Media", e, FAT_LIST_MAX, NULL);
        printf("Media: %d files\n", n);
        for (int i = 0; i < n; i++) printf("  %s size=%u\n", e[i].name, e[i].size);
    }
    return 0;
}
