/* dbcopy: a throwaway feature plugin that gets op1_factory.db off the OP-1, to look at its seq_types table (the sequencer
 * list picking the wrong sequencer). At boot it copies /yaffs2/content/op1_factory.db (seq_types lives there),
 * /yaffs2/user/op1.db and /yaffs2/user/tape.db (and their -journals, if any), /yaffs2/content/kerntable.db, and
 * files.txt, a list of every file and folder under /yaffs2 with its size (0.4.0, for the Fenrir migration work), into
 * its disk folder, /yaffs2/user/disk/dbcopy/; disk mode copies that folder out to plugins/dbcopy/ on the USB disk.
 * The copy is taken once per boot, after every plugin's rows are written. Nothing is copied back: the folder takes
 * only ".none" files from the computer.
 * Needs our local core (op1_disk_folder, vp15 or later).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "op1_feature.h"

/* our core (kn_diskdir.c), not in the SDK the build reads */
typedef struct { const char *name, *ext; uint32_t max; void (*changed)(void); } op1_disk_folder_t;
int op1_disk_folder(const op1_disk_folder_t *f);

#define DC_NAME  "dbcopy"
#define DC_DIR   "/yaffs2/user/disk/dbcopy/"
#define DC_CHUNK 4096

/* R246's YAFFS calls (as kennel/kn_diskdir.c uses them): op1_file_* reach only /yaffs2/user/, and the factory
 * database, with the seq_types rows the sequencer list shows, is in /yaffs2/content/. Read only. */
#define Y_OPEN   ((int (*)(const char *, int, int))0x01A997F4)
#define Y_CLOSE  ((int (*)(int))0x01A99908)
#define Y_READ   ((int (*)(int, void *, int))0x01A99C90)

static const op1_disk_folder_t dc_folder = { DC_NAME, ".none", 0, 0 };
static char *dc_buf;

/* from -> to, whole file. -> bytes copied, -1 when from isn't there, -2 on a failed write */
static int32_t dc_copy(const char *from, const char *to)
{
    int in = Y_OPEN(from, 0, 0);                                /* read only */
    if (in < 0) return -1;
    int out = op1_file_open(to, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
    if (out < 0) { Y_CLOSE(in); return -2; }
    int32_t total = 0;
    int n, ok = 1;
    while ((n = Y_READ(in, dc_buf, DC_CHUNK)) > 0) {
        if (op1_file_write(out, dc_buf, n) != n) { ok = 0; break; }
        total += n;
    }
    if (n < 0) ok = 0;
    Y_CLOSE(in);
    op1_file_close(out);
    if (!ok) { op1_file_unlink(to); return -2; }                   /* no half copy on the disk */
    return total;
}

static void dc_kb(char *t, const char *head, int32_t bytes)     /* "HEAD 123 KB" */
{
    while (*head) *t++ = *head++;
    char d[12];
    int k = 0;
    uint32_t v = (uint32_t)(bytes + 1023) / 1024u;
    do { d[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (k) *t++ = d[--k];
    *t++ = ' '; *t++ = 'K'; *t++ = 'B'; *t = 0;
}

/* ---- files.txt: every name on the flash, one a line: path (folders end in "/"), size, raw mode ----
 * 0.3.0 trusted the dirent's type byte to spot folders; on the device it never said "folder", so the list stopped at
 * the first level. Now a name is a folder when Y_OPENDIR opens it, which needs no knowledge of any structure. */
#define Y_OPENDIR  ((void *(*)(const char *))0x01A9B450)
#define Y_READDIR  ((const uint8_t *(*)(void *))0x01A9B648)  /* yaffs_dirent: d_name at +11 */
#define Y_CLOSEDIR ((int (*)(void *))0x01A9B74C)
#define Y_STAT     ((int (*)(const char *, void *))0x01A9A69C) /* op1-sdk: 0x48-byte buffer, mode at +0x08, size at
                                                              * +0x1C. Not checked by us: the mode is written raw, and
                                                              * the sizes of the copied databases are the cross-check */
#define LS_DEPTH   8                                        /* folders below /yaffs2 that are walked into */
#define LS_POOL    49152                                    /* names of every folder on the current path, packed */
#define LS_OUT     2048                                     /* files.txt is written in blocks of this */
#define LS_NAME    255

static char *ls_pool, *ls_out;
static int ls_top, ls_on, ls_fd, ls_lines;

static int ls_len(const char *s) { int n = 0; while (n < LS_NAME + 1 && s[n]) n++; return n; }
static void ls_flush(void)
{
    if (ls_fd >= 0 && ls_on && op1_file_write(ls_fd, ls_out, ls_on) != ls_on) { op1_file_close(ls_fd); ls_fd = -1; }
    ls_on = 0;
}
static void ls_put(const char *s) { while (*s) { if (ls_on >= LS_OUT) ls_flush(); ls_out[ls_on++] = *s++; } }
static void ls_num(uint32_t v)
{
    char d[12], t[12];
    int k = 0, i = 0;
    do { d[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (k) t[i++] = d[--k];
    t[i] = 0;
    ls_put(t);
}
static void ls_hex(uint32_t v)
{
    char t[9];
    for (int i = 0; i < 8; i++) t[i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15u];
    t[8] = 0;
    ls_put(t);
}
static void ls_note(const char *path, const char *what, uint32_t n)   /* "<path>/<what: n>" */
{
    ls_put(path); ls_put("/<"); ls_put(what); ls_put(": "); ls_num(n); ls_put(">\n");
    ls_lines++;
}

/* path: a folder without a trailing slash (room for 256) */
static void ls_walk(char *path, int depth)
{
    if (ls_fd < 0) return;
    void *d = Y_OPENDIR(path);
    if (!d) { ls_note(path, "could not be opened", 0); return; }
    int base = ls_top, n = 0, more = 0, longn = 0;
    const uint8_t *e;
    while ((e = Y_READDIR(d))) {                            /* names first: the folder is closed while walking */
        const char *s = (const char *)e + 11;
        int k = ls_len(s);
        if ((s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2])))) continue;
        if (k > LS_NAME) { longn++; continue; }
        if (ls_top + k + 1 > LS_POOL) { more++; continue; }
        for (int i = 0; i <= k; i++) ls_pool[ls_top + i] = s[i];
        ls_top += k + 1;
        n++;
    }
    Y_CLOSEDIR(d);
    int pl = ls_len(path), at = base;
    for (int i = 0; i < n && ls_fd >= 0; i++) {
        const char *s = ls_pool + at;
        int k = ls_len(s);
        at += k + 1;
        if (pl + 1 + k > 254) { ls_note(path, "name too long for the path, chars", (uint32_t)k); continue; }
        path[pl] = '/';
        for (int j = 0; j <= k; j++) path[pl + 1 + j] = s[j];
        void *sub = Y_OPENDIR(path);
        int dir = sub != 0;
        if (sub) Y_CLOSEDIR(sub);
        static uint32_t st[32];                             /* 128 bytes: room to spare past the 0x48 on record */
        for (int j = 0; j < 32; j++) st[j] = 0;
        int r = Y_STAT(path, st);
        ls_put(path);
        if (dir) ls_put("/");
        ls_put("\t");
        if (r == 0) { ls_num(st[7]); ls_put("\t"); ls_hex(st[2]); }
        else ls_put("stat failed");
        ls_put("\n");
        ls_lines++;
        if (dir) {
            if (depth + 1 < LS_DEPTH) ls_walk(path, depth + 1);
            else ls_note(path, "not walked, folder depth", (uint32_t)(depth + 1));
        }
        path[pl] = 0;
    }
    if (more) ls_note(path, "names left out, list memory full", (uint32_t)more);
    if (longn) ls_note(path, "names left out, longer than 255", (uint32_t)longn);
    ls_top = base;
}

static int ls_all(void)
{
    if (!ls_pool && !(ls_pool = op1_alloc(LS_POOL))) return -1;
    if (!ls_out && !(ls_out = op1_alloc(LS_OUT))) return -1;
    ls_fd = op1_file_open(DC_DIR "files.txt", OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
    if (ls_fd < 0) return -1;
    static char path[256];
    const char *root = "/yaffs2";
    int i = 0;
    for (; root[i]; i++) path[i] = root[i];
    path[i] = 0;
    ls_lines = ls_top = ls_on = 0;
    ls_put("# dbcopy 0.4.0. path, size in bytes (yaffs_stat +0x1C), mode (yaffs_stat +0x08, hex), tab separated.\n"
           "# A path ending in / is a folder. Lines in <...> are notes about what the list could not show.\n");
    ls_walk(path, 0);
    ls_flush();
    if (ls_fd < 0) { op1_file_unlink(DC_DIR "files.txt"); return -1; }   /* a failed write closed it */
    op1_file_close(ls_fd);
    return ls_lines;
}

static void dc_event(int id, int32_t arg)
{
    (void)arg;
    if (id != OP1_EV_BOOT_DONE) return;                         /* every plugin's seq_types rows are in by now */
    if (op1_disk_folder(&dc_folder)) { op1_toast("DBCOPY: NO DISK FOLDER"); return; }
    if (!dc_buf && !(dc_buf = op1_alloc(DC_CHUNK))) { op1_toast("DBCOPY: NO MEMORY"); return; }
    op1_file_unlink(DC_DIR "op1.db-journal");                   /* none from an earlier boot when there's none now */
    op1_file_unlink(DC_DIR "tape.db-journal");
    int32_t f = dc_copy("/yaffs2/content/op1_factory.db", DC_DIR "op1_factory.db");
    int32_t u = dc_copy("/yaffs2/user/op1.db", DC_DIR "op1.db");
    dc_copy("/yaffs2/user/op1.db-journal", DC_DIR "op1.db-journal");
    int32_t t = dc_copy("/yaffs2/user/tape.db", DC_DIR "tape.db");
    dc_copy("/yaffs2/user/tape.db-journal", DC_DIR "tape.db-journal");
    int32_t k = dc_copy("/yaffs2/content/kerntable.db", DC_DIR "kerntable.db");
    int ls = ls_all();                                          /* last: it lists the copies too, with their sizes */
    static char text[40];                                       /* the toast keeps the pointer */
    if (f == -1) op1_toast("DBCOPY: FACTORY DB NOT FOUND");
    else if (f < 0 || u < 0) op1_toast("DBCOPY: COPY FAILED");
    else if (t < 0) op1_toast("DBCOPY: TAPE DB FAILED");
    else if (k < 0) op1_toast("DBCOPY: KERN DB FAILED");
    else if (ls < 0) op1_toast("DBCOPY: FILE LIST FAILED");
    else { dc_kb(text, "DBCOPY: DONE ", f + u + t + k); op1_toast(text); }
}

const op1_feature_t FEATURE_dbcopy = { .api = OP1_FEATURE_API, .priority = 1000, .name = DC_NAME, .event = dc_event };
