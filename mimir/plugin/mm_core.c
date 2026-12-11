/* Mimir's logic, apart from the OP-1 (see mm_core.h).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "mm_core.h"

/* ---- text ---- */
int mm_len(const char *s) { int n = 0; while (n < MM_PATH && s[n]) n++; return n; }
char *mm_put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
char *mm_dec(char *d, uint32_t v)
{
    char t[12];
    int k = 0;
    do { t[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (k) *d++ = t[--k];
    *d = 0;
    return d;
}
char *mm_hex(char *d, uint32_t v)
{
    for (int i = 0; i < 8; i++) *d++ = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15u];
    *d = 0;
    return d;
}
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static const char *base(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }

/* ---- CRC-32 (zlib's, reflected 0xEDB88320), a nibble at a time: a 64-byte table ---- */
static const uint32_t crc_nib[16] = {
    0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
    0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
};
uint32_t mm_crc32(uint32_t crc, const void *data, uint32_t len)
{
    const uint8_t *p = data;
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ crc_nib[crc & 15u];
        crc = (crc >> 4) ^ crc_nib[crc & 15u];
    }
    return ~crc;
}

/* ---- the selection ---- */
const char *mm_excluded(const char *path, int dir)
{
    const char *b = base(path);
    if (!dir && same(b, "tape_c.raw")) return "a tape image: its tracks come off in disk mode";
    if (dir && same(path, "/yaffs2/user/kn_undo")) return "undo history of tape edits";
    if (dir && same(path, "/yaffs2/user/disk/mimir")) return "this backup";
    if (dir && same(b, "lost+found")) return "the file system's own";
    return 0;
}

/* ---- the walk ---- */
static uint32_t hash(const char *s)                       /* FNV-1a */
{
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h ? h : 1;                                    /* 0 means "nothing before" */
}

void mm_walk_start(mm_walk *w, const char *const *roots, int filter)
{
    w->roots = roots;
    w->root = 0;
    w->filter = filter;
    w->depth = -1;
    w->path[0] = 0;
}

static int note(mm_walk *w, const char *what) { w->kind = MM_NOTE; w->note = what; w->mode = w->size = 0; return 1; }

/* w->path names an entry that exists (or not): fill kind, mode, size, note */
static int entry(mm_walk *w, const mm_io *io)
{
    uint32_t mode = 0, size = 0;
    if (io->stat(w->path, &mode, &size)) return note(w, "could not be read (stat failed)");
    w->mode = mode;
    w->size = size;
    w->note = 0;
    w->kind = (mode & 0xF000u) == 0x4000u ? MM_DIR : (mode & 0xF000u) == 0x8000u ? MM_FILE : MM_OTHER;
    if (w->filter == MM_BACKUP) {
        if (w->kind == MM_DIR || w->kind == MM_FILE) w->note = mm_excluded(w->path, w->kind == MM_DIR);
        if (!w->note && w->kind == MM_FILE && size > MM_BIG) w->note = "larger than 64 MB";
        if (!w->note && w->kind == MM_OTHER) w->note = "not a file or a folder";
    }
    return 1;
}

static void enter(mm_walk *w)                              /* into the folder w->path names */
{
    if (w->depth >= MM_DEPTH) { if (!w->note) w->note = "not walked into: too deep"; return; }
    w->depth++;
    w->len[w->depth] = mm_len(w->path);
    w->idx[w->depth] = 0;
    w->last[w->depth] = 0;
}

static void leave(mm_walk *w)                              /* the path is cut back at the next call */
{
    w->depth--;
    if (w->depth < 0) w->root++;
}

int mm_walk_next(mm_walk *w, const mm_io *io)
{
    for (;;) {
        if (w->depth < 0) {                              /* the next root */
            const char *r = w->roots[w->root];
            if (!r) return 0;
            mm_put(w->path, r);
            if (io->stat(w->path, &w->mode, &w->size)) { w->root++; return note(w, "not on this OP-1"); }
            entry(w, io);
            if (w->kind == MM_DIR && !w->note) enter(w);
            else w->root++;
            return 1;
        }
        int d = w->depth, pl = w->len[d];
        w->path[pl] = 0;
        void *dir = io->opendir(w->path);
        if (!dir) { leave(w); return note(w, "could not be opened"); }
        const char *s = 0;
        uint32_t before = 0;
        for (int i = 0; i <= w->idx[d]; i++) {
            if (i) before = hash(s);
            if (!(s = io->readdir(dir))) break;
        }
        if (w->idx[d] && before != w->last[d]) {         /* something was added or removed while it was walked */
            w->last[d] = before;
            io->closedir(dir);
            return note(w, "the folder changed while it was walked: an entry may be missing or listed twice");
        }
        if (!s) { io->closedir(dir); leave(w); continue; }
        w->idx[d]++;
        w->last[d] = hash(s);
        if (s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2]))) { io->closedir(dir); continue; }
        int k = mm_len(s);
        if (pl + 1 + k >= MM_PATH) {
            io->closedir(dir);
            return note(w, "a name here is too long for the path; left out");
        }
        w->path[pl] = '/';
        for (int i = 0; i <= k; i++) w->path[pl + 1 + i] = s[i];
        io->closedir(dir);                               /* closed before anything else touches the file system */
        entry(w, io);
        if (w->kind == MM_DIR && !w->note) enter(w);
        return 1;
    }
}

/* ---- tar ---- */
uint32_t mm_tar_member(uint32_t size) { return MM_BLOCK + ((size + MM_BLOCK - 1) & ~(uint32_t)(MM_BLOCK - 1)); }

static void octal(uint8_t *f, int width, uint32_t v)       /* width - 1 digits and a NUL */
{
    f[width - 1] = 0;
    for (int i = width - 2; i >= 0; i--) { f[i] = (uint8_t)('0' + (v & 7u)); v >>= 3; }
}

int mm_tar_header(uint8_t *h, const char *path, uint32_t mode, uint32_t size, char type)
{
    for (int i = 0; i < MM_BLOCK; i++) h[i] = 0;
    while (*path == '/') path++;
    int n = mm_len(path), full = n + (type == '5');      /* a folder's name ends in "/" */
    int cut = -1;                                        /* the "/" between prefix and name */
    if (full > 100) {
        for (int i = n - 1; i > 0; i--)
            if (path[i] == '/' && i <= 155 && full - i - 1 <= 100) { cut = i; break; }
        if (cut < 0) return -1;
    }
    const char *name = cut < 0 ? path : path + cut + 1;
    int nl = cut < 0 ? n : n - cut - 1;
    for (int i = 0; i < nl; i++) h[i] = (uint8_t)name[i];
    if (type == '5') h[nl] = '/';
    for (int i = 0; i < cut; i++) h[345 + i] = (uint8_t)path[i];
    mode &= 0777u;
    if (!mode) mode = type == '5' ? 0755u : 0644u;
    octal(h + 100, 8, mode);
    octal(h + 108, 8, 0);
    octal(h + 116, 8, 0);
    octal(h + 124, 12, type == '5' ? 0 : size);
    octal(h + 136, 12, 0);                               /* no time: the flash's clock isn't trusted */
    h[156] = (uint8_t)type;
    mm_put((char *)h + 257, "ustar");
    h[263] = '0'; h[264] = '0';
    mm_put((char *)h + 265, "op1");
    mm_put((char *)h + 297, "op1");
    for (int i = 148; i < 156; i++) h[i] = ' ';
    uint32_t sum = 0;
    for (int i = 0; i < MM_BLOCK; i++) sum += h[i];
    octal(h + 148, 7, sum);
    h[155] = ' ';
    return 0;
}

/* ---- manifest.txt's closing line ---- */
#define DONE_HEAD "# complete: backup.tar "
int mm_complete_size(const char *text, int len, uint32_t *size)
{
    const char *k = DONE_HEAD;
    int kl = mm_len(k);
    for (int i = len - kl; i >= 0; i--) {
        int j = 0;
        while (j < kl && text[i + j] == k[j]) j++;
        if (j < kl) continue;
        uint32_t v = 0;
        int p = i + kl, digits = 0;
        while (p < len && text[p] >= '0' && text[p] <= '9' && digits < 10) { v = v * 10u + (uint32_t)(text[p] - '0'); p++; digits++; }
        if (!digits || p + 6 > len || text[p] != ' ' || text[p + 1] != 'b') return -1;
        *size = v;
        return 0;
    }
    return -1;
}

/* ---- the backup ---- */
static const uint8_t zeros[MM_BLOCK];

static int out(mm_backup *b, const mm_io *io, const void *p, int n)
{
    if (io->write(b->tar, p, n) != n) { b->why = "writing backup.tar failed (is the flash full?)"; return -1; }
    b->tar_bytes += (uint32_t)n;
    b->tar_crc = mm_crc32(b->tar_crc, p, (uint32_t)n);
    return 0;
}

static int line(mm_backup *b, const mm_io *io, const char *kind, const char *size, const char *crc, const char *path,
                const char *why, int folder)
{
    char *d = mm_put(mm_put(mm_put(mm_put(mm_put(mm_put(b->line, kind), "\t"), size), "\t"), crc), "\t");
    d = mm_put(d, path);
    if (folder) d = mm_put(d, "/");
    if (why) d = mm_put(mm_put(d, "\t"), why);
    d = mm_put(d, "\n");
    int n = (int)(d - b->line);
    if (io->write(b->man, b->line, n) != n) { b->why = "writing manifest.txt failed (is the flash full?)"; return -1; }
    return 0;
}

void mm_backup_start(mm_backup *b, const char *const *roots, int tar, int man, uint8_t *buf)
{
    mm_walk_start(&b->walk, roots, MM_BACKUP);
    b->tar = tar;
    b->man = man;
    b->src = -1;
    b->left = b->crc = b->got = 0;
    b->tar_bytes = b->tar_crc = 0;
    b->files = b->dirs = b->skipped = b->notes = b->short_files = b->data_bytes = 0;
    b->why = 0;
    b->buf = buf;
    b->started = 0;
}

static int head(mm_backup *b, const mm_io *io)            /* the manifest's first lines */
{
    const char *t = "# Mimir backup manifest. kind, size in bytes, CRC-32 of the bytes in backup.tar, path on the OP-1,"
                    " note; tab separated.\n# Paths in backup.tar are the same without the leading /.\n";
    int n = 0;
    while (t[n]) n++;
    if (io->write(b->man, t, n) != n) { b->why = "writing manifest.txt failed (is the flash full?)"; return -1; }
    return 0;
}

/* the file being copied is all in the tar: pad it, close it, its manifest line */
static int finish_file(mm_backup *b, const mm_io *io)
{
    const char *why = 0;
    if (b->got < b->walk.size) { why = "shrank while it was copied: the rest is zeros"; b->short_files++; }
    else if (io->read(b->src, b->buf, 1) > 0) { why = "grew while it was copied: only the first part is here"; b->short_files++; }
    io->close(b->src);
    b->src = -1;
    uint32_t pad = (MM_BLOCK - (b->walk.size & (MM_BLOCK - 1))) & (MM_BLOCK - 1);
    if (pad && out(b, io, zeros, (int)pad)) return -1;
    char sz[12], crc[9];
    mm_dec(sz, b->walk.size);
    mm_hex(crc, b->crc);
    b->files++;
    b->data_bytes += b->walk.size;
    return line(b, io, "file", sz, crc, b->walk.path, why, 0);
}

int mm_backup_step(mm_backup *b, const mm_io *io, int chunks)
{
    if (b->why) return MM_FAIL;
    if (!b->started) {
        b->started = 1;
        if (head(b, io)) return MM_FAIL;
    }
    while (chunks-- > 0) {
        if (b->src >= 0) {                               /* copying a file */
            uint32_t n = b->left < MM_CHUNK ? b->left : MM_CHUNK;
            int r = io->read(b->src, b->buf, (int)n);
            if (r < 0) r = 0;
            for (uint32_t i = (uint32_t)r; i < n; i++) b->buf[i] = 0;   /* a file that shrank: zeros, size kept */
            b->got += (uint32_t)r;
            b->crc = mm_crc32(b->crc, b->buf, n);
            if (out(b, io, b->buf, (int)n)) return MM_FAIL;
            b->left -= n;
            if (!b->left && finish_file(b, io)) return MM_FAIL;
            continue;
        }
        mm_walk *w = &b->walk;
        if (!mm_walk_next(w, io)) {                      /* the end: two zero blocks, the closing line */
            if (out(b, io, zeros, MM_BLOCK) || out(b, io, zeros, MM_BLOCK)) return MM_FAIL;
            char *d = mm_put(b->line, DONE_HEAD);
            d = mm_put(mm_dec(d, b->tar_bytes), " bytes, crc32 ");
            d = mm_put(mm_hex(d, b->tar_crc), "\n");
            int n = (int)(d - b->line);
            if (io->write(b->man, b->line, n) != n) { b->why = "writing manifest.txt failed (is the flash full?)"; return MM_FAIL; }
            return MM_DONE;
        }
        char sz[12];
        mm_dec(sz, w->size);
        if (w->kind == MM_NOTE) {
            b->notes++;
            if (line(b, io, "note", "", "", w->path, w->note, 0)) return MM_FAIL;
            continue;
        }
        if (w->note) {
            b->skipped++;
            if (line(b, io, "skip", w->kind == MM_FILE ? sz : "", "", w->path, w->note, w->kind == MM_DIR)) return MM_FAIL;
            continue;
        }
        uint8_t *h = b->buf;
        if (mm_tar_header(h, w->path, w->mode, w->size, w->kind == MM_DIR ? '5' : '0')) {
            b->skipped++;
            if (line(b, io, "skip", w->kind == MM_FILE ? sz : "", "", w->path, "the path is too long for a tar header", w->kind == MM_DIR)) return MM_FAIL;
            continue;
        }
        if (w->kind == MM_DIR) {
            if (out(b, io, h, MM_BLOCK)) return MM_FAIL;
            b->dirs++;
            if (line(b, io, "dir", "", "", w->path, 0, 1)) return MM_FAIL;
            continue;
        }
        int fd = io->open(w->path);
        if (fd < 0) {
            b->skipped++;
            if (line(b, io, "skip", sz, "", w->path, "could not be opened", 0)) return MM_FAIL;
            continue;
        }
        if (out(b, io, h, MM_BLOCK)) { io->close(fd); return MM_FAIL; }
        b->src = fd;
        b->left = w->size;
        b->crc = 0;
        b->got = 0;
        if (!b->left && finish_file(b, io)) return MM_FAIL;
    }
    return MM_RUN;
}

void mm_backup_abort(mm_backup *b, const mm_io *io)
{
    if (b->src >= 0) io->close(b->src);
    b->src = -1;
}

uint32_t mm_backup_estimate(const char *const *roots, const mm_io *io, uint32_t *files)
{
    static mm_walk w;                                    /* 300 bytes: not on the stack */
    uint32_t total = 2 * MM_BLOCK, n = 0;
    mm_walk_start(&w, roots, MM_BACKUP);
    while (mm_walk_next(&w, io)) {
        if (w.kind == MM_NOTE || w.note) continue;
        if (w.kind == MM_DIR) total += MM_BLOCK;
        else if (w.kind == MM_FILE) { total += mm_tar_member(w.size); n++; }
    }
    if (files) *files = n;
    return total;
}
