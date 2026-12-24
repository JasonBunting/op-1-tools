/* Norn: Mutable Instruments Plaits' synthesis models for the OP-1 under Hundekraft. Blue chooses the model, one a
 * detent in Plaits' own order; a sound saves the model's permanent id (norn_models.h), so adding models moves none.
 *   blue   : the model, all 24 of Plaits' (norn_models.h); each model's header (ws_dsp.h and the rest)
 *            says what its green (HARMONICS), white (TIMBRE) and orange (MORPH) do, as on Plaits
 *   blue's page 2 (push blue; preset word 5, two steps): the output, OUT (the model's main sound, as before, and what
 *            an unset word plays) or AUX (Plaits' second output of the same model and knobs: each model's header says
 *            what). A voice renders one of the two; record a part once with each for both.
 *   word 5 : the output, saved with the sound (blue's page 2: a push of blue, two choices): OUT or AUX (word >= 16384);
 *            the treble lift (nr_lift.h) always on (owner, 2026-12-21: by ear only modal OUT differed,
 *            barely, and the lifted response is the flatter one)
 * A model too heavy for six voices plays fewer (norn_cap.h): the kick plays one, a new hit cutting the last.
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
#include "ct_dsp.h"
#include "vf_dsp.h"
#include "hh_dsp.h"
#include "wv_dsp.h"
#include "hm_dsp.h"
#include "sd_dsp.h"
#include "pt_dsp.h"
#include "ch_dsp.h"
#include "sw_dsp.h"
#include "st_dsp.h"
#include "sm_dsp.h"
#include "sp_dsp.h"
#include "dx_dsp.h"
#include "nr_lift.h"
#include "norn_level.h"
#include "norn_activity.h"
#include "norn_models.h"
#include "norn_cap.h"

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
        ct_voice ct;
        vf_voice vf;
        hh_voice hh;
        wv_voice wv;
        hm_voice hm;
        sd_voice sd;
        sdx_voice sdx;
        pt_voice pt;
        ch_voice ch;
        sw_voice sw;
        st_voice st;
        sm_voice sm;
        sp_voice sp;
        dx_voice dx;
        gz_voice gz;                                  /* AUX voices with their own state */
        bdx_voice bdx;
    } u;
    uint8_t model;                                    /* the model, + PL_AUX when it plays AUX */
} pl_voice;
#define PL_AUX 0x80

static pl_voice voices[OP1_VOICES];
static int16_t pt_mem[OP1_VOICES][PT_MEM];           /* particle's diffuser memory, a voice each (pt_dsp.h): never cleared */
static int32_t st_mem[OP1_VOICES][ST_MEM];           /* the string's delay memory, a voice each (st_dsp.h clears it at a note) */
static int16_t sm_mem[OP1_VOICES][SM_MEM];           /* the string machine's chorus memory, a voice each (sm_dsp.h) */
static nr_lift_st lifts[OP1_VOICES];
static nr_caps caps;                                  /* which voices a capped model has cut (norn_cap.h) */
typedef char pl_cap_voices[NR_CAP_VOICES == OP1_VOICES ? 1 : -1];

volatile uint8_t nr_held, nr_seq;
volatile uint32_t nr_seen[8];

/* blue -> a model, by its id (norn_models.h), and blue's page 2 -> OUT or AUX */
static int pl_model(const int16_t *params)
{
    return nr_model_of(params[0]) | (nr_aux_of(params[OP1_ENG_PAGE_WORD(0)]) ? PL_AUX : 0);
}

/* a note, or blue moved to another model (or the output changed) during one: it starts fresh, its state from zero */
static void pl_start(pl_voice *v, int model)
{
    if (model != v->model) {
        uint8_t *p = (uint8_t *)&v->u;
        for (unsigned k = 0; k < sizeof v->u; k++) p[k] = 0;
        v->model = (uint8_t)model;
        if (model == (PL_VA | PL_AUX)) va_voice_aux_init(&v->u.va);
    }
    switch (model) {                                  /* the two AUX voices with their own state */
    case PL_GR | PL_AUX: gz_voice_note(&v->u.gz); return;
    case PL_BD | PL_AUX: bdx_voice_note(&v->u.bdx); return;
    case PL_SD | PL_AUX: sdx_voice_note(&v->u.sdx); return;
    default: break;
    }
    switch (model & ~PL_AUX) {
    case PL_WS: ws_voice_note(&v->u.ws); break;
    case PL_FM: fm_voice_note(&v->u.fm); break;
    case PL_GR: gr_voice_note(&v->u.gr); break;
    case PL_WT: wt_voice_note(&v->u.wt); break;
    case PL_NZ: nz_voice_note(&v->u.nz); break;
    case PL_VA: va_voice_note(&v->u.va); break;
    case PL_PD: pd_voice_note(&v->u.pd); break;
    case PL_BD: bd_voice_note(&v->u.bd); break;
    case PL_MD: md_voice_note(&v->u.md); break;
    case PL_CT: ct_voice_note(&v->u.ct); break;
    case PL_VF: vf_voice_note(&v->u.vf); break;
    case PL_HH: hh_voice_note(&v->u.hh); break;
    case PL_WV: wv_voice_note(&v->u.wv); break;
    case PL_HM: hm_voice_note(&v->u.hm); break;
    case PL_SD: sd_voice_note(&v->u.sd); break;
    case PL_PT: pt_voice_note(&v->u.pt); break;
    case PL_CH: ch_voice_note(&v->u.ch); break;
    case PL_SW: sw_voice_note(&v->u.sw); break;
    case PL_ST: st_voice_note(&v->u.st); break;
    case PL_SM: sm_voice_note(&v->u.sm); break;
    case PL_SP: sp_voice_note(&v->u.sp); break;
    case PL_D1: case PL_D2: case PL_D3: dx_voice_note(&v->u.dx); break;
    default: break;
    }
}

static void pl_note_on(void *self, const int16_t *params)
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) return;
    const int model = pl_model(params);
    pl_start(&voices[i], model);
    nr_cap_start(&caps, i, model & ~PL_AUX);
    nr_held |= (uint8_t)(1u << i);
    nr_seq++;
}

static void pl_note_off(void *self)                   /* T2's release: the sound is the envelope's */
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) return;
    nr_held &= (uint8_t)~(1u << i);
    const int m = voices[i].model & ~PL_AUX;          /* six-op FM: the patch's own release starts at the key up */
    if (m >= PL_D1 && m <= PL_D3) dx_voice_off(&voices[i].u.dx);
}

/* Plaits' AUX of a model (each header's *_aux, gz_ and bdx_) */
static void pl_render_aux(pl_voice *v, int model, int16_t *out, const int16_t *params, const int32_t *inc, int32_t gain)
{
    switch (model) {
    case PL_WS: {
        ws_knobs k;
        ws_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ws_render_aux(&v->u.ws, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_GR: {
        gz_knobs k;
        gz_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0], op1_sin_tab());
        gz_render(&v->u.gz, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_WT: {
        wt_knobs k;
        wt_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[OP1_BLOCK - 1]);
        wt_render_aux(&v->u.wt, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_NZ: {
        nz_knobs k;
        nz_knobs_make_aux(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        nz_render_aux(&v->u.nz, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_VA: {
        va_knobs k;
        va_knobs_make_aux(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        va_render_aux(&v->u.va, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_PD: {
        pd_knobs k;
        pd_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        pd_render_aux(&v->u.pd, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_BD: {
        bdx_knobs k;
        bdx_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        bdx_render(&v->u.bdx, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_MD: {
        md_knobs k;
        md_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        md_render_aux(&v->u.md, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_CT: {
        ct_knobs k;
        ct_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ct_render_aux(&v->u.ct, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_VF: {
        vf_knobs k;
        vf_knobs_make_aux(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        vf_render_aux(&v->u.vf, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_HH: {
        hh_knobs k;
        hh_knobs_make_aux(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        hh_render_aux(&v->u.hh, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_WV: {
        wv_knobs k;
        wv_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        wv_render_aux(&v->u.wv, &k, inc, OP1_BLOCK, gain, out);
        break;
    }
    case PL_HM: {
        hm_knobs k;
        hm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        hm_render_aux(&v->u.hm, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_SD: {
        sdx_knobs k;
        sdx_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sdx_render(&v->u.sdx, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_PT: {
        pt_knobs k;
        pt_knobs_make_aux(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        pt_render_aux(&v->u.pt, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_CH: {
        ch_knobs k;
        ch_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ch_render_aux(&v->u.ch, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_SW: {
        sw_knobs k;
        sw_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sw_render_aux(&v->u.sw, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_ST: {
        st_knobs k;
        st_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        st_render_aux(&v->u.st, &k, OP1_BLOCK, gain, out, st_mem[v - voices]);
        break;
    }
    case PL_SM: {
        sm_knobs k;
        sm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sm_render_aux(&v->u.sm, &k, OP1_BLOCK, gain, out, sm_mem[v - voices], op1_sin_tab());
        break;
    }
    case PL_SP: {
        sp_knobs k;
        sp_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sp_render_aux(&v->u.sp, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_D1: case PL_D2: case PL_D3: {
        dx_knobs k;
        dx_knobs_make(&k, model - PL_D1, params[1], params[2], params[3], (uint32_t)inc[0]);
        dx_render_aux(&v->u.dx, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    default: {
        fm_knobs k;
        fm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[OP1_BLOCK - 1]);
        fm_render_aux(&v->u.fm, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    }
}

static void pl_render(pl_voice *v, int model, int16_t *out, const int16_t *params, const int32_t *inc, int32_t gain);

/* the models the treble lift is for: worked out at 44.1 kHz and brought up by halfway points (particle is too, but has
 * next to nothing above 6 kHz, and no CPU to spare) */
static int pl_half_rate(int model)
{
    switch (model) {
    case PL_MD: case PL_VF: case PL_VF | PL_AUX: case PL_NZ | PL_AUX: case PL_VA | PL_AUX:
    case PL_ST: case PL_ST | PL_AUX: case PL_SP: case PL_SP | PL_AUX: return 1;
    default: return 0;
    }
}

static void pl_render_cb(void *self, int16_t *out, const int16_t *params)
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) { for (int j = 0; j < OP1_BLOCK; j++) out[j] = 0; return; }
    pl_voice *v = &voices[i];
    if (!nr_cap_block(&caps, i, out, OP1_BLOCK)) return;   /* cut by a newer note of a capped model: silent, unseen */
    nr_seen[i] = op1_cycles();
    const int32_t *inc = OP1_PITCH_INC;
    const int32_t gain = (NORN_GAIN * op1_voice_vel_gain(self)) >> 15;
    const int model = pl_model(params);
    if (model != v->model) {                          /* blue, or the output, moved during the note */
        pl_start(v, model);
        if ((model & ~PL_AUX) != caps.model[i]) nr_cap_start(&caps, i, model & ~PL_AUX);
    }
    pl_render(v, model, out, params, inc, gain);
    if (pl_half_rate(model)) nr_lift(&lifts[i], out, OP1_BLOCK);
    nr_cap_fade(&caps, i, out, OP1_BLOCK);
}

static void pl_render(pl_voice *v, int model, int16_t *out, const int16_t *params, const int32_t *inc, int32_t gain)
{
    if (model & PL_AUX) { pl_render_aux(v, model & ~PL_AUX, out, params, inc, gain); return; }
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
    case PL_CT: {
        ct_knobs k;
        ct_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ct_render(&v->u.ct, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_VF: {
        vf_knobs k;
        vf_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        vf_render(&v->u.vf, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_HH: {
        hh_knobs k;
        hh_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        hh_render(&v->u.hh, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_WV: {
        wv_knobs k;
        wv_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        wv_render(&v->u.wv, &k, inc, OP1_BLOCK, gain, out);
        break;
    }
    case PL_HM: {
        hm_knobs k;
        hm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        hm_render(&v->u.hm, &k, inc, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_SD: {
        sd_knobs k;
        sd_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sd_render(&v->u.sd, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_PT: {
        pt_knobs k;
        pt_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        pt_render(&v->u.pt, &k, OP1_BLOCK, gain, out, pt_mem[v - voices]);
        break;
    }
    case PL_CH: {
        ch_knobs k;
        ch_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        ch_render(&v->u.ch, &k, OP1_BLOCK, gain, out);
        break;
    }
    case PL_SW: {
        sw_knobs k;
        sw_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sw_render(&v->u.sw, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_ST: {
        st_knobs k;
        st_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        st_render(&v->u.st, &k, OP1_BLOCK, gain, out, st_mem[v - voices]);
        break;
    }
    case PL_SM: {
        sm_knobs k;
        sm_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sm_render(&v->u.sm, &k, OP1_BLOCK, gain, out, sm_mem[v - voices], op1_sin_tab());
        break;
    }
    case PL_SP: {
        sp_knobs k;
        sp_knobs_make(&k, params[1], params[2], params[3], (uint32_t)inc[0]);
        sp_render(&v->u.sp, &k, OP1_BLOCK, gain, out, op1_sin_tab());
        break;
    }
    case PL_D1: case PL_D2: case PL_D3: {
        dx_knobs k;
        dx_knobs_make(&k, model - PL_D1, params[1], params[2], params[3], (uint32_t)inc[0]);
        dx_render(&v->u.dx, &k, OP1_BLOCK, gain, out, op1_sin_tab());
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

/* a push of blue: its page 2, the output, in two steps a detent apart (word 5) */
const op1_engine_t ENGINE_norn = { pl_note_on, pl_render_cb, pl_note_off,
                                    { OP1_PRESS_PAGE_STEPS(NR_OUTPUTS), OP1_PRESS_NONE, OP1_PRESS_NONE,
                                      OP1_PRESS_NONE } };
