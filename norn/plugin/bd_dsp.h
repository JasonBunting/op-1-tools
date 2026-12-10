/* Norn's bass drum: Plaits' bass drum engine (plaits/dsp/engine/bass_drum_engine.cc with
 * plaits/dsp/drums/analog_bass_drum.h, plaits/dsp/fx/overdrive.h and stmlib's Svf; Emilie Gillet, MIT; see NOTICE) in
 * integers for the OP-1's 88.2 kHz voices. OUT (bd_render): the "analog" kick, a pulse ringing a resonant filter whose
 * pitch is kicked up at the attack and pushed by its own output, through Plaits' overdrive. Plaits' AUX (bdx_*, at the
 * end, from plaits/dsp/drums/synthetic_bass_drum.h): the "synthetic" kick, a sine swept down by an envelope, with a
 * click and a burst of noise at the attack. Each note strikes it; it rings out on its own, under T2's envelope.
 *   harmonics : the attack's pitch kick (left quarter), then the drum's own pitch push, then overdrive (right half)
 *   timbre    : the tone: dark (left) to bright with the click let through (right)
 *   morph     : the decay: a short thump (left) to a long boom (right)
 *
 * Numbers: signals Q24, filter coefficients Q28, frequencies Q30, gains Q15. Changes from Plaits:
 *   1. 88.2 kHz, every frequency and time kept in hertz and seconds (the one-pole smoothers and decays have the same
 *      time constants; the resonator's Q is worked out from Plaits' frequency units, so it rings as long);
 *   2. the resonator's tan is its series (to x^5) where Plaits uses its "dirty" fit for 47.9 kHz, and 1 / Q, the
 *      filter's gain, the diodes and the soft clip take their reciprocals from a table (nr_recip24);
 *   3. the accent is Plaits' with nothing patched to LEVEL, 0.8 (velocity sets the level, as in every Norn model).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef BD_DSP_H
#define BD_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "fm_dsp.h"                        /* fm_sin, for the synthetic kick */

#define BD_BLOCK     128
#define BD_ONE       (1 << 24)
#define BD_TRIG      88                    /* the trigger pulse, Plaits' 48 samples (its times count 48 kHz) */
#define BD_FMPULSE   531                   /* the attack's pitch kick, Plaits' 288 samples */
#define BD_PULSE_DK  1011510099            /* the pulse's decay a sample, 0.2 ms (Q30) */
#define BD_PULSE_LP  127871334             /* its filter, 0.1 ms (Q30) */
#define BD_RETRIG_DK 1073498970            /* the retrigger pulse's decay, 50 ms (Q30) */
#define BD_FMAX      233118067             /* Plaits' cap, 0.4 at 47.9 kHz (Q30) */
#define BD_ACCENT    26214                 /* 0.8 */
#define BD_OUT_GAIN  26214                 /* Plaits' out_gain for this model, 0.8 (Q15) */

typedef struct {
    int32_t pulse, pulse_lp, fm_lp, retrig, lp, tone_lp, s1, s2;   /* Q24 (the resonator's s1, s2: Q27) */
    int32_t pre, post;                                             /* last block's overdrive gains (Q26, Q28) */
    int16_t pulse_left, fm_left;
    uint8_t trig, start;
} bd_voice;

typedef struct {
    int32_t f0;                            /* the note, Q30 */
    int32_t qk;                            /* q x 1.8424 (Plaits' frequency units), Q9: Q - 1 = qk x f */
    int32_t scale;                         /* 0.001 / f0 in Plaits' units, Q28 */
    int32_t tone_c;                        /* the tone's one-pole coefficient, Q30 */
    int32_t leak;                          /* 0.08 (tone + 0.25), Q15 */
    int32_t afm, sfm;                      /* attack and self pitch kick amounts, Q15 */
    int32_t pre, post;                     /* the overdrive's gains, Q26 and Q28 */
} bd_knobs;

static inline void bd_voice_note(bd_voice *v) { v->trig = 1; }

/* 1 / x for x Q8 >= 1.0, as Q28 */
static inline int32_t bd_recip_q8(int32_t x8)
{
    if (x8 <= 256) return 1 << 28;
    int s = 0;
    while ((x8 >> s) >= 1 << 15) s++;                    /* y = x / 2^s below 128.0 */
    return (nr_recip24((x8 >> s) << 16) << 4) >> s;
}
/* Plaits' Diode: x, or 0.7 (2x) / (1 + |2x|) below 0 (Q24) */
static inline int32_t bd_diode(int32_t x)
{
    if (x >= 0) return x;
    if (x < -60 * BD_ONE) x = -60 * BD_ONE;
    const int32_t x2 = 2 * x;
    return nr_mulq15(nr_mulhi(x2, nr_recip24(BD_ONE - x2) << 6) << 2, 22938);
}
/* stmlib's SoftClip, Q24: x (27 + x^2) / (27 + 9 x^2), held at +-1 past +-3 */
static inline int32_t bd_softclip(int32_t x)
{
    if (x <= -3 * BD_ONE) return -BD_ONE;
    if (x >= 3 * BD_ONE) return BD_ONE;
    const int32_t x2 = nr_mulhi(x << 4, x << 4);                                  /* Q24 */
    const int32_t num = nr_mulhi(x << 4, 27 * BD_ONE + x2) << 4;                   /* x (27 + x^2), Q24 */
    const int32_t den = nr_recip24(BD_ONE + nr_mulq15(x2, 10923));                 /* 1 / (1 + x^2 / 3) */
    return nr_mulq15(nr_mulhi(num, den << 6) << 2, 1214);                         /* / 27 */
}

/* the tone: Plaits' one-pole coefficient min(4 f0 2^(9 tone), 1), as the same pole at another rate (Q30): f0 a sample
 * at 88.2 kHz (Q30); rate16 = 47872 / the rate, Q16 */
static inline int32_t bd_tone_c_(uint32_t f0, int32_t timbre, int32_t rate16)
{
    const uint32_t c = nr_inc_semis((uint32_t)(((uint64_t)f0 * 4 * 965948) >> 19), (timbre * 108 * 256) >> 15);
    if (c >= 1u << 30) return 1 << 30;
    /* 1 - (1 - c)^(47872 / 88200) */
    const uint32_t p = (1u << 30) - c;                   /* the pole, Q30 */
    int32_t e = 0;                                       /* -log2(p), Q16 */
    uint32_t m = p;
    while (m < 1u << 29) { m <<= 1; e += 1 << 16; }
    /* m in 0.5 .. 1: log2 by the series of ln((1 + y) / (1 - y)), y = (1 - m) / (1 + m) */
    const int64_t y = ((int64_t)((1u << 30) - m) << 30) / ((1u << 30) + m);   /* Q30 */
    const int64_t y2 = (y * y) >> 30;
    const int64_t l = (y * ((1LL << 30) + ((y2 * ((1LL << 30) / 3 + ((y2 * ((1LL << 30) / 5)) >> 30))) >> 30))) >> 30;
    e += (int32_t)((l * 2 * 94548) >> 30);               /* 2 artanh(y) / ln 2, Q16 (1 / ln 2 = 94548 / 65536) */
    return (1 << 30) - nr_exp2n((int32_t)(((int64_t)e * rate16) >> 16));
}
static inline int32_t bd_tone_c(uint32_t f0, int32_t timbre) { return bd_tone_c_(f0, timbre, 35571); }   /* 88.2 kHz: x 0.54277 */

static inline void bd_knobs_make(bd_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    uint32_t f0 = inc0 >> 2;
    if (f0 > BD_FMAX) f0 = BD_FMAX;
    if (f0 < 1024) f0 = 1024;
    k->f0 = (int32_t)f0;
    /* Q = 1 + q f, q = 1500 x 2^(80 decay / 12), f in Plaits' units */
    const uint32_t q = nr_inc_semis(1500, (morph * 80 * 256) >> 15);
    k->qk = (int32_t)(((uint64_t)q * 965948) >> 10);                    /* x 1.8424 (Q19), as Q9 */
    const uint64_t sc = 156442886229735ULL / f0;                       /* 0.001 / (1.8424 f0), Q28 */
    k->scale = sc > 0x7F000000u ? 0x7F000000 : (int32_t)sc;
    k->tone_c = bd_tone_c(f0, timbre);
    k->leak = (int32_t)((2621 * (timbre + 8192)) >> 15);                 /* 0.08 (tone + 0.25) */
    k->afm = harm >= 8192 ? 32767 : harm * 4;                           /* min(4 h, 1) */
    k->sfm = nr_clamp(harm * 4 - 32767, 0, 32767);                      /* 4 h - 1, 0 .. 1 */
    /* the overdrive: drive 0.5 + 0.5 max(2 h - 1, 0) max(1 - 16 f0, 0) */
    const int32_t dh = nr_clamp(2 * harm - 32767, 0, 32767);
    const int32_t hf = nr_clamp(32767 - (int32_t)(((int64_t)f0 * 965948) >> 30), 0, 32767);   /* 1 - 16 f (Plaits) */
    const int32_t d = 16384 + (((dh * hf) >> 15) >> 1);                 /* Q15 */
    const int32_t d2 = (d * d) >> 15;
    const int32_t pa = d >> 1;                                           /* d / 2 */
    const int32_t pb = (int32_t)(((int64_t)((d2 * d2) >> 15) * d * 24) >> 15);   /* 24 d^5 */
    const int32_t pre = pa + (int32_t)(((int64_t)(pb - pa) * d2) >> 15); /* Q15 */
    const int32_t sq = (d * (65536 - d)) >> 15;                          /* d (2 - d) */
    const int32_t sc2 = bd_softclip((int32_t)(((int64_t)(10813 + (((int64_t)sq * (pre - 10813)) >> 15))) << 9));
    k->pre = pre << 11;                                                  /* Q26 */
    k->post = (int32_t)(((int64_t)1 << 52) / (sc2 > 1 << 22 ? sc2 : 1 << 22));   /* 1 / SoftClip, Q28 (<= 4) */
}

/* n samples (n = BD_BLOCK), gain Q15 (out_gain applied too) */
static inline void bd_render(bd_voice *v, const bd_knobs *k, int n, int32_t gain, int16_t *out)
{
    if (!v->start) { v->start = 1; v->pre = k->pre; v->post = k->post; }
    if (v->trig) {                                       /* a note strikes */
        v->trig = 0;
        v->pulse_left = BD_TRIG;
        v->fm_left = BD_FMPULSE;
        v->lp = 0;
    }
    const int32_t height = 3 * BD_ONE + 7 * nr_mulq15(BD_ONE, BD_ACCENT);   /* 3 + 7 accent */
    const int32_t dpre = (k->pre - v->pre) >> 7, dpost = (k->post - v->post) >> 7;
    int32_t pre = v->pre, post = v->post;
    int32_t pulse = v->pulse, plp = v->pulse_lp, fmlp = v->fm_lp, rtg = v->retrig, lp = v->lp, tlp = v->tone_lp;
    int32_t s1 = v->s1, s2 = v->s2;
    int pl = v->pulse_left, fl = v->fm_left;
    const int32_t og = (gain * BD_OUT_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        pre += dpre; post += dpost;
        /* the trigger pulse and its decay */
        int32_t p;
        if (pl) { pl--; p = pl ? height : height - BD_ONE; pulse = p; }
        else { pulse = nr_mulhi(pulse, BD_PULSE_DK) << 2; p = pulse; }
        plp += nr_mulhi(p - plp, BD_PULSE_LP) << 2;
        p = bd_diode((p - plp) + nr_mulq15(p, 1442));                     /* + 0.044 p */
        /* the attack's pitch pulse, and the retrigger dip when it ends */
        int32_t fp = 0;
        if (fl) { fl--; fp = BD_ONE; rtg = fl ? 0 : -13421773; }         /* -0.8 */
        else rtg = nr_mulhi(rtg, BD_RETRIG_DK) << 2;
        fmlp += nr_mulhi(fp - fmlp, BD_PULSE_LP) << 2;
        /* the resonator's frequency: kicked by the attack and by its own low-pass */
        const int32_t punch = 11744051 + bd_diode(10 * nr_clamp(lp, -12 * BD_ONE, 12 * BD_ONE) - BD_ONE);   /* 0.7 + */
        const int32_t fac = nr_mulq15(fmlp + nr_mulq15(fmlp, 22938), k->afm)   /* 1.7 attack */
                          + nr_mulq15(nr_mulq15(punch, 2621), k->sfm);    /* 0.08 punch */
        int32_t f = k->f0 + (nr_mulhi(k->f0, nr_clamp(fac, -BD_ONE, 7 * BD_ONE) << 4) << 4);
        f = nr_clamp(f, 0, BD_FMAX);
        /* the filter: g = tan(pi f) by its series, r = 1 / (1 + q f) */
        const int32_t x = nr_mulhi(f, 1686629713) << 1;                   /* pi f, Q28 */
        const int32_t x2 = nr_mul28(x, x);
        const int32_t g = x + nr_mul28(x, nr_mul28(x2, 89478485 + nr_mul28(x2, 35791394)));
        const int32_t r = bd_recip_q8(256 + nr_mulhi(f << 1, k->qk));
        const int32_t rg = r + g;
        const int32_t h = nr_recip24(BD_ONE + (nr_mul28(rg, g) >> 4)) << 4;   /* 1 / (1 + r g + g^2), Q28 */
        /* the resonator runs in Q27 (s1, s2, here): at a low note's tiny g, Q24 left a deadband that held a small DC */
        const int32_t in = nr_clamp(nr_mul28(p - nr_mulq15(rtg, 6554), k->scale), -15 * BD_ONE, 15 * BD_ONE) << 3;
        const int64_t sum = (int64_t)in - nr_mul28(rg, s1) - s2;            /* saturated: loud low kicks reach Q27's edge */
        const int32_t hp = nr_mul28(sum > 0x7FFFFFFF ? 0x7FFFFFFF : sum < -0x7FFFFFFF ? -0x7FFFFFFF : (int32_t)sum, h);
        const int32_t gh = nr_mul28(g, hp), bp27 = gh + s1;
        s1 = gh + bp27;
        const int32_t gb = nr_mul28(g, bp27), lp27 = gb + s2;
        s2 = gb + lp27;
        const int32_t bp = bp27 >> 3;
        lp = lp27 >> 3;
        /* the tone, then the overdrive */
        tlp += nr_mulhi(nr_mulq15(p, k->leak) + bp - tlp, k->tone_c) << 2;
        const int32_t y = nr_mul28(bd_softclip(nr_mulhi(nr_clamp(tlp, -5 * BD_ONE, 5 * BD_ONE), pre) << 6), post);
        out[j] = (int16_t)nr_clamp((nr_clamp(y >> 9, -65536, 65535) * og) >> 15, -32768, 32767);
    }
    v->pre = k->pre; v->post = k->post;
    v->pulse = pulse; v->pulse_lp = plp; v->fm_lp = fmlp; v->retrig = rtg; v->lp = lp; v->tone_lp = tlp;
    v->s1 = s1; v->s2 = s2; v->pulse_left = (int16_t)pl; v->fm_left = (int16_t)fl;
}

/* ---- Plaits' AUX: the synthetic bass drum (SyntheticBassDrum with TRIG patched, accent 0.8) ----
 *   harmonics : the pitch sweep at the attack: how far (left half), then how long it takes (right half)
 *   timbre    : the tone's low-pass, and how loud the attack's click and noise are
 *   morph     : the decay; a long decay also cleans the sine (the left is a little dirtier)
 * A sine with a rounded-triangle distortion mixed in (and its phase shaken by filtered noise), its level from a
 * "transistor" curve driven by the body's envelope, plus a click and a burst of noise under a faster envelope; all
 * through the tone's low-pass. Numbers: phases Q32, envelopes Q30, signals Q24. Changes from Plaits: it runs at
 * 44.1 kHz (near Plaits' own 47.9 kHz; at 88.2 kHz it costs 2.7 x a voice's budget) and goes up to 88.2 kHz by halfway
 * points, as modal does; every one-pole has the same time constant, every envelope the same decay a second and the
 * pulses the same lengths; the noise sources are scaled by sqrt(44100 / 47872), which keeps their level under the same
 * filters; the divisions take their reciprocals from a table. The envelopes are first-order in their rates (under
 * 0.5 % off), and lose one more step of 2^-30 a sample, so that they reach 0 (the product alone rounds to nothing
 * 85 dB down, where a long decay would hum on). */
#define BDX_BODY     44                    /* the body's hold, 1 ms (samples at 44.1 kHz) */
#define BDX_FMPULSE  57                    /* the pitch envelope's hold, 1.3 ms */
#define BDX_ACCENT   923417969             /* 0.3 + 0.7 x 0.8, Q30 */
#define BDX_FMAX     466236134             /* the note's top, Plaits' 0.4 at 47.9 kHz, a 44.1 kHz sample (Q30) */
#define BDX_FCAP     582795166             /* the swept pitch's top, 0.5 at 47.9 kHz */
#define BDX_C_PN     2330981               /* the phase noise's one-pole (Plaits' 0.002), Q30 */
#define BDX_C_ENV    116044538             /* the envelopes' smoothing (0.1) */
#define BDX_C_UP     567777855             /* the click's slope up (0.5) and down (0.1, as BDX_C_ENV) */
#define BDX_C_HP     46542857              /* its high-pass (0.04) */
#define BDX_C_NLP    58152939              /* the attack noise's low-pass (0.05) */
#define BDX_C_NHP    5826703               /* and high-pass (0.005) */
#define BDX_CG       99873789              /* the click's filter, 5 kHz, Q 2: g, 1 / Q + g, 1 / (1 + g / Q + g^2), Q28 */
#define BDX_CRG      234091517
#define BDX_CH       202675822
#define BDX_NCOMP    15725                 /* sqrt(44100 / 47872), Q14 */
#define BDX_X_TR     19478310              /* the transient's decay a sample, 1 / (5 ms), Q32 */

typedef struct {
    uint32_t phase, rng;
    int32_t pn;                            /* the phase's noise, Q24 */
    int32_t fm, fm_lp, body, body_lp, tr, tr_lp;   /* the envelopes and their smoothed copies, Q30 */
    int32_t c_lp, c_hp, cs1, cs2;          /* the click, Q24 */
    int32_t n_lp, n_hp;                    /* the attack noise, Q24 */
    int32_t tone_lp;                       /* Q24 */
    int32_t last;                          /* the last 44.1 kHz sample, for the halfway points (Q15 << 8) */
    int16_t body_left, fm_left;
    uint8_t trig, start;
} bdx_voice;

typedef struct {
    int32_t f0;                            /* the note, a 44.1 kHz sample, Q30 */
    int32_t dirt;                          /* Q15, 0 .. 0.4 */
    int32_t fma;                           /* 3.5 x the sweep's amount, Q28 */
    int32_t x_fm, x_body;                  /* the envelopes' decay a sample, Q32 */
    int32_t tone_c;                        /* Q30 */
    int32_t level;                         /* the transient's level, Q15 */
} bdx_knobs;

static inline void bdx_voice_note(bdx_voice *v) { v->trig = 1; }

static inline void bdx_knobs_make(bdx_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    uint32_t f0 = inc0 >> 1;
    if (f0 > BDX_FMAX) f0 = BDX_FMAX;
    if (f0 < 2048) f0 = 2048;
    k->f0 = (int32_t)f0;
    const int32_t decay = (morph * morph) >> 15;
    /* dirtiness (0.4 - 0.25 morph^2) max(1 - 8 f0, 0), f0 in Plaits' units */
    const int32_t hf = nr_clamp(32767 - (int32_t)(((int64_t)f0 * 241487) >> 30), 0, 32767);
    k->dirt = ((13107 - (decay >> 2)) * hf) >> 15;
    const int32_t amount = harm >= 16384 ? 32767 : harm * 2;             /* min(2 h, 1) */
    k->fma = (int32_t)(((int64_t)amount * 939524096) >> 15);            /* x 3.5, Q28 */
    int32_t fd = nr_clamp(2 * harm - 32767, 0, 32767);                  /* max(2 h - 1, 0), squared */
    fd = (fd * fd) >> 15;
    k->x_fm = (int32_t)(((int64_t)12173944 << 15) / (32768 + 4 * fd));  /* 1 / (8 ms (1 + 4 fd)) */
    k->x_body = (int32_t)(((int64_t)4869578 * nr_exp2n(decay * 10)) >> 30);   /* 1 / 20 ms x 2^(-5 decay) */
    k->tone_c = bd_tone_c_(f0 >> 1, timbre, 71142);                      /* the same pole, at 44.1 kHz */
    k->level = timbre;
}

/* n samples (n = BD_BLOCK; n / 2 are worked out), gain Q15 (aux_gain, 0.8 as out_gain, applied too), tab the sine
 * (fm_sin's) */
static inline void bdx_render(bdx_voice *v, const bdx_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    if (!v->start) {                                     /* the click's input rests at 1, the noise's (0 .. 1) at 0.5: */
        v->start = 1;                                    /* both filters start settled, as in a module left running */
        v->c_lp = v->c_hp = BD_ONE;
        v->n_lp = v->n_hp = BD_ONE / 2;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    }
    if (v->trig) {
        v->trig = 0;
        v->fm = 1 << 30;
        v->body = v->tr = BDX_ACCENT;
        v->body_left = BDX_BODY;
        v->fm_left = BDX_FMPULSE;
    }
    uint32_t phase = v->phase, rng = v->rng;
    int32_t pn = v->pn, fm = v->fm, fm_lp = v->fm_lp, body = v->body, body_lp = v->body_lp, tr = v->tr, tr_lp = v->tr_lp;
    int32_t c_lp = v->c_lp, c_hp = v->c_hp, cs1 = v->cs1, cs2 = v->cs2, n_lp = v->n_lp, n_hp = v->n_hp;
    int32_t tone_lp = v->tone_lp;
    int bl = v->body_left, fl = v->fm_left;
    const int32_t og = (gain * BD_OUT_GAIN) >> 15;
    int32_t last = v->last;
    for (int j = 0; j < n / 2; j++) {
        /* the phase's noise: +-0.5 through a one-pole */
        const int32_t w = (int32_t)(((int32_t)nr_rand(&rng) >> 8) * (int64_t)BDX_NCOMP >> 14);
        pn += nr_mul30(w - pn, BDX_C_PN);
        /* the pitch: held at a quarter cycle for the pulse, then swept down by its envelope */
        if (fl) { fl--; phase = 0x40000000u; }
        else {
            fm -= nr_mulhi(fm, k->x_fm) + (fm > 0);
            int32_t f = k->f0 + nr_mul28(k->f0, nr_mul30(fm_lp, k->fma));
            if (f > BDX_FCAP) f = BDX_FCAP;
            phase += (uint32_t)f << 2;
        }
        if (bl) bl--;
        else { body -= nr_mulhi(body, k->x_body) + (body > 0); tr -= nr_mulhi(tr, BDX_X_TR) + (tr > 0); }
        body_lp += nr_mul30(body - body_lp, BDX_C_ENV);
        tr_lp += nr_mul30(tr - tr_lp, BDX_C_ENV);
        fm_lp += nr_mul30(fm - fm_lp, BDX_C_ENV);
        /* the body: Plaits' DistortedSine */
        const uint32_t p = phase + ((uint32_t)nr_mulq15(pn, k->dirt) << 8);
        const int32_t t = (int32_t)((p < 0x80000000u ? p : 0u - p) >> 6) - BD_ONE;      /* a triangle, -1 .. 1 */
        const int32_t rough = nr_mulhi(2 * t, nr_recip24(BD_ONE + (t < 0 ? -t : t)) << 6) << 2;   /* 2 t / (1 + |t|) */
        const int32_t clean = fm_sin(tab, p + 0xC0000000u) << 9;
        const int32_t bs = rough + nr_mulq15(clean - rough, 32767 - k->dirt);
        /* the click (a step, band-passed, then a 5 kHz low-pass) and the attack's noise */
        const int32_t ce = (bl ? 0 : BD_ONE) - c_lp;
        c_lp += nr_mul30(ce, ce > 0 ? BDX_C_UP : BDX_C_ENV);
        c_hp += nr_mul30(c_lp - c_hp, BDX_C_HP);
        const int32_t chp = nr_mul28(c_lp - c_hp - nr_mul28(BDX_CRG, cs1) - cs2, BDX_CH);
        const int32_t cgh = nr_mul28(BDX_CG, chp), cbp = cgh + cs1;
        cs1 = cgh + cbp;
        const int32_t cgb = nr_mul28(BDX_CG, cbp), click = cgb + cs2;
        cs2 = cgb + click;
        n_lp += nr_mul30((int32_t)(nr_rand(&rng) >> 8) - n_lp, BDX_C_NLP);
        n_hp += nr_mul30(n_lp - n_hp, BDX_C_NHP);
        const int32_t transient = click + (int32_t)(((int64_t)(n_lp - n_hp) * BDX_NCOMP) >> 14);
        /* Plaits' TransistorVCA: s = (body - 0.6) gain; 3 s / (2 + |s|) + 0.3 gain */
        const int32_t s = nr_mul30(bs - 10066330, body_lp);
        const int32_t vca = nr_mulhi(3 * s, nr_recip24(2 * BD_ONE + (s < 0 ? -s : s)) << 6) << 2;
        const int32_t mix = -(vca + nr_mulq15(body_lp >> 6, 9830))
                          - nr_mulq15(nr_mul30(transient, tr_lp), k->level);
        tone_lp += nr_mul30(mix - tone_lp, k->tone_c);
        const int32_t y = nr_clamp(tone_lp >> 9, -65536, 65535) * og >> 7;   /* Q15 << 8 */
        out[2 * j] = (int16_t)nr_clamp((last + y) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(y >> 8, -32768, 32767);
        last = y;
    }
    v->last = last;
    v->phase = phase; v->rng = rng; v->pn = pn; v->fm = fm; v->fm_lp = fm_lp; v->body = body; v->body_lp = body_lp;
    v->tr = tr; v->tr_lp = tr_lp; v->c_lp = c_lp; v->c_hp = c_hp; v->cs1 = cs1; v->cs2 = cs2; v->n_lp = n_lp;
    v->n_hp = n_hp; v->tone_lp = tone_lp; v->body_left = (int16_t)bl; v->fm_left = (int16_t)fl;
}
#endif
