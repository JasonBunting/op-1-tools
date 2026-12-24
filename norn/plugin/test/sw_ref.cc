/* Norn's swarm against Plaits itself, by third-octave band levels (63 Hz .. 10 kHz, Welch-averaged spectra) and
 * loudness: Plaits' own engine (float, 47,872 Hz, from the Mutable Instruments checkout, TRIG unpatched, with voice.cc's
 * limiter for its out_gain of -3) and Norn's integer port (sw_dsp.h, 88.2 kHz) at the same note and knobs. The model is
 * random, so each setting is averaged over several runs, each with its own noise in both engines. Plaits is run
 * first for two of its slowest grains (not kept): fresh from Reset its first grain is the same every time, and Norn
 * starts a note where Plaits is after a while. With harmonics above 0 a band's level depends on which pitches the
 * grains happened to take: a setting is run until about 3,000 grains have gone by in each engine (up to 12 s x 30);
 * with timbre at 0 (about 2.5 grains a second) that is out of reach, and the setting is shown ("-") but not scored
 * unless harmonics is 0.
 *   (none)  OUT        aux  Plaits' AUX against Norn's
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/sw_ref.cc "$MI"/plaits/dsp/engine/swarm_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_sw_ref
 *   /tmp/norn_sw_ref            every setting;   /tmp/norn_sw_ref 60 0.5 0.75 0.5   one, band by band (aux first for AUX)
 *   REF_SEED=n: other noise in both, to tell chance from a difference; REF_RUNS, REF_SECONDS: more of it
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/swarm_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "stmlib/dsp/limiter.h"
#include "sw_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 4, skip_s = 0.25;
static double warm_s;                             /* Plaits runs this long first (not kept) */
static int failures, scored, unscored, verbose, runs = 8;
static uint32_t seed, seed0;                       /* REF_SEED: other noise, to tell chance from a difference */
enum { M_OUT, M_AUX };
static int mode = M_OUT;

static float ref_buf[48000 * 13], port_buf[88200 * 13];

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
    static char mem[32768];
    memset(mem, 0, sizeof mem);
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::SwarmEngine e;
    e.Init(&alloc);
    e.Reset();
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    p.trigger = plaits::TRIGGER_UNPATCHED;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12, warm = (int)(REF_RATE * warm_s) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    stmlib::Limiter lim;                              /* voice.cc's ChannelPostProcessor for out_gain -3 */
    lim.Init();
    for (int i = -warm; i < n; i += 12) {
        e.Render(p, out, aux, 12, &env);
        if (mode == M_AUX) memcpy(out, aux, sizeof out);                          /* aux_gain 1 */
        else lim.Process(3.0f, out, 12);
        if (i >= 0) for (int j = 0; j < 12; j++) ref_buf[i + j] = out[j] > 1 ? 1 : out[j] < -1 ? -1 : out[j];   /* Clip16 */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / SW_BLOCK * SW_BLOCK;
    int16_t out[SW_BLOCK];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static sw_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    sw_voice_note(&v);
    sw_knobs k;
    sw_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += SW_BLOCK) {
        if (mode == M_AUX) sw_render_aux(&v, &k, SW_BLOCK, 32767, out, fm_sine_q);
        else sw_render(&v, &k, SW_BLOCK, 32767, out, fm_sine_q);
        for (int j = 0; j < SW_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    /* grains a second: eight oscillators x Plaits' density x the mean of 0.5 .. 2 */
    const double fd = 440.0 * pow(2.0, (120 * timbre - 69) / 12.0), rate = 8 * fd * 0.025 * 1.25;
    const double keep_an = an_s; const int keep_runs = runs;
    warm_s = 0.25 + fmin(40.0, 2 / (fd * 0.025 * 0.5));
    const double need = harm > 0.01f ? 3000 : 100;
    if (rate * an_s * runs < need) {
        an_s = 12;
        runs = (int)ceil(need / (rate * an_s));
        if (runs > 30) runs = 8;                      /* out of reach: shown, not scored */
    }
    const double grains = rate * an_s * runs;
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    double a[NB] = { 0 }, b[NB] = { 0 };
    for (int run = 0; run < runs; run++) {
        seed = (uint32_t)run + 1 + seed0;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        double x[NB], y[NB];
        bands(ref_buf + sr, nr - sr, REF_RATE, x);
        bands(port_buf + sp, np - sp, PORT_RATE, y);
        for (int i = 0; i < NB; i++) { a[i] += x[i] / runs; b[i] += y[i] / runs; }
    }
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * 1e-4) continue;              /* the bands within 40 dB of the loudest */
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d);
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    const int sparse = harm > 0.01f && grains < 2900; /* too few grains to tell: shown, not scored */
    const int silent = ta < 1e-9 && tb < 1e-9;        /* AUX at the top: both faded out */
    const int bad = !sparse && !silent && (rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0);
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz (%.0f grains)\n",
           bad ? "FAIL" : sparse ? "-   " : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0), grains);
    failures += bad; scored += !sparse; unscored += sparse;
    an_s = keep_an; runs = keep_runs;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { mode = M_AUX; argc--; argv++; }
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (an_s > 12) an_s = 12;
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (getenv("REF_SEED")) seed0 = (uint32_t)atoi(getenv("REF_SEED")) * 1000u;
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const double notes[] = { 36, 60, 72, 84 };
    const float v[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    for (double n : notes) for (float h : v) for (float t : v) for (float m : v) compare(n, h, t, m);
    printf("%d scored, %d failed, %d not scored\n", scored, failures, unscored);
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
