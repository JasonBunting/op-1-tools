/* Host test of Norn's wavetable model (wv_dsp.h), both outputs, for safety rather than likeness (wv_ref.cc checks it
 * sounds like Plaits): every note from 0 to 140 (past the table, as a bend would), every knob corner and centre, knobs
 * jumping between blocks and swept through every wave, pitch leaping octaves and gliding inside a block, notes
 * retriggered mid-sound, short blocks. Each must stay in range (nothing pinned at full scale, the level at Plaits'
 * 0.6), make sound where it should, keep block edges as smooth as the blocks' insides, and a held note must repeat
 * exactly (no drift in the blend). Run it under -fsanitize=address,undefined too.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/wv_test.c -lm -o /tmp/norn_wv && /tmp/norn_wv
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wv_dsp.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t inc_of(double note)
{
    const double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0;
    return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f;
}
static void block(wv_voice *v, int aux, int32_t h, int32_t t, int32_t o, const int32_t *inc, int n, int16_t *out)
{
    wv_knobs k;
    wv_knobs_make(&k, h, t, o, (uint32_t)inc[0]);
    if (aux) wv_render_aux(v, &k, inc, n, 32767, out); else wv_render(v, &k, inc, n, 32767, out);
}
static void fill(int32_t *inc, uint32_t f) { for (int j = 0; j < 128; j++) inc[j] = (int32_t)f; }

typedef struct { int pinned; double peak, rms, edge, inside; } stats;
static void take(stats *s, const int16_t *out, int n, int16_t *last, int first)
{
    for (int j = 0; j < n; j++) {
        s->rms += (double)out[j] * out[j];
        if (abs(out[j]) > s->peak) s->peak = abs(out[j]);
        if (out[j] >= 32767 || out[j] <= -32767) s->pinned++;
        if (j) { const double d = fabs((double)out[j] - out[j - 1]); if (d > s->inside) s->inside = d; }
    }
    if (!first) { const double d = fabs((double)out[0] - *last); if (d > s->edge) s->edge = d; }
    *last = out[n - 1];
}

int main(void)
{
    static wv_voice v;
    static int32_t inc[128];
    int16_t out[128], last = 0;
    const int32_t kv[] = { 0, 16384, 32767 };

    for (int aux = 0; aux < 2; aux++) {
        const char *const nm = aux ? "aux" : "out";
        /* Plaits' level, 0.6 (a square wave's edges overshoot it by 5 %); AUX: its 5-bit steps through the cubic
         * and the treble lift overshoot further, still clear of full scale */
        const double top = 32767 * 0.6 * (aux ? 1.45 : 1.01);

        /* 1. every note, every knob corner and centre, held */
        double worst_edge = 0, quietest = 1e9, loudest = 0;
        for (double nt = 0; nt <= 140; nt += 4)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                memset(&v, 0, sizeof v);
                wv_voice_note(&v);
                fill(inc, inc_of(nt));
                stats s = { 0 };
                for (int i = 0; i < 40; i++) { block(&v, aux, kv[a], kv[b], kv[c], inc, 128, out); take(&s, out, 128, &last, i == 0); }
                const double rms = sqrt(s.rms / (40 * 128));
                CHECK(!s.pinned && s.peak <= top, "%s note %.0f knobs %d %d %d: peak %.0f, %d pinned", nm, nt, a, b, c, s.peak, s.pinned);
                if (s.edge / (s.inside + 1) > worst_edge) worst_edge = s.edge / (s.inside + 1);
                if (nt >= 24 && nt <= 96) { if (rms < quietest) quietest = rms; if (rms > loudest) loudest = rms; }
            }
        CHECK(worst_edge <= 1.05, "%s: a block edge %.2f times the largest step inside", nm, worst_edge);
        CHECK(quietest > 300, "%s: a held note as quiet as %.0f rms (notes 24 .. 96)", nm, quietest);
        printf("%s: held notes rms %.0f .. %.0f, edges %.2f\n", nm, quietest, loudest, worst_edge);

        /* 2. a held note repeats: the same block after 1 s as after 2 s when a cycle is a whole number of samples */
        {
            memset(&v, 0, sizeof v);
            wv_voice_note(&v);
            fill(inc, 1u << 24);                       /* 256 samples a cycle: two blocks */
            int16_t ref[128];
            for (int i = 0; i < 690; i++) block(&v, aux, 9000, 21000, 12000, inc, 128, out);
            memcpy(ref, out, sizeof ref);
            for (int i = 0; i < 690; i++) block(&v, aux, 9000, 21000, 12000, inc, 128, out);
            int worst = 0;
            for (int j = 0; j < 128; j++) if (abs(out[j] - ref[j]) > worst) worst = abs(out[j] - ref[j]);
            CHECK(aux || worst <= 1, "%s: a held note drifts by %d", nm, worst);   /* AUX: its grid is not the cycle's */
        }

        /* 3. knobs jumping every block, at random, and swept through every wave; pitch as well */
        srand(7);
        for (int mode = 0; mode < 3; mode++) {
            memset(&v, 0, sizeof v);
            wv_voice_note(&v);
            stats s = { 0 };
            int32_t h = 0, t = 0, o = 0;
            double nt = 60;
            for (int i = 0; i < 6000; i++) {
                if (mode == 0) { h = rand() & 32767; t = rand() & 32767; o = rand() & 32767; if (!(i & 15)) nt = 12 + rand() % 110; }
                else if (mode == 1) { h = (i * 37) & 32767; t = (i * 911) & 32767; o = (i * 263) & 32767; nt = 36 + 30 * sin(i * 0.01); }
                else { h = (i * 5) & 32767; t = 32767 - ((i * 3) & 32767); o = (i * 7) & 32767; nt = 20 + (i % 100); }
                /* the pitch glides across the block from the last block's */
                const uint32_t f0 = (uint32_t)inc[127], f1 = inc_of(nt);
                for (int j = 0; j < 128; j++) inc[j] = i ? (int32_t)(f0 + (int32_t)(((int64_t)f1 - f0) * (j + 1) / 128)) : (int32_t)f1;
                block(&v, aux, h, t, o, inc, 128, out);
                take(&s, out, 128, &last, i == 0);
            }
            CHECK(!s.pinned && s.peak <= top, "%s moving %d: peak %.0f, %d pinned", nm, mode, s.peak, s.pinned);
            CHECK(sqrt(s.rms / (6000 * 128)) > 300, "%s moving %d: quiet", nm, mode);
            printf("%s moving %d: peak %.0f, rms %.0f, edges %.2f of the largest step inside\n", nm, mode, s.peak,
                   sqrt(s.rms / (6000 * 128)), s.edge / (s.inside + 1));
            CHECK(s.edge / (s.inside + 1) <= 1.05, "%s moving %d: block edges %.2f", nm, mode, s.edge / (s.inside + 1));
        }

        /* 4. a leap from the top note to the bottom and back without a new note, increments past every limit */
        {
            memset(&v, 0, sizeof v);
            wv_voice_note(&v);
            stats s = { 0 };
            const uint32_t fs[] = { inc_of(130), inc_of(5), 0xFFFFFFFFu, 1, inc_of(100), 0, inc_of(20), 0x7FFFFFFFu, inc_of(60) };
            for (int i = 0; i < 9 * 30; i++) {
                fill(inc, fs[i / 30]);
                block(&v, aux, 32767, 32767, 32767, inc, 128, out);
                take(&s, out, 128, &last, i == 0);
            }
            CHECK(!s.pinned && s.peak <= top, "%s leaps: peak %.0f, %d pinned", nm, s.peak, s.pinned);
        }

        /* 5. retriggers mid-sound, and short blocks (1 .. 64 samples) */
        {
            memset(&v, 0, sizeof v);
            stats s = { 0 };
            fill(inc, inc_of(48));
            for (int i = 0; i < 2000; i++) {
                if (i % 37 == 0) wv_voice_note(&v);
                const int n = 1 << (i % 8);
                block(&v, aux, (i * 131) & 32767, (i * 71) & 32767, (i * 29) & 32767, inc, n, out);
                take(&s, out, n, &last, i == 0);
            }
            CHECK(!s.pinned && s.peak <= top, "%s retriggers: peak %.0f, %d pinned", nm, s.peak, s.pinned);
            CHECK(s.rms > 0, "%s retriggers: silent", nm);
        }

        /* 6. silence in, silence out: no level */
        {
            memset(&v, 0, sizeof v);
            wv_voice_note(&v);
            fill(inc, inc_of(60));
            wv_knobs k;
            wv_knobs_make(&k, 16384, 16384, 16384, (uint32_t)inc[0]);
            int loud = 0;
            for (int i = 0; i < 20; i++) {
                if (aux) wv_render_aux(&v, &k, inc, 128, 0, out); else wv_render(&v, &k, inc, 128, 0, out);
                for (int j = 0; j < 128; j++) if (out[j]) loud++;
            }
            CHECK(!loud, "%s: %d samples with the level at 0", nm, loud);
        }
    }

    /* 7. the knobs: every setting gives a point inside the banks and a low-pass in range */
    for (int32_t x = -5; x <= 32772; x += 13) {
        wv_knobs k;
        wv_knobs_make(&k, x, 32767 - x, x, inc_of(x % 140));
        CHECK(k.x >= 0 && k.x < 7 * 4096 && k.y >= 0 && k.y < 7 * 4096 && k.z >= 0 && k.z < 7 * 4096, "knob %d: off the banks", (int)x);
        CHECK(k.lpc >= 1 && k.lpc <= 32767 && k.lpc48 >= 1 && k.lpc48 <= 32767, "knob %d: low-pass %d %d", (int)x, (int)k.lpc, (int)k.lpc48);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
