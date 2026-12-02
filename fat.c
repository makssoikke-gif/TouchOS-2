#include <stdlib.h>
#include <string.h>
#include "fat.h"
#include "blockdev.h"
#include "hal.h"

/* ------------------------------------------------------------------ geometry */

static struct {
    uint32_t base;                    /* partition start (MBR support) */
    uint32_t spc, reserved, nfats, root_ents, root_start, root_secs;
    uint32_t fat_start, fat_secs, data_start, clusters;
    int      type;                    /* 12 or 16 */
} g;

static uint8_t s_dir[512];            /* directory sector scratch */
static uint8_t s_io[512];             /* file data scratch */
static uint8_t s_fat[512];            /* FAT write scratch */
static uint8_t s_fc[512];             /* FAT read cache */
static uint32_t fc_lba = 0xFFFFFFFFu;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static bool rd(uint32_t lba, uint8_t *b) { return bd_read(g.base + lba, b); }
static bool wr(uint32_t lba, const uint8_t *b) { return bd_write(g.base + lba, b); }

static uint32_t cluster_lba(uint32_t c) { return g.data_start + (c - 2) * g.spc; }
static bool cluster_ok(uint32_t c) { return c >= 2 && c < g.clusters + 2; }

/* ------------------------------------------------------------------ FAT table */

static uint8_t fat_rbyte(uint32_t off)
{
    uint32_t lba = g.fat_start + off / 512;
    if (fc_lba != lba) { if (!rd(lba, s_fc)) return 0; fc_lba = lba; }
    return s_fc[off % 512];
}

static void fat_wbyte(uint32_t off, uint8_t v)
{
    for (uint32_t copy = 0; copy < g.nfats; copy++) {
        uint32_t lba = g.fat_start + copy * g.fat_secs + off / 512;
        if (!rd(lba, s_fat)) return;
        s_fat[off % 512] = v;
        wr(lba, s_fat);
    }
    fc_lba = 0xFFFFFFFFu;
}

static uint32_t fat_get(uint32_t c)
{
    if (g.type == 16) {
        uint32_t off = c * 2;
        return (uint32_t)fat_rbyte(off) | ((uint32_t)fat_rbyte(off + 1) << 8);
    }
    uint32_t off = c + c / 2;
    uint32_t v = (uint32_t)fat_rbyte(off) | ((uint32_t)fat_rbyte(off + 1) << 8);
    return (c & 1) ? v >> 4 : v & 0xFFF;
}

static void fat_set(uint32_t c, uint32_t v)
{
    if (g.type == 16) {
        uint32_t off = c * 2;
        fat_wbyte(off, (uint8_t)v);
        fat_wbyte(off + 1, (uint8_t)(v >> 8));
        return;
    }
    uint32_t off = c + c / 2;
    if (c & 1) {
        fat_wbyte(off, (uint8_t)((fat_rbyte(off) & 0x0F) | ((v & 0xF) << 4)));
        fat_wbyte(off + 1, (uint8_t)(v >> 4));
    } else {
        fat_wbyte(off, (uint8_t)v);
        fat_wbyte(off + 1, (uint8_t)((fat_rbyte(off + 1) & 0xF0) | ((v >> 8) & 0xF)));
    }
}

static uint32_t alloc_cluster(void)
{
    static uint32_t hint = 2;
    for (uint32_t n = 0; n < g.clusters; n++) {
        uint32_t c = 2 + (hint - 2 + n) % g.clusters;
        if (fat_get(c) == 0) {
            fat_set(c, g.type == 12 ? 0xFFF : 0xFFFF);
            hint = c + 1;
            return c;
        }
    }
    return 0;
}

uint32_t fat_free_bytes(void)
{
    uint32_t n = 0;
    for (uint32_t c = 2; c < g.clusters + 2; c++) if (fat_get(c) == 0) n++;
    return n * g.spc * 512;
}

/* ------------------------------------------------------------------ mount */

static bool blank_sector(const uint8_t *b)
{
    uint8_t a = b[0], x = 0;
    if (a != 0x00 && a != 0xFF) return false;
    for (int i = 0; i < 512; i++) x |= (uint8_t)(b[i] ^ a);
    return x == 0;
}

typedef enum { M_OK, M_BLANK, M_BAD } mount_res_t;

static mount_res_t fat_mount(void)
{
    static uint8_t b[512];
    memset(&g, 0, sizeof g);
    fc_lba = 0xFFFFFFFFu;
    if (!bd_read(0, b)) return M_BAD;
    if (blank_sector(b)) return M_BLANK;
    if (b[510] != 0x55 || b[511] != 0xAA) return M_BAD;
    if (le16(b + 11) != 512) {                       /* maybe an MBR: take the first FAT12/16 partition */
        uint8_t type = b[446 + 4];
        if (type != 0x01 && type != 0x04 && type != 0x06 && type != 0x0E) return M_BAD;
        g.base = le32(b + 446 + 8);
        if (g.base == 0 || g.base >= FS_SECTORS) return M_BAD;
        if (!bd_read(g.base, b)) return M_BAD;
        if (b[510] != 0x55 || b[511] != 0xAA) return M_BAD;
    }
    if (le16(b + 11) != 512) return M_BAD;
    g.spc = b[13];
    g.reserved = le16(b + 14);
    g.nfats = b[16];
    g.root_ents = le16(b + 17);
    uint32_t total = le16(b + 19) ? le16(b + 19) : le32(b + 32);
    g.fat_secs = le16(b + 22);
    if (g.fat_secs == 0) return M_BAD;               /* FAT32 */
    if (g.spc == 0 || (g.spc & (g.spc - 1)) || g.spc > 128 || g.nfats == 0 || g.nfats > 2 || g.reserved == 0) return M_BAD;
    if (total == 0 || g.base + total > FS_SECTORS) return M_BAD;
    g.root_secs = (g.root_ents * 32 + 511) / 512;
    g.fat_start = g.reserved;
    g.root_start = g.fat_start + g.nfats * g.fat_secs;
    g.data_start = g.root_start + g.root_secs;
    if (total <= g.data_start) return M_BAD;
    g.clusters = (total - g.data_start) / g.spc;
    if (g.clusters < 4085) g.type = 12;
    else if (g.clusters < 65525) g.type = 16;
    else return M_BAD;
    if (g.fat_secs * 512 < (g.type == 16 ? (g.clusters + 2) * 2 : ((g.clusters + 2) * 3 + 1) / 2)) return M_BAD;
    return M_OK;
}

static bool mounted;
static bool was_host;

fat_status_t fat_session(void)
{
    if (hal_usb_host_active()) { was_host = true; mounted = false; return FAT_BUSY; }
    if (was_host) { was_host = false; mounted = false; }      /* the host may have changed anything */
    if (mounted) return FAT_OK;
    mount_res_t r = fat_mount();
    if (r == M_BLANK) { fat_format(); r = fat_mount(); }
    mounted = (r == M_OK);
    return mounted ? FAT_OK : FAT_UNSUPPORTED;
}

void fat_invalidate(void) { mounted = false; }

/* ------------------------------------------------------------------ directories */

typedef struct { uint32_t cluster, cur, cur_ci; } dir_t;      /* cluster 0 = root */

static bool dir_entry(dir_t *d, uint32_t idx, uint8_t e[32], uint32_t *lba_out, uint16_t *off_out)
{
    uint32_t lba;
    if (d->cluster == 0) {
        if (idx * 32 >= g.root_secs * 512) return false;
        lba = g.root_start + idx / 16;
    } else {
        uint32_t epc = g.spc * 16, ci = idx / epc;
        if (d->cur == 0 || ci < d->cur_ci) { d->cur = d->cluster; d->cur_ci = 0; }
        uint32_t guard = 0;
        while (d->cur_ci < ci) {
            uint32_t nx = fat_get(d->cur);
            if (!cluster_ok(nx) || ++guard > g.clusters) return false;
            d->cur = nx; d->cur_ci++;
        }
        if (!cluster_ok(d->cur)) return false;
        lba = cluster_lba(d->cur) + (idx % epc) / 16;
    }
    if (!rd(lba, s_dir)) return false;
    memcpy(e, s_dir + (idx % 16) * 32, 32);
    if (lba_out) *lba_out = lba;
    if (off_out) *off_out = (uint16_t)((idx % 16) * 32);
    return true;
}

static uint8_t lfn_checksum(const uint8_t *n)
{
    uint8_t s = 0;
    for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) << 7) + (s >> 1) + n[i]);
    return s;
}

static int utf8_put(char *o, uint32_t cp)
{
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F)); return 3;
}

typedef struct {
    char name[FAT_NAME_MAX];
    uint8_t attr;
    uint32_t cluster, size, idx;
} dir_item_t;

static void short_name(const uint8_t *e, char *out)
{
    int n = 0;
    uint8_t flags = e[12];
    for (int i = 0; i < 8 && e[i] != ' '; i++) {
        uint8_t c = e[i];
        if (i == 0 && c == 0x05) c = 0xE5;
        if ((flags & 0x08) && c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
        out[n++] = (char)c;
    }
    if (e[8] != ' ') {
        out[n++] = '.';
        for (int i = 8; i < 11 && e[i] != ' '; i++) {
            uint8_t c = e[i];
            if ((flags & 0x10) && c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
            out[n++] = (char)c;
        }
    }
    out[n] = 0;
}

/* Walk a directory; cb returns false to stop. */
static void dir_walk(uint32_t cluster, bool (*cb)(const dir_item_t *, void *), void *arg)
{
    static uint16_t u16[260];
    dir_t d = { cluster, 0, 0 };
    uint8_t e[32];
    int lfn_expect = 0;
    uint8_t lfn_chk = 0;
    bool lfn_valid = false;
    memset(u16, 0, sizeof u16);
    for (uint32_t idx = 0; idx < 65536; idx++) {
        if (!dir_entry(&d, idx, e, NULL, NULL)) return;
        if (e[0] == 0x00) return;
        if (e[0] == 0xE5) { lfn_valid = false; lfn_expect = 0; continue; }
        if (e[11] == 0x0F) {                                     /* long name fragment */
            int ord = e[0] & 0x3F;
            if (e[0] & 0x40) { memset(u16, 0, sizeof u16); lfn_expect = ord; lfn_chk = e[13]; lfn_valid = ord >= 1 && ord <= 20; }
            else if (!lfn_valid || ord != lfn_expect - 1 || e[13] != lfn_chk) { lfn_valid = false; lfn_expect = 0; continue; }
            if (!lfn_valid) continue;
            lfn_expect = ord;
            static const uint8_t pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            for (int k = 0; k < 13; k++) {
                int slot = (ord - 1) * 13 + k;
                if (slot < 259) u16[slot] = le16(e + pos[k]);
            }
            continue;
        }
        if (e[11] & 0x08) { lfn_valid = false; lfn_expect = 0; continue; }       /* volume label */
        dir_item_t it;
        it.attr = e[11];
        it.cluster = le16(e + 26);
        it.size = le32(e + 28);
        it.idx = idx;
        if (lfn_valid && lfn_expect == 1 && lfn_checksum(e) == lfn_chk) {
            static char full[3 * 260 + 1];
            int n = 0;
            for (int k = 0; k < 259 && u16[k] != 0 && u16[k] != 0xFFFF; k++) {
                uint32_t cp = u16[k];
                if (cp >= 0xD800 && cp < 0xE000) cp = '?';        /* surrogates: not in our font anyway */
                n += utf8_put(full + n, cp);
            }
            full[n] = 0;
            if (n >= FAT_NAME_MAX) {                              /* too long for the list: shorten the stem, keep ".ext" */
                const char *dot = strrchr(full, '.');
                int el = (dot && strlen(dot) <= 6) ? (int)strlen(dot) : 0;
                int keep = FAT_NAME_MAX - 1 - el;
                while (keep > 0 && ((unsigned char)full[keep] & 0xC0) == 0x80) keep--;   /* do not cut a UTF-8 sequence */
                memcpy(it.name, full, (size_t)keep);
                memcpy(it.name + keep, el ? dot : "", (size_t)el);
                it.name[keep + el] = 0;
            } else {
                memcpy(it.name, full, (size_t)n + 1);
            }
        } else {
            short_name(e, it.name);
        }
        lfn_valid = false; lfn_expect = 0;
        if (!cb(&it, arg)) return;
    }
}

static int ci_cmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return x - y;
        if (!x) return 0;
    }
}

typedef struct { const char *name; bool found; uint32_t cluster; } find_ctx_t;

static bool find_dir_cb(const dir_item_t *it, void *a)
{
    find_ctx_t *c = a;
    if ((it->attr & 0x10) && ci_cmp(it->name, c->name) == 0) { c->found = true; c->cluster = it->cluster; return false; }
    return true;
}

static bool find_top_dir(const char *name, uint32_t *cluster)
{
    find_ctx_t c = { name, false, 0 };
    dir_walk(0, find_dir_cb, &c);
    if (c.found) *cluster = c.cluster;
    return c.found;
}

/* ------------------------------------------------------------------ listing */

typedef struct {
    fat_entry_t *out;
    int n, max;
    const char *const *exts;
} list_ctx_t;

static bool list_cb(const dir_item_t *it, void *a)
{
    list_ctx_t *c = a;
    if (it->attr & (0x10 | 0x02 | 0x04)) return true;           /* directory, hidden, system */
    if (it->name[0] == '.' ) return true;                       /* ".DS_Store", "._photo.jpg" (macOS) */
    if (c->exts) {
        const char *dot = strrchr(it->name, '.');
        if (!dot) return true;
        bool ok = false;
        for (int i = 0; c->exts[i]; i++) if (ci_cmp(dot + 1, c->exts[i]) == 0) ok = true;
        if (!ok) return true;
    }
    if (c->n >= c->max) return false;
    fat_entry_t *e = &c->out[c->n++];
    strncpy(e->name, it->name, FAT_NAME_MAX - 1);
    e->name[FAT_NAME_MAX - 1] = 0;
    e->size = it->size;
    e->cluster = it->cluster;
    return true;
}

static int entry_cmp(const void *a, const void *b) { return ci_cmp(((const fat_entry_t *)a)->name, ((const fat_entry_t *)b)->name); }

int fat_list(const char *folder, fat_entry_t *out, int max, const char *const *exts)
{
    uint32_t cl;
    if (!find_top_dir(folder, &cl)) return -1;
    list_ctx_t c = { out, 0, max, exts };
    dir_walk(cl, list_cb, &c);
    qsort(out, (size_t)c.n, sizeof out[0], entry_cmp);
    return c.n;
}

/* ------------------------------------------------------------------ reading */

bool fat_open(const fat_entry_t *e, fat_file_t *f)
{
    f->first = e->cluster; f->cur = e->cluster; f->cur_idx = 0; f->pos = 0; f->size = e->size;
    if (e->size && !cluster_ok(e->cluster)) { f->size = 0; return false; }
    return true;
}

static bool file_goto(fat_file_t *f, uint32_t pos)
{
    uint32_t cb = g.spc * 512, idx = pos / cb;
    if (idx < f->cur_idx || !cluster_ok(f->cur)) { f->cur = f->first; f->cur_idx = 0; }
    uint32_t guard = 0;
    while (f->cur_idx < idx) {
        uint32_t nx = fat_get(f->cur);
        if (!cluster_ok(nx) || ++guard > g.clusters) return false;
        f->cur = nx; f->cur_idx++;
    }
    return cluster_ok(f->cur);
}

bool fat_seek(fat_file_t *f, uint32_t pos)
{
    if (pos > f->size) pos = f->size;
    f->pos = pos;
    if (f->size == 0 || pos == f->size) return true;
    return file_goto(f, pos);
}

int fat_read(fat_file_t *f, void *buf, int n)
{
    uint8_t *o = buf;
    int done = 0;
    if (n <= 0 || f->pos >= f->size) return 0;
    if ((uint32_t)n > f->size - f->pos) n = (int)(f->size - f->pos);
    uint32_t cb = g.spc * 512;
    while (done < n) {
        if (!file_goto(f, f->pos)) break;
        uint32_t in = f->pos % cb;
        uint32_t lba = cluster_lba(f->cur) + in / 512;
        uint32_t so = in % 512;
        int take = 512 - (int)so;
        if (take > n - done) take = n - done;
        if (so == 0 && take == 512) { if (!rd(lba, o + done)) break; }
        else { if (!rd(lba, s_io)) break; memcpy(o + done, s_io + so, (size_t)take); }
        done += take;
        f->pos += (uint32_t)take;
    }
    return done;
}

/* ------------------------------------------------------------------ writing */

#define DOS_DATE ((uint16_t)(((2026 - 1980) << 9) | (1 << 5) | 1))     /* no RTC: fixed date */

static bool zero_cluster(uint32_t c)
{
    static const uint8_t z[512] = { 0 };
    for (uint32_t i = 0; i < g.spc; i++) if (!wr(cluster_lba(c) + i, z)) return false;
    return true;
}

bool fat_create(const char *folder, const char *name83, fat_wfile_t *f)
{
    uint32_t dcl;
    if (!find_top_dir(folder, &dcl)) return false;
    uint8_t n11[11];
    memset(n11, ' ', 11);
    int i = 0, k = 0;
    for (; name83[i] && name83[i] != '.' && k < 8; i++, k++) n11[k] = (uint8_t)((name83[i] >= 'a' && name83[i] <= 'z') ? name83[i] - 32 : name83[i]);
    const char *dot = strchr(name83, '.');
    if (dot) for (k = 0, dot++; *dot && k < 3; dot++, k++) n11[8 + k] = (uint8_t)((*dot >= 'a' && *dot <= 'z') ? *dot - 32 : *dot);

    dir_t d = { dcl, 0, 0 };
    uint8_t e[32];
    uint32_t lba = 0;
    uint16_t off = 0;
    uint32_t idx = 0;
    for (;; idx++) {
        if (!dir_entry(&d, idx, e, &lba, &off)) {                  /* end of the chain: grow the directory */
            uint32_t last = d.cur ? d.cur : dcl, guard = 0;
            while (cluster_ok(fat_get(last)) && ++guard < g.clusters) last = fat_get(last);
            uint32_t nc = alloc_cluster();
            if (!nc || !zero_cluster(nc)) return false;
            fat_set(last, nc);
            d.cur = 0;
            if (!dir_entry(&d, idx, e, &lba, &off)) return false;
            break;
        }
        if (e[0] == 0x00 || e[0] == 0xE5) break;
        if (e[11] != 0x0F && memcmp(e, n11, 11) == 0) return false;   /* exists */
    }
    memset(e, 0, 32);
    memcpy(e, n11, 11);
    e[11] = 0x20;
    put16(e + 14, 0); put16(e + 16, DOS_DATE); put16(e + 18, DOS_DATE);
    put16(e + 22, 0); put16(e + 24, DOS_DATE);
    if (!rd(lba, s_dir)) return false;
    memcpy(s_dir + off, e, 32);
    if (!wr(lba, s_dir)) return false;
    f->first = f->last = 0; f->size = 0; f->dir_lba = lba; f->dir_off = off; f->unsynced = 0;
    return true;
}

bool fat_sync(fat_wfile_t *f)
{
    if (!rd(f->dir_lba, s_dir)) return false;
    put16(s_dir + f->dir_off + 26, f->first);
    put32(s_dir + f->dir_off + 28, f->size);
    f->unsynced = 0;
    return wr(f->dir_lba, s_dir);
}

bool fat_append(fat_wfile_t *f, const void *data, uint32_t n)
{
    const uint8_t *p = data;
    uint32_t cb = g.spc * 512;
    while (n) {
        uint32_t in = f->size % cb;
        if (in == 0) {                                              /* need a fresh cluster */
            uint32_t c = alloc_cluster();
            if (!c) return false;
            if (f->last) fat_set(f->last, c);
            else { f->first = c; f->last = c; if (!fat_sync(f)) return false; }
            f->last = c;
        }
        uint32_t lba = cluster_lba(f->last) + in / 512, so = in % 512;
        uint32_t take = 512 - so;
        if (take > n) take = n;
        if (so == 0 && take == 512) { if (!wr(lba, p)) return false; }
        else {
            if (!rd(lba, s_io)) return false;
            memcpy(s_io + so, p, take);
            if (!wr(lba, s_io)) return false;
        }
        p += take; n -= take; f->size += take; f->unsynced += take;
    }
    if (f->unsynced >= 16384) return fat_sync(f);
    return true;
}

bool fat_close(fat_wfile_t *f)
{
    bool ok = fat_sync(f);
    bd_flush();
    return ok;
}

/* ------------------------------------------------------------------ format */

static const char README_TEXT[] =
    "\xEF\xBB\xBF[green]TouchOS 2.0 - Docs\n\n"
    "[white]Put .txt files into this folder (Docs), eject the drive and open the Docs app.\n"
    "UTF-8 and Windows-1251 are detected automatically.\n\n"
    "Colour tags change the colour of everything after them:\n"
    "[red]red [green]green [blue]blue [yellow]yellow [white]white\n\n"
    "Latin: \xC3\xB6 \xC3\xA4 \xC3\xA5 \xC3\x96 \xC3\x84 \xC3\x85 \xC3\xA9 \xC3\xB1 \xC3\xBC \xC5\x82 \xC5\xA1\n"
    "\xD0\x9A\xD0\xB8\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBB\xD0\xB8\xD1\x86\xD0\xB0: \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD0\xBC\xD0\xB8\xD1\x80!\n"
    "Unsupported characters become question marks: \xE4\xB8\xAD\n\n"
    "Photos (.jpg .jpeg .png) go into Media, sensor logs appear in Logs.\n";

static void make_lfn(uint8_t *e, const char *name, uint8_t chk)
{
    static const uint8_t pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    memset(e, 0, 32);
    e[0] = 0x41; e[11] = 0x0F; e[13] = chk;
    int len = (int)strlen(name);
    for (int k = 0; k < 13; k++) {
        uint16_t ch = k < len ? (uint16_t)(unsigned char)name[k] : (k == len ? 0x0000 : 0xFFFF);
        put16(e + pos[k], ch);
    }
}

static void make_short(uint8_t *e, const char *n11, uint8_t attr, uint32_t cl, uint32_t size)
{
    memset(e, 0, 32);
    memcpy(e, n11, 11);
    e[11] = attr;
    put16(e + 16, DOS_DATE); put16(e + 18, DOS_DATE); put16(e + 24, DOS_DATE);
    put16(e + 26, cl); put32(e + 28, size);
}

void fat_format(void)
{
    static uint8_t sec[512];
    static const uint8_t zero[512] = { 0 };
    memset(&g, 0, sizeof g);
    g.spc = 2; g.reserved = 1; g.nfats = 2; g.root_ents = 512; g.fat_secs = 32;
    g.root_secs = 32; g.fat_start = 1; g.root_start = 1 + 64; g.data_start = 1 + 64 + 32;
    g.clusters = (FS_SECTORS - g.data_start) / g.spc; g.type = 16;
    fc_lba = 0xFFFFFFFFu;

    /* boot sector */
    memset(sec, 0, 512);
    sec[0] = 0xEB; sec[1] = 0x3C; sec[2] = 0x90;
    memcpy(sec + 3, "MSDOS5.0", 8);
    put16(sec + 11, 512); sec[13] = (uint8_t)g.spc; put16(sec + 14, g.reserved); sec[16] = (uint8_t)g.nfats;
    put16(sec + 17, g.root_ents); put16(sec + 19, FS_SECTORS); sec[21] = 0xF8; put16(sec + 22, g.fat_secs);
    put16(sec + 24, 63); put16(sec + 26, 255); put32(sec + 28, 0); put32(sec + 32, 0);
    sec[36] = 0x80; sec[38] = 0x29; put32(sec + 39, 0x544F5332);
    memcpy(sec + 43, "TOUCHOS    ", 11); memcpy(sec + 54, "FAT16   ", 8);
    sec[510] = 0x55; sec[511] = 0xAA;
    bd_write(0, sec);

    /* clusters: 2 Docs, 3 Media, 4 Logs, 5.. README */
    uint32_t readme_len = (uint32_t)sizeof README_TEXT - 1;
    uint32_t cb = g.spc * 512, rcl = (readme_len + cb - 1) / cb;
    static uint16_t fat0[256];
    memset(fat0, 0, sizeof fat0);
    fat0[0] = 0xFFF8; fat0[1] = 0xFFFF; fat0[2] = 0xFFFF; fat0[3] = 0xFFFF; fat0[4] = 0xFFFF;
    for (uint32_t i = 0; i < rcl; i++) fat0[5 + i] = (i + 1 == rcl) ? 0xFFFF : (uint16_t)(6 + i);
    for (uint32_t copy = 0; copy < 2; copy++) {
        uint32_t base = g.fat_start + copy * g.fat_secs;
        memset(sec, 0, 512);
        for (int i = 0; i < 256; i++) put16(sec + i * 2, fat0[i]);
        bd_write(base, sec);
        for (uint32_t s = 1; s < g.fat_secs; s++) bd_write(base + s, zero);
    }

    /* root directory */
    for (uint32_t s = 0; s < g.root_secs; s++) bd_write(g.root_start + s, zero);
    memset(sec, 0, 512);
    make_short(sec, "TOUCHOS    ", 0x08, 0, 0);
    static const char *const names[3] = { "Docs", "Media", "Logs" };
    static const char *const shorts[3] = { "DOCS       ", "MEDIA      ", "LOGS       " };
    for (int i = 0; i < 3; i++) {
        make_lfn(sec + (1 + i * 2) * 32, names[i], lfn_checksum((const uint8_t *)shorts[i]));
        make_short(sec + (2 + i * 2) * 32, shorts[i], 0x10, 2 + (uint32_t)i, 0);
    }
    bd_write(g.root_start, sec);

    /* sub directories: "." and ".." */
    for (uint32_t i = 0; i < 3; i++) {
        uint32_t c = 2 + i;
        for (uint32_t s = 1; s < g.spc; s++) bd_write(cluster_lba(c) + s, zero);
        memset(sec, 0, 512);
        make_short(sec, ".          ", 0x10, c, 0);
        make_short(sec + 32, "..         ", 0x10, 0, 0);
        if (i == 0) make_short(sec + 64, "README  TXT", 0x20, 5, readme_len);
        bd_write(cluster_lba(c), sec);
    }

    /* README.TXT data */
    for (uint32_t i = 0; i < rcl; i++) {
        for (uint32_t s = 0; s < g.spc; s++) {
            memset(sec, 0, 512);
            uint32_t off = i * cb + s * 512;
            if (off < readme_len) { uint32_t n = readme_len - off; if (n > 512) n = 512; memcpy(sec, README_TEXT + off, n); }
            bd_write(cluster_lba(5 + i) + s, sec);
        }
    }
    bd_flush();
    mounted = false;
}
