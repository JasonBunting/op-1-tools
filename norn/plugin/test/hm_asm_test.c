/* hm_harm.S (Norn's harmonic model's oscillator in Blackfin assembly) against hm_harm_c in hm_dsp.h, bit for bit:
 * random phases and increments from a crawl to past half the sample rate, phases set on the ends and the middle of
 * each half cycle (where D is 0, tiny or at its largest), levels from 0 to full scale on every harmonic at once
 * (far more than the model plays), 1 to 24 harmonics, runs of 1 to 64 samples, any gain. Bare metal on a Blackfin
 * simulator, with bfin-elf-gcc (no libc needed; bfin_start.S gives the start and the write and exit calls):
 *   bfin-elf-gcc -O2 -ffreestanding -nostdlib -nostartfiles -e __start -I norn/plugin norn/plugin/test/bfin_start.S
 *     norn/plugin/test/hm_asm_test.c norn/plugin/hm_harm.S -lgcc -o /tmp/hm_asm_test
 *   emu --count-packets /tmp/hm_asm_test        (bcore's emu; any simulator with libgloss's EXCPT 0 calls)
 * It prints the runs compared and the mismatches (0) and exits 0 on a match.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stddef.h>
#include <stdint.h>
#include "hm_dsp.h"
#include "fm_tables.h"

void bf_write(const char *s, int n);                       /* bfin_start.S */
void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *p = d; const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}
static void put_s(const char *s) { int n = 0; while (s[n]) n++; bf_write(s, n); }
static void put_d(long v)
{
    char b[24]; int i = 23; const int neg = v < 0;
    unsigned long u = neg ? -(unsigned long)v : (unsigned long)v;
    b[i] = 0;
    do { b[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) b[--i] = '-';
    put_s(b + i);
}

static uint32_t seed = 11;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed; }

int main(void)
{
    int bad = 0, runs = 0;
    static int32_t inc[64];
    static int16_t oa[64], ob[64], am[HM_N + 1];
    static const uint32_t spots[] = { 0, 1, 0xFFFFFFFFu, 0x3FFFFFFFu, 0x40000000u, 0x40000001u, 0x7FFFFFFFu,
                                      0x80000000u, 0x80000001u, 0xBFFFFFFFu, 0xC0000000u, 0xC0000001u };
    for (int t = 0; t < 6000; t++) {
        const int n = 1 + (int)(rnd() & 63), nh = 1 + (int)(rnd() % HM_N), kind = t % 6;
        uint32_t ph = rnd(), step = rnd() >> (rnd() % 30);
        if (kind == 1) { ph = spots[rnd() % 12]; step = rnd() & 7; }            /* sitting on an edge */
        if (kind == 2) { ph = spots[rnd() % 12] - (rnd() & 0xFFFF); step = rnd() & 0xFFF; }
        for (int j = 0; j < 64; j++) inc[j] = (int32_t)(kind == 3 ? rnd() : step + (rnd() & 0xFF));
        for (int i = 0; i <= HM_N; i++) am[i] = (int16_t)(kind == 4 ? 32767 : kind == 5 ? rnd() & 0x3FF : rnd() & 0x7FFF);
        for (int j = 0; j < 64; j++) oa[j] = ob[j] = (int16_t)rnd();
        const int32_t og = kind == 4 ? 32767 : (int32_t)(rnd() & 0x7FFF);
        hm_run a = { ph, inc, oa, am, fm_sine_q, og, nh, n }, b = a;
        b.out = ob;
        hm_harm_c(&a); hm_harm(&b);
        for (int j = 0; j < 64; j++) bad += oa[j] != ob[j];
        bad += a.ph != b.ph || a.inc != b.inc || a.inc != inc + n || a.out != oa + n || b.out != ob + n;
        runs++;
    }
    put_s("runs "); put_d(runs); put_s(" mismatches "); put_d(bad); put_s("\n");
    return bad != 0;
}
