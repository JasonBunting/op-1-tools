/* dbcopy: a throwaway feature plugin that gets op1_factory.db off the OP-1, to look at its seq_types table (the sequencer
 * list picking the wrong sequencer). At boot it copies /yaffs2/content/op1_factory.db (seq_types lives there),
 * /yaffs2/user/op1.db (and its -journal, if any) and files.txt, a list of every name under /yaffs2, into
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

/* ---- files.txt: every name on the flash, one path a line, folders ending in "/" ---- */
#define Y_OPENDIR  ((void *(*)(const char *))0x01A9B450)
#define Y_READDIR  ((const uint8_t *(*)(void *))0x01A9B648)  /* yaffs_dirent: d_type at +10, d_name at +11 */
#define Y_CLOSEDIR ((int (*)(void *))0x01A9B74C)
#define DT_DIR     4
#define LS_DEPTH   6                                        /* /yaffs2/a/b/c/d/e */
#define LS_MAX     96                                       /* names per folder; more is noted */
#define LS_W       64                                       /* a name, with its terminator */

static char *ls_names;                                      /* LS_DEPTH x LS_MAX x LS_W */
static uint8_t ls_dir[LS_DEPTH][LS_MAX];
static int ls_fd, ls_lines;

static int ls_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void ls_put(const char *s, int n) { if (op1_file_write(ls_fd, s, n) != n) ls_fd = -1; }
static void ls_line(const char *path, const char *tail)
{
    if (ls_fd < 0) return;
    ls_put(path, ls_len(path));
    ls_put(tail, ls_len(tail));
    ls_put("\n", 1);
    ls_lines++;
}

/* path: a folder without a trailing slash (room for 256) */
static void ls_walk(char *path, int depth)
{
    if (depth >= LS_DEPTH || ls_fd < 0) return;
    char *names = ls_names + depth * LS_MAX * LS_W;
    void *d = Y_OPENDIR(path);
    if (!d) return;
    int n = 0, more = 0;
    const uint8_t *e;
    while ((e = Y_READDIR(d))) {                            /* names first: the folder is closed while walking */
        const char *s = (const char *)e + 11;
        int k = ls_len(s);
        if ((s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2])))) continue;
        if (n >= LS_MAX || k >= LS_W) { more++; continue; }
        for (int i = 0; i <= k; i++) names[n * LS_W + i] = s[i];
        ls_dir[depth][n] = e[10] == DT_DIR;
        n++;
    }
    Y_CLOSEDIR(d);
    int pl = ls_len(path);
    for (int i = 0; i < n; i++) {
        const char *s = names + i * LS_W;
        int k = ls_len(s);
        if (pl + 1 + k >= 255) { ls_line(path, "/<name too long>"); continue; }
        path[pl] = '/';
        for (int j = 0; j <= k; j++) path[pl + 1 + j] = s[j];
        ls_line(path, ls_dir[depth][i] ? "/" : "");
        if (ls_dir[depth][i]) ls_walk(path, depth + 1);
        path[pl] = 0;
    }
    if (more) ls_line(path, "/<more names left out>");
}

static int ls_all(void)
{
    if (!ls_names && !(ls_names = op1_alloc(LS_DEPTH * LS_MAX * LS_W))) return -1;
    ls_fd = op1_file_open(DC_DIR "files.txt", OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
    if (ls_fd < 0) return -1;
    static char path[256];
    const char *root = "/yaffs2";
    int i = 0;
    for (; root[i]; i++) path[i] = root[i];
    path[i] = 0;
    ls_lines = 0;
    ls_walk(path, 0);
    int ok = ls_fd >= 0;
    if (ls_fd >= 0) op1_file_close(ls_fd);
    if (!ok) { op1_file_unlink(DC_DIR "files.txt"); return -1; }
    return ls_lines;
}

static void dc_event(int id, int32_t arg)
{
    (void)arg;
    if (id != OP1_EV_BOOT_DONE) return;                         /* every plugin's seq_types rows are in by now */
    if (op1_disk_folder(&dc_folder)) { op1_toast("DBCOPY: NO DISK FOLDER"); return; }
    if (!dc_buf && !(dc_buf = op1_alloc(DC_CHUNK))) { op1_toast("DBCOPY: NO MEMORY"); return; }
    op1_file_unlink(DC_DIR "op1.db-journal");                   /* none from an earlier boot when there's none now */
    int32_t f = dc_copy("/yaffs2/content/op1_factory.db", DC_DIR "op1_factory.db");
    int32_t u = dc_copy("/yaffs2/user/op1.db", DC_DIR "op1.db");
    dc_copy("/yaffs2/user/op1.db-journal", DC_DIR "op1.db-journal");
    int ls = ls_all();
    static char text[40];                                       /* the toast keeps the pointer */
    if (f == -1) op1_toast("DBCOPY: FACTORY DB NOT FOUND");
    else if (f < 0 || u < 0) op1_toast("DBCOPY: COPY FAILED");
    else if (ls < 0) op1_toast("DBCOPY: FILE LIST FAILED");
    else { dc_kb(text, "DBCOPY: DONE ", f + u); op1_toast(text); }
}

const op1_feature_t FEATURE_dbcopy = { .api = OP1_FEATURE_API, .priority = 1000, .name = DC_NAME, .event = dc_event };
