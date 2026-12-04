/* The listening test for the cycle blend: Ultra's "body" method, in floating point to judge the sound before any
 * fixed-point port. Each source is pitch-tracked (YIN), cut into one cycle every 256 samples, every cycle resampled to
 * 2048 points and turned so its fundamental starts at phase 0 (so cycles line up across time and across the two
 * sources), and its loudness kept apart (the cycle at unit RMS, the RMS as a curve). A blend at t takes both sources at
 * the same normalised time, mixes their cycles sample by sample, the pitch in between on a log scale and the loudness
 * linearly, and plays the result as a wavetable oscillator, band-limited to the output pitch.
 *   gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/cycle_listen.c -lm -o /tmp/bp_cycle && /tmp/bp_cycle build/cycle
 * Two recordings of your own (16-bit PCM WAV, any rate, mono or stereo; the first 3 s):
 *   /tmp/bp_cycle build/real a.wav b.wav gull viola
 * The OP-1-sized version (512-point cycles every 1024 samples, about 130 KB a recording): add -DTAB=512 -DHOP=1024.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SR     44100
#define LEN    (SR * 3)
#ifndef HOP
#define HOP    256                             /* samples between cycles; -DHOP=1024 for the OP-1-sized run */
#endif
#ifndef TAB
#define TAB    2048                            /* points per cycle; -DTAB=512 for the OP-1-sized run */
#endif
#define FMIN   60.0
#define FMAX   2000.0
#define YIN_W  1024
#define MAXLAG 736                              /* SR / FMIN + 1 */
#define NFR    (LEN / HOP + 1)

typedef struct {
    const char *name;
    double x[LEN];
    double f0[NFR], rms[NFR], conf[NFR];
    float cyc[NFR][TAB];
    int voiced;
} source;

static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); failures++; } }

/* ---------- output ---------- */
static void wav(const char *dir, const char *name, const double *x, int n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); failures++; return; }
    double pk = 1e-9;
    for (int i = 0; i < n; i++) if (fabs(x[i]) > pk) pk = fabs(x[i]);
    uint32_t rate = SR, d = (uint32_t)n * 2, br = SR * 2, sz = 36 + d, fl = 16;
    uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&d, 4, 1, f);
    for (int i = 0; i < n; i++) { int16_t s = (int16_t)lrint(x[i] / pk * 23197); fwrite(&s, 2, 1, f); }   /* -3 dBFS */
    fclose(f);
}

/* ---------- test sounds ---------- */
static double env(int i, double att, double rel)
{
    double s = (double)i / SR, e = 1;
    if (s < att) e = s / att;
    if (s > 3 - rel) e = (3 - s) / rel;
    return e < 0 ? 0 : e;
}

static void make_voice(double *x)                     /* a sung "ah" at 130 Hz with vibrato */
{
    const double f1 = 730, f2 = 1090, f3 = 2440;
    double ph = 0;
    for (int i = 0; i < LEN; i++) {
        double f0 = 130 * (1 + 0.012 * sin(2 * M_PI * 5.2 * i / SR) * fmin(1, (double)i / SR));
        ph += 2 * M_PI * f0 / SR;
        double v = 0;
        for (int h = 1; h * f0 < 8000; h++) {
            double f = h * f0;
            double a = exp(-pow((f - f1) / 110, 2)) + 0.6 * exp(-pow((f - f2) / 120, 2))
                       + 0.25 * exp(-pow((f - f3) / 160, 2)) + 0.02;
            v += a / sqrt(h) * sin(h * ph);
        }
        x[i] = v * env(i, 0.08, 0.25);
    }
}

static void make_pluck(double *x)                     /* a plucked string at 196 Hz (Karplus-Strong) */
{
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
}

static void make_string(double *x)                    /* a bowed string at 220 Hz: bright, slow bow, vibrato */
{
    double ph = 0;
    srand(11);
    for (int i = 0; i < LEN; i++) {
        double s = (double)i / SR;
        double f0 = 220 * (1 + 0.006 * sin(2 * M_PI * 5.8 * s) * fmin(1, s / 0.6));
        ph += 2 * M_PI * f0 / SR;
        double v = 0;
        for (int h = 1; h * f0 < 9000; h++) {                         /* saw-like, a body resonance near 3 kHz */
            double f = h * f0, body = 1 + 1.5 * exp(-pow((f - 2900) / 700, 2)) + 0.8 * exp(-pow((f - 500) / 150, 2));
            v += body / h * sin(h * ph);
        }
        v += 0.02 * ((double)rand() / RAND_MAX * 2 - 1);              /* bow noise */
        x[i] = v * env(i, 0.35, 0.3);
    }
}

static void make_gull(double *x)                      /* a gull: three "kee-ow" calls gliding 1.7 kHz -> 950 Hz, raspy */
{
    double ph = 0;
    srand(23);
    const double start[3] = { 0.05, 1.0, 1.95 }, dur = 0.75;
    for (int i = 0; i < LEN; i++) {
        double s = (double)i / SR, v = 0, f0 = 950;
        for (int c = 0; c < 3; c++) {
            double u = (s - start[c]) / dur;
            if (u < 0 || u > 1) continue;
            f0 = 950 + 750 * (u < 0.2 ? 1 : exp(-(u - 0.2) * 3.5));     /* holds high, then falls */
            double e = fmin(1, u / 0.08) * (1 - pow(u, 2.5));          /* quick onset, fades through the glide */
            double rasp = 1 + 0.35 * sin(2 * M_PI * 70 * s);              /* a rough flutter */
            ph += 2 * M_PI * f0 / SR;
            for (int h = 1; h * f0 < 10000; h++) v += e * rasp / (h * 0.7 + 0.3) * sin(h * ph + 0.3 * h);
        }
        x[i] = v + 0.01 * ((double)rand() / RAND_MAX * 2 - 1) * (v != 0);
    }
}

/* ---------- analysis ---------- */
static double at(const double *x, double p)           /* Catmull-Rom read, zero outside */
{
    int i = (int)floor(p);
    double f = p - i, y[4];
    for (int k = 0; k < 4; k++) { int j = i - 1 + k; y[k] = j >= 0 && j < LEN ? x[j] : 0; }
    return y[1] + 0.5 * f * (y[2] - y[0] + f * (2 * y[0] - 5 * y[1] + 4 * y[2] - y[3] + f * (3 * (y[1] - y[2]) + y[3] - y[0])));
}

/* YIN on the frame centred at c: the period in samples (0 when unvoiced) and its aperiodicity */
static double yin(const double *x, int c, double *ap)
{
    static double cm[MAXLAG + 2];
    const int s0 = c - YIN_W / 2, tmin = (int)(SR / FMAX);
    cm[0] = 1;
    double run = 0;
    for (int tau = 1; tau <= MAXLAG; tau++) {
        double sum = 0;
        for (int j = 0; j < YIN_W; j++) {
            int a = s0 + j, b = s0 + j + tau;
            double xa = a >= 0 && a < LEN ? x[a] : 0, xb = b >= 0 && b < LEN ? x[b] : 0;
            sum += (xa - xb) * (xa - xb);
        }
        run += sum;
        cm[tau] = run > 0 ? sum * tau / run : 1;
    }
    int best = 0;
    for (int tau = tmin; tau < MAXLAG; tau++)
        if (cm[tau] < 0.15) { while (tau + 1 < MAXLAG && cm[tau + 1] < cm[tau]) tau++; best = tau; break; }
    if (!best) {                                                         /* no dip under the threshold: the lowest */
        double m = 1e9;
        for (int tau = tmin; tau < MAXLAG; tau++) if (cm[tau] < m) { m = cm[tau]; best = tau; }
    }
    *ap = cm[best];
    double a = cm[best - 1], b = cm[best], cc = cm[best + 1], den = a - 2 * b + cc;   /* parabolic refinement */
    return best + (fabs(den) > 1e-12 ? 0.5 * (a - cc) / den : 0);
}

static void extract(const double *x, double t0, double period, float *out)
{
    for (int j = 0; j < TAB; j++) out[j] = (float)at(x, t0 + j * period / TAB);
}

static void analyse(source *s)
{
    double last = 0;
    s->voiced = 0;
    for (int k = 0; k < NFR; k++) {
        const int c = k * HOP;
        double ap, p = yin(s->x, c, &ap);
        double e = 0;
        for (int j = -YIN_W / 2; j < YIN_W / 2; j++) { int i = c + j; if (i >= 0 && i < LEN) e += s->x[i] * s->x[i]; }
        s->rms[k] = sqrt(e / YIN_W);
        s->conf[k] = 1 - ap;
        if (ap < 0.35 && s->rms[k] > 1e-4) { last = p; s->voiced++; }
        else if (last > 0) p = last;                                    /* unvoiced: hold the last good pitch */
        s->f0[k] = SR / p;
    }
    /* frames before the first voiced one take its pitch */
    int first = -1;
    for (int k = 0; k < NFR; k++) if (s->conf[k] > 0.65 && s->rms[k] > 1e-4) { first = k; break; }
    if (first > 0) for (int k = 0; k < first; k++) s->f0[k] = s->f0[first];
    /* smoothing: a running median of log pitch over about 40 ms; a frame an octave (or two) off it, or a fifth off
     * it, is moved onto it, so the tracker's octave slips and stray jumps don't become clicks and leaps */
    {
        static double lg[NFR], med[NFR], win[64];
        int half = (int)lrint(0.02 * SR / HOP); if (half < 1) half = 1; if (half > 31) half = 31;
        for (int k = 0; k < NFR; k++) lg[k] = log2(s->f0[k]);
        for (int k = 0; k < NFR; k++) {
            int n = 0;
            for (int j = k - half; j <= k + half; j++) win[n++] = lg[j < 0 ? 0 : j >= NFR ? NFR - 1 : j];
            for (int i = 1; i < n; i++) for (int j = i; j > 0 && win[j - 1] > win[j]; j--) { double x = win[j]; win[j] = win[j - 1]; win[j - 1] = x; }
            med[k] = win[n / 2];
        }
        for (int k = 0; k < NFR; k++) {
            double d = lg[k] - med[k];
            if (fabs(d) > 0.4) lg[k] = med[k];                            /* more than about a fourth off: the median */
            s->f0[k] = exp2(lg[k]);
        }
    }
    /* cycles: one period from the centre, turned so the fundamental starts at phase 0, at unit RMS */
    for (int k = 0; k < NFR; k++) {
        const double P = SR / s->f0[k], c = k * HOP;
        float *cy = s->cyc[k];
        extract(s->x, c - P / 2, P, cy);
        double re = 0, im = 0;
        for (int j = 0; j < TAB; j++) { re += cy[j] * cos(2 * M_PI * j / TAB); im -= cy[j] * sin(2 * M_PI * j / TAB); }
        const double phi = atan2(im, re);                                 /* the fundamental's phase */
        extract(s->x, c - P / 2 - phi / (2 * M_PI) * P, P, cy);       /* a shift of D turns it by 2 pi D / P */
        double e = 0;
        for (int j = 0; j < TAB; j++) e += (double)cy[j] * cy[j];
        e = sqrt(e / TAB);
        for (int j = 0; j < TAB; j++) cy[j] = e > 1e-6 ? (float)(cy[j] / e) : 0;
    }
}

/* ---------- blend and resynthesis ---------- */
static void fft(double *re, double *im, int n, int inv)
{
    for (int i = 1, j = 0; i < n; i++) {
        int b = n >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j |= b;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double a = (inv ? 2 : -2) * M_PI / len;
        for (int k = 0; k < len / 2; k++) {
            double wr = cos(a * k), wi = sin(a * k);
            for (int s = k; s < n; s += len) {
                int t = s + len / 2;
                double tr = wr * re[t] - wi * im[t], ti = wr * im[t] + wi * re[t];
                re[t] = re[s] - tr; im[t] = im[s] - ti; re[s] += tr; im[s] += ti;
            }
        }
    }
}

/* the source's state at frame position fk (fractional): its cycle (linear between frames), pitch, loudness */
static void source_at(const source *s, double fk, double *cyc, double *f0, double *rms)
{
    if (fk < 0) fk = 0;
    if (fk > NFR - 1) fk = NFR - 1;
    int k = (int)fk; double f = fk - k;
    int k1 = k + 1 < NFR ? k + 1 : k;
    for (int j = 0; j < TAB; j++) cyc[j] = (1 - f) * s->cyc[k][j] + f * s->cyc[k1][j];
    *f0 = exp((1 - f) * log(s->f0[k]) + f * log(s->f0[k1]));
    *rms = (1 - f) * s->rms[k] + f * s->rms[k1];
}

/* the blended table for output frame fk at blend t, band-limited to the output pitch; returns pitch and loudness */
static void blend_frame(const source *a, const source *b, double u, double t, double *tab, double *f0, double *rms)
{
    static double ca[TAB], cb[TAB], im[TAB];
    double fa, fb, ra, rb;
    source_at(a, u * (NFR - 1), ca, &fa, &ra);
    source_at(b, u * (NFR - 1), cb, &fb, &rb);
    for (int j = 0; j < TAB; j++) { tab[j] = (1 - t) * ca[j] + t * cb[j]; im[j] = 0; }
    *f0 = exp((1 - t) * log(fa) + t * log(fb));
    *rms = (1 - t) * ra + t * rb;
    fft(tab, im, TAB, 0);                                               /* keep the harmonics under 20 kHz */
    const int hmax = (int)(20000 / *f0);
    for (int h = hmax + 1; h <= TAB / 2; h++) { tab[h] = im[h] = 0; if (h < TAB / 2) { tab[TAB - h] = im[TAB - h] = 0; } }
    fft(tab, im, TAB, 1);
    for (int j = 0; j < TAB; j++) tab[j] /= TAB;
}

/* a whole blend: a wavetable oscillator, its table and pitch updated every HOP samples and crossfaded between */
static void render(const source *a, const source *b, double t, double *out)
{
    static double t0[TAB], t1[TAB];
    double f0a, r0, f0b, r1, ph = 0;
    blend_frame(a, b, 0, t, t0, &f0a, &r0);
    for (int k = 0; k * HOP < LEN; k++) {
        blend_frame(a, b, (double)(k + 1) / (NFR - 1), t, t1, &f0b, &r1);
        for (int i = 0; i < HOP && k * HOP + i < LEN; i++) {
            const double w = (double)i / HOP, f = exp((1 - w) * log(f0a) + w * log(f0b)), r = (1 - w) * r0 + w * r1;
            const double p = ph * TAB;
            const int j = (int)p; const double fr = p - j;
            const double v0 = t0[j % TAB] + fr * (t0[(j + 1) % TAB] - t0[j % TAB]);
            const double v1 = t1[j % TAB] + fr * (t1[(j + 1) % TAB] - t1[j % TAB]);
            out[k * HOP + i] = r * ((1 - w) * v0 + w * v1);
            ph += f / SR; ph -= floor(ph);
        }
        memcpy(t0, t1, sizeof t0); f0a = f0b; r0 = r1;
    }
}

static void median_pitch(const source *s)
{
    static double v[NFR];
    int n = 0;
    double lo = 1e9, hi = 0;
    for (int k = 0; k < NFR; k++) if (s->conf[k] > 0.65 && s->rms[k] > 1e-3) {
        v[n++] = s->f0[k]; if (s->f0[k] < lo) lo = s->f0[k]; if (s->f0[k] > hi) hi = s->f0[k];
    }
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && v[j - 1] > v[j]; j--) { double x = v[j]; v[j] = v[j - 1]; v[j - 1] = x; }
    printf("%-7s voiced frames %3d of %d, pitch median %.1f Hz (%.0f .. %.0f)\n", s->name, n, NFR, n ? v[n / 2] : 0, lo, hi);
}

/* a 16-bit PCM WAV, any rate and channel count: mixed to mono, resampled to 44.1 kHz, cut or padded to 3 s */
static int load_wav(const char *path, double *x)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot read %s\n", path); return 0; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return 0; }
    fclose(f);
    int ch = 0, rate = 0, bits = 0; long data = -1, bytes = 0;
    for (long i = 12; i + 8 <= n;) {
        uint32_t sz = d[i + 4] | d[i + 5] << 8 | d[i + 6] << 16 | (uint32_t)d[i + 7] << 24;
        if (!memcmp(d + i, "fmt ", 4)) { ch = d[i + 10] | d[i + 11] << 8; rate = (int)(d[i + 12] | d[i + 13] << 8 | d[i + 14] << 16 | (uint32_t)d[i + 15] << 24); bits = d[i + 22] | d[i + 23] << 8; }
        else if (!memcmp(d + i, "data", 4)) { data = i + 8; bytes = (long)sz < n - data ? (long)sz : n - data; }
        i += 8 + sz + (sz & 1);
    }
    if (data < 0 || bits != 16 || ch < 1 || rate < 8000) { printf("%s: not 16-bit PCM\n", path); free(d); return 0; }
    const long frames = bytes / (2 * ch);
    double *m = malloc((size_t)frames * sizeof *m);
    for (long k = 0; k < frames; k++) {
        double v = 0;
        for (int c = 0; c < ch; c++) v += (int16_t)(d[data + (k * ch + c) * 2] | d[data + (k * ch + c) * 2 + 1] << 8);
        m[k] = v / ch / 32768.0;
    }
    free(d);
    for (int i = 0; i < LEN; i++) {                                      /* Catmull-Rom, as at() */
        double p = (double)i * rate / SR; long j = (long)floor(p); double fr = p - j, y[4];
        for (int k = 0; k < 4; k++) { long q = j - 1 + k; y[k] = q >= 0 && q < frames ? m[q] : 0; }
        x[i] = y[1] + 0.5 * fr * (y[2] - y[0] + fr * (2 * y[0] - 5 * y[1] + 4 * y[2] - y[3] + fr * (3 * (y[1] - y[2]) + y[3] - y[0])));
    }
    free(m);
    printf("%s: %d Hz, %d channel(s), %.2f s\n", path, rate, ch, (double)frames / rate);
    return 1;
}

/* the originals, each resynthesised alone, and cycle blends at 25, 50 and 75% (crossfades dropped 2026-12-01: just layering) */
static void write_pair(const char *dir, source *a, source *b)
{
    static double out[LEN];
    static const int pct[3] = { 25, 50, 75 };
    char name[160];
    snprintf(name, sizeof name, "%s-%s-A-original.wav", a->name, b->name); wav(dir, name, a->x, LEN);
    snprintf(name, sizeof name, "%s-%s-B-original.wav", a->name, b->name); wav(dir, name, b->x, LEN);
    render(a, b, 0, out);
    snprintf(name, sizeof name, "%s-%s-A-resynth.wav", a->name, b->name); wav(dir, name, out, LEN);
    render(a, b, 1, out);
    snprintf(name, sizeof name, "%s-%s-B-resynth.wav", a->name, b->name); wav(dir, name, out, LEN);
    for (int j = 0; j < 3; j++) {
        const double t = pct[j] / 100.0;
        render(a, b, t, out);
        snprintf(name, sizeof name, "%s-%s-cycle-%d.wav", a->name, b->name, pct[j]); wav(dir, name, out, LEN);
        int bad = 0;
        for (int i = 0; i < LEN; i++) if (!isfinite(out[i])) bad++;
        check(!bad, "cycle blend: every sample finite");
    }
}

/* with no WAVs: the made-up test sounds; with two (16-bit PCM): those, named after the 4th and 5th arguments */
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/cycle";
    mkdir(dir, 0755);
    printf("cycles of %d points every %d samples\n", TAB, HOP);
    if (argc > 3) {
        static source a = { .name = "A" }, b = { .name = "B" };
        if (argc > 5) { a.name = argv[4]; b.name = argv[5]; }
        if (!load_wav(argv[2], a.x) || !load_wav(argv[3], b.x)) return 1;
        analyse(&a); median_pitch(&a);
        analyse(&b); median_pitch(&b);
        write_pair(dir, &a, &b);
    } else {
        static source voice = { .name = "voice" }, pluck = { .name = "pluck" }, string = { .name = "string" }, gull = { .name = "gull" };
        make_voice(voice.x); make_pluck(pluck.x); make_string(string.x); make_gull(gull.x);
        source *all[4] = { &voice, &pluck, &string, &gull };
        for (int i = 0; i < 4; i++) { analyse(all[i]); median_pitch(all[i]); }
        /* the tracker should find the pitches the sounds were made at */
        check(fabs(voice.f0[NFR / 2] - 130) < 4, "pitch: voice near 130 Hz");
        check(fabs(pluck.f0[NFR / 4] - 196) < 3, "pitch: pluck near 196 Hz");
        check(fabs(string.f0[NFR / 2] - 220) < 4, "pitch: string near 220 Hz");
        write_pair(dir, &gull, &string);
        write_pair(dir, &voice, &pluck);
        write_pair(dir, &voice, &string);
    }
    printf("WAVs in %s\n", dir);
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
