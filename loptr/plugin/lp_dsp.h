/* Loptr DSP: a phaser and a flanger for the OP-1's FX slot. Portable integer code, no firmware addresses: loptr.c
 * adapts it to the SDK, test/host_test.c runs the same code.
 *
 * One sine LFO (0.02 .. 10 Hz) moves a position p (Q15, 0 .. 32767) between lo = manual * (1 - depth) and
 * lo + depth, so the sweep always stays inside the range: depth 0 is a still filter at manual, full depth sweeps it
 * all. p maps exponentially onto
 *   phaser (4 or 8 stages): the allpasses' break frequency, 40 Hz .. 10.24 kHz (LP_AP);
 *   flanger: the delay, 9.6 ms .. 0.15 ms (LP_DLY): a higher position is a higher first notch in both modes.
 * Wet path per channel, sample by sample (FX rate 44,100 Hz, blocks of LP_N samples):
 *   phaser:  v = x + fb * last; v through the allpasses y = a (v - y1) + x1; last = v
 *   flanger: ring[w] = x + fb * last; last = ring read d samples back (linear interpolation)
 *   out = dry + (wet - dry) * mix, so mix 0 is the input bit for bit, 50% gives the deepest notches and 100% the wet
 *   alone (a vibrato in flanger mode).
 * Feedback is bipolar (-0.85 .. +0.85): negative moves the phaser's peaks between its notches and gives the flanger
 * its hollow, odd-harmonic comb. Its loop is clamped to full scale; at high feedback the peaks are loud by design.
 * The master (stereo) runs two independent channels, L and R, with the right LFO spread (0 .. 180 degrees) ahead
 * of the left; the input's stereo image is kept. The synth and drum positions run the left channel only.
 * Position, delay, coefficient, feedback and mix come from the block's start and end values and are interpolated
 * linearly across the block; the controls are smoothed per block (rc-style, 1/16 a block, about 23 ms).
 *
 * Numbers: the phaser's states are Q8 (the int16 sample times 256, room for 2^7 of gain before the clamp at
 * full scale), the flanger's ring is int16 and its feedback state Q0. Coefficients, feedback and position are Q15,
 * delays Q16 samples, mix Q14 (16384 = all wet). Feedback multiplies round toward zero, so silence settles to exact
 * zeros. Per sample: phaser 2 multiplies per stage plus 3; flanger 4. No division, no 64-bit arithmetic.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef LP_DSP_H
#define LP_DSP_H
#include <stdint.h>
#include "lp_tables.h"

#ifndef LP_ASSERT
#define LP_ASSERT(x) ((void)0)
#endif
#if defined(__GNUC__)
#define LP_INLINE static inline __attribute__((always_inline))
#else
#define LP_INLINE static inline
#endif

#define LP_N       64                      /* samples per FX block */
#define LP_RATE_HZ 44100
#define LP_RING    512                     /* flanger ring, a power of two: 11.6 ms, the longest delay is 9.6 ms */
#define LP_MASK    (LP_RING - 1)
#define LP_STAGES  8                       /* most allpass stages */
#define LP_LIM     (32767 * 256)           /* the phaser's loop clamp, Q8 */
#define LP_FB_MAX  27853                   /* 0.85, Q15 */
#define LP_FB_DEAD 256                     /* feedback dead band around the knob's centre, so 0 is easy to find */
#define LP_FB_K    56589                   /* LP_FB_MAX * 32768 / (16384 - LP_FB_DEAD): the word past the band to Q15 */

enum { LP_PHASE4, LP_PHASE8, LP_FLANGE, LP_MODES };
static const uint8_t LP_NSTAGES[2] = { 4, 8 };
/* page 1 and page 2 defaults (plugin.json too), tuned by ear on the master: rate 0.33 Hz, depth 69%, feedback +0.69,
 * manual 33%; mode flanger (step 2 of 3: word 5 * 32768 / 6), spread 90 degrees; mix 70% (Shift + orange step 14 of
 * 0..20, in bits 8..14 of word 7: 14 << 8; 69% by ear, the nearest step) */
#define LP_DEFAULTS    { 14781, 22610, 29732, 10813 }
#define LP_P2_DEFAULTS { 27307, 16384, 3584 }
enum { LP_MIX_STEPS = 21 };                      /* mix on Shift + orange: 0, 5 .. 100% */

typedef struct {
    int16_t ring[2][LP_RING];                    /* flanger rings, L and R */
    int32_t x1[2][LP_STAGES], y1[2][LP_STAGES];  /* phaser allpass states (Q8) */
    int32_t last[2];                             /* feedback: the last wet sample (phaser Q8, flanger Q0) */
    uint32_t w, ph;                              /* ring write index, LFO phase (2^32 a turn) */
    int32_t rate, depth, fb, man, spread, mix;   /* smoothed controls */
    int32_t trate, tdepth, tfb, tman, tspread, tmix, mode;   /* from lp_control */
    int32_t cur;                                 /* the mode running now */
    int32_t primed;                              /* 0 until the first render: controls jump to their targets */
} lp_state;

LP_INLINE int16_t lp_sat16(int32_t x) { return (int16_t)(x > 32767 ? 32767 : (x < -32768 ? -32768 : x)); }
LP_INLINE int32_t lp_clamp(int32_t x, int32_t m) { return x > m ? m : (x < -m ? -m : x); }
/* a * k / 32768 for any int32 a and |k| <= 32768, rounded on the low half (no 64-bit multiply) */
LP_INLINE int32_t lp_mul(int32_t a, int32_t k) { return (a >> 15) * k + (((a & 0x7FFF) * k + 16384) >> 15); }
/* a * k / 32768 rounded toward zero, |a * k| < 2^31: a feedback that can't hold a +-1 limit cycle */
LP_INLINE int32_t lp_mulz(int32_t a, int32_t k) { const int32_t t = a * k; return (t + (t < 0 ? 32767 : 0)) >> 15; }
/* sin of a phase (2^32 a turn) from an 8192-entry sine table, linearly interpolated; +-32767 */
LP_INLINE int32_t lp_sin(const int16_t *tab, uint32_t ph)
{
    const uint32_t i = ph >> 19;
    const int32_t f = (int32_t)((ph >> 4) & 0x7FFF), a = tab[i], b = tab[(i + 1) & 8191];
    return a + (((b - a) * f) >> 15);
}
/* step toward a target by 1/16 a block, landing exactly on it */
LP_INLINE int32_t lp_smooth(int32_t v, int32_t t)
{
    const int32_t d = t - v;
    return (d < 16 && d > -16) ? t : v + (d >> 4);
}
/* per-sample slope over a block that does not overshoot (rounds toward zero) */
LP_INLINE int32_t lp_slope(int32_t a, int32_t b) { const int32_t d = b - a; return (d + (d < 0 ? LP_N - 1 : 0)) >> 6; }
/* a 33-point table at a word (0..32767), linearly interpolated, for entries whose differences exceed 2^21 */
LP_INLINE int32_t lp_tab32(const int32_t *t, int32_t q)
{
    const int32_t i = q >> 10, f = q & 1023, d = t[i + 1] - t[i];
    return t[i] + (d >> 10) * f + (((d & 1023) * f) >> 10);
}
LP_INLINE uint32_t lp_rate(int32_t q)
{
    const int32_t i = q >> 10, f = q & 1023;
    const uint32_t d = LP_RATE[i + 1] - LP_RATE[i];    /* increasing */
    return LP_RATE[i] + (d >> 10) * (uint32_t)f + (((d & 1023) * (uint32_t)f) >> 10);
}
LP_INLINE int32_t lp_ap(int32_t p)
{
    const int32_t i = p >> 10;
    return LP_AP[i] + ((((int32_t)LP_AP[i + 1] - LP_AP[i]) * (p & 1023)) >> 10);
}
/* the sweep position (Q15) for an LFO value (+-32767) */
LP_INLINE int32_t lp_pos(int32_t depth, int32_t man, int32_t lfo)
{
    const int32_t lo = (man * (32767 - depth)) >> 15, u = (lfo + 32767) >> 1;
    return lo + ((depth * u) >> 15);
}

static inline void lp_init(lp_state *s)
{
    uint32_t *p = (uint32_t *)s;
    for (uint32_t i = 0; i < sizeof *s / 4; i++) p[i] = 0;
}
static inline void lp_clear_wet(lp_state *s)
{
    uint32_t *p = (uint32_t *)s->ring;
    for (uint32_t i = 0; i < sizeof s->ring / 4; i++) p[i] = 0;
    for (int k = 0; k < 2; k++) {
        for (int j = 0; j < LP_STAGES; j++) s->x1[k][j] = s->y1[k][j] = 0;
        s->last[k] = 0;
    }
}

/* ---- controls (once per block, before render), all 0..32767: page 1 blue rate, green depth, white feedback
 * (centre 0), orange manual; page 2 blue mode (3 steps), green spread; mix (q[6], from the Shift + orange step:
 * lp_mix_word) ---- */
/* the word laws, shared with the screen (loptr.c, lp_screen.h) */
static inline int32_t lp_fb_q15(int32_t q)       /* white page 1: feedback, Q15, +-LP_FB_MAX */
{
    int32_t d = q - 16384;
    d = d > LP_FB_DEAD ? d - LP_FB_DEAD : (d < -LP_FB_DEAD ? d + LP_FB_DEAD : 0);
    return (d * LP_FB_K) >> 15;                  /* +-16128 * 56589 < 2^30 */
}
static inline int32_t lp_mode_of(int32_t q)      /* blue page 2: the mode, 0 .. LP_MODES - 1 */
{
    const int32_t m = (q * LP_MODES) >> 15;
    return m < LP_MODES ? m : LP_MODES - 1;
}
static inline int32_t lp_mix_q14(int32_t q) { return (q * 16385) >> 15; }   /* mix word: 0 .. 16384 exactly */
/* Shift + orange: the mix step in bits 8..14 of word 7 (op1_fx_shift's orange field), 0 .. LP_MIX_STEPS - 1, as a
 * mix word: step * 32768 / 20 rounded, 32767 at the top (20 * 107374182 + 32768 < 2^32) */
static inline int32_t lp_mix_word(int32_t w7)
{
    uint32_t st = ((uint32_t)w7 >> 8) & 0x7F;
    if (st > LP_MIX_STEPS - 1) st = LP_MIX_STEPS - 1;
    const int32_t x = (int32_t)((st * 107374182u + 32768u) >> 16);
    return x > 32767 ? 32767 : x;
}

static inline void lp_control(lp_state *s, const int32_t q[7])
{
    s->trate = q[0];
    s->tdepth = q[1];
    s->tfb = lp_fb_q15(q[2]);
    s->tman = q[3];
    s->mode = lp_mode_of(q[4]);
    s->tspread = q[5];
    s->tmix = lp_mix_q14(q[6]);
}

/* ---- one channel's block, in place ---- */
static void lp_phaser(int32_t *x1, int32_t *y1, int32_t *last, int16_t *buf, const int nst,
                      int32_t a, const int32_t sa, int32_t fb, const int32_t sfb, int32_t mix, const int32_t smix)
{
    int32_t v1 = *last;
    for (int n = 0; n < LP_N; n++) {
        const int32_t dry = buf[n];
        int32_t v = lp_clamp(dry * 256 + lp_mul(v1, fb), LP_LIM);
        for (int j = 0; j < nst; j++) {
            const int32_t y = lp_mul(v - y1[j], a) + x1[j];
            x1[j] = v; y1[j] = y; v = y;
        }
        v1 = v = lp_clamp(v, LP_LIM);
        const int32_t wet = (v + 128) >> 8;
        buf[n] = lp_sat16(dry + (((wet - dry) * mix) >> 14));
        a += sa; fb += sfb; mix += smix;
    }
    *last = v1;
}
static void lp_flanger(int16_t *ring, uint32_t w, int32_t *last, int16_t *buf,
                       int32_t d, const int32_t sd, int32_t fb, const int32_t sfb, int32_t mix, const int32_t smix)
{
    int32_t y = *last;
    for (int n = 0; n < LP_N; n++) {
        const int32_t dry = buf[n];
        ring[w & LP_MASK] = lp_sat16(dry + lp_mulz(y, fb));
        const int32_t i = d >> 16, f = (d >> 1) & 0x7FFF;
        LP_ASSERT(i >= 1 && i <= LP_RING - 2);
        const uint32_t p = w - (uint32_t)i;
        const int32_t r0 = ring[p & LP_MASK], r1 = ring[(p - 1) & LP_MASK];
        y = r0 + (((r1 - r0) * f) >> 15);
        buf[n] = lp_sat16(dry + (((y - dry) * mix) >> 14));
        w++; d += sd; fb += sfb; mix += smix;
    }
    *last = y;
}

/* Stereo (sides 2): l and r in place, each its own channel. Mono (sides 1, r unused): the left channel, in l. */
static inline void lp_render(lp_state *s, int16_t *l, int16_t *r, const int16_t *tab, const int sides)
{
    if (!s->primed) {
        s->rate = s->trate; s->depth = s->tdepth; s->fb = s->tfb; s->man = s->tman; s->spread = s->tspread;
        s->mix = s->tmix; s->cur = s->mode; s->primed = 1;
    }
    if (s->mode != s->cur) { lp_clear_wet(s); s->cur = s->mode; }   /* a mode change starts the wet path empty */
    const int32_t dp0 = s->depth, mn0 = s->man, fb0 = s->fb, mx0 = s->mix, sp0 = s->spread;
    const int32_t dp1 = s->depth = lp_smooth(dp0, s->tdepth), mn1 = s->man = lp_smooth(mn0, s->tman);
    const int32_t fb1 = s->fb = lp_smooth(fb0, s->tfb), mx1 = s->mix = lp_smooth(mx0, s->tmix);
    const int32_t sp1 = s->spread = lp_smooth(sp0, s->tspread);
    s->rate = lp_smooth(s->rate, s->trate);
    const uint32_t ph0 = s->ph, ph1 = s->ph = ph0 + lp_rate(s->rate);
    const int32_t sfb = lp_slope(fb0, fb1), smx = lp_slope(mx0, mx1);

    for (int k = 0; k < sides; k++) {
        const uint32_t o0 = k ? (uint32_t)sp0 << 16 : 0, o1 = k ? (uint32_t)sp1 << 16 : 0;   /* 32767 << 16: 180 deg */
        const int32_t p0 = lp_pos(dp0, mn0, lp_sin(tab, ph0 + o0)), p1 = lp_pos(dp1, mn1, lp_sin(tab, ph1 + o1));
        int16_t *buf = k ? r : l;
        if (s->cur == LP_FLANGE) {
            const int32_t d0 = lp_tab32(LP_DLY, p0), d1 = lp_tab32(LP_DLY, p1);
            lp_flanger(s->ring[k], s->w, &s->last[k], buf, d0, lp_slope(d0, d1), fb0, sfb, mx0, smx);
        } else {
            const int32_t a0 = lp_ap(p0), a1 = lp_ap(p1);
            lp_phaser(s->x1[k], s->y1[k], &s->last[k], buf, LP_NSTAGES[s->cur], a0, lp_slope(a0, a1), fb0, sfb, mx0, smx);
        }
    }
    s->w = (s->w + LP_N) & LP_MASK;
}
static inline void lp_render_mono(lp_state *s, int16_t *buf, const int16_t *tab) { lp_render(s, buf, buf, tab, 1); }
static inline void lp_render_stereo(lp_state *s, int16_t *l, int16_t *r, const int16_t *tab) { lp_render(s, l, r, tab, 2); }

#endif
