/* Host test of norn_models.h: blue's walk is valid for the core (op1_engine_knob_order: ids below NR_IDS, none twice),
 * the grid's built cells in order (Plaits' order, three rows of eight), lands on each listed model, and
 * an id not built yet reads the nearest built one below it.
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
    }
    /* the walk is the grid's built cells, left to right, row by row */
    int n = 0;
    for (int k = 0; k < NR_SLOTS; k++) {
        if (nr_slot_id[k] == NR_NONE) continue;
        CHECK(n < NR_ORDER_N && nr_order[n] == nr_slot_id[k], "cell %d holds id %d, the walk's place %d does not", k, nr_slot_id[k], n);
        CHECK(nr_slot_of(nr_id_model[nr_slot_id[k]]) == k, "cell %d's model reads cell %d", k, nr_slot_of(nr_id_model[nr_slot_id[k]]));
        n++;
    }
    CHECK(n == NR_ORDER_N && NR_SLOTS == 3 * NR_COLS, "%d built cells, %d in the walk", n, NR_ORDER_N);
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
    /* an id not built yet reads the nearest built id below it */
    for (int id = 0, m = nr_id_model[0]; id < NR_IDS; id++) {
        if (nr_model_id[nr_id_model[id]] == id) m = nr_id_model[id];
        CHECK(nr_id_model[id] == m, "id %d reads model %d, want %d", id, nr_id_model[id], m);
    }
    printf("blue's walk:");
    for (int a = 0; a < NR_ORDER_N; a++) printf(" %s", nr_model_name[nr_id_model[nr_order[a]]]);
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
