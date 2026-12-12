/* Norn's harmonic model: Plaits' additive engine (plaits/dsp/engine/additive_engine.cc with
 * plaits/dsp/oscillator/harmonic_oscillator.h; Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz
 * voices. OUT (hm_render): 24 harmonics of the note, their levels a window drawn over the series. Plaits' AUX
 * (hm_render_aux): the same window over eight organ drawbars instead, harmonics 1, 2, 3, 4, 6, 8, 10 and 12.
 *   harmonics : bumps in the window: one smooth peak (left) to a comb of peaks, up to 16 across it (right)
 *   timbre    : where the window sits: the lowest harmonics (left) to the highest (right)
 *   morph     : the window's width: every harmonic, flat (left) to one or two alone (right)
 * The same three on AUX, over its eight drawbars.
 * The levels follow the knobs through Plaits' own normalising smoother: at once where the window is tall, in a
 * quarter of a second or more where it is low, and where it leaves every harmonic nearly silent the spectrum stays
 * as it was. They always add up to 1.
 *
 * Numbers: the window's place and width Q20 / Q29, its gains Q28 relative to the largest with a power of two beside
 * them; the smoothed levels Q26 (a level and its gain's step stay under 1 + 23.8, 32 bits; their sum is kept in two
 * words); the harmonics' levels as played Q15, summing to at most 1; the half-angle sine Q15, the harmonics made
 * from it kept Q30 (|h| <= 1.01; the recurrence's other terms reach 2.02 and wrap, which the sums undo) and used
 * Q14; the sum of 24 products Q29, at most 1.01 x 2^29, in the 40-bit accumulator. Changes from Plaits:
 *   1. the sample rate: 88.2 kHz where Plaits runs at 47.9 kHz. Each harmonic still fades towards Plaits' own
 *      Nyquist (level x (1 - f / 23,936 Hz), silent above), so the spectrum is Plaits' at every pitch;
 *   2. the smoother runs once a 128-sample block where Plaits runs it every 12 samples, 5.79 times as often: one
 *      round with its coefficient 0.001 x 5.79 (the same time constants, to first order). Where the window is so
 *      low that the levels take seconds to follow, its gains are added every 8th .. 4,096th block, that many times
 *      over, to keep their small differences;
 *   3. a voice with no levels yet (a new one, or one whose window was empty) takes the window's shape at once, at
 *      full level, where Plaits climbs to it from nothing over its first three rounds (0.75 ms);
 *   4. the levels move in eight steps of 16 samples across a block (Plaits: a line across its 12);
 *   5. the window's sine and the note's are the OP-1's table, a line between its points (Plaits: a 1,024-point
 *      table, likewise); 1 / slope and 1 / (1 + bumps) from nr_math.h's table, within 0.01 %;
 *   6. the harmonics come from Reinsch's forms of Plaits' recurrence (hm_harm), one for each half of the
 *      cycle, in 16 x 16 multiplies: all that is not the harmonics asked for is 58 dB under them or more (59 for
 *      the highest harmonic alone, 63 for all 24; test/hm_test.c measures it. Plaits' own recurrence in 16 bits
 *      leaves 36 dB);
 *   7. the window's gains are not worked out again while the three knobs stand still (they depend on nothing else);
 *   8. harmonics above the highest one sounding are not computed; a level under 1 / 32768 is silent.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef HM_DSP_H
#define HM_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "fm_dsp.h"                        /* fm_mul16 */

#define HM_BLOCK    128
#define HM_N        24                     /* OUT's harmonics */
#define HM_AUX_N    12                     /* AUX's oscillator: harmonics 1 .. 12, eight of them drawbars */
#define HM_AUX_BARS 8
#define HM_OUT_GAIN 26214                  /* Plaits' out_gain for this model, 0.8 (Q15) */
#define HM_AUX_GAIN 26214                  /* and its aux_gain, 0.8 */
#define HM_ONE26    (1 << 26)
#define HM_FLOOR    67109                  /* the 0.001 the normalising sum starts from (Q26) */
#define HM_C32      24865927               /* the smoother's coefficient for a block: 0.001 x 5.7895 (Q32) */
#define HM_KCG      1591419334             /* that x 4096 (the gains' full scale) / 4, Q28: 5.9285 */
#define HM_KFADE    61820686               /* 88,200 / 23,936.17, a harmonic's fade per unit of increment (Q24) */

static const uint8_t hm_organ[HM_AUX_BARS] = { 0, 1, 2, 3, 5, 7, 9, 11 };

typedef struct {
    uint32_t ph;                           /* the note's phase */
    int32_t a[HM_N];                       /* the smoothed, normalised levels (Q26); AUX: its eight */
    int32_t cg[HM_N];                      /* the window's gains x the coefficient x (every + 1), for the knobs below */
    int16_t amp[HM_N];                     /* the levels as played at the last block's end (Q15) */
    int16_t kh, kt, km;                    /* the knobs cg was made from */
    uint16_t tick, every;                  /* blocks counted; cg is added when tick & every is 0 */
    uint8_t live, have, nh;                /* some level is not 0; cg is valid; harmonics sounding at the last block's end */
    uint8_t aux;                           /* cg and the levels are AUX's */
} hm_voice;

typedef struct {
    int32_t slope;                         /* the window's slope, 0.01 .. 2 (Q29) */
    int32_t margin;                        /* how far past the ends its centre may go (Q20, -0.5 .. 99) */
    int32_t bh, bl;                        /* bumps, 0 .. 16 (Q26), split at bit 15 */
    int32_t fstep;                         /* a harmonic's fade for each multiple of the note (Q24) */
    int16_t h, t, m;                       /* the knobs */
} hm_knobs;

static inline void hm_voice_note(hm_voice *v) { (void)v; }   /* free-running, as in Plaits: the spectrum carries on */

static inline void hm_knobs_make(hm_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    k->h = (int16_t)harm; k->t = (int16_t)timbre; k->m = (int16_t)morph;
    /* the knobs as Q31, 32767 = 1 (x 32769 is / 32767 in Q30): with 16 bumps across the window, a ten-thousandth
     * of its slope or its place moves a harmonic from a peak's side into the dip beside it */
    const int32_t h31 = (harm * 32769) << 1, m31 = (morph * 32769) << 1;
    /* raw_slope = (1 - 0.6 harmonics) morph; slope = 0.01 + 1.99 raw_slope^3 */
    const int32_t rs = nr_mulhi((1 << 30) - nr_mulhi(h31, 1288490189), m31) << 1;   /* Q30 */
    const int32_t rs3 = nr_mulhi(nr_mulhi(rs, rs) << 2, rs);           /* Q28 */
    k->slope = 5368709 + (nr_mulhi(rs3 << 2, 2136746230) << 1);        /* 1.99 (Q30): Q29, under 2^30 */
    /* bumps = 16 harmonics^2: Q26 is harmonics^2 as Q30 */
    const int32_t b26 = nr_mulhi(h31, h31);
    k->bh = b26 >> 15; k->bl = b26 & 32767;
    /* margin = (1 / slope - 1) / (1 + bumps) */
    const int32_t inv = k->slope >= 1 << 29 ? nr_recip24(k->slope >> 5) : nr_recip24(k->slope << 2) << 7;   /* Q24 */
    const int32_t r1b = nr_recip24((1 << 24) + (b26 >> 2));            /* Q24 */
    k->margin = (int32_t)(((int64_t)(inv - (1 << 24)) * r1b) >> 28);
    if (inc0 > 0x7FFFFFFFu) inc0 = 0x7FFFFFFFu;
    k->fstep = (int32_t)(((uint64_t)inc0 * HM_KFADE) >> 32);
}

/* a sine, Q15: the quarter table (fm_sin's: entries 0 .. 2048), a line between its points */
static inline __attribute__((always_inline)) int32_t hm_sin(const int16_t *tab, uint32_t ph)
{
    const uint32_t k = ph >> 19;                                        /* one turn = 8192 */
    const int32_t i = (int32_t)(k << 20) >> 20;                         /* -2048 .. 2047 */
    const int32_t n = (int32_t)(k << 19) >> 31;                         /* -1 in the negative half-wave */
    const int32_t a = tab[__builtin_abs(i)], b = tab[__builtin_abs(i + 1)];
    const int32_t v = a + (fm_mul16(b - a, (int32_t)((ph >> 4) & 0x7FFF)) >> 15);
    return (v ^ n) - n;
}

/* a run of samples for the harmonics' loop, in the layout hm_harm.S reads (32 bytes) */
typedef struct {
    uint32_t ph;                           /* the note's phase; moved on */
    const int32_t *inc;                    /* the per-sample increments; moved on */
    int16_t *out;                          /* moved on */
    const int16_t *am;                     /* the harmonics' levels, Q15: nh of them and one more (read, not used) */
    const int16_t *tab;                    /* the quarter sine */
    int32_t og;                            /* the output's gain, Q15 */
    int32_t nh;                            /* harmonics, 1 .. 24 */
    int32_t n;                             /* samples, 1 or more */
} hm_run;

/* The harmonics, n samples. Harmonic k is cos(k t), t the phase from the sine's peak. Plaits' recurrence
 * c[k+1] = 2 cos t c[k] - c[k-1] loses the angle near cos t = +-1 (16 bits of cos t there are 8 of t), so each
 * half of the cycle takes Reinsch's form of it, around its own end:
 *   cos t >= 0: D = 4 sin^2(t/2);  d[k+1] = d[k] - D c[k],  c[k+1] = c[k] + d[k+1]   (d = c[k] - c[k-1])
 *   cos t <  0: D = 4 cos^2(t/2);  e[k+1] = D c[k] - e[k],  c[k+1] = e[k+1] - c[k]   (e = c[k] + c[k-1])
 * Either D is the square of the sine of the half-angle's distance hp from the middle of its half cycle (under an
 * eighth of a turn, so D <= 2): the sine a line between the table's points, kept to Q20 (the angle's error is what
 * the 24th harmonic multiplies), its square D Q28, under 2^29. D is used as 15 bits D16 = D 2^-e (e -15 .. 14) and
 * a shift. c, d, e are Q30 and wrap (D c reaches 2.02; c stays under 1.01,
 * d and e under 1.43); a harmonic is used as its high half, Q14. The sum of levels x harmonics is Q29, in 40 bits
 * on the OP-1 (64 here), at most 1.01 x 2^29.
 * This is the C; on the OP-1 it is hm_harm.S, which must give the same bits (test/hm_asm_test.c). */
static inline void hm_harm_c(hm_run *r)
{
    uint32_t ph = r->ph;
    const int16_t *tab = r->tab, *am = r->am;
    for (int j = 0; j < r->n; j++) {
        ph += (uint32_t)*r->inc++;
        int32_t hp = (int32_t)((ph << 1) ^ 0x80000000u) >> 2;           /* half the phase in its half cycle, -1/8 .. 1/8 turn */
        if (hp < 0) hp = -hp;
        const int32_t i = hp >> 19, a = tab[i];
        const int32_t f = ((tab[i + 1] - a) * ((hp >> 4) & 0x7FFF)) >> 10;   /* the line's rise, 5 bits more: under 832 */
        const int32_t D = a * a + ((a * f) >> 4) + ((f * f) >> 10);    /* (a + f / 32)^2 */
        int bl = 0;
        while (bl < 31 && D >> bl) bl++;
        const int e = bl - 15, cnt = e - 12;
        const int32_t D16 = e >= 0 ? D >> e : (int32_t)((uint32_t)D << -e);
        const uint32_t m = (uint32_t)D << 1;                            /* D / 2, Q30 */
        int64_t sum = 0;
        if (!(ph >> 31)) {
            uint32_t d = 0u - m, c = (1u << 30) + d;                    /* c[1] = cos t = 1 - 2 sin^2(t/2) */
            for (int h = 0; h < r->nh; h++) {
                const int32_t c16 = (int32_t)c >> 16;                   /* Q14 */
                sum += am[h] * c16;
                const int32_t t = D16 * c16;
                d -= cnt >= 0 ? (uint32_t)t << cnt : (uint32_t)(t >> -cnt);
                c += d;
            }
        } else {
            uint32_t ee = m, c = ee - (1u << 30);                       /* c[1] = cos t = 2 cos^2(t/2) - 1 */
            for (int h = 0; h < r->nh; h++) {
                const int32_t c16 = (int32_t)c >> 16;
                sum += am[h] * c16;
                const int32_t t = D16 * c16;
                ee = (cnt >= 0 ? (uint32_t)t << cnt : (uint32_t)(t >> -cnt)) - ee;
                c = ee - c;
            }
        }
        *r->out++ = (int16_t)(((int16_t)((int32_t)sum >> 15) * (int32_t)(int16_t)r->og) >> 14);
    }
    r->ph = ph;
}
#if defined(__bfin__) && !defined(HM_C_ONLY)
void hm_harm(hm_run *r);                                               /* hm_harm.S */
#else
#define hm_harm hm_harm_c
#endif

/* the smoothed levels divided by 0.001 + their sum (hi x 64 + lo, the 0.001 in it) */
static inline void hm_norm(hm_voice *v, int nb, uint32_t hi, uint32_t lo)
{
    uint32_t m;                                                         /* the sum = m 2^sh, m 1 .. 2 (Q24) */
    int sh, any = 0;
    if (hi >= 1u << 25) { m = hi; sh = 6; } else { m = (hi << 6) + lo; sh = 0; }
    while (m >= 1u << 25) { m >>= 1; sh++; }
    while (m < 1u << 24) { m <<= 1; sh--; }
    int32_t r = nr_recip24((int32_t)m);                                 /* Q24, 0.5 .. 1 */
    if (r > (1 << 24) - 1) r = (1 << 24) - 1;
    r <<= 7;
    if (sh >= 3) for (int i = 0; i < nb; i++) any |= v->a[i] = nr_mulhi(v->a[i], r) >> (sh - 3);
    else for (int i = 0; i < nb; i++) any |= v->a[i] = nr_mulhi(v->a[i], r) << (3 - sh);
    v->live = any != 0;
}

/* the window's gains for nb harmonics (24, or AUX's 8), times the block's coefficient, into v->cg.
 * Plaits: order = |i - center| slope; gain = (2 max(0, 1 - order))^2 (1 + cos(2 pi order bumps)), then ^4. Here
 * u = gain / 8 (0 .. 1), raised to the fourth relative to the largest u (a shift s), so a low window keeps its
 * shape: the gain is 4096 u^4 2^-4s, the coefficient 0.001 x 5.79. A voice with no levels takes the shape itself. */
static inline void hm_gains(hm_voice *v, const hm_knobs *k, int nb, const int16_t *tab)
{
    int32_t u[HM_N], umax = 0;
    uint64_t wbest = 0;
    int best = -1;
    /* center = timbre (n - 1 + margin) - margin / 2, Q20 (timbre Q31, 32767 = 1) */
    const int32_t center = (nr_mulhi((k->t * 32769) << 1, (((nb - 1) << 20) + k->margin) << 4) >> 3) - (k->margin >> 1);
    for (int i = 0; i < nb; i++) {
        const int32_t d = __builtin_abs((i << 20) - center);            /* Q20, under 128 */
        const int32_t order = nr_mulhi(d << 4, k->slope);               /* Q21 */
        u[i] = 0;
        if (order >= 1 << 21) continue;
        const int32_t g1 = ((1 << 21) - order) << 9;                    /* 1 - order, Q30 */
        const int32_t q = nr_mulhi(g1, g1);                             /* squared, Q28 */
        const uint32_t p = (uint32_t)order * (uint32_t)k->bh + (((uint32_t)(order >> 5) * (uint32_t)k->bl) >> 10);
        const int32_t ch = hm_sin(tab, (p >> 1) + 0x40000000u);         /* cos of half the angle: 1 + cos = 2 ch^2, */
        u[i] = nr_mulhi(q << 2, (ch * ch) << 1) << 1;                   /* exact where the bump nears 0; Q30 */
        if (u[i] > umax) umax = u[i];
        if (!v->live) {                                                 /* the tallest, should every u be too small to tell */
            const uint64_t w = (uint64_t)(uint32_t)g1 * (uint32_t)__builtin_abs(ch);
            if (w > wbest) { wbest = w; best = i; }
        }
    }
    int s = 0;
    if (umax) while (umax < 1 << 29 && s < 7) { umax <<= 1; s++; }
    /* the levels follow in about 2^(4s - 9) blocks or more: adding the gains every 2^e blocks, 2^e times over, a
     * sixteenth of that at most, changes nothing heard and keeps e more bits of them */
    int e = 4 * s - 13;
    e = e < 0 ? 0 : e > 12 ? 12 : e;
    uint32_t hi = HM_FLOOR >> 6;
    for (int i = 0; i < nb; i++) {
        const int32_t w = u[i] << s;
        const int32_t u2 = nr_mulhi(w, w);                              /* Q28 */
        int32_t u4 = nr_mulhi(u2 << 2, u2 << 2);                        /* Q28 */
        if (u4 > (1 << 28) - 1) u4 = (1 << 28) - 1;
        v->cg[i] = (nr_mulhi(u4 << 3, HM_KCG) << 1) >> (4 * s - e);
        if (!v->live) { v->a[i] = u4 >> 2; hi += (uint32_t)v->a[i] >> 6; }
    }
    if (!v->live) {
        if (hi == HM_FLOOR >> 6 && best >= 0) { v->a[best] = HM_ONE26; hi += HM_ONE26 >> 6; }
        hm_norm(v, nb, hi, HM_FLOOR & 63);
    }
    v->every = (uint16_t)((1 << e) - 1);
    v->kh = k->h; v->kt = k->t; v->km = k->m; v->have = 1;
}

/* one round of Plaits' smoother over nb levels: a += c (g - a), then all divided by 0.001 + their sum */
static inline void hm_smooth(hm_voice *v, int nb)
{
    uint32_t lo = HM_FLOOR & 63, hi = HM_FLOOR >> 6;
    const int add = !(v->tick++ & v->every);
    for (int i = 0; i < nb; i++) {
        int32_t a = v->a[i] - nr_mulhi(v->a[i], HM_C32);
        if (add) a += v->cg[i];
        v->a[i] = a;
        lo += (uint32_t)a & 63; hi += (uint32_t)a >> 6;                 /* the sum, 37 bits, in two words */
    }
    hm_norm(v, nb, hi, lo);
}

/* n samples (HM_BLOCK; any n is safe, but the smoother runs once a call and the levels' steps are 16 samples), inc:
 * the per-sample increments, gain Q15 (out_gain applied too), tab the quarter sine (op1_sin_tab() on the device,
 * fm_sine_q on a host). A voice that changes between OUT and AUX starts the other's levels anew. */
static inline __attribute__((always_inline)) void hm_render_(hm_voice *v, const hm_knobs *k, const int32_t *inc, int n,
                                                            int32_t gain, int16_t *out, const int16_t *tab,
                                                            const int aux)
{
    const int nb = aux ? HM_AUX_BARS : HM_N, nosc = HM_N;            /* all 24 played levels: OUT's fade out under AUX */
    if (v->have && v->aux != aux) {                                     /* the other output: its own levels, from nothing */
        for (int i = 0; i < HM_N; i++) v->a[i] = 0;
        v->live = v->have = 0;
    }
    v->aux = (uint8_t)aux;
    if (!v->live || !v->have || v->kh != k->h || v->kt != k->t || v->km != k->m) hm_gains(v, k, nb, tab);
    hm_smooth(v, nb);

    /* the levels to reach by the block's end, each faded towards Plaits' Nyquist, and how far they move */
    int16_t d[HM_N], am[HM_N + 1];
    int moving = 0, nh = v->nh;
    for (int i = 0; i < nosc; i++) d[i] = (int16_t)-v->amp[i];
    for (int i = 0; i < nb; i++) {
        const int j = aux ? hm_organ[i] : i;
        int32_t fd = (1 << 24) - (j + 1) * k->fstep, a = v->a[i];
        if (fd <= 0) continue;
        if (fd > (1 << 24) - 1) fd = (1 << 24) - 1;
        if (a > HM_ONE26 - 1) a = HM_ONE26 - 1;
        const int32_t t = nr_mulhi(a << 5, fd << 7) >> 15;              /* Q15 */
        d[j] = (int16_t)(t - v->amp[j]);
        if (t && j >= nh) nh = j + 1;
    }
    for (int i = 0; i < nosc; i++) moving |= d[i];
    hm_run r = { v->ph, inc, out, am, tab, (gain * (aux ? HM_AUX_GAIN : HM_OUT_GAIN)) >> 15, nh, n };
    am[nh] = 0;
    if (!nh) {                                                          /* silent: only the phase moves */
        for (int j = 0; j < n; j++) { r.ph += (uint32_t)inc[j]; out[j] = 0; }
    } else if (!moving) {
        for (int i = 0; i < nh; i++) am[i] = v->amp[i];
        hm_harm(&r);
    } else {
        for (int f = 1, left = n; left > 0; left -= 16) {               /* eight steps towards the new levels */
            for (int i = 0; i < nh; i++) am[i] = (int16_t)(v->amp[i] + ((d[i] * f) >> 3));
            r.n = left < 16 ? left : 16;
            hm_harm(&r);
            if (f < 8) f++;
        }
    }
    int last = 0;
    for (int i = 0; i < nosc; i++) { v->amp[i] = (int16_t)(v->amp[i] + d[i]); if (v->amp[i]) last = i + 1; }
    v->nh = (uint8_t)last;
    v->ph = r.ph;
}

static inline void hm_render(hm_voice *v, const hm_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out,
                             const int16_t *tab)
{
    hm_render_(v, k, inc, n, gain, out, tab, 0);
}

/* Plaits' AUX (aux_gain applied): the eight drawbars, on the same state and knobs */
static inline void hm_render_aux(hm_voice *v, const hm_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out,
                                 const int16_t *tab)
{
    hm_render_(v, k, inc, n, gain, out, tab, 1);
}
#endif
