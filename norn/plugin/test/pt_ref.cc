/* Norn's particle noise against Plaits itself, by third-octave band levels (63 Hz .. 10 kHz, Welch-averaged spectra)
 * and loudness: Plaits' own engine (float, 47,872 Hz, from the Mutable Instruments checkout, with voice.cc's limiter
 * for its out_gain of -2) and Norn's integer port (pt_dsp.h, 88.2 kHz) at the same note and knobs. The model is
 * random, so each setting is averaged over several runs, each with its own noise in both engines. Modes:
 *   (none)  OUT, the steady sound, from 0.25 s after the note. With timbre at 0.5 or below the clicks are few (1.4 to
 *           11 a second): those settings run for longer (up to 12 s x 24), and with timbre below 0.5 are scored only
 *           with harmonics at 0 (every click in the same bands); with so few clicks thrown over 8 octaves the level
 *           of a band is chance (shown with "-", not scored).
 *   hit     OUT, the note's first second with timbre at 0 and harmonics at 0: the six particles thrown at once, all at
 *           the note, so nothing is random but the diffuser's sweep (one run).
 *   aux     Plaits' AUX against Norn's: the bands, and the mean level (clicks a second x their size x their area).
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/pt_ref.cc "$MI"/plaits/dsp/engine/particle_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_pt_ref
 *   /tmp/norn_pt_ref            every setting;   /tmp/norn_pt_ref 60 0.5 0.75 0.5   one, band by band
 *   /tmp/norn_pt_ref hit        /tmp/norn_pt_ref aux
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/particle_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "stmlib/dsp/limiter.h"
#include "pt_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 4, skip_s = 0.25;
static int failures, verbose, runs = 8;
static uint32_t seed, seed0;                       /* REF_SEED: other noise, to tell chance from a difference */
enum { M_OUT, M_HIT, M_AUX };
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
    static plaits::ParticleEngine e;
    e.Init(&alloc);
    e.Reset();
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    stmlib::Limiter lim;                              /* voice.cc's ChannelPostProcessor for out_gain -2 */
    lim.Init();
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        e.Render(p, out, aux, 12, &env);
        if (mode == M_AUX) memcpy(out, aux, sizeof out);                          /* aux_gain 1 */
        else lim.Process(2.0f, out, 12);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = out[j] > 1 ? 1 : out[j] < -1 ? -1 : out[j];   /* Clip16 */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / PT_BLOCK * PT_BLOCK;
    int16_t out[PT_BLOCK];
    static int16_t mem[PT_MEM];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static pt_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    pt_voice_note(&v);
    pt_knobs k;
    pt_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += PT_BLOCK) {
        if (mode == M_AUX) pt_render_aux(&v, &k, PT_BLOCK, 32767, out); else pt_render(&v, &k, PT_BLOCK, 32767, out, mem);
        for (int j = 0; j < PT_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static double mean(const float *x, int n) { double s = 0; for (int i = 0; i < n; i++) s += x[i]; return s / n; }

static void compare(double note, float harm, float timbre, float morph)
{
    /* the clicks a second (Plaits' density x 6 x its rate), and enough runs for the clicks a fair comparison needs:
     * 250 when every click lands in the same bands, 3000 when they are thrown, 2000 for AUX's mean level */
    const double fd = 440.0 * pow(2.0, (60 + 72 * timbre * timbre - 69) / 12.0), rate = fd * fd / REF_RATE;
    const int thrown = mode == M_OUT && harm > 0.01f;
    const double keep_an = an_s; const int keep_runs = runs;
    if (mode != M_HIT) {
        const double need = mode == M_AUX ? 2000 : thrown ? 3000 : 250;
        if (rate * an_s * runs < need) {
            an_s = 12;
            runs = (int)ceil(need / (rate * an_s));
            if (runs > (mode == M_AUX ? 120 : 24)) runs = 16;       /* out of reach: shown, not scored */
        }
    }
    const double clicks = rate * an_s * runs;
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    double a[NB] = { 0 }, b[NB] = { 0 }, ma = 0, mb = 0;
    for (int run = 0; run < runs; run++) {
        seed = (uint32_t)run + 1 + seed0;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        ma += mean(ref_buf + sr, nr - sr) / runs; mb += mean(port_buf + sp, np - sp) / runs;
        if (mode == M_HIT) {                          /* half a window of silence before the note */
            const int pr = 8192, pp = 16384;
            memmove(ref_buf + pr, ref_buf, nr * sizeof(float)); memset(ref_buf, 0, pr * sizeof(float)); nr += pr;
            memmove(port_buf + pp, port_buf, np * sizeof(float)); memset(port_buf, 0, pp * sizeof(float)); np += pp;
        }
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
    /* the mean level (AUX: every click is positive): Norn's over Plaits', in dB */
    const double dc = mode == M_AUX ? 20 * log10((mb + 1e-12) / (ma + 1e-12)) : 0;
    /* few clicks thrown over many bands: a band's level is chance */
    const int sparse = thrown && clicks < 2500;
    /* the mean of n clicks of random size at random times: 1 dB, or three standard deviations of the two engines' */
    const double dc_tol = fmax(1.0, 3 * 8.69 * sqrt(2.67 / clicks));
    const int bad = !sparse && (rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0 || fabs(dc) > dc_tol);
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz",
           bad ? "FAIL" : sparse ? "-   " : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    if (mode == M_AUX) printf(", mean %+5.2f dB", dc);
    printf("\n");
    failures += bad;
    an_s = keep_an; runs = keep_runs;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { mode = M_AUX; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "hit")) { mode = M_HIT; runs = 1; skip_s = 0; an_s = 1.0; argc--; argv++; }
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
    if (mode == M_AUX) { for (double n : notes) for (float t : v) compare(n, 0.5f, t, 0.5f); }   /* only timbre acts */
    else if (mode == M_HIT) { for (double n : notes) for (float m : v) compare(n, 0.0f, 0.0f, m); }
    else for (double n : notes) for (float h : v) for (float t : v) for (float m : v) compare(n, h, t, m);
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
