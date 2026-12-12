/* Host test of Norn's snare (sd_dsp.h), both outputs (OUT: sd_*, the analog snare; AUX: sdx_*, the synthetic one),
 * for safety rather than likeness (sd_ref.cc checks they sound like Plaits):
 *   1. every note from 0 to 140 and past it (as a bend would), every knob corner and centre: in range, no sample
 *      pinned at full scale at the plugin's gain (a quarter of full scale here; at full scale the drum clips, as
 *      Plaits' does into its own limiter), sound where there should be;
 *   2. every one of those dies to exact silence (the voice idle, every sample 0) and can be struck again;
 *   3. knobs and notes jumping every block with notes struck at random: no fault, and it still sounds afterwards;
 *   4. strikes every 1, 2, 3, 8 and 32 blocks (1.5 to 46 ms) at the longest decay: one strike leaves the resonators
 *      under half their range; strikes faster than a drum is played can pile up on a high-Q mode until its state
 *      saturates (md_modes clips rather than wraps, and the mix is long past SoftClip's flat part by then: Plaits'
 *      float states only grow larger there). The output stays in range, and the drum dies away afterwards;
 *   5. with no noise in the mix, knobs jumping between blocks leave block edges as smooth as the blocks' insides;
 *   6. a voice never struck, and a voice cleared mid-sound and struck (as norn.c does on a change of model), are fine.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/sd_test.c -lm -o /tmp/norn_sd && /tmp/norn_sd
 *   (and with -O1 -g -fsanitize=address,undefined -fno-sanitize=shift -fno-sanitize-recover=all: md_dsp.h's
 *   resonators shift negative values left, as the Blackfin's code does)
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sd_dsp.h"

static const char *const name[2] = { "out", "aux" };
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

#define GAIN 8192                          /* near the plugin's (norn.c: a voice's share of the mix) */
typedef union { sd_voice sd; sdx_voice sdx; } voice;

static void start(int m, voice *v, int fresh)
{
    if (fresh) memset(v, 0, sizeof *v);
    if (m) sdx_voice_note(&v->sdx); else sd_voice_note(&v->sd);
}
static void block(int m, voice *v, int32_t h, int32_t t, int32_t o, uint32_t f, int16_t *out)
{
    if (m) { sdx_knobs k; sdx_knobs_make(&k, h, t, o, f); sdx_render(&v->sdx, &k, 128, GAIN, out); }
    else { sd_knobs k; sd_knobs_make(&k, h, t, o, f); sd_render(&v->sd, &k, 128, GAIN, out); }
}
static int idle(int m, const voice *v) { return m ? !v->sdx.live : !v->sd.ring && !v->sd.nz; }
static uint32_t inc_of(double note)
{
    const double f = 440 * pow(2, (note - 69) / 12) / 88200 * 4294967296.0;
    return f > 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)f;
}
static double rms_of(const int16_t *o) { double s = 0; for (int j = 0; j < 128; j++) s += (double)o[j] * o[j]; return sqrt(s / 128) / 32768; }
/* the resonators' largest state, as a fraction of the range */
static double mode_peak(const sd_voice *v)
{
    double p = 0;
    for (int i = 0; i < SD_MODES; i++) {
        const double a = fabs((double)v->mode[i].bp), b = fabs((double)v->mode[i].lp);
        if (a > p) p = a;
        if (b > p) p = b;
    }
    return p / 2147483648.0;
}

int main(void)
{
    const int32_t kv[] = { 0, 16384, 32767 };
    static voice v;
    int16_t out[128];
    printf("sizeof sd_voice %u, sdx_voice %u, sd_knobs %u, sdx_knobs %u\n", (unsigned)sizeof(sd_voice),
           (unsigned)sizeof(sdx_voice), (unsigned)sizeof(sd_knobs), (unsigned)sizeof(sdx_knobs));

    /* 1 and 2: every note and corner; a strike, then to silence */
    for (int m = 0; m < 2; m++) {
        const int limit = 90 * 88200 / 128;                /* 90 s */
        int worst_pin = 0, longest = 0, ln = 0, la = 0, lb = 0, lc = 0, cut = 0, cut_all = 0;
        double quietest = 1, loudest = 0, peak = 0;
        for (int nt = 0; nt <= 172; nt += (nt < 140 ? 1 : 16))
            for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 3; c++) {
                /* the long decays on every sixth note (they are the slow ones); the rest on all */
                if (c == 2 && (nt + a + b) % 3 && nt < 140) continue;
                start(m, &v, 1);
                int pin = 0, n = 0;
                double first = 0;
                for (; n < limit && (n < 2 || !idle(m, &v)); n++) {
                    block(m, &v, kv[a], kv[b], kv[c], inc_of(nt), out);
                    for (int j = 0; j < 128; j++) if (out[j] >= 32767 || out[j] <= -32767) pin++;
                    if (n < 8) { const double r = rms_of(out); if (r > first) first = r; }
                    if (!m) { const double p = mode_peak(&v.sd); if (p > peak) peak = p; }
                }
                if (!m) { if (v.sd.lim > cut_all) cut_all = v.sd.lim; if (nt <= 108 && v.sd.lim > cut) cut = v.sd.lim; }
                CHECK(n < limit, "%s note %d knobs %d %d %d: still sounding after 90 s", name[m], nt, a, b, c);
                for (int e = 0; e < 4; e++) {
                    block(m, &v, kv[a], kv[b], kv[c], inc_of(nt), out);
                    for (int j = 0; j < 128; j++)
                        if (out[j]) { CHECK(0, "%s note %d knobs %d %d %d: not silent once idle", name[m], nt, a, b, c); break; }
                }
                start(m, &v, 0);                           /* and it can be struck again */
                double again = 0;
                for (int e = 0; e < 8; e++) {
                    block(m, &v, kv[a], kv[b], kv[c], inc_of(nt), out);
                    const double r = rms_of(out); if (r > again) again = r;
                }
                /* (a short burst of noise is not the same twice) */
                CHECK(again > first * 0.25 && again < first * 4 + 1e-4, "%s note %d knobs %d %d %d: struck again %g, first %g",
                      name[m], nt, a, b, c, again, first);
                if (pin > worst_pin) worst_pin = pin;
                if (n > longest) { longest = n; ln = nt; la = a; lb = b; lc = c; }
                if (first > loudest) loudest = first;
                if (nt >= 24 && nt <= 96 && first < quietest) quietest = first;
            }
        printf("%s: loudest block %.5f .. %.3f, most pinned %d, longest %.1f s (note %d, knobs %d %d %d)", name[m],
               quietest, loudest, worst_pin, longest * 128 / 88200.0, ln, la, lb, lc);
        if (!m) printf(", resonators' peak %.3f of range; the ring run down under at most %.1f dB of full scale to note 108, %.1f dB above",
                       peak, 20 * log10(cut / 16777216.0 * 0.8 * GAIN / 32768), 20 * log10(cut_all / 16777216.0 * 0.8 * GAIN / 32768));
        printf("\n");
        CHECK(worst_pin == 0, "%s: %d samples pinned in one run", name[m], worst_pin);
        CHECK(quietest > 2e-4, "%s: a setting in notes 24 .. 96 is silent (%g)", name[m], quietest);
        CHECK(peak < 0.5, "out: a resonator reaches %.3f of its range on one strike", peak);
    }

    /* 3: knobs and notes jumping every block, struck at random */
    for (int m = 0; m < 2; m++) {
        start(m, &v, 1);
        uint32_t s = 1 + m;
        int pin = 0;
        double peak = 0;
        for (int b = 0; b < 40000; b++) {
            s = s * 1664525u + 1013904223u;
            if ((s >> 28) < 3) start(m, &v, 0);
            const double nt = (s >> 8) % 18000 / 100.0 - 5;
            block(m, &v, (s >> 3) & 32767, (s >> 11) & 32767, (s >> 17) & 32767, inc_of(nt), out);
            for (int j = 0; j < 128; j++) if (out[j] >= 32767 || out[j] <= -32767) pin++;
            if (!m) { const double p = mode_peak(&v.sd); if (p > peak) peak = p; }
        }
        printf("%s: random knobs, notes and strikes: %d of %d samples pinned", name[m], pin, 40000 * 128);
        if (!m) printf(", resonators' peak %.3f of range", peak);
        printf("\n");
        CHECK(pin == 0, "%s: %d samples pinned under random knobs", name[m], pin);
        start(m, &v, 0);
        double r = 0;
        for (int b = 0; b < 8; b++) { block(m, &v, 16384, 16384, 16384, inc_of(60), out); const double x = rms_of(out); if (x > r) r = x; }
        CHECK(r > 2e-4, "%s: silent after random knobs and strikes", name[m]);
    }

    /* 4: fast strikes at the longest decay */
    for (int m = 0; m < 2; m++) {
        static const int every[5] = { 1, 2, 3, 8, 32 };
        int pin = 0, total = 0, stuck = 0;
        double peak[5] = { 0 };
        for (int e = 0; e < 5; e++)
            for (int nt = 0; nt <= 132; nt += 4)
                for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
                    start(m, &v, 1);
                    for (int n = 0; n < 1500; n++) {
                        if (n % every[e] == 0) start(m, &v, 0);
                        block(m, &v, kv[a], kv[b], 32767, inc_of(nt), out);
                        for (int j = 0; j < 128; j++) if (out[j] >= 32767 || out[j] <= -32767) pin++;
                        total += 128;
                        if (!m) { const double p = mode_peak(&v.sd); if (p > peak[e]) peak[e] = p; }
                    }
                    /* and then it dies away (the decay turned down, as a player would to stop it) */
                    int n = 0;
                    for (; n < 40000 && !idle(m, &v); n++) block(m, &v, kv[a], kv[b], 8192, inc_of(nt), out);
                    if (n == 40000) stuck++;
                }
        printf("%s: strikes every 1, 2, 3, 8, 32 blocks, longest decay: %d of %d samples pinned", name[m], pin, total);
        if (!m) printf(", resonators' peak %.3f %.3f %.3f %.3f %.3f of range", peak[0], peak[1], peak[2], peak[3], peak[4]);
        printf("\n");
        CHECK(pin == 0, "%s: %d samples pinned under fast strikes", name[m], pin);
        CHECK(!stuck, "%s: %d runs of fast strikes never died away", name[m], stuck);
    }

    /* 5: no noise in the mix; tone and decay (OUT), sweep and decay (AUX) jumping every block */
    for (int m = 0; m < 2; m++) {
        double worst = 0;
        for (int nt = 24; nt <= 96; nt += 12) {
            start(m, &v, 1);
            uint32_t s = 7;
            double max_in = 16, max_edge = 0;
            int16_t last = 0;
            for (int b = 0; b < 400; b++) {
                if (b % 100 == 0) start(m, &v, 0);
                s = s * 1664525u + 1013904223u;
                /* AUX's sweep sets the pitch (five times the note at most): a jump in it is a jump in slope, not level */
                block(m, &v, 0, (s >> 3) & 32767, (s >> 17) & 32767, inc_of(nt), out);
                if (b % 100 > 2) {                         /* past the strike itself */
                    for (int j = 1; j < 128; j++) { const double d = fabs((double)out[j] - out[j - 1]); if (d > max_in) max_in = d; }
                    const double d = fabs((double)out[0] - last); if (d > max_edge) max_edge = d;
                }
                last = out[127];
            }
            if (max_edge / max_in > worst) worst = max_edge / max_in;
        }
        printf("%s: worst block edge %.2f x the largest step inside blocks\n", name[m], worst);
        CHECK(worst < 1.5, "%s: a block edge jumps %.2f x the largest step inside blocks", name[m], worst);
    }

    /* 6: never struck; cleared mid-sound and struck */
    for (int m = 0; m < 2; m++) {
        memset(&v, 0, sizeof v);
        int loud = 0;
        for (int b = 0; b < 50; b++) {
            block(m, &v, 16384, 16384, 16384, inc_of(60), out);
            for (int j = 0; j < 128; j++) if (out[j]) loud++;
        }
        CHECK(!loud, "%s: a voice never struck makes sound (%d samples)", name[m], loud);
        for (int r = 0; r < 200; r++) {
            start(m, &v, 1);
            double x = 0;
            for (int b = 0; b < 1 + r % 9; b++) { block(m, &v, 16384, 16384, 32767, inc_of(36 + r % 48), out); const double y = rms_of(out); if (y > x) x = y; }
            CHECK(x > 2e-4, "%s: silent after a clear and a strike (%g)", name[m], x);
        }
    }
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
