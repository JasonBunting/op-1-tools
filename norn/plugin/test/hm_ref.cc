/* Norn's harmonic model against Plaits itself, harmonic by harmonic: Plaits' additive engine (float, 47,872 Hz, from
 * the Mutable Instruments checkout) and Norn's integer port (hm_dsp.h, 88.2 kHz) at the same note and knobs, both
 * started from nothing. Each harmonic's level is read by a windowed correlation at its exact frequency over an_s
 * seconds after skip_s, so every one of the 24 (AUX: 12) is scored on its own, and so is the loudness.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/hm_ref.cc "$MI"/plaits/dsp/engine/additive_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc -o /tmp/norn_hm_ref
 *   /tmp/norn_hm_ref                    every setting, OUT;   /tmp/norn_hm_ref aux   the same for AUX
 *   /tmp/norn_hm_ref 60 0.5 0.5 0.5     one setting, harmonic by harmonic (aux first for AUX)
 *   /tmp/norn_hm_ref move               the knobs jump after a second: the levels 10 .. 60 ms and 0.3 .. 0.5 s later,
 *                                       where the smoother is still on its way (aux first for AUX)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/additive_engine.h"
#include "stmlib/dsp/dsp.h"
#include "hm_dsp.h"
#include "fm_tables.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.0, skip_s = 1.0;
static int failures, verbose, aux_mode, shown;
static int moved;                                     /* "move": the knobs become to[] after move_s */
static float to[3];
static const double move_s = 1.0;

static float ref_buf[48000 * 8], port_buf[88200 * 8];

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[16384];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::AdditiveEngine e;
    e.Init(&alloc);
    e.Reset();
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    p.trigger = plaits::TRIGGER_LOW;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    for (int i = 0; i < n; i += 12) {
        if (moved && i >= (int)(REF_RATE * move_s)) { p.harmonics = to[0]; p.timbre = to[1]; p.morph = to[2]; }
        e.Render(p, out, aux, 12, &env);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = (aux_mode ? aux[j] : out[j]) * 0.8f;   /* out_gain, aux_gain */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t f = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    static int32_t inc[HM_BLOCK];
    for (int j = 0; j < HM_BLOCK; j++) inc[j] = (int32_t)f;
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / HM_BLOCK * HM_BLOCK;
    static hm_voice v;
    memset(&v, 0, sizeof v);
    hm_voice_note(&v);
    hm_knobs k;
    hm_knobs_make(&k, (int32_t)(harm * 32767), (int32_t)(timbre * 32767), (int32_t)(morph * 32767), f);
    int16_t out[HM_BLOCK];
    for (int i = 0; i < n; i += HM_BLOCK) {
        if (moved && i >= (int)(PORT_RATE * move_s))
            hm_knobs_make(&k, (int32_t)(to[0] * 32767), (int32_t)(to[1] * 32767), (int32_t)(to[2] * 32767), f);
        if (aux_mode) hm_render_aux(&v, &k, inc, HM_BLOCK, 32767, out, fm_sine_q);
        else hm_render(&v, &k, inc, HM_BLOCK, 32767, out, fm_sine_q);
        for (int j = 0; j < HM_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

/* the amplitude of the line at hz in x (Hann window: a sine of amplitude 1 reads 1) */
static double line(const float *x, int n, double rate, double hz)
{
    double re = 0, im = 0, ws = 0;
    const double w = 2 * M_PI * hz / rate, c = cos(w), s = sin(w);
    double cr = 1, ci = 0;
    for (int i = 0; i < n; i++) {
        const double h = 0.5 - 0.5 * cos(2 * M_PI * i / n);
        re += x[i] * h * cr; im += x[i] * h * ci; ws += h;
        const double t = cr * c - ci * s; ci = cr * s + ci * c; cr = t;
    }
    return 2 * sqrt(re * re + im * im) / ws;
}

static void compare(double note, float harm, float timbre, float morph)
{
    /* both get the knob the OP-1 has, a whole number of 32767ths: with many bumps a harmonic can sit in a dip where
     * the 0.00002 between 16383 / 32767 and a half is decibels */
    harm = (int32_t)(harm * 32767) / 32767.0f; timbre = (int32_t)(timbre * 32767) / 32767.0f;
    morph = (int32_t)(morph * 32767) / 32767.0f;
    for (int i = 0; i < 3; i++) to[i] = (int32_t)(to[i] * 32767) / 32767.0f;
    const int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    const double f0 = 440.0 * pow(2.0, (note - 69) / 12);
    const int nh = aux_mode ? 12 : 24;
    double a[24], b[24], top = 0, ta = 0, tb = 0;
    for (int h = 0; h < nh; h++) {
        const double hz = f0 * (h + 1);
        a[h] = hz < REF_RATE / 2 ? line(ref_buf + sr, nr - sr, REF_RATE, hz) : 0;
        b[h] = hz < PORT_RATE / 2 ? line(port_buf + sp, np - sp, PORT_RATE, hz) : 0;
        if (a[h] > top) top = a[h];
        ta += a[h] * a[h]; tb += b[h] * b[h];
    }
    double sq = 0, worst = 0; int n = 0, worst_h = 0;
    for (int h = 0; h < nh; h++) {
        const double da = 20 * log10(a[h] + 1e-12), db = 20 * log10(b[h] + 1e-12);
        /* within 40 dB of the loudest, and over -60 dB of full scale: the port's levels are 16-bit, and at Norn's
         * gain a harmonic under that is less than one step of the OP-1's output */
        const int scored = a[h] >= top * 0.01 && a[h] >= 1e-3;
        if (verbose) printf("    h%-2d %8.0f Hz  %8.2f  %8.2f dB  (%+.2f)%s\n", h + 1, f0 * (h + 1), da, db, db - da, scored ? "" : "  -");
        if (!scored) {                                                 /* a quiet one must stay quiet: 34 dB under the loudest */
            if (a[h] < top * 0.01 && b[h] > top * 0.02) { worst = 99; worst_h = h; }
            continue;
        }
        const double d = db - da;
        sq += d * d; n++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_h = h; }
    }
    const double rmsd = n ? sqrt(sq / n) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    /* harmonics within 0.5 dB rms, none past 1.5 dB, loudness within 0.5 dB */
    /* where Plaits is silent (every harmonic past its Nyquist, or faded out), so must the port be: under -60 dB */
    const int bad = top < 1e-4 ? tb > 2e-6 : rmsd > 0.5 || fabs(worst) > 1.5 || fabs(loud) > 0.5;
    if (bad || verbose || shown)
        printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, harmonics rms %4.2f dB, worst %+5.2f dB at h%d (level %.1f dB)\n",
               bad ? "FAIL" : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, worst_h + 1, 10 * log10(ta / 2 + 1e-20));
    failures += bad;
}

int main(int argc, char **argv)
{
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (getenv("REF_SKIP")) skip_s = atof(getenv("REF_SKIP"));
    if (an_s + skip_s > 7.5) an_s = 7.5 - skip_s;
    if (getenv("REF_ALL")) shown = 1;
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc > 1 && !strcmp(argv[1], "move")) {
        /* from, to (harmonics, timbre, morph): tall windows (the levels follow at once) and low ones (slowly) */
        static const float mv[][6] = { { 0, 0.2f, 0.5f, 0, 0.8f, 0.5f }, { 0.3f, 0.5f, 0.2f, 0.3f, 0.5f, 0.9f },
                                       { 0.5f, 0.3f, 0.7f, 0.9f, 0.6f, 0.4f }, { 0.75f, 0.5f, 1, 0.75f, 0.45f, 1 },
                                       { 1, 0.1f, 0.8f, 1, 0.9f, 0.8f }, { 0.9f, 0.5f, 1, 0.6f, 0.52f, 1 },
                                       { 0, 0, 0, 1, 1, 1 }, { 1, 1, 1, 0, 0, 0 } };
        moved = 1; shown = 1;
        for (int w = 0; w < 2; w++) {
            skip_s = move_s + (w ? 0.3 : 0.01); an_s = w ? 0.2 : 0.05;
            printf("%s after the jump:\n", w ? "0.3 .. 0.5 s" : "10 .. 60 ms");
            for (const float *m : mv) { to[0] = m[3]; to[1] = m[4]; to[2] = m[5]; compare(w ? 60 : 72, m[0], m[1], m[2]); }
        }
        printf(failures ? "%d FAILED\n" : "all match\n", failures);
        return failures != 0;
    }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const double notes[] = { 36, 60, 72, 84 };
    const float v[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    int count = 0;
    for (double n : notes) for (float h : v) for (float t : v) for (float m : v) { compare(n, h, t, m); count++; }
    printf(failures ? "%d of %d FAILED\n" : "all match (%d settings)\n", failures ? failures : count, count);
    return failures != 0;
}
