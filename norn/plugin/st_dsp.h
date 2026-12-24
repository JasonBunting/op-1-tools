/* Norn's string: Plaits' inharmonic string engine (plaits/dsp/engine/string_engine.cc with
 * plaits/dsp/physical_modelling/string_voice.cc, string.cc/.h and delay_line.h, stmlib's Svf, DCBlocker and Limiter;
 * Emilie Gillet, MIT; see NOTICE) in integers for the OP-1. A plucked string: a burst of noise one period long goes
 * round a delay line through a damping filter. OUT (st_render): the string. Plaits' AUX (st_render_aux): the pluck
 * alone, the burst after its low-pass and before the string: a short chiff.
 *   harmonics : the string's flaw. Left of 24 %: a curved bridge, the pitch bending with the string's swing (a sitar's
 *               buzz, most at the far left). 24 .. 26 %: a plain string. Right of it: stiffness, the high harmonics
 *               sharper and sharper (a piano's wire, then a bar), and from 82 % the pitch shaken by noise as well
 *   timbre    : the brightness: the pluck's low-pass, and how long the high harmonics last
 *   morph     : the damping: a short muted pluck (left) to a long ring (right); the last 6 % never dies away
 * Plaits keeps three strings and gives each trigger the next one, so the last notes ring on under a new one. Here the
 * OP-1 already plays a voice a key, so a voice is ONE string and a key plucks it: a note starts its string from
 * silence (the string's memory is cleared), and the notes before it ring on in their own voices.
 *
 * Rates. The string runs at 44.1 kHz, half the voice's rate and close to Plaits' own 47.9 kHz: what the delay line's
 * interpolation and the filters do near the top of the band is part of the sound, and is nearly Plaits' this way.
 * Every frequency is kept in hertz; the two low-passes take Plaits' own g (its tan approximations) times the ratio of
 * the rates, which keeps what they do to the harmonics under their corner, and so the length of the ring, as Plaits'
 * (st_tables.h, gen_st.py). The output goes up to 88.2 kHz by halfway points, as modal's: it belongs with the models
 * norn.c's treble lift (nr_lift.h) is for, on both outputs. A block is split into runs no longer than the string's
 * delay, and a run is two small loops, not one: the read from the line (st_read_*), then the filters and the write
 * back (st_loop_*); the pluck, the stiff string's delays and the noise on them are loops of their own before that.
 *
 * Numbers: the string's signal Q26 in 32 bits (Plaits' 1 = 2^26; held to +-3.5 where Plaits holds +-20: a pluck is
 * +-1), in the line and in every filter state, so a long ring dies away smoothly instead of sticking at a 16-bit
 * line's last bits; delays Q16 samples; filter coefficients Q31; knobs and gains Q15. A 32 x 32 product is three
 * one-cycle 16 x 16 multiplies (nr_mulhi), a 32 x 16 two (st_mq). Changes from Plaits:
 *   1. 44.1 kHz for 47.9, in hertz; the delay is ramped over a block of 64 (Plaits: 12 at its rate);
 *   2. the damping filter and the pluck's low-pass (Plaits' state-variable low-pass at q 0.5) are each two one-poles in
 *      a row: the same response (q 0.5 is a double real pole), without the division;
 *   3. the DC blocker keeps Plaits' pole, 1 - 20 / 47,872, by shifts (1 - 2^-11 + 2^-14 + 2^-17), not its corner in
 *      hertz: it lifts everything above its corner by half of that a turn of the string, which is what sets how
 *      the ring that never dies away slowly swells (Plaits' does too);
 *   4. the curved bridge's pull on the delay is held to +-25 % and the delay to 2 .. 1021 samples;
 *   5. whether the stiff string has room for its allpass (its delay and the line's both 4 samples or more) is decided
 *      once a block, not a sample, and without it the noise on the pitch is left out (notes above about 2 kHz);
 *   6. a note below 43.2 Hz (F1; Plaits: 46.9 Hz) plays as Plaits plays its own: the string at its longest, stepped
 *      at a lower rate and joined by straight lines; the pluck is then worked out at that lower rate too;
 *   7. the limiter (Plaits' out_gain -1: the limiter, then 0.8) at 44.1 kHz, as modal's.
 * Memory: st_voice is 76 bytes; the line and the allpass's line are ST_MEM 32-bit words (5,120 bytes) a voice, handed
 * to the render calls (they must be 4-byte aligned: declare them int32_t). Scratch: 512 bytes on the stack and 1,152
 * static, shared by the voices (they render one after another).
 * Cost, simulator packets a 128-sample block (bcore emu --count-packets; not measured on the device): OUT 16,000 for
 * most notes and settings, 18,000 to 19,500 with the noise on the pitch, up to 25,700 where the runs get short (above
 * about 4 kHz); the block a note starts in 4,000 more (the memory's clearing and the pluck); AUX 3,000 (5,300 in a
 * note's first block). Against Plaits (test/st_ref.cc, 48 plucks a setting): the pitch within half a cent of Plaits'
 * own (which is flat at the top: 16 cents at note 96), the bands within 2.5 dB but where a band falls between two
 * partials.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef ST_DSP_H
#define ST_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "fm_dsp.h"                       /* fm_mul16 */
#include "md_dsp.h"                       /* md_hrecip_tab, MD_LIM_ATT, MD_LIM_REL: the limiter's, at 44.1 kHz */
#include "st_tables.h"

#define ST_BLOCK    128                   /* the voice's block at 88.2 kHz */
#define ST_N        64                    /* the string's, at 44.1 kHz */
#define ST_LINE     1024                  /* Plaits' kDelayLineSize */
#define ST_STRETCH  256                   /* and the allpass's, a quarter of it */
#define ST_MEM      (ST_LINE + ST_STRETCH)   /* int32_t words a voice */
#define ST_HOLD     (7 << 25)             /* 3.5, Q26 */
#define ST_BRIDGE   1677722               /* 0.025, Q26 */
#define ST_DLONG    (1020 << 16)          /* Plaits' longest and shortest delays, Q16 */
#define ST_DSHORT   (4 << 16)
#define ST_F499     2143188680u           /* 0.499 and 0.4999 of Plaits' rate, Q32 */
#define ST_F4999    2147054175u
#define ST_OUT_GAIN 26214                 /* the limiter's 0.8 */
#define ST_AUX_GAIN 26214                 /* Plaits' aux_gain, 0.8 */

typedef struct {
    int32_t D;                            /* the delay to reach by the block's end, Q16 samples at 44.1 kHz */
    int32_t G;                            /* the damping one-poles' coefficient, Q31 */
    int32_t gex;                          /* the pluck's low-pass's, Q31 (a note keeps the one it started with) */
    int32_t burst;                        /* the pluck's noise: a period, in samples */
    uint32_t ratio;                       /* the string's steps a 44.1 kHz sample, Q16: 65536 but below 43.2 Hz */
    int32_t curv;                         /* the curved bridge's amount, Q21 (0 .. 0.01) */
    int32_t M, sp, cg;                    /* stiffness: the line's share of the delay, the allpass's (Q15), its gain */
    int32_t namt, nc;                     /* the noise on the pitch: its amount (Q25) and its one-pole (Q15) */
    uint8_t stiff;                        /* the read through the allpass */
} st_knobs;

typedef struct {
    int32_t s1, s2;                       /* the damping filter, Q26 */
    int32_t dcx, dcy;                     /* the DC blocker */
    int32_t e1, e2;                       /* the pluck's low-pass */
    int32_t gex;
    int32_t D;                            /* the delay now */
    int32_t cbm;                          /* the bridge's pull on the next sample's delay, Q15 */
    int32_t dn;                           /* the pitch's noise, filtered, Q26 */
    int32_t o0, o1;                       /* below 43.2 Hz: the string's last two steps, and the place between them */
    uint32_t sph;
    int32_t peak, last;                   /* the limiter (Q24); the last sample out (the halfway points) */
    uint32_t rng;
    int32_t rem;                          /* the pluck's noise still to come */
    uint16_t wp, swp;                     /* where the two lines are written next (downwards) */
    uint8_t start, live, exc;
} st_voice;

static inline void st_voice_note(st_voice *v) { v->start = 1; }

/* a x c >> 15: a 32 bits, c 16 (either sign), two 16 x 16 multiplies; within 2 of the exact product's floor */
static inline __attribute__((always_inline)) int32_t st_mq(int32_t a, int32_t c)
{
    return fm_mul16(a >> 16, c) * 2 + (fm_mul16((int32_t)(((uint32_t)a & 0xFFFF) >> 1), c) >> 14);
}

/* a one-pole's G (Q31) for f (Plaits' units, Q32, up to 0.5) from one of st_tables.h's */
static inline int32_t st_g(const uint16_t *tab, uint32_t f)
{
    const uint32_t i = f >> 23, fr = (f >> 8) & 0x7FFF;
    const int32_t a = tab[i], t = a + (((tab[i + 1] - a) * (int32_t)fr) >> 15);
    return (int32_t)((((f >> 16) * (uint32_t)t) << 1) + (((f & 0xFFFF) * (uint32_t)t) >> 15));
}

/* harm, timbre, morph: the knobs 0 .. 32767; inc0: the note's increment at 88.2 kHz. AUX uses the same knobs. */
static inline void st_knobs_make(st_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    if (inc0 > 1u << 30) inc0 = 1u << 30;
    if (inc0 < 4096) inc0 = 4096;
    /* Plaits' accent, 0.8 with LEVEL unpatched: brightness (timbre^2) and damping each go a fifth of the way to 1 */
    int32_t b = 6554 + ((((timbre * timbre) >> 15) * 26214) >> 15);
    const int32_t d = 6554 + ((morph * 26214) >> 15);
    /* -1 .. 0: the bridge; 0 .. 1: stiffness */
    const int32_t nl = harm < 7864 ? ((harm - 7864) * 4266) >> 10 : harm > 8520 ? ((harm - 8520) * 22140) >> 14 : 0;
    /* the note in Plaits' units (hz / 47,872.34), Q32 */
    const uint64_t f0w = ((uint64_t)inc0 * 3956528443u) >> 31;
    const uint32_t f0 = f0w > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)f0w;
    /* the pluck's low-pass: 4 f0 x 2^(6 (b (2 - b) - 0.5)) */
    const int32_t bb = ((b * (65536 - b)) >> 15) - 16384;
    uint32_t fe = nr_inc_semis(f0, 24 * 256 + ((bb * 72) >> 7));
    if (fe > ST_F499) fe = ST_F499;
    k->gex = st_g(st_gdirty, fe);
    /* the damping filter: 12 + 60 d^2 + 24 b semitones over the note, 84 at the most */
    int32_t c8 = 12 * 256 + ((((d * d) >> 15) * 60) >> 7) + ((b * 24) >> 7);
    if (c8 > 84 * 256) c8 = 84 * 256;
    uint32_t df = nr_inc_semis(f0, c8);
    if (df > ST_F499) df = ST_F499;
    if (d >= 31130) {                                                    /* 0.95 and up: towards no damping at all */
        const int32_t ti = nr_clamp((d - 31130) * 20, 0, 32768);
        b += ((32768 - b) * ti) >> 15;
        df += ((ST_F4999 - df) >> 15) * (uint32_t)ti;
        c8 += ((128 * 256 - c8) * ti) >> 15;
    }
    k->G = st_g(st_gfast, df);
    const int32_t sa = st_shift[c8 >> 8], shift = sa + (((st_shift[(c8 >> 8) + 1] - sa) * (c8 & 255)) >> 8);
    /* the period at 44.1 kHz, 2^31 / inc0, Q16 */
    const uint32_t q = 0x80000000u / inc0, r = 0x80000000u - q * inc0;
    int32_t delay;
    if (q >= 1020) {                                                     /* below 43.2 Hz */
        delay = ST_DLONG; k->burst = 1020;
        const uint32_t ratio = (1020u * inc0) >> 15;
        k->ratio = ratio > 65536 ? 65536 : ratio;
    } else {
        int s = 0;
        while (r >> s >= 65536) s++;
        delay = (int32_t)((q << 16) + ((r >> s) << 16) / (inc0 >> s));
        if (delay < ST_DSHORT) delay = ST_DSHORT;
        k->burst = (int32_t)q; k->ratio = 65536;
    }
    k->D = (delay >> 16) * shift + (int32_t)(((uint32_t)(delay & 0xFFFF) * (uint32_t)shift) >> 16);
    k->curv = 0; k->stiff = 0; k->namt = 0; k->nc = 0; k->M = 32767; k->sp = 0; k->cg = 0;
    if (nl <= 0) k->curv = (((nl * nl) >> 15) * 20972) >> 15;            /* 0.01 nl^2 */
    else {
        const int32_t sp = (((nl * (65536 - nl)) >> 15) * 7373) >> 15;   /* 0.225 nl (2 - nl) */
        const int32_t corr = nr_clamp(((delay >> 8) * 3804) >> 16, 4096, 8602);   /* 160 Hz periods, 1 .. 2.1, Q12 */
        const int32_t kk = ((13369 - ((sp * 10093) >> 15)) * corr) >> 12;         /* (0.408 - 0.308 sp) corr */
        k->sp = sp;
        k->M = 32768 - ((sp * kk) >> 15);
        k->cg = -(20251 * nl) / (4915 + nl);                             /* -0.618 nl / (0.15 + nl) */
        k->stiff = st_mq(k->D, sp) >= ST_DSHORT && st_mq(k->D, k->M) >= ST_DSHORT;
        if (nl > 24576 && k->stiff) {
            const int32_t qn = (nl - 24576) * 4, q2 = (qn * qn) >> 15;
            k->namt = (q2 * 3277) >> 5;                                  /* 0.1 (4 (nl - 0.75))^2 */
            k->nc = nr_clamp(((1966 + ((((b * b) >> 15) * 30802) >> 15)) * 35570) >> 15, 0, 32767);
        }
    }
}
static inline void st_knobs_make_aux(st_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    st_knobs_make(k, harm, timbre, morph, inc0);
}

/* a note: the string from silence */
static __attribute__((noinline)) void st_begin(st_voice *v, const st_knobs *k, int32_t *mem)
{
    if (mem) for (int i = 0; i < ST_MEM; i++) mem[i] = 0;
    v->s1 = v->s2 = v->dcx = v->dcy = v->e1 = v->e2 = 0;
    v->cbm = 0; v->dn = 0; v->o0 = v->o1 = 0; v->sph = 65536;
    v->wp = v->swp = 0;
    v->D = k->D; v->gex = k->gex; v->rem = k->burst;
    if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    if (!v->live) { v->peak = 1 << 23; v->last = 0; }
    v->start = 0; v->live = 1; v->exc = 1;
}

/* the pluck: nt samples of noise (while any is left) through its low-pass, Q26 */
static __attribute__((noinline)) void st_excite(st_voice *v, int32_t *e, int nt)
{
    const int32_t G = v->gex;
    int32_t s1 = v->e1, s2 = v->e2;
    uint32_t rng = v->rng;
    const int nb = v->rem < nt ? v->rem : nt;
    v->rem -= nb;
    for (int j = 0; j < nb; j++) {
        const int32_t x = (int32_t)nr_rand(&rng) >> 5;
        const int32_t v1 = nr_mulhi(x - s1, G) * 2, t = v1 + s1;
        s1 = t + v1;
        const int32_t v2 = nr_mulhi(t - s2, G) * 2, u = v2 + s2;
        s2 = u + v2;
        e[j] = u;
    }
    for (int j = nb; j < nt; j++) {
        const int32_t v1 = nr_mulhi(-s1, G) * 2, t = v1 + s1;
        s1 = t + v1;
        const int32_t v2 = nr_mulhi(t - s2, G) * 2, u = v2 + s2;
        s2 = u + v2;
        e[j] = u;
    }
    if (!v->rem && s1 > -256 && s1 < 256 && s2 > -256 && s2 < 256) { v->exc = 0; s1 = s2 = 0; }
    v->e1 = s1; v->e2 = s2; v->rng = rng;
}

/* The line's read for m samples, the plain string and the curved bridge: the delay on its way to the block's (dD a
 * sample), pulled by the bridge (Plaits: 2 max(|s| - 0.025, 0), x 1.5 and the other way under 0, x curv, from the
 * sample just read), then Plaits' Hermite read. wp: where the line is written next; sample c reads as if c more had
 * been written. -> the bridge's pull for the next sample. */
static __attribute__((noinline)) int32_t st_read_bridge(const int32_t *line, uint32_t wp, int32_t *pD, int32_t dD,
                                                        int32_t cbm, int32_t curv, int32_t *r, int m)
{
    int32_t D = *pD;
    for (int c = 0; c < m; c++) {
        D += dD;
        const int32_t dm = nr_clamp(D - (fm_mul16(D >> 11, cbm) >> 4), 2 << 16, 1021 << 16);
        const uint32_t t = wp - (uint32_t)c + (uint32_t)(dm >> 16);
        const int32_t f = (dm & 0xFFFF) >> 1;
        const int32_t xm1 = line[(t - 1) & (ST_LINE - 1)], x0 = line[t & (ST_LINE - 1)];
        const int32_t x1 = line[(t + 1) & (ST_LINE - 1)], x2 = line[(t + 2) & (ST_LINE - 1)];
        const int32_t cc = (x1 - xm1) >> 1, vv = x0 - x1, w = cc + vv, a = w + vv + ((x2 - x0) >> 1), bn = w + a;
        const int32_t y = st_mq(st_mq(st_mq(a, f) - bn, f) + cc, f) + x0;
        r[c] = y;
        int32_t val = (y < 0 ? -y : y) - ST_BRIDGE;
        val = val < 0 ? 0 : val > 3 << 26 ? 3 << 26 : val;
        const int32_t cb = y > 0 ? val * 2 : -(val * 3);
        cbm = nr_clamp(fm_mul16(cb >> 15, curv) >> 17, -8192, 8192);
    }
    *pD = D;
    return cbm;
}

/* the stiff string's delays for nt samples: the line's (Q16) and the allpass's (whole samples), from the delay on its
 * way and, with nz, the noise on it (Q19) */
static __attribute__((noinline)) int32_t st_delays(int32_t D, int32_t dD, const int32_t *nz, int32_t M, int32_t sp,
                                                   int32_t *md, int16_t *ad, int nt)
{
    for (int j = 0; j < nt; j++) {
        D += dD;
        const int32_t dm = nz ? nr_clamp(D + (fm_mul16(D >> 11, nz[j]) >> 8), 2 << 16, 1021 << 16) : D;
        md[j] = nr_clamp(st_mq(dm, M), 2 << 16, 1021 << 16);
        ad[j] = (int16_t)nr_clamp(fm_mul16(dm >> 11, sp) >> 20, 1, ST_STRETCH - 2);
    }
    return D;
}

/* the noise on a stiff string's pitch (Plaits' dispersion noise): +-0.5 through a one-pole, x its amount -> Q19 */
static __attribute__((noinline)) void st_noise(st_voice *v, const st_knobs *k, int32_t *nz, int nt)
{
    int32_t dn = v->dn;
    uint32_t rng = v->rng;
    const int32_t nc = k->nc, namt = k->namt;
    for (int j = 0; j < nt; j++) {
        dn += st_mq(((int32_t)nr_rand(&rng) >> 6) - dn, nc);
        nz[j] = nr_mulhi(dn, namt);
    }
    v->dn = dn; v->rng = rng;
}

/* the stiff string's read for m samples: the line at its share of the delay, between two points, then Plaits' allpass
 * on its own line (read ad back; write s + g read; out read - g write) */
static __attribute__((noinline)) void st_read_stiff(const int32_t *line, uint32_t wp, int32_t *sl, uint32_t swp,
                                                    const int32_t *md, const int16_t *ad, int32_t cg, int32_t *r, int m)
{
    for (int c = 0; c < m; c++) {
        const uint32_t t = wp - (uint32_t)c + (uint32_t)(md[c] >> 16);
        const int32_t a = line[t & (ST_LINE - 1)], b = line[(t + 1) & (ST_LINE - 1)];
        const int32_t x = a + st_mq(b - a, (md[c] & 0xFFFF) >> 1);
        const uint32_t sw = swp - (uint32_t)c;
        const int32_t rd = sl[(sw + (uint32_t)ad[c]) & (ST_STRETCH - 1)];
        const int32_t wr = x + st_mq(rd, cg);
        sl[sw & (ST_STRETCH - 1)] = wr;
        r[c] = rd - st_mq(wr, cg);
    }
}

/* the rest of the loop for m samples: the pluck added (e, or none), Plaits' hold, the DC blocker, the damping filter,
 * and the write back, downwards from dst, and out to s */
static inline __attribute__((always_inline)) void st_loop_(st_voice *v, int32_t G, const int32_t *r, const int32_t *e,
                                                           int32_t *dst, int32_t *s, int m, const int pluck)
{
    int32_t s1 = v->s1, s2 = v->s2, xp = v->dcx, y = v->dcy;
    for (int c = 0; c < m; c++) {
        const int32_t x = nr_clamp(pluck ? r[c] + e[c] : r[c], -ST_HOLD, ST_HOLD);
        y += x - xp - ((y >> 11) - (y >> 14) - (y >> 17));
        xp = x;
        const int32_t v1 = nr_mulhi(y - s1, G) * 2, t = v1 + s1;
        s1 = t + v1;
        const int32_t v2 = nr_mulhi(t - s2, G) * 2;
        const int32_t u = nr_clamp(v2 + s2, -ST_HOLD, ST_HOLD);
        s2 = u + v2;
        *dst-- = u;
        s[c] = u;
    }
    v->s1 = s1; v->s2 = s2; v->dcx = xp; v->dcy = y;
}
static __attribute__((noinline)) void st_loop_pluck(st_voice *v, int32_t G, const int32_t *r, const int32_t *e,
                                                    int32_t *dst, int32_t *s, int m)
{
    st_loop_(v, G, r, e, dst, s, m, 1);
}
static __attribute__((noinline)) void st_loop_ring(st_voice *v, int32_t G, const int32_t *r, int32_t *dst, int32_t *s,
                                                   int m)
{
    st_loop_(v, G, r, 0, dst, s, m, 0);
}

/* scratch for a block, shared: the OP-1 renders its voices one after another */
static int32_t st_r[ST_N], st_md[ST_N], st_nz[ST_N], st_yy[ST_N];
static int16_t st_ad[ST_N];

/* nt samples of the string into s (Q26); e: the pluck, or none */
static __attribute__((noinline)) void st_string(st_voice *v, const st_knobs *k, const int32_t *e, int32_t *s, int nt,
                                                int32_t *mem)
{
    int32_t *const r = st_r, *const md = st_md, *const nz = st_nz;
    int16_t *const ad = st_ad;
    int32_t *const line = mem, *const sl = mem + ST_LINE;
    const int32_t dD = (k->D - v->D) >> 6;
    const int32_t dmin = (k->D < v->D ? k->D : v->D) >> 16;
    int lim;
    int32_t D = v->D;
    if (k->stiff) {
        /* a run reads nothing written in it: shorter than the line's delay and the allpass's, the noise's 5 % off */
        const int32_t a = ((dmin * k->M) >> 15) * 15 >> 4, b = ((dmin * k->sp) >> 15) * 15 >> 4;
        lim = (a < b ? a : b) - 2;
        if (k->namt) st_noise(v, k, nz, nt);
        v->D = st_delays(D, dD, k->namt ? nz : 0, k->M, k->sp, md, ad, nt);
    } else lim = (dmin * 3 >> 2) - 3;                                    /* the bridge's 25 % off, Hermite's point */
    lim = lim < 1 ? 1 : lim > ST_N ? ST_N : lim;
    uint32_t wp = v->wp, swp = v->swp;
    for (int done = 0; done < nt;) {
        int m = nt - done;
        if (m > lim) m = lim;
        if (m > (int)wp + 1) m = (int)wp + 1;                            /* the write stays in one piece */
        if (k->stiff) st_read_stiff(line, wp, sl, swp, md + done, ad + done, k->cg, r, m);
        else v->cbm = st_read_bridge(line, wp, &D, dD, v->cbm, k->curv, r, m);
        if (e) st_loop_pluck(v, k->G, r, e + done, line + wp, s + done, m);
        else st_loop_ring(v, k->G, r, line + wp, s + done, m);
        wp = (wp - (uint32_t)m) & (ST_LINE - 1);
        swp = (swp - (uint32_t)m) & (ST_STRETCH - 1);
        done += m;
    }
    if (!k->stiff) v->D = D;
    if (k->ratio >= 65536 && nt == ST_N) v->D = k->D;                    /* the ramp's rounding */
    v->wp = (uint16_t)wp; v->swp = (uint16_t)swp;
}

/* below 43.2 Hz: N samples at 44.1 kHz from the string's nt steps s, by straight lines (Plaits' own way) */
static __attribute__((noinline)) void st_slow(st_voice *v, uint32_t ratio, const int32_t *s, int32_t *y, int N)
{
    uint32_t ph = v->sph;
    int32_t o0 = v->o0, o1 = v->o1;
    for (int j = 0; j < N; j++) {
        ph += ratio;
        if (ph > 65536) { ph -= 65536; o1 = o0; o0 = *s++; }
        y[j] = o1 + st_mq(o0 - o1, (int32_t)(ph >> 1) > 32767 ? 32767 : (int32_t)(ph >> 1));
    }
    v->sph = ph; v->o0 = o0; v->o1 = o1;
}

/* the block's start -> the string's steps in it (N but below 43.2 Hz), or -1: no note yet, silence */
static inline int st_steps(st_voice *v, const st_knobs *k, int N, int16_t *out, int n, int32_t *mem)
{
    if (v->start) st_begin(v, k, mem);
    if (!v->live) {
        for (int j = 0; j < n; j++) out[j] = 0;
        return -1;
    }
    if (k->ratio >= 65536) { v->sph = 65536; return N; }
    return (int)((v->sph + (uint32_t)N * k->ratio - 1) >> 16);
}

/* n = ST_BLOCK samples at 88.2 kHz (n / 2 are worked out), gain Q15 (the limiter's 0.8 applied too); mem: this
 * voice's ST_MEM words (cleared here at each note) */
static inline void st_render(st_voice *v, const st_knobs *k, int n, int32_t gain, int16_t *out, int32_t *mem)
{
    const int N = n >> 1;
    int32_t e[ST_N], s[ST_N], *const yy = st_yy;
    const int nt = st_steps(v, k, N, out, n, mem);
    if (nt < 0) return;
    const int pluck = v->exc;
    if (pluck && nt) st_excite(v, e, nt);
    if (nt) st_string(v, k, pluck ? e : 0, s, nt, mem);
    const int32_t *y = s;
    if (k->ratio < 65536) { st_slow(v, k->ratio, s, yy, N); y = yy; }
    /* Plaits' limiter at 44.1 kHz (as md_dsp.h), then up to 88.2 kHz by halfway points */
    const int32_t og = (gain * ST_OUT_GAIN) >> 15;
    int32_t peak = v->peak, last = v->last;
    for (int j = 0; j < N; j++) {
        const int32_t x = y[j] >> 2;                                     /* Q24 */
        const int32_t a = x < 0 ? -x : x, er = a - peak;
        peak += nr_mulhi(er, er > 0 ? MD_LIM_ATT << 2 : MD_LIM_REL << 2);
        int32_t gq = og << 16;
        if (__builtin_expect(peak > 1 << 24, 0)) {                       /* peak = X 2^(6 - sh), X in [1, 2) Q30 */
            const int sh = __builtin_clrsb(peak), xx = peak << sh;
            const int32_t i = (xx >> 24) - 64, fr = (xx >> 16) & 255;
            const int32_t rc = md_hrecip_tab[i] - (((md_hrecip_tab[i] - md_hrecip_tab[i + 1]) * fr) >> 8);
            gq = (og * rc) >> (6 - sh);
        }
        const int32_t p = nr_mulhi(x, gq);                               /* Q15 << 8 */
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->peak = peak; v->last = last;
}

/* Plaits' AUX: the pluck after its low-pass (aux_gain applied; no limiter, clipped at full scale after the gain, as
 * Plaits' output is). The string is not run; mem is not used (0 will do). */
static inline void st_render_aux(st_voice *v, const st_knobs *k, int n, int32_t gain, int16_t *out, int32_t *mem)
{
    (void)mem;
    const int N = n >> 1;
    int32_t e[ST_N], *const yy = st_yy;
    const int nt = st_steps(v, k, N, out, n, 0);
    if (nt < 0) return;
    const int pluck = v->exc;
    if (pluck && nt) st_excite(v, e, nt);
    else for (int j = 0; j < nt; j++) e[j] = 0;
    const int32_t *y = e;
    if (k->ratio < 65536) { st_slow(v, k->ratio, e, yy, N); y = yy; }
    const int32_t gq = ((gain * ST_AUX_GAIN) >> 15) << 16;
    int32_t last = v->last;
    for (int j = 0; j < N; j++) {
        const int32_t x = nr_clamp(y[j] >> 2, -(5 << 22), 5 << 22);     /* Q24, held to +-1.25: x 0.8 is full scale */
        const int32_t p = nr_mulhi(x, gq);
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->last = last;
}
#endif
