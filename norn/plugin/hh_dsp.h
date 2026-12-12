/* Norn's hi-hat: Plaits' hi-hat engine (plaits/dsp/engine/hi_hat_engine.cc with plaits/dsp/drums/hi_hat.h,
 * plaits/dsp/oscillator/oscillator.h and stmlib's Svf and polyblep.h; Emilie Gillet, MIT; see NOTICE) in integers for
 * the OP-1's 88.2 kHz voices. OUT (hh_render): the 808's hat, six square waves at fixed odd ratios of twice the note
 * summed into a metallic buzz, through a resonant band-pass, a lopsided ("swing") amplifier under one falling envelope,
 * and a high-pass. Plaits' AUX (hh_knobs_make_aux, hh_render_aux): its second hat, three pairs of a square times a saw
 * (ring modulation) at fixed pitches that the note only pulls down a little, through a plain band-pass, a clean
 * amplifier under a two-stage envelope (it holds, then is cut), and the same high-pass. Each note strikes it; it rings
 * out on its own, under T2's envelope, and once it has died away the voice costs nothing until the next note.
 *   harmonics : noise: the metal alone (left) to clocked noise alone (right); the noise's clock follows the note
 *   timbre    : the tone: both filters from 150 Hz (left) to 9.6 kHz (right); on OUT the band-pass also rings more
 *   morph     : the decay: a tick (left) to an open hat (right)
 *
 * The hat is worked out at Plaits' own rate, 47,872 Hz (69 or 70 samples a 128-sample block), and brought up to
 * 88.2 kHz by straight lines between those samples. A hat is nearly all treble, and much of Plaits' sound up there
 * is its rate: the plain squares' aliasing, the filters bending towards its 23.9 kHz top, the oscillators' edges. At
 * that rate the sums below are Plaits' own, number for number, and the block costs 0.54 of what 88.2 kHz would (which
 * was the budget for OUT and 1.2 x it for AUX). The straight lines alone would lose treble (1.3 dB at 10 kHz, 3.4 dB
 * at 16 kHz), so each sample first gains a quarter of its step from the last (y + (y - y') / 4): together they are
 * within 0.5 dB of flat to 16 kHz (measured with sines: +0.2 dB at 5 kHz, +0.4 dB at 10 kHz, -0.4 dB at 16 kHz,
 * -2.0 dB at 20 kHz), and what the lines leave above Plaits' top (its images) folds back under 20 kHz 50 dB below a
 * 5 kHz sound, 37 dB below a 10 kHz one and 28 dB below a 16 kHz one.
 *
 * Numbers: signals and filter states Q24 (OUT's band-pass, Q up to 6, has been seen to 3.1; 2^31 is 128), envelopes
 * Q30 (up to 1.72), filter coefficients as 16-bit factors (g and h Q15, 1 / Q + g Q14) of 32-bit signals, phases Q32
 * (OUT's squares) and Q30 (AUX's oscillators), BLEP times Q15. Changes from Plaits:
 *   1. the rate, as above: Plaits' samples, then lines up to 88.2 kHz with the treble lift;
 *   2. the filters' tan is the series (nr_tan28) where Plaits uses its fit; their coefficients, the noise amount and
 *      the decay are worked out once a block (1.45 ms; Plaits: 0.25 ms), and the coefficients and the noise amount
 *      move to their new values in four steps over the block's first 64 samples; the oscillators' pitches step once a
 *      block (Plaits ramps them);
 *   3. the envelope's fall is taken from its top 16 bits, and it loses one more step of 2^-30 a sample, so that it
 *      reaches 0;
 *   4. the swing amplifier's division, the filters' 1 / Q, 1 / (1 + g / Q + g^2) and 1 / (1 + g), and AUX's BLEP
 *      times take their reciprocals from a table (nr_recip24); the high-pass (Q 0.5) is worked as two one-poles, the
 *      same filter;
 *   5. the accent is Plaits' with nothing patched to LEVEL, 0.8 (velocity sets the level, as in every Norn model);
 *   6. a hat that has died away (its envelope under 2^-15, 90 dB down, and a block of output within one step of 0,
 *      or half a second after that) stops: the voice writes zeros and its oscillators wait. Its band-pass keeps its
 *      state, as Plaits' (fed all the time) is always ringing when the next strike comes; only the very first strike
 *      after the model is chosen finds it at rest, which softens that strike's first milliseconds at dark tones
 *      (6 ms at the darkest).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef HH_DSP_H
#define HH_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "va_dsp.h"                        /* the BLEPs: va_tb, va_nb */

#define HH_BLOCK     128
#define HH_CORE      72                    /* Plaits' samples a block, at most (70 at 128) */
#define HH_ONE       (1 << 24)
#define HH_TICK      2331180665u           /* Plaits' sample clock a sample here: 47,872.34 / 88,200 (Q32) */
#define HH_SQ_MAX    2143188681u           /* a square's top, Plaits' 0.499 of its rate (Q32) */
#define HH_CUT_BASE  13421773u             /* the filters at tone 0: Plaits' 150 / 48000 (Q32) */
#define HH_CUT_MAX   1073741824u           /* held to a quarter of the rate (tone 1 is 0.2) */
#define HH_X_ENV     12884902              /* the envelope's fall a sample at decay 0, Plaits' 0.003 (Q32) */
#define HH_X_CUT     10737418              /* AUX's second stage, Plaits' 0.0025 */
#define HH_ENV0      1846835937            /* a strike: 2 (0.3 + 0.7 accent) at decay 0, Q30 */
#define HH_ENVD      14090                 /* less 0.5 (0.3 + 0.7 accent) x decay (Q30 a Q15 step) */
#define HH_OUT_GAIN  26214                 /* Plaits' out_gain and aux_gain for this model, 0.8 (Q15) */
#define HH_TAIL      345                   /* blocks after the envelope's end before a hat is stopped anyway: 0.5 s */

typedef struct {
    uint32_t ph[6];                        /* OUT: the squares' phases, Q32. AUX: the oscillators', Q30 */
    int32_t next[6];                       /* AUX: the BLEP tails, Q15 */
    uint32_t tick;                         /* Plaits' sample clock, Q32 */
    uint32_t clock, rng;                   /* the noise's clock (Q32) and source */
    int32_t noise;                         /* its held sample, Q24 */
    int32_t env;                           /* Q30 */
    int32_t b1, b2, h1, h2;                /* the band-pass's states and the high-pass's two, Q24 */
    int32_t g, rgb, hb, gh, n2;            /* last block's coefficients and noise amount */
    int32_t hl;                            /* the high-pass's last output, for the treble lift, Q24 */
    int32_t ya, yb;                        /* the last two of Plaits' samples, as output (the line between them) */
    uint16_t tail;
    uint8_t high, trig, start, idle;       /* high: AUX's squares, a bit each */
} hh_voice;

typedef struct {
    uint32_t inc[6];                       /* OUT: the squares' increments, Q32. AUX: the oscillators', Q30 */
    int32_t rcp[6];                        /* AUX: 1 / (2 x the increment << sh), Q30, for the BLEP times */
    uint8_t sh[6];
    uint32_t nf;                           /* the noise clock, Q32 */
    int32_t n2;                            /* noise amount, Q15 */
    int32_t g;                             /* the filters' g, tan(pi f), Q31 */
    int32_t rgb, hb;                       /* the band-pass: 1 / Q + g (Q28), 1 / (1 + g / Q + g^2) (Q30) */
    int32_t gh;                            /* the high-pass's two one-poles: g / (1 + g), Q30 */
    int32_t xm, cm, xs;                    /* the envelope's fall a sample (AUX's second stage: cm): x 2^-xs, of env >> 16 */
    int32_t env0;                          /* a strike's height, Q30 */
} hh_knobs;

static inline void hh_voice_note(hh_voice *v) { v->trig = 1; }

/* a x c >> 15 and >> 14 for a factor c that fits 16 bits (Q15 below 1, Q14 below 2): two 16 x 16 multiplies */
static inline __attribute__((always_inline)) int32_t hh_m15(int32_t a, int32_t c)
{
    const int16_t ah = (int16_t)(a >> 16), al = (int16_t)((uint32_t)(a & 0xFFFF) >> 1), cc = (int16_t)c;
    return (int32_t)ah * cc * 2 + (((int32_t)al * cc) >> 14);
}
static inline __attribute__((always_inline)) int32_t hh_m14(int32_t a, int32_t c)
{
    const int16_t ah = (int16_t)(a >> 16), al = (int16_t)((uint32_t)(a & 0xFFFF) >> 1), cc = (int16_t)c;
    return (int32_t)ah * cc * 4 + (((int32_t)al * cc) >> 13);
}

/* what both hats share: the filters (resonant: OUT's band-pass, Q 3 + 3 tone; AUX's has Q 1), noise and envelope.
 * inc0: the note's increment at 88.2 kHz */
static inline void hh_knobs_common_(hh_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0, int resonant)
{
    /* the filters: 150 Hz x 2^(6 tone) */
    uint32_t fc = nr_inc_semis(HH_CUT_BASE, (timbre * 72 * 256) >> 15);
    if (fc > HH_CUT_MAX) fc = HH_CUT_MAX;
    const int32_t g = nr_clamp(nr_tan28(fc), 1 << 16, 250 << 20);       /* Q28: 0.0098 .. 0.727, held under 0.98 */
    const int32_t r = resonant ? nr_recip24(3 * HH_ONE + 3 * (timbre << 9)) << 4 : 1 << 28;
    k->g = g << 3;
    k->rgb = r + g;
    k->hb = nr_recip24(HH_ONE + (nr_mul28(k->rgb, g) >> 4) + 1) << 6;   /* + 1: under 1.0, so 15 bits hold it */
    k->gh = nr_mulhi(g << 3, nr_recip24(HH_ONE + (g >> 4) + 1) << 6) << 1;
    /* the noise: its amount, noisiness^2, and its clock, the note x (16 + 16 (1 - noisiness^2)), to half the rate */
    k->n2 = (harm * harm) >> 15;
    const uint64_t f0 = ((uint64_t)inc0 * 120744) >> 16;                /* the note a Plaits sample (x 1.8424), Q32 */
    const uint64_t nf = (f0 * (uint32_t)(32 * 32768 - 16 * k->n2)) >> 15;
    k->nf = nf > 0x80000000u ? 0x80000000u : (uint32_t)nf;
    /* the envelope: 1 - 0.003 x 2^(-7 decay) a sample; AUX's cut 1 - 0.0025 x 2^(-3 decay). As 15-bit numbers
     * under one shift (the cut is the larger of the two from decay 0.07 up) */
    const int32_t xe = (int32_t)(((int64_t)HH_X_ENV * nr_exp2n(morph * 14)) >> 30);
    const int32_t xc = (int32_t)(((int64_t)HH_X_CUT * nr_exp2n(morph * 6)) >> 30);
    int e = 0;
    while (((xe > xc ? xe : xc) >> e) > 32767) e++;
    k->xm = xe >> e; k->cm = xc >> e; k->xs = 16 - e;
    k->env0 = HH_ENV0 - HH_ENVD * morph;
}

/* OUT's knobs: the six squares at 2 x the note x Plaits' ratios (414 Hz nominal: 1, 1.304, 1.466, 1.787, 1.932, 2.536) */
static inline void hh_knobs_make(hh_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    static const uint32_t ratio[6] = { 241487, 314899, 354020, 431537, 466553, 612411 };   /* 2 x 1.8424 x, Q16 */
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    for (int i = 0; i < 6; i++) {
        const uint64_t f = ((uint64_t)inc0 * ratio[i]) >> 16;
        k->inc[i] = f > HH_SQ_MAX ? HH_SQ_MAX : (uint32_t)f;
    }
    hh_knobs_common_(k, harm, timbre, morph, inc0, 1);
}

/* AUX's knobs: squares at 200, 510 and 730 Hz times saws at 7530, 8075 and 10500 Hz, all x f / (0.01 + f) for
 * f = twice the note in Plaits' units (0.85 at middle C, 0.21 three octaves down) */
static inline void hh_knobs_make_aux(hh_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    static const uint32_t hz[6] = { 4473924, 168443249, 11408507, 180634692, 16329824, 234881024 };   /* / 48000, Q30 */
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    uint64_t fp = ((uint64_t)inc0 * 241487) >> 16;                       /* 2 x the note a Plaits sample, Q32 */
    if (fp > 0x7FFFFFFFu) fp = 0x7FFFFFFFu;
    const uint32_t a = (uint32_t)fp >> 12;                               /* Q20 */
    const uint32_t ratio = (a << 13) / (a + 10486);                      /* f / (0.01 + f), Q13 */
    for (int i = 0; i < 6; i++) {
        uint32_t f = (uint32_t)(((uint64_t)hz[i] * ratio) >> 13);
        if (f < 1024) f = 1024;                                          /* (Plaits' own floor is 1e-6 of its rate) */
        int sh = 0;
        while ((f << sh) < 1u << 29) sh++;
        k->inc[i] = f;
        k->sh[i] = (uint8_t)sh;
        k->rcp[i] = nr_recip24((int32_t)((f << sh) >> 5)) << 6;
    }
    hh_knobs_common_(k, harm, timbre, morph, inc0, 0);
}

/* a block's start: a strike, and whether the hat is stopped (then out is zeros, and -1 comes back); else how many of
 * Plaits' samples fall in these n */
static inline int hh_begin_(hh_voice *v, const hh_knobs *k, int n, int16_t *out)
{
    if (v->trig) {
        v->trig = 0;
        v->env = k->env0;
        v->tail = 0;
        if (v->idle) { v->idle = 0; v->start = 0; }
    }
    if (v->idle || n > HH_BLOCK) { for (int j = 0; j < n; j++) out[j] = 0; return -1; }
    if (!v->start) {                                     /* first block: no glide in */
        v->start = 1;
        v->g = k->g; v->rgb = k->rgb; v->hb = k->hb; v->gh = k->gh; v->n2 = k->n2;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    }
    return (int)(((uint64_t)v->tick + (uint64_t)(uint32_t)n * HH_TICK) >> 32);
}

/* buf (m samples, Q24) through the band-pass, then mixed with the clocked noise. The coefficients reach their new
 * values in four steps, 16 samples apart */
static inline void hh_band_noise_(hh_voice *v, const hh_knobs *k, int32_t *buf, int m)
{
    const int32_t dg = (k->g - v->g) >> 2, drgb = (k->rgb - v->rgb) >> 2, dhb = (k->hb - v->hb) >> 2;
    const int32_t dn2 = (k->n2 - v->n2) >> 2;
    int32_t g = v->g, rgb = v->rgb, hb = v->hb, n2 = v->n2;
    int32_t b1 = v->b1, b2 = v->b2, noise = v->noise;
    uint32_t clock = v->clock, rng = v->rng;
    const uint32_t nf = k->nf;
    for (int c = 0; c < m; c += 16) {
        if (c < 64) { g += dg; rgb += drgb; hb += dhb; n2 += dn2; }
        const int32_t gq = g >> 16, rq = rgb >> 14, hq = hb >> 15, nq = n2;
        const int e = c + 16 < m ? c + 16 : m;
        for (int j = c; j < e; j++) {
            const int32_t hp = hh_m15(buf[j] - hh_m14(b1, rq) - b2, hq);
            const int32_t gh = hh_m15(hp, gq), bp = gh + b1;
            b1 = gh + bp;
            b2 += 2 * hh_m15(bp, gq);
            const uint32_t cl = clock + nf;
            if (cl < clock) noise = (int32_t)(nr_rand(&rng) >> 8) - HH_ONE / 2;
            clock = cl;
            buf[j] = bp + hh_m15(noise - bp, nq);
        }
    }
    v->g = k->g; v->rgb = k->rgb; v->hb = k->hb; v->n2 = k->n2;
    v->b1 = b1; v->b2 = b2; v->noise = noise; v->clock = clock; v->rng = rng;
}

/* buf (m of Plaits' samples) through the high-pass (Q 0.5: two one-poles), the treble lift and the gain; then up to
 * n samples at 88.2 kHz along the lines between them. Once the envelope is under 2^-15, the hat stops when a block
 * of its tail is within a step of silence. */
static inline void hh_high_out_(hh_voice *v, const hh_knobs *k, int32_t *buf, int m, int n, int32_t gain, int16_t *out)
{
    const int32_t dgh = (k->gh - v->gh) >> 2;
    int32_t gh = v->gh, h1 = v->h1, h2 = v->h2, hl = v->hl;
    const int32_t og = (gain * HH_OUT_GAIN) >> 15;
    int quiet = 1;
    for (int c = 0; c < m; c += 16) {
        if (c < 64) gh += dgh;
        const int32_t gq = gh >> 15;
        const int e = c + 16 < m ? c + 16 : m;
        for (int j = c; j < e; j++) {
            const int32_t x = buf[j];
            const int32_t v1 = hh_m15(x - h1, gq), l1 = v1 + h1;
            h1 = l1 + v1;
            const int32_t x1 = x - l1;
            const int32_t v2 = hh_m15(x1 - h2, gq), l2 = v2 + h2;
            h2 = l2 + v2;
            const int32_t hp = x1 - l2;
            const int32_t y = hp + ((hp - hl) >> 2);     /* the lift: the lines to 88.2 kHz take it back */
            hl = hp;
            const int32_t o = nr_clamp((nr_clamp((y + 256) >> 9, -65536, 65535) * og) >> 15, -32768, 32767);
            if (o > 1 || o < -1) quiet = 0;
            buf[j] = o;
        }
    }
    v->gh = k->gh; v->h1 = h1; v->h2 = h2; v->hl = hl;
    /* the lines: Plaits' clock counts on; when it turns over, the next of its samples is the line's new end */
    uint32_t tick = v->tick;
    int32_t ya = v->ya, yb = v->yb;
    const int32_t *p = buf;
    for (int j = 0; j < n; j++) {
        const uint32_t t = tick + HH_TICK;
        if (t < tick) { ya = yb; yb = *p++; }
        tick = t;
        out[j] = (int16_t)(ya + (((yb - ya) * (int32_t)(t >> 17)) >> 15));   /* between two 16-bit ends */
    }
    v->tick = tick; v->ya = ya; v->yb = yb;
    if (v->env >> 15) return;                            /* from 2^-15 down the hat is under a step of the output */
    if (quiet || ++v->tail > HH_TAIL) { v->idle = 1; v->env = 0; v->h1 = v->h2 = v->hl = v->ya = v->yb = 0; }
}

/* the envelope's step: env x the rate, from its top 16 bits (rounded), and one more so that it ends */
#define HH_FALL(env, m, s) ((env) -= (((((env) + 32768) >> 16) * (m)) >> (s)) + ((env) > 0))

/* OUT. n samples (n = HH_BLOCK), gain Q15 (out_gain applied too) */
static inline void hh_render(hh_voice *v, const hh_knobs *k, int n, int32_t gain, int16_t *out)
{
    const int m = hh_begin_(v, k, n, out);
    if (m < 0) return;
    int32_t buf[HH_CORE];
    {   /* the metal: how many of the six squares are high, 0.33 each, less 1 */
        uint32_t p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3], p4 = v->ph[4], p5 = v->ph[5];
        const uint32_t i0 = k->inc[0], i1 = k->inc[1], i2 = k->inc[2], i3 = k->inc[3], i4 = k->inc[4], i5 = k->inc[5];
        for (int j = 0; j < m; j++) {
            p0 += i0; p1 += i1; p2 += i2; p3 += i3; p4 += i4; p5 += i5;
            buf[j] = (int32_t)((p0 >> 31) + (p1 >> 31) + (p2 >> 31) + (p3 >> 31) + (p4 >> 31) + (p5 >> 31)) * 5536481 - HH_ONE;
        }
        v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3; v->ph[4] = p4; v->ph[5] = p5;
    }
    hh_band_noise_(v, k, buf, m);
    {   /* Plaits' SwingVCA: s = 4 x above 0, 0.1 x below; s / (1 + |s|), which is 1 - 1 / (1 + 4 x) above and
         * 10 / (10 - x) - 1 below; then (that + 0.1) x the envelope */
        int32_t env = v->env;
        const int32_t xm = k->xm, xs = k->xs;
        for (int j = 0; j < m; j++) {
            HH_FALL(env, xm, xs);
            const int32_t x = nr_clamp(buf[j], -24 * HH_ONE, 24 * HH_ONE);
            const int32_t s = x > 0 ? HH_ONE - nr_recip24(HH_ONE + 4 * x) : 10 * nr_recip24(10 * HH_ONE - x) - HH_ONE;
            buf[j] = hh_m14(s + 1677722, env >> 16);
        }
        v->env = env;
    }
    hh_high_out_(v, k, buf, m, n, gain, out);
}

/* a BLEP's time, Q15: a phase past its edge (Q30, under the increment) over the increment */
static inline __attribute__((always_inline)) int32_t hh_t_(int32_t p, int sh, int32_t rcp)
{
    return nr_clamp(nr_mulhi(p << sh, rcp) >> 12, 0, 32768);
}
/* Plaits' Oscillator: a square at half width times a saw, m samples, added to buf (Q24; the first pair sets it) */
static inline void hh_pair_(hh_voice *v, const hh_knobs *k, int i, int32_t *buf, int m)
{
    int32_t qp = (int32_t)v->ph[i], qn = v->next[i], sp = (int32_t)v->ph[i + 1], sn = v->next[i + 1];
    int high = v->high >> (i >> 1) & 1;
    const int32_t fq = (int32_t)k->inc[i], fs = (int32_t)k->inc[i + 1];
    for (int j = 0; j < m; j++) {
        int32_t th = qn, nx = 0;
        qp += fq;
        if (high ^ (qp >= 1 << 29)) {
            const int32_t t = hh_t_(qp - (1 << 29), k->sh[i], k->rcp[i]);
            th += va_tb(t); nx += va_nb(t);
            high = qp >= 1 << 29;
        }
        if (qp >= 1 << 30) {
            qp -= 1 << 30;
            const int32_t t = hh_t_(qp, k->sh[i], k->rcp[i]);
            th -= va_tb(t); nx -= va_nb(t);
            high = 0;
        }
        qn = nx + (qp < 1 << 29 ? 0 : 32768);
        const int32_t sq = th - 16384;                   /* half the square, Q15 */
        th = sn; nx = 0;
        sp += fs;
        if (sp >= 1 << 30) {
            sp -= 1 << 30;
            const int32_t t = hh_t_(sp, k->sh[i + 1], k->rcp[i + 1]);
            th -= va_tb(t); nx -= va_nb(t);
        }
        sn = nx + (sp >> 15);
        const int32_t y = (sq * (th - 16384)) >> 4;      /* square x saw, Q24 */
        buf[j] = i ? buf[j] + y : y;
    }
    v->ph[i] = (uint32_t)qp; v->next[i] = qn; v->ph[i + 1] = (uint32_t)sp; v->next[i + 1] = sn;
    v->high = (uint8_t)((v->high & ~(1 << (i >> 1))) | high << (i >> 1));
}

/* AUX. n samples (n = HH_BLOCK), gain Q15 (aux_gain, 0.8 as out_gain, applied too); k from hh_knobs_make_aux */
static inline void hh_render_aux(hh_voice *v, const hh_knobs *k, int n, int32_t gain, int16_t *out)
{
    const int m = hh_begin_(v, k, n, out);
    if (m < 0) return;
    int32_t buf[HH_CORE];
    hh_pair_(v, k, 0, buf, m);                           /* the metal: three squares, each times a saw */
    hh_pair_(v, k, 2, buf, m);
    hh_pair_(v, k, 4, buf, m);
    hh_band_noise_(v, k, buf, m);
    {   /* the envelope: held above 0.5, cut below; Plaits' LinearVCA */
        int32_t env = v->env;
        const int32_t xm = k->xm, cm = k->cm, xs = k->xs;
        for (int j = 0; j < m; j++) {
            HH_FALL(env, env > 1 << 29 ? xm : cm, xs);
            buf[j] = hh_m14(nr_clamp(buf[j], -24 * HH_ONE, 24 * HH_ONE), env >> 16);
        }
        v->env = env;
    }
    hh_high_out_(v, k, buf, m, n, gain, out);
}
#endif
