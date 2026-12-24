/* Host test of Norn's string machine (sm_dsp.h), both outputs, for safety rather than likeness (sm_ref.cc checks it
 * sounds like Plaits): every note from 0 to 140, every knob corner and centre, knobs jumping between blocks and swept,
 * pitch leaping octaves, notes retriggered mid-sound, short blocks. Each must stay in range (nothing pinned at full
 * scale), make sound where it should, keep block edges as smooth as the blocks' insides, and a held note must
 * neither grow nor die. It also looks inside the filter (SM_PROBE): a side's sum must stay under 0.7 and the
 * filter's hp under 4, which is what keeps its 16-bit multiplies whole. Run it under -fsanitize=address,undefined too.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/sm_test.c -lm -o /tmp/norn_sm && /tmp/norn_sm
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SM_PROBE
#include "sm_dsp.h"
#include "fm_tables.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static int16_t mem[SM_MEM + 2];                       /* a word each side: nothing may be written there */
static uint32_t inc_of(double note)
{
    const double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0;
    return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f;
}
static void block(sm_voice *v, int aux, int32_t h, int32_t t, int32_t m, uint32_t inc, int n, int32_t gain, int16_t *out)
{
    sm_knobs k;
    sm_knobs_make(&k, h, t, m, inc);
    if (aux) sm_render_aux(v, &k, n, gain, out, mem + 1, fm_sine_q); else sm_render(v, &k, n, gain, out, mem + 1, fm_sine_q);
}
static uint32_t rnd_s = 12345;
static int32_t rnd(void) { rnd_s = rnd_s * 1664525u + 1013904223u; return (int32_t)(rnd_s >> 17); }   /* 0 .. 32767 */
static void fresh(sm_voice *v) { memset(v, 0, sizeof *v); sm_voice_note(v); }

int main(void)
{
    static sm_voice v;
    int16_t out[128];
    static const int32_t pts[] = { 0, 1, 8000, 15000, 16384, 17500, 18500, 25000, 32767 };
    const int np = sizeof pts / sizeof pts[0];
    mem[0] = mem[SM_MEM + 1] = 0x5A5A;

    /* 1: every note, knob corners and centres, both outputs: in range, and sound in the keys' middle */
    for (int aux = 0; aux < 2; aux++)
        for (int note = 0; note <= 140; note += 1)
            for (int c = 0; c < 27; c++) {
                const int32_t h = pts[(c % 3) * 4], t = pts[(c / 3 % 3) * 4], m = pts[(c / 9) * 4];
                fresh(&v);
                int peak = 0, pinned = 0;
                for (int b = 0; b < 24; b++) {
                    block(&v, aux, h, t, m, inc_of(note), 128, 32767, out);
                    for (int j = 0; j < 128; j++) {
                        const int a = abs(out[j]);
                        if (a > peak) peak = a;
                        if (a >= 32767) pinned++;
                    }
                }
                CHECK(pinned == 0, "aux %d note %d knobs %d %d %d: %d samples pinned", aux, note, h, t, m, pinned);
                if (note >= 36 && note <= 84)
                    CHECK(peak > 300, "aux %d note %d knobs %d %d %d: silent (peak %d)", aux, note, h, t, m, peak);
            }

    /* 2: morph and timbre at every listed point, both outputs: sound everywhere */
    for (int aux = 0; aux < 2; aux++)
        for (int w = 0; w < 2; w++)
            for (int i = 0; i < np; i++) {
                fresh(&v);
                int peak = 0;
                for (int b = 0; b < 24; b++) {
                    block(&v, aux, 20000, w ? pts[i] : 12000, w ? 9000 : pts[i], inc_of(60), 128, 32767, out);
                    for (int j = 0; j < 128; j++) if (abs(out[j]) > peak) peak = abs(out[j]);
                }
                CHECK(peak > 300, "aux %d %s %d: silent (peak %d)", aux, w ? "timbre" : "morph", pts[i], peak);
            }

    /* 3: a held note: the level over a second's blocks neither grows nor dies (the chorus at its deepest) */
    for (int m = 0; m < 2; m++) {
        fresh(&v);
        double e0 = 0, e1 = 0;
        for (int b = 0; b < 2800; b++) {
            block(&v, 0, 9000, m ? 32767 : 0, 6000, inc_of(57), 128, 32767, out);
            double e = 0;
            for (int j = 0; j < 128; j++) e += (double)out[j] * out[j];
            if (b >= 20 && b < 1400) e0 += e;
            if (b >= 1420) e1 += e;
        }
        CHECK(e1 > e0 * 0.7 && e1 < e0 * 1.4, "held note, timbre %d: level drifts (%g -> %g)", m, e0, e1);
    }

    /* 4: knobs swept slowly, one at a time: block edges as smooth as the insides */
    for (int which = 0; which < 3; which++) {
        fresh(&v);
        int in_max = 0, edge_max = 0, last = 0;
        for (int b = 0; b < 1400; b++) {
            const int32_t s = (b * 32767) / 1400;
            block(&v, 0, which == 0 ? s : 12000, which == 1 ? s : 3000, which == 2 ? s : 9000, inc_of(48), 128, 32767, out);
            if (b > 2) { const int e = abs(out[0] - last); if (e > edge_max) edge_max = e; }
            for (int j = 1; j < 128; j++) { const int e = abs(out[j] - out[j - 1]); if (e > in_max) in_max = e; }
            last = out[127];
        }
        /* (the chord knob steps between chords: its notes leap, and a leap is a step in a saw) */
        if (which) CHECK(edge_max <= in_max + in_max / 4 + 64, "sweep %d: a block edge steps %d (insides %d)", which, edge_max, in_max);
    }

    /* 5: timbre jumping end to end every block on a held note (an LFO at its worst): the steps at block edges stay
     * near the insides' (the filter, the levels and the delays all ramp) */
    {
        fresh(&v);
        int in_max = 0, edge_max = 0, last = 0;
        for (int b = 0; b < 600; b++) {
            block(&v, 0, 12000, b & 1 ? 32767 : 0, 0, inc_of(48), 128, 32767, out);
            if (b > 2) { const int e = abs(out[0] - last); if (e > edge_max) edge_max = e; }
            for (int j = 1; j < 128; j++) { const int e = abs(out[j] - out[j - 1]); if (e > in_max) in_max = e; }
            last = out[127];
        }
        CHECK(edge_max <= in_max + in_max / 4 + 64, "timbre jumping: a block edge steps %d (insides %d)", edge_max, in_max);
    }

    /* 6: everything jumping every block, pitch leaping, retriggers, short blocks, both outputs: in range, no crash */
    for (int aux = 0; aux < 2; aux++) {
        fresh(&v);
        int pinned = 0;
        for (int b = 0; b < 20000; b++) {
            static const int ns[] = { 128, 64, 32, 16, 8, 4, 2, 1 };
            const int n = b % 7 == 0 ? ns[rnd() & 7] : 128;
            if (rnd() < 600) sm_voice_note(&v);
            block(&v, aux, rnd(), rnd(), rnd(), inc_of(rnd() % 141), n, 32767, out);
            for (int j = 0; j < n; j++) if (abs(out[j]) >= 32767) pinned++;
        }
        CHECK(pinned == 0, "aux %d, everything jumping: %d samples pinned", aux, pinned);
    }

    /* 7: no gain, no sound; no pitch, no crash */
    fresh(&v);
    for (int b = 0; b < 8; b++) {
        block(&v, 0, 16000, 30000, 5000, inc_of(60), 128, 0, out);
        for (int j = 0; j < 128; j++) CHECK(out[j] == 0, "zero gain: out[%d] = %d", j, out[j]);
    }
    for (int b = 0; b < 8; b++) block(&v, 0, 16000, 16000, 5000, 0, 128, 32767, out);
    for (int b = 0; b < 8; b++) block(&v, 1, 16000, 16000, 28000, 0xFFFFFFFFu, 128, 32767, out);

    /* 8: a voice new to the model clears its delay lines: with timbre at 0 (the chorus full on) the first block of a
     * fresh voice is the same whatever the memory held */
    {
        int16_t a[128], b2[128];
        fresh(&v); block(&v, 0, 9000, 0, 6000, inc_of(60), 128, 32767, a);
        for (int j = 1; j <= SM_MEM; j++) mem[j] = (int16_t)(rnd() - 16384);
        fresh(&v); block(&v, 0, 9000, 0, 6000, inc_of(60), 128, 32767, b2);
        CHECK(!memcmp(a, b2, sizeof a), "a fresh voice plays what the delay lines held");
    }

    /* over all of the above: the filter's numbers kept their room, and nothing wrote outside the memory */
    CHECK(sm_probe_in < 11469, "a side's sum reached %d (0.7 is 11469)", sm_probe_in);
    CHECK(sm_probe_hp < 16384, "the filter's hp reached %d (Q13: 2 is 16384, its room 4)", sm_probe_hp);
    CHECK(mem[0] == 0x5A5A && mem[SM_MEM + 1] == 0x5A5A, "the delay lines' neighbours were written");
    printf("side's sum peak %d (0.5 is 8192), hp peak %d (Q13: its room is 32768)\n", sm_probe_in, sm_probe_hp);

    printf(fails ? "%d FAILED\n" : "sm_test: all passed\n", fails);
    return fails != 0;
}
