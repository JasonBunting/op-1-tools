/* Norn's wavetable: Plaits' wavetable engine (plaits/dsp/engine/wavetable_engine.cc with
 * plaits/dsp/oscillator/wavetable_oscillator.h; Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz
 * voices. Four banks of 8 x 8 waves (three of Plaits' own and a fourth that shuffles all 192); the note reads a wave
 * blended from the eight around a point in that block. OUT (wv_render): the wave. Plaits' AUX (wv_render_aux): the
 * same wave held to 5 bits (steps of 1/32 of full scale, towards zero): gritty, with a hiss that follows the wave.
 *   harmonics : the bank. The first 3/7 of the knob glides through banks 1 .. 4 with every wave blended smoothly;
 *               the next 1/7 turns the blending off (waves then switch in steps, each step a short crossfade); the
 *               rest walks back from bank 4 to bank 1, stepped
 *   timbre    : the wave's row in the bank (8 of them)
 *   morph     : the wave's column (8)
 *
 * How: Plaits keeps each wave integrated, reads the integral at the phase (4-point Hermite), blends the eight readings
 * and takes the difference from the last sample: the wave averaged over the stretch of phase one sample covers, which
 * tames the aliasing of high notes. Here the blend comes first: when the point moves, the eight waves (wt_tables.h's
 * wt_waves: the same data as first differences, 1024 = full scale) are blended into one, 128 points, and summed into
 * its integral, once a block (wv_blend); each sample reads that with the same Hermite and takes the difference
 * (wv_diffs). While the point moves, the first half of a block reads both the last blend and the new one and
 * crossfades between their differences (wv_diffs2). AUX reads at Plaits' own 47,872 samples a second (wv_ticks), so
 * its 5-bit steps and what they fold back are Plaits' own, and a cubic carries those samples to 88.2 kHz.
 *
 * Numbers: phase Q32; the point Q12 a wave (0 .. 28670); blend weights Q14; a blend's steps Q14 (a full-scale wave:
 * 2^24) and their running sum under 2^31; integrals Q10 (under 2^27). A sample's difference is at most 2^20 x 1.3 x
 * (points a sample), held to 2^29 / 2^(e + 2), e the block's pitch exponent (the lower increment x 2^e is 2^29 ..
 * 2^30): 15 bits of it times 15 bits of the level, (0.95 - f0) over the points a sample (nr_recip24's mantissa), is
 * the wave in Q15. Every multiply in the loops is 16 x 16 (wv_mulf: a 32-bit value times a Q15 fraction in two); the
 * one division is on a leap of pitch of an octave or more.
 * Changes from Plaits:
 *   1. OUT: one sample at 88.2 kHz where Plaits renders one at 47.9 kHz. The stretch of phase averaged is the
 *      sample's, so it is 1.84 times shorter here and the treble brighter: a two-point average (13/16, 3/16) after it
 *      puts back Plaits' own roll-off (test/wv_ref.cc: within 0.3 dB to 16 kHz). The one-pole low-pass on the
 *      difference (notes below 374 Hz: at 20.4 times the note) keeps its corner in hertz (wv_lpc_tab);
 *   2. the point's glide: Plaits smooths the knobs (1.2 ms; the bank 5 ms) and then the point, each sample (0.2 to
 *      2 ms), and blends the eight waves at the gliding point. Here the bank is smoothed a block at a time (a quarter
 *      of the way each 1.45 ms), and the sound crossfades in a straight line from the last block's blend to this
 *      one's over the first half of the block (0.73 ms);
 *   3. the difference is taken on each blend, then crossfaded. Plaits takes it on the blended integrals, so while the
 *      point moves its output also carries the change of blend times the integrals themselves (by its code; not
 *      measured here). That term is left out; a held point sounds the same;
 *   4. the level follows the pitch a block at a time, ramped across the block (Plaits: each sample); on a leap of an
 *      octave or more inside a note it is not ramped, and the low-pass's state is rescaled to the new pitch;
 *   5. a note starts the wave at phase 0 with the filters at rest (Plaits' oscillator runs on between notes);
 *   6. the Hermite's curved part is worked out in 16 bits (wv_read): within 2^-13 of a full-scale wave's step;
 *   7. AUX: Plaits' samples reach 88.2 kHz through a 4-point cubic (Catmull-Rom; 42 us late) and a treble lift
 *      (19/16, -3/16) for the cubic's droop: 0.6 dB under Plaits at 16 kHz (test/wv_ref.cc);
 *   8. the level is worked out for notes of 5 Hz to 11 kHz (an eighth of the rate); past that it holds.
 * No tables beyond wt_tables.h's waves, which the wave terrain model already carries, and two small ones here
 * (194 bytes). Three static scratch buffers (1,120 bytes: voices render one at a time).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef WV_DSP_H
#define WV_DSP_H
#include <stdint.h>
#include "nr_math.h"                      /* nr_mulhi, nr_recip24 */
#include "fm_dsp.h"                       /* fm_mul16, fm_clamp */
#include "wt_tables.h"                    /* wt_waves */

#define WV_BLOCK    128
#define WV_GAIN     19661                 /* Plaits' out_gain and aux_gain for this model, 0.6 (Q15) */
#define WV_F48      60372                 /* 88,200 / 47,872.34 (Plaits' rate), Q15: an increment as Plaits' f0 */
#define WV_C48      7727586               /* x 128: Plaits' low-pass coefficient min(128 f0, 1), Q15, from an increment */
#define WV_R48      35571                 /* 47,872.34 / 88,200, Q16: Plaits' samples a sample */
#define WV_TILT     3                     /* the second point of the treble average, 3/16 */
#define WV_LIFT     3                     /* AUX: the treble lift after its cubic, 3/16 */
#define WV_INC_MAX  (1 << 29)             /* 11,025 Hz */
#define WV_INC_MIN  (1 << 18)             /* 5.4 Hz */

/* Plaits' one-pole coefficient c at 47.9 kHz -> the same corner at 88.2 kHz: 1 - (1 - c)^(47872 / 88200), Q15,
 * c = i / 64 */
static const uint16_t wv_lpc_tab[65] = {
    0, 279, 560, 843, 1128, 1415, 1705, 1997, 2291, 2588, 2887, 3188, 3492, 3799, 4109, 4422, 4737, 5056, 5377, 5702,
    6030, 6362, 6697, 7036, 7378, 7725, 8075, 8430, 8789, 9153, 9522, 9896, 10274, 10659, 11049, 11445, 11847, 12256,
    12672, 13095, 13526, 13966, 14414, 14871, 15339, 15818, 16308, 16811, 17327, 17859, 18407, 18973, 19559, 20169,
    20804, 21469, 22169, 22910, 23701, 24555, 25492, 26544, 27773, 29339, 32768 };
/* bank 4's waves: Plaits' (192 + wave) x 101 mod 192, a walk through all three banks */
static const uint8_t wv_bank4[64] = {
    0, 101, 10, 111, 20, 121, 30, 131, 40, 141, 50, 151, 60, 161, 70, 171, 80, 181, 90, 191, 100, 9, 110, 19, 120, 29,
    130, 39, 140, 49, 150, 59, 160, 69, 170, 79, 180, 89, 190, 99, 8, 109, 18, 119, 28, 129, 38, 139, 48, 149, 58, 159,
    68, 169, 78, 179, 88, 189, 98, 7, 108, 17, 118, 27 };

typedef struct {
    int32_t m[WV_BLOCK + 4];              /* the blend playing: its integral, Q10 (m[128 + i] = m[i]) */
    int32_t pm;                           /* the last reading of m */
    int32_t lp;                           /* the difference, low-passed */
    int32_t tp;                           /* the last sample before the treble average (AUX: the lift) */
    uint32_t ph;                          /* phase (AUX: at the last sample, pt at Plaits' last sample) */
    uint32_t pt;
    uint32_t incp;                        /* the last block's last increment (AUX: at Plaits' rate) */
    int32_t f0p;                          /* and its Plaits f0, Q15 */
    uint32_t ap;                          /* AUX: the place between Plaits' samples, Q16 */
    int32_t hq[4];                        /* AUX: Plaits' last four samples, cut to 5 bits, halved */
    int32_t zs;                           /* the bank, smoothed (Q12) */
    int32_t ex, ey, ez;                   /* the point playing, as blended (wave Q12, with the steps in) */
    uint8_t start;
} wv_voice;

typedef struct {                          /* worked out once a block */
    int32_t x, y, z;                      /* the point: row, column, bank, Q12 (0 .. 28670) */
    int32_t lpc, lpc48;                   /* the difference's low-pass, Q15 (at most 32767); AUX's, at Plaits' rate */
} wv_knobs;

static inline void wv_voice_note(wv_voice *v) { v->start = 1; }

/* harm, timbre, morph: knob words 0 .. 32767; inc: an increment of the block at 88.2 kHz */
static inline void wv_knobs_make(wv_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc)
{
    harm = fm_clamp(harm, 0, 32767); timbre = fm_clamp(timbre, 0, 32767); morph = fm_clamp(morph, 0, 32767);
    k->x = (timbre * 28671) >> 15;                                    /* x 6.9999, Q12 */
    k->y = (morph * 28671) >> 15;
    k->z = (harm * 28671) >> 15;
    if (inc > WV_INC_MAX) inc = WV_INC_MAX;
    const int32_t c = nr_mulhi((int32_t)inc, WV_C48);                 /* 128 f0, Q15 */
    k->lpc48 = fm_clamp(c, 1, 32767);
    if (c >= 32768) k->lpc = 32767;
    else {
        const int i = c >> 9, fr = c & 511;
        const int32_t a = wv_lpc_tab[i], b = wv_lpc_tab[i + 1];
        k->lpc = fm_clamp(a + (((b - a) * fr) >> 9), 1, 32767);
    }
}

/* x (|x| < 2^30) times a Q15 fraction f (0 .. 32767), in two 16 x 16 multiplies */
static inline __attribute__((always_inline)) int32_t wv_mulf(int32_t x, int32_t f)
{
    return fm_mul16(x >> 15, f) + (fm_mul16(x & 0x7FFF, f) >> 15);
}

/* Plaits' InterpolateWaveHermite on an integral: points i .. i + 3, f the place between i + 1 and i + 2 (Q15), g
 * f (1 - f) (Q15). Plaits' cubic x0 + c f - b f^2 + a f^3 regrouped as x0 + f (x1 - x0) + f (1 - f) (w - a f): the
 * straight part is exact (wv_mulf), and the curved part, which is zero at both ends, is worked out from w and a cut to
 * 16 bits, so its rounding (at most 2^-13 of a full-scale wave's step) bends the curve without breaking it where one
 * stretch meets the next. |w| < 2^20 and |a| < 2^21 for a full-scale wave. */
static inline __attribute__((always_inline)) int32_t wv_read(const int32_t *t, int i, int32_t f, int32_t g)
{
    const int32_t xm1 = t[i], x0 = t[i + 1], x1 = t[i + 2], x2 = t[i + 3];
    const int32_t d = x1 - x0, w = ((x1 - xm1) >> 1) - d, a = w - d + ((x2 - x0) >> 1);
    return x0 + wv_mulf(d, f) + (fm_mul16((w >> 7) - (fm_mul16(a >> 7, f) >> 15), g) >> 8);
}
static inline __attribute__((always_inline)) int32_t wv_fg(int32_t f) { return fm_mul16(f, 32768 - f) >> 15; }

/* one axis of the point: Plaits' Clamp(fraction, 16) blended in by q (Q12), so past the fourth bank a wave holds
 * until the last sixteenth before the next */
static inline int32_t wv_step(int32_t p, int32_t q)
{
    const int32_t f = p & 4095;
    const int32_t cl = fm_clamp((f - 2048) * 16, -2048, 2048) + 2048;
    return (p & ~4095) + f + ((q * (cl - f)) >> 12);
}

/* wave 0 .. 63 of bank 0 .. 3 */
static inline const int16_t *wv_wave(int bank, int wave)
{
    if (bank == 3) { wave = wv_bank4[wave]; bank = wave >> 6; wave &= 63; }
    return wt_waves[bank][wave];
}

/* the eight waves around ex, ey, ez blended and summed into m (132 points). Each wave's steps sum to zero over a
 * cycle, so the running sum (Q14, under 2^31) comes back to zero exactly: m[128 + i] = m[i], and a reading needs no
 * care as the phase wraps. */
static __attribute__((noinline)) void wv_blend(int32_t *m, int32_t ex, int32_t ey, int32_t ez)
{
    const int xi = ex >> 12, yi = ey >> 12, zi = ez >> 12;
    const int32_t wx[2] = { 16384 - ((ex & 4095) << 2), (ex & 4095) << 2 };
    const int32_t wy[2] = { 16384 - ((ey & 4095) << 2), (ey & 4095) << 2 };
    const int32_t wz[2] = { 16384 - ((ez & 4095) << 2), (ez & 4095) << 2 };
    int first = 1, i;
    int32_t *acc = m + 1;                                             /* m[1 + i]: point i's step, Q14, until summed */
    for (int c = 0; c < 4; c++) {                                     /* two waves a pass: a row's neighbours */
        const int32_t wyz = (wy[c & 1] * wz[c >> 1]) >> 14;
        const int32_t w0 = (wx[0] * wyz) >> 14, w1 = (wx[1] * wyz) >> 14;
        if (w0 <= 0 && w1 <= 0) continue;
        int bank = zi + (c >> 1);
        if (bank >= 4) bank = 7 - bank;                               /* past the fourth: back down */
        const int wave = xi + 8 * (yi + (c & 1));                     /* (a weight of zero where it would pass 63) */
        const int16_t *d0 = wv_wave(bank, wave > 63 ? 63 : wave), *d1 = wv_wave(bank, wave + (w1 > 0) > 63 ? 63 : wave + (w1 > 0));
        if (first) { for (i = 0; i < WV_BLOCK; i++) acc[i] = fm_mul16(d0[i], w0) + fm_mul16(d1[i], w1); first = 0; }
        else for (i = 0; i < WV_BLOCK; i++) acc[i] += fm_mul16(d0[i], w0) + fm_mul16(d1[i], w1);
    }
    if (first) for (i = 0; i < WV_BLOCK; i++) acc[i] = 0;            /* (the weights always sum to about 16384) */
    int32_t s = 0;
    m[0] = 0;
    for (i = 1; i <= WV_BLOCK; i++) { s += m[i]; m[i] = s >> 4; }   /* Q10; in place: m[i] held point i - 1's step */
    m[WV_BLOCK] = 0;                                                  /* (exactly, whatever the weights' rounding) */
    m[WV_BLOCK + 1] = m[1]; m[WV_BLOCK + 2] = m[2]; m[WV_BLOCK + 3] = m[3];
}

/* the level for an increment x (x << e: 2^29 .. 2^31) whose Plaits f0 is f0 (Q15): (0.95 - f0) / (points a sample),
 * as a mantissa of at most 2^29 */
static inline int32_t wv_level(uint32_t x, int e, int32_t f0)
{
    const int32_t r = nr_recip24((int32_t)((x << e) >> 5));           /* 2^24 / m, m 1 .. 4 */
    return nr_mulhi(r << 6, fm_clamp(31130 - f0, 0, 31130) << 16);    /* r (0.95 - f0) / 2^10 */
}

/* The work is done in passes over a block, each with few things to keep in registers (one loop doing it all ran a
 * third slower on the Blackfin). First the readings: d[j], the blend's integral at sample j's phase less its value at
 * the last (*pm), for n samples; the phase steps by inc[j]. */
static __attribute__((noinline)) void wv_diffs(const int32_t *m, const int32_t *inc, int n, int32_t *d, uint32_t *php,
                                               int32_t *pmp)
{
    uint32_t ph = *php;
    int32_t pm = *pmp;
    for (int j = 0; j < n; j++) {
        ph += (uint32_t)inc[j];
        const int32_t pf = (int32_t)((ph >> 10) & 32767);
        const int32_t h = wv_read(m, (int)(ph >> 25), pf, wv_fg(pf));
        d[j] = h - pm;
        pm = h;
    }
    *php = ph; *pmp = pm;
}
/* the same while the point moves: each blend's difference, crossfaded from m's to nb's across the n samples (the
 * first half of a block: wv_render_) */
static __attribute__((noinline)) void wv_diffs2(const int32_t *m, const int32_t *nb, const int32_t *inc, int n,
                                                int32_t *d, uint32_t *php, int32_t *pmp, int32_t pn)
{
    uint32_t ph = *php;
    int32_t pm = *pmp, t = 0;
    const int32_t dt = 32768 / n;
    for (int j = 0; j < n; j++) {
        ph += (uint32_t)inc[j];
        const int pi = (int)(ph >> 25);
        const int32_t pf = (int32_t)((ph >> 10) & 32767), pg = wv_fg(pf);
        const int32_t ha = wv_read(m, pi, pf, pg), hb = wv_read(nb, pi, pf, pg);
        const int32_t da = ha - pm, db = hb - pn;
        pm = ha; pn = hb;
        t += dt;
        d[j] = da + wv_mulf(db - da, t > 32767 ? 32767 : t);
    }
    *php = ph; *pmp = pn;                                             /* the new blend plays on */
}

/* AUX's readings, at Plaits' own samples (47,872 a second): one falls due in sample j whenever ap passes 1, at the
 * phase it fell on between that sample and the last. d[k]: reading k's difference (crossfaded to nb's when nb is not
 * 0); at[k]: its sample (from j0). Returns how many. */
static __attribute__((noinline)) int wv_ticks(const int32_t *m, const int32_t *nb, const int32_t *inc, int n, int j0,
                                              int32_t *d, uint8_t *at, uint32_t *php, uint32_t *app, int32_t *pmp,
                                              int32_t pn, uint32_t *ptp)
{
    uint32_t ph = *php, ap = *app;
    int32_t pm = *pmp;
    const int32_t dt = 32768 / n;
    int k = 0;
    for (int j = 0; j < n; j++) {
        const uint32_t f = (uint32_t)inc[j];
        ph += f; ap += WV_R48;
        if (ap < 65536) continue;
        ap -= 65536;                                                  /* ap / R48 of a sample ago (Q15: ap x 0.9212) */
        const uint32_t pt = ph - (uint32_t)wv_mulf((int32_t)(f & 0x3FFFFFFF), (int32_t)((ap * WV_F48) >> 16));
        const int pi = (int)(pt >> 25);
        const int32_t pf = (int32_t)((pt >> 10) & 32767), pg = wv_fg(pf);
        const int32_t ha = wv_read(m, pi, pf, pg);
        int32_t x = ha - pm;
        pm = ha;
        if (nb) {
            const int32_t hb = wv_read(nb, pi, pf, pg), db = hb - pn;
            const int32_t t = dt * (j + 1);
            pn = hb;
            x += wv_mulf(db - x, t > 32767 ? 32767 : t);
        }
        d[k] = x; at[k] = (uint8_t)(j0 + j);
        *ptp = pt;
        k++;
    }
    *php = ph; *app = ap; *pmp = nb ? pn : pm;
    return k;
}

/* render n (<= 128, a power of two) samples at 88.2 kHz; inc: per-sample increments (under 2^30); gain: Q15 level,
 * Plaits' out_gain applied here */
static inline __attribute__((always_inline)) void wv_render_(wv_voice *v, const wv_knobs *k, const int32_t *inc, int n,
                                                            int32_t gain, int16_t *out, const int aux)
{
    static int32_t nb[WV_BLOCK + 4];                                  /* the new blend: voices render one at a time */
    static int32_t d[WV_BLOCK];                                       /* the readings' differences */
    static uint8_t at[WV_BLOCK * 5 / 8];                              /* AUX: each of Plaits' samples' place (<= 70) */
    const int lg = 31 - __builtin_clz((unsigned)n);
    uint32_t i1 = (uint32_t)inc[n - 1];
    i1 = i1 > WV_INC_MAX ? WV_INC_MAX : i1 < WV_INC_MIN ? WV_INC_MIN : i1;
    const int32_t f1 = nr_mulhi((int32_t)i1, WV_F48);                 /* Plaits' f0, Q15 */
    if (aux) i1 += (uint32_t)wv_mulf((int32_t)i1, 27604);             /* AUX reads at Plaits' rate: x 1.8424 */

    /* the point: the bank a quarter of the way a block, the steps past the fourth bank */
    if (v->start) v->zs = k->z;
    else { const int32_t dz = k->z - v->zs; v->zs = dz > -4 && dz < 4 ? k->z : v->zs + (dz >> 2); }
    const int32_t q = fm_clamp(v->zs - 3 * 4096, 0, 4096);
    const int32_t ex = wv_step(k->x, q), ey = wv_step(k->y, q), ez = wv_step(v->zs, q);

    int moving = 0;
    int32_t pn = 0;
    if (v->start) {
        wv_blend(v->m, ex, ey, ez);
        v->ex = ex; v->ey = ey; v->ez = ez;
        v->ph = 0; v->pt = 0; v->ap = 0; v->hq[0] = v->hq[1] = v->hq[2] = v->hq[3] = 0; v->pm = v->m[1]; v->lp = 0; v->tp = 0;
        v->incp = i1; v->f0p = f1;
        v->start = 0;
    }
    else if (ex != v->ex || ey != v->ey || ez != v->ez) {
        wv_blend(nb, ex, ey, ez);
        const uint32_t pl = aux ? v->pt : v->ph;                      /* the last phase read */
        const int32_t lf = (int32_t)((pl >> 10) & 32767);
        pn = wv_read(nb, (int)(pl >> 25), lf, wv_fg(lf));             /* the new blend's reading there */
        moving = 1;
    }

    /* the level at the block's two ends, one exponent for both; a leap of an octave or more is not ramped */
    uint32_t i0 = v->incp;
    int32_t f0 = v->f0p;
    if (i0 >= 2 * i1 || i1 >= 2 * i0) {
        /* the low-passed difference is in phase a sample, so it leaps with the pitch: lp x i1 / i0 (one division, on
         * a leap only), or the first samples after a leap down would be far too loud until the low-pass caught up */
        uint32_t m0 = i0, m1 = i1;
        int e0 = 0, e1 = 0;
        while (m0 < 1u << 29) { m0 <<= 1; e0++; }
        while (m1 < 1u << 29) { m1 <<= 1; e1++; }
        const int32_t r = (int32_t)(m1 / (m0 >> 14));                 /* the mantissas' ratio, 0.5 .. 2, Q14 */
        const int32_t x = wv_mulf(fm_clamp(v->lp, -(1 << 29), 1 << 29), r >> 1);   /* lp x ratio / 2 */
        const int up = e0 - e1 + 1;
        v->lp = up >= 0 ? (up > 12 ? 0 : fm_clamp(x, -(1 << 17), 1 << 17) * (1 << up)) : x >> (-up > 31 ? 31 : -up);
        i0 = i1; f0 = f1;
    }
    int e = 0;
    { uint32_t lo = i0 < i1 ? i0 : i1; while (lo < 1u << 29) { lo <<= 1; e++; } }
    int32_t kl = wv_level(i0, e, f0);
    const int32_t dk = (wv_level(i1, e, f1) - kl) >> lg;
    v->incp = i1; v->f0p = f1;

    const int shr = 12 - e;                                           /* lp x 2^(e + 2) is under 2^29: 15 bits of it */
    const int32_t lpc = aux ? k->lpc48 : k->lpc, g = (gain * WV_GAIN) >> 15;
    const int32_t lpmax = ((1 << 29) - 1) >> (e + 2);                 /* held there, whatever the pitch does */
    int32_t tp = v->tp, lp = fm_clamp(v->lp, -lpmax, lpmax);
    const int xn = n > 1 ? n >> 1 : n;                                /* the crossfade's length */
    uint32_t ap = v->ap;
    int j;
    if (!aux) {
        if (moving) {                                                 /* over to the new blend in the first half */
            wv_diffs2(v->m, nb, inc, xn, d, &v->ph, &v->pm, pn);
            if (n > xn) wv_diffs(nb, inc + xn, n - xn, d + xn, &v->ph, &v->pm);
        }
        else wv_diffs(v->m, inc, n, d, &v->ph, &v->pm);
        /* low-passed, levelled (the wave, Q15), the treble average (tp - u: 17 bits) */
        for (j = 0; j < n; j++) {
            lp += wv_mulf(fm_clamp(d[j], -lpmax, lpmax) - lp, lpc);
            kl += dk;
            const int32_t u = fm_clamp(fm_mul16(lp >> shr, kl >> 14) >> 12, -32767, 32767);
            out[j] = (int16_t)(fm_mul16(u + (((tp - u) * WV_TILT) >> 4), g) >> 15);
            tp = u;
        }
    } else {
        /* Plaits' samples: low-passed, levelled, cut to 5 bits; four carried from the last block before them */
        int nt;
        if (moving) {
            nt = wv_ticks(v->m, nb, inc, xn, 0, d + 4, at, &v->ph, &ap, &v->pm, pn, &v->pt);
            if (n > xn) nt += wv_ticks(nb, 0, inc + xn, n - xn, xn, d + 4 + nt, at + nt, &v->ph, &ap, &v->pm, 0, &v->pt);
        }
        else nt = wv_ticks(v->m, 0, inc, n, 0, d + 4, at, &v->ph, &ap, &v->pm, 0, &v->pt);
        for (j = 0; j < nt; j++) {
            lp += wv_mulf(fm_clamp(d[4 + j], -lpmax, lpmax) - lp, lpc);
            const int32_t u = fm_clamp(fm_mul16(lp >> shr, (kl + dk * (at[j] + 1)) >> 14) >> 12, -32767, 32767);
            d[4 + j] = fm_mul16(u >= 0 ? u & ~1023 : -(-u & ~1023), g) >> 16;   /* towards zero; halved: 15 bits */
        }
        d[0] = v->hq[0]; d[1] = v->hq[1]; d[2] = v->hq[2]; d[3] = v->hq[3];
        v->hq[0] = d[nt]; v->hq[1] = d[nt + 1]; v->hq[2] = d[nt + 2]; v->hq[3] = d[nt + 3];
        /* the output: a cubic (Catmull-Rom, as wv_read, in 16 bits) through the four around each sample, read between
         * the middle two (so two of Plaits' samples, 42 us, late); then the treble lift */
        ap = v->ap;
        const int32_t *h = d;
        for (j = 0; j < n; j++) {
            ap += WV_R48;
            if (ap >= 65536) { ap -= 65536; h++; }
            const int32_t f = (int32_t)(ap >> 1), x0 = h[1], x1 = h[2];
            const int32_t dd = x1 - x0, w = ((x1 - h[0]) >> 1) - dd, a = w - dd + ((h[3] - x0) >> 1);
            const int32_t c = (w - (fm_mul16(a >> 1, f) >> 14)) >> 2;      /* under 2^15 */
            const int32_t o = 2 * (x0 + (fm_mul16(dd, f) >> 15) + (fm_mul16(c, wv_fg(f)) >> 13));
            out[j] = (int16_t)fm_clamp(o + (((o - tp) * WV_LIFT) >> 4), -32767, 32767);
            tp = o;
        }
        v->ap = ap;
    }
    if (moving) {
        for (j = 0; j < WV_BLOCK + 4; j++) v->m[j] = nb[j];           /* the new blend plays on */
        v->ex = ex; v->ey = ey; v->ez = ez;
    }
    v->lp = lp; v->tp = tp;
}

static inline void wv_render(wv_voice *v, const wv_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out)
{
    wv_render_(v, k, inc, n, gain, out, 0);
}
/* Plaits' AUX (aux_gain applied) */
static inline void wv_render_aux(wv_voice *v, const wv_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out)
{
    wv_render_(v, k, inc, n, gain, out, 1);
}

#endif
