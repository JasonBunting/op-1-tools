/* Host test of norn_models.h: blue's walk is valid for the core (op1_engine_knob_order: ids below NR_IDS, none twice),
 * alphabetical by screen name, lands on each listed model, and every blue word reads the same model as before ids
 * ((blue * 4) >> 15, Norn 0.5.x) outside ids 1 .. 5, so saved sounds and an LFO on blue are kept.
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/models_test.c -o /tmp/norn_models && /tmp/norn_models
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <string.h>
#include "norn_models.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void)
{
    CHECK(NR_ORDER_N >= 1 && NR_ORDER_N <= NR_IDS && NR_IDS >= 2 && NR_IDS <= 127, "sizes");
    for (int a = 0; a < NR_ORDER_N; a++) {
        CHECK(nr_order[a] < NR_IDS, "order[%d] = %d past NR_IDS", a, nr_order[a]);
        for (int b = 0; b < a; b++) CHECK(nr_order[a] != nr_order[b], "id %d listed twice", nr_order[a]);
        const int m = nr_id_model[nr_order[a]];
        CHECK(nr_model_id[m] == nr_order[a], "order[%d] = id %d is not model %d's own id", a, nr_order[a], m);
        CHECK(nr_order_pos(m) == a, "model %d's place %d, want %d", m, nr_order_pos(m), a);
        if (a) CHECK(strcmp(nr_model_name[nr_id_model[nr_order[a - 1]]], nr_model_name[m]) < 0,
                     "not alphabetical: %s before %s", nr_model_name[nr_id_model[nr_order[a - 1]]], nr_model_name[m]);
    }
    for (int m = 0; m < NR_MODELS; m++) {
        int listed = 0;
        for (int a = 0; a < NR_ORDER_N; a++) listed |= nr_order[a] == nr_model_id[m];
        CHECK(listed, "model %d (%s) not in blue's walk", m, nr_model_name[m]);
        CHECK(nr_id_model[nr_model_id[m]] == m, "model %d's id %d reads model %d", m, nr_model_id[m], nr_id_model[nr_model_id[m]]);
    }
    /* the core's step word (kn_coarse.h kn_step_turn_order) for each listed id reads back as that model */
    for (int a = 0; a < NR_ORDER_N; a++) {
        const int16_t w = (int16_t)((2 * nr_order[a] + 1) * 32767 / (2 * NR_IDS));
        CHECK(nr_model_of(w) == nr_id_model[nr_order[a]], "id %d's word %d reads model %d", nr_order[a], w, nr_model_of(w));
    }
    /* every word as before ids, except on ids 1 .. 5 (the models added since 0.6.0) */
    for (int32_t b = -1; b <= 32767; b++) {
        const int old = b <= 0 ? 0 : b >= 32767 ? 3 : (b * 4) >> 15, id = (b < 0 ? 0 : b) * NR_IDS >> 15;
        if (id >= 1 && id <= 5) continue;
        if (nr_model_of(b) != old) { CHECK(0, "blue %d reads model %d, was %d", b, nr_model_of(b), old); break; }
    }
    for (int id = 6; id < 8; id++) CHECK(nr_id_model[id] == PL_WS, "id %d left the waveshaper", id);
    printf("blue's walk:");
    for (int a = 0; a < NR_ORDER_N; a++) printf(" %s", nr_model_name[nr_id_model[nr_order[a]]]);
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
