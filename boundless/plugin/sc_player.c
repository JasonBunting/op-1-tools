/* See sc_player.h. Keys arrive on the KeyHandler thread and ticks on the sequencer thread, so every path that ends
 * playback releases its notes itself, and sc_tick also releases anything left sounding after playback ended.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "sc_player.h"

sc_bank_t sc_bank[2];

static sc_bank_t *bank(int mode) { return &sc_bank[mode & 1]; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int is_running(const sc_bank_t *b) { return b->hold || b->down; }
/* the highlight, the picked note and a velocity turn under way all end with any cursor move or other edit */
static void drop(sc_bank_t *b) { b->sel_on = b->pick = b->vel_join = 0; }
static int bits(uint32_t v)
{
    int n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

void sc_init(int mode)
{
    sc_bank_t *b = bank(mode);
    if (b->init) return;
    b->pitch_key = SC_ROOT_KEY;
    b->swing = SC_SWING_NONE;
    b->end = SC_BAR;
    b->init = 1;
}
int sc_running(int mode) { return is_running(bank(mode)); }
int sc_has_notes(int mode) { return bank(mode)->init && bank(mode)->total; }

/* ---- velocities: only those below full are kept, sorted, so a lookup is a binary search ---- */
static int vel_find(const sc_bank_t *b, int code)        /* the first entry at or after code */
{
    int lo = 0, hi = b->vcount;
    while (lo < hi) {
        int mid = (lo + hi) >> 1;
        if (b->vcode[mid] < code) lo = mid + 1; else hi = mid;
    }
    return lo;
}
static int vel_get(const sc_bank_t *b, int step, int key)   /* 0: full */
{
    int code = step << 5 | key, i = vel_find(b, code);
    return i < b->vcount && b->vcode[i] == code ? b->vval[i] : 0;
}
static void vel_put(sc_bank_t *b, int step, int key, int vel)   /* vel 0 or SC_VELOCITY: none kept */
{
    int code = step << 5 | key, i = vel_find(b, code), n = b->vcount;
    int keep = vel > 0 && vel < SC_VELOCITY, there = i < n && b->vcode[i] == code;
    if (there && keep) { b->vval[i] = (uint8_t)vel; return; }
    if (there) {
        for (int j = i; j + 1 < n; j++) { b->vcode[j] = b->vcode[j + 1]; b->vval[j] = b->vval[j + 1]; }
        b->vcount = (uint16_t)(n - 1);
    } else if (keep && n < SC_NOTES_MAX) {
        for (int j = n; j > i; j--) { b->vcode[j] = b->vcode[j - 1]; b->vval[j] = b->vval[j - 1]; }
        b->vcode[i] = (uint16_t)code;
        b->vval[i] = (uint8_t)vel;
        b->vcount = (uint16_t)(n + 1);
    }
}
/* The velocities of every note on steps at to at + n - 1, rewritten in one pass: v has one per note in order (0: full);
 * without v they all get vel. Putting them one by one would move the rest of the list for each. */
static void vel_range(sc_bank_t *b, int at, int n, const uint8_t *v, int vel)
{
    int lo = vel_find(b, at << 5), hi = vel_find(b, (at + n) << 5), count = b->vcount, keep = 0, i = lo;
    const uint8_t *p = v;
    for (int s = at; s < at + n; s++)
        for (uint32_t m = b->steps[s]; m; m &= m - 1) {
            int x = p ? *p++ : vel;
            keep += x > 0 && x < SC_VELOCITY;
        }
    int d = keep - (hi - lo);
    if (d > 0) for (int j = count - 1; j >= hi; j--) { b->vcode[j + d] = b->vcode[j]; b->vval[j + d] = b->vval[j]; }
    if (d < 0) for (int j = hi; j < count; j++) { b->vcode[j + d] = b->vcode[j]; b->vval[j + d] = b->vval[j]; }
    p = v;
    for (int s = at; s < at + n; s++) {
        uint32_t m = b->steps[s];
        for (int k = 0; m; k++, m >>= 1) {
            if (!(m & 1)) continue;
            int x = p ? *p++ : vel;
            if (x <= 0 || x >= SC_VELOCITY) continue;
            b->vcode[i] = (uint16_t)(s << 5 | k);
            b->vval[i++] = (uint8_t)x;
        }
    }
    b->vcount = (uint16_t)(count + d);
}
int sc_vel(int mode, int step, int key)
{
    int v = vel_get(bank(mode), step, key);
    return v ? v : SC_VELOCITY;
}

/* ---- the grid: every change goes through these, which keep the note count, the velocities and the loop end ---- */
static int last_step(const sc_bank_t *b)
{
    for (int s = SC_STEPS - 1; s >= 0; s--) if (b->steps[s]) return s;
    return -1;
}
int sc_last_step(int mode) { return last_step(bank(mode)); }
static void update_end(sc_bank_t *b)
{
    int last = last_step(b);
    b->end = (uint16_t)(last < 0 ? SC_BAR : (last / SC_BAR + 1) * SC_BAR);
}
static void note_set(sc_bank_t *b, int step, int key, int vel)
{
    if (!(b->steps[step] >> key & 1)) b->total++;
    b->steps[step] |= 1u << key;
    vel_put(b, step, key, vel);
}
static void note_clear(sc_bank_t *b, int step, int key)
{
    if (!(b->steps[step] >> key & 1)) return;
    b->steps[step] &= ~(1u << key);
    b->total--;
    vel_put(b, step, key, 0);
}

static void silence(sc_bank_t *b)
{
    if (!b->sounding) return;
    b->sounding = 0;
    for (int k = 0; k < SC_KEYS; k++) {
        int id = b->ids[k] - 1;
        b->ids[k] = 0;                      /* cleared first: a preempting thread cannot release it twice */
        if (id >= 0) sc_out_off(id);
    }
}
static void ended(sc_bank_t *b)             /* as stock: once playback ends, the transposition goes back to none */
{
    silence(b);
    b->transpose = 0;
}
/* stopped anywhere: the cursor stays where playback was */
static void stopped(sc_bank_t *b)
{
    b->cursor = b->pos;
    ended(b);
}
static void begin(sc_bank_t *b, int at)     /* at: the step to start from; past the white line, the first */
{
    silence(b);
    b->from = b->pos = (uint16_t)(at < b->end ? at : 0);
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
}

void sc_tick(int mode)
{
    sc_bank_t *b = bank(mode), *o = bank(!(mode & 1));
    /* Ticks only reach the current mode's player: a note left in the other mode would never get its note-off. */
    if (o->started) { o->started = 0; o->elapsed = 0; o->odd ^= 1; }
    silence(o);
    if (!b->init || !is_running(b)) { silence(b); return; }
    if (b->started) {
        b->elapsed++;
        if (b->elapsed >= b->step_len) {        /* as stock: notes last the whole step, released just before the next */
            silence(b);
            b->elapsed = 0;
            b->started = 0;
            b->pos = (uint16_t)(b->pos + 1 >= b->end ? 0 : b->pos + 1);
        }
    }
    if (!b->started) {
        int at = b->pos;
        if (at >= b->end || at >= SC_STEPS) at = b->pos = b->from = 0;   /* the notes past it were erased */
        uint32_t notes = b->steps[at];
        for (int k = 0; notes && k < SC_KEYS; k++, notes >>= 1) {
            if (!(notes & 1)) continue;
            int v = vel_get(b, at, k);
            int id = sc_out_on(mode, k, b->transpose, v ? v : SC_VELOCITY);
            if (id >= 0) { b->ids[k] = (int16_t)(id + 1); b->sounding = 1; }
        }
        if (b->odd) b->step_len = b->pair_rest;     /* swing moves the middle of each pair of steps (as Pattern+) */
        else {
            int first = SC_PAIR_TICKS * b->swing / 100;
            b->step_len = (uint8_t)first;
            b->pair_rest = (uint8_t)(SC_PAIR_TICKS - first);
        }
        b->odd ^= 1;
        b->started = 1;
    }
}

void sc_key_down(int mode, int key)
{
    sc_bank_t *b = bank(mode);
    if (key < 0 || key >= SC_KEYS) return;
    sc_init(mode);
    b->transpose = (int8_t)(key - SC_ROOT_KEY);
    if (!is_running(b)) begin(b, 0);        /* a key plays the grid from its first step, as stock, and leaves the
                                               screen as it was: no highlight or pick is dropped */
    b->down |= 1u << key;
}
void sc_key_up(int mode, int key)
{
    sc_bank_t *b = bank(mode);
    if (key < 0 || key >= SC_KEYS || !(b->down >> key & 1)) return;
    b->down &= ~(1u << key);
    if (!is_running(b)) ended(b);           /* and leaves the cursor where it was */
}
void sc_set_hold(int mode, int on)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    int was = is_running(b);
    if (on && !was) { drop(b); begin(b, b->cursor); }   /* HOLD, on the screen, ends a highlight */
    b->hold = (uint8_t)(on != 0);
    if (!is_running(b)) { if (was) stopped(b); else ended(b); }
}
void sc_rewind(int mode)
{
    sc_bank_t *b = bank(mode);
    if (!b->init) return;
    begin(b, is_running(b) && !b->hold ? 0 : b->cursor);   /* a key's playback starts over from the first step */
}
void sc_silence_all(int mode)
{
    sc_bank_t *b = bank(mode);
    int was = is_running(b);
    b->down = 0;
    b->hold = 0;
    if (was) stopped(b); else ended(b);
    b->elapsed = 0;
    b->started = 0;
    b->odd = 0;
    b->pos = 0;
}

/* ---- history: records are [size (2 bytes), kind, payload, size (2 bytes)], so it walks either way. Strictly last in,
 * first out, so each record finds things as it left them. Undo and redo run stopped only. ----
 *   H_NOTE  [step (2), key, velocity]: a toggle
 *   H_ERASE [count (2), then per step: step (2), notes (3), a velocity per note (0: full)]: undo puts them back
 *   H_SPAN  [at (2), steps (2), the steps before, the steps after (each as H_ERASE's)]: a cut or a paste over
 *   H_INSERT [at (2), steps (2), the steps inserted]: undo takes them out again, pulling the rest back
 *   H_VEL   [at (2), steps (2), key or VEL_ALL, the new velocity, the old one of each note in order (0: full)] */
enum { H_NOTE = 1, H_ERASE, H_SPAN, H_INSERT, H_VEL };
#define VEL_ALL 0xFF                        /* every note on those steps */
static int rec_size(const uint8_t *p) { return p[0] | p[1] << 8; }
static void put_size(uint8_t *r, int size)
{
    r[0] = r[size - 2] = (uint8_t)size;
    r[1] = r[size - 1] = (uint8_t)(size >> 8);
}
/* a new record of n payload bytes, once what was undone is forgotten and, until it fits, the oldest. -> its payload */
static uint8_t *hist_push(sc_bank_t *b, int kind, int n)
{
    int size = n + 5, top = b->hist_top;
    while (top + size > SC_HISTORY) {
        int drop = rec_size(b->hist);
        for (int i = drop; i < top; i++) b->hist[i - drop] = b->hist[i];
        top -= drop;
    }
    uint8_t *r = b->hist + top;
    put_size(r, size);
    r[2] = (uint8_t)kind;
    b->hist_top = b->hist_end = (uint16_t)(top + size);
    return r + 3;
}
static volatile uint8_t erasing[2];         /* the last edit was an erase: the next joins it */
static uint8_t *last_rec(sc_bank_t *b) { return b->hist + b->hist_top - rec_size(b->hist + b->hist_top - 2); }
static void note_done(sc_bank_t *b, int step, int key, int vel)
{
    uint8_t *r = hist_push(b, H_NOTE, 4);
    r[0] = (uint8_t)step; r[1] = (uint8_t)(step >> 8); r[2] = (uint8_t)key; r[3] = (uint8_t)vel;
}
static int put_step(uint8_t *d, const sc_bank_t *b, int step)   /* -> bytes */
{
    uint32_t n = b->steps[step];
    uint8_t *s = d;
    *d++ = (uint8_t)step; *d++ = (uint8_t)(step >> 8);
    *d++ = (uint8_t)n; *d++ = (uint8_t)(n >> 8); *d++ = (uint8_t)(n >> 16);
    for (int k = 0; n; k++, n >>= 1) if (n & 1) *d++ = (uint8_t)vel_get(b, step, k);
    return (int)(d - s);
}
static int step_bytes(const uint8_t *e) { return 5 + bits((uint32_t)(e[2] | e[3] << 8 | e[4] << 16)); }
/* A step about to be erased goes into the erase record: the last one when the last edit was an erase (turns in a row
 * are one edit) and it has room, else a new one. */
static uint8_t erase_buf[5 + SC_KEYS];
static void erase_done(sc_bank_t *b, int step, int joining)
{
    int n = put_step(erase_buf, b, step);
    if (joining && b->hist_top && b->hist_end == b->hist_top && b->hist_top + n <= SC_HISTORY) {
        uint8_t *r = last_rec(b);
        if (r[2] == H_ERASE) {
            int size = rec_size(r), count = r[3] | r[4] << 8;
            uint8_t *d = r + size - 2;              /* over the old trailing size */
            for (int i = 0; i < n; i++) d[i] = erase_buf[i];
            count++;
            r[3] = (uint8_t)count; r[4] = (uint8_t)(count >> 8);
            put_size(r, size + n);
            b->hist_top = b->hist_end = (uint16_t)(b->hist_top + n);
            return;
        }
    }
    uint8_t *r = hist_push(b, H_ERASE, 2 + n);
    r[0] = 1; r[1] = 0;
    for (int i = 0; i < n; i++) r[2 + i] = erase_buf[i];
}
static void step_wipe(sc_bank_t *b, int step)
{
    for (int k = 0; k < SC_KEYS; k++) note_clear(b, step, k);
}
static const uint8_t *skip_entries(const uint8_t *e)
{
    int count = e[0] | e[1] << 8;
    for (e += 2; count; count--) e += step_bytes(e);
    return e;
}
static void put_entries(sc_bank_t *b, const uint8_t *e)   /* onto blank steps */
{
    int count = e[0] | e[1] << 8;
    for (e += 2; count; count--, e += step_bytes(e)) {
        int step = e[0] | e[1] << 8;
        uint32_t n = (uint32_t)(e[2] | e[3] << 8 | e[4] << 16);
        const uint8_t *v = e + 5;
        for (int k = 0; n; k++, n >>= 1) if (n & 1) note_set(b, step, k, *v++);
    }
}
static void shift_right(sc_bank_t *b, int at, int n)    /* the steps from at move n later; nothing is past the end */
{
    for (int s = SC_STEPS - 1; s >= at + n; s--) b->steps[s] = b->steps[s - n];
    for (int s = at; s < at + n && s < SC_STEPS; s++) b->steps[s] = 0;
    for (int i = vel_find(b, at << 5); i < b->vcount; i++) b->vcode[i] = (uint16_t)(b->vcode[i] + (n << 5));
}
static void shift_left(sc_bank_t *b, int at, int n)     /* the n steps at at go; the rest move back */
{
    for (int s = at; s < at + n; s++) step_wipe(b, s);
    for (int s = at; s + n < SC_STEPS; s++) b->steps[s] = b->steps[s + n];
    for (int s = SC_STEPS - n; s < SC_STEPS; s++) b->steps[s] = 0;
    for (int i = vel_find(b, at << 5); i < b->vcount; i++) b->vcode[i] = (uint16_t)(b->vcode[i] - (n << 5));
}
static void hist_apply(sc_bank_t *b, uint8_t *r, int undo)     /* r: the payload */
{
    drop(b);
    if (r[-1] == H_VEL) {
        int at = r[0] | r[1] << 8, n = r[2] | r[3] << 8;
        if (r[4] == VEL_ALL) vel_range(b, at, n, undo ? r + 6 : 0, r[5]);
        else vel_put(b, at, r[4], undo ? r[6] : r[5]);
        b->cursor = (uint16_t)at;
        return;                             /* no note came or went */
    }
    if (r[-1] == H_SPAN || r[-1] == H_INSERT) {
        int at = r[0] | r[1] << 8, n = r[2] | r[3] << 8;
        if (r[-1] == H_SPAN) {
            const uint8_t *after = skip_entries(r + 4);
            for (int s = at; s < at + n; s++) step_wipe(b, s);
            put_entries(b, undo ? r + 4 : after);
        } else if (undo) shift_left(b, at, n);
        else { shift_right(b, at, n); put_entries(b, r + 4); }
        b->cursor = (uint16_t)at;
    } else if (r[-1] == H_NOTE) {
        int step = r[0] | r[1] << 8, key = r[2];
        if (b->steps[step] >> key & 1) note_clear(b, step, key); else note_set(b, step, key, r[3]);
        b->cursor = (uint16_t)step;
    } else {                                /* H_ERASE: undone, each step gets its notes back; redone, cleared again */
        int count = r[0] | r[1] << 8;
        uint8_t *e = r + 2;
        for (int i = 0; i < count; i++, e += step_bytes(e)) {
            int step = e[0] | e[1] << 8;
            uint32_t n = (uint32_t)(e[2] | e[3] << 8 | e[4] << 16);
            const uint8_t *v = e + 5;
            if (!undo) { step_wipe(b, step); continue; }
            for (int k = 0; n; k++, n >>= 1) if (n & 1) note_set(b, step, k, *v++);
            b->cursor = (uint16_t)step;
        }
        if (!undo) b->cursor = (uint16_t)(r[2] | r[3] << 8);
    }
    update_end(b);
}
int sc_undo(int mode)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return SC_RUNNING;
    if (!b->hist_top) return SC_EMPTY;
    erasing[mode & 1] = 0;
    uint8_t *r = last_rec(b);
    b->hist_top = (uint16_t)(r - b->hist);
    hist_apply(b, r + 3, 1);
    return SC_OK;
}
int sc_redo(int mode)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return SC_RUNNING;
    if (b->hist_top == b->hist_end) return SC_EMPTY;
    erasing[mode & 1] = 0;
    uint8_t *r = b->hist + b->hist_top;
    b->hist_top = (uint16_t)(b->hist_top + rec_size(r));
    hist_apply(b, r + 3, 0);
    return SC_OK;
}

/* ---- editing ---- */
int sc_edit_step(int mode)
{
    sc_bank_t *b = bank(mode);
    return is_running(b) ? b->pos : b->cursor;
}
void sc_set_pitch(int mode, int key)
{
    sc_init(mode);
    if (key >= 0 && key < SC_KEYS) bank(mode)->pitch_key = (uint8_t)key;
}
static int note_add(sc_bank_t *b, int mode, int at, int key, int vel)   /* vel 0: full */
{
    if (bits(b->steps[at]) >= (mode & 1 ? SC_VOICES_DRUM : SC_VOICES_SYNTH)) return SC_VOICES;
    if (b->total >= SC_NOTES_MAX) return SC_FULL;
    note_set(b, at, key, vel);
    note_done(b, at, key, vel);
    update_end(b);
    if (!is_running(b) && b->cursor + 1 < SC_STEPS) b->cursor++;
    return SC_OK;
}
int sc_note_entry(int mode, int key)
{
    sc_bank_t *b = bank(mode);
    if (key < 0 || key >= SC_KEYS) return SC_OK;
    sc_init(mode);
    b->pitch_key = (uint8_t)key;
    erasing[mode & 1] = 0;
    drop(b);
    int at = sc_edit_step(mode);
    if (b->steps[at] >> key & 1) {          /* already there: erase it, and the cursor stays */
        note_done(b, at, key, vel_get(b, at, key));
        note_clear(b, at, key);
        update_end(b);
        return SC_OK;
    }
    return note_add(b, mode, at, key, 0);
}
void sc_note_velocity(int mode, int step, int key, int vel)
{
    sc_bank_t *b = bank(mode);
    if (step < 0 || step >= SC_STEPS || key < 0 || key >= SC_KEYS || vel < 1 || vel > 127) return;
    if (!(b->steps[step] >> key & 1)) return;
    vel_put(b, step, key, vel);
    if (!b->hist_top || b->hist_end != b->hist_top) return;
    uint8_t *r = last_rec(b);                /* the entry's record, so redo brings the note back as played */
    if (r[2] == H_NOTE && (r[3] | r[4] << 8) == step && r[5] == key) r[6] = (uint8_t)vel;
}

/* ---- setting velocities ---- */
/* The notes on steps at to at + n - 1 (key: only that one) get vel (0: full). Joining, it is the same edit as the last
 * one, which was on the same notes: that one's old velocities stay. Nothing is recorded when nothing changes. */
static void vel_change(sc_bank_t *b, int at, int n, int key, int vel, int join)
{
    uint8_t *r = join && b->hist_top && b->hist_end == b->hist_top && last_rec(b)[2] == H_VEL ? last_rec(b) + 3 : 0;
    int all = key == VEL_ALL, notes = all ? 0 : 1, same = 1;
    if (all) for (int s = at; s < at + n; s++) notes += bits(b->steps[s]);
    if (!r) {
        for (int s = at; same && s < at + n; s++) {
            uint32_t m = all ? b->steps[s] : 1u << key;
            for (int k = 0; same && m; k++, m >>= 1) if (m & 1) same = vel_get(b, s, k) == vel;
        }
        if (same) return;
        r = hist_push(b, H_VEL, 6 + notes);
        r[0] = (uint8_t)at; r[1] = (uint8_t)(at >> 8); r[2] = (uint8_t)n; r[3] = (uint8_t)(n >> 8); r[4] = (uint8_t)key;
        uint8_t *d = r + 6;
        for (int s = at; s < at + n; s++) {
            uint32_t m = all ? b->steps[s] : 1u << key;
            for (int k = 0; m; k++, m >>= 1) if (m & 1) *d++ = (uint8_t)vel_get(b, s, k);
        }
    }
    r[5] = (uint8_t)vel;
    if (all) vel_range(b, at, n, 0, vel); else vel_put(b, at, key, vel);
    b->vel_join = 1;
    same = 1;
    for (int i = 0; same && i < notes; i++) same = r[6 + i] == vel;
    if (!same) return;
    b->hist_top = b->hist_end = (uint16_t)(r - 3 - b->hist);   /* turned back to where it was: no edit */
    b->vel_join = 0;
}
static int vel_kept(int vel) { return vel >= SC_VELOCITY ? 0 : vel < 1 ? 1 : vel; }
int sc_vel_enter(int mode, int key, int vel)
{
    sc_bank_t *b = bank(mode);
    if (key < 0 || key >= SC_KEYS) return SC_OK;
    sc_init(mode);
    b->pitch_key = (uint8_t)key;
    erasing[mode & 1] = 0;
    drop(b);
    int at = sc_edit_step(mode);
    if (!(b->steps[at] >> key & 1)) return note_add(b, mode, at, key, vel_kept(vel));
    vel_change(b, at, 1, key, vel_kept(vel), 0);
    b->vel_join = 0;
    if (!is_running(b) && b->cursor + 1 < SC_STEPS) b->cursor++;
    return SC_OK;
}
int sc_vel_pick(int mode, int key)
{
    sc_bank_t *b = bank(mode);
    sc_set_pitch(mode, key);
    if (key < 0 || key >= SC_KEYS || is_running(b)) return 0;
    int there = b->steps[b->cursor] >> key & 1;
    if (there || b->pick) drop(b);          /* a key with no note there leaves a highlight alone */
    if (!there) return 0;
    b->pick = (uint8_t)(key + 1);
    return sc_vel(mode, b->cursor, key);
}
void sc_vel_unpick(int mode) { if (bank(mode)->pick) drop(bank(mode)); }
int sc_vel_apply(int mode, int vel)
{
    sc_bank_t *b = bank(mode);
    int at, n, notes = 0;
    if (is_running(b)) return 0;
    if (sc_selection(mode, &at, &n)) {
        for (int s = at; s < at + n; s++) notes += bits(b->steps[s]);
        if (!notes) return 0;
        erasing[mode & 1] = 0;
        vel_change(b, at, n, VEL_ALL, vel_kept(vel), b->vel_join);
        return notes;
    }
    if (!b->pick || !(b->steps[b->cursor] >> (b->pick - 1) & 1)) return 0;
    erasing[mode & 1] = 0;
    vel_change(b, b->cursor, 1, b->pick - 1, vel_kept(vel), b->vel_join);
    return 1;
}
void sc_move_cursor(int mode, int delta)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return;
    drop(b);
    b->cursor = (uint16_t)clamp(b->cursor + delta, 0, SC_STEPS - 1);
}
void sc_cursor_to(int mode, int step)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return;
    drop(b);
    b->cursor = (uint16_t)clamp(step, 0, SC_STEPS - 1);
}
void sc_erase_move(int mode, int delta)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return;
    drop(b);
    int step = delta < 0 ? -1 : 1;
    for (int i = delta < 0 ? -delta : delta; i > 0; i--) {
        int at = b->cursor;
        if (b->steps[at]) {
            erase_done(b, at, erasing[mode & 1]);
            erasing[mode & 1] = 1;
            step_wipe(b, at);
        }
        int next = at + step;
        if (next < 0 || next >= SC_STEPS) break;
        b->cursor = (uint16_t)next;
    }
    update_end(b);
}
void sc_add_swing(int mode, int delta)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    b->swing = (uint8_t)clamp(b->swing + delta, SC_SWING_MIN, SC_SWING_MAX);
}

void sc_clear(int mode)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    b->hold = 0;
    b->down = 0;
    silence(b);
    for (int s = 0; s < SC_STEPS; s++) b->steps[s] = 0;
    b->vcount = b->total = 0;
    b->end = SC_BAR;
    b->cursor = b->pos = b->from = 0;
    b->pitch_key = SC_ROOT_KEY;
    b->swing = SC_SWING_NONE;
    b->transpose = 0;
    b->elapsed = b->started = b->odd = 0;
    b->hist_top = b->hist_end = 0;
    drop(b);
    erasing[mode & 1] = 0;
}

/* ---- selecting, copying, cutting and pasting ---- */
void sc_select_move(int mode, int delta)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return;
    if (!b->sel_on) { b->anchor = b->cursor; b->sel_on = 1; }
    b->pick = b->vel_join = 0;
    b->cursor = (uint16_t)clamp(b->cursor + delta, 0, SC_STEPS - 1);
}
void sc_select_clear(int mode) { drop(bank(mode)); }
int sc_selection(int mode, int *at, int *n)
{
    const sc_bank_t *b = bank(mode);
    if (!b->sel_on) return 0;
    int a = b->anchor, c = b->cursor;
    *at = a < c ? a : c;
    *n = (a < c ? c - a : a - c) + 1;
    return 1;
}
static int range_of(sc_bank_t *b, int mode, int *at, int *n)   /* the selection, or every bar up to the loop's end */
{
    if (sc_selection(mode, at, n)) return 1;
    if (!b->total) return 0;
    *at = 0;
    *n = b->end;
    return 1;
}
/* the clipboard, one for both modes: steps from 0, with their soft velocities as the grid keeps them */
static uint32_t clip_steps[SC_STEPS];
static uint16_t clip_vcode[SC_NOTES_MAX];
static uint8_t clip_vval[SC_NOTES_MAX];
static uint16_t clip_vcount, clip_len, clip_notes;
int sc_clip_len(void) { return clip_len; }
static void copy_range(const sc_bank_t *b, int at, int n)
{
    clip_len = clip_notes = clip_vcount = 0;
    for (int i = 0; i < n; i++) { clip_steps[i] = b->steps[at + i]; clip_notes = (uint16_t)(clip_notes + bits(clip_steps[i])); }
    for (int i = vel_find(b, at << 5); i < b->vcount && b->vcode[i] < (at + n) << 5; i++) {
        clip_vcode[clip_vcount] = (uint16_t)(b->vcode[i] - (at << 5));
        clip_vval[clip_vcount++] = b->vval[i];
    }
    clip_len = (uint16_t)n;
}
static int range_bytes(const sc_bank_t *b, int at, int n)     /* as entries: count, then each step with notes */
{
    int bytes = 2;
    for (int s = at; s < at + n; s++) if (b->steps[s]) bytes += 5 + bits(b->steps[s]);
    return bytes;
}
static uint8_t *put_range(uint8_t *d, const sc_bank_t *b, int at, int n)
{
    uint8_t *c = d;
    int count = 0;
    d += 2;
    for (int s = at; s < at + n; s++) if (b->steps[s]) { d += put_step(d, b, s); count++; }
    c[0] = (uint8_t)count; c[1] = (uint8_t)(count >> 8);
    return d;
}
static int clip_bytes(int n)                            /* the clipboard's first n steps as entries */
{
    int bytes = 2;
    for (int i = 0; i < n; i++) if (clip_steps[i]) bytes += 5 + bits(clip_steps[i]);
    return bytes;
}
static uint8_t *put_clip(uint8_t *d, int at, int n)    /* ... placed at at */
{
    uint8_t *c = d;
    int count = 0, j = 0;
    d += 2;
    for (int i = 0; i < n; i++) {
        uint32_t m = clip_steps[i];
        if (!m) continue;
        int s = at + i;
        *d++ = (uint8_t)s; *d++ = (uint8_t)(s >> 8);
        *d++ = (uint8_t)m; *d++ = (uint8_t)(m >> 8); *d++ = (uint8_t)(m >> 16);
        for (int k = 0; m; k++, m >>= 1) {
            if (!(m & 1)) continue;
            int code = i << 5 | k;
            while (j < clip_vcount && clip_vcode[j] < code) j++;
            *d++ = j < clip_vcount && clip_vcode[j] == code ? clip_vval[j] : 0;
        }
        count++;
    }
    c[0] = (uint8_t)count; c[1] = (uint8_t)(count >> 8);
    return d;
}
static void place_clip(sc_bank_t *b, int at, int n)    /* onto blank steps */
{
    int j = 0;
    for (int i = 0; i < n; i++) {
        uint32_t m = clip_steps[i];
        for (int k = 0; m; k++, m >>= 1) {
            if (!(m & 1)) continue;
            int code = i << 5 | k;
            while (j < clip_vcount && clip_vcode[j] < code) j++;
            note_set(b, at + i, k, j < clip_vcount && clip_vcode[j] == code ? clip_vval[j] : 0);
        }
    }
}
/* a record too big for the whole history: the history is forgotten, and the edit goes unrecorded */
static uint8_t *hist_push_big(sc_bank_t *b, int kind, int n)
{
    if (n + 5 > SC_HISTORY) { b->hist_top = b->hist_end = 0; return 0; }
    return hist_push(b, kind, n);
}
static uint8_t *put_at(uint8_t *r, int at, int n)
{
    r[0] = (uint8_t)at; r[1] = (uint8_t)(at >> 8); r[2] = (uint8_t)n; r[3] = (uint8_t)(n >> 8);
    return r + 4;
}
int sc_copy(int mode)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return SC_RUNNING;
    int at, n;
    if (!range_of(b, mode, &at, &n)) return SC_EMPTY;
    copy_range(b, at, n);
    drop(b);
    return SC_OK;
}
int sc_cut(int mode)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return SC_RUNNING;
    int at, n;
    if (!range_of(b, mode, &at, &n)) return SC_EMPTY;
    copy_range(b, at, n);
    erasing[mode & 1] = 0;
    uint8_t *r = hist_push_big(b, H_SPAN, 4 + range_bytes(b, at, n) + 2);
    if (r) { r = put_range(put_at(r, at, n), b, at, n); r[0] = r[1] = 0; }   /* after: nothing */
    for (int s = at; s < at + n; s++) step_wipe(b, s);
    update_end(b);
    drop(b);
    b->cursor = (uint16_t)at;
    return r ? SC_OK : SC_NOUNDO;
}
int sc_paste(int mode, int insert)
{
    sc_bank_t *b = bank(mode);
    sc_init(mode);
    if (is_running(b)) return SC_RUNNING;
    if (!clip_len) return SC_EMPTY;
    int at = b->cursor, n = clip_len, voices = mode & 1 ? SC_VOICES_DRUM : SC_VOICES_SYNTH;
    for (int i = 0; i < n; i++) if (bits(clip_steps[i]) > voices) return SC_VOICES;
    uint8_t *r;
    if (insert) {
        int last = last_step(b);
        if (at + n > SC_STEPS || (last >= at && last + n >= SC_STEPS)) return SC_FULL;
        if (b->total + clip_notes > SC_NOTES_MAX) return SC_FULL;
        r = hist_push_big(b, H_INSERT, 4 + clip_bytes(n));
        if (r) put_clip(put_at(r, at, n), at, n);
        shift_right(b, at, n);
        place_clip(b, at, n);
    } else {
        int w = n < SC_STEPS - at ? n : SC_STEPS - at, removed = 0, added = 0;
        for (int i = 0; i < w; i++) { removed += bits(b->steps[at + i]); added += bits(clip_steps[i]); }
        if (b->total - removed + added > SC_NOTES_MAX) return SC_FULL;
        r = hist_push_big(b, H_SPAN, 4 + range_bytes(b, at, w) + clip_bytes(w));
        if (r) put_clip(put_range(put_at(r, at, w), b, at, w), at, w);
        for (int s = at; s < at + w; s++) step_wipe(b, s);
        place_clip(b, at, w);
    }
    erasing[mode & 1] = 0;
    update_end(b);
    drop(b);
    b->cursor = (uint16_t)clamp(at + n, 0, SC_STEPS - 1);   /* just after what was pasted: another drop follows on */
    return r ? SC_OK : SC_NOUNDO;
}
