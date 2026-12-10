/* Norn's formant model: Plaits' "granular formant oscillator" (plaits/dsp/engine/grain_engine.cc and
 * plaits/dsp/oscillator/grainlet_oscillator.h, Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz
 * voices. OUT (gr_render): two grainlets summed and DC-blocked. Plaits' AUX (gz_*, at the end, from
 * plaits/dsp/oscillator/z_oscillator.h): the "Z" oscillator, another formant voice from the same knobs.
 *
 * A grainlet is a carrier pulse (a shaped sine bump, once a period of the note) times a formant sine that restarts with
 * each pulse; the two grainlets share the carrier and differ in formant frequency. The knobs (Plaits names):
 *   harmonics : the second formant's interval from the first, -2 to +2 octaves; left of centre the carrier also bleeds
 *               through (the formant sine plus a constant, so the note's own pulse sounds)
 *   timbre    : the formant frequency, MIDI note 24 to 108 (33 Hz to 4.2 kHz), whatever note is played
 *   morph     : the carrier's shape: narrow pulses (left) through a smooth bump to wide ones (right); at low notes only
 *
 * Numbers: phases and increments are Q32 (2^32 = one cycle); samples, knobs, sines Q15; the carrier's phase map runs in
 * Q15 cycles. Changes from Plaits, all made for the integer port:
 *   1. Plaits runs at 47.9 kHz without oversampling; this runs at 88.2 kHz without oversampling, with the same
 *      frequency limits in hertz (carrier 6 kHz, formants 12 kHz);
 *   2. the two grainlets share one carrier (Plaits computes the same carrier twice) and are summed before the one
 *      multiply: carrier x (formant1 + formant2 + 2 bleed) / (1 + bleed);
 *   3. the carrier's piecewise phase map is a min/max form with a mantissa and shift for each slope (16 x 16 multiplies,
 *      no branch); its coefficients are worked out once a block from the shape, which glides half way to the knob each
 *      block; Plaits ramps the shape per sample;
 *   4. the reset time at each carrier period (a division per period in Plaits) uses one reciprocal a block, of the
 *      block's first frequency; the formants and bleed ramp linearly across the block;
 *   5. the sines read the OP-1's 8,192-point table at the nearest point (as fm_dsp.h);
 *   6. the DC blocker is a plain one-pole at 0.3 x the note (Plaits: a TPT one-pole with an approximated tan);
 *   7. at exactly shape 1 (morph right at the lowest notes) Plaits jumps to another curve; here the shape stops just
 *      below it;
 *   8. a note restarts the phases and filters, so every note starts the same (Plaits never resets them).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef GR_DSP_H
#define GR_DSP_H
#include <stdint.h>
#include "fm_dsp.h"                       /* fm_sin, fm_mul16, fm_clamp */
#include "gr_tables.h"
#include "nr_math.h"                     /* nr_inc_semis, for AUX */

#define GR_BLOCK     128
#define GR_OUT_GAIN  22938                /* Plaits' out_gain for this model, 0.7 (Q15) */
#define GR_F_MAX     582795166u           /* Plaits' kMaxFrequency (0.25 at 47,872 Hz: 11,968 Hz) at 88.2 kHz */
#define GR_C_MAX     291397583u           /* the carrier: half that, 5,984 Hz */
#define GR_C_MIN     (1u << 16)           /* 1.3 Hz: keeps the reset reciprocal in range */

typedef struct {
    uint32_t cph, ph1, ph2;               /* carrier and the two formants */
    uint32_t f1, f2;                      /* the formant increments at the end of the last block */
    int32_t g7, b7;                       /* the ramped gain 4 / (1 + bleed) (Q12) and 2 bleed (Q15), << 7 */
    int32_t shape;                        /* Q15, gliding to the knob */
    int32_t next;                         /* the next sample so far (Q15, with the BLEP's tail) */
    int32_t lp;                           /* the DC blocker's low-pass, Q27 */
    uint8_t start;
} gr_voice;

typedef struct {                          /* worked out once a block */
    uint32_t f1, f2;                      /* formant increments */
    int32_t g, b2;                        /* 4 / (1 + bleed), Q12; 2 bleed, Q15 */
    int32_t shape;                        /* the shape's target, Q15 */
    int32_t dc;                           /* the DC blocker's coefficient, Q15 */
    int32_t recip; int sh;                /* the reset time: t = ((phase >> sh) * recip) >> 15 */
} gr_knobs;

typedef struct { int32_t a0, bp, ma, mb; int sa, sb; } gr_map;   /* out = a0 + min(p, bp) ka + max(p - bp, 0) kb */

static inline void gr_voice_note(gr_voice *v) { v->start = 1; }

/* MIDI note (Q8) -> increment at 88.2 kHz, linear between semitones */
static inline uint32_t gr_note(int32_t n8)
{
    n8 = fm_clamp(n8, 0, 133 * 256 - 1);
    const int i = n8 >> 8;
    const uint32_t a = gr_note_inc[i], b = gr_note_inc[i + 1];
    const uint32_t f = a + ((b - a) >> 8) * (uint32_t)(n8 & 255);
    return f > GR_F_MAX ? GR_F_MAX : f;
}

/* a slope k (Q16, 0 or 0.5 .. 512) as a 16-bit mantissa and a right shift: x k = (x m) >> s */
static inline void gr_slope(int32_t k16, int32_t *m, int *s)
{
    if (k16 <= 0) { *m = 0; *s = 15; return; }
    const int e = 31 - __builtin_clz((uint32_t)k16) - 16;        /* floor(log2 k) */
    int sh = 14 - e;                                               /* m = k 2^sh in 16384 .. 32767 */
    if (sh > 15) sh = 15;
    *m = sh <= 16 ? k16 >> (16 - sh) : k16 << (sh - 16);
    if (*m > 32767) *m = 32767;
    *s = sh;
}

/* Plaits' Carrier(phase, shape) as a piecewise-linear phase map, from the shape (Q15, below 1) */
static inline void gr_map_make(gr_map *c, int32_t shape)
{
    const int32_t s3 = shape * 3, mode = s3 >> 15, fr = s3 & 32767;
    int32_t ka, kb = 0;
    if (mode < 2) {
        const int32_t t = 32768 - fr, t2 = (t * t) >> 15, t3 = (t2 * t) >> 15;    /* (1 - fraction)^3 */
        c->a0 = 24576;                                                            /* + 0.75 */
        if (mode == 0) {                                   /* phase x (1 + 15 t^3), up to 1 */
            ka = 65536 + 30 * t3;
            c->bp = (int32_t)((1u << 31) / (uint32_t)ka);
        } else {                                           /* two slopes meeting at (b, 0.5), b = 0.001 + 0.499 t^3 */
            const int32_t b = 33 + ((16351 * t3) >> 15);
            c->bp = b;
            ka = (int32_t)((1u << 30) / (uint32_t)b);                             /* 0.5 / b */
            kb = (int32_t)((1u << 30) / (uint32_t)(32768 - b));                   /* 0.5 / (1 - b) */
        }
    } else {                                               /* 0.25 + phase x (0.5 + 14.5 t^3), up to 0.75 */
        const int32_t t2 = (fr * fr) >> 15, t3 = (t2 * fr) >> 15;
        c->a0 = 8192;
        ka = 32768 + 29 * t3;
        c->bp = (int32_t)((1u << 30) / (uint32_t)ka);                             /* 0.5 / k */
    }
    if (c->bp > 32767) c->bp = 32767;
    gr_slope(ka, &c->ma, &c->sa);
    gr_slope(kb, &c->mb, &c->sb);
}

/* the carrier at phase p (Q15, 0 .. 32767): (sine(map(p)) + 1) / 4, Q15 (0 .. 0.5) */
static inline __attribute__((always_inline)) int32_t gr_carrier(const int16_t *tab, const gr_map *c, int32_t p)
{
    const int32_t x = p < c->bp ? p : c->bp, y = p - x;
    const int32_t q = c->a0 + (fm_mul16(x, c->ma) >> c->sa) + (fm_mul16(y, c->mb) >> c->sb);
    return (fm_sin(tab, (uint32_t)q << 17) + 32767) >> 2;
}

/* both grainlets: carrier c (Q15) x (sine 1 + sine 2 + 2 bleed) / (1 + bleed), Q15 */
static inline __attribute__((always_inline)) int32_t gr_pair(const int16_t *tab, int32_t c, uint32_t ph1, uint32_t ph2,
                                                             int32_t b2, int32_t g)
{
    const int32_t s4 = (fm_sin(tab, ph1) + fm_sin(tab, ph2) + b2) >> 2;          /* (s1 + s2 + 2 bleed) / 4 */
    return fm_mul16(fm_mul16(c, s4) >> 15, g) >> 12;
}

/* the carrier's period restarts within this sample: a BLEP for the step (Plaits' grainlet reset), and the formants
 * restart at the time since the restart. Out of the loop's line: it runs once a period. */
static __attribute__((noinline)) void gr_restart(const int16_t *tab, const gr_map *c, const gr_knobs *k, uint32_t cph,
                                                 uint32_t *ph1, uint32_t *ph2, uint32_t f1, uint32_t f2, int32_t b2,
                                                 int32_t g, int32_t *this_s, int32_t *next)
{
    const uint32_t q = cph >> k->sh;
    int32_t t = q >= 32768u ? 32767 : (int32_t)((q * (uint32_t)k->recip) >> 15);
    if (t > 32767) t = 32767;                                     /* the time since the restart, in samples (Q15) */
    const uint32_t u = (uint32_t)(32768 - t);
    const int32_t before = gr_pair(tab, gr_carrier(tab, c, 32767), *ph1 + (f1 >> 15) * u, *ph2 + (f2 >> 15) * u, b2, g);
    const int32_t after = gr_pair(tab, gr_carrier(tab, c, 0), 0, 0, b2, g);
    const int32_t disc = after - before;
    *this_s += (disc * ((t * t) >> 16)) >> 15;                                    /* + d t^2 / 2 */
    *next -= (disc * (int32_t)((u * u) >> 16)) >> 15;                            /* - d (1 - t)^2 / 2 */
    *ph1 = (f1 >> 15) * (uint32_t)t;
    *ph2 = (f2 >> 15) * (uint32_t)t;
}

/* harm, timbre, morph: knob words 0 .. 32767; inc0: the block's first increment at 88.2 kHz */
static inline void gr_knobs_make(gr_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = fm_clamp(harm, 0, 32767); timbre = fm_clamp(timbre, 0, 32767); morph = fm_clamp(morph, 0, 32767);
    uint32_t f = inc0 > GR_C_MAX ? GR_C_MAX : inc0 < GR_C_MIN ? GR_C_MIN : inc0;

    const int32_t n1 = 6144 + ((timbre * 21504) >> 15);                 /* 24 + 84 timbre, Q8 */
    k->f1 = gr_note(n1);
    k->f2 = gr_note(n1 - 6144 + ((harm * 12288) >> 15));                 /* + (-24 + 48 harmonics) */

    const int32_t cb = harm < 16384 ? 32767 - 2 * harm : 0;              /* carrier bleed: 1 - 2 harmonics */
    const int32_t bleed = (cb * (65536 - cb)) >> 15;                     /* cb (2 - cb) */
    k->b2 = 2 * bleed;
    k->g = (int32_t)((16384u * 32768u) / (uint32_t)(32768 + bleed));    /* 4 / (1 + bleed), Q12 */

    /* carrier_shape = 0.33 + (morph - 0.33) max(1 - 24 f0, 0), f0 the note at 47,872 Hz */
    const int32_t low = 32768 - (int32_t)(((f >> 16) * 22640u) >> 10);
    k->shape = fm_clamp(10813 + (((morph - 10813) * (low > 0 ? low : 0)) >> 15), 0, 32767);

    const uint32_t dc = ((f >> 16) * 30884u) >> 15;                      /* 2 pi 0.3 f, Q15 */
    k->dc = dc > 32767 ? 32767 : (int32_t)dc;

    const int sh = 31 - __builtin_clz(f) - 14;                           /* f >> sh in 2^14 .. 2^15 */
    k->sh = sh;
    k->recip = (int32_t)((1u << 30) / (f >> sh));
}

/* render n (<= 128) samples at 88.2 kHz; inc: per-sample increments; gain: Q15 level, Plaits' out_gain applied here */
static inline void gr_render(gr_voice *v, const gr_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out,
                             const int16_t *tab)
{
    if (v->start) {
        v->cph = v->ph1 = v->ph2 = 0; v->next = 0; v->lp = 0;
        v->f1 = k->f1; v->f2 = k->f2; v->g7 = k->g << 7; v->b7 = k->b2 << 7; v->shape = k->shape;
        v->start = 0;
    }
    v->shape += (k->shape - v->shape) >> 1;
    gr_map c;
    gr_map_make(&c, v->shape);

    const int32_t go = (gain * GR_OUT_GAIN) >> 15;
    uint32_t f1 = v->f1, f2 = v->f2;
    const int32_t d1 = ((int32_t)(k->f1 - f1)) >> 7, d2 = ((int32_t)(k->f2 - f2)) >> 7;
    int32_t g7 = v->g7, b7 = v->b7;
    const int32_t dg = k->g - (g7 >> 7), db = k->b2 - (b7 >> 7);
    uint32_t cph = v->cph, ph1 = v->ph1, ph2 = v->ph2;
    int32_t next = v->next, lp = v->lp;

    for (int j = 0; j < n; j++) {
        f1 += (uint32_t)d1; f2 += (uint32_t)d2; g7 += dg; b7 += db;
        const int32_t g = g7 >> 7, b2 = b7 >> 7;
        const uint32_t ci = (uint32_t)inc[j] > GR_C_MAX ? GR_C_MAX : (uint32_t)inc[j];
        int32_t this_s = next;
        next = 0;
        const uint32_t was = cph;
        cph += ci;
        if (__builtin_expect(cph < was, 0)) {             /* the carrier's period restarts (once a period) */
            gr_restart(tab, &c, k, cph, &ph1, &ph2, f1, f2, b2, g, &this_s, &next);
        } else {
            ph1 += f1; ph2 += f2;
        }
        next += gr_pair(tab, gr_carrier(tab, &c, (int32_t)(cph >> 17)), ph1, ph2, b2, g);

        /* DC blocker: x - lowpass(x) */
        const int32_t x = fm_clamp(this_s, -32767, 32767);
        lp += fm_mul16((x - (lp >> 12)) >> 1, k->dc) >> 2;
        const int32_t y = fm_clamp(x - (lp >> 12), -32767, 32767);
        out[j] = (int16_t)fm_clamp(fm_mul16(y, go) >> 15, -32767, 32767);
    }
    v->cph = cph; v->ph1 = ph1; v->ph2 = ph2; v->next = next; v->lp = lp;
    if (n == GR_BLOCK) { v->f1 = k->f1; v->f2 = k->f2; v->g7 = k->g << 7; v->b7 = k->b2 << 7; }
    else { v->f1 = f1; v->f2 = f2; v->g7 = g7; v->b7 = b7; }
}

/* ---- Plaits' AUX: the Z oscillator (ZOscillator, then the same DC blocker) ----
 * A sine (the formant) that restarts twice in each period of the note and fades out towards each restart, times a
 * contour at the note's pitch. The knobs:
 *   harmonics : the formant sine's starting phase and how it sits on its fade: three zones (Plaits' "mode")
 *   timbre    : the formant frequency, from the note up to 8 octaves above it (it follows the note; OUT's does not)
 *   morph     : the contour: a narrow window around each period's start (left), through none, to a sine at the
 *               note sliding in phase (right)
 * Numbers as above. Changes from Plaits: the formant frequency, shape and mode's two values (an offset and a phase
 * shift) ramp linearly across the block, the mode's from where the knob is at each block's end (Plaits ramps the
 * mode itself; the two differ only while harmonics crosses a zone's edge); the restart's time uses one reciprocal a
 * block; the sines are the OP-1's table; the DC blocker is gr_render's; a note restarts the phases. */
#define GR_AUX_GAIN  19661                /* Plaits' aux_gain for this model, 0.6 (Q15) */

typedef struct {
    uint32_t cph, fph;                    /* the note's phase (the restarts run at twice it) and the formant's */
    uint32_t ff;                          /* the formant increment at the end of the last block */
    int32_t shape, off, shift;            /* and the contour's shape, the offset (Q15), the phase shift (Q16 cycles) */
    int32_t next, lp;
    uint8_t start;
} gz_voice;

typedef struct {
    uint32_t ff;
    int32_t shape, off, shift, dc, recip; int sh;
} gz_knobs;

static inline void gz_voice_note(gz_voice *v) { v->start = 1; }

/* harm, timbre, morph: knob words 0 .. 32767; inc0: the block's first increment at 88.2 kHz; tab: the quarter sine */
static inline void gz_knobs_make(gz_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0,
                                 const int16_t *tab)
{
    harm = fm_clamp(harm, 0, 32767); timbre = fm_clamp(timbre, 0, 32767); morph = fm_clamp(morph, 0, 32767);
    const uint32_t f = inc0 > GR_C_MAX ? GR_C_MAX : inc0 < GR_C_MIN ? GR_C_MIN : inc0;
    const uint32_t ff = nr_inc_semis(f, (timbre * 96 * 256) >> 15);        /* the note + 96 timbre semitones */
    k->ff = ff > GR_F_MAX ? GR_F_MAX : ff;
    k->shape = morph;
    if (harm < 10912) {                                                  /* mode < 0.333 */
        k->off = 32767;
        k->shift = 16384 + 3 * harm;                                     /* 0.25 + 1.5 mode */
    } else {
        k->shift = 49119 - (((harm - 10813) * 3) >> 1);                  /* 0.7495 - 0.75 (mode - 0.33) */
        k->off = harm < 21824 ? -fm_sin(tab, (uint32_t)k->shift << 16) : 33;   /* -Sine(shift), or 0.001 */
    }
    const uint32_t dc = ((f >> 16) * 30884u) >> 15;                      /* 2 pi 0.3 f, Q15 */
    k->dc = dc > 32767 ? 32767 : (int32_t)dc;
    const int sh = 31 - __builtin_clz(f) - 14;
    k->sh = sh;
    k->recip = (int32_t)((1u << 30) / (f >> sh));
}

/* Plaits' Z: c the note's phase and whether it is in its second half, rd the fade (Q15, 1 at a restart to 0 before the
 * next), fph the formant's phase; shape, off Q15; shift Q32. Q15 out. */
static inline __attribute__((always_inline)) int32_t gz_z(const int16_t *tab, uint32_t c, int half, int32_t rd,
                                                          uint32_t fph, int32_t shape, int32_t off, uint32_t shift)
{
    const int32_t disc = fm_sin(tab, fph + shift);
    int32_t contour;
    if (shape < 16384) {
        const int32_t s2 = shape * 2;
        if (half) rd = fm_mul16(rd, s2) >> 15;
        contour = 32767 + (fm_mul16((fm_sin(tab, c + 0x40000000u) - 32767) >> 1, s2) >> 14);
    } else contour = fm_sin(tab, c + ((uint32_t)shape << 16));            /* Sine(c + shape / 2) */
    const int32_t a = fm_clamp((fm_mul16(rd, (off + disc) >> 1) >> 14) - off, -32767, 32767);
    return fm_mul16(a, contour) >> 15;
}

/* render n (<= 128) samples at 88.2 kHz; inc: per-sample increments; gain: Q15 level, Plaits' aux_gain applied here */
static inline void gz_render(gz_voice *v, const gz_knobs *k, const int32_t *inc, int n, int32_t gain, int16_t *out,
                             const int16_t *tab)
{
    if (v->start) {
        v->cph = v->fph = 0; v->next = 0; v->lp = 0;
        v->ff = k->ff; v->shape = k->shape; v->off = k->off; v->shift = k->shift;
        v->start = 0;
    }
    const int32_t go = (gain * GR_AUX_GAIN) >> 15;
    uint32_t ff = v->ff;
    const int32_t dff = ((int32_t)(k->ff - ff)) >> 7;
    int32_t shape7 = v->shape << 7, off7 = v->off << 7, shift7 = v->shift << 7;
    const int32_t dshape = k->shape - v->shape, doff = k->off - v->off, dshift = k->shift - v->shift;
    uint32_t cph = v->cph, fph = v->fph;
    int32_t next = v->next, lp = v->lp;

    for (int j = 0; j < n; j++) {
        ff += (uint32_t)dff; shape7 += dshape; off7 += doff; shift7 += dshift;
        const int32_t shape = shape7 >> 7, off = off7 >> 7;
        const uint32_t shift = (uint32_t)(shift7 >> 7) << 16;
        const uint32_t ci = (uint32_t)inc[j] > GR_C_MAX ? GR_C_MAX : (uint32_t)inc[j];
        int32_t this_s = next;
        next = 0;
        const uint32_t was = cph;
        cph += ci;
        const uint32_t dph = cph << 1;                          /* the restarts' phase: twice the note's */
        if (__builtin_expect((int32_t)(was ^ cph) < 0, 0)) {    /* it wrapped: a restart, its step band-limited */
            const uint32_t q = dph >> (k->sh + 1);
            int32_t t = q >= 32768u ? 32767 : (int32_t)((q * (uint32_t)k->recip) >> 15);
            if (t > 32767) t = 32767;                           /* the time since the restart, in samples (Q15) */
            const uint32_t u = (uint32_t)(32768 - t);
            const int wrapped = cph < was;                      /* the note's own period ended too */
            const int32_t before = gz_z(tab, wrapped ? 0u : 0x80000000u, 1, 0, fph + (ff >> 15) * u, shape, off, shift);
            const int32_t after = gz_z(tab, wrapped ? 0u : 0x80000000u, !wrapped, 32767, 0, shape, off, shift);
            const int32_t disc = after - before;
            this_s += (disc * ((t * t) >> 16)) >> 15;
            next -= (disc * (int32_t)((u * u) >> 16)) >> 15;
            fph = (ff >> 15) * (uint32_t)t;
        } else fph += ff;
        const int32_t rd = (fm_sin(tab, (dph >> 1) + 0x40000000u) + 32767) >> 1;   /* (1 + cos(pi d)) / 2 */
        next += gz_z(tab, cph, cph >= 0x80000000u, rd, fph, shape, off, shift);

        /* DC blocker: x - lowpass(x). The wave can sit a whole unit off centre (the left of morph), so the blocked
         * signal reaches +-2: it keeps that headroom until the gain */
        const int32_t x = fm_clamp(this_s, -40000, 40000);
        lp += fm_mul16((x - (lp >> 12)) >> 2, k->dc) >> 1;
        const int32_t y = fm_clamp(x - (lp >> 12), -65534, 65534);
        out[j] = (int16_t)fm_clamp(fm_mul16(y >> 1, go) >> 14, -32767, 32767);
    }
    v->cph = cph; v->fph = fph; v->next = next; v->lp = lp;
    if (n == GR_BLOCK) { v->ff = k->ff; v->shape = k->shape; v->off = k->off; v->shift = k->shift; }
    else { v->ff = ff; v->shape = shape7 >> 7; v->off = off7 >> 7; v->shift = shift7 >> 7; }
}

#endif
