/* pt_ring.S (Norn's particle noise filters in Blackfin assembly) against pt_ring_c and pt_lowpass_c in pt_dsp.h, bit
 * for bit: real coefficients from pt_knobs_make and pt_retune over notes, knobs and throws, random states and inputs
 * from tiny to full scale (so the saturating adds and shifts are exercised), runs of 1 to 64 samples. Bare metal on a
 * Blackfin simulator, with bfin-elf-gcc (no libc needed; bfin_start.S gives the start and the write and exit calls):
 *   bfin-elf-gcc -O2 -ffreestanding -nostdlib -nostartfiles -e __start -I norn/plugin norn/plugin/test/bfin_start.S
 *     norn/plugin/test/pt_asm_test.c norn/plugin/pt_ring.S -lgcc -o /tmp/pt_asm_test
 *   emu --count-packets /tmp/pt_asm_test        (bcore's emu; any simulator with libgloss's EXCPT 0 calls)
 * It prints the runs compared and the mismatches (0) and exits 0 on a match.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stddef.h>
#include <stdint.h>
#include "pt_dsp.h"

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

static uint32_t seed = 7;
static uint32_t rnd(void) { seed = seed * 1664525u + 1013904223u; return seed; }
static int32_t rnd_level(void) { return (int32_t)rnd() >> (rnd() % 12); }  /* full scale down to 2^-11 of it */
static pt_knobs k;

int main(void)
{
    int bad = 0, runs = 0;
    static const int notes[] = { 12, 36, 60, 84, 108, 127 };
    static int32_t xa[64], xb[64];
    for (int ni = 0; ni < 6; ni++) for (int kk = 0; kk < 24; kk++) {
        const int corner = kk < 8;
        pt_knobs_make(&k, corner ? (kk & 1) * 32767 : (int)(rnd() & 32767), corner ? (kk >> 1 & 1) * 32767 : (int)(rnd() & 32767),
                      corner ? (kk >> 2) * 32767 : (int)(rnd() & 32767), nr_note_inc(notes[ni] << 8));
        pt_part a, b;
        memset(&a, 0, sizeof a);
        for (int t = 0; t < 12; t++) {
            if (t < 8) pt_retune(&a, &k, (int32_t)rnd());
            else { a.gh = k.fgh; a.rg = k.frg; a.g = k.fg; a.gs = k.fgs; a.rs = k.frs; }
            a.s1 = rnd_level(); a.s2 = rnd_level();
            b = a;
            const int n = 1 + (int)(rnd() & 63);
            for (int j = 0; j < 64; j++) xa[j] = xb[j] = rnd_level();
            if (t & 1) { pt_ring_c(&a, xa, n); pt_ring(&b, xb, n); }
            else { pt_lowpass_c(&a, xa, n); pt_lowpass(&b, xb, n); }
            for (int j = 0; j < 64; j++) bad += xa[j] != xb[j];
            bad += a.s1 != b.s1 || a.s2 != b.s2;
            runs++;
        }
    }
    put_s("runs "); put_d(runs); put_s(" mismatches "); put_d(bad); put_s("\n");
    return bad != 0;
}
