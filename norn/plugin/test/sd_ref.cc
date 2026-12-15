/* Norn's snare against Plaits itself: Plaits' own snare drum engine (float, 47,872 Hz, from the Mutable Instruments
 * checkout) and Norn's integer port (sd_dsp.h, 88.2 kHz), struck at the same note and knobs, compared two ways:
 *   the spectrum: third-octave band levels of the whole hit (63 Hz .. 10 kHz scored; 12.5, 16 and 20 kHz shown),
 *                 Welch-averaged, as test/ref_compare2.cc does the kick;
 *   the decay:    the level in 10 ms steps: the time it takes to fall 20 dB and 40 dB from its loudest step.
 * Both have noise in them, so the band powers and the levels are averaged over several strikes with different noise
 * (REF_RUNS, 6). OUT is the analog snare, "aux" the synthetic one.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/sd_ref.cc "$MI"/plaits/dsp/engine/snare_drum_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/sd_ref
 *   /tmp/sd_ref            every setting of OUT;   /tmp/sd_ref aux   of AUX
 *   /tmp/sd_ref [aux] 60 0.5 0.5 0.5               one (note, harmonics, timbre, morph), band by band
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/snare_drum_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "sd_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5;                             /* seconds analysed, from the strike */
static int failures, verbose, aux_mode, runs = 6;
static uint32_t seed;

static float ref_buf[48000 * 8], port_buf[88200 * 8];

/* a radix-2 FFT, in place */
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

#define NB 26                                         /* third-octave bands, 63 Hz .. 20 kHz */
#define NB_SCORED 23                                  /* .. 10 kHz: above it Plaits' filters bend towards its 24 kHz */
static double band_lo(int b) { return 63.0 * pow(2.0, (b - 0.5) / 3.0); }

/* power per band (a sine of amplitude 1 = 0.5), Welch: Hann windows, hop half a window */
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

/* the level in 10 ms steps (power), from the strike */
#define NS 150
static void steps(const float *x, int n, double rate, double *out)
{
    const int w = (int)(rate / 100);
    for (int s = 0; s < NS; s++) {
        double sq = 0;
        for (int i = 0; i < w && s * w + i < n; i++) sq += (double)x[s * w + i] * x[s * w + i];
        out[s] = sq / w;
    }
}
/* seconds until the level has fallen db below its loudest step, for good (interpolated between steps) */
static double fall(const double *lv, double db)
{
    int top = 0;
    for (int s = 1; s < NS; s++) if (lv[s] > lv[top]) top = s;
    const double thr = lv[top] * pow(10.0, -db / 10);
    int last = -1;
    for (int s = top; s < NS; s++) if (lv[s] > thr) last = s;
    if (last < 0 || last >= NS - 1) return -1;        /* never, within the analysis */
    const double a = 10 * log10(lv[last] + 1e-30), b = 10 * log10(lv[last + 1] + 1e-30), t = 10 * log10(thr + 1e-30);
    return (last + (a > b ? (a - t) / (a - b) : 0) - top) * 0.01;
}

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[16384];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::SnareDrumEngine sd;
    sd.Init(&alloc);
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * an_s) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    for (int i = 0; i < 2000; i++) {                  /* a module left running: the noise's filters settle */
        p.trigger = plaits::TRIGGER_LOW; sd.Render(p, out, aux, 12, &env);
    }
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        sd.Render(p, out, aux, 12, &env);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = (aux_mode ? aux[j] : out[j]) * 0.8f;   /* out_gain, aux_gain */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    const int n = (int)(PORT_RATE * an_s) / SD_BLOCK * SD_BLOCK;
    int16_t out[SD_BLOCK];
    if (aux_mode) {
        static sdx_voice v;
        memset(&v, 0, sizeof v);
        v.rng = seed * 40503u + 1u;
        sdx_voice_note(&v);
        sdx_knobs k;
        sdx_knobs_make(&k, h, t, m, inc);
        for (int i = 0; i < n; i += SD_BLOCK) {
            sdx_render(&v, &k, SD_BLOCK, 32767, out);
            for (int j = 0; j < SD_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
        }
        return n;
    }
    static sd_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    sd_voice_note(&v);
    sd_knobs k;
    sd_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += SD_BLOCK) {
        sd_render(&v, &k, SD_BLOCK, 32767, out);
        for (int j = 0; j < SD_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static double hf_sum[NB], hf_n[NB];                   /* the bands' mean difference, over the settings with sound there */

static void compare(double note, float harm, float timbre, float morph)
{
    double a[NB] = { 0 }, b[NB] = { 0 }, la[NS] = { 0 }, lb[NS] = { 0 };
    for (int run = 0; run < runs; run++) {            /* each run its own noise in both engines */
        seed = (uint32_t)run + 1;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        double x[NB], y[NB], sx[NS], sy[NS];
        steps(ref_buf, nr, REF_RATE, sx);
        steps(port_buf, np, PORT_RATE, sy);
        /* half a window of silence before the strike, so the first window's taper does not hide a short hit */
        const int pr = 8192, pp = 16384;
        memmove(ref_buf + pr, ref_buf, nr * sizeof(float)); memset(ref_buf, 0, pr * sizeof(float)); nr += pr;
        memmove(port_buf + pp, port_buf, np * sizeof(float)); memset(port_buf, 0, pp * sizeof(float)); np += pp;
        bands(ref_buf, nr, REF_RATE, x);
        bands(port_buf, np, PORT_RATE, y);
        for (int i = 0; i < NB; i++) { a[i] += x[i] / runs; b[i] += y[i] / runs; }
        for (int i = 0; i < NS; i++) { la[i] += sx[i] / runs; lb[i] += sy[i] / runs; }
    }
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB_SCORED; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    /* band by band, over the bands within 30 dB of the loudest: the rms and the worst difference in dB */
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * 1e-3) continue;
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        hf_sum[i] += d; hf_n[i]++;
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)%s\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d, i >= NB_SCORED ? "  shown" : "");
        if (i >= NB_SCORED) continue;
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    /* the decay: the times to fall 20 and 40 dB, within 15 % or 15 ms of each other */
    const double r20 = fall(la, 20), p20 = fall(lb, 20), r40 = fall(la, 40), p40 = fall(lb, 40);
    int slow = 0;
    if (r20 >= 0 && p20 >= 0) slow |= fabs(p20 - r20) > 0.015 + 0.15 * r20;
    else slow |= (r20 < 0) != (p20 < 0) && fabs((r20 < 0 ? p20 : r20) - (NS - 1) * 0.01) > 0.2;
    if (r40 >= 0 && p40 >= 0) slow |= fabs(p40 - r40) > 0.015 + 0.15 * r40;
    else slow |= (r40 < 0) != (p40 < 0) && fabs((r40 < 0 ? p40 : r40) - (NS - 1) * 0.01) > 0.2;
    if (verbose) for (int s = 0; s < NS; s += s < 20 ? 1 : 10)
        printf("    %4d ms  %7.2f  %7.2f dB\n", s * 10, 10 * log10(la[s] + 1e-20), 10 * log10(lb[s] + 1e-20));
    /* band levels within 2 dB rms, none past 5 dB, loudness within 2 dB (as the kick) */
    const int bad = rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0 || slow;
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %5.0f Hz;"
           " -20 dB %5.3f / %5.3f s, -40 dB %5.3f / %5.3f s%s\n", bad ? "FAIL" : "ok  ", note, harm, timbre, morph, loud,
           rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0), r20, p20, r40, p40, slow ? "  (decay)" : "");
    failures += bad;
}

int main(int argc, char **argv)
{
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (an_s > 7) an_s = 7;
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const double notes[] = { 36, 48, 60, 72 };
    const float v[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    for (double n : notes) for (float h : v) for (float t : v) for (float m : v) compare(n, h, t, m);
    printf("mean difference by band, over the settings with sound in it (dB):");
    for (int i = 15; i < NB; i++) if (hf_n[i]) printf("  %.0f Hz %+.2f", 63.0 * pow(2.0, i / 3.0), hf_sum[i] / hf_n[i]);
    printf("\n");
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
