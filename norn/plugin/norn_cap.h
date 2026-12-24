/* Norn: how many voices of a model may sound at once. Plaits is one voice; Norn plays one per key, six at most, and a
 * model fits six when a voice's block costs under a sixth of the synth's share (about 31,000 packets on the Blackfin
 * simulator; the README has each model's cost). A model that costs more gets a cap here: a new note of it cuts the
 * oldest of its sounding voices, which fades out over its next block (1.45 ms) and is silent until its next note. The
 * kick costs about three shares on OUT (1.4 on AUX), so it plays one voice, as a drum does; the snare plays four,
 * chords five (over a share while orange moves) and the string machine four (a chord, a filter and a chorus: over
 * above middle C or with knobs moving); the others play six.
 * The engine (norn.c) calls nr_cap_start for a note and for a voice that moves to another model during one, and
 * nr_cap_block for each block it renders.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NORN_CAP_H
#define NORN_CAP_H
#include <stdint.h>
#include "norn_models.h"

#define NR_CAP_VOICES 6                               /* OP1_VOICES */
enum { NR_CUT_NO, NR_CUT_FADE, NR_CUT_SILENT };

/* by model (PL_*): shaper, FM, formant, terrain, noise, analog, phase, kick, modal, chip, filter, hi-hat, wavetable,
 * harmonic, snare, particle, chords, swarm, string, string machine, speech, six-op FM's three banks */
static const uint8_t nr_cap_of[NR_MODELS] = { 6, 6, 6, 6, 6, 6, 6, 1, 6, 6, 6, 6, 6, 6, 4, 6, 5, 6, 6, 4, 6, 6, 6, 6 };

typedef struct {
    uint8_t model[NR_CAP_VOICES];                     /* PL_*, without the output */
    uint8_t cut[NR_CAP_VOICES];                       /* NR_CUT_* */
    uint16_t born[NR_CAP_VOICES];                     /* when it started, by seq */
    uint16_t seq;
} nr_caps;

/* voice i starts model: it sounds, and the oldest sounding voices of that model past its cap are cut. Voices whose
 * notes ended count until their next note (the engine isn't told when the envelope ends); cutting one does nothing. */
static inline void nr_cap_start(nr_caps *c, int i, int model)
{
    c->model[i] = (uint8_t)model;
    c->cut[i] = NR_CUT_NO;
    c->born[i] = ++c->seq;
    const int cap = nr_cap_of[model];
    if (cap >= NR_CAP_VOICES) return;
    for (;;) {
        int n = 0, old = -1;
        uint16_t age = 0;
        for (int j = 0; j < NR_CAP_VOICES; j++) {
            if (c->model[j] != model || c->cut[j] != NR_CUT_NO) continue;
            n++;
            const uint16_t a = (uint16_t)(c->seq - c->born[j]);
            if (j != i && (old < 0 || a > age)) { old = j; age = a; }
        }
        if (n <= cap || old < 0) return;
        c->cut[old] = NR_CUT_FADE;
    }
}

/* before a block of voice i: 1 if it sounds (render it, then call nr_cap_fade), 0 if it was cut and has faded (out is
 * zeroed here; nothing to render) */
static inline int nr_cap_block(const nr_caps *c, int i, int16_t *out, int n)
{
    if (c->cut[i] != NR_CUT_SILENT) return 1;
    for (int j = 0; j < n; j++) out[j] = 0;
    return 0;
}

/* a cut voice's last block: a straight fade to nothing, in steps of 1 / 128 whatever n is (a 16 x 16 multiply and a
 * shift a sample; no division) */
static inline void nr_cap_fade(nr_caps *c, int i, int16_t *out, int n)
{
    if (c->cut[i] != NR_CUT_FADE) return;
    const int32_t step = (128 << 8) / n;                 /* once a block; n = 128 gives 256 */
    int32_t g = 128 << 8;
    for (int j = 0; j < n; j++) { g -= step; out[j] = (int16_t)((out[j] * (g >> 8)) >> 7); }
    c->cut[i] = NR_CUT_SILENT;
}
#endif
