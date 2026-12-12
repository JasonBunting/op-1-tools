/* Norn's filtered waveshapes: Plaits' virtual analog with a filter (plaits/dsp/engine2/virtual_analog_vcf_engine.cc
 * with plaits/dsp/oscillator/variable_shape_oscillator.h, stmlib's polyblep.h, its Svf and SoftClip; Emilie Gillet,
 * MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. One oscillator (saw to square to pulse) and a square an
 * octave below, through a soft clipper into a resonant filter that follows the note.
 * OUT (vf_render): the filter's low-pass, clipped, then a second, gentler low-pass blended in.
 * Plaits' AUX (vf_render_aux): the first filter's high-pass, clipped: the same sweep heard from above, thin where OUT
 * is full, with the same resonant peak.
 *   harmonics : the filter's character. Left: 24 dB an octave with full resonance (it whistles at the cutoff); a third
 *               of the way: 24 dB, no resonance; just past centre the second stage fades out (12 dB); right: 12 dB
 *               with full resonance. AUX has one stage only: resonance at both ends, none around centre.
 *   timbre    : the cutoff, from 2 octaves below the note (left) to 8 above (right), never past 11,968 Hz
 *   morph     : the wave: a saw with the low square under it (left), the saw alone, saw to square (a quarter to
 *               centre), the square narrowing to a thin pulse (three quarters) and widening again, the low square
 *               returning (right)
 *
 * Numbers: phases and frequencies Q30, the oscillators and the clippers Q24, the filters Q21, gains Q15. A filter's
 * coefficients: g = tan(pi f) as a 15-bit mantissa and a shift (rounded, so the integrators leave no DC: under 0.0002
 * of full scale, test/vf_test.c), r + g Q29, h = 1 / (1 + r g + g^2) Q15. Headroom: the clipper holds a filter's input
 * within 1.0; at full resonance (Q 48.5) its outputs ring to at most 62 (a square's fundamental, 1.27, times Q) and
 * its states to 85 (measured; 94 by sum). The states are held within 120, so whatever a knob jump leaves behind, with
 * g up to 1.15 and r up to 2 the largest sum, in - (r + g) s1 - s2, stays under 500 and the largest state before its
 * hold, s2 + 2 g bp, under 690, of Q21's 1024. The second filter's Q is at most 1.7.
 * Changes from Plaits:
 *   1. it is worked out at 44.1 kHz (Plaits: 47.9 kHz), then brought to the voice's 88.2 kHz by halfway points, as
 *      modal and analog's AUX: at 88.2 kHz OUT costs 44,000 to 49,000 simulator packets a block against a voice's
 *      31,000 (README), at 44.1 kHz 21,000 to 27,000 and AUX 15,000 to 19,000. The halfway points lose treble (1.1 dB
 *      at 10 kHz, 3 dB at 16 kHz), as they do there. VF_OUT_HALF 0 and VF_AUX_HALF 0 build either at 88.2 kHz;
 *   2. every frequency is kept in hertz (the oscillators' top, Plaits' kMaxFrequency, their pulse-width limits and the
 *      cutoff's ceiling, 11,968 Hz, are Plaits' own); the filter's tan is the series nr_tan28, not Plaits' short
 *      polynomial (0.2 % apart at the ceiling). The filter bends towards its own Nyquist: with the cutoff in its top
 *      octave AUX's sound below the cutoff is up to 1 dB under Plaits' (at 88.2 kHz it would be up to 3.6 dB over);
 *   3. the knobs are worked out once a block, then stepped 8 times across it, each step's filter coefficients worked
 *      out together (Plaits ramps every sample of its 12-sample block and recomputes the filter each sample); Q moves
 *      in a straight line as in Plaits, g = tan(cutoff) in a straight line where Plaits moves the cutoff; a still
 *      knob costs nothing;
 *   4. the clipper is a table of 97 points with straight lines between (Plaits divides), within 0.0001;
 *   5. a BLEP's time comes from the frequency's reciprocal, made once a block, unless the frequency moved over 3 % in
 *      that block (then it is divided), as analog's AUX;
 *   6. while the low square is silent (morph between 0.2 and 0.8) only its phase is kept;
 *   7. a voice starts at its knobs (Plaits glides in from zero once, at power-on).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef VF_DSP_H
#define VF_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "va_dsp.h"                        /* va_vso: Plaits' variable shape oscillator, and its BLEPs */
#include "vf_tables.h"

#define VF_BLOCK    128
#define VF_STEPS    8                      /* steps of the knobs a block */
#ifndef VF_OUT_HALF
#define VF_OUT_HALF 1                      /* OUT is worked out at 44.1 kHz (change 7) */
#endif
#ifndef VF_AUX_HALF
#define VF_AUX_HALF 1                      /* and AUX */
#endif
#define VF_FCUT     582795168u             /* the cutoff's ceiling, 0.25 at 47.9 kHz, at 88.2 kHz (Q32) */
#define VF_OUT_GAIN 32767                  /* Plaits' out_gain for this model, 1.0 (Q15) */
#define VF_AUX_GAIN 32767                  /* and its aux_gain, 1.0 */
#define VF_SMAX     (120 << 21)            /* a filter state's hold (Q21) */

typedef struct { int32_t sp, next; uint8_t high; } vf_sq;   /* the square an octave below */

typedef struct {
    va_osc osc;                            /* the oscillator (mp unused) */
    vf_sq sub;
    int32_t a1, a2, b1, b2;                /* the two filters' states (Q21) */
    int32_t f, fsub, pw, qa, sg, g, q, s2g, gain;   /* last block's knobs (vf_knobs) */
    int32_t last;                          /* at 44.1 kHz: the last sample, for the halfway points (Q15 << 8) */
    uint8_t start;
} vf_voice;

typedef struct {
    int32_t f, fsub, pw;                   /* the oscillators' frequencies (a worked-out sample), pulse width (Q30) */
    int32_t qa, sg;                        /* how square (Q15, 0 .. 32768), the low square's level (Q15) */
    int32_t g, q;                          /* tan(pi cutoff) (Q28), the resonance 0 .. 48 (Q20) */
    int32_t s2g, gain;                     /* the second stage's share (Q15, 0 .. 32768), the drive (Q15) */
} vf_knobs;

static inline void vf_voice_note(vf_voice *v) { (void)v; }   /* free-running, as in Plaits */

static inline __attribute__((always_inline)) void vf_knobs_any(vf_knobs *k, int32_t harm, int32_t timbre,
                                                               int32_t morph, uint32_t inc0, const int half)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    const uint32_t isub = (uint32_t)(((uint64_t)inc0 * 2151778747u) >> 32);   /* x 0.501 */
    k->qa = nr_clamp(4 * morph - 32768, 0, 32768);                       /* shape 2 m, 0.5 .. 1: saw to square */
    int32_t pw = morph < 24576 ? 2 * morph - 16384 : 81920 - 2 * morph;  /* 2 m - 0.5, or 2.5 - 2 m past 0.75 */
    pw = nr_clamp(pw, 16384, 32113) << 15;                               /* 0.5 .. 0.98 */
    if (half) {
        k->f = va_fclamp44(inc0 >> 1); k->fsub = va_fclamp44(isub >> 1);
        if (k->f >= VA_FMAX44) k->pw = VA_ONE / 2;
        else { const int32_t lo = nr_mulhi(k->f, VA_PWK) << 2; k->pw = nr_clamp(pw, lo, VA_ONE - lo); }
    } else {
        k->f = va_fclamp(inc0 >> 2); k->fsub = va_fclamp(isub >> 2);
        k->pw = va_pw_hold(pw, k->f);
    }
    const int32_t dm = (morph > 16384 ? morph - 16384 : 16384 - morph) - 9830;
    k->sg = nr_clamp(5 * dm, 0, 32767);                                  /* 5 (|m - 0.5| - 0.3) */
    /* the cutoff: the note + 120 (timbre - 0.2) semitones */
    uint32_t fc = nr_inc_semis(inc0, ((timbre * 30720) >> 15) - 6144);
    if (fc > VF_FCUT) fc = VF_FCUT;
    k->g = nr_tan28(half ? 2 * fc : fc);
    k->s2g = nr_clamp(85197 - 4 * harm, 0, 32768);                       /* 1 - 4 (h - 0.4) */
    const int32_t dh = (harm > 16384 ? harm - 16384 : 16384 - harm) - 4096;
    const int32_t res = dh > 0 ? (dh * 21848) >> 13 : 0;                 /* 2.667 (|h - 0.5| - 0.125), Q15 */
    const int32_t res2 = (res * res) >> 15;
    k->q = ((res2 * res2) >> 15) * 48 * 32;                              /* 48 res^4, Q20 */
    k->gain = nr_clamp(harm + 4915, 22938 - ((res2 * 9830) >> 15), 32767);   /* h + 0.15, 0.7 - 0.3 res^2 .. 1 */
}
static inline void vf_knobs_make(vf_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    vf_knobs_any(k, harm, timbre, morph, inc0, VF_OUT_HALF);
}
static inline void vf_knobs_make_aux(vf_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    vf_knobs_any(k, harm, timbre, morph, inc0, VF_AUX_HALF);
}

/* stmlib's SoftClip, Q24 in (any size) and out (within 1.0) */
static inline __attribute__((always_inline)) int32_t vf_soft(int32_t x)
{
    const int neg = x < 0;
    if (neg) x = -x;
    if (x > (3 << 24) - 1) x = (3 << 24) - 1;
    const int i = x >> 19;
    const int32_t a = vf_soft_tab[i];
    const int16_t d = (int16_t)((vf_soft_tab[i + 1] - a) >> 5), fr = (int16_t)((x >> 9) & 1023);   /* d <= 2^14 */
    const int32_t y = a + (((int32_t)d * fr) >> 5);
    return neg ? -y : y;
}

/* a step's filter coefficients. g = tan(pi f) (Q28, up to 1.15) is used as gm 2^-k: gm a 15-bit mantissa, the shift
 * right rounded (sr, rnd) or, for g of 0.5 and more, left (sl). r = 1 / Q (Q24); r + g (Q29); h (Q15). */
typedef struct {
    int32_t gm, rnd, r1, r2, rg1, h1, rg2, h2;
    int sr, sl;
} vf_co;
static inline void vf_coef_r(vf_co *c, int32_t q, const int two)
{
    c->r1 = nr_recip24((1 << 24) + (q << 5)) << 1;                       /* Q = 0.5 + q: r = 2 / (1 + 2 q) */
    if (two) c->r2 = nr_recip24((1 << 24) + nr_mulhi(q << 1, 1717986918)) << 1;   /* Q = 0.5 + 0.025 q: 0.8 q20 */
}
static inline void vf_coef_g(vf_co *c, int32_t g, const int two)
{
    int32_t m = g < 1 ? 1 : g;
    int k = 0;
    if (m >= 1 << 28) { m >>= 1; k = -1; }
    else while (m < 1 << 27 && k < 16) { m <<= 1; k++; }
    c->gm = m >> 13;
    c->sr = k > 0 ? k : 0; c->sl = k < 0 ? 1 : 0; c->rnd = k > 0 ? 1 << (k - 1) : 0;
    const int32_t gg = nr_mulhi(g, g);                                   /* g^2, Q24 */
    c->rg1 = (c->r1 << 5) + (g << 1);
    c->h1 = nr_clamp(nr_recip24((1 << 24) + (nr_mulhi(c->r1, g) << 4) + gg) >> 9, 0, 32767);
    if (two) {
        c->rg2 = (c->r2 << 5) + (g << 1);
        c->h2 = nr_clamp(nr_recip24((1 << 24) + (nr_mulhi(c->r2, g) << 4) + gg) >> 9, 0, 32767);
    }
}

static inline int32_t vf_hold(int32_t s) { return nr_clamp(s, -VF_SMAX, VF_SMAX); }

/* n samples (n = VF_BLOCK) of OUT (aux 0) or AUX (aux 1), gain Q15 (Plaits' out_gain or aux_gain applied too); half:
 * n / 2 are worked out, at 44.1 kHz, then up to 88.2 kHz by halfway points as modal does */
static inline __attribute__((always_inline)) void vf_run(vf_voice *v, const vf_knobs *k, int n, int32_t gain,
                                                         int16_t *out, const int aux, const int half)
{
    if (!v->start) {                                                     /* first block: no glide in */
        v->start = 1;
        v->osc.prev = k->pw;
        v->f = k->f; v->fsub = k->fsub; v->pw = k->pw; v->qa = k->qa; v->sg = k->sg; v->g = k->g; v->q = k->q;
        v->s2g = k->s2g; v->gain = k->gain;
    }
    const int sh = 3, per = (half ? n / 2 : n) / VF_STEPS;               /* VF_STEPS = 1 << sh steps a block */
    const int32_t df = (k->f - v->f) >> sh, dfsub = (k->fsub - v->fsub) >> sh, dpw = (k->pw - v->pw) >> sh;
    const int32_t dqa = ((k->qa - v->qa) << 8) >> sh, dsg = ((k->sg - v->sg) << 8) >> sh;
    const int32_t dg = (k->g - v->g) >> sh, dq = (k->q - v->q) >> sh;
    const int32_t ds2 = ((k->s2g - v->s2g) << 8) >> sh, dgain = ((k->gain - v->gain) << 8) >> sh;
    int32_t f = v->f, fsub = v->fsub, pw = v->pw, qa = v->qa << 8, sg = v->sg << 8, g = v->g, q = v->q;
    int32_t s2 = v->s2g << 8, dr = v->gain << 8;
    const int sub_on = v->sg || k->sg;
    const va_rc c0 = { 0, 0 };
    const va_rc cf = va_rcp(k->f, v->f), cs = va_rcp(k->fsub, v->fsub);
    const int32_t og = (gain * (aux ? VF_AUX_GAIN : VF_OUT_GAIN)) >> 15;
    va_osc o = v->osc;
    o.mp = 0;                                                            /* no master: never synced */
    int32_t up = v->sub.sp, unext = v->sub.next, uhigh = v->sub.high;
    int32_t a1 = v->a1, a2 = v->a2, b1 = v->b1, b2 = v->b2, last = v->last;
    vf_co c;
    vf_coef_r(&c, q, !aux);
    vf_coef_g(&c, g, !aux);
    for (int s = 0; s < VF_STEPS; s++) {
        f += df; fsub += dfsub; pw += dpw; qa += dqa; sg += dsg; s2 += ds2; dr += dgain;
        if (dq) { q += dq; vf_coef_r(&c, q, !aux); }
        if (dg | dq) { g += dg; vf_coef_g(&c, g, !aux); }
        const int32_t qa15 = qa >> 8, sg15 = va_g(sg >> 8), s215 = va_g(s2 >> 8), dr15 = va_g(dr >> 8);
        const int32_t gm = c.gm, rnd = c.rnd, rg1 = c.rg1, h1 = c.h1, rg2 = c.rg2, h2 = c.h2;
        const int sr = c.sr, sl = c.sl;
#define VF_INT(x) (half ? (((nr_mulq15(x, gm) + rnd) >> sr) << sl) : ((nr_mulq15(x, gm) + rnd) >> sr))
        for (int j = 0; j < per; j++) {
            int32_t x = 2 * va_vso(&o, 0, f, pw, 0, 0, 0, qa15, c0, cf) - VA_ONE24;
            if (sub_on) {                                                /* the square: va_vso at pw 0.5, all square */
                int32_t ts = unext, nx = 0;
                up += fsub;
                if (!uhigh) {
                    if (up >= VA_ONE / 2) {
                        const int32_t t = va_fr(up - VA_ONE / 2, fsub, cs);
                        ts += va_tb(t) << 9; nx += va_nb(t) << 9; uhigh = 1;
                    }
                } else if (up >= VA_ONE) {
                    up -= VA_ONE;
                    const int32_t t = va_fr(up, fsub, cs);
                    ts -= va_tb(t) << 9; nx -= va_nb(t) << 9; uhigh = 0;
                }
                if (uhigh) nx += VA_ONE24;
                unext = nx;
                x += nr_mulq15(2 * ts - VA_ONE24, sg15);
            }
            const int32_t in = vf_soft(nr_mulq15(x, dr15)) >> 3;         /* Q21 */
            /* the first filter */
            const int32_t hp = nr_mulq15(in - (nr_mulhi(a1, rg1) << 3) - a2, h1);
            const int32_t v1 = VF_INT(hp), bp = v1 + a1;
            const int32_t v2 = VF_INT(bp), lp = v2 + a2;
            a1 = vf_hold(v1 + bp); a2 = vf_hold(v2 + lp);
            int32_t y;
            if (aux) y = vf_soft(nr_mulq15(nr_clamp(hp, -(4 << 21), 4 << 21) << 3, dr15));
            else {
                y = vf_soft(nr_mulq15(nr_clamp(lp, -(4 << 21), 4 << 21) << 3, dr15));
                /* the second, blended in */
                const int32_t hq = nr_mulq15((y >> 3) - (nr_mulhi(b1, rg2) << 3) - b2, h2);
                const int32_t w1 = VF_INT(hq), bq = w1 + b1;
                const int32_t w2 = VF_INT(bq), lq = w2 + b2;
                b1 = vf_hold(w1 + bq); b2 = vf_hold(w2 + lq);
                y += nr_mulq15(vf_soft(nr_clamp(lq, -(4 << 21), 4 << 21) << 3) - y, s215);
            }
            if (half) {
                const int32_t p = nr_clamp(y >> 9, -65536, 65535) * og >> 7;   /* Q15 << 8 */
                *out++ = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
                *out++ = (int16_t)nr_clamp(p >> 8, -32768, 32767);
                last = p;
            } else
                *out++ = (int16_t)nr_clamp((nr_clamp(y >> 9, -65536, 65535) * og) >> 15, -32768, 32767);
        }
#undef VF_INT
    }
    if (!sub_on) {                                                       /* the silent square: its phase only */
        const uint32_t p = ((uint32_t)up << 2) + (uint32_t)(half ? n / 2 : n) * ((uint32_t)k->fsub << 2);
        up = (int32_t)(p >> 2);
        uhigh = up >= VA_ONE / 2;
        unext = uhigh ? VA_ONE24 : 0;
    }
    v->osc = o;
    v->sub.sp = up; v->sub.next = unext; v->sub.high = (uint8_t)uhigh;
    v->a1 = a1; v->a2 = a2; v->b1 = b1; v->b2 = b2; v->last = last;
    v->f = k->f; v->fsub = k->fsub; v->pw = k->pw; v->qa = k->qa; v->sg = k->sg; v->g = k->g; v->q = k->q;
    v->s2g = k->s2g; v->gain = k->gain;
}

/* OUT from vf_knobs_make's knobs, AUX from vf_knobs_make_aux's */
static inline void vf_render(vf_voice *v, const vf_knobs *k, int n, int32_t gain, int16_t *out)
{
    vf_run(v, k, n, gain, out, 0, VF_OUT_HALF);
}
static inline void vf_render_aux(vf_voice *v, const vf_knobs *k, int n, int32_t gain, int16_t *out)
{
    vf_run(v, k, n, gain, out, 1, VF_AUX_HALF);
}
#endif
