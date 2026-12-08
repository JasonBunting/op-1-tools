/* md_modes.S (Norn's modal resonators in Blackfin assembly) against md_modes_c in md_dsp.h, bit for bit: real
 * coefficients from md_make for notes 12 .. 108, random states and inputs from tiny to full scale (so the saturating
 * adds are exercised), with the strike's input on and off. Bare metal on a Blackfin simulator, with bfin-elf-gcc (no
 * libc needed; bfin_start.S gives the start and the write and exit calls):
 *   bfin-elf-gcc -O2 -ffreestanding -nostdlib -nostartfiles -e __start -I norn/plugin norn/plugin/test/bfin_start.S
 *     norn/plugin/test/md_asm_test.c norn/plugin/md_modes.S -lgcc -o /tmp/md_asm_test
 *   emu --count-packets /tmp/md_asm_test        (bcore's emu; any simulator with libgloss's EXCPT 0 calls)
 * It prints the blocks compared and the mismatches (0) and exits 0 on a match. -DREPS=200 adds 200 calls with all 24
 * modes on, for the cost: the packet count's growth over REPS=0, over 200, is the packets a 64-sample block.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stddef.h>
#include <stdint.h>
#include "md_dsp.h"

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
static int32_t rnd_level(void) { return (int32_t)rnd() >> (rnd() % 10); }  /* full scale down to 2^-9 of it */
static md_mode a[MD_MODES], b[MD_MODES];
static md_voice v;
#ifndef REPS
#define REPS 0
#endif

int main(void)
{
    int bad = 0, runs = 0;
    static const int notes[] = { 12, 36, 60, 84, 108 };
    for (int ni = 0; ni < 5; ni++) for (int k = 0; k < 6; k++) {
        const uint32_t inc = nr_note_inc(notes[ni] << 8);
        for (int i = 0; i < MD_MODES; i++) v.mode[i].on = 0;
        md_make(&v, inc, (int)(rnd() & 32767), (int)(rnd() & 32767), k == 0 ? 32767 : (int)(rnd() & 32767), MD_PARTS);
        for (int i = 0; i < MD_MODES; i++) {
            a[i] = v.mode[i];
            a[i].bp = rnd_level(); a[i].lp = rnd_level();
            b[i] = a[i];
        }
        int32_t xx[MD_N], acc_a[MD_N], acc_b[MD_N];
        for (int blk = 0; blk < 20; blk++) {
            const int use = blk < 5;
            for (int j = 0; j < MD_N; j++) { xx[j] = rnd_level() >> 2; acc_a[j] = acc_b[j] = rnd_level(); }
            md_modes_c(a, use ? xx : 0, acc_a, MD_N);
            md_modes(b, use ? xx : 0, acc_b, MD_N);
            for (int j = 0; j < MD_N; j++) bad += acc_a[j] != acc_b[j];
            for (int i = 0; i < MD_MODES; i++) bad += a[i].bp != b[i].bp || a[i].lp != b[i].lp;
            runs++;
        }
    }
    put_s("blocks "); put_d(runs); put_s(" mismatches "); put_d(bad); put_s("\n");
    /* the cost: REPS more calls, all 24 modes on */
    for (int i = 0; i < MD_MODES; i++) b[i].on = 1;
    static int32_t acc[MD_N], xx2[MD_N];
    for (int r = 0; r < REPS; r++) md_modes(b, (r & 1) ? xx2 : 0, acc, MD_N);
    return bad != 0;
}
