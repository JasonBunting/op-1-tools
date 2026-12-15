/* Norn's wavetable against Plaits itself, by third-octave band levels (63 Hz .. 16 kHz, Welch-averaged spectra) and
 * loudness: Plaits' own WavetableEngine (float, 47,872 Hz, from the Mutable Instruments checkout) and Norn's integer
 * port (88.2 kHz) at the same note and knobs, held. Scored like test/ref_compare2.cc's pitched models: over the bands
 * within 30 dB of the loudest that hold a harmonic of the note (the others hold only aliasing, which differs between
 * the two rates), band levels within 2 dB rms, none past 5 dB, loudness within 2 dB.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/wv_ref.cc "$MI"/plaits/dsp/engine/wavetable_engine.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc -o /tmp/norn_wv_ref
 *   /tmp/norn_wv_ref                    every setting (OUT);   /tmp/norn_wv_ref 60 0.5 0.5 0.5   one, band by band
 *   /tmp/norn_wv_ref aux                the same for Plaits' AUX output against Norn's
 *   /tmp/norn_wv_ref move               the knobs swept (a triangle, 3 Hz) in both: loudness and bands, shown and
 *                                       scored loosely (the two glide differently: wv_dsp.h, changes 2 and 3)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/wavetable_engine.h"
#include "plaits/resources.h"
#include "stmlib/dsp/dsp.h"
#include "wv_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5, skip_s = 0.25;              /* analyse an_s seconds after skip_s */
static int failures, verbose, aux_mode, move_mode;
static double band_sum[32]; static int band_n[32];   /* the scored differences, band by band, over a whole run */

static float ref_buf[48000 * 4], port_buf[88200 * 4];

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

#define FOLD_CLEAR 2.0                                /* 3 dB */
#define NB 25                                         /* third-octave bands from 63 Hz to 16 kHz (18 kHz top edge) */
static double band_lo(int b) { return 63.0 * pow(2.0, (b - 0.5) / 3.0); }

/* power per band (a sine of amplitude 1 = 0.5), Welch: Hann windows of n_fft, hop n_fft / 2 */
static void bands(const float *x, int n, double rate, double *out)
{
    const int nf = rate > 60000 ? 32768 : 16384;      /* about 2.8 Hz a bin */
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

/* "move": each knob on a triangle of its own rate around its setting, the same in both engines */
static float swept(float centre, double t, double hz)
{
    if (!move_mode) return centre;
    const double p = fmod(t * hz, 1.0), tri = p < 0.5 ? 4 * p - 1 : 3 - 4 * p;
    const double v = centre + 0.25 * tri;
    return (float)(v < 0 ? 0 : v > 1 ? 1 : v);
}

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[16384];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::WavetableEngine e;
    e.Init(&alloc);
    e.LoadUserData(NULL);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.accent = 0.8f;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    for (int i = 0; i < n; i += 12) {
        const double t = i / REF_RATE;
        p.harmonics = swept(harm, t, 0.7); p.timbre = swept(timbre, t, 3.0); p.morph = swept(morph, t, 1.9);
        p.trigger = plaits::TRIGGER_LOW;
        e.Render(p, out, aux, 12, &env);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = (aux_mode ? aux[j] : out[j]) * 0.6f;   /* out_gain, aux_gain */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t f = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / WV_BLOCK * WV_BLOCK;
    static int32_t inc[WV_BLOCK];
    int16_t out[WV_BLOCK];
    for (int j = 0; j < WV_BLOCK; j++) inc[j] = (int32_t)f;
    static wv_voice v;
    memset(&v, 0, sizeof v);
    wv_voice_note(&v);
    for (int i = 0; i < n; i += WV_BLOCK) {
        const double t = i / PORT_RATE;
        wv_knobs k;
        wv_knobs_make(&k, (int32_t)(swept(harm, t, 0.7) * 32767), (int32_t)(swept(timbre, t, 3.0) * 32767),
                      (int32_t)(swept(morph, t, 1.9) * 32767), f);
        if (aux_mode) wv_render_aux(&v, &k, inc, WV_BLOCK, 32767, out); else wv_render(&v, &k, inc, WV_BLOCK, 32767, out);
        for (int j = 0; j < WV_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

/* what the wave itself holds (not either engine): Plaits' blend of the eight waves at a held point, from its own
 * data, as the power of each harmonic 1 .. 63 (full scale 1 = 0.5), Plaits' level and gain in */
static void wave_harmonics(double note, float harm, float timbre, float morph, double *hp)
{
    double p[3] = { timbre * 6.9999, morph * 6.9999, harm * 6.9999 };
    const double qz = fmin(fmax(p[2] - 3.0, 0.0), 1.0);
    int pi[3]; double pf[3];
    for (int a = 0; a < 3; a++) {
        pi[a] = (int)p[a]; pf[a] = p[a] - pi[a];
        const double cl = fmin(fmax((pf[a] - 0.5) * 16, -0.5), 0.5) + 0.5;
        pf[a] += qz * (cl - pf[a]);
    }
    double w[128] = { 0 };
    for (int c = 0; c < 8; c++) {
        const double wt = (c & 1 ? pf[0] : 1 - pf[0]) * (c & 2 ? pf[1] : 1 - pf[1]) * (c & 4 ? pf[2] : 1 - pf[2]);
        if (wt == 0) continue;
        int z = pi[2] + (c >> 2), wave = pi[0] + (c & 1) + 8 * (pi[1] + (c >> 1 & 1));
        if (z >= 4) z = 7 - z;
        int i = z * 64 + wave;
        if (z == 3) i = i * 101 % 192;
        const int16_t *t = plaits::wav_integrated_waves + i * 132;
        for (int k = 0; k < 128; k++) w[k] += wt * (t[k + 1] - t[k]) / 1024.0;
    }
    const double f0 = 440.0 * pow(2.0, (note - 69) / 12) / REF_RATE, lvl = 0.6 * (0.95 - f0);
    for (int h = 1; h < 64; h++) {
        double re = 0, im = 0;
        for (int k = 0; k < 128; k++) { re += w[k] * cos(2 * M_PI * h * k / 128); im -= w[k] * sin(2 * M_PI * h * k / 128); }
        hp[h] = 2 * (re * re + im * im) / (128.0 * 128.0) * lvl * lvl;
    }
}

static void compare(double note, float harm, float timbre, float morph)
{
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    double a[NB], b[NB];
    const int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
    bands(ref_buf + sr, nr - sr, REF_RATE, a);
    bands(port_buf + sp, np - sp, PORT_RATE, b);
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    const double f0 = 440.0 * pow(2.0, (note - 69) / 12);
    /* the wave's harmonics past 20 kHz: Plaits folds them back at its 47.9 kHz (they land anywhere); at 88.2 kHz most
     * stay where they are, above hearing. A band is scored where Plaits' level stands 3 dB clear of that total, and
     * the loudness where the wave's part below 20 kHz does (else shown, not scored). */
    double hp[64], fold = 0, kept = 0, ideal[NB] = { 0 };
    wave_harmonics(note, harm, timbre, morph, hp);
    for (int h = 1; h < 64; h++) {
        if (h * f0 > 20000) { fold += hp[h]; continue; }
        kept += hp[h];
        for (int i = 0; i < NB; i++) if (h * f0 >= band_lo(i) && h * f0 < band_lo(i + 1)) ideal[i] += hp[h];
    }
    if (move_mode || aux_mode || getenv("REF_ALL")) fold = 0;
    int scored_loud = kept > fold * FOLD_CLEAR;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * 1e-3) continue;
        if (floor(band_lo(i + 1) / f0) * f0 < band_lo(i)) {    /* no harmonic here: OUT has only aliasing, */
            if (!aux_mode) continue;                           /* AUX its hiss: scored unless a harmonic sits within */
            const double below = floor(band_lo(i) / f0) * f0, above = below + f0;   /* 12 Hz of the band's edge (the */
            if (band_lo(i) - below < 12 || above - band_lo(i + 1) < 12) continue;   /* windows' skirts differ) */
        }
        if (a[i] < fold * FOLD_CLEAR) {
            if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (not scored: the wave has %7.2f dB here, folds %7.2f dB)\n", 63.0 * pow(2.0, i / 3.0),
                                10 * log10(a[i] + 1e-20), 10 * log10(b[i] + 1e-20), 10 * log10(ideal[i] + 1e-20), 10 * log10(fold + 1e-20));
            continue;
        }
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        band_sum[i] += d; band_n[i]++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)   the wave: %7.2f dB\n", 63.0 * pow(2.0, i / 3.0),
                            10 * log10(a[i] + 1e-20), 10 * log10(b[i] + 1e-20), d, 10 * log10(ideal[i] + 1e-20));
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    const int bad = move_mode ? (rmsd > 3.0 || fabs(loud) > 2.0) : (rmsd > 2.0 || fabs(worst) > 5.0 || (scored_loud && fabs(loud) > 2.0));
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : !nbands ? "-   " : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc > 1 && !strcmp(argv[1], "move")) { move_mode = 1; an_s = 3.0; argc--; argv++; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const double notes[] = { 36, 48, 60, 72, 84 };
    const float v[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    const float w[] = { 0.1f, 0.37f, 0.62f, 0.9f };  /* between the waves: all eight blended */
    for (double n : notes) for (float h : v) for (float t : v) for (float m : v) compare(n, h, t, m);
    for (double n : notes) for (float h : w) for (float t : w) for (float m : w) compare(n + 5, h, t, m);
    printf("mean difference by band (dB):");
    for (int i = 0; i < NB; i++) if (band_n[i]) printf("  %.0f Hz %+.2f", 63.0 * pow(2.0, i / 3.0), band_sum[i] / band_n[i]);
    printf("\n");
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
