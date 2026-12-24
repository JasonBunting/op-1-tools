/* Norn's swarm: Plaits' swarm engine (plaits/dsp/engine/swarm_engine.h and .cc, stmlib's polyblep and Limiter; Emilie
 * Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. Eight oscillators a note, each with its own
 * grain envelope: a slow random walk that picks a new pitch offset at the end of every grain. OUT (sw_render): eight
 * band-limited saws, then Plaits' limiter. Plaits' AUX (sw_render_aux): the same eight as sines, fading out towards
 * 12 kHz, no limiter.
 *   harmonics : the spread of the eight pitches (its cube): unison (left) to +-4 octaves and more (right)
 *   timbre    : the grains' rate: one about every 5 s (left) to about 200 a second (right), each of random length
 *   morph     : the grains' size: right of about 70 %, no grains, eight tones gliding from pitch to pitch; left of
 *               it, each oscillator sounds only for a window in the middle of its grain, at one pitch, the window
 *               shorter and shorter towards the left (a cloud of short grains)
 *
 * Rates. The oscillators run at 88.2 kHz. An oscillator's envelope, pitch and level are worked out once in SW_TICK
 * (22) samples, 4,009 times a second (Plaits: every 12 samples at 47.9 kHz, 3,989 a second), and both ramp in a line
 * to the next, as Plaits' do: with short grains the ramps' corners are part of the sound (their images sit around
 * 4 kHz), so the tick keeps Plaits' length and runs on across the OP-1's blocks of 128. Each of the eight is two
 * passes of its own over the block: its ticks, then its samples into a 32-bit sum.
 *
 * Numbers: an oscillator's level Q29 with 2^29 = Plaits' 1 / 8 (its top 13 bits times a 16-bit sample: the eight sum
 * to full scale 2^31, never past it), frequencies increments (2^32 = 88.2 kHz), a grain's phase 32 bits, its pitches
 * and the envelope's level Q15, the limiter Q22, knobs and gains Q15. Changes from Plaits:
 *   1. the tick is 22 samples at 88.2 kHz, 0.5 % shorter than Plaits'; a ramp's step a sample is a 32-bit product's
 *      top (it may end a few parts in 2^32 short of where it was going; the next starts from where it is);
 *   2. a note starts the voice's eight grains at random points with random pitches (what Plaits is in after running
 *      a while; fresh from Reset its first grain is the same eight pitches every time and starts silent, up to
 *      seconds at the left of timbre), their levels from Plaits' own 0.5 with no slow start, and the oscillators'
 *      phases from 0 as Plaits' Reset: with harmonics at 0 the eight stay one saw;
 *   3. TRIG patched (Plaits' burst mode: every grain restarted at 16 times the rate, each next one slower) is not
 *      here: this is the module with TRIG unpatched, a key starting it;
 *   4. the sines are read from the OP-1's 8,192-point table at the nearest point (Plaits: a two-multiply recursion
 *      whose tuning is up to 7 cents off); their fade is 1 - f / 11,968 Hz, as Plaits';
 *   5. a saw's step is smoothed as Plaits' (its polyBLEP), the place of the step from a table's reciprocal (within
 *      0.02 %); an oscillator is held at 0.7 Hz or above;
 *   6. the limiter (Plaits' out_gain -3: three times in, then 0.8) at 88.2 kHz: its rates scaled and made of shifts
 *      (attack 0.02734 for 0.02714 a sample, release 0.00001073 for 0.00001086), its 1 / peak from a table and worked
 *      out every fourth sample;
 *   7. a noise generator for each of the eight (stmlib's LCG; Plaits has one for all), seeded by voice and note.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SW_DSP_H
#define SW_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "fm_dsp.h"                       /* fm_mul16, fm_sin */

#define SW_BLOCK    128
#define SW_N        8                     /* oscillators a note */
#define SW_TICK     22                    /* samples between an oscillator's envelope steps (Plaits: 22.1) */
#define SW_TICKS    ((SW_BLOCK + SW_TICK - 1) / SW_TICK)   /* the most ticks that start in a block */
#define SW_PER_TICK 195225786             /* 2^32 / SW_TICK */
#define SW_FMAX     582795166u            /* Plaits' kMaxFrequency, 0.25 at 47.9 kHz (11,968 Hz), as an increment */
#define SW_FMIN     32768u                /* 0.67 Hz */
#define SW_OUT_GAIN 26214                 /* the limiter's 0.8 (Q15) */
#define SW_RATE1    224225047u            /* timbre at 1: 8,372 Hz x 0.025 a tick, Q32 */
#define SW_FCDEC    31130                 /* 0.95 (Q15) */

typedef struct {
    uint32_t inc[SW_N];                   /* each oscillator's increment before its grain's offset */
    int32_t octk[SW_N];                   /* octaves a grain's offset of 1 moves it, Q13 (up to +-5.33) */
    int32_t sr9[SW_N];                    /* Plaits' size ratio, Q9 (0.25 .. 32); 1 and above: grains */
    uint32_t rate;                        /* a grain's phase a tick at length 1, Q32 */
} sw_knobs;

typedef struct {
    uint32_t ph, eph;                     /* the oscillator's phase (a saw's: less a half); the grain's */
    uint32_t f;                           /* the increment now */
    int32_t g;                            /* the level now, Q29 */
    int32_t from, ival;                   /* the grain's pitch offsets: from, and how far to the next (Q15) */
    int32_t fm;                           /* its rate, 0.5 .. 2 (Q14) */
    int32_t amp, fc;                      /* the envelope's level and its slow start (Q15) */
    int32_t big;                          /* grains (size ratio >= 1) at the last tick */
    uint32_t dph;                         /* the grain's phase a tick */
    uint32_t ft;                          /* the increment the oscillator is on its way to */
    int32_t fade;                         /* AUX: 1 - ft / 11,968 Hz (Q15) */
    uint32_t rng;                         /* its own noise, so the eight can be worked out one after another */
    int32_t df, dg;                       /* the ramp in progress: the increment's and the level's steps a sample */
    uint32_t fr;                          /* and the increment it ends on */
} sw_part;

typedef struct {
    sw_part p[SW_N];
    uint32_t rng;                         /* the seed of the next note's eight */
    int32_t peak;                         /* the limiter (Q22) */
    int32_t carry;                        /* the saws' step smoothing owed to the next block's first sample */
    int32_t left;                         /* samples of the tick in progress still to come */
    uint8_t start;
} sw_voice;

static inline void sw_voice_note(sw_voice *v) { v->start = 1; }

/* harm, timbre, morph: the knobs 0 .. 32767; inc0: the note's increment at 88.2 kHz. AUX uses the same knobs. */
static inline void sw_knobs_make(sw_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    /* rank (rank + 0.01) / 4 for rank = (i - 3) / 3 (Q16), and 0.97^i (Q31) */
    static const uint16_t lin[SW_N] = { 16220, 7173, 1766, 0, 1875, 7391, 16548, 29346 };
    static const int32_t shrink[SW_N] = { 2147483647, 2083059139, 2020567364, 1959950343, 1901151833, 1844117278,
                                          1788793760, 1735129947 };
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    if (inc0 > 1u << 30) inc0 = 1u << 30;
    const int32_t spread = (((harm * harm) >> 15) * harm) >> 15;
    /* size ratio 0.25 x 2^(7 (1 - morph)) = 32 x 2^(-7 morph), Q30 with 2^30 = 32 */
    const int32_t size = nr_exp2n(morph * 14);
    for (int i = 0; i < SW_N; i++) {
        k->inc[i] = inc0 + (uint32_t)nr_mulhi((int32_t)inc0, ((spread * lin[i]) >> 15) << 16);
        k->octk[i] = (spread * (i - 3) * 10923) >> 15;                   /* 4 octaves x spread x rank */
        k->sr9[i] = nr_mulhi(size, shrink[i]) >> 15;
    }
    /* Plaits: NoteToFrequency(120 timbre) x 0.025 a sample */
    k->rate = (uint32_t)nr_mulhi((int32_t)SW_RATE1, nr_exp2n((32767 - timbre) * 20)) << 2;
}
static inline void sw_knobs_make_aux(sw_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    sw_knobs_make(k, harm, timbre, morph, inc0);
}

/* a note's start for one oscillator: its grain at a random point, between two random pitches */
static inline void sw_part_start(sw_part *p, const sw_knobs *k, int i, uint32_t *rng)
{
    p->ph = 0x80000000u;
    p->rng = nr_rand(rng) ^ ((uint32_t)i * 0x9E3779B9u);
    rng = &p->rng;
    p->eph = nr_rand(rng);
    p->from = (int32_t)(nr_rand(rng) >> 17);
    p->ival = (int32_t)(nr_rand(rng) >> 17) - p->from;
    p->fm = 8192 + ((int32_t)(nr_rand(rng) >> 17) * 3 >> 2);
    p->amp = 16384; p->fc = 0; p->g = 0; p->df = p->dg = 0;
    p->big = k->sr9[i] >= 512;
}

/* 16 x 16 -> 32 from the top halves of a and b, and from the bottom of a and the top of b (signed): on the Blackfin
 * one instruction, no shifts */
static inline __attribute__((always_inline)) int32_t sw_mul_hh(int32_t a, int32_t b)
{
#if defined(__bfin__)
    int32_t r;
    __asm__("%0 = %1.H * %2.H (IS);" : "=d"(r) : "d"(a), "d"(b));
    return r;
#else
    return (a >> 16) * (b >> 16);
#endif
}
static inline __attribute__((always_inline)) int32_t sw_mul_lh(int32_t a, int32_t b)
{
#if defined(__bfin__)
    int32_t r;
    __asm__("%0 = %1.L * %2.H (IS);" : "=d"(r) : "d"(a), "d"(b));
    return r;
#else
    return (int32_t)(int16_t)a * (b >> 16);
#endif
}

/* 2^(-i / 64), Q15 (the first held at 32767), and 2^24 / x for x = 256 .. 511 */
static const int16_t sw_exp2_tab[65] = {
    32767, 32415, 32066, 31720, 31379, 31041, 30706, 30376, 30048, 29725, 29405, 29088, 28774,
    28464, 28158, 27855, 27554, 27258, 26964, 26674, 26386, 26102, 25821, 25543, 25268, 24995,
    24726, 24460, 24196, 23936, 23678, 23423, 23170, 22921, 22674, 22430, 22188, 21949, 21713,
    21479, 21247, 21019, 20792, 20568, 20347, 20127, 19911, 19696, 19484, 19274, 19066, 18861,
    18658, 18457, 18258, 18061, 17867, 17674, 17484, 17296, 17109, 16925, 16743, 16562, 16384 };
static const uint16_t sw_recip_tab[256] = {
    65535, 65281, 65028, 64777, 64528, 64281, 64035, 63792, 63550, 63310, 63072, 62836, 62602,
    62369, 62138, 61909, 61681, 61455, 61231, 61008, 60787, 60568, 60350, 60133, 59919, 59705,
    59494, 59283, 59075, 58867, 58662, 58457, 58254, 58053, 57852, 57654, 57456, 57260, 57065,
    56872, 56680, 56489, 56299, 56111, 55924, 55738, 55554, 55370, 55188, 55007, 54828, 54649,
    54471, 54295, 54120, 53946, 53773, 53601, 53431, 53261, 53092, 52925, 52759, 52593, 52429,
    52265, 52103, 51942, 51782, 51622, 51464, 51306, 51150, 50995, 50840, 50686, 50534, 50382,
    50231, 50081, 49932, 49784, 49637, 49490, 49345, 49200, 49056, 48913, 48771, 48630, 48489,
    48349, 48210, 48072, 47935, 47798, 47663, 47528, 47393, 47260, 47127, 46995, 46864, 46733,
    46603, 46474, 46346, 46218, 46091, 45965, 45839, 45714, 45590, 45467, 45344, 45222, 45100,
    44979, 44859, 44739, 44620, 44502, 44384, 44267, 44151, 44035, 43919, 43805, 43691, 43577,
    43464, 43352, 43240, 43129, 43019, 42908, 42799, 42690, 42582, 42474, 42367, 42260, 42154,
    42048, 41943, 41838, 41734, 41631, 41528, 41425, 41323, 41222, 41121, 41020, 40920, 40820,
    40721, 40623, 40525, 40427, 40330, 40233, 40137, 40041, 39946, 39851, 39756, 39662, 39569,
    39476, 39383, 39291, 39199, 39108, 39017, 38926, 38836, 38746, 38657, 38568, 38480, 38392,
    38304, 38217, 38130, 38044, 37958, 37872, 37787, 37702, 37617, 37533, 37449, 37366, 37283,
    37200, 37118, 37036, 36954, 36873, 36792, 36712, 36631, 36552, 36472, 36393, 36314, 36236,
    36158, 36080, 36003, 35926, 35849, 35772, 35696, 35620, 35545, 35470, 35395, 35320, 35246,
    35172, 35099, 35026, 34953, 34880, 34808, 34735, 34664, 34592, 34521, 34450, 34380, 34309,
    34239, 34169, 34100, 34031, 33962, 33893, 33825, 33757, 33689, 33622, 33554, 33487, 33421,
    33354, 33288, 33222, 33157, 33091, 33026, 32961, 32897, 32832 };

/* an oscillator's increment for its grain's offset expo (Q15): inc x 2^(expo x octk), within 0.1 cent, from four
 * 16-bit multiplies; and AUX's fade for it */
static inline __attribute__((always_inline)) void sw_pitch(sw_part *p, const sw_knobs *k, int i, int32_t expo,
                                                           const int aux)
{
    const int32_t o = (expo * k->octk[i]) >> 12;                         /* octaves, Q16 */
    const int sh = o > 0 ? (o >> 16) + 1 : 0;                            /* 2^o = 2^sh x 2^(-x), x >= 0 */
    const int32_t x = (sh << 16) - o;
    const int j = (x >> 10) & 63;
    const int32_t a = sw_exp2_tab[j], r = a + (fm_mul16(sw_exp2_tab[j + 1] - a, x & 1023) >> 10);
    const uint32_t base = k->inc[i];
    const uint32_t m = (((uint32_t)fm_mul16((int32_t)(base >> 16), r) << 1) + (fm_mulu16(base & 0xFFFF, (uint32_t)r) >> 15))
                       >> (x >> 16);
    const uint32_t f = m >= SW_FMAX >> sh ? SW_FMAX : m << sh;
    p->ft = f < SW_FMIN ? SW_FMIN : f;
    if (aux) p->fade = 32767 - nr_clamp(nr_mulhi((int32_t)p->ft << 1, 241487 << 12) >> 13, 0, 32767);
}

/* one tick of an oscillator's grain (Plaits' GrainEnvelope::Step, amplitude and frequency): p->ft, p->amp and, for
 * AUX, p->fade for it. stale: the knobs may have moved since p->ft was worked out. */
static inline __attribute__((always_inline)) void sw_tick(sw_part *p, const sw_knobs *k, int i,
                                                          const int16_t *tab, int stale, const int aux)
{
    uint32_t *const rng = &p->rng;
    const uint32_t e0 = p->eph, e = e0 + p->dph;
    if (__builtin_expect(e < e0, 0)) {                                   /* the grain is over: the next pitch, length */
        p->from += p->ival;
        p->ival = (int32_t)(nr_rand(rng) >> 17) - p->from;
        p->fm = 8192 + ((int32_t)(nr_rand(rng) >> 17) * 3 >> 2);
        p->dph = (uint32_t)nr_mulhi((int32_t)k->rate, p->fm << 16) << 2;
        stale = 1;
    }
    p->eph = e;
    const int32_t sr9 = k->sr9[i], big = sr9 >= 512;
    int32_t target = 32767;
    if (big) {                                                           /* a Hann window in the grain's middle */
        const int32_t w = sw_mul_lh(sr9, (int32_t)(e ^ 0x80000000u));    /* (phase - 0.5) x ratio, Q25 */
        target = w >= 1 << 25 || w <= -(1 << 25) ? 0 : (32767 + fm_sin(tab, ((uint32_t)w << 6) + 0x40000000u)) >> 1;
        if (__builtin_expect(stale, 0)) sw_pitch(p, k, i, p->from, aux); /* one pitch a grain (Plaits: 0 .. 1) */
    } else sw_pitch(p, k, i, 2 * (p->from + (fm_mul16(p->ival, (int32_t)(e >> 17)) >> 15)) - 32768, aux);   /* a glide */
    int32_t pole = 16384;                                                /* Plaits: half the way a tick */
    if (__builtin_expect(big != p->big, 0)) { p->fc = 16384; p->big = big; }
    if (__builtin_expect(p->fc, 0)) {                                    /* the slow start after morph crosses over */
        p->fc = (p->fc * SW_FCDEC) >> 15;
        pole = 16384 - p->fc;
    }
    p->amp += fm_mul16(target - p->amp, pole) >> 15;
}

/* a saw's step, just taken (Plaits' polyBLEP): ph the phase after it (less a half), f the increment (2^15 and up),
 * gl the level's top bits; a[0] is the sample before the step, a[1] the one after */
static __attribute__((noinline)) void sw_blep(int32_t *a, uint32_t ph, uint32_t f, int32_t gl)
{
    const uint32_t u = ph ^ 0x80000000u;                                 /* how far past the step: 0 .. f */
    int s = 7;                                                           /* f >> s in 256 .. 511 */
    if (f >= 1u << 23) s = 15;
    if (f >> s >= 1u << 12) s += 4;
    if (f >> s >= 1u << 10) s += 2;
    if (f >> s >= 1u << 9) s += 1;
    int32_t t = (int32_t)(fm_mulu16(u >> (s - 6), sw_recip_tab[(f >> s) - 256]) >> 15);   /* u / f, Q15, within 0.4 % */
    if (t > 32767) t = 32767;
    const int32_t t1 = 32767 - t;
    a[0] -= fm_mul16(fm_mul16(t, t) >> 15, gl);
    a[1] += fm_mul16(fm_mul16(t1, t1) >> 15, gl);
}

/* an oscillator's nt ticks that start in this block: the increment and the level (Q29) each ends on */
static inline __attribute__((always_inline)) void sw_ticks_(sw_part *p, const sw_knobs *k, int i,
                                                            const int16_t *tab, uint32_t *ft, int32_t *gt, int nt,
                                                            const int aux)
{
    int stale = 1;
    p->dph = (uint32_t)nr_mulhi((int32_t)k->rate, p->fm << 16) << 2;
    for (int t = 0; t < nt; t++, stale = 0) {
        sw_tick(p, k, i, tab, stale, aux);
        ft[t] = p->ft;
        gt[t] = aux ? fm_mul16(p->amp, p->fade) >> 1 : p->amp << 14;
    }
}
static __attribute__((noinline)) void sw_ticks_saw(sw_part *p, const sw_knobs *k, int i,
                                                   const int16_t *tab, uint32_t *ft, int32_t *gt, int nt)
{
    sw_ticks_(p, k, i, tab, ft, gt, nt, 0);
}
static __attribute__((noinline)) void sw_ticks_sine(sw_part *p, const sw_knobs *k, int i,
                                                    const int16_t *tab, uint32_t *ft, int32_t *gt, int nt)
{
    sw_ticks_(p, k, i, tab, ft, gt, nt, 1);
}

/* (no-tree-scev-cprop: or GCC works out each run's last phase, increment and level again from formulas, 30
 * instructions a run, in place of the loop's own registers) */
#if defined(__GNUC__) && !defined(__clang__)
#define SW_PASS __attribute__((noinline, optimize("no-tree-scev-cprop")))
#else
#define SW_PASS __attribute__((noinline))
#endif

/* one oscillator's block of saw, added into a (Q31; a[n] is the next block's first sample): left samples of the ramp
 * in progress, then a ramp to each of ft / gt, SW_TICK samples each (the last as far as the block goes) */
static SW_PASS void sw_saw_pass(sw_part *p, const uint32_t *ft, const int32_t *gt, int32_t *a, int n, int left)
{
    uint32_t ph = p->ph, f = p->f, fr = p->fr;
    int32_t g = p->g, df = p->df, dg = p->dg;
    int len = left < n ? left : n;
    for (;;) {
        /* runs short enough to hold one step at the most: a tick's 22 samples under 3 kHz, 11 under 6, else 5 */
        const int run = __builtin_expect((f | fr) < 1u << 27, 1) ? SW_TICK : (f | fr) < 1u << 28 ? 11 : 5;
        n -= len;
        while (len > 0) {
            const int m = len < run ? len : run;
            const uint32_t f0 = f, ph0 = ph;
            int32_t *aw = 0;
            for (int c = 0; c < m; c++) {
                const uint32_t o = ph;
                f += (uint32_t)df; ph += f;
                a[c] += sw_mul_hh((int32_t)o, g);
                g += dg;
                aw = (int32_t)ph < (int32_t)o ? a + c : aw;
            }
            if (aw) {                                                    /* the step: the sample it fell after */
                const uint32_t w = (uint32_t)(aw - a) + 1;
                sw_blep(aw, ph0 + w * f0 + (uint32_t)df * (w * (w + 1) >> 1), f0 + w * (uint32_t)df,
                        (g - (int32_t)((uint32_t)m + 1 - w) * dg) >> 16);
            }
            a += m; len -= m;
        }
        if (n <= 0) break;
        fr = *ft++;                                                      /* the next tick */
        df = nr_mulhi((int32_t)fr - (int32_t)f, SW_PER_TICK);
        dg = nr_mulhi(*gt++ - g, SW_PER_TICK);
        len = n < SW_TICK ? n : SW_TICK;
    }
    p->ph = ph; p->f = f; p->g = g; p->fr = fr; p->df = df; p->dg = dg;
}

/* one oscillator's block of sine, added into a (Q31), the ramps as the saw's */
static SW_PASS void sw_sine_pass(sw_part *p, const uint32_t *ft, const int32_t *gt, int32_t *a, int n, int left,
                                 const int16_t *tab)
{
    uint32_t ph = p->ph, f = p->f;
    int32_t g = p->g, df = p->df, dg = p->dg;
    int len = left < n ? left : n;
    for (;;) {
        n -= len;
        for (int c = 0; c < len; c++) {
            f += (uint32_t)df; ph += f;
            const uint32_t q = ph >> 19;                                 /* fm_sin, the nearest point: one turn = 8192 */
            const int32_t sg = (int32_t)(q << 19) >> 31;
            const int32_t sn = tab[__builtin_abs((int32_t)(q << 20) >> 20)];
            a[c] += sw_mul_lh((sn ^ sg) - sg, g);
            g += dg;
        }
        a += len;
        if (n <= 0) break;
        df = nr_mulhi((int32_t)*ft++ - (int32_t)f, SW_PER_TICK);
        dg = nr_mulhi(*gt++ - g, SW_PER_TICK);
        len = n < SW_TICK ? n : SW_TICK;
    }
    p->ph = ph; p->f = f; p->g = g; p->df = df; p->dg = dg;
}

/* a block's start: a note's, if one is due (-> 1); *nt: the ticks that start in the block's n samples; -> v->left
 * as it was, and moves it on */
static inline int sw_begin(sw_voice *v, const sw_knobs *k, int n, int *left, int *nt)
{
    const int start = v->start;
    if (start) {
        v->start = 0;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
        for (int i = 0; i < SW_N; i++) sw_part_start(&v->p[i], k, i, &v->rng);
        v->peak = 1 << 21; v->carry = 0; v->left = 0;
    }
    const int l = v->left;
    *left = l;
    if (l >= n) { *nt = 0; v->left = l - n; }
    else {
        *nt = ((n - l + SW_TICK - 1) * 2979) >> 16;                        /* / 22, exact up to 1,000 (no divide call) */
        v->left = l + *nt * SW_TICK - n;
    }
    return start;
}

/* 1 / (1 + i / 128), Q15: the limiter's 1 / peak for peaks of 1 .. 3 */
static const int16_t sw_lim_tab[258] = {
    32767, 32514, 32264, 32018, 31775, 31536, 31301, 31069, 30840, 30615, 30394, 30175, 29959,
    29747, 29537, 29331, 29127, 28926, 28728, 28533, 28340, 28150, 27962, 27777, 27594, 27414,
    27236, 27060, 26887, 26715, 26546, 26379, 26214, 26052, 25891, 25732, 25575, 25420, 25267,
    25116, 24966, 24818, 24672, 24528, 24385, 24245, 24105, 23967, 23831, 23697, 23564, 23432,
    23302, 23173, 23046, 22920, 22795, 22672, 22550, 22429, 22310, 22192, 22075, 21960, 21845,
    21732, 21620, 21509, 21400, 21291, 21183, 21077, 20972, 20867, 20764, 20662, 20560, 20460,
    20361, 20262, 20165, 20068, 19973, 19878, 19784, 19692, 19600, 19508, 19418, 19329, 19240,
    19152, 19065, 18979, 18893, 18809, 18725, 18641, 18559, 18477, 18396, 18316, 18236, 18157,
    18079, 18001, 17924, 17848, 17772, 17697, 17623, 17549, 17476, 17404, 17332, 17261, 17190,
    17120, 17050, 16981, 16913, 16845, 16777, 16710, 16644, 16578, 16513, 16448, 16384, 16320,
    16257, 16194, 16132, 16070, 16009, 15948, 15888, 15828, 15768, 15709, 15650, 15592, 15534,
    15477, 15420, 15364, 15308, 15252, 15197, 15142, 15087, 15033, 14980, 14926, 14873, 14821,
    14769, 14717, 14665, 14614, 14564, 14513, 14463, 14413, 14364, 14315, 14266, 14218, 14170,
    14122, 14075, 14028, 13981, 13935, 13888, 13843, 13797, 13752, 13707, 13662, 13618, 13574,
    13530, 13487, 13443, 13400, 13358, 13315, 13273, 13231, 13190, 13148, 13107, 13066, 13026,
    12985, 12945, 12906, 12866, 12827, 12788, 12749, 12710, 12672, 12633, 12596, 12558, 12520,
    12483, 12446, 12409, 12373, 12336, 12300, 12264, 12228, 12193, 12157, 12122, 12087, 12053,
    12018, 11984, 11950, 11916, 11882, 11848, 11815, 11782, 11749, 11716, 11683, 11651, 11619,
    11586, 11555, 11523, 11491, 11460, 11429, 11398, 11367, 11336, 11305, 11275, 11245, 11215,
    11185, 11155, 11125, 11096, 11067, 11038, 11009, 10980, 10951, 10923, 10894 };

/* Plaits' limiter on a block (acc Q31 -> out): three times in, the peak followed, and over 1 divided by it; og: the
 * gain x 0.8 (Q15, 26214 at the most). The peak is followed on the larger of each two samples. */
static __attribute__((noinline)) int32_t sw_limit(const int32_t *acc, int16_t *out, int n, int32_t og, int32_t peak)
{
    for (int j = 0; j < n; j += 4, acc += 4, out += 4) {
        int32_t y[4];
        for (int c = 0; c < 4; c += 2) {
            const int32_t y0 = (acc[c] >> 9) * 3, y1 = (acc[c + 1] >> 9) * 3;   /* Q22, up to 3 */
            const int32_t m0 = y0 < 0 ? -y0 : y0, m1 = y1 < 0 ? -y1 : y1;
            const int32_t e = (m0 > m1 ? m0 : m1) - peak;
            peak += e > 0 ? (e >> 4) - (e >> 8) : fm_mul16(e >> 15, 25305) >> 15;
            y[c] = y0; y[c + 1] = y1;
        }
        if (peak > 1 << 22) {
            const int32_t x = nr_clamp(peak - (1 << 22), 0, (1 << 23) - 1), i = x >> 15;
            const int32_t a = sw_lim_tab[i], rec = a + (fm_mul16(sw_lim_tab[i + 1] - a, x & 32767) >> 15);
            for (int c = 0; c < 4; c++)                                  /* clipped at 1 / 0.8, as Plaits' output */
                out[c] = (int16_t)(fm_mul16(nr_clamp(fm_mul16(y[c] >> 9, rec) >> 14, -20480, 20480), og) >> 14);
        } else
            for (int c = 0; c < 4; c++) out[c] = (int16_t)(fm_mul16(nr_clamp(y[c] >> 8, -20480, 20480), og) >> 14);
    }
    return peak;
}

/* n samples (n = SW_BLOCK; any multiple of 4 up to it), gain Q15 (0 .. 32767; the limiter's 0.8 applied too); tab:
 * the quarter sine (op1_sin_tab() in a render; fm_sine_q on a host) */
static inline void sw_render(sw_voice *v, const sw_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    int32_t acc[SW_BLOCK + 1], gt[SW_TICKS];
    uint32_t ft[SW_TICKS];
    int left, nt;
    const int start = sw_begin(v, k, n, &left, &nt);
    acc[0] = v->carry;
    for (int j = 1; j <= n; j++) acc[j] = 0;
    for (int i = 0; i < SW_N; i++) {
        sw_ticks_saw(&v->p[i], k, i, tab, ft, gt, nt);
        if (start) v->p[i].f = v->p[i].fr = ft[0];
        sw_saw_pass(&v->p[i], ft, gt, acc, n, left);
    }
    v->carry = acc[n];
    v->peak = sw_limit(acc, out, n, (gain * SW_OUT_GAIN) >> 15, v->peak);
}

/* Plaits' AUX: the eight as sines, no limiter */
static inline void sw_render_aux(sw_voice *v, const sw_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    int32_t acc[SW_BLOCK], gt[SW_TICKS];
    uint32_t ft[SW_TICKS];
    int left, nt;
    const int start = sw_begin(v, k, n, &left, &nt);
    for (int j = 0; j < n; j++) acc[j] = 0;
    for (int i = 0; i < SW_N; i++) {
        sw_ticks_sine(&v->p[i], k, i, tab, ft, gt, nt);
        if (start) v->p[i].f = ft[0];
        sw_sine_pass(&v->p[i], ft, gt, acc, n, left, tab);
    }
    for (int j = 0; j < n; j++)
        out[j] = (int16_t)nr_clamp(fm_mul16(nr_clamp(acc[j] >> 16, -32767, 32767), gain) >> 15, -32767, 32767);
}

#endif
