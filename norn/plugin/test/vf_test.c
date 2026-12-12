/* Host test of Norn's filtered waveshapes (vf_dsp.h) for safety rather than likeness (vf_ref.cc checks it sounds like
 * Plaits), OUT and AUX: every note from 0 to 140 (past the table, as a bend would) at every knob corner, quarter and
 * centre, full resonance at every cutoff included; the filters' states against their hold (it must never act on a
 * held setting); knobs jumping anywhere every block; slow sweeps of each knob (block edges as smooth as the blocks'
 * insides); twenty seconds at full resonance (the ring neither grows nor dies); no DC from the integrators; sound
 * where there should be some; a note retriggered mid-sound. Build it with -fsanitize=address,undefined as well
 * (-fno-sanitize=shift-base: the shared helpers shift negative values left), and with -DVF_OUT_HALF=0 -DVF_AUX_HALF=0
 * for the 88.2 kHz path.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/vf_test.c -lm -o /tmp/norn_vf && /tmp/norn_vf
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vf_dsp.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t inc_of(double note)
{
    const double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0;
    return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f;
}
static void block(vf_voice *v, int aux, int32_t h, int32_t t, int32_t o, uint32_t inc, int16_t *out)
{
    vf_knobs k;
    if (aux) { vf_knobs_make_aux(&k, h, t, o, inc); vf_render_aux(v, &k, VF_BLOCK, 32767, out); }
    else { vf_knobs_make(&k, h, t, o, inc); vf_render(v, &k, VF_BLOCK, 32767, out); }
}
static int32_t iabs(int32_t x) { return x < 0 ? -x : x; }
static int32_t state_max(const vf_voice *v)
{
    int32_t m = iabs(v->a1);
    if (iabs(v->a2) > m) m = iabs(v->a2);
    if (iabs(v->b1) > m) m = iabs(v->b1);
    if (iabs(v->b2) > m) m = iabs(v->b2);
    return m;
}

typedef struct { double rms, mean, edge; int32_t smax; } stats;
/* blocks of a note at fixed knobs, after skip blocks to settle */
static stats run(int aux, double nt, int32_t h, int32_t t, int32_t o, int skip, int blocks)
{
    static vf_voice v;
    memset(&v, 0, sizeof v);
    vf_voice_note(&v);
    int16_t out[VF_BLOCK], last = 0;
    double sq = 0, sum = 0, max_in = 1, max_edge = 0;
    stats s = { 0, 0, 0, 0 };
    for (int b = 0; b < skip + blocks; b++) {
        block(&v, aux, h, t, o, inc_of(nt), out);
        if (state_max(&v) > s.smax) s.smax = state_max(&v);
        if (b < skip) { last = out[VF_BLOCK - 1]; continue; }
        for (int j = 0; j < VF_BLOCK; j++) {
            const double w = 1 - cos(2 * M_PI * ((b - skip) * VF_BLOCK + j + 0.5) / (blocks * (double)VF_BLOCK));
            sq += (double)out[j] * out[j]; sum += w * out[j];        /* the mean under a Hann window: no part-cycles */
            if (j) { const double d = fabs((double)out[j] - out[j - 1]); if (d > max_in) max_in = d; }
        }
        { const double d = fabs((double)out[0] - last); if (d > max_edge) max_edge = d; }
        last = out[VF_BLOCK - 1];
    }
    s.rms = sqrt(sq / (blocks * (double)VF_BLOCK)) / 32768;
    s.mean = sum / (blocks * (double)VF_BLOCK) / 32768;
    s.edge = max_edge / max_in;
    return s;
}

int main(void)
{
    const int32_t kv[] = { 0, 8192, 16384, 24575, 32767 };
    for (int aux = 0; aux < 2; aux++) {
        const char *const nm = aux ? "AUX" : "OUT";
        /* 1. every note, every knob corner: the states stay under their hold, block edges are smooth, and there is
         *    sound wherever the filter lets the note through */
        int32_t smax = 0; double worst_edge = 0, quietest = 1, loudest = 0;
        for (double nt = 0; nt <= 140; nt += 4)
            for (int a = 0; a < 5; a++) for (int b = 0; b < 5; b++) for (int c = 0; c < 5; c++) {
                const stats s = run(aux, nt, kv[a], kv[b], kv[c], 8, 40);
                if (s.smax > smax) smax = s.smax;
                if (s.edge > worst_edge) worst_edge = s.edge;
                CHECK(s.smax < VF_SMAX, "%s note %.0f knobs %d %d %d: a filter state reached its hold", nm, nt, a, b, c);
                CHECK(s.edge < 1.5, "%s note %.0f knobs %d %d %d: block edge %.2f x the largest step inside", nm, nt, a, b, c, s.edge);
                /* OUT: the cutoff at the note or above passes it. AUX: the cutoff at or below the note's top
                 * harmonics passes them (notes whose cutoff range reaches them) */
                const int sounds = aux ? (b <= 2 && nt >= 24 && nt <= 96) : (b >= 2 && nt >= 12 && nt <= 120);
                if (sounds) {
                    if (s.rms < quietest) quietest = s.rms;
                    CHECK(s.rms > (aux ? 0.003 : 0.05), "%s note %.0f knobs %d %d %d: too quiet, rms %.5f", nm, nt, a, b, c, s.rms);
                }
                if (s.rms > loudest) loudest = s.rms;
            }
        printf("%s: largest filter state %.1f (hold %d), worst block edge %.2f, rms %.4f .. %.4f where it should sound\n",
               nm, smax / 2097152.0, VF_SMAX >> 21, worst_edge, quietest, loudest);

        /* 2. no DC from the integrators: a square has only odd harmonics, which the filters and the clippers keep,
         *    so its output has none, at the lowest cutoffs too (a saw's does, once filtered and clipped: Plaits' too) */
        double worst_dc = 0;
        for (double nt = 12; nt <= 108; nt += 12)
            for (int a = 0; a < 5; a++) for (int b = 0; b < 5; b++) for (int c = 2; c <= 2; c++) {
                const stats s = run(aux, nt, kv[a], kv[b], kv[c], 400, 1378);   /* two seconds, after half a one */
                if (fabs(s.mean) > worst_dc) worst_dc = fabs(s.mean);
                CHECK(fabs(s.mean) < 0.0005, "%s note %.0f knobs %d %d %d: DC %.5f", nm, nt, a, b, c, s.mean);
            }
        printf("%s: worst DC %.6f of full scale\n", nm, worst_dc);

        /* 3. twenty seconds at full resonance, the cutoff on a harmonic and between two: the ring holds its level */
        for (int a = 0; a < 5; a += 4) for (int b = 1; b <= 3; b++) for (double nt = 36; nt <= 84; nt += 24) {
            static vf_voice v;
            memset(&v, 0, sizeof v);
            int16_t out[VF_BLOCK];
            double early = 0, late = 0;
            for (int blk = 0; blk < 13782; blk++) {                      /* 20 s */
                block(&v, aux, kv[a], kv[b], 16384, inc_of(nt), out);
                double sq = 0;
                for (int j = 0; j < VF_BLOCK; j++) sq += (double)out[j] * out[j];
                if (blk >= 689 && blk < 1378) early += sq;               /* second 1 .. 2 */
                if (blk >= 13093) late += sq;                            /* second 19 .. 20 */
                CHECK(state_max(&v) < VF_SMAX, "%s long run: a state reached its hold", nm);
            }
            const double d = 10 * log10((late + 1) / (early + 1));
            CHECK(fabs(d) < 0.5, "%s note %.0f harmonics %d timbre %d: level moved %.2f dB over 20 s", nm, nt, a, b, d);
        }

        /* 4. knobs jumping anywhere every block, the note too: nothing wraps (the sanitizer build says), the states
         *    stay inside their hold, and it still sounds afterwards */
        {
            static vf_voice v;
            memset(&v, 0, sizeof v);
            int16_t out[VF_BLOCK];
            srand(7);
            int32_t big = 0;
            for (int blk = 0; blk < 60000; blk++) {
                const int32_t h = rand() % 5 == 0 ? kv[rand() % 5] : rand() % 32768;
                const int32_t t = rand() % 5 == 0 ? kv[rand() % 5] : rand() % 32768;
                const int32_t o = rand() % 5 == 0 ? kv[rand() % 5] : rand() % 32768;
                block(&v, aux, h, t, o, inc_of(rand() % 141), out);
                if (rand() % 50 == 0) vf_voice_note(&v);
                if (state_max(&v) > big) big = state_max(&v);
            }
            CHECK(big <= VF_SMAX, "%s jumps: a state %.1f past its hold", nm, big / 2097152.0);
            double sq = 0;
            for (int blk = 0; blk < 200; blk++) {
                block(&v, aux, 16384, 16384, 16384, inc_of(60), out);
                if (blk >= 100) for (int j = 0; j < VF_BLOCK; j++) sq += (double)out[j] * out[j];
            }
            const stats ref = run(aux, 60, 16384, 16384, 16384, 100, 100);
            const double r = sqrt(sq / (100.0 * VF_BLOCK)) / 32768;
            CHECK(fabs(20 * log10(r / ref.rms)) < 0.5, "%s after jumps: rms %.4f, a fresh voice %.4f", nm, r, ref.rms);
            printf("%s: largest state under jumping knobs %.1f\n", nm, big / 2097152.0);
        }

        /* 5. each knob swept slowly end to end and back at the others' corners: block edges stay as smooth as the
         *    blocks' insides (the low square fading in and out, the second stage, the resonance, the cutoff) */
        for (int which = 0; which < 3; which++) for (int a = 0; a < 5; a += 2) for (int b = 0; b < 5; b += 2) {
            static vf_voice v;
            memset(&v, 0, sizeof v);
            int16_t out[VF_BLOCK], last = 0;
            double max_in = 1, max_edge = 0;
            for (int blk = 0; blk < 1400; blk++) {
                const int32_t x = blk < 700 ? blk * 32767 / 700 : (1400 - blk) * 32767 / 700;
                const int32_t h = which == 0 ? x : kv[a], t = which == 1 ? x : which == 0 ? kv[a] : kv[b];
                const int32_t o = which == 2 ? x : kv[b];
                block(&v, aux, h, t, o, inc_of(48), out);
                for (int j = 1; j < VF_BLOCK; j++) { const double d = fabs((double)out[j] - out[j - 1]); if (d > max_in) max_in = d; }
                if (blk) { const double d = fabs((double)out[0] - last); if (d > max_edge) max_edge = d; }
                last = out[VF_BLOCK - 1];
            }
            CHECK(max_edge < 1.5 * max_in, "%s sweep of knob %d at %d %d: block edge %.0f, inside %.0f", nm, which, a, b, max_edge, max_in);
        }
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
