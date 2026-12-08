/* Norn's virtual analog: Plaits' virtual analog engine (plaits/dsp/engine/virtual_analog_engine.cc, VA_VARIANT 2, with
 * plaits/dsp/oscillator/variable_shape_oscillator.h, variable_saw_oscillator.h and stmlib's polyblep.h; Emilie Gillet,
 * MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. OUT only: a hard-synced square and a variable saw,
 * mixed (Plaits' AUX, the "monster sync" pair, is not made).
 *   harmonics : the saw's detune from the note: 0, a fifth, an octave, an octave and a fifth, two octaves, either way
 *               (centre: unison), with flat spots at each interval
 *   timbre    : the square: silent (left), its width (to a quarter), then hard sync sweeping up 4 octaves (right)
 *   morph     : the saw: a saw with a notch (left) through a triangle-saw (centre) to a narrowing spike (right)
 *
 * Numbers: phases and frequencies Q30 (1.0 = 2^30, room for 2.0), signals Q24, BLEP times and gains Q15. Changes
 * from Plaits:
 *   1. 88.2 kHz, every frequency kept in hertz (the oscillators' top, Plaits' kMaxFrequency, and their pulse-width
 *      limits are Plaits' too);
 *   2. the knobs are worked out once a block and ramped linearly across it (as Plaits does); the slopes 1 / pw and
 *      1 / (1 - pw) come from a table, each sample while pw moves (Plaits divides);
 *   3. a BLEP's time is one division a transition, to 15 bits.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef VA_DSP_H
#define VA_DSP_H
#include <stdint.h>
#include "nr_math.h"

#define VA_BLOCK    128
#define VA_ONE      (1 << 30)              /* phase 1.0 */
#define VA_ONE24    (1 << 24)              /* signal 1.0 */
#define VA_FMAX     145698792              /* Plaits' kMaxFrequency, 0.25 at 47.9 kHz, at 88.2 kHz (Q30) */
#define VA_PWK      1978261954             /* a pulse's narrowest: 2 f at 47.9 kHz = f x 3.685 (Q29) */
#define VA_NOTCH    3355443                /* kVariableSawNotchDepth 0.2, Q24 */
#define VA_OUT_GAIN 26214                  /* Plaits' out_gain for this model, 0.8 (Q15) */

typedef struct {
    int32_t sp, snext, sprev;              /* the saw: phase, BLEP tail, last pw */
    int32_t mp, qp, qnext, qprev;          /* the synced square: master and slave phase, BLEP tail, last pw */
    int32_t fs, pws, tri;                  /* last block's saw frequency, pw, triangle amount (Q15) */
    int32_t fm, fq, pwq, gq, gs;           /* and the square's master and slave frequencies, pw; the mix (Q15) */
    uint8_t shigh, qhigh, start;
} va_voice;

typedef struct {
    int32_t fs, pws, tri, fm, fq, pwq, gq, gs;
} va_knobs;

static inline void va_voice_note(va_voice *v) { (void)v; }   /* free-running, as in Plaits */

/* Plaits' ComputeDetuning: harmonics -> semitones (Q8), flat at 0, 7, 12, 19, 24 */
static inline int32_t va_detune(int32_t h)
{
    static const int32_t iv[5] = { 0, 1795, 3075, 4867, 6147 };          /* 0, 7.01, 12.01, 19.01, 24.01 */
    int32_t d = ((h * 33587) >> 14) - 33587;                                /* 2.05 h - 1.025, Q15 */
    d = nr_clamp(d, -32768, 32768);
    const int neg = d < 0;
    if (neg) d = -d;
    d = (int32_t)(((int64_t)d * 131069) >> 15);                          /* x 3.9999 */
    const int i = d >> 15;
    int32_t x = d & 32767;
    for (int k = 0; k < 2; k++) x = (((x * x) >> 15) * (98304 - 2 * x)) >> 15;   /* Squash(Squash(x)) */
    const int32_t r = iv[i] + (((iv[i + 1] - iv[i]) * x) >> 15);
    return neg ? -r : r;
}

static inline int32_t va_fclamp(uint32_t f) { return f > VA_FMAX ? VA_FMAX : (int32_t)f; }
/* an oscillator's pulse width held off its edges (Plaits: 2 f .. 1 - 2 f, or 0.5 at the top frequency) */
static inline int32_t va_pw_hold(int32_t pw, int32_t f)
{
    if (f >= VA_FMAX) return VA_ONE / 2;
    const int32_t lo = nr_mulhi(f, VA_PWK) << 3;
    return nr_clamp(pw, lo, VA_ONE - lo);
}

static inline void va_knobs_make(va_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    /* the square: synced to the note, its slave up to 48 semitones above */
    const int32_t dt = timbre > 16384 ? timbre - 16384 : 0;
    const int32_t sync8 = (((dt * dt) >> 15) * 192 * 256) >> 15;        /* (t - 0.5)^2 x 4 x 48 semitones */
    k->fm = va_fclamp(inc0 >> 2);
    k->fq = va_fclamp(nr_inc_semis(inc0, sync8) >> 2);
    const int32_t spw = nr_clamp((int32_t)(((int64_t)timbre * 1395864371) >> 15) - 161061274, 5368709, VA_ONE / 2);
    k->pwq = va_pw_hold(spw, k->fq);                                     /* 1.3 t - 0.15, 0.005 .. 0.5 */
    const int32_t sqg = timbre >= 4096 ? 32767 : timbre * 8;             /* min(8 t, 1) */
    /* the saw: detuned by harmonics */
    k->fs = va_fclamp(nr_inc_semis(inc0, va_detune(harm)) >> 2);
    int32_t pw = morph < 16384 ? morph + 16384 : 32767 - 2 * (morph - 16384);   /* Q15 */
    pw = nr_clamp((pw * 36045) >> 15, 164, 32768);                       /* x 1.1, 0.005 .. 1 */
    k->pws = nr_clamp(va_pw_hold(pw << 15, k->fs), 5368709, VA_ONE - (1 << 20));   /* 1 / (1 - pw) <= 1024 */
    k->tri = nr_clamp(327680 - 21 * morph, 0, 32767);                    /* 10 - 21 m */
    const int32_t swg = nr_clamp(8 * (32767 - morph), 655, 32767);       /* 8 (1 - m), 0.02 .. 1 */
    /* the mix, normalised to the louder: square x 0.3, saw x 0.5 */
    const int32_t mx = sqg > swg ? sqg : swg;
    k->gq = sqg * 9830 / mx;
    k->gs = swg * 16384 / mx;
}

/* a BLEP's time: num / den (both Q30, 0 <= num <= den) as Q15 */
static inline int32_t va_frac(int32_t num, int32_t den)
{
    if (num <= 0 || den <= 0) return 0;
    if (num >= den) return 32768;
    while (den > 0xFFFF) { den >>= 1; num >>= 1; }
    return (num << 15) / den;
}
/* stmlib's polyblep, t and results Q15 */
static inline int32_t va_tb(int32_t t) { return (t * t) >> 16; }                          /* 0.5 t^2 */
static inline int32_t va_nb(int32_t t) { t = 32768 - t; return -((t * t) >> 16); }        /* -0.5 (1 - t)^2 */
static inline int32_t va_inb(int32_t t)
{
    const int32_t t1 = t >> 1, t2 = (t1 * t1) >> 15, t4 = (t2 * t2) >> 15;
    return 6144 - t1 + ((3 * t2) >> 1) - t4;                             /* 0.1875 - t/2 + 1.5 (t/2)^2 - (t/2)^4 */
}
static inline int32_t va_itb(int32_t t) { return va_inb(32768 - t); }
static inline int32_t va_g(int32_t x) { return x > 32767 ? 32767 : x; }   /* a Q15 factor for nr_mulq15 */

/* n samples (n = VA_BLOCK), gain Q15 (out_gain applied too) */
static inline void va_render(va_voice *v, const va_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (!v->start) {                                                     /* first block: no glide in */
        v->start = 1;
        v->sprev = k->pws; v->qprev = k->pwq;
        v->fs = k->fs; v->pws = k->pws; v->tri = k->tri;
        v->fm = k->fm; v->fq = k->fq; v->pwq = k->pwq; v->gq = k->gq; v->gs = k->gs;
    }
    const int sh = 7;
    const int32_t dfs = (k->fs - v->fs) >> sh, dpws = (k->pws - v->pws) >> sh, dtri = ((k->tri - v->tri) << 8) >> sh;
    const int32_t dfm = (k->fm - v->fm) >> sh, dfq = (k->fq - v->fq) >> sh, dpwq = (k->pwq - v->pwq) >> sh;
    const int32_t dgq = ((k->gq - v->gq) << 8) >> sh, dgs = ((k->gs - v->gs) << 8) >> sh;
    int32_t fs = v->fs, pws = v->pws, tri = v->tri << 8;
    int32_t su = nr_recip19(pws), sd = nr_recip19(VA_ONE - pws);       /* the slopes, Q19: each sample while pw moves */
    int32_t fm = v->fm, fq = v->fq, pwq = v->pwq, gq = v->gq << 8, gs = v->gs << 8;
    int32_t sp = v->sp, snext = v->snext, sprev = v->sprev, mp = v->mp, qp = v->qp, qnext = v->qnext, qprev = v->qprev;
    int shigh = v->shigh, qhigh = v->qhigh;
    const int32_t og = (gain * VA_OUT_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        fs += dfs; tri += dtri;
        if (dpws) { pws += dpws; su = nr_recip19(pws); sd = nr_recip19(VA_ONE - pws); }
        fm += dfm; fq += dfq; pwq += dpwq; gq += dgq; gs += dgs;
        const int32_t ta = tri >> 8, na = 32767 - ta;                     /* triangle and notch amounts */
        /* the variable saw */
        int32_t ts = snext, nx = 0;
        sp += fs;
        if (!shigh && sp >= pws) {
            const int32_t step = nr_mulq15(nr_mulhi(su + sd, fs) << 7, ta);
            const int32_t notch = nr_mulq15(VA_ONE24 + VA_NOTCH - (pws >> 6), na);
            const int32_t t = va_frac(sp - pws, sprev - pws + fs);
            ts += nr_mulq15(notch, va_tb(t)); nx += nr_mulq15(notch, va_nb(t));
            ts -= nr_mulq15(step, va_itb(t)); nx -= nr_mulq15(step, va_inb(t));
            shigh = 1;
        } else if (sp >= VA_ONE) {
            sp -= VA_ONE;
            const int32_t step = nr_mulq15(nr_mulhi(su + sd, fs) << 7, ta);
            const int32_t notch = nr_mulq15(VA_ONE24 + VA_NOTCH, na);
            const int32_t t = va_frac(sp, fs);
            ts -= nr_mulq15(notch, va_tb(t)); nx -= nr_mulq15(notch, va_nb(t));
            ts += nr_mulq15(step, va_itb(t)); nx += nr_mulq15(step, va_inb(t));
            shigh = 0;
        }
        {
            const int up = sp < pws;
            const int32_t ns = up ? sp >> 6 : VA_ONE24 + VA_NOTCH;
            const int32_t tr = up ? nr_mulhi(sp, su) << 7 : VA_ONE24 - (nr_mulhi(sp - pws, sd) << 7);
            nx += nr_mulq15(ns, na) + nr_mulq15(tr, ta);
        }
        sprev = pws;
        snext = nx;
        const int32_t saw = nr_mulq15(2 * ts - VA_ONE24, 27307);         /* (2 s - 1) / 1.2 */
        /* the synced square (variable shape at full square) */
        int32_t qs = qnext, qx = 0, rt = 0;
        int reset = 0, during = 0;
        mp += fm;
        if (mp >= VA_ONE) {
            mp -= VA_ONE;
            rt = va_frac(mp, fm);
            int32_t at = qp + nr_mulq15(fq, va_g(32768 - rt));
            reset = 1;
            if (at >= VA_ONE) { at -= VA_ONE; during = 1; }
            if (!qhigh && at >= pwq) during = 1;
            if (at >= pwq) { qs -= va_tb(rt) << 9; qx -= va_nb(rt) << 9; }
        }
        qp += fq;
        while (during || !reset) {
            if (!qhigh) {
                if (qp < pwq) break;
                const int32_t t = va_frac(qp - pwq, qprev - pwq + fq);
                qs += va_tb(t) << 9; qx += va_nb(t) << 9;
                qhigh = 1;
            }
            if (qp < VA_ONE) break;
            qp -= VA_ONE;
            const int32_t t = va_frac(qp, fq);
            qs -= va_tb(t) << 9; qx -= va_nb(t) << 9;
            qhigh = 0;
        }
        if (reset) { qp = nr_mulq15(fq, va_g(rt)); qhigh = 0; }
        if (qp >= pwq) qx += VA_ONE24;
        qprev = pwq;
        qnext = qx;
        const int32_t sq = 2 * qs - VA_ONE24;
        /* the mix */
        const int32_t y = nr_mulq15(saw, gs >> 8) + nr_mulq15(sq, gq >> 8);
        out[j] = (int16_t)nr_clamp((nr_clamp(y >> 9, -65536, 65535) * og) >> 15, -32768, 32767);
    }
    v->fs = k->fs; v->pws = k->pws; v->tri = k->tri;
    v->fm = k->fm; v->fq = k->fq; v->pwq = k->pwq; v->gq = k->gq; v->gs = k->gs;
    v->sp = sp; v->snext = snext; v->sprev = sprev; v->mp = mp; v->qp = qp; v->qnext = qnext; v->qprev = qprev;
    v->shigh = (uint8_t)shigh; v->qhigh = (uint8_t)qhigh;
}
#endif
