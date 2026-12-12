/* Loptr's screen text: each knob's label and value on both pages, from the same words lp_control reads (q[0..6]:
 * page 1 blue rate, green depth, white feedback, orange manual; page 2 blue mode, green spread, white mix). Shared by
 * loptr.c's screen and the host test. Include lp_dsp.h first. GUI thread only: plain 32-bit division is fine here.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef LP_SCREEN_H
#define LP_SCREEN_H

enum { LP_CELLS = 7 };                           /* 0..3 page 1 (blue..orange), 4..6 page 2 (blue..white) */
static const char *const LP_LABEL[LP_CELLS] = { "rate", "depth", "feedback", "manual", "mode", "spread", "mix" };
static const char *const LP_MODE_NAME[LP_MODES] = { "phaser 4", "phaser 8", "flanger" };

static char *lp_put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *lp_num(char *p, int32_t x)
{
    char t[10];
    int n = 0;
    do t[n++] = (char)('0' + x % 10); while ((x /= 10));
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}
static char *lp_pct(char *p, int32_t x, int shift)   /* x / 2^shift as a whole percent */
{
    return lp_put(lp_num(p, (x * 100 + (1 << (shift - 1))) >> shift), "%");
}
/* the LFO rate in 1/100 Hz: LP_RATE is a phase step a block, 2^32 * 64 / 44100 = 6233059 a hertz */
static int32_t lp_rate_hz100(int32_t q) { return (int32_t)((lp_rate(q) + 31165u) / 62331u); }

/* cell k's value into v (at least 16 chars); master: spread only acts on the master */
static void lp_value(char *v, const int32_t q[LP_CELLS], int k, int master)
{
    int32_t x = q[k] < 0 ? 0 : (q[k] > 32767 ? 32767 : q[k]);
    switch (k) {
    case 0: {
        const int32_t h = lp_rate_hz100(x);
        char *p = lp_num(v, h / 100);
        *p++ = '.';
        if (h < 1000) { if (h % 100 < 10) *p++ = '0'; p = lp_num(p, h % 100); }
        else p = lp_num(p, (h % 100 + 5) / 10 % 10);   /* 10.0 and up: one decimal (only 10.00 here) */
        lp_put(p, " hz");
        break;
    }
    case 2: {
        const int32_t f = lp_fb_q15(x);
        if (!f) { lp_put(v, "0%"); break; }
        lp_pct(lp_put(v, f < 0 ? "-" : "+"), f < 0 ? -f : f, 15);
        break;
    }
    case 4: lp_put(v, LP_MODE_NAME[lp_mode_of(x)]); break;
    case 5:
        if (!master) { lp_put(v, "mono"); break; }
        lp_put(lp_num(v, (x * 180 + 16383) >> 15), " deg");
        break;
    case 6: lp_pct(v, lp_mix_q14(x), 14); break;
    default: lp_pct(v, x, 15); break;             /* depth, manual */
    }
}
#endif
