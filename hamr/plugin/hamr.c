/* Hamr: blends two of your saved sampler sounds into one voice (the cycle blend of hm_dsp.h) and morphs between them
 * live. Everything happens on the OP-1: the main-loop service lists the saved sounds, analyses each the first time it
 * is picked (20 ms slices), keeps the analysis in /yaffs2/user/hamr/, and loads the pair for playback.
 *   blue   : BLEND, A 0% .. B 100%                        push: page 2, turn to pick sound A from the saved ones
 *   green  : (position: later)                            push: page 2, turn to pick sound B
 *   white  : SPEED, 0 (frozen) .. 1x .. 2x
 *   orange : (at the end: later; 0.1 stops at the end)
 * Keys play at their pitch; C4 is the blend of the two sounds' own pitches, which move as recorded.
 * Needs a core with op1_dir_list (our local core, 2026-12-02; an older one leaves the file out: unknown import).
 * Hundekraft 3.3.2. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE
 * and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the core exports no memcpy / memset */
#include "op1_plugin.h"
#include "op1_synth.h"
#include "op1_feature.h"
#include "hm_dsp.h"

#define HM_VERSION "0.1.0"
int op1_dir_list(const char *dir, char *out, int max, int width);   /* our core's kn_files.c */

OP1_BIGBUF(hm_buf, 400 * 1024, 512 * 1024);

#define NAME_W     48                                    /* "folder/name" */
#define LIST_MAX   128
#define FOLDER_MAX 24
#define FILE_MAX   96
#define ROOT       "/yaffs2/user/audio/preset_synth"
#define CACHE_DIR  "/yaffs2/user/hamr"
#define TAB_BYTES  (HM_NFR * HM_MIP * 2)                 /* 131,040: one source's tables */
#define RAW_BYTES  (HM_LEN * 2)                          /* 264,600: the first 3 s of a sound, while analysing */
#define WORK_OFF   RAW_BYTES                             /* the tables being made, after it */
#define BUF_NEED   (WORK_OFF + TAB_BYTES)                /* 395,640 */
#define CHUNK      16384
#define FP_BYTES   32768                                 /* a sound's fingerprint: its size and its first 32 KB */
#define MAGIC      0x31524D48u                           /* "HMR1" */

typedef struct { char a[NAME_W], b[NAME_W]; } hm_pair;   /* the sound's engine data: its two sources */
typedef struct { uint32_t magic, size, fp; int32_t nfr, len; char name[NAME_W]; } hm_head;

static uint32_t owner;
static uint32_t own(void) { if (!owner) owner = op1_engine_rec_owner("hamr"); return owner; }

/* ---- shared state ---- */
static hm_src srcs[2];                                   /* playing: A and B, tables in hm_buf */
static volatile uint8_t ready;                           /* srcs hold the pair below */
static hm_pair have;                                     /* the pair loaded (service) */
static char list[LIST_MAX][NAME_W];                      /* the saved sampler sounds, "folder/name" */
static volatile int list_n;
static volatile uint8_t list_busy = 1, req_scan = 1;
static volatile uint32_t list_age;                       /* main-loop passes since the list was made (~100 a second) */
enum { S_NONE, S_PICK, S_WAIT, S_CHECK, S_READ, S_ANALYSE, S_WRITE, S_LOAD, S_READY, S_ERR_READ, S_ERR_SILENT,
       S_ERR_MEM, S_ERR_WRITE };
static volatile uint8_t st = S_NONE, st_x;               /* what the service is doing, and for A (0) or B (1) */
static volatile int16_t st_prog;                         /* 0 .. 1000 */
static volatile uint32_t blk_cyc, blk_n;                 /* render cost, for the screen */

/* ---- strings ---- */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, uint32_t x) { char t[10]; int n = 0; do t[n++] = (char)('0' + x % 10); while ((x /= 10)); while (n) *p++ = t[--n]; *p = 0; return p; }
static void ncopy(char *d, const char *s, int max) { int i = 0; for (; i < max - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }
static int pair_eq(const hm_pair *x, const hm_pair *y) { return seq(x->a, y->a) && seq(x->b, y->b); }
static void pair_copy(hm_pair *d, const hm_pair *s) { ncopy(d->a, s->a, NAME_W); ncopy(d->b, s->b, NAME_W); }

static void raw_path(char *p, const char *name) { put(put(put(p, ROOT "/"), name), ".raw"); }
static void cache_path(char *p, const char *name)
{
    uint32_t h = op1_engine_rec_owner(name);
    char *q = put(p, CACHE_DIR "/");
    for (int i = 7; i >= 0; i--) { int d = (h >> (4 * i)) & 15; *q++ = (char)(d < 10 ? '0' + d : 'a' + d - 10); }
    put(q, ".hm");
}

/* ======================= main loop: list, analyse, load ======================= */
static uint32_t per_ms = 400000;                          /* cycles a millisecond: 400 MHz */
static uint32_t t_slice;
static int time_left(void) { return op1_cycles() - t_slice < 20 * per_ms; }

/* the list: every folder's .raw files with sound in them */
static char folders[FOLDER_MAX][32], files[FILE_MAX][40];
static int nfold, fi, nfile, fj, scanning;
static void scan_pass(void)
{
    if (!scanning) {
        list_busy = 1; list_n = 0;
        nfold = op1_dir_list(ROOT, folders[0], FOLDER_MAX, 32);
        if (nfold < 0) nfold = 0;
        fi = 0; nfile = -1; scanning = 1;
    }
    char p[128];
    while (fi < nfold && time_left()) {
        if (nfile < 0) {
            put(put(put(p, ROOT "/"), folders[fi]), "");
            nfile = op1_dir_list(p, files[0], FILE_MAX, 40);
            fj = 0;
            if (nfile <= 0) { fi++; nfile = -1; continue; }
        }
        for (; fj < nfile && time_left(); fj++) {
            const char *f = files[fj];
            int l = slen(f);
            if (l < 5 || !seq(f + l - 4, ".raw") || list_n >= LIST_MAX) continue;
            if (slen(folders[fi]) + 1 + l - 4 >= NAME_W) continue;
            put(put(put(put(p, ROOT "/"), folders[fi]), "/"), f);
            int fd = op1_file_open(p, OP1_FILE_READ);
            if (fd < 0) continue;
            int32_t size = op1_file_seek(fd, 0, 2);
            op1_file_close(fd);
            if (size <= 0) continue;                                    /* not a sampler sound */
            char *q = put(put(list[list_n], folders[fi]), "/");
            for (int i = 0; i < l - 4; i++) *q++ = f[i];
            *q = 0;
            list_n++;
        }
        if (fj >= nfile) { fi++; nfile = -1; }
    }
    if (fi >= nfold) { scanning = 0; list_busy = 0; req_scan = 0; list_age = 0; }
}

/* the pair: from the current slot's sound once it has stayed the same a moment */
static hm_pair cand, job;
static int cand_n, job_on, x_cur, fd = -1;
static uint32_t t_wait, size_x[2], fp_x[2], io_off, io_len;
static hm_an an;
static hm_src work;

static uint32_t fnv(const uint8_t *d, int n, uint32_t h) { for (int i = 0; i < n; i++) h = (h ^ d[i]) * 16777619u; return h; }
static void close_fd(void) { if (fd >= 0) { op1_file_close(fd); fd = -1; } }
static void fail(int code)                                      /* stays until the pair changes: no retries */
{
    close_fd(); st = (uint8_t)code; job_on = 0; ready = 0;
    pair_copy(&have, &job);
}

static int read_some(uint8_t *dst, uint32_t want)              /* io_off .. want in CHUNKs while time is left */
{
    while (io_off < want && time_left()) {
        int n = (int)(want - io_off < CHUNK ? want - io_off : CHUNK);
        int r = op1_file_read(fd, dst + io_off, n);
        if (r <= 0) return -1;
        io_off += (uint32_t)r;
    }
    return io_off >= want;
}
static int write_some(const uint8_t *src, uint32_t want)
{
    while (io_off < want && time_left()) {
        int n = (int)(want - io_off < CHUNK ? want - io_off : CHUNK);
        if (op1_file_write(fd, src + io_off, n) != n) return -1;
        io_off += (uint32_t)n;
    }
    return io_off >= want;
}

/* the cache file is: hm_head, lp[HM_NFR], rms[HM_NFR], the tables (nfr x HM_MIP); here one blob at a time */
static int head_ok(const hm_head *h, int x, const char *name)
{
    return h->magic == MAGIC && h->size == size_x[x] && h->fp == fp_x[x] && h->nfr > 1 && h->nfr <= HM_NFR &&
           seq(h->name, name);
}

static void job_pass(void)
{
    uint8_t *buf = (uint8_t *)hm_buf.ptr;
    const char *name = x_cur ? job.b : job.a;
    char p[128];
    switch (st) {
    case S_WAIT:                                                    /* render sees ready = 0 within a block */
        if (op1_cycles() - t_wait < 5 * per_ms) return;
        x_cur = 0; st = S_CHECK; st_x = 0;                         /* next pass: name follows x_cur */
        return;
    case S_CHECK: {                                                 /* the sound's size and fingerprint; a cache? */
        raw_path(p, name);
        fd = op1_file_open(p, OP1_FILE_READ);
        if (fd < 0) { fail(S_ERR_READ); return; }
        int32_t size = op1_file_seek(fd, 0, 2);
        op1_file_seek(fd, 0, 0);
        int n = size < FP_BYTES ? (int)size : FP_BYTES;
        if (size <= 0 || op1_file_read(fd, buf + WORK_OFF, n) != n) { fail(S_ERR_READ); return; }
        close_fd();
        size_x[x_cur] = (uint32_t)size; fp_x[x_cur] = fnv(buf + WORK_OFF, n, 2166136261u);
        hm_head h;
        cache_path(p, name);
        fd = op1_file_open(p, OP1_FILE_READ);
        int hit = fd >= 0 && op1_file_read(fd, &h, sizeof h) == (int)sizeof h && head_ok(&h, x_cur, name);
        close_fd();
        if (hit) { if (++x_cur < 2) { st_x = (uint8_t)x_cur; return; } x_cur = 0; st = S_LOAD; st_x = 0; io_off = 0; return; }
        raw_path(p, name);
        fd = op1_file_open(p, OP1_FILE_READ);
        if (fd < 0) { fail(S_ERR_READ); return; }
        io_off = 0; io_len = size_x[x_cur] < RAW_BYTES ? size_x[x_cur] & ~1u : RAW_BYTES;
        st = S_READ; st_prog = 0;
        return;
    }
    case S_READ: {
        int r = read_some(buf, io_len);
        if (r < 0) { fail(S_ERR_READ); return; }
        if (!r) return;
        close_fd();
        int32_t len = hm_prepare((int16_t *)(void *)buf, (int32_t)(io_len / 2));
        work.tab = (int16_t *)(void *)(buf + WORK_OFF);
        hm_an_begin(&an, (const int16_t *)(void *)buf, len, &work, OP1_SINE_TABLE);
        if (work.nfr < 2) { fail(S_ERR_SILENT); return; }
        st = S_ANALYSE;
        return;
    }
    case S_ANALYSE:
        while (time_left()) if (hm_an_step(&an)) break;
        st_prog = (int16_t)hm_an_progress(&an);
        if (an.stage != HM_AN_DONE) return;
        op1_file_mkdir(CACHE_DIR);
        cache_path(p, name);
        fd = op1_file_open(p, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
        if (fd < 0) { fail(S_ERR_WRITE); return; }
        {
            hm_head h;
            h.magic = MAGIC; h.size = size_x[x_cur]; h.fp = fp_x[x_cur]; h.nfr = work.nfr; h.len = work.len;
            for (int i = 0; i < NAME_W; i++) h.name[i] = 0;
            ncopy(h.name, name, NAME_W);
            if (op1_file_write(fd, &h, sizeof h) != (int)sizeof h ||
                op1_file_write(fd, work.lp, sizeof work.lp) != (int)sizeof work.lp ||
                op1_file_write(fd, work.rms, sizeof work.rms) != (int)sizeof work.rms) { fail(S_ERR_WRITE); return; }
        }
        io_off = 0; st = S_WRITE;
        return;
    case S_WRITE: {
        int r = write_some((const uint8_t *)work.tab, (uint32_t)work.nfr * HM_MIP * 2);
        if (r < 0) { fail(S_ERR_WRITE); return; }
        if (!r) return;
        close_fd();
        if (++x_cur < 2) { st = S_CHECK; st_x = (uint8_t)x_cur; return; }
        x_cur = 0; st = S_LOAD; st_x = 0; io_off = 0;
        return;
    }
    case S_LOAD: {                                                  /* the cache into srcs[x] */
        hm_src *s = &srcs[x_cur];
        if (fd < 0) {
            hm_head h;
            cache_path(p, name);
            fd = op1_file_open(p, OP1_FILE_READ);
            if (fd < 0 || op1_file_read(fd, &h, sizeof h) != (int)sizeof h || !head_ok(&h, x_cur, name) ||
                op1_file_read(fd, s->lp, sizeof s->lp) != (int)sizeof s->lp ||
                op1_file_read(fd, s->rms, sizeof s->rms) != (int)sizeof s->rms) { fail(S_ERR_READ); return; }
            s->nfr = h.nfr; s->len = h.len;
            s->tab = (int16_t *)(void *)(buf + x_cur * TAB_BYTES);
            io_off = 0;
        }
        int r = read_some((uint8_t *)s->tab, (uint32_t)s->nfr * HM_MIP * 2);
        if (r < 0) { fail(S_ERR_READ); return; }
        if (!r) return;
        close_fd();
        if (++x_cur < 2) { st_x = (uint8_t)x_cur; io_off = 0; return; }
        pair_copy(&have, &job); job_on = 0; ready = 1; st = S_READY;
        return;
    }
    default: return;
    }
}

static int pass_no;
static void hm_service(int ev, int32_t arg)
{
    (void)arg;
    if (ev == OP1_EV_BOOT_DONE) { op1_file_mkdir(CACHE_DIR); req_scan = 1; return; }
    if (ev != OP1_EV_SERVICE) return;
    t_slice = op1_cycles();
    list_age++;
    if (!hm_buf.ptr || hm_buf.size < BUF_NEED) { st = S_ERR_MEM; return; }
    if (req_scan || scanning) { scan_pass(); return; }
    if ((pass_no++ & 15) == 0) {                                    /* about 6 times a second */
        hm_pair p;
        const int n = op1_engine_data(op1_current_slot(), own(), &p, sizeof p);
        if (n == (int)sizeof p) {
            p.a[NAME_W - 1] = p.b[NAME_W - 1] = 0;
            if (!pair_eq(&p, &cand)) { pair_copy(&cand, &p); cand_n = 0; }
            else if (cand_n < 3) cand_n++;
            const int want = cand_n >= 3 && cand.a[0] && cand.b[0];
            if (want && !pair_eq(&cand, job_on ? &job : &have)) {   /* a new pair: start over */
                close_fd();
                pair_copy(&job, &cand); job_on = 1; ready = 0; t_wait = op1_cycles(); st = S_WAIT; st_prog = 0;
            }                                                       /* an error stays until the pair changes */
            if (!cand.a[0] || !cand.b[0]) { if (!job_on && !ready) st = S_PICK; }
        } else if (!job_on && !ready && st == S_NONE) st = S_PICK;
    }
    if (job_on) job_pass();
}

/* ======================= audio ======================= */
static hm_voice voices[OP1_VOICES];

static void hm_note_on(void *self, const int16_t *params)
{
    (void)params;
    const int i = op1_voice_index(self);
    if (i >= 0 && i < OP1_VOICES) hm_voice_start(&voices[i], 0);
}

static uint32_t speed_of(int32_t w)                     /* white: 0 .. 1x over the first half, 1x .. 2x the second */
{
    return w < 16384 ? (uint32_t)w >> 2 : 4096 + ((uint32_t)(w - 16384) >> 2);
}

static void hm_render(void *self, int16_t *out, const int16_t *params)
{
    const uint32_t c0 = op1_cycles();
    const int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES || !ready) { for (int j = 0; j < OP1_BLOCK; j++) out[j] = 0; return; }
    hm_voice_render(&voices[i], &srcs[0], &srcs[1], params[0], speed_of(params[2]), (uint32_t)OP1_PITCH_INC[0],
                    op1_voice_vel_gain(self), out, OP1_BLOCK);
    if (voices[i].on) { blk_cyc += op1_cycles() - c0; blk_n++; }
}

/* KeyHandler: on page 2, blue and green pick A and B from the list (taken: no word changes); a push (to page 2 and
 * back, done by the core) asks for a fresh list when the last is over ~10 s old */
static int32_t acc[2];
static int find(const char *name) { for (int i = 0; i < list_n; i++) if (seq(list[i], name)) return i; return -1; }
static int hm_input(int page, int ev, int a, int b)
{
    if (page != OP1_ENG_T1 || a > 1) return 0;
    if (ev == OP1_ENG_PUSH) { if (b && list_age > 1000) req_scan = 1; return 0; }
    if (ev != OP1_ENG_TURN || !op1_eng_page[a]) return 0;
    const int d = op1_eng_detents(&acc[a], b);
    if (!d || list_busy || list_n <= 0) return 1;
    const int slot = op1_current_slot();
    hm_pair p;
    if (op1_engine_data(slot, own(), &p, sizeof p) != (int)sizeof p) { p.a[0] = p.b[0] = 0; }
    p.a[NAME_W - 1] = p.b[NAME_W - 1] = 0;
    char *nm = a ? p.b : p.a;
    int i = find(nm);
    if (i < 0) i = d > 0 ? -1 : list_n;
    i += d;
    i = i < 0 ? 0 : i >= list_n ? list_n - 1 : i;
    ncopy(nm, list[i], NAME_W);
    op1_engine_data_store(slot, "hamr", &p, sizeof p);
    return 1;
}

const op1_engine_ext2_t ENGINE_hamr = {
    { { hm_note_on, hm_render, 0, { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_NONE, OP1_PRESS_NONE } }, 0, 0, 0 },
    hm_input,
    0,
    hm_service,
};

/* ======================= screen (GUI thread) ======================= */
#define Q(v) ((v) << 10)
#define ROWS 7
static const uint8_t c_white[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, c_grey[4] = { 0x8A, 0x8C, 0x8E, 0xFF },
                     c_blue[4] = { 0x4D, 0x9E, 0xFF, 0xFF }, c_green[4] = { 0x00, 0xED, 0x95, 0xFF };
static uint32_t tx[ROWS][OP1_TEXT_SIZE / 4];
static char shown[ROWS][48];
static uint8_t made;
static hm_pair seen;
static int seen_frames;

static void txt(void *r, int i, const char *s)
{
    static const int32_t ident[9] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    int same = 1;
    for (int j = 0; j < 48; j++) { if (shown[i][j] != s[j]) { same = 0; break; } if (!s[j]) break; }
    if (!same) { op1_text_set(tx[i], s); int j = 0; for (; j < 47 && s[j]; j++) shown[i][j] = s[j]; shown[i][j] = 0; }
    op1_text_draw(tx[i], r, ident);
}
static const char *short_name(const char *n)               /* "folder/name" -> "name" */
{
    const char *s = n;
    for (const char *q = n; *q; q++) if (*q == '/') s = q + 1;
    return s;
}
static void src_row(char *s, int x, const char *name)       /* "a  gull" / "a > gull  3/12" on page 2 */
{
    char *q = put(s, x ? "b " : "a ");
    q = put(q, op1_eng_page[x] ? "> " : "  ");
    if (!name[0]) { put(q, op1_eng_page[x] ? "turn to pick" : "push, turn to pick"); return; }
    char t[24]; ncopy(t, short_name(name), 21);
    q = put(q, t);
    if (op1_eng_page[x] && !list_busy) {
        int i = find(name);
        if (i >= 0) { q = put(q, "  "); q = num(q, (uint32_t)i + 1); q = put(q, "/"); num(q, (uint32_t)list_n); }
    }
}

static void hm_screen_init(void *scr) { (void)scr; }

static void hm_screen_update(void *scr, int dt)
{
    const int slot = OP1_SCREEN_SLOT & 7;
    if (!made) {
        op1_text_ctor(tx[0], Q(8), 6, 12, c_grey);
        op1_text_ctor(tx[1], Q(8), 6 + 20, 12, c_blue);
        op1_text_ctor(tx[2], Q(8), 6 + 20 * 2, 12, c_green);
        op1_text_ctor(tx[3], Q(8), 6 + 20 * 3, 12, c_white);
        op1_text_ctor(tx[4], Q(8), 6 + 20 * 5, 12, c_white);
        op1_text_ctor(tx[5], Q(8), 6 + 20 * 6, 12, c_grey);
        op1_text_ctor(tx[6], Q(8), 6 + 20 * 4, 12, c_grey);
        made = 1;
    }
    if (seen_frames-- <= 0) {                                    /* the slot's pair, a few times a second */
        if (op1_engine_data(slot, own(), &seen, sizeof seen) != (int)sizeof seen) seen.a[0] = seen.b[0] = 0;
        seen.a[NAME_W - 1] = seen.b[NAME_W - 1] = 0;
        seen_frames = 8;
    }
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    char s[64], *q;
    txt(r, 0, "hamr " HM_VERSION);
    src_row(s, 0, seen.a); txt(r, 1, s);
    src_row(s, 1, seen.b); txt(r, 2, s);
    const int x = st_x;
    const char *nm = short_name(x ? seen.b : seen.a);
    switch (st) {
    case S_ANALYSE: case S_READ: case S_WRITE:
        q = put(s, "analysing "); { char t[18]; ncopy(t, nm, 17); q = put(q, t); }
        q = put(q, " "); q = num(q, (uint32_t)(st == S_WRITE ? 100 : st_prog / 10)); put(q, "%");
        break;
    case S_WAIT: case S_CHECK: case S_LOAD: put(s, "loading"); break;
    case S_READY: put(s, "ready: play"); break;
    case S_ERR_READ: put(put(s, "can't read "), nm); break;
    case S_ERR_SILENT: q = put(put(s, nm), " is silent"); break;
    case S_ERR_MEM: put(s, "no memory: other plugins"); break;
    case S_ERR_WRITE: put(s, "can't save the analysis"); break;
    default: put(s, list_busy ? "looking for saved sounds" : list_n ? "pick two sounds" : "save a sampler sound first"); break;
    }
    txt(r, 3, s);
    if (st == S_ANALYSE || st == S_READ || st == S_WRITE) {     /* a progress bar */
        const int32_t w = st == S_WRITE ? 300 : st_prog * 300 / 1000;
        op1_pt a = { Q(10), Q(82) }, b = { Q(310), Q(82) }, c = { Q(10), Q(82) }, d = { Q(10) + Q(w), Q(82) };
        op1_raster_line(r, &a, &b, 0x400, c_grey);
        if (w > 0) op1_raster_line(r, &c, &d, 0x800, c_white);
    }
    int16_t kl[4];
    op1_synth_knobs_live(slot, kl);
    const uint32_t sp = speed_of(kl[2]);
    q = put(s, "blend "); q = num(q, ((uint32_t)kl[0] * 100 + 16383) >> 15); q = put(q, "%   speed ");
    q = num(q, sp / 4096); *q++ = '.'; { uint32_t f = (sp % 4096) * 100 / 4096; if (f < 10) *q++ = '0'; q = num(q, f); }
    put(q, "x");
    txt(r, 4, s);
    /* render cost: cycles a block per sounding voice, as % of the CPU (400 MHz, 689 blocks a second) */
    const uint32_t n = blk_n;
    if (n >= 64) {
        const uint32_t cyc = blk_cyc / n;
        q = put(s, "cpu ");
        const uint32_t pct100 = cyc * 689u / 40000u;             /* % x 100 */
        q = num(q, pct100 / 100); *q++ = '.'; if (pct100 % 100 < 10) *q++ = '0'; q = num(q, pct100 % 100);
        put(q, "% a voice");
        txt(r, 5, s);
        if (n > 4096) { blk_cyc >>= 1; blk_n >>= 1; }
    }
    if (st == S_READY && seen.a[0] && !pair_eq(&seen, &have)) txt(r, 6, "loading the new pair");
    else if (st == S_READY) {                                   /* the saved files' lengths: trimmed, or always 6 s? */
        q = put(s, "files: a ");
        for (int i = 0; i < 2; i++) {
            const uint32_t t10 = (size_x[i] / 2 * 10 + 22050) / 44100;
            if (i) q = put(q, "  b ");
            q = num(q, t10 / 10); *q++ = '.'; q = num(q, t10 % 10); q = put(q, " s");
        }
        txt(r, 6, s);
    }
}

const op1_screen_t SCREEN_hamr = { hm_screen_init, hm_screen_update };
