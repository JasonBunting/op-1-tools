/* Norn's hi-hat against Plaits itself: Plaits' own HiHatEngine (float, 47,872 Hz, from the Mutable Instruments
 * checkout) and Norn's integer port (hh_dsp.h, 88.2 kHz) at the same note and knobs, the whole hit from the strike.
 * Compared, over several runs with their own noise: third-octave band levels (63 Hz .. 10 kHz scored, 12.5 and 16 kHz
 * shown), loudness, and the decay: how long the hit's level takes to fall 20 dB and 40 dB from its peak. The method
 * is test/ref_compare2.cc's (its kick).
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/hh_ref.cc "$MI"/plaits/dsp/engine/hi_hat_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_hh_ref
 *   /tmp/norn_hh_ref                    OUT, every setting;   /tmp/norn_hh_ref 60 0.5 0.5 0.5   one, band by band
 *   /tmp/norn_hh_ref aux                the same for Plaits' AUX (its second hat) against hh_render_aux
 * REF_RUNS=n runs a setting (12), REF_SECONDS=s analysed (2), REF_BANDS=25 scores the 12.5 and 16 kHz bands too,
 * REF_COLD=1 compares the first strike after the model is chosen (Norn's filters start at rest).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/hi_hat_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "hh_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 2.0;                             /* seconds analysed, from the strike */
static int failures, verbose, aux_mode, runs = 12, cold, nb_scored = 23;
static uint32_t seed;
static double an_now;                                 /* seconds analysed for this setting */

static float ref_buf[48000 * 5], port_buf[88200 * 5];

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

#define NB 25                                         /* third-octave bands, 63 Hz .. 16 kHz */
/* scored: the 23 bands to 10 kHz (nb_scored; REF_BANDS=25 scores all): above, Plaits' filters bend towards its
 * 23.9 kHz Nyquist, a rate difference */
static double band_lo(int b) { return 63.0 * pow(2.0, (b - 0.5) / 3.0); }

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

/* the hit's power in 2 ms steps, added to acc (NW steps) */
#define NW 1000
static void envelope(const float *x, int n, double rate, double *acc)
{
    for (int w = 0; w < NW; w++) {
        const int a = (int)(w * 0.002 * rate), b = (int)((w + 1) * 0.002 * rate);
        if (b > n) break;
        double s = 0;
        for (int i = a; i < b; i++) s += (double)x[i] * x[i];
        acc[w] += s / (b - a);
    }
}
/* seconds from the peak until the power stays db below it */
static double fall(const double *e, double db)
{
    int pk = 0;
    for (int w = 0; w < NW; w++) if (e[w] > e[pk]) pk = w;
    const double lim = e[pk] * pow(10.0, -db / 10);
    int last = pk;
    for (int w = pk; w < NW; w++) if (e[w] >= lim) last = w;
    return (last + 1 - pk) * 0.002;
}

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[16384];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::HiHatEngine hh;
    hh.Init(&alloc);
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * an_now) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    /* a module left running: the oscillators' pitches glide in from power-on, the phases anywhere (a run's own:
     * 0.1 .. 1.1 s of running before the strike) */
    for (int i = 0; i < 400 + (int)(seed * 7919u % 4001); i++) { p.trigger = plaits::TRIGGER_LOW; hh.Render(p, out, aux, 12, &env); }
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        hh.Render(p, out, aux, 12, &env);
        const float *s = aux_mode ? aux : out;
        for (int j = 0; j < 12; j++) {                /* out_gain and aux_gain 0.8, then Clip16 */
            const float y = s[j] * 0.8f;
            ref_buf[i + j] = y > 1 ? 1 : y < -1 ? -1 : y;
        }
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * an_now) / HH_BLOCK * HH_BLOCK;
    int16_t out[HH_BLOCK];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static hh_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    for (int i = 0; i < 6; i++) {                     /* each oscillator its own phase (one shift for all six would
                                                       * leave the beats between them the same in every run) */
        uint32_t x = (seed * 6u + (uint32_t)i + 1u) * 2654435761u;
        x ^= x >> 15; x *= 2246822519u; x ^= x >> 13; x *= 3266489917u; x ^= x >> 16;
        v.ph[i] = x & (aux_mode ? 0x3FFFFFFFu : 0xFFFFFFFFu);
    }
    hh_knobs k;
    if (!cold) {                                      /* a hat that has played before, as Plaits' always has: a short
                                                       * hit at this tone, left to stop (its band-pass stays as it rang) */
        if (aux_mode) hh_knobs_make_aux(&k, h, t, 0, inc); else hh_knobs_make(&k, h, t, 0, inc);
        hh_voice_note(&v);
        for (int i = 0; i < 900 + (int)(seed * 31 % 64); i++) {
            if (aux_mode) hh_render_aux(&v, &k, HH_BLOCK, 32767, out); else hh_render(&v, &k, HH_BLOCK, 32767, out);
        }
    }
    hh_voice_note(&v);
    if (aux_mode) hh_knobs_make_aux(&k, h, t, m, inc); else hh_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += HH_BLOCK) {
        if (aux_mode) hh_render_aux(&v, &k, HH_BLOCK, 32767, out); else hh_render(&v, &k, HH_BLOCK, 32767, out);
        for (int j = 0; j < HH_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    /* a short hit is a few cycles of its lowest sounds, and its bands hang on their phases: four times the runs */
    const int runs = morph < 0.3f ? ::runs * 4 : ::runs;
    const double an_s = morph < 0.3f && ::an_s > 0.5 ? 0.5 : ::an_s;
    an_now = an_s;
    double a[NB] = { 0 }, b[NB] = { 0 };
    static double ea[NW], eb[NW];
    memset(ea, 0, sizeof ea); memset(eb, 0, sizeof eb);
    for (int run = 0; run < runs; run++) {            /* each run its own noise and phases in both engines */
        seed = (uint32_t)run + 1;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        envelope(ref_buf, nr, REF_RATE, ea);
        envelope(port_buf, np, PORT_RATE, eb);
        /* half a window of silence before the strike, so the first window's taper does not hide a short hit */
        const int pr = 8192, pp = 16384;
        memmove(ref_buf + pr, ref_buf, nr * sizeof(float)); memset(ref_buf, 0, pr * sizeof(float)); nr += pr;
        memmove(port_buf + pp, port_buf, np * sizeof(float)); memset(port_buf, 0, pp * sizeof(float)); np += pp;
        double x[NB], y[NB];
        bands(ref_buf, nr, REF_RATE, x);
        bands(port_buf, np, PORT_RATE, y);
        for (int i = 0; i < NB; i++) { a[i] += x[i] / runs; b[i] += y[i] / runs; }
    }
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < nb_scored; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        const int scored = i < nb_scored && a[i] >= top * 1e-3;       /* the bands within 30 dB of the loudest */
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)%s\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d, scored ? "" : "  not scored");
        if (!scored) continue;
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    const double r20 = fall(ea, 20), p20 = fall(eb, 20), r40 = fall(ea, 40), p40 = fall(eb, 40);
    /* the decay: within 12 % or 6 ms (three of the 2 ms steps); a 40 dB fall past the analysed time is not scored */
    const int d20 = fabs(p20 - r20) > (0.12 * r20 > 0.006 ? 0.12 * r20 : 0.006);
    const int d40 = r40 < an_s - 0.1 && fabs(p40 - r40) > (0.12 * r40 > 0.006 ? 0.12 * r40 : 0.006);
    /* the same limits as the kick's and the noise's: band levels within 2 dB rms, none past 5 dB, loudness within 2 dB */
    const int bad = rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0 || d20 || d40;
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %5.0f Hz,"
           " -20 dB %5.0f / %5.0f ms, -40 dB %5.0f / %5.0f ms\n",
           bad ? "FAIL" : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0),
           r20 * 1000, p20 * 1000, r40 * 1000, p40 * 1000);
    failures += bad;
}

int main(int argc, char **argv)
{
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (an_s > 4) an_s = 4;
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (getenv("REF_COLD")) cold = 1;                 /* the first strike after the model is chosen: filters at rest */
    if (getenv("REF_BANDS")) nb_scored = atoi(getenv("REF_BANDS"));
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const double notes[] = { 36, 60, 72, 84 };
    const float v[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    for (double n : notes) for (float h : v) for (float t : v) for (float m : v) compare(n, h, t, m);
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
