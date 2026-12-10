/* Host test of every model's AUX output (Plaits' second output; blue's page 2) for safety rather than likeness
 * (ref_compare.cc and ref_compare2.cc, run with "aux", check they sound like Plaits): every note from 0 to 132 and
 * past it (as a bend would), every knob corner and centre, knobs jumping between blocks, notes retriggered mid-sound,
 * and the output and the model switched mid-note as norn.c does it (the voice cleared and started again). Each must
 * stay finite and in range (no run pinned at full scale), make sound where it should, keep block edges as smooth as
 * the blocks' insides, and the two struck ones (kick, modal) must die away.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/aux_test.c -lm -o /tmp/norn_aux && /tmp/norn_aux
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ws_dsp.h"
#include "fm_dsp.h"
#include "fm_tables.h"
#include "gr_dsp.h"
#include "wt_dsp.h"
#include "nz_dsp.h"
#include "va_dsp.h"
#include "pd_dsp.h"
#include "bd_dsp.h"
#include "md_dsp.h"

enum { WS, FM, GR, WT, NZ, VA, PD, BD, MD, NM };
static const char *const name[NM] = { "shaper", "fm", "formant", "terrain", "noise", "analog", "phase", "kick", "modal" };
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

typedef union {
    ws_voice ws; fm_voice fm; gr_voice gr; gz_voice gz; wt_voice wt; nz_voice nz; va_voice va; pd_voice pd;
    bd_voice bd; bdx_voice bdx; md_voice md;
} voice;

/* norn.c's pl_start for a model's AUX: fresh (the state cleared: a new model or output) or a retrigger */
static void start(int m, voice *v, int fresh)
{
    if (fresh) { memset(v, 0, sizeof *v); if (m == VA) va_voice_aux_init(&v->va); }
    switch (m) {
    case WS: ws_voice_note(&v->ws); break;
    case FM: fm_voice_note(&v->fm); break;
    case GR: gz_voice_note(&v->gz); break;
    case WT: wt_voice_note(&v->wt); break;
    case NZ: nz_voice_note(&v->nz); break;
    case VA: va_voice_note(&v->va); break;
    case PD: pd_voice_note(&v->pd); break;
    case BD: bdx_voice_note(&v->bdx); break;
    default: md_voice_note(&v->md); break;
    }
}
/* norn.c's pl_render_aux */
static void block(int m, voice *v, int32_t h, int32_t t, int32_t o, uint32_t f, int16_t *out)
{
    int32_t inc[128];
    for (int j = 0; j < 128; j++) inc[j] = (int32_t)f;
    const int16_t *tab = fm_sine_q;
    switch (m) {
    case WS: { ws_knobs k; ws_knobs_make(&k, h, t, o, f); ws_render_aux(&v->ws, &k, inc, 128, 32767, out, tab); break; }
    case FM: { fm_knobs k; fm_knobs_make(&k, h, t, o, f); fm_render_aux(&v->fm, &k, inc, 128, 32767, out, tab); break; }
    case GR: { gz_knobs k; gz_knobs_make(&k, h, t, o, f, tab); gz_render(&v->gz, &k, inc, 128, 32767, out, tab); break; }
    case WT: { wt_knobs k; wt_knobs_make(&k, h, t, o, f); wt_render_aux(&v->wt, &k, inc, 128, 32767, out, tab); break; }
    case NZ: { nz_knobs k; nz_knobs_make_aux(&k, h, t, o, f); nz_render_aux(&v->nz, &k, 128, 32767, out); break; }
    case VA: { va_knobs k; va_knobs_make_aux(&k, h, t, o, f); va_render_aux(&v->va, &k, 128, 32767, out); break; }
    case PD: { pd_knobs k; pd_knobs_make(&k, h, t, o, f); pd_render_aux(&v->pd, &k, 128, 32767, out, tab); break; }
    case BD: { bdx_knobs k; bdx_knobs_make(&k, h, t, o, f); bdx_render(&v->bdx, &k, 128, 32767, out, tab); break; }
    default: { md_knobs k; md_knobs_make(&k, h, t, o, f); md_render_aux(&v->md, &k, 128, 32767, out); break; }
    }
}
static uint32_t inc_of(double note) { double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0; return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f; }

/* one run: blocks of a note at fixed knobs; returns rms; counts pinned samples, compares edge jumps to inside ones */
static double run(int m, double nt, int32_t h, int32_t t, int32_t o, int blocks, int *pinned, double *edge_ratio)
{
    static voice v;
    start(m, &v, 1);
    if (m == NZ) v.nz.rng = 12345;
    int16_t out[128], last = 0;
    double sq = 0, max_in = 1, max_edge = 0;
    int pin = 0;
    for (int b = 0; b < blocks; b++) {
        block(m, &v, h, t, o, inc_of(nt), out);
        for (int j = 0; j < 128; j++) {
            sq += (double)out[j] * out[j];
            if (out[j] >= 32767 || out[j] <= -32767) pin++;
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
        int qa = 0, qb = 0, qc = 0; double qn = 0;
        for (double nt = 0; nt <= 140; nt += 12)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                int pin; double er;
                const double r = run(m, nt, kv[a], kv[b], kv[c], 40, &pin, &er);
                CHECK(r == r && r < 1.0, "%s note %g knobs %d %d %d: rms %g", name[m], nt, a, b, c, r);
                if (pin > worst_pin) worst_pin = pin;
                if (er > worst_edge && r > 1e-3) worst_edge = er;
                if (r < quietest && nt >= 24 && nt <= 96) { quietest = r; qa = a; qb = b; qc = c; qn = nt; }
                if (r > loudest) loudest = r;
            }
        printf("%-7s rms %.5f (note %g, knobs %d %d %d) .. %.3f, most pinned %d of %d, worst edge %.2f x\n", name[m],
               quietest, qn, qa, qb, qc, loudest, worst_pin, 40 * 128, worst_edge);
        /* a few pinned samples on the loudest corners are the int16 limit, not a fault; whole runs pinned would be.
         * Terrain's AUX is a full-scale sine that can sit off centre: past the DC blocker it reaches 1.4 x full scale
         * at this test's gain (Plaits clips it there too; at the plugin's gain, a fifth of this, it has the room) */
        CHECK(worst_pin < 40 * 128 / (m == WT ? 5 : 20), "%s: %d samples pinned in one run", name[m], worst_pin);
        CHECK(worst_edge < 1.5, "%s: a block edge jumps %.2f x the largest step inside blocks", name[m], worst_edge);
        CHECK(quietest > 1e-4, "%s: a setting in notes 24 .. 96 is silent (rms %g)", name[m], quietest);
    }
    /* knobs jumping every block, notes retriggered every 7 blocks, a bend sweeping past the top: no fault */
    for (int m = 0; m < NM; m++) {
        static voice v;
        start(m, &v, 1);
        uint32_t s = 1;
        int16_t out[128];
        for (int b = 0; b < 3000; b++) {
            if (b % 7 == 0) start(m, &v, 0);
            s = s * 1664525u + 1013904223u;
            const double nt = (s >> 8) % 15000 / 100.0 - 5;
            block(m, &v, (s >> 3) & 32767, (s >> 11) & 32767, (s >> 17) & 32767, inc_of(nt), out);
        }
        /* and it still sounds afterwards (nothing stuck): a plain note, struck again */
        start(m, &v, 0);
        double sq = 0;
        for (int b = 0; b < 40; b++) {
            block(m, &v, 16384, 16384, 16384, inc_of(60), out);
            for (int j = 0; j < 128; j++) sq += (double)out[j] * out[j];
        }
        CHECK(sqrt(sq / (40 * 128.0)) / 32768 > 1e-4, "%s: silent after random knobs and retriggers", name[m]);
    }
    /* the model switched every few blocks on one voice, as blue's two pages can: each start clears the voice */
    {
        static voice v;
        uint32_t s = 7;
        int16_t out[128];
        int m = 0;
        for (int b = 0; b < 20000; b++) {
            s = s * 1664525u + 1013904223u;
            if (b % 5 == 0) { m = (int)((s >> 9) % NM); start(m, &v, 1); }
            block(m, &v, (s >> 3) & 32767, (s >> 11) & 32767, (s >> 17) & 32767, inc_of((s >> 8) % 12000 / 100.0), out);
        }
    }
    /* the two struck ones die away: the kick's longest decay at C2 is silent after 30 s, modal's strike after 2 s */
    for (int m = BD; m <= MD; m++) {
        static voice v;
        start(m, &v, 1);
        int16_t out[128];
        const int secs = m == BD ? 30 : 2;
        int loud = 0;
        for (int b = 0; b < 88200 * secs / 128; b++) {
            block(m, &v, 8192, 16384, 32767, inc_of(36), out);
            if (b > 88200 * (secs - 1) / 128) for (int j = 0; j < 128; j++) loud |= abs(out[j]) > 2;
        }
        CHECK(!loud, "%s still sounding after %d s", name[m], secs);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
