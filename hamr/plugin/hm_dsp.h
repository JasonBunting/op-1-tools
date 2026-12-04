/* Hamr's DSP: the cycle blend of research/blendprobe's cycle_listen.c (the floating-point prototype heard and chosen
 * 2026-12-01), in fixed point for the OP-1. Integer only; the analysis runs a little at a time (hm_an_step) so the
 * plugin can do it in main-loop slices.
 *
 * Analysis of one source (its first 3 s, 44.1 kHz, peak-normalised):
 *   1. YIN pitch, one frame every HM_HOP samples (1024-sample window, 60 Hz .. 2 kHz), voiced or not;
 *   2. unvoiced frames hold the last pitch, frames before the first voiced one take its pitch, and a frame more than
 *      about a fourth off the median of its neighbours (3 frames, about 40 ms) is moved onto it;
 *   3. per frame one period from the frame's centre, read at HM_TAB points (Catmull-Rom), turned so the fundamental
 *      starts at phase 0, at unit loudness (HM_UNIT RMS) with the loudness kept apart;
 *   4. the cycle as a pyramid of band-limited tables (256, 128, .. 8 points, each holding the harmonics under its
 *      Nyquist), so playback picks the one that can't alias at the note's pitch.
 * Playback (a voice, a block at a time): both sources at the same point in time, each cycle read from frame k and k+1,
 * the two sources mixed by the blend, played at the pitch in between (log scale) times the key, at the loudness in
 * between. The OP-1's voices run at 88.2 kHz: a recording plays at its own speed at 0.5 source samples a voice sample.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef HM_DSP_H
#define HM_DSP_H
#include <stdint.h>
#include "hm_tables.h"

#define HM_SR      44100
#define HM_LEN     (HM_SR * 3)              /* analysed: a sound's first 3 s */
#define HM_HOP     1024                     /* samples between frames (23 ms) */
#define HM_NFR     (HM_LEN / HM_HOP + 1)    /* 130 frames */
#define HM_TAB     512                      /* points a cycle is read at */
#define HM_W       1024                     /* YIN window */
#define HM_TMIN    22                       /* shortest period: 2 kHz */
#define HM_MAXLAG  736                      /* longest: 60 Hz */
#define HM_LEVELS  6                        /* tables of 256, 128, 64, 32, 16, 8 points */
#define HM_MIP     504                      /* points a frame keeps: their sum */
#define HM_UNIT    4096                     /* a stored cycle's RMS */
#define HM_PEAK    16384                    /* a source is normalised to this peak */
#define HM_INC_C4  25480370u                /* the phase increment at which a sound plays at its own pitch (Hundekraft's
                                             * granular, as Ratatoskr) */
#define HM_LAGSTEP 92                       /* YIN lags a step: 8 steps a frame */
static const uint16_t hm_lvl_off[HM_LEVELS] = { 0, 256, 384, 448, 480, 496 };

/* one analysed source */
typedef struct {
    int32_t nfr;                            /* frames (0: nothing) */
    int32_t len;                            /* samples analysed */
    int32_t lp[HM_NFR];                     /* log2 of the period (44.1 kHz samples), Q16 */
    uint16_t rms[HM_NFR];                   /* loudness, sample units of the normalised source */
    int16_t *tab;                           /* nfr x HM_MIP: per frame the six tables */
} hm_src;

/* ---------- arithmetic ---------- */
static inline int32_t hm_mul(int32_t w, int32_t x)      /* w Q15 (|w| <= 32767) times x (|x| < 2^30), rounded */
{
    return w * (x >> 15) + ((w * (x & 0x7FFF) + 16384) >> 15);
}

static inline int hm_bits(uint32_t v) { int n = 0; while (v) { v >>= 1; n++; } return n; }

static inline int32_t hm_log2_q16(uint32_t v)            /* log2(v) Q16, v > 0 */
{
    const int n = hm_bits(v) - 1;
    const uint32_t m = n >= 31 ? v : v << (31 - n);      /* 1.xxx at bit 31 */
    const uint32_t i = (m >> 23) & 255, f = (m >> 15) & 255;
    return (n << 16) + (int32_t)(HM_LOG2[i] + (((HM_LOG2[i + 1] - HM_LOG2[i]) * f + 128) >> 8));
}

static inline uint32_t hm_exp2_q16(int32_t e)            /* 2^(e / 65536), 0 <= e < 31 << 16 */
{
    if (e < 0) e = 0;
    const int n = e >> 16;
    const uint32_t f = (uint32_t)e & 0xFFFF, i = f >> 8, s = f & 255;
    const uint32_t m = HM_EXP2[i] + (((HM_EXP2[i + 1] - HM_EXP2[i]) * s + 128) >> 8);   /* Q30 */
    return n <= 30 ? m >> (30 - n) : m << (n - 30);
}

static inline uint32_t hm_isqrt64(uint64_t v)
{
    uint64_t r = 0, b = (uint64_t)1 << 62;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return (uint32_t)r;
}

/* num / den in Q12, at most 8.0 (32767): YIN's normalised difference */
static inline uint32_t hm_q12(uint64_t num, uint64_t den)
{
    if (!den) return 4096;
    const int sh = hm_bits((uint32_t)(den >> 32)) ? 32 + hm_bits((uint32_t)(den >> 32)) - 15
                 : hm_bits((uint32_t)den) > 15 ? hm_bits((uint32_t)den) - 15 : 0;
    den >>= sh; num >>= sh;
    if (!den) return 4096;
    if (num >= den * 8) return 32767;
    return ((uint32_t)num << 12) / (uint32_t)den;
}

/* in-place radix-2 FFT of n points (n <= 512, a power of two), halving every stage (the result is the DFT / n);
 * values up to 2^30. sine: 8192 entries, sine[k] = sin(2 pi k / 8192) x 32767. */
static void hm_fft(int32_t *re, int32_t *im, int n, const int16_t *sine, int inverse)
{
    for (int i = 1, j = 0; i < n; i++) {
        int b = n >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j |= b;
        if (i < j) { int32_t t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len >> 1, step = 8192 / len;
        for (int k = 0; k < half; k++) {
            const int a = k * step;
            const int32_t wr = sine[(a + 2048) & 8191];
            const int32_t wi = inverse ? sine[a & 8191] : -sine[a & 8191];
            for (int s = k; s < n; s += len) {
                const int t = s + half;
                const int32_t xr = re[t], xi = im[t];
                const int32_t tr = hm_mul(wr, xr) - hm_mul(wi, xi);
                const int32_t ti = hm_mul(wr, xi) + hm_mul(wi, xr);
                const int32_t ur = re[s], ui = im[s];
                re[s] = (ur + tr + 1) >> 1; im[s] = (ui + ti + 1) >> 1;
                re[t] = (ur - tr + 1) >> 1; im[t] = (ui - ti + 1) >> 1;
            }
        }
    }
}

/* angle of (x, y), a full turn = 2^32 (CORDIC; |x|, |y| < 2^28) */
static const uint32_t hm_atan[22] = { 536870912u, 316933406u, 167458907u, 85004756u, 42667331u, 21354465u, 10679838u,
    5340245u, 2670163u, 1335087u, 667544u, 333772u, 166886u, 83443u, 41722u, 20861u, 10430u, 5215u, 2608u, 1304u,
    652u, 326u };
static inline uint32_t hm_angle(int32_t x, int32_t y)
{
    uint32_t a = 0;
    if (x < 0) { x = -x; y = -y; a = 0x80000000u; }
    for (int i = 0; i < 22; i++) {
        const int32_t dx = x >> i, dy = y >> i;
        if (y > 0) { x += dy; y -= dx; a += hm_atan[i]; }
        else       { x -= dy; y += dx; a -= hm_atan[i]; }
    }
    return a;
}

/* ---------- source preparation ---------- */
/* peak-normalise x[0..n) in place to HM_PEAK and drop trailing near-silence (a sound saved padded to 6 s); -> the
 * length kept (0: silent), at most HM_LEN */
static inline int32_t hm_prepare(int16_t *x, int32_t n)
{
    if (n > HM_LEN) n = HM_LEN;
    int32_t peak = 0;
    for (int32_t i = 0; i < n; i++) { int32_t v = x[i] < 0 ? -x[i] : x[i]; if (v > peak) peak = v; }
    if (peak < 64) return 0;
    const int32_t g = (HM_PEAK << 15) / peak;                /* Q15, can be over 1 */
    int32_t last = 0;
    for (int32_t i = 0; i < n; i++) {
        int32_t v = (int32_t)(((int64_t)x[i] * g + 16384) >> 15);
        x[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        if (v > 160 || v < -160) last = i;                   /* about -40 dB */
    }
    return last + 1;
}

/* ---------- analysis, a step at a time ---------- */
typedef struct {
    const int16_t *x; int32_t len;          /* the prepared source */
    hm_src *s;                              /* the result: s->tab must hold s->nfr x HM_MIP */
    int stage, k, tau;                      /* where it is */
    uint64_t run;                           /* YIN's running sum */
    uint16_t cm[HM_MAXLAG + 2];             /* YIN's normalised difference, Q12 */
    int32_t per[HM_NFR];                    /* period, Q8 samples */
    uint16_t ap[HM_NFR];                    /* aperiodicity, Q12 */
    int32_t cyc[HM_TAB];
    int32_t re[HM_TAB], im[HM_TAB], lr[256], li[256];
    const int16_t *sine;
} hm_an;

enum { HM_AN_YIN, HM_AN_SMOOTH, HM_AN_CYCLES, HM_AN_DONE };

static inline void hm_an_begin(hm_an *a, const int16_t *x, int32_t len, hm_src *s, const int16_t *sine)
{
    a->x = x; a->len = len < HM_LEN ? len : HM_LEN; a->s = s; a->sine = sine;
    s->len = a->len;
    s->nfr = a->len > 0 ? (a->len - 1) / HM_HOP + 1 : 0;
    if (s->nfr > HM_NFR) s->nfr = HM_NFR;
    a->stage = s->nfr ? HM_AN_YIN : HM_AN_DONE; a->k = 0; a->tau = 1; a->run = 0;
    a->cm[0] = 4096;
}

static inline int16_t hm_at(const int16_t *x, int32_t n, int32_t i) { return i >= 0 && i < n ? x[i] : 0; }

/* YIN lags [tau, tau + HM_LAGSTEP) of frame k; finishes the frame after the last */
static void hm_yin_part(hm_an *a)
{
    const int16_t *x = a->x;
    const int32_t n = a->len, s0 = a->k * HM_HOP - HM_W / 2;
    const int fast = s0 >= 0 && s0 + HM_W + HM_MAXLAG <= n;
    int t = a->tau;
    const int end = t + HM_LAGSTEP > HM_MAXLAG + 1 ? HM_MAXLAG + 1 : t + HM_LAGSTEP;
    for (; t < end; t++) {
        uint64_t sum = 0;
        if (fast) {
            const int16_t *p = x + s0, *q = x + s0 + t;
            for (int j = 0; j < HM_W; j += 2) {                    /* two at a time: each square < 2^30 */
                const int32_t d0 = p[j] - q[j], d1 = p[j + 1] - q[j + 1];
                sum += (uint32_t)(d0 * d0) + (uint32_t)(d1 * d1);
            }
        } else {
            for (int j = 0; j < HM_W; j++) {
                const int32_t d = hm_at(x, n, s0 + j) - hm_at(x, n, s0 + j + t);
                sum += (uint32_t)(d * d);
            }
        }
        a->run += sum;
        a->cm[t] = (uint16_t)hm_q12(sum * (uint32_t)t, a->run);
    }
    a->tau = t;
    if (t <= HM_MAXLAG) return;
    /* the frame's period: the first dip under 0.15 (followed to its bottom), else the lowest */
    const uint16_t *cm = a->cm;
    int best = 0;
    for (int tau = HM_TMIN; tau < HM_MAXLAG; tau++)
        if (cm[tau] < 614) { while (tau + 1 < HM_MAXLAG && cm[tau + 1] < cm[tau]) tau++; best = tau; break; }
    if (!best) {
        uint32_t m = 0xFFFFFFFFu;
        for (int tau = HM_TMIN; tau < HM_MAXLAG; tau++) if (cm[tau] < m) { m = cm[tau]; best = tau; }
    }
    const int32_t pa = cm[best - 1], pb = cm[best], pc = cm[best + 1], den = pa - 2 * pb + pc;
    int32_t off = den > 0 ? ((pa - pc) * 128) / den : 0;          /* parabolic refinement, Q8 */
    off = off > 128 ? 128 : off < -128 ? -128 : off;
    a->per[a->k] = best * 256 + off;
    a->ap[a->k] = pb;
    /* the frame's loudness */
    uint64_t e = 0;
    const int32_t c = a->k * HM_HOP;
    for (int j = -HM_W / 2; j < HM_W / 2; j++) { const int32_t v = hm_at(x, n, c + j); e += (uint32_t)(v * v); }
    a->s->rms[a->k] = (uint16_t)hm_isqrt64(e / HM_W);
    a->k++; a->tau = 1; a->run = 0;
    if (a->k >= a->s->nfr) { a->stage = HM_AN_SMOOTH; a->k = 0; }
}

static int hm_voiced(const hm_an *a, int k) { return a->ap[k] < 1434 && a->s->rms[k] > 2; }   /* aperiodicity < 0.35 */

/* unvoiced frames hold the last pitch; before the first voiced frame its pitch; then the median snap; then log2 */
static void hm_smooth(hm_an *a)
{
    const int nf = a->s->nfr;
    int32_t *p = a->per, last = 0;
    for (int k = 0; k < nf; k++) {
        if (hm_voiced(a, k)) last = p[k];
        else if (last) p[k] = last;
    }
    int first = -1;
    for (int k = 0; k < nf; k++) if (hm_voiced(a, k)) { first = k; break; }
    for (int k = 0; k < first; k++) p[k] = p[first];
    static int32_t med[HM_NFR];
    for (int k = 0; k < nf; k++) {                                 /* the median of three: about 40 ms */
        int32_t u = p[k > 0 ? k - 1 : 0], v = p[k], w = p[k + 1 < nf ? k + 1 : nf - 1], t;
        if (u > v) { t = u; u = v; v = t; }
        if (v > w) { t = v; v = w; w = t; }
        if (u > v) { t = u; u = v; v = t; }
        med[k] = v;
    }
    for (int k = 0; k < nf; k++) {                                 /* 2^0.4 = 1.3195: 5405 / 4096 */
        const uint32_t pk = (uint32_t)p[k], m = (uint32_t)med[k];
        if (pk * 4096u > m * 5405u || pk * 5405u < m * 4096u) p[k] = med[k];
        if (p[k] < HM_TMIN * 256) p[k] = HM_TMIN * 256;
        a->s->lp[k] = hm_log2_q16((uint32_t)p[k]) - (8 << 16);
    }
    a->stage = HM_AN_CYCLES; a->k = 0;
}

/* Catmull-Rom read of x at pos (Q12 samples), zero outside */
static int32_t hm_cr(const int16_t *x, int32_t n, int32_t pos)
{
    const int32_t i = pos >> 12, f = pos & 4095;
    const int32_t y0 = hm_at(x, n, i - 1), y1 = hm_at(x, n, i), y2 = hm_at(x, n, i + 1), y3 = hm_at(x, n, i + 2);
    const int64_t a3 = 3 * (y1 - y2) + y3 - y0, a2 = 2 * y0 - 5 * y1 + 4 * y2 - y3, a1 = y2 - y0;
    const int64_t v = ((((a3 * f >> 12) + a2) * f >> 12) + a1) * f >> 12;
    return y1 + (int32_t)(v >> 1);
}

static void hm_extract(const hm_an *a, int32_t start, int32_t per, int32_t *out)
{
    for (int j = 0; j < HM_TAB; j++) out[j] = hm_cr(a->x, a->len, start + ((j * per) >> 5));   /* per / 512 in Q12 */
}

/* frame k's cycle into its six tables */
static void hm_cycle(hm_an *a)
{
    const int k = a->k;
    const int32_t per = a->per[k], c = k * HM_HOP;
    const int16_t *sine = a->sine;
    int32_t *cy = a->cyc;
    int32_t start = (c << 12) - (per << 3);                        /* half a period before the centre */
    hm_extract(a, start, per, cy);
    int64_t sr = 0, si = 0;                                        /* the fundamental's phase */
    for (int j = 0; j < HM_TAB; j++) { sr += (int64_t)cy[j] * sine[(j * 16 + 2048) & 8191]; si -= (int64_t)cy[j] * sine[(j * 16) & 8191]; }
    int64_t mx = sr < 0 ? -sr : sr, my = si < 0 ? -si : si;
    if (my > mx) mx = my;
    int sh = 0;
    while ((mx >> sh) >= (1 << 27)) sh++;
    const int32_t ang = (int32_t)hm_angle((int32_t)(sr >> sh), (int32_t)(si >> sh));
    start -= (int32_t)(((int64_t)ang * per) >> 28);                /* a shift of D turns it by 2 pi D / P */
    hm_extract(a, start, per, cy);
    int64_t e = 0;
    for (int j = 0; j < HM_TAB; j++) e += (int64_t)cy[j] * cy[j];
    const uint32_t r = hm_isqrt64((uint64_t)e / HM_TAB);
    int16_t *dst = a->s->tab + (int32_t)k * HM_MIP;
    if (r < 1) { for (int j = 0; j < HM_MIP; j++) dst[j] = 0; a->k++; return; }
    const int64_t g = ((int64_t)HM_UNIT << 28) / r;                /* to HM_UNIT RMS, times 2^12 for the FFT */
    for (int j = 0; j < HM_TAB; j++) {
        int64_t v = ((int64_t)cy[j] * g) >> 16;
        a->re[j] = (int32_t)(v > (1 << 29) ? (1 << 29) : v < -(1 << 29) ? -(1 << 29) : v);
        a->im[j] = 0;
    }
    hm_fft(a->re, a->im, HM_TAB, sine, 0);                          /* the harmonics, / 512 */
    for (int L = 0; L < HM_LEVELS; L++) {
        const int m = 256 >> L, lb = 8 - L;                         /* m points, harmonics 1 .. m/2 - 1 */
        int32_t *lr = a->lr, *li = a->li;
        lr[0] = a->re[0]; li[0] = 0;
        for (int h = 1; h < m; h++) { lr[h] = 0; li[h] = 0; }
        for (int h = 1; h < m / 2; h++) { lr[h] = a->re[h]; li[h] = a->im[h]; lr[m - h] = a->re[h]; li[m - h] = -a->im[h]; }
        hm_fft(lr, li, m, sine, 1);                                 /* / m: x m and / 2^12 below */
        int16_t *t = dst + hm_lvl_off[L];
        for (int j = 0; j < m; j++) {
            int32_t v = (lr[j] + (1 << (11 - lb))) >> (12 - lb);
            t[j] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    a->k++;
}

/* one step: a few milliseconds at most on the OP-1. -> 1 when the analysis is done */
static inline int hm_an_step(hm_an *a)
{
    switch (a->stage) {
    case HM_AN_YIN: hm_yin_part(a); break;
    case HM_AN_SMOOTH: hm_smooth(a); break;
    case HM_AN_CYCLES:
        hm_cycle(a);
        if (a->k >= a->s->nfr) a->stage = HM_AN_DONE;
        break;
    default: break;
    }
    return a->stage == HM_AN_DONE;
}

/* the analysis's progress, 0 .. 1000 (YIN is most of the work) */
static inline int hm_an_progress(const hm_an *a)
{
    const int nf = a->s->nfr ? a->s->nfr : 1;
    switch (a->stage) {
    case HM_AN_YIN: return (a->k * 900 + (a->tau * 900 / (HM_MAXLAG + 1))) / nf;
    case HM_AN_SMOOTH: return 900;
    case HM_AN_CYCLES: return 900 + a->k * 100 / nf;
    default: return 1000;
    }
}

/* ---------- playback ----------
 * A note runs through both sounds together on one timeline, u = 0 .. 1 (each source's frame is u times its length, so
 * sounds of different lengths are stretched to meet), at the pace of the blend of the two lengths. */
#define HM_U_END (1u << 24)                 /* u = 1 */
typedef struct {
    uint32_t u;                             /* where in the sounds, Q24 */
    uint32_t ph;                            /* the table phase */
    uint8_t on;
} hm_voice;

static inline void hm_voice_start(hm_voice *v, uint32_t u) { v->u = u; v->ph = 0; v->on = 1; }

static inline int32_t hm_lerp15(int32_t a, int32_t b, int32_t f) { return a + (((b - a) * f) >> 15); }

static inline int32_t hm_fk(const hm_src *s, uint32_t u)     /* the source's frame at u, Q16 */
{
    return (int32_t)((u * (uint32_t)(s->nfr - 1)) >> 8);
}

/* the source's lp / rms at frame position fk (Q16) */
static inline void hm_at_frame(const hm_src *s, int32_t fk, int32_t *lp, int32_t *rms)
{
    int32_t k = fk >> 16;
    if (k >= s->nfr - 1) { *lp = s->lp[s->nfr - 1]; *rms = s->rms[s->nfr - 1]; return; }
    const int32_t f = (fk & 0xFFFF) >> 1;
    *lp = s->lp[k] + (int32_t)(((int64_t)(s->lp[k + 1] - s->lp[k]) * f) >> 15);
    *rms = hm_lerp15(s->rms[k], s->rms[k + 1], f);
}

/* a block's reads of one source: the tables of frames k and k + 1 at level L, the fraction between them (Q15 x 256)
 * and its step a sample */
typedef struct { const int16_t *t0, *t1; int32_t f8, df; } hm_rd;
static inline void hm_rd_of(const hm_src *s, int32_t fk0, int32_t fk1, int L, int n, hm_rd *r)
{
    const int32_t k = fk0 >> 16, k1 = k + 1 < s->nfr ? k + 1 : k;
    const int32_t f0 = (fk0 & 0xFFFF) >> 1;
    int32_t f1 = f0 + ((fk1 - fk0) >> 1);
    if (f1 > 32767) f1 = 32767;                                             /* every lerp stays in 32 bits */
    r->t0 = s->tab + k * HM_MIP + hm_lvl_off[L];
    r->t1 = s->tab + k1 * HM_MIP + hm_lvl_off[L];
    r->f8 = f0 * 256; r->df = (f1 - f0) * 256 / n;
}

/* one block of one voice (n voice samples, 88.2 kHz). t: blend, 0 (A) .. 32767 (B; more is B); speed: Q12, 4096 =
 * as recorded; inc: the key's phase increment (OP1_PITCH_INC); gain Q15. Writes zeros once the sounds end. */
static inline void hm_voice_render(hm_voice *v, const hm_src *a, const hm_src *b, int32_t t, uint32_t speed,
                                   uint32_t inc, int32_t gain, int16_t *out, int n)
{
    if (!v->on || a->nfr < 2 || b->nfr < 2 || !a->tab || !b->tab || v->u >= HM_U_END) {
        for (int i = 0; i < n; i++) out[i] = 0;
        v->on = 0;
        return;
    }
    if (t < 0) t = 0;
    if (t > 32767) t = 32767;
    /* the timeline: n / 2 source samples x speed, over the blended length */
    const int64_t la = (int64_t)(a->nfr - 1) * HM_HOP, lb = (int64_t)(b->nfr - 1) * HM_HOP;
    const uint32_t len = (uint32_t)(la + (((lb - la) * t) >> 15));
    const uint32_t u0 = v->u, u1 = u0 + (uint32_t)(((uint64_t)n * speed << 11) / len);
    v->u = u1;
    const uint32_t ue = u1 < HM_U_END ? u1 : HM_U_END - 1;
    const int32_t fa0 = hm_fk(a, u0), fa1 = hm_fk(a, ue), fb0 = hm_fk(b, u0), fb1 = hm_fk(b, ue);
    /* pitch at the block's middle, loudness at its ends */
    int32_t lpa, lpb, ra0, rb0, ra1, rb1, x;
    hm_at_frame(a, (fa0 + fa1) >> 1, &lpa, &x);
    hm_at_frame(b, (fb0 + fb1) >> 1, &lpb, &x);
    const int32_t lp = lpa + (int32_t)(((int64_t)(lpb - lpa) * t) >> 15);
    hm_at_frame(a, fa0, &x, &ra0); hm_at_frame(b, fb0, &x, &rb0);
    hm_at_frame(a, fa1, &x, &ra1); hm_at_frame(b, fb1, &x, &rb1);
    const int32_t r0 = hm_lerp15(ra0, rb0, t), r1 = hm_lerp15(ra1, rb1, t);
    /* the table increment: 2^31 / period (a cycle in 2 P voice samples), times the key's ratio to C4 */
    const uint32_t base = hm_exp2_q16((31 << 16) - lp);
    const uint32_t ratio = inc / (HM_INC_C4 >> 12);                         /* Q12 */
    uint64_t ti = ((uint64_t)base * ratio) >> 12;
    if (ti > 0x7FFFFFFFu) ti = 0x7FFFFFFFu;
    const uint32_t tinc = (uint32_t)ti;
    /* the largest table whose harmonics stay under 30 kHz: (m / 2 - 1) x tinc / 2^32 x 88200 <= 30000 */
    const uint32_t hmax = tinc ? 1460288881u / tinc : 1000;                 /* 0.34 x 2^32 / tinc */
    int L = 0;
    while (L < HM_LEVELS - 1 && (uint32_t)((256 >> L) / 2 - 1) > hmax) L++;
    const int sh = 24 + L, mask = (256 >> L) - 1;
    hm_rd ra, rb;
    hm_rd_of(a, fa0, fa1, L, n, &ra);
    hm_rd_of(b, fb0, fb1, L, n, &rb);
    uint32_t ph = v->ph;
    const int32_t dr = (r1 - r0) * 256 / n;
    int32_t r8 = r0 * 256;
    for (int i = 0; i < n; i++) {
        const int j = (int)(ph >> sh), j1 = (j + 1) & mask;
        const int32_t fr = (int32_t)((ph >> (sh - 15)) & 0x7FFF), fa = ra.f8 >> 8, fb = rb.f8 >> 8;
        const int32_t a0 = hm_lerp15(ra.t0[j], ra.t1[j], fa), a1 = hm_lerp15(ra.t0[j1], ra.t1[j1], fa);
        const int32_t b0 = hm_lerp15(rb.t0[j], rb.t1[j], fb), b1 = hm_lerp15(rb.t0[j1], rb.t1[j1], fb);
        const int32_t sa = hm_lerp15(a0, a1, fr), sb = hm_lerp15(b0, b1, fr);
        const int32_t s = hm_lerp15(sa, sb, t);                            /* HM_UNIT RMS */
        int32_t y = (s * (r8 >> 8)) >> 12;                                 /* the loudness */
        y = hm_mul(gain, y);
        out[i] = (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
        ph += tinc; ra.f8 += ra.df; rb.f8 += rb.df; r8 += dr;
    }
    v->ph = ph;
}

#endif
