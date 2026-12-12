/* Host test of Norn's harmonic model (hm_dsp.h), both outputs, for safety rather than likeness (hm_ref.cc checks it
 * sounds like Plaits): every note from 0 to 140 (past Plaits' Nyquist, as a bend would), every knob corner and
 * centre, knobs jumping between blocks, pitch leaping and gliding inside a block and at its extremes, notes
 * retriggered mid-sound, the output changed mid-sound, short blocks. Each must stay in range (nothing pinned, the
 * peak under Plaits' 0.8, the played levels summing to 1 at most), make sound where it should and none past the
 * Nyquist, and keep block edges as smooth as the blocks' insides. It also measures the oscillator itself: its
 * output against the same levels summed in floating point (the header's 58 dB).
 * Run it under -fsanitize=address,undefined too.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/hm_test.c -lm -o /tmp/norn_hm && /tmp/norn_hm
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hm_dsp.h"
#include "fm_tables.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t inc_of(double note)
{
    const double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0;
    return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f;
}
static void block(hm_voice *v, int aux, int32_t h, int32_t t, int32_t o, const int32_t *inc, int n, int16_t *out)
{
    hm_knobs k;
    hm_knobs_make(&k, h, t, o, (uint32_t)inc[0]);
    if (aux) hm_render_aux(v, &k, inc, n, 32767, out, fm_sine_q); else hm_render(v, &k, inc, n, 32767, out, fm_sine_q);
}
static void fill(int32_t *inc, uint32_t f) { for (int j = 0; j < 128; j++) inc[j] = (int32_t)f; }

typedef struct { int pinned, over; double peak, rms, edge, inside; } stats;
static void take(stats *s, const hm_voice *v, const int16_t *out, int n, int16_t *last, int first)
{
    int sum = 0;
    for (int i = 0; i < HM_N; i++) { sum += v->amp[i]; if (v->amp[i] < 0) s->over++; }
    if (sum > 32768) s->over++;                                         /* the levels: none negative, 1 in all at most */
    for (int j = 0; j < n; j++) {
        s->rms += (double)out[j] * out[j];
        if (abs(out[j]) > s->peak) s->peak = abs(out[j]);
        if (out[j] >= 32767 || out[j] <= -32767) s->pinned++;
        if (j) { const double d = fabs((double)out[j] - out[j - 1]); if (d > s->inside) s->inside = d; }
    }
    if (!first) { const double d = fabs((double)out[0] - *last); if (d > s->edge) s->edge = d; }
    *last = out[n - 1];
}
static uint32_t seed = 3;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed; }

int main(void)
{
    static hm_voice v, w;
    static int32_t inc[128];
    int16_t out[128], out2[128], last = 0;
    const int32_t kv[] = { 0, 16384, 32767 };
    const double top = 32767 * 0.8 * 1.02;                              /* Plaits' 0.8; the harmonics reach 1.01 */

    for (int aux = 0; aux < 2; aux++) {
        const char *const nm = aux ? "aux" : "out";

        /* 1. every note, every knob corner and centre, held */
        double worst_edge = 0, quietest = 1e9;
        for (double nt = 0; nt <= 140; nt += 4)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                memset(&v, 0, sizeof v);
                hm_voice_note(&v);
                fill(inc, inc_of(nt));
                stats s = { 0 };
                for (int i = 0; i < 40; i++) { block(&v, aux, kv[a], kv[b], kv[c], inc, 128, out); take(&s, &v, out, 128, &last, i == 0); }
                const double rms = sqrt(s.rms / (40 * 128));
                CHECK(!s.pinned && !s.over && s.peak <= top, "%s note %.0f knobs %d %d %d: peak %.0f, %d pinned, levels %d",
                      nm, nt, a, b, c, s.peak, s.pinned, s.over);
                if (s.edge / (s.inside + 1) > worst_edge) worst_edge = s.edge / (s.inside + 1);
                /* up to note 60 every harmonic is well under Plaits' Nyquist, so every window sounds */
                if (nt >= 12 && nt <= 60 && rms < quietest) quietest = rms;
                if (nt == 140) CHECK(s.peak == 0, "%s note 140 (past the Nyquist) knobs %d %d %d: peak %.0f", nm, a, b, c, s.peak);
            }
        CHECK(worst_edge <= 1.05, "%s held: a block edge %.2f times the largest step inside", nm, worst_edge);
        /* the flat window: 24 harmonics of 1/24 each, rms 0.144, less their fades */
        CHECK(quietest >= 32767 * 0.8 * 0.1, "%s held: quietest setting, notes 12 .. 60, rms %.0f", nm, quietest);
        printf("%s held: block edge / inside %.2f, quietest rms %.0f\n", nm, worst_edge, quietest);

        /* 2. knobs jumping every block, every few blocks and rarely (so slow windows get time), over notes */
        for (int pace = 0; pace < 3; pace++) {
            memset(&v, 0, sizeof v);
            stats s = { 0 };
            int32_t h = 0, t = 0, o = 0;
            const int every = pace == 0 ? 1 : pace == 1 ? 7 : 300;
            double big = 0;
            for (int i = 0; i < 6000; i++) {
                if (i % every == 0) {
                    h = rnd() % 4 ? (int32_t)(rnd() & 32767) : kv[rnd() % 3];
                    t = rnd() % 4 ? (int32_t)(rnd() & 32767) : kv[rnd() % 3];
                    o = rnd() % 4 ? (int32_t)(rnd() & 32767) : kv[rnd() % 3];
                }
                if (i % 97 == 0) fill(inc, inc_of(12 + rnd() % 100));
                block(&v, aux, h, t, o, inc, 128, out);
                take(&s, &v, out, 128, &last, i == 0 || i % 97 == 0);
                if (s.edge > big) big = s.edge;
            }
            /* a jump moves the levels in eight steps: a step of the output is a quarter of full level at the most
             * (every level leaving, as many arriving, over eight), on top of the sound's own slope */
            CHECK(!s.pinned && !s.over && s.peak <= top, "%s jumps every %d: peak %.0f, %d pinned, levels %d", nm, every, s.peak, s.pinned, s.over);
            CHECK(s.edge <= s.inside * 1.05 + 1, "%s jumps every %d: edge step %.0f, inside %.0f", nm, every, s.edge, s.inside);
            printf("%s jumps every %d blocks: peak %.0f, largest step %.0f (edge %.0f)\n", nm, every, s.peak, s.inside, s.edge);
        }

        /* 3. pitch: its extremes held, leaping every block, gliding inside a block */
        static const uint32_t ends[] = { 0, 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
        for (int e = 0; e < 5; e++) for (int a = 0; a < 3; a++) {
            memset(&v, 0, sizeof v);
            fill(inc, ends[e]);
            stats s = { 0 };
            for (int i = 0; i < 20; i++) { block(&v, aux, kv[a], kv[(a + 1) % 3], kv[(a + 2) % 3], inc, 128, out); take(&s, &v, out, 128, &last, i == 0); }
            CHECK(!s.pinned && !s.over && s.peak <= top, "%s increment %08x: peak %.0f, %d pinned", nm, ends[e], s.peak, s.pinned);
        }
        {
            memset(&v, 0, sizeof v);
            stats s = { 0 };
            for (int i = 0; i < 3000; i++) {
                if (i & 1) fill(inc, inc_of(rnd() % 141));
                else { const uint32_t f0 = inc_of(rnd() % 141), f1 = inc_of(rnd() % 141);
                       for (int j = 0; j < 128; j++) inc[j] = (int32_t)(f0 + (uint32_t)(((int64_t)f1 - f0) * j / 128)); }
                block(&v, aux, (int32_t)(rnd() & 32767), (int32_t)(rnd() & 32767), (int32_t)(rnd() & 32767), inc, 128, out);
                take(&s, &v, out, 128, &last, 1);
            }
            CHECK(!s.pinned && !s.over && s.peak <= top, "%s pitch leaps and glides: peak %.0f, %d pinned, levels %d", nm, s.peak, s.pinned, s.over);
        }

        /* 4. a note retriggered mid-sound carries on exactly (the model is free-running, as Plaits'); short blocks
         *    (1 .. 64 samples, knobs still and moving) stay in range and write every sample */
        memset(&v, 0, sizeof v); memset(&w, 0, sizeof w);
        fill(inc, inc_of(57));
        int differ = 0;
        for (int i = 0; i < 200; i++) {
            const int32_t h = i < 100 ? 9000 : 30000;
            if (i % 13 == 5) hm_voice_note(&w);
            block(&v, aux, h, 12000, 20000, inc, 128, out); block(&w, aux, h, 12000, 20000, inc, 128, out2);
            differ += memcmp(out, out2, sizeof out) != 0;
        }
        CHECK(!differ, "%s retrigger: %d blocks differ", nm, differ);
        {
            memset(&v, 0, sizeof v);
            stats s = { 0 };
            int unwritten = 0;
            for (int i = 0; i < 4000; i++) {
                const int n = 1 + (int)(rnd() & 63);
                const int32_t h = i & 8 ? 20000 : (int32_t)(rnd() & 32767);
                for (int j = 0; j < 128; j++) out[j] = 32767;           /* never a sample's value */
                block(&v, aux, h, 15000, i & 8 ? 9000 : (int32_t)(rnd() & 32767), inc, n, out);
                for (int j = 0; j < 128; j++) unwritten += (j < n) == (out[j] == 32767);
                take(&s, &v, out, n, &last, 1);
            }
            CHECK(!s.pinned && !s.over && s.peak <= top && !unwritten, "%s short blocks: peak %.0f, %d pinned, %d samples astray",
                  nm, s.peak, s.pinned, unwritten);
        }
    }

    /* 5. the output changed mid-sound, in both directions, knobs still and moving: in range, and no step larger than
     *    a knob jump's */
    {
        memset(&v, 0, sizeof v);
        stats s = { 0 };
        fill(inc, inc_of(48));
        for (int i = 0; i < 4000; i++) {
            const int aux = (i / 5) & 1;
            const int32_t h = i & 64 ? 16384 : (int32_t)(rnd() & 32767);
            block(&v, aux, h, i & 64 ? 16384 : (int32_t)(rnd() & 32767), 12000, inc, 128, out);
            take(&s, &v, out, 128, &last, i == 0);
        }
        CHECK(!s.pinned && !s.over && s.peak <= top, "out <-> aux: peak %.0f, %d pinned, levels %d", s.peak, s.pinned, s.over);
        CHECK(s.edge <= s.inside * 1.05 + 1, "out <-> aux: edge step %.0f, inside %.0f", s.edge, s.inside);
    }

    /* 6. the oscillator alone: hm_harm_c against the same levels x cos(k t) in floating point, over spectra from one
     *    harmonic to all 24 and notes from 30 to 2,000 Hz. What differs must be 58 dB under the signal. */
    {
        double worst = -1e9;
        static int16_t am[HM_N + 1], o[8192];
        static int32_t in[8192];
        for (int sp = 0; sp < 6; sp++) for (int ni = 0; ni < 6; ni++) {
            const double hz = 30 * pow(2000.0 / 30, ni / 5.0) * 1.00137;
            const uint32_t f = (uint32_t)(hz / 88200 * 4294967296.0);
            memset(am, 0, sizeof am);
            int nh = 24;
            if (sp == 0) for (int i = 0; i < 24; i++) am[i] = 32767 / 24;                       /* flat */
            if (sp == 1) { am[0] = 32000; nh = 1; }                                             /* the note alone */
            if (sp == 2) { am[22] = 16383; am[23] = 16383; }                                    /* the top two */
            if (sp == 3) for (int i = 0; i < 24; i++) am[i] = (int16_t)(32767 * 0.5 * pow(0.5, i));   /* falling */
            if (sp == 4) { am[23] = 32000; }                                                    /* the highest alone */
            if (sp == 5) for (int i = 0; i < 24; i += 3) am[i] = 32767 / 8;                     /* a comb */
            for (int j = 0; j < 8192; j++) in[j] = (int32_t)f;
            hm_run r = { 0x12345678u, in, o, am, fm_sine_q, 32767, nh, 8192 };
            hm_harm_c(&r);
            double sig = 0, err = 0;
            uint32_t ph = 0x12345678u;
            for (int j = 0; j < 8192; j++) {
                ph += f;
                const double t = ph / 4294967296.0 * 2 * M_PI - M_PI / 2;
                double x = 0;
                for (int i = 0; i < nh; i++) x += am[i] / 32768.0 * cos((i + 1) * t);
                x *= 32767;                                             /* the gain, 32767 (Q15) */
                sig += x * x; err += (o[j] - x) * (o[j] - x);
            }
            const double db = 10 * log10(err / sig);
            if (db > worst) worst = db;
            CHECK(db <= -58, "oscillator, spectrum %d at %.0f Hz: error %.1f dB", sp, hz, db);
        }
        printf("oscillator against floating point: worst %.1f dB\n", worst);
    }

    printf("sizeof(hm_voice) %d, hm_knobs %d\n", (int)sizeof(hm_voice), (int)sizeof(hm_knobs));
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
