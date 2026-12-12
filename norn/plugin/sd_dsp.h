/* Norn's snare drum: Plaits' snare drum engine (plaits/dsp/engine/snare_drum_engine.cc with
 * plaits/dsp/drums/analog_snare_drum.h, synthetic_snare_drum.h and stmlib's Svf and OnePole; Emilie Gillet, MIT; see
 * NOTICE) in integers for the OP-1's 88.2 kHz voices. OUT (sd_render): the "analog" snare, an 808's: a pulse rings
 * five tuned resonators (the shell), beside a burst of noise through a band-pass (the snares). Plaits' AUX (sdx_*, at
 * the end): the "synthetic" snare, a 909's: two distorted sines swept down at the attack, and filtered noise under
 * its own held envelope. Each note strikes it; it rings out on its own, under T2's envelope.
 *   harmonics : the snares: all shell (left) to all noise (right); a snappier drum's noise also dies sooner
 *   timbre    : the shell's tone: the 808's two modes, dark to bright (left two thirds), then three more modes
 *               fading in above them (right third)
 *   morph     : the decay, of the shell's ring and of the noise: a tick (left) to a long ring (right)
 *
 * Numbers: signals Q24, gains Q10 .. Q15 (16-bit, so a product is one or two 16-bit multiplies; none in a sample loop
 * is a 64-bit one or a division), the noise's envelope Q29. The resonators' states are Q26 (the first: it holds +-32,
 * one strike reaching about 4; taken as +-4 by the mix, past where SoftClip is flat) and Q28 (the others: +-8, a
 * strike reaching 0.5), saturating. The sum into SoftClip stays under +-14; the mixed sample is kept in Q29, +-3.
 * The knob-side maths is md_dsp.h's md_h (a 15-bit mantissa and a power of two). Changes from Plaits:
 *   1. 88.2 kHz throughout, every frequency in hertz and every time in seconds: the pulse (1 ms, then a tail of the
 *      same area), its high-pass (the same area under a step: it acts as a differentiator on the shell) and the
 *      noise's envelope keep theirs; each filter sits where Plaits' fast tan puts it at 47.9 kHz (sd_gtab), with
 *      Plaits' Q. The noise is white to 44.1 kHz here and to 23.9 kHz there: its random part is scaled by
 *      sqrt(88200 / 47872) to the same level a hertz, its constant part (it is half-wave rectified) left as it is.
 *      Above about 8 kHz the band-pass's upper skirt is the analogue one, where Plaits' bends down to nothing at its
 *      23.9 kHz: the noise is a little brighter in the top octave (test/sd_ref.cc shows by how much);
 *   2. the accent is Plaits' with nothing patched to LEVEL, 0.8 (velocity sets the level, as in every Norn model);
 *      so the pulse is the same at every strike, and it and the excitations made from it are a table (sd_exc*,
 *      2.9 ms). A strike within 2.9 ms of the last starts the table again, where Plaits' pulse filter would carry on;
 *   3. the five resonators are md_dsp.h's (md_modes; md_modes.S on the OP-1), the same poles and response as Plaits'
 *      TPT band-pass with the decay on one coefficient (Plaits' longest rings need it to six figures). They are made
 *      when the note, the decay or the tone has moved;
 *   4. the three upper modes take their gains at their inputs (the same for a still knob: a turn of the tone changes
 *      them at the next strike, not during a ring) and are not run while the tone is in its left two thirds, where
 *      their gain is 0 (Plaits keeps them ringing unheard: turning the tone up into the right third during a ring
 *      brings them in at the next strike). The first two modes' gains, the snares' mix and the noise's level are
 *      ramped across the block (Plaits steps them every 12 samples);
 *   5. the noise's band-pass is the same TPT filter in three products (bp = g h (x - s2) + (1 - g h (r + g)) s1);
 *      SoftClip is a table (sd_clip, 97 points, interpolated);
 *   6. the noise's envelope is first-order in its rate with the second-order term added (under 0.1 % off) and loses
 *      one more step of 2^-29 a sample, so that it reaches 0; once it has, and the ring has fallen under 2 of the
 *      output's steps (-84 dB of full scale), the states are cleared and the voice costs almost nothing. Integer
 *      rounding can hold a mode ringing for ever at a level that grows with the note and the decay; under 3 times
 *      that level (sd_make_modes; sd_test.c prints how high it gets) the ring is run down over about 20 ms.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SD_DSP_H
#define SD_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "md_dsp.h"                        /* md_h, md_mode and md_modes */
#include "sd_tables.h"

#define SD_BLOCK     128
#define SD_ONE       (1 << 24)
#define SD_MODES     5
#define SD_EXC       2                     /* the strike's table, in blocks */
#define SD_NOISE_K   11119                 /* sqrt(88200 / 47872.34), Q13 */
#define SD_OUT_GAIN  26214                 /* Plaits' out_gain for this model, 0.8 (Q15) */
#define SD_AUX_GAIN  26214                 /* and its aux_gain, 0.8 */

typedef struct {
    md_mode mode[MD_MODES];                /* the first SD_MODES are the shell's (md_modes walks all 24) */
    int32_t nenv;                          /* the noise's envelope, Q29 */
    int32_t ns1, ns2;                      /* its band-pass, Q24 */
    uint32_t rng;
    int32_t g0, g1;                        /* last block's gains of the first two modes, Q27 */
    int32_t lim;                           /* the level the ring is run down under (Q24) */
    uint32_t kinc;                         /* the inputs the modes were made from */
    int16_t kt, km;
    int16_t mix, namp;                     /* last block's 1 - snappy (Q15) and 2 snappy (Q14) */
    uint8_t trig, start, made, pos, ring, nz, hi;
} sd_voice;

typedef struct {
    md_h f0;                               /* the note in Plaits' units (hz / 47872.34) */
    uint32_t inc;
    int32_t tone, decay;                   /* the knobs, Q15 */
    int32_t g0, g1;                        /* the first two modes' gains, Q27 */
    int32_t a[3];                          /* the upper three's, Q15 */
    int32_t leak, leak1, leak2;            /* the exciter's leak: Q15; x 0.026 and x 0.026 x the upper gains, Q17 */
    int32_t mix, namp;                     /* 1 - snappy (Q15) and 2 snappy (Q14) */
    int32_t nxm, nxs;                      /* the noise envelope's decay a sample: (env >> 15) nxm >> nxs */
    int32_t na, nc, ng;                    /* its band-pass: g h, g h (r + g), g, Q15 */
    int32_t hi;                            /* the upper three modes sound */
} sd_knobs;

static inline void sd_voice_note(sd_voice *v) { v->trig = 1; }

/* a x c >> 16 for a 16-bit c (|c| <= 32767): two multiplies, the last bit truncated */
static inline __attribute__((always_inline)) int32_t sd_m16(int32_t a, int32_t c)
{
    return (a >> 16) * c + (((int32_t)(a & 0xFFFF) * c) >> 16);
}
/* tan(pi fo) for f in Plaits' units up to 0.5, fo where Plaits' fast tan puts f, at 88.2 kHz (sd_gtab) */
static inline md_h sd_hg(md_h f)
{
    const int32_t x = md_hfix(f, 24);                      /* f x 512, Q15 */
    const int i = x >> 15, fr = (x >> 7) & 255;
    const int32_t w = sd_gtab[i] + (((sd_gtab[i + 1] - sd_gtab[i]) >> 8) * fr);
    return md_hmul(f, md_hnorm(w, -28));
}
/* a coefficient below 1 as Q15 */
static inline int32_t sd_q15(md_h a) { const int32_t x = md_hfix(a, 15); return x > 32767 ? 32767 : x; }
/* the note in Plaits' units: hz / 47872.34 = inc x 88200 / 47872.34 / 2^32 */
static inline md_h sd_hf0(uint32_t inc)
{
    return md_hmul(md_hnorm((int32_t)(inc >> 1) | 1, -31), md_hnorm(989130977, -29));   /* 1.8424 */
}
/* Plaits' decay curve, d (1 + d (d - 1)), Q15 */
static inline int32_t sd_decay_xt(int32_t d)
{
    const int32_t d2 = (d * d) >> 15;
    return d + ((d2 * d) >> 15) - d2;
}
/* Plaits' snappy, 1.1 s - 0.05 held to 0 .. 1, Q15 */
static inline int32_t sd_snappy(int32_t s) { return nr_clamp(((s * 36045) >> 15) - 1638, 0, 32767); }
/* An envelope's decay a sample at our rate, from Plaits' "x 1 - x a sample": xq is x (Q32, under 2^24), rate16 =
 * 47872.34 / our rate (Q16), c2 = (rate - 1) / 2 (Q16): 1 - (1 - x)^rate = rate x (1 - c2 x), to second order. Given as
 * a 15-bit mantissa and a shift: the step is ((env >> 15) m) >> s. */
static inline void sd_env_x(int32_t xq, int32_t rate16, int32_t c2, int32_t *m, int32_t *s)
{
    const int32_t x1 = nr_mulhi(xq << 6, rate16 << 10);
    int32_t x = x1 - ((nr_mulhi(x1, xq) * c2) >> 16), sh = 0;
    while (x >> sh >= 32768) sh++;
    *m = x >> sh; *s = 17 - sh;
}
/* stmlib's SoftClip, Q24: x (27 + x^2) / (27 + 9 x^2), held at +-1 past +-3 */
static inline __attribute__((always_inline)) int32_t sd_softclip(int32_t x)
{
    const int32_t a = x < 0 ? -x : x;
    if (a >= 3 * SD_ONE) return x < 0 ? -SD_ONE : SD_ONE;
    const int i = a >> 19, fr = (a >> 4) & 32767;
    const int32_t y = sd_clip[i] + ((((sd_clip[i + 1] - sd_clip[i]) >> 4) * fr) >> 11);
    return x < 0 ? -y : y;
}

static inline void sd_knobs_make(sd_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    const int32_t s = nr_clamp(harm, 0, 32767), tone = nr_clamp(timbre, 0, 32767), decay = nr_clamp(morph, 0, 32767);
    const md_h one = { 1 << 14, -14 }, cap = { 32702, -16 };                              /* 0.499 */
    k->f0 = sd_hf0(inc0);
    k->inc = inc0; k->tone = tone; k->decay = decay;
    if (tone < 21845) {                                    /* the 808's two modes */
        const int32_t t = (tone * 3) >> 1, u = 32768 - t;
        k->g0 = (3 << 26) + ((u * u) >> 15) * 18432;       /* 1.5 + 4.5 (1 - t)^2 */
        k->g1 = (t << 13) + 20132659;                      /* 2 t + 0.15 */
        k->a[0] = k->a[1] = k->a[2] = 0;
        k->hi = 0;
    } else {                                               /* and three more */
        const int32_t t = nr_clamp((tone - 21845) * 3, 0, 32767);
        k->g0 = (3 << 26) - (t << 11);                     /* 1.5 - 0.5 t */
        k->g1 = 288568115 - t * 2867;                      /* 2.15 - 0.7 t */
        k->a[0] = t;
        k->a[1] = (t * t) >> 15;
        k->a[2] = (k->a[1] * k->a[1]) >> 15;
        k->hi = 1;
    }
    k->leak = (((s * (65536 - s)) >> 15) * 3277) >> 15;    /* 0.1 s (2 - s) */
    k->leak1 = (k->leak * 3408) >> 15;                     /* x 0.026, Q17 */
    k->leak2 = (((k->a[0] + k->a[1] + k->a[2]) >> 2) * k->leak1) >> 13;
    const int32_t sn = sd_snappy(s);
    k->mix = 32767 - sn;
    k->namp = sn;
    /* the noise's envelope: x 1 - 0.0017 x 2^(-decay (50 + 10 s) / 12) a sample at 47.9 kHz */
    const int32_t oct = ((decay * 8533) >> 10) + ((((decay * s) >> 15) * 54613) >> 15);    /* octaves, Q16 */
    sd_env_x(nr_mulhi(7301444 << 8, nr_exp2n(oct)) >> 6, 35571, -14982, &k->nxm, &k->nxs);   /* 0.0017 (Q32); 0.54277 */
    /* its band-pass: 16 f0, Q 1 + 1.5 f */
    md_h fn = md_hmul(k->f0, md_hnorm(16, 0));
    if (!md_hlt(fn, cap)) fn = cap;
    const md_h r = md_hrecip(md_hadd(one, md_hmul(fn, md_hnorm(3, -1))));
    const md_h g = sd_hg(fn), rg = md_hadd(r, g);
    const md_h gh = md_hmul(g, md_hrecip(md_hadd(one, md_hmul(g, rg))));
    k->na = sd_q15(gh); k->nc = sd_q15(md_hmul(gh, rg)); k->ng = sd_q15(g);
}

/* the shell's modes, for the note, the decay and (the upper three's gains) the tone: Plaits' frequencies 1, 2, 3.18,
 * 4.16 and 5.62 f0 held below 0.499, Q = 1 + f q for the first and 1 + f q / 4 for the others, q = 2000 x
 * 2^(7 decay_xt); md_make_mode's filter (md_dsp.h) without modal's amplitudes */
static void sd_make_modes(sd_voice *v, const sd_knobs *k)
{
    static const int32_t ratio[SD_MODES] = { 1 << 20, 2 << 20, 3334472, 4362076, 5892997 };   /* Q20 */
    const md_h one = { 1 << 14, -14 }, cap = { 32702, -16 };
    const md_h q = md_hmul(md_hnorm(2000, 0), md_hexp2(sd_decay_xt(k->decay) * 14));
    const md_h q4 = { q.m, q.e - 2 };
    int32_t lim = 1024;
    for (int i = 0; i < SD_MODES; i++) {
        md_mode *m = &v->mode[i];
        if (i >= 2 && !k->hi) { m->bp = m->lp = 0; m->ga = 0; continue; }
        md_h f = md_hmul(k->f0, md_hnorm(ratio[i], -20));
        if (!md_hlt(f, cap)) f = cap;
        const md_h r = md_hrecip(md_hadd(one, md_hmul(f, i ? q4 : q)));                   /* 1 / Q */
        const md_h g = sd_hg(f), g2 = { g.m, g.e + 1 };
        const md_h den = md_hadd(one, md_hmul(g, md_hadd(r, g)));                         /* 1 + r g + g^2 */
        const md_h h = md_hrecip(den);
        const md_h f2 = md_hmul(g2, md_hrsqrt(den));                                      /* 2 g sqrt(h) */
        const md_h d2 = md_hmul(md_hmul(g2, r), h);                                       /* 2 g r h */
        md_h ga = md_hmul(g, h);
        const int32_t a = i >= 2 ? k->a[i - 2] : 32768;
        if (i >= 2 && a > 0) ga = md_hmul(ga, md_hnorm(a, -15));
        const int sv = f2.e + 16, sd = 16 - (f2.e - d2.e), dga = f2.e - ga.e;
        m->mf = (int16_t)f2.m; m->nmf = (int16_t)-f2.m;
        m->nd = -(sd > 16 ? 0x7FFFFFFF : sd >= 0 ? d2.m << sd : sd > -31 ? d2.m >> -sd : 0);
        m->ga = (int16_t)(a <= 0 ? 0 : dga < 0 ? 32767 : dga < 16 ? ga.m >> dga : 0);
        m->sv = (int16_t)sv;
        /* integer rounding can hold a mode ringing, at up to about 2^sv / 4 d of its state's steps (measured; a
         * third and 2048 allowed here): sd_render runs the ring down under 3 times that, as the mix sees it */
        const md_h rd = md_hrecip(d2);
        const int32_t rdi = rd.e > 4 ? 1 << 20 : md_hfix(rd, 0);
        int32_t hold = (rdi >> 2) + (rdi >> 4) + 2048;
        hold = sv >= 0 ? hold << (sv > 8 ? 8 : sv) : hold >> -sv;
        lim += i == 0 ? hold * 3 : i == 1 ? hold >> 2 : hold >> 3;
    }
    v->hi = (uint8_t)k->hi;
    v->lim = lim;
}

/* n samples (n = SD_BLOCK), gain Q15 (out_gain applied too) */
static inline void sd_render(sd_voice *v, const sd_knobs *k, int n, int32_t gain, int16_t *out)
{
    /* the modes' sums. One voice renders at a time, so the three are shared by all (1.5 KB, once) */
    static int32_t acc0[SD_BLOCK], acc1[SD_BLOCK], acc2[SD_BLOCK];
    if (!v->start) {
        v->start = 1;
        v->g0 = k->g0; v->g1 = k->g1; v->mix = (int16_t)k->mix; v->namp = (int16_t)k->namp;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    }
    if (v->trig) {                                         /* a note strikes */
        v->trig = 0;
        v->pos = 0;
        v->nenv = 1 << 30;                                 /* 2 */
        v->ring = v->nz = 1;
    }
    const int ring = v->ring, nz = v->nz;
    if (!ring && !nz) {                                    /* rung out: silence */
        for (int j = 0; j < n; j++) out[j] = 0;
        v->g0 = k->g0; v->g1 = k->g1; v->mix = (int16_t)k->mix; v->namp = (int16_t)k->namp;
        return;
    }
    const int exc = ring && v->pos < SD_EXC;
    if (ring) {
        if (!v->made || k->inc != v->kinc || k->decay != v->km || k->tone != v->kt) {
            v->made = 1; v->kinc = k->inc; v->km = (int16_t)k->decay; v->kt = (int16_t)k->tone;
            sd_make_modes(v, k);
        }
        const int32_t *x0 = 0, *x1 = 0;
        if (exc) {
            /* the strike: its excitations from the table, and their leak past the resonators (which shares the
             * resonators' gains: it goes in their sums) */
            const int o = v->pos * SD_BLOCK;
            x0 = sd_exc0 + o; x1 = sd_exc1 + o;
            const int16_t *te = sd_exc_e + o, *tp = sd_exc_p + o;
            const int32_t lk = k->leak, lk1 = k->leak1, lk2 = k->leak2;
            for (int j = 0; j < n; j++) {
                acc0[j] = te[j] * lk;                      /* Q11 x Q15: Q26 */
                acc1[j] = tp[j] * lk1;                     /* Q11 x Q17: Q28 */
                acc2[j] = tp[j] * lk2;
            }
            v->pos++;
        } else for (int j = 0; j < n; j++) { acc0[j] = 0; acc1[j] = 0; acc2[j] = 0; }
        md_mode *m = v->mode;
        m[0].on = 1; m[1].on = m[2].on = m[3].on = m[4].on = 0;
        md_modes(m, x0, acc0, n);
        m[0].on = 0; m[1].on = 1;
        md_modes(m, x1, acc1, n);
        if (v->hi) {
            m[1].on = 0; m[2].on = m[3].on = m[4].on = 1;
            md_modes(m, x1, acc2, n);
        }
    }
    const int32_t og = (gain * SD_OUT_GAIN) >> 15;
    /* the ramps: the gains Q27, the shell's level (1 - snappy with the output's gain) and the noise's, << 8 */
    int32_t g0 = v->g0, g1 = v->g1, mo = ((v->mix * og) >> 15) << 8, na = v->namp << 8;
    const int32_t dg0 = (k->g0 - g0) >> 7, dg1 = (k->g1 - g1) >> 7;
    const int32_t dmo = (((k->mix * og) >> 15) - (mo >> 8)) * 2, dna = (k->namp - v->namp) * 2;
    int32_t env = v->nenv, s1 = v->ns1, s2 = v->ns2, pk = 0;
    uint32_t rng = v->rng;
    const int32_t fa = k->na, fc = k->nc, fg = k->ng, nxm = k->nxm, nxs = k->nxs;
    for (int j = 0; j < n; j++) {
        int32_t y = 0;                                     /* Q29 */
        g0 += dg0; g1 += dg1; mo += dmo; na += dna;
        if (ring) {
            /* the shell: the modes with their gains, soft-clipped, x (1 - snappy) */
            const int32_t sh = ((((nr_clamp(acc0[j], -(1 << 28), 1 << 28) + 512) >> 10) * (g0 >> 17)) >> 2)
                             + ((((nr_clamp(acc1[j], -(1 << 29), 1 << 29) + 4096) >> 13) * (g1 >> 15)) >> 3)
                             + (acc2[j] >> 4);
            pk |= sh < 0 ? -sh : sh;
            y = ((sd_softclip(sh) >> 9) * (mo >> 8)) >> 1;
        }
        if (nz) {
            /* the snares: half-wave rectified noise (0.25 + 1.3573 (w - 0.25), Q13) under its envelope, band-passed */
            int32_t u = (int32_t)nr_rand(&rng) >> 16;
            if (u < 0) u = 0;
            const int32_t w = (u * SD_NOISE_K - 23981378) >> 15;
            env -= (((env >> 15) * nxm) >> nxs) + (env > 0);
            const int32_t x = (w * (((env >> 14) * (na >> 8)) >> 14)) >> 4;        /* x envelope x 2 snappy, Q24 */
            const int32_t bp = sd_m16(x - s2, fa) * 2 + s1 - sd_m16(s1, fc) * 2;
            s1 = 2 * bp - s1;
            s2 += sd_m16(bp, fg) * 4;
            y += (nr_clamp(bp >> 9, -65536, 65535) * og) >> 1;
        }
        out[j] = (int16_t)nr_clamp(y >> 14, -32768, 32767);
    }
    v->g0 = k->g0; v->g1 = k->g1; v->mix = (int16_t)k->mix; v->namp = (int16_t)k->namp;
    if (nz && !env && s1 > -512 && s1 < 512 && s2 > -512 && s2 < 512) { v->nz = 0; s1 = s2 = 0; }
    v->nenv = env; v->ns1 = s1; v->ns2 = s2; v->rng = rng;
    if (ring && !exc && pk < v->lim) {
        /* rung out: under 2 of the output's steps it is cleared; under what the modes' rounding could hold it at
         * (lim), it is run down by a quarter a block, about 20 ms to nothing */
        for (int i = 0; i < SD_MODES; i++) {
            md_mode *m = &v->mode[i];
            if (pk < 1024) m->bp = m->lp = 0;
            else { m->bp -= m->bp >> 2; m->lp -= m->lp >> 2; }
        }
        if (pk < 1024) v->ring = 0;
    }
}

/* ---- Plaits' AUX: the synthetic snare drum (SyntheticSnareDrum with TRIG patched, accent 0.8) ----
 *   harmonics : the snares: all drum (left) to all noise (right), a snappier one's noise more resonant
 *   timbre    : the sweep: how far the drum's pitch is kicked up at the attack (up to five times the note, over
 *               7 ms), and how much the two oscillators disturb each other
 *   morph     : the decay, of the drum and of the noise, whose level is first held for 40 to 70 ms
 * Two oscillators (the note and 1.47 times it), each a triangle bent towards a sine, through a low-pass at three
 * times the note; and noise through a resonant low-pass at 35 times the note and a high-pass at 10 times.
 * Numbers: phases Q28, envelopes Q30, signals Q24 (the noise's filters stay under +-8), coefficients and levels Q15.
 * Changes from Plaits:
 *   1. the drum (envelopes, oscillators, their low-pass) runs at 44.1 kHz, near Plaits' own 47.9 kHz, and goes up
 *      to 88.2 kHz by halfway points: its low-pass sits at three times the note, so that costs it nothing audible
 *      (under 0.3 dB at 5 kHz). The noise and its two filters run at 88.2 kHz, with the same level a hertz (its
 *      random part scaled by sqrt(88200 / 47872)) and the same brighter top octave as OUT's;
 *   2. every envelope keeps its decay a second (first-order in its rate with the second-order term added; its step
 *      taken from its top 15 bits, so its rate drifts by a few per cent below -60 dB) and loses one more step of
 *      2^-30 a sample, so that it reaches 0; the hold keeps its length;
 *   3. with the oscillators disturbing each other, Plaits wraps a phase by mirroring it, which lengthens every cycle
 *      by one of its samples: kept, as the same time (0.92 of ours); the pitch is held below 0.49 of 44.1 kHz
 *      (Plaits' phases run away above half its rate);
 *   4. DistortedSine is a table (sd_ds); the levels are ramped across the block; the noise's low-pass is the TPT
 *      filter in three products, as OUT's; the filters start settled on the noise's mean, as in a module left
 *      running;
 *   5. once the three envelopes have reached 0 the drum's low-pass is run down over a few blocks (it holds nothing
 *      audible by then) and the voice is silent and costs almost nothing. */
#define SDX_ACCENT   923417969             /* 0.3 + 0.7 x 0.8, Q30 */
#define SDX_FCAP     131533373             /* the pitch's top, 0.49 of 44.1 kHz (Q28) */
#define SDX_QUIET    32212255              /* 0.03, below which the drum decays at half the rate (Q30) */

typedef struct {
    int32_t ph0, ph1;                      /* Q28 */
    int32_t damp, samp, fm;                /* the drum's and the noise's levels and the sweep, Q30 */
    int32_t dst;                           /* the drum's low-pass, Q24 */
    int32_t ss1, ss2, hst;                 /* the noise's low-pass and its high-pass's one-pole, Q24 */
    int32_t last;                          /* the drum's last 44.1 kHz sample, Q24 */
    int32_t hold;
    uint32_t rng;
    int16_t dlev, slev;                    /* last block's levels, Q15 */
    uint8_t trig, start, par, live;
} sdx_voice;

typedef struct {
    int32_t f0;                            /* the note, a 44.1 kHz sample, Q28 */
    int32_t fma;                           /* 4 x the sweep's amount, Q12 */
    int32_t rn;                            /* 0.025 x the reset noise's amount, Q28 */
    int32_t refl;                          /* the phases mirror (amount above 0.1) */
    int32_t xdm, xds, xsm, xss, xfm, xfs;  /* the envelopes' decays a 44.1 kHz sample (sd_env_x) */
    int32_t hold;                          /* the noise's hold, 44.1 kHz samples */
    int32_t dlev, slev;                    /* sqrt(1 - snappy), sqrt(snappy), Q15 */
    int32_t dg;                            /* the drum's low-pass, g / (1 + g) at 44.1 kHz, Q15 */
    int32_t sa, sc, sg;                    /* the noise's low-pass at 88.2 kHz: g h, g h (r + g), g, Q15 */
    int32_t hg;                            /* its high-pass's one-pole, g / (1 + g), Q15 */
} sdx_knobs;

static inline void sdx_voice_note(sdx_voice *v) { v->trig = 1; }

/* sqrt(x), Q15 */
static inline int32_t sdx_sqrt15(int32_t x)
{
    uint32_t v = (uint32_t)x << 15, r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
        bit >>= 2;
    }
    return (int32_t)(r > 32767 ? 32767 : r);
}

static inline void sdx_knobs_make(sdx_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    const int32_t s = nr_clamp(harm, 0, 32767), decay = nr_clamp(morph, 0, 32767);
    timbre = nr_clamp(timbre, 0, 32767);
    const int32_t fm = (timbre * timbre) >> 15;                                           /* fm_amount */
    const md_h one = { 1 << 14, -14 }, cap = { 32702, -16 }, half = { 1 << 14, -15 };
    const md_h f0 = sd_hf0(inc0);
    k->f0 = nr_clamp((int32_t)(inc0 >> 3), 1, SDX_FCAP);
    k->fma = fm >> 1;
    /* the drum: x 1 - 2^((-72 decay_xt - 12 fm + 7 s) / 12) / 720 a sample at 47.9 kHz; the noise: 1 - 2^((-60 decay
     * - 7 s) / 12) / 480; the sweep: 1 - 1 / 336 */
    const int32_t s76 = (s * 38229) >> 15;                                                 /* 7 s / 12 octaves, Q16 */
    const int32_t od = 2 * (6 * sd_decay_xt(decay) + fm) - s76 + 65536;                    /* octaves + 1, Q16 */
    sd_env_x(nr_mulhi(11930465 << 7, nr_exp2n(od)) >> 5, 71142, 2803, &k->xdm, &k->xds);   /* 2 / 720 (Q32); 1.08554 */
    sd_env_x(nr_mulhi(8947849 << 7, nr_exp2n(10 * decay + s76)) >> 5, 71142, 2803, &k->xsm, &k->xss);   /* 1 / 480 */
    sd_env_x(12782641, 71142, 2803, &k->xfm, &k->xfs);                                     /* 1 / 336 */
    k->hold = 1769 + ((decay * 1327) >> 15);                                               /* 40 ms + 30 ms decay */
    const int32_t sn = sd_snappy(s);
    k->dlev = sdx_sqrt15(32768 - sn);
    k->slev = sdx_sqrt15(sn);
    /* the reset noise: max(min((0.125 - f0) 8, 1), 0)^2 fm, f0 in Plaits' units */
    const int32_t f0p = md_hlt(f0, half) ? md_hfix(f0, 30) : 1 << 29;
    const int32_t ra = nr_clamp(((1 << 27) - f0p) >> 12, 0, 32768);                        /* x 8, Q15 */
    const int32_t amt = (((ra * ra) >> 15) * fm) >> 15;
    k->refl = amt > 3277;
    k->rn = amt * 205;                                                                     /* x 0.025, Q28 */
    /* the drum's low-pass at 3 f0, at 44.1 kHz (md_dsp.h's table) */
    md_h f = md_hmul(f0, md_hnorm(3, 0));
    if (!md_hlt(f, cap)) f = cap;
    md_h g = md_hg(f);
    k->dg = sd_q15(md_hmul(g, md_hrecip(md_hadd(one, g))));
    /* the noise: a low-pass at 35 f0, Q 0.5 + 2 snappy, then a high-pass at 10 f0, both held at 0.5 */
    f = md_hmul(f0, md_hnorm(35, 0));
    if (!md_hlt(f, half)) f = half;
    g = sd_hg(f);
    const md_h rg = md_hadd(md_hrecip(md_hnorm((1 << 13) + sn, -14)), g);
    const md_h gh = md_hmul(g, md_hrecip(md_hadd(one, md_hmul(g, rg))));
    k->sa = sd_q15(gh); k->sc = sd_q15(md_hmul(gh, rg)); k->sg = sd_q15(g);
    f = md_hmul(f0, md_hnorm(10, 0));
    if (!md_hlt(f, half)) f = half;
    g = sd_hg(f);
    k->hg = sd_q15(md_hmul(g, md_hrecip(md_hadd(one, g))));
}

/* Plaits' DistortedSine of a phase (Q28): the triangle 4 p - 1.3 (p folded at a half) as 2 t / (1 + |t|), Q14 */
static inline __attribute__((always_inline)) int32_t sdx_ds(int32_t ph)
{
    int32_t x = (ph < 1 << 27 ? ph : (1 << 28) - ph) + (1 << 26);
    if (x < 0) x = 0;
    const int i = x >> 19, fr = (x >> 4) & 32767;
    return sd_ds[i] + (((sd_ds[i + 1] - sd_ds[i]) * fr) >> 15);
}

/* n samples (n = SD_BLOCK; the drum works out n / 2), gain Q15 (aux_gain applied too) */
static inline void sdx_render(sdx_voice *v, const sdx_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (!v->start) {                                       /* the noise's filters rest on its mean, 0.5 */
        v->start = 1;
        v->ss2 = v->hst = SD_ONE / 2;
        v->dlev = (int16_t)k->dlev; v->slev = (int16_t)k->slev;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    }
    if (v->trig) {
        v->trig = 0;
        v->damp = v->samp = SDX_ACCENT;
        v->fm = 1 << 30;
        v->ph0 = v->ph1 = 0;
        v->hold = k->hold;
        v->live = 1;
    }
    if (!v->live) {
        for (int j = 0; j < n; j++) out[j] = 0;
        v->dlev = (int16_t)k->dlev; v->slev = (int16_t)k->slev;
        return;
    }
    int32_t ph0 = v->ph0, ph1 = v->ph1, damp = v->damp, samp = v->samp, fm = v->fm, dst = v->dst;
    int32_t s1 = v->ss1, s2 = v->ss2, hst = v->hst, last = v->last, hold = v->hold;
    int32_t dl = v->dlev << 8, sl = v->slev << 8;
    const int32_t ddl = (k->dlev - v->dlev) * 4, dsl = (k->slev - v->slev) * 4;
    uint32_t rng = v->rng;
    int par = v->par;
    const int32_t og = (gain * SD_AUX_GAIN) >> 15;
    const int32_t fa = k->sa, fc = k->sc, fg = k->sg, hg = k->hg, dg = k->dg, f0 = k->f0, fma = k->fma;
    for (int j = 0; j < n / 2; j++) {
        dl += ddl; sl += dsl;
        /* the envelopes: the drum's (half as fast once it is quiet), the noise's after its hold, the sweep's */
        par ^= 1;
        if (damp > SDX_QUIET || par) damp -= (((damp >> 15) * k->xdm) >> k->xds) + (damp > 0);
        if (hold) hold--;
        else samp -= (((samp >> 15) * k->xsm) >> k->xss) + (samp > 0);
        fm -= (((fm >> 15) * k->xfm) >> k->xfs) + (fm > 0);
        /* the two oscillators, each pushing the other's wrap about */
        const int32_t rn = ((ph0 > 1 << 27 ? -1 : 1) + (ph1 > 1 << 27 ? -1 : 1)) * k->rn;
        int32_t f = f0 + (sd_m16(f0, ((fm >> 15) * fma) >> 15) << 4);              /* f0 (1 + 4 amount x sweep) */
        if (f > SDX_FCAP) f = SDX_FCAP;
        const int32_t f1 = sd_m16(f, 24084) << 2;                                  /* x 1.47 */
        ph0 += f;
        ph1 += f1;
        if (k->refl) {
            if (ph0 >= (1 << 28) + rn) ph0 = (1 << 28) - ph0 + (sd_m16(f, 2582) << 1);   /* mirrored: + 0.0788 f */
            if (ph1 >= (1 << 28) + rn) ph1 = (1 << 28) - ph1 + (sd_m16(f1, 2582) << 1);
        } else {
            if (ph0 >= 1 << 28) ph0 -= 1 << 28;
            if (ph1 >= 1 << 28) ph1 -= 1 << 28;
        }
        /* -0.1 + 0.6 and 0.25 of them, under the drum's level, through its low-pass */
        const int32_t d = ((sdx_ds(ph0) * 39322) >> 6) + sdx_ds(ph1) * 256 - 1677722;
        const int32_t din = ((d >> 9) * (((damp >> 15) * (dl >> 8)) >> 15)) >> 6;
        const int32_t drum = dst + sd_m16(din - dst, dg) * 2;
        dst = 2 * drum - dst;
        /* (the noise's level + the sweep) x its level, Q14 */
        const int32_t sa = nr_clamp(((((samp >> 1) + (fm >> 1)) >> 14) * (sl >> 8)) >> 16, 0, 32767);
        for (int h = 0; h < 2; h++) {
            /* the noise (0 .. 1: 0.5 + 1.3573 (w - 0.5)): low-passed, high-passed, + 0.1 */
            const int32_t w = ((int32_t)(nr_rand(&rng) >> 17) * SD_NOISE_K - 47962755) >> 4;   /* Q24 */
            const int32_t bp = sd_m16(w - s2, fa) * 2 + s1 - sd_m16(s1, fc) * 2;
            s1 = 2 * bp - s1;
            const int32_t gb = sd_m16(bp, fg) * 2, lp = s2 + gb;
            s2 = lp + gb;
            const int32_t l = hst + sd_m16(lp - hst, hg) * 2;
            hst = 2 * l - hst;
            const int32_t sn = sd_m16(nr_clamp(lp - l + 1677722, -(1 << 27), 1 << 27), sa) * 4;
            const int32_t y = sn + (h ? drum : (last + drum) >> 1);
            out[2 * j + h] = (int16_t)nr_clamp((nr_clamp(y >> 9, -65536, 65535) * og) >> 15, -32768, 32767);
        }
        last = drum;
    }
    if (!damp && !samp && !fm) {
        /* nothing goes in any more: the low-pass's state is run down here (its own rounding can hold it up) */
        dst -= dst >> 2;
        if (dst > -256 && dst < 256) { v->live = 0; dst = 0; last = 0; }
    }
    v->ph0 = ph0; v->ph1 = ph1; v->damp = damp; v->samp = samp; v->fm = fm; v->dst = dst;
    v->ss1 = s1; v->ss2 = s2; v->hst = hst; v->last = last; v->hold = hold; v->rng = rng; v->par = (uint8_t)par;
    v->dlev = (int16_t)k->dlev; v->slev = (int16_t)k->slev;
}
#endif
