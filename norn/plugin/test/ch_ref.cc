/* Norn's chords against Plaits itself, by third-octave band levels (63 Hz .. 16 kHz, Welch-averaged spectra) and
 * loudness: Plaits' own ChordEngine (float, 47,872 Hz, from the Mutable Instruments checkout) and Norn's integer port
 * (88.2 kHz) at the same key and knobs, held. Both start their oscillators at phase 0 with the knobs in place (Plaits'
 * smoothed morph and timbre are set here, where the module would glide them from 0 on its first block ever), so two
 * notes of a chord that share a pitch add up alike in both and the slow beats between near-unisons run alike. Scored
 * over the bands (soft-edged: see bands) within 30 dB of the loudest that hold a harmonic of one of the chord's notes
 * (the others hold only aliasing, which differs between the two rates) and stand 3 dB clear of what Plaits' wavetable
 * notes fold back from above its half rate (see compare): band levels within 2 dB rms, none past 5 dB; loudness
 * within 2 dB. Settings Plaits plays under -70 dB (a chord lifted out of the organ's range) are shown, not
 * scored.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/ch_ref.cc "$MI"/plaits/dsp/engine/chord_engine.cc \
 *       "$MI"/plaits/dsp/chords/chord_bank.cc "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc -o /tmp/norn_ch_ref
 *   /tmp/norn_ch_ref                    500 random settings (OUT);   /tmp/norn_ch_ref 60 0.5 0.5 0.5   one, band by band
 *   /tmp/norn_ch_ref aux                the same for Plaits' AUX output against Norn's
 *   /tmp/norn_ch_ref move               the knobs swept (triangles of 0.7, 3 and 1.9 Hz) in both, scored loosely
 *                                       (bands 3 dB rms, loudness 2 dB): the sweeps cross chords at slightly
 *                                       different moments in the two
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define private public                                /* to start its smoothed knobs where the port starts */
#include "plaits/dsp/engine/chord_engine.h"
#undef private
#include "plaits/resources.h"
#include "stmlib/dsp/dsp.h"
#include "ch_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5, skip_s = 0.25;              /* analyse an_s seconds after skip_s */
static int failures, unscored, folded, verbose, aux_mode, move_mode;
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
    /* a band's edges are soft: across the sixth of an octave around an edge the power crosses from one band to the
     * next (cos^2), so a partial that sits on an edge is shared alike whichever way each rate's FFT bins fall (with
     * hard edges such a partial lands in one band at 47.9 kHz and the other at 88.2: 50 dB apart in the score) */
    for (int k = 1; k < nf / 2; k++) {
        const double hz = k * rate / nf, pos = 3 * log2(hz / 63.0) + 0.5;      /* band b: pos b .. b + 1 */
        const int b = (int)floor(pos);
        const double fr = pos - b, p = 2 * acc[k] / (frames * wsum * nf);
        double up = 0, down = 0;                                              /* the shares of bands b + 1 and b - 1 */
        if (fr > 0.75) { const double c = sin(M_PI * (fr - 0.75)); up = c * c; }
        if (fr < 0.25) { const double c = sin(M_PI * (0.25 - fr)); down = c * c; }
        if (b >= 0 && b < NB) out[b] += p * (1 - up - down);
        if (b + 1 >= 0 && b + 1 < NB) out[b + 1] += p * up;
        if (b - 1 >= 0 && b - 1 < NB) out[b - 1] += p * down;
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
    static plaits::ChordEngine e;
    e.Init(&alloc);
    e.Reset();
    e.morph_lp_ = swept(morph, 0, 1.9); e.timbre_lp_ = swept(timbre, 0, 3.0);   /* (Plaits starts them at 0) */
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
        for (int j = 0; j < 12; j++) ref_buf[i + j] = (aux_mode ? aux[j] : out[j]) * 0.8f;   /* out_gain, aux_gain */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t f = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / CH_BLOCK * CH_BLOCK;
    int16_t out[CH_BLOCK];
    static ch_voice v;
    memset(&v, 0, sizeof v);
    ch_voice_note(&v);
    for (int i = 0; i < n; i += CH_BLOCK) {
        const double t = i / PORT_RATE;
        ch_knobs k;
        ch_knobs_make(&k, (int32_t)(swept(harm, t, 0.7) * 32767), (int32_t)(swept(timbre, t, 3.0) * 32767),
                      (int32_t)(swept(morph, t, 1.9) * 32767), f);
        if (aux_mode) ch_render_aux(&v, &k, CH_BLOCK, 32767, out); else ch_render(&v, &k, CH_BLOCK, 32767, out);
        for (int j = 0; j < CH_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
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
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    const int quiet = top < 1e-7;
    /* which bands hold a harmonic (under 20 kHz) of a note of the chord: the others hold only what folds back from
     * above half the rate, which lands elsewhere at 88.2 kHz (mostly above hearing) than at 47.9; not scored */
    int holds[NB] = { 0 };
    /* and what Plaits' wavetable notes fold back: its oscillator reads a 128-point wave without band-limiting (only
     * the averaging over a sample), so a high note's harmonics past 23.9 kHz come back down, anywhere. fold: their
     * total power, from the waves themselves. A band is scored where Plaits stands 3 dB clear of that, and the
     * loudness where the whole does by 6 dB. */
    double fold = 0;
    {
        uint32_t rb[CH_NOTES]; uint8_t rs[CH_NOTES]; int32_t amp[CH_NOTES];
        const int chord = (int)fmin(harm * 11.22, 10.0);
        const int root = ch_inversion(chord, (int32_t)(timbre * 32767), rb, rs, amp);
        const double hz = 440.0 * pow(2.0, (note - 69) / 12);
        static const double fade[CH_NOTES] = { 0.55, 0.47, 0.49, 0.51, 0.53 };
        const double wf = fmax((morph - 0.535) * 2.15, 0.0) * 13.9999;
        const int wi = (int)wf;
        double w[128];
        for (int k = 0; k < 128; k++) {
            const int16_t *t0 = plaits::wav_integrated_waves + ch_waves[wi] * 132, *t1 = plaits::wav_integrated_waves + ch_waves[wi + 1] * 132;
            w[k] = ((t0[k + 1] - t0[k]) * (1 - (wf - wi)) + (t1[k + 1] - t1[k]) * (wf - wi)) / 1024.0;
        }
        static double hp[64];
        for (int h = 1; h < 64; h++) {
            double re = 0, im = 0;
            for (int k = 0; k < 128; k++) { re += w[k] * cos(2 * M_PI * h * k / 128); im -= w[k] * sin(2 * M_PI * h * k / 128); }
            hp[h] = 2 * (re * re + im * im) / (128.0 * 128.0);
        }
        for (int nt = 0; nt < CH_NOTES; nt++) {
            if (amp[nt] <= 0 || (aux_mode && !(root >> nt & 1))) continue;
            const double f = hz * rb[nt] / 536870912.0 / 8 * (1 << rs[nt]);
            for (int h = 1; h * f < 20000; h++) {
                const int b = (int)floor(3 * log2(h * f / 63.0) + 0.5);
                if (b >= 0 && b < NB) holds[b] = 1;
            }
            const double wa = fmin(fmax(50 * (morph - fade[nt]), 0.0), 1.0), fw = fmin(f * 1.004, REF_RATE / 4);
            const double lvl = amp[nt] / 32768.0 * wa * (1 - 2 * fw / REF_RATE) * 0.8 * (aux_mode ? 3 : 1);
            for (int h = 1; h < 64; h++) {
                if (h * fw < REF_RATE / 2) continue;
                const double x = M_PI * h * fw / REF_RATE, sinc = sin(x) / x;          /* the average over a sample */
                fold += hp[h] * lvl * lvl * sinc * sinc;
            }
        }
    }
    if (move_mode) fold = 0;
    for (int i = 0; i < NB && !quiet; i++) {
        if (a[i] < top * 1e-3) continue;
        if ((!holds[i] && !move_mode) || a[i] < fold * 2) {
            if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (not scored: %s)\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                                10 * log10(b[i] + 1e-20), holds[i] ? "Plaits' wavetable folds as much back" : "no harmonic of the chord here");
            continue;
        }
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        band_sum[i] += d; band_n[i]++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)\n", 63.0 * pow(2.0, i / 3.0),
                            10 * log10(a[i] + 1e-20), 10 * log10(b[i] + 1e-20), d);
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    const int loud_scored = ta > fold * 4;
    const int bad = quiet ? 0 : move_mode ? (rmsd > 3.0 || fabs(loud) > 2.0) : (rmsd > 2.0 || fabs(worst) > 5.0 || (loud_scored && fabs(loud) > 2.0));
    if (!quiet && !nbands && !loud_scored) { unscored++; folded++; }
    if (quiet) unscored++;
    if (bad || verbose || quiet || (!nbands && !loud_scored) || getenv("REF_SHOW"))
        printf("%s note %5.1f harm %.3f timbre %.3f morph %.3f: loudness %+5.2f dB (Plaits %6.1f dB), bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
               bad ? "FAIL" : quiet || (!nbands && !loud_scored) ? "-   " : "ok  ", note, harm, timbre, morph, loud, 10 * log10(ta + 1e-20), rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

static float rnd(void) { return (float)(rand() % 10001) / 10000.0f; }

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc > 1 && !strcmp(argv[1], "move")) { move_mode = 1; an_s = 3.0; argc--; argv++; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    const int count = argc == 2 ? atoi(argv[1]) : 500;
    srand(11);
    /* the corners and centres first, then at random: keys 24 .. 96 */
    const float v[] = { 0.0f, 0.5f, 1.0f };
    int done = 0;
    for (float h : v) for (float t : v) for (float m : v) { compare(60, h, t, m); done++; }
    for (; done < count; done++) {
        const double note = 24 + rand() % 73;
        float h = rnd();
        const float t = rnd(), m = rnd();
        /* within 0.08 of a chord's edge Plaits' hysteresis holds whichever chord it came from (from the first, here),
         * the port starts in the nearer: moved off the edge */
        const double cv = h * 11.22, cf = cv - floor(cv);
        if (!move_mode && cv < 10.9 && (cf < 0.08 || cf > 0.92)) h = (float)((floor(cv + 0.5) + (cf < 0.5 ? 0.1 : -0.1)) / 11.22);
        compare(note, h, t, m);
    }
    printf("mean difference by band (dB):");
    for (int i = 0; i < NB; i++) if (band_n[i]) printf("  %.0f Hz %+.2f", 63.0 * pow(2.0, i / 3.0), band_sum[i] / band_n[i]);
    printf("\n%d settings: %d match, %d not scored (%d silent in Plaits, %d all aliasing in Plaits), %d fail\n", done, done - failures - unscored, unscored, unscored - folded, folded, failures);
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
