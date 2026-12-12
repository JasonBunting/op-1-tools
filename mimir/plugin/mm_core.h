/* Mimir's logic, apart from the OP-1: the walk over the flash, the tar writer, CRC-32 and the manifest. The device
 * glue (mimir.c) hands it R246's YAFFS calls through mm_io; the host test hands it a made-up file system.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef MM_CORE_H
#define MM_CORE_H
#include <stdint.h>

#define MM_PATH   256                     /* a whole path, with its terminator */
#define MM_DEPTH  10                      /* folders below a root that are walked into */
#define MM_CHUNK  8192                    /* bytes copied in one step */
#define MM_BIG    (64u << 20)             /* a single file larger than this is left out (a tape image by another name) */

/* the file system: read only, plus one output file the tar and the manifest go to */
typedef struct {
    void *(*opendir)(const char *path);
    const char *(*readdir)(void *dir);    /* the next name, or 0 at the end */
    void (*closedir)(void *dir);
    int (*stat)(const char *path, uint32_t *mode, uint32_t *size);   /* 0, or -1 */
    int (*open)(const char *path);        /* read only: a handle, or < 0 */
    int (*read)(int fd, void *dst, int len);
    void (*close)(int fd);
    int (*write)(int out, const void *src, int len);                 /* bytes written, or -1 */
} mm_io;

uint32_t mm_crc32(uint32_t crc, const void *data, uint32_t len);  /* start with 0; feed it the running value */

/* ---- the walk: resumable, one entry a call, no list of names kept (a folder is opened again for each entry) ---- */
#define MM_ALL     0                      /* files.txt: every name */
#define MM_BACKUP  1                      /* backup.tar: the selection rules in mm_excluded */

enum { MM_DIR = 1, MM_FILE, MM_OTHER, MM_NOTE };

typedef struct {
    char path[MM_PATH];                   /* the entry mm_walk_next returned */
    int kind;                             /* MM_DIR, MM_FILE, MM_OTHER (neither: the raw mode is in mode), MM_NOTE */
    uint32_t mode, size;
    const char *note;                     /* MM_NOTE: what the walk could not do at path. Any other kind: why the
                                           * entry is left out (MM_BACKUP's rules, too big, too deep), or 0 */
    /* private */
    const char *const *roots;
    int root, filter, depth, len[MM_DEPTH + 1];
    uint16_t idx[MM_DEPTH + 1];
    uint32_t last[MM_DEPTH + 1];          /* a hash of the name at idx - 1, to notice a folder that changed */
} mm_walk;

/* roots: full paths (a folder or a file), ending with 0 */
void mm_walk_start(mm_walk *w, const char *const *roots, int filter);
int mm_walk_next(mm_walk *w, const mm_io *io);  /* 1: an entry in w; 0: done */
const char *mm_excluded(const char *path, int dir);  /* MM_BACKUP: why the entry is left out, or 0 */

/* ---- tar (POSIX ustar) ---- */
#define MM_BLOCK 512
/* path without its leading "/" goes in the header; -> 0, or -1 when it can't be split into prefix and name */
int mm_tar_header(uint8_t *h, const char *path, uint32_t mode, uint32_t size, char type);
uint32_t mm_tar_member(uint32_t size);          /* the bytes a file of this size takes in the tar, header included */

/* ---- text helpers ---- */
char *mm_put(char *d, const char *s);           /* copies s, returns the end (a 0 written there) */
char *mm_dec(char *d, uint32_t v);
char *mm_hex(char *d, uint32_t v);              /* 8 digits */
int mm_len(const char *s);

/* the size recorded in manifest.txt's closing line "# complete: backup.tar <bytes> bytes, crc32 <hex>", found in
 * text (the manifest's end) -> 0 and *size, or -1 when the line isn't there (a backup that never finished) */
int mm_complete_size(const char *text, int len, uint32_t *size);

/* ---- the backup: tar and manifest, a step at a time ---- */
enum { MM_RUN, MM_DONE, MM_FAIL };

typedef struct {
    mm_walk walk;
    int tar, man;                         /* output handles (io->write) */
    int src;                              /* the file being copied, or -1 */
    uint32_t left, crc, got;              /* of that file: bytes still to put in the tar, its CRC, bytes read */
    uint32_t tar_bytes, tar_crc;          /* the whole tar so far */
    uint32_t files, dirs, skipped, notes, short_files, data_bytes;
    const char *why;                      /* MM_FAIL: what went wrong */
    int started;
    uint8_t *buf;                         /* MM_CHUNK bytes, from the caller */
    char line[MM_PATH + 96];
} mm_backup;

void mm_backup_start(mm_backup *b, const char *const *roots, int tar, int man, uint8_t *buf);
int mm_backup_step(mm_backup *b, const mm_io *io, int chunks);   /* MM_RUN, MM_DONE or MM_FAIL */
void mm_backup_abort(mm_backup *b, const mm_io *io);  /* after MM_FAIL, or to stop early: closes the file being read */

/* the size backup.tar will have, from a walk that only reads sizes (before anything is written) */
uint32_t mm_backup_estimate(const char *const *roots, const mm_io *io, uint32_t *files);

#endif
