/* Norn's string machine: Plaits' string machine engine (plaits/dsp/engine2/string_machine_engine.cc with
 * plaits/dsp/chords/chord_bank.cc, plaits/dsp/oscillator/string_synth_oscillator.h, plaits/dsp/fx/ensemble.h and
 * stmlib's NaiveSvf; Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. One key plays a
 * four-note chord on a divide-down string machine (saws and squares at 8', 4', 2'), through a low-pass filter and a
 * three-voice ensemble chorus. Plaits makes it in stereo: notes 1 and 3 of the chord go left, 2 and 4 right, each side
 * through its own filter (the right one half as high again), each side then takes a third of the other, and the
 * chorus crosses one of its three voices over. OUT (sm_render) is the left side, Plaits' AUX (sm_render_aux) the
 * right: the same chord, the other pair of notes in front, a little brighter.
 *   harmonics : the chord, eleven of them, as the chords model's: octave (left), fifth, sus4, minor, m7, m9, m11, 6/9,
 *               M9, M7, major (right)
 *   timbre    : the filter and the chorus together. The filter opens from just above the key (left) to 7.5 kHz
 *               (reached about a third of the way up at middle C; sooner on higher keys). The chorus is deepest at
 *               both ends and off at the centre, and its sweep is wider to the right: left is dark and swimming,
 *               the centre plain and bright, right bright and lush
 *   morph     : the registration, eleven stops crossed one into the next: a saw (left), two saws, three, saws with
 *               squares and a high stop, squares, to a plain square (right)
 *
 * How. The four notes are ch_dsp.h's organ oscillators (ch_saws: one counter, a ramp and a step, BLEPs in a second
 * pass), two into each side's sum. Then, each a small loop of its own (one loop doing it all runs several times
 * slower on the Blackfin): each side's filter (sm_svf), the two sides mixed and written to the chorus's two delay
 * lines (sm_mix), the three chorus voices read back (sm_tap, a straight line between two samples, as Plaits), and
 * the dry and wet sum with ch_dsp.h's treble average (sm_out: Plaits' BLEPs at its own rate are duller than at
 * 88.2 kHz). All at 88.2 kHz.
 *
 * Numbers: a side's sum 0.5 (two notes of 0.25; 0.61 at a BLEP or while levels cross), Q15 of half that until the
 * filter takes Plaits' x 2; the filter's states
 * Q29, read in 16 bits for its two multiplies: bp as Q14, hp as Q13 (hp stays under 3.74 x the input for any f here,
 * so under 4 with room), its f Q15 in the top half of a word so it can ramp a sample at a time; delay lines Q15 in 16 bits; delays Q16 samples; gains Q15 likewise in the
 * top half. Every multiply in the loops is 16 x 16.
 * Changes from Plaits:
 *   1. 88.2 kHz, every frequency kept in hertz. The filter is the same recursion, but its f is not 2 pi x cutoff at
 *      this rate: Plaits' at 47.9 kHz is nearly flat with the cutoff at its top (f 0.99), which a plain low-pass at
 *      88.2 kHz is not, so f comes from a table fitted to Plaits' response for each cutoff (gen_sm.py: within 0.6 dB
 *      rms, 50 Hz .. 18 kHz);
 *   2. the chorus: its delays (4 ms +- up to 3.7) are 354 +- 324 samples here, read by straight lines as Plaits', which
 *      at this rate lose less treble than Plaits' do (its wet path is up to 3 dB duller than this at 10 kHz, by the
 *      position between samples); its two sines (0.75 and 6.57 Hz, three phases each) are worked out once a block and
 *      the delays ramp in between; the lines are 16 bits (Plaits: 32-bit floats);
 *   3. the knobs are read once a block (1.45 ms): morph smoothed as Plaits smooths it, timbre not (Plaits does not
 *      either); the filter's f, the dry and wet levels, the delays, the notes' levels and registration, and small
 *      moves of pitch ramp across the block; a leap of pitch (a new chord, a new key) is taken at once, where Plaits
 *      glides over 0.25 ms;
 *   4. the chord is read off its knob with Plaits' hysteresis, as ch_dsp.h;
 *   5. a note's first block starts at its levels; the oscillators, the filters and the chorus's sweep run on between
 *      notes, as Plaits'; but a note empties the chorus's delay lines, so its voices come in 1 to 8 ms after the
 *      key (Plaits' lines still hold the last note, which a keyboard's next voice would play back as a blip of an
 *      older chord);
 *   6. the treble average that stands in for Plaits' duller BLEPs is taken once, at the output, not on each note.
 * Tables: sm_regs and sm_fit_tab here (222 bytes); the chords are ch_dsp.h's. A voice is 280 bytes and SM_MEM words
 * (4.1 KB) of delay lines, handed in by the engine. Static scratch: 1,544 bytes here and ch_saws' 512 (voices render
 * one at a time).
 * Cost, simulator packets a 128-sample block (bcore emu --count-packets; not measured on the device), OUT and AUX
 * alike: 27,000 .. 29,000 up to middle C with the knobs still, 34,000 two octaves up (more BLEPs); with orange moving
 * (the registration crossing) 35,500 at middle C, and with every knob moving 41,000 two octaves up and 43,500
 * three. A note's first block adds 2,000 (the lines emptied).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SM_DSP_H
#define SM_DSP_H
#include <stdint.h>
#include "nr_math.h"                      /* nr_mulhi, nr_exp2n, nr_clamp */
#include "fm_dsp.h"                       /* fm_mul16 */
#include "ch_dsp.h"                       /* the chords and the organ's oscillator: ch_ratio, ch_note_inc, ch_saws ... */

#define SM_BLOCK    128
#define SM_NOTES    4                     /* Plaits' kChordNumNotes */
#define SM_LINE     1024                  /* a delay line: the longest delay is 679 samples, and a block is written ahead */
#define SM_MEM      (2 * (SM_LINE + 1))   /* int16 words a voice: two lines, each with a word after it (see sm_tap) */
#define SM_GAIN     26214                 /* Plaits' out_gain and aux_gain for this model, 0.8 (Q15) */
#define SM_CUT_MAX  368326500u            /* the filter's top: Plaits' 0.158 of its rate (7,564 Hz), as an increment */
#define SM_CUT_KEY  167756000u            /* the key at and above which 2.2 x 0.998 x the key is past that */
#define SM_LFO1     36522u                /* the chorus's slow sine, 0.75 Hz: Plaits' 67,289 a sample at its rate */
#define SM_LFO2     320224u               /* and its fast one, 6.57 Hz (589,980) */
#define SM_THIRD    1431655765u           /* a third of a turn */
#define SM_DELAY    23182700              /* Plaits' 192 samples as ours, Q16 (353.74) */
#define SM_SLOW     37732                 /* its 160 samples of slow sweep at depth 1, Q7 (294.78) */
#define SM_FAST     3773                  /* its 16 of fast, Q7 (29.48) */

/* Plaits' registrations (saw 8', square 8', saw 4', square 4', saw 2', square 2'), Q15 */
static const uint16_t sm_regs[11][6] = {
    { 32768,     0,     0,     0,     0,     0 },         /* saw */
    { 16384,     0, 16384,     0,     0,     0 },         /* saw + saw */
    { 13107,     0,  6554,     0, 13107,     0 },         /* full saw */
    {  9830,     0,     0,  9830,     0, 13107 },         /* full saw + square hybrid */
    {  9830,     0,     0,     0,     0, 22938 },         /* saw + high square */
    {  6554,     0,     0,  6554,     0, 19661 },         /* weird hybrid */
    {     0,  6554,  3277,     0,  6554, 16384 },         /* saw-square, high */
    {     0,  9830,     0,  9830,     0, 13107 },         /* square, high */
    {     0, 13107,     0,  9830,     0,  9830 },         /* full square */
    {     0, 16384,     0, 16384,     0,     0 },         /* square + square */
    {     0, 32768,     0,     0,     0,     0 },         /* square */
};
/* the filter's f over 2 pi x cutoff / 88,200 (Q14), at cutoffs of i x 2^23 (gen_sm.py: fitted to Plaits' filter) */
static const int16_t sm_fit_tab[45] = {
    16384, 16427, 16484, 16551, 16635, 16750, 16886, 17073, 17338, 17422, 17507, 17595,
    17685, 17778, 17874, 17973, 18075, 18182, 18292, 18406, 18525, 18650, 18779, 18915,
    19057, 19206, 19363, 19528, 19703, 19888, 20084, 20294, 20518, 20760, 21022, 21307,
    21621, 21969, 22363, 22814, 23348, 24005, 24868, 26166, 29080,
};

typedef struct {
    ch_saw sw[SM_NOTES];
    int32_t s[2];                         /* the last two samples before the treble average */
    int32_t lp[2], bp[2];                 /* each side's filter (Q29) */
    int32_t f[2];                         /* and its f at the last block's end (Q15 << 16) */
    int32_t gw, gd;                       /* the wet and dry levels at the last block's end (Q15 << 16) */
    int32_t d[3];                         /* the chorus voices' delays at the last block's end (Q16 samples) */
    uint32_t ph1, ph2;                    /* the chorus's two sines */
    int32_t morph;                        /* the knob, smoothed (Q15) */
    uint16_t pos;                         /* where the delay lines are written next */
    uint8_t chord, start, live;
} sm_voice;

typedef struct { int32_t harm, timbre, morph; uint32_t inc0; } sm_knobs;

static inline void sm_voice_note(sm_voice *v) { v->start = 1; }   /* everything runs on, as in Plaits */

/* harm, timbre, morph: knob words 0 .. 32767; inc0: the key's increment at 88.2 kHz. AUX's knobs are the same. */
static inline void sm_knobs_make(sm_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    k->harm = nr_clamp(harm, 0, 32767); k->timbre = nr_clamp(timbre, 0, 32767); k->morph = nr_clamp(morph, 0, 32767);
    k->inc0 = inc0 > 0x7FFFFFFFu ? 0x7FFFFFFFu : inc0;
}
static inline void sm_knobs_make_aux(sm_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    sm_knobs_make(k, harm, timbre, morph, inc0);
}

/* 16 x 16 -> 32 from the bottom half of a and the top half of b (signed): on the Blackfin one instruction, so a
 * coefficient kept in a word's top half can ramp a sample at a time with no shift */
static inline __attribute__((always_inline)) int32_t sm_mul_lh(int32_t a, int32_t b)
{
#if defined(__bfin__)
    int32_t r;
    __asm__("%0 = %1.L * %2.H (IS);" : "=d"(r) : "d"(a), "d"(b));
    return r;
#else
    return (int32_t)(int16_t)a * (b >> 16);
#endif
}

/* a sine (Q15) off the quarter table (entries 0 .. 2048), on the straight line between two points: the chorus's
 * delays are hundreds of samples deep, and the nearest point would move them a tenth of a sample at a time */
static inline int32_t sm_sin(const int16_t *tab, uint32_t ph)
{
    uint32_t x = ph & 0x3FFFFFFFu;
    if (ph & 0x40000000u) x = 0x40000000u - x;
    const int i = (int)(x >> 19);
    const int32_t a = tab[i], b = tab[i < 2048 ? i + 1 : i];
    const int32_t v = a + (((b - a) * (int32_t)((x & 0x7FFFFu) >> 4)) >> 15);
    return ph & 0x80000000u ? -v : v;
}

/* Plaits' cutoff, 2.2 x the note (0.998 x the key) x 2^(10 timbre), held at its top: as an increment */
static inline uint32_t sm_cutoff(uint32_t inc0, int32_t timbre)
{
    if (inc0 >= SM_CUT_KEY) return SM_CUT_MAX;
    const int32_t base = nr_mulhi((int32_t)(inc0 << 3), 1178754253);    /* x 2.1956 (Q29) */
    const int32_t o = timbre * 20;                                       /* octaves, Q16 */
    const int k = (o >> 16) + 1;                                         /* 2^o = 2^k x 2^(-x), x 0 .. 1 */
    const uint32_t m = (uint32_t)nr_mulhi(base << 2, nr_exp2n((k << 16) - o));
    return m >= SM_CUT_MAX >> k ? SM_CUT_MAX : m << k;
}
/* the filter's f for a cutoff (an increment, SM_CUT_MAX at the most), Q15 << 16 */
static inline int32_t sm_coef(uint32_t cut)
{
    const int32_t lin = nr_mulhi((int32_t)cut, 1686629713) >> 13;       /* 2 pi cut / 2^32, Q15 */
    const int i = (int)(cut >> 23);
    const int32_t a = sm_fit_tab[i], r = a + (((sm_fit_tab[i + 1] - a) * (int32_t)((cut & 0x7FFFFFu) >> 8)) >> 15);
    return ((lin * r) >> 14) << 16;
}

#ifdef SM_PROBE                           /* a host test's look inside: the largest filter input and hp, Q15 and Q13 */
static int32_t sm_probe_in, sm_probe_hp;
#endif

/* a side's filter, in place: Plaits' NaiveSvf at resonance 1, low-pass; in: the side's sum before Plaits' x 2 (Q15
 * of half), out: Q15; f (Q15 << 16) + df a sample */
static __attribute__((noinline)) void sm_svf(int32_t *st, int32_t *y, int n, int32_t f, int32_t df)
{
    int32_t lp = st[0], bp = st[1];
    for (int j = 0; j < n; j++) {
        f += df;
        lp += sm_mul_lh(bp >> 15, f);
        const int32_t hp = y[j] * 32768 - bp - lp;
        bp += sm_mul_lh(hp >> 16, f) * 2;
#ifdef SM_PROBE
        if (__builtin_abs(y[j]) > sm_probe_in) sm_probe_in = __builtin_abs(y[j]);
        if (__builtin_abs(hp >> 16) > sm_probe_hp) sm_probe_hp = __builtin_abs(hp >> 16);
#endif
        y[j] = lp >> 14;
    }
    st[0] = lp; st[1] = bp;
}

/* the two sides mixed (each takes a third of the other) into the two delay lines, m samples; a in front (its mix is
 * also the dry sound, left in a) */
static __attribute__((noinline)) void sm_mix(int32_t *a, const int32_t *b, int m, int16_t *la, int16_t *lb)
{
    for (int j = 0; j < m; j++) {
        const int32_t x = a[j], y = b[j];
        const int32_t p = (fm_mul16(x, 21627) + fm_mul16(y, 10813)) >> 15;
        la[j] = (int16_t)p;
        lb[j] = (int16_t)((fm_mul16(y, 21627) + fm_mul16(x, 10813)) >> 15);
        a[j] = p;
    }
}

/* a chorus voice added to wet: the line ln read at x, + dx a sample, on the straight line between two samples. x is
 * a place in the line, its 10 whole bits at the top of the word (so it wraps as the line does) and 22 of fraction
 * below: sm_place. ln[SM_LINE] is a copy of the line's first word, so the second of the two needs no wrap. */
static __attribute__((noinline)) void sm_tap(const int16_t *ln, uint32_t x, uint32_t dx, int n, int32_t *wet)
{
    for (int j = 0; j < n; j++) {
        x += dx;
        const int16_t *const p = ln + (x >> 22);
        const int32_t a = p[0];
        wet[j] += a + (fm_mul16((p[1] - a) >> 1, (int32_t)(x >> 7) & 32767) >> 14);
    }
}
/* the first of the three: the same, starting wet */
static __attribute__((noinline)) void sm_tap1(const int16_t *ln, uint32_t x, uint32_t dx, int n, int32_t *wet)
{
    for (int j = 0; j < n; j++) {
        x += dx;
        const int16_t *const p = ln + (x >> 22);
        const int32_t a = p[0];
        wet[j] = a + (fm_mul16((p[1] - a) >> 1, (int32_t)(x >> 7) & 32767) >> 14);
    }
}
/* where a voice reads: the sample before the one written at pos, less the delay d0 (Q16 samples), as sm_tap's x; and
 * its step, a sample less the delay's own step dd */
static inline uint32_t sm_place(int pos, int32_t d0) { return ((uint32_t)(pos - 1) << 22) - ((uint32_t)d0 << 6); }
static inline uint32_t sm_step(int32_t dd) { return (1u << 22) - (uint32_t)(dd * 64); }

/* the dry sound (Q15) and the three voices' sum, each at its level (Q15 << 16, + its step a sample), then the organ's
 * treble average (ch_dsp.h's CH_DROOP: 13/64 each side), once here for both sides and all three voices, where
 * ch_dsp.h has it before any filter: every stage between is a straight sum or a delay that moves a sample in fifty.
 * s: the last two samples before the average */
static __attribute__((noinline)) void sm_out(const int32_t *dry, const int32_t *wet, int n, int32_t gd, int32_t dgd,
                                             int32_t gw, int32_t dgw, int32_t *s, int16_t *out)
{
    int32_t s1 = s[0], s2 = s[1];
    for (int j = 0; j < n; j++) {
        gd += dgd; gw += dgw;
        const int32_t s0 = (sm_mul_lh(dry[j], gd) + sm_mul_lh(wet[j] >> 2, gw) * 4) >> 15;
        out[j] = (int16_t)nr_clamp(s1 + (((s0 - 2 * s1 + s2) * CH_DROOP) >> 6), -32767, 32767);
        s2 = s1; s1 = s0;
    }
    s[0] = s1; s[1] = s2;
}

/* one of the four notes, added to its side's sum (acc, n + 1 long): ch_dsp.h's organ note, at level 0.25 less
 * Plaits' fade-out of high notes (4.5 .. 6 kHz), registration reg */
static inline void sm_note(ch_saw *so, uint32_t f, const int32_t *reg, int start, int n, int lg, int32_t *acc)
{
    const int32_t f48 = nr_mulhi((int32_t)f, WV_F48);                 /* Plaits' f0, Q15 */
    const int32_t sa = (CH_BASE * nr_clamp(131072 - 32 * f48, 0, 32768)) >> 15;
    if (sa <= 0 && !so->on) return;
    const int shift = f > CH_SHIFT_AT ? 2 : 0;
    const uint32_t fc = shift ? f >> 1 : f;                           /* the counter's increment */
    ch_tabs t0, t1;
    ch_saw_tabs(&t1, reg, sa, shift);
    int moving = 0;
    uint32_t f0 = fc;
    if (!start && (!so->on || so->shift == shift)) {
        const int was = so->on;                                       /* (from silence: ramped in) */
        t0.S = was ? so->S : 0;
        for (int s = 0; s < 8; s++) {
            t0.T[s] = was ? so->T[s] : 0; t0.D[s] = t1.D[s];
            if (t0.T[s] != t1.T[s]) moving = 1;
        }
        if (t0.S != t1.S) moving = 1;
        const uint32_t lo = so->inc - (so->inc >> 4), hi = so->inc + (so->inc >> 4);
        if (was && fc > lo && fc < hi) f0 = so->inc;                  /* a small move of pitch: ramped */
    }
    else t0 = t1;                                                     /* the first block, or the stops stepped: at once */
    ch_saws(so, &t0, &t1, moving, f0, ((int32_t)fc - (int32_t)f0) >> lg, n, lg, acc);
    so->S = t1.S;
    for (int s = 0; s < 8; s++) so->T[s] = t1.T[s];
    so->inc = fc; so->shift = (uint8_t)shift; so->on = sa > 0;
}

/* n samples (n = SM_BLOCK; a power of two up to it), gain Q15 (Plaits' out_gain applied too); mem: the voice's
 * SM_MEM words; tab: the quarter sine (op1_sin_tab() in a render; fm_sine_q on a host); aux: the right side */
static inline __attribute__((always_inline)) void sm_render_(sm_voice *v, const sm_knobs *k, int n, int32_t gain,
                                                            int16_t *out, int16_t *mem, const int16_t *tab,
                                                            const int aux)
{
    static int32_t acc[2][SM_BLOCK + 1], wet[SM_BLOCK];               /* voices render one at a time */
    const int lg = 31 - __builtin_clz((unsigned)n);
    const int start = v->start, fresh = !v->live;
    int16_t *const la = mem, *const lb = mem + SM_LINE + 1;           /* the front side's line, and the other's */
    int j;

    /* the knobs: morph smoothed; the chord, with Plaits' hysteresis (as ch_dsp.h) */
    const int32_t cv = (k->harm * 45957) >> 15;                       /* harmonics x 1.02 x 11, Q12 */
    if (start || fresh) {
        v->morph = k->morph;
        v->chord = (uint8_t)nr_clamp(cv >> 12, 0, CH_CHORDS - 1);
    } else {
        v->morph += ((k->morph - v->morph) * CH_SMOOTH) >> 15;
        if (k->morph - v->morph > -3 && k->morph - v->morph < 3) v->morph = k->morph;
        const int32_t q = cv - 2048 > (v->chord << 12) ? cv - 307 : cv + 307;
        v->chord = (uint8_t)nr_clamp(q < 0 ? 0 : q >> 12, 0, CH_CHORDS - 1);
    }

    /* the registration: morph x 9.999 into Plaits' eleven */
    int32_t reg[6];
    {
        const int32_t x = v->morph * 10;                              /* under 10 x 32768 */
        const int i = x >> 15;
        const int32_t fr = x & 32767;
        for (int h = 0; h < 6; h++) reg[h] = sm_regs[i][h] + (((sm_regs[i + 1][h] - sm_regs[i][h]) * fr) >> 15);
    }

    /* the notes: 1 and 3 on one side, 2 and 4 on the other; the side in front is acc[0] */
    for (j = 0; j <= n; j++) acc[0][j] = acc[1][j] = 0;
    for (int note = 0; note < SM_NOTES; note++)
        sm_note(&v->sw[note], ch_note_inc(k->inc0, ch_ratio[v->chord][note], 3), reg, start || fresh, n, lg,
                acc[(note & 1) ^ aux]);

    /* the filters: the left side's at the cutoff, the right's half as high again */
    {
        const uint32_t cut = sm_cutoff(k->inc0, k->timbre);
        const uint32_t cut2 = cut + (cut >> 1) > SM_CUT_MAX ? SM_CUT_MAX : cut + (cut >> 1);
        const int32_t fa = sm_coef(aux ? cut2 : cut), fb = sm_coef(aux ? cut : cut2);
        if (start || fresh) { v->f[0] = fa; v->f[1] = fb; }
        int32_t st[2];
        st[0] = v->lp[0]; st[1] = v->bp[0];
        sm_svf(st, acc[0], n, v->f[0], (fa - v->f[0]) >> lg);
        v->lp[0] = st[0]; v->bp[0] = st[1]; v->f[0] = fa;
        st[0] = v->lp[1]; st[1] = v->bp[1];
        sm_svf(st, acc[1], n, v->f[1], (fb - v->f[1]) >> lg);
        v->lp[1] = st[0]; v->bp[1] = st[1]; v->f[1] = fb;
    }

    /* the chorus: depth 0.35 + 0.65 timbre; the three voices' delays at the block's end */
    const int32_t depth = 11469 + ((k->timbre * 21299) >> 15);
    const int32_t slow = (depth * SM_SLOW) >> 15, fast = (depth * SM_FAST) >> 15;   /* samples, Q7 */
    int32_t d1[3];
    if (start || fresh) for (j = 0; j < SM_MEM; j++) mem[j] = 0;     /* a note starts with an empty chorus */
    if (fresh) {
        v->pos = 0; v->ph1 = v->ph2 = 0; v->live = 1;
        for (int c = 0; c < 3; c++)
            v->d[c] = SM_DELAY + (((slow + fast) * sm_sin(tab, (uint32_t)c * SM_THIRD)) >> 6);
    }
    v->ph1 += (uint32_t)n * SM_LFO1; v->ph2 += (uint32_t)n * SM_LFO2;
    for (int c = 0; c < 3; c++)
        d1[c] = SM_DELAY + ((slow * sm_sin(tab, v->ph1 + (uint32_t)c * SM_THIRD)) >> 6)
                         + ((fast * sm_sin(tab, v->ph2 + (uint32_t)c * SM_THIRD)) >> 6);

    /* the mix into the lines (in two runs where the lines wrap); acc[0] becomes the dry sound */
    const int pos = v->pos, m1 = SM_LINE - pos < n ? SM_LINE - pos : n;
    sm_mix(acc[0], acc[1], m1, la + pos, lb + pos);
    if (m1 < n) sm_mix(acc[0] + m1, acc[1] + m1, n - m1, la, lb);
    la[SM_LINE] = la[0]; lb[SM_LINE] = lb[0];
    v->pos = (uint16_t)((pos + n) & (SM_LINE - 1));

    /* the voices: two from this side's line, the third from the other's */
    sm_tap1(la, sm_place(pos, v->d[0]), sm_step((d1[0] - v->d[0]) >> lg), n, wet);
    sm_tap(la, sm_place(pos, v->d[1]), sm_step((d1[1] - v->d[1]) >> lg), n, wet);
    sm_tap(lb, sm_place(pos, v->d[2]), sm_step((d1[2] - v->d[2]) >> lg), n, wet);
    for (int c = 0; c < 3; c++) v->d[c] += ((d1[c] - v->d[c]) >> lg) * (1 << lg);   /* where the ramp ended */

    /* dry x (1 - amount / 2) + wet x 0.33 amount, amount = 2 |timbre - 0.5| */
    {
        const int32_t og = (gain * SM_GAIN) >> 15;
        const int32_t amount = nr_clamp(2 * __builtin_abs(k->timbre - 16384), 0, 32767);
        const int32_t gd = ((og * (32768 - (amount >> 1))) >> 15) << 16;
        const int32_t gw = ((((og * amount) >> 15) * 10813) >> 15) << 16;
        if (start || fresh) { v->gd = gd; v->gw = gw; }
        sm_out(acc[0], wet, n, v->gd, (gd - v->gd) >> lg, v->gw, (gw - v->gw) >> lg, v->s, out);
        v->gd = gd; v->gw = gw;
    }
    v->start = 0;
}

static inline void sm_render(sm_voice *v, const sm_knobs *k, int n, int32_t gain, int16_t *out, int16_t *mem,
                             const int16_t *tab)
{
    sm_render_(v, k, n, gain, out, mem, tab, 0);
}
/* Plaits' AUX (aux_gain applied): the right side */
static inline void sm_render_aux(sm_voice *v, const sm_knobs *k, int n, int32_t gain, int16_t *out, int16_t *mem,
                                 const int16_t *tab)
{
    sm_render_(v, k, n, gain, out, mem, tab, 1);
}

#endif
