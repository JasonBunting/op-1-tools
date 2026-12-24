/* Host test of Norn's speech (sp_dsp.h), OUT and AUX, for safety rather than likeness (sp_ref.cc checks it sounds
 * like Plaits):
 *   1. the helpers: a 32 x 16 product from two 16 x 16 (sp_mulk) against a 64-bit one, and a quotient by a block's
 *      reciprocal (sp_div) against a division;
 *   2. every word of every bank spoken once, at three speakers (timbre 0, 0.5, 1) and three notes: sound while the
 *      word lasts, the lattice's ring dying away after it (under -46 dB in 60 ms, to nothing within a second: a
 *      word ends on a silent frame), and the lattice never near its hold (+-32):
 *      the largest value any stage held is printed;
 *   3. every frame of every bank and every phoneme held for 0.2 s with noise and pulse at full energy (worse than any
 *      word asks): the lattice stays bounded;
 *   4. the vowel regions and the crossings between the three voices: every third note from 24 to 108, knob corners
 *      and centre, OUT and AUX: sound, never pinned at full scale for long;
 *   5. knobs jumping every block across the whole of harmonics (voices and banks changing mid-note, the scan through
 *      a bank's frames), with keys now and then: no crash, no value out of range (run it under
 *      -fsanitize=address,undefined too);
 *   6. the bank knob's hysteresis: six places, each returning to itself.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/sp_test.c -lm -o /tmp/norn_sp_test && /tmp/norn_sp_test
 * (with -fsanitize=address,undefined add -fno-sanitize=shift-base: modal's md_ash, which the naive voice's
 * resonators run through, shifts a negative value left)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SP_STATS
#include "sp_dsp.h"
#include "fm_tables.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { if (fails < 40) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } fails++; } } while (0)

static uint32_t note_inc(double note) { return (uint32_t)(440.0 * pow(2.0, (note - 69) / 12) / 88200.0 * 4294967296.0); }

static void block(sp_voice *v, int aux, int32_t h, int32_t t, int32_t m, uint32_t inc, int16_t *out)
{
    sp_knobs k;
    if (aux) { sp_knobs_make_aux(&k, h, t, m, inc); sp_render_aux(v, &k, SP_BLOCK, 32767, out, fm_sine_q); }
    else { sp_knobs_make(&k, h, t, m, inc); sp_render(v, &k, SP_BLOCK, 32767, out, fm_sine_q); }
}

/* the middle of bank b's place on harmonics */
static int32_t bank_harm(int b) { return (int32_t)(((b + 1) + 3.8) / 9.9 * 32767); }

static void helpers(void)
{
    uint32_t r = 1;
    for (int i = 0; i < 200000; i++) {
        const int32_t s = (int32_t)nr_rand(&r) >> (nr_rand(&r) % 3), k = (int32_t)(nr_rand(&r) >> 16) - 32768;
        const int32_t want = (int32_t)(((int64_t)s * k) >> 15), got = sp_mulk(s, k == -32768 ? -32767 : k);
        CHECK(abs(got - (k == -32768 ? (int32_t)(((int64_t)s * -32767) >> 15) : want)) <= 2, "sp_mulk(%d, %d) = %d, want %d",
              s, k, got, want);
        uint32_t f = nr_rand(&r) >> (nr_rand(&r) % 20);
        if (f < 4096) f = 4096;
        const uint32_t p = (uint32_t)(((uint64_t)nr_rand(&r) * f) >> 32);
        const int32_t q = sp_div(p, sp_rcp_make(f)), wq = (int32_t)(((uint64_t)p << 15) / f);
        CHECK(abs(q - wq) <= 12 + (wq >> 11), "sp_div(%u, %u) = %d, want %d", p, f, q, wq);
    }
}

static void words(void)
{
    static const int32_t timbres[3] = { 0, 16384, 32767 };
    static const double notes[3] = { 36, 60, 84 };
    int16_t out[SP_BLOCK];
    int spoken = 0;
    sp_stat_peak = 0;
    for (int b = 0; b < SP_BANKS; b++)
        for (int w = 0; w < sp_banks[b].words; w++)
            for (int ti = 0; ti < 3; ti++) {
                sp_voice v;
                memset(&v, 0, sizeof v);
                const int32_t m = (int32_t)((w + 0.5) / sp_banks[b].words * 32767);
                const int frames = sp_word_start[sp_banks[b].starts + w + 1] - sp_word_start[sp_banks[b].starts + w];
                /* a frame: 25.07 ms x 2^(+-1.5) at the ends of timbre */
                const double fs = 0.02507 * (ti == 0 ? 2.8284 : ti == 2 ? 0.35355 : 1.0);
                const int nw = (int)(frames * fs * 88200 / SP_BLOCK) + 2, nt = nw + 700;
                double during = 0, after = 0, late = 0;
                int pinned = 0;
                sp_voice_note(&v);
                for (int i = 0; i < nt; i++) {
                    block(&v, 0, bank_harm(b), timbres[ti], m, note_inc(notes[(w + ti) % 3]), out);
                    for (int j = 0; j < SP_BLOCK; j++) {
                        if (i < nw) during += (double)out[j] * out[j];
                        else if (i >= nw + 40 && i < nw + 80) after += (double)out[j] * out[j];
                        if (i >= nt - 40) late += (double)out[j] * out[j];
                        pinned += abs(out[j]) >= 32767;
                    }
                }
                CHECK(v.loaded == b, "bank %d word %d: spoke from bank %d", b, w, v.loaded);
                CHECK(sqrt(during / (nw * SP_BLOCK)) > 150, "bank %d word %d timbre %d: silent (rms %.1f)", b, w, ti,
                      sqrt(during / (nw * SP_BLOCK)));
                CHECK(sqrt(after / (40 * SP_BLOCK)) < 150, "bank %d word %d timbre %d: rms %.1f after the word", b, w, ti,
                      sqrt(after / (40 * SP_BLOCK)));
                CHECK(late == 0, "bank %d word %d timbre %d: rms %.2f a second after the word", b, w, ti, sqrt(late / (40 * SP_BLOCK)));
                CHECK(pinned < 50, "bank %d word %d timbre %d: %d samples at full scale", b, w, ti, pinned);
                spoken++;
            }
    printf("words: %d spoken (%d words x 3 speakers); the lattice's largest value %.2f (held at 32)\n", spoken, spoken / 3,
           sp_stat_peak / 4194304.0);
    CHECK(sp_stat_peak < 16 << 22, "the lattice reached %.1f", sp_stat_peak / 4194304.0);
}

static void frames_held(void)
{
    sp_stat_peak = 0;
    int n = 0;
    for (int fi = -15; fi < (int)(sizeof sp_frames / sizeof sp_frames[0]); fi++) {
        const sp_frame *f = fi < 0 ? &sp_phonemes[fi + 15] : &sp_frames[fi];
        sp_voice v;
        memset(&v, 0, sizeof v);
        v.rng = 77 + (uint32_t)fi; v.lidx = SP_PULSE_SIZE;
        sp_lpc_frame(&v, f, 0, 0);
        v.len = 32640; v.lep = 32640;                               /* both at full: no frame has this */
        const uint32_t pf = 0x04000000u << (fi & 3);                /* a pulse every 64, 32, 16, 8 samples */
        for (int i = 0; i < 1600; i++) sp_lpc_tick(&v, pf, sp_rcp_make(pf));
        n++;
    }
    printf("frames: %d held with noise and pulse at full energy; the lattice's largest value %.2f (held at 32)\n", n,
           sp_stat_peak / 4194304.0);
}

static void vowels(void)
{
    static const int32_t hs[] = { 0, 2731, 5461, 8192, 10923, 12500 };     /* naive, naive+SAM, SAM, SAM+LPC, LPC, LPC */
    static const int32_t c3[3] = { 0, 16384, 32767 };
    int16_t out[SP_BLOCK];
    int runs = 0;
    for (int aux = 0; aux < 2; aux++)
        for (unsigned hi = 0; hi < sizeof hs / sizeof hs[0]; hi++)
            for (int note = 24; note <= 108; note += 3)
                for (int ti = 0; ti < 3; ti++)
                    for (int mi = 0; mi < 3; mi++) {
                        sp_voice v;
                        memset(&v, 0, sizeof v);
                        sp_voice_note(&v);
                        double e = 0;
                        int pinned = 0, n = 0;
                        for (int i = 0; i < 300; i++) {
                            block(&v, aux, hs[hi], c3[ti], c3[mi], note_inc(note), out);
                            if (i < 100) continue;
                            for (int j = 0; j < SP_BLOCK; j++, n++) { e += (double)out[j] * out[j]; pinned += abs(out[j]) >= 32767; }
                        }
                        const double rms = sqrt(e / n);
                        CHECK(rms > 20, "%s harm %d note %d timbre %d morph %d: rms %.1f", aux ? "AUX" : "OUT", hs[hi], note,
                              c3[ti], c3[mi], rms);
                        CHECK(pinned < n / 50, "%s harm %d note %d timbre %d morph %d: %d of %d at full scale", aux ? "AUX" : "OUT",
                              hs[hi], note, c3[ti], c3[mi], pinned, n);
                        runs++;
                    }
    printf("vowels: %d settings held\n", runs);
}

static void jumps(void)
{
    int16_t out[SP_BLOCK];
    uint32_t r = 99;
    for (int aux = 0; aux < 2; aux++) {
        sp_voice v;
        memset(&v, 0, sizeof v);
        long pinned = 0, n = 0;
        for (int i = 0; i < 60000; i++) {
            if ((nr_rand(&r) >> 24) < 6) sp_voice_note(&v);
            const int still = (i / 500) & 1;                         /* runs of still knobs between runs of jumping ones */
            static int32_t h, t, m; static uint32_t inc;
            if (!still || i % 500 == 0) {
                h = (int32_t)(nr_rand(&r) >> 17); t = (int32_t)(nr_rand(&r) >> 17); m = (int32_t)(nr_rand(&r) >> 17);
                inc = note_inc(12 + (nr_rand(&r) >> 25));
            }
            block(&v, aux, h, t, m, inc, out);
            for (int j = 0; j < SP_BLOCK; j++, n++) pinned += abs(out[j]) >= 32767;
            CHECK(v.frame >= -1 && v.q <= 5 && v.loaded < SP_BANKS, "state out of range at block %d", i);
        }
        CHECK(pinned < n / 20, "%s, knobs jumping: %ld of %ld at full scale", aux ? "AUX" : "OUT", pinned, n);
        printf("jumps (%s): %ld of %ld samples at full scale\n", aux ? "AUX" : "OUT", pinned, n);
    }
}

static void quantizer(void)
{
    int16_t out[SP_BLOCK];
    sp_voice v;
    memset(&v, 0, sizeof v);
    int seen[6] = { 0 };
    for (int h = 10923; h <= 32767; h += 7) { block(&v, 0, h, 16384, 16384, note_inc(60), out); seen[v.q]++; }
    for (int q = 1; q < 6; q++) CHECK(seen[q] > 300 && seen[q] < (q == 5 ? 760 : 700), "place %d of the bank knob: %d steps of 3121", q, seen[q]);
    for (int b = 0; b < SP_BANKS; b++) {
        block(&v, 0, bank_harm(b), 16384, 16384, note_inc(60), out);
        CHECK(v.q == b + 1, "the middle of bank %d reads place %d", b, v.q);
    }
    /* hysteresis: going up, a place begins later than it ends going down */
    int up = -1, down = -1;
    memset(&v, 0, sizeof v);
    for (int h = 17000; h <= 19000; h++) { block(&v, 0, h, 16384, 16384, note_inc(60), out); if (v.q == 2 && up < 0) up = h; }
    for (int h = 19000; h >= 17000; h--) { block(&v, 0, h, 16384, 16384, note_inc(60), out); if (v.q == 1 && down < 0) down = h; }
    CHECK(up > down + 400 && up < down + 900, "hysteresis: up at %d, down at %d", up, down);
}

int main(void)
{
    helpers();
    words();
    frames_held();
    vowels();
    jumps();
    quantizer();
    printf("sp_voice %u bytes, tables %u bytes\n", (unsigned)sizeof(sp_voice),
           (unsigned)(sizeof sp_frames + sizeof sp_phonemes + sizeof sp_banks + sizeof sp_word_start + sizeof sp_pulse
                      + sizeof sp_nv_tab + sizeof sp_sam_tab + sizeof sp_sam_amp));
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
