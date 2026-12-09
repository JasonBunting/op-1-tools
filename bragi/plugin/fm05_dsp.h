/* fm05_dsp.h: the BABBLE voice: 0.5.0's DSP (when Bragi was called Mouth), kept for good beside the current one (bragi.c, VOICE). Made from
 * commit 4b8b11b's fm_dsp.h with every fm_ / FM_ name prefixed fm05_ / FM05_ (the formant table, fm_tables.h,
 * is shared and unchanged). Do not edit it to change the sound: it is the reference for comparing. */
/* Bragi's DSP: a vocal-fold pulse through five formant resonators in series (a cascade formant synth).
 * Integer only; no division per sample; no OP-1 headers, so the host test can include it.
 *
 * Source: the slope of a Rosenberg flow pulse (rises over 40% of the period, falls over 16%, closed for the rest),
 * worked out in phase so its level doesn't change with pitch; plus breath noise that is louder while the folds are
 * open. A one-pole low-pass on the source follows velocity: soft notes are darker, hard ones brighter.
 * Tract: five Chamberlin state-variable low-passes (unity gain at DC, a peak at the formant), F1..F5 from
 * fm05_tables.h, mixed between the vowels on the blue knob's path and the bodies on green. Bandwidths widen with
 * smaller bodies; fm05_levels.h evens out the loudness of the vowels.
 * Life: vibrato (5.4 Hz, fading in after the note starts, up to a 14 Hz warble) and a slow random pitch drift on
 * every note, different in each voice (chords sound like a small choir).
 * Talk (page 2): made-up syllables in time with the OP-1's tempo. A word is a seeded sequence: by default the key
 * picks it, so the same key says the same word; the WORD setting can fix one of 16 words instead.
 *
 * Fixed point: knob values and coefficients Q15; filter states stay below 2^17 (host test).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef FM05_DSP_H
#define FM05_DSP_H
#include <stdint.h>
#include "fm_tables.h"
#include "fm05_levels.h"

#define FM05_RATE       88200
#define FM05_SRC_AMP    16384              /* source peak (the closing slope) */
#define FM05_VIB_INC    262958             /* 5.4 Hz at 88.2 kHz, per sample (2^32 = one cycle) */
#define FM05_VIB_MAX    1966               /* +-6% (about a semitone) from orange halfway, Q15 */
#define FM05_VIB_RAMP   172                /* blocks to fade the vibrato in: 0.25 s */
#define FM05_DRIFT_MAX  98                 /* +-0.3% random pitch drift, Q15 */
#define FM05_BLOCK_OUT  64                 /* output samples (44.1 kHz) per render block */

static const uint16_t fm05_bw[FM_FORMANTS] = { 80, 100, 150, 200, 250 };   /* a man's bandwidths, Hz */

/* talk speed steps: syllables per beat, times 2 (0 = talk off): off, 1/2, 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32 */
#define FM05_TALK_STEPS 9
static const uint8_t fm05_talk_per2beats[FM05_TALK_STEPS] = { 0, 1, 2, 3, 4, 6, 8, 12, 16 };
#define FM05_WORDS      16                 /* fixed words; 0 = the key picks */

enum { FM05_SYL_VOWEL, FM05_SYL_STOP, FM05_SYL_NASAL, FM05_SYL_W, FM05_SYL_Y };

typedef struct {                         /* one voice */
    uint32_t phase, rng, vib;
    int32_t drift, drift_to, age, blk, tilt, gain;
    int32_t low[FM_FORMANTS], band[FM_FORMANTS];
    int32_t hz[FM_FORMANTS];             /* smoothed formants, Hz << 8; 0 = not yet set */
    /* talk: this note's own syllables */
    uint32_t seed;                       /* 0 = not yet seeded (the first block seeds it) */
    int32_t clock;                       /* talk clock: 2 x samples into the syllable slot */
    int32_t syl_t, syl_len, off_from, off_to, cons, kind, released;
    int32_t show_vowel, show_closure;    /* for the screen: this block's vowel and closure, Q15 */
} fm05_voice;

typedef struct {                         /* page 2 */
    int speed;                           /* 0 .. FM05_TALK_STEPS - 1; 0 = no talk */
    int word;                            /* 0 = the key picks, 1 .. FM05_WORDS */
    int32_t wild;                        /* Q15 */
} fm05_talk_knobs;

typedef struct {                         /* per block: what the knobs ask for */
    int32_t hz[FM_FORMANTS];             /* Hz << 8 */
    int32_t bw;                          /* bandwidth scale, Q15 */
    int32_t level;                       /* loudness evening, Q15 */
    int32_t breath, vib, bright;         /* Q15 */
} fm05_knobs;

/* a new note on a voice: the note's state starts over; the sound's state (filters, phase, level) carries on, so a
 * stolen voice doesn't click. A fresh voice is all zeros anyway. */
static void fm05_voice_note(fm05_voice *v)
{
    if (!v->rng) v->rng = 0x9E3779B9u;
    v->drift = v->drift_to = v->age = v->blk = 0;
    v->seed = 0; v->clock = 0;
    v->syl_t = v->syl_len = v->off_from = v->off_to = v->cons = v->kind = v->released = 0;
    v->show_closure = 0;
}
static inline void fm05_voice_reset(fm05_voice *v)   /* everything, for tests */
{
    uint32_t rng = v->rng;
    uint8_t *p = (uint8_t *)v;
    for (unsigned i = 0; i < sizeof *v; i++) p[i] = 0;
    v->rng = rng;
    fm05_voice_note(v);
}

/* vowel15, body15: 0..32767 along the blue path and green bodies; breath15, vib15: 0..32767; bright15: the note's
 * velocity, 0..32767. Green runs half a body past each end (bigger than the man, smaller than the child),
 * extrapolating the table. */
static void fm05_knobs_make(fm05_knobs *k, int32_t vowel15, int32_t body15, int32_t breath15, int32_t vib15, int32_t bright15)
{
    int32_t vp = vowel15 * (FM_VOWELS - 1), bp = body15 * FM_BODIES - 16384;   /* Q15 positions; bp -0.5 .. 2.5 */
    int32_t vi = vp >> 15, vf = vp & 32767, bi = bp >> 15;
    if (vi >= FM_VOWELS - 1) { vi = FM_VOWELS - 2; vf = 32767; }
    if (bi < 0) bi = 0;
    if (bi > FM_BODIES - 2) bi = FM_BODIES - 2;
    int32_t bf = bp - (bi << 15);                                              /* below 0 or above 1: extrapolate */
    for (int f = 0; f < FM_FORMANTS; f++) {
        int32_t a = fm_formants[bi][vi][f], b = fm_formants[bi][vi + 1][f];
        int32_t c = fm_formants[bi + 1][vi][f], d = fm_formants[bi + 1][vi + 1][f];
        int32_t ab = (a << 8) + (((b - a) * vf) >> 7), cd = (c << 8) + (((d - c) * vf) >> 7);   /* Hz << 8 */
        k->hz[f] = ab + ((((cd - ab) >> 4) * bf) >> 11);
    }
    {                                                                          /* the level table, the same mix */
        int32_t a = fm05_levels[bi][vi], b = fm05_levels[bi][vi + 1], c = fm05_levels[bi + 1][vi], d = fm05_levels[bi + 1][vi + 1];
        int32_t ab = a + (((b - a) * vf) >> 15), cd = c + (((d - c) * vf) >> 15);
        int32_t l = ab + (((cd - ab) * bf) >> 15);
        k->level = l < 1024 ? 1024 : (l > 32767 ? 32767 : l);
    }
    int32_t bw = 32768 + ((bp * 15) / 100);                                    /* x0.93 (giant) .. x1.38 (tiny) */
    k->bw = bw < 26214 ? 26214 : bw;
    k->breath = breath15;
    k->vib = vib15;
    k->bright = bright15;
}

/* Chamberlin coefficient f = 2 sin(pi F / fs), Q15, from F in Hz << 8 (a cubic: under 0.1% error up to 6 kHz) */
static inline int32_t fm05_coef_f(int32_t hz8)
{
    int32_t x = ((hz8 >> 4) * 2390) >> 15;                              /* pi F / fs, Q15 */
    int32_t x3 = (((x * x) >> 15) * x) >> 15;
    return 2 * x - ((x3 * 10923) >> 15);
}

static inline uint32_t fm05_rand(uint32_t *r) { *r = *r * 1664525u + 1013904223u; return *r; }

/* Talk, once per block. Each syllable slot (a step of the tempo) may start a new syllable: it picks a vowel near
 * blue (wider with WILD), glides there, and starts with an edge: a stop ("b"/"d": the level drops away), a nasal
 * ("m"/"n": a hum), a glide ("w"/"y": the vowel swings), or nothing (vowel to vowel). WILD also makes stops more
 * likely and edges stronger, and lets some slots hold the last syllable instead (a speech-like rhythm on the grid).
 * beat = samples per beat at 44.1 kHz. After the key is let go no new syllable starts.
 * Writes the vowel and closure (Q15); returns the level (Q15). */
static inline int32_t fm05_talk(fm05_voice *v, int32_t center15, const fm05_talk_knobs *t, uint32_t inc0, int32_t beat,
                       int32_t *vowel15, int32_t *closure15)
{
    *vowel15 = center15; *closure15 = 0;
    int per2 = t->speed > 0 && t->speed < FM05_TALK_STEPS ? fm05_talk_per2beats[t->speed] : 0;
    if (!per2) { v->syl_len = 0; v->kind = FM05_SYL_VOWEL; return 32767; }
    if (beat < 5512) beat = 5512;                                         /* 30 .. 480 BPM */
    if (beat > 88200) beat = 88200;
    const int32_t slot2 = 2 * beat;                                       /* the clock counts 2 x samples */
    const int32_t wild = t->wild;
    int first = !v->seed;
    if (first) v->seed = (t->word ? (uint32_t)t->word * 0x9E3779B1u : ((inc0 >> 12) | 1u) * 2654435761u) | 1u;
    v->clock += FM05_BLOCK_OUT * per2;
    int slot = first || v->clock >= slot2;
    if (slot && !first) v->clock -= slot2;
    if (slot && !v->released) {
        uint32_t r = fm05_rand(&v->seed);
        int hold = !first && (int32_t)((r >> 8) & 0x7FFF) < (wild * 5) / 16;    /* up to 31% of slots hold */
        int32_t len = (slot2 / per2) / (2 * FM05_BLOCK_OUT);                      /* blocks in a slot */
        v->syl_len = len < 2 ? 2 : len;
        if (!hold) {
            v->off_from = first ? 0 : v->off_to;
            r = fm05_rand(&v->seed);
            int32_t spread = 4915 + ((wild * 27852) >> 15);                     /* 15% .. 100% of the strip */
            v->off_to = (((int32_t)(r >> 16) - 32768) * spread) >> 15;
            if (first) v->off_from = v->off_to;
            r = fm05_rand(&v->seed);
            int32_t u = (int32_t)((r >> 17) & 0x7FFF);                          /* pick the edge */
            int32_t p_stop = 4915 + ((wild * 11469) >> 15);                     /* 15% .. 50% */
            v->kind = u < p_stop ? FM05_SYL_STOP : u < p_stop + 8192 ? FM05_SYL_NASAL :
                      u < p_stop + 12288 ? FM05_SYL_W : u < p_stop + 16384 ? FM05_SYL_Y : FM05_SYL_VOWEL;
            v->cons = 16384 + ((wild * 16383) >> 15);                           /* edge strength 50% .. 100% */
            v->syl_t = 0;
        }
    }
    int32_t tt = v->syl_t < 0x7FFFFFF ? v->syl_t++ : v->syl_t, len = v->syl_len;
    int32_t glide = len / 2 < 25 ? len / 2 : 25;                          /* <= 36 ms */
    int32_t dip = v->kind == FM05_SYL_NASAL ? (len / 2 < 48 ? len / 2 : 48) : (len / 3 < 30 ? len / 3 : 30);
    if (dip < 1) dip = 1;
    if (glide < 1) glide = 1;
    int32_t off = tt >= glide ? v->off_to : v->off_from + (v->off_to - v->off_from) * tt / glide;
    int32_t vw = center15 + off;
    *vowel15 = vw < 0 ? 0 : (vw > 32767 ? 32767 : vw);
    if (v->kind == FM05_SYL_VOWEL || v->released) return 32767;
    int32_t shape = tt >= dip ? 0 : (dip - tt) * 32767 / dip;
    int32_t c = (v->cons * shape) >> 15;
    *closure15 = c;
    static const int16_t drop[5] = { 0, 29491, 18022, 6554, 6554 };     /* level lost at a full edge: 90% 55% 20% */
    return 32767 - ((c * drop[v->kind]) >> 15);
}

/* the edge's effect on the formants, by closure15 */
static inline void fm05_close(fm05_knobs *k, int kind, int32_t closure15)
{
    if (!closure15) return;
    int32_t f1 = k->hz[0] >> 8, f2 = k->hz[1] >> 8, c = closure15;
    switch (kind) {
    case FM05_SYL_STOP:  f1 -= (f1 * ((c * 18022) >> 15)) >> 15; f2 -= (f2 * ((c * 9830) >> 15)) >> 15; break;
    case FM05_SYL_NASAL: f1 += ((260 - f1) * c) >> 15; f2 -= (f2 * ((c * 9830) >> 15)) >> 15; break;   /* a hum near 260 Hz */
    case FM05_SYL_W:     f1 -= (f1 * ((c * 14746) >> 15)) >> 15; f2 -= (f2 * ((c * 16384) >> 15)) >> 15; break;
    case FM05_SYL_Y:     f1 -= (f1 * ((c * 14746) >> 15)) >> 15; f2 += (f2 * ((c * 11469) >> 15)) >> 15; break;
    default: return;
    }
    int32_t f3 = k->hz[2] >> 8;
    if (f2 > f3 - 200) f2 = f3 - 200;                                     /* keep the formants in order */
    if (f1 < 150) f1 = 150;
    k->hz[0] = f1 << 8; k->hz[1] = f2 << 8;
}

/* count samples into out; inc = per-sample phase increments (2^32 = one cycle); gain15 output gain, reached by the
 * end of the block from the last block's. sine = 8192-entry Q15 table. Returns the largest filter state seen. */
static int32_t fm05_render(fm05_voice *v, const fm05_knobs *k, const int32_t *inc, int count, int32_t gain15,
                         int16_t *out, const int16_t *sine)
{
    /* per block: glide the formants (a 6 ms lag, no zipper noise), then the filter coefficients */
    int32_t cf[FM_FORMANTS], cq[FM_FORMANTS];
    for (int f = 0; f < FM_FORMANTS; f++) {
        int32_t hz = v->hz[f] ? v->hz[f] + ((k->hz[f] - v->hz[f]) >> 3) : k->hz[f];
        v->hz[f] = hz;
        cf[f] = fm05_coef_f(hz);
        cq[f] = ((((int32_t)fm05_bw[f] * k->bw) >> 15) << 15) / (hz >> 8);   /* 1/Q = BW / F, Q15 */
    }
    /* per block: vibrato (orange's first half: depth, fading in; second half: faster, up to a 14 Hz warble) */
    int32_t age = v->age < FM05_VIB_RAMP ? ++v->age : FM05_VIB_RAMP;
    int32_t d2 = k->vib * 2 > 32767 ? 32767 : k->vib * 2, w2 = k->vib > 16384 ? (k->vib - 16384) * 2 : 0;
    int32_t vdepth = (((d2 * FM05_VIB_MAX) >> 15) * age) / FM05_VIB_RAMP;
    uint32_t vinc = FM05_VIB_INC + (uint32_t)(w2 * 13 + ((w2 * 12124) >> 15));
    if ((v->blk & 31) == 1) v->drift_to = (int32_t)(fm05_rand(&v->rng) >> 16) % (2 * FM05_DRIFT_MAX + 1) - FM05_DRIFT_MAX;
    v->drift += (v->drift_to - v->drift) >> 4;
    /* white: breath up to the voice's own level, and the voice down to 30% (fully right whispers) */
    const int32_t breath = k->breath, voice = 32767 - ((k->breath * 22937) >> 15);
    const int32_t tc = 8192 + ((k->bright * 16384) >> 15);               /* source low-pass: soft dark, hard brighter */

    uint32_t phase = v->phase, rng = v->rng, vib = v->vib;
    int32_t tilt = v->tilt, big = 0, g = v->gain, gstep = (gain15 - v->gain) / count;
    int32_t l0 = v->low[0], l1 = v->low[1], l2 = v->low[2], l3 = v->low[3], l4 = v->low[4];
    int32_t b0 = v->band[0], b1 = v->band[1], b2 = v->band[2], b3 = v->band[3], b4 = v->band[4];

    for (int j = 0; j < count; j++) {
        /* pitch: the note's, times (1 + vibrato + drift) */
        vib += vinc;
        int32_t dev = ((sine[vib >> 19] * vdepth) >> 15) + v->drift;     /* Q15 */
        uint32_t i = (uint32_t)inc[j];
        phase += i + (uint32_t)((int32_t)(i >> 15) * dev);

        /* source: the flow pulse's slope */
        int32_t p = (int32_t)(phase >> 17), s, open;                     /* p: 0 .. 32767 */
        if (p < 13107)      { s = (sine[(p * 5) >> 4] * (FM05_SRC_AMP * 2 / 5)) >> 15; open = 1; }
        else if (p < 18350) { s = -((sine[((p - 13107) * 25) >> 6] * FM05_SRC_AMP) >> 15); open = 1; }
        else                { s = 0; open = 0; }
        s = (s * voice) >> 15;
        int32_t noise = ((int32_t)fm05_rand(&rng) >> 19) * breath >> 13;  /* +-16384 at full white */
        s += open ? noise : noise >> 1;
        tilt += ((s - tilt) * tc) >> 15;

        /* tract: five resonators in series */
        int32_t x = tilt, h;
        h = x  - l0 - ((cq[0] * b0) >> 15); b0 += (cf[0] * h) >> 15; l0 += (cf[0] * b0) >> 15;
        h = l0 - l1 - ((cq[1] * b1) >> 15); b1 += (cf[1] * h) >> 15; l1 += (cf[1] * b1) >> 15;
        h = l1 - l2 - ((cq[2] * b2) >> 15); b2 += (cf[2] * h) >> 15; l2 += (cf[2] * b2) >> 15;
        h = l2 - l3 - ((cq[3] * b3) >> 15); b3 += (cf[3] * h) >> 15; l3 += (cf[3] * b3) >> 15;
        h = l3 - l4 - ((cq[4] * b4) >> 15); b4 += (cf[4] * h) >> 15; l4 += (cf[4] * b4) >> 15;

        int32_t a0 = b0 < 0 ? -b0 : b0, a1 = l0 < 0 ? -l0 : l0;
        if (a0 > big) big = a0;
        if (a1 > big) big = a1;
        g += gstep;
        int32_t y = (l4 * g) >> 13;
        out[j] = (int16_t)(y > 32767 ? 32767 : (y < -32767 ? -32767 : y));
    }
    v->gain = gain15;
    v->blk++;
    v->phase = phase; v->rng = rng; v->vib = vib; v->tilt = tilt;
    v->low[0] = l0; v->low[1] = l1; v->low[2] = l2; v->low[3] = l3; v->low[4] = l4;
    v->band[0] = b0; v->band[1] = b1; v->band[2] = b2; v->band[3] = b3; v->band[4] = b4;
    return big;
}
#endif
