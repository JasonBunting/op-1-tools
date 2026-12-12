/* Host test of Mimir's walk, tar writer, CRC-32 and manifest, over a made-up flash.
 *   gcc -Wall -Wextra -I mimir/plugin mimir/plugin/test/host_test.c mimir/plugin/mm_core.c -o /tmp/mm_test && /tmp/mm_test /tmp/mm_out
 * It writes /tmp/mm_out.tar and /tmp/mm_out.txt; mimir/verify.py checks them as it checks a real backup:
 *   python3 mimir/verify.py /tmp/mm_out.tar /tmp/mm_out.txt
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mm_core.h"

static int failures;
static void check(const char *what, long got, long want)
{
    if (got != want) { printf("FAIL: %s: got %ld, want %ld\n", what, got, want); failures++; }
}
static void check_has(const char *what, const char *text, const char *part)
{
    if (!strstr(text, part)) { printf("FAIL: %s: lacks \"%s\"\n", what, part); failures++; }
}
static void check_lacks(const char *what, const char *text, const char *part)
{
    if (strstr(text, part)) { printf("FAIL: %s: has \"%s\"\n", what, part); failures++; }
}

/* ---- a made-up flash: a flat list of paths, children in the order they were added ---- */
#define NODES 128
typedef struct { char path[300]; uint32_t mode, size; uint8_t *data; int gone; } node;
static node fs[NODES];
static int n_nodes;
static node *add(const char *path, uint32_t mode, uint32_t size)
{
    node *n = &fs[n_nodes++];
    snprintf(n->path, sizeof n->path, "%s", path);
    n->mode = mode;
    n->size = size;
    n->gone = 0;
    if (size) {
        n->data = malloc(size);
        for (uint32_t i = 0; i < size; i++) n->data[i] = (uint8_t)(i * 7u + (uint32_t)strlen(path));
    } else n->data = 0;
    return n;
}
static node *find(const char *path)
{
    for (int i = 0; i < n_nodes; i++) if (!fs[i].gone && !strcmp(fs[i].path, path)) return &fs[i];
    return 0;
}
static void dir(const char *p) { add(p, 0x41FF, 2048); }
static void file(const char *p, uint32_t size) { add(p, 0x8180, size); }

typedef struct { char path[300]; int at, dots; } fdir;
static int open_dirs, open_files, opens;
static void *(*on_opendir)(const char *);              /* a hook to change the flash mid-walk */
static void *f_opendir(const char *path)
{
    node *n = find(path);
    if (!n || (n->mode & 0xF000) != 0x4000) return 0;
    if (on_opendir) on_opendir(path);
    fdir *d = calloc(1, sizeof *d);
    snprintf(d->path, sizeof d->path, "%s", path);
    open_dirs++;
    return d;
}
static const char *f_readdir(void *p)
{
    fdir *d = p;
    if (d->dots < 2) return d->dots++ ? ".." : ".";       /* as some file systems give them */
    size_t pl = strlen(d->path);
    for (int i = d->at; i < n_nodes; i++) {
        node *n = &fs[i];
        if (n->gone || strncmp(n->path, d->path, pl) || n->path[pl] != '/' || strchr(n->path + pl + 1, '/')) continue;
        d->at = i + 1;
        return n->path + pl + 1;
    }
    d->at = n_nodes;
    return 0;
}
static void f_closedir(void *p) { free(p); open_dirs--; }
static int f_stat(const char *path, uint32_t *mode, uint32_t *size)
{
    node *n = find(path);
    if (!n) return -1;
    *mode = n->mode;
    *size = n->size;
    return 0;
}
typedef struct { node *n; uint32_t at; } ffile;
static ffile files_open[8];
static int shrink_to = -1, grow_by = 0;                  /* the next file opened shrinks / grows while it's read */
static int f_open(const char *path)
{
    node *n = find(path);
    if (!n || (n->mode & 0xF000) != 0x8000) return -1;
    for (int i = 0; i < 8; i++) if (!files_open[i].n) {
        files_open[i].n = n;
        files_open[i].at = 0;
        open_files++;
        opens++;
        if (shrink_to >= 0) { n->size = (uint32_t)shrink_to; shrink_to = -1; }
        if (grow_by) { n->data = realloc(n->data, n->size + grow_by); memset(n->data + n->size, 9, grow_by); n->size += grow_by; grow_by = 0; }
        return 100 + i;
    }
    return -1;
}
static int f_read(int fd, void *dst, int len)
{
    ffile *f = &files_open[fd - 100];
    uint32_t left = f->n->size - f->at;
    if ((uint32_t)len > left) len = (int)left;
    memcpy(dst, f->n->data + f->at, (size_t)len);
    f->at += (uint32_t)len;
    return len;
}
static void f_close(int fd) { files_open[fd - 100].n = 0; open_files--; }

/* outputs: 1 the tar, 2 the manifest */
static uint8_t *tar_buf; static uint32_t tar_len, tar_cap, tar_fail_at = 0xFFFFFFFFu;
static char man_buf[65536]; static uint32_t man_len;
static int f_write(int out, const void *src, int len)
{
    if (out == 1) {
        if (tar_len + (uint32_t)len > tar_fail_at) return -1;
        if (tar_len + (uint32_t)len > tar_cap) { tar_cap = (tar_len + (uint32_t)len) * 2; tar_buf = realloc(tar_buf, tar_cap); }
        memcpy(tar_buf + tar_len, src, (size_t)len);
        tar_len += (uint32_t)len;
        return len;
    }
    if (man_len + (uint32_t)len >= sizeof man_buf) return -1;
    memcpy(man_buf + man_len, src, (size_t)len);
    man_len += (uint32_t)len;
    man_buf[man_len] = 0;
    return len;
}
static const mm_io io = { f_opendir, f_readdir, f_closedir, f_stat, f_open, f_read, f_close, f_write };

static const char *const roots[] = {
    "/yaffs2/user", "/yaffs2/plugins", "/yaffs2/opus", "/yaffs2/mod",
    "/yaffs2/content/op1_factory.db", "/yaffs2/content/kerntable.db", 0,
};

static void flash(void)
{
    for (int i = 0; i < n_nodes; i++) free(fs[i].data);
    n_nodes = 0;
    dir("/yaffs2");
    dir("/yaffs2/content");
    file("/yaffs2/content/op1_factory.db", 134144);
    file("/yaffs2/content/kerntable.db", 4096);
    file("/yaffs2/OP1_vdk.ldr", 3000);
    dir("/yaffs2/user");
    file("/yaffs2/user/op1.db", 372736);
    file("/yaffs2/user/op1.db-journal", 0);
    file("/yaffs2/user/tape.db", 4096);
    file("/yaffs2/user/tape_c.raw", 402653184u);
    dir("/yaffs2/user/tape2");
    file("/yaffs2/user/tape2/tape.db", 4096);
    file("/yaffs2/user/tape2/ready", 1);
    fs[n_nodes - 1].size = 1;
    file("/yaffs2/user/tape2/tape_c.raw", 402653184u);
    dir("/yaffs2/user/kn_undo");
    file("/yaffs2/user/kn_undo/s019.dat", 983100);
    dir("/yaffs2/user/disk");
    dir("/yaffs2/user/disk/mimir");
    file("/yaffs2/user/disk/mimir/backup.tar", 1000);
    dir("/yaffs2/user/disk/sleipnir");
    file("/yaffs2/user/disk/sleipnir/shortcuts.txt", 943);
    dir("/yaffs2/user/audio");
    dir("/yaffs2/user/audio/synth");
    file("/yaffs2/user/audio/synth/synth_7.raw", 20001);
    dir("/yaffs2/user/audio/drum");                    /* an empty folder still comes back */
    dir("/yaffs2/user/hamr");
    file("/yaffs2/user/hamr/a-name-long-enough-that-the-whole-path-needs-the-ustar-prefix-field-to-fit-in-a-tar-header.hm", 300);
    dir("/yaffs2/plugins");
    file("/yaffs2/plugins/.boot", 0);
    file("/yaffs2/plugins/norn.knl", 144612);
    dir("/yaffs2/mod");
    dir("/yaffs2/mod/opus.chorus");
    file("/yaffs2/mod/opus.chorus/page.svg", 17640);
    dir("/yaffs2/lost+found");
}

static int run(int chunks, int max_steps)
{
    static mm_backup b;
    static uint8_t buf[MM_CHUNK];
    tar_len = man_len = 0;
    mm_backup_start(&b, roots, 1, 2, buf);
    int r = MM_RUN, steps = 0;
    while (r == MM_RUN && steps++ < max_steps) r = mm_backup_step(&b, &io, chunks);
    return r;
}

static int drop_count;                                  /* op1.db is deleted at the 4th look into /yaffs2/user */
static void *drop(const char *path)
{
    if (!strcmp(path, "/yaffs2/user") && ++drop_count == 4) find("/yaffs2/user/op1.db")->gone = 1;
    return 0;
}

static uint32_t oct(const uint8_t *f, int n) { uint32_t v = 0; for (int i = 0; i < n && f[i] >= '0' && f[i] <= '7'; i++) v = v * 8 + (f[i] - '0'); return v; }

/* walk the tar: every header's checksum, and each file's bytes against the flash -> members */
static int read_tar(void)
{
    uint32_t at = 0;
    int members = 0, zero_blocks = 0;
    while (at + 512 <= tar_len) {
        const uint8_t *h = tar_buf + at;
        int z = 1;
        for (int i = 0; i < 512; i++) if (h[i]) { z = 0; break; }
        if (z) { zero_blocks++; at += 512; continue; }
        check("data after the end blocks", zero_blocks, 0);
        uint32_t sum = 0;
        for (int i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? ' ' : h[i];
        check("header checksum", oct(h + 148, 8), sum);
        check_has("ustar magic", (const char *)h + 257, "ustar");
        char name[300];
        if (h[345]) snprintf(name, sizeof name, "/%.155s/%.100s", h + 345, h);
        else snprintf(name, sizeof name, "/%.100s", h);
        uint32_t size = oct(h + 124, 12);
        if (h[156] == '0') {
            node *n = find(name);
            if (!n) { printf("FAIL: tar member %s isn't on the flash\n", name); failures++; }
            else {
                check(name, size, n->size);
                if (n->size && memcmp(tar_buf + at + 512, n->data, n->size)) { printf("FAIL: %s: bytes differ\n", name); failures++; }
            }
        }
        members++;
        at += mm_tar_member(size);
    }
    check("two zero blocks at the end", zero_blocks, 2);
    check("tar ends on a block", (long)(tar_len % 512), 0);
    return members;
}

int main(int argc, char **argv)
{
    check("crc32 of 123456789", (long)mm_crc32(0, "123456789", 9), (long)0xCBF43926u);
    check("crc32 in two parts", (long)mm_crc32(mm_crc32(0, "1234", 4), "56789", 5), (long)0xCBF43926u);
    check("crc32 of nothing", (long)mm_crc32(0, "", 0), 0);

    check("tape image left out", !!mm_excluded("/yaffs2/user/tape3/tape_c.raw", 0), 1);
    check("a folder named tape_c.raw isn't", !!mm_excluded("/yaffs2/user/tape_c.raw", 1), 0);
    check("kn_undo left out", !!mm_excluded("/yaffs2/user/kn_undo", 1), 1);
    check("the backup's own folder left out", !!mm_excluded("/yaffs2/user/disk/mimir", 1), 1);
    check("another disk folder kept", !!mm_excluded("/yaffs2/user/disk/sleipnir", 1), 0);
    check("op1.db kept", !!mm_excluded("/yaffs2/user/op1.db", 0), 0);

    uint8_t h[512];
    check("short path fits", mm_tar_header(h, "/yaffs2/user/op1.db", 0x8180, 5, '0'), 0);
    check_has("name without the leading /", (const char *)h, "yaffs2/user/op1.db");
    check("size field", oct(h + 124, 12), 5);
    char longp[260];
    memset(longp, 'a', 255); longp[0] = '/'; longp[255] = 0;
    check("a 254-character name with no / can't be split", mm_tar_header(h, longp, 0x8180, 5, '0'), -1);

    uint32_t sz = 0;
    const char *done = "file\t1\t0\t/a\n# complete: backup.tar 1234567 bytes, crc32 0badf00d\n";
    check("closing line found", mm_complete_size(done, (int)strlen(done), &sz), 0);
    check("closing line size", sz, 1234567);
    check("no closing line", mm_complete_size("file\t1\t0\t/a\n", 10, &sz), -1);
    check("cut closing line", mm_complete_size("# complete: backup.tar 12", 25, &sz), -1);

    /* the whole backup, a chunk a step (the device's pace) and 1000 chunks a step: the same bytes */
    flash();
    uint32_t nfiles = 0, est = mm_backup_estimate(roots, &io, &nfiles);
    check("run, a chunk a step", run(1, 100000), MM_DONE);
    check("estimate is the tar's size", est, tar_len);
    uint32_t small_len = tar_len, small_crc = mm_crc32(0, tar_buf, tar_len);
    check("run, many chunks a step", run(1000, 100000), MM_DONE);
    check("same tar either way", tar_len, small_len);
    check("same bytes either way", mm_crc32(0, tar_buf, tar_len), small_crc);
    check("no folder left open", open_dirs, 0);
    check("no file left open", open_files, 0);
    int members = read_tar();
    check("files counted by the estimate", nfiles, 13);
    check("members: 13 files and 11 folders", members, 24);

    check_has("op1.db listed", man_buf, "file\t372736\t");
    check_has("empty journal listed", man_buf, "file\t0\t00000000\t/yaffs2/user/op1.db-journal\n");
    check_has("folder listed", man_buf, "dir\t\t\t/yaffs2/user/audio/drum/\n");
    check_has("tape image skipped", man_buf, "skip\t402653184\t\t/yaffs2/user/tape_c.raw\ta tape image");
    check_has("second tape image skipped", man_buf, "/yaffs2/user/tape2/tape_c.raw\ta tape image");
    check_has("second tape's db kept", man_buf, "file\t4096\t");
    check_has("kn_undo skipped", man_buf, "skip\t\t\t/yaffs2/user/kn_undo/\tundo history");
    check_has("own folder skipped", man_buf, "/yaffs2/user/disk/mimir/\tthis backup");
    check_lacks("nothing from the own folder", man_buf, "/yaffs2/user/disk/mimir/backup.tar");
    check_has("opus isn't on this flash", man_buf, "note\t\t\t/yaffs2/opus\tnot on this OP-1");
    check_has("factory db as a reference copy", man_buf, "/yaffs2/content/op1_factory.db\n");
    check_lacks("nothing outside the roots", man_buf, "OP1_vdk");
    check_lacks("no lost+found", man_buf, "lost+found");
    check_lacks("no dot entries", man_buf, "/.\n/");
    check_lacks("no dot-dot entries", man_buf, "/..");
    char want[120];
    snprintf(want, sizeof want, "# complete: backup.tar %u bytes, crc32 %08x\n", tar_len, mm_crc32(0, tar_buf, tar_len));
    check_has("closing line", man_buf, want);
    check("closing line read back", mm_complete_size(man_buf, (int)man_len, &sz), 0);
    check("its size", sz, tar_len);
    {   /* each file's CRC in the manifest matches its bytes */
        const char *p = strstr(man_buf, "\t/yaffs2/user/op1.db\n");
        node *n = find("/yaffs2/user/op1.db");
        char crc[9];
        snprintf(crc, sizeof crc, "%08x", mm_crc32(0, n->data, n->size));
        check("op1.db's crc in the manifest", p && !strncmp(p - 8, crc, 8), 1);
    }
    if (argc > 1) {                                       /* for verify.py */
        char path[400];
        snprintf(path, sizeof path, "%s.tar", argv[1]);
        FILE *f = fopen(path, "wb"); fwrite(tar_buf, 1, tar_len, f); fclose(f);
        snprintf(path, sizeof path, "%s.txt", argv[1]);
        f = fopen(path, "wb"); fwrite(man_buf, 1, man_len, f); fclose(f);
    }

    /* the walk over everything, for files.txt: tape images and the backup's own folder listed too */
    {
        static mm_walk w;
        static const char *const all[] = { "/yaffs2", 0 };
        int seen_tape = 0, seen_own = 0, n = 0;
        mm_walk_start(&w, all, MM_ALL);
        while (mm_walk_next(&w, &io)) {
            n++;
            if (!strcmp(w.path, "/yaffs2/user/tape_c.raw")) seen_tape = !w.note;
            if (!strcmp(w.path, "/yaffs2/user/disk/mimir/backup.tar")) seen_own = 1;
        }
        check("files.txt walk lists the tape image", seen_tape, 1);
        check("files.txt walk lists the backup's folder", seen_own, 1);
        check("files.txt walk: every node", n, n_nodes);
        check("no folder left open after the full walk", open_dirs, 0);
    }

    /* a file that shrinks while it's copied: zeros, size kept, noted */
    flash();
    shrink_to = 0;                                        /* the first file opened: op1.db */
    check("shrinking run", run(4, 100000), MM_DONE);
    check_has("shrink noted", man_buf, "/yaffs2/user/op1.db\tshrank while it was copied");
    {
        uint32_t s2 = 0; mm_complete_size(man_buf, (int)man_len, &s2);
        check("tar size still matches the closing line", s2, tar_len);
    }
    /* and one that grows */
    flash();
    grow_by = 100;
    check("growing run", run(4, 100000), MM_DONE);
    check_has("growth noted", man_buf, "/yaffs2/user/op1.db\tgrew while it was copied");

    /* a full flash: fails, says why, no handle left open */
    flash();
    tar_fail_at = 200000;
    {
        static mm_backup b;
        static uint8_t buf[MM_CHUNK];
        tar_len = man_len = 0;
        mm_backup_start(&b, roots, 1, 2, buf);
        int r = MM_RUN;
        while (r == MM_RUN) r = mm_backup_step(&b, &io, 4);
        check("full flash fails", r, MM_FAIL);
        check_has("says why", b.why, "backup.tar failed");
        mm_backup_abort(&b, &io);
        check("no file left open after a failure", open_files, 0);
        check("a failed backup has no closing line", mm_complete_size(man_buf, (int)man_len, &sz), -1);
    }
    tar_fail_at = 0xFFFFFFFFu;

    /* a file removed from a folder while the folder is being walked: noted, nothing open, the run still ends */
    flash();
    {
        drop_count = 0;
        on_opendir = drop;
        check("run with a change mid-walk", run(4, 100000), MM_DONE);
        on_opendir = 0;
        check_has("change noted", man_buf, "note\t\t\t/yaffs2/user\tthe folder changed");
        check("no folder left open", open_dirs, 0);
    }

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
