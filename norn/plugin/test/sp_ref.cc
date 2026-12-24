/* Norn's speech against Plaits itself: Plaits' own speech engine (float, 47,872 Hz, from the Mutable Instruments
 * checkout, TRIG patched: one rising edge at the start, as a key; voice.cc's limiter for its out_gain of -0.7, or its
 * aux_gain of 0.8) and Norn's integer port (sp_dsp.h, 88.2 kHz as the OP-1 hears it: no treble lift) at the same note
 * and knobs. The LPC's unvoiced sounds are noise, so each setting is averaged over 4 runs with other noise. A sanity
 * check on a few dozen settings spread over the three voices, their crossings and the five word banks, not a sweep.
 * Two of them FAIL for reasons that are not the port's: "echo" at note 72 (harm 0.79) on OUT is right in every band
 * with a harmonic in it, and 4 to 8 dB under Plaits in the bands below and between them, 25 dB down: the clicks where
 * a frame changes, whose size goes with where in the pitch period the change falls. And AUX where harmonics crosses
 * the naive voice and SAM (harm 0.08) adds two buzzes at the same pitch, so their sum goes with their phases, which
 * here are those of a Plaits just switched on (its oscillators ramp up from rest over their first block); in a
 * Plaits that has played a note before, they are anywhere.
 * Modes:
 *   (none)  OUT: third-octave band levels (63 Hz .. 10 kHz) and loudness over the note's first 1.2 s (vowels) or the
 *           whole word (2 s; 4.5 s where timbre slows it)
 *   aux     Plaits' AUX against Norn's, the same way
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/sp_ref.cc "$MI"/plaits/dsp/engine/speech_engine.cc \
 *       "$MI"/plaits/dsp/speech/naive_speech_synth.cc "$MI"/plaits/dsp/speech/sam_speech_synth.cc \
 *       "$MI"/plaits/dsp/speech/lpc_speech_synth.cc "$MI"/plaits/dsp/speech/lpc_speech_synth_controller.cc \
 *       "$MI"/plaits/dsp/speech/lpc_speech_synth_phonemes.cc "$MI"/plaits/dsp/speech/lpc_speech_synth_words.cc \
 *       "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_sp_ref
 *   /tmp/norn_sp_ref            the settings;   /tmp/norn_sp_ref 60 0.36 0.5 0.5   one, band by band
 *   /tmp/norn_sp_ref aux
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine/speech_engine.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/random.h"
#include "stmlib/dsp/limiter.h"
extern "C" {
#include "sp_dsp.h"
#include "fm_tables.h"
}

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static double an_s = 1.2;
static int failures, verbose, runs = 4, aux_mode;
static uint32_t seed;

static float ref_buf[48000 * 6], port_buf[88200 * 6];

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
    const int nf = rate > 60000 ? 16384 : 8192;
    static double re[16384], im[16384], acc[8193];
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
    static plaits::SpeechEngine e;
    e.Init(&alloc);
    e.Reset();
    stmlib::Random::Seed(seed * 2654435761u + 0x21);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = harm; p.timbre = timbre; p.morph = morph; p.accent = 0.8f;
    const int n = (int)(REF_RATE * an_s) / 12 * 12;
    float out[12], aux[12];
    bool env = false;
    stmlib::Limiter lim;                              /* voice.cc's ChannelPostProcessor for out_gain -0.7 */
    lim.Init();
    for (int i = 0; i < n; i += 12) {
        p.trigger = i == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* a key: TRIG patched */
        e.Render(p, out, aux, 12, &env);
        if (aux_mode) { for (int j = 0; j < 12; j++) out[j] = aux[j] * 0.8f; }    /* aux_gain 0.8 */
        else lim.Process(0.7f, out, 12);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = out[j] > 1 ? 1 : out[j] < -1 ? -1 : out[j];   /* Clip16 */
    }
    return n;
}

static int render_port(double note, float harm, float timbre, float morph)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int n = (int)(PORT_RATE * an_s) / SP_BLOCK * SP_BLOCK;
    int16_t out[SP_BLOCK];
    const int32_t h = (int32_t)(harm * 32767), t = (int32_t)(timbre * 32767), m = (int32_t)(morph * 32767);
    static sp_voice v;
    memset(&v, 0, sizeof v);
    v.rng = seed * 40503u + 1u;
    sp_voice_note(&v);
    sp_knobs k;
    sp_knobs_make(&k, h, t, m, inc);
    for (int i = 0; i < n; i += SP_BLOCK) {
        if (aux_mode) sp_render_aux(&v, &k, SP_BLOCK, 32767, out, fm_sine_q); else sp_render(&v, &k, SP_BLOCK, 32767, out, fm_sine_q);
        for (int j = 0; j < SP_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, float harm, float timbre, float morph)
{
    double a[NB] = { 0 }, b[NB] = { 0 };
    an_s = harm > 0.434f ? (timbre < 0.3f ? 4.5 : 2.0) : 1.2;
    for (int run = 0; run < runs; run++) {
        seed = (uint32_t)run + 1;
        const int nr = render_ref(note, harm, timbre, morph), np = render_port(note, harm, timbre, morph);
        if (run == 0 && getenv("REF_DUMP")) {         /* the first of each, raw floats, for a closer look */
            FILE *f = fopen("/tmp/sp_ref.f32", "wb"); fwrite(ref_buf, sizeof(float), nr, f); fclose(f);
            f = fopen("/tmp/sp_port.f32", "wb"); fwrite(port_buf, sizeof(float), np, f); fclose(f);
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
    printf("%s note %3.0f harm %.3f timbre %.2f morph %.2f: level %6.1f dB, loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : "ok  ", note, harm, timbre, morph, 10 * log10(ta + 1e-20), loud, rmsd, worst, 63.0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (getenv("REF_RUNS")) runs = atoi(getenv("REF_RUNS"));
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), (float)atof(argv[2]), (float)atof(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    static const float set[][4] = {                   /* note, harmonics, timbre, morph */
        /* the naive voice; naive + SAM */
        { 48, 0.0f, 0.5f, 0.5f }, { 60, 0.0f, 0.2f, 0.8f }, { 36, 0.0f, 0.9f, 0.1f }, { 72, 0.0f, 0.5f, 0.3f },
        { 60, 0.08f, 0.5f, 0.5f },
        /* SAM; SAM + LPC */
        { 60, 0.167f, 0.5f, 0.5f }, { 48, 0.167f, 0.0f, 0.2f }, { 72, 0.167f, 1.0f, 0.9f }, { 36, 0.167f, 0.5f, 0.7f },
        { 60, 0.25f, 0.5f, 0.5f },
        /* LPC vowels */
        { 60, 0.36f, 0.5f, 0.5f }, { 48, 0.36f, 0.2f, 0.1f }, { 72, 0.36f, 0.8f, 0.9f }, { 36, 0.34f, 0.5f, 0.3f },
        /* words: red, seven, m, november, echo, waveform, instrument, zero, green (slow), h (quick) */
        { 60, 0.48f, 0.5f, 0.05f }, { 48, 0.585f, 0.5f, 0.68f }, { 60, 0.69f, 0.3f, 0.48f }, { 60, 0.79f, 0.5f, 0.52f },
        { 72, 0.79f, 0.7f, 0.17f }, { 48, 0.95f, 0.5f, 0.98f }, { 60, 1.0f, 0.6f, 0.43f }, { 36, 0.585f, 0.5f, 0.03f },
        { 60, 0.48f, 0.0f, 0.5f }, { 60, 0.69f, 1.0f, 0.29f },
    };
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) compare(set[i][0], set[i][1], set[i][2], set[i][3]);
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
