/* Host test of blendprobe's pure parts (bp_dsp.h): the fixed-point FFT against a double DFT (forward and inverse,
 * full-scale noise and sines, no overflow), the recording length from peak buckets, the checksum, the clock maths.
 *   gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/host_test.c -lm -o /tmp/bp_test && /tmp/bp_test
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "bp_dsp.h"

static int16_t sine[8192];
static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); failures++; } }

/* the fixed FFT against the exact DFT / N; returns the worst error in output units */
static double fft_error(const int32_t *in_re, const int32_t *in_im, int inverse)
{
    int32_t re[BP_N], im[BP_N];
    for (int i = 0; i < BP_N; i++) { re[i] = in_re[i]; im[i] = in_im[i]; }
    bp_fft(re, im, sine, inverse);
    double worst = 0;
    for (int k = 0; k < BP_N; k++) {
        double sr = 0, si = 0;
        for (int n = 0; n < BP_N; n++) {
            double a = (inverse ? 2 : -2) * M_PI * k * n / BP_N;
            sr += in_re[n] * cos(a) - in_im[n] * sin(a);
            si += in_re[n] * sin(a) + in_im[n] * cos(a);
        }
        sr /= BP_N; si /= BP_N;
        double e = fmax(fabs(sr - re[k]), fabs(si - im[k]));
        if (e > worst) worst = e;
    }
    return worst;
}

int main(void)
{
    for (int k = 0; k < 8192; k++) sine[k] = (int16_t)lrint(32767 * sin(2 * M_PI * k / 8192));

    int32_t re[BP_N], im[BP_N];
    double e;
    /* a full-scale real sine on bin 5: magnitude N/2 * A / N = A/2 at bins 5 and N-5 */
    for (int i = 0; i < BP_N; i++) { re[i] = sine[(i * 5 * 16) & 8191]; im[i] = 0; }
    e = fft_error(re, im, 0);
    printf("sine bin 5: worst error %.2f\n", e);
    check(e < 6, "fft: full-scale sine within 6 LSB of the DFT");
    { int32_t r2[BP_N], i2[BP_N]; for (int i = 0; i < BP_N; i++) { r2[i] = re[i]; i2[i] = 0; }
      bp_fft(r2, i2, sine, 0);
      check(abs(i2[5] + 16383) < 8 && abs(i2[BP_N - 5] - 16383) < 8, "fft: sine lands on bins 5 and N-5 at A/2"); }

    /* full-scale complex noise (the worst magnitude the header allows), forward and inverse */
    srand(12345);
    for (int t = 0; t < 4; t++) {
        for (int i = 0; i < BP_N; i++) { re[i] = rand() % 65535 - 32767; im[i] = rand() % 65535 - 32767; }
        e = fft_error(re, im, t & 1);
        printf("noise %s: worst error %.2f\n", t & 1 ? "inverse" : "forward", e);
        check(e < 6, "fft: full-scale complex noise within 6 LSB of the DFT");
    }
    /* a full-scale impulse and DC: the extremes of growth */
    for (int i = 0; i < BP_N; i++) { re[i] = 32767; im[i] = 32767; }
    e = fft_error(re, im, 0); printf("dc: worst error %.2f\n", e); check(e < 6, "fft: full-scale dc");
    for (int i = 0; i < BP_N; i++) { re[i] = i ? 0 : -32767; im[i] = 0; }
    e = fft_error(re, im, 0); printf("impulse: worst error %.2f\n", e); check(e < 6, "fft: impulse");

    /* recording length: the end of the last bucket above 96 */
    static int16_t pk[2067];
    check(bp_recorded(pk, 2067, 264600) == 0, "recorded: silence is 0");
    pk[516] = 97;
    check(bp_recorded(pk, 2067, 264600) == 517 * 256, "recorded: bucket 516 ends at 132352");
    pk[2066] = 30000;
    check(bp_recorded(pk, 2067, 264600) == 264600, "recorded: capped at the sampler's 6 s");
    pk[2066] = 96;
    check(bp_recorded(pk, 2067, 264600) == 517 * 256, "recorded: 96 counts as silence");

    /* checksum: stable, and a change at a sampled place changes it */
    static int16_t d[132300];
    for (int i = 0; i < 132300; i++) d[i] = (int16_t)(sine[(i * 7) & 8191] / 3);
    uint32_t c1 = bp_checksum(d, 132300), c2 = bp_checksum(d, 132300);
    d[1600] ^= 1;
    uint32_t c3 = bp_checksum(d, 132300);
    printf("checksum %04x, after a change %04x\n", c1, c3);
    check(c1 == c2 && c1 != c3 && c1 <= 0xFFFF, "checksum: stable, sensitive, 16 bits");

    /* the clock: 400 MHz spaces one voice's calls 400e6 / 689.0625 = 580499 cycles apart */
    check(bp_mhz10(580499) == 3999 || bp_mhz10(580499) == 4000, "mhz: 400 MHz from its call spacing");
    check(bp_mhz10(1499999) < 10340, "mhz: the largest accepted spacing fits 32 bits");
    printf("400 MHz spacing -> %u tenths; 384 MHz -> %u\n", bp_mhz10(580499), bp_mhz10(557272));

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
