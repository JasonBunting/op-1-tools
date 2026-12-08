/* Norn: Mutable Instruments Plaits' synthesis models for the OP-1 under Hundekraft. Blue chooses the model, one a
 * detent in alphabetical order; a sound saves the model's permanent id (norn_models.h), so adding models moves none.
 *   blue   : the model, nine so far (norn_models.h); each model's header (ws, fm, gr, wt, nz, va, pd, bd, md_dsp.h)
 *            says what its green (HARMONICS), white (TIMBRE) and orange (MORPH) do, as on Plaits
 * The screen (norn_screen.c, norn.svg): three keepers holding the weave; this side tells it which notes play
 * (norn_activity.h).
 * Hundekraft 3.3.2. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see
 * LICENSE and NOTICE). Plaits is Copyright 2016 Emilie Gillet, MIT (see NOTICE). */
#include "op1_plugin.h"
#include "op1_synth.h"       /* op1_cycles */
#include "ws_dsp.h"
#include "fm_dsp.h"
#include "gr_dsp.h"
#include "wt_dsp.h"
#include "nz_dsp.h"
#include "va_dsp.h"
#include "pd_dsp.h"
#include "bd_dsp.h"
#include "md_dsp.h"         /* and md_modes.S */
#include "norn_level.h"
#include "norn_activity.h"
#include "norn_models.h"

typedef struct {
    union {                                           /* one model plays at a time: a change clears its state */
        ws_voice ws;
        fm_voice fm;
        gr_voice gr;
        wt_voice wt;
        nz_voice nz;
        va_voice va;
        pd_voice pd;
        bd_voice bd;
        md_voice md;
    } u;
    uint8_t model;
} pl_voice;

static pl_voice voices[OP1_VOICES];

volatile uint8_t nr_held, nr_seq;
volatile uint32_t nr_seen[8];

/* blue -> a model, by its id (norn_models.h) */
static int pl_model(int32_t blue) { return nr_model_of(blue); }

/* a note, or blue moved to another model during one: that model starts fresh (a new model's state from zero) */
static void pl_start(pl_voice *v, int model)
{
    if (model != v->model) {
        uint8_t *p = (uint8_t *)&v->u;
        for (unsigned k = 0; k < sizeof v->u; k++) p[k] = 0;
        v->model = (uint8_t)model;
    }
    switch (model) {
    case PL_WS: ws_voice_note(&v->u.ws); break;
    case PL_FM: fm_voice_note(&v->u.fm); break;
    case PL_GR: gr_voice_note(&v->u.gr); break;
    case PL_WT: wt_voice_note(&v->u.wt); break;
    case PL_NZ: nz_voice_note(&v->u.nz); break;
    case PL_VA: va_voice_note(&v->u.va); break;
    case PL_PD: pd_voice_note(&v->u.pd); break;
    case PL_BD: bd_voice_note(&v->u.bd); break;
    case PL_MD: md_voice_note(&v->u.md); break;
    default: break;
    }
}

static void pl_note_on(void *self, const int16_t *params)
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) return;
    pl_start(&voices[i], pl_model(params[0]));
    nr_held |= (uint8_t)(1u << i);
    nr_seq++;
}

static void pl_note_off(void *self)                   /* T2's release: the sound is the envelope's */
{
    int i = op1_voice_index(self);
    if (i >= 0 && i < OP1_VOICES) nr_held &= (uint8_t)~(1u << i);
}

static void pl_render_cb(void *self, int16_t *out, const int16_t *params)
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) { for (int j = 0; j < OP1_BLOCK; j++) out[j] = 0; return; }
    pl_voice *v = &voices[i];
    nr_seen[i] = op1_cycles();
    const int32_t *inc = OP1_PITCH_INC;
    const int32_t gain = (NORN_GAIN * op1_voice_vel_gain(self)) >> 15;
    const int model = pl_model(params[0]);
    if (model != v->model) pl_start(v, model);       /* blue moved during the note */
    switch (model) {
    case PL_WS: {
        ws_knobs k;
        ws_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ws_render(&v->u.ws, &k, inc, OP1_BLOCK, gain, out);
        break;
    }
    case PL_GR: {
        gr_knobs k;
        gr_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        gr_render(&v->u.gr, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_WT: {
        wt_knobs k;
        wt_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[OP1_BLOCK - 1]);
        wt_render(&v->u.wt, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_NZ: {
        nz_knobs k;
        nz_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        nz_render(&v->u.nz, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_VA: {
        va_knobs k;
        va_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        va_render(&v->u.va, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_PD: {
        pd_knobs k;
        pd_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        pd_render(&v->u.pd, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_BD: {
        bd_knobs k;
        bd_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        bd_render(&v->u.bd, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_MD: {
        md_knobs k;
        md_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        md_render(&v->u.md, &k, OP1_BLOCK, gain, out);
        break;
    }
    default: {
        fm_knobs k;
        fm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[OP1_BLOCK - 1]);
        fm_render(&v->u.fm, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());   /* the core's sine, in L1 */
        break;
    }
    }
}

const op1_engine_t ENGINE_norn = { pl_note_on, pl_render_cb, pl_note_off,
                                    { OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE } };
