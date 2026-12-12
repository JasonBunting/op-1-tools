/* Host test of Norn's hi-hat (hh_dsp.h), OUT and AUX, for safety rather than likeness (hh_ref.cc checks it sounds
 * like Plaits): every fourth note from 0 to 140 (past the top, as a bend would), every knob corner and centre, knobs
 * jumping between blocks, strikes every block and every few blocks. Each must stay in range (no run pinned at full
 * scale), make sound where it should, keep its filters' states well inside 32 bits, die away to exact silence and
 * stop, and sound again at the next note.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/hh_test.c -lm -o /tmp/norn_hh && /tmp/norn_hh
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hh_dsp.h"

static const char *const name[2] = { "hat OUT", "hat AUX" };
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static double state_top;                              /* the largest filter state seen, of 2^31 */
static void block(int aux, hh_voice *v, int32_t h, int32_t t, int32_t o, uint32_t inc, int16_t *out)
{
    hh_knobs k;
    if (aux) { hh_knobs_make_aux(&k, h, t, o, inc); hh_render_aux(v, &k, HH_BLOCK, 32767, out); }
    else { hh_knobs_make(&k, h, t, o, inc); hh_render(v, &k, HH_BLOCK, 32767, out); }
    const int32_t s[4] = { v->b1, v->b2, v->h1, v->h2 };
    for (int i = 0; i < 4; i++) { const double a = fabs((double)s[i]) / 2147483648.0; if (a > state_top) state_top = a; }
}
static uint32_t inc_of(double note) { double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0; return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f; }

/* one strike at fixed knobs, blocks long: its rms over the first 40 blocks (58 ms); counts pinned samples */
static double run(int aux, double nt, int32_t h, int32_t t, int32_t o, int blocks, int *pinned, hh_voice *v)
{
    memset(v, 0, sizeof *v);
    v->rng = 12345;
    hh_voice_note(v);
    int16_t out[HH_BLOCK];
    double sq = 0;
    int pin = 0;
    for (int b = 0; b < blocks; b++) {
        block(aux, v, h, t, o, inc_of(nt), out);
        for (int j = 0; j < HH_BLOCK; j++) {
            if (b < 40) sq += (double)out[j] * out[j];
            if (out[j] >= 32767 || out[j] <= -32768) pin++;
        }
    }
    *pinned = pin;
    return sqrt(sq / (40 * 128.0)) / 32768;
}

int main(void)
{
    const int32_t kv[] = { 0, 16384, 32767 };
    static hh_voice v;
    int16_t out[HH_BLOCK];
    printf("sizeof(hh_voice) %u, sizeof(hh_knobs) %u\n", (unsigned)sizeof(hh_voice), (unsigned)sizeof(hh_knobs));
    for (int aux = 0; aux < 2; aux++) {
        int worst_pin = 0; double quietest = 1, loudest = 0;
        state_top = 0;
        for (double nt = 0; nt <= 140; nt += 4)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                int pin;
                const double r = run(aux, nt, kv[a], kv[b], kv[c], 80, &pin, &v);
                CHECK(r == r && r < 1.0, "%s note %g knobs %d %d %d: rms %g", name[aux], nt, a, b, c, r);
                if (pin > worst_pin) worst_pin = pin;
                if (r < quietest && nt >= 24 && nt <= 96) quietest = r;
                if (r > loudest) loudest = r;
            }
        CHECK(worst_pin < 80 * 128 / 20, "%s: %d samples pinned in one run", name[aux], worst_pin);
        CHECK(quietest > 1e-4, "%s: a setting in notes 24 .. 96 is silent (rms %g)", name[aux], quietest);
        CHECK(state_top < 0.5, "%s: filter states at %.3f of 32 bits", name[aux], state_top);
        printf("%s rms of the first 58 ms %.4f .. %.3f, most pinned %d, filter states to %.3f of 32 bits\n", name[aux],
               quietest, loudest, worst_pin, state_top);
    }
    /* knobs jumping every block, strikes every 7 blocks, a bend sweeping past both ends; then strikes every block */
    for (int aux = 0; aux < 2; aux++) for (int every = 7; every >= 1; every -= 6) {
        memset(&v, 0, sizeof v);
        uint32_t s = 1;
        int peak = 0, pin = 0;
        state_top = 0;
        for (int b = 0; b < 6000; b++) {
            if (b % every == 0) hh_voice_note(&v);
            s = s * 1664525u + 1013904223u;
            const double nt = (s >> 8) % 15000 / 100.0 - 5;
            block(aux, &v, (s >> 3) & 32767, (s >> 11) & 32767, (s >> 17) & 32767, inc_of(nt), out);
            for (int j = 0; j < HH_BLOCK; j++) {
                if (abs(out[j]) > peak) peak = abs(out[j]);
                if (out[j] >= 32767 || out[j] <= -32768) pin++;
            }
        }
        CHECK(state_top < 0.5, "%s, random knobs, a strike every %d blocks: filter states at %.3f of 32 bits", name[aux],
              every, state_top);
        CHECK(pin < 6000 * 128 / 20, "%s, random knobs, a strike every %d blocks: %d samples pinned", name[aux], every, pin);
        printf("%s random knobs, a strike every %d block%s: peak %d, pinned %d of %d, filter states to %.3f\n", name[aux],
               every, every > 1 ? "s" : "", peak, pin, 6000 * 128, state_top);
    }
    /* knobs out of range, and the extremes of the pitch word: no fault */
    for (int aux = 0; aux < 2; aux++) {
        const uint32_t incs[] = { 0, 1, 1000, 0x7FFFFFFFu, 0xFFFFFFFFu };
        const int32_t ks[] = { -32768, -1, 40000 };
        for (unsigned i = 0; i < 5; i++) for (int a = 0; a < 3; a++) {
            memset(&v, 0, sizeof v);
            hh_voice_note(&v);
            for (int b = 0; b < 200; b++) block(aux, &v, ks[a], ks[(a + 1) % 3], ks[(a + 2) % 3], incs[i], out);
        }
    }
    /* it dies away to exact silence and stops, at every knob corner; the next note sounds again */
    for (int aux = 0; aux < 2; aux++) {
        double longest = 0;
        for (int n = 24; n <= 96; n += 36)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                memset(&v, 0, sizeof v);
                v.rng = 777;
                hh_voice_note(&v);
                int last = 0, stopped = -1;
                const int blocks = 88200 * 14 / 128;
                for (int bl = 0; bl < blocks; bl++) {
                    block(aux, &v, kv[a], kv[b], kv[c], inc_of(n), out);
                    for (int j = 0; j < HH_BLOCK; j++) if (out[j]) last = bl;
                    if (v.idle && stopped < 0) stopped = bl;
                }
                CHECK(v.idle && last < blocks - 88200 / 128, "%s note %d knobs %d %d %d: still sounding after 13 s", name[aux],
                      n, a, b, c);
                CHECK(stopped < 0 || last <= stopped, "%s note %d knobs %d %d %d: sound after it stopped", name[aux], n, a, b, c);
                CHECK(!v.h1 && !v.h2, "%s: a stopped hat's high-pass is not clear", name[aux]);
                if (last * 128.0 / 88200 > longest) longest = last * 128.0 / 88200;
                /* the next note */
                hh_voice_note(&v);
                double sq = 0;
                for (int bl = 0; bl < 20; bl++) {
                    block(aux, &v, kv[a], kv[b], kv[c], inc_of(n), out);
                    for (int j = 0; j < HH_BLOCK; j++) sq += (double)out[j] * out[j];
                }
                CHECK(sqrt(sq / (20 * 128.0)) / 32768 > 1e-4, "%s note %d knobs %d %d %d: silent after it had stopped", name[aux],
                      n, a, b, c);
            }
        printf("%s the longest hit ends %.2f s after its strike\n", name[aux], longest);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
