/* Shortcuts: the on-device editor's logic (clock T2 page), free of firmware calls so a host test can run it.
 * A target is a setting and one action on it; its actions, in the order green turns through them:
 *   on / off: TOGGLE, ON, OFF;  choice: NEXT, PREV, then each choice;  number: NEXT, PREV.
 * The recorder takes the next chord: hold Shift, hold a key, tap a key. Edits go into shortcuts.txt's text: the line
 * that held the target (or the chord, when it is replaced) goes, the new line is added at the end; every other line,
 * comments and refused lines too, stays as it was.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SH_EDIT_H
#define SH_EDIT_H
#include "sh_map.h"
#include "sh_chord.h"

/* ---- actions ---- */
int sh_ed_actions(const sh_setting *s);                                  /* how many */
void sh_ed_action(const sh_setting *s, int i, uint8_t *act, int32_t *value);
int sh_ed_action_text(const sh_setting *s, int i, char *out, int cap);  /* upper case, for the screen -> length */
int sh_ed_action_word(const sh_setting *s, int i, char *out, int cap);  /* for shortcuts.txt -> length */
int sh_ed_action_of(const sh_setting *s, const sh_map_t *m);           /* m's action index, -1 none */

/* ---- the table ---- */
int sh_ed_same_setting(const sh_setting *a, const sh_setting *b);
const sh_map_t *sh_ed_find_target(const sh_table *t, const sh_setting *s, int action);   /* its shortcut, 0 none */
int sh_ed_count(const sh_table *t, const sh_setting *s);               /* shortcuts on the setting, any action */
const sh_map_t *sh_ed_first(const sh_table *t, const sh_setting *s);  /* the first of them, 0 none */
int sh_ed_chord_text(int hold, int key, char *out, int cap);           /* "MIC+T1" -> length */

/* ---- the recorder ---- */
enum { SH_REC_NONE, SH_REC_DONE, SH_REC_CANCEL, SH_REC_NONAME };
typedef struct {
    uint8_t on;                             /* waiting for a chord */
    uint8_t hold;                           /* the hold key + 1, 0 not yet */
    uint8_t key;                            /* the tapped key (SH_REC_DONE) */
    uint8_t result;                         /* SH_REC_*: set when on falls (NONAME keeps it on) */
    uint8_t taken[SH_CODES];
} sh_rec_t;
void sh_rec_start(sh_rec_t *r);
/* a key event while recording, or the release of a key it took -> 1 taken. Shift passes; a key pressed without
 * Shift cancels; a key with no name (it can't be written in shortcuts.txt) is refused and recording goes on. */
int sh_rec_key(sh_rec_t *r, int code, int pressed, int shift);
int sh_rec_owns(const sh_rec_t *r, int code, int pressed);             /* 1: send this event to sh_rec_key */

/* ---- shortcuts.txt edits (text of len bytes, room for cap) -> the new length, -1 no room ---- */
int sh_ed_line_text(char *out, int cap, int hold, int key, const sh_setting *s, int action);   /* no newline */
int sh_ed_delete_line(char *text, int len, int line);                   /* line 1.. (as sh_map_t.line) */
/* the target's line and, when the chord is someone else's, that line go; the new line is appended */
int sh_ed_assign(char *text, int len, int cap, const sh_table *t, const sh_setting *s, int action, int hold, int key);
int sh_ed_clear(char *text, int len, const sh_table *t, const sh_setting *s, int action);   /* len unchanged: none */
#endif
