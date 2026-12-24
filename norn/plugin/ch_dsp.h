/* Norn's chords: Plaits' chord engine (plaits/dsp/engine/chord_engine.cc with plaits/dsp/chords/chord_bank.cc,
 * plaits/dsp/oscillator/string_synth_oscillator.h, wavetable_oscillator.h and stmlib's polyblep.h; Emilie Gillet, MIT;
 * see NOTICE) in integers for the OP-1's 88.2 kHz voices. One key plays a four-note chord, as a divide-down organ /
 * string machine (saws and squares at 8', 4', 2') or, past the middle of morph, as wavetable oscillators. OUT
 * (ch_render): the whole chord. Plaits' AUX (ch_render_aux): the chord's root note alone, three times louder.
 *   harmonics : the chord, eleven of them: octave (left), fifth, sus4, minor, m7, m9, m11, 6/9, M9, M7, major (right)
 *   timbre    : the inversion and spread: left, the chord sits two octaves under the key in close position; turning
 *               right lifts its lowest note an octave, twenty times over (each lift a crossfade), to three octaves up
 *   morph     : the sound. Left half: the organ's registration, from a saw and squares with a high stop (left), through
 *               stacked saws, to a plain saw and a plain square (just under the centre). Right half: fifteen waves
 *               from Plaits' wavetables, swept. Around the centre the five notes cross from one to the other in turn.
 *
 * How. Five oscillators (four notes, and a fifth for the note an inversion is lifting). The organ's (ch_saws): one
 * phase counter over eight segments carries four saws an octave apart; Plaits adds them a sample at a time, here their
 * sum is one ramp and a step for each segment, S x + T[segment], worked out once a block for each note, so a sample is
 * one multiply and a table read (ch_ramp, which also keeps the counter at each sample), plus a BLEP where a segment
 * ends (ch_bleps, a second pass over the kept counters: Plaits' own PolyBLEP). While the registration or a note's
 * level moves, the ramp slides and the steps cross from the block's first table to its last (ch_ramp2, ch_steps).
 * Every loop is its own small function: one loop doing it all ran three times slower on the Blackfin. The wavetable's
 * (ch_reads, ch_level): as wv_dsp.h, the two waves around the morph point are blended into one and summed into its
 * integral once a block (ch_blend); each note reads that (straight lines, as Plaits) and takes the difference from
 * its last sample, through Plaits' two one-poles at 20.4 times the note (none above 374 Hz). While the wave moves, the
 * first half of the block reads the old and the new blend and crossfades (ch_cross).
 *
 * Numbers: phases and increments Q32 (2^32 = a cycle; the organ's counter's cycle is its 8' saw's); levels Q15 (a
 * note's is at most 0.25); the organ's S and its BLEP steps Q14, its samples Q15 before Plaits' x 2; wave integrals
 * Q10 as wv_dsp.h (a full-scale wave's step 2^20), a sample's difference under 1.3 x 2^(26 - e) for an increment
 * of 2^(30 - e) .. 2^(31 - e), cut to 15 bits by >> (13 - e) and levelled by a Q13 gain. Every multiply in the
 * loops is 16 x 16; the one division is on a leap of pitch.
 * Changes from Plaits:
 *   1. 88.2 kHz, every frequency kept in hertz: the organ's fade-out (4.5 .. 6 kHz a note), its step down an octave
 *      of stops (above 3 kHz) and the wavetable's top (12 kHz) and filters are Plaits'. The wavetable's difference is
 *      over a sample 1.84 times shorter, so brighter: wv_dsp.h's two-point average (13/16, 3/16) puts back Plaits'
 *      roll-off. The organ's BLEPs are likewise brighter here than at 47.9 kHz (2.3 dB at 16 kHz, measured against
 *      Plaits: test/ch_ref.cc); a three-point average (13/64, 38/64, 13/64; a sample late) puts that back;
 *   2. the knobs are read once a block (1.45 ms) and smoothed as Plaits smooths them (2.4 ms); levels, the
 *      registration and small moves of pitch (under 6 %) ramp across the block, as Plaits' do across its own; a leap
 *      of pitch (a new chord, a lift's octave) is taken at once, where Plaits glides over 0.25 ms;
 *   3. the wave: one blend a block, crossfaded in over half a block (Plaits blends each sample);
 *   4. the chord is read off its knob with Plaits' hysteresis (0.075 of a chord);
 *   5. a BLEP's time is a multiply by the increment's reciprocal (nr_recip24), made once a block;
 *   6. a note's first block starts at its levels (Plaits' oscillators start silent and ramp in over 0.25 ms); the
 *      oscillators run on between notes, as Plaits';
 *   7. a note whose level is 0 at both ends of a block is not rendered and its phase waits (Plaits renders the
 *      wavetable's silent fifth note; its organ notes wait likewise).
 * Tables: ch_ratio and ch_regs here (224 bytes); the waves are wt_tables.h's, which the wave terrain model already
 * carries. A voice is 2,492 bytes (2,064 of them its two wave blends). Five static scratch buffers (2,820 bytes:
 * voices render one at a time).
 * Cost, simulator packets a 128-sample block (bcore emu --count-packets; not measured on the device): OUT 17,000 ..
 * 28,000 with the knobs still, up to 35,000 with the organ's knobs moving at high notes and 37,000 with the wave
 * moving at low ones; AUX 7,000 .. 13,000; a silent voice 1,000.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef CH_DSP_H
#define CH_DSP_H
#include <stdint.h>
#include "nr_math.h"                      /* nr_mulhi, nr_recip24, nr_clamp */
#include "fm_dsp.h"                       /* fm_mul16, fm_mulu16 */
#include "wv_dsp.h"                       /* wv_mulf, wv_lpc_tab, WV_C48, WV_F48; wt_tables.h's wt_waves */

#define CH_BLOCK    128
#define CH_NOTES    5                     /* Plaits' kChordNumVoices: four notes and the one being lifted */
#define CH_CHORDS   11
#define CH_GAIN     26214                 /* Plaits' out_gain and aux_gain for this model, 0.8 (Q15) */
#define CH_SMOOTH   14963                 /* Plaits' one-pole on morph and timbre (0.1 a 12-sample block), a block here */
#define CH_INC_MAX  582795168u            /* the wavetable's top: Plaits' kMaxFrequency, 0.25 at 47.9 kHz */
#define CH_INC_MIN  32768u                /* 0.7 Hz */
#define CH_SHIFT_AT 145698792u            /* 8 x the note past half of Plaits' rate: the organ's stops step down */
#define CH_BASE     8192                  /* Plaits' kBaseGain, 0.25 (Q15) */
#define CH_DROOP    13                    /* the organ's treble: a three-point average, 13/64 each side */

/* Plaits' chords as ratios x 0.998 (its detune of this model), Q29, from its own SemitonesToRatio: the near-unisons
 * (0.01 of a semitone in its list) come out 2 / 256 of a semitone apart, as they do on the module */
static const uint32_t ch_ratio[CH_CHORDS][4] = {
    {  535797170,  536038990, 1070869265, 1071594340 },   /* oct */
    {  535797170,  802788709,  803151055, 1071594340 },   /* 5 */
    {  535797170,  715203399,  802788709, 1071594340 },   /* sus4 */
    {  535797170,  637173787,  802788709, 1071594340 },   /* m */
    {  535797170,  637173787,  802788709,  954682010 },   /* m7 */
    {  535797170,  637173787,  954682010, 1202823963 },   /* m9 */
    {  535797170,  637173787,  954682010, 1430406797 },   /* m11 */
    {  535797170,  601411982,  901099853, 1350124292 },   /* 69 */
    {  535797170,  675062146, 1011450357, 1202823963 },   /* M9 */
    {  535797170,  675062146,  802788709, 1011450357 },   /* M7 */
    {  535797170,  675062146,  802788709, 1071594340 },   /* M */
};
/* Plaits' registrations (saw 8', square 8', saw 4', square 4', saw 2', square 2'), Q15 */
static const uint16_t ch_regs[8][6] = {
    {     0, 32768,     0,     0,     0,     0 },         /* square */
    { 32768,     0,     0,     0,     0,     0 },         /* saw */
    { 16384,     0, 16384,     0,     0,     0 },         /* saw + saw */
    { 10813,     0, 10813,     0, 10813,     0 },         /* full saw */
    { 10813,     0,     0, 10813,     0, 10813 },         /* full saw + square hybrid */
    { 16384,     0,     0,     0,     0, 16384 },         /* saw + high square */
    {     0, 16384,     0,     0,     0, 16384 },         /* square + high square */
    {     0,  3277,  3277,     0,  6554, 19661 },         /* saw + square + high */
};
/* the morph (Q15) at which each note starts to cross to the wavetable (over 0.02) */
static const int16_t ch_fade[CH_NOTES] = { 18022, 15401, 16056, 16712, 17367 };
/* the fifteen waves: bank x 64 + row x 8 + column of Plaits' WAVE(bank, row, column) */
static const uint8_t ch_waves[15] = { 177, 182, 180, 48, 49, 50, 55, 167, 166, 165, 164, 163, 162, 161, 160 };

typedef struct {                          /* an organ note */
    uint32_t ph, inc;                     /* the counter; last block's last increment (of the counter) */
    int32_t next;                         /* the BLEP's tail and the sample in hand, Q15 */
    int32_t S, T[8];                      /* last block's ramp (Q14) and steps (Q15) */
    uint8_t seg, shift, on;
} ch_saw;
typedef struct {                          /* a wavetable note */
    uint32_t ph, inc;                     /* phase; last block's last increment */
    int32_t pm, lp1, lp2;                 /* the last reading; the two one-poles (Q15 of a reading >> shr) */
    int32_t amp;                          /* last block's level, Q15 */
    uint8_t shr;                          /* last block's cut of its readings */
} ch_wav;
typedef struct {
    ch_saw sw[CH_NOTES];
    ch_wav wv[CH_NOTES];
    int32_t m[2][2 * CH_BLOCK + 2];       /* the blend playing (m[cur]) and the one before (ch_blend) */
    int32_t morph, timbre;                /* the knobs, smoothed (Q15) */
    int32_t wform;                        /* the blend playing's place in the fifteen waves, Q12, + 1; 0: none is kept */
    int32_t tp;                           /* the wavetable's last sample before the treble average */
    int32_t s[2];                         /* the organ's last two, before its own */
    uint8_t chord, cur, start;
} ch_voice;

typedef struct { int32_t harm, timbre, morph; uint32_t inc0; } ch_knobs;

static inline void ch_voice_note(ch_voice *v) { v->start = 1; }   /* the oscillators run on, as in Plaits */

/* harm, timbre, morph: knob words 0 .. 32767; inc0: the key's increment at 88.2 kHz. AUX's knobs are the same. */
static inline void ch_knobs_make(ch_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    k->harm = nr_clamp(harm, 0, 32767); k->timbre = nr_clamp(timbre, 0, 32767); k->morph = nr_clamp(morph, 0, 32767);
    k->inc0 = inc0 > 0x7FFFFFFFu ? 0x7FFFFFFFu : inc0;
}

/* Plaits' ChordBank::ComputeChordInversion: each of the five oscillators' ratio to the key (x 0.998 / 8, as
 * rb[] << sh[]: see ch_note_inc) and level (Q15); returns the root's oscillators, a bit each */
static inline int ch_inversion(int chord, int32_t timbre, uint32_t *rb, uint8_t *sh, int32_t *amp)
{
    const int32_t inv = timbre * 20;                                  /* kChordNumNotes x kChordNumVoices, Q15 */
    const int whole = inv >> 15, rot = whole >> 2, lifted = whole & 3;
    const int32_t fr = inv & 32767;
    int mask = 0;
    for (int i = 0; i < 4; i++) {
        const int oct = (3 + whole - i) >> 2;                         /* its transposition: 0.25 x 2^oct */
        const int target = i - rot < 0 ? i - rot + CH_NOTES : i - rot, prev = target ? target - 1 : CH_NOTES - 1;
        const uint32_t r = ch_ratio[chord][i];
        if (i == lifted) {
            rb[target] = r; sh[target] = (uint8_t)(oct + 1); amp[target] = (CH_BASE * (32768 - fr)) >> 15;
            rb[prev] = r; sh[prev] = (uint8_t)(oct + 2); amp[prev] = (CH_BASE * fr) >> 15;
        }
        else if (i < lifted) { rb[prev] = r; sh[prev] = (uint8_t)(oct + 1); amp[prev] = CH_BASE; }
        else { rb[target] = r; sh[target] = (uint8_t)(oct + 1); amp[target] = CH_BASE; }
        if (i == 0) {
            if (i >= lifted) mask |= 1 << target;
            if (i <= lifted) mask |= 1 << prev;
        }
    }
    return mask;
}
/* the key's increment x ratio: (inc0 x r >> 32) is inc0 x ratio / 8, so << (1 + oct) carries 0.25 x 2^oct */
static inline uint32_t ch_note_inc(uint32_t inc0, uint32_t r, int sh)
{
    const uint32_t m = (uint32_t)nr_mulhi((int32_t)inc0, (int32_t)r);
    if (m > CH_INC_MAX >> sh) return CH_INC_MAX;
    const uint32_t f = m << sh;
    return f < CH_INC_MIN ? CH_INC_MIN : f;
}

/* an increment's exponent: inc << e is 2^30 .. 2^31 (e 0 for anything larger; inc is at least CH_INC_MIN) */
static inline int ch_exp(uint32_t inc)
{
    int e = 0;
    if (inc < 1u << 23) { inc <<= 8; e = 8; }
    if (inc < 1u << 27) { inc <<= 4; e += 4; }
    if (inc < 1u << 29) { inc <<= 2; e += 2; }
    if (inc < 1u << 30) { inc <<= 1; e += 1; }
    if (inc < 1u << 30) { inc <<= 4; e += 4; }                        /* (under 2^15: not a note) */
    return e;
}
/* 2^45 / (inc << e), 2^14 .. 2^15 */
static inline int32_t ch_rcp(uint32_t inc, int e) { return nr_recip24((int32_t)((inc << e) >> 6)) >> 9; }

/* ---- the organ ---- */

/* an organ note's block: its tables for the level a (Q15) and the registration r (Q15 x 6); shift: 0, or 2 where
 * Plaits plays its stops an octave down the counter (the top two fall away) */
typedef struct { int32_t S, T[8], D[8]; } ch_tabs;
static inline void ch_saw_tabs(ch_tabs *t, const int32_t *r, int32_t a, int shift)
{
    int32_t u8, u4, u2, u1;                                           /* Plaits' four saw gains, Q15 */
    if (!shift) { u8 = r[0] + 2 * r[1]; u4 = r[2] - r[1] + 2 * r[3]; u2 = r[4] - r[3] + 2 * r[5]; u1 = -r[5]; }
    else { u8 = 0; u4 = r[0] + 2 * r[1]; u2 = r[2] - r[1] + 2 * r[3]; u1 = r[4] - r[3]; }
    const int32_t g8 = (u8 * a) >> 16, g4 = (u4 * a) >> 16, g2 = (u2 * a) >> 16, g1 = (u1 * a) >> 16;   /* Q14 */
    t->S = g8 + 2 * g4 + 4 * g2 + 8 * g1;
    for (int s = 0; s < 8; s++) {
        t->T[s] = (s & 4 ? -g4 : g4) + g2 * (3 - (s & 6)) + g1 * (7 - 2 * s);
        t->D[s] = -(g1 + (s & 1 ? 0 : g2) + (s & 3 ? 0 : g4) + (s ? 0 : g8));
    }
}

/* fr of the counter (less than a sample's worth) over an increment of exponent e and reciprocal rcp (ch_rcp): the
 * part of a sample, Q15 */
static inline __attribute__((always_inline)) int32_t ch_over(uint32_t fr, int e, int32_t rcp)
{
    uint32_t x = e <= 15 ? fr >> (15 - e) : fr << (e - 15);
    if (x > 65535) x = 65535;
    return (int32_t)(fm_mulu16(x, (uint32_t)rcp) >> 15);
}
/* and the whole samples in dist of the counter (under 2^29; e is at least 3): dist's top 16 bits x rcp is
 * dist x 2^(32 - e) / the increment */
static inline __attribute__((always_inline)) int ch_fits(uint32_t dist, int e, int32_t rcp)
{
    return (int)(fm_mulu16(dist >> 13, (uint32_t)rcp) >> (32 - e));
}
static inline __attribute__((always_inline)) int32_t ch_x16(uint32_t ph) { return (int32_t)(ph ^ 0x80000000u) >> 16; }

/* An organ note's block, in passes that each keep little in hand (one loop doing it all ran three times slower on
 * the Blackfin). The first is the saws' sum with no BLEPs, a ramp and a step, added to q[0 .. n - 1]; it keeps the
 * counter at each sample in P and returns the last. The counter steps by f (+ df a sample). */
static __attribute__((noinline)) uint32_t ch_ramp(uint32_t ph, uint32_t f, int32_t df, int32_t S, const int32_t *T,
                                                  int n, uint32_t *P, int32_t *q)
{
    for (int j = 0; j < n; j++) {
        ph += f; f += (uint32_t)df;
        P[j] = ph;
        q[j] += (fm_mul16(S, ch_x16(ph)) >> 15) + T[ph >> 29];
    }
    return ph;
}
/* the same while the level or the registration moves, in two: the ramp on its way from S0 (dSa: its change a
 * sample, << 8) with the steps the block starts from (T) ... */
static __attribute__((noinline)) uint32_t ch_ramp2(uint32_t ph, uint32_t f, int32_t df, int32_t S0, int32_t dSa,
                                                   const int32_t *T, int n, uint32_t *P, int32_t *q)
{
    int32_t Sa = S0 * 256;
    for (int j = 0; j < n; j++) {
        ph += f; f += (uint32_t)df;
        P[j] = ph;
        Sa += dSa;
        q[j] += (fm_mul16(Sa >> 8, ch_x16(ph)) >> 15) + T[ph >> 29];
    }
    return ph;
}
/* ... then each step crossed to the block's last along the n = 2^lg samples (dT: half each segment's change) */
static __attribute__((noinline)) void ch_steps(const uint32_t *P, const int32_t *dT, int n, int lg, int32_t *q)
{
    const int32_t dt = 32768 >> lg;
    int32_t t = -1;
    for (int j = 0; j < n; j++) {
        t += dt;
        q[j] += fm_mul16(dT[P[j] >> 29], t) >> 14;
    }
}
/* the second pass walks the segment ends: ch_fits says how many samples surely come before the next, P finds it,
 * and its BLEP (D: each segment's step, Q14) goes on top: its first half on the sample before (q[j - 1]). ph, seg:
 * the counter and its segment before the block; e, rcp: the block's highest increment's (ch_rcp). */
static __attribute__((noinline)) void ch_bleps(uint32_t ph, unsigned seg, int e, int32_t rcp, const int32_t *D, int n,
                                               const uint32_t *P, int32_t *q)
{
    for (int j = 0; ; j++) {
        int m = ch_fits(0x20000000u - (ph & 0x1FFFFFFFu), e, rcp);
        m -= 2 + (m >> 9);
        if (m > 0) j += m;
        while (j < n && P[j] >> 29 == seg) j++;
        if (j >= n) break;
        ph = P[j];
        seg = ph >> 29;
        const int32_t d = D[seg];
        if (d) {
            int32_t t = ch_over(ph & 0x1FFFFFFFu, e, rcp);            /* the time since the end, in samples, Q15 */
            if (t > 32767) t = 32767;
            const int32_t u = 32767 - t;
            q[j - 1] += fm_mul16(fm_mul16(t, t) >> 16, d) >> 14;      /* 0.5 t^2 */
            q[j] -= fm_mul16(fm_mul16(u, u) >> 16, d) >> 14;          /* -0.5 (1 - t)^2 */
        }
    }
}
/* n samples (a power of two, up to CH_BLOCK) of an organ note added to acc (n + 1 long); t0 -> t1: the block's
 * tables, crossed along the block when they differ (moving). A sample goes out one late (acc[j + 1]), as Plaits'. */
static inline void ch_saws(ch_saw *o, const ch_tabs *t0, const ch_tabs *t1, int moving, uint32_t f, int32_t df, int n,
                           int lg, int32_t *acc)
{
    static uint32_t P[CH_BLOCK];                                      /* voices render one at a time */
    const uint32_t top = df > 0 ? f + (uint32_t)(df << lg) : f;       /* the block's highest */
    const int e = ch_exp(top);
    const int32_t rcp = ch_rcp(top, e);
    const uint32_t ph0 = o->ph;
    acc[0] += o->next;
    acc[n] = 0;
    if (!moving) o->ph = ch_ramp(ph0, f, df, t1->S, t1->T, n, P, acc + 1);
    else {
        int32_t dT[8];
        for (int s = 0; s < 8; s++) dT[s] = (t1->T[s] - t0->T[s]) >> 1;
        o->ph = ch_ramp2(ph0, f, df, t0->S, ((t1->S - t0->S) * 256) >> lg, t0->T, n, P, acc + 1);
        ch_steps(P, dT, n, lg, acc + 1);
    }
    ch_bleps(ph0, o->seg, e, rcp, t1->D, n, P, acc + 1);
    o->seg = (uint8_t)(o->ph >> 29); o->next = acc[n];
}

/* ---- the wavetable ---- */

/* the two waves around w (Q12 a wave, 0 .. 13.999) blended into m, 129 pairs: for each of the 128 points the blend's
 * integral there (Q10, as wv_dsp.h's wv_blend) and the wave itself from there to the next (16384 = full scale), which
 * is the integral's rise; the last pair is the first again */
static __attribute__((noinline)) void ch_blend(int32_t *m, int32_t w)
{
    const int wi = w >> 12;
    const int32_t w1 = (w & 4095) << 2, w0 = 16384 - w1;
    const int16_t *d0 = wt_waves[ch_waves[wi] >> 6][ch_waves[wi] & 63];
    const int16_t *d1 = wt_waves[ch_waves[wi + 1] >> 6][ch_waves[wi + 1] & 63];
    int32_t s = 0;
    for (int i = 0; i < CH_BLOCK; i++) {
        const int32_t x = fm_mul16(d0[i], w0) + fm_mul16(d1[i], w1);  /* Q24 */
        m[2 * i] = s >> 4;
        m[2 * i + 1] = x >> 10;
        s += x;
    }
    m[2 * CH_BLOCK] = 0; m[2 * CH_BLOCK + 1] = m[1];                  /* (each wave's steps sum to zero) */
}

/* a reading: the blend's integral at ph, on the straight line between two of its points (as Plaits); the line's rise
 * is taken to 15 bits, so a reading is within 2^-14 of a full-scale wave's step (the noise that leaves in a note is
 * 80 dB under it) */
static inline __attribute__((always_inline)) int32_t ch_read(const int32_t *m, uint32_t ph)
{
    const int32_t *const p = m + (ph >> 25) * 2;
    return p[0] + (fm_mul16(p[1], (int32_t)((ph >> 10) & 32767)) >> 9);
}
/* the readings: d[j], the blend's integral at sample j's phase less its value at the last, >> shr (15 bits); the
 * phase steps by f (+ df a sample) */
static __attribute__((noinline)) void ch_reads(ch_wav *o, const int32_t *m, uint32_t f, int32_t df, int n, int shr,
                                               int32_t *d)
{
    uint32_t ph = o->ph;
    int32_t pm = o->pm;
    for (int j = 0; j < n; j++) {
        ph += f; f += (uint32_t)df;
        const int32_t h = ch_read(m, ph);
        d[j] = (h - pm) >> shr;
        pm = h;
    }
    o->ph = ph; o->pm = pm;
}
/* while the wave moves: the old blend's readings (d) crossed to the new one's (x) along the n = 2^lg samples */
static __attribute__((noinline)) void ch_cross(int32_t *d, const int32_t *x, int n, int lg)
{
    const int32_t dt = 32768 >> lg;
    int32_t t = 0;
    for (int j = 0; j < n; j++) {
        d[j] += fm_mul16(x[j] - d[j], t) >> 15;
        t += dt;
    }
}
/* the readings through Plaits' two one-poles (c: Q15, 32768 = none; their states Q15 of a reading), levelled (g ->
 * g + n dg: the Q13 gain << 8) and added to acc (Q15) */
static __attribute__((noinline)) void ch_level(ch_wav *o, const int32_t *d, int n, int32_t c, int32_t g, int32_t dg,
                                               int32_t *acc)
{
    if (c >= 32768) {
        for (int j = 0; j < n; j++) {
            g += dg;
            acc[j] += fm_mul16(d[j], g >> 8) >> 13;
        }
        o->lp1 = o->lp2 = d[n - 1] * 32768;
        return;
    }
    int32_t lp1 = o->lp1, lp2 = o->lp2;
    for (int j = 0; j < n; j++) {
        lp1 += fm_mul16(d[j] - (lp1 >> 15), c);
        lp2 += fm_mul16((lp1 - lp2) >> 15, c);
        g += dg;
        acc[j] += fm_mul16(lp2 >> 15, g >> 8) >> 13;
    }
    o->lp1 = lp1; o->lp2 = lp2;
}
/* the Q13 gain (<< 8) that turns a reading >> shr into a wave at level a (Q15), for the increment inc */
static inline int32_t ch_gain(int32_t a, uint32_t inc, int shr)
{
    const int ei = ch_exp(inc);
    const int32_t r = nr_recip24((int32_t)((inc << ei) >> 6));        /* 2^54 / (inc << ei), 2^23 .. 2^24 */
    const int32_t x = nr_mulhi(a << 16, r << 6);                      /* a r >> 10 */
    /* a 2^(20 + shr) / inc as Q15 is a r >> (34 - shr - ei); as Q13 << 8: 6 fewer */
    const int sh = 34 - 10 - 6 - shr - ei;
    return sh >= 0 ? x >> sh : x << -sh;
}

/* The sum, in passes again. The organ's (as: its notes, Q15) through its treble average, with Plaits' x 2, into y;
 * s: its last two samples */
static __attribute__((noinline)) void ch_droop(int32_t *s, const int32_t *as, int n, int32_t *y)
{
    int32_t s1 = s[0], s2 = s[1];
    for (int j = 0; j < n; j++) {
        const int32_t s0 = as[j];
        y[j] = 2 * s1 + (((s0 - 2 * s1 + s2) * CH_DROOP) >> 5);
        s2 = s1; s1 = s0;
    }
    s[0] = s1; s[1] = s2;
}
/* the wavetable's (y: its notes, Q15) through its own, in place, with the organ's (o, or 0) on top; returns its
 * last sample (tp: the one before the block) */
static __attribute__((noinline)) int32_t ch_tilt(int32_t tp, int32_t *y, const int32_t *o, int n)
{
    if (!o) for (int j = 0; j < n; j++) { const int32_t u = y[j]; y[j] = u + (((tp - u) * WV_TILT) >> 4); tp = u; }
    else for (int j = 0; j < n; j++) { const int32_t u = y[j]; y[j] = u + (((tp - u) * WV_TILT) >> 4) + o[j]; tp = u; }
    return tp;
}
/* y (Q15) x the gain g (Q15), or three times that (AUX), to the output */
static __attribute__((noinline)) void ch_out(const int32_t *y, int n, int32_t g, int triple, int16_t *out)
{
    if (!triple)
        for (int j = 0; j < n; j++)
            out[j] = (int16_t)nr_clamp(fm_mul16(nr_clamp(y[j], -65534, 65534) >> 1, g) >> 14, -32767, 32767);
    else
        for (int j = 0; j < n; j++)
            out[j] = (int16_t)nr_clamp(fm_mul16(nr_clamp(3 * y[j], -65534, 65534) >> 1, g) >> 14, -32767, 32767);
}

/* n samples (n = CH_BLOCK), gain Q15 (Plaits' out_gain applied too); aux: only the root's oscillators, x 3 */
static inline __attribute__((always_inline)) void ch_render_(ch_voice *v, const ch_knobs *k, int n, int32_t gain,
                                                            int16_t *out, const int aux)
{
    static int32_t accs[CH_BLOCK + 1], accw[CH_BLOCK], d[CH_BLOCK], dx[CH_BLOCK / 2];   /* voices render one at a time */
    const int lg = 31 - __builtin_clz((unsigned)n);
    const int start = v->start;
    int j;

    /* the knobs: morph and timbre smoothed; the chord, with Plaits' hysteresis (HysteresisQuantizer2: 11, 0.075) */
    const int32_t cv = (k->harm * 45957) >> 15;                       /* harmonics x 1.02 x 11, Q12 */
    if (start) {
        v->morph = k->morph; v->timbre = k->timbre;
        v->chord = (uint8_t)nr_clamp(cv >> 12, 0, CH_CHORDS - 1);
    } else {
        v->morph += ((k->morph - v->morph) * CH_SMOOTH) >> 15;
        v->timbre += ((k->timbre - v->timbre) * CH_SMOOTH) >> 15;
        if (k->morph - v->morph > -3 && k->morph - v->morph < 3) v->morph = k->morph;
        if (k->timbre - v->timbre > -3 && k->timbre - v->timbre < 3) v->timbre = k->timbre;
        const int32_t q = cv - 2048 > (v->chord << 12) ? cv - 307 : cv + 307;
        v->chord = (uint8_t)nr_clamp(q < 0 ? 0 : q >> 12, 0, CH_CHORDS - 1);
    }
    const int32_t morph = v->morph;

    uint32_t rb[CH_NOTES];
    uint8_t rs[CH_NOTES];
    int32_t amp[CH_NOTES];
    const int root = ch_inversion(v->chord, v->timbre, rb, rs, amp);

    /* the registration: max(1 - 2.15 morph, 0) x 6.999 into Plaits' eight */
    int32_t reg[6];
    {
        const int32_t x = nr_clamp(32768 - (((morph > 16000 ? 16000 : morph) * 70451) >> 15), 0, 32768) * 7;   /* (6.999: x stays under 7) */
        const int i = x >= 7 << 15 ? 6 : x >> 15;
        const int32_t fr = x >= 7 << 15 ? 32767 : x & 32767;
        for (int h = 0; h < 6; h++) reg[h] = ch_regs[i][h] + (((ch_regs[i + 1][h] - ch_regs[i][h]) * fr) >> 15);
    }

    /* the wave: max(morph - 0.535, 0) x 2.15 x 13.9999, and the blend when it moved */
    const int32_t wform = 1 + ((nr_clamp(((morph - 17531) * 8806) >> 12, 0, 32767) * 57343) >> 15);
    const int32_t *m = v->m[v->cur], *nb = 0;
    if (start) v->wform = 0;                                          /* (a blend is made only when a note reads it) */

    int waves = 0, saws = 0;
    for (int note = 0; note < CH_NOTES; note++) {
        ch_saw *const so = &v->sw[note];
        ch_wav *const wo = &v->wv[note];
        if (aux && !(root >> note & 1)) { so->on = 0; wo->amp = 0; continue; }
        const uint32_t f = ch_note_inc(k->inc0, rb[note], rs[note]);
        const int32_t f48 = nr_mulhi((int32_t)f, WV_F48);             /* Plaits' f0, Q15 */
        const int32_t wa = nr_clamp(50 * (morph - ch_fade[note]), 0, 32768);
        const int32_t dd = nr_clamp(131072 - 32 * f48, 0, 32768);     /* the organ fades out: 4 - 32 f0 */

        /* the organ's share */
        const int32_t sa = (((amp[note] * (32768 - wa)) >> 15) * dd) >> 15;
        if (sa > 0 || so->on) {
            if (!saws++) for (j = 0; j <= n; j++) accs[j] = 0;
            const int shift = f > CH_SHIFT_AT ? 2 : 0;
            const uint32_t fc = shift ? f >> 1 : f;                   /* the counter's increment */
            ch_tabs t0, t1;
            ch_saw_tabs(&t1, reg, sa, shift);
            int moving = 0;
            uint32_t f0 = fc;
            if (!start && (!so->on || so->shift == shift)) {
                const int was = so->on;                               /* (from silence: ramped in) */
                t0.S = was ? so->S : 0;
                for (int s = 0; s < 8; s++) {
                    t0.T[s] = was ? so->T[s] : 0; t0.D[s] = t1.D[s];
                    if (t0.T[s] != t1.T[s]) moving = 1;
                }
                if (t0.S != t1.S) moving = 1;
                const uint32_t lo = so->inc - (so->inc >> 4), hi = so->inc + (so->inc >> 4);
                if (was && fc > lo && fc < hi) f0 = so->inc;          /* a small move of pitch: ramped */
            }
            else t0 = t1;                                             /* the first block, or the stops stepped: at once */
            ch_saws(so, &t0, &t1, moving, f0, ((int32_t)fc - (int32_t)f0) >> lg, n, lg, accs);
            so->S = t1.S;
            for (int s = 0; s < 8; s++) so->T[s] = t1.T[s];
            so->inc = fc; so->shift = (uint8_t)shift; so->on = sa > 0;
        }

        /* the wavetable's: at 1.004 x the note, its level x (1 - 2 f0) */
        const uint32_t fw = f + (f >> 8) > CH_INC_MAX ? CH_INC_MAX : f + (f >> 8);
        const int32_t fw48 = nr_mulhi((int32_t)fw, WV_F48);
        const int32_t a1 = (((amp[note] * wa) >> 15) * (32768 - 2 * fw48)) >> 15;
        if (a1 <= 0 && (wo->amp <= 0 || start)) { wo->amp = 0; continue; }
        if (!waves++) for (j = 0; j < n; j++) accw[j] = 0;
        if (waves == 1) {
            if (!v->wform) { ch_blend(v->m[v->cur], wform - 1); v->wform = wform; }   /* none kept: as it stands */
            else if (wform != v->wform) { nb = v->m[v->cur ^ 1]; ch_blend(v->m[v->cur ^ 1], wform - 1); }
        }
        uint32_t f0 = fw;
        int32_t a0 = start ? a1 : 0;                                  /* (from silence: ramped in) */
        int leap = 0;
        if (!start && wo->amp > 0) {
            a0 = wo->amp;
            const uint32_t lo = wo->inc - (wo->inc >> 4), hi = wo->inc + (wo->inc >> 4);
            if (fw > lo && fw < hi) f0 = wo->inc; else leap = 1;
        } else { wo->pm = ch_read(m, wo->ph); wo->lp1 = wo->lp2 = 0; }   /* silent until now: the reading to start from */
        /* the readings' cut: the block's lower increment is 2^(30 - e) .. 2^(31 - e), a reading under 1.3 x 2^(26 - e) */
        const int e = ch_exp(f0 < fw ? f0 : fw), shr = e <= 13 ? 13 - e : 0;
        if (leap) {
            /* the one-poles' states are in phase a sample, so they leap with the pitch: x the increments' ratio, its
             * mantissa by a multiply (one division, on a leap only), its power of two with the cut's change */
            const uint32_t i0 = wo->inc < CH_INC_MIN ? CH_INC_MIN : wo->inc;
            const int e0 = ch_exp(i0), e1 = ch_exp(fw);
            const int32_t r = (int32_t)(((fw << e1) >> 1) / ((i0 << e0) >> 15));   /* 0.5 .. 2, Q14 */
            const int up = e0 - e1 + wo->shr - shr;
            int32_t x1 = wv_mulf(nr_clamp(wo->lp1, -(1 << 28), 1 << 28), r) * 2;
            int32_t x2 = wv_mulf(nr_clamp(wo->lp2, -(1 << 28), 1 << 28), r) * 2;
            if (up > 0) {
                const int32_t lim = (1 << 28) >> up;
                x1 = nr_clamp(x1, -lim, lim) * (1 << up); x2 = nr_clamp(x2, -lim, lim) * (1 << up);
            }
            else if (up < 0) { x1 >>= -up > 31 ? 31 : -up; x2 >>= -up > 31 ? 31 : -up; }
            wo->lp1 = x1; wo->lp2 = x2;
        }
        else if (shr != wo->shr && wo->amp > 0 && !start) {           /* a glide across a power of two: the cut moves */
            const int up = wo->shr - shr;
            const int32_t lim = (1 << 29) >> (up > 0 ? up : 0);
            wo->lp1 = up > 0 ? nr_clamp(wo->lp1, -lim, lim) * (1 << up) : wo->lp1 >> -up;
            wo->lp2 = up > 0 ? nr_clamp(wo->lp2, -lim, lim) * (1 << up) : wo->lp2 >> -up;
        }
        const int32_t df = ((int32_t)fw - (int32_t)f0) >> lg;
        if (nb) {
            const int xn = n > 1 ? n >> 1 : n;
            const uint32_t ph0 = wo->ph;                               /* each blend read on its own, then crossed */
            ch_reads(wo, m, f0, df, xn, shr, d);
            wo->ph = ph0; wo->pm = ch_read(nb, ph0);
            ch_reads(wo, nb, f0, df, xn, shr, dx);                    /* (the new blend plays on) */
            ch_cross(d, dx, xn, lg > 0 ? lg - 1 : 0);
            if (n > xn) ch_reads(wo, nb, f0 + (uint32_t)(df * xn), df, n - xn, shr, d + xn);
        }
        else ch_reads(wo, m, f0, df, n, shr, d);
        const int32_t c48 = nr_mulhi((int32_t)fw, WV_C48);            /* Plaits' min(128 f0, 1), Q15 */
        int32_t c = 32768;
        if (c48 < 32768) {
            const int32_t a = wv_lpc_tab[c48 >> 9], b = wv_lpc_tab[(c48 >> 9) + 1];
            c = nr_clamp(a + (((b - a) * (c48 & 511)) >> 9), 1, 32767);
        }
        const int32_t g0 = ch_gain(a0, f0, shr), g1 = ch_gain(a1, fw, shr);
        ch_level(wo, d, n, c, g0, (g1 - g0) >> lg, accw);
        wo->inc = fw; wo->amp = a1; wo->shr = (uint8_t)shr;
    }
    if (nb) { v->cur ^= 1; v->wform = wform; }
    if (!waves) v->wform = 0;                                         /* unread: blended anew when a note next reads */
    v->start = 0;

    /* the sum: each kind through its treble average, then the gain */
    const int32_t *y = accw;
    if (saws) { ch_droop(v->s, accs, n, d); y = d; }
    else v->s[0] = v->s[1] = 0;
    if (waves) v->tp = ch_tilt(v->tp, accw, saws ? d : 0, n);
    else v->tp = 0;
    if (waves) y = accw;
    if (!saws && !waves) for (j = 0; j < n; j++) out[j] = 0;
    else ch_out(y, n, (gain * CH_GAIN) >> 15, aux, out);
}

static inline void ch_render(ch_voice *v, const ch_knobs *k, int n, int32_t gain, int16_t *out)
{
    ch_render_(v, k, n, gain, out, 0);
}
/* Plaits' AUX (aux_gain applied): the root alone */
static inline void ch_render_aux(ch_voice *v, const ch_knobs *k, int n, int32_t gain, int16_t *out)
{
    ch_render_(v, k, n, gain, out, 1);
}

#endif
