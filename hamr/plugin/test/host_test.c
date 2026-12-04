/* Host test of Hamr's DSP (hm_dsp.h): the arithmetic, pitch found on made-up tones, playback at the sound's own pitch
 * and an octave up, blends, silence; and WAVs of two real recordings to hear against the floating-point prototype
 * (research/blendprobe/plugin/test/cycle_listen.c).
 *   gcc -O2 -Wall -Wextra -I hamr/plugin hamr/plugin/test/host_test.c -lm -o /tmp/hm_test && /tmp/hm_test
 *   /tmp/hm_test build/hamr a.wav b.wav gull viola        (two 16-bit PCM WAVs, any rate: the first 3 s of each)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "hm_dsp.h"

#define VOICE_RATE 88200
#define OP1_BLOCK_T 128                      /* voice samples a render call, as OP1_BLOCK */
#define OUT_MAX    (HM_LEN * 2 + 1024)       /* voice samples */
static int16_t sine[8192];
static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); failures++; } }

static hm_an an;
static int16_t tab_a[HM_NFR * HM_MIP], tab_b[HM_NFR * HM_MIP];
static hm_src src_a = { .tab = tab_a }, src_b = { .tab = tab_b };
static int16_t xa[HM_SR * 6], xb[HM_SR * 6];

static void wav(const char *dir, const char *name, const int16_t *x, int n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); failures++; return; }
    uint32_t rate = HM_SR, d = (uint32_t)n * 2, br = HM_SR * 2, sz = 36 + d, fl = 16;
    uint16_t pcm = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&d, 4, 1, f);
    fwrite(x, 2, (size_t)n, f);
    fclose(f);
}

/* analyse x (prepared in place) into s; -> host CPU seconds */
static double analyse(int16_t *x, int32_t n, hm_src *s)
{
    const clock_t c0 = clock();
    const int32_t len = hm_prepare(x, n);
    hm_an_begin(&an, x, len, s, sine);
    int last = -1, mono = 1;
    while (!hm_an_step(&an)) { int p = hm_an_progress(&an); if (p < last) mono = 0; last = p; }
    check(mono, "progress never goes back");
    return (double)(clock() - c0) / CLOCKS_PER_SEC;
}

/* a note held to the sources' end at blend t, speed 4096 (1x), key increment inc: voice samples rendered */
static int16_t vout[OUT_MAX];
static int play(int32_t t, uint32_t speed, uint32_t inc)
{
    hm_voice v;
    hm_voice_start(&v, 0);
    int n = 0;
    while (n + OP1_BLOCK_T <= OUT_MAX) {
        hm_voice_render(&v, &src_a, &src_b, t, speed, inc, 32767, vout + n, OP1_BLOCK_T);
        if (!v.on) break;
        n += OP1_BLOCK_T;
    }
    return n;
}

/* 88.2 -> 44.1 kHz: a 63-tap windowed-sinc low-pass at 20 kHz, every other sample (as the OP-1's decimator does) */
static int16_t out44[OUT_MAX / 2];
static int decimate(const int16_t *x, int n)
{
    static double h[63];
    static int made;
    if (!made) {
        for (int i = 0; i < 63; i++) {
            double m = i - 31, w = 0.42 - 0.5 * cos(2 * M_PI * i / 62) + 0.08 * cos(4 * M_PI * i / 62);
            double fc = 20000.0 / VOICE_RATE;
            h[i] = (m == 0 ? 2 * fc : sin(2 * M_PI * fc * m) / (M_PI * m)) * w;
        }
        made = 1;
    }
    int k = 0;
    for (int i = 0; i < n; i += 2) {
        double s = 0;
        for (int j = 0; j < 63; j++) { int q = i - 31 + j; if (q >= 0 && q < n) s += h[j] * x[q]; }
        long v = lrint(s);
        out44[k++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    return k;
}

/* frequency from zero crossings (rising) of x[from, to) at rate */
static double freq(const int16_t *x, int from, int to, double rate)
{
    int first = -1, last = -1, n = 0;
    for (int i = from + 1; i < to; i++) if (x[i - 1] < 0 && x[i] >= 0) { if (first < 0) first = i; last = i; n++; }
    return n > 1 ? (n - 1) * rate / (last - first) : 0;
}

static void tone(int16_t *x, int n, double f0, int harmonics)
{
    for (int i = 0; i < n; i++) {
        double v = 0;
        for (int h = 1; h <= harmonics && h * f0 < 20000; h++) v += sin(2 * M_PI * f0 * h * i / HM_SR + 0.4 * h) / h;
        x[i] = (int16_t)lrint(v * 9000);
    }
}

/* 16-bit PCM WAV, any rate and channels: mixed to mono, resampled to 44.1 kHz (Catmull-Rom), up to 6 s */
static int load_wav(const char *path, int16_t *x, int max)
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
        m[k] = v / ch;
    }
    free(d);
    int out = (int)((double)frames * HM_SR / rate);
    if (out > max) out = max;
    for (int i = 0; i < out; i++) {
        double p = (double)i * rate / HM_SR; long j = (long)floor(p); double fr = p - j, y[4];
        for (int k = 0; k < 4; k++) { long q = j - 1 + k; y[k] = q >= 0 && q < frames ? m[q] : 0; }
        double v = y[1] + 0.5 * fr * (y[2] - y[0] + fr * (2 * y[0] - 5 * y[1] + 4 * y[2] - y[3] + fr * (3 * (y[1] - y[2]) + y[3] - y[0])));
        long q = lrint(v);
        x[i] = (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q);
    }
    free(m);
    printf("%s: %d Hz, %d channel(s), %.2f s\n", path, rate, ch, (double)frames / rate);
    return out;
}

static double median_hz(const hm_src *s)
{
    static double v[HM_NFR];
    int n = 0;
    for (int k = 0; k < s->nfr; k++) if (s->rms[k] > 300) v[n++] = HM_SR / exp2(s->lp[k] / 65536.0);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && v[j - 1] > v[j]; j--) { double t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
    return n ? v[n / 2] : 0;
}

static void write_set(const char *dir, const char *na, const char *nb)
{
    static const int pct[5] = { 0, 25, 50, 75, 100 };
    char name[200];
    for (int i = 0; i < 5; i++) {
        int n = play(pct[i] == 100 ? 32767 : pct[i] * 32768 / 100, 4096, HM_INC_C4);
        int m = decimate(vout, n);
        if (pct[i] == 0) snprintf(name, sizeof name, "%s-%s-A-hamr.wav", na, nb);
        else if (pct[i] == 100) snprintf(name, sizeof name, "%s-%s-B-hamr.wav", na, nb);
        else snprintf(name, sizeof name, "%s-%s-hamr-%d.wav", na, nb, pct[i]);
        wav(dir, name, out44, m);
    }
    /* an octave up, and frozen (speed 0) for a second, 1 s in */
    int n = play(16384, 4096, HM_INC_C4 * 2);
    snprintf(name, sizeof name, "%s-%s-hamr-50-octave-up.wav", na, nb); wav(dir, name, out44, decimate(vout, n));
    hm_voice v; hm_voice_start(&v, HM_U_END / 3);
    for (n = 0; n < VOICE_RATE; n += OP1_BLOCK_T) hm_voice_render(&v, &src_a, &src_b, 16384, 0, HM_INC_C4, 32767, vout + n, OP1_BLOCK_T);
    snprintf(name, sizeof name, "%s-%s-hamr-50-frozen.wav", na, nb); wav(dir, name, out44, decimate(vout, n));
}

int main(int argc, char **argv)
{
    for (int i = 0; i < 8192; i++) sine[i] = (int16_t)lrint(sin(2 * M_PI * i / 8192) * 32767);
    const char *dir = argc > 1 ? argv[1] : "build/hamr";
    mkdir(dir, 0755);

    /* arithmetic */
    check(hm_log2_q16(1) == 0 && hm_log2_q16(1024) == 10 << 16, "log2 of powers of two");
    check(abs(hm_log2_q16(3000) - (int32_t)lrint(log2(3000) * 65536)) < 40, "log2(3000)");
    check(hm_exp2_q16(10 << 16) == 1024, "exp2(10)");
    check(abs((int32_t)hm_exp2_q16((int32_t)lrint(log2(3000.0) * 65536)) - 3000) < 2, "exp2(log2(3000))");
    check(hm_isqrt64(1000000) == 1000 && hm_isqrt64(((uint64_t)1 << 40)) == 1 << 20, "isqrt");

    /* pitch and playback on made-up tones: 220 Hz and 1.3 kHz, played at C4 and an octave up */
    static const double f0s[3] = { 110, 220, 1300 };
    for (int i = 0; i < 3; i++) {
        tone(xa, HM_LEN, f0s[i], 30);
        memcpy(xb, xa, sizeof xa);
        double sec = analyse(xa, HM_LEN, &src_a);
        analyse(xb, HM_LEN, &src_b);
        double hz = median_hz(&src_a);
        char what[96];
        snprintf(what, sizeof what, "pitch of a %.0f Hz tone (found %.1f)", f0s[i], hz);
        check(fabs(hz / f0s[i] - 1) < 0.003, what);
        int n = play(16384, 4096, HM_INC_C4), m = decimate(vout, n);
        double fo = freq(out44, m / 4, m * 3 / 4, HM_SR);
        snprintf(what, sizeof what, "plays a %.0f Hz tone at C4 at its pitch (%.1f)", f0s[i], fo);
        check(fabs(fo / f0s[i] - 1) < 0.003, what);
        snprintf(what, sizeof what, "plays %.0f Hz for 3 s (%d samples)", f0s[i], m);
        check(abs(m - HM_LEN) < 2 * HM_HOP, what);
        n = play(16384, 4096, HM_INC_C4 * 2); m = decimate(vout, n);
        fo = freq(out44, m / 4, m * 3 / 4, HM_SR);
        snprintf(what, sizeof what, "an octave up: %.0f Hz (%.1f)", 2 * f0s[i], fo);
        check(fabs(fo / (2 * f0s[i]) - 1) < 0.003, what);
        double rms = 0; for (int j = m / 4; j < m * 3 / 4; j++) rms += (double)out44[j] * out44[j];
        rms = sqrt(rms / (m / 2));
        snprintf(what, sizeof what, "%.0f Hz plays at the source's loudness (rms %.0f)", f0s[i], rms);
        check(rms > 3000 && rms < 12000, what);
        printf("%6.0f Hz: found %.1f, plays %.1f; analysis %.2f s host CPU\n", f0s[i], hz, freq(out44, m / 4, m * 3 / 4, HM_SR) / 2, sec);
    }
    /* a blend sits between: 220 and 330 Hz at 50% plays sqrt(220 x 330) */
    tone(xa, HM_LEN, 220, 20); tone(xb, HM_LEN, 330, 20);
    analyse(xa, HM_LEN, &src_a); analyse(xb, HM_LEN, &src_b);
    {
        int n = play(16384, 4096, HM_INC_C4), m = decimate(vout, n);
        double fo = freq(out44, m / 4, m * 3 / 4, HM_SR);
        check(fabs(fo / sqrt(220.0 * 330) - 1) < 0.004, "50% of 220 and 330 Hz plays 269.4 Hz");
        n = play(32767, 4096, HM_INC_C4); m = decimate(vout, n);
        check(fabs(freq(out44, m / 4, m * 3 / 4, HM_SR) / 330 - 1) < 0.003, "100% plays B's pitch");
        n = play(16384, 8192, HM_INC_C4);
        check(abs(n / 2 - HM_LEN / 2) < 2 * HM_HOP, "speed 2x lasts half as long");
    }
    /* different lengths meet: 3 s and 1.5 s at 50% play about 2.25 s, at 100% about 1.5 s */
    tone(xa, HM_LEN, 220, 20); tone(xb, HM_LEN / 2, 330, 20);
    analyse(xa, HM_LEN, &src_a); analyse(xb, HM_LEN / 2, &src_b);
    {
        int n = play(16384, 4096, HM_INC_C4);
        check(abs(n / 2 - HM_LEN * 3 / 4) < 2 * HM_HOP, "3 s and 1.5 s blended at 50% last 2.25 s");
        n = play(32767, 4096, HM_INC_C4);
        check(abs(n / 2 - HM_LEN / 2) < 2 * HM_HOP, "at 100% they last B's 1.5 s");
    }
    /* silence: nothing analysed, nothing played */
    memset(xa, 0, sizeof xa);
    analyse(xa, HM_LEN, &src_a);
    check(src_a.nfr == 0, "silence analyses to nothing");
    check(play(16384, 4096, HM_INC_C4) == 0, "nothing analysed plays nothing");

    /* real recordings */
    if (argc > 3) {
        int na = load_wav(argv[2], xa, HM_SR * 6), nb = load_wav(argv[3], xb, HM_SR * 6);
        if (!na || !nb) return 1;
        double ta = analyse(xa, na, &src_a), tb = analyse(xb, nb, &src_b);
        const char *a = argc > 4 ? argv[4] : "A", *b = argc > 5 ? argv[5] : "B";
        printf("%s: %d frames, pitch median %.1f Hz (%.2f s host CPU)\n", a, src_a.nfr, median_hz(&src_a), ta);
        printf("%s: %d frames, pitch median %.1f Hz (%.2f s host CPU)\n", b, src_b.nfr, median_hz(&src_b), tb);
        write_set(dir, a, b);
        printf("WAVs in %s\n", dir);
    }
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
