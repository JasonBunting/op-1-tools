/* blendprobe's pure parts, shared with the host test: a fixed-point 512-point FFT (the size a spectral blend would use),
 * the recording length from the sampler's peak buckets, a cheap checksum of a recording, and the CPU clock from the
 * spacing of render calls.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef BP_DSP_H
#define BP_DSP_H
#include <stdint.h>

#define BP_N     512
#define BP_LOG2N 9

/* In-place radix-2 FFT of BP_N complex int32 values (each within +-32767 * sqrt 2 in magnitude), scaled by 1/2 a stage,
 * so the result is the DFT / BP_N and never grows. sine: 8192 entries, sin(2 pi k / 8192) * 32767 (OP1_SINE_TABLE).
 * inverse = 1 turns the other way (also scaled by 1 / BP_N). Re and Im of w x are |w| |x| <= 32767 x 46341 at most
 * (w a unit twiddle in Q15): 32-bit safe. Products and halvings round. */
static inline void bp_fft(int32_t *re, int32_t *im, const int16_t *sine, int inverse)
{
    for (int i = 1, j = 0; i < BP_N; i++) {                            /* bit-reversed order */
        int b = BP_N >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j |= b;
        if (i < j) { int32_t t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2, step = 8192 / 2; len <= BP_N; len <<= 1, step >>= 1) {
        const int half = len >> 1;
        for (int k = 0; k < half; k++) {
            const int a = k * step;                                     /* the angle -2 pi k / len, in table units */
            const int32_t wr = sine[(a + 2048) & 8191];
            const int32_t wi = inverse ? sine[a & 8191] : -sine[a & 8191];
            for (int s = k; s < BP_N; s += len) {
                const int t = s + half;
                const int32_t xr = re[t], xi = im[t];
                const int32_t tr = (wr * xr - wi * xi + 16384) >> 15;   /* rounded: truncation's bias adds up */
                const int32_t ti = (wr * xi + wi * xr + 16384) >> 15;
                const int32_t ur = re[s], ui = im[s];
                re[s] = (ur + tr + 1) >> 1; im[s] = (ui + ti + 1) >> 1;
                re[t] = (ur - tr + 1) >> 1; im[t] = (ui - ti + 1) >> 1;
            }
        }
    }
}

/* The recording's length in samples: the end of the last 256-sample peak bucket above a small threshold, as
 * Ratatoskr and Hundekraft's granular work it out. */
static inline int32_t bp_recorded(const int16_t *peaks, int buckets, int32_t max)
{
    for (int i = buckets - 1; i >= 0; i--)
        if (peaks[i] > 96) { int32_t l = (int32_t)(i + 1) * 256; return l > max ? max : l; }
    return 0;
}

/* A 16-bit fingerprint of a recording: every 16th sample, rotated in. The same recording gives the same number. */
static inline uint32_t bp_checksum(const int16_t *d, int32_t len)
{
    uint32_t h = 0x9E37u;
    for (int32_t i = 0; i < len; i += 16) h = ((h << 5) | (h >> 27)) ^ (uint16_t)d[i];
    return (h ^ (h >> 16)) & 0xFFFFu;
}

/* The CPU clock in tenths of a MHz from the average spacing of one voice's render calls in cycles: those come
 * 44100 / 64 = 689.0625 times a second, so MHz x 10 = spacing x 689.0625 x 10 / 10^6 = spacing x 441 / 64000. */
static inline uint32_t bp_mhz10(uint32_t spacing)       /* spacing < 9.7 M cycles (any OP-1 clock): fits 32 bits */
{ return spacing * 441u / 64000u; }

#endif
