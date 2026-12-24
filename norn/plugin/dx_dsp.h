/* Norn's six-operator FM: Plaits' "6-OP FM" engine (plaits/dsp/engine2/six_op_engine.cc and plaits/dsp/fm/: voice.h,
 * operator.h, envelope.h, lfo.h, dx_units.h, patch.h, algorithms.cc; Emilie Gillet, MIT; see NOTICE), a DX7 voice, in
 * integers for the OP-1's 88.2 kHz voices. One engine fills three of Plaits' models: three banks of 32 patches
 * (dx_tables.h, from Plaits' own banks). OUT and Plaits' AUX are the same signal (dx_render_aux is dx_render).
 *   harmonics : the patch, 32 in the bank, read when the key goes down (as Plaits reads it at a trigger)
 *   timbre    : the modulators' level, +-16 DX7 level steps around the patch's own (centre): the brightness
 *   morph     : the envelopes' time stretch: the centre is the patch's own attack and decay, left up to 16 times
 *               faster, right up to 16 times slower; the release is the patch's own with morph at 30 % and slower
 *               to either side (Plaits' curves)
 *
 * How. A key starts the patch's envelopes (dx_voice_note) and its release ends their sustain (dx_voice_off: without
 * it the patch holds its sustain level until the OP-1's own envelope closes). Plaits plays two voices in turn; the
 * OP-1 gives a voice a key, so this is one. Every DX_TICK (32) samples, 2,756 times a second (Plaits: every 24 at
 * 47.9 kHz, 1,995 a second): the LFO, the pitch envelope, each operator's envelope, level and frequency. Then the
 * algorithm's render calls, each a small loop over the tick's samples for one operator (or the two or three of a
 * feedback loop), its level ramping in a line to the tick's, as Plaits' renderers. Last, Plaits' soft clip.
 *
 * Numbers: phases and increments Q32; a modulation bus holds phase, Q32, and wraps as phase does; the output bus is
 * Q26 (Plaits' 1.0 = 2^26: six carriers of 4 fit); an operator's amplitude is Q28 (Plaits' 1.0: a full cycle of phase
 * modulation; 4 at the most), ramped as a 32-bit number scaled up s bits so its top half is a 15-bit multiplier for
 * the sine (Q15): every multiply in the loops is 16 x 16. Envelope levels are Q16 in Plaits' units (a step of 1
 * doubles the amplitude), envelope phases Q30. Changes from Plaits:
 *   1. 88.2 kHz, so less aliasing than Plaits' 47.9 kHz; frequencies are held at Plaits' Nyquist (23.9 kHz);
 *   2. the sines read the OP-1's 8,192-point table at the nearest point (Plaits interpolates a 512-point one);
 *   3. feedback reads the output 2 and 4 samples back (22.7 and 45.4 us) where Plaits reads 1 and 2 of its own (20.9
 *      and 41.8 us), so a loop behaves as at Plaits' rate;
 *   4. the envelopes step 16 of their own (44.1 kHz) samples a tick where Plaits' step 22.1;
 *   5. a key always starts the envelopes from the patch's last level (Plaits' second voice has usually fallen there);
 *      the amplitudes ramp from wherever they were, so a stolen voice does not click;
 *   6. velocity is Plaits' unpatched 0.8 (the OP-1's own velocity is the gain); the note that the patch's keyboard
 *      and rate scaling read is worked back from the key's increment (within 0.1 semitone);
 *   7. the pitch (the note, bent by the pitch envelope and the LFO) follows the OP-1's increment once a block;
 *   8. the soft clip is a 193-point table, read in a line (within 0.01 %).
 * A voice is 352 bytes. Three static buses of 128 words (1,536 bytes: voices render one at a time).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef DX_DSP_H
#define DX_DSP_H
#include <stdint.h>
#include "nr_math.h"                      /* nr_mulhi, nr_exp2n, nr_rand, nr_clamp */
#include "fm_dsp.h"                       /* fm_mul16, fm_mulu16, fm_log2, fm_sin */
#include "dx_tables.h"

#define DX_BLOCK    128
#define DX_OPS      6
#define DX_FMAX     1165590331u           /* Plaits' 0.5 of its rate (23,936 Hz) as an increment at 88.2 kHz */
#define DX_PREV     INT32_MIN             /* an envelope stage that starts from the level before it */
#define DX_L67      439091                /* 6.7 (Q16): an ascending stage starts no lower */
#define DX_LM0      32379                 /* 1 - 2^(-6.4) as Plaits' Pow2Fast<2> has it, 0.98814 (Q15): no amp mod */
#define DX_VEL      42                    /* Plaits' NormalizeVelocity(0.8), 0.1634 (Q8), times the sensitivity */
#define DX_LOG_A4   99749                 /* log2 of A4's increment at 88.2 kHz, Q12 */

/* an envelope: the stage's speed and line are worked out when it starts (and the speed again each block) */
typedef struct {
    uint32_t phase;                       /* Q30 through the stage */
    uint32_t step;                        /* a tick's worth; 0 once the stage is over and holds */
    int32_t from, dq;                     /* the stage's line: its start (Q16) and (end - start) >> 5 */
    int32_t start;                        /* the level a retriggered or released stage starts from, or DX_PREV */
    uint8_t stage, bend;                  /* bend: an operator's ascending stage (Plaits' reshape) */
} dx_env;
typedef struct {
    uint32_t ph;                          /* the operator's phase */
    uint32_t amp;                         /* its amplitude at the last tick's end, Q28 */
    dx_env env;
    uint16_t einc[4];                     /* the envelope's increments with the key's rate scaling in */
    int8_t eexp[4];
    int16_t kbvel;                        /* keyboard and velocity scaling, DX7 level steps Q8 */
} dx_osc;
typedef struct {
    dx_osc o[DX_OPS];
    dx_env penv;
    int32_t fb[4];                        /* the feedback source's last four samples, as the phase they add */
    uint32_t lfo_ph, dly_ph;              /* the LFO's phase Q32, its delay's Q30 */
    int32_t lfo_val;                      /* its value, Q15 */
    uint32_t rng;
    uint8_t bank, patch;
    uint8_t start, gate, held;            /* held: the envelopes have not been released yet */
} dx_voice;

typedef struct { int32_t bank, harm, timbre, morph; uint32_t inc0; } dx_knobs;

static inline void dx_voice_note(dx_voice *v) { v->start = 1; v->gate = 1; }
/* the key's release: the envelopes go to their last stage */
static inline void dx_voice_off(dx_voice *v) { v->gate = 0; }

/* bank 0 .. 2; harm, timbre, morph: the knobs 0 .. 32767; inc0: the note's increment at 88.2 kHz */
static inline void dx_knobs_make(dx_knobs *k, int bank, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    k->bank = bank < 0 ? 0 : bank > DX_BANKS - 1 ? DX_BANKS - 1 : bank;
    k->harm = nr_clamp(harm, 0, 32767); k->timbre = nr_clamp(timbre, 0, 32767); k->morph = nr_clamp(morph, 0, 32767);
    k->inc0 = inc0 > 1u << 30 ? 1u << 30 : inc0;
}

/* the patch harmonics picks (Plaits' quantizer on harmonics x 1.02, its hysteresis left out: read once a note) */
static inline int dx_patch_of(int32_t harm)
{
    const int i = (nr_clamp(harm, 0, 32767) * 2089) >> 21;                /* x 32 x 1.02 */
    return i > DX_PATCHES - 1 ? DX_PATCHES - 1 : i;
}

/* Plaits' Pow2Fast<1>, 2^x as (1 + frac) 2^floor, for x Q16: -> the mantissa 32768 .. 65535, *e the exponent */
static inline uint32_t dx_pow2_1(int32_t x16, int *e)
{
    *e = x16 >> 16;
    return 32768u + ((uint32_t)(x16 & 0xFFFF) >> 1);
}
/* Plaits' Pow2Fast<2>, (1 + f (0.6565 + 0.3435 f)) 2^floor: likewise */
static inline uint32_t dx_pow2_2(int32_t x16, int *e)
{
    const int32_t f = (x16 & 0xFFFF) >> 1;                                /* Q15 */
    *e = x16 >> 16;
    return 32768u + (uint32_t)((f * (21512 + ((11256 * f) >> 15))) >> 15);
}

/* the redundant sign bits of x >= 0 (31 for 0): how far it can go left and stay under 2^31 */
static inline __attribute__((always_inline)) int dx_room(uint32_t x)
{
#if defined(__bfin__)
    int32_t r;
    __asm__("%0.L = SIGNBITS %1;" : "=d"(r) : "d"(x));
    return r & 31;
#else
    return x ? __builtin_clz(x) - 1 : 31;
#endif
}

/* a stage's line (Plaits' Envelope::value): from the level before it (or e->start) to its own; an operator's
 * ascending stage starts no lower than 6.7 and bends */
static inline void dx_env_line(dx_env *e, int32_t prev, int32_t to, int reshape)
{
    int32_t from = e->start == DX_PREV ? prev : e->start;
    e->bend = 0;
    if (reshape && from < to) {
        if (from < DX_L67) from = DX_L67;
        if (to < DX_L67) to = DX_L67;
        e->bend = 1;
    }
    e->from = from; e->dq = (to - from) >> 5;
}
/* a stage's speed: its increment (im / 32768) 2^ie a 44.1 kHz sample, times the morph knob's (ms / 32768) 2^es, times
 * the 16 such samples of a tick, Q30. A stage that is over and holds has none. */
static inline void dx_env_speed(dx_env *e, uint32_t im, int ie, uint32_t ms, int es)
{
    const uint32_t prod = fm_mulu16(im, ms);                              /* (1 .. 4) x 2^30 */
    const int sh = ie + es + 4;
    e->step = e->stage >= 2 && e->phase >= 1u << 30 ? 0 : sh >= 0 ? 1u << 30 : sh <= -32 ? 0 : prod >> -sh;
    if (e->step > 1u << 30) e->step = 1u << 30;
}
/* the level now, Q16 */
static inline __attribute__((always_inline)) int32_t dx_env_now(const dx_env *e)
{
    int32_t p = (int32_t)(e->phase >> 15);                                /* Q15, 0 .. 32768 */
    if (e->bend)                                                          /* p (2.5 - p) / 1.5 */
        p = (int32_t)(fm_mulu16(fm_mulu16((uint32_t)p, (uint32_t)(40960 - (p >> 1))) >> 14, 43691u) >> 16);
    return e->from + ((e->dq * p) >> 10);
}
/* a tick (Plaits' Envelope::Render): -> 1 when the stage ended and the caller must set the next one's line and speed */
static inline __attribute__((always_inline)) int dx_env_tick(dx_env *e)
{
    const uint32_t ph = e->phase + e->step;
    if (__builtin_expect(e->step && ph >= 1u << 30, 0)) {
        if (e->stage >= 2) e->phase = 1u << 30;
        else { e->phase = 0; e->stage++; }
        e->start = DX_PREV;
        return 1;
    }
    e->phase = ph;
    return 0;
}

/* inc x 2^o for o octaves Q16, either sign */
static inline uint32_t dx_bend(uint32_t inc, int32_t o16)
{
    if (!o16) return inc;
    if (o16 < 0) return (uint32_t)nr_mulhi((int32_t)inc, nr_exp2n(-o16)) << 2;
    const int k = (o16 >> 16) + 1;
    const uint32_t r = (uint32_t)nr_mulhi((int32_t)inc, nr_exp2n((k << 16) - o16)) << 2;
    return k > 6 || r >= 0x7FFFFFFFu >> k ? 0x7FFFFFFFu : r << k;
}

/* a key's start: the patch, the note's scalings, the envelopes at their last level */
static inline void dx_note_start(dx_voice *v, const dx_knobs *k)
{
    v->start = 0;
    v->bank = (uint8_t)k->bank; v->patch = (uint8_t)dx_patch_of(k->harm);
    const dx_patch *p = &dx_patches[v->bank][v->patch];
    if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    /* the note, Q8 semitones (A4 = 69) */
    const int32_t note = 17664 + (((fm_log2(k->inc0 ? k->inc0 : 1) - DX_LOG_A4) * 3) >> 2);
    for (int i = 0; i < DX_OPS; i++) {
        const dx_op *op = &p->op[i];
        dx_osc *o = &v->o[i];
        /* Plaits' RateScaling: 2^(rs (note / 3 - 7) / 32) */
        int ers;
        const uint32_t mrs = dx_pow2_1(op->rs * (note / 3 - 1792) * 8, &ers);
        for (int s = 0; s < 4; s++) {
            const uint32_t prod = fm_mulu16(op->einc[s], mrs);
            const int up = prod >= 0x80000000u;
            o->einc[s] = (uint16_t)(prod >> (up ? 16 : 15));
            o->eexp[s] = (int8_t)nr_clamp(op->eexp[s] + ers + up, -100, 100);
        }
        /* Plaits' KeyboardScaling, in DX7 level steps Q8 */
        const int32_t x = note - ((op->bp + 15) << 8);
        const int curve = x > 0 ? op->rc : op->lc, depth = x > 0 ? op->rd : op->ld;
        int32_t t = x < 0 ? -x : x;
        if (curve == 1 || curve == 2) {
            uint32_t u = (uint32_t)(t > 32767 ? 32767 : t) * 43902u >> 15;   /* x 0.010467, Q15, held at 1 */
            if (u > 32768) u = 32768;
            t = (int32_t)(((((u * u) >> 15) * u) >> 15) * 96 >> 7);        /* cubed, x 96, Q8 */
        }
        if (curve < 2) t = -t;
        o->kbvel = (int16_t)nr_clamp((((t * depth) >> 4) * 877 >> 11) + DX_VEL * op->vs, -32767, 32767);
        o->env.stage = 0; o->env.phase = 0; o->env.start = (int32_t)op->elev[3] << 12;
        dx_env_line(&o->env, 0, (int32_t)op->elev[0] << 12, 1);
        if (p->reset) o->ph = 0;
    }
    v->penv.stage = 0; v->penv.phase = 0; v->penv.start = (int32_t)p->plev[3] << 4;
    dx_env_line(&v->penv, 0, (int32_t)p->plev[0] << 4, 0);
    v->held = 1;
    if (p->lfo_reset) v->lfo_ph = 0;
    v->dly_ph = 0;
}

/* an operator's tick: the frequency, the amplitude ramp (g the amplitude scaled up to 31 bits, dg a sample) and sh,
 * how its product goes to where it is going */
typedef struct { uint32_t f; int32_t g, dg; int sh; } dx_run;

static inline __attribute__((always_inline)) int32_t dx_mul_lh(int32_t a, int32_t b)   /* a's low 16 x b's top 16 */
{
#if defined(__bfin__)
    int32_t r;
    __asm__("%0 = %1.L * %2.H (IS);" : "=d"(r) : "d"(a), "d"(b));
    return r;
#else
    return (int32_t)(int16_t)a * (b >> 16);
#endif
}
/* the sine of a Q32 phase, Q15, the OP-1's quarter table at the nearest point below */
static inline __attribute__((always_inline)) int32_t dx_sin(const int16_t *tab, uint32_t x)
{
    const int32_t sg = (int32_t)x >> 31;
    return (tab[__builtin_abs((int32_t)(x << 1) >> 20)] ^ sg) - sg;
}

/* (no-tree-scev-cprop, as sw_dsp.h: or GCC works a loop's last phase and level out again from formulas) */
#if defined(__GNUC__) && !defined(__clang__)
#define DX_PASS __attribute__((noinline, optimize("no-tree-scev-cprop")))
#else
#define DX_PASS __attribute__((noinline))
#endif

/* one operator over a tick: ext, modulated by in[]; car, to the output bus (Q26: its product down sh bits), else to a
 * modulation bus (Q32: up sh bits); add, added to what is there. -> its phase */
static inline __attribute__((always_inline)) uint32_t dx_pass_(uint32_t ph, const dx_run *r, const int32_t *in,
                                                               int32_t *out, int n, const int16_t *tab,
                                                               const int ext, const int car, const int add)
{
    const uint32_t f = r->f;
    int32_t g = r->g;
    const int32_t dg = r->dg;
    const int sh = r->sh;
    for (int c = 0; c < n; c++) {
        ph += f;
        const int32_t p = dx_mul_lh(dx_sin(tab, ext ? ph + (uint32_t)in[c] : ph), g);
        g += dg;
        const int32_t y = car ? p >> sh : (int32_t)((uint32_t)p << sh);
        out[c] = add ? (int32_t)((uint32_t)out[c] + (uint32_t)y) : y;
    }
    return ph;
}
static DX_PASS uint32_t dx_pass_m(uint32_t ph, const dx_run *r, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, 0, out, n, tab, 0, 0, 0); }
static DX_PASS uint32_t dx_pass_ma(uint32_t ph, const dx_run *r, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, 0, out, n, tab, 0, 0, 1); }
static DX_PASS uint32_t dx_pass_c(uint32_t ph, const dx_run *r, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, 0, out, n, tab, 0, 1, 1); }
static DX_PASS uint32_t dx_pass_xm(uint32_t ph, const dx_run *r, const int32_t *in, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, in, out, n, tab, 1, 0, 0); }
static DX_PASS uint32_t dx_pass_xma(uint32_t ph, const dx_run *r, const int32_t *in, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, in, out, n, tab, 1, 0, 1); }
static DX_PASS uint32_t dx_pass_xc(uint32_t ph, const dx_run *r, const int32_t *in, int32_t *out, int n, const int16_t *tab)
{ return dx_pass_(ph, r, in, out, n, tab, 1, 1, 1); }

/* A feedback loop over 1, 2 or 3 operators. The last one's output, 2 and 4 samples back, times the patch's feedback,
 * modulates the first; each modulates the next (its product up its r[].sh bits to Q32); the last's product goes to the
 * output bus (down its r[].sh bits to Q26) or a modulation bus (up them to Q32), and into the history, scaled to the
 * phase it will add (Q27 x feedback: up hs bits, or down -hs). Since the taps are 2 and 4 samples back, the even
 * samples and the odd ones are two separate recurrences: each is rendered as its own pass of n / 2 samples (h: its
 * last two outputs; start: 0 or 1), which keeps a pass's variables few enough for the Blackfin's registers. */
#define DX_OSC(k) uint32_t ph##k = phs[k] + (start ? 0 : 0u - r[k].f); const uint32_t f##k = r[k].f << 1; \
                  uint32_t g##k = (uint32_t)r[k].g + (start ? (uint32_t)r[k].dg : 0); \
                  const uint32_t dg##k = (uint32_t)r[k].dg * 2; const int sh##k = r[k].sh
#define DX_STEP(k, pm) (ph##k += f##k, q = dx_mul_lh(dx_sin(tab, ph##k + (pm)), (int32_t)g##k), g##k += dg##k)
#define DX_END(k) do { int32_t *o = out + start; \
    for (int c = 0; c < n; c++, o += 2) { \
        DX_CHAIN; \
        b = a; a = up ? (int32_t)((uint32_t)q << hs) : q >> hs; \
        const int32_t w = car ? q >> sh##k : (int32_t)((uint32_t)q << sh##k); \
        *o = add ? (int32_t)((uint32_t)*o + (uint32_t)w) : w; \
    } h[0] = a; h[1] = b; } while (0)
static inline __attribute__((always_inline)) void dx_fb1_(const uint32_t *phs, const dx_run *r, int32_t *h, int32_t *out,
                                                          int n, const int16_t *tab, int hs, const int start,
                                                          const int up, const int car, const int add)
{
    DX_OSC(0);
    int32_t a = h[0], b = h[1], q;
#define DX_CHAIN DX_STEP(0, (uint32_t)a + (uint32_t)b)
    DX_END(0);
#undef DX_CHAIN
}
static inline __attribute__((always_inline)) void dx_fb2_(const uint32_t *phs, const dx_run *r, int32_t *h, int32_t *out,
                                                          int n, const int16_t *tab, int hs, const int start,
                                                          const int up)
{
    enum { car = 1, add = 1 };
    DX_OSC(0); DX_OSC(1);
    int32_t a = h[0], b = h[1], q;
#define DX_CHAIN DX_STEP(0, (uint32_t)a + (uint32_t)b); DX_STEP(1, (uint32_t)q << sh0)
    DX_END(1);
#undef DX_CHAIN
}
static inline __attribute__((always_inline)) void dx_fb3_(const uint32_t *phs, const dx_run *r, int32_t *h, int32_t *out,
                                                          int n, const int16_t *tab, int hs, const int start,
                                                          const int up)
{
    enum { car = 1, add = 1 };
    DX_OSC(0); DX_OSC(1); DX_OSC(2);
    int32_t a = h[0], b = h[1], q;
#define DX_CHAIN DX_STEP(0, (uint32_t)a + (uint32_t)b); DX_STEP(1, (uint32_t)q << sh0); DX_STEP(2, (uint32_t)q << sh1)
    DX_END(2);
#undef DX_CHAIN
}
/* the two passes of a tick (n samples, even), for each way the history's shift and the output go */
#define DX_LOOP(name, call) \
static DX_PASS void name##_e(const uint32_t *phs, const dx_run *r, int32_t *h, int32_t *out, int n, const int16_t *tab, int hs) \
{ const int start = 0; call; } \
static DX_PASS void name##_o(const uint32_t *phs, const dx_run *r, int32_t *h, int32_t *out, int n, const int16_t *tab, int hs) \
{ const int start = 1; call; }
DX_LOOP(dx_l1m_up, dx_fb1_(phs, r, h, out, n, tab, hs, start, 1, 0, 0))
DX_LOOP(dx_l1m_dn, dx_fb1_(phs, r, h, out, n, tab, hs, start, 0, 0, 0))
DX_LOOP(dx_l1a_up, dx_fb1_(phs, r, h, out, n, tab, hs, start, 1, 0, 1))
DX_LOOP(dx_l1a_dn, dx_fb1_(phs, r, h, out, n, tab, hs, start, 0, 0, 1))
DX_LOOP(dx_l1c_up, dx_fb1_(phs, r, h, out, n, tab, hs, start, 1, 1, 1))
DX_LOOP(dx_l1c_dn, dx_fb1_(phs, r, h, out, n, tab, hs, start, 0, 1, 1))
DX_LOOP(dx_l2c_up, dx_fb2_(phs, r, h, out, n, tab, hs, start, 1))
DX_LOOP(dx_l2c_dn, dx_fb2_(phs, r, h, out, n, tab, hs, start, 0))
DX_LOOP(dx_l3c_up, dx_fb3_(phs, r, h, out, n, tab, hs, start, 1))
DX_LOOP(dx_l3c_dn, dx_fb3_(phs, r, h, out, n, tab, hs, start, 0))

/* the output bus (Q26) through Plaits' soft clip of a quarter of it, times the gain (Q15). Headroom: six carriers
 * (algorithm 32) at the top amplitude, 4, are 24 x 2^26 = 1.5 x 2^30: the bus never reaches INT32_MIN. */
static __attribute__((noinline)) void dx_clip(const int32_t *bus, int16_t *out, int n, int32_t gain)
{
    for (int j = 0; j < n; j++) {
        const int32_t x = bus[j], sg = x >> 31;
        int32_t a = (x ^ sg) - sg;                                        /* Q28 of Plaits' x */
        if (a > (3 << 28) - 1) a = (3 << 28) - 1;
        const int i = a >> 22;
        const int32_t t0 = dx_clip_tab[i], y = t0 + (fm_mul16(dx_clip_tab[i + 1] - t0, (a >> 7) & 32767) >> 15);
        const int32_t o = fm_mul16(y, gain) >> 15;
        out[j] = (int16_t)((o ^ sg) - sg);
    }
}

static int32_t dx_bus[3][DX_BLOCK];       /* the output and the two modulation buses: voices render one at a time */

/* an operator's envelope at the start of stage e->stage: its line, and its speed for this block's morph */
static inline void dx_op_stage(dx_osc *o, const dx_op *op, uint32_t ms_ad, int es_ad, uint32_t ms_r, int es_r)
{
    const int st = o->env.stage;
    dx_env_line(&o->env, (int32_t)op->elev[(st + 3) & 3] << 12, (int32_t)op->elev[st] << 12, 1);
    dx_env_speed(&o->env, o->einc[st], o->eexp[st], st == 3 ? ms_r : ms_ad, st == 3 ? es_r : es_ad);
}
static inline void dx_pitch_stage(dx_env *e, const dx_patch *p, uint32_t ms_ad, int es_ad, uint32_t ms_r, int es_r)
{
    const int st = e->stage;
    dx_env_line(e, (int32_t)p->plev[(st + 3) & 3] << 4, (int32_t)p->plev[st] << 4, 0);
    dx_env_speed(e, p->pinc[st], p->pexp[st], st == 3 ? ms_r : ms_ad, st == 3 ? es_r : es_ad);
}

/* n samples (DX_BLOCK; any multiple of DX_TICK up to it), gain Q15 (0 .. 32767); tab: the quarter sine
 * (op1_sin_tab() in a render; fm_sine_q on a host) */
static inline void dx_render(dx_voice *v, const dx_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    if (v->start) dx_note_start(v, k);
    const dx_patch *p = &dx_patches[v->bank][v->patch];
    const dx_call *calls = dx_alg[p->alg];
    const uint8_t *mode = dx_alg_mode[p->alg];
    const int mods = dx_alg_mod[p->alg];
    /* morph: attack and decay 2^(8 (0.5 - m)), release 2^(-8 |m - 0.3|), each Plaits' Pow2Fast<1> */
    int es_ad, es_r;
    const uint32_t ms_ad = dx_pow2_1((16384 - k->morph) << 4, &es_ad);
    const int32_t dr = k->morph - 9830;
    const uint32_t ms_r = dx_pow2_1(-(dr < 0 ? -dr : dr) << 4, &es_r);
    const int32_t bright = (k->timbre - 16384) >> 2;                      /* +-16 level steps, Q8 */
    const int fb_sh = p->fb ? p->fb - 4 : -64;                            /* Q27 x 2^fb / 512 of a cycle -> Q32 */
    const int lfo_on = p->amd || p->pmd;

    /* the key's release (seen once a block), and each envelope's speed for this block's morph */
    const int release = !v->gate && v->held;
    if (release) v->held = 0;
    int32_t adj[DX_OPS];
    for (int i = 0; i < DX_OPS; i++) {
        dx_osc *o = &v->o[i];
        const dx_op *op = &p->op[i];
        if (release && o->env.stage != 3) { o->env.start = dx_env_now(&o->env); o->env.stage = 3; o->env.phase = 0; }
        dx_op_stage(o, op, ms_ad, es_ad, ms_r, es_r);
        /* what the scalings and timbre add to the level, no more than the operator's headroom (Q16) */
        int32_t a = o->kbvel + (((mods >> i) & 1) ? bright : 0);
        if (a > op->head << 8) a = op->head << 8;
        adj[i] = a * 32;
    }
    if (release && v->penv.stage != 3) { v->penv.start = dx_env_now(&v->penv); v->penv.stage = 3; v->penv.phase = 0; }
    dx_pitch_stage(&v->penv, p, ms_ad, es_ad, ms_r, es_r);
    for (int j = 0; j < n; j++) dx_bus[0][j] = 0;

    dx_run run[DX_OPS];
    int sbits[DX_OPS];
    uint32_t f0_was = 0xFFFFFFFFu;
    for (int t0 = 0; t0 < n; t0 += DX_TICK) {
        int32_t pitch_mod = 0, amp_mod = 0;
        if (lfo_on) {                                                     /* Plaits' Lfo::Step */
            const uint32_t lp = v->lfo_ph + p->lfo_inc;
            if (lp < v->lfo_ph && p->lfo_wave == 5) v->lfo_val = (int32_t)(nr_rand(&v->rng) >> 17);
            v->lfo_ph = lp;
            const int32_t q = (int32_t)(lp >> 17);                        /* Q15 */
            switch (p->lfo_wave) {
            case 0: v->lfo_val = q < 16384 ? 32768 - 2 * q : 2 * q - 32768; break;
            case 1: v->lfo_val = 32768 - q; break;
            case 2: v->lfo_val = q; break;
            case 3: v->lfo_val = q < 16384 ? 0 : 32768; break;
            case 4: v->lfo_val = 16384 + (fm_sin(tab, lp + 0x80000000u) >> 1); break;
            default: break;
            }
            uint32_t dp = v->dly_ph + p->dly_inc[v->dly_ph < 1u << 29 ? 0 : 1];
            if (dp > 1u << 30) dp = 1u << 30;
            v->dly_ph = dp;
            const int32_t ramp = dp < 1u << 29 ? 0 : (int32_t)((dp - (1u << 29)) >> 14);   /* Q15 */
            pitch_mod = ((((v->lfo_val - 16384) * ramp) >> 15) * p->pmd) >> 13;           /* octaves Q16 */
            amp_mod = ((((32768 - v->lfo_val) * ramp) >> 15) * p->amd) >> 15;             /* Q15 */
        }
        if (dx_env_tick(&v->penv)) dx_pitch_stage(&v->penv, p, ms_ad, es_ad, ms_r, es_r);
        const uint32_t f0 = dx_bend(k->inc0, dx_env_now(&v->penv) + pitch_mod);
        const int newf = f0 != f0_was;
        f0_was = f0;

        for (int i = 0; i < DX_OPS; i++) {
            static const int8_t cap[2] = { 5, 12 }, base[2] = { 5, 1 }, sign[2] = { -1, 1 };
            const dx_op *op = &p->op[i];
            dx_osc *o = &v->o[i];
            dx_run *r = &run[i];
            if (newf) {
                if (op->fixed) r->f = op->ratio;
                else {
                    const uint32_t f = (uint32_t)nr_mulhi((int32_t)op->ratio << 1, (int32_t)f0);
                    r->f = f >= DX_FMAX >> 7 ? DX_FMAX : f << 7;
                }
                if (r->f > DX_FMAX) r->f = DX_FMAX;
            }
            if (dx_env_tick(&o->env)) dx_op_stage(o, op, ms_ad, es_ad, ms_r, es_r);
            const int32_t level = nr_clamp(dx_env_now(&o->env) + adj[i], -(8 << 16), (16 << 16) - 1);
            /* Plaits' amp mod: the level times 1 - 2^(6.4 (sensitivity x mod - 1)) */
            int32_t lm = DX_LM0;
            if (__builtin_expect(amp_mod && op->ams, 0)) {
                static const uint16_t sens[4] = { 0, 8480, 14005, 32768 };
                int e;
                const int32_t arg = ((((int32_t)((sens[op->ams] * (uint32_t)amp_mod) >> 15) - 32768) * 3277) >> 8);
                const uint32_t m = dx_pow2_2(arg, &e);                    /* arg -6.4 .. 0, Q16 */
                lm = 32768 - (int32_t)(e >= 0 ? 32768u : m >> -e);
            }
            /* the amplitude 2^(level x lm - 14), Plaits' Pow2Fast<2>, Q28, 4 at the most */
            const int32_t x = (fm_mul16(level >> 5, lm) >> 10) - (14 << 16);
            const int e = x >> 16;
            const int32_t fr = (x & 0xFFFF) >> 1;
            const uint32_t m = 32768u + (uint32_t)(fm_mul16(fr, 21512 + (fm_mul16(11256, fr) >> 15)) >> 15);
            const uint32_t a1 = e >= 2 ? 1u << 30 : e >= -13 ? m << (e + 13) : m >> (-13 - e);
            const uint32_t a0 = o->amp;
            o->amp = a1;
            /* the ramp, scaled up s bits so its top half is the sine's multiplier; where the product goes */
            const int md = mode[i];
            int s = dx_room(a0 > a1 ? a0 : a1);
            if (s > cap[md]) s = cap[md];
            r->g = (int32_t)(a0 << s);
            r->dg = ((int32_t)(a1 << s) - r->g) / DX_TICK;
            r->sh = base[md] + sign[md] * s;
            sbits[i] = s;
        }

        for (const dx_call *c = calls; c->n; c++) {
            int32_t *o = dx_bus[c->out] + t0;
            const int32_t *in = dx_bus[c->in] + t0;
            const dx_run *r = &run[c->op];
            dx_osc *os = &v->o[c->op];
            switch (c->fn) {
            case DX_F_C: os->ph = dx_pass_c(os->ph, r, o, DX_TICK, tab); break;
            case DX_F_MA: os->ph = dx_pass_ma(os->ph, r, o, DX_TICK, tab); break;
            case DX_F_M: os->ph = dx_pass_m(os->ph, r, o, DX_TICK, tab); break;
            case DX_F_XC: os->ph = dx_pass_xc(os->ph, r, in, o, DX_TICK, tab); break;
            case DX_F_XMA: os->ph = dx_pass_xma(os->ph, r, in, o, DX_TICK, tab); break;
            case DX_F_XM: os->ph = dx_pass_xm(os->ph, r, in, o, DX_TICK, tab); break;
            default: {
                /* a feedback loop: its last operator's product (amplitude x 2^(27 + s)) to the history as the phase
                 * it will add: Q27 x 2^fb / 512 of a cycle, Q32: up (fb - 4) - s bits. v->fb: the even samples'
                 * last two, then the odd ones' */
                uint32_t phs[3];
                for (int j = 0; j < c->n; j++) phs[j] = os[j].ph;
                const int hs = fb_sh - sbits[c->op + c->n - 1], up = hs >= 0, m = DX_TICK / 2;
                const int ah = up ? hs : -hs > 31 ? 31 : -hs;
                int32_t *he = v->fb + 2, *ho = v->fb;                     /* the tick starts on the older pair */
#define DX_RUN2(f) do { if (up) { f##_up_e(phs, r, he, o, m, tab, ah); f##_up_o(phs, r, ho, o, m, tab, ah); } \
                        else { f##_dn_e(phs, r, he, o, m, tab, ah); f##_dn_o(phs, r, ho, o, m, tab, ah); } } while (0)
                switch (c->fn) {
                case DX_F_LC: DX_RUN2(dx_l1c); break;
                case DX_F_LMA: DX_RUN2(dx_l1a); break;
                case DX_F_LM: DX_RUN2(dx_l1m); break;
                case DX_F_L2: DX_RUN2(dx_l2c); break;
                default: DX_RUN2(dx_l3c); break;
                }
#undef DX_RUN2
                for (int j = 0; j < c->n; j++) os[j].ph = phs[j] + r[j].f * DX_TICK;
                break;
            }
            }
        }
    }
    dx_clip(dx_bus[0], out, n, gain);
}

/* Plaits' AUX is its OUT */
static inline void dx_render_aux(dx_voice *v, const dx_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    dx_render(v, k, n, gain, out, tab);
}

#endif
