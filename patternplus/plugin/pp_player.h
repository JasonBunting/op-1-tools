/* Pattern+: pages, grid editing and playback, free of firmware addresses so a host test can run it.
 * Modelled on stock Pattern as observed on the device: 16 columns; notes go on lines 0..15 and line 16 only closes the
 * bar. Each column holds any set of the 24 keyboard keys.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PP_PLAYER_H
#define PP_PLAYER_H
#include <stdint.h>

#define PP_COLS       16
#define PP_KEYS       24
#define PP_PAGES      16
#define PP_CHAIN_MAX  32
#define PP_STORE_MAX  7893                  /* the longest save text: 16 pages, a full chain, a velocity for every
                                               note when each column holds PP_VOICES_DRUM, and the rhythm */
enum { PP_VIEW_GRID, PP_VIEW_CHAIN, PP_VIEW_SAVED, PP_VIEWS,
       PP_VIEW_RHYTHM = PP_VIEWS };         /* opened from the grid only: not in Shift + white's round */
/* The rhythm: stock Endless's trigger patterns over whatever plays (the page, or the chain), looping on its own and
 * starting over only when playback starts. A dot plays its step; a rest either mutes the step (the grid moves on) or
 * delays it (the grid waits, as stock Endless does). Pattern 0 is the single dot: no rhythm. */
#define PP_TRIGS      48
#define PP_TRIG_MAX   34                    /* the longest pattern's steps */
enum { PP_TRIG_MUTE, PP_TRIG_DELAY, PP_TRIG_MODES };
#define PP_PAIR_TICKS 48                    /* two 1/16 steps at 96 ticks per beat: swing divides this. As stock, steps
                                               alternate long and short in the order played, whatever their columns */
#define PP_VELOCITY   127                   /* stock R246 Pattern plays every note at 0x7F: a note with no velocity */
#define PP_SWING_MIN  20                    /* stock's range, read from the device */
#define PP_SWING_MAX  80
#define PP_SWING_NONE 50
#define PP_ROOT_KEY   7                     /* the lower C: holding it plays the page at its written pitch */
enum { PP_DIR_FORWARD, PP_DIR_CYCLE, PP_DIR_REVERSE, PP_DIRS };

typedef struct {
    volatile uint32_t notes[PP_COLS];       /* bit per key */
    volatile uint8_t start, len, swing, dir;
} pp_page_t;
/* Velocities live apart from the pages, and only for notes played softer than full: a note with none plays
 * PP_VELOCITY, as every note on stock does. So pages played at full velocity (keyvel off) cost nothing for it. */
#define PP_VELS       2048                  /* soft notes kept per mode; past that a new note keeps full velocity */

#define PP_HISTORY 8192                     /* bytes of undo history per mode: a note is 9, a page change about
                                               110 plus 2 per note on the page */

typedef struct {
    pp_page_t pages[PP_PAGES];
    volatile uint8_t init, count, sel, cursor, pitch_key, hold;
    volatile uint32_t down;                 /* transposing keys held, bit per key */
    volatile int8_t transpose;
    volatile uint8_t play_page, pos, back, started, elapsed, step_len, sounding;
    volatile uint8_t odd, pair_rest;        /* swing: the second step of a pair is next, and the ticks left for it */
    int16_t ids[PP_KEYS];                   /* note id + 1, per key */
    volatile uint8_t chain[PP_CHAIN_MAX];   /* page indexes; repeats share one page. Empty: the selected page loops */
    volatile uint8_t chain_len, chain_cursor, chain_pick, view, follow;
    volatile int8_t chain_pos;              /* the occurrence playing; -1 just after removing the first while it played */
    volatile int8_t edit_occ;               /* the occurrence the cursor is on, when the selected page is in the chain */
    volatile uint8_t solo;                  /* one page is on: the cursor and HOLD stay on one page */
    volatile uint8_t start_from;            /* entry + 1 to start playing from, while starting; 0: the usual */
    volatile uint8_t keyed;                 /* playing for a key held off the Pattern+ screen (pp_key_down) */
    volatile uint8_t key_page;              /* while keyed: play_page and chain_pos as they were, put back after */
    volatile int8_t key_pos;
    volatile uint8_t live;                  /* live edit: the cursor is free of the playhead until playback restarts */
    volatile uint8_t trig, trig_rot, trig_mode;   /* the rhythm: pattern (0: none), rotation, PP_TRIG_MUTE / DELAY */
    volatile uint8_t trig_pos, trig_at, held;     /* the rhythm's next step, the step playing, and whether that step
                                                     is a delaying rest (the grid stays where it is) */
    volatile uint16_t vcode[PP_VELS];       /* the soft notes, sorted: page << 9 | column << 5 | key */
    volatile uint8_t vval[PP_VELS];         /* 1..126 */
    volatile uint16_t vcount;
    pp_page_t clip;                         /* the copied page; not saved, so it lasts until a load, a clear or power off */
    uint8_t clip_vel[PP_COLS][PP_KEYS];     /* its velocities, 0 where full */
    uint8_t has_clip, clip_cols;            /* clip_cols: steps copied from a highlight, from column 0; 0: a whole page */
    volatile uint8_t sel_on, anchor;        /* a highlight on the page shown: from anchor to the cursor, both included */
    volatile uint8_t pick, vel_join;        /* the note picked at the cursor, key + 1 (0: none); the next velocity turn
                                               is the same edit as the last */
    uint16_t hist_top, hist_end;            /* undo takes the record before top; redo the one at top, up to end */
    uint8_t hist[PP_HISTORY];               /* edits, oldest first: [size (2), kind, ..., size (2)] */
} pp_bank_t;

extern pp_bank_t pp_bank[2];                /* 0 synth, 1 drum; .bss is zero until pp_init */

/* provided by the glue (or the host test) */
int pp_out_on(int mode, int key, int transpose, int vel);   /* -> note id, or < 0 */
void pp_out_off(int id);

void pp_init(int mode);
int pp_running(int mode);
int pp_has_notes(int mode);                 /* would a held key's playback produce any note */
int pp_edit_col(int mode);                  /* where a note goes: the playhead while it runs on this page (unless in
                                               live edit), else the cursor */

/* editing (KeyHandler thread) */
#define PP_VOICES_SYNTH 6                   /* stock VoiceCtl's voices: a column never holds more notes than can sound */
#define PP_VOICES_DRUM  12
int pp_note_entry(int mode, int key);       /* at the playhead, or at the cursor, which then moves on. A note already
                                               there is erased instead. -> 0, or -1 refused: the column already holds
                                               as many notes as the mode has voices (nothing changes). A new note has no
                                               velocity until pp_note_velocity gives it one */
int pp_vel(int mode, int page, int col, int key);   /* the velocity kept for a note: 1..126, or 0 for full */
void pp_set_vel(int mode, int page, int col, int key, int vel);   /* loading: no history; 0 or 127 keeps none */
void pp_note_velocity(int mode, int page, int col, int key, int vel);   /* the note just entered there was played at
                                               vel (1..127), which comes after the entry: the core plays the key once
                                               the sequencer has seen it. Undo keeps it */
void pp_set_pitch(int mode, int key);       /* the keyboard-position arrow */
/* Setting velocities (1..127) outright, on the page shown. Each is one undoable edit; turns on the same notes in a row
 * are one. PP_OP_FULL: the mode already keeps PP_VELS soft notes, and nothing changed. */
int pp_vel_enter(int mode, int key, int vel);   /* as pp_note_entry, at vel; a note already there gets vel instead of
                                               being erased, and the cursor moves on all the same */
int pp_vel_pick(int mode, int key);         /* moves the arrow; stopped, with that note in the cursor's column, picks it
                                               until the cursor moves or something else is edited. -> its velocity, or 0 */
void pp_vel_unpick(int mode);
int pp_vel_apply(int mode, int vel);        /* stopped: to every highlighted note, or the picked one. -> how many notes */
void pp_move_cursor(int mode, int delta);   /* not on the playhead. In the chain, past a section's end goes on to the
                                               next occurrence's page, wrapping; the single-page key keeps it on one page */
void pp_live_move(int mode, int delta);     /* stock's Shift + arrow: on the playhead, frees the cursor from it (and the
                                               grid from the chain) first; then as pp_move_cursor */
void pp_set_solo(int mode, int on);         /* one page (orange push): the cursor and HOLD stay on one page */
void pp_erase_move(int mode, int delta);    /* not on the playhead: clears each column the cursor leaves */
void pp_rotate(int mode, int delta);        /* within the section, wrapping */
/* A page's settings: how it plays, not what is on it. Turning one is not an edit, so undo and redo leave them alone,
 * except that undoing a cut or paste that changed any of them brings back all four. */
void pp_add_swing(int mode, int delta);
void pp_add_length(int mode, int delta);
void pp_move_section(int mode, int delta);
void pp_add_dir(int mode, int delta);
void pp_cursor_home(int mode);              /* stopped: the first step of the page that plays first (the chain's first
                                               entry; with none, or one page, the page shown) */
void pp_page_prev(int mode);
int pp_page_next(int mode);                 /* 0 moved, 1 created a blank page, -1 at the limit (nothing changed) */

/* Page operations. A page is a named grid; its pattern (notes, section, swing, direction) is what is copied, cut and
 * pasted. Stopped only. */
enum { PP_OP_OK = 0, PP_OP_RUNNING = -1, PP_OP_EMPTY = -2, PP_OP_FULL = -3, PP_OP_VOICES = -4 };
int pp_page_copy(int mode);                 /* the selected page's pattern to this mode's clipboard */
int pp_page_cut(int mode);                  /* copy, then the page is left blank */
int pp_page_paste(int mode);                /* the clipboard over the selected page. EMPTY: nothing copied */
int pp_page_paste_new(int mode);            /* the clipboard onto a new last page, which is then selected */
int pp_page_delete(int mode);               /* the selected page goes: later pages move down a letter, the chain loses
                                               its entries and follows the rest. EMPTY: it is the only page */
int pp_page_blank(int mode, int page);      /* no notes anywhere on it */

/* Highlighting steps on the page shown, stopped only: Shift + arrow highlights from the cursor, within the page; any other
 * cursor move or edit drops it. The highlight's steps can be copied or cut (left blank) instead of the whole page, and
 * pasted at the cursor, over what is there or inserted (pushing the rest right; what goes past the page's end is lost,
 * and undo brings it back). */
void pp_select_move(int mode, int delta);
int pp_selection(int mode, int *at, int *n);   /* 1 and the columns highlighted, or 0 */
int pp_range_copy(int mode);                /* EMPTY: nothing highlighted */
int pp_range_cut(int mode);
int pp_range_paste(int mode, int insert);   /* EMPTY: no steps copied; VOICES: a step holds more notes than this mode
                                               can sound */

/* Undo and redo: every edit to the pages, their notes and the chain is recorded (not the settings), playing or not;
 * turns of one knob on one page (or one chain entry) in a row are one edit. Undo and redo work stopped only, and
 * select the page the edit was on. A new edit forgets what was undone; when the history is full, the oldest edits go. Loading or starting
 * a new pattern forgets it all. */
int pp_undo(int mode);                      /* EMPTY: nothing to undo */
int pp_redo(int mode);                      /* EMPTY: nothing to redo */

/* the rhythm (saved with the work, not undone: it changes how pages play, not what is on them) */
int pp_trig_len(int t);                     /* a pattern's steps */
int pp_trig_dot(int mode, int i);           /* step i of this mode's rhythm as shown, rotation applied: 1 plays */
void pp_trig_pick(int mode, int delta);     /* the pattern; the rotation stays within its length */
void pp_trig_rotate(int mode, int delta);
void pp_trig_set_mode(int mode, int delta); /* mute / delay */
int pp_trig_bake(int mode);                 /* Mute only, stopped only: clears the page shown's columns the rhythm mutes
                                               as the page plays once from the rhythm's first step, then turns the
                                               rhythm off. Undo brings the notes back. EMPTY: no rhythm; FULL: in Delay
                                               (nothing to clear); RUNNING */
void pp_rhythm_view(int mode, int on);      /* from the grid to the rhythm view and back */

/* chain */
void pp_view_toggle(int mode);              /* grid, chain, saved, grid: playback is not touched */
void pp_chain_move(int mode, int delta);    /* over the entries and the free slot after them */
void pp_chain_pick(int mode, int delta);    /* the page to add; on an entry, also changes that entry */
int pp_chain_insert(int mode);              /* the picked page, before the cursor. 0, or -1 when full */
void pp_chain_remove(int mode);             /* the entry at the cursor */
void pp_resume_follow(int mode);            /* the grid goes back to showing the playing page; ends live edit */

/* saving (pp_store.c): text that can be stored anywhere; nothing here touches the database or files */
void pp_clear(int mode);                    /* stop this mode and start over with one empty page; forgets the clipboard
                                               and undo too (loading clears first) */
int pp_serialize(int mode, char *out, int cap);     /* -> length, 0 if it doesn't fit; no terminator */
int pp_parse(int mode, const char *s, int len);     /* 0 replaced this mode's work (stopped); -1 refused, nothing changed */

/* playback */
/* A key held off the Pattern+ screen plays for as long as it is held, transposed, and is the playhead's alone: with a
 * chain and one page off, from the first step of its first entry, following the chain; otherwise (no chain, or one
 * page on) the page shown loops from its first step.
 * Nothing the Pattern+ screen shows changes (page, cursor, highlight, live edit, one page), and every new press starts
 * over. HOLD, on the screen, starts as before (begin). */
void pp_key_down(int mode, int key);        /* start, or change the transposition */
void pp_key_up(int mode, int key);          /* safe for a key this mode does not hold. Leaves the cursor alone: it
                                               belongs to the Pattern+ screen, and key playback to the playhead */
void pp_set_hold(int mode, int on);         /* starting: from the chain's first entry */
void pp_set_hold_from(int mode, int on, int entry);  /* starting: from this chain entry (the chain view's underline) */
void pp_tick(int mode);                     /* mode: the one receiving ticks */
void pp_rewind(int mode);                   /* silence; a running part starts again from its first step. Stopped, the
                                               page shown stays as it is */
void pp_silence_all(int mode);              /* as stock's stop: silence, release keys, HOLD off, no transposition */
#endif
