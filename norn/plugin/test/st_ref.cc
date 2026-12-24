/* Norn's string against Plaits itself: Plaits' own string engine (float, 47,872 Hz, from the Mutable Instruments
 * checkout, one trigger so one of its three strings sounds, with voice.cc's limiter for its out_gain of -1) and Norn's
 * integer port (st_dsp.h, 88.2 kHz as the OP-1 hears it: no treble lift) at the same note and knobs. A pluck is a burst
 * of noise, so each setting is averaged over 48 plucks, each with its own noise in both engines (a harmonic's level in
 * one pluck is chance: 8 plucks leave bands 2 to 4 dB apart). A sanity check
 * on a few dozen settings, not a sweep. A FAIL on one band 5 dB or more under its neighbours is a band between two
 * partials (a stiff string's are not harmonic): nothing but the partials' skirts in it. Note 30 is under Plaits' lowest
 * string (46.9 Hz) and over Norn's (43.2 Hz). Modes:
 *   (none)  OUT: third-octave band levels (63 Hz .. 10 kHz) and loudness over the note's first 1.5 s
 *   aux     Plaits' AUX against Norn's, the same way over the first 0.8 s (the pluck is a period long)
 *   pitch   the plain string's period in both, in cents, and each engine's level after 1 s and after 6 s with morph
 *           at its top (the ring that never dies away)
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/st_ref.cc "$MI"/plaits/dsp/engine/string_engine.cc \
 *       "$MI"/plaits/dsp/physical_modelling/string_voice.cc "$MI"/plaits/dsp/physical_modelling/string.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_st_ref
 *   /tmp/norn_st_ref            the settings;   /tmp/norn_st_ref 60 0.5 0.75 0.5   one, band by band
 *   /tmp/norn_st_ref aux        /tmp/norn_st_ref pitch
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/string_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "stmlib/dsp/limiter.h"
extern "C" {
#include "st_dsp.h"
}

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5;
static int failures, verbose, runs = 48;
static uint32_t seed;
enum { M_OUT, M_AUX, M_PITCH };
static int mode = M_OUT;

static float ref_buf[48000 * 8], port_buf[88200 * 8];

static void fft(double *re, double *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double a = -2 * M_PI / len, wr = cos(a), wi = sin(a);
        for (int i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                const double ur = re[i + k], ui = im[i + k];
                const double vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                const double t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
    }
}

#define NB 23                                         /* third-octave bands from 63 Hz to 10 kHz */
static double band_lo(int b) { return 63.0 * pow(2.0, (b - 0.5) / 3.0); }

/* power per band (a sine of amplitude 1 = 0.5), Welch: Hann windows of n_fft, hop n_fft / 2 */
static void bands(const float *x, int n, double rate, double *out)
{
    const int nf = rate > 60000 ? 32768 : 16384;
    static double re[32768], im[32768], acc[16385];
    memset(acc, 0, sizeof acc);
    int frames = 0;
    double wsum = 0;
    for (int i = 0; i < nf; i++) { const double w = 0.5 - 0.5 * cos(2 * M_PI * i / nf); wsum += w * w; }
    for (int s = 0; s + nf <= n; s += nf / 2, frames++) {
        for (int i = 0; i < nf; i++) { re[i] = x[s + i] * (0.5 - 0.5 * cos(2 * M_PI * i / nf)); im[i] = 0; }
        fft(re, im, nf);
        for (int k = 0; k <= nf / 2; k++) acc[k] += re[k] * re[k] + im[k] * im[k];
    }
    for (int b = 0; b < NB; b++) out[b] = 0;
    for (int k = 1; k < nf / 2; k++) {
        const double hz = k * rate / nf;
        for (int b = 0; b < NB; b++)
            if (hz >= band_lo(b) && hz < band_lo(b + 1)) { out[b] += 2 * acc[k] / (frames * wsum * nf); break; }
    }
}

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[65536];
    memset(mem, 0, sizeof mem);
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::StringEngine e;
    e.Init(&alloc);
    e.Reset();
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * an_s) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    stmlib::Limiter lim;                              /* voice.cc's ChannelPostProcessor for out_gain -1 */
    lim.Init();
    for (int i = 0; i < 48; i += 12) {                /* the note's pitch into the engine's delay first, as a held CV */
        p.trigger = plaits::TRIGGER_LOW;
        e.Render(p, out, aux, 12, &env);
    }
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        e.Render(p, out, aux, 12, &env);
        if (mode == M_AUX) { for (int j = 0; j < 12; j++) out[j] = aux[j] * 0.8f; }   /* aux_gain 0.8 */
        else lim.Process(1.0f, out, 12);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = out[j] > 1 ? 1 : out[j] < -1 ? -1 : out[j];   /* Clip16 */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * an_s) / ST_BLOCK * ST_BLOCK;
    int16_t out[ST_BLOCK];
    static int32_t mem[ST_MEM];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static st_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    st_voice_note(&v);
    st_knobs k;
    st_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += ST_BLOCK) {
        if (mode == M_AUX) st_render_aux(&v, &k, ST_BLOCK, 32767, out, 0); else st_render(&v, &k, ST_BLOCK, 32767, out, mem);
        for (int j = 0; j < ST_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    double a[NB] = { 0 }, b[NB] = { 0 };
    for (int run = 0; run < runs; run++) {
        seed = (uint32_t)run + 1;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        if (mode == M_AUX) {                          /* half a window of silence before the pluck */
            const int pr = 8192, pp = 16384;
            memmove(ref_buf + pr, ref_buf, nr * sizeof(float)); memset(ref_buf, 0, pr * sizeof(float)); nr += pr;
            memmove(port_buf + pp, port_buf, np * sizeof(float)); memset(port_buf, 0, pp * sizeof(float)); np += pp;
        }
        if (run == 0 && getenv("REF_DUMP")) {         /* the first pluck of each, raw floats, for a closer look */
            FILE *f = fopen("/tmp/st_ref.f32", "wb"); fwrite(ref_buf, sizeof(float), nr, f); fclose(f);
            f = fopen("/tmp/st_port.f32", "wb"); fwrite(port_buf, sizeof(float), np, f); fclose(f);
        }
        double x[NB], y[NB];
        bands(ref_buf, nr, REF_RATE, x);
        bands(port_buf, np, PORT_RATE, y);
        for (int i = 0; i < NB; i++) { a[i] += x[i] / runs; b[i] += y[i] / runs; }
    }
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * 1e-3) continue;              /* the bands within 30 dB of the loudest */
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d);
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    const int bad = rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0;
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

/* the period by autocorrelation near the expected one, in seconds */
static double period(const float *x, int n, double rate, double expect_s)
{
    double best = -1e30, c[3]; int at = 0;
    const int lo = (int)(expect_s * rate * 0.94), hi = (int)(expect_s * rate * 1.06) + 1;
    for (int pass = 0; pass < 2; pass++)
        for (int lag = pass ? at - 1 : lo; lag <= (pass ? at + 1 : hi); lag++) {
            double s = 0;
            for (int i = 0; i + lag < n; i++) s += (double)x[i] * x[i + lag];
            if (pass) c[lag - at + 1] = s; else if (s > best) { best = s; at = lag; }
            if (pass && lag == at + 1) break;
        }
    return (at + 0.5 * (c[0] - c[2]) / (c[0] - 2 * c[1] + c[2])) / rate;
}
static double level(const float *x, int n) { double s = 0; for (int i = 0; i < n; i++) s += (double)x[i] * x[i]; return 10 * log10(s / n + 1e-20); }

static void pitch(double note)
{
    an_s = 7; seed = 5;
    const double ex = 1.0 / (440.0 * pow(2.0, (note - 69) / 12));
    const int nr = render_ref(note, 0.25f, 0.6f, 1.0f), np = render_port(note, 0.25f, 0.6f, 1.0f);
    const int r1 = (int)REF_RATE, p1 = (int)PORT_RATE;
    const double pr = period(ref_buf + r1, r1, REF_RATE, ex), pp = period(port_buf + p1, p1, PORT_RATE, ex);
    printf("note %3.0f: Plaits %+6.2f cents, Norn %+6.2f cents; level at 1 s and 6 s: Plaits %6.1f %6.1f dB, Norn %6.1f %6.1f dB\n",
           note, 1200 * log2(ex / pr), 1200 * log2(ex / pp), level(ref_buf + r1, r1 / 2), level(ref_buf + nr - r1 / 2, r1 / 2),
           level(port_buf + p1, p1 / 2), level(port_buf + np - p1 / 2, p1 / 2));
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { mode = M_AUX; an_s = 0.8; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "pitch")) { mode = M_PITCH; argc--; argv++; }
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (mode == M_PITCH) { for (double n = 24; n <= 108; n += (argc > 1 ? atof(argv[1]) : 12)) pitch(n); return 0; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    static const float set[][4] = {                   /* note, harmonics, timbre, morph */
        { 36, 0.25f, 0.5f, 0.5f }, { 48, 0.25f, 0.5f, 0.5f }, { 60, 0.25f, 0.5f, 0.5f }, { 72, 0.25f, 0.5f, 0.5f },
        { 84, 0.25f, 0.5f, 0.5f }, { 60, 0.25f, 0.0f, 0.5f }, { 60, 0.25f, 1.0f, 0.5f }, { 60, 0.25f, 0.5f, 0.0f },
        { 60, 0.25f, 0.5f, 0.9f }, { 48, 0.0f, 0.5f, 0.7f }, { 60, 0.0f, 0.8f, 0.7f }, { 72, 0.1f, 0.5f, 0.5f },
        { 36, 0.4f, 0.5f, 0.7f }, { 48, 0.5f, 0.5f, 0.7f }, { 60, 0.5f, 0.8f, 0.5f }, { 72, 0.6f, 0.5f, 0.7f },
        { 48, 0.75f, 0.5f, 0.7f }, { 60, 0.9f, 0.5f, 0.7f }, { 60, 1.0f, 0.7f, 0.7f }, { 36, 1.0f, 0.5f, 0.5f },
        { 84, 0.5f, 0.5f, 0.5f }, { 96, 0.25f, 0.7f, 0.7f }, { 30, 0.25f, 0.6f, 0.7f }, { 24, 0.25f, 0.6f, 0.7f },
    };
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) {
        if (mode == M_AUX && i >= 8) break;
        compare(set[i][0], set[i][1], set[i][2], set[i][3]);
    }
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
