/* Host test of norn_cap.h: a capped model never has more sounding voices than its cap, the oldest goes first, a cut
 * voice fades to nothing over one block without a step and then stays silent until its next note, and models that
 * fit six voices are never cut.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/cap_test.c -o /tmp/norn_cap && /tmp/norn_cap
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "norn_cap.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static int sounding(const nr_caps *c, int model)
{
    int n = 0;
    for (int j = 0; j < NR_CAP_VOICES; j++) n += c->model[j] == model && c->cut[j] == NR_CUT_NO;
    return n;
}

int main(void)
{
    nr_caps c;
    int16_t out[128];

    CHECK(nr_cap_of[PL_BD] == 1, "the kick's cap is %d, want 1", nr_cap_of[PL_BD]);
    for (int m = 0; m < NR_MODELS; m++) CHECK(nr_cap_of[m] >= 1 && nr_cap_of[m] <= NR_CAP_VOICES, "model %d's cap", m);

    /* kicks on voices 0, 1, 2: each cuts the one before, and only that one */
    memset(&c, 0, sizeof c);
    for (int j = 0; j < NR_CAP_VOICES; j++) c.model[j] = 255;          /* nothing has played */
    nr_cap_start(&c, 0, PL_BD);
    CHECK(c.cut[0] == NR_CUT_NO, "the first kick is cut");
    nr_cap_start(&c, 1, PL_BD);
    CHECK(c.cut[0] == NR_CUT_FADE && c.cut[1] == NR_CUT_NO, "the second kick: cut %d %d", c.cut[0], c.cut[1]);

    /* the cut voice's last block: from nearly full to nothing, no step over 1 / 100 of full, then silence */
    for (int j = 0; j < 128; j++) out[j] = 32767;
    CHECK(nr_cap_block(&c, 0, out, 128) == 1, "a fading voice must still render");
    nr_cap_fade(&c, 0, out, 128);
    CHECK(out[0] > 32000 && out[127] == 0, "fade runs %d .. %d", out[0], out[127]);
    for (int j = 1; j < 128; j++) CHECK(out[j] <= out[j - 1] && out[j - 1] - out[j] < 330, "fade step at %d", j);
    CHECK(c.cut[0] == NR_CUT_SILENT, "not silent after its fade");
    for (int j = 0; j < 128; j++) out[j] = 1234;
    CHECK(nr_cap_block(&c, 0, out, 128) == 0, "a silent voice asked to render");
    for (int j = 0; j < 128; j++) CHECK(out[j] == 0, "silent block has %d at %d", out[j], j);
    nr_cap_fade(&c, 1, out, 128);
    CHECK(c.cut[1] == NR_CUT_NO, "fade touched a sounding voice");

    /* the same voice again: it sounds, the other is cut */
    nr_cap_start(&c, 0, PL_BD);
    CHECK(c.cut[0] == NR_CUT_NO && c.cut[1] == NR_CUT_FADE, "retrigger: cut %d %d", c.cut[0], c.cut[1]);

    /* other models are left alone, and leave the kick alone */
    for (int j = 2; j < NR_CAP_VOICES; j++) nr_cap_start(&c, j, PL_VA);
    CHECK(sounding(&c, PL_VA) == 4 && c.cut[0] == NR_CUT_NO, "analog: %d sounding, kick cut %d", sounding(&c, PL_VA), c.cut[0]);

    /* six voices held, then all moved to the kick in the order they render (blue swept during a chord): one is left */
    for (int j = 0; j < NR_CAP_VOICES; j++) nr_cap_start(&c, j, PL_FM);
    CHECK(sounding(&c, PL_FM) == 6, "FM: %d of 6 sounding", sounding(&c, PL_FM));
    for (int j = 0; j < NR_CAP_VOICES; j++) nr_cap_start(&c, j, PL_BD);
    CHECK(sounding(&c, PL_BD) == 1 && c.cut[NR_CAP_VOICES - 1] == NR_CUT_NO, "swept to the kick: %d sounding", sounding(&c, PL_BD));

    /* a long random run, past the counter's wrap: never over a cap, and the newest note always sounds */
    srand(1);
    for (long t = 0; t < 400000; t++) {
        const int i = rand() % NR_CAP_VOICES, m = rand() % NR_MODELS;
        nr_cap_start(&c, i, m);
        if (rand() & 1) { const int k = rand() % NR_CAP_VOICES; if (nr_cap_block(&c, k, out, 128)) nr_cap_fade(&c, k, out, 128); }
        if (c.cut[i] != NR_CUT_NO) { CHECK(0, "the new note on voice %d is cut (step %ld)", i, t); break; }
        for (int q = 0; q < NR_MODELS; q++)
            if (sounding(&c, q) > nr_cap_of[q]) { CHECK(0, "model %d has %d sounding (step %ld)", q, sounding(&c, q), t); t = 400000; break; }
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
