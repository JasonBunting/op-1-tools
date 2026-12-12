/* Norn's chiptune: Plaits' chiptune engine (plaits/dsp/engine2/chiptune_engine.cc with
 * plaits/dsp/oscillator/super_square_oscillator.h, nes_triangle_oscillator.h, plaits/dsp/engine2/arpeggiator.h,
 * plaits/dsp/chords/chord_bank.cc and stmlib's polyblep.h; Emilie Gillet, MIT; see NOTICE) in integers for the OP-1's
 * 88.2 kHz voices. OUT (ct_render): a square wave hard-synced to the note, the chip sound whose tone sweeps like a
 * pulse width. Plaits' AUX (ct_render_aux): the NES console's triangle, drawn in 32 steps, an octave below.
 *
 * Which of Plaits' two behaviours this is. On the module the engine plays a whole chord at once (five squares) while
 * nothing is patched into TRIG, and with TRIG patched it plays ONE square and each trigger steps an arpeggiator
 * through the chord. Here every key press is a trigger, so this is the second: each new note is the next note of the
 * chosen chord, built on the key pressed. Hold or repeat one key (or let a sequencer do it) and it walks the chord;
 * with the chord knob fully left (and the pattern's range at one octave) every key plays its own pitch, a plain chip
 * voice. One arpeggiator is shared by all six voices, as the module has one: notes take their turn in the order they
 * are pressed, whichever key. The chord-at-once behaviour is not built: five squares a voice is about five times this
 * model's cost (some 40,000 to 65,000 simulator packets a block against a voice's 31,000), so it would need a voice
 * cap of about three; it could go on a later page-2 switch.
 * Cost on the simulator (bcore, packets a 128-sample block): OUT 7,900 .. 9,600 with morph still, 13,500 while it
 * jumps every block; AUX 8,500 .. 13,600. Six voices fit.
 *   harmonics : the chord, eleven of them, read when a note starts: octave (left: no arpeggio), fifth, sus4, minor,
 *               m7, m9, m11, 6/9, M9, M7, major (right)
 *   timbre    : the arpeggio's pattern, twelve, read when a note starts: up, down, up-and-down, random, each over
 *               one, two or four octaves (left to right: up 1, up 2, up 4, down 1, ... random 4)
 *   morph     : the square's tone: the synced square's own pitch from half the note's (left: hollow, an octave of
 *               "width") through the note's (centre: a plain square) up to 4.9 times it (right: bright, vocal)
 * AUX: harmonics and timbre as on OUT (the triangle follows the arpeggio's octave, not its chord notes); morph does
 * nothing.
 *
 * Numbers: phases and frequencies Q30 (1.0 = 2^30), BLEP times and gains Q15. OUT's signal is Q15 with 1.0 = 32768
 * (the square is 0 or 1 before it is centred; BLEPs carry it to about -0.2 .. 1.2, far inside 32 bits). AUX's is in
 * triangle steps, Q20 (16 steps = 2^24; BLEPs add under one step). Changes from Plaits:
 *   1. one behaviour of its two (above), and a key press is the trigger;
 *   2. 88.2 kHz, every frequency kept in hertz: the oscillators' top (Plaits' kMaxFrequency, 11,968 Hz) and the
 *      triangle's fade from 32 steps to a plain triangle (748 .. 1,496 Hz) are Plaits';
 *   3. the pitch of a new note starts at once (Plaits glides to it over its 12-sample block, 0.25 ms); morph is
 *      worked out once a block and ramped linearly across it, as Plaits does over its block;
 *   4. the chord and the pattern are read off their knobs by plain thresholds (Plaits adds a little hysteresis, which
 *      needs a knob that is being turned; here they are read once a note);
 *   5. a BLEP's time is a multiply by the frequency's reciprocal, made once a block (va_dsp.h's va_rcp; it divides
 *      only while the pitch moves more than 3 % in a block);
 *   6. Plaits' own decay envelope for this model (set from a hidden amount on the module, off by default) is left
 *      out: the OP-1's envelope shapes the note;
 *   7. the random pattern gives up after 16 tries at a note that differs from the last (Plaits loops until one does)
 *      and then repeats the note: bounded work in the audio callback.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef CT_DSP_H
#define CT_DSP_H
#include <stdint.h>
#include "nr_math.h"
#include "va_dsp.h"                        /* VA_ONE, VA_FMAX, VA_PWK, the BLEPs and va_rcp / va_fr */
#include "ct_tables.h"

#define CT_BLOCK    128
#define CT_HALF     (VA_ONE / 2)
#define CT_OUT_GAIN 16384                  /* Plaits' out_gain for this model, 0.5 (Q15) */
#define CT_AUX_GAIN 16384                  /* and its aux_gain, 0.5 */
#define CT_PATTERNS 12
#define CT_STEP_K   17895697               /* a Q20 step count -> Q15: x 4 / 30 / 32 (Q32) */
enum { CT_UP, CT_DOWN, CT_UP_DOWN, CT_RANDOM };

typedef struct {
    int32_t mp, sp, next;                  /* OUT: the note's phase, the synced square's, the BLEP's tail */
    int32_t fm, fs;                        /* last block's frequencies of the two */
    int32_t ph, anext, af, afade;          /* AUX: the triangle's phase, BLEP tail, last frequency and fade (Q15) */
    uint32_t ratio;                        /* this note's place in the chord: its ratio to the key (Q16) */
    uint8_t oct, high, start, trig;        /* its octave above the key; the square is high; first block; a new note */
    uint8_t step, desc;                    /* AUX: the triangle's step (0 .. 31) and its half */
} ct_voice;

typedef struct {
    uint32_t f0;                           /* the key's frequency (Q30, not held to the top) */
    int32_t mult;                          /* the synced square's pitch as a ratio of the note's (Q16) */
    uint8_t chord, pattern;
} ct_knobs;

/* a x g >> 15 for a Q15 factor g of either sign (nr_mulq15 without its shifts of negative numbers) */
static inline int32_t ct_mq(int32_t a, int32_t g) { return nr_mulhi(a, g * 65536) * 2; }

/* the arpeggiator: one for every voice, as the module has one (state only the audio callback touches) */
static struct { uint32_t rng; int8_t note, oct; uint8_t down; } ct_arp;

static inline void ct_voice_note(ct_voice *v) { v->trig = 1; }   /* the oscillators run on, as in Plaits */

static inline void ct_knobs_make(ct_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    harm = nr_clamp(harm, 0, 32767); timbre = nr_clamp(timbre, 0, 32767); morph = nr_clamp(morph, 0, 32767);
    k->f0 = inc0 >> 2;
    const int c = (harm * 2872) >> 23;                                   /* harmonics x 1.02 x 11 */
    k->chord = (uint8_t)(c > CT_CHORDS - 1 ? CT_CHORDS - 1 : c);
    const int p = (timbre * CT_PATTERNS) >> 15;
    k->pattern = (uint8_t)(p > CT_PATTERNS - 1 ? CT_PATTERNS - 1 : p);
    const int32_t s = (morph * 32604) >> 15;                             /* shape: morph x 0.995, Q15 */
    if (s < 16384) k->mult = 33423 + ((s * 64225) >> 15);                /* 0.51 + 0.98 s */
    else { const int32_t d = s - 16384; k->mult = 65536 + ((d * d) >> 10); }   /* 1 + 16 (s - 0.5)^2 */
}

/* Plaits' Arpeggiator::Clock: the next note of n, over range octaves */
static inline void ct_arp_clock(int n, int mode, int range)
{
    if (n == 1 && range == 1) { ct_arp.note = ct_arp.oct = 0; return; }
    if (mode == CT_RANDOM) {
        for (int tries = 0; tries < 16; tries++) {
            const uint32_t w = nr_rand(&ct_arp.rng);
            const int o = (int)((w >> 4) & (uint32_t)(range - 1));       /* range is 1, 2 or 4 */
            const uint32_t x = w >> 20;                                  /* 12 bits */
            const int nt = (int)(n == 3 ? x - 3 * ((x * 43691) >> 17) : x & (uint32_t)(n - 1));   /* x mod n */
            if (o != ct_arp.oct || nt != ct_arp.note) { ct_arp.oct = (int8_t)o; ct_arp.note = (int8_t)nt; return; }
        }
        return;
    }
    if (mode == CT_UP) ct_arp.down = 0;
    if (mode == CT_DOWN) ct_arp.down = 1;
    int dir = ct_arp.down ? -1 : 1, note = ct_arp.note + dir, oct = ct_arp.oct;
    for (int pass = 0; pass < 4; pass++) {                               /* Plaits' loop runs at most twice */
        int done = 1;
        if (note >= n || note < 0) { oct += dir; note = dir > 0 ? 0 : n - 1; }
        if (oct >= range || oct < 0) {
            oct = dir > 0 ? 0 : range - 1;
            if (mode == CT_UP_DOWN) {
                dir = -dir;
                note = dir > 0 ? 1 : n - 2;
                oct = dir > 0 ? 0 : range - 1;
                done = 0;
            }
        }
        if (done) break;
    }
    ct_arp.down = dir < 0;
    ct_arp.note = (int8_t)nr_clamp(note, 0, 3);
    ct_arp.oct = (int8_t)nr_clamp(oct, 0, 3);
}

/* a new note: the chord and pattern as the knobs stand, one step of the arpeggiator, and this voice's place in it */
static inline void ct_trigger(ct_voice *v, const ct_knobs *k)
{
    const int mode = (k->pattern * 11) >> 5;                             /* pattern / 3 */
    ct_arp_clock(ct_chord_notes[k->chord], mode, 1 << (k->pattern - 3 * mode));
    v->ratio = ct_chord_ratio[k->chord][ct_arp.note & 3];
    v->oct = (uint8_t)ct_arp.oct;
    v->trig = 0;
}

/* n samples (n = CT_BLOCK), gain Q15 (out_gain applied too) */
static inline void ct_render(ct_voice *v, const ct_knobs *k, int n, int32_t gain, int16_t *out)
{
    const int fresh = v->trig || !v->start;
    if (v->trig || !v->ratio) ct_trigger(v, k);
    /* the note: the key x its chord ratio x its octave; the synced square: that x mult. Each held to Plaits' top. */
    const uint64_t fu = (((uint64_t)k->f0 * v->ratio) >> 16) << v->oct, su = (fu * (uint32_t)k->mult) >> 16;
    const int32_t fmt = fu > VA_FMAX ? VA_FMAX : (int32_t)fu, fst = su > VA_FMAX ? VA_FMAX : (int32_t)su;
    if (fresh) { v->start = 1; v->fm = fmt; v->fs = fst; }               /* no glide into a note */
    const int sh = 7;
    const int32_t dfm = (fmt - v->fm) >> sh, dfs = (fst - v->fs) >> sh;
    const va_rc cm = va_rcp(fmt, v->fm), cs = va_rcp(fst, v->fs);
    int32_t fm = v->fm, fs = v->fs, mp = v->mp, sp = v->sp, nxt = v->next;
    int high = v->high;
    const int32_t og = (gain * CT_OUT_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        fm += dfm; fs += dfs;
        int32_t ts = nxt, nx = 0, rt = 0;
        int reset = 0, during = 0;
        mp += fm;
        if (mp >= VA_ONE) {                                  /* the note's cycle restarts the square (sync) */
            mp -= VA_ONE;
            rt = va_fr(mp, fm, cm);
            int32_t at = sp + ct_mq(fs, va_g(32768 - rt));
            reset = 1;
            if (at >= VA_ONE) { at -= VA_ONE; during = 1; }
            if (!high && at >= CT_HALF) during = 1;
            if (at >= CT_HALF) { ts -= va_tb(rt); nx -= va_nb(rt); }     /* it was high: the drop to 0 */
        }
        sp += fs;
        while (during || !reset) {
            if (!high) {
                if (sp < CT_HALF) break;
                const int32_t t = va_fr(sp - CT_HALF, fs, cs);
                ts += va_tb(t); nx += va_nb(t);
                high = 1;
            }
            if (sp < VA_ONE) break;
            sp -= VA_ONE;
            const int32_t t = va_fr(sp, fs, cs);
            ts -= va_tb(t); nx -= va_nb(t);
            high = 0;
        }
        if (reset) { sp = ct_mq(fs, va_g(rt)); high = 0; }
        if (sp >= CT_HALF) nx += 32768;
        nxt = nx;
        const int32_t y = ((2 * ts - 32768) * og) >> 15;     /* |2 ts - 1| < 1.5: 49152 x 16384 fits */
        out[j] = (int16_t)nr_clamp(y, -32768, 32767);
    }
    v->fm = fmt; v->fs = fst;
    v->mp = mp; v->sp = sp; v->next = nxt; v->high = (uint8_t)high;
}

/* Plaits' AUX: the NES triangle an octave below the key, moved up with the arpeggio's octave. Its 32 steps are
 * BLEPed; from 748 Hz it fades to a plain triangle (whose corners are BLEPed), all of it by 1,496 Hz, where the
 * steps would come faster than Plaits' rate can draw. */
static inline void ct_render_aux(ct_voice *v, const ct_knobs *k, int n, int32_t gain, int16_t *out)
{
    const int fresh = v->trig || !v->start;
    if (v->trig || !v->ratio) ct_trigger(v, k);
    const uint64_t fu = (uint64_t)(k->f0 >> 1) << v->oct;
    const int32_t ft = fu > VA_FMAX ? VA_FMAX : (int32_t)fu;
    /* the fade: (f - 1 / 64) x 64 with f a sample of Plaits' rate, f x 1.8424 here */
    const int32_t fdt = nr_clamp(((nr_mulhi(ft, VA_PWK) << 2) - (1 << 24)) >> 9, 0, 32768);
    if (fresh) { v->start = 1; v->af = ft; v->afade = fdt; }
    const int sh = 7;
    const int32_t df = (ft - v->af) >> sh, dfd = ((fdt - v->afade) * 256) >> sh;
    const va_rc c = va_rcp(ft, v->af);
    int32_t f = v->af, fd8 = v->afade << 8, ph = v->ph, nxt = v->anext;
    int step = v->step, desc = v->desc;
    const int plain = !v->afade && !fdt;                                 /* the usual: all steps, no plain triangle */
    const int32_t og = (gain * CT_AUX_GAIN) >> 15;
    for (int j = 0; j < n; j++) {
        f += df; fd8 += dfd;
        const int32_t fade = fd8 >> 8, ng = 32768 - fade;                /* the plain triangle's share, the steps' */
        ph += f;
        int32_t ts = nxt, nx = 0;
        if (!desc && ph >= CT_HALF) {                        /* the plain triangle's top corner */
            if (!plain && fade) {
                const int32_t d = ct_mq((f >> 10) * 60, va_g(fade)), t = va_fr(ph - CT_HALF, f, c);
                ts -= ct_mq(d, va_itb(t)); nx -= ct_mq(d, va_inb(t));
            }
            desc = 1;
        }
        int ns = ph >> 25;
        if (ns != step) {
            int wrap = 0;
            if (ns >= 32) { ph -= VA_ONE; ns -= 32; wrap = 1; }
            if (ns != 0 && ns != 16 && ng) {                 /* a step up (first half) or down, one step high */
                const int32_t t = va_fr(ph & ((1 << 25) - 1), f, c);
                const int32_t a = (va_tb(t) * ng) >> 10, b = (va_nb(t) * ng) >> 10;   /* Q20 */
                if (ns < 16) { ts += a; nx += b; } else { ts -= a; nx -= b; }
            }
            if (wrap) {                                      /* the plain triangle's bottom corner */
                if (!plain && fade) {
                    const int32_t d = ct_mq((f >> 10) * 60, va_g(fade)), t = va_fr(ph, f, c);
                    ts += ct_mq(d, va_itb(t)); nx += ct_mq(d, va_inb(t));
                }
                desc = 0;
            }
            step = ns;
        }
        nx += ((step < 16 ? step : 31 - step) * ng) << 5;    /* the steps, Q20 */
        if (!plain && fade) {
            const int32_t tr = ph < CT_HALF ? ph >> 14 : (VA_ONE - ph) >> 14;   /* the plain triangle, 0 .. 1 (Q15) */
            nx += (((fade * tr) >> 15) * 15) << 5;           /* x 2 / scale = 15 steps */
        }
        nxt = nx;
        const int32_t y = ((nr_mulhi(ts, CT_STEP_K) - 32768) * og) >> 15;
        out[j] = (int16_t)nr_clamp(y, -32768, 32767);
    }
    v->af = ft; v->afade = fdt;
    v->ph = ph; v->anext = nxt; v->step = (uint8_t)step; v->desc = (uint8_t)desc;
}
#endif
