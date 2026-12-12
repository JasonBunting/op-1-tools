/* Host test of Norn's particle noise (pt_dsp.h), OUT and AUX, for safety rather than likeness (pt_ref.cc checks it
 * sounds like Plaits): every fourth note from 0 to 140 (past 132, as a bend would), every knob corner and centre, knobs
 * jumping between blocks, notes retriggered mid-sound. Each must make sound, never sit pinned at full scale (but for
 * OUT's strike: Plaits' limiter is slow by design and lets a low note's first 1.5 ms clip, here as there), keep its
 * filters' states far from 32 bits, and die away when the clicks stop coming. The diffuser's memory is never cleared
 * by the caller: a voice given memory full of rubbish must give the same samples as one given zeros. A voice that is
 * only ever asked for AUX, then for OUT (norn.c clears the voice between), is covered by the fresh starts.
 * Block edges are not compared with the blocks' insides as the other tests do: the sound is clicks at random.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/pt_test.c -lm -o /tmp/norn_pt && /tmp/norn_pt
 *   gcc -O1 -g -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all -I norn/plugin
 *     norn/plugin/test/pt_test.c -lm -o /tmp/norn_pt_san && /tmp/norn_pt_san
 * (-fno-sanitize=shift: nr_math.h and this model shift negative numbers left, as every Norn model does; gcc and
 * bfin-elf-gcc define it.)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pt_dsp.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t seed = 12345;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
static uint32_t note_inc(double note) { return (uint32_t)(440.0 * pow(2.0, (note - 69.0) / 12.0) / 88200.0 * 4294967296.0); }

static int16_t mem_a[PT_MEM], mem_b[PT_MEM];
static long long peak_state, peak_lp;                     /* the largest filter states seen (Q24, Q22) */
static int pin_max;                                       /* the longest run at full scale */

/* norn.c's start: fresh (the voice cleared: a new model or output) or a retrigger */
static void start(pt_voice *v, int fresh, uint32_t rng)
{
    if (fresh) { memset(v, 0, sizeof *v); v->rng = rng; }
    pt_voice_note(v);
}
static void block(int aux, pt_voice *v, int32_t h, int32_t t, int32_t o, uint32_t f, int16_t *out, int16_t *mem)
{
    pt_knobs k;
    if (aux) { pt_knobs_make_aux(&k, h, t, o, f); pt_render_aux(v, &k, PT_BLOCK, 32767, out); }
    else { pt_knobs_make(&k, h, t, o, f); pt_render(v, &k, PT_BLOCK, 32767, out, mem); }
    if (!aux) {
        for (int i = 0; i < PT_N; i++) {
            if (llabs((long long)v->p[i].s1) > peak_state) peak_state = llabs((long long)v->p[i].s1);
            if (llabs((long long)v->p[i].s2) > peak_state) peak_state = llabs((long long)v->p[i].s2);
        }
        if (llabs((long long)v->f.s1) > peak_lp) peak_lp = llabs((long long)v->f.s1);
        if (llabs((long long)v->f.s2) > peak_lp) peak_lp = llabs((long long)v->f.s2);
    }
}
/* a block's sum of squares; the longest run pinned at full scale goes to pin_max */
static double measure(const int16_t *out, int *run)
{
    double e = 0;
    for (int j = 0; j < PT_BLOCK; j++) {
        e += (double)out[j] * out[j];
        if (out[j] >= 32767 || out[j] <= -32767) { if (++*run > pin_max) pin_max = *run; } else *run = 0;
    }
    return e;
}

int main(void)
{
    static const int32_t pos[3] = { 0, 16384, 32767 };
    int16_t out[PT_BLOCK], out2[PT_BLOCK];
    pt_voice v, w;
    printf("sizeof pt_voice %d, pt_part %d, pt_knobs %d; the diffuser's memory %d bytes a voice\n", (int)sizeof(pt_voice),
           (int)sizeof(pt_part), (int)sizeof(pt_knobs), (int)sizeof mem_a);

    /* 1. notes and knob corners, both outputs: sound, no pinning; rubbish in the diffuser's memory changes nothing */
    for (int aux = 0; aux < 2; aux++) {
        double loud = 0, quiet = 1e30;
        for (int note = 0; note <= 140; note += 4) for (int c = 0; c < 27; c++) {
            const int32_t h = pos[c % 3], t = pos[c / 3 % 3], o = pos[c / 9];
            const uint32_t f = note_inc(note);
            start(&v, 1, 99 + (uint32_t)c); start(&w, 1, 99 + (uint32_t)c);
            memset(mem_a, 0, sizeof mem_a);
            for (int i = 0; i < PT_MEM; i++) mem_b[i] = (int16_t)rnd();
            double e = 0;
            int run = 0, same = 1;
            for (int b = 0; b < 400; b++) {                              /* 0.58 s */
                block(aux, &v, h, t, o, f, out, mem_a);
                e += measure(out, &run);
                if (!aux) { block(0, &w, h, t, o, f, out2, mem_b); same &= !memcmp(out, out2, sizeof out); }
            }
            CHECK(same, "note %d knobs %d: the diffuser's memory showed through", note, c);
            e = sqrt(e / (400.0 * PT_BLOCK));
            CHECK(e > 0.5, "%s note %d knobs %d: silent (rms %.2f)", aux ? "aux" : "out", note, c, e);
            if (e > loud) loud = e;
            if (e < quiet) quiet = e;
        }
        printf("%s: corners rms %.1f .. %.1f of 32767, longest run at full scale %d\n", aux ? "aux" : "out", quiet, loud, pin_max);
        CHECK(pin_max < (aux ? 8 : 256), "%s: pinned at full scale for %d samples", aux ? "aux" : "out", pin_max);
        pin_max = 0;
    }

    /* 2. knobs and notes jumping every block, a retrigger now and then, the diffuser coming and going */
    for (int aux = 0; aux < 2; aux++) {
        for (int i = 0; i < PT_MEM; i++) mem_a[i] = (int16_t)rnd();
        start(&v, 1, 7);
        int run = 0;
        double e = 0;
        for (int b = 0; b < 40000; b++) {                                /* 58 s */
            const int ex = (b >> 9) & 1;                                 /* knobs at their ends for half the time */
            const int32_t h = ex ? pos[rnd() % 3] : (int32_t)(rnd() & 32767), t = ex ? pos[rnd() % 3] : (int32_t)(rnd() & 32767);
            const int32_t o = ex ? pos[rnd() % 3] : (int32_t)(rnd() & 32767);
            if (rnd() % 50 == 0) start(&v, 0, 0);
            block(aux, &v, h, t, o, note_inc((double)(rnd() % 141)), out, mem_a);
            e += measure(out, &run);
        }
        printf("%s: jumping knobs rms %.1f, longest run at full scale %d\n", aux ? "aux" : "out", sqrt(e / (40000.0 * PT_BLOCK)), pin_max);
        CHECK(pin_max < (aux ? 8 : 256), "%s jumping: pinned at full scale for %d samples", aux ? "aux" : "out", pin_max);
        pin_max = 0;
    }
    /* out-of-range knobs and frequencies are clamped */
    start(&v, 1, 3);
    for (int b = 0; b < 200; b++) block(b & 1, &v, b & 2 ? -70000 : 70000, b & 4 ? -70000 : 70000, b & 8 ? -70000 : 70000,
                                        b & 16 ? 0u : 0xFFFFFFFFu, out, mem_a);

    /* 3. the filters' states: a click's ring stays far inside 32 bits (the adds saturate, but should never need to) */
    printf("largest band-pass state %.2f (Q24: 128 is the top), largest low-pass state %.2f (Q22: 512)\n",
           peak_state / 16777216.0, peak_lp / 4194304.0);
    CHECK(peak_state < (1LL << 30), "a band-pass state within 6 dB of the top");
    CHECK(peak_lp < (1LL << 30), "a low-pass state within 6 dB of the top");

    /* 4. it dies away: a note, then the fewest clicks (1.4 a second) and a low Q: between clicks the output must
     * fall silent; and with the diffuser full on and the clicks stopped, its tail must reach exact silence (its
     * memory is rounded towards zero: no offset, no hum left going round) */
    {
        start(&v, 1, 11);
        memset(mem_a, 0, sizeof mem_a);
        int quiet = 0, blocks = 0;
        for (int b = 0; b < 6000; b++) {                                 /* 8.7 s */
            block(0, &v, 0, 0, 16384, note_inc(60), out, mem_a);
            int pk = 0;
            for (int j = 0; j < PT_BLOCK; j++) if (abs(out[j]) > pk) pk = abs(out[j]);
            if (b > 100) { blocks++; quiet += pk == 0; }
        }
        printf("few clicks: silent in %d of %d blocks\n", quiet, blocks);
        CHECK(quiet > blocks / 2, "does not fall silent between clicks");
        pt_knobs k;
        pt_knobs_make(&k, 16384, 32767, 0, note_inc(60));
        start(&v, 1, 11);
        for (int b = 0; b < 700; b++) pt_render(&v, &k, PT_BLOCK, 32767, out, mem_a);   /* a second of full clouds */
        k.thr = 0;                                                       /* and no more clicks */
        int last = -1;
        for (int b = 0; b < 14000; b++) {                                /* 20 s */
            pt_render(&v, &k, PT_BLOCK, 32767, out, mem_a);
            for (int j = 0; j < PT_BLOCK; j++) if (out[j]) last = b;
        }
        printf("the diffuser's tail: silent after %.1f s\n", (last + 1) * PT_BLOCK / 88200.0);
        CHECK(last < 10000, "the diffuser's tail never ends");
    }

    /* 5. a retrigger starts the same sound as a fresh voice with the same noise (nothing carries over but the noise) */
    start(&v, 1, 5);
    memset(mem_a, 0, sizeof mem_a);
    for (int b = 0; b < 300; b++) block(0, &v, 20000, 30000, 2000, note_inc(48), out, mem_a);
    const uint32_t rng = v.rng;
    start(&v, 0, 0);
    start(&w, 1, rng);
    w.lfo = v.lfo;
    int same = 1;
    for (int b = 0; b < 300; b++) {
        block(0, &v, 20000, 30000, 2000, note_inc(48), out, mem_a);     /* mem_a: the last note's tail still in it */
        block(0, &w, 20000, 30000, 2000, note_inc(48), out2, mem_b);    /* mem_b: rubbish */
        same &= !memcmp(out, out2, sizeof out);
    }
    CHECK(same, "a retriggered voice differs from a fresh one");

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
