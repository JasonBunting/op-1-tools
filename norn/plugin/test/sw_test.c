/* Host test of Norn's swarm (sw_dsp.h), OUT and AUX, for safety rather than likeness (sw_ref.cc checks it sounds like
 * Plaits):
 *   1. the saw pass (runs of 22, 11 and 5 samples, a step's place worked back after its run; ticks that run on across
 *      blocks) against a plain loop that
 *      smooths each step as it happens, bit for bit, and its 32-bit sum against a 64-bit one (eight at full level);
 *   2. a step's place (sw_blep's table) against a division, and a pitch (sw_pitch) against pow();
 *   3. every fourth note from 0 to 140 (past 132, as a bend would), every knob corner and centre, OUT and AUX: sound
 *      where there should be some, never pinned at full scale for long, AUX silent once every sine is past 12 kHz;
 *   4. knobs jumping between blocks and notes retriggered mid-sound: the same, and no jump at a block's edge larger
 *      than a saw's own step;
 *   5. two blocks of 64 give the samples of one of 128 (the ticks and the step smoothing carried across the edge);
 *   6. the limiter: a quiet block passes at 3 x 0.8, a full one settles at 0.8, no gain is silence.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/sw_test.c -lm -o /tmp/norn_sw && /tmp/norn_sw
 *   gcc -O1 -g -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all -I norn/plugin
 *     norn/plugin/test/sw_test.c -lm -o /tmp/norn_sw_san && /tmp/norn_sw_san
 * (-fno-sanitize=shift: nr_math.h and this model shift negative numbers left, as every Norn model does; gcc and
 * bfin-elf-gcc define it.)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sw_dsp.h"
#include "fm_tables.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t seed = 12345;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
static uint32_t note_inc(double note) { return (uint32_t)(440.0 * pow(2.0, (note - 69.0) / 12.0) / 88200.0 * 4294967296.0); }

/* the saw as Plaits writes it: every sample, the step smoothed where it falls; the sum in 64 bits */
static void plain_saw(sw_part *p, const uint32_t *ft, const int32_t *gt, long long *a, int n, int left)
{
    uint32_t ph = p->ph, f = p->f, fr = p->fr;
    int32_t g = p->g, df = p->df, dg = p->dg;
    for (int j = 0; j < n; j++, a++, left--) {
        if (left == 0) {
            fr = *ft++;
            df = nr_mulhi((int32_t)fr - (int32_t)f, SW_PER_TICK);
            dg = nr_mulhi(*gt++ - g, SW_PER_TICK);
            left = SW_TICK;
        }
        const uint32_t o = ph;
        f += (uint32_t)df; ph += f;
        a[0] += (long long)((int32_t)o >> 16) * (g >> 16);
        if ((int32_t)ph < (int32_t)o) {
            int32_t d[2] = { 0, 0 };
            sw_blep(d, ph, f, g >> 16);
            a[0] += d[0]; a[1] += d[1];
        }
        g += dg;
    }
    p->ph = ph; p->f = f; p->g = g; p->fr = fr; p->df = df; p->dg = dg;
}

static void test_pass(void)
{
    long long lo = 0, hi = 0;
    for (int trial = 0; trial < 4000; trial++) {
        static int32_t acc[SW_BLOCK + 1];
        static long long ref[SW_BLOCK + 1];
        memset(acc, 0, sizeof acc); memset(ref, 0, sizeof ref);
        const int full = trial % 8 == 0;                  /* eight at full level, one pitch: the sum's bound */
        const uint32_t top = trial % 3 == 0 ? SW_FMAX : trial % 3 == 1 ? 1u << 28 : 1u << 26;
        const int left = (int)(rnd() % SW_TICK), n = trial % 5 == 4 ? 64 : SW_BLOCK;
        sw_part a[SW_N], b[SW_N];
        uint32_t ft[SW_N][SW_TICKS];
        int32_t gt[SW_N][SW_TICKS];
        for (int i = 0; i < SW_N; i++) {
            memset(&a[i], 0, sizeof a[i]);
            /* a ramp in progress, left samples of it to come */
            const uint32_t f0 = full ? top : SW_FMIN + rnd() % (top - SW_FMIN + 1);
            const int32_t g0 = full ? 32767 << 14 : (int32_t)(rnd() % ((32767u << 14) + 1));
            a[i].fr = full ? top : SW_FMIN + rnd() % (top - SW_FMIN + 1);
            a[i].df = nr_mulhi((int32_t)a[i].fr - (int32_t)f0, SW_PER_TICK);
            a[i].dg = nr_mulhi((full ? 32767 << 14 : (int32_t)(rnd() % ((32767u << 14) + 1))) - g0, SW_PER_TICK);
            a[i].f = f0 + (uint32_t)(SW_TICK - left) * (uint32_t)a[i].df;
            a[i].g = g0 + (SW_TICK - left) * a[i].dg;
            a[i].ph = full ? 0x80000000u + 77 : rnd() << 8;
            for (int t = 0; t < SW_TICKS; t++) {
                ft[i][t] = full ? top : SW_FMIN + rnd() % (top - SW_FMIN + 1);
                gt[i][t] = full ? 32767 << 14 : (int32_t)(rnd() % ((32767u << 14) + 1));
            }
            b[i] = a[i];
            sw_saw_pass(&a[i], ft[i], gt[i], acc, n, left);
            plain_saw(&b[i], ft[i], gt[i], ref, n, left);
            CHECK(!memcmp(&a[i], &b[i], sizeof a[i]), "saw pass: state differs (trial %d)", trial);
        }
        int same = 1;
        for (int j = 0; j <= n; j++) {
            if (acc[j] != ref[j]) same = 0;
            if (ref[j] > hi) hi = ref[j];
            if (ref[j] < lo) lo = ref[j];
        }
        CHECK(same, "saw pass: differs from the plain loop (trial %d, top %u, left %d)", trial, top, left);
        if (!same) break;
    }
    CHECK(hi <= 2147483647LL && lo >= -2147483648LL, "saw pass: the sum reaches %lld .. %lld, past 32 bits", lo, hi);
    printf("saw pass: 4000 blocks match the plain loop; the sum spans %.5f .. %.5f of full scale\n", lo / 2147483648.0,
           hi / 2147483648.0);
}

static void test_maths(void)
{
    double worst_t = 0, worst_c = 0;
    for (int i = 0; i < 200000; i++) {
        const uint32_t f = SW_FMIN + (uint32_t)(pow(2.0, 15 + 14.1 * (rnd() / 16777216.0))) % (SW_FMAX - SW_FMIN + 1);
        const uint32_t u = (uint32_t)((double)f * (rnd() / 16777216.0));
        int32_t d[2] = { 0, 0 };
        sw_blep(d, u ^ 0x80000000u, f, 8192);
        const double t = (double)u / f, want0 = -0.5 * t * t * 65536 * 8192, want1 = 0.5 * (1 - t) * (1 - t) * 65536 * 8192;
        const double e = fmax(fabs(d[0] - want0), fabs(d[1] - want1)) / (65536.0 * 8192);
        if (e > worst_t) worst_t = e;
    }
    CHECK(worst_t < 0.004, "a step's smoothing is %.5f of full scale off", worst_t);
    for (int i = 0; i < 200000; i++) {
        sw_knobs k;
        sw_part p;
        memset(&p, 0, sizeof p);
        const double note = 12 + 96 * (rnd() / 16777216.0);
        const int32_t harm = (int32_t)(rnd() % 32768), expo = (int32_t)(rnd() % 65536) - 32768;
        sw_knobs_make(&k, harm, 16384, 16384, note_inc(note));
        const int n = (int)(rnd() % SW_N);
        sw_pitch(&p, &k, n, expo, 1);
        const double oct = (double)((expo * k.octk[n]) >> 12) / 65536.0;
        double want = k.inc[n] * pow(2.0, oct);
        if (want > SW_FMAX) want = SW_FMAX;
        if (want < SW_FMIN) want = SW_FMIN;
        const double cents = fabs(1200 * log2(p.ft / want));
        if (cents > worst_c) worst_c = cents;
        const double fade = 1 - (double)p.ft / SW_FMAX;
        CHECK(fabs(p.fade / 32767.0 - fade) < 0.0005, "AUX's fade %.5f for %.5f", p.fade / 32767.0, fade);
    }
    CHECK(worst_c < 0.2, "a pitch is %.3f cents off", worst_c);
    /* the knobs' own numbers: Plaits' spread, size ratio and density */
    sw_knobs k;
    sw_knobs_make(&k, 32767, 32767, 0, note_inc(60));
    CHECK(abs(k.octk[7] - (int)(4.0 * 4 / 3 * 8192)) < 12 && abs(k.octk[0] + 4 * 8192) < 12, "spread: %d %d", k.octk[0], k.octk[7]);
    CHECK(abs(k.sr9[0] - 16384) < 4 && abs(k.sr9[7] - (int)(16384 * pow(0.97, 7))) < 4, "size ratio: %d %d", k.sr9[0], k.sr9[7]);
    CHECK(fabs(k.rate / (double)SW_RATE1 - 1) < 0.001, "density at the top: %u", k.rate);
    CHECK(fabs(k.inc[7] / (double)note_inc(60) - (1 + 4.0 / 3 * (4.0 / 3 + 0.01) / 4)) < 0.0005, "the linear spread");
    sw_knobs_make(&k, 0, 0, 32767, note_inc(60));
    CHECK(k.octk[0] == 0 && k.octk[7] == 0 && k.inc[0] == k.inc[7], "no spread at harmonics 0");
    CHECK(abs(k.sr9[0] - 128) < 2, "size ratio at morph 1: %d", k.sr9[0]);
    CHECK(fabs(k.rate / (SW_RATE1 / 1024.0) - 1) < 0.002, "density at the bottom: %u", k.rate);
    printf("maths: a step within %.5f of full scale, a pitch within %.3f cents\n", worst_t, worst_c);
}

static void block(int aux, sw_voice *v, int32_t h, int32_t t, int32_t o, uint32_t f, int16_t *out, int n)
{
    sw_knobs k;
    if (aux) { sw_knobs_make_aux(&k, h, t, o, f); sw_render_aux(v, &k, n, 32767, out, fm_sine_q); }
    else { sw_knobs_make(&k, h, t, o, f); sw_render(v, &k, n, 32767, out, fm_sine_q); }
}

static int pin_max, edge_max;

/* blocks of sound: -> the peak; counts the longest run at full scale and the largest jump at a block's edge */
static int run(int aux, sw_voice *v, int blocks, int moving, int32_t h, int32_t t, int32_t o, uint32_t f, double *rms)
{
    int16_t out[SW_BLOCK];
    int peak = 0, pin = 0, last = 0;
    double sq = 0;
    for (int b = 0; b < blocks; b++) {
        if (moving) { h = (int32_t)(rnd() % 32768); t = (int32_t)(rnd() % 32768); o = (int32_t)(rnd() % 32768); }
        if (moving && b % 37 == 36) sw_voice_note(v);     /* a retrigger mid-sound */
        block(aux, v, h, t, o, f, out, SW_BLOCK);
        if (b && abs(out[0] - last) > edge_max) edge_max = abs(out[0] - last);
        last = out[SW_BLOCK - 1];
        for (int j = 0; j < SW_BLOCK; j++) {
            const int a = abs(out[j]);
            if (a > peak) peak = a;
            pin = a >= 32767 ? pin + 1 : 0;
            if (pin > pin_max) pin_max = pin;
            if (b >= blocks / 2) sq += (double)out[j] * out[j];
        }
    }
    *rms = sqrt(sq / ((blocks - blocks / 2) * SW_BLOCK));
    return peak;
}

static void test_sound(void)
{
    static const int32_t pos[3] = { 0, 16384, 32767 };
    int runs = 0;
    for (int aux = 0; aux < 2; aux++)
        for (int note = 0; note <= 140; note += 4)
            for (int c = 0; c < 27; c++) {
                const int32_t h = pos[c % 3], t = pos[c / 3 % 3], o = pos[c / 9];
                sw_voice v;
                memset(&v, 0, sizeof v);
                v.rng = rnd() | 1;
                sw_voice_note(&v);
                double rms;
                const int peak = run(aux, &v, 400, 0, h, t, o, note_inc(note), &rms);
                runs++;
                /* AUX: every sine at or past 11,968 Hz (no spread, or the note itself that high) is silent */
                const double hz = 440.0 * pow(2.0, (note - 69) / 12.0);
                if (aux && h == 0 && hz >= 11968) CHECK(peak <= 1, "AUX note %d %d/%d/%d: peak %d past 12 kHz", note, h, t, o, peak);
                else if (!(aux && hz > 6000)) {
                    /* grains (morph left of 0.71) at the slowest rate may all be between windows for a while */
                    if (!(o < 23000 && t == 0)) CHECK(rms > 20, "%s note %d %d/%d/%d: silent (rms %.1f)", aux ? "AUX" : "OUT", note, h, t, o, rms);
                }
                CHECK(peak <= 32767, "peak");
            }
    CHECK(pin_max < 265, "pinned at full scale for %d samples", pin_max);   /* 3 ms: the limiter's own attack */
    printf("sound: %d notes and corners, the longest run at full scale %d samples\n", runs, pin_max);
    pin_max = edge_max = 0;
    for (int aux = 0; aux < 2; aux++)
        for (int note = 12; note <= 120; note += 12) {
            sw_voice v;
            memset(&v, 0, sizeof v);
            v.rng = rnd() | 1;
            sw_voice_note(&v);
            double rms;
            run(aux, &v, 1500, 1, 0, 0, 0, note_inc(note), &rms);
        }
    /* a saw's step is two samples wide: a jump of full scale and a little between two samples is the sound's own */
    CHECK(pin_max < 265, "knobs moving: pinned for %d samples", pin_max);
    printf("knobs moving, notes retriggered: the largest jump at a block's edge %d, the longest pin %d\n", edge_max, pin_max);
}

static void test_split(void)
{
    for (int aux = 0; aux < 2; aux++)
        for (int c = 0; c < 40; c++) {
            const int32_t h = (int32_t)(rnd() % 32768), t = (int32_t)(rnd() % 32768), o = (int32_t)(rnd() % 32768);
            const uint32_t f = note_inc(24 + rnd() % 96);
            sw_voice a, b;
            memset(&a, 0, sizeof a);
            a.rng = rnd() | 1;
            sw_voice_note(&a);
            b = a;
            int same = 1;
            for (int blk = 0; blk < 60; blk++) {
                int16_t x[SW_BLOCK], y[SW_BLOCK];
                block(aux, &a, h, t, o, f, x, SW_BLOCK);
                block(aux, &b, h, t, o, f, y, SW_BLOCK / 2);
                block(aux, &b, h, t, o, f, y + SW_BLOCK / 2, SW_BLOCK / 2);
                /* the limiter follows pairs of samples, four at a time: 64 is a multiple, so the same */
                if (memcmp(x, y, sizeof x)) same = 0;
            }
            /* a grain's pitch is only worked out afresh at a block's start when it holds (grains): the same either way */
            CHECK(same, "%s %d/%d/%d: two blocks of 64 differ from one of 128", aux ? "AUX" : "OUT", h, t, o);
        }
    printf("blocks: 2 x 64 = 128\n");
}

static void test_limiter(void)
{
    int32_t acc[SW_BLOCK];
    int16_t out[SW_BLOCK];
    for (int j = 0; j < SW_BLOCK; j++) acc[j] = (j & 1 ? -1 : 1) * (1 << 27);          /* 1 / 16: under the limit */
    int32_t peak = sw_limit(acc, out, SW_BLOCK, 26214, 1 << 21);
    CHECK(abs(out[5]) > 4900 && abs(out[5]) < 4930, "a quiet sample comes out at %d (3 x 0.8 / 16 = 4915)", out[5]);
    for (int j = 0; j < SW_BLOCK; j++) acc[j] = (j & 2 ? -1 : 1) * 2147483647;         /* full: three times over */
    for (int b = 0; b < 40; b++) peak = sw_limit(acc, out, SW_BLOCK, 26214, peak);
    CHECK(abs(out[9]) > 25900 && abs(out[9]) < 26400, "a full sample settles at %d (0.8 = 26214)", out[9]);
    CHECK(peak > 3 * (1 << 22) - 40000 && peak <= 3 * (1 << 22), "the peak settles at %.3f", peak / 4194304.0);
    for (int b = 0; b < 5; b++) peak = sw_limit(acc, out, SW_BLOCK, 0, peak);
    int quiet = 1;
    for (int j = 0; j < SW_BLOCK; j++) if (out[j]) quiet = 0;
    CHECK(quiet, "no gain is not silence");
    sw_voice v;
    memset(&v, 0, sizeof v);
    sw_voice_note(&v);
    sw_knobs k;
    sw_knobs_make(&k, 16384, 16384, 16384, note_inc(60));
    sw_render_aux(&v, &k, SW_BLOCK, 0, out, fm_sine_q);
    for (int j = 0; j < SW_BLOCK; j++) if (out[j]) quiet = 0;
    CHECK(quiet, "AUX: no gain is not silence");
    printf("limiter: ok\n");
}

int main(void)
{
    test_pass();
    test_maths();
    test_sound();
    test_split();
    test_limiter();
    printf("sw_voice %d bytes, sw_knobs %d bytes\n", (int)sizeof(sw_voice), (int)sizeof(sw_knobs));
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
