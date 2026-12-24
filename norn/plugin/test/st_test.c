/* Host test of st_dsp.h (Norn's string):
 *   1. the block's runs (st_string: reads, then filters and the write, a run at a time) give the same bits as the
 *      string worked out one sample at a time, for the plain string, the curved bridge and the stiff string with and
 *      without its noise, from the lowest notes to the highest (runs of 64 down to 1);
 *   2. silence before the first note; no sound past full scale; the pitch is the note's (a plain string, by its
 *      period); damping: a muted pluck is gone in a second, the last of morph still rings after ten;
 *   3. AUX: the pluck is one period of noise and then dies away;
 *   4. every knob corner and note renders (run it under -fsanitize=address,undefined too).
 *   gcc -O2 -Wall -I norn/plugin norn/plugin/test/st_test.c -lm -o /tmp/norn_st_test && /tmp/norn_st_test
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_dsp.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static uint32_t note_inc(double note) { return (uint32_t)(440.0 * pow(2.0, (note - 69) / 12) / 88200.0 * 4294967296.0); }

/* the string one sample at a time, the same arithmetic as st_dsp.h's passes */
typedef struct { st_voice v; int32_t mem[ST_MEM]; } ref_t;
static void ref_block(ref_t *q, const st_knobs *k, const int32_t *e, int32_t *s, int nt)
{
    st_voice *v = &q->v;
    int32_t *line = q->mem, *sl = q->mem + ST_LINE;
    const int32_t dD = (k->D - v->D) >> 6;
    int32_t D = v->D;
    uint32_t wp = v->wp, swp = v->swp;
    for (int j = 0; j < nt; j++) {
        int32_t y;
        D += dD;
        if (k->stiff) {
            int32_t nz = 0;
            if (k->namt) {
                v->dn += st_mq(((int32_t)nr_rand(&v->rng) >> 6) - v->dn, k->nc);
                nz = nr_mulhi(v->dn, k->namt);
            }
            const int32_t dm = k->namt ? nr_clamp(D + (fm_mul16(D >> 11, nz) >> 8), 2 << 16, 1021 << 16) : D;
            const int32_t md = nr_clamp(st_mq(dm, k->M), 2 << 16, 1021 << 16);
            const int ad = nr_clamp(fm_mul16(dm >> 11, k->sp) >> 20, 1, ST_STRETCH - 2);
            const uint32_t t = wp + (uint32_t)(md >> 16);
            const int32_t a = line[t & (ST_LINE - 1)], b = line[(t + 1) & (ST_LINE - 1)];
            const int32_t x = a + st_mq(b - a, (md & 0xFFFF) >> 1);
            const int32_t rd = sl[(swp + (uint32_t)ad) & (ST_STRETCH - 1)], wr = x + st_mq(rd, k->cg);
            sl[swp] = wr;
            y = rd - st_mq(wr, k->cg);
        } else {
            const int32_t dm = nr_clamp(D - (fm_mul16(D >> 11, v->cbm) >> 4), 2 << 16, 1021 << 16);
            const uint32_t t = wp + (uint32_t)(dm >> 16);
            const int32_t f = (dm & 0xFFFF) >> 1;
            const int32_t xm1 = line[(t - 1) & (ST_LINE - 1)], x0 = line[t & (ST_LINE - 1)];
            const int32_t x1 = line[(t + 1) & (ST_LINE - 1)], x2 = line[(t + 2) & (ST_LINE - 1)];
            const int32_t cc = (x1 - xm1) >> 1, vv = x0 - x1, w = cc + vv, a = w + vv + ((x2 - x0) >> 1), bn = w + a;
            y = st_mq(st_mq(st_mq(a, f) - bn, f) + cc, f) + x0;
            int32_t val = (y < 0 ? -y : y) - ST_BRIDGE;
            val = val < 0 ? 0 : val > 3 << 26 ? 3 << 26 : val;
            const int32_t cb = y > 0 ? val << 1 : -(val * 3);
            v->cbm = nr_clamp(fm_mul16(cb >> 15, k->curv) >> 17, -8192, 8192);
        }
        const int32_t x = nr_clamp(e ? y + e[j] : y, -ST_HOLD, ST_HOLD);
        v->dcy += x - v->dcx - ((v->dcy >> 11) - (v->dcy >> 14) - (v->dcy >> 17));
        v->dcx = x;
        const int32_t v1 = nr_mulhi(v->dcy - v->s1, k->G) * 2, t1 = v1 + v->s1;
        v->s1 = t1 + v1;
        const int32_t v2 = nr_mulhi(t1 - v->s2, k->G) * 2;
        const int32_t u = nr_clamp(v2 + v->s2, -ST_HOLD, ST_HOLD);
        v->s2 = u + v2;
        line[wp] = u; s[j] = u;
        wp = (wp - 1) & (ST_LINE - 1); swp = (swp - 1) & (ST_STRETCH - 1);
    }
    v->D = k->ratio >= 65536 && nt == ST_N ? k->D : D;
    v->wp = (uint16_t)wp; v->swp = (uint16_t)swp;
}

static void same_bits(double note, int32_t harm, int32_t timbre, int32_t morph)
{
    static ref_t a, b;
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    st_knobs k;
    st_knobs_make(&k, harm, timbre, morph, note_inc(note));
    a.v.rng = b.v.rng = 777;
    st_begin(&a.v, &k, a.mem); st_begin(&b.v, &k, b.mem);
    int bad = -1;
    for (int blk = 0; blk < 300 && bad < 0; blk++) {
        if (blk == 100) st_knobs_make(&k, harm, timbre, morph, note_inc(note + 0.7));   /* the delay on the move */
        int32_t e[ST_N], s1[ST_N], s2[ST_N];
        const int pluck = a.v.exc;
        if (pluck) { st_excite(&a.v, e, ST_N); b.v.exc = a.v.exc; b.v.rem = a.v.rem; b.v.e1 = a.v.e1; b.v.e2 = a.v.e2; }
        /* the pluck's noise and the pitch's share a generator: the same state into each */
        b.v.rng = a.v.rng;
        st_string(&a.v, &k, pluck ? e : 0, s1, ST_N, a.mem);
        ref_block(&b, &k, pluck ? e : 0, s2, ST_N);
        if (memcmp(s1, s2, sizeof s1) || a.v.rng != b.v.rng) bad = blk;
    }
    CHECK(bad < 0, "runs differ from sample-at-a-time: note %.0f harm %d timbre %d morph %d, block %d (stiff %d)", note,
          harm, timbre, morph, bad, k.stiff);
}

static int16_t buf[88200 * 12];
static int32_t mem[ST_MEM];
static int render(double note, int32_t h, int32_t t, int32_t m, double secs, int aux)
{
    static st_voice v;
    memset(&v, 0, sizeof v);
    for (int i = 0; i < ST_MEM; i++) mem[i] = 0x12345678;              /* never cleared by the host */
    v.rng = 99;
    st_knobs k;
    st_knobs_make(&k, h, t, m, note_inc(note));
    const int n = (int)(secs * 88200) / ST_BLOCK * ST_BLOCK;
    /* a block before the note: silence */
    if (aux) st_render_aux(&v, &k, ST_BLOCK, 32767, buf, 0); else st_render(&v, &k, ST_BLOCK, 32767, buf, mem);
    for (int j = 0; j < ST_BLOCK; j++) CHECK(buf[j] == 0, "sound before the note");
    st_voice_note(&v);
    for (int i = 0; i < n; i += ST_BLOCK) {
        if (aux) st_render_aux(&v, &k, ST_BLOCK, 32767, buf + i, 0); else st_render(&v, &k, ST_BLOCK, 32767, buf + i, mem);
    }
    return n;
}
static double rms(const int16_t *x, int n) { double s = 0; for (int i = 0; i < n; i++) s += (double)x[i] * x[i]; return sqrt(s / n) / 32768; }

/* the period by autocorrelation around the expected one, in samples at 88.2 kHz */
static double period(const int16_t *x, int n, double expect)
{
    double best = -1e30, at = 0, c[5];
    const int lo = (int)(expect * 0.94), hi = (int)(expect * 1.06) + 1;
    for (int lag = lo; lag <= hi; lag++) {
        double s = 0;
        for (int i = 0; i + lag < n; i++) s += (double)x[i] * x[i + lag];
        if (s > best) { best = s; at = lag; }
    }
    for (int d = -1; d <= 1; d++) {
        double s = 0; const int lag = (int)at + d;
        for (int i = 0; i + lag < n; i++) s += (double)x[i] * x[i + lag];
        c[d + 1] = s;
    }
    return at + 0.5 * (c[0] - c[2]) / (c[0] - 2 * c[1] + c[2]);
}

int main(void)
{
    /* 1 */
    const double notes[] = { 30, 41, 55, 72, 84, 96, 108, 120 };
    const int32_t harms[] = { 0, 4000, 8192, 12000, 20000, 28000, 32767 };
    for (int a = 0; a < 8; a++) for (int b = 0; b < 7; b++) {
        same_bits(notes[a], harms[b], 16384, 26000); same_bits(notes[a], harms[b], 32767, 32767);
    }
    /* 2 */
    for (double n = 36; n <= 96; n += 12) {
        const int len = render(n, 8192, 20000, 29000, 1.0, 0);
        const double expect = 88200.0 / (440.0 * pow(2.0, (n - 69) / 12));
        const double p = period(buf + 8820, len - 8820, expect), cents = 1200 * log2(expect / p);
        /* Plaits' own string is flat at the top (16 cents at note 96: test/st_ref.cc pitch), and a period measured on a
         * decaying note reads a little short */
        CHECK(fabs(cents) < (n > 84 ? 25 : 8), "note %.0f is %+.1f cents off", n, cents);
        printf("note %3.0f: %+5.2f cents, level %.3f\n", n, cents, rms(buf + 8820, 8820));
    }
    {
        int len = render(60, 8192, 16384, 0, 1.5, 0);
        const double early = rms(buf, 8820), late = rms(buf + len - 8820, 8820);
        CHECK(early > 0.01 && late < early * 0.003, "a muted pluck: %.4f then %.5f", early, late);
        len = render(60, 8192, 16384, 32767, 11.0, 0);
        const double e2 = rms(buf + 88200, 8820), l2 = rms(buf + len - 8820, 8820);
        CHECK(l2 > e2 * 0.25, "the longest ring: %.4f after 1 s, %.4f after 11", e2, l2);
        printf("muted %.4f -> %.5f; ringing %.4f -> %.4f\n", early, late, e2, l2);
    }
    /* 3 */
    {
        const int len = render(48, 8192, 20000, 16384, 0.5, 1);
        const int per = (int)(88200.0 / (440.0 * pow(2.0, (48 - 69) / 12.0)));
        const double in = rms(buf, per), after = rms(buf + 4 * per, len - 4 * per);
        CHECK(in > 0.05 && after < in * 0.01, "AUX: %.4f in the pluck, %.5f after", in, after);
        printf("AUX pluck %.4f, after %.6f\n", in, after);
    }
    /* 4 */
    int peak = 0;
    for (double n = 12; n <= 132; n += 12)
        for (int32_t h = 0; h <= 32767; h += 32767 / 4) for (int32_t t = 0; t <= 32767; t += 32767 / 2)
            for (int32_t m = 0; m <= 32767; m += 32767 / 2) for (int aux = 0; aux < 2; aux++) {
                const int len = render(n, h, t, m, 0.3, aux);
                double e = 0;
                for (int i = 0; i < len; i++) { if (abs(buf[i]) > peak) peak = abs(buf[i]); e += abs(buf[i]); }
                CHECK(e > 0, "silent: note %.0f harm %d timbre %d morph %d aux %d", n, h, t, m, aux);
            }
    printf("peak %d\n", peak);
    printf("st_voice %d bytes, st_knobs %d\n", (int)sizeof(st_voice), (int)sizeof(st_knobs));
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
