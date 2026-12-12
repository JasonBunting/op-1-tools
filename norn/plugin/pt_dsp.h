/* Norn's particle noise: Plaits' particle engine (plaits/dsp/engine/particle_engine.cc, plaits/dsp/noise/particle.h,
 * plaits/dsp/fx/diffuser.h and fx_engine.h, stmlib's Svf and Limiter; Emilie Gillet, MIT; see NOTICE) in integers for
 * the OP-1's 88.2 kHz voices. Six particles: each throws random clicks (dust), and each click rings its own band-pass,
 * retuned at random around the note. OUT (pt_render): the six band-passes summed, a low-pass at the note, Plaits'
 * diffuser (a small reverb of all-pass filters, below the middle of morph), then its limiter. Plaits' AUX
 * (pt_render_aux): the raw clicks, before any filter.
 *   harmonics : how far from the note each click's band-pass is thrown: none (left) to 4 octaves either way (right)
 *   timbre    : how many clicks: about 1.4 a second (left) to about 5,900 a second (right); a note throws six at once
 *   morph     : right of centre, the band-passes' resonance, Q 1.5 (centre) to 1024 (right): clicks -> ringing tones;
 *               left of centre, the diffuser: dry (centre) to smeared clouds (left)
 * On AUX only timbre does anything.
 *
 * Rates. OUT is worked out at 44.1 kHz (near Plaits' own 47.9 kHz) and goes up to 88.2 kHz by halfway points, as modal
 * and noise's AUX do: six band-passes a sample at 88.2 kHz would not fit a voice's budget. The diffuser runs at
 * 22.05 kHz (two samples averaged in, halfway points out, on the wet part only): what goes into it has been through
 * the low-pass at the note, and at 44.1 kHz it would cost twice the time and twice the memory. AUX runs at 88.2 kHz.
 *
 * Memory. A voice's state (pt_voice, 240 bytes) lives with the other models'. The diffuser's delay memory, PT_MEM
 * int16s (8,192 bytes) a voice, does not: the caller keeps one for each voice and hands it to pt_render. It never
 * needs clearing: the voice counts how much of it this note has written (age) and reads the rest as silence.
 *
 * The filters (pt_ring, pt_lowpass) are plain C here; on the OP-1 they are pt_ring.S, which must give the same bits
 * (test/pt_asm_test.c): 18 instructions a band-pass a sample.
 *
 * Numbers: band-pass signals Q24 (headroom 128; the states stay under 7 in test/pt_test.c), the sum after the
 * low-pass and all after it Q22 (headroom 512), the diffuser's memory Q12 clipped at +-8 as Plaits' is, filter
 * coefficients 15-bit mantissas with a shift (pt_norm; the adds and shifts saturate), knobs and gains Q15,
 * frequencies increments (2^32 = 88.2 kHz from the caller; inside, 2^32 = 44.1 kHz). Changes from Plaits:
 *   1. 44.1 kHz with halfway points (above), every frequency and the clicks' rate kept in hertz; a click's weight into
 *      its band-pass is scaled by 44.1 / 47.9 so the level stays;
 *   2. a band-pass may be retuned once in every 32 samples at 44.1 kHz (0.73 ms); Plaits allows once in its block of
 *      12 samples (0.25 ms). It matters only with timbre near the top: there Plaits retunes about every 1.1 ms, this
 *      every 1.4 ms;
 *   3. the band-pass's tan is its series (Plaits' is a short polynomial: its top frequency, 11,968 Hz, sits 2 % lower),
 *      its 1 / (1 + r g + g^2) comes from a table (nr_recip24, within 0.01 %) and its coefficients are held to 15
 *      bits: at the top of morph and of the frequencies together the ring time is right within 3 %, elsewhere
 *      closer;
 *   4. the low-pass at the note: its coefficients are worked out once a block (Plaits: every 12 samples) and it stops
 *      at 11,968 Hz (Plaits: 23.5 kHz);
 *   5. the diffuser at 22.05 kHz: its delays scaled to that rate and rounded to whole samples (the two moving ones
 *      interpolated, as Plaits'), its slow sweep (0.3 Hz) a smooth step moved once a block, its loop's low-pass
 *      1 - 3/64 for Plaits' 0.75 at 47.9 kHz (10.6 kHz both), its amount ramped across a block; its memory rounded
 *      towards zero as Plaits' is, so its tail ends in silence; its output lifted in the treble (y + 5/16 of its
 *      change: +2.9 dB at 6.4 kHz) for what the averaging in and the halfway points out take away. With morph at or
 *      right of centre (amount 0) it is not run, and starts empty when morph comes back; Plaits keeps it running;
 *   6. a note starts its voice from silence (the filters, the limiter, the diffuser) and throws all six particles at
 *      once (Plaits with TRIG patched; one voice there, so the last note's tail carries over);
 *   7. one noise generator a voice (stmlib's LCG), seeded by voice;
 *   8. the limiter (Plaits' out_gain -2: twice in, then 0.8) at 44.1 kHz: its rates scaled and made of shifts (attack
 *      0.0547 for 0.0543 a sample, release 0.00002146 for 0.00002171), its 1 / peak from a table and worked out every
 *      second sample. As in Plaits it is slow by design: a low note's strike gets past it and clips (at full scale
 *      before the voice's gain, where Plaits' output clips) for a millisecond or so;
 *   9. AUX: a click is two samples wide at 88.2 kHz, 0.92 high: the area of Plaits' one sample at 47.9 kHz.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PT_DSP_H
#define PT_DSP_H
#include <stdint.h>
#include "nr_math.h"

#define PT_BLOCK    128
#define PT_N        6                     /* Plaits' kNumParticles */
#define PT_WINDOW   32                    /* a band-pass is retuned at most once in this many 44.1 kHz samples */
#define PT_OUT_GAIN 26214                 /* the limiter's 0.8 */
#define PT_AUX_GAIN 30186                 /* Plaits' aux_gain 1 x 44,100 / 47,872: the click's area kept (change 9) */
#define PT_FMAX     1165590333            /* the filters' top, a quarter of Plaits' rate (11,968 Hz), 2^32 = 44.1 kHz */

/* the diffuser's delays at 22.05 kHz (Plaits' at 47,872 Hz x 0.4606) and its memory: one ring of PT_MEM, each line
 * after the last, a fixed line as long as its delay (what it reads is the cell the next line writes) */
#define PT_MEM   4096
#define PT_D1    58                       /* all-passes: Plaits' 125, 179, 268 */
#define PT_D2    82
#define PT_D3    123
#define PT_D4    47165                    /* the fourth, moving: 184.24 (Plaits' 400) + 19.81 (43) x sweep, Q8 */
#define PT_D4M   5071
#define PT_D5    761                      /* the loop's two all-passes: Plaits' 1652, 2009 */
#define PT_D6    925
#define PT_D7    361984                   /* the loop's delay, moving: 1414.0 (3070) + 156.6 (340) x sweep, Q8 */
#define PT_D7M   40090
#define PT_B2    PT_D1
#define PT_B3    (PT_B2 + PT_D2)
#define PT_B4    (PT_B3 + PT_D3)
#define PT_B5    (PT_B4 + 206)            /* the moving all-pass reads up to 205 back */
#define PT_B6    (PT_B5 + PT_D5)
#define PT_B7    (PT_B6 + PT_D6)          /* the loop's delay reads up to 1572 back: 3,728 of the 4,096 used */
#define PT_AGED  1573                     /* written this long, all of it is this note's */
#define PT_LFO   1869918u                 /* the sweep: 0.3 Hz, a block at a time (689.06 blocks a second) */

/* a filter (stmlib's Svf): its states and coefficients, in the layout pt_ring.S reads (28 bytes) */
typedef struct {
    int32_t s1, s2;                       /* Q24 (the low-pass: Q22) */
    int16_t gh, rg;                       /* g h and r + g: mantissas (pt_norm) */
    int16_t g, gs;                        /* g, and g's and g h's shift */
    int16_t rs, pad;                      /* r + g's shift */
    int32_t im, xs;                       /* a click's weight g h x Plaits' pre_gain: (im x size >> 15) >> xs, Q24 */
} pt_part;

typedef struct {
    pt_part p[PT_N];
    pt_part f;                            /* the low-pass at the note */
    uint32_t rng;
    int32_t peak, last;                   /* the limiter (Q22); the last 44.1 kHz sample (Q15 << 8) */
    int32_t amt, dlp, wet, wraw;          /* the diffuser: last block's amount (Q15), its loop's low-pass, its last
                                           * wet with and without the treble lift (Q22) */
    uint32_t lfo;
    uint16_t wp, age;                     /* where it writes, and how many samples this note has written (to PT_AGED) */
    int32_t aprev;                        /* AUX: the last sample's clicks */
    uint8_t start;
} pt_voice;

typedef struct {                          /* worked out once a block */
    uint32_t thr;                         /* a click when the noise is at or below this (44.1 kHz; AUX halves it) */
    uint32_t rt;                          /* and its size: (((noise << sh) >> 16) x rt) >> 16, Q15, 0 .. 1 */
    int32_t sh;
    int32_t sp;                           /* the throw: 4 harmonics^2 octaves, Q12 */
    int32_t incn, nn;                     /* the note's increment << nn, in 2^29 .. 2^30 */
    int32_t r;                            /* 1 / q, Q28 */
    int32_t am, ae, cm, ce;               /* Plaits' pre_gain at the note (am / 2^30 x 2^ae) and at PT_FMAX */
    int16_t fgh, frg, fg, fgs, frs;       /* the low-pass at the note */
    int32_t amt, drt;                     /* the diffuser's amount and its loop's gain, Q15 */
} pt_knobs;

static inline void pt_voice_note(pt_voice *v) { v->start = 1; }

static inline uint32_t pt_isqrt32(uint32_t x)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > x) bit >>= 2;
    while (bit) {
        if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* a coefficient c (Q28, under 4) as a 15-bit mantissa m and a shift s: x c = (x m >> 16) shifted left by s */
static inline int32_t pt_norm(int32_t c, int *s)
{
    int n = 0;
    if (c < 1) c = 1;
    while (c < 1 << 29) { c <<= 1; n++; }
    *s = 3 - n;
    return c >> 15;
}

/* tan(pi f) for f up to PT_FMAX (2^32 = 44.1 kHz), Q28, in 32 bits: the series to x^13 */
static inline int32_t pt_tan28(int32_t f)
{
    const int32_t x = nr_mulhi(f, 1686629713) >> 1;                              /* pi f, Q28 */
    const int32_t x2 = nr_mul28(x, x);
    int32_t t = nr_mul28(x2, 2379207);                                           /* 1382 / 155925 */
    t = nr_mul28(x2, t + 5870546);                                               /* 62 / 2835 */
    t = nr_mul28(x2, t + 14486993);                                              /* 17 / 315 */
    t = nr_mul28(x2, t + 35791394);                                              /* 2 / 15 */
    t = nr_mul28(x2, t + 89478485);                                              /* 1 / 3 */
    return x + nr_mul28(x, t);
}

/* the clicks' rate and size alone (all AUX needs): Plaits' density, (f(60 + 72 timbre^2))^2 / 6 a sample at its rate
 * with f a fraction of that rate, as a threshold on 32 bits of noise at 44.1 kHz */
static inline void pt_knobs_make_aux(pt_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    (void)harm; (void)morph; (void)inc0;
    timbre = nr_clamp(timbre, 0, 32767);
    const int32_t tt = (timbre * timbre) >> 15;
    const uint32_t i = nr_note_inc(60 * 256 + ((tt * 72 * 256) >> 15));          /* up to note 132: 0.19 x 2^32 */
    const uint32_t ih = i >> 16, il = i & 0xFFFF;
    const uint32_t sq = ih * ih + ((ih * il) >> 15);                             /* i^2 >> 32 */
    uint32_t thr = (uint32_t)nr_mulhi((int32_t)sq, 1318834560) << 1;  /* x 88200^2 / (47872.34 x 44100 x 6) */
    if (thr < 1024) thr = 1024;
    int sh = 0;
    while (!((thr << sh) & 0x80000000u)) sh++;
    k->thr = thr;
    k->sh = sh;
    k->rt = 0x80000000u / ((thr << sh) >> 16);
}

static inline void pt_knobs_make(pt_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    pt_knobs_make_aux(k, harm, timbre, morph, inc0);
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    if (inc0 > (1u << 30) - 1) inc0 = (1u << 30) - 1;
    if (inc0 < 1u << 10) inc0 = 1u << 10;
    k->sp = (harm * harm) >> 16;                                                 /* 4 h^2, Q12 */
    int nn = 0;
    uint32_t in = inc0;
    while (in < 1u << 29) { in <<= 1; nn++; }
    k->incn = (int32_t)in;
    k->nn = nn;
    /* r = 1 / q, q = 0.5 + 2^(20 (morph - 0.5)) right of centre, 1.5 left of it */
    const int32_t p = nr_exp2n(morph > 16384 ? (morph - 16384) * 40 : 0);        /* 2^-x, Q30 */
    int32_t rec = nr_recip24((1 << 24) + (p >> 7));                              /* 1 / (1 + p / 2) */
    if (rec > (1 << 24) - 1) rec = (1 << 24) - 1;
    k->r = nr_mulhi(p, rec << 7) >> 1;                                           /* Q28 */
    /* Plaits' pre_gain 0.5 / sqrt(q f sqrt(density)), with the 44.1 / 47.9 of change 1:
     * A / sqrt(f / f0), A = 0.9212 sqrt(0.6124 r / (f0 fd)), f0 and fd (the density's f) fractions of Plaits' rate:
     * 1 / sqrt(fd) = 13.527 x 2^(-3 timbre^2), 1 / sqrt(f0) = 48282.5 / sqrt(inc0) */
    const uint32_t sr = pt_isqrt32((uint32_t)k->r << 4);                         /* sqrt(r), Q16 */
    const uint32_t e = (uint32_t)nr_exp2n(((timbre * timbre) >> 15) * 6) >> 14;  /* 2^(-3 t^2), Q16 */
    uint32_t m1 = sr * e;
    int a = 0;
    if (m1 < 1) m1 = 1;
    while (!(m1 & 0x80000000u)) { m1 <<= 1; a++; }
    uint32_t x = in << 1; /* inc0 << n, n even, in 2^30 .. 2^32 */
    int n = nn + 1;
    if (n & 1) { x <<= 1; n++; }
    const uint32_t m2 = m1 / pt_isqrt32(x);                                      /* 2^15 .. 2^17 */
    k->am = nr_mulhi(964232814, (int32_t)(m2 << 14)) << 1;                       /* x 470817 / 2^19 */
    k->ae = 4 + n / 2 - a;
    k->cm = nr_mulhi((int32_t)(m1 >> 1), 654400881) << 1;                        /* at PT_FMAX: 1.4419 sqrt(r / fd) */
    k->ce = 5 - a;
    /* the low-pass at the note, q 0.5: r + g = 2 + g, g h = g / (1 + g)^2 */
    const int32_t g = pt_tan28(inc0 * 2 > PT_FMAX ? PT_FMAX : (int32_t)(inc0 * 2));
    int32_t rc = nr_recip24((1 << 24) + (g >> 4)) >> 9;                          /* 1 / (1 + g), Q15 */
    if (rc > 32767) rc = 32767;
    int s;
    const int32_t gm = pt_norm(g, &s);
    k->fg = (int16_t)gm;
    k->fgs = (int16_t)s;
    k->fgh = (int16_t)((((gm * rc) >> 15) * rc) >> 15);
    k->frg = (int16_t)pt_norm((2 << 28) + g, &s);
    k->frs = (int16_t)s;
    /* the diffuser, left of centre: diffusion = (1 - 2 morph)^2, amount 0.8 diffusion^2, loop gain 0.25 + half of it */
    int32_t d = morph < 16384 ? (16384 - morph) * 2 : 0;
    if (d > 32767) d = 32767;
    d = (d * d) >> 15;
    k->amt = (((d * d) >> 15) * 26214) >> 15;
    k->drt = 8192 + (d >> 1);
}

/* a particle's band-pass thrown to a new frequency (u: noise, -2^31 .. 2^31) and its clicks' weight with it */
static __attribute__((noinline)) void pt_retune(pt_part *p, const pt_knobs *k, int32_t u)
{
    const int32_t x16 = ((u >> 16) * k->sp) >> 11;                               /* octaves from the note, Q16, +-4 */
    const int32_t m = nr_mulhi(k->incn, nr_exp2n((4 << 16) - x16));              /* note x 2^x >> (7 - nn) */
    const int sh = 7 - k->nn;
    int32_t f, pm, pe;
    if (sh > 0 ? m >= PT_FMAX >> sh : (m >> -sh) >= PT_FMAX) {
        f = PT_FMAX; pm = k->cm; pe = k->ce;
    } else {
        f = sh > 0 ? m << sh : m >> -sh;
        if (f < 4096) f = 4096;
        pm = nr_mulhi(k->am, nr_exp2n((2 << 16) + (x16 >> 1))) << 2;             /* x 2^(-x / 2) / 4 */
        pe = k->ae + 2;
    }
    const int32_t g = pt_tan28(f), rg = k->r + g;
    int32_t h = nr_recip24((1 << 24) + nr_mulhi(g, rg)) >> 9;                    /* 1 / (1 + r g + g^2), Q15 */
    if (h > 32767) h = 32767;
    int s, s2;
    const int32_t gm = pt_norm(g, &s), gh = (gm * h) >> 15;
    p->g = (int16_t)gm;
    p->gs = (int16_t)s;
    p->gh = (int16_t)gh;
    p->rg = (int16_t)pt_norm(rg, &s2);
    p->rs = (int16_t)s2;
    p->im = gh * (pm >> 15);  /* g h x pre_gain: x 2^(s - 1 + pe - 30) */
    p->xs = 7 - s - pe;
}

/* The filters, as the Blackfin's two 40-bit accumulators make them (pt_ring.S does exactly this on the OP-1): a
 * 32 x 16 product exact, then its shift, and every add, saturated to 32 bits.
 * pt_ring: n samples (n >= 1) of a band-pass ringing with nothing coming in, each sample's bp added to acc:
 *   t = (r + g) s1 + s2;  bp = s1 - g h t;  s1 = 2 bp - s1;  s2 += g (2 bp)
 * (stmlib's Svf: hp = (in - (r + g) s1 - s2) h, bp = g hp + s1, s1 = g hp + bp, lp = g bp + s2, s2 = g bp + lp).
 * pt_lowpass: n samples of buf (Q24 in) through the same filter, its low-pass left in buf (Q22):
 *   t = (r + g) s1 + s2 - (in >> 2);  bp, s1 as above;  w = g (2 bp);  lp = s2 + w / 2;  s2 += w */
static inline int32_t pt_sat(int64_t x)
{
    return x > 0x7FFFFFFF ? 0x7FFFFFFF : x < -0x7FFFFFFF - 1 ? -0x7FFFFFFF - 1 : (int32_t)x;
}
static inline int32_t pt_ash(int32_t x, int s) { return s >= 0 ? pt_sat((int64_t)x << s) : x >> -s; }
static inline int32_t pt_m16(int32_t x, int32_t c)                               /* (x c) >> 16, c 0 .. 32767 */
{
    return (x >> 16) * c + (int32_t)(((uint32_t)(x & 0xFFFF) * (uint32_t)c) >> 16);
}
static void pt_ring_c(pt_part *p, int32_t *acc, int n)
{
    int32_t s1 = p->s1, s2 = p->s2;
    for (int j = 0; j < n; j++) {
        const int32_t t = pt_sat((int64_t)pt_ash(pt_m16(s1, p->rg), p->rs) + s2);
        const int32_t bp = pt_sat((int64_t)s1 - pt_ash(pt_m16(t, p->gh), p->gs));
        acc[j] = pt_sat((int64_t)acc[j] + bp);
        const int32_t b2 = pt_sat((int64_t)bp + bp);
        s1 = pt_sat((int64_t)b2 - s1);
        s2 = pt_sat((int64_t)s2 + pt_ash(pt_m16(b2, p->g), p->gs));
    }
    p->s1 = s1; p->s2 = s2;
}
static void pt_lowpass_c(pt_part *p, int32_t *buf, int n)
{
    int32_t s1 = p->s1, s2 = p->s2;
    for (int j = 0; j < n; j++) {
        int32_t t = pt_sat((int64_t)pt_ash(pt_m16(s1, p->rg), p->rs) + s2);
        t = pt_sat((int64_t)t - (buf[j] >> 2));
        const int32_t bp = pt_sat((int64_t)s1 - pt_ash(pt_m16(t, p->gh), p->gs));
        const int32_t b2 = pt_sat((int64_t)bp + bp);
        s1 = pt_sat((int64_t)b2 - s1);
        const int32_t w = pt_ash(pt_m16(b2, p->g), p->gs);
        buf[j] = pt_sat((int64_t)(w >> 1) + s2);
        s2 = pt_sat((int64_t)s2 + w);
    }
    p->s1 = s1; p->s2 = s2;
}
#if defined(__bfin__) && !defined(PT_C_ONLY)
void pt_ring(pt_part *p, int32_t *acc, int n);                                   /* pt_ring.S */
void pt_lowpass(pt_part *p, int32_t *buf, int n);
#else
#define pt_ring pt_ring_c
#define pt_lowpass pt_lowpass_c
#endif

/* one particle over n samples at 44.1 kHz, added to acc (Q24). sync: a note's first block, a full click on the first
 * sample. The noise is run ahead to the next click; the band-pass rings up to it in one go. */
static inline void pt_particle(pt_part *p, const pt_knobs *k, uint32_t *rngp, int32_t *acc, int n, int sync)
{
    uint32_t rng = *rngp, th = sync ? 0xFFFFFFFFu : k->thr;
    int j = 0, win = -1;
    for (;;) {
        int e = j;
        for (; e < n; e++) {
            rng = rng * 1664525u + 1013904223u;
            if (__builtin_expect(rng <= th, 0)) break;
        }
        if (e > j) pt_ring(p, acc + j, e - j);
        if (e >= n) break;
        /* a click, its size 0 .. 1 (a note's: 1); the first in a window retunes the band-pass */
        int32_t s = 32767;
        if (th == k->thr) { s = (int32_t)((((rng << k->sh) >> 16) * k->rt) >> 16); if (s > 32767) s = 32767; }
        th = k->thr;
        if (e / PT_WINDOW != win) {
            win = e / PT_WINDOW;
            rng = rng * 1664525u + 1013904223u;
            pt_retune(p, k, (int32_t)rng);
        }
        /* this sample with the click x = g h pre_gain size in: bp + x, so s1 + 2 x and s2 + g 2 x */
        const int32_t xi = nr_mulhi(p->im << 1, s << 16);
        const int32_t x = p->xs >= 0 ? xi >> p->xs : xi << -p->xs;
        pt_ring(p, acc + e, 1);
        acc[e] += x;
        p->s1 += 2 * x;
        const int32_t w = pt_m16(2 * x, p->g);
        p->s2 += p->gs >= 0 ? w << p->gs : w >> -p->gs;
        j = e + 1;
    }
    *rngp = rng;
}

/* x / 2^s rounded towards zero, as Plaits' float to int16: what the memory holds dies away, with no offset left */
static inline int32_t pt_tz(int32_t x, int s) { return (x + ((x >> 31) & ((1 << s) - 1))) >> s; }

/* the diffuser's memory: a ring written backwards, so a cell d past where a line writes was written d samples ago;
 * while the note is young (fresh), silence where it has not written yet */
#define PT_AT(off)     (((wp) + (off)) & (PT_MEM - 1))
#define PT_TAP(off, d) ((!fresh || age >= (d)) ? (int32_t)mem[PT_AT(off)] : 0)
#define PT_PUT(off, a) (mem[PT_AT(off)] = (int16_t)nr_clamp(pt_tz(a, 10), -32768, 32767))

/* the diffuser over the n 44.1 kHz samples in buf (Q22), in place: n / 2 steps at 22.05 kHz */
static inline __attribute__((always_inline)) void pt_diffuse(pt_voice *v, const pt_knobs *k, int32_t *buf, int n,
                                                             int16_t *mem, const int fresh)
{
    /* the sweep, 0 .. 1: a smooth step up and down, 0.3 Hz */
    v->lfo += PT_LFO;
    const int32_t tr = (int32_t)(v->lfo >> 16), t = tr < 32768 ? tr : 65535 - tr;
    const int32_t l = (((t * t) >> 15) * (98304 - 2 * t)) >> 15;                 /* 3 t^2 - 2 t^3 */
    const int32_t o4 = PT_D4 + ((PT_D4M * l) >> 15), o7 = PT_D7 + ((PT_D7M * l) >> 15);
    const int i4 = o4 >> 8, f4 = o4 & 255, i7 = o7 >> 8, f7 = o7 & 255;
    const int32_t rt = k->drt, da = (k->amt - v->amt) / (n / 2);
    int32_t amt = v->amt, lp = v->dlp, wet0 = v->wet, wraw = v->wraw;
    int wp = v->wp, age = v->age;
    for (int j = 0; j < n; j += 2) {
        wp = (wp - 1) & (PT_MEM - 1);
        int32_t acc = (buf[j] + buf[j + 1]) >> 1, r, a, b;
        /* three all-passes, 0.625 */
        r = PT_TAP(PT_B2, PT_D1); acc += (r * 5) << 7; PT_PUT(0, acc); acc = (r << 10) - (acc >> 1) - (acc >> 3);
        r = PT_TAP(PT_B3, PT_D2); acc += (r * 5) << 7; PT_PUT(PT_B2, acc); acc = (r << 10) - (acc >> 1) - (acc >> 3);
        r = PT_TAP(PT_B4, PT_D3); acc += (r * 5) << 7; PT_PUT(PT_B3, acc); acc = (r << 10) - (acc >> 1) - (acc >> 3);
        /* the fourth, moving */
        a = PT_TAP(PT_B4 + i4, i4); b = PT_TAP(PT_B4 + i4 + 1, i4 + 1);
        r = (a << 8) + (b - a) * f4;                                             /* Q20 */
        acc += (r * 5) >> 1; PT_PUT(PT_B4, acc); acc = (r << 2) - (acc >> 1) - (acc >> 3);
        /* the loop: its delay back in, a low-pass, two all-passes, and round again */
        a = PT_TAP(PT_B7 + i7, i7); b = PT_TAP(PT_B7 + i7 + 1, i7 + 1);
        acc += (((a << 8) + (b - a) * f7) >> 8) * rt >> 5;
        lp = acc - pt_tz((acc - lp) * 3, 6);
        acc = lp;
        r = PT_TAP(PT_B6, PT_D5); acc -= (r * 5) << 7; PT_PUT(PT_B5, acc); acc = (r << 10) + (acc >> 1) + (acc >> 3);
        r = PT_TAP(PT_B7, PT_D6); acc += (r * 5) << 7; PT_PUT(PT_B6, acc); acc = (r << 10) - (acc >> 1) - (acc >> 3);
        PT_PUT(PT_B7, acc);
        const int32_t raw = nr_clamp(acc, -(1 << 26), (1 << 26) - 1) * 2;        /* +-16: the memory holds +-8 */
        const int32_t wet = raw + (((raw - wraw) * 5) >> 4);                     /* the treble lift (change 5) */
        wraw = raw;
        if (fresh) age++;
        /* the mix, at 44.1 kHz: the wet's halfway point, then the wet */
        amt += da;
        buf[j] += pt_m16(((wet0 + wet) >> 1) - buf[j], amt) << 1;
        buf[j + 1] += pt_m16(wet - buf[j + 1], amt) << 1;
        wet0 = wet;
    }
    v->amt = k->amt; v->dlp = lp; v->wet = wet0; v->wraw = wraw;
    v->wp = (uint16_t)wp; v->age = (uint16_t)age;
}
static __attribute__((noinline)) void pt_diffuse_old(pt_voice *v, const pt_knobs *k, int32_t *buf, int n, int16_t *mem)
{
    pt_diffuse(v, k, buf, n, mem, 0);
}
static __attribute__((noinline)) void pt_diffuse_young(pt_voice *v, const pt_knobs *k, int32_t *buf, int n,
                                                       int16_t *mem)
{
    pt_diffuse(v, k, buf, n, mem, 1);
}

/* the limiter on one 44.1 kHz sample x (Q22): twice in, the peak followed, and over 1 divided by it (rec: 1 / peak,
 * Q24, or 0 under 1) */
static inline __attribute__((always_inline)) int32_t pt_limit(int32_t x, int32_t *peak, int32_t *rec, int fresh_rec)
{
    const int32_t y = nr_clamp(x, -(1 << 28) + 1, (1 << 28) - 1) * 2;            /* up to 128 */
    const int32_t e = (y < 0 ? -y : y) - *peak;
    if (e > 0) *peak += (e >> 4) - (e >> 7);
    else { const int32_t q = e >> 16; *peak += q + (q >> 2) + (q >> 3) + (q >> 5); }
    if (fresh_rec) *rec = *peak > 1 << 22 ? nr_recip24(*peak << 2) : 0;
    return *rec ? nr_mulhi(y, *rec) << 8 : y;
}

/* n samples (n = PT_BLOCK; n / 2 are worked out), gain Q15 (the limiter's 0.8 applied too); mem: this voice's PT_MEM
 * int16s, its own from one block to the next (it need not start cleared) */
static inline void pt_render(pt_voice *v, const pt_knobs *k, int n, int32_t gain, int16_t *out, int16_t *mem)
{
    int32_t buf[PT_BLOCK / 2];
    const int h = n / 2;
    const int sync = v->start;
    if (sync) {                                               /* a note: from silence, all six thrown at once */
        v->start = 0;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
        for (int i = 0; i < PT_N; i++) v->p[i].s1 = v->p[i].s2 = 0;
        v->f.s1 = v->f.s2 = v->peak = v->last = v->dlp = v->wet = v->wraw = 0;
        v->age = 0;
        v->amt = k->amt;
    }
    for (int j = 0; j < h; j++) buf[j] = 0;
    for (int i = 0; i < PT_N; i++) pt_particle(&v->p[i], k, &v->rng, buf, h, sync);
    v->f.gh = k->fgh; v->f.rg = k->frg; v->f.g = k->fg; v->f.gs = k->fgs; v->f.rs = k->frs;
    pt_lowpass(&v->f, buf, h);
    if (k->amt | v->amt) {
        if (v->age >= PT_AGED) pt_diffuse_old(v, k, buf, h, mem); else pt_diffuse_young(v, k, buf, h, mem);
    } else v->age = 0;                                        /* not run: what it held is stale */
    /* the limiter, then up to 88.2 kHz */
    const int32_t og = (gain * PT_OUT_GAIN) >> 15;
    int32_t peak = v->peak, last = v->last, rec = 0;
    for (int j = 0; j < h; j++) {
        const int32_t lim = pt_limit(buf[j], &peak, &rec, !(j & 1));
        int32_t p = nr_clamp(lim >> 7, -40960, 40960) * og >> 7;     /* clipped at 1 / 0.8, as Plaits; Q15 << 8 */
        p = nr_clamp(p, -(32767 << 8), 32767 << 8);
        out[2 * j] = (int16_t)((last + p) >> 9);
        out[2 * j + 1] = (int16_t)(p >> 8);
        last = p;
    }
    v->peak = peak; v->last = last;
}

/* Plaits' AUX: the six particles' clicks themselves, n samples at 88.2 kHz from pt_knobs_make_aux's (or
 * pt_knobs_make's) knobs, gain Q15 */
static inline void pt_render_aux(pt_voice *v, const pt_knobs *k, int n, int32_t gain, int16_t *out)
{
    const uint32_t thr = k->thr >> 1;                         /* the same clicks a second at twice the rate */
    const int sh = k->sh + 1;
    const int32_t og = (gain * PT_AUX_GAIN) >> 15;
    uint32_t rng = v->rng;
    int32_t prev = v->aprev;
    int j = 0;
    if (v->start) {                                           /* a note: all six at once, full */
        v->start = 0;
        if (!rng) rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
        out[0] = (int16_t)nr_clamp((nr_clamp(PT_N * 32767 + prev, 0, 65535) * og) >> 15, -32768, 32767);
        prev = PT_N * 32767;
        j = 1;
    }
    for (; j < n; j++) {
        int32_t acc = 0;
        for (int i = 0; i < PT_N; i++) {
            rng = rng * 1664525u + 1013904223u;
            if (__builtin_expect(rng <= thr, 0)) acc += (int32_t)((((rng << sh) >> 16) * k->rt) >> 16);
        }
        out[j] = (int16_t)nr_clamp((nr_clamp(acc + prev, 0, 65535) * og) >> 15, -32768, 32767);
        prev = acc;
    }
    v->rng = rng; v->aprev = prev;
}
#endif
