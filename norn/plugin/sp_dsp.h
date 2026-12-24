/* Norn's speech: Plaits' speech engine (plaits/dsp/engine/speech_engine.cc with plaits/dsp/speech/: naive_speech_synth,
 * sam_speech_synth, lpc_speech_synth and lpc_speech_synth_controller, and stmlib's Svf, polyblep and Limiter; Emilie
 * Gillet, MIT; see NOTICE) in integers for the OP-1's 88.2 kHz voices. Three ways of making a voice, crossed by
 * harmonics, then words:
 *   harmonics : left sixth, from formant filters (five resonators on a buzz: "naive") to SAM (three sines restarted
 *               at every pitch period, the 1982 home-computer voice); next sixth, from SAM to LPC (a ten-stage
 *               lattice filter on a pulse or noise, the 1978 chip voice); up to 43 %, LPC alone. In those the voice
 *               holds a vowel. Right of 43 %, five banks of LPC words, a tenth of the knob each: colours, numbers,
 *               letters, the NATO alphabet, synthesizer words (sp_tables.h lists them)
 *   timbre    : the speaker: the formants' register (naive), a shift of the formants (SAM), the LPC's sample rate,
 *               2.8 to 22.6 kHz: a giant (left) to a child (right); words are also slower at the left and quicker
 *               at the right
 *   morph     : the vowel (naive: five, SAM: nine, LPC: five), or which word of the bank a key speaks
 * OUT (sp_render) is the voice; Plaits' AUX (sp_render_aux) is what goes into the filters: the buzz, pulse or noise
 * with no mouth around it.
 *
 * A key is Plaits' trigger, patched. So a key in the vowel regions starts with a blip: the naive voice drops an
 * octave for 50 ms, SAM and LPC speak a consonant (which one follows from the knobs and the note) for 50 and 25 ms,
 * then the vowel holds. In a word bank a key speaks the word morph points at, once, at the key's pitch, from its
 * start; then the voice is silent (every word ends on a silent frame) until the next key. Morph is read at the key.
 * Moving harmonics to another bank during a note leaves the word and scans: morph then runs through all of that
 * bank's frames, as Plaits does with nothing patched to TRIG, until the next key.
 *
 * Rates. Everything is worked out at 44.1 kHz, 64 samples a block, and brought up by halfway points (Plaits: 47.9
 * kHz): speech has little up there (formants to 7 kHz, the LPC is an 8 kHz design held at its own rate, its steps
 * smoothed by Plaits' BLEP, here at 44.1 kHz). norn.c's treble lift applies. Only what is heard is made: one voice,
 * or two where harmonics crosses them; for AUX only the excitations.
 *
 * Numbers: phases and increments Q32; signals Q28 (the naive voice), Q22 (the LPC's lattice: its reflection
 * coefficients Q15, each product a 32 x 16 from two 16 x 16, every stage held to +-32 where Plaits' floats are
 * free: no word goes past 4.1, and no frame past 16 with noise and pulse both at full), Q24 into the limiter. Every multiply in a loop is 16 x 16; divisions
 * are reciprocals made once a block. Changes from Plaits:
 *   1. 44.1 kHz for 47.9 kHz, every frequency and time kept: the buzz's impulse is scaled to the same area, its
 *      one-poles to the same corners;
 *   2. the naive voice's five resonators are modal's (md_dsp.h md_modes, the same poles and response as Plaits'
 *      state-variable band-pass, in Blackfin assembly on the OP-1), their coefficients made when a knob or the note's
 *      blip changes them;
 *   3. knobs and the note are read once a block (1.45 ms; Plaits: every 0.25 ms) and not ramped within it;
 *   4. an LPC frame lasts 25 ms times timbre's stretch on average, starting on a block's edge;
 *   5. the word banks are decoded to frames when the tables are generated (Plaits: into RAM when a bank is chosen),
 *      so six voices can speak from different banks;
 *   6. Plaits' prosody and speed (its FM and MORPH attenuverters, with TRIG patched) are at their centres, 0: a word
 *      is spoken on one note, the key's, at its recorded speed;
 *   7. the sines are the OP-1's table at the nearest point; the noise is a generator a voice.
 * A voice is 340 bytes; one static scratch of modal's 24 modes (576 bytes; voices render one at a time); the tables
 * (sp_tables.h and here) are 36.6 KB, 35.2 KB of them the word banks' 2,512 frames.
 * Cost, simulator packets a 128-sample block (bcore emu --count-packets; not measured on the device): the naive voice
 * 19,000 (21,500 with a knob moving); with SAM, 26,000 to 28,700; the LPC 12,000 at the centre of timbre, 22,000 at its
 * right (its rate goes with timbre); SAM with the LPC at the right of timbre, the worst, 29,600. AUX 9,000 to 22,400.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SP_DSP_H
#define SP_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "fm_dsp.h"                       /* fm_mul16, fm_mulu16, fm_sin */
#include "md_dsp.h"                       /* md_h maths, md_mode and md_modes (md_modes.S), the limiter's constants */
#include "sp_tables.h"

#define SP_BLOCK    128
#define SP_N        64                    /* samples a block at 44.1 kHz */
#define SP_BLIP     2200                  /* Plaits' blip: 199 of its blocks of 12 samples (49.9 ms), at 44.1 kHz */
#define SP_PRE      22938                 /* Plaits' out_gain -0.7: 0.7 into the limiter (Q15) */
#define SP_OUT_GAIN 26214                 /* the limiter's 0.8 */
#define SP_AUX_GAIN 26214                 /* Plaits' aux_gain, 0.8 */
#define SP_WORD_GAIN 26214                /* a word's level: Plaits' accent with nothing patched to LEVEL, 0.8 */
#define SP_NV_FMAX  1165682000u           /* the buzz's top, Plaits' 0.25 of its rate */
#define SP_SAM_FMAX 291420000u            /* SAM's top note, Plaits' 0.0625 of its rate (2,992 Hz) */
#define SP_FMIN     4096u

typedef struct { int32_t h, t, m; uint32_t inc; } sp_knobs;

typedef struct {
    /* the naive voice */
    uint32_t nph;                         /* the buzz's phase */
    int32_t nnext, nlp, nhp;              /* its BLEP carry, one-pole and last sample (Q28) */
    int32_t cs1, cs2;                     /* the 800 Hz band-pass's states (Q28) */
    int32_t nx1;                          /* the last sample into the resonators (Q28) */
    md_mode fm[5];                        /* the five resonators */
    int32_t click;                        /* samples of the blip left */
    int16_t kp, kr;                       /* morph and timbre the resonators were made for */
    uint8_t kclick, made;
    /* SAM */
    uint32_t sph, sfp[3];                 /* the note's phase, the three formants' */
    int32_t snext, slp;                   /* the pulse's BLEP carry and one-pole (Q28) */
    int32_t cons;                         /* samples of the consonant left */
    uint8_t cidx;                         /* which consonant */
    /* LPC */
    uint8_t q;                            /* the bank knob's place (Plaits' hysteresis), 0 = vowels */
    int8_t loaded;                        /* the bank last spoken from, -1 none yet */
    uint8_t trig, start;
    uint32_t lclk, lph;                   /* the LPC's sample clock; its pitch phase */
    int32_t lhold[2], lnext[2];           /* the held sample and the BLEP carry: excitation, voice (Q22) */
    int32_t lpn, lidx;                    /* the pulse's BLEP carry (Q22); the place in the pulse */
    int32_t lk[10], ls[10];               /* reflection coefficients (Q15), the lattice's states (Q22) */
    int32_t len, lep;                     /* noise and pulse energy (Q15) */
    int32_t frame, last;                  /* the word's frame to play next and its last; -1: scanning */
    int32_t rem;                          /* 1/256 samples of the frame left */
    uint32_t rng;
    /* the output */
    int32_t peak, lastp;                  /* the limiter (Q24); the last sample at 44.1 kHz (Q15 << 8) */
} sp_voice;

static inline void sp_voice_note(sp_voice *v) { v->trig = 1; }

/* harm, timbre, morph: the knobs 0 .. 32767; inc0: the note's increment at 88.2 kHz. AUX uses the same knobs. */
static inline void sp_knobs_make(sp_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    k->h = nr_clamp(harm, 0, 32767); k->t = nr_clamp(timbre, 0, 32767); k->m = nr_clamp(morph, 0, 32767);
    k->inc = inc0 > 0x7FFFFFFFu ? 0xFFFFFFFEu : inc0 << 1;               /* a 44.1 kHz sample */
}
static inline void sp_knobs_make_aux(sp_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    sp_knobs_make(k, harm, timbre, morph, inc0);
}

/* p / f (p < f) as Q15, by f's reciprocal, made once a block: no division */
typedef struct { int32_t e; uint32_t r; } sp_rcp;
static inline sp_rcp sp_rcp_make(uint32_t f)
{
    sp_rcp q;
    q.e = 0;
    while (!(f & 0x80000000u) && q.e < 31) { f <<= 1; q.e++; }
    q.r = (uint32_t)nr_recip24((int32_t)(f >> 7)) >> 9;                   /* 1 / [1, 2): 16384 .. 32768 */
    return q;
}
static inline __attribute__((always_inline)) int32_t sp_div(uint32_t p, sp_rcp q)
{
    const uint32_t t = fm_mulu16((p << q.e) >> 16, q.r) >> 15;
    return t > 32767 ? 32767 : (int32_t)t;
}
/* a x c for a Q31 constant c, and a x g for a Q15 gain g */
static inline __attribute__((always_inline)) int32_t sp_mul31(int32_t a, int32_t c) { return nr_mulhi(a, c) * 2; }
/* a 32-bit signal times a Q15 coefficient (|k| <= 32768), two 16 x 16 */
static inline __attribute__((always_inline)) int32_t sp_mulk(int32_t s, int32_t k)
{
    return fm_mul16(s >> 16, k) * 2 + (fm_mul16((int32_t)((uint32_t)(s & 0xFFFF) >> 1), k) >> 14);
}
/* the same rounded towards 0, for the lattice: its ring then dies away to a few parts in 2^22 or to nothing (the
 * output is rounded to the nearest step, so that is silence) */
static inline __attribute__((always_inline)) int32_t sp_mulk0(int32_t s, int32_t k)
{
    return sp_mulk(s, k) + (int32_t)((uint32_t)(s ^ k) >> 31);
}
/* the note in Plaits' units (a 47.9 kHz sample), Q15 */
static inline int32_t sp_f48(uint32_t inc44) { return (int32_t)(((inc44 >> 17) * 30186u) >> 15); }

/* ---- the naive voice ---- */

/* Plaits' NaiveSpeechSynth::phonemes_: [phoneme][register][formant] { semitones (33 = 55 Hz), level / 256 } */
static const uint8_t sp_nv_tab[5][5][5][2] = {
    { { { 74, 255 }, { 83, 114 }, { 97, 90 }, { 98, 90 }, { 100, 25 } },
      { { 75, 255 }, { 84, 128 }, { 100, 114 }, { 101, 101 }, { 103, 20 } },
      { { 76, 255 }, { 85, 128 }, { 100, 18 }, { 102, 16 }, { 104, 3 } },
      { { 79, 255 }, { 85, 161 }, { 101, 25 }, { 104, 4 }, { 110, 0 } },
      { { 79, 255 }, { 85, 128 }, { 101, 6 }, { 106, 25 }, { 110, 0 } } },
    { { { 67, 255 }, { 91, 64 }, { 98, 90 }, { 101, 64 }, { 102, 32 } },
      { { 67, 255 }, { 92, 51 }, { 99, 64 }, { 103, 51 }, { 105, 25 } },
      { { 69, 255 }, { 93, 51 }, { 100, 32 }, { 102, 25 }, { 103, 25 } },
      { { 67, 255 }, { 91, 16 }, { 100, 8 }, { 103, 4 }, { 110, 0 } },
      { { 65, 255 }, { 95, 25 }, { 101, 45 }, { 105, 2 }, { 110, 0 } } },
    { { { 59, 255 }, { 92, 8 }, { 99, 40 }, { 102, 20 }, { 104, 10 } },
      { { 61, 255 }, { 94, 45 }, { 101, 32 }, { 103, 25 }, { 105, 8 } },
      { { 60, 255 }, { 93, 16 }, { 101, 16 }, { 104, 4 }, { 105, 4 } },
      { { 65, 255 }, { 92, 25 }, { 100, 8 }, { 105, 4 }, { 110, 0 } },
      { { 60, 255 }, { 96, 64 }, { 101, 12 }, { 106, 12 }, { 110, 1 } } },
    { { { 67, 255 }, { 78, 72 }, { 98, 22 }, { 99, 25 }, { 101, 2 } },
      { { 67, 255 }, { 79, 80 }, { 99, 64 }, { 101, 64 }, { 102, 12 } },
      { { 68, 255 }, { 79, 80 }, { 100, 12 }, { 102, 20 }, { 103, 5 } },
      { { 69, 255 }, { 79, 90 }, { 101, 40 }, { 104, 10 }, { 110, 0 } },
      { { 69, 255 }, { 79, 72 }, { 101, 20 }, { 106, 20 }, { 110, 0 } } },
    { { { 65, 255 }, { 74, 25 }, { 98, 6 }, { 100, 10 }, { 101, 4 } },
      { { 65, 255 }, { 74, 25 }, { 100, 36 }, { 101, 51 }, { 103, 12 } },
      { { 66, 255 }, { 75, 25 }, { 100, 18 }, { 102, 8 }, { 104, 5 } },
      { { 63, 255 }, { 77, 64 }, { 99, 8 }, { 104, 2 }, { 110, 0 } },
      { { 63, 255 }, { 77, 40 }, { 100, 4 }, { 106, 2 }, { 110, 0 } } },
};

/* the five resonators for phoneme p and register r (the knobs, Q15): Plaits' band-passes at Q 20, as md_make_mode
 * makes modal's: f = 2 g sqrt(h), d = 2 g r h, the level g h a at the input */
static __attribute__((noinline)) void sp_nv_make(sp_voice *v, int32_t p, int32_t r, int click)
{
    const md_h hone = { 1 << 14, -14 }, rq = md_hnorm(53687091, -30), a0 = md_hnorm(1233612, -30);   /* 1 / 20; 55 Hz */
    p <<= 2; r <<= 2;                                                    /* x 4 (Plaits: 5 - 1.001), Q15 */
    const int pi = p >> 15, ri = r >> 15, pf = p & 32767, rf = r & 32767;
    for (int i = 0; i < 5; i++) {
        md_mode *m = &v->fm[i];
        int32_t fa[2];
        for (int c = 0; c < 2; c++) {                                    /* semitones, the level: both x 256 */
            const int32_t x00 = sp_nv_tab[pi][ri][i][c] << 8, x01 = sp_nv_tab[pi][ri + 1][i][c] << 8;
            const int32_t x10 = sp_nv_tab[pi + 1][ri][i][c] << 8, x11 = sp_nv_tab[pi + 1][ri + 1][i][c] << 8;
            const int32_t x0 = x00 + (((x01 - x00) * rf) >> 15), x1 = x10 + (((x11 - x10) * rf) >> 15);
            fa[c] = x0 + (((x1 - x0) * pf) >> 15);
        }
        md_h f = md_hmul(a0, md_hexp2(((fa[0] - 33 * 256) * 21845) >> 10));     /* 55 Hz x 2^((f - 33) / 12), Plaits' units */
        if (click && i == 0) f.e -= 1;
        const md_h g = md_hg(f), g2 = { g.m, g.e + 1 };
        const md_h den = md_hadd(hone, md_hmul(g, md_hadd(rq, g)));      /* 1 + r g + g^2 */
        const md_h h = md_hrecip(den);
        const md_h f2 = md_hmul(g2, md_hrsqrt(den)), d2 = md_hmul(md_hmul(g2, rq), h);
        const int sv = f2.e + 16, sd = 16 - (f2.e - d2.e);
        m->mf = (int16_t)f2.m; m->nmf = (int16_t)-f2.m;
        m->nd = -(sd > 16 ? 0x7FFFFFFF : sd >= 0 ? d2.m << sd : sd > -31 ? d2.m >> -sd : 0);
        m->ga = 0;
        if (fa[1] > 0) {                                                 /* level / 256, as a Q16 number */
            const md_h ga = md_hmul(md_hmul(g, h), md_hnorm(fa[1], -16));
            const int dga = f2.e - ga.e;
            m->ga = (int16_t)(dga < 0 ? 32767 : dga < 16 ? ga.m >> dga : 0);
        }
        m->sv = (int16_t)sv;
        m->on = 1;
    }
}

/* the buzz: Plaits' impulse train (a saw's sample-to-sample drop through a one-pole, x 4), n samples, Q28 */
static __attribute__((noinline)) void sp_nv_buzz(sp_voice *v, uint32_t f, int32_t *x, int n)
{
    const sp_rcp rc = sp_rcp_make(f);
    uint32_t ph = v->nph;
    int32_t next = v->nnext, lp = v->nlp, hp = v->nhp;
    for (int j = 0; j < n; j++) {
        int32_t ths = next;
        next = 0;
        ph += f;
        if (__builtin_expect(ph < f, 0)) {
            const uint32_t t = (uint32_t)sp_div(ph, rc), t1 = 32768 - t;
            ths -= (int32_t)(fm_mulu16(t, t) >> 3);                       /* 0.5 t^2 */
            next += (int32_t)(fm_mulu16(t1, t1) >> 3);
        }
        next += (int32_t)(ph >> 4);
        lp += sp_mulk(hp - ths - lp, 8788);                              /* 2,192 Hz: Plaits' 0.25 a sample */
        hp = ths;
        x[j] = sp_mulk(lp, 30186) * 4;                                  /* x 4, the impulse's area as at 47.9 kHz */
    }
    v->nph = ph; v->nnext = next; v->nlp = lp; v->nhp = hp;
}

/* Plaits' pulse_coloration_: a state-variable band-pass at 798 Hz, Q 0.5, x 4, in place; xx: its sample plus the one
 * before, for the resonators (or none) */
static __attribute__((noinline)) void sp_nv_colour(sp_voice *v, int32_t *x, int32_t *xx, int n)
{
    const int32_t g = 122206800, h = 1922456000;                         /* tan(pi 798 / 44100); 1 / (1 + 2 g + g^2), Q31 */
    int32_t s1 = v->cs1, s2 = v->cs2, x1 = v->nx1;
    for (int j = 0; j < n; j++) {
        const int32_t hpv = sp_mul31(x[j] - 2 * s1 - sp_mul31(s1, g) - s2, h);
        const int32_t gh = sp_mul31(hpv, g), bp = gh + s1;
        s1 = gh + bp;
        const int32_t gb = sp_mul31(bp, g);
        s2 = gb + gb + s2;
        const int32_t y = bp * 4;
        x[j] = y;
        if (xx) xx[j] = y + x1;
        x1 = y;
    }
    v->cs1 = s1; v->cs2 = s2; v->nx1 = x1;
}

static md_mode sp_md[MD_MODES];           /* md_modes' bank: the five resonators go in and out; the rest stay off */

/* a block of the naive voice into a (Q24): the resonators, or for AUX the buzz that feeds them */
static inline void sp_naive(sp_voice *v, const sp_knobs *k, int trig, int32_t *a, const int aux)
{
    if (trig) v->click = SP_BLIP;
    const int nc = v->click < SP_N ? v->click : SP_N, click = nc > SP_N / 2;
    v->click -= nc;
    const uint32_t f = k->inc < SP_FMIN ? SP_FMIN : k->inc > SP_NV_FMAX ? SP_NV_FMAX : k->inc;
    int32_t x[SP_N], xx[SP_N];
    /* the blip ends to the sample (the buzz's phase against SAM's is heard where harmonics crosses the two) */
    if (nc) sp_nv_buzz(v, f >> 1 < SP_FMIN ? SP_FMIN : f >> 1, x, nc);
    if (nc < SP_N) sp_nv_buzz(v, f, x + nc, SP_N - nc);
    sp_nv_colour(v, x, aux ? 0 : xx, SP_N);
    if (aux) {
        for (int j = 0; j < SP_N; j++) a[j] = x[j] >> 4;
        return;
    }
    if (!v->made || k->m != v->kp || k->t != v->kr || click != v->kclick) {
        sp_nv_make(v, k->m, k->t, click);
        v->made = 1; v->kp = (int16_t)k->m; v->kr = (int16_t)k->t; v->kclick = (uint8_t)click;
    }
    for (int j = 0; j < SP_N; j++) x[j] = 0;
    for (int i = 0; i < 5; i++) sp_md[i] = v->fm[i];
    md_modes(sp_md, xx, x, SP_N);
    for (int i = 0; i < 5; i++) { v->fm[i].bp = sp_md[i].bp; v->fm[i].lp = sp_md[i].lp; }
    for (int j = 0; j < SP_N; j++) a[j] = x[j] >> 4;
}

/* ---- SAM ---- */

/* Plaits' SAMSpeechSynth::phonemes_: nine vowels, eight consonants and a guard, three formants each { frequency / 8
 * Hz, level (an index into sp_sam_amp) }; and its formant_amplitude_lut (Q15) */
static const uint8_t sp_sam_tab[18][3][2] = {
    { { 60, 15 }, { 90, 13 }, { 200, 1 } }, { { 40, 13 }, { 114, 12 }, { 139, 6 } }, { { 33, 14 }, { 155, 12 }, { 209, 7 } },
    { { 22, 13 }, { 189, 10 }, { 247, 8 } }, { { 51, 15 }, { 99, 12 }, { 195, 1 } }, { { 29, 13 }, { 65, 8 }, { 180, 0 } },
    { { 13, 12 }, { 103, 3 }, { 182, 0 } }, { { 20, 15 }, { 114, 3 }, { 213, 0 } }, { { 13, 7 }, { 164, 3 }, { 222, 14 } },
    { { 13, 9 }, { 121, 9 }, { 254, 0 } }, { { 40, 12 }, { 112, 10 }, { 114, 5 } }, { { 24, 13 }, { 54, 8 }, { 157, 0 } },
    { { 33, 14 }, { 155, 12 }, { 166, 7 } }, { { 36, 14 }, { 83, 8 }, { 249, 1 } }, { { 40, 14 }, { 114, 12 }, { 139, 6 } },
    { { 13, 5 }, { 58, 5 }, { 182, 5 } }, { { 13, 7 }, { 164, 10 }, { 222, 14 } }, { { 13, 7 }, { 164, 10 }, { 222, 14 } },
};
static const int16_t sp_sam_amp[16] = { 1024, 1231, 1480, 1778, 2138, 2570, 3089, 3713, 4463, 5364, 6448, 7750, 9316,
                                        11198, 13460, 16179 };

/* the pitch pulse: the note's phase, its resets (at sample rj, a fraction rt of a sample before it; -> how many),
 * the excitation (a saw less its own low-pass, Q24) and 1 - phase (Q15) */
static __attribute__((noinline)) int sp_sam_pulse(sp_voice *v, uint32_t f, int32_t *exc, int16_t *env, uint8_t *rj,
                                                  int16_t *rt, int n)
{
    const sp_rcp rc = sp_rcp_make(f);
    const int32_t c = f >> 13 > 32767 ? 32767 : (int32_t)(f >> 13);      /* min(16 f, 1) */
    uint32_t ph = v->sph;
    int32_t next = v->snext, lp = v->slp;
    int nr = 0;
    for (int j = 0; j < n; j++) {
        int32_t ths = next;
        next = 0;
        ph += f;
        if (__builtin_expect(ph < f, 0)) {
            const uint32_t t = (uint32_t)sp_div(ph, rc), t1 = 32768 - t;
            if (nr < 8) { rj[nr] = (uint8_t)j; rt[nr++] = (int16_t)t; }
            ths -= (int32_t)(fm_mulu16(t, t) >> 3);
            next += (int32_t)(fm_mulu16(t1, t1) >> 3);
        }
        next += (int32_t)(ph >> 4);
        const int32_t d = ths - (1 << 27) - lp;
        lp += sp_mulk(d, c);
        exc[j] = d >> 4;
        env[j] = (int16_t)((~ph) >> 17);
    }
    v->sph = ph; v->snext = next; v->slp = lp;
    return nr;
}

/* one formant: a sine restarted at each reset, added into acc (Q30) */
static __attribute__((noinline)) uint32_t sp_sam_formant(uint32_t p, uint32_t ff, int32_t amp, const uint8_t *rj,
                                                         const int16_t *rt, int nr, int32_t *acc, int n,
                                                         const int16_t *tab)
{
    int j = 0;
    for (int r = 0; r <= nr; r++) {
        const int end = r < nr ? rj[r] : n;
        for (; j < end; j++) {
            p += ff;
            acc[j] += fm_mul16(fm_sin(tab, p), amp);
        }
        if (r < nr) p = fm_mulu16(ff >> 15, (uint32_t)rt[r]) - ff;       /* the reset's sample starts t ff in */
    }
    return p;
}

/* a block of SAM into b (Q24), or for AUX its excitation */
static inline void sp_sam(sp_voice *v, const sp_knobs *k, int trig, int32_t *b, const int16_t *tab, const int aux)
{
    const uint32_t f = k->inc < SP_FMIN ? SP_FMIN : k->inc > SP_SAM_FMAX ? SP_SAM_FMAX : k->inc;
    if (trig) {
        v->cons = SP_BLIP + SP_N;
        v->cidx = (uint8_t)((((k->m + 3 * sp_f48(f) + 7 * k->t) * 8) >> 15) & 7);
    }
    v->cons -= v->cons < SP_N ? v->cons : SP_N;
    int16_t env[SP_N], rt[8];
    uint8_t rj[8];
    const int nr = sp_sam_pulse(v, f, b, env, rj, rt, SP_N);
    if (aux) return;
    /* the phoneme: the consonant, or the vowel x 8 (Plaits: 9 - 1.0001), Q15 */
    const int32_t p = v->cons ? (v->cidx + 9) << 15 : k->m << 3;
    const int pi = p >> 15, pf = p & 32767;
    const int32_t shift = 8192 + ((k->t * 5) >> 3);                      /* 1 + 2.5 timbre, Q13 */
    int32_t acc[SP_N];
    for (int j = 0; j < SP_N; j++) acc[j] = 0;
    for (int i = 0; i < 3; i++) {
        const int32_t f1 = sp_sam_tab[pi][i][0] << 8, f2 = sp_sam_tab[pi + 1][i][0] << 8;
        const int32_t a1 = sp_sam_amp[sp_sam_tab[pi][i][1]], a2 = sp_sam_amp[sp_sam_tab[pi + 1][i][1]];
        const int32_t fq = ((f1 + (((f2 - f1) * pf) >> 15)) >> 4) * shift;          /* x 8 Hz, Q17 */
        /* 8 Hz as Plaits' 48,000ths of its real 47,872 a second, in 44.1 kHz increments, / 2^17: 0.3705 x 2^4 */
        const uint32_t ff = (uint32_t)nr_mulhi(fq, 1591402000) << 4;
        v->sfp[i] = sp_sam_formant(v->sfp[i], ff, a1 + (((a2 - a1) * pf) >> 15), rj, rt, nr, acc, SP_N, tab);
    }
    for (int j = 0; j < SP_N; j++) b[j] = fm_mul16(acc[j] >> 16, env[j]) >> 5;
}

/* ---- LPC ---- */

/* the frames between pos and pos + 1 (blend Q15, 0: frame pos alone) become the lattice's coefficients and energies */
static inline void sp_lpc_frame(sp_voice *v, const sp_frame *f, int pos, int32_t blend)
{
    const sp_frame *a = &f[pos], *b = blend ? &f[pos + 1] : a;
    const int32_t ea = a->energy << 7, eb = b->energy << 7;
    const int32_t na = a->period ? 0 : ea, nb = b->period ? 0 : eb, pa = a->period ? ea : 0, pb = b->period ? eb : 0;
    v->len = na + (((nb - na) * blend) >> 15);
    v->lep = pa + (((pb - pa) * blend) >> 15);
    v->lk[0] = a->k0 + (((b->k0 - a->k0) * blend) >> 15);
    v->lk[1] = a->k1 + (((b->k1 - a->k1) * blend) >> 15);
    for (int i = 0; i < 8; i++) v->lk[i + 2] = a->k[i] * 256 + (((b->k[i] - a->k[i]) * 256 * blend) >> 15);
}

#ifdef SP_STATS                           /* test/sp_test.c: the largest value any stage of the lattice has held */
static int32_t sp_stat_peak;
#define SP_STAT(x) do { const int32_t sx_ = (x) < 0 ? -(x) : (x); if (sx_ > sp_stat_peak) sp_stat_peak = sx_; } while (0)
#else
#define SP_STAT(x) ((void)0)
#endif

/* one sample of Plaits' LPCSpeechSynth at its own rate: -> v->lhold[0] the excitation, [1] the voice (Q22). f: the
 * pitch's increment a sample. */
static __attribute__((noinline)) void sp_lpc_tick(sp_voice *v, uint32_t f, sp_rcp rc)
{
    int32_t ths = v->lpn, next = 0, idx = v->lidx;
    const int32_t pe = v->lep;
    v->lph += f;
    if (v->lph < f) {                                                    /* a new pitch period */
        const uint32_t t = (uint32_t)sp_div(v->lph, rc), t1 = 32768 - t;
        const int rs = (int)(t >> 10);
        if (idx < SP_PULSE_SIZE) {                                       /* the last pulse is cut short: smooth the cut */
            idx -= rs;
            const int32_t disc = sp_pulse[idx < 0 ? 0 : idx] * pe;       /* / 128 x energy, Q22 */
            ths -= sp_mulk(disc, (int32_t)(fm_mulu16(t, t) >> 16));
            next += sp_mulk(disc, (int32_t)(fm_mulu16(t1, t1) >> 16));
        }
        idx = rs;
    }
    int32_t e = (int32_t)nr_rand(&v->rng) < 0 ? -(v->len * 128) : v->len * 128;
    if (idx < SP_PULSE_SIZE) {
        next += sp_pulse[idx] * pe;
        idx += 32;
    }
    v->lpn = next; v->lidx = idx;
    e += ths;
    e += e >> 1;                                                         /* x 1.5 */
    v->lhold[0] = e;
    const int32_t *k = v->lk;
    int32_t *s = v->ls, ee[10];
    for (int i = 9; i >= 0; i--) {
        e = nr_clamp(e - sp_mulk0(s[i], k[i]), -(1 << 27), 1 << 27);
        ee[i] = e;
        SP_STAT(e);
    }
    ee[0] = nr_clamp(ee[0], -(2 << 22), 2 << 22);
    for (int i = 9; i >= 1; i--) {
        s[i] = s[i - 1] + sp_mulk0(ee[i - 1], k[i - 1]);                  /* within +-290: every e is within 32 */
        SP_STAT(s[i]);
    }
    s[0] = ee[0];
    v->lhold[1] = ee[0];
}

/* a block of the LPC voice into a (Q24): bank -1 the vowels, else a word bank; for AUX its excitation */
static inline void sp_lpc(sp_voice *v, const sp_knobs *k, int trig, int bank, int32_t *a, const int aux)
{
    /* timbre: the LPC's rate, 7,979 Hz x 2^(3 (timbre - 0.5)), as its clock a 44.1 kHz sample; the pitch a sample of
     * it; a frame's length, 25.07 ms x 2^(-45 (timbre - 0.4 or 0.6) / 12) outside 0.4 .. 0.6, in 1/256 samples */
    const uint32_t clk = (uint32_t)(((uint64_t)2197870000u * (uint32_t)nr_exp2n((32768 - k->t) * 6)) >> 30);
    const uint32_t fy = (uint32_t)(((uint64_t)k->inc * (uint32_t)nr_exp2n(k->t * 6)) >> 30);
    const uint32_t fl = fy >= 137700000u ? 0x80000000u : (fy >> 8) * 3991;                 /* x 5.5125 x 2^1.5 */
    const uint32_t f = fl < 256 ? 256 : fl;                                                /* held to half its rate */
    const int32_t st = k->t < 13107 ? (13107 - k->t) * 45 : k->t > 19661 ? -(k->t - 19661) * 45 : 0;   /* semitones Q15 */
    const int32_t len = (int32_t)(((uint64_t)800394 * (uint32_t)nr_exp2n(98304 - (((st >> 4) * 10923) >> 12))) >> 30);
    const sp_rcp rcf = sp_rcp_make(f), rcc = sp_rcp_make(clk);
    if (bank >= 0 && bank != v->loaded) { v->loaded = (int8_t)bank; v->frame = v->last = -1; }
    const sp_bank *wb = bank < 0 ? 0 : &sp_banks[bank];
    const int nf = wb ? wb->frames : 5;
    const sp_frame *frames = wb ? &sp_frames[wb->first] : sp_phonemes;
    if (trig) {
        if (!wb) {                                                       /* a consonant, for one frame */
            int c = ((k->m + 3 * k->t + 7 * sp_f48(k->inc)) * 8) >> 15;
            while (c >= 10) c -= 10;
            v->frame = 5 + c;
            v->last = v->frame + 1;
        } else {
            int w = (k->m * wb->words) >> 15;
            if (w >= wb->words) w = wb->words - 1;
            v->frame = sp_word_start[wb->starts + w];
            v->last = sp_word_start[wb->starts + w + 1] - 1;
        }
        v->rem = 0;
    }
    if (v->frame == -1 && v->rem <= 0) {                                  /* scanning: morph is the place */
        const uint32_t pos = ((uint32_t)k->m * (uint32_t)(nf * 128 - 129)) >> 15;   /* x (frames - 1.0001), Q7 */
        sp_lpc_frame(v, frames, (int)(pos >> 7), (int32_t)(pos & 127) << 8);
        v->rem = 0;
    } else {
        if (v->rem <= 0) {
            sp_lpc_frame(v, frames, v->frame, 0);
            v->rem += len;
            if (++v->frame >= v->last) v->frame = wb ? v->last : -1;
        }
        v->rem -= SP_N << 8;
        if (v->frame == -1 && v->rem < 0) v->rem = 0;
    }
    const int32_t g = wb ? SP_WORD_GAIN : 32767;
    const int c = aux ? 0 : 1;
    uint32_t ck = v->lclk;
    int32_t next = v->lnext[c], hold = v->lhold[c];
    for (int j = 0; j < SP_N; j++) {
        int32_t ths = next;
        next = 0;
        ck += clk;
        if (ck < clk) {
            const uint32_t t = (uint32_t)sp_div(ck, rcc), t1 = 32768 - t;
            sp_lpc_tick(v, f, rcf);
            const int32_t disc = v->lhold[c] - hold;
            ths += sp_mulk(disc, (int32_t)(fm_mulu16(t, t) >> 16));       /* 0.5 t^2 */
            next -= sp_mulk(disc, (int32_t)(fm_mulu16(t1, t1) >> 16));
            hold = v->lhold[c];
        }
        next += hold;
        a[j] = sp_mulk(ths, g) * 4;
    }
    v->lclk = ck; v->lnext[c] = next;
}

/* ---- the engine ---- */

/* the 64 samples a (Q24) through Plaits' limiter (0.7 in, then 0.8) or, for AUX, x 0.8 and clipped, then up to 88.2
 * kHz by halfway points */
static inline void sp_out(sp_voice *v, const int32_t *a, int32_t gain, int16_t *out, const int aux)
{
    int32_t peak = v->peak, last = v->lastp;
    if (aux) {
        const int32_t gq = ((gain * SP_AUX_GAIN) >> 15) << 16;
        for (int j = 0; j < SP_N; j++) {
            const int32_t p = nr_mulhi(nr_clamp(a[j], -(5 << 22), 5 << 22), gq);            /* Q15 << 8 */
            out[2 * j] = (int16_t)nr_clamp((last + p + 256) >> 9, -32768, 32767);
            out[2 * j + 1] = (int16_t)nr_clamp((p + 128) >> 8, -32768, 32767);
            last = p;
        }
    } else {
        const int32_t og = (gain * SP_OUT_GAIN) >> 15;
        for (int j = 0; j < SP_N; j++) {
            const int32_t y = sp_mulk(nr_clamp(a[j], -(60 << 24), 60 << 24), SP_PRE);
            const int32_t m = y < 0 ? -y : y, e = m - peak;
            peak += nr_mulhi(e, e > 0 ? MD_LIM_ATT << 2 : MD_LIM_REL << 2);
            int32_t gq = og << 16;
            if (peak > 1 << 24) {                                                           /* peak = X 2^(6 - s) */
                const int s = __builtin_clrsb(peak), x = peak << s;                         /* X in [1, 2), Q30 */
                const int32_t i = (x >> 24) - 64, fr = (x >> 16) & 255;
                const int32_t r = md_hrecip_tab[i] - (((md_hrecip_tab[i] - md_hrecip_tab[i + 1]) * fr) >> 8);
                gq = (og * r) >> (6 - s);
            }
            const int32_t p = nr_mulhi(y, gq);
            out[2 * j] = (int16_t)nr_clamp((last + p + 256) >> 9, -32768, 32767);
            out[2 * j + 1] = (int16_t)nr_clamp((p + 128) >> 8, -32768, 32767);
            last = p;
        }
    }
    v->peak = peak; v->lastp = last;
}

static inline __attribute__((always_inline)) void sp_render_(sp_voice *v, const sp_knobs *k, int32_t gain, int16_t *out,
                                                             const int16_t *tab, const int aux)
{
    if (!v->start) {
        v->start = 1;
        v->nph = 0x80000000u; v->loaded = -1; v->frame = v->last = -1; v->peak = 1 << 23;
        v->lidx = SP_PULSE_SIZE;
        if (!v->rng) v->rng = 0x9E3779B9u ^ (uint32_t)(uintptr_t)v;
    }
    const int trig = v->trig;
    v->trig = 0;
    const int32_t group = k->h * 6;                                      /* Q15: 0 .. 6 */
    int32_t a[SP_N];
    if (group <= 2 << 15) {
        uint32_t blend = (uint32_t)(group <= 1 << 15 ? group : (2 << 15) - group);
        for (int i = 0; i < 2; i++) blend = (((blend * blend) >> 15) * (98304u - 2 * blend)) >> 15;
        if (blend < 32768) {
            if (group <= 1 << 15) sp_naive(v, k, trig, a, aux);
            else sp_lpc(v, k, trig, -1, a, aux);
        }
        if (blend) {
            int32_t b[SP_N];
            sp_sam(v, k, trig, b, tab, aux);
            if (blend >= 32768) for (int j = 0; j < SP_N; j++) a[j] = b[j];
            else for (int j = 0; j < SP_N; j++) a[j] += sp_mulk(b[j] - a[j], (int32_t)blend);
        }
    } else {
        /* the bank: Plaits' quantizer, six places with hysteresis 0.1 over (group - 2) x 0.275; 0 is the vowels */
        const int32_t val = ((k->h * 40550) >> 12) - 124518;             /* 9.9 harmonics - 3.8, Q15 */
        const int32_t n = val + (val > v->q << 15 ? -3277 : 3277) + 16384;
        v->q = (uint8_t)(n < 0 ? 0 : n >> 15 > 5 ? 5 : n >> 15);
        sp_lpc(v, k, trig, v->q - 1, a, aux);
    }
    sp_out(v, a, gain, out, aux);
}

/* n samples (SP_BLOCK), gain Q15; tab: the quarter sine (op1_sin_tab() in a render; fm_sine_q on a host) */
static inline void sp_render(sp_voice *v, const sp_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    (void)n;
    sp_render_(v, k, gain, out, tab, 0);
}
/* Plaits' AUX: the excitation of whichever voices are on */
static inline void sp_render_aux(sp_voice *v, const sp_knobs *k, int n, int32_t gain, int16_t *out, const int16_t *tab)
{
    (void)n;
    sp_render_(v, k, gain, out, tab, 1);
}

#endif
