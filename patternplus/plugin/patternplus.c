/* Pattern+: a stock-Pattern-style grid sequencer with multiple pages, as a Hundekraft 3.3.2 sequencer type.
 * This build has the grid, pages, chains and saving (patternplus/docs/pattern-plus-poc-spec.md).
 * Screen layout and colors measured from a capture of stock Pattern on the device; the artwork is drawn here.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "op1_feature_seq.h"
#include "op1_feature_midi.h"
#include "op1_synth.h"
#include "seq/seq_text.h"
#include "pp_player.h"
#include "op1_feature.h"

#define PP_NAME       "patternplus"
#define PP_SCREEN_ID  0x2D                                /* finger's slot, shared by every kennel sequencer */
#define PP_MODE()     (*(volatile int *)0x01DE4C40 == 1)
#define PP_SHIFT()    (*(volatile uint8_t *)0x01DD7F78)
#define PP_SCREEN()   (*(volatile int *)0x018B65C8)
#define PP_SLOT(m)    (*(volatile int *)((m) ? 0xFF8016D8 : 0xFF8016D4) & 7)
#define PP_OCTAVE(m)  (((const int *)((m) ? 0x01DFE500 : 0x01DFE4E0))[PP_SLOT(m)])
/* SeqIds::name entry, which the core patches to jump to kn_seq.c's eu_seq_name: the mode's sequencer name for type 3 */
#define PP_SEQ_NAME   ((const char *(*)(int))0x01A422EC)
#define PP_KEY_LEFT   0x24
#define PP_KEY_RIGHT  0x25
enum { PP_BLUE, PP_GREEN, PP_WHITE, PP_ORANGE };
#define PP_FLASH_MS   1000

static volatile uint8_t pp_arrow_taken[2];                /* its release is ours too, wherever the press went on to */
static int32_t pp_acc[2][4];
static void pp_changed(void);
static volatile int16_t pp_swing_flash, pp_section_flash, pp_dir_flash, pp_full_flash;   /* ms left to show brightly */
/* A note refused because its column already holds as many notes as can sound: a red dot where it would have gone. */
static volatile int16_t pp_refused_flash;
static volatile uint8_t pp_refused_mode, pp_refused_page, pp_refused_col, pp_refused_key;
static void pp_refuse(int mode, int page, int col, int key)
{
    pp_refused_flash = 0;                                 /* the screen thread never draws a half-written spot */
    pp_refused_mode = (uint8_t)(mode & 1);
    pp_refused_page = (uint8_t)page;
    pp_refused_col = (uint8_t)col;
    pp_refused_key = (uint8_t)key;
    pp_refused_flash = 1000;
}

int pp_out_on(int mode, int key, int transpose, int vel)
{
    /* As stock R246 Pattern (0x01A08D24): a synth note is key + transpose; a drum's key picks the sound only and its
     * pitch is just the transposition. Since kennel 3.2.3 (2026-11-07) op1_seq_note_on takes a drum's pitch as
     * note - (key + 0x35) - drum octave * 12, so a drum sends the key's own note at the drum octave. Since 3.3
     * (2026-11-10) it adds the current synth octave to a synth note itself, so a synth note goes at octave 0 and the
     * octave arrows transpose playback live, as on stock; adding it here too would shift it twice. */
    return op1_seq_note_on(mode, key + 0x35 + (mode ? PP_OCTAVE(mode) * 12 : 0) + transpose, key, vel);
}
void pp_out_off(int id) { op1_seq_note_off(id); }

/* ---- velocity: R246 offers a key to the sequencer before it plays it (KeyHandler 0x019AC2C0, then the note record
 * 0x019AC288 where Hundekraft's keyvel sets the velocity), and USB MIDI note-ons the same way. So the note just entered
 * gets its velocity from the next note the keyboard or MIDI plays, seen by the note input observer. ---- */
static volatile int8_t pp_vel_mode = -1;                  /* a note waits for its velocity; -1: none */
static volatile uint8_t pp_vel_page, pp_vel_col, pp_vel_key;
static void pp_note_in(const op1_note *n, int param)
{
    (void)param;
    int m = pp_vel_mode, src = OP1_SRC_KIND(op1_note_source());
    if (m < 0 || (src != OP1_SRC_KEYS && src != OP1_SRC_MIDI)) return;
    pp_vel_mode = -1;
    if (pp_bank[m].pages[pp_vel_page].notes[pp_vel_col] >> pp_vel_key & 1) {
        pp_note_velocity(m, pp_vel_page, pp_vel_col, pp_vel_key, n->velocity);
        pp_changed();
    }
}
static const op1_note_input pp_note_input = { pp_note_in, 0 };
/* Velocity mode (green push on the grid): notes are entered at a value set with green, not as played, and green also
 * changes the highlighted notes or the one picked with its key. */
static volatile uint8_t pp_dial[2], pp_dial_vel[2] = { 96, 96 };
static void pp_dial_show(int mode, int vel);
static void pp_say(const char *m);
#define PP_SOFT_FULL "TOO MANY SOFT NOTES"

/* ---- player (vtable layout: op1_feature_seq.h) ---- */
static int pp_nop(void *self) { (void)self; return 0; }
static int pp_pkey_down(void *self, int key)
{
    (void)self;
    if (key < 0 || key > 23) return 0;
    int m = PP_MODE(), shown = PP_SCREEN() == PP_SCREEN_ID;
    pp_vel_mode = -1;
    if (shown) {                                          /* as stock: the key sounds and the arrow moves */
        if (PP_SHIFT() && !pp_bank[m].view) {             /* never onto a grid out of sight */
            int col = pp_edit_col(m), page = pp_bank[m].sel;
            int r = pp_dial[m] ? pp_vel_enter(m, key, pp_dial_vel[m]) : pp_note_entry(m, key);
            if (r == PP_OP_FULL) pp_say(PP_SOFT_FULL);
            else if (r) pp_refuse(m, page, col, key);     /* the column is full: a red dot, nothing saved */
            else {
                if (!pp_dial[m] && pp_bank[m].pages[page].notes[col] >> key & 1) {   /* added, not erased: its velocity comes next */
                    pp_vel_page = (uint8_t)page;
                    pp_vel_col = (uint8_t)col;
                    pp_vel_key = (uint8_t)key;
                    pp_vel_mode = (int8_t)m;
                }
                pp_changed();
            }
        }
        else if (pp_dial[m] && !pp_bank[m].view) pp_dial_show(m, pp_vel_pick(m, key));   /* the cursor's note on this key */
        else pp_set_pitch(m, key);
        return 0;
    }
    if (PP_SHIFT()) return 0;                             /* elsewhere Shift + key stays stock */
    if (!pp_has_notes(m)) return 0;                       /* as stock: with nothing to play, the key just sounds */
    pp_key_down(m, key);                                  /* synth, drum, tape, mixer: play, transposed */
    return 1;
}
static void pp_pkey_up(void *self, int key)               /* both modes: the mode can change while a key is held */
{
    (void)self;
    pp_key_up(0, key);
    pp_key_up(1, key);
}
/* ---- saving: the current work follows every change into op1.db (sq_store, a background thread, as stock's sequencers
 * save). Named collections are files, one per slot, written and read only on the main loop. ---- */
#define PP_SLOTS     8
#define PP_NAME_MAX  24
#define PP_DIR       "/yaffs2/user/patternplus"
/* An auto-save that can't be read is never written over with an empty grid (Hundekraft's plugin guide): its text is
 * kept and written back unchanged until the main loop has copied it to unreadable-s.txt / unreadable-d.txt. Then saving
 * resumes. Loading a slot or clearing on purpose also lets it go. A copy that fails is tried again after each later
 * change, PP_KEPT_TRIES times a boot at most, and says each time that the work is not being saved. */
#define PP_KEPT_TRIES 8
static char pp_kept[2][PP_STORE_MAX];
static volatile int16_t pp_kept_len[2];
static volatile uint8_t pp_kept_try[2], pp_kept_tries[2];
static int pp_store_ser(int pos, char *out, int n)        /* saver thread */
{
    int len = pp_kept_len[pos & 1], o = 0;
    if (!len) return pp_serialize(pos, out, n);
    for (int i = 0; i < len && o + 2 <= n; i++) {          /* a quote is doubled, as SQL wants inside '...' */
        char c = pp_kept[pos & 1][i];
        if (c == '\'') out[o++] = c;
        out[o++] = c;
    }
    return o;
}
static int pp_store_parse(int pos, const char *s, int len)
{
    int r = pp_parse(pos, s, len);
    if (r) {
        for (int i = 0; i < len && i < PP_STORE_MAX; i++) pp_kept[pos & 1][i] = s[i];
        pp_kept_len[pos & 1] = (int16_t)(len < PP_STORE_MAX ? len : PP_STORE_MAX);
        pp_kept_try[pos & 1] = 1;
        op1_toast("Pattern+ save unreadable, copy kept");
    }
    return r;
}
static char pp_sql[PP_STORE_MAX + 64];                    /* the INSERT around the longest save text */
static sq_store_t pp_store = { .name = "patternplus", .ser = pp_store_ser, .parse = pp_store_parse,
                               .sql = pp_sql, .cap = sizeof pp_sql, .maxlen = PP_STORE_MAX + 1 };
static void pp_changed(void) { pp_kept_try[0] = pp_kept_try[1] = 1; sq_store_dirty(&pp_store); }
static void pp_let_go(int mode) { pp_kept_len[mode & 1] = 0; }   /* the user replaced the work on purpose */

enum { PP_ASK_NONE, PP_ASK_LOAD, PP_ASK_NEW, PP_ASK_PASTE, PP_ASK_OVERWRITE, PP_ASK_RESTORE, PP_ASK_BAKE };
static char pp_slot_name[2][PP_SLOTS][PP_NAME_MAX + 1];   /* upper case; empty: nothing in the slot */
static char pp_bak_name[2][PP_SLOTS][PP_NAME_MAX + 1];    /* the slot's backup (what it held before its last save) */
static char pp_file_buf[PP_NAME_MAX + 1 + PP_STORE_MAX], pp_bak_buf[PP_NAME_MAX + 1 + PP_STORE_MAX];
static int8_t pp_loaded[2] = { -1, -1 };
/* work for the main loop: each has its own flag, so asking for one never loses another */
static volatile uint8_t pp_want_scan[2], pp_want_load, pp_load_mode, pp_load_slot, pp_want_restore;
static volatile uint8_t pp_slot_at[2], pp_ask, pp_ask_mode, pp_ask_page, pp_save_mode, pp_save_slot;
static const char *volatile pp_msg;
static volatile int16_t pp_msg_ms;
#define PP_MSG_MS 3000
static void pp_say(const char *m) { pp_msg = m; pp_msg_ms = PP_MSG_MS; }
/* A question fills the screen (pp_draw_ask) and waits for green (yes) or orange (no); nothing else works meanwhile. It
 * belongs to the mode that asked it, and to the page shown then; leaving the screen cancels it. */
static void pp_ask_for(int mode, int ask)
{
    pp_ask_mode = (uint8_t)(mode & 1);
    pp_ask_page = pp_bank[mode & 1].sel;
    pp_ask = (uint8_t)ask;
    pp_msg_ms = 0;
}
static void pp_dial_toggle(int mode)
{
    pp_dial[mode] = (uint8_t)!pp_dial[mode];
    pp_vel_unpick(mode);
    if (pp_dial[mode]) pp_msg_ms = 0; else pp_say("VELOCITY AS PLAYED");
}
static void pp_dial_show(int mode, int vel)               /* a picked note's velocity is now the value; 0: none picked */
{
    if (!vel) return;
    pp_dial_vel[mode] = (uint8_t)vel;
    pp_msg_ms = 0;
}
static void pp_dial_turn(int mode, int by)
{
    int v = pp_dial_vel[mode] + by;
    v = v < 1 ? 1 : v > PP_VELOCITY ? PP_VELOCITY : v;
    pp_dial_show(mode, v);
    int n = pp_vel_apply(mode, v);
    if (n > 0) pp_changed();
    if (n < 0) pp_say(PP_SOFT_FULL);
}
static int pp_asking(int mode) { return pp_ask != PP_ASK_NONE && pp_ask_mode == (mode & 1); }
/* The paste and write questions name a page: once another page is shown (the cursor walked along the chain), they are
 * withdrawn. */
static void pp_ask_check(void)
{
    if ((pp_ask == PP_ASK_PASTE || pp_ask == PP_ASK_BAKE) && pp_bank[pp_ask_mode].sel != pp_ask_page) {
        pp_ask = PP_ASK_NONE;
        pp_msg_ms = 0;
    }
}
/* "<before><page letter><after>": one buffer, as only one message shows at a time */
static char pp_msg_buf[40];
static const char *pp_page_msg(const char *before, int page, const char *after)
{
    char *e = sq_cat(pp_msg_buf, before);
    *e++ = (char)('A' + page);
    *e = 0;
    sq_cat(e, after);
    return pp_msg_buf;
}

/* s3.txt is Synth's slot 3; s3.bak is its backup, written just before a save replaces it */
static void pp_slot_path(char *p, int mode, int slot, int bak)
{
    p = sq_cat(p, PP_DIR "/");
    *p++ = mode ? 'd' : 's';
    *p++ = (char)('1' + slot);
    sq_cat(p, bak ? ".bak" : ".txt");
}
static int pp_read(int mode, int slot, int bak, char *buf, int cap)   /* bytes read, or -1 */
{
    char path[48];
    pp_slot_path(path, mode, slot, bak);
    int fd = op1_file_open(path, OP1_FILE_READ), n = -1;
    if (fd >= 0) { n = op1_file_read(fd, buf, cap); op1_file_close(fd); }
    return n;
}
static int pp_write(int mode, int slot, int bak, const char *buf, int n)   /* 1 if all written */
{
    char path[48];
    op1_file_mkdir(PP_DIR);
    pp_slot_path(path, mode, slot, bak);
    int fd = op1_file_open(path, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC), wrote = -1;
    if (fd >= 0) { wrote = op1_file_write(fd, buf, n); op1_file_close(fd); }
    return wrote == n;
}
static void pp_set_name_in(char *d, const char *s, int n)
{
    int i = 0;
    for (; i < n && i < PP_NAME_MAX; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    d[i] = 0;
}
static void pp_set_name(int mode, int slot, const char *s, int n) { pp_set_name_in(pp_slot_name[mode][slot], s, n); }
/* the slot's name line from its file's start; -1 if the file isn't a slot's */
static int pp_name_len(const char *buf, int n)
{
    for (int i = 0; i < n && i <= PP_NAME_MAX; i++) if (buf[i] == '\n') return i ? i : -1;
    return -1;
}
static void pp_do_scan(int mode)
{
    for (int s = 0; s < PP_SLOTS; s++)
        for (int bak = 0; bak < 2; bak++) {
            int n = pp_read(mode, s, bak, pp_file_buf, PP_NAME_MAX + 1);
            int len = n > 0 ? pp_name_len(pp_file_buf, n) : -1;
            pp_set_name_in(bak ? pp_bak_name[mode][s] : pp_slot_name[mode][s], pp_file_buf, len > 0 ? len : 0);
        }
}
static void pp_do_load(int mode, int slot)
{
    int n = pp_read(mode, slot, 0, pp_file_buf, sizeof pp_file_buf);
    int len = n > 0 ? pp_name_len(pp_file_buf, n) : -1;
    if (len <= 0 || pp_parse(mode, pp_file_buf + len + 1, n - len - 1)) { pp_say("NOT LOADED  FILE UNREADABLE"); return; }
    pp_let_go(mode);
    pp_loaded[mode] = (int8_t)slot;
    pp_bank[mode & 1].view = PP_VIEW_GRID;               /* to the work just loaded */
    pp_say("LOADED");
    pp_changed();
}
static void pp_save_done(const char *text, int ok)        /* main loop */
{
    if (!ok) return;
    int mode = pp_save_mode, slot = pp_save_slot, n = 0;
    if (pp_slot_name[mode][slot][0]) {                    /* what the slot holds becomes its backup, or nothing is saved */
        int old = pp_read(mode, slot, 0, pp_bak_buf, sizeof pp_bak_buf);
        int len = old > 0 ? pp_name_len(pp_bak_buf, old) : -1;
        if (len > 0) {
            if (!pp_write(mode, slot, 1, pp_bak_buf, old)) { pp_say("NOT SAVED  BACKUP FAILED"); pp_want_scan[mode & 1] = 1; return; }
            pp_set_name_in(pp_bak_name[mode][slot], pp_bak_buf, len);
        }
    }
    if (!text || !text[0]) text = "UNTITLED";
    while (text[n] && n < PP_NAME_MAX) { pp_file_buf[n] = text[n]; n++; }
    pp_file_buf[n] = '\n';
    int total = n + 1 + pp_serialize(mode, pp_file_buf + n + 1, PP_STORE_MAX);
    if (!pp_write(mode, slot, 0, pp_file_buf, total)) { pp_say("SAVE FAILED"); pp_want_scan[mode & 1] = 1; return; }
    pp_set_name(mode, slot, text, n);
    pp_loaded[mode] = (int8_t)slot;
    pp_bank[mode & 1].view = PP_VIEW_GRID;               /* back to work */
    pp_say("SAVED");
}
/* The slot and its backup swap, so restoring again brings back what was there. */
static void pp_do_restore(int mode, int slot)            /* main loop */
{
    int now = pp_read(mode, slot, 0, pp_bak_buf, sizeof pp_bak_buf);
    int was = pp_read(mode, slot, 1, pp_file_buf, sizeof pp_file_buf);
    int now_len = now > 0 ? pp_name_len(pp_bak_buf, now) : -1, was_len = was > 0 ? pp_name_len(pp_file_buf, was) : -1;
    if (was_len <= 0) { pp_say("BACKUP UNREADABLE"); pp_want_scan[mode & 1] = 1; return; }
    if (now_len > 0 && !pp_write(mode, slot, 1, pp_bak_buf, now)) { pp_say("NOT RESTORED"); pp_want_scan[mode & 1] = 1; return; }
    if (!pp_write(mode, slot, 0, pp_file_buf, was)) {    /* the slot's own save is safe in the backup */
        pp_say("RESTORE FAILED  SEE BACKUP");
        pp_want_scan[mode & 1] = 1;
        return;
    }
    pp_set_name(mode, slot, pp_file_buf, was_len);
    pp_set_name_in(pp_bak_name[mode][slot], pp_bak_buf, now_len > 0 ? now_len : 0);
    if (pp_loaded[mode] == slot) pp_loaded[mode] = -1;  /* the work no longer matches it */
    pp_say("RESTORED");
}
static op1_text_entry_t pp_entry = { "COLLECTION NAME", 0, 0, PP_NAME_MAX, 0, pp_save_done, 0 };
static void pp_keep_unreadable(void)                      /* main loop */
{
    for (int m = 0; m < 2; m++) {
        int len = pp_kept_len[m];
        if (!len || !pp_kept_try[m] || pp_kept_tries[m] >= PP_KEPT_TRIES) continue;
        pp_kept_try[m] = 0;
        pp_kept_tries[m]++;
        op1_file_mkdir(PP_DIR);
        int fd = op1_file_open(m ? PP_DIR "/unreadable-d.txt" : PP_DIR "/unreadable-s.txt",
                               OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC), wrote = -1;
        if (fd >= 0) { wrote = op1_file_write(fd, pp_kept[m], len); op1_file_close(fd); }
        if (wrote != len) {                               /* not copied: the database keeps it until a load or clear */
            op1_toast("Pattern+ autosave off, save to slot");
            continue;
        }
        pp_let_go(m);
        pp_changed();
    }
}
static int pp_is_shown(void);
static void pp_event(int id, int32_t arg)
{
    (void)arg;
    if (id != OP1_EV_SERVICE) return;
    pp_keep_unreadable();
    if (pp_ask != PP_ASK_NONE && !pp_is_shown()) pp_ask = PP_ASK_NONE;   /* left with a mode key: no */
    for (int m = 0; m < 2; m++)                          /* flags clear first: a request made meanwhile is kept */
        if (pp_want_scan[m]) { pp_want_scan[m] = 0; pp_do_scan(m); }
    if (pp_want_load) { pp_want_load = 0; pp_do_load(pp_load_mode, pp_load_slot); }
    if (pp_want_restore) { pp_want_restore = 0; pp_do_restore(pp_load_mode, pp_load_slot); }
}
/* The saved view's lines: NEW (an empty pattern, loaded like a slot), then slots 1 to PP_SLOTS. */
static void pp_slot_move(int mode, int delta)
{
    int at = pp_slot_at[mode] + delta;
    pp_slot_at[mode] = (uint8_t)(at < 0 ? 0 : at > PP_SLOTS ? PP_SLOTS : at);
    pp_msg_ms = 0;
}
static void pp_name_entry(int mode, int slot)
{
    pp_save_mode = (uint8_t)mode;
    pp_save_slot = (uint8_t)slot;
    pp_entry.initial = pp_slot_name[mode][slot][0] ? pp_slot_name[mode][slot] : 0;
    if (op1_text_entry(&pp_entry)) pp_say("SAVE FAILED");
}
static void pp_saved_press(int mode, int knob, int shift)
{
    int slot = pp_slot_at[mode] - 1;                      /* -1: NEW */
    if (pp_ask != PP_ASK_NONE) {                          /* a question is up: green push confirms, orange cancels */
        int ask = pp_ask;
        if (knob == PP_ORANGE) { pp_ask = PP_ASK_NONE; pp_say("CANCELLED"); }
        if (knob != PP_GREEN) return;
        pp_ask = PP_ASK_NONE;
        pp_msg_ms = 0;
        if (ask == PP_ASK_OVERWRITE) pp_name_entry(mode, slot);
        else if (ask == PP_ASK_RESTORE) { pp_load_mode = (uint8_t)mode; pp_load_slot = (uint8_t)slot; pp_want_restore = 1; }
        else if (ask == PP_ASK_NEW) {
            pp_clear(mode);
            pp_let_go(mode);
            pp_loaded[mode] = -1;
            pp_bank[mode].view = PP_VIEW_GRID;
            pp_say("NEW");
            pp_changed();
        } else { pp_load_mode = (uint8_t)mode; pp_load_slot = (uint8_t)slot; pp_want_load = 1; }
        return;
    }
    if (shift) {                                          /* Shift + green: the slot's backup */
        if (knob != PP_GREEN || slot < 0) return;
        if (!pp_bak_name[mode][slot][0]) { pp_say("NO BACKUP"); return; }
        pp_ask_for(mode, PP_ASK_RESTORE);
        return;
    }
    if (knob == PP_GREEN) {
        if (slot >= 0 && !pp_slot_name[mode][slot][0]) { pp_say("NOTHING SAVED HERE"); return; }
        pp_ask_for(mode, slot < 0 ? PP_ASK_NEW : PP_ASK_LOAD);
    } else if (knob == PP_WHITE) {
        if (slot < 0) { pp_say("PICK A SLOT TO SAVE"); return; }
        if (pp_slot_name[mode][slot][0]) pp_ask_for(mode, PP_ASK_OVERWRITE);   /* a used slot asks first */
        else pp_name_entry(mode, slot);
    }
}

static void pp_preset(void *self) { (void)self; pp_rewind(PP_MODE()); }
static void pp_ptick(void *self, int counter) { (void)self; (void)counter; pp_tick(PP_MODE()); }
static void pp_pstop(void *self) { (void)self; pp_silence_all(0); pp_silence_all(1); }
static const uint32_t pp_vt[16] = {
    0, 0,  0, (uint32_t)pp_nop,  0, (uint32_t)pp_pkey_down,  0, (uint32_t)pp_pkey_up,
    0, (uint32_t)pp_preset,  0, (uint32_t)pp_ptick,  0, (uint32_t)pp_nop,  0, (uint32_t)pp_pstop };
static struct { const uint32_t *vt; uint32_t pad[7]; } pp_player = { pp_vt, { 0 } };
static void *pp_player_get(void)
{
    pp_init(0);
    pp_init(1);
    sq_store_load(&pp_store);
    return &pp_player;
}

/* ---- input ---- */
static int pp_is_shown(void)
{
    if (PP_SCREEN() != PP_SCREEN_ID) return 0;
    const char *a = PP_SEQ_NAME(3), *b = PP_NAME;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
/* The core keeps left / right for the keyboard octave on sequencer screens; this filter runs before it, and stock
 * Pattern moves its cursor with them. */
/* Stop twice in a row, as on tape: the second press, with playback stopped, takes the cursor to the first step of the
 * page that plays first. The press goes on to the core either way. */
#define PP_KEY_STOP 0x23
static volatile uint8_t pp_stop_last;                     /* the last key pressed was stop */
static void pp_stop_check(const op1_input *in)
{
    if (in->type != OP1_IN_KEY || !in->pressed) return;
    int stop = in->code == PP_KEY_STOP;
    if (stop && pp_stop_last && pp_is_shown() && !pp_running(PP_MODE()) && !pp_bank[PP_MODE()].view
        && !pp_asking(PP_MODE())) pp_cursor_home(PP_MODE());
    pp_stop_last = (uint8_t)stop;
}
static int pp_input(const op1_input *in)
{
    pp_stop_check(in);
    if (in->type != OP1_IN_KEY || (in->code != PP_KEY_LEFT && in->code != PP_KEY_RIGHT)) return 0;
    int i = in->code == PP_KEY_RIGHT;
    if (in->pressed) {
        if (!pp_is_shown()) return 0;
        pp_arrow_taken[i] = 1;
        if (pp_asking(PP_MODE())) return 1;               /* the question screen takes only its answer */
        if (pp_bank[PP_MODE()].view == PP_VIEW_SAVED) pp_slot_move(PP_MODE(), i ? 1 : -1);
        else if (pp_bank[PP_MODE()].view == PP_VIEW_RHYTHM) return 1;   /* nothing to move here */
        else if (pp_bank[PP_MODE()].view) pp_chain_move(PP_MODE(), i ? 1 : -1);
        else if (PP_SHIFT() && pp_running(PP_MODE())) pp_live_move(PP_MODE(), i ? 1 : -1);   /* as stock: frees the cursor */
        else if (PP_SHIFT()) pp_select_move(PP_MODE(), i ? 1 : -1);   /* stopped: highlights steps on the page */
        else pp_move_cursor(PP_MODE(), i ? 1 : -1);
    } else {
        if (!pp_arrow_taken[i]) return 0;
        pp_arrow_taken[i] = 0;
    }
    return 1;
}
/* A page is a named grid; its pattern is what lift copies, scissors cuts (leaving the page blank) and drop pastes
 * (Shift + drop: onto a new last page). Shift + scissors deletes the page itself, renaming later pages and removing its
 * chain entries. Grid view and stopped only. Only pasting over a
 * page that holds notes asks first. With steps highlighted (Shift + arrow), lift and scissors take those steps instead,
 * and drop pastes them at the cursor (Shift + drop: inserted, pushing the rest right). Stopped, Shift + orange push undoes any edit and blue push redoes it. */
#define PP_KEY_LIFT     0x0A
#define PP_KEY_DROP     0x0B
#define PP_KEY_SCISSORS 0x0C
static const char *pp_steps_msg(const char *before, int n)
{
    char *e = sq_num(sq_cat(pp_msg_buf, before), (uint32_t)n, 1);
    sq_cat(e, n == 1 ? " STEP" : " STEPS");
    return pp_msg_buf;
}
static void pp_pasted(int mode)
{
    if (pp_page_paste(mode) != PP_OP_OK) return;
    pp_say(pp_page_msg("PASTED ON ", pp_bank[mode].sel, ""));
    pp_changed();
}
static int pp_key_ev(int mode, int code, int pressed, int shift)
{
    if (code < PP_KEY_LIFT || code > PP_KEY_SCISSORS) return 0;
    mode &= 1;
    const pp_bank_t *b = &pp_bank[mode];
    if (!pressed || b->view != PP_VIEW_GRID || pp_asking(mode)) return 1;
    if (pp_running(mode)) { pp_say("STOP FIRST"); return 1; }
    int at, n;
    if (pp_selection(mode, &at, &n) && (code == PP_KEY_LIFT || (code == PP_KEY_SCISSORS && !shift))) {
        if (code == PP_KEY_LIFT) pp_range_copy(mode); else { pp_range_cut(mode); pp_changed(); }
        pp_say(pp_steps_msg(code == PP_KEY_LIFT ? "COPIED " : "CUT ", n));
        return 1;
    }
    if (code == PP_KEY_DROP && b->has_clip && b->clip_cols) {   /* steps: over what is there, or inserted */
        int r = pp_range_paste(mode, shift);
        if (r == PP_OP_VOICES) { pp_say("TOO MANY NOTES FOR SYNTH"); return 1; }
        pp_say(pp_steps_msg(shift ? "INSERTED " : "PASTED ", b->clip_cols));
        pp_changed();
        return 1;
    }
    if (code == PP_KEY_LIFT) {
        pp_page_copy(mode);
        pp_say(pp_page_msg("COPIED ", b->sel, ""));
    } else if (code == PP_KEY_SCISSORS && shift) {        /* the page itself goes; undo brings it back */
        int was = b->sel;
        if (pp_page_delete(mode) == PP_OP_EMPTY) { pp_say("ONLY PAGE"); return 1; }
        pp_say(pp_page_msg("DELETED ", was, ""));
        pp_changed();
    } else if (code == PP_KEY_SCISSORS) {
        pp_page_cut(mode);
        pp_say(pp_page_msg("CUT ", b->sel, ""));
        pp_changed();
    } else if (!b->has_clip) {
        pp_say("NOTHING COPIED");
    } else if (shift) {
        if (pp_page_paste_new(mode) == PP_OP_FULL) { pp_full_flash = PP_FLASH_MS; return 1; }
        pp_say(pp_page_msg("PASTED ON NEW ", b->sel, ""));
        pp_changed();
    } else if (pp_page_blank(mode, b->sel)) {
        pp_pasted(mode);
    } else {
        pp_ask_for(mode, PP_ASK_PASTE);
    }
    return 1;
}
static void pp_page_answer(int mode, int knob)            /* the paste question is up */
{
    if (knob == PP_ORANGE) { pp_ask = PP_ASK_NONE; pp_say("CANCELLED"); }
    if (knob != PP_GREEN) return;
    pp_ask = PP_ASK_NONE;
    pp_msg_ms = 0;
    if (pp_running(mode)) { pp_say("STOP FIRST"); return; }
    pp_pasted(mode);
}
/* The rhythm view: white push goes back to the grid; Shift + green push writes the rhythm into the page shown. Blue and
 * orange pushes work as on the grid (redo, one page, undo or follow again). */
static int pp_rhythm_press(int mode, int knob, int shift)   /* 1: handled */
{
    const pp_bank_t *b = &pp_bank[mode & 1];
    if (knob == PP_WHITE && !shift) { pp_rhythm_view(mode, 0); pp_msg_ms = 0; return 1; }
    if (knob != PP_GREEN) return knob == PP_WHITE;
    if (!shift) return 1;
    if (pp_running(mode)) pp_say("STOP FIRST");
    else if (!b->trig) pp_say("NO RHYTHM");
    else if (b->trig_mode != PP_TRIG_MUTE) pp_say("DELAY MUTES NOTHING  USE MUTE");
    else pp_ask_for(mode, PP_ASK_BAKE);
    return 1;
}
static void pp_bake_answer(int mode, int knob)            /* the write question is up */
{
    if (knob == PP_ORANGE) { pp_ask = PP_ASK_NONE; pp_say("CANCELLED"); }
    if (knob != PP_GREEN) return;
    pp_ask = PP_ASK_NONE;
    pp_msg_ms = 0;
    if (pp_trig_bake(mode) == PP_OP_RUNNING) { pp_say("STOP FIRST"); return; }
    pp_say(pp_page_msg("WRITTEN INTO ", pp_bank[mode].sel, "  RHYTHM OFF"));
    pp_changed();
}
static void pp_press_ev(int mode, int knob, int shift)
{
    int chain_view = pp_bank[mode & 1].view, save = 0;    /* save: something that is saved changed */
    if (pp_ask && pp_ask_mode != (mode & 1)) { pp_ask = PP_ASK_NONE; pp_msg_ms = 0; }   /* asked in the other mode */
    pp_ask_check();
    if (pp_asking(mode) && knob != PP_GREEN && knob != PP_ORANGE) return;   /* only the answer */
    if (shift && knob == PP_WHITE) {
        pp_view_toggle(mode);
        pp_msg_ms = 0;
        if (pp_bank[mode & 1].view == PP_VIEW_SAVED) pp_want_scan[mode & 1] = 1;
        return;
    }
    if (chain_view == PP_VIEW_SAVED) { pp_saved_press(mode & 1, knob, shift); return; }
    if (pp_ask == PP_ASK_PASTE) { pp_page_answer(mode & 1, knob); return; }
    if (pp_ask == PP_ASK_BAKE) { pp_bake_answer(mode & 1, knob); return; }
    if (chain_view == PP_VIEW_RHYTHM && pp_rhythm_press(mode, knob, shift)) return;
    if (chain_view == PP_VIEW_GRID && knob == PP_WHITE && !shift) {   /* the rhythm view */
        pp_rhythm_view(mode, 1);
        pp_msg_ms = 0;
        return;
    }
    if (chain_view == PP_VIEW_GRID && knob == PP_GREEN && !shift) { pp_dial_toggle(mode & 1); return; }
    if (!shift && knob == PP_ORANGE) {                    /* one page: the cursor and HOLD stay on it, or the chain again */
        if (!pp_bank[mode & 1].chain_len) pp_say("NO CHAIN");
        else pp_set_solo(mode, !pp_bank[mode & 1].solo);
    }
    if (!shift && knob == PP_BLUE) {                      /* redo, stopped */
        int r = pp_redo(mode);
        save = r == PP_OP_OK;
        pp_say(save ? "REDONE" : r == PP_OP_RUNNING ? "STOP FIRST" : "NOTHING TO REDO");
    }
    if (shift) {
        if (knob == PP_ORANGE) {                          /* playing: follow the chain again; stopped: undo */
            if (pp_running(mode)) { pp_resume_follow(mode); save = 1; }
            else {
                save = pp_undo(mode) == PP_OP_OK;
                pp_say(save ? "UNDONE" : "NOTHING TO UNDO");
            }
        }
        if (!chain_view && knob == PP_BLUE) { pp_page_prev(mode); save = 1; }
        if (!chain_view && knob == PP_GREEN) {
            if (pp_page_next(mode) < 0) pp_full_flash = PP_FLASH_MS; else save = 1;
        }
    } else if (chain_view) {
        if (knob == PP_GREEN) {
            if (pp_chain_insert(mode) < 0) pp_full_flash = PP_FLASH_MS; else save = 1;
        }
        if (knob == PP_WHITE) { pp_chain_remove(mode); save = 1; }
    }
    if (save) pp_changed();                               /* the cursor, HOLD and the views are not saved */
}
static void pp_turn_ev(int mode, int knob, int delta, int shift)
{
    if (pp_asking(mode)) return;
    int32_t *acc = &pp_acc[mode & 1][knob & 3];
    if ((*acc > 0 && delta < 0) || (*acc < 0 && delta > 0)) *acc = 0;
    *acc += delta;
    int st = *acc / 1024;
    if (!st) return;
    *acc -= st * 1024;
    if (pp_bank[mode & 1].view == PP_VIEW_RHYTHM) {       /* white: pattern (Shift: rotate); green: mute / delay */
        if (knob == PP_WHITE) { if (shift) pp_trig_rotate(mode, st); else pp_trig_pick(mode, st); pp_changed(); }
        if (knob == PP_GREEN && !shift) { pp_trig_set_mode(mode, st); pp_changed(); }
        if (knob == PP_ORANGE && !shift) pp_set_hold(mode, st > 0);
        return;
    }
    if (pp_bank[mode & 1].view) {                         /* the grid's own settings don't change out of sight */
        if (pp_bank[mode & 1].view == PP_VIEW_SAVED) {    /* orange does nothing here: playback carries on as it was */
            if (knob == PP_BLUE && !shift) pp_slot_move(mode & 1, st);
            return;
        }
        if (shift) return;
        if (knob == PP_ORANGE) pp_set_hold_from(mode, st > 0, pp_bank[mode & 1].chain_cursor);   /* from the underline */
        if (knob == PP_BLUE) pp_chain_move(mode, st);
        if (knob == PP_GREEN) { pp_chain_pick(mode, st); pp_changed(); }
        return;
    }
    int save = 1, page = pp_bank[mode & 1].sel;           /* the cursor and HOLD are not saved; the page shown is */
    switch (knob) {
    case PP_BLUE:
        if (shift) pp_erase_move(mode, st);
        else { pp_move_cursor(mode, st); save = pp_bank[mode & 1].sel != page; }
        break;
    case PP_GREEN:                                        /* in velocity mode the value, Shift: by tens */
        if (pp_dial[mode & 1]) { pp_dial_turn(mode & 1, shift ? st * 10 : st); save = 0; }
        else if (shift) pp_rotate(mode, st);
        else { pp_add_swing(mode, st); pp_swing_flash = PP_FLASH_MS; }
        break;
    case PP_WHITE:
        if (shift) pp_move_section(mode, st); else pp_add_length(mode, st);
        pp_section_flash = PP_FLASH_MS;
        break;
    case PP_ORANGE:
        if (shift) { pp_add_dir(mode, st); pp_dir_flash = PP_FLASH_MS; }
        else { pp_set_hold(mode, st > 0); save = 0; }
        break;
    }
    if (save) pp_changed();
}
static int pp_shift_wants(int key) { return key >= 0 && key <= 23; }
static void pp_midi_start(void) { pp_rewind(0); pp_rewind(1); }

/* ---- screen: coordinates are the device's 320 x 160, Q10 ---- */
#define PP_GRID_X   54016                                 /* 52.75 */
#define PP_GRID_DX  12096                                 /* 11.8125 per column */
#define PP_GRID_Y   14080                                 /* 13.75 */
#define PP_GRID_HDY 4544                                  /* 4.4375 per half row: black keys sit between the lines */
#define PP_ROWS     14
#define PP_LINE     0x400
static const uint8_t pp_c_minor[4] = { 62, 52, 88, 255 }, pp_c_quarter[4] = { 121, 113, 171, 255 };
static const uint8_t pp_c_horiz[4] = { 84, 70, 110, 255 }, pp_c_dim[4] = { 24, 20, 30, 255 };
static const uint8_t pp_c_dot[4] = { 0, 240, 130, 255 }, pp_c_off[4] = { 128, 128, 140, 255 };
static const uint8_t pp_c_cursor[4] = { 180, 210, 255, 255 }, pp_c_white[4] = { 255, 255, 255, 255 };
static const uint8_t pp_c_swing_dim[4] = { 15, 60, 50, 255 }, pp_c_swing[4] = { 0, 223, 160, 255 };
static const uint8_t pp_c_red_dim[4] = { 69, 39, 52, 255 }, pp_c_red[4] = { 245, 38, 94, 255 };
static const uint8_t pp_c_grey[4] = { 155, 158, 161, 255 };
static const uint8_t pp_c_sel[4] = { 40, 60, 110, 255 };   /* the highlight */
/* half rows above the F that starts each keyboard octave */
static const uint8_t pp_key_half[12] = { 0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12 };

static int32_t pp_col_x(int col) { return PP_GRID_X + col * PP_GRID_DX; }
static int32_t pp_key_y(int key) { return PP_GRID_Y + (26 - ((key >= 12 ? 14 : 0) + pp_key_half[key >= 12 ? key - 12 : key])) * PP_GRID_HDY; }
static void pp_flash_down(volatile int16_t *f, int dt) { if (*f > 0) *f = (int16_t)(*f > dt ? *f - dt : 0); }

static void pp_draw_grid(void *r, const pp_page_t *p)
{
    int32_t top = PP_GRID_Y, bottom = PP_GRID_Y + (PP_ROWS - 1) * 2 * PP_GRID_HDY;
    int s = p->start, e = s + p->len;
    for (int row = 0; row < PP_ROWS; row++) {
        int32_t y = PP_GRID_Y + row * 2 * PP_GRID_HDY;
        if (s) sq_line(r, pp_col_x(0), y, pp_col_x(s), y, PP_LINE, pp_c_dim);
        if (e < PP_COLS) sq_line(r, pp_col_x(e), y, pp_col_x(PP_COLS), y, PP_LINE, pp_c_dim);
        sq_line(r, pp_col_x(s), y, pp_col_x(e), y, PP_LINE, pp_c_horiz);
    }
    for (int c = 0; c <= PP_COLS; c++) {
        const uint8_t *col = c < s || c > e ? pp_c_dim : c == 0 || c == PP_COLS ? pp_c_horiz : c % 4 == 0 ? pp_c_quarter : pp_c_minor;
        sq_line(r, pp_col_x(c), top, pp_col_x(c), bottom, PP_LINE, col);
    }
}
/* a note's green in velocity mode, softest to full, as Boundless draws them */
static const uint8_t pp_c_vel[8][4] = {
    { 0, 72, 39, 255 }, { 0, 96, 52, 255 }, { 0, 120, 65, 255 }, { 0, 144, 78, 255 },
    { 0, 168, 91, 255 }, { 0, 192, 104, 255 }, { 0, 216, 117, 255 }, { 0, 240, 130, 255 } };
static void pp_draw_notes(void *r, const pp_bank_t *b, const pp_page_t *p)
{
    int m = (int)(b - pp_bank), dial = pp_dial[m];
    int s = p->start, e = s + p->len;
    for (int c = 0; c < PP_COLS; c++) {
        uint32_t notes = p->notes[c];
        if (!notes) continue;
        const uint8_t *col = c >= s && c < e ? pp_c_dot : pp_c_off;
        for (int k = 0; notes && k < PP_KEYS; k++, notes >>= 1) {
            if (!(notes & 1)) continue;
            if (b->pick == k + 1 && c == b->cursor) sq_dot(r, pp_col_x(c), pp_key_y(k), OP1_Q10(7), pp_c_white);   /* picked */
            int v = dial && col == pp_c_dot ? pp_vel(m, b->sel, c, k) : 0;
            sq_dot(r, pp_col_x(c), pp_key_y(k), OP1_Q10(5), v ? pp_c_vel[(v * 8 - 1) / 128] : col);
        }
    }
}
static void pp_draw_arrow(void *r, int32_t x0, int32_t x1, int32_t y, int32_t head, const uint8_t *c)
{
    int32_t back = x1 > x0 ? x1 - head : x1 + head;
    sq_line(r, x0, y, x1, y, PP_LINE, c);
    sq_line(r, back, y - head, x1, y, PP_LINE, c);
    sq_line(r, back, y + head, x1, y, PP_LINE, c);
}
static void pp_draw_box(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const uint8_t *c)
{
    sq_line(r, x0, y0, x1, y0, PP_LINE, c);
    sq_line(r, x1, y0, x1, y1, PP_LINE, c);
    sq_line(r, x1, y1, x0, y1, PP_LINE, c);
    sq_line(r, x0, y1, x0, y0, PP_LINE, c);
}
static void pp_draw_side(void *r, const pp_bank_t *b, const pp_page_t *p, int running)
{
    char t[8], *e;
    e = sq_num(t, p->swing, 1);
    sq_cat(e, "%");
    sq_text(r, OP1_Q10(252), OP1_Q10(16), OP1_Q10(2.7), t, 0x500,
            pp_swing_flash || p->swing != PP_SWING_NONE ? pp_c_swing : pp_c_swing_dim);   /* bright: changing, or any swing at all */

    const uint8_t *hold = b->hold ? pp_c_red : pp_c_red_dim;
    pp_draw_box(r, OP1_Q10(257), OP1_Q10(49), OP1_Q10(295), OP1_Q10(67), hold);
    sq_text(r, OP1_Q10(263), OP1_Q10(54), OP1_Q10(1.3), "HOLD", 0x400, hold);

    const uint8_t *dir = running || pp_dir_flash ? pp_c_red : pp_c_red_dim;
    int32_t ax0 = OP1_Q10(261), ax1 = OP1_Q10(290), ay = OP1_Q10(87);
    if (p->dir == PP_DIR_REVERSE) pp_draw_arrow(r, ax1, ax0, ay, OP1_Q10(9), dir);
    else if (p->dir == PP_DIR_FORWARD) pp_draw_arrow(r, ax0, ax1, ay, OP1_Q10(9), dir);
    else {
        pp_draw_arrow(r, ax1, ax0, ay - OP1_Q10(5), OP1_Q10(5), dir);
        pp_draw_arrow(r, ax0, ax1, ay + OP1_Q10(5), OP1_Q10(5), dir);
    }

    if (pp_full_flash) {
        sq_text(r, OP1_Q10(258), OP1_Q10(108), OP1_Q10(1.5), "FULL", 0x400, pp_c_red);
        return;
    }
    t[0] = (char)('A' + b->sel);                          /* the page, and the last page there is */
    t[1] = 0;
    sq_text(r, OP1_Q10(258), OP1_Q10(104), OP1_Q10(3), t, 0x600, pp_c_white);
    t[0] = '/';
    t[1] = (char)('A' + b->count - 1);
    t[2] = 0;
    sq_text(r, OP1_Q10(276), OP1_Q10(113), OP1_Q10(1.5), t, 0x400, pp_c_grey);
    if (b->chain_len && b->solo) sq_text(r, OP1_Q10(258), OP1_Q10(128), OP1_Q10(1.3), "PAGE", 0x400, pp_c_white);
    else if (b->chain_len && !b->follow) sq_text(r, OP1_Q10(258), OP1_Q10(128), OP1_Q10(1.3), "FREE", 0x400, pp_c_grey);
    if (b->trig)                                          /* a rhythm is on: some steps won't play as written */
        sq_text(r, OP1_Q10(258), OP1_Q10(140), OP1_Q10(1.3), b->trig_mode == PP_TRIG_DELAY ? "DELAY" : "MUTE", 0x400, pp_c_swing);
}
/* The chain as A > B > B > C: eight to a row. The occurrence playing is boxed, so repeats of a page stay apart. */
#define PP_CELL_X(i) OP1_Q10(24 + ((i) % 8) * 36)
/* the bottom line of the chain and saved views, clear of the bezel on the device */
#define PP_LOW_Y 132
#define PP_CELL_Y(i) OP1_Q10(30 + ((i) / 8) * 24)
static int pp_draw_msg(void *r, int y);
static void pp_draw_chain(void *r, const pp_bank_t *b, int running)
{
    char t[2] = { 0, 0 };
    int len = b->chain_len, cur = b->chain_cursor;
    sq_text(r, OP1_Q10(24), OP1_Q10(10), OP1_Q10(1.5), "CHAIN", 0x400, pp_c_grey);
    sq_text(r, OP1_Q10(263), OP1_Q10(10), OP1_Q10(1.3), "HOLD", 0x400, b->hold ? pp_c_red : pp_c_red_dim);
    if (b->solo && len) sq_text(r, OP1_Q10(215), OP1_Q10(10), OP1_Q10(1.3), "PAGE", 0x400, pp_c_white);
    int playing = running && len ? b->chain_pos : -1;
    for (int i = 0; i < len; i++) {
        int32_t x = PP_CELL_X(i), y = PP_CELL_Y(i);
        t[0] = (char)('A' + b->chain[i]);
        const uint8_t *col = i == playing ? pp_c_dot : pp_page_blank((int)(b - pp_bank), b->chain[i]) ? pp_c_red
                           : i == cur ? pp_c_white : pp_c_grey;    /* red: the page has no pattern on it */
        sq_text(r, x, y, OP1_Q10(2.2), t, 0x500, col);
        if (i == playing) pp_draw_box(r, x - OP1_Q10(4), y - OP1_Q10(4), x + OP1_Q10(16), y + OP1_Q10(19), pp_c_dot);
        if (i + 1 < len && (i + 1) % 8) {                 /* the > between entries */
            int32_t cx = x + OP1_Q10(21), cy = y + OP1_Q10(8);
            sq_line(r, cx, cy - OP1_Q10(4), cx + OP1_Q10(5), cy, PP_LINE, pp_c_grey);
            sq_line(r, cx + OP1_Q10(5), cy, cx, cy + OP1_Q10(4), PP_LINE, pp_c_grey);
        }
    }
    if (cur >= len) {                                     /* the free slot, showing the page Green will add */
        t[0] = (char)('A' + b->chain_pick);
        sq_text(r, PP_CELL_X(cur), PP_CELL_Y(cur), OP1_Q10(2.2), t, 0x500, pp_c_quarter);
    }
    sq_line(r, PP_CELL_X(cur) - OP1_Q10(2), PP_CELL_Y(cur) + OP1_Q10(22), PP_CELL_X(cur) + OP1_Q10(14), PP_CELL_Y(cur) + OP1_Q10(22), 0x600, pp_c_cursor);
    if (pp_full_flash) sq_text(r, OP1_Q10(24), OP1_Q10(PP_LOW_Y), OP1_Q10(1.3), "FULL", 0x400, pp_c_red);
    else if (pp_draw_msg(r, PP_LOW_Y)) return;
    else if (!len) sq_text(r, OP1_Q10(24), OP1_Q10(PP_LOW_Y), OP1_Q10(1.3), "NO CHAIN  PAGE LOOPS", 0x400, pp_c_grey);
}
/* The message line under the grid or the slots, fading. 1 if drawn */
static int pp_draw_msg(void *r, int y)
{
    const char *m = pp_msg;
    if (!m || pp_msg_ms <= 0) return 0;
    sq_text(r, OP1_Q10(24), OP1_Q10(y), OP1_Q10(1.3), m, 0x400, pp_c_white);
    return 1;
}
/* A question has the whole screen: what is asked, what it does, and the two answers in their encoders' colours. */
static const uint8_t pp_c_orange[4] = { 255, 120, 30, 255 };
static void pp_draw_ask(void *r, int m)
{
    char title[24], *e;
    const char *what = "", *lost = "UNSAVED WORK IS LOST";
    int slot = pp_slot_at[m] - 1;
    switch (pp_ask) {
    case PP_ASK_OVERWRITE:
    case PP_ASK_LOAD:
        e = sq_cat(title, pp_ask == PP_ASK_LOAD ? "LOAD SLOT " : "OVERWRITE SLOT ");
        *e++ = (char)('1' + slot);
        sq_cat(e, "?");
        what = pp_slot_name[m][slot];                     /* the name only labels it: two slots can share one */
        if (pp_ask == PP_ASK_OVERWRITE) lost = "WHAT IS SAVED THERE IS LOST";
        break;
    case PP_ASK_RESTORE:
        e = sq_cat(title, "RESTORE SLOT ");
        *e++ = (char)('1' + slot);
        sq_cat(e, "?");
        what = pp_bak_name[m][slot];
        lost = "SWAPS WITH THE SAVE THERE";
        break;
    case PP_ASK_BAKE:
        sq_cat(title, pp_page_msg("WRITE INTO ", pp_ask_page, "?"));
        what = "MUTED STEPS ARE CLEARED";
        lost = "THEN RHYTHM OFF  UNDO UNDOES IT";
        break;
    case PP_ASK_PASTE:
        sq_cat(title, pp_page_msg("PASTE OVER ", pp_ask_page, "?"));
        what = "ITS NOTES ARE REPLACED";
        lost = "UNDO BRINGS THEM BACK";
        break;
    default:                                              /* PP_ASK_NEW */
        sq_cat(title, "START NEW?");
        what = "AN EMPTY PATTERN";
        break;
    }
    sq_text(r, OP1_Q10(24), OP1_Q10(22), OP1_Q10(2), title, 0x500, pp_c_white);
    sq_text(r, OP1_Q10(24), OP1_Q10(60), OP1_Q10(1.3), what, 0x400, pp_c_white);
    sq_text(r, OP1_Q10(24), OP1_Q10(78), OP1_Q10(1.3), lost, 0x400, pp_c_grey);
    sq_dot(r, OP1_Q10(32), OP1_Q10(PP_LOW_Y - 8), OP1_Q10(6), pp_c_dot);
    sq_text(r, OP1_Q10(44), OP1_Q10(PP_LOW_Y - 14), OP1_Q10(1.5), "YES", 0x400, pp_c_white);
    sq_dot(r, OP1_Q10(152), OP1_Q10(PP_LOW_Y - 8), OP1_Q10(6), pp_c_orange);
    sq_text(r, OP1_Q10(164), OP1_Q10(PP_LOW_Y - 14), OP1_Q10(1.5), "NO", 0x400, pp_c_white);
}
static void pp_draw_saved(void *r, int m)
{
    char t[PP_NAME_MAX + 3];
    sq_text(r, OP1_Q10(24), OP1_Q10(10), OP1_Q10(1.5), "SAVED", 0x400, pp_c_grey);
    for (int row = 0; row <= PP_SLOTS; row++) {           /* NEW, then the slots */
        int32_t y = OP1_Q10(24 + row * 11);
        int s = row - 1, at = row == pp_slot_at[m];
        const char *name = s < 0 ? "NEW" : pp_slot_name[m][s];
        char *e = t;
        if (s >= 0) { *e++ = (char)('1' + s); *e++ = ' '; }
        sq_cat(e, name[0] ? name : "-");
        sq_text(r, OP1_Q10(24), y, OP1_Q10(1.3), t, 0x400,
                s >= 0 && s == pp_loaded[m] ? pp_c_dot : at ? pp_c_white : name[0] ? pp_c_grey : pp_c_minor);
        if (at) pp_draw_arrow(r, OP1_Q10(8), OP1_Q10(19), y + OP1_Q10(5), OP1_Q10(4), pp_c_cursor);
    }
    if (!pp_draw_msg(r, PP_LOW_Y)) sq_text(r, OP1_Q10(24), OP1_Q10(PP_LOW_Y), OP1_Q10(1.1), "PUSH GREEN LOAD   PUSH WHITE SAVE", 0x300, pp_c_grey);
}
/* The rhythm view: the pattern's dots in rows of eight, the step playing lit, and its settings at the side. */
static void pp_draw_rhythm(void *r, const pp_bank_t *b, int running)
{
    char t[16], *e;
    int n = pp_trig_len(b->trig), m = (int)(b - pp_bank), lit = running && b->trig ? b->trig_at : -1;
    sq_text(r, OP1_Q10(24), OP1_Q10(10), OP1_Q10(1.5), "RHYTHM", 0x400, pp_c_grey);
    sq_text(r, OP1_Q10(263), OP1_Q10(10), OP1_Q10(1.3), "HOLD", 0x400, b->hold ? pp_c_red : pp_c_red_dim);
    for (int i = 0; i < n; i++) {
        int32_t x = OP1_Q10(32 + (i % 8) * 24), y = OP1_Q10(40 + (i / 8) * 20);
        int dot = pp_trig_dot(m, i);
        sq_dot(r, x, y, OP1_Q10(dot ? 6 : 3), i == lit ? pp_c_dot : dot ? pp_c_white : pp_c_minor);
    }
    if (b->trig) {
        e = sq_cat(t, "NO ");
        sq_num(e, b->trig, 1);
        sq_text(r, OP1_Q10(232), OP1_Q10(40), OP1_Q10(1.5), t, 0x400, pp_c_white);
        e = sq_num(t, (uint32_t)n, 1);
        sq_cat(e, " STEPS");
        sq_text(r, OP1_Q10(232), OP1_Q10(60), OP1_Q10(1.3), t, 0x400, pp_c_grey);
        e = sq_cat(t, "TURN ");
        sq_num(e, b->trig_rot, 1);
        sq_text(r, OP1_Q10(232), OP1_Q10(78), OP1_Q10(1.3), t, 0x400, pp_c_grey);
        sq_text(r, OP1_Q10(232), OP1_Q10(100), OP1_Q10(1.5), b->trig_mode == PP_TRIG_DELAY ? "DELAY" : "MUTE", 0x400, pp_c_swing);
    } else sq_text(r, OP1_Q10(232), OP1_Q10(40), OP1_Q10(1.5), "OFF", 0x400, pp_c_grey);
    if (!pp_draw_msg(r, PP_LOW_Y))
        sq_text(r, OP1_Q10(24), OP1_Q10(PP_LOW_Y), OP1_Q10(1.1), b->trig ? "SHIFT + GREEN PUSH WRITES IT IN" : "TURN WHITE FOR A RHYTHM", 0x300, pp_c_grey);
}
static void pp_scr_init(void *scr) { (void)scr; }
static void pp_scr_update(void *scr, int dt)
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    int m = PP_MODE();
    pp_init(m);
    const pp_bank_t *b = &pp_bank[m];
    const pp_page_t *p = &b->pages[b->sel];
    int running = pp_running(m);
    int32_t top = PP_GRID_Y, bottom = PP_GRID_Y + (PP_ROWS - 1) * 2 * PP_GRID_HDY;

    pp_flash_down(&pp_swing_flash, dt);
    pp_flash_down(&pp_section_flash, dt);
    pp_flash_down(&pp_dir_flash, dt);
    pp_flash_down(&pp_full_flash, dt);
    pp_flash_down(&pp_refused_flash, dt);
    pp_ask_check();
    if (pp_msg_ms > 0) pp_msg_ms = (int16_t)(pp_msg_ms > dt ? pp_msg_ms - dt : 0);
    if (pp_asking(m)) { pp_draw_ask(r, m); return; }
    if (b->view == PP_VIEW_SAVED) { pp_draw_saved(r, m); return; }
    if (b->view == PP_VIEW_RHYTHM) { pp_draw_rhythm(r, b, running); return; }
    if (b->view) { pp_draw_chain(r, b, running); return; }

    int sa, sn;                                           /* the highlight, behind the grid */
    if (!running && pp_selection(m, &sa, &sn))
        sq_vbar(r, pp_col_x(sa) - PP_GRID_DX / 2, top, pp_col_x(sa + sn - 1) + PP_GRID_DX / 2, bottom, pp_c_sel);
    pp_draw_grid(r, p);
    if (running || pp_section_flash) {                    /* the section's ends */
        sq_line(r, pp_col_x(p->start), top, pp_col_x(p->start), bottom, PP_LINE, pp_c_grey);
        sq_line(r, pp_col_x(p->start + p->len), top, pp_col_x(p->start + p->len), bottom, PP_LINE, pp_c_white);
    }
    int playhead = running && b->play_page == b->sel;
    if (!playhead || b->live) sq_line(r, pp_col_x(b->cursor), top, pp_col_x(b->cursor), bottom, PP_LINE, pp_c_cursor);
    if (playhead) sq_line(r, pp_col_x(b->pos), top, pp_col_x(b->pos), bottom, PP_LINE, pp_c_white);   /* live edit: both */
    pp_draw_notes(r, b, p);
    if (pp_refused_flash && pp_refused_mode == m && pp_refused_page == b->sel)
        sq_dot(r, pp_col_x(pp_refused_col), pp_key_y(pp_refused_key), OP1_Q10(5), pp_c_red);
    pp_draw_arrow(r, OP1_Q10(30), OP1_Q10(45), pp_key_y(b->pitch_key), OP1_Q10(5), pp_c_white);
    pp_draw_side(r, b, p, running);
    if (!pp_draw_msg(r, 144) && pp_dial[m]) {
        char t[8];
        sq_num(sq_cat(t, "VEL "), pp_dial_vel[m], 1);
        sq_text(r, OP1_Q10(24), OP1_Q10(144), OP1_Q10(1.3), t, 0x400, pp_c_dot);
    }
}
const op1_screen_t SCREEN_patternplus = { pp_scr_init, pp_scr_update };

static const op1_seq_type_t pp_type = {
    .name = PP_NAME, .player = pp_player_get, .svg = "patternplus.svg", .screen = &SCREEN_patternplus,
    .key = pp_key_ev, .press = pp_press_ev, .turn = pp_turn_ev, .shift_wants = pp_shift_wants,
    .midi_start = pp_midi_start };
const op1_feature_t FEATURE_patternplus = {
    .api = OP1_FEATURE_API, .priority = 1000, .name = PP_NAME, .seq = &pp_type, .input = pp_input, .event = pp_event,
    .note_in = &pp_note_input };
