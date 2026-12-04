/* The listening test for the spectral blend (bp_spectral.h): makes four 3-second test sounds, blends two pairs at 25,
 * 50 and 75% both ways (a plain crossfade, and the spectral blend), writes WAVs, and checks the blend itself: A
 * blended with A gives A back, the ends copy their recording, nothing clips.
 *   gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/blend_listen.c -lm -o /tmp/bp_listen && /tmp/bp_listen build/blend
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "bp_spectral.h"

#define SR  44100
#define LEN (SR * 3)
static int16_t sine[8192];
static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); failures++; } }

static void wav(const char *dir, const char *name, const int16_t *s, int n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); failures++; return; }
    uint32_t rate = SR, d = (uint32_t)n * 2, br = SR * 2, sz = 36 + d, fl = 16;
    uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&d, 4, 1, f);
    fwrite(s, 2, (size_t)n, f);
    fclose(f);
}

static void normalise(const double *x, int16_t *out, int n)       /* peak at -3 dBFS */
{
    double pk = 1e-9;
    for (int i = 0; i < n; i++) if (fabs(x[i]) > pk) pk = fabs(x[i]);
    for (int i = 0; i < n; i++) out[i] = (int16_t)lrint(x[i] / pk * 23197);
}

static double env(int i, double att, double rel)                     /* attack and release in seconds */
{
    double s = (double)i / SR, e = 1;
    if (s < att) e = s / att;
    if (s > 3 - rel) e = (3 - s) / rel;
    return e < 0 ? 0 : e;
}

/* a sung "ah" at 130 Hz: harmonics shaped by three formants, with vibrato */
static void make_voice(int16_t *out)
{
    static double x[LEN];
    const double f1 = 730, f2 = 1090, f3 = 2440;
    double ph = 0;
    for (int i = 0; i < LEN; i++) {
        double f0 = 130 * (1 + 0.012 * sin(2 * M_PI * 5.2 * i / SR) * fmin(1, (double)i / SR));
        ph += 2 * M_PI * f0 / SR;
        double v = 0;
        for (int h = 1; h * f0 < 8000; h++) {
            double f = h * f0;
            double a = exp(-pow((f - f1) / 110, 2)) + 0.6 * exp(-pow((f - f2) / 120, 2)) + 0.25 * exp(-pow((f - f3) / 160, 2))
                       + 0.02;
            v += a / sqrt(h) * sin(h * ph);
        }
        x[i] = v * env(i, 0.08, 0.25);
    }
    normalise(x, out, LEN);
}

/* a plucked string at 196 Hz (Karplus-Strong) */
static void make_pluck(int16_t *out)
{
    static double x[LEN];
    const int p = (int)lrint((double)SR / 196);
    double *line = calloc((size_t)p, sizeof *line);
    srand(7);
    for (int i = 0; i < p; i++) line[i] = (double)rand() / RAND_MAX * 2 - 1;
    for (int i = 0, j = 0; i < LEN; i++, j = (j + 1) % p) {
        double y = line[j];
        line[j] = 0.4985 * (y + line[(j + 1) % p]);
        x[i] = y * env(i, 0.002, 0.05);
    }
    free(line);
    normalise(x, out, LEN);
}

/* a soft pad at 220 Hz: three detuned saw-like voices, slow swell */
static void make_pad(int16_t *out)
{
    static double x[LEN];
    const double det[3] = { 1, 1.004, 0.9963 };
    for (int i = 0; i < LEN; i++) {
        double v = 0;
        for (int d = 0; d < 3; d++)
            for (int h = 1; h * 220 * det[d] < 6000; h++) v += sin(2 * M_PI * 220 * det[d] * h * i / SR) / (h * h * 0.5 + h);
        x[i] = v * env(i, 0.8, 0.4);
    }
    normalise(x, out, LEN);
}

/* a bell at 440 Hz: inharmonic partials, each decaying at its own rate */
static void make_bell(int16_t *out)
{
    static double x[LEN];
    const double r[6] = { 0.5, 1, 1.183, 1.506, 2.0, 2.74 }, a[6] = { 0.6, 1, 0.7, 0.5, 0.35, 0.25 },
                 dec[6] = { 1.2, 2.2, 2.8, 3.5, 4.5, 6 };
    for (int i = 0; i < LEN; i++) {
        double s = (double)i / SR, v = 0;
        for (int k = 0; k < 6; k++) v += a[k] * exp(-dec[k] * s) * sin(2 * M_PI * 440 * r[k] * s);
        x[i] = v * env(i, 0.002, 0.05);
    }
    normalise(x, out, LEN);
}

static void spectral(const int16_t *a, const int16_t *b, int16_t *out, int32_t t)
{
    static sb_state st;
    sb_begin(&st, a, LEN, b, LEN, out, t, sine);
    int frames = 0;
    while (!sb_step(&st, sine)) frames++;
    (void)frames;
}

static double snr_db(const int16_t *ref, const int16_t *x, int from, int to)
{
    double s = 0, e = 0;
    for (int i = from; i < to; i++) { double d = (double)x[i] - ref[i]; s += (double)ref[i] * ref[i]; e += d * d; }
    return e > 0 ? 10 * log10(s / e) : 200;
}

static int peak(const int16_t *x) { int p = 0; for (int i = 0; i < LEN; i++) if (abs(x[i]) > p) p = abs(x[i]); return p; }

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/blend";
    mkdir(dir, 0755);
    for (int k = 0; k < 8192; k++) sine[k] = (int16_t)lrint(32767 * sin(2 * M_PI * k / 8192));

    static int16_t voice[LEN], pluck[LEN], pad[LEN], bell[LEN], out[LEN];
    make_voice(voice); make_pluck(pluck); make_pad(pad); make_bell(bell);

    /* the blend itself: A with A gives A back (the analysis and resynthesis), the ends copy, nothing clips */
    spectral(voice, voice, out, SB_ONE / 2);
    double s = snr_db(voice, out, 0, LEN);
    printf("voice blended with itself at 50%%: %.1f dB signal to error\n", s);
    check(s > 60, "spectral: A with A gives A back within 60 dB");
    spectral(pluck, pluck, out, SB_ONE / 3);
    s = snr_db(pluck, out, 0, LEN);
    printf("pluck blended with itself at 33%%: %.1f dB signal to error\n", s);
    check(s > 60, "spectral: the pluck with itself within 60 dB");
    spectral(voice, pluck, out, 0);
    check(!memcmp(out, voice, sizeof out), "spectral: 0% copies A");
    spectral(voice, pluck, out, SB_ONE);
    check(!memcmp(out, pluck, sizeof out), "spectral: 100% copies B");

    static const struct { const char *name; int16_t *a, *b; } pairs[2] = { { "voice-pluck", voice, pluck },
                                                                         { "pad-bell", pad, bell } };
    static const int pct[3] = { 25, 50, 75 };
    char name[128];
    for (int p = 0; p < 2; p++) {
        const char *an = p ? "pad" : "voice", *bn = p ? "bell" : "pluck";
        snprintf(name, sizeof name, "%s-A-%s.wav", pairs[p].name, an); wav(dir, name, pairs[p].a, LEN);
        snprintf(name, sizeof name, "%s-B-%s.wav", pairs[p].name, bn); wav(dir, name, pairs[p].b, LEN);
        for (int j = 0; j < 3; j++) {
            const int32_t t = pct[j] * SB_ONE / 100;
            for (int i = 0; i < LEN; i++)
                out[i] = (int16_t)((pairs[p].a[i] * (SB_ONE - t) + pairs[p].b[i] * t) >> 15);
            snprintf(name, sizeof name, "%s-crossfade-%d.wav", pairs[p].name, pct[j]); wav(dir, name, out, LEN);
            spectral(pairs[p].a, pairs[p].b, out, t);
            snprintf(name, sizeof name, "%s-spectral-%d.wav", pairs[p].name, pct[j]); wav(dir, name, out, LEN);
            int pk = peak(out);
            printf("%s spectral %d%%: peak %d\n", pairs[p].name, pct[j], pk);
            check(pk < 32767, "spectral: no clipping");
        }
    }
    printf("WAVs in %s\n", dir);
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
