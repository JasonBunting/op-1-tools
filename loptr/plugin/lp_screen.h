/* Loptr's screen text: each knob's label and value, from the same words lp_control reads (q[0..6]: page 1 blue
 * rate, green depth, white feedback, orange manual; page 2 blue mode, green spread; mix, the word lp_mix_word makes
 * from the Shift + orange step). Values are in real units where there are some: depth as octaves of sweep, manual
 * as the range the sweep covers (ms for the flanger, Hz at the phaser stages' 90-degree point). Shared by
 * loptr.c's screen and the host test. Include lp_dsp.h first. GUI thread only: plain 32-bit division is fine here.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef LP_SCREEN_H
#define LP_SCREEN_H

enum { LP_CELLS = 7 };                           /* 0..3 page 1 (blue..orange), 4..5 page 2 (blue, green), 6 mix */
static const char *const LP_LABEL[LP_CELLS] = { "rate", "depth", "feedback", "manual", "mode", "spread", "mix (shift)" };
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

static int32_t lp_w15(int32_t x) { return x < 0 ? 0 : (x > 32767 ? 32767 : x); }

/* the sweep's two ends as positions (Q15), from depth and manual: what lp_pos gives at the LFO's two extremes */
static void lp_sweep(const int32_t q[LP_CELLS], int32_t *lo, int32_t *hi)
{
    const int32_t depth = lp_w15(q[1]), man = lp_w15(q[3]);
    *lo = lp_pos(depth, man, -32767);
    *hi = lp_pos(depth, man, 32767);
}
/* how far manual can move the sweep now (Q15): the part of the range depth leaves free, 32767 at depth 0, 0 at full
 * (the reach bar beside manual) */
static int32_t lp_manual_reach(const int32_t q[LP_CELLS]) { return 32767 - lp_w15(q[1]); }

/* a position's flanger delay in 1/100 ms: LP_DLY is Q16 samples, 65536 * 44.1 = 2890137.6 a millisecond */
static int32_t lp_ms100(int32_t p) { return (lp_tab32(LP_DLY, p) + 14450) / 28901; }
/* a position's allpass break frequency in hertz (the 90-degree point of each phaser stage) */
static int32_t lp_hz(int32_t p)
{
    const int32_t i = p >> 10;
    return LP_HZ[i] + ((((int32_t)LP_HZ[i + 1] - LP_HZ[i]) * (p & 1023) + 512) >> 10);
}
static char *lp_fmt_ms(char *p, int32_t m)       /* 1/100 ms: "0.36" below 1 ms, else "6.3" */
{
    if (m < 100) { p = lp_put(p, "0."); if (m < 10) *p++ = '0'; return lp_num(p, m); }
    const int32_t t = (m + 5) / 10;
    p = lp_num(p, t / 10);
    *p++ = '.';
    return lp_num(p, t % 10);
}
static char *lp_fmt_hz(char *p, int32_t h)       /* "71", "3.2k" */
{
    if (h < 1000) return lp_num(p, h);
    const int32_t t = (h + 50) / 100;
    p = lp_num(p, t / 10);
    *p++ = '.';
    return lp_put(lp_num(p, t % 10), "k");
}
/* depth's value: the sweep's width in octaves, one decimal: the phasers' frequency span is 8 octaves at full
 * depth, the flanger's delay span 6 (lp_tables.h), so the same depth reads wider on the phasers */
static void lp_octaves_text(char *v, const int32_t q[LP_CELLS])
{
    int32_t lo, hi;
    lp_sweep(q, &lo, &hi);
    const int32_t span = lp_mode_of(lp_w15(q[4])) == LP_FLANGE ? 60 : 80;   /* tenths of an octave at full */
    const int32_t t = ((hi - lo) * span + 16384) >> 15;
    char *p = lp_num(v, t / 10);
    *p++ = '.';
    lp_put(lp_num(p, t % 10), " oct");
}
/* manual's value: the range the sweep covers, low to high, in the mode's own unit (a single value at depth 0) */
static void lp_sweep_text(char *v, const int32_t q[LP_CELLS])
{
    int32_t lo, hi;
    lp_sweep(q, &lo, &hi);
    char a[8], b[8];
    const int flange = lp_mode_of(lp_w15(q[4])) == LP_FLANGE;
    if (flange) { lp_fmt_ms(a, lp_ms100(hi)); lp_fmt_ms(b, lp_ms100(lo)); }   /* a higher position, a shorter delay */
    else { lp_fmt_hz(a, lp_hz(lo)); lp_fmt_hz(b, lp_hz(hi)); }
    int same = 1;
    for (int j = 0; j < 8; j++) { if (a[j] != b[j]) { same = 0; break; } if (!a[j]) break; }
    char *p = lp_put(v, a);
    if (!same) { *p++ = '-'; p = lp_put(p, b); }
    lp_put(p, flange ? " ms" : " hz");
}

/* cell k's value into v (at least 16 chars); master: spread only acts on the master */
static void lp_value(char *v, const int32_t q[LP_CELLS], int k, int master)
{
    int32_t x = lp_w15(q[k]);
    switch (k) {
    case 1: lp_octaves_text(v, q); break;
    case 3: lp_sweep_text(v, q); break;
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
    default: lp_pct(v, lp_mix_q14(x), 14); break;   /* 6: mix */
    }
}
#endif
