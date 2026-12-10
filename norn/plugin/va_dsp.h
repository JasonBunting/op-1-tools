/* Norn's virtual analog: Plaits' virtual analog engine (plaits/dsp/engine/virtual_analog_engine.cc, VA_VARIANT 2, with
 * plaits/dsp/oscillator/variable_shape_oscillator.h, variable_saw_oscillator.h and stmlib's polyblep.h; Emilie Gillet,
 * MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. OUT (va_render): a hard-synced square and a variable
 * saw, mixed. Plaits' AUX (va_knobs_make_aux, va_render_aux, at the end): its "monster sync" pair.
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
#define VA_AUX_GAIN 26214                  /* and its aux_gain, 0.8 */
#define VA_FMAX44   291397584              /* AUX, at 44.1 kHz: the same top frequency, a sample (Q30) */

typedef struct { int32_t mp, sp, next, prev; uint8_t high; } va_osc;   /* AUX: one synced oscillator */

typedef struct {
    int32_t sp, snext, sprev;              /* the saw: phase, BLEP tail, last pw */
    int32_t mp, qp, qnext, qprev;          /* the synced square: master and slave phase, BLEP tail, last pw */
    int32_t fs, pws, tri;                  /* last block's saw frequency, pw, triangle amount (Q15) */
    int32_t fm, fq, pwq, gq, gs;           /* and the square's master and slave frequencies, pw; the mix (Q15) */
    uint8_t shigh, qhigh, start;
    /* AUX: the two synced oscillators, and last block's frequencies, pulse width and shape */
    va_osc xa, xb;
    int32_t xfm1, xfq1, xfm2, xfq2, xpw, xshape;
    int32_t xlast;                         /* the last 44.1 kHz sample, for the halfway points (Q15 << 8) */
} va_voice;

typedef struct {
    int32_t fs, pws, tri, fm, fq, pwq, gq, gs;
    int32_t xfm1, xfq1, xfm2, xfq2, xpw, xshape;   /* AUX (va_knobs_make_aux) */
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

/* ---- Plaits' AUX: "monster sync" ----
 * Two of Plaits' variable-shape oscillators, each hard-synced: one restarted by the note, the other by the note
 * detuned by harmonics (OUT's saw interval); both run up to 4 octaves above their masters by timbre. The output is half
 * their difference: at unison (harmonics centre) with the same phases they cancel, and any interval beats.
 *   harmonics : the second pair's interval from the note (as OUT's saw)
 *   timbre    : the sync sweep, timbre^2 x 4 octaves
 *   morph     : the wave: triangle (left) through saw (a third) to a square narrowing to a pulse (right)
 * Numbers as above. Changes from Plaits, besides OUT's: it runs at 44.1 kHz (near Plaits' own 47.9 kHz; two synced
 * oscillators a sample at 88.2 kHz cost up to 2.4 x a voice's budget); the two oscillators share one pulse width,
 * held off its edges by the faster of the two (Plaits holds each by its own; they differ only near the top of the sync
 * sweep); and a BLEP's time comes from the frequency's reciprocal, made once a block, unless the frequency moved over
 * 3 % in that block (then it is divided, as OUT's).
 * A fresh voice starts the second pair a quarter cycle ahead (va_voice_aux_init), as Plaits' Init does: without it,
 * unison would cancel to silence. */
static inline void va_voice_aux_init(va_voice *v) { v->xb.mp = VA_ONE / 4; }   /* on a zeroed voice */

static inline int32_t va_fclamp44(uint32_t f) { return f > VA_FMAX44 ? VA_FMAX44 : (int32_t)f; }
static inline void va_knobs_make_aux(va_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    const int32_t sync8 = (((timbre * timbre) >> 15) * 48 * 256) >> 15;   /* timbre^2 x 48 semitones */
    const int32_t det8 = va_detune(harm);
    k->xfm1 = va_fclamp44(inc0 >> 1);                                    /* a 44.1 kHz sample, Q30 */
    k->xfq1 = va_fclamp44(nr_inc_semis(inc0, sync8) >> 1);
    k->xfm2 = va_fclamp44(nr_inc_semis(inc0, det8) >> 1);
    k->xfq2 = va_fclamp44(nr_inc_semis(inc0, det8 + sync8) >> 1);
    k->xshape = nr_clamp((morph * 3) >> 1, 0, 32767);                    /* 1.5 morph, 0 .. 1 */
    /* pw 0.5 + 1.46 (morph - 0.66), 0.5 .. 0.995 */
    const int32_t pw = nr_clamp(VA_ONE / 2 + (int32_t)(((int64_t)(morph - 21626) * 1567663063) >> 15),
                                VA_ONE / 2, 1068373115);
    const int32_t ff = k->xfq1 > k->xfq2 ? k->xfq1 : k->xfq2;
    if (ff >= VA_FMAX44) k->xpw = VA_ONE / 2;
    else { const int32_t lo = nr_mulhi(ff, VA_PWK) << 2; k->xpw = nr_clamp(pw, lo, VA_ONE - lo); }   /* 2 f at 47.9 kHz */
}

/* one sample of a synced VariableShapeOscillator (Q24, 0 .. 1; the output is 2 x - 1): fm, fs the master's and its own
 * frequency, su, sd the slopes 1 / pw and 1 / (1 - pw) (Q19), ta, qa the triangle and square amounts (Q15) */
static inline int32_t va_naive(int32_t p, int32_t pw, int32_t su, int32_t sd, int32_t ta, int32_t qa)
{
    int32_t s = p >> 6;
    if (qa) s += nr_mulq15((p < pw ? 0 : VA_ONE24) - s, va_g(qa));      /* only one of the two is ever on */
    if (ta) {
        const int32_t tri = p < pw ? nr_mulhi(p, su) << 7 : VA_ONE24 - (nr_mulhi(p - pw, sd) << 7);
        s += nr_mulq15(tri - s, va_g(ta));
    }
    return s;
}
/* a BLEP's time without its division: a frequency's reciprocal, made once a block (va_rcp), times num. r 0: divide.
 * den >> sh is 15 bits, r = 2^30 / it (16 bits), so (num >> sh) r fits 32 bits with num up to 2 den. */
typedef struct { uint32_t r; int sh; } va_rc;
static inline va_rc va_rcp(int32_t f, int32_t was)
{
    va_rc c = { 0, 0 };
    const int32_t d = f > was ? f - was : was - f;
    if (f < 1 << 10 || d > f >> 5) return c;             /* moved over 3 % this block (or next to 0): the division */
    while (f >> c.sh >= 1 << 15) c.sh++;
    c.r = (1u << 30) / (uint32_t)(f >> c.sh);
    return c;
}
static inline __attribute__((always_inline)) int32_t va_fr(int32_t num, int32_t den, va_rc c)
{
    if (!c.r) return va_frac(num, den);
    if (num <= 0) return 0;
    if (num >= den) return 32768;                        /* keeps the product inside 32 bits */
    const uint32_t t = ((uint32_t)(num >> c.sh) * c.r) >> 15;
    return t > 32768u ? 32768 : (int32_t)t;
}
/* cm, cs: va_rcp of the master's and its own frequency */
static inline __attribute__((always_inline)) int32_t va_vso(va_osc *o, int32_t fm, int32_t fs, int32_t pw,
                                                            int32_t su, int32_t sd, int32_t ta, int32_t qa,
                                                            va_rc cm, va_rc cs)
{
    int32_t ts = o->next, nx = 0, rt = 0, sp = o->sp;
    int reset = 0, during = 0, high = o->high;
    o->mp += fm;
    if (o->mp >= VA_ONE) {
        o->mp -= VA_ONE;
        rt = va_fr(o->mp, fm, cm);
        int32_t at = sp + nr_mulq15(fs, va_g(32768 - rt));
        reset = 1;
        if (at >= VA_ONE) { at -= VA_ONE; during = 1; }
        if (!high && at >= pw) during = 1;
        const int32_t val = va_naive(at, pw, su, sd, ta, qa);
        ts -= nr_mulq15(val, va_tb(rt)); nx -= nr_mulq15(val, va_nb(rt));
    }
    sp += fs;
    while (during || !reset) {
        if (!high) {
            if (sp < pw) break;
            const int32_t t = o->prev == pw ? va_fr(sp - pw, fs, cs) : va_frac(sp - pw, o->prev - pw + fs);
            if (qa) { ts += (va_tb(t) * qa) >> 6; nx += (va_nb(t) * qa) >> 6; }
            if (ta) {
                const int32_t step = nr_mulq15(nr_mulhi(su + sd, fs) << 7, va_g(ta));
                ts -= nr_mulq15(step, va_itb(t)); nx -= nr_mulq15(step, va_inb(t));
            }
            high = 1;
        }
        if (sp < VA_ONE) break;
        sp -= VA_ONE;
        const int32_t t = va_fr(sp, fs, cs);
        ts -= (va_tb(t) * (32768 - ta)) >> 6; nx -= (va_nb(t) * (32768 - ta)) >> 6;
        if (ta) {
            const int32_t step = nr_mulq15(nr_mulhi(su + sd, fs) << 7, va_g(ta));
            ts += nr_mulq15(step, va_itb(t)); nx += nr_mulq15(step, va_inb(t));
        }
        high = 0;
    }
    if (reset) { sp = nr_mulq15(fs, va_g(rt)); high = 0; }
    nx += va_naive(sp, pw, su, sd, ta, qa);
    o->prev = pw; o->next = nx; o->sp = sp; o->high = (uint8_t)high;
    return ts;
}

/* n samples (n = VA_BLOCK; n / 2 are worked out, at 44.1 kHz, then up to 88.2 kHz by halfway points as modal does)
 * from va_knobs_make_aux's knobs, gain Q15 (aux_gain applied too) */
static inline void va_render_aux(va_voice *v, const va_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (!v->start) {
        v->start = 1;
        v->xa.prev = v->xb.prev = k->xpw;
        v->xfm1 = k->xfm1; v->xfq1 = k->xfq1; v->xfm2 = k->xfm2; v->xfq2 = k->xfq2; v->xpw = k->xpw;
        v->xshape = k->xshape;
    }
    const int sh = 6;
    const int32_t dm1 = (k->xfm1 - v->xfm1) >> sh, dq1 = (k->xfq1 - v->xfq1) >> sh;
    const int32_t dm2 = (k->xfm2 - v->xfm2) >> sh, dq2 = (k->xfq2 - v->xfq2) >> sh;
    const int32_t dpw = (k->xpw - v->xpw) >> sh, dshape = ((k->xshape - v->xshape) << 8) >> sh;
    int32_t m1 = v->xfm1, q1 = v->xfq1, m2 = v->xfm2, q2 = v->xfq2, pw = v->xpw, shape = v->xshape << 8;
    int32_t su = nr_recip19(pw), sd = nr_recip19(VA_ONE - pw);
    const int32_t og = (gain * VA_AUX_GAIN) >> 15;
    const va_rc cm1 = va_rcp(k->xfm1, v->xfm1), cq1 = va_rcp(k->xfq1, v->xfq1);
    const va_rc cm2 = va_rcp(k->xfm2, v->xfm2), cq2 = va_rcp(k->xfq2, v->xfq2);
    int32_t last = v->xlast;
    for (int j = 0; j < n / 2; j++) {
        m1 += dm1; q1 += dq1; m2 += dm2; q2 += dq2; shape += dshape;
        if (dpw) { pw += dpw; su = nr_recip19(pw); sd = nr_recip19(VA_ONE - pw); }
        const int32_t s15 = shape >> 8;
        const int32_t ta = nr_clamp(32768 - 2 * s15, 0, 32768), qa = nr_clamp(2 * s15 - 32768, 0, 32768);
        const int32_t a = va_vso(&v->xa, m1, q1, pw, su, sd, ta, qa, cm1, cq1);
        const int32_t b = va_vso(&v->xb, m2, q2, pw, su, sd, ta, qa, cm2, cq2);
        const int32_t y = b - a;                                         /* ((2 b - 1) - (2 a - 1)) / 2 */
        const int32_t p = nr_clamp(y >> 9, -65536, 65535) * og >> 7;     /* Q15 << 8 */
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->xlast = last;
    v->xfm1 = k->xfm1; v->xfq1 = k->xfq1; v->xfm2 = k->xfm2; v->xfq2 = k->xfq2; v->xpw = k->xpw; v->xshape = k->xshape;
}
#endif
