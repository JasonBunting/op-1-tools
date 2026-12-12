/* Host test of Norn's chiptune model (ct_dsp.h), both outputs, for safety rather than likeness (ct_ref.cc checks it
 * sounds like Plaits): every note from 0 to 133 and past it (as a bend would), every knob corner and centre, knobs
 * jumping between blocks, notes retriggered mid-sound. Each must stay in range (no sample pinned at full scale), make
 * sound at the level a square or triangle should, and sit at its pitch. The arpeggiator: each pattern's walk through
 * each chord, written out here by hand from Plaits' rules, and the random pattern never repeating a note.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/ct_test.c -lm -o /tmp/norn_ct && /tmp/norn_ct
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct_dsp.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t inc_of(double note) { double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0; return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f; }
static void block(int aux, ct_voice *v, int32_t h, int32_t t, int32_t o, uint32_t inc, int16_t *out)
{
    ct_knobs k;
    ct_knobs_make(&k, h, t, o, inc);
    if (aux) ct_render_aux(v, &k, CT_BLOCK, 32767, out); else ct_render(v, &k, CT_BLOCK, 32767, out);
}
static int32_t knob_chord(int c) { return (int32_t)((c + 0.5) / 11.22 * 32768); }
static int32_t knob_pattern(int p) { return (int32_t)((p + 0.5) / 12 * 32768); }

/* blocks of one note at fixed knobs: rms, peak, pinned samples, cycles a second (upward crossings of the mean) */
static double run(int aux, double nt, int32_t h, int32_t t, int32_t o, int blocks, int *pinned, int *peak, double *hz)
{
    ct_voice v;
    memset(&v, 0, sizeof v);
    memset(&ct_arp, 0, sizeof ct_arp);
    ct_voice_note(&v);
    int16_t out[CT_BLOCK];
    double sq = 0, sum = 0;
    int pin = 0, pk = 0, up = 0, last = 0;
    for (int b = 0; b < blocks; b++) {
        block(aux, &v, h, t, o, inc_of(nt), out);
        for (int j = 0; j < CT_BLOCK; j++) {
            sq += (double)out[j] * out[j]; sum += out[j];
            if (out[j] >= 32767 || out[j] <= -32768) pin++;
            if (abs(out[j]) > pk) pk = abs(out[j]);
            if (last < 0 && out[j] >= 0) up++;
            last = out[j];
        }
    }
    *pinned = pin; *peak = pk; *hz = up * 88200.0 / (blocks * CT_BLOCK);
    (void)sum;
    return sqrt(sq / (blocks * CT_BLOCK));
}

int main(void)
{
    static const int32_t kv[3] = { 0, 16384, 32767 };
    /* 1. every note, every knob corner and centre, both outputs */
    for (int aux = 0; aux < 2; aux++)
        for (int nt = 0; nt <= 140; nt++)
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                int pin, pk; double hz;
                const double rms = run(aux, nt, kv[a], kv[b], kv[c], 40, &pin, &pk, &hz);
                CHECK(!pin, "%s note %d knobs %d %d %d: %d samples pinned", aux ? "aux" : "out", nt, a, b, c, pin);
                CHECK(pk < 24000, "%s note %d knobs %d %d %d: peak %d", aux ? "aux" : "out", nt, a, b, c, pk);
                /* a square of half scale is 16384 rms; a triangle 9459; a square synced far from its own pitch thins */
                if (nt >= 12) CHECK(rms > (aux ? 7000 : 5000) && rms < 17500, "%s note %d knobs %d %d %d: rms %.0f",
                                    aux ? "aux" : "out", nt, a, b, c, rms);
            }
    /* 2. pitch: the plain chip voice (chord fully left, one octave) sits on the key; AUX an octave below */
    for (int nt = 24; nt <= 96; nt += 6) {
        int pin, pk; double hz;
        const double f = 440 * pow(2, (nt - 69) / 12.0);
        run(0, nt, 0, 0, 16384, 345, &pin, &pk, &hz);            /* half a second: 2 Hz a count */
        CHECK(fabs(hz - f) < 2.5 + f * 0.002, "out note %d: %.1f Hz, wanted %.1f", nt, hz, f);
        run(1, nt, 0, 0, 16384, 345, &pin, &pk, &hz);
        CHECK(fabs(hz - f / 2) < 2.5 + f * 0.001, "aux note %d: %.1f Hz, wanted %.1f", nt, hz, f / 2);
    }
    /* 3. the arpeggiator's walks, by Plaits' rules: major (root, third, fifth) */
    {
        const int32_t M = knob_chord(10);
        static const struct { int pattern, len; int note[12], oct[12]; } w[] = {
            { 0, 6, { 1, 2, 0, 1, 2, 0 }, { 0, 0, 0, 0, 0, 0 } },                               /* up, 1 octave */
            { 1, 7, { 1, 2, 0, 1, 2, 0, 1 }, { 0, 0, 1, 1, 1, 0, 0 } },                          /* up, 2 */
            { 3, 6, { 2, 1, 0, 2, 1, 0 }, { 0, 0, 0, 0, 0, 0 } },                               /* down, 1 */
            { 4, 7, { 2, 1, 0, 2, 1, 0, 2 }, { 1, 1, 1, 0, 0, 0, 1 } },                          /* down, 2 */
            { 6, 9, { 1, 2, 1, 0, 1, 2, 1, 0, 1 }, { 0, 0, 0, 0, 0, 0, 0, 0, 0 } },              /* up and down, 1 */
            { 7, 11, { 1, 2, 0, 1, 2, 1, 0, 2, 1, 0, 1 }, { 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0 } }, /* up and down, 2 */
        };
        for (unsigned q = 0; q < sizeof w / sizeof w[0]; q++) {
            ct_voice v;
            memset(&v, 0, sizeof v);
            memset(&ct_arp, 0, sizeof ct_arp);
            int16_t out[CT_BLOCK];
            for (int s = 0; s < w[q].len; s++) {
                ct_voice_note(&v);
                block(0, &v, M, knob_pattern(w[q].pattern), 16384, inc_of(60), out);
                CHECK(v.ratio == ct_chord_ratio[10][w[q].note[s]] && v.oct == w[q].oct[s],
                      "pattern %d step %d: note ratio %u octave %d, wanted note %d octave %d", w[q].pattern, s,
                      (unsigned)v.ratio, v.oct, w[q].note[s], w[q].oct[s]);
            }
        }
    }
    /* 4. every chord and pattern, 200 notes: the place stays inside the chord and the range; the random pattern never
     * repeats a note (unless there is only one); the plain voice never moves */
    for (int c = 0; c < CT_CHORDS; c++)
        for (int p = 0; p < CT_PATTERNS; p++) {
            ct_voice v;
            memset(&v, 0, sizeof v);
            memset(&ct_arp, 0, sizeof ct_arp);
            int16_t out[CT_BLOCK];
            const int n = ct_chord_notes[c], range = 1 << (p % 3);
            int ln = -1, lo = -1, seen[4][4] = { { 0 } };
            for (int s = 0; s < 200; s++) {
                ct_voice_note(&v);
                block(s & 1, &v, knob_chord(c), knob_pattern(p), 16384, inc_of(48 + s % 24), out);
                CHECK(ct_arp.note >= 0 && ct_arp.note < n && ct_arp.oct >= 0 && ct_arp.oct < range,
                      "chord %d pattern %d: note %d octave %d", c, p, ct_arp.note, ct_arp.oct);
                if (ct_arp.note < 0 || ct_arp.note > 3 || ct_arp.oct < 0 || ct_arp.oct > 3) break;
                if (n * range > 1 && s) CHECK(ct_arp.note != ln || ct_arp.oct != lo, "chord %d pattern %d: a note repeated", c, p);
                ln = ct_arp.note; lo = ct_arp.oct;
                seen[ln][lo] = 1;
            }
            int count = 0;
            for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) count += seen[a][b];
            CHECK(count == n * range, "chord %d pattern %d: %d places played of %d", c, p, count, n * range);
        }
    /* 5. knobs jumping every block, a note retriggered every few blocks, the pitch jumping: in range throughout */
    for (int aux = 0; aux < 2; aux++) {
        ct_voice v;
        memset(&v, 0, sizeof v);
        memset(&ct_arp, 0, sizeof ct_arp);
        int16_t out[CT_BLOCK];
        uint32_t r = 7;
        int pin = 0, pk = 0;
        for (int b = 0; b < 40000; b++) {
            r = r * 1664525u + 1013904223u;
            if (!(b % 5) || (r >> 28) == 0) ct_voice_note(&v);
            const int32_t h = (r >> 3) & 32767, t = (r >> 9) & 32767, o = (r >> 15) & 32767;
            block(aux, &v, (b & 64) ? h : -200, (b & 128) ? t : 40000, o, inc_of((r >> 20) % 150), out);
            for (int j = 0; j < CT_BLOCK; j++) {
                if (out[j] >= 32767 || out[j] <= -32768) pin++;
                if (abs(out[j]) > pk) pk = abs(out[j]);
            }
        }
        CHECK(!pin && pk < 26000, "%s jumping: %d pinned, peak %d", aux ? "aux" : "out", pin, pk);
    }
    /* 6. an increment at its limits */
    for (int aux = 0; aux < 2; aux++) {
        static const uint32_t incs[] = { 0, 1, 1000, 0x7FFFFFFFu, 0xFFFFFFFFu };
        for (unsigned q = 0; q < 5; q++) {
            ct_voice v;
            memset(&v, 0, sizeof v);
            int16_t out[CT_BLOCK];
            int pk = 0;
            ct_voice_note(&v);
            for (int b = 0; b < 200; b++) {
                block(aux, &v, 32767, 32767, 32767, incs[q], out);
                for (int j = 0; j < CT_BLOCK; j++) if (abs(out[j]) > pk) pk = abs(out[j]);
            }
            CHECK(pk < 26000, "%s increment %u: peak %d", aux ? "aux" : "out", (unsigned)incs[q], pk);
        }
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
