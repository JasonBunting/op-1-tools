/* Norn's filtered waveshapes against Plaits itself, by third-octave band levels (63 Hz .. 10 kHz, Welch-averaged
 * spectra) and loudness: Plaits' own engine (float, 47,872 Hz, from the Mutable Instruments checkout) and Norn's
 * integer port (vf_dsp.h, worked out at 44.1 kHz, out at 88.2 kHz) at the same note and knobs, the oscillators
 * started at the same phases. After ref_compare2.cc.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/vf_ref.cc \
 *       "$MI"/plaits/dsp/engine2/virtual_analog_vcf_engine.cc "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc \
 *       "$MI"/stmlib/utils/random.cc -o /tmp/norn_vf_ref
 *   /tmp/norn_vf_ref                    every setting, OUT;   /tmp/norn_vf_ref 60 0.5 0.5 0.5   one, band by band
 *   /tmp/norn_vf_ref aux                the same for Plaits' AUX output against Norn's
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine2/virtual_analog_vcf_engine.h"
#include "stmlib/dsp/dsp.h"
#include "vf_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5, skip_s = 0.25;              /* analyse an_s seconds after skip_s */
static int failures, verbose, aux_mode;

static float ref_buf[48000 * 13], port_buf[88200 * 13];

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

#define NB 23                                         /* third-octave bands from 63 Hz to 10 kHz (11.3 kHz top edge) */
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

static int render_ref(double note, float harm, float timbre, float morph)
{
    static char mem[16384];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::VirtualAnalogVCFEngine e;
    e.Init(&alloc);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    p.trigger = plaits::TRIGGER_LOW;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    for (int i = 0; i < n; i += 12) {
        e.Render(p, out, aux, 12, &env);              /* out_gain and aux_gain are 1.0 */
        memcpy(ref_buf + i, aux_mode ? aux : out, sizeof out);
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / VF_BLOCK * VF_BLOCK;
    int16_t out[VF_BLOCK];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static vf_voice v;
    memset(&v, 0, sizeof v);
    vf_knobs k;
    if (aux_mode) vf_knobs_make_aux(&k, h, t, m, inc); else vf_knobs_make(&k, h, t, m, inc);
    /* Plaits' power-on glide: each oscillator's frequency comes up from 0.01 of the rate over the first 12 samples,
     * leaving its phase 5.5 (f - 0.01) cycles behind. The same phases here (the low square beats slowly against
     * the oscillator, so the bands of a second and a half hang on where the two started). */
    const double f48 = hz / REF_RATE > 0.25 ? 0.25 : hz / REF_RATE, s48 = hz * 0.501 / REF_RATE;
    double a = fmod(-5.5 * (f48 - 0.01), 1.0), b = fmod(-5.5 * (s48 - 0.01), 1.0);
    if (a < 0) a += 1;
    if (b < 0) b += 1;
    v.osc.sp = (int32_t)(a * 1073741824.0); v.osc.high = v.osc.sp >= k.pw;
    v.osc.next = va_naive(v.osc.sp, k.pw, 0, 0, 0, k.qa);
    v.sub.sp = (int32_t)(b * 1073741824.0); v.sub.high = v.sub.sp >= VA_ONE / 2;
    v.sub.next = v.sub.high ? VA_ONE24 : 0;
    for (int i = 0; i < n; i += VF_BLOCK) {
        if (aux_mode) vf_render_aux(&v, &k, VF_BLOCK, 32767, out); else vf_render(&v, &k, VF_BLOCK, 32767, out);
        for (int j = 0; j < VF_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    double a[NB], b[NB];
    const int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
    bands(ref_buf + sr, nr - sr, REF_RATE, a);
    bands(port_buf + sp, np - sp, PORT_RATE, b);
    double top = 0;
    for (int i = 0; i < NB; i++) if (a[i] > top) top = a[i];
    /* band by band, over the bands that hold a harmonic of the note (or of the low square, when it sounds), within
     * 30 dB of the loudest: the rms and the worst difference, and the loudness over those bands. Not scored:
     *   a band with no harmonic: it holds only aliasing, which differs between the two rates (at full resonance the
     *   filter lifts whatever aliasing lands on its peak by 34 dB, in either engine);
     *   a harmonic's band that is not 10 dB above such a neighbour, in either engine: the aliasing is part of it;
     *   a band under -96 dB: below the port's 16-bit output (a thin pulse far above the cutoff leaves only DC). */
    const double f0 = 440.0 * pow(2.0, (note - 69) / 12);
    const double dm = fabs(morph - 0.5) - 0.3, fl = dm > 0 ? f0 * 0.501 : f0;
    int harmonic[NB];
    for (int i = 0; i < NB; i++) harmonic[i] = floor(band_lo(i + 1) / fl) * fl >= band_lo(i);
    double sq = 0, worst = 0, ta = 0, tb = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        int scored = harmonic[i] && a[i] >= top * 1e-3 && a[i] > 2.5e-10;
        for (int n = i - 1; n <= i + 1; n += 2)
            if (n >= 0 && n < NB && !harmonic[n] && (a[n] > a[i] * 0.1 || b[n] > a[i] * 0.1)) scored = 0;
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)%s\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d, scored ? "" : "  not scored");
        if (!scored) continue;
        ta += a[i]; tb += b[i];
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = nbands ? 10 * log10((tb + 1e-20) / (ta + 1e-20)) : 0;
    /* Full resonance (harmonics at either end) ringing at 7,350 Hz or above: 80 of the 500 settings. Shown, not scored:
     *   the ring is clipped, and the clipper's third and fifth harmonics lie past both engines' Nyquist: they fold
     *   back to different places (the fifth of a ring at 8,372 Hz to 6,012 Hz in Plaits and 2,240 Hz here, at the same
     *   level; the third of one at the cutoff's ceiling, a quarter of Plaits' rate, onto Plaits' own ring and to
     *   8,196 Hz here), into the bands of the note's harmonics;
     *   at the ceiling the peak, 11,968 Hz, is just above the top band, which holds its skirt: there AUX is 2.2 to
     *   3.3 dB under Plaits (OUT within 1.7 dB), from the halfway points' droop (1.3 dB at 10.5 kHz) and the two rates'
     *   different bend of the filter next to its peak (1 dB), and that one band is most of the loudness. */
    const double fc = f0 * pow(2.0, (timbre - 0.2) * 10);
    const int ring = fabs(harm - 0.5) > 0.4 && fc >= 7350;
    const int bad = !ring && (rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0);
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : nbands && !ring ? "ok  " : "-   ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

int main(int argc, char **argv)
{
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (an_s > 12) an_s = 12;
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
