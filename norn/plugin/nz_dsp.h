/* Norn's filtered noise: Plaits' noise engine (plaits/dsp/engine/noise_engine.cc, plaits/dsp/noise/clocked_noise.h,
 * stmlib's Svf and Limiter; Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. OUT
 * (nz_render): clocked noise through a state-variable filter at the note, morphing low-pass -> band-pass -> high-pass,
 * then Plaits' limiter. Plaits' AUX (nz_knobs_make_aux, nz_render_aux): two band-passes, one at the note and one an
 * interval away (harmonics: two octaves below to two above), each on its own clocked noise, the second's clock moved
 * by the same interval; then the limiter. AUX runs at 44.1 kHz (near Plaits' own 47.9 kHz) and goes up to 88.2 kHz by
 * halfway points, as modal does: two noises and two filters a sample at 88.2 kHz cost 1.7 x a voice's budget. Its
 * clocks top out at 44.1 kHz (a new value every sample) and its filters at 0.49 of that.
 *   harmonics : the filter's response, low-pass (left) through band-pass (centre) to high-pass (right)
 *   timbre    : the noise's clock: slow stepped noise (left) to plain white noise (right); a note restarts the clock
 *   morph     : the resonance, Q 0.5 (left) to 512 (right): from a broad hiss to a whistling tone at the note
 *
 * Numbers: signals Q24, filter coefficients Q28, knobs and mix gains Q15, phases Q32. Changes from Plaits:
 *   1. 88.2 kHz, every frequency kept in hertz (the clock's top, 47.9 kHz, is Plaits' sample rate; above a quarter of
 *      that, white noise is crossfaded in as Plaits does);
 *   2. the filter's coefficients and input gain are worked out once a block (tan by its series, the gain by an integer
 *      square root) and ramped linearly across it; Plaits works them out every sample;
 *   3. the clock is a note's trigger (Plaits with TRIG patched: its range starts 2 octaves lower, at note -24) and its
 *      step's BLEP time uses one reciprocal a block;
 *   4. one noise generator a voice (stmlib's LCG), seeded by voice;
 *   5. the limiter's 1 / peak comes from a table (nr_recip24), and its rates are scaled to 88.2 kHz.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NZ_DSP_H
#define NZ_DSP_H
#include <stdint.h>
#include "nr_math.h"

#define NZ_BLOCK     128
#define NZ_OUT_GAIN  26214                /* the limiter's 0.8 (Plaits' out_gain -1: limiter at 1, then 0.8) */
#define NZ_CLOCK_MAX 2331180665u          /* 47,872 Hz (Plaits' rate, its clock's top) at 88.2 kHz */
#define NZ_LIM_ATT   29481195             /* the limiter's attack, 0.05 a sample at 47.9 kHz, Q30 */
#define NZ_LIM_REL   11656                /* and release, 0.00002 */
#define NZ_LIM_ATT44 58152939             /* AUX, at 44.1 kHz: the same attack */
#define NZ_LIM_REL44 23312                /* and release */

typedef struct {
    uint32_t phase, rng;
    int32_t sample, next;                 /* the clocked noise's held value and the BLEP's tail, Q24 */
    int32_t s1, s2;                       /* the filter, Q24 */
    int32_t g, rg, h, gain;               /* last block's coefficients (Q28; gain Q24) */
    int32_t lpg, bpg, hpg, raw;           /* last block's mix gains and white-noise amount, Q15 */
    int32_t peak;                         /* the limiter, Q24 */
    uint8_t start;
    /* AUX: the second noise and its band-pass */
    uint32_t phase2;
    int32_t sample2, next2, t1, t2;
    int32_t g2, rg2, h2, raw2;
    int32_t last;                         /* the last 44.1 kHz sample, for the halfway points (Q15 << 8) */
} nz_voice;

typedef struct {                          /* worked out once a block */
    uint32_t clock;                       /* the clock's increment */
    int32_t recip;                        /* its BLEP time: t (Q15) = ((phase >> 16) * recip) >> 15 */
    int32_t raw;                          /* white noise amount, Q15 */
    int32_t g, rg, h, gain;               /* Q28; gain Q24 */
    int32_t lpg, bpg, hpg;                /* Q15; hpg <= 0 (Plaits' sign) */
    /* AUX (nz_knobs_make_aux): the second noise's clock and the second band-pass */
    uint32_t clock2;
    int32_t recip2, raw2, g2, rg2, h2;
} nz_knobs;

static inline void nz_voice_note(nz_voice *v) { v->start = 1; }

static inline void nz_knobs_make(nz_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    /* the clock: MIDI note -24 .. 128 by timbre */
    uint32_t c = nr_note_inc((int32_t)(((int64_t)timbre * 152 * 256) >> 15) - 24 * 256);
    if (c > NZ_CLOCK_MAX) c = NZ_CLOCK_MAX;
    if (c < 1u << 16) c = 1u << 16;
    k->clock = c;
    k->recip = (int32_t)((1u << 30) / (c >> 16));
    k->raw = nr_clamp((int32_t)(((int64_t)c * 131072) / NZ_CLOCK_MAX) - 32768, 0, 32767);   /* 4 (f - 0.25), 0 .. 1 */
    /* the filter at the note: r = 1 / q, q = 0.5 x 2^(10 morph) */
    if (inc0 > 1073741824u) inc0 = 1073741824u;
    const int32_t g = nr_tan28(inc0), r = nr_exp2n(morph * 20) >> 1;          /* r = 2 x 2^(-10 morph), Q28 */
    k->g = g;
    k->rg = r + g;
    k->h = (int32_t)(((int64_t)1 << 56) / ((1 << 28) + nr_mul28(r, g) + nr_mul28(g, g)));
    /* the input gain 1 / sqrt((0.5 + q) x 40 f0), f0 a fraction of Plaits' 47.9 kHz */
    const int64_t a = ((int64_t)inc0 * 75465) >> 10;                            /* 40 f0, Q32 */
    const int64_t b = (((int64_t)1 << 44) / r) + 32768;                         /* 0.5 + q, Q16 */
    const uint32_t s = nr_isqrt64((uint64_t)(a * b));                           /* sqrt(Q48) = Q24 */
    const int64_t gain = ((int64_t)1 << 48) / (s ? s : 1);
    k->gain = (int32_t)(gain > (64 << 24) ? (64 << 24) : gain);
    /* the response: low-pass -> band-pass -> high-pass */
    const int32_t lin = 32767 - 2 * harm;                                       /* 1 - 2 mode */
    k->lpg = lin > 0 ? lin : 0;
    k->hpg = lin < 0 ? lin : 0;
    k->bpg = 32767 - 2 * (harm > 16384 ? harm - 16384 : 16384 - harm);
    if (k->bpg < 0) k->bpg = 0;
}

/* AUX's knobs, for 44.1 kHz: nz_knobs_make's gain and white-noise amount, the first clock and band-pass at that rate,
 * then the second band-pass at the note + (48 harmonics - 24) semitones (held at MIDI note 127, Plaits' top) and the
 * second clock, the first moved by the same interval */
static inline uint32_t nz_twice(uint32_t inc) { return inc >= 0x80000000u ? 0xFFFFFFFFu : inc * 2; }
static inline void nz_knobs_make_aux(nz_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    nz_knobs_make(k, harm, timbre, morph, inc0);
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    const int32_t s8 = ((harm * 48 * 256) >> 15) - 24 * 256;
    if (inc0 > 1073741824u) inc0 = 1073741824u;
    uint32_t f1 = nr_inc_semis(inc0, s8);
    const uint32_t top = nr_note_inc(127 * 256);
    if (f1 > top) f1 = top;
    int32_t tn = (int32_t)(((int64_t)timbre * 152 * 256) >> 15) - 24 * 256;
    if (tn > 127 * 256) tn = 127 * 256;
    uint32_t c = nr_inc_semis(nr_note_inc(tn), s8);
    if (c < 1u << 16) c = 1u << 16;
    k->raw2 = nr_clamp((int32_t)(((int64_t)c * 131072) / NZ_CLOCK_MAX) - 32768, 0, 32767);
    k->clock2 = nz_twice(c);
    k->recip2 = (int32_t)((1u << 30) / (k->clock2 >> 16));
    k->clock = nz_twice(k->clock);
    k->recip = (int32_t)((1u << 30) / (k->clock >> 16));
    const int32_t r = nr_exp2n(morph * 20) >> 1;
    int32_t g = nr_tan28(nz_twice(inc0));
    k->g = g;
    k->rg = r + g;
    k->h = (int32_t)(((int64_t)1 << 56) / ((1 << 28) + nr_mul28(r, g) + nr_mul28(g, g)));
    g = nr_tan28(nz_twice(f1));
    k->g2 = g;
    k->rg2 = r + g;
    k->h2 = (int32_t)(((int64_t)1 << 56) / ((1 << 28) + nr_mul28(r, g) + nr_mul28(g, g)));
}

/* n samples (n = NZ_BLOCK), gain Q15 (out_gain applied too) */
static inline void nz_render(nz_voice *v, const nz_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (v->start) {                                           /* a note: the clock steps at once (Plaits' sync) */
        v->start = 0;
        v->phase = 0xFFFFFFFFu;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
        v->g = k->g; v->rg = k->rg; v->h = k->h; v->gain = k->gain;
        v->lpg = k->lpg; v->bpg = k->bpg; v->hpg = k->hpg; v->raw = k->raw;
    }
    const int sh = 7;                                         /* ramps over 128 samples */
    const int32_t dg = (k->g - v->g) >> sh, drg = (k->rg - v->rg) >> sh, dh = (k->h - v->h) >> sh;
    const int32_t dga = (k->gain - v->gain) >> sh;
    const int32_t dl = (k->lpg - v->lpg) << 8 >> sh, db = (k->bpg - v->bpg) << 8 >> sh, dhp = (k->hpg - v->hpg) << 8 >> sh;
    const int32_t draw = (k->raw - v->raw) << 8 >> sh;
    int32_t g = v->g, rg = v->rg, h = v->h, ga = v->gain;
    int32_t lpg = v->lpg << 8, bpg = v->bpg << 8, hpg = v->hpg << 8, raw = v->raw << 8;
    int32_t s1 = v->s1, s2 = v->s2, sample = v->sample, next = v->next, peak = v->peak;
    uint32_t phase = v->phase, rng = v->rng;
    const int32_t og = (gain * NZ_OUT_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        g += dg; rg += drg; h += dh; ga += dga; lpg += dl; bpg += db; hpg += dhp; raw += draw;
        /* the clocked noise */
        const int32_t white = (int32_t)nr_rand(&rng) >> 7;   /* Q24, -1 .. 1 */
        int32_t this_s = next;
        next = 0;
        const uint32_t was = phase;
        phase += k->clock;
        if (__builtin_expect(phase < was, 0)) {              /* the clock ticked: a new value, its step band-limited */
            const int32_t t = (int32_t)(((phase >> 16) * (uint32_t)k->recip) >> 15);   /* Q15, how far past */
            const int32_t d = white - sample, u = 32768 - t;
            this_s += nr_mulq15(d, (t * t) >> 16);              /* + d t^2 / 2 */
            next -= nr_mulq15(d, (u * u) >> 16);                /* - d (1 - t)^2 / 2 */
            sample = white;
        }
        next += sample;
        const int32_t x = this_s + nr_mulq15(white - this_s, raw >> 8);
        const int32_t in = nr_mulhi(x, ga) << 8;
        /* the filter (stmlib's Svf, multimode low -> high) */
        const int32_t hp = nr_mul28(in - nr_mul28(rg, s1) - s2, h);
        const int32_t gh = nr_mul28(g, hp), bp = gh + s1;
        s1 = gh + bp;
        const int32_t gb = nr_mul28(g, bp), lp = gb + s2;
        s2 = gb + lp;
        const int32_t y = nr_mulq15(hp, hpg >> 8) + nr_mulq15(bp, bpg >> 8) + nr_mulq15(lp, lpg >> 8);
        /* the limiter */
        const int32_t a = y < 0 ? -y : y, e = a - peak;
        peak += nr_mul30(e, e > 0 ? NZ_LIM_ATT : NZ_LIM_REL);
        const int32_t lim = peak > 1 << 24 ? nr_mulhi(y, nr_recip24(peak)) << 8 : y;
        const int32_t o = (nr_clamp(lim >> 9, -65536, 65535) * og) >> 15;   /* past full scale: clipped */
        out[j] = (int16_t)nr_clamp(o, -32768, 32767);
    }
    v->g = k->g; v->rg = k->rg; v->h = k->h; v->gain = k->gain;
    v->lpg = k->lpg; v->bpg = k->bpg; v->hpg = k->hpg; v->raw = k->raw;
    v->s1 = s1; v->s2 = s2; v->sample = sample; v->next = next; v->peak = peak;
    v->phase = phase; v->rng = rng;
}

/* one clocked noise step (Plaits' ClockedNoise): the held value, its steps band-limited, white noise mixed in by raw */
static inline __attribute__((always_inline)) int32_t nz_clocked(uint32_t *phase, int32_t *sample, int32_t *next,
                                                                uint32_t clock, int32_t recip, int32_t white,
                                                                int32_t raw15)
{
    int32_t this_s = *next;
    *next = 0;
    const uint32_t was = *phase;
    *phase += clock;
    if (__builtin_expect(*phase < was, 0)) {
        const uint32_t q = (*phase >> 16) * (uint32_t)recip >> 15;
        const int32_t t = q > 32768u ? 32768 : (int32_t)q;
        const int32_t d = white - *sample, u = 32768 - t;
        this_s += nr_mulq15(d, (t * t) >> 16);
        *next -= nr_mulq15(d, (u * u) >> 16);
        *sample = white;
    }
    *next += *sample;
    return this_s + nr_mulq15(white - this_s, raw15);
}

/* Plaits' AUX: n samples (n = NZ_BLOCK; n / 2 are worked out) from nz_knobs_make_aux's knobs, gain Q15 (the limiter's
 * 0.8 applied too) */
static inline void nz_render_aux(nz_voice *v, const nz_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (v->start) {
        v->start = 0;
        v->phase = v->phase2 = 0xFFFFFFFFu;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
        v->g = k->g; v->rg = k->rg; v->h = k->h; v->gain = k->gain; v->raw = k->raw;
        v->g2 = k->g2; v->rg2 = k->rg2; v->h2 = k->h2; v->raw2 = k->raw2;
    }
    const int sh = 6;                                         /* ramps over 64 samples */
    const int32_t dg = (k->g - v->g) >> sh, drg = (k->rg - v->rg) >> sh, dh = (k->h - v->h) >> sh;
    const int32_t dg2 = (k->g2 - v->g2) >> sh, drg2 = (k->rg2 - v->rg2) >> sh, dh2 = (k->h2 - v->h2) >> sh;
    const int32_t dga = (k->gain - v->gain) >> sh;
    const int32_t draw = (k->raw - v->raw) << 8 >> sh, draw2 = (k->raw2 - v->raw2) << 8 >> sh;
    int32_t g = v->g, rg = v->rg, h = v->h, g2 = v->g2, rg2 = v->rg2, h2 = v->h2, ga = v->gain;
    int32_t raw = v->raw << 8, raw2 = v->raw2 << 8;
    int32_t s1 = v->s1, s2 = v->s2, t1 = v->t1, t2 = v->t2, peak = v->peak;
    int32_t sample = v->sample, next = v->next, sample2 = v->sample2, next2 = v->next2;
    uint32_t phase = v->phase, phase2 = v->phase2, rng = v->rng;
    const int32_t og = (gain * NZ_OUT_GAIN) >> 15;
    int32_t last = v->last;
    for (int j = 0; j < n / 2; j++) {
        g += dg; rg += drg; h += dh; g2 += dg2; rg2 += drg2; h2 += dh2; ga += dga; raw += draw; raw2 += draw2;
        const int32_t wa = (int32_t)nr_rand(&rng) >> 7, wb = (int32_t)nr_rand(&rng) >> 7;   /* Q24, -1 .. 1 */
        const int32_t xa = nz_clocked(&phase, &sample, &next, k->clock, k->recip, wa, raw >> 8);
        const int32_t xb = nz_clocked(&phase2, &sample2, &next2, k->clock2, k->recip2, wb, raw2 >> 8);
        /* the two band-passes (stmlib's Svf) */
        const int32_t hpa = nr_mul28((nr_mulhi(xa, ga) << 8) - nr_mul28(rg, s1) - s2, h);
        const int32_t gha = nr_mul28(g, hpa), bpa = gha + s1;
        s1 = gha + bpa;
        s2 = 2 * nr_mul28(g, bpa) + s2;
        const int32_t hpb = nr_mul28((nr_mulhi(xb, ga) << 8) - nr_mul28(rg2, t1) - t2, h2);
        const int32_t ghb = nr_mul28(g2, hpb), bpb = ghb + t1;
        t1 = ghb + bpb;
        t2 = 2 * nr_mul28(g2, bpb) + t2;
        const int32_t y = bpa + bpb;
        /* the limiter */
        const int32_t a = y < 0 ? -y : y, e = a - peak;
        peak += nr_mul30(e, e > 0 ? NZ_LIM_ATT44 : NZ_LIM_REL44);
        const int32_t lim = peak > 1 << 24 ? nr_mulhi(y, nr_recip24(peak)) << 8 : y;
        const int32_t p = nr_clamp(lim >> 9, -65536, 65535) * og >> 7;      /* Q15 << 8 */
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->last = last;
    v->g = k->g; v->rg = k->rg; v->h = k->h; v->gain = k->gain; v->raw = k->raw;
    v->g2 = k->g2; v->rg2 = k->rg2; v->h2 = k->h2; v->raw2 = k->raw2;
    v->s1 = s1; v->s2 = s2; v->t1 = t1; v->t2 = t2; v->peak = peak;
    v->sample = sample; v->next = next; v->sample2 = sample2; v->next2 = next2;
    v->phase = phase; v->phase2 = phase2; v->rng = rng;
}
#endif
