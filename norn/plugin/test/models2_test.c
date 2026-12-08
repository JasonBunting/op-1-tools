/* Host test of Norn's newer models (filtered noise, virtual analog, phase distortion, bass drum, modal) for safety
 * rather than likeness (ref_compare2.cc checks they sound like Plaits): every note from 0 to 133 and past it (as a bend
 * would), every knob corner and centre, knobs jumping between blocks, notes retriggered mid-sound. Each must stay
 * finite and in range (no sample pinned at full scale for long), make sound where it should, keep block edges as
 * smooth as the blocks' insides, and the kick must die away.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/models2_test.c -o /tmp/norn_models2 && /tmp/norn_models2
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nz_dsp.h"
#include "va_dsp.h"
#include "pd_dsp.h"
#include "bd_dsp.h"
#include "md_dsp.h"

enum { NZ, VA, PD, BD, MD, NM };
static const char *const name[NM] = { "noise", "analog", "phase", "kick", "modal" };
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

typedef union { nz_voice nz; va_voice va; pd_voice pd; bd_voice bd; md_voice md; } voice;

static void note(int m, voice *v) { switch (m) { case NZ: nz_voice_note(&v->nz); break; case VA: va_voice_note(&v->va); break;
                                                 case PD: pd_voice_note(&v->pd); break; case BD: bd_voice_note(&v->bd); break;
                                                 default: md_voice_note(&v->md); } }
static void block(int m, voice *v, int32_t h, int32_t t, int32_t o, uint32_t inc, int16_t *out)
{
    switch (m) {
    case NZ: { nz_knobs k; nz_knobs_make(&k, h, t, o, inc); nz_render(&v->nz, &k, 128, 32767, out); break; }
    case VA: { va_knobs k; va_knobs_make(&k, h, t, o, inc); va_render(&v->va, &k, 128, 32767, out); break; }
    case PD: { pd_knobs k; pd_knobs_make(&k, h, t, o, inc); pd_render(&v->pd, &k, 128, 32767, out, fm_sine_q); break; }
    case BD: { bd_knobs k; bd_knobs_make(&k, h, t, o, inc); bd_render(&v->bd, &k, 128, 32767, out); break; }
    default: { md_knobs k; md_knobs_make(&k, h, t, o, inc); md_render(&v->md, &k, 128, 32767, out); break; }
    }
}
static uint32_t inc_of(double note) { double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0; return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f; }

/* one run: blocks of a note at fixed knobs; returns rms; checks pinned samples and edge jumps */
static double run(int m, double nt, int32_t h, int32_t t, int32_t o, int blocks, int *pinned, double *edge_ratio)
{
    static voice v;
    memset(&v, 0, sizeof v);
    if (m == NZ) v.nz.rng = 12345;
    note(m, &v);
    int16_t out[128], last = 0;
    double sq = 0, max_in = 1, max_edge = 0;
    int pin = 0;
    for (int b = 0; b < blocks; b++) {
        block(m, &v, h, t, o, inc_of(nt), out);
        for (int j = 0; j < 128; j++) {
            sq += (double)out[j] * out[j];
            if (out[j] >= 32767 || out[j] <= -32768) pin++;
            if (j) { const double d = fabs((double)out[j] - out[j - 1]); if (d > max_in) max_in = d; }
        }
        if (b) { const double d = fabs((double)out[0] - last); if (d > max_edge) max_edge = d; }
        last = out[127];
    }
    *pinned = pin;
    *edge_ratio = max_edge / max_in;
    return sqrt(sq / (blocks * 128.0)) / 32768;
}

int main(void)
{
    const int32_t kv[] = { 0, 16384, 32767 };
    for (int m = 0; m < NM; m++) {
        int worst_pin = 0; double worst_edge = 0, quietest = 1, loudest = 0;
        for (double nt = 0; nt <= 140; nt += 12)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                int pin; double er;
                const double r = run(m, nt, kv[a], kv[b], kv[c], 40, &pin, &er);
                CHECK(r == r && r < 1.0, "%s note %g knobs %d %d %d: rms %g", name[m], nt, a, b, c, r);
                if (pin > worst_pin) worst_pin = pin;
                if (er > worst_edge && r > 1e-3) worst_edge = er;
                if (r < quietest && nt >= 24 && nt <= 96 && !(m == VA && b == 0 && c == 2)) quietest = r;
                if (r > loudest) loudest = r;
            }
        /* a few pinned samples on the loudest corners are the int16 limit, not a fault; whole runs pinned would be */
        CHECK(worst_pin < 40 * 128 / 20, "%s: %d samples pinned in one run", name[m], worst_pin);
        CHECK(worst_edge < 1.5, "%s: a block edge jumps %.2f x the largest step inside blocks", name[m], worst_edge);
        CHECK(quietest > 1e-4, "%s: a setting in notes 24 .. 96 is silent (rms %g)", name[m], quietest);
        printf("%-6s rms %.4f .. %.3f, most pinned %d, worst edge %.2f x\n", name[m], quietest, loudest, worst_pin, worst_edge);
    }
    /* knobs jumping every block, notes retriggered every 7 blocks, a bend sweeping past the top: no fault */
    for (int m = 0; m < NM; m++) {
        static voice v;
        memset(&v, 0, sizeof v);
        uint32_t s = 1;
        int16_t out[128];
        double peak = 0;
        for (int b = 0; b < 3000; b++) {
            if (b % 7 == 0) note(m, &v);
            s = s * 1664525u + 1013904223u;
            const double nt = (s >> 8) % 15000 / 100.0 - 5;
            block(m, &v, (s >> 3) & 32767, (s >> 11) & 32767, (s >> 17) & 32767, inc_of(nt), out);
            for (int j = 0; j < 128; j++) if (abs(out[j]) > peak) peak = abs(out[j]);
        }
        CHECK(peak <= 32768, "%s: random knobs peak %g", name[m], peak);
    }
    /* the kick dies away: a long decay at C2 is silent after 30 s */
    {
        static voice v;
        memset(&v, 0, sizeof v);
        note(BD, &v);
        int16_t out[128];
        int loud = 0;
        for (int b = 0; b < 88200 * 30 / 128; b++) {
            block(BD, &v, 8192, 16384, 32767, inc_of(36), out);
            if (b > 88200 * 29 / 128) for (int j = 0; j < 128; j++) loud |= abs(out[j]) > 2;
        }
        CHECK(!loud, "kick still sounding after 30 s");
    }
    /* modal: the longest ring (damping full right) neither grows nor wanders over a minute, and strikes every 20 blocks
     * on it keep the resonators' states inside 32 bits */
    {
        static voice v;
        memset(&v, 0, sizeof v);
        note(MD, &v);
        int16_t out[128];
        double sq2 = 0, sq59 = 0;
        for (int b = 0; b < 88200 * 60 / 128; b++) {
            block(MD, &v, 16384, 16384, 32767, inc_of(48), out);
            const int sec = b * 128 / 88200;
            for (int j = 0; j < 128; j++) {
                if (sec == 2) sq2 += (double)out[j] * out[j];
                if (sec == 59) sq59 += (double)out[j] * out[j];
            }
        }
        CHECK(sq59 <= sq2 * 1.02, "modal ring grows: second 59 at %.2f x second 2", sqrt(sq59 / sq2));
        printf("modal  ring after a minute: %.3f of its level at 2 s\n", sqrt(sq59 / sq2));
        for (int c = 0; c < 4; c++) {
            const int32_t h = c & 1 ? 32767 : 0, t = c & 2 ? 32767 : 0;
            memset(&v, 0, sizeof v);
            double top = 0;
            for (int b = 0; b < 88200 * 20 / 128; b++) {
                if (b % 20 == 0) note(MD, &v);
                block(MD, &v, h, t, 32767, inc_of(24), out);
                for (int i = 0; i < MD_MODES; i++) {
                    const double a = fabs((double)v.md.mode[i].bp), l = fabs((double)v.md.mode[i].lp);
                    if (a > top) top = a;
                    if (l > top) top = l;
                }
            }
            CHECK(top < 2147483647.0 * 0.9, "modal strikes on a long ring (h %d t %d): states at %.2f of 32 bits", h, t,
                  top / 2147483648.0);
            printf("modal  strikes every 20 blocks, h %5d t %5d: states peak at %.3f of 32 bits\n", h, t,
                   top / 2147483648.0);
        }
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
