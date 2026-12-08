/* Shared integer maths for Norn's newer models (nz_dsp.h and after): powers of two, reciprocals, square roots, the
 * SVF's tan, note -> increment, a noise source and Q28 multiplies. None of it is per-sample heavy except nr_mul28.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NR_MATH_H
#define NR_MATH_H
#include <stdint.h>
#include "gr_tables.h"                    /* gr_note_inc: MIDI notes 0 .. 133 as increments at 88.2 kHz */

#define NR_RATE 88200

static inline int32_t nr_clamp(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }

/* the top 32 bits of a x b (a x b >> 32), within 2 LSB, from three 16 x 16 multiplies: the Blackfin does each in a
 * cycle, where a 64-bit product is a library call (__muldi3) of dozens. The low halves are taken as 15 bits so every
 * partial product is signed 16 x 16; the low x low product is dropped. */
static inline __attribute__((always_inline)) int32_t nr_mulhi(int32_t a, int32_t b)
{
    const int16_t ah = (int16_t)(a >> 16), bh = (int16_t)(b >> 16);
    const int16_t al = (int16_t)((uint32_t)(a & 0xFFFF) >> 1), bl = (int16_t)((uint32_t)(b & 0xFFFF) >> 1);
    return (int32_t)ah * bh + (((int32_t)ah * bl + (int32_t)al * bh) >> 15);
}
/* a x b >> 28 and >> 30 (coefficients Q28 / Q30 times signals), and a x g >> 15 for a Q15 gain g (|g| <= 32767) */
static inline int32_t nr_mul28(int32_t a, int32_t b) { return nr_mulhi(a, b) << 4; }
static inline int32_t nr_mul30(int32_t a, int32_t b) { return nr_mulhi(a, b) << 2; }
static inline int32_t nr_mulq15(int32_t a, int32_t g) { return nr_mulhi(a, g << 16) << 1; }

/* 2^(-x), x Q16 (0 .. 31), as Q30 */
static const int32_t nr_exp2n_tab[65] = {
    1073741824, 1062175491, 1050733751, 1039415261, 1028218693, 1017142735, 1006186087, 995347464, 984625594,
    974019220, 963527098, 953147997, 942880699, 932724001, 922676710, 912737649, 902905651, 893179563, 883558244,
    874040567, 864625413, 855311680, 846098274, 836984114, 827968132, 819049271, 810226483, 801498734, 792865000,
    784324269, 775875538, 767517817, 759250125, 751071493, 742980960, 734977579, 727060411, 719228525, 711481005,
    703816941, 696235434, 688735596, 681316545, 673977412, 666717336, 659535466, 652430958, 645402981, 638450708,
    631573326, 624770026, 618040012, 611382493, 604796689, 598281827, 591837143, 585461881, 579155293, 572916640,
    566745190, 560640218, 554601009, 548626854, 542717053, 536870912 };
static inline int32_t nr_exp2n(int32_t x16)
{
    if (x16 <= 0) return 1 << 30;
    if (x16 >= 31 << 16) return 0;
    const int k = x16 >> 16, i = (x16 >> 10) & 63, fr = x16 & 1023;
    const int32_t a = nr_exp2n_tab[i], b = nr_exp2n_tab[i + 1];
    return (a + ((((b - a) >> 4) * fr) >> 6)) >> k;
}

/* 1 / x for x Q24 >= 1.0 (x <= 2^31), as Q24, within 0.01 % */
static const int32_t nr_recip_tab[65] = {
    1073741824, 1057222719, 1041204193, 1025663832, 1010580540, 995934445, 981706811, 967879954, 954437177,
    941362695, 928641578, 916259690, 904203641, 892460737, 881018933, 869866794, 858993459, 848388602, 838042399,
    827945503, 818089009, 808464432, 799063683, 789879043, 780903145, 772128952, 763549742, 755159085, 746950834,
    738919105, 731058263, 723362913, 715827883, 708448214, 701219150, 694136129, 687194767, 680390859, 673720360,
    667179386, 660764199, 654471207, 648296950, 642238100, 636291451, 630453915, 624722516, 619094385, 613566757,
    608136962, 602802428, 597560667, 592409282, 587345955, 582368447, 577474594, 572662306, 567929560, 563274399,
    558694933, 554189329, 549755814, 545392673, 541098242, 536870912 };
static inline int32_t nr_recip24(int32_t x)
{
    if (x <= 1 << 24) return 1 << 24;
    int e = x >= 1 << 28 ? 4 : 0;                                  /* x = 2^e (1 + m), e 0 .. 7 (no clz call) */
    if (x >> e >= 1 << 26) e += 2;
    if (x >> e >= 1 << 25) e += 1;
    const uint32_t m = ((uint32_t)x << (7 - e)) & 0x7FFFFFFF;      /* the mantissa as Q31 (bit 31 dropped) */
    const int i = (int)(m >> 25), fr = (int)((m >> 15) & 1023);
    const int32_t a = nr_recip_tab[i], b = nr_recip_tab[i + 1];
    return (a + ((((b - a) >> 4) * fr) >> 6)) >> (6 + e);        /* |b - a| < 2^24: 32 bits */
}

/* 1 / x for x Q30 in [2^-10, 1], as Q19 (up to 1024): a pulse's slopes 1 / pw, 1 / (1 - pw), each sample */
static inline int32_t nr_recip19(int32_t x)
{
    if (x < 1 << 20) x = 1 << 20;
    int k = 0;
    while (x < 1 << 29) { x <<= 1; k++; }                          /* x = m 2^-k, m in 0.5 .. 1 */
    const int32_t r = nr_recip24(x >> 5);                          /* 1 / (2 m), Q24 */
    return k >= 4 ? r << (k - 4) : r >> (4 - k);
}

/* floor(sqrt(x)) of a 64-bit value */
static inline uint32_t nr_isqrt64(uint64_t x)
{
    uint64_t r = 0, bit = (uint64_t)1 << 62;
    while (bit > x) bit >>= 2;
    while (bit) {
        if (x >= r + bit) { x -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* tan(pi f) for an increment f (Q32, 2^32 = the sample rate), as Q28; f held below 0.49 */
static inline int32_t nr_tan28(uint32_t f)
{
    if (f > 2104533975u) f = 2104533975u;                          /* 0.49 */
    if (f <= 1073741824u) {                                        /* up to a quarter of the rate: the series */
        const int64_t x = ((int64_t)f * 843314857) >> 32;          /* pi f, Q28 (pi = 843314857 / 2^28) */
        const int64_t x2 = (x * x) >> 28;
        /* tan x = x + x^3/3 + 2x^5/15 + 17x^7/315 + 62x^9/2835 */
        int64_t t = (x2 * 5870546) >> 28;                          /* 62 / 2835 = 0.021869 */
        t = ((t + 14486993) * x2) >> 28;                           /* 17 / 315 = 0.053968 */
        t = ((t + 35791394) * x2) >> 28;                           /* 2 / 15 */
        t = ((t + 89478485) * x2) >> 28;                           /* 1 / 3 */
        return (int32_t)(x + ((t * x) >> 28));
    }
    /* above a quarter of the rate (not used by notes): tan(pi f) = 1 / tan(pi (0.5 - f)) */
    const int32_t c = nr_tan28((1u << 31) - f);
    return (int32_t)(((int64_t)1 << 56) / (c > 1 ? c : 1));
}

/* a MIDI note (Q8, may be negative: each octave below 0 halves) -> increment at 88.2 kHz */
static inline uint32_t nr_note_inc(int32_t n8)
{
    int oct = 0;
    while (n8 < 0) { n8 += 12 * 256; oct++; }
    if (n8 > 133 * 256 - 1) n8 = 133 * 256 - 1;
    const int i = n8 >> 8;
    const uint32_t a = gr_note_inc[i], b = gr_note_inc[i + 1];
    return (a + ((b - a) >> 8) * (uint32_t)(n8 & 255)) >> oct;
}

/* an increment moved by s8 semitones (Q8, either sign): inc x 2^(s / 12), held below 2^31 (once a block) */
static inline uint32_t nr_inc_semis(uint32_t inc, int32_t s8)
{
    const int32_t o = s8 * 64 / 3;                                   /* octaves, Q16 */
    if (o <= 0) return (uint32_t)(((uint64_t)inc * (uint32_t)nr_exp2n(-o)) >> 30);
    const int k = (o >> 16) + 1;
    const uint64_t r = (((uint64_t)inc * (uint32_t)nr_exp2n((k << 16) - o)) >> 30) << k;
    return r > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)r;
}

/* the noise: stmlib's Random (an LCG), one state a voice */
static inline uint32_t nr_rand(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s; }

#endif
