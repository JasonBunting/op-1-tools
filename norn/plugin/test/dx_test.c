/* Host test of Norn's six-operator FM (dx_dsp.h), for safety rather than likeness (dx_ref.cc checks it sounds like
 * Plaits):
 *   1. the green knob reaches each of the 32 patches, in order;
 *   2. all 96 patches at middle C: sound within the first half second, never louder than the gain asked for, and after
 *      the key is let go (dx_voice_off) the sound falls away (a patch that has not fallen 12 dB in six seconds is
 *      listed; a few slow pads are expected, not most);
 *   3. every knob corner at a very low, a middle and a very high pitch, in each bank, with knobs jumping between
 *      blocks and notes retriggered mid-sound: nothing out of range (run it under the sanitizers);
 *   4. four renders of 32 give the samples of one of 128;
 *   5. the soft clip: silence in, silence out; a full bus gives the gain, either sign; no gain is silence.
 * Build and run:
 *   gcc -O2 -Wall -DTEST -I.. -o dx_test dx_test.c -lm && ./dx_test
 *   gcc -O1 -g -Wall -DTEST -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all -I.. \
 *       -o dx_test_san dx_test.c -lm && ./dx_test_san
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "dx_dsp.h"
#include "fm_tables.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t inc_of(double hz) { return (uint32_t)(hz / 88200.0 * 4294967296.0); }
static int32_t harm_of(int patch) { return (int32_t)(((patch * 2 + 1) * 32767L) / 64 * 100 / 102); }

/* render `blocks` blocks: -> the peak; *rms: the last block's */
static int run(dx_voice *v, const dx_knobs *k, int blocks, int32_t gain, double *rms)
{
    int16_t out[DX_BLOCK];
    int peak = 0;
    double e = 0;
    for (int b = 0; b < blocks; b++) {
        dx_render(v, k, DX_BLOCK, gain, out, fm_sine_q);
        e = 0;
        for (int i = 0; i < DX_BLOCK; i++) {
            const int a = abs(out[i]);
            if (a > peak) peak = a;
            e += (double)out[i] * out[i];
        }
    }
    if (rms) *rms = sqrt(e / DX_BLOCK);
    return peak;
}

int main(void)
{
    dx_voice v;
    dx_knobs k;

    /* 1 */
    {
        int last = -1, ok = 1;
        for (int32_t h = 0; h <= 32767; h++) {
            const int p = dx_patch_of(h);
            if (p < last || p > last + 1 || p > 31) ok = 0;
            last = p;
        }
        CHECK(ok && last == 31, "the patch knob skips or runs past (ends at %d)", last);
        for (int p = 0; p < 32; p++) CHECK(dx_patch_of(harm_of(p)) == p, "patch %d's knob place gives %d", p, dx_patch_of(harm_of(p)));
    }

    /* 2 */
    {
        int slow = 0;
        for (int bank = 0; bank < DX_BANKS; bank++)
            for (int p = 0; p < DX_PATCHES; p++) {
                memset(&v, 0, sizeof v);
                v.rng = 1;
                dx_knobs_make(&k, bank, harm_of(p), 16384, 16384, inc_of(261.63));
                dx_voice_note(&v);
                double held;
                const int peak = run(&v, &k, 345, 20000, &held);          /* half a second */
                CHECK(v.bank == bank && v.patch == p, "bank %d patch %d: the voice took %d %d", bank, p, v.bank, v.patch);
                CHECK(peak > 20, "bank %d patch %d %s: silent (peak %d)", bank, p, dx_patch_name[bank][p], peak);
                CHECK(peak <= 20000, "bank %d patch %d %s: louder than the gain (peak %d)", bank, p, dx_patch_name[bank][p], peak);
                /* let go at the half second's level, or the peak's for one that has already died away */
                const double ref = held > 1 ? held : peak;
                dx_voice_off(&v);
                double after;
                run(&v, &k, 6 * 689, 20000, &after);
                if (after > ref / 4) { slow++; printf("  slow to fall: bank %d patch %d %s (%.0f -> %.0f)\n", bank, p, dx_patch_name[bank][p], ref, after); }
            }
        CHECK(slow <= 8, "%d patches still sound six seconds after the key is let go", slow);
    }

    /* 3 */
    {
        static const double hz[3] = { 16.0, 440.0, 12000.0 };
        static const int32_t c[2] = { 0, 32767 };
        uint32_t seed = 7;
        for (int bank = 0; bank < DX_BANKS; bank++)
            for (int f = 0; f < 3; f++)
                for (int corner = 0; corner < 8; corner++) {
                    memset(&v, 0, sizeof v);
                    v.rng = 99;
                    int peak = 0;
                    for (int b = 0; b < 400; b++) {
                        seed = seed * 1664525u + 1013904223u;
                        const int jump = (seed >> 28) == 0;               /* now and then, anywhere */
                        const int32_t h = jump ? (int32_t)(seed >> 9) & 32767 : c[corner & 1];
                        const int32_t t = jump ? (int32_t)(seed >> 5) & 32767 : c[(corner >> 1) & 1];
                        const int32_t m = jump ? (int32_t)(seed >> 13) & 32767 : c[(corner >> 2) & 1];
                        dx_knobs_make(&k, bank, h, t, m, inc_of(hz[f]) << (jump ? seed & 1 : 0));
                        if (b % 97 == 0) dx_voice_note(&v);
                        if (b % 97 == 60) dx_voice_off(&v);
                        const int pk = run(&v, &k, 1, 32767, NULL);
                        if (pk > peak) peak = pk;
                    }
                    CHECK(peak <= 32767, "bank %d corner %d: out of range", bank, corner);
                }
        /* knobs out of range are clamped, any bank number is safe */
        memset(&v, 0, sizeof v);
        dx_knobs_make(&k, 7, 99999, -5, 40000, 0xFFFFFFFFu);
        dx_voice_note(&v);
        run(&v, &k, 4, 32767, NULL);
        dx_knobs_make(&k, -3, -1, 99999, -40000, 0);
        dx_voice_note(&v);
        run(&v, &k, 4, 32767, NULL);
    }

    /* 4 */
    {
        static const int pick[5][2] = { { 0, 0 }, { 0, 26 }, { 0, 12 }, { 2, 8 }, { 1, 4 } };   /* loops of 1, 3, 2; LFO; none */
        for (int s = 0; s < 5; s++) {
            dx_voice a, b;
            int16_t oa[DX_BLOCK], ob[DX_BLOCK];
            memset(&a, 0, sizeof a);
            a.rng = 5;
            b = a;
            dx_knobs_make(&k, pick[s][0], harm_of(pick[s][1]), 20000, 12000, inc_of(196.0));
            dx_voice_note(&a);
            dx_voice_note(&b);
            int same = 1;
            for (int blk = 0; blk < 300; blk++) {
                if (blk == 200) { dx_voice_off(&a); dx_voice_off(&b); }
                dx_render(&a, &k, DX_BLOCK, 30000, oa, fm_sine_q);
                for (int q = 0; q < DX_BLOCK; q += DX_TICK) dx_render(&b, &k, DX_TICK, 30000, ob + q, fm_sine_q);
                if (memcmp(oa, ob, sizeof oa)) same = 0;
            }
            CHECK(same, "bank %d patch %d: four renders of 32 differ from one of 128", pick[s][0], pick[s][1]);
        }
    }

    /* 5 */
    {
        static int32_t bus[DX_BLOCK];
        int16_t out[DX_BLOCK];
        dx_clip(bus, out, DX_BLOCK, 32767);
        int ok = 1;
        for (int i = 0; i < DX_BLOCK; i++) if (out[i]) ok = 0;
        CHECK(ok, "the clip makes sound from silence");
        for (int i = 0; i < DX_BLOCK; i++) bus[i] = i & 1 ? INT32_MAX : -INT32_MAX;
        dx_clip(bus, out, DX_BLOCK, 30000);
        CHECK(out[0] <= -29900 && out[0] >= -30000 && out[1] >= 29900 && out[1] <= 30000, "a full bus gives %d %d at gain 30000", out[0], out[1]);
        /* it never falls as the input rises */
        int last = 0;
        ok = 1;
        for (int32_t x = 0; x < (1 << 30); x += 1 << 14) {
            bus[0] = x;
            dx_clip(bus, out, 1, 32767);
            if (out[0] < last) ok = 0;
            last = out[0];
        }
        CHECK(ok, "the clip's curve falls somewhere");
        dx_clip(bus, out, DX_BLOCK, 0);
        ok = 1;
        for (int i = 0; i < DX_BLOCK; i++) if (out[i]) ok = 0;
        CHECK(ok, "no gain is not silence");
    }

    printf(fails ? "dx_test: %d FAILED\n" : "dx_test: all passed\n", fails);
    return fails != 0;
}
