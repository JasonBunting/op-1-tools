/* Norn's newer models against Plaits itself, by third-octave band levels (63 Hz .. 16 kHz, Welch-averaged spectra) and
 * loudness: Plaits' own engine (float, 47,872 Hz, from the Mutable Instruments checkout) and Norn's integer port
 * (88.2 kHz) at the same note and knobs. Bands, not samples or harmonics: the models here are noisy, inharmonic or
 * decaying. Modes: nz (filtered noise), va (virtual analog), pd (phase distortion), bd (bass drum: the whole hit, from the strike),
 * md (modal resonator: likewise).
 *   MI=/mnt/d/src/mutable-instruments   (build line: norn/README.md)
 *   /tmp/norn_ref2 nz                   every setting;   /tmp/norn_ref2 nz 60 0.5 0.5 0.5   one, band by band
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/noise_engine.h"
#include "plaits/dsp/engine/virtual_analog_engine.h"
#include "plaits/dsp/engine2/phase_distortion_engine.h"
#include "plaits/dsp/engine/bass_drum_engine.h"
#include "plaits/dsp/engine/modal_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "stmlib/dsp/limiter.h"
#include "nz_dsp.h"
#include "va_dsp.h"
#include "pd_dsp.h"
#include "bd_dsp.h"
#include "md_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.5, skip_s = 0.25;              /* analyse an_s seconds after skip_s */
static int failures, verbose;
static uint32_t seed;                                 /* this run's noise sequences */
static int runs = 6;                                  /* noisy models: band powers averaged over runs seeds */
enum { M_NZ, M_VA, M_PD, M_BD, M_MD };
static int mode = M_NZ;

static float ref_buf[48000 * 13], port_buf[88200 * 13];      /* REF_SECONDS up to 12 */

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

#define NB 23                                         /* third-octave bands from 63 Hz to 10 kHz (11.3 kHz top edge): near
                                                       * Plaits' 24 kHz Nyquist its filters bend, a rate difference */
static double band_lo(int b) { return 63.0 * pow(2.0, (b - 0.5) / 3.0); }

/* power per band (a sine of amplitude 1 = 0.5), Welch: Hann windows of n_fft, hop n_fft / 2 */
static void bands(const float *x, int n, double rate, double *out)
{
    const int nf = rate > 60000 ? 32768 : 16384;      /* about 2.8 Hz a bin: low resonances stay in their band */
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
    static plaits::NoiseEngine nz;
    static plaits::VirtualAnalogEngine va;
    static plaits::PhaseDistortionEngine pd;
    static plaits::BassDrumEngine bd;
    static plaits::ModalEngine md;
    plaits::Engine &e = mode == M_VA ? (plaits::Engine &)va : mode == M_PD ? (plaits::Engine &)pd
                      : mode == M_BD ? (plaits::Engine &)bd : mode == M_MD ? (plaits::Engine &)md : (plaits::Engine &)nz;
    e.Init(&alloc);
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * (an_s + skip_s)) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    stmlib::Limiter lim;                              /* voice.cc's ChannelPostProcessor for a negative out_gain */
    lim.Init();
    if (mode == M_BD)                                 /* settle the overdrive's gains (they glide in from 0 on the
                                                       * first block after power-on) before the strike */
        for (int i = 0; i < 8; i++) { p.trigger = plaits::TRIGGER_LOW; e.Render(p, out, aux, 12, &env); }
    if (mode == M_MD)                                 /* settle the smoothed harmonics (they glide in from 0 after
                                                       * power-on; Norn's start at the knob) before the strike */
        for (int i = 0; i < 2000; i++) { p.trigger = plaits::TRIGGER_LOW; e.Render(p, out, aux, 12, &env); }
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        e.Render(p, out, aux, 12, &env);
        if (mode == M_NZ || mode == M_MD) {         /* peak follower, then x 0.8; Clip16 */
            lim.Process(1.0f, out, 12);
            if (mode == M_MD) for (int j = 0; j < 12; j++) out[j] = out[j] > 1 ? 1 : out[j] < -1 ? -1 : out[j];
        }
        else for (int j = 0; j < 12; j++) out[j] *= mode == M_PD ? 0.7f : 0.8f;   /* VA, BD 0.8 */   /* out_gain */
        memcpy(ref_buf + i, out, sizeof out);
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * (an_s + skip_s)) / NZ_BLOCK * NZ_BLOCK;
    int16_t out[NZ_BLOCK];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    if (mode == M_MD) {
        static md_voice v;
        memset(&v, 0, sizeof v);
        md_voice_note(&v);
        md_knobs k;
        md_knobs_make(&k, h, t, m, inc);
        for (int i = 0; i < n; i += MD_BLOCK) {
            md_render(&v, &k, MD_BLOCK, 32767, out);
            for (int j = 0; j < MD_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
        }
        return n;
    }
    if (mode == M_BD) {
        static bd_voice v;
        memset(&v, 0, sizeof v);
        bd_voice_note(&v);
        bd_knobs k;
        bd_knobs_make(&k, h, t, m, inc);
        for (int i = 0; i < n; i += BD_BLOCK) {
            bd_render(&v, &k, BD_BLOCK, 32767, out);
            for (int j = 0; j < BD_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
        }
        return n;
    }
    if (mode == M_PD) {
        static pd_voice v;
        memset(&v, 0, sizeof v);
        pd_knobs k;
        pd_knobs_make(&k, h, t, m, inc);
        for (int i = 0; i < n; i += PD_BLOCK) {
            pd_render(&v, &k, PD_BLOCK, 32767, out, fm_sine_q);
            for (int j = 0; j < PD_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
        }
        return n;
    }
    if (mode == M_VA) {
        static va_voice v;
        memset(&v, 0, sizeof v);
        va_knobs k;
        va_knobs_make(&k, h, t, m, inc);
        for (int i = 0; i < n; i += VA_BLOCK) {
            va_render(&v, &k, VA_BLOCK, 32767, out);
            for (int j = 0; j < VA_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
        }
        return n;
    }
    static nz_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;                       /* a noise sequence of its own */
    nz_voice_note(&v);
    nz_knobs k;
    nz_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += NZ_BLOCK) {
        nz_render(&v, &k, NZ_BLOCK, 32767, out);
        for (int j = 0; j < NZ_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    const int sr = (int)(REF_RATE * skip_s), sp = (int)(PORT_RATE * skip_s);
    double a[NB] = { 0 }, b[NB] = { 0 };
    for (int run = 0; run < runs; run++) {            /* each run its own noise in both engines */
        seed = (uint32_t)run + 1;
        int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        if (mode == M_BD || mode == M_MD) {           /* half a window of silence before the strike, so the first
                                                       * window's taper does not hide a short hit */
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
    /* band by band, over the bands within 40 dB of the loudest: the rms and the worst difference in dB */
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * (mode != M_NZ ? 1e-3 : 1e-4)) continue;   /* VA, PD: Plaits' aliasing sits 30 .. 40 dB down */
        if (mode == M_PD) {                           /* synced to the note: a band with no harmonic holds only
                                                       * aliasing, which differs between the two rates */
            const double f0 = 440.0 * pow(2.0, (note - 69) / 12);
            if (floor(band_lo(i + 1) / f0) * f0 < band_lo(i)) continue;
        }   /* VA: Plaits' aliasing sits 30 .. 40 dB down */
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)\n", 63.0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d);
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    /* noise is compared statistically (averaged over runs seeds): band levels within 2 dB rms, none past 5 dB, loudness
     * within 2 dB. With timbre at 0 the clock steps twice a second: three random steps a run, the same seeds for every
     * setting, so the level is chance (shown, not scored; host_test.c checks that clock's rate) */
    /* VA with the saw at unison or an octave (harmonics 0.25, 0.5, 0.75: 0, 12.01 semitones) and both oscillators
     * sounding: the two beat, and the bands depend on their starting phases (shown, not scored; harmonics 0 and 1 and
     * each oscillator alone are scored) */
    const int beat = mode == M_VA && harm > 0.1f && harm < 0.9f && timbre > 0.1f && morph < 0.9f;
    /* PD whose bent phase sweeps past Plaits' 24 kHz Nyquist at its fastest (note + index x triangle frequency x its
     * steeper slope): aliasing fills the bands, unlike at each rate (shown, not scored) */
    int alias = 0;
    if (mode == M_PD) {
        const double f0 = 440.0 * pow(2.0, (note - 69) / 12), x = harm * 128;
        const int i = (int)x;
        const double ratio = (fm_ratio[i] + (fm_ratio[i + 1] - (double)fm_ratio[i]) * (x - i)) / 65536.0;
        const double fm = f0 * ratio, pw = 0.5 + 0.49 * morph, amt = 8 * timbre * timbre * (1 - 3.8 * fm / 95744.68);
        alias = f0 + amt * fm * (1 / pw > 1 / (1 - pw) ? 1 / pw : 1 / (1 - pw)) > 24000;
    }
    const int sparse = (mode == M_NZ && timbre < 0.1f) || beat || alias;
    const int bad = !sparse && (rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0);
    printf("%s note %3.0f harm %.2f timbre %.2f morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : sparse ? "-   " : "ok  ", note, harm, timbre, morph, loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

int main(int argc, char **argv)
{
    if (getenv("REF_SECONDS")) an_s = atof(getenv("REF_SECONDS"));
    if (an_s > 12) an_s = 12;
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (argc > 1 && !strcmp(argv[1], "nz")) { mode = M_NZ; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "va")) { mode = M_VA; runs = 1; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "pd")) { mode = M_PD; runs = 1; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "bd")) { mode = M_BD; runs = 1; skip_s = 0; an_s = 1.0; argc--; argv++; }
    else if (argc > 1 && !strcmp(argv[1], "md")) { mode = M_MD; runs = 1; skip_s = 0; an_s = 1.0; argc--; argv++; }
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
