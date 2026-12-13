/* See pp_player.h. Keys arrive on the KeyHandler thread and ticks on the sequencer thread, so every path that ends
 * playback releases its notes itself, and pp_tick also releases anything left sounding after playback ended.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "pp_player.h"

pp_bank_t pp_bank[2];

static pp_bank_t *bank(int mode) { return &pp_bank[mode & 1]; }
static pp_page_t *sel_page(pp_bank_t *b) { return &b->pages[b->sel]; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int is_running(const pp_bank_t *b) { return b->hold || b->down; }

/* the highlight, the picked note and a velocity turn under way all end with any cursor move or other edit */
static void drop(pp_bank_t *b) { b->sel_on = b->pick = b->vel_join = 0; }

static void page_defaults(pp_page_t *p)
{
    p->start = 0;
    p->len = PP_COLS;
    p->swing = PP_SWING_NONE;
    p->dir = PP_DIR_FORWARD;
}
/* ---- velocities: only those below full are kept, sorted by page, column and key, so a lookup is a binary search and
 * a page's or column's are together ---- */
static int vcode(int page, int col, int key) { return page << 9 | col << 5 | key; }
static int vel_find(const pp_bank_t *b, int code)          /* the first entry at or after code */
{
    int lo = 0, hi = b->vcount;
    while (lo < hi) {
        int mid = (lo + hi) >> 1;
        if (b->vcode[mid] < code) lo = mid + 1; else hi = mid;
    }
    return lo;
}
static int vel_get(const pp_bank_t *b, int page, int col, int key)   /* 0: full */
{
    int code = vcode(page, col, key), i = vel_find(b, code);
    return i < b->vcount && b->vcode[i] == code ? b->vval[i] : 0;
}
static void vel_put(pp_bank_t *b, int page, int col, int key, int vel)   /* 0 or PP_VELOCITY: none kept */
{
    int code = vcode(page, col, key), i = vel_find(b, code), n = b->vcount;
    int keep = vel > 0 && vel < PP_VELOCITY, there = i < n && b->vcode[i] == code;
    if (there && keep) { b->vval[i] = (uint8_t)vel; return; }
    if (there) {
        for (int j = i; j + 1 < n; j++) { b->vcode[j] = b->vcode[j + 1]; b->vval[j] = b->vval[j + 1]; }
        b->vcount = (uint16_t)(n - 1);
    } else if (keep && n < PP_VELS) {
        for (int j = n; j > i; j--) { b->vcode[j] = b->vcode[j - 1]; b->vval[j] = b->vval[j - 1]; }
        b->vcode[i] = (uint16_t)code;
        b->vval[i] = (uint8_t)vel;
        b->vcount = (uint16_t)(n + 1);
    }
}
static void vel_drop(pp_bank_t *b, int lo, int hi)         /* every entry from code lo up to hi */
{
    int i = vel_find(b, lo), j = vel_find(b, hi), n = b->vcount;
    if (j <= i) return;
    for (int k = j; k < n; k++) { b->vcode[i + k - j] = b->vcode[k]; b->vval[i + k - j] = b->vval[k]; }
    b->vcount = (uint16_t)(n - (j - i));
}
static void vel_shift(pp_bank_t *b, int from, int delta)   /* pages from on move by delta (their order stays) */
{
    for (int i = vel_find(b, vcode(from, 0, 0)); i < b->vcount; i++) b->vcode[i] = (uint16_t)(b->vcode[i] + delta * 512);
}
/* The velocities of every note in columns at to at + n - 1 of a page, rewritten in one pass: v has one per note in order
 * (0: full); without v they all get vel. 0 done; -1: past PP_VELS, and nothing changed. */
static int vel_range(pp_bank_t *b, int page, int at, int n, const uint8_t *v, int vel)
{
    int lo = vel_find(b, vcode(page, at, 0)), hi = vel_find(b, vcode(page, at + n, 0)), count = b->vcount, keep = 0, i = lo;
    const uint8_t *p = v;
    for (int c = at; c < at + n; c++)
        for (uint32_t m = b->pages[page].notes[c]; m; m &= m - 1) {
            int x = p ? *p++ : vel;
            keep += x > 0 && x < PP_VELOCITY;
        }
    int d = keep - (hi - lo);
    if (count + d > PP_VELS) return -1;
    if (d > 0) for (int j = count - 1; j >= hi; j--) { b->vcode[j + d] = b->vcode[j]; b->vval[j + d] = b->vval[j]; }
    if (d < 0) for (int j = hi; j < count; j++) { b->vcode[j + d] = b->vcode[j]; b->vval[j + d] = b->vval[j]; }
    p = v;
    for (int c = at; c < at + n; c++) {
        uint32_t m = b->pages[page].notes[c];
        for (int k = 0; m; k++, m >>= 1) {
            if (!(m & 1)) continue;
            int x = p ? *p++ : vel;
            if (x <= 0 || x >= PP_VELOCITY) continue;
            b->vcode[i] = (uint16_t)vcode(page, c, k);
            b->vval[i++] = (uint8_t)x;
        }
    }
    b->vcount = (uint16_t)(count + d);
    return 0;
}
int pp_vel(int mode, int page, int col, int key) { return vel_get(&pp_bank[mode & 1], page, col, key); }
void pp_set_vel(int mode, int page, int col, int key, int vel) { vel_put(&pp_bank[mode & 1], page, col, key, vel); }
static void clear_col(pp_bank_t *b, int page, int c)
{
    b->pages[page].notes[c] = 0;
    vel_drop(b, vcode(page, c, 0), vcode(page, c + 1, 0));
}
static void blank_page(pp_bank_t *b, int page)
{
    for (int c = 0; c < PP_COLS; c++) b->pages[page].notes[c] = 0;
    vel_drop(b, vcode(page, 0, 0), vcode(page + 1, 0, 0));
    page_defaults(&b->pages[page]);
}
void pp_init(int mode)
{
    pp_bank_t *b = bank(mode);
    if (b->init) return;
    page_defaults(&b->pages[0]);
    b->count = 1;
    b->pitch_key = PP_ROOT_KEY;
    b->follow = 1;
    b->init = 1;
}
int pp_running(int mode) { return is_running(bank(mode)); }
/* Would playing produce any note? The selected page's section, or with a chain, any entry's section. */
static int section_has_notes(const pp_page_t *p)
{
    for (int i = 0; i < p->len; i++)
        if (p->notes[(p->start + i) & (PP_COLS - 1)]) return 1;
    return 0;
}
int pp_has_notes(int mode)
{
    pp_bank_t *b = bank(mode);
    if (!b->init) return 0;
    if (!b->chain_len || b->solo) return section_has_notes(sel_page(b));
    for (int i = 0; i < b->chain_len; i++)
        if (section_has_notes(&b->pages[b->chain[i]])) return 1;
    return 0;
}

static void silence(pp_bank_t *b)
{
    if (!b->sounding) return;
    b->sounding = 0;
    for (int k = 0; k < PP_KEYS; k++) {
        int id = b->ids[k] - 1;
        b->ids[k] = 0;                      /* cleared first: a preempting thread cannot release it twice */
        if (id >= 0) pp_out_off(id);
    }
}

/* As stock: once playback ends, the transposition goes back to none. */
static void ended(pp_bank_t *b)
{
    silence(b);
    b->transpose = 0;
}

/* HOLD stopped anywhere: the cursor stays where the playhead was, when the grid shows the page playing (live edit keeps
 * its own cursor). */
static void stopped(pp_bank_t *b)
{
    if (b->play_page == b->sel && !b->live) b->cursor = b->pos & (PP_COLS - 1);
    ended(b);
}
/* the first step of the page that plays next */
static void place_first(pp_bank_t *b)
{
    const pp_page_t *p = &b->pages[b->play_page];
    b->pos = p->dir == PP_DIR_REVERSE ? (uint8_t)(p->start + p->len - 1) : p->start;
    b->back = 0;
}
static int find_occ(const pp_bank_t *b, int page)
{
    for (int i = 0; i < b->chain_len; i++)
        if (b->chain[i] == page) return i;
    return -1;
}
/* The occurrence the cursor is on: the one it walked to, else the one playing, else the page's first. -1: not in it */
static int cursor_occ(const pp_bank_t *b)
{
    int len = b->chain_len, at = b->edit_occ, pos = b->chain_pos;
    if (at >= 0 && at < len && b->chain[at] == b->sel) return at;
    if (pos >= 0 && pos < len && b->chain[pos] == b->sel) return pos;
    return find_occ(b, b->sel);
}
/* ---- the rhythm: stock Endless's 48 trigger patterns as R246 has them (o plays, . rests), in its order: by length,
 * then by plays. All but three are Euclidean. Stock's 31st is all rests; here it is Euclidean 4 in 15. ---- */
static const char trig_steps[PP_TRIGS][PP_TRIG_MAX + 1] = {
    "o", "oo.", "o.o.", "o.o.o",
    "oo..o", "oooo.", "oo..oo", "o..o...",
    "o.o.o..", "o.o.o.o", "o.oo.oo", "oooooo.",
    "o..o..o.", "o.oo.oo.", "ooooooo.", "o.o.o.o..",
    "o.o.o.o.o", "o.ooo.ooo", "o..o..o...", "o.oo.oo.oo",
    "o...o...o..", "o..o..o..o.", "o.o.o.o.o..", "o..o.o..o.o.",
    "o.oo.o.oo.o.", "ooooooooooo.", "o..o.o..o.o..", "o.o.o.o.o.o..",
    "o.oo.oo.oo.oo", "o....o....o...", "o.oo.oo.oo.o..", "o...o...o...o..",
    "o.o.o.o.o.o.o..", "o..o..o..o..o...", "o..o.o.o..o.o.o.", "o.oo.o.o.oo.o.o.",
    "o..o.o..o.o..o.o.", "o.o.o.o.o.o.o.o..", "o..o.o..o.o..o.o..", "o..o.o.o..o.o.o..o.",
    "o..o.o.o.o..o.o.o.o.", "o.oo.o.o.o.oo.o.o.o.", "o..o.o..o.o..o.o..o.o.", "o..o.o..o.o..o.o..o.o..",
    "o..o.o.o.o.o..o.o.o.o.o.", "o.oo.o.o.o.o.oo.o.o.o.o.", "o.oo.o.oo.oo.oo.o.oo.oo.oo.o.o", "o..o.o.o.o..o.o.o.o..o.o.o.o..o.o.",
};
int pp_trig_len(int t)
{
    if (t < 0 || t >= PP_TRIGS) return 1;
    int n = 0;
    while (trig_steps[t][n]) n++;
    return n;
}
static int trig_dot(int t, int rot, int i)     /* rotating by one moves every dot one step later */
{
    int n = pp_trig_len(t);
    return trig_steps[t][((i - rot) % n + n) % n] == 'o';
}
int pp_trig_dot(int mode, int i)
{
    const pp_bank_t *b = bank(mode);
    return trig_dot(b->trig, b->trig_rot, i);
}
/* the rhythm's step for the step about to start: 1 plays. Its position goes on, wrapping at the pattern's length */
static int trig_next(pp_bank_t *b)
{
    int t = b->trig, n = pp_trig_len(t), at = b->trig_pos % n;
    b->trig_at = (uint8_t)at;
    b->trig_pos = (uint8_t)((at + 1) % n);
    return !t || trig_dot(t, b->trig_rot, at);
}
static void trig_restart(pp_bank_t *b)
{
    b->trig_pos = 0;
    b->trig_at = 0;
    b->held = 0;
}

static void begin(pp_bank_t *b)
{
    silence(b);
    drop(b);
    trig_restart(b);
    b->follow = 1;
    b->live = 0;
    b->chain_pos = 0;
    int from = b->start_from - 1;
    if (from >= 0 && from < b->chain_len) { b->chain_pos = (int8_t)from; b->sel = b->chain[from]; }   /* the chain view's entry */
    else if (b->chain_len && b->solo) b->chain_pos = (int8_t)cursor_occ(b);  /* one page: the page shown loops, and the
                                                                                 chain goes on after it (-1: from the start) */
    else if (b->chain_len) b->sel = b->chain[0];
    b->play_page = b->sel;
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    place_first(b);
}
static void begin_key(pp_bank_t *b)        /* see pp_key_down */
{
    silence(b);
    trig_restart(b);
    b->keyed = 1;
    b->key_page = b->play_page;
    b->key_pos = b->chain_pos;
    b->chain_pos = 0;
    b->play_page = b->chain_len && !b->solo ? b->chain[0] : b->sel;
    if (b->solo) b->chain_pos = (int8_t)cursor_occ(b);   /* as HOLD's one page: the page shown loops */
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    place_first(b);
}
static void end_key(pp_bank_t *b)          /* the screen's state as it was */
{
    if (!b->keyed) return;
    b->keyed = 0;
    b->play_page = b->key_page;
    b->chain_pos = b->key_pos;
}
/* The end of a page's cycle: the only place the playing page changes. A key's playback never moves the page shown. */
static void loop_point(pp_bank_t *b)
{
    int len = b->chain_len;
    if (len && b->solo) {                   /* the single-page key: the page playing loops; the chain resumes on release */
        if (b->follow) b->sel = b->play_page;
    } else if (len) {
        int next = b->chain_pos + 1;
        if (next >= len) next = 0;
        b->chain_pos = (int8_t)next;
        b->play_page = b->chain[next];
        if (b->follow && !b->keyed) b->sel = b->play_page;
    } else {
        b->chain_pos = 0;
        b->play_page = b->sel;
    }
    place_first(b);
}
static void advance(pp_bank_t *b)
{
    const pp_page_t *p = &b->pages[b->play_page];
    int s = p->start, e = s + p->len, at = b->pos;
    if (at < s || at >= e) { loop_point(b); return; }       /* the section moved away from the playhead */
    if (p->dir == PP_DIR_REVERSE) {
        if (at - 1 < s) loop_point(b); else b->pos = (uint8_t)(at - 1);
    } else if (p->dir == PP_DIR_CYCLE) {
        /* there and back, ends once each: s .. e-1 .. s+1; arriving back at s is the end of the cycle */
        if (!b->back && at + 1 < e) { b->pos = (uint8_t)(at + 1); return; }
        b->back = 1;
        if (at - 1 <= s) loop_point(b); else b->pos = (uint8_t)(at - 1);
    } else {
        if (at + 1 >= e) loop_point(b); else b->pos = (uint8_t)(at + 1);
    }
}

void pp_tick(int mode)
{
    pp_bank_t *b = bank(mode), *o = bank(!(mode & 1));
    /* Ticks only reach the current mode's player: a note left in the other mode would never get its note-off. A step
     * cut short there plays again, whole, once its mode is back. */
    if (o->started) { o->started = 0; o->elapsed = 0; o->odd ^= 1; o->trig_pos = o->trig_at; o->held = 0; }
    silence(o);
    if (!b->init || !is_running(b)) { silence(b); return; }
    if (b->started) {
        b->elapsed++;
        if (b->elapsed >= b->step_len) {        /* as stock: notes last the whole step, released just before the next */
            silence(b);
            b->elapsed = 0;
            b->started = 0;
            if (!b->held) advance(b);           /* a delaying rest: the same step plays next */
        }
    }
    if (!b->started) {
        const pp_page_t *p = &b->pages[b->play_page];
        int at = b->pos & (PP_COLS - 1), plays = trig_next(b);
        b->held = (uint8_t)(!plays && b->trig_mode == PP_TRIG_DELAY);
        uint32_t notes = plays ? p->notes[at] : 0;     /* a rest: silence for this step, either way */
        for (int k = 0; notes && k < PP_KEYS; k++, notes >>= 1) {
            if (!(notes & 1)) continue;
            int v = vel_get(b, b->play_page, at, k);
            int id = pp_out_on(mode, k, b->transpose, v ? v : PP_VELOCITY);
            if (id >= 0) { b->ids[k] = (int16_t)(id + 1); b->sounding = 1; }
        }
        /* Swing moves the middle of each pair of steps, either way. Pairs go by the order played, not by column, and
         * the second step takes what the first left, so every pair lasts PP_PAIR_TICKS whatever the section's start,
         * length or direction, and whatever page or swing the second step meets. */
        if (b->odd) b->step_len = b->pair_rest;
        else {
            int first = PP_PAIR_TICKS * p->swing / 100;
            b->step_len = (uint8_t)first;
            b->pair_rest = (uint8_t)(PP_PAIR_TICKS - first);
        }
        b->odd ^= 1;
        b->started = 1;
    }
}

void pp_key_down(int mode, int key)
{
    pp_bank_t *b = bank(mode);
    if (key < 0 || key >= PP_KEYS) return;
    pp_init(mode);
    b->transpose = (int8_t)(key - PP_ROOT_KEY);
    if (!is_running(b)) begin_key(b);
    b->down |= 1u << key;
}
void pp_key_up(int mode, int key)
{
    pp_bank_t *b = bank(mode);
    if (key < 0 || key >= PP_KEYS || !(b->down >> key & 1)) return;
    b->down &= ~(1u << key);
    if (!is_running(b)) { end_key(b); ended(b); }   /* the playhead's alone: the cursor stays where it was */
}
void pp_set_hold(int mode, int on)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int was = is_running(b);
    if (on && !was) begin(b);
    if (on) b->keyed = 0;                   /* HOLD takes over a key's playback where it is */
    b->hold = (uint8_t)(on != 0);
    if (!is_running(b)) { if (was) stopped(b); else ended(b); }
}
void pp_set_hold_from(int mode, int on, int entry)
{
    pp_bank_t *b = bank(mode);
    b->start_from = (uint8_t)(entry + 1);
    pp_set_hold(mode, on);
    b->start_from = 0;
}
void pp_rewind(int mode)
{
    pp_bank_t *b = bank(mode);
    if (!b->init) return;
    if (is_running(b)) {
        if (b->keyed) { end_key(b); begin_key(b); } else begin(b);
        return;
    }
    silence(b);                             /* stopped: begin would move the page shown to the chain's first */
    trig_restart(b);
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    place_first(b);
}
void pp_silence_all(int mode)
{
    pp_bank_t *b = bank(mode);
    int was = is_running(b);
    b->down = 0;
    b->hold = 0;
    if (b->keyed) { end_key(b); ended(b); }
    else if (was) stopped(b); else ended(b);
    trig_restart(b);
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    if (b->init) place_first(b);
}

/* ---- history: records are [size (2 bytes), kind, payload, size (2 bytes)], so it walks either way. Strictly last in,
 * first out, so each record finds the notes and chain as it left them. A page record holds the page before and
 * after; a chain record holds the other chain, swapped with the current one either way; a note is a toggle. Undo and redo run stopped
 * only, so the tick never sees a page count or chain they change. A velocity record is [page, column, columns, key or
 * VEL_ALL, the new velocity, the old one of each note in order (0: full)]. ---- */
enum { H_NOTE = 1, H_PAGE, H_ADD, H_CHAIN, H_DEL, H_VEL };
#define VEL_ALL 0xFF                        /* every note in those columns */
/* what a page or chain edit was: turns of one knob in a row are one edit. G_ONCE never joins another */
enum { G_ONCE, G_ROTATE, G_ERASE, G_PICK };
/* a page in a record: its settings (start, length, swing, direction; turning one is not an edit, so undo leaves them
 * alone), its notes, */
#define STATE_SET   4
#define STATE_FIXED (STATE_SET + PP_COLS * 3)
#define STATE_MAX   (STATE_FIXED + PP_COLS * PP_KEYS)       /* then a velocity per note */
#define CHAIN_BYTES (1 + PP_CHAIN_MAX)
static void settle(pp_bank_t *b);
static void copy_page(pp_page_t *d, const pp_page_t *s);

static void put_settings(uint8_t *d, const pp_page_t *p)
{
    d[0] = p->start; d[1] = p->len; d[2] = p->swing; d[3] = p->dir;
}
static void get_settings(pp_page_t *p, const uint8_t *s)
{
    p->start = s[0]; p->len = s[1]; p->swing = s[2]; p->dir = s[3];
}
static int put_state(uint8_t *d, const pp_bank_t *b, int page)   /* -> bytes */
{
    const pp_page_t *p = &b->pages[page];
    uint8_t *s = d;
    put_settings(d, p);
    d += STATE_SET;
    for (int c = 0; c < PP_COLS; c++, d += 3) {
        uint32_t n = p->notes[c];
        d[0] = (uint8_t)n; d[1] = (uint8_t)(n >> 8); d[2] = (uint8_t)(n >> 16);
    }
    for (int c = 0; c < PP_COLS; c++) {
        uint32_t n = p->notes[c];
        for (int k = 0; n; k++, n >>= 1) if (n & 1) *d++ = (uint8_t)vel_get(b, page, c, k);
    }
    return (int)(d - s);
}
static int state_size(const uint8_t *s)
{
    int n = STATE_FIXED;
    for (int c = 0; c < PP_COLS * 3; c++)
        for (uint32_t v = s[STATE_SET + c]; v; v &= v - 1) n++;
    return n;
}
static void get_state(pp_bank_t *b, int page, const uint8_t *s)
{
    pp_page_t *p = &b->pages[page];
    vel_drop(b, vcode(page, 0, 0), vcode(page + 1, 0, 0));
    get_settings(p, s);
    const uint8_t *v = s + STATE_FIXED;
    for (int c = 0; c < PP_COLS; c++) {
        const uint8_t *q = s + STATE_SET + c * 3;
        uint32_t n = q[0] | q[1] << 8 | (uint32_t)q[2] << 16;
        p->notes[c] = n;
        for (int k = 0; n; k++, n >>= 1) if (n & 1) vel_put(b, page, c, k, *v++);
    }
}
static void put_chain(uint8_t *d, const pp_bank_t *b)
{
    d[0] = b->chain_len;
    for (int i = 0; i < PP_CHAIN_MAX; i++) d[1 + i] = b->chain[i];
}
static void get_chain(pp_bank_t *b, const uint8_t *s)
{
    b->chain_len = s[0];
    for (int i = 0; i < PP_CHAIN_MAX; i++) b->chain[i] = s[1 + i];
}
static int same(const uint8_t *a, const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}
static void copy_bytes(uint8_t *d, const uint8_t *s, int n) { for (int i = 0; i < n; i++) d[i] = s[i]; }
static void swap_chain(uint8_t *s, pp_bank_t *b)
{
    uint8_t t[CHAIN_BYTES];
    put_chain(t, b);
    get_chain(b, s);
    copy_bytes(s, t, CHAIN_BYTES);
}
static int rec_size(const uint8_t *p) { return p[0] | p[1] << 8; }
/* a new record of n payload bytes, once what was undone is forgotten and, until it fits, the oldest. -> its payload */
static uint8_t *hist_push(pp_bank_t *b, int kind, int n)
{
    int size = n + 5, top = b->hist_top;
    while (top + size > PP_HISTORY) {
        int drop = rec_size(b->hist);
        for (int i = drop; i < top; i++) b->hist[i - drop] = b->hist[i];
        top -= drop;
    }
    uint8_t *r = b->hist + top;
    r[0] = r[size - 2] = (uint8_t)size;
    r[1] = r[size - 1] = (uint8_t)(size >> 8);
    r[2] = (uint8_t)kind;
    b->hist_top = b->hist_end = (uint16_t)(top + size);
    return r + 3;
}
static uint8_t *last_rec(pp_bank_t *b) { return b->hist + b->hist_top - rec_size(b->hist + b->hist_top - 2); }
static void hist_pop(pp_bank_t *b) { b->hist_top = b->hist_end = (uint16_t)(last_rec(b) - b->hist); }
/* the last edit's payload, when it is of this kind and nothing has been undone since */
static uint8_t *hist_last(pp_bank_t *b, int kind)
{
    if (!b->hist_top || b->hist_end != b->hist_top) return 0;
    uint8_t *r = last_rec(b);
    return r[2] == kind ? r + 3 : 0;
}
static void note_done(pp_bank_t *b, int page, int col, int key, int vel)
{
    uint8_t *r = hist_push(b, H_NOTE, 4);
    r[0] = (uint8_t)page; r[1] = (uint8_t)col; r[2] = (uint8_t)key; r[3] = (uint8_t)vel;
}
/* A page edit: page_before, the change, page_after. Edits come from the KeyHandler thread, one at a time. */
static uint8_t edit_before[STATE_MAX], edit_after[STATE_MAX];
static int edit_n;
static uint8_t edit_page, edit_gesture;
/* It joins the last edit when that was the same gesture on the same page: that edit's before stays. */
static void page_before(pp_bank_t *b, int page, int gesture)
{
    uint8_t *r = hist_last(b, H_PAGE);
    edit_page = (uint8_t)page;
    edit_gesture = (uint8_t)gesture;
    if (gesture != G_ONCE && r && r[0] == gesture && r[1] == page) {
        edit_n = state_size(r + 2);
        copy_bytes(edit_before, r + 2, edit_n);
        put_settings(edit_before, &b->pages[page]);   /* they may have been turned since */
        hist_pop(b);
    } else edit_n = put_state(edit_before, b, page);
}
/* An edit that leaves the page as it was is no edit (a rotation turned back, or erasing blank steps). */
static void page_after(pp_bank_t *b)
{
    int n = put_state(edit_after, b, edit_page);
    if (n == edit_n && same(edit_before, edit_after, n)) return;
    uint8_t *r = hist_push(b, H_PAGE, 2 + edit_n + n);
    r[0] = edit_gesture;
    r[1] = edit_page;
    copy_bytes(r + 2, edit_before, edit_n);
    copy_bytes(r + 2 + edit_n, edit_after, n);
}
static void chain_before(pp_bank_t *b, int gesture)
{
    uint8_t *r = hist_last(b, H_CHAIN);
    if (gesture != G_ONCE && r && r[0] == gesture && r[1] == b->chain_cursor) return;
    r = hist_push(b, H_CHAIN, 2 + CHAIN_BYTES);
    r[0] = (uint8_t)gesture; r[1] = b->chain_cursor;
    put_chain(r + 2, b);
}
static void chain_after(pp_bank_t *b)
{
    uint8_t *r = hist_last(b, H_CHAIN), t[CHAIN_BYTES];
    if (!r) return;
    put_chain(t, b);
    if (same(t, r + 2, CHAIN_BYTES)) hist_pop(b);
}
/* a page made at the end (blank, or pasted), which was made while prev was selected */
static void page_added(pp_bank_t *b, int index, int prev)
{
    int n = put_state(edit_after, b, index);
    uint8_t *r = hist_push(b, H_ADD, 2 + n);
    r[0] = (uint8_t)index; r[1] = (uint8_t)prev;
    copy_bytes(r + 2, edit_after, n);
}
/* Takes a page out: later pages move down a letter, the chain loses its entries and follows the rest. */
static void delete_page(pp_bank_t *b, int index)
{
    int n = 0;
    vel_drop(b, vcode(index, 0, 0), vcode(index + 1, 0, 0));
    vel_shift(b, index + 1, -1);
    for (int i = index; i + 1 < b->count; i++) copy_page(&b->pages[i], &b->pages[i + 1]);
    b->count--;
    blank_page(b, b->count);                /* a slot past the last is always blank */
    for (int i = 0; i < b->chain_len; i++) {
        int p = b->chain[i];
        if (p != index) b->chain[n++] = (uint8_t)(p > index ? p - 1 : p);
    }
    b->chain_len = (uint8_t)n;
    if (b->chain_cursor > n) b->chain_cursor = (uint8_t)n;
    if (b->chain_cursor < n) b->chain_pick = b->chain[b->chain_cursor];
    b->chain_pos = 0;
    if (b->sel >= b->count) b->sel = (uint8_t)(b->count - 1);
}
static void hist_apply(pp_bank_t *b, uint8_t *r, int undo)     /* r: the payload */
{
    switch (r[-1]) {
    case H_DEL:                             /* [index, chain, page]: undone, the page is back where it was */
        if (undo) {
            for (int i = b->count; i > r[0]; i--) copy_page(&b->pages[i], &b->pages[i - 1]);
            vel_shift(b, r[0], 1);
            get_state(b, r[0], r + 1 + CHAIN_BYTES);
            b->count++;
            get_chain(b, r + 1);
            b->chain_pos = 0;
        } else {                            /* its settings may have been turned since it came back */
            put_settings(r + 1 + CHAIN_BYTES, &b->pages[r[0]]);
            delete_page(b, r[0]);
        }
        b->sel = r[0];
        break;
    case H_NOTE: {                          /* [page, col, key, velocity] */
        pp_page_t *p = &b->pages[r[0]];
        uint32_t bit = 1u << r[2];
        if (p->notes[r[1]] & bit) { p->notes[r[1]] &= ~bit; vel_put(b, r[0], r[1], r[2], 0); }
        else { p->notes[r[1]] |= bit; vel_put(b, r[0], r[1], r[2], r[3]); }
        b->sel = r[0];
        b->cursor = r[1];
        break;
    }
    case H_VEL:
        if (r[3] == VEL_ALL) vel_range(b, r[0], r[1], r[2], undo ? r + 5 : 0, r[4]);
        else vel_put(b, r[0], r[1], r[3], undo ? r[5] : r[4]);
        b->sel = r[0];
        b->cursor = r[1];
        break;
    case H_PAGE:                            /* [gesture, page, before, after] */
        {
            const uint8_t *before = r + 2, *after = before + state_size(before);
            uint8_t now[STATE_SET];
            put_settings(now, &b->pages[r[1]]);
            get_state(b, r[1], undo ? before : after);
            if (same(before, after, STATE_SET)) get_settings(&b->pages[r[1]], now);   /* only a cut or paste brings
                                               settings with it (all four, so the section fits); else they stay */
        }
        b->sel = r[1];
        break;
    case H_ADD:                             /* [index, selected before, page]: the page is the last one again */
        if (undo) { put_settings(r + 2, &b->pages[r[0]]); blank_page(b, r[0]); b->count = r[0]; b->sel = r[1]; }
        else { get_state(b, r[0], r + 2); b->count = (uint8_t)(r[0] + 1); b->sel = r[0]; }
        break;
    case H_CHAIN: {                         /* [gesture, cursor, the other chain] */
        swap_chain(r + 2, b);
        int last = b->chain_len < PP_CHAIN_MAX ? b->chain_len : PP_CHAIN_MAX - 1;
        b->chain_cursor = (uint8_t)clamp(r[1], 0, last);
        if (b->chain_cursor < b->chain_len) b->chain_pick = b->chain[b->chain_cursor];
        b->chain_pos = 0;
        break;
    }
    }
    if (b->sel >= b->count) b->sel = (uint8_t)(b->count - 1);
    settle(b);
}

/* ---- editing ---- */
/* While the playhead is on the page shown, editing happens at the playhead; otherwise, or in live edit, the cursor is
 * free. */
static int on_playhead(const pp_bank_t *b) { return is_running(b) && b->play_page == b->sel && !b->live; }
int pp_edit_col(int mode)
{
    pp_bank_t *b = bank(mode);
    return on_playhead(b) ? b->pos : b->cursor;
}
void pp_set_pitch(int mode, int key)
{
    pp_init(mode);
    if (key >= 0 && key < PP_KEYS) bank(mode)->pitch_key = (uint8_t)key;
}
static int note_count(uint32_t notes)
{
    int n = 0;
    for (; notes; notes &= notes - 1) n++;
    return n;
}
static int note_add(pp_bank_t *b, int mode, int at, int key, int vel)   /* vel 0: full */
{
    volatile uint32_t *col = &sel_page(b)->notes[at];
    if (note_count(*col) >= (mode & 1 ? PP_VOICES_DRUM : PP_VOICES_SYNTH)) return -1;   /* more than can sound */
    vel_put(b, b->sel, at, key, vel);       /* before the note, so the tick never plays it at another */
    *col |= 1u << key;
    note_done(b, b->sel, at, key, vel);
    if (!on_playhead(b)) b->cursor = (uint8_t)((b->cursor + 1) % PP_COLS);
    return 0;
}
int pp_note_entry(int mode, int key)
{
    pp_bank_t *b = bank(mode);
    if (key < 0 || key >= PP_KEYS) return 0;
    pp_init(mode);
    b->pitch_key = (uint8_t)key;
    drop(b);
    int at = pp_edit_col(mode);
    volatile uint32_t *col = &sel_page(b)->notes[at];
    if (*col >> key & 1) {                  /* already there: erase it, and the cursor stays */
        note_done(b, b->sel, at, key, vel_get(b, b->sel, at, key));
        *col &= ~(1u << key);
        vel_put(b, b->sel, at, key, 0);
        return 0;
    }
    return note_add(b, mode, at, key, 0);
}
void pp_note_velocity(int mode, int page, int col, int key, int vel)
{
    pp_bank_t *b = bank(mode);
    if (page < 0 || page >= b->count || col < 0 || col >= PP_COLS || key < 0 || key >= PP_KEYS) return;
    if (vel < 1 || vel > 127) return;
    pp_page_t *p = &b->pages[page];
    if (!(p->notes[col] >> key & 1)) return;
    vel_put(b, page, col, key, vel);
    uint8_t *r = hist_last(b, H_NOTE);      /* the entry's record, so redo brings the note back as played */
    if (r && r[0] == page && r[1] == col && r[2] == key) r[3] = (uint8_t)vel;
}

/* ---- setting velocities ---- */
/* The notes of the page shown in columns at to at + n - 1 (key: only that one) get vel (0: full). Joining, it is the same
 * edit as the last one, which was on the same notes: that one's old velocities stay. Nothing is recorded when nothing
 * changes. -1: too many soft notes, and nothing changed. */
static int vel_change(pp_bank_t *b, int at, int n, int key, int vel, int join)
{
    uint8_t *r = join ? hist_last(b, H_VEL) : 0;
    const pp_page_t *p = sel_page(b);
    int all = key == VEL_ALL, page = b->sel, same = 1, notes = 0, soft = 0;
    for (int c = at; c < at + n; c++) {
        uint32_t m = all ? p->notes[c] : 1u << key;
        for (int k = 0; m; k++, m >>= 1) {
            if (!(m & 1)) continue;
            int was = vel_get(b, page, c, k);
            soft += was != 0;
            if (was != vel) same = 0;
            if (!r) edit_before[notes] = (uint8_t)was;    /* it holds more than a page's notes */
            notes++;
        }
    }
    if (!r && same) return 0;
    if (vel && b->vcount - soft + notes > PP_VELS) return -1;
    if (!r) {
        r = hist_push(b, H_VEL, 5 + notes);
        r[0] = (uint8_t)page; r[1] = (uint8_t)at; r[2] = (uint8_t)n; r[3] = (uint8_t)key;
        copy_bytes(r + 5, edit_before, notes);
    }
    r[4] = (uint8_t)vel;
    if (all) vel_range(b, page, at, n, 0, vel); else vel_put(b, page, at, key, vel);
    b->vel_join = 1;
    same = 1;
    for (int i = 0; same && i < notes; i++) same = r[5 + i] == vel;
    if (same) { hist_pop(b); b->vel_join = 0; }   /* turned back to where it was: no edit */
    return 0;
}
static int vel_kept(int vel) { return vel >= PP_VELOCITY ? 0 : vel < 1 ? 1 : vel; }
int pp_vel_enter(int mode, int key, int vel)
{
    pp_bank_t *b = bank(mode);
    if (key < 0 || key >= PP_KEYS) return 0;
    pp_init(mode);
    b->pitch_key = (uint8_t)key;
    drop(b);
    int at = pp_edit_col(mode);
    if (!(sel_page(b)->notes[at] >> key & 1)) {
        if (vel_kept(vel) && b->vcount >= PP_VELS) return PP_OP_FULL;
        return note_add(b, mode, at, key, vel_kept(vel));
    }
    if (vel_change(b, at, 1, key, vel_kept(vel), 0)) return PP_OP_FULL;
    b->vel_join = 0;
    if (!on_playhead(b)) b->cursor = (uint8_t)((b->cursor + 1) % PP_COLS);
    return 0;
}
int pp_vel_pick(int mode, int key)
{
    pp_bank_t *b = bank(mode);
    pp_set_pitch(mode, key);
    if (key < 0 || key >= PP_KEYS || is_running(b)) return 0;
    int there = sel_page(b)->notes[b->cursor] >> key & 1;
    if (there || b->pick) drop(b);          /* a key with no note there leaves a highlight alone */
    if (!there) return 0;
    b->pick = (uint8_t)(key + 1);
    int v = vel_get(b, b->sel, b->cursor, key);
    return v ? v : PP_VELOCITY;
}
void pp_vel_unpick(int mode) { if (bank(mode)->pick) drop(bank(mode)); }
int pp_vel_apply(int mode, int vel)
{
    pp_bank_t *b = bank(mode);
    int at, n, notes = 0;
    if (is_running(b)) return 0;
    if (pp_selection(mode, &at, &n)) {
        for (int c = at; c < at + n; c++) notes += note_count(sel_page(b)->notes[c]);
        if (!notes) return 0;
        return vel_change(b, at, n, VEL_ALL, vel_kept(vel), b->vel_join) ? PP_OP_FULL : notes;
    }
    if (!b->pick || !(sel_page(b)->notes[b->cursor] >> (b->pick - 1) & 1)) return 0;
    return vel_change(b, b->cursor, 1, b->pick - 1, vel_kept(vel), b->vel_join) ? PP_OP_FULL : 1;
}
/* one step along the chain: past the section's end, the next occurrence's first step; before its start, the previous
 * occurrence's last. Steps outside the section still move within the grid. */
static void chain_step(pp_bank_t *b, int at, int step)
{
    const pp_page_t *p = sel_page(b);
    int c = b->cursor, s = p->start, e = s + p->len - 1, len = b->chain_len;
    if (step > 0 ? c != e : c != s) { b->cursor = (uint8_t)((c + step + PP_COLS) % PP_COLS); b->edit_occ = (int8_t)at; return; }
    int page = b->chain[at], n = 0;         /* repeats in a row are one visit: A > B > B > C walks A, B, C */
    do at = (at + step + len) % len; while (b->chain[at] == page && ++n < len);
    b->edit_occ = (int8_t)at;
    b->sel = b->chain[at];
    p = sel_page(b);
    b->cursor = (uint8_t)(step > 0 ? p->start : p->start + p->len - 1);
}
void pp_move_cursor(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    drop(b);
    if (on_playhead(b)) return;
    int step = delta < 0 ? -1 : 1;
    for (int i = delta < 0 ? -delta : delta; i > 0; i--) {
        int at = b->solo ? -1 : cursor_occ(b);
        if (at < 0) { b->cursor = (uint8_t)((b->cursor + step + PP_COLS) % PP_COLS); continue; }
        int was = b->sel;
        chain_step(b, at, step);
        if (b->sel != was && is_running(b)) b->follow = 0;    /* as changing page by hand */
        if (on_playhead(b)) return;         /* arrived on the page playing: editing is at the playhead now */
    }
}
void pp_live_move(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (on_playhead(b)) {                   /* the cursor starts from where the playhead is */
        b->cursor = b->pos & (PP_COLS - 1);
        b->edit_occ = b->chain_pos;
        if (b->chain_len) b->follow = 0;    /* the grid stays on this page while the chain goes on */
        b->live = 1;
    }
    pp_move_cursor(mode, delta);
}
void pp_set_solo(int mode, int on)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->solo = (uint8_t)(on != 0);
}
void pp_erase_move(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (on_playhead(b)) return;
    drop(b);
    int step = delta < 0 ? -1 : 1;
    page_before(b, b->sel, G_ERASE);
    for (int i = delta < 0 ? -delta : delta; i > 0; i--) {
        clear_col(b, b->sel, b->cursor);
        b->cursor = (uint8_t)((b->cursor + step + PP_COLS) % PP_COLS);
    }
    page_after(b);
}
void pp_add_swing(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    pp_page_t *p = sel_page(b);
    p->swing = (uint8_t)clamp(p->swing + delta, PP_SWING_MIN, PP_SWING_MAX);
}
/* a column's notes and velocities, moved as one */
typedef struct { uint32_t notes; uint8_t vel[PP_KEYS]; } col_t;
static void col_get(col_t *t, const pp_bank_t *b, int page, int c)
{
    t->notes = b->pages[page].notes[c];
    for (int k = 0; k < PP_KEYS; k++) t->vel[k] = (uint8_t)vel_get(b, page, c, k);
}
static void col_put(pp_bank_t *b, int page, int c, const col_t *t)
{
    clear_col(b, page, c);
    b->pages[page].notes[c] = t->notes;
    for (int k = 0; k < PP_KEYS; k++) if (t->vel[k]) vel_put(b, page, c, k, t->vel[k]);
}
static void col_move(pp_bank_t *b, int page, int d, int s)
{
    col_t t;
    col_get(&t, b, page, s);
    col_put(b, page, d, &t);
}
static void rotate(pp_bank_t *b, int page, int delta)
{
    const pp_page_t *p = &b->pages[page];
    int s = p->start, n = p->len, step = delta < 0 ? -1 : 1;
    col_t t;
    for (int i = delta < 0 ? -delta : delta; i > 0; i--) {
        if (step > 0) {
            col_get(&t, b, page, s + n - 1);
            for (int c = s + n - 1; c > s; c--) col_move(b, page, c, c - 1);
            col_put(b, page, s, &t);
        } else {
            col_get(&t, b, page, s);
            for (int c = s; c < s + n - 1; c++) col_move(b, page, c, c + 1);
            col_put(b, page, s + n - 1, &t);
        }
    }
}
void pp_rotate(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    page_before(b, b->sel, G_ROTATE);
    rotate(b, b->sel, delta);
    page_after(b);
}
void pp_add_length(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    pp_page_t *p = sel_page(b);
    p->len = (uint8_t)clamp(p->len + delta, 1, PP_COLS - p->start);
}
void pp_move_section(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    pp_page_t *p = sel_page(b);
    p->start = (uint8_t)clamp(p->start + delta, 0, PP_COLS - p->len);
}
void pp_add_dir(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    pp_page_t *p = sel_page(b);
    p->dir = (uint8_t)clamp(p->dir + delta, 0, PP_DIRS - 1);
}
void pp_cursor_home(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return;
    drop(b);
    if (b->chain_len && !b->solo) { b->sel = b->chain[0]; b->edit_occ = 0; }   /* where playback starts */
    b->cursor = 0;
}
void pp_page_prev(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b) && b->chain_len) b->follow = 0;
    drop(b);
    if (b->sel) b->sel--;
}
int pp_page_next(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b) && b->chain_len) b->follow = 0;
    drop(b);
    if (b->sel + 1 < b->count) { b->sel++; return 0; }
    if (b->count >= PP_PAGES) return -1;
    page_defaults(&b->pages[b->count]);     /* its notes are still zero: a page undone or deleted leaves its slot blank */
    b->count++;
    b->sel++;
    page_added(b, b->sel, b->sel - 1);
    return 1;
}

void pp_clear(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->hold = 0;
    b->down = 0;
    silence(b);
    b->chain_len = 0;
    b->chain_cursor = 0;
    b->chain_pick = 0;
    b->chain_pos = 0;
    b->sel = 0;
    b->play_page = 0;
    b->count = 1;
    b->cursor = 0;
    b->pitch_key = PP_ROOT_KEY;
    b->transpose = 0;
    b->follow = 1;
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    b->vcount = 0;
    for (int i = 0; i < PP_PAGES; i++) blank_page(b, i);
    b->has_clip = 0;
    drop(b);
    b->hist_top = b->hist_end = 0;
    b->trig = b->trig_rot = b->trig_mode = 0;
    trig_restart(b);
    place_first(b);
}

/* ---- the rhythm's settings: a change while playing takes effect from the next step ---- */
void pp_trig_pick(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->trig = (uint8_t)clamp(b->trig + delta, 0, PP_TRIGS - 1);
    int n = pp_trig_len(b->trig);
    b->trig_rot = (uint8_t)(b->trig_rot % n);
    b->trig_pos = (uint8_t)(b->trig_pos % n);
}
void pp_trig_rotate(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int n = pp_trig_len(b->trig);
    b->trig_rot = (uint8_t)(((b->trig_rot + delta) % n + n) % n);
}
void pp_trig_set_mode(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->trig_mode = (uint8_t)clamp(b->trig_mode + delta, 0, PP_TRIG_MODES - 1);
}
void pp_rhythm_view(int mode, int on)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->view = on ? PP_VIEW_RHYTHM : PP_VIEW_GRID;
}
/* The page shown, played once on its own from the rhythm's first step, in its direction: a column whose every visit
 * falls on a rest is cleared. */
int pp_trig_bake(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (!b->trig) return PP_OP_EMPTY;
    if (b->trig_mode != PP_TRIG_MUTE) return PP_OP_FULL;
    pp_page_t *p = sel_page(b);
    int s = p->start, e = s + p->len, step = 0;
    uint32_t visited = 0, played = 0;
    int at = p->dir == PP_DIR_REVERSE ? e - 1 : s, back = 0;
    for (;;) {                              /* as advance() walks one cycle */
        visited |= 1u << at;
        if (trig_dot(b->trig, b->trig_rot, step++)) played |= 1u << at;
        if (p->dir == PP_DIR_REVERSE) { if (at - 1 < s) break; at--; }
        else if (p->dir == PP_DIR_CYCLE) {
            if (!back && at + 1 < e) { at++; continue; }
            back = 1;
            if (at - 1 <= s) break;
            at--;
        } else { if (at + 1 >= e) break; at++; }
    }
    page_before(b, b->sel, G_ONCE);
    for (int c = 0; c < PP_COLS; c++)
        if ((visited & ~played) >> c & 1) clear_col(b, b->sel, c);
    page_after(b);
    b->trig = 0;                            /* written in: playing it through the rhythm too would mute it twice */
    b->trig_rot = 0;
    return PP_OP_OK;
}

/* ---- page operations: only while stopped, so the tick never sees a page move or go ---- */
/* notes and settings, by hand: a struct copy could call memcpy. Velocities are the caller's (they live apart) */
static void copy_page(pp_page_t *d, const pp_page_t *s)
{
    for (int c = 0; c < PP_COLS; c++) d->notes[c] = s->notes[c];
    d->start = s->start;
    d->len = s->len;
    d->swing = s->swing;
    d->dir = s->dir;
}
static void to_clip(pp_bank_t *b)          /* the page shown, with its velocities */
{
    copy_page(&b->clip, sel_page(b));
    for (int c = 0; c < PP_COLS; c++)
        for (int k = 0; k < PP_KEYS; k++) b->clip_vel[c][k] = (uint8_t)vel_get(b, b->sel, c, k);
    b->has_clip = 1;
    b->clip_cols = 0;
}
static void from_clip(pp_bank_t *b, int page)
{
    vel_drop(b, vcode(page, 0, 0), vcode(page + 1, 0, 0));
    copy_page(&b->pages[page], &b->clip);
    for (int c = 0; c < PP_COLS; c++)
        for (int k = 0; k < PP_KEYS; k++) if (b->clip_vel[c][k]) vel_put(b, page, c, k, b->clip_vel[c][k]);
}
/* after the page count or the selection changed */
static void settle(pp_bank_t *b)
{
    drop(b);
    if (b->chain_pick >= b->count) b->chain_pick = (uint8_t)(b->count - 1);
    b->play_page = b->sel;
    place_first(b);
}
int pp_page_blank(int mode, int page)
{
    if (page < 0 || page >= PP_PAGES) return 1;
    const pp_page_t *p = &bank(mode)->pages[page];
    for (int c = 0; c < PP_COLS; c++)
        if (p->notes[c]) return 0;
    return 1;
}
int pp_page_copy(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    to_clip(b);
    return PP_OP_OK;
}
int pp_page_cut(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    page_before(b, b->sel, G_ONCE);
    to_clip(b);
    blank_page(b, b->sel);
    page_after(b);
    return PP_OP_OK;
}
int pp_page_paste(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (!b->has_clip) return PP_OP_EMPTY;
    page_before(b, b->sel, G_ONCE);
    from_clip(b, b->sel);
    page_after(b);
    return PP_OP_OK;
}
int pp_page_paste_new(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (!b->has_clip) return PP_OP_EMPTY;
    if (b->count >= PP_PAGES) return PP_OP_FULL;
    int prev = b->sel;
    from_clip(b, b->count);
    b->sel = b->count++;
    page_added(b, b->sel, prev);
    settle(b);
    return PP_OP_OK;
}
int pp_page_delete(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (b->count < 2) return PP_OP_EMPTY;
    int at = b->sel;
    int n = put_state(edit_after, b, at);
    uint8_t *r = hist_push(b, H_DEL, 1 + CHAIN_BYTES + n);
    r[0] = (uint8_t)at;
    put_chain(r + 1, b);
    copy_bytes(r + 1 + CHAIN_BYTES, edit_after, n);
    delete_page(b, at);
    settle(b);
    return PP_OP_OK;
}
/* ---- highlighting: steps of the page shown, copied to the clipboard from its column 0 ---- */
void pp_select_move(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return;
    if (!b->sel_on) { b->anchor = b->cursor; b->sel_on = 1; }
    b->pick = b->vel_join = 0;
    b->cursor = (uint8_t)clamp(b->cursor + delta, 0, PP_COLS - 1);
}
int pp_selection(int mode, int *at, int *n)
{
    const pp_bank_t *b = bank(mode);
    if (!b->sel_on) return 0;
    int a = b->anchor, c = b->cursor;
    *at = a < c ? a : c;
    *n = (a < c ? c - a : a - c) + 1;
    return 1;
}
static void range_to_clip(pp_bank_t *b, int at, int n)
{
    for (int i = 0; i < PP_COLS; i++) {
        b->clip.notes[i] = i < n ? b->pages[b->sel].notes[at + i] : 0;
        for (int k = 0; k < PP_KEYS; k++) b->clip_vel[i][k] = i < n ? (uint8_t)vel_get(b, b->sel, at + i, k) : 0;
    }
    b->has_clip = 1;
    b->clip_cols = (uint8_t)n;
}
int pp_range_copy(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int at, n;
    if (is_running(b)) return PP_OP_RUNNING;
    if (!pp_selection(mode, &at, &n)) return PP_OP_EMPTY;
    range_to_clip(b, at, n);
    drop(b);
    return PP_OP_OK;
}
int pp_range_cut(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int at, n;
    if (is_running(b)) return PP_OP_RUNNING;
    if (!pp_selection(mode, &at, &n)) return PP_OP_EMPTY;
    range_to_clip(b, at, n);
    page_before(b, b->sel, G_ONCE);
    for (int c = at; c < at + n; c++) clear_col(b, b->sel, c);
    page_after(b);
    drop(b);
    b->cursor = (uint8_t)at;
    return PP_OP_OK;
}
int pp_range_paste(int mode, int insert)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (!b->has_clip || !b->clip_cols) return PP_OP_EMPTY;
    int at = b->cursor, n = b->clip_cols, page = b->sel;
    for (int i = 0; i < n; i++) if (note_count(b->clip.notes[i]) > (mode & 1 ? PP_VOICES_DRUM : PP_VOICES_SYNTH)) return PP_OP_VOICES;
    page_before(b, page, G_ONCE);
    if (insert) for (int c = PP_COLS - 1; c >= at + n; c--) col_move(b, page, c, c - n);
    for (int i = 0; i < n && at + i < PP_COLS; i++) {
        col_t t;
        t.notes = b->clip.notes[i];
        for (int k = 0; k < PP_KEYS; k++) t.vel[k] = b->clip_vel[i][k];
        col_put(b, page, at + i, &t);
    }
    page_after(b);
    drop(b);
    return PP_OP_OK;
}

int pp_undo(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (!b->hist_top) return PP_OP_EMPTY;
    uint8_t *r = last_rec(b);
    b->hist_top = (uint16_t)(r - b->hist);
    hist_apply(b, r + 3, 1);
    return PP_OP_OK;
}
int pp_redo(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    if (is_running(b)) return PP_OP_RUNNING;
    if (b->hist_top == b->hist_end) return PP_OP_EMPTY;
    uint8_t *r = b->hist + b->hist_top;
    b->hist_top = (uint16_t)(b->hist_top + rec_size(r));
    hist_apply(b, r + 3, 0);
    return PP_OP_OK;
}

/* ---- chain: keys run on another thread than ticks, so the tick may see an edit half done. Every entry is always a
 * page that exists and pages are removed only while stopped, so the worst it can do is pick a neighbouring occurrence once. ---- */
void pp_view_toggle(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->view = (uint8_t)(b->view >= PP_VIEWS ? PP_VIEW_CHAIN : (b->view + 1) % PP_VIEWS);   /* the rhythm view: as the grid */
    if (b->view == PP_VIEW_CHAIN) b->chain_pick = b->chain_cursor < b->chain_len ? b->chain[b->chain_cursor] : b->sel;
}
void pp_chain_move(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int last = b->chain_len < PP_CHAIN_MAX ? b->chain_len : PP_CHAIN_MAX - 1;
    b->chain_cursor = (uint8_t)clamp(b->chain_cursor + delta, 0, last);
    if (b->chain_cursor < b->chain_len) b->chain_pick = b->chain[b->chain_cursor];
}
void pp_chain_pick(int mode, int delta)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->chain_pick = (uint8_t)clamp(b->chain_pick + delta, 0, b->count - 1);
    if (b->chain_cursor < b->chain_len) {
        chain_before(b, G_PICK);
        b->chain[b->chain_cursor] = b->chain_pick;
        chain_after(b);
    }
}
int pp_chain_insert(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int len = b->chain_len, at = b->chain_cursor;
    if (len >= PP_CHAIN_MAX) return -1;
    chain_before(b, G_ONCE);
    for (int i = len; i > at; i--) b->chain[i] = b->chain[i - 1];
    b->chain[at] = b->chain_pick;
    if (!len) b->chain_pos = -1;                            /* the page looping is no occurrence: the chain starts at its first */
    else if (at <= b->chain_pos) b->chain_pos++;            /* the occurrence playing moved along */
    b->chain_len = (uint8_t)(len + 1);
    if (at + 1 < PP_CHAIN_MAX) b->chain_cursor = (uint8_t)(at + 1);
    return 0;
}
void pp_chain_remove(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    int len = b->chain_len, at = b->chain_cursor;
    if (at >= len) return;
    chain_before(b, G_ONCE);
    for (int i = at; i + 1 < len; i++) b->chain[i] = b->chain[i + 1];
    if (at <= b->chain_pos) b->chain_pos--;                 /* removing the one playing: it finishes, then its successor */
    b->chain_len = (uint8_t)(len - 1);
    if (at < b->chain_len) b->chain_pick = b->chain[at];
}
void pp_resume_follow(int mode)
{
    pp_bank_t *b = bank(mode);
    pp_init(mode);
    b->follow = 1;
    b->live = 0;
    if (is_running(b) && b->chain_len) b->sel = b->play_page;
}
