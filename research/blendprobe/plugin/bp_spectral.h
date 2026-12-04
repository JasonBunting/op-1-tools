/* A fixed-point spectral blend of two recordings, after the method recovered from Ultra 1.5.0's "spectral attack"
 * (local/ultrawave-1.5.0-analysis/spectral-blend-final.txt): 512-sample frames, periodic Hann windows, a 128-sample hop
 * (75% overlap), zero padding past either recording's end; per bin, the magnitudes interpolated and the phase moved from
 * A's toward B's by the phase difference unwrapped against the previous frame's; very weak bins interpolated as plain
 * complex numbers; DC and Nyquist as real numbers; the result inverse-transformed, windowed again, overlap-added and
 * divided by the windows' summed weight. t = 0 and t = 1 copy A and B exactly.
 * Integer only, no division per sample, no allocation: it runs a frame at a time (sb_step), so a plugin can do one frame
 * per main-loop slice, and writes its finished samples straight out (no whole-length accumulator).
 * Scales: input samples x * 4096, windowed (Q15), so a frame is under 2^27; the forward FFT halves every stage (the DFT /
 * 512); bins stay under 2^28. The inverse also halves, so a frame comes back as x * 8 * w; windowed again and summed
 * over four overlaps (sum of w^2 = 1.5) that is x * 12.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef BP_SPECTRAL_H
#define BP_SPECTRAL_H
#include <stdint.h>

#define SB_N    512
#define SB_HOP  128
#define SB_BINS (SB_N / 2 + 1)
#define SB_ONE  32768                       /* t = 1.0 */
#define SB_WEAK 3000                        /* CORDIC magnitudes (x 1.647) under this, A + B: ~2 LSB of amplitude */

/* w (|w| <= 32767, Q15) times x (|x| < 2^30), rounded, with only 16 x 16-bit products: no 64-bit multiply */
static inline int32_t sb_mul(int32_t w, int32_t x)
{
    return w * (x >> 15) + ((w * (x & 0x7FFF) + 16384) >> 15);
}

/* the FFT of bp_dsp.h with sb_mul, for values up to 2^30; halves every stage (result / 512) */
static inline void sb_fft(int32_t *re, int32_t *im, const int16_t *sine, int inverse)
{
    for (int i = 1, j = 0; i < SB_N; i++) {
        int b = SB_N >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j |= b;
        if (i < j) { int32_t t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2, step = 8192 / 2; len <= SB_N; len <<= 1, step >>= 1) {
        const int half = len >> 1;
        for (int k = 0; k < half; k++) {
            const int a = k * step;
            const int32_t wr = sine[(a + 2048) & 8191];
            const int32_t wi = inverse ? sine[a & 8191] : -sine[a & 8191];
            for (int s = k; s < SB_N; s += len) {
                const int t = s + half;
                const int32_t xr = re[t], xi = im[t];
                const int32_t tr = sb_mul(wr, xr) - sb_mul(wi, xi);
                const int32_t ti = sb_mul(wr, xi) + sb_mul(wi, xr);
                const int32_t ur = re[s], ui = im[s];
                re[s] = (ur + tr + 1) >> 1; im[s] = (ui + ti + 1) >> 1;
                re[t] = (ur - tr + 1) >> 1; im[t] = (ui - ti + 1) >> 1;
            }
        }
    }
}

/* magnitude (times the CORDIC gain 1.6468) and angle (a full turn = 2^32) of (x, y), |x|, |y| < 2^28 */
static const uint32_t sb_atan[22] = { 536870912u, 316933406u, 167458907u, 85004756u, 42667331u, 21354465u, 10679838u,
    5340245u, 2670163u, 1335087u, 667544u, 333772u, 166886u, 83443u, 41722u, 20861u, 10430u, 5215u, 2608u, 1304u,
    652u, 326u };
static inline void sb_polar(int32_t x, int32_t y, int32_t *mag, uint32_t *ang)
{
    uint32_t a = 0;
    if (x < 0) { x = -x; y = -y; a = 0x80000000u; }
    for (int i = 0; i < 22; i++) {
        const int32_t dx = x >> i, dy = y >> i;
        if (y > 0) { x += dy; y -= dx; a += sb_atan[i]; }
        else       { x -= dy; y += dx; a -= sb_atan[i]; }
    }
    *mag = x; *ang = a;
}

static inline int32_t sb_lerp(int32_t a, int32_t b, int32_t t)       /* t 0 .. SB_ONE; |b - a| < 2^30 */
{
    const int32_t d = b - a;
    return t >= SB_ONE ? b : a + sb_mul((int16_t)t, d);
}

typedef struct {
    const int16_t *a, *b;                   /* the two recordings */
    int32_t la, lb, len;                    /* their lengths; the output's (the longer) */
    int16_t *out;                           /* len samples */
    int32_t t;                              /* the blend, 0 (A) .. SB_ONE (B) */
    int32_t pos;                            /* the next frame's first sample (starts at SB_HOP - SB_N) */
    int32_t acc[SB_N];                      /* overlap-add, acc[i] is sample pos + i */
    int64_t unwrap[SB_BINS];                /* per bin: the phase difference B - A last frame, unwrapped (turn = 2^32) */
    int32_t yr[SB_BINS], yi[SB_BINS];       /* the blended half spectrum (here, not on the caller's stack) */
    int16_t win[SB_N];                      /* periodic Hann, Q15 */
    int32_t re[SB_N], im[SB_N];
} sb_state;

static inline int16_t sb_at(const int16_t *s, int32_t n, int32_t i) { return i >= 0 && i < n ? s[i] : 0; }

/* set up; t outside 0 .. SB_ONE is clamped */
static inline void sb_begin(sb_state *st, const int16_t *a, int32_t la, const int16_t *b, int32_t lb, int16_t *out,
                            int32_t t, const int16_t *sine)
{
    st->a = a; st->b = b; st->la = la; st->lb = lb; st->len = la > lb ? la : lb; st->out = out;
    st->t = t < 0 ? 0 : t > SB_ONE ? SB_ONE : t;
    st->pos = SB_HOP - SB_N;
    for (int i = 0; i < SB_N; i++) { st->acc[i] = 0; st->win[i] = (int16_t)((32767 - sine[(i * 16 + 2048) & 8191]) >> 1); }
    for (int k = 0; k < SB_BINS; k++) st->unwrap[k] = 0;
}

/* one frame (SB_HOP finished samples); returns 1 when the whole output is written */
static inline int sb_step(sb_state *st, const int16_t *sine)
{
    const int32_t pos = st->pos, len = st->len, t = st->t;
    if (pos >= len) return 1;
    int32_t *re = st->re, *im = st->im;
    if (t == 0 || t == SB_ONE) {                                   /* the ends copy their recording */
        const int16_t *s = t ? st->b : st->a; const int32_t n = t ? st->lb : st->la;
        for (int32_t i = pos < 0 ? 0 : pos; i < pos + SB_HOP && i < len; i++) st->out[i] = sb_at(s, n, i);
        st->pos += SB_HOP;
        return st->pos >= len;
    }
    /* A in the real part, B in the imaginary: one FFT gives both spectra */
    for (int i = 0; i < SB_N; i++) {
        re[i] = sb_mul(st->win[i], (int32_t)sb_at(st->a, st->la, pos + i) * 4096);
        im[i] = sb_mul(st->win[i], (int32_t)sb_at(st->b, st->lb, pos + i) * 4096);
    }
    sb_fft(re, im, sine, 0);
    /* per bin k: A = (Z[k] + conj Z[N-k]) / 2, B = (Z[k] - conj Z[N-k]) / 2i; the blend goes to bin k and its mirror */
    int32_t *yr = st->yr, *yi = st->yi;
    for (int k = 0; k < SB_BINS; k++) {
        const int m = (SB_N - k) & (SB_N - 1);
        const int32_t ar = (re[k] + re[m]) >> 1, ai = (im[k] - im[m]) >> 1;
        const int32_t br = (im[k] + im[m]) >> 1, bi = (re[m] - re[k]) >> 1;
        if (k == 0 || k == SB_N / 2) { yr[k] = sb_lerp(ar, br, t); yi[k] = 0; continue; }   /* real bins */
        int32_t ma, mb; uint32_t pa, pb;
        sb_polar(ar, ai, &ma, &pa);
        sb_polar(br, bi, &mb, &pb);
        /* the phase difference, unwrapped against last frame's: of its whole-turn shifts, the nearest to it */
        const uint32_t d = pb - pa;
        const int64_t dd = st->unwrap[k] + (int32_t)(d - (uint32_t)st->unwrap[k]);
        st->unwrap[k] = dd;
        if (ma + mb < SB_WEAK) { yr[k] = sb_lerp(ar, br, t); yi[k] = sb_lerp(ai, bi, t); continue; }
        /* the phase: A's plus t times the unwrapped difference */
        const uint32_t ph = pa + (uint32_t)((dd * t) >> 15);
        const int32_t mag = sb_mul(19898, sb_lerp(ma, mb, t));     /* / 1.6468, the CORDIC gain */
        const int idx = (int)(ph >> 19);
        yr[k] = sb_mul(sine[(idx + 2048) & 8191], mag);
        yi[k] = sb_mul(sine[idx & 8191], mag);
    }
    for (int k = 0; k < SB_BINS; k++) { re[k] = yr[k]; im[k] = yi[k]; }
    for (int k = 1; k < SB_N / 2; k++) { re[SB_N - k] = yr[k]; im[SB_N - k] = -yi[k]; }
    sb_fft(re, im, sine, 1);                                       /* the frame back, x * 8 * w */
    for (int i = 0; i < SB_N; i++) st->acc[i] += sb_mul(st->win[i], re[i]);
    /* the first hop is finished: x * 12 -> x, rounded, saturated */
    for (int i = 0; i < SB_HOP; i++) {
        const int32_t s = pos + i;
        if (s >= 0 && s < len) {
            int32_t v = st->acc[i];
            v = v > 786000 ? 786000 : v < -786000 ? -786000 : v;
            v = (v * 2731 + 16384) >> 15;                          /* / 12: 2730.67 / 32768 */
            st->out[s] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    for (int i = 0; i < SB_N - SB_HOP; i++) st->acc[i] = st->acc[i + SB_HOP];
    for (int i = SB_N - SB_HOP; i < SB_N; i++) st->acc[i] = 0;
    st->pos += SB_HOP;
    return st->pos >= len;
}

#endif
