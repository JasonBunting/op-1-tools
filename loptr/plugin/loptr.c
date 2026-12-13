/* Loptr (plugin ID loptr): a phaser and flanger effect for the OP-1 running Hundekraft.
 *   blue   : rate - LFO 0.02 .. 10 Hz, exponential                push: mode - phaser 4, phaser 8, flanger (3 steps)
 *   green  : depth - how far the LFO sweeps (0 = a still filter)  push: spread - right LFO 0 .. 180 deg ahead (master)
 *   white  : feedback - -0.85 .. +0.85, centre 0                  push: nothing (free for the full UI)
 *   orange : manual - where the sweep sits, low to high            Shift + turn: mix - 0, 5 .. 100% (21 steps;
 *            dry .. 50% (deepest notches) .. wet alone)
 * A push of blue or green toggles the knob's second page (words 5, 6, saved with the sound). Mix is op1_fx_shift's
 * orange field, bits 8..14 of word 7 (registered in the screen's init). The screen (end of this file) shows every
 * value and which page each knob turns.
 * Synth and drum positions run the mono callback; the master runs render_stereo (L and R each their own channel).
 * State lives in each position's FX scratch buffer (op1_fx_scratch), cleared in init. The DSP is lp_dsp.h, shared
 * with the host test.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "lp_dsp.h"

typedef char lp_fits_scratch[sizeof(lp_state) <= OP1_FX_SCRATCH_BYTES ? 1 : -1];

static lp_state *state(int pos) { return (lp_state *)op1_fx_scratch(pos % 3); }

static void lp_init_cb(int pos) { lp_state *s = state(pos); if (s) lp_init(s); }

static int32_t lp_word(const int16_t *p, int i) { return p[i] < 0 ? 0 : p[i]; }   /* page-2 words, 0..32767 */
static int32_t lp_mix(const int16_t *p) { return lp_mix_word((uint16_t)p[7]); }     /* Shift + orange's step */

static void lp_knobs(lp_state *s, const int16_t *p)
{
    const int32_t q[7] = { op1_fx_param_q15(p, 0), op1_fx_param_q15(p, 1), op1_fx_param_q15(p, 2), op1_fx_param_q15(p, 3),
                           lp_word(p, 5), lp_word(p, 6), lp_mix(p) };
    lp_control(s, q);
}

static void lp_render_cb(int pos, int16_t *buf, const int16_t *p)
{
    lp_state *s = state(pos);
    if (!s) return;
    lp_knobs(s, p);
    lp_render_mono(s, buf, OP1_SINE_TABLE);
}

static void lp_render_stereo_cb(int pos, int16_t *l, int16_t *r, const int16_t *p)
{
    lp_state *s = state(pos);
    if (!s) return;
    lp_knobs(s, p);
    lp_render_stereo(s, l, r, OP1_SINE_TABLE);
}

const op1_fx_stereo_t FX_loptr = {
    { lp_init_cb, lp_render_cb, { OP1_PRESS_PAGE_STEPS(LP_MODES), OP1_PRESS_PAGE, OP1_PRESS_NONE, OP1_PRESS_NONE } },
    lp_render_stereo_cb,
};

/* ======================= screen (GUI thread) =======================
 * A plain working screen until the full UI: two columns, page 1 at the left (rate, depth, feedback, manual) and
 * the second values at the right (mode, spread; mix in orange's row, on Shift), each knob's row in its colour. A
 * strip beside a value marks the page its knob turns now: a push of blue or green moves it across. A bar at the
 * right of manual's value shows how far manual can move the sweep (lp_manual_reach: full at depth 0, empty at full
 * depth). loptr.svg holds only the divider. Values come from the knob words (page 1 live, with the LFOs), through
 * the same laws as the audio (lp_screen.h). */
#include "op1_synth.h"
#include "seq/seq_text.h"   /* sq_linemin: whole pixels on the running panel's grid */
#include "lp_screen.h"
#define Q(v) ((v) << 10)
#define TS 12                           /* values */
#define TS_LAB 8                        /* labels */
static const int16_t row_base[4] = { 21, 54, 87, 120 };   /* each row's label baseline (Kári's rows) */
static const int16_t col_x[2] = { 17, 177 };
static const uint8_t c_blue[4] = { 0x4D, 0x9E, 0xFF, 0xFF }, c_green[4] = { 0x00, 0xED, 0x95, 0xFF },
                     c_white[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, c_orange[4] = { 0xFF, 0x8C, 0x3A, 0xFF };
static const uint8_t *const col4[4] = { c_blue, c_green, c_white, c_orange };
static uint32_t tx[2 * LP_CELLS][OP1_TEXT_SIZE / 4];   /* labels 0..6, values 7..13 */
static char shown[2 * LP_CELLS][16];
static uint8_t tx_made;

static void txt(void *r, int i, const char *s)
{
    static const int32_t ident[9] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    int same = 1;
    for (int j = 0; j < 16; j++) { if (shown[i][j] != s[j]) { same = 0; break; } if (!s[j]) break; }
    if (!same) { op1_text_set(tx[i], s); int j = 0; for (; j < 15 && s[j]; j++) shown[i][j] = s[j]; shown[i][j] = 0; }
    op1_text_draw(tx[i], r, ident);
}

static void lp_screen_init(void *scr) { (void)scr; op1_fx_shift(&FX_loptr.mono, 3, LP_MIX_STEPS); }

static void lp_screen_update(void *scr, int dt)
{
    const int pos = op1_fx_screen_pos() % 3;
    if (!tx_made) {
        for (int k = 0; k < LP_CELLS; k++) {           /* y is the text's top: 6 px above an 8's baseline */
            const int row = k < 4 ? k : (k == 6 ? 3 : k - 4), col = k >= 4;
            op1_text_ctor(tx[k], Q(col_x[col]), row_base[row] - 6, TS_LAB, col4[row]);
            op1_text_ctor(tx[LP_CELLS + k], Q(col_x[col]), row_base[row] + 5, TS, col4[row]);
        }
        tx_made = 1;
    }
    op1_screen_draw_cached(scr, dt, 0);                 /* the divider never changes */
    void *r = op1_raster();
    int16_t kl[4];
    op1_fx_knobs_live(kl);
    const int16_t *w = op1_fx_knobs(pos);
    const int32_t q[LP_CELLS] = { kl[0], kl[1], kl[2], kl[3], lp_word(w, 5), lp_word(w, 6), lp_mix(w) };
    char v[16];
    for (int k = 0; k < LP_CELLS; k++) {
        txt(r, k, LP_LABEL[k]);
        lp_value(v, q, k, pos == OP1_FX_MASTER);
        txt(r, LP_CELLS + k, v);
    }
    for (int i = 0; i < 4; i++) {                       /* the strip: 2 x 22 px beside the page being turned */
        const int on2 = i < 2 && op1_fx_page[pos][i];
        const int32_t x = Q(col_x[on2] - 6), ya = Q(row_base[i] - 8), yb = Q(row_base[i] + 14);
        sq_linemin(r, x, ya, x, yb, 0x800, col4[i], 1);
    }
    {                                                   /* manual's reach: a 7 x 22 px outline, filled from the bottom */
        const int32_t x0 = Q(146), x1 = Q(152), ya = Q(row_base[3] - 8), yb = Q(row_base[3] + 14);
        sq_linemin(r, x0, ya, x1, ya, 0x400, c_orange, 1);
        sq_linemin(r, x0, yb, x1, yb, 0x400, c_orange, 1);
        sq_linemin(r, x0, ya, x0, yb, 0x400, c_orange, 1);
        sq_linemin(r, x1, ya, x1, yb, 0x400, c_orange, 1);
        const int32_t h = (lp_manual_reach(q) * 18 + 16384) >> 15;   /* 0..18 px inside a 2 px margin */
        if (h) sq_linemin(r, Q(149), Q(row_base[3] + 12 - h), Q(149), Q(row_base[3] + 12), 0xC00, c_orange, 1);
    }
}

const op1_screen_t SCREEN_loptr = { lp_screen_init, lp_screen_update };
