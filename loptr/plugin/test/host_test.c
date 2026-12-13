/* Host test of Loptr's DSP (lp_dsp.h, the same code the plugin runs) and the listening renders.
 * Checks: mix 0 bit-exact in every mode, silence settling to exact zeros after loud input, a stress run of random
 * knob jumps and mode changes on full-scale input (bounds-checked delay reads), notch depth of the still phasers and
 * flanger, the flanger's feedback sign, the LFO rate, the mono callback matching the master's left channel, spread 0
 * keeping L and R identical, knob jumps no rougher than slow sweeps, and the screen text (lp_screen.h).
 * Then WAVs under <dir>/loptr/ with settings.txt.
 *   gcc -O2 -Wall -fsanitize=address,undefined -DLP_CHECK -I loptr/plugin loptr/plugin/test/host_test.c -lm \
 *       -o /tmp/lp_test && /tmp/lp_test build
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef LP_CHECK
#define LP_ASSERT(x) do { if (!(x)) { printf("ASSERT %s (%s:%d)\n", #x, __FILE__, __LINE__); abort(); } } while (0)
#endif
#include "lp_dsp.h"
#include "lp_screen.h"

#define FS LP_RATE_HZ
static int16_t sine[8192];
static int failures;

static void check(int ok, const char *what) { printf("%s: %s\n", ok ? "ok  " : "FAIL", what); if (!ok) failures++; }
static double db(double r) { return 20 * log10(r > 1e-12 ? r : 1e-12); }
static uint32_t rng = 12345;
static int32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return (int32_t)(rng >> 1); }   /* 0 .. 2^31 */
static int16_t noise(int32_t amp) { return (int16_t)(((rnd() >> 15) - 32768) * amp >> 15); }

/* the seven control words: rate, depth, feedback, manual, mode, spread, mix */
typedef struct { int32_t q[7]; } knobs;
/* the DSP tests' base settings (0.1.0's defaults: 4-stage phaser, 0.4 Hz, depth 70%, feedback +0.30, mix 50%), kept apart
 * from the plugin's defaults so a change there doesn't move what these tests measure */
static const int32_t DEF[4] = { 15800, 22938, 22200, 16384 }, DEF2[3] = { 0, 16384, 16384 };
static const int32_t PDEF[4] = LP_DEFAULTS, PDEF2[3] = LP_P2_DEFAULTS;
static knobs dflt(int mode)
{
    knobs k = { { DEF[0], DEF[1], DEF[2], DEF[3], DEF2[0], DEF2[1], DEF2[2] } };
    k.q[4] = mode * 16384 - (mode ? 1 : 0);      /* 0, 16383, 32767: steps 0, 1, 2 */
    return k;
}
static const char *const MODE_NAME[3] = { "phaser4", "phaser8", "flanger" };
#define FB(x)  ((int32_t)(16384 + ((x) >= 0 ? 1 : -1) * (LP_FB_DEAD + fabs((double)(x)) / 0.85 * (16384 - LP_FB_DEAD - 1))))
#define RATE(hz) ((int32_t)(32767 * log((hz) / 0.02) / log(500)))

/* n a multiple of LP_N; r 0 for mono */
static void run(lp_state *s, int16_t *l, int16_t *r, int n, const knobs *k)
{
    for (int b = 0; b < n / LP_N; b++) {
        lp_control(s, k->q);
        if (r) lp_render_stereo(s, l + b * LP_N, r + b * LP_N, sine); else lp_render_mono(s, l + b * LP_N, sine);
    }
}
static lp_state *fresh(void) { lp_state *s = malloc(sizeof *s); lp_init(s); return s; }

/* gain of a still filter (depth 0) at frequency f: a sine through it, RMS of the last 0.1 s over the input's */
static double gain_at(const knobs *k, double f)
{
    const int n = (int)(0.4 * FS) / LP_N * LP_N, tail = (int)(0.1 * FS);
    int16_t *x = malloc(n * 2), *y = malloc(n * 2);
    for (int i = 0; i < n; i++) x[i] = y[i] = (int16_t)lrint(8000 * sin(2 * M_PI * f * i / FS));
    lp_state *s = fresh();
    run(s, y, 0, n, k);
    double ex = 0, ey = 0;
    for (int i = n - tail; i < n; i++) { ex += (double)x[i] * x[i]; ey += (double)y[i] * y[i]; }
    free(x); free(y); free(s);
    return db(sqrt(ey / ex));
}

static void test_mix0(void)
{
    const int n = FS / LP_N * LP_N;
    int16_t *l = malloc(n * 2), *r = malloc(n * 2), *l0 = malloc(n * 2), *r0 = malloc(n * 2);
    for (int mode = 0; mode < 3; mode++) {
        knobs k = dflt(mode);
        k.q[6] = 0; k.q[0] = RATE(10); k.q[1] = 32767; k.q[2] = FB(0.85);
        for (int i = 0; i < n; i++) { l[i] = l0[i] = noise(32767); r[i] = r0[i] = noise(32767); }
        lp_state *s = fresh();
        run(s, l, r, n, &k);
        int same = !memcmp(l, l0, n * 2) && !memcmp(r, r0, n * 2);
        free(s);
        s = fresh();
        run(s, l, 0, n, &k);
        same &= !memcmp(l, l0, n * 2);
        free(s);
        char what[80]; snprintf(what, sizeof what, "%s: mix 0 is the input bit for bit (mono and stereo)", MODE_NAME[mode]);
        check(same, what);
    }
    free(l); free(r); free(l0); free(r0);
}

static void test_silence(void)
{
    const int n = 3 * FS / LP_N * LP_N, loud = FS / LP_N * LP_N;
    int16_t *l = malloc(n * 2), *r = malloc(n * 2);
    for (int mode = 0; mode < 3; mode++)
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            knobs k = dflt(mode);
            k.q[2] = FB(0.85 * sgn); k.q[6] = 32767;
            for (int i = 0; i < n; i++) { l[i] = i < loud ? noise(32767) : 0; r[i] = i < loud ? noise(32767) : 0; }
            lp_state *s = fresh();
            run(s, l, r, n, &k);
            int last = 0;
            for (int i = 0; i < n; i++) if (l[i] || r[i]) last = i;
            free(s);
            char what[100];
            snprintf(what, sizeof what, "%s, feedback %+.2f: silence after noise is exact zeros %.2f s later", MODE_NAME[mode],
                     0.85 * sgn, (double)(last - loud) / FS);
            check(last < loud + FS, what);
        }
    free(l); free(r);
}

static void test_stress(void)
{
    const int blocks = 20 * FS / LP_N;
    int16_t l[LP_N], r[LP_N];
    lp_state *s = fresh();
    knobs k = dflt(0);
    for (int b = 0; b < blocks; b++) {
        if (b % 7 == 0) for (int i = 0; i < 4; i++) k.q[i] = (rnd() & 1) ? (rnd() & 32767) : ((rnd() & 1) ? 32767 : 0);
        if (b % 131 == 0) k.q[4] = rnd() & 32767;
        if (b % 13 == 0) { k.q[5] = rnd() & 32767; k.q[6] = rnd() & 32767; }
        for (int i = 0; i < LP_N; i++) {
            const int sq = ((b * LP_N + i) / 37) & 1;
            l[i] = (b & 256) ? (sq ? 32767 : -32768) : noise(32767);
            r[i] = (b & 512) ? -l[i] : noise(32767);
        }
        lp_control(s, k.q);
        lp_render_stereo(s, l, r, sine);
    }
    free(s);
    check(1, "stress: 20 s of random knob jumps and mode changes on full-scale noise and squares (no assertion)");
}

static void test_notches(void)
{
    for (int mode = 0; mode < 3; mode++) {
        knobs k = dflt(mode);
        k.q[1] = 0; k.q[2] = FB(0); k.q[6] = 16384;
        k.q[3] = mode == LP_FLANGE ? 0 : 16384;        /* flanger: 9.6 ms, notches at 52, 156, 260 .. Hz */
        double lo = 99, hi = -99, flo = 0;
        for (double f = 30; f < 16000; f *= 1.01) {
            const double g = gain_at(&k, f);
            if (g < lo) { lo = g; flo = f; }
            if (g > hi) hi = g;
        }
        char what[120];
        snprintf(what, sizeof what, "%s, still, mix 50%%: deepest notch %.1f dB at %.0f Hz, top %+.2f dB", MODE_NAME[mode], lo, flo, hi);
        check(lo < -25 && hi < 0.5 && hi > -1.5, what);
    }
    /* flanger feedback sign at 1/d (dry and delay in phase): positive feedback a peak, negative a dip */
    knobs k = dflt(LP_FLANGE);
    k.q[1] = 0; k.q[3] = 0; k.q[6] = 16384;
    const double f = FS / (LP_DLY[0] / 65536.0);
    k.q[2] = FB(0.8); const double gp = gain_at(&k, f);
    k.q[2] = FB(-0.8); const double gn = gain_at(&k, f);
    char what[120];
    snprintf(what, sizeof what, "flanger at %.0f Hz: feedback +0.8 %+.1f dB, -0.8 %+.1f dB", f, gp, gn);
    check(gp > 6 && gn < -1, what);              /* in theory +9.5 and -2.2 dB at mix 50% */
}

static void test_rate(void)
{
    const double want[3] = { 0.02, 1, 10 };
    for (int i = 0; i < 3; i++) {
        lp_state *s = fresh();
        knobs k = dflt(0);
        k.q[0] = i == 0 ? 0 : (i == 2 ? 32767 : RATE(1));
        lp_control(s, k.q);
        int16_t l[LP_N] = { 0 };
        lp_render_mono(s, l, sine);
        const double hz = (double)(s->ph) / 4294967296.0 * FS / LP_N;
        free(s);
        char what[80]; snprintf(what, sizeof what, "LFO rate %.2f Hz (want %.2f)", hz, want[i]);
        check(fabs(hz / want[i] - 1) < 0.01, what);
    }
}

static void test_stereo(void)
{
    const int n = 2 * FS / LP_N * LP_N;
    int16_t *l = malloc(n * 2), *r = malloc(n * 2), *m = malloc(n * 2);
    for (int mode = 0; mode < 3; mode++) {
        knobs k = dflt(mode);
        for (int i = 0; i < n; i++) l[i] = r[i] = m[i] = noise(20000);
        k.q[5] = 0;
        lp_state *s = fresh();
        run(s, l, r, n, &k);
        free(s);
        s = fresh();
        run(s, m, 0, n, &k);
        free(s);
        char what[100];
        snprintf(what, sizeof what, "%s: spread 0 keeps L = R, and mono = the master's left", MODE_NAME[mode]);
        check(!memcmp(l, r, n * 2) && !memcmp(l, m, n * 2), what);
        for (int i = 0; i < n; i++) l[i] = r[i] = noise(20000);
        k.q[5] = 16384;
        s = fresh();
        run(s, l, r, n, &k);
        free(s);
        snprintf(what, sizeof what, "%s: spread 90 makes L and R differ", MODE_NAME[mode]);
        check(memcmp(l, r, n * 2) != 0, what);
    }
    free(l); free(r); free(m);
}

/* knob jumps every 20 ms between extremes versus the same range swept slowly: the largest sample-to-sample step */
static int32_t roughness(int mode, int knob, int jump)
{
    const int n = 4 * FS / LP_N * LP_N;
    int16_t buf[LP_N];
    lp_state *s = fresh();
    knobs k = dflt(mode);
    k.q[0] = RATE(0.05);
    int32_t prev = 0, worst = 0;
    for (int b = 0; b < n / LP_N; b++) {
        const int32_t lo = knob == 2 ? FB(-0.6) : 0, hi = knob == 2 ? FB(0.6) : 32767;
        k.q[knob] = jump ? (((b / 14) & 1) ? hi : lo) : lo + (int32_t)((int64_t)(hi - lo) * b / (n / LP_N));
        for (int i = 0; i < LP_N; i++) buf[i] = (int16_t)lrint(8000 * sin(2 * M_PI * 220 * (b * LP_N + i) / FS));
        lp_control(s, k.q);
        lp_render_mono(s, buf, sine);
        for (int i = 0; i < LP_N; i++) {
            const int32_t d = abs(buf[i] - prev);
            if (b > 20 && d > worst) worst = d;
            prev = buf[i];
        }
    }
    free(s);
    return worst;
}
static void test_smooth(void)
{
    static const char *const kname[4] = { "rate", "depth", "feedback", "manual" };
    for (int mode = 0; mode < 3; mode++)
        for (int knob = 1; knob < 4; knob++) {
            const int32_t j = roughness(mode, knob, 1), w = roughness(mode, knob, 0);
            char what[120];
            snprintf(what, sizeof what, "%s: %s jumping every 20 ms, largest step %d (slow sweep %d)", MODE_NAME[mode],
                     kname[knob], j, w);
            check(j <= w + w / 4 + 64, what);
        }
}

/* ---- renders ---- */
static void wav(const char *path, const int16_t *l, const int16_t *r, int n)
{
    FILE *f = fopen(path, "wb");
    if (!f) { printf("can't write %s\n", path); failures++; return; }
    const uint32_t data = n * 4, riff = 36 + data, sr = FS, br = FS * 4, fmt = 16;
    const uint16_t pcm = 1, ch = 2, ba = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (int i = 0; i < n; i++) { fwrite(&l[i], 2, 1, f); fwrite(&r[i], 2, 1, f); }
    fclose(f);
}
/* a saw chord (C3 E3 G3 B3), slightly detuned between sides, or a drum-like loop of noise and thumps */
static void source(int16_t *l, int16_t *r, int n, int drums)
{
    static const double fr[4] = { 130.81, 164.81, 196.00, 246.94 };
    for (int i = 0; i < n; i++) {
        double a = 0, b = 0;
        if (!drums) {
            for (int v = 0; v < 4; v++) {
                a += 2 * fmod(fr[v] * i / FS, 1.0) - 1;
                b += 2 * fmod(fr[v] * 1.002 * i / FS, 1.0) - 1;
            }
            a *= 0.18; b *= 0.18;
        } else {
            const int beat = i % (FS / 4), bar = (i / (FS / 4)) & 3;
            const double e = exp(-beat / (0.03 * FS)), t = exp(-beat / (0.12 * FS));
            const double hat = ((rnd() >> 15) - 32768) / 32768.0 * e * 0.5;
            const double kick = (bar & 1) ? 0 : sin(2 * M_PI * (50 + 80 * t) * beat / FS) * t * 0.8;
            a = b = hat + kick;
        }
        l[i] = (int16_t)lrint(a * 30000); r[i] = (int16_t)lrint(b * 30000);
    }
}
static void renders(const char *dir)
{
    char path[512];
    snprintf(path, sizeof path, "%s/loptr", dir);
    mkdir(dir, 0755); mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/loptr/settings.txt", dir);
    FILE *t = fopen(path, "w");
    if (!t) { printf("can't write %s\n", path); failures++; return; }
    typedef struct { const char *name; int mode, drums, stereo; double rate, depth, fb, man, spread, mix; } scene;
    static const scene sc[] = {
        { "phaser4_chord",       LP_PHASE4, 0, 1, 0.4,  0.70,  0.30, 0.5, 0.5, 0.5 },
        { "phaser4_chord_mono",  LP_PHASE4, 0, 0, 0.4,  0.70,  0.30, 0.5, 0.5, 0.5 },
        { "phaser8_chord",       LP_PHASE8, 0, 1, 0.25, 0.80,  0.50, 0.5, 0.5, 0.5 },
        { "phaser4_neg_fb",      LP_PHASE4, 0, 1, 0.4,  0.70, -0.60, 0.5, 0.5, 0.5 },
        { "flanger_chord",       LP_FLANGE, 0, 1, 0.15, 0.90,  0.60, 0.3, 0.5, 0.5 },
        { "flanger_jet_drums",   LP_FLANGE, 1, 1, 0.08, 1.00,  0.80, 0.5, 0.5, 0.5 },
        { "flanger_hollow",      LP_FLANGE, 0, 1, 0.20, 0.80, -0.70, 0.4, 1.0, 0.5 },
        { "flanger_vibrato",     LP_FLANGE, 0, 0, 5.0,  0.15,  0.00, 0.2, 0.5, 1.0 },
        { "phaser4_drums",       LP_PHASE4, 1, 1, 1.0,  0.60,  0.40, 0.4, 0.5, 0.5 },
    };
    const int n = 8 * FS / LP_N * LP_N;
    int16_t *l = malloc(n * 2), *r = malloc(n * 2);
    for (unsigned i = 0; i < sizeof sc / sizeof sc[0]; i++) {
        const scene *c = &sc[i];
        knobs k = dflt(c->mode);
        k.q[0] = RATE(c->rate); k.q[1] = (int32_t)(c->depth * 32767); k.q[2] = FB(c->fb); k.q[3] = (int32_t)(c->man * 32767);
        k.q[5] = (int32_t)(c->spread * 32767); k.q[6] = (int32_t)(c->mix * 32767);
        source(l, r, n, c->drums);
        lp_state *s = fresh();
        if (c->stereo) run(s, l, r, n, &k); else { run(s, l, 0, n, &k); memcpy(r, l, n * 2); }
        free(s);
        snprintf(path, sizeof path, "%s/loptr/%s.wav", dir, c->name);
        wav(path, l, r, n);
        fprintf(t, "%-20s %s %s, %s: rate %.2f Hz, depth %.0f%%, feedback %+.2f, manual %.0f%%, spread %.0f deg, mix %.0f%%\n",
                c->name, MODE_NAME[c->mode], c->stereo ? "master (stereo)" : "synth (mono)", c->drums ? "drums" : "saw chord",
                c->rate, c->depth * 100, c->fb, c->man * 100, c->spread * 180, c->mix * 100);
    }
    fclose(t);
    free(l); free(r);
    printf("renders: %s/loptr/\n", dir);
}

/* the screen's text (lp_screen.h): the defaults, the ends, and every word fitting its 16-char buffer */
static int same(const int32_t q[LP_CELLS], int k, int master, const char *want)
{
    char v[32];
    lp_value(v, q, k, master);
    if (strcmp(v, want)) printf("     cell %d: \"%s\", want \"%s\"\n", k, v, want);
    return !strcmp(v, want);
}
static void test_screen(void)
{
    const int32_t d[LP_CELLS] = { PDEF[0], PDEF[1], PDEF[2], PDEF[3], PDEF2[0], PDEF2[1], lp_mix_word(PDEF2[2]) };
    static const char *const want[LP_CELLS] = { "0.33 hz", "4.1 oct", "+69%", "0.36-6.3 ms", "flanger", "90 deg", "70%" };
    int ok = 1;
    for (int k = 0; k < LP_CELLS; k++) ok &= same(d, k, 1, want[k]);
    ok &= same(d, 5, 0, "mono");
    int32_t dp[LP_CELLS];                         /* the same knobs on phaser 4: a wider span, in hertz */
    for (int k = 0; k < LP_CELLS; k++) dp[k] = d[k];
    dp[4] = 0;
    ok &= same(dp, 1, 1, "5.5 oct") & same(dp, 3, 1, "71-3.2k hz");
    check(ok, "screen: the defaults read as designed (spread \"mono\" off the master; phaser 4 in hertz)");

    /* depth's octaves and manual's range at the ends; manual's reach */
    {   /*                        rate depth  fb   man   mode   spread mix */
        const int32_t f0[LP_CELLS] = { 0, 0, 0, 0, 32767, 0, 0 }, f1[LP_CELLS] = { 0, 0, 0, 32767, 32767, 0, 0 },
                      fd[LP_CELLS] = { 0, 32767, 0, 0, 32767, 0, 0 };
        const int32_t p0[LP_CELLS] = { 0, 0, 0, 0, 0, 0, 0 }, p1[LP_CELLS] = { 0, 0, 0, 32767, 0, 0, 0 },
                      pd[LP_CELLS] = { 0, 32767, 0, 0, 0, 0, 0 };
        ok = same(f0, 1, 1, "0.0 oct") & same(fd, 1, 1, "6.0 oct") & same(p0, 1, 1, "0.0 oct") & same(pd, 1, 1, "8.0 oct")
           & same(f0, 3, 1, "9.6 ms") & same(f1, 3, 1, "0.15 ms") & same(fd, 3, 1, "0.15-9.6 ms")
           & same(p0, 3, 1, "40 hz") & same(p1, 3, 1, "10.2k hz") & same(pd, 3, 1, "40-10.2k hz");
        check(ok, "screen: depth 0 .. 6 / 8 octaves; manual one value at depth 0, the whole range at full depth");
        check(lp_manual_reach(p0) == 32767 && lp_manual_reach(pd) == 0 && lp_manual_reach(d) == 32767 - PDEF[1],
              "screen: manual's reach is full at depth 0, empty at full depth");
    }

    /* mix: Shift + orange's step in bits 8..14 of word 7, every step a whole 5% */
    ok = 1;
    for (int st = 0; st < 128; st++) {
        const int32_t w = lp_mix_word((st << 8) | 0x7F), want_q14 = (st > 20 ? 20 : st) * 16384 / 20;
        int32_t q[LP_CELLS] = { 0 };
        char v[32], e[8];
        q[6] = w;
        lp_value(v, q, 6, 1);
        snprintf(e, sizeof e, "%d%%", (st > 20 ? 20 : st) * 5);
        if (abs(lp_mix_q14(w) - want_q14) > 1 || w > 32767 || strcmp(v, e)) {
            printf("     step %d: word %d, q14 %d, \"%s\"\n", st, w, lp_mix_q14(w), v); ok = 0;
        }
    }
    ok &= lp_mix_q14(lp_mix_word(10 << 8)) == 8192 && lp_mix_q14(lp_mix_word(20 << 8)) == 16384
        && lp_mix_word(0) == 0 && lp_mix_word(0x807F | (10 << 8)) == lp_mix_word(10 << 8);
    check(ok, "mix: 21 steps of 5% (50% and 100% exact), above 20 held at 100%, white's field and bit 15 ignored");
    const int32_t lo[LP_CELLS] = { 0 }, hi[LP_CELLS] = { 32767, 32767, 32767, 32767, 32767, 32767, 32767 };
    const int32_t mid[LP_CELLS] = { 16384, 16384, 16384 + LP_FB_DEAD, 16384, 16383, 16384, 16384 };
    ok = same(lo, 0, 1, "0.02 hz") & same(hi, 0, 1, "10.0 hz") & same(lo, 2, 1, "-85%") & same(hi, 2, 1, "+85%")
       & same(mid, 2, 1, "0%") & same(lo, 4, 1, "phaser 4") & same(mid, 4, 1, "phaser 8") & same(hi, 4, 1, "flanger")
       & same(lo, 5, 1, "0 deg") & same(hi, 5, 1, "180 deg") & same(lo, 6, 1, "0%") & same(hi, 6, 1, "100%");
    check(ok, "screen: the ends of every knob");
    size_t longest = 0;
    for (int k = 0; k < LP_CELLS; k++)
        for (int32_t x = -1; x <= 32768; x++) {
            int32_t q[LP_CELLS] = { 0 };
            char v[32];
            q[k] = x;
            lp_value(v, q, k, 1);
            if (strlen(v) > longest) longest = strlen(v);
        }
    for (int m = 0; m < 32768; m += 16383)            /* depth and manual read three knobs: a grid of them */
        for (int32_t dep = -1; dep <= 32768; dep += 61)
            for (int32_t man = -1; man <= 32768; man += 67) {
                const int32_t q[LP_CELLS] = { 0, dep, 0, man, m, 0, 0 };
                char v[32];
                lp_value(v, q, 1, 1);
                if (strlen(v) > longest) longest = strlen(v);
                lp_value(v, q, 3, 1);
                if (strlen(v) > longest) longest = strlen(v);
            }
    printf("     longest value: %u chars\n", (unsigned)longest);
    check(longest <= 15, "screen: every word of every knob fits its 16-char buffer");
}

int main(int argc, char **argv)
{
    for (int i = 0; i < 8192; i++) sine[i] = (int16_t)lrint(32767 * sin(2 * M_PI * i / 8192));
    printf("sizeof(lp_state) = %u bytes per position\n", (unsigned)sizeof(lp_state));
    test_mix0();
    test_silence();
    test_stress();
    test_notches();
    test_rate();
    test_stereo();
    test_smooth();
    test_screen();
    if (argc > 1) renders(argv[1]);
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
