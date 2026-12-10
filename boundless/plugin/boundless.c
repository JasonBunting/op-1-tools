/* Boundless: one endless grid per mode that scrolls right, as a Hundekraft 3.3.2 sequencer type. Started from Pattern+
 * (patternplus/plugin/patternplus.c), whose firmware addresses, note output, velocity capture and auto-save it
 * shares; no pages, chains or banner: the grid, and a SAVED screen of slots (orange push).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "op1_feature_seq.h"
#include "op1_feature_midi.h"
#include "op1_synth.h"
#include "seq/seq_text.h"
#include "sc_player.h"
#include "op1_feature.h"

#define SC_NAME       "boundless"
#define SC_SCREEN_ID  0x2D                                /* finger's slot, shared by every kennel sequencer */
#define SC_MODE()     (*(volatile int *)0x01DE4C40 == 1)
#define SC_SHIFT()    (*(volatile uint8_t *)0x01DD7F78)
#define SC_SCREEN()   (*(volatile int *)0x018B65C8)
#define SC_SLOT(m)    (*(volatile int *)((m) ? 0xFF8016D8 : 0xFF8016D4) & 7)
#define SC_OCTAVE(m)  (((const int *)((m) ? 0x01DFE500 : 0x01DFE4E0))[SC_SLOT(m)])
#define SC_SEQ_NAME   ((const char *(*)(int))0x01A422EC)   /* the mode's sequencer name for type 3 (as Pattern+) */
#define SC_KEY_LEFT   0x24
#define SC_KEY_RIGHT  0x25
enum { SC_BLUE, SC_GREEN, SC_WHITE, SC_ORANGE };

static volatile uint8_t sc_saved[2];                      /* the SAVED screen is up in this mode */
static volatile uint8_t sc_arrow_taken[2];                /* its release is ours too, wherever the press went on to */
static int32_t sc_acc[2][4];
static void sc_changed(void);
static const char *volatile sc_msg;
static volatile int16_t sc_msg_ms;
#define SC_MSG_MS 2000
static void sc_say(const char *m) { sc_msg = m; sc_msg_ms = SC_MSG_MS; }
/* a note refused because its step already holds as many notes as can sound: a red dot where it would have gone */
static volatile int16_t sc_refused_flash;
static volatile uint8_t sc_refused_mode, sc_refused_key;
static volatile uint16_t sc_refused_step;

int sc_out_on(int mode, int key, int transpose, int vel)
{
    /* as Pattern+: a synth note goes at octave 0 (the core adds the synth octave); a drum sends its key's own note at
     * the drum octave, and its pitch is the transposition */
    return op1_seq_note_on(mode, key + 0x35 + (mode ? SC_OCTAVE(mode) * 12 : 0) + transpose, key, vel);
}
void sc_out_off(int id) { op1_seq_note_off(id); }

/* ---- velocity, as Pattern+: R246 offers a key to the sequencer before it plays it, and USB MIDI note-ons the same
 * way, so the note just entered gets its velocity from the next note the keyboard or MIDI plays ---- */
static volatile int8_t sc_vel_mode = -1;                  /* a note waits for its velocity; -1: none */
static volatile uint16_t sc_vel_step;
static volatile uint8_t sc_vel_key;
static void sc_note_in(const op1_note *n, int param)
{
    (void)param;
    int m = sc_vel_mode, src = OP1_SRC_KIND(op1_note_source());
    if (m < 0 || (src != OP1_SRC_KEYS && src != OP1_SRC_MIDI)) return;
    sc_vel_mode = -1;
    if (sc_bank[m].steps[sc_vel_step] >> sc_vel_key & 1) {
        sc_note_velocity(m, sc_vel_step, sc_vel_key, n->velocity);
        sc_changed();
    }
}
static const op1_note_input sc_note_input = { sc_note_in, 0 };
/* Velocity mode (green push): notes are entered at a value set with green, not as played, and green also changes the
 * highlighted notes or the one picked with its key. */
static volatile uint8_t sc_dial[2], sc_dial_vel[2] = { 96, 96 };
static void sc_dial_toggle(int mode)
{
    sc_dial[mode] = (uint8_t)!sc_dial[mode];
    sc_vel_unpick(mode);
    if (sc_dial[mode]) sc_msg_ms = 0; else sc_say("VELOCITY AS PLAYED");
}
static void sc_dial_turn(int mode, int by)
{
    int v = sc_dial_vel[mode] + by;
    v = v < 1 ? 1 : v > SC_VELOCITY ? SC_VELOCITY : v;
    sc_dial_vel[mode] = (uint8_t)v;
    sc_msg_ms = 0;                                        /* the value shows at once */
    if (sc_vel_apply(mode, v)) sc_changed();
}

/* ---- player (vtable layout: op1_feature_seq.h) ---- */
static int sc_nop(void *self) { (void)self; return 0; }
static int sc_pkey_down(void *self, int key)
{
    (void)self;
    if (key < 0 || key > 23) return 0;
    int m = SC_MODE(), shown = SC_SCREEN() == SC_SCREEN_ID;
    sc_vel_mode = -1;
    if (shown) {                                          /* as stock: the key sounds and the arrow moves */
        if (sc_saved[m]) return 0;                        /* the SAVED screen: the key only sounds */
        if (SC_SHIFT()) {
            int step = sc_edit_step(m), r = sc_dial[m] ? sc_vel_enter(m, key, sc_dial_vel[m]) : sc_note_entry(m, key);
            if (r == SC_VOICES) {
                sc_refused_flash = 0;
                sc_refused_mode = (uint8_t)m; sc_refused_step = (uint16_t)step; sc_refused_key = (uint8_t)key;
                sc_refused_flash = 1000;
            } else if (r == SC_FULL) sc_say("FULL");
            else {
                if (!sc_dial[m] && sc_bank[m].steps[step] >> key & 1) {   /* added, not erased: its velocity comes next */
                    sc_vel_step = (uint16_t)step;
                    sc_vel_key = (uint8_t)key;
                    sc_vel_mode = (int8_t)m;
                }
                sc_changed();
            }
        }
        else if (sc_dial[m]) {                            /* the cursor's note on this key is picked, value and all */
            int v = sc_vel_pick(m, key);
            if (v) { sc_dial_vel[m] = (uint8_t)v; sc_msg_ms = 0; }
        } else sc_set_pitch(m, key);
        return 0;
    }
    if (SC_SHIFT()) return 0;                             /* elsewhere Shift + key stays stock */
    if (!sc_has_notes(m)) return 0;
    sc_key_down(m, key);                                  /* synth, drum, tape, mixer: play, transposed */
    return 1;
}
static void sc_pkey_up(void *self, int key)               /* both modes: the mode can change while a key is held */
{
    (void)self;
    sc_key_up(0, key);
    sc_key_up(1, key);
}

/* ---- saving: the work follows every change into op1.db, as Pattern+. An auto-save that can't be read is never
 * written over (Hundekraft's plugin guide): its text is kept and written back unchanged until the main loop has copied
 * it to unreadable-s.txt / unreadable-d.txt. ---- */
#define SC_DIR       "/yaffs2/user/boundless"
#define SC_KEPT_TRIES 8
static char sc_kept[2][SC_STORE_MAX];
static volatile int16_t sc_kept_len[2];
static volatile uint8_t sc_kept_try[2], sc_kept_tries[2];
static int sc_store_ser(int pos, char *out, int n)        /* saver thread */
{
    int len = sc_kept_len[pos & 1], o = 0;
    if (!len) return sc_serialize(pos, out, n);
    for (int i = 0; i < len && o + 2 <= n; i++) {          /* a quote is doubled, as SQL wants inside '...' */
        char c = sc_kept[pos & 1][i];
        if (c == '\'') out[o++] = c;
        out[o++] = c;
    }
    return o;
}
static int sc_store_parse(int pos, const char *s, int len)
{
    int r = sc_parse(pos, s, len);
    if (r) {
        for (int i = 0; i < len && i < SC_STORE_MAX; i++) sc_kept[pos & 1][i] = s[i];
        sc_kept_len[pos & 1] = (int16_t)(len < SC_STORE_MAX ? len : SC_STORE_MAX);
        sc_kept_try[pos & 1] = 1;
        op1_toast("Boundless save unreadable, copy kept");
    }
    return r;
}
static char sc_sql[SC_STORE_MAX + 64];                    /* the INSERT around the longest save text */
static sq_store_t sc_store = { .name = "boundless", .ser = sc_store_ser, .parse = sc_store_parse,
                               .sql = sc_sql, .cap = sizeof sc_sql, .maxlen = SC_STORE_MAX + 1 };
static void sc_changed(void) { sc_kept_try[0] = sc_kept_try[1] = 1; sq_store_dirty(&sc_store); }
static void sc_let_go(int mode) { sc_kept_len[mode & 1] = 0; }   /* the user replaced the work on purpose */
static void sc_keep_unreadable(void)                      /* main loop */
{
    for (int m = 0; m < 2; m++) {
        int len = sc_kept_len[m];
        if (!len || !sc_kept_try[m] || sc_kept_tries[m] >= SC_KEPT_TRIES) continue;
        sc_kept_try[m] = 0;
        sc_kept_tries[m]++;
        op1_file_mkdir(SC_DIR);
        int fd = op1_file_open(m ? SC_DIR "/unreadable-d.txt" : SC_DIR "/unreadable-s.txt",
                               OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC), wrote = -1;
        if (fd >= 0) { wrote = op1_file_write(fd, sc_kept[m], len); op1_file_close(fd); }
        if (wrote != len) { op1_toast("Boundless autosave off"); continue; }
        sc_kept_len[m] = 0;
        sc_changed();
    }
}

/* ---- save slots, as Pattern+'s: orange push opens the SAVED screen, a list of NEW and SC_SLOTS named files per mode.
 * s3.txt is Synth's slot 3 (its name line, then the save text); s3.bak is what it held before its last save. Files are
 * read and written only on the main loop. ---- */
#define SC_SLOTS     8
#define SC_NAME_MAX  24
enum { SC_ASK_NONE, SC_ASK_LOAD, SC_ASK_NEW, SC_ASK_OVERWRITE, SC_ASK_RESTORE };
static char sc_slot_name[2][SC_SLOTS][SC_NAME_MAX + 1];   /* upper case; empty: nothing in the slot */
static char sc_bak_name[2][SC_SLOTS][SC_NAME_MAX + 1];
static char sc_file_buf[SC_NAME_MAX + 1 + SC_STORE_MAX], sc_bak_buf[SC_NAME_MAX + 1 + SC_STORE_MAX];
static int8_t sc_loaded[2] = { -1, -1 };                  /* the slot the work came from or went to; -1: none */
/* work for the main loop: each has its own flag, so asking for one never loses another */
static volatile uint8_t sc_want_scan[2], sc_want_load, sc_load_mode, sc_load_slot, sc_want_restore;
static volatile uint8_t sc_slot_at[2], sc_ask, sc_ask_mode, sc_save_mode, sc_save_slot;
static int sc_asking(int mode) { return sc_ask != SC_ASK_NONE && sc_ask_mode == (mode & 1); }
static void sc_ask_for(int mode, int ask) { sc_ask_mode = (uint8_t)(mode & 1); sc_ask = (uint8_t)ask; sc_msg_ms = 0; }

static void sc_slot_path(char *p, int mode, int slot, int bak)
{
    p = sq_cat(p, SC_DIR "/");
    *p++ = mode ? 'd' : 's';
    *p++ = (char)('1' + slot);
    sq_cat(p, bak ? ".bak" : ".txt");
}
static int sc_read(int mode, int slot, int bak, char *buf, int cap)   /* bytes read, or -1 */
{
    char path[48];
    sc_slot_path(path, mode, slot, bak);
    int fd = op1_file_open(path, OP1_FILE_READ), n = -1;
    if (fd >= 0) { n = op1_file_read(fd, buf, cap); op1_file_close(fd); }
    return n;
}
static int sc_write(int mode, int slot, int bak, const char *buf, int n)   /* 1 if all written */
{
    char path[48];
    op1_file_mkdir(SC_DIR);
    sc_slot_path(path, mode, slot, bak);
    int fd = op1_file_open(path, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC), wrote = -1;
    if (fd >= 0) { wrote = op1_file_write(fd, buf, n); op1_file_close(fd); }
    return wrote == n;
}
static void sc_set_name_in(char *d, const char *s, int n)
{
    int i = 0;
    for (; i < n && i < SC_NAME_MAX; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    d[i] = 0;
}
static int sc_name_len(const char *buf, int n)            /* the name line's length; -1 if the file isn't a slot's */
{
    for (int i = 0; i < n && i <= SC_NAME_MAX; i++) if (buf[i] == '\n') return i ? i : -1;
    return -1;
}
static void sc_do_scan(int mode)
{
    for (int s = 0; s < SC_SLOTS; s++)
        for (int bak = 0; bak < 2; bak++) {
            int n = sc_read(mode, s, bak, sc_file_buf, SC_NAME_MAX + 1);
            int len = n > 0 ? sc_name_len(sc_file_buf, n) : -1;
            sc_set_name_in(bak ? sc_bak_name[mode][s] : sc_slot_name[mode][s], sc_file_buf, len > 0 ? len : 0);
        }
}
static void sc_do_load(int mode, int slot)
{
    int n = sc_read(mode, slot, 0, sc_file_buf, sizeof sc_file_buf);
    int len = n > 0 ? sc_name_len(sc_file_buf, n) : -1;
    if (len <= 0 || sc_parse(mode, sc_file_buf + len + 1, n - len - 1)) { sc_say("NOT LOADED  FILE UNREADABLE"); return; }
    sc_let_go(mode);
    sc_loaded[mode] = (int8_t)slot;
    sc_saved[mode] = 0;                                   /* to the work just loaded */
    sc_say("LOADED");
    sc_changed();
}
static void sc_save_done(const char *text, int ok)        /* main loop */
{
    if (!ok) return;
    int mode = sc_save_mode, slot = sc_save_slot, n = 0;
    if (sc_slot_name[mode][slot][0]) {                    /* what the slot holds becomes its backup, or nothing is saved */
        int old = sc_read(mode, slot, 0, sc_bak_buf, sizeof sc_bak_buf);
        int len = old > 0 ? sc_name_len(sc_bak_buf, old) : -1;
        if (len > 0) {
            if (!sc_write(mode, slot, 1, sc_bak_buf, old)) { sc_say("NOT SAVED  BACKUP FAILED"); sc_want_scan[mode] = 1; return; }
            sc_set_name_in(sc_bak_name[mode][slot], sc_bak_buf, len);
        }
    }
    if (!text || !text[0]) text = "UNTITLED";
    while (text[n] && n < SC_NAME_MAX) { sc_file_buf[n] = text[n]; n++; }
    sc_file_buf[n] = '\n';
    int total = n + 1 + sc_serialize(mode, sc_file_buf + n + 1, SC_STORE_MAX);
    if (!sc_write(mode, slot, 0, sc_file_buf, total)) { sc_say("SAVE FAILED"); sc_want_scan[mode] = 1; return; }
    sc_set_name_in(sc_slot_name[mode][slot], text, n);
    sc_loaded[mode] = (int8_t)slot;
    sc_saved[mode] = 0;                                   /* back to work */
    sc_say("SAVED");
}
static void sc_do_restore(int mode, int slot)             /* main loop: the slot and its backup swap */
{
    int now = sc_read(mode, slot, 0, sc_bak_buf, sizeof sc_bak_buf);
    int was = sc_read(mode, slot, 1, sc_file_buf, sizeof sc_file_buf);
    int now_len = now > 0 ? sc_name_len(sc_bak_buf, now) : -1, was_len = was > 0 ? sc_name_len(sc_file_buf, was) : -1;
    if (was_len <= 0) { sc_say("BACKUP UNREADABLE"); sc_want_scan[mode] = 1; return; }
    if (now_len > 0 && !sc_write(mode, slot, 1, sc_bak_buf, now)) { sc_say("NOT RESTORED"); sc_want_scan[mode] = 1; return; }
    if (!sc_write(mode, slot, 0, sc_file_buf, was)) {    /* the slot's own save is safe in the backup */
        sc_say("RESTORE FAILED  SEE BACKUP");
        sc_want_scan[mode] = 1;
        return;
    }
    sc_set_name_in(sc_slot_name[mode][slot], sc_file_buf, was_len);
    sc_set_name_in(sc_bak_name[mode][slot], sc_bak_buf, now_len > 0 ? now_len : 0);
    if (sc_loaded[mode] == slot) sc_loaded[mode] = -1;  /* the work no longer matches it */
    sc_say("RESTORED");
}
static op1_text_entry_t sc_entry = { "BOUNDLESS NAME", 0, 0, SC_NAME_MAX, 0, sc_save_done, 0 };
static int sc_is_shown(void);
static void sc_event(int id, int32_t arg)
{
    (void)arg;
    if (id != OP1_EV_SERVICE) return;
    sc_keep_unreadable();
    if (sc_ask != SC_ASK_NONE && !sc_is_shown()) sc_ask = SC_ASK_NONE;   /* left with a mode key: no */
    for (int m = 0; m < 2; m++)                          /* flags clear first: a request made meanwhile is kept */
        if (sc_want_scan[m]) { sc_want_scan[m] = 0; sc_do_scan(m); }
    if (sc_want_load) { sc_want_load = 0; sc_do_load(sc_load_mode, sc_load_slot); }
    if (sc_want_restore) { sc_want_restore = 0; sc_do_restore(sc_load_mode, sc_load_slot); }
}
/* The SAVED screen's lines: NEW (an empty grid, loaded like a slot), then slots 1 to SC_SLOTS. */
static void sc_slot_move(int mode, int delta)
{
    int at = sc_slot_at[mode] + delta;
    sc_slot_at[mode] = (uint8_t)(at < 0 ? 0 : at > SC_SLOTS ? SC_SLOTS : at);
    sc_msg_ms = 0;
}
static void sc_name_entry(int mode, int slot)
{
    sc_save_mode = (uint8_t)mode;
    sc_save_slot = (uint8_t)slot;
    sc_entry.initial = sc_slot_name[mode][slot][0] ? sc_slot_name[mode][slot] : 0;
    if (op1_text_entry(&sc_entry)) sc_say("SAVE FAILED");
}
static void sc_saved_toggle(int mode)
{
    sc_ask = SC_ASK_NONE;
    sc_msg_ms = 0;
    sc_saved[mode] = (uint8_t)!sc_saved[mode];
    if (sc_saved[mode]) { sc_select_clear(mode); sc_want_scan[mode] = 1; }
}
/* pushes on the SAVED screen: green loads, white saves, Shift + green restores the backup, orange closes it. A question
 * waits for green (yes) or orange (no). */
static void sc_saved_press(int mode, int knob, int shift)
{
    int slot = sc_slot_at[mode] - 1;                      /* -1: NEW */
    if (sc_asking(mode)) {
        int ask = sc_ask;
        if (knob == SC_ORANGE) { sc_ask = SC_ASK_NONE; sc_say("CANCELLED"); }
        if (knob != SC_GREEN) return;
        sc_ask = SC_ASK_NONE;
        sc_msg_ms = 0;
        if (ask == SC_ASK_OVERWRITE) sc_name_entry(mode, slot);
        else if (ask == SC_ASK_RESTORE) { sc_load_mode = (uint8_t)mode; sc_load_slot = (uint8_t)slot; sc_want_restore = 1; }
        else if (ask == SC_ASK_NEW) {
            sc_clear(mode);
            sc_let_go(mode);
            sc_loaded[mode] = -1;
            sc_saved[mode] = 0;
            sc_say("NEW");
            sc_changed();
        } else { sc_load_mode = (uint8_t)mode; sc_load_slot = (uint8_t)slot; sc_want_load = 1; }
        return;
    }
    if (knob == SC_ORANGE && !shift) { sc_saved_toggle(mode); return; }
    if (shift) {                                          /* Shift + green: the slot's backup */
        if (knob != SC_GREEN || slot < 0) return;
        if (!sc_bak_name[mode][slot][0]) { sc_say("NO BACKUP"); return; }
        sc_ask_for(mode, SC_ASK_RESTORE);
        return;
    }
    if (knob == SC_GREEN) {
        if (slot >= 0 && !sc_slot_name[mode][slot][0]) { sc_say("NOTHING SAVED HERE"); return; }
        sc_ask_for(mode, slot < 0 ? SC_ASK_NEW : SC_ASK_LOAD);
    } else if (knob == SC_WHITE) {
        if (slot < 0) { sc_say("PICK A SLOT TO SAVE"); return; }
        if (sc_slot_name[mode][slot][0]) sc_ask_for(mode, SC_ASK_OVERWRITE);   /* a used slot asks first */
        else sc_name_entry(mode, slot);
    }
}

static void sc_preset(void *self) { (void)self; sc_rewind(SC_MODE()); }
static void sc_ptick(void *self, int counter) { (void)self; (void)counter; sc_tick(SC_MODE()); }
static void sc_pstop(void *self) { (void)self; sc_silence_all(0); sc_silence_all(1); }
static const uint32_t sc_vt[16] = {
    0, 0,  0, (uint32_t)sc_nop,  0, (uint32_t)sc_pkey_down,  0, (uint32_t)sc_pkey_up,
    0, (uint32_t)sc_preset,  0, (uint32_t)sc_ptick,  0, (uint32_t)sc_nop,  0, (uint32_t)sc_pstop };
static struct { const uint32_t *vt; uint32_t pad[7]; } sc_player = { sc_vt, { 0 } };
static void *sc_player_get(void)
{
    sc_init(0);
    sc_init(1);
    sq_store_load(&sc_store);
    return &sc_player;
}

/* ---- input ---- */
static int sc_is_shown(void)
{
    if (SC_SCREEN() != SC_SCREEN_ID) return 0;
    const char *a = SC_SEQ_NAME(3), *b = SC_NAME;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
/* The core keeps left / right for the keyboard octave on sequencer screens; this filter runs before it: the cursor
 * moves a step, as on Pattern+. */
/* Held, an arrow repeats: after SC_REP_DELAY ms, a step every SC_REP_RATE ms, run from the screen's frames */
#define SC_REP_DELAY 400
#define SC_REP_RATE  50
static volatile int8_t sc_rep_dir;                        /* -1, 1: an arrow is held; 0: none */
static volatile int16_t sc_rep_ms;
static void sc_arrow_step(int dir)
{
    if (sc_saved[SC_MODE()]) { if (!sc_asking(SC_MODE())) sc_slot_move(SC_MODE(), dir); return; }
    if (SC_SHIFT()) sc_select_move(SC_MODE(), dir);       /* stopped: highlights from where the cursor was */
    else sc_move_cursor(SC_MODE(), dir);
}
/* Stop twice in a row, as on tape: the second press, with playback stopped, takes the cursor to the first step. The
 * press goes on to the core either way. */
#define SC_KEY_STOP 0x23
static volatile uint8_t sc_stop_last;                     /* the last key pressed was stop */
static void sc_stop_check(const op1_input *in)
{
    if (in->type != OP1_IN_KEY || !in->pressed) return;
    int stop = in->code == SC_KEY_STOP;
    if (stop && sc_stop_last && sc_is_shown() && !sc_saved[SC_MODE()] && !sc_running(SC_MODE())) sc_cursor_to(SC_MODE(), 0);
    sc_stop_last = (uint8_t)stop;
}
static int sc_input(const op1_input *in)
{
    sc_stop_check(in);
    if (in->type != OP1_IN_KEY || (in->code != SC_KEY_LEFT && in->code != SC_KEY_RIGHT)) return 0;
    int i = in->code == SC_KEY_RIGHT;
    if (in->pressed) {
        if (!sc_is_shown()) return 0;
        sc_arrow_taken[i] = 1;
        sc_arrow_step(i ? 1 : -1);
        sc_rep_ms = -SC_REP_DELAY;
        sc_rep_dir = (int8_t)(i ? 1 : -1);
    } else {
        if ((i ? 1 : -1) == sc_rep_dir) sc_rep_dir = 0;
        if (!sc_arrow_taken[i]) return 0;
        sc_arrow_taken[i] = 0;
    }
    return 1;
}
/* Lift copies, scissors cuts (leaving the steps blank): the highlighted steps, or with none, every bar up to the white
 * line. Drop pastes at the cursor, over what is there; Shift + drop inserts, pushing the rest right. Stopped only. */
#define SC_KEY_LIFT     0x0A
#define SC_KEY_DROP     0x0B
#define SC_KEY_SCISSORS 0x0C
static char sc_msg_buf[32];
static const char *sc_steps_msg(const char *before, int n)
{
    char *e = sq_num(sq_cat(sc_msg_buf, before), (uint32_t)n, 1);
    sq_cat(e, n == 1 ? " STEP" : " STEPS");
    return sc_msg_buf;
}
static int sc_key_ev(int mode, int code, int pressed, int shift)
{
    if (code < SC_KEY_LIFT || code > SC_KEY_SCISSORS) return 0;
    mode &= 1;
    if (!pressed || sc_saved[mode]) return 1;
    if (sc_running(mode)) { sc_say("STOP FIRST"); return 1; }
    int at, n, r;
    if (!sc_selection(mode, &at, &n)) n = sc_bank[mode].end;
    if (code == SC_KEY_LIFT) {
        r = sc_copy(mode);
        sc_say(r == SC_EMPTY ? "NOTHING TO COPY" : sc_steps_msg("COPIED ", n));
    } else if (code == SC_KEY_SCISSORS) {
        r = sc_cut(mode);
        sc_say(r == SC_EMPTY ? "NOTHING TO CUT" : r == SC_NOUNDO ? "CUT  TOO BIG TO UNDO" : sc_steps_msg("CUT ", n));
        if (r >= 0) sc_changed();
    } else {
        r = sc_paste(mode, shift);
        sc_say(r == SC_EMPTY ? "NOTHING COPIED" : r == SC_FULL ? "FULL" : r == SC_VOICES ? "TOO MANY NOTES FOR SYNTH"
               : r == SC_NOUNDO ? "PASTED  TOO BIG TO UNDO" : sc_steps_msg(shift ? "INSERTED " : "PASTED ", sc_clip_len()));
        if (r >= 0) sc_changed();
    }
    return 1;
}
static void sc_press_ev(int mode, int knob, int shift)
{
    mode &= 1;
    if (sc_ask != SC_ASK_NONE && sc_ask_mode != mode) sc_ask = SC_ASK_NONE;   /* asked in the other mode */
    if (sc_saved[mode]) { sc_saved_press(mode, knob, shift); return; }
    if (!shift && knob == SC_ORANGE) { sc_saved_toggle(mode); return; }   /* the SAVED screen */
    if (!shift && knob == SC_GREEN) { sc_dial_toggle(mode); return; }
    if (shift && knob == SC_ORANGE) {                     /* undo, stopped */
        int r = sc_undo(mode);
        sc_say(r == SC_OK ? "UNDONE" : r == SC_RUNNING ? "STOP FIRST" : "NOTHING TO UNDO");
        if (r == SC_OK) sc_changed();
    } else if (!shift && knob == SC_BLUE) {               /* redo, stopped */
        int r = sc_redo(mode);
        sc_say(r == SC_OK ? "REDONE" : r == SC_RUNNING ? "STOP FIRST" : "NOTHING TO REDO");
        if (r == SC_OK) sc_changed();
    } else if (knob == SC_WHITE) {                        /* to the start; Shift: just past the last note */
        if (sc_running(mode)) { sc_say("STOP FIRST"); return; }
        sc_cursor_to(mode, shift ? sc_last_step(mode) + 1 : 0);
        sc_say(shift ? "END" : "START");
    }
}
static char sc_swing_text[12];
static void sc_turn_ev(int mode, int knob, int delta, int shift)
{
    int32_t *acc = &sc_acc[mode & 1][knob & 3];
    if ((*acc > 0 && delta < 0) || (*acc < 0 && delta > 0)) *acc = 0;
    *acc += delta;
    int st = *acc / 1024;
    if (!st) return;
    *acc -= st * 1024;
    if (sc_saved[mode & 1]) {                             /* orange still starts and stops; blue and white pick a slot */
        if (knob == SC_ORANGE && !shift) sc_set_hold(mode, st > 0);
        else if ((knob == SC_BLUE || knob == SC_WHITE) && !shift && !sc_asking(mode)) sc_slot_move(mode & 1, st);
        return;
    }
    switch (knob) {
    case SC_BLUE:                                         /* a step; Shift: erasing as it goes */
        if (shift) { sc_erase_move(mode, st); sc_changed(); }
        else sc_move_cursor(mode, st);
        break;
    case SC_WHITE:                                        /* a bar */
        if (!shift) sc_move_cursor(mode, st * SC_BAR);
        break;
    case SC_GREEN:                                        /* swing; in velocity mode the value, Shift: by tens */
        if (sc_dial[mode & 1]) { sc_dial_turn(mode & 1, shift ? st * 10 : st); break; }
        if (shift) break;
        sc_add_swing(mode, st);
        sq_cat(sq_num(sq_cat(sc_swing_text, "SWING "), sc_bank[mode & 1].swing, 1), "%");
        sc_say(sc_swing_text);
        sc_changed();
        break;
    case SC_ORANGE:
        if (!shift) sc_set_hold(mode, st > 0);
        break;
    }
}
static int sc_shift_wants(int key) { return key >= 0 && key <= 23; }
static void sc_midi_start(void) { sc_rewind(0); sc_rewind(1); }

/* ---- screen: the grid only, coordinates the device's 320 x 160, Q10. Rows as Pattern+; steps 12 wide, 24 in view ---- */
#define SC_GRID_X   OP1_Q10(22)
#define SC_GRID_DX  OP1_Q10(12)
#define SC_VISIBLE  24
#define SC_GRID_Y   14080                                 /* 13.75 */
#define SC_GRID_HDY 4544                                  /* 4.4375 per half row: black keys sit between the lines */
#define SC_ROWS     14
#define SC_LINE     0x400
#define SC_LEAD     4                                     /* steps kept in view before the cursor or playhead */
static const uint8_t sc_c_minor[4] = { 62, 52, 88, 255 }, sc_c_quarter[4] = { 121, 113, 171, 255 };
static const uint8_t sc_c_bar[4] = { 175, 168, 225, 255 };   /* a bar's end: the brightest line but the loop's */
static const uint8_t sc_c_horiz[4] = { 84, 70, 110, 255 }, sc_c_dim[4] = { 24, 20, 30, 255 };
static const uint8_t sc_c_cursor[4] = { 180, 210, 255, 255 }, sc_c_white[4] = { 255, 255, 255, 255 };
static const uint8_t sc_c_red[4] = { 245, 38, 94, 255 }, sc_c_grey[4] = { 155, 158, 161, 255 };
static const uint8_t sc_key_half[12] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12 };   /* half rows above each octave's F */
static const uint8_t sc_c_vel[8][4] = {                  /* a note's green, softest to full (full: Pattern+'s dot) */
    { 0, 72, 39, 255 }, { 0, 96, 52, 255 }, { 0, 120, 65, 255 }, { 0, 144, 78, 255 },
    { 0, 168, 91, 255 }, { 0, 192, 104, 255 }, { 0, 216, 117, 255 }, { 0, 240, 130, 255 } };
static const uint8_t sc_c_sel[4] = { 40, 60, 110, 255 };   /* the highlight */
static uint16_t sc_view[2];                               /* the first step in view */

static int32_t sc_x(int col) { return SC_GRID_X + col * SC_GRID_DX; }
static int32_t sc_key_y(int key) { return SC_GRID_Y + (26 - ((key >= 12 ? 14 : 0) + sc_key_half[key >= 12 ? key - 12 : key])) * SC_GRID_HDY; }
static void sc_down(volatile int16_t *f, int dt) { if (*f > 0) *f = (int16_t)(*f > dt ? *f - dt : 0); }
static void sc_draw_arrow(void *r, int32_t x0, int32_t x1, int32_t y, int32_t head, const uint8_t *c)
{
    sq_line(r, x0, y, x1, y, SC_LINE, c);
    sq_line(r, x1 - head, y - head, x1, y, SC_LINE, c);
    sq_line(r, x1 - head, y + head, x1, y, SC_LINE, c);
}
/* the view follows the cursor (or the playhead): it scrolls once that gets near either edge */
static int sc_follow(int view, int at)
{
    if (at < view + SC_LEAD) view = at - SC_LEAD;
    if (at > view + SC_VISIBLE - SC_LEAD) view = at - SC_VISIBLE + SC_LEAD;
    return view < 0 ? 0 : view > SC_STEPS - SC_VISIBLE ? SC_STEPS - SC_VISIBLE : view;
}
static const uint8_t sc_c_dot[4] = { 0, 240, 130, 255 }, sc_c_orange[4] = { 255, 120, 30, 255 };
#define SC_LOW_Y 132
/* A question has the whole screen: what is asked, what it does, and the two answers in their encoders' colours. */
static void sc_draw_ask(void *r, int m)
{
    char title[24], *e;
    const char *what = "", *lost = "UNSAVED WORK IS LOST";
    int slot = sc_slot_at[m] - 1;
    switch (sc_ask) {
    case SC_ASK_OVERWRITE:
    case SC_ASK_LOAD:
        e = sq_cat(title, sc_ask == SC_ASK_LOAD ? "LOAD SLOT " : "OVERWRITE SLOT ");
        *e++ = (char)('1' + slot);
        sq_cat(e, "?");
        what = sc_slot_name[m][slot];
        if (sc_ask == SC_ASK_OVERWRITE) lost = "WHAT IS SAVED THERE IS LOST";
        break;
    case SC_ASK_RESTORE:
        e = sq_cat(title, "RESTORE SLOT ");
        *e++ = (char)('1' + slot);
        sq_cat(e, "?");
        what = sc_bak_name[m][slot];
        lost = "SWAPS WITH THE SAVE THERE";
        break;
    default:                                              /* SC_ASK_NEW */
        sq_cat(title, "START NEW?");
        what = "AN EMPTY GRID";
        break;
    }
    sq_text(r, OP1_Q10(24), OP1_Q10(22), OP1_Q10(2), title, 0x500, sc_c_white);
    sq_text(r, OP1_Q10(24), OP1_Q10(60), OP1_Q10(1.3), what, 0x400, sc_c_white);
    sq_text(r, OP1_Q10(24), OP1_Q10(78), OP1_Q10(1.3), lost, 0x400, sc_c_grey);
    sq_dot(r, OP1_Q10(32), OP1_Q10(SC_LOW_Y - 8), OP1_Q10(6), sc_c_dot);
    sq_text(r, OP1_Q10(44), OP1_Q10(SC_LOW_Y - 14), OP1_Q10(1.5), "YES", 0x400, sc_c_white);
    sq_dot(r, OP1_Q10(152), OP1_Q10(SC_LOW_Y - 8), OP1_Q10(6), sc_c_orange);
    sq_text(r, OP1_Q10(164), OP1_Q10(SC_LOW_Y - 14), OP1_Q10(1.5), "NO", 0x400, sc_c_white);
}
static void sc_draw_saved(void *r, int m)
{
    char t[SC_NAME_MAX + 3];
    sq_text(r, OP1_Q10(24), OP1_Q10(10), OP1_Q10(1.5), "SAVED", 0x400, sc_c_grey);
    for (int row = 0; row <= SC_SLOTS; row++) {           /* NEW, then the slots */
        int32_t y = OP1_Q10(24 + row * 11);
        int s = row - 1, at = row == sc_slot_at[m];
        const char *name = s < 0 ? "NEW" : sc_slot_name[m][s];
        char *e = t;
        if (s >= 0) { *e++ = (char)('1' + s); *e++ = ' '; }
        sq_cat(e, name[0] ? name : "-");
        sq_text(r, OP1_Q10(24), y, OP1_Q10(1.3), t, 0x400,
                s >= 0 && s == sc_loaded[m] ? sc_c_dot : at ? sc_c_white : name[0] ? sc_c_grey : sc_c_minor);
        if (at) sc_draw_arrow(r, OP1_Q10(8), OP1_Q10(19), y + OP1_Q10(5), OP1_Q10(4), sc_c_cursor);
    }
    if (sc_msg && sc_msg_ms > 0) sq_text(r, OP1_Q10(24), OP1_Q10(SC_LOW_Y), OP1_Q10(1.3), sc_msg, 0x400, sc_c_white);
    else sq_text(r, OP1_Q10(24), OP1_Q10(SC_LOW_Y), OP1_Q10(1.1), "PUSH GREEN LOAD   PUSH WHITE SAVE", 0x300, sc_c_grey);
}
static void sc_scr_init(void *scr) { (void)scr; }
static void sc_scr_update(void *scr, int dt)
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    int m = SC_MODE();
    sc_init(m);
    const sc_bank_t *b = &sc_bank[m];
    int running = sc_running(m), end = b->end, at = running ? b->pos : b->cursor;
    int view = sc_view[m] = (uint16_t)sc_follow(sc_view[m], at);
    int32_t top = SC_GRID_Y, bottom = SC_GRID_Y + (SC_ROWS - 1) * 2 * SC_GRID_HDY;
    char t[8];
    sc_down(&sc_refused_flash, dt);
    if (sc_rep_dir) {                                     /* a held arrow */
        int ms = sc_rep_ms + dt, n = 0;
        for (; ms >= SC_REP_RATE && n < 8; ms -= SC_REP_RATE, n++) sc_arrow_step(sc_rep_dir);
        sc_rep_ms = (int16_t)(ms > SC_REP_RATE ? SC_REP_RATE : ms);
        at = running ? b->pos : b->cursor;
        view = sc_view[m] = (uint16_t)sc_follow(sc_view[m], at);
    }
    if (sc_msg_ms > 0) sc_msg_ms = (int16_t)(sc_msg_ms > dt ? sc_msg_ms - dt : 0);
    if (sc_saved[m]) { if (sc_asking(m)) sc_draw_ask(r, m); else sc_draw_saved(r, m); return; }

    int sa, sn;                                           /* the highlight, behind everything */
    if (!running && sc_selection(m, &sa, &sn)) {
        int a = sa - view, z = sa + sn - 1 - view;
        if (a < 0) a = 0;
        if (z > SC_VISIBLE) z = SC_VISIBLE;
        if (a <= z) sq_vbar(r, sc_x(a) - SC_GRID_DX / 2, top, sc_x(z) + SC_GRID_DX / 2, bottom, sc_c_sel);
    }
    int lit = end - view;                                 /* the columns before the loop's end */
    if (lit > SC_VISIBLE) lit = SC_VISIBLE;
    for (int row = 0; row < SC_ROWS; row++) {
        int32_t y = SC_GRID_Y + row * 2 * SC_GRID_HDY;
        if (lit > 0) sq_line(r, sc_x(0), y, sc_x(lit), y, SC_LINE, sc_c_horiz);
        if (lit < SC_VISIBLE) sq_line(r, sc_x(lit < 0 ? 0 : lit), y, sc_x(SC_VISIBLE), y, SC_LINE, sc_c_dim);
    }
    for (int c = 0; c <= SC_VISIBLE; c++) {
        int s = view + c;
        const uint8_t *col = s > end ? sc_c_dim : s % SC_BAR == 0 ? sc_c_bar : s % 4 == 0 ? sc_c_quarter : sc_c_minor;
        if (s == end) col = sc_c_white;                   /* where it loops */
        sq_line(r, sc_x(c), top, sc_x(c), bottom, SC_LINE, col);
        if (s % SC_BAR == 0 && s && c) {                  /* the bar's number under its last step */
            sq_num(t, (uint32_t)(s / SC_BAR), 1);
            sq_text(r, sc_x(c - 1) + OP1_Q10(2), bottom + OP1_Q10(3), OP1_Q10(1.1), t, 0x300, sc_c_grey);
        }
    }
    sq_line(r, sc_x(at - view), top, sc_x(at - view), bottom, SC_LINE, running ? sc_c_white : sc_c_cursor);
    for (int c = 0; c < SC_VISIBLE; c++) {                /* each note's brightness is its velocity */
        uint32_t n = b->steps[view + c];
        for (int k = 0; n && k < SC_KEYS; k++, n >>= 1) {
            if (!(n & 1)) continue;
            if (b->pick == k + 1 && view + c == b->cursor) sq_dot(r, sc_x(c), sc_key_y(k), OP1_Q10(7), sc_c_white);   /* picked */
            sq_dot(r, sc_x(c), sc_key_y(k), OP1_Q10(5), sc_c_vel[(sc_vel(m, view + c, k) * 8 - 1) / 128]);
        }
    }
    if (sc_refused_flash && sc_refused_mode == m && sc_refused_step >= view && sc_refused_step < view + SC_VISIBLE)
        sq_dot(r, sc_x(sc_refused_step - view), sc_key_y(sc_refused_key), OP1_Q10(5), sc_c_red);
    sc_draw_arrow(r, OP1_Q10(6), OP1_Q10(17), sc_key_y(b->pitch_key), OP1_Q10(4), sc_c_white);
    if (sc_msg && sc_msg_ms > 0) sq_text(r, SC_GRID_X, OP1_Q10(144), OP1_Q10(1.3), sc_msg, 0x400, sc_c_white);
    else if (sc_dial[m]) {
        sq_num(sq_cat(t, "VEL "), sc_dial_vel[m], 1);
        sq_text(r, SC_GRID_X, OP1_Q10(144), OP1_Q10(1.3), t, 0x400, sc_c_dot);
    }
}
const op1_screen_t SCREEN_boundless = { sc_scr_init, sc_scr_update };

static const op1_seq_type_t sc_type = {
    .name = SC_NAME, .player = sc_player_get, .svg = "boundless.svg", .screen = &SCREEN_boundless,
    .key = sc_key_ev, .press = sc_press_ev, .turn = sc_turn_ev, .shift_wants = sc_shift_wants,
    .midi_start = sc_midi_start };
const op1_feature_t FEATURE_boundless = {
    .api = OP1_FEATURE_API, .priority = 1000, .name = SC_NAME, .seq = &sc_type, .input = sc_input, .event = sc_event,
    .note_in = &sc_note_input };
