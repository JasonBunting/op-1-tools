/* Mimir: a backup of what a firmware change can't put back, taken on the OP-1 and handed to the computer in disk mode.
 * Once, at boot, it writes backup.tar (POSIX tar), manifest.txt (every file with its size and CRC-32, and what was
 * left out and why) and files.txt (every name under /yaffs2) into its disk folder, /yaffs2/user/disk/mimir/; disk mode
 * copies them to plugins/mimir/ on the USB disk. What goes in (mm_core.c, mm_excluded):
 *   everything under /yaffs2/user (op1.db and tape.db with their journals, the sounds in user/audio, each tape's
 *   tape.db, plugin-owned files and folders), /yaffs2/plugins, /yaffs2/opus and /yaffs2/mod, and reference copies of
 *   /yaffs2/content/op1_factory.db and kerntable.db;
 *   but not the tape images (tape_c.raw: disk mode gives their tracks), user/kn_undo, this folder, lost+found.
 * The backup is kept: later boots take a new one only when backup.tar is gone from the flash (delete it from
 * plugins/mimir/ on the computer) or never finished. An empty clear.tar put in the folder deletes the backup and
 * keeps Mimir idle while it's there (before removing the plugin). Nothing else comes back from the computer: the
 * folder takes only ".tar" files of at most 1 byte, so a deleted backup.tar and an empty clear.tar are the only
 * changes that reach the OP-1.
 * It reads the flash and writes only into its own folder. The copy runs a few chunks a main-loop pass, so the OP-1
 * keeps working; it stops (and starts again at the next boot) if disk mode starts first.
 * Memory: about 10 KB, all in this file's own .bss (the arena counts it when it's sized); no op1_alloc.
 * Needs our local core (op1_disk_folder, 3.3.2-vp15 or later).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "op1_feature.h"
#include "mm_core.h"

/* our core (kn_diskdir.c), not in the SDK the build reads */
typedef struct { const char *name, *ext; uint32_t max; void (*changed)(void); } op1_disk_folder_t;
int op1_disk_folder(const op1_disk_folder_t *f);

#define MM_NAME     "mimir"
#define MM_HOME     "/yaffs2/user/disk/mimir/"
#define MM_TAR      MM_HOME "backup.tar"
#define MM_MAN      MM_HOME "manifest.txt"
#define MM_LIST     MM_HOME "files.txt"
#define MM_FAILED   MM_HOME "failed.txt"
#define MM_CLEAR    MM_HOME "clear.tar"           /* an empty file put there on the computer: no backup, none taken */
#define MM_PER_PASS 2                     /* chunks (or walk entries) a main-loop pass: 16 KB */
#define MM_MARGIN   (8u << 20)            /* flash left free after the backup and its copy in the disk image */

/* R246's YAFFS calls (as kennel/kn_diskdir.c uses them): op1_file_* reach only /yaffs2/user/, and the backup also
 * reads /yaffs2/plugins, opus, mod and content. Read only. */
#define Y_OPEN     ((int (*)(const char *, int, int))0x01A997F4)
#define Y_CLOSE    ((int (*)(int))0x01A99908)
#define Y_READ     ((int (*)(int, void *, int))0x01A99C90)
#define Y_OPENDIR  ((void *(*)(const char *))0x01A9B450)
#define Y_READDIR  ((const uint8_t *(*)(void *))0x01A9B648)  /* yaffs_dirent: d_name at +11 */
#define Y_CLOSEDIR ((int (*)(void *))0x01A9B74C)
#define Y_STAT     ((int (*)(const char *, void *))0x01A9A69C) /* mode at +0x08 (S_IFDIR 0x4000, S_IFREG 0x8000, as
                                                              * dbcopy 0.4.0's files.txt showed), size at +0x1C */
#define Y_FREE     ((int (*)(const char *))0x01A9B1C0)       /* yaffs_free_space, bytes (kn_storage.c) */

static void *y_opendir(const char *p) { return Y_OPENDIR(p); }
static const char *y_readdir(void *d) { const uint8_t *e = Y_READDIR(d); return e ? (const char *)e + 11 : 0; }
static void y_closedir(void *d) { Y_CLOSEDIR(d); }
static int y_stat(const char *p, uint32_t *mode, uint32_t *size)
{
    static uint32_t st[32];                                 /* 128 bytes: room to spare past the 0x48 on record */
    for (int i = 0; i < 32; i++) st[i] = 0;
    if (Y_STAT(p, st)) return -1;
    *mode = st[2];
    *size = st[7];
    return 0;
}
static int y_open(const char *p) { return Y_OPEN(p, 0, 0); }
static int y_read(int fd, void *d, int n) { return Y_READ(fd, d, n); }
static void y_close(int fd) { Y_CLOSE(fd); }
static int f_write(int fd, const void *s, int n) { return op1_file_write(fd, s, n); }
static const mm_io io = { y_opendir, y_readdir, y_closedir, y_stat, y_open, y_read, y_close, f_write };

static const char *const roots[] = {
    "/yaffs2/user", "/yaffs2/plugins", "/yaffs2/opus", "/yaffs2/mod",
    "/yaffs2/content/op1_factory.db", "/yaffs2/content/kerntable.db", 0,
};
static const char *const everything[] = { "/yaffs2", 0 };
static const op1_disk_folder_t folder = { MM_NAME, ".tar", 1, 0 };

enum { IDLE, BACKUP, LIST };
static int state = IDLE, tar = -1, man = -1, list = -1;
static mm_backup bk;
static uint8_t buf[MM_CHUNK] __attribute__((aligned(4)));
static char text[200];                                      /* toasts and failed.txt; the toast keeps the pointer */

static int out_open(const char *p) { return op1_file_open(p, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC); }
static void out_close(int *fd) { if (*fd >= 0) op1_file_close(*fd); *fd = -1; }

/* a finished backup is on the flash: manifest.txt's closing line, and backup.tar of the size it records */
static int kept(void)
{
    uint32_t mode, size, want;
    if (y_stat(MM_TAR, &mode, &size)) return 0;
    int fd = op1_file_open(MM_MAN, OP1_FILE_READ);
    if (fd < 0) return 0;
    int32_t end = op1_file_seek(fd, 0, 2);
    op1_file_seek(fd, end > 160 ? end - 160 : 0, 0);
    int n = op1_file_read(fd, buf, 160);
    op1_file_close(fd);
    return n > 0 && !mm_complete_size((const char *)buf, n, &want) && want == size;
}

static void failed(const char *why, uint32_t need, uint32_t free_)  /* failed.txt, and the toast */
{
    char *d = mm_put(mm_put(text, "Mimir: no backup was taken. "), why);
    if (need) { d = mm_put(mm_dec(mm_put(d, " Needed "), need >> 20), " MB free"); d = mm_put(mm_dec(mm_put(d, ", the flash has "), free_ >> 20), " MB."); }
    d = mm_put(d, "\r\n");
    int fd = out_open(MM_FAILED);
    if (fd >= 0) { op1_file_write(fd, text, (int)(d - text)); op1_file_close(fd); }
    op1_toast(need ? "MIMIR: NOT ENOUGH ROOM" : "MIMIR: FAILED, SEE FAILED.TXT");
}

static void stop(const char *why)                           /* a backup that can't finish: nothing half-done kept */
{
    mm_backup_abort(&bk, &io);
    out_close(&tar);
    out_close(&man);
    out_close(&list);
    if (state == BACKUP) { op1_file_unlink(MM_TAR); op1_file_unlink(MM_MAN); failed(why, 0, 0); }
    else op1_file_unlink(MM_LIST);                          /* the backup itself is whole: only the list is lost */
    state = IDLE;
}

static void start(void)
{
    uint32_t mode, size;
    if (!y_stat(MM_CLEAR, &mode, &size)) {                  /* the user is done with it: free the flash, stay idle */
        int had = !y_stat(MM_TAR, &mode, &size);
        op1_file_unlink(MM_TAR);
        op1_file_unlink(MM_MAN);
        op1_file_unlink(MM_LIST);
        op1_file_unlink(MM_FAILED);
        if (had) op1_toast("MIMIR: BACKUP CLEARED");
        return;
    }
    if (kept()) return;                                     /* quietly: the backup from an earlier boot stays */
    uint32_t files = 0, need = mm_backup_estimate(roots, &io, &files);
    need += files * 96u + 65536u;                           /* manifest.txt and files.txt */
    int fr = Y_FREE("/yaffs2");
    uint32_t free_ = fr > 0 ? (uint32_t)fr : 0;
    op1_file_unlink(MM_TAR);
    op1_file_unlink(MM_MAN);
    op1_file_unlink(MM_LIST);
    if (free_ < 2u * need + MM_MARGIN) { failed("The flash is too full for the backup and its copy in disk mode.", 2u * need + MM_MARGIN, free_); return; }
    op1_file_unlink(MM_FAILED);
    tar = out_open(MM_TAR);
    man = out_open(MM_MAN);
    if (tar < 0 || man < 0) { state = BACKUP; stop("Its files could not be created."); return; }
    mm_backup_start(&bk, roots, tar, man, buf);
    state = BACKUP;
    op1_toast("MIMIR: BACKING UP");
}

static void list_step(void)                                 /* files.txt: a few names a pass */
{
    mm_walk *w = &bk.walk;
    for (int i = 0; i < 2 * MM_PER_PASS; i++) {
        if (!mm_walk_next(w, &io)) {
            out_close(&list);
            state = IDLE;
            char *d = mm_put(text, "MIMIR: DONE ");
            mm_put(mm_dec(d, (bk.data_bytes + (1u << 20) - 1) >> 20), " MB");
            op1_toast(text);
            return;
        }
        char *d = mm_put(bk.line, w->path);
        if (w->kind == MM_DIR) d = mm_put(d, "/");
        if (w->kind == MM_NOTE) d = mm_put(mm_put(mm_put(d, "\t<"), w->note), ">");
        else { d = mm_put(mm_dec(mm_put(d, "\t"), w->size), "\t"); d = mm_hex(d, w->mode); }
        d = mm_put(d, "\n");
        int n = (int)(d - bk.line);
        if (op1_file_write(list, bk.line, n) != n) { stop(0); return; }
    }
}

static void service(void)
{
    if (state == BACKUP) {
        int r = mm_backup_step(&bk, &io, MM_PER_PASS);
        if (r == MM_FAIL) { stop(bk.why); return; }
        if (r == MM_DONE) {
            out_close(&tar);
            out_close(&man);
            list = out_open(MM_LIST);
            if (list < 0) { state = IDLE; op1_toast("MIMIR: DONE, NO FILE LIST"); return; }
            const char *t = "# Mimir: every name under /yaffs2. path, size in bytes, mode (hex), tab separated. A path"
                            " ending in / is a folder; lines in <...> are notes about what the list could not show.\n";
            int n = 0;
            while (t[n]) n++;
            op1_file_write(list, t, n);
            mm_walk_start(&bk.walk, everything, MM_ALL);
            state = LIST;
        }
    } else if (state == LIST) list_step();
}

static void mm_event(int id, int32_t arg)
{
    if (id == OP1_EV_BOOT_DONE) {
        if (op1_disk_folder(&folder)) { op1_toast("MIMIR: NO DISK FOLDER"); return; }
        start();
    } else if (id == OP1_EV_SERVICE) service();
    else if (id == OP1_EV_DISK && arg == 1 && state != IDLE)
        stop("Disk mode started before it finished. It starts again at the next boot.");
}

const op1_feature_t FEATURE_mimir = { .api = OP1_FEATURE_API, .priority = 1000, .name = MM_NAME, .event = mm_event };
