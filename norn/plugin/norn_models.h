/* Norn's models: permanent ids on blue, and the order blue walks them in.
 * Blue is a selector of NR_IDS steps (one a detent, local core 3.3.2-vp13 op1_engine_knob_order): step i is id i, and
 * the id is what a saved sound keeps, forever. A turn walks the built models in NR_ORDER, alphabetical by their screen
 * names, so adding a model slots it in by name without moving anyone's saved sound. Ids not built yet read as the
 * nearest built id below (the table), which keeps every older sound and an LFO on blue where they were: ids 0, 8, 16
 * and 24 are the four zones blue had before (0.5.x and earlier read (blue * 4) >> 15, the same model). Models added
 * since take ids 1 .. 5 (filtered noise 1, the rest in order as they land: 5 is modal); 6 and 7 stay the waveshaper's.
 * A new model: give it a free id (never reuse one), point its table entries at it, add it to NR_ORDER by name.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NORN_MODELS_H
#define NORN_MODELS_H
#include <stdint.h>

enum { PL_WS, PL_FM, PL_GR, PL_WT, PL_NZ, PL_VA, PL_PD, PL_BD, PL_MD, NR_MODELS };   /* the engine's model index (norn.c, norn_weave.h) */
#define NR_IDS 32                                        /* blue's steps: room for every Plaits model */

/* id -> model; unbuilt ids take the built id below them */
static const uint8_t nr_id_model[NR_IDS] = {
    PL_WS, PL_NZ, PL_VA, PL_PD, PL_BD, PL_MD, PL_WS, PL_WS,     /* id 0: waveshaper, 1: filtered noise, 2: virtual analog,
                                                                 * 3: phase distortion, 4: bass drum, 5: modal */
    PL_FM, PL_FM, PL_FM, PL_FM, PL_FM, PL_FM, PL_FM, PL_FM,     /* id 8: 2-op FM */
    PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR, PL_GR,     /* id 16: formant */
    PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT, PL_WT,     /* id 24: wave terrain */
};
static const uint8_t nr_model_id[NR_MODELS] = { 0, 8, 16, 24, 1, 2, 3, 4, 5 };

/* the screen's names (lowercase: the stock font draws them as capitals) */
static const char *const nr_model_name[NR_MODELS] = { "shaper", "2-op fm", "formant", "terrain", "noise", "analog", "phase", "kick",
                                                      "modal" };

/* blue's walk, by name: 2-op fm, analog, formant, kick, modal, noise, phase, shaper, terrain */
#define NR_ORDER_N 9
static const uint8_t nr_order[NR_ORDER_N] = { 8, 2, 16, 4, 5, 1, 3, 0, 24 };

/* blue's word -> model (the core reads the same step: (word * n) >> 15 at a step's centre) */
static inline int nr_model_of(int32_t blue)
{
    int32_t id = (blue <= 0 ? 0 : blue) * NR_IDS >> 15;
    return nr_id_model[id > NR_IDS - 1 ? NR_IDS - 1 : id];
}
/* blue's page 2 (preset word 5, two steps a detent apart): the output, 0 OUT (an unset word too), 1 AUX */
#define NR_OUTPUTS 2
static inline int nr_aux_of(int32_t word) { return word >= 16384; }
/* a model's place in the walk (the screen's segments), 0..NR_ORDER_N-1 */
static inline int nr_order_pos(int model)
{
    for (int k = 0; k < NR_ORDER_N; k++) if (nr_order[k] == nr_model_id[model]) return k;
    return 0;
}
#endif
