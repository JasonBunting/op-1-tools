/* Norn's phase distortion: Plaits' phase distortion engine (plaits/dsp/engine2/phase_distortion_engine.cc with
 * plaits/dsp/oscillator/variable_shape_oscillator.h and stmlib's polyblep.h; Emilie Gillet, MIT; see NOTICE) in
 * integers for the OP-1's 88.2 kHz voices. OUT (pd_render): a sine read through a phase bent by a triangle synced to
 * the note. Plaits' AUX (pd_render_aux): the same with the triangle running free, never restarted by the note, and
 * the phase left even: the triangle's own pitch drifts against the note's, so it beats and growls where OUT is steady.
 *   harmonics : the bending triangle's frequency, a ratio of the note (Plaits' FM ratios, flat at musical ones)
 *   timbre    : how far the phase is bent: a plain sine (left) to a bright, buzzy tone (right)
 *   morph     : the triangle's slant and the phase's own asymmetry: even (left) to a ramp (right)
 *
 * Numbers: phases and frequencies Q30, signals Q24, BLEP times Q15. Changes from Plaits:
 *   1. one sample at 88.2 kHz where Plaits renders two at 95.7 kHz (twice its 47.9 kHz) and averages them: every
 *      frequency kept in hertz, and Plaits' limits (its kMaxFrequency, the pulse-width edges, the index's high-note
 *      taming) are its 95.7 kHz ones;
 *   2. the knobs are worked out once a block and ramped linearly across it; the slopes 1 / pw and 1 / (1 - pw) come
 *      from a table, each sample while pw moves (Plaits divides);
 *   3. the sine is the OP-1's table (fm_sin).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PD_DSP_H
#define PD_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "va_dsp.h"                        /* va_frac and the BLEPs */
#include "fm_dsp.h"                        /* fm_sin and the FM ratios */

#define PD_BLOCK    128
#define PD_FMAX     291397583              /* Plaits' kMaxFrequency, 0.25 at 95.7 kHz, at 88.2 kHz (Q30) */
#define PD_PWK      989130977              /* a pulse's narrowest: 2 f at 95.7 kHz = f x 1.842 (Q29) */
#define PD_TAME     939674428              /* the index's taming, 3.8 f at 95.7 kHz = f x 3.501 (Q28) */
#define PD_OUT_GAIN 22938                  /* Plaits' out_gain for this model, 0.7 (Q15) */
#define PD_AUX_GAIN 22938                  /* and its aux_gain, 0.7 */

typedef struct {
    int32_t mp, sp, next, prev;            /* master (the note) and slave (the triangle) phases, BLEP tail, last pw */
    int32_t fm, fs, pw, amt;               /* last block's frequencies, pw and index (Q11) */
    uint8_t high, start;
} pd_voice;

typedef struct {
    int32_t fm, fs, pw, amt;
} pd_knobs;

static inline void pd_voice_note(pd_voice *v) { (void)v; }   /* free-running, as in Plaits */

static inline void pd_knobs_make(pd_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    uint32_t f0 = inc0 >> 2;
    if (f0 > PD_FMAX) f0 = PD_FMAX;
    /* the ratio: Interpolate(lut_fm_frequency_quantizer, harmonics, 128), Q16 (as fm_dsp.h) */
    const int32_t x = harm << 2;
    const int i = x >> 10;
    const uint32_t fr = (uint32_t)(x & 1023), a = fm_ratio[i], b = fm_ratio[i + 1];
    const uint32_t mult = b >= a ? a + (((b - a) * fr) >> 10) : a - (((a - b) * fr) >> 10);
    uint64_t fs = ((uint64_t)f0 * mult) >> 16;
    if (fs > PD_FMAX) fs = PD_FMAX;
    k->fm = (int32_t)f0;
    k->fs = (int32_t)fs;
    /* pw 0.5 + 0.49 morph, held off the edges by the triangle's frequency */
    int32_t pw = VA_ONE / 2 + (int32_t)(((int64_t)morph * 526133494) >> 15);
    if (k->fs >= PD_FMAX) pw = VA_ONE / 2;
    else {
        const int32_t lo = nr_mulhi(k->fs, PD_PWK) << 3;
        pw = nr_clamp(pw, lo, VA_ONE - lo);
    }
    k->pw = pw;
    /* the index: 8 timbre^2 (1 - 3.8 f), Q11 */
    const int32_t tame = (1 << 28) - (nr_mulhi(k->fs, PD_TAME) << 2);    /* Q28 */
    const int32_t t2 = (timbre * timbre) >> 15;                          /* Q15 */
    k->amt = (int32_t)(((int64_t)t2 * (tame > 0 ? tame : 0)) >> 29);     /* x 8, Q15 -> Q11 */
}

/* the triangle at a phase: up 0 -> 1 to pw, down to 0 at 1 (Q24) */
static inline int32_t pd_tri(int32_t p, int32_t pw, int32_t su, int32_t sd)
{
    return p < pw ? nr_mulhi(p, su) << 7 : VA_ONE24 - (nr_mulhi(p - pw, sd) << 7);
}

/* n samples (n = PD_BLOCK), gain Q15 (out_gain applied too), tab the sine (fm_sin) */
static inline void pd_render(pd_voice *v, const pd_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    if (!v->start) {
        v->start = 1;
        v->prev = k->pw;
        v->fm = k->fm; v->fs = k->fs; v->pw = k->pw; v->amt = k->amt;
    }
    const int sh = 7;
    const int32_t dfm = (k->fm - v->fm) >> sh, dfs = (k->fs - v->fs) >> sh, dpw = (k->pw - v->pw) >> sh;
    const int32_t damt = ((k->amt - v->amt) << 8) >> sh;
    int32_t fm = v->fm, fs = v->fs, pw = v->pw, amt = v->amt << 8;
    int32_t su = nr_recip19(pw), sd = nr_recip19(VA_ONE - pw);         /* the slopes, Q19: each sample while pw moves */
    int32_t mp = v->mp, sp = v->sp, nxt = v->next, prev = v->prev;
    int high = v->high;
    const int32_t og = (gain * PD_OUT_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        fm += dfm; fs += dfs; amt += damt;
        if (dpw) { pw += dpw; su = nr_recip19(pw); sd = nr_recip19(VA_ONE - pw); }
        int32_t ts = nxt, nx = 0, rt = 0;
        int reset = 0, during = 0;
        mp += fm;
        if (mp >= VA_ONE) {                                  /* the note's cycle restarts the triangle (sync) */
            mp -= VA_ONE;
            rt = va_frac(mp, fm);
            int32_t at = sp + nr_mulq15(fs, va_g(32768 - rt));
            reset = 1;
            if (at >= VA_ONE) { at -= VA_ONE; during = 1; }
            if (!high && at >= pw) during = 1;
            const int32_t val = pd_tri(at, pw, su, sd);
            ts -= nr_mulq15(val, va_tb(rt)); nx -= nr_mulq15(val, va_nb(rt));
        }
        sp += fs;
        while (during || !reset) {
            const int32_t step = nr_mulhi(su + sd, fs) << 7;           /* the slope's change, Q24 */
            if (!high) {
                if (sp < pw) break;
                const int32_t t = va_frac(sp - pw, prev - pw + fs);
                ts -= nr_mulq15(step, va_itb(t)); nx -= nr_mulq15(step, va_inb(t));
                high = 1;
            }
            if (sp < VA_ONE) break;
            sp -= VA_ONE;
            const int32_t t = va_frac(sp, fs);
            ts += nr_mulq15(step, va_itb(t)); nx += nr_mulq15(step, va_inb(t));
            high = 0;
        }
        if (reset) { sp = nr_mulq15(fs, va_g(rt)); high = 0; }
        nx += pd_tri(sp, pw, su, sd);
        prev = pw;
        nxt = nx;
        /* the bent phase: the triangle faded out at the note's wrap, on a phasor made asymmetric by pw */
        const int32_t m15 = mp >> 15, w = (4 * m15 * (32768 - m15)) >> 15;   /* 4 (1 - p) p */
        ts = nr_mulq15(ts, va_g((w * (65536 - w)) >> 15));                  /* x w (2 - w) */
        const int32_t p2 = nr_mulhi(mp, mp) << 2, p4 = nr_mulhi(p2, p2) << 2;
        const int32_t asym = (pw > VA_ONE / 2 ? pw - VA_ONE / 2 : VA_ONE / 2 - pw) >> 14;
        const int32_t ph = mp + nr_mulq15(p4 - mp, va_g(asym));
        const int32_t o24 = (ph >> 6) + (nr_mulq15(ts, amt >> 8) << 4);
        const int32_t y = fm_sin(tab, ((uint32_t)o24 << 8) + 0x40000000u);   /* Sine(x + 0.25) */
        out[j] = (int16_t)((y * og) >> 15);
    }
    v->fm = k->fm; v->fs = k->fs; v->pw = k->pw; v->amt = k->amt;
    v->mp = mp; v->sp = sp; v->next = nxt; v->prev = prev; v->high = (uint8_t)high;
}

/* Plaits' AUX (its modulator_, Render<false, true>): the triangle is not synced, so it is not faded at the note's
 * wrap, and the phasor is the note's plain phase. Same knobs, state and numbers as pd_render. */
static inline void pd_render_aux(pd_voice *v, const pd_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    if (!v->start) {
        v->start = 1;
        v->prev = k->pw;
        v->fm = k->fm; v->fs = k->fs; v->pw = k->pw; v->amt = k->amt;
    }
    const int sh = 7;
    const int32_t dfm = (k->fm - v->fm) >> sh, dfs = (k->fs - v->fs) >> sh, dpw = (k->pw - v->pw) >> sh;
    const int32_t damt = ((k->amt - v->amt) << 8) >> sh;
    int32_t fm = v->fm, fs = v->fs, pw = v->pw, amt = v->amt << 8;
    int32_t su = nr_recip19(pw), sd = nr_recip19(VA_ONE - pw);
    int32_t mp = v->mp, sp = v->sp, nxt = v->next, prev = v->prev;
    int high = v->high;
    const int32_t og = (gain * PD_AUX_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        fm += dfm; fs += dfs; amt += damt;
        if (dpw) { pw += dpw; su = nr_recip19(pw); sd = nr_recip19(VA_ONE - pw); }
        int32_t ts = nxt, nx = 0;
        mp += fm;
        if (mp >= VA_ONE) mp -= VA_ONE;
        sp += fs;
        for (;;) {
            const int32_t step = nr_mulhi(su + sd, fs) << 7;           /* the slope's change, Q24 */
            if (!high) {
                if (sp < pw) break;
                const int32_t t = va_frac(sp - pw, prev - pw + fs);
                ts -= nr_mulq15(step, va_itb(t)); nx -= nr_mulq15(step, va_inb(t));
                high = 1;
            }
            if (sp < VA_ONE) break;
            sp -= VA_ONE;
            const int32_t t = va_frac(sp, fs);
            ts += nr_mulq15(step, va_itb(t)); nx += nr_mulq15(step, va_inb(t));
            high = 0;
        }
        nx += pd_tri(sp, pw, su, sd);
        prev = pw;
        nxt = nx;
        const int32_t o24 = (mp >> 6) + (nr_mulq15(ts, amt >> 8) << 4);
        const int32_t y = fm_sin(tab, ((uint32_t)o24 << 8) + 0x40000000u);   /* Sine(x + 0.25) */
        out[j] = (int16_t)((y * og) >> 15);
    }
    v->fm = k->fm; v->fs = k->fs; v->pw = k->pw; v->amt = k->amt;
    v->mp = mp; v->sp = sp; v->next = nxt; v->prev = prev; v->high = (uint8_t)high;
}
#endif
