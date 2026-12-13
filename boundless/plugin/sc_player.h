/* Boundless: one endless grid per mode, editing and playback, free of firmware addresses so a host test can run it.
 * Started from Pattern+ (patternplus/plugin): the same keys, notes, swing and playing, but no pages, chains or
 * sections. The grid is SC_STEPS steps long; playback runs from the first step to the end of the last bar with notes.
 * Notes are a bit per key per step. A velocity is kept only for a note played softer than full: no velocity is full.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SC_PLAYER_H
#define SC_PLAYER_H
#include <stdint.h>

#define SC_STEPS      1024                  /* 64 bars of 16 */
#define SC_BAR        16
#define SC_KEYS       24
#define SC_NOTES_MAX  2048                  /* notes per mode, which bounds the velocities kept and the save text */
#define SC_VELOCITY   127                   /* stock R246 Pattern plays every note at 0x7F: a note with no velocity */
#define SC_PAIR_TICKS 48                    /* two 1/16 steps at 96 ticks per beat: swing divides this (as Pattern+) */
#define SC_SWING_MIN  20
#define SC_SWING_MAX  80
#define SC_SWING_NONE 50
#define SC_ROOT_KEY   7                     /* the lower C: holding it plays at the written pitch */
#define SC_VOICES_SYNTH 6                   /* stock VoiceCtl's voices: a step never holds more notes than can sound */
#define SC_VOICES_DRUM  12
#define SC_HISTORY    8192                  /* bytes of undo history per mode: a note is 9 */
/* the longest save text: header, every step used, two digits for every note's velocity, check */
#define SC_STORE_MAX  (10 + SC_STEPS * 9 + SC_NOTES_MAX * 2 + 4)

typedef struct {
    volatile uint32_t steps[SC_STEPS];      /* bit per key */
    volatile uint16_t vcode[SC_NOTES_MAX];  /* velocities below full, sorted by step << 5 | key */
    volatile uint8_t vval[SC_NOTES_MAX];    /* 1..126 */
    volatile uint16_t vcount, total;        /* velocities kept; notes on the grid */
    volatile uint16_t end;                  /* where playback loops: the end of the last bar with notes, at least a bar */
    volatile uint16_t cursor, pos, from;    /* the cursor; the step playing; where playback started */
    volatile uint8_t init, pitch_key, hold, swing;
    volatile uint8_t sel_on;                /* a selection: from anchor to the cursor, both included */
    volatile uint16_t anchor;
    volatile uint8_t pick, vel_join;        /* the note picked at the cursor, key + 1 (0: none); the next velocity turn
                                               is the same edit as the last */
    volatile uint32_t down;                 /* transposing keys held, bit per key */
    volatile int8_t transpose;
    volatile uint8_t started, elapsed, step_len, sounding, odd, pair_rest;
    int16_t ids[SC_KEYS];                   /* note id + 1, per key */
    uint16_t hist_top, hist_end;            /* undo takes the record before top; redo the one at top, up to end */
    uint8_t hist[SC_HISTORY];               /* edits, oldest first: [size (2), kind, ..., size (2)] */
} sc_bank_t;

extern sc_bank_t sc_bank[2];                /* 0 synth, 1 drum; .bss is zero until sc_init */

/* provided by the glue (or the host test) */
int sc_out_on(int mode, int key, int transpose, int vel);   /* -> note id, or < 0 */
void sc_out_off(int id);

void sc_init(int mode);
int sc_running(int mode);
int sc_has_notes(int mode);
int sc_edit_step(int mode);                 /* where a note goes: the playhead while playing, else the cursor */
int sc_vel(int mode, int step, int key);    /* the velocity a note plays at */

/* editing (KeyHandler thread) */
enum { SC_OK = 0, SC_NOUNDO = 1, SC_VOICES = -1, SC_FULL = -2, SC_RUNNING = -3, SC_EMPTY = -4 };
int sc_note_entry(int mode, int key);       /* at the edit step; stopped, the cursor then moves on. A note already there
                                               is erased instead. VOICES: the step holds as many notes as can sound;
                                               FULL: SC_NOTES_MAX notes already. A new note is full velocity until
                                               sc_note_velocity gives it one */
void sc_note_velocity(int mode, int step, int key, int vel);   /* the note just entered there was played at vel */
void sc_set_pitch(int mode, int key);       /* the keyboard-position arrow */

/* Setting velocities (1..127) outright. Each is one undoable edit; turns on the same notes in a row are one. */
int sc_vel_enter(int mode, int key, int vel);   /* as sc_note_entry, at vel; a note already there gets vel instead of
                                               being erased, and the cursor moves on all the same */
int sc_vel_pick(int mode, int key);         /* moves the arrow; stopped, with that note on the cursor's step, picks it until
                                               the cursor moves or something else is edited. -> its velocity, or 0 */
void sc_vel_unpick(int mode);
int sc_vel_apply(int mode, int vel);        /* stopped: to every highlighted note, or the picked one. -> how many notes */

void sc_move_cursor(int mode, int delta);   /* stopped only; stays on the grid */
void sc_cursor_to(int mode, int step);
void sc_erase_move(int mode, int delta);    /* stopped only: clears each step the cursor leaves */
void sc_add_swing(int mode, int delta);
int sc_last_step(int mode);                 /* the last step with notes; -1: none */

/* Selecting, copying, cutting and pasting, stopped only. Shift + arrow selects from the cursor; any other cursor move or
 * edit drops the selection. Copy and cut take the selection, or with none, every bar up to the loop's end. There is one
 * clipboard for both modes; it is not saved. NOUNDO: done, but too big for the history, which is forgotten. */
void sc_select_move(int mode, int delta);   /* starts a selection at the cursor if there is none, then moves the cursor */
void sc_select_clear(int mode);
int sc_selection(int mode, int *at, int *n);   /* 1 and the steps selected, or 0 */
int sc_clip_len(void);                      /* steps on the clipboard; 0: nothing copied */
int sc_copy(int mode);                      /* EMPTY: nothing selected and no notes */
int sc_cut(int mode);                       /* copy, then the steps are left blank */
int sc_paste(int mode, int insert);         /* at the cursor: over what is there, or inserted, pushing the rest right;
                                               the cursor then goes just past it.
                                               EMPTY: nothing copied; FULL: notes would go past the last step or past
                                               SC_NOTES_MAX; VOICES: a step holds more notes than this mode can sound */

/* Undo and redo: every note and erase is recorded, playing or not; turns of erase in a row are one edit. Undo and
 * redo work stopped only and move the cursor to the edit. A new edit forgets what was undone; when the history is full,
 * the oldest edits go. Loading or clearing forgets it all. */
int sc_undo(int mode);                      /* EMPTY: nothing to undo; RUNNING */
int sc_redo(int mode);

/* saving (sc_store.c) */
void sc_clear(int mode);                    /* stop and start over with an empty grid; forgets undo too */
int sc_serialize(int mode, char *out, int cap);     /* -> length, 0 if it doesn't fit; no terminator */
int sc_parse(int mode, const char *s, int len);     /* 0 replaced this mode's work (stopped); -1 refused, nothing changed */

/* playback: HOLD starts from the cursor, looping back to the first step at the end of the last bar with notes (from
 * the first step when the cursor is past that), and stopping leaves the cursor where it played. A key held off the
 * Boundless screen plays from the first step, and letting go leaves the cursor alone: the cursor belongs to the
 * Boundless screen only, and key playback is the playhead's alone (README: Cursor and playhead). */
void sc_key_down(int mode, int key);        /* start, or change the transposition */
void sc_key_up(int mode, int key);
void sc_set_hold(int mode, int on);
void sc_tick(int mode);                     /* mode: the one receiving ticks */
void sc_rewind(int mode);
void sc_silence_all(int mode);
#endif
