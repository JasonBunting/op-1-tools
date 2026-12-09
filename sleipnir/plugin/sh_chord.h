/* Sleipnir: chords of three keys, free of firmware calls so a host test can run it. Hold Shift, hold a hold key,
 * then tap an action key: the action runs. The hold key's and the action key's presses and releases are taken, so the
 * OP-1 never sees them; everything else passes.
 * A hold key let go with nothing pressed in between was a plain Shift + key (Shift + Help, say): its release sets
 * replay, and the plugin sends Shift + that key on to the OP-1 (op1_key_push, from the main loop). That one press
 * passes Sleipnir by (pass), so Shift + a hold key keeps its own job, only acting on release instead of press.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SH_CHORD_H
#define SH_CHORD_H
#include <stdint.h>

#define SH_CODES 64                         /* key codes 0x00..0x3F */
#define SH_SHIFT 0x26

typedef struct {
    uint8_t holding;                        /* the hold key down + 1, taken while Shift was held; 0 none */
    uint8_t used;                           /* another key was pressed while it was held */
    uint8_t replay;                         /* a hold key let go unused + 1: send Shift + it on; the plugin clears it */
    uint8_t replay_shift;                   /* Shift was still down at that release */
    uint8_t pass;                           /* the replayed key + 1: its next press passes; 0 none */
    uint8_t taken[SH_CODES];                /* its press was taken, so its release is too */
} sh_chord_t;

/* A key event. holds: a bit per hold key's code (two words); act(hold, code) runs the action for that chord, 1 if it has one.
 * -> 1 taken */
int sh_key(sh_chord_t *c, int code, int pressed, int shift, const uint32_t *holds, int (*act)(int hold, int code));
#endif
