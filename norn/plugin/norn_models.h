/* Norn's models: permanent ids on blue, and the order blue walks them in.
 * Blue is a selector of NR_IDS steps (one a detent, local core 3.3.2-vp13 op1_engine_knob_order): step i is id i, and
 * the id is what a saved sound keeps, forever. A turn walks the built models in NR_ORDER, Plaits' own order (the
 * grid below), so adding a model lights its cell without moving anyone's saved sound. Ids not built yet read as the
 * nearest built id below (the table), which keeps every older sound and an LFO on blue where they were: ids 0, 8, 16
 * and 24 are the four zones blue had before (0.5.x and earlier read (blue * 4) >> 15, the same model). Models added
 * since take ids 1 .. 5 (filtered noise 1, the rest in order as they land: 5 is modal); 6 and 7 stay the waveshaper's.
 * A new model: give it a free id (never reuse one), point its table entries at it, put the id in its cell of
 * nr_slot_id and in NR_ORDER at the same place.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NORN_MODELS_H
#define NORN_MODELS_H
#include <stdint.h>

enum { PL_WS, PL_FM, PL_GR, PL_WT, PL_NZ, PL_VA, PL_PD, PL_BD, PL_MD, PL_CT, PL_VF, PL_HH, PL_WV, PL_HM, PL_SD, PL_PT, NR_MODELS };   /* the engine's model index (norn.c) */
#define NR_IDS 32                                        /* blue's steps: room for every Plaits model */

/* id -> model; unbuilt ids take the built id below them */
static const uint8_t nr_id_model[NR_IDS] = {
    PL_WS, PL_NZ, PL_VA, PL_PD, PL_BD, PL_MD, PL_CT, PL_VF,
    PL_FM, PL_HM, PL_WV, PL_PT, PL_SD, PL_HH, PL_HH, PL_HH,
    PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR,
    PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT,
};
static const uint8_t nr_model_id[NR_MODELS] = { 0, 8, 16, 24, 1, 2, 3, 4, 5, 6, 7, 13, 10, 9, 12, 11 };

/* the screen's names (lowercase: the stock font draws them as capitals) */
static const char *const nr_model_name[NR_MODELS] = { "shaper", "2-op fm", "formant", "terrain", "noise", "analog", "phase", "kick", "modal", "chip", "filter", "hi-hat", "wavetable", "harmonic", "snare", "particle" };

/* the screen's grid and blue's walk: Plaits' 24 models in its own order, three rows of eight (the module's three
 * banks: the pitched eight, the noise and percussion eight, and the eight added in its firmware 1.2), each cell the
 * model's id or NR_NONE while it is not built. Blue walks the built cells left to right, row by row (NR_ORDER: the
 * same list, for the core), stepping over the rest.
 *   row 0: analog, shaper, 2-op fm, formant, harmonic, wavetable, chords, speech
 *   row 1: swarm, noise, particle, string, modal, kick, snare, hi-hat
 *   row 2: filter, phase, six-op fm (three cells), terrain, string machine, chip */
#define NR_NONE 0xFF
#define NR_COLS 8
#define NR_SLOTS 24
static const uint8_t nr_slot_id[NR_SLOTS] = {
    2, 0, 8, 16, 9, 10, NR_NONE, NR_NONE,
    NR_NONE, 1, 11, NR_NONE, 5, 4, 12, 13,
    7, 3, NR_NONE, NR_NONE, NR_NONE, 24, NR_NONE, 6,
};
#define NR_ORDER_N 16
static const uint8_t nr_order[NR_ORDER_N] = { 2, 0, 8, 16, 9, 10, 1, 11, 5, 4, 12, 13, 7, 3, 24, 6 };

/* blue's word -> model (the core reads the same step: (word * n) >> 15 at a step's centre) */
static inline int nr_model_of(int32_t blue)
{
    int32_t id = (blue <= 0 ? 0 : blue) * NR_IDS >> 15;
    return nr_id_model[id > NR_IDS - 1 ? NR_IDS - 1 : id];
}
/* blue's page 2 (preset word 5, two steps a detent apart): the output, 0 OUT (an unset word too), 1 AUX */
#define NR_OUTPUTS 4                                     /* a listening test: OUT, OUT with the lift, AUX, AUX with the lift */
static inline int nr_output_of(int32_t word) { const int k = (word <= 0 ? 0 : word) * NR_OUTPUTS >> 15; return k > 3 ? 3 : k; }
static inline int nr_lift_of(int32_t word) { return nr_output_of(word) & 1; }   /* nr_lift.h, where a model has it */
static inline int nr_aux_of(int32_t word) { return word >= 16384; }
/* a model's cell in the grid, 0..NR_SLOTS-1 (row = cell / NR_COLS) */
static inline int nr_slot_of(int model)
{
    for (int k = 0; k < NR_SLOTS; k++) if (nr_slot_id[k] == nr_model_id[model]) return k;
    return 0;
}
#endif
