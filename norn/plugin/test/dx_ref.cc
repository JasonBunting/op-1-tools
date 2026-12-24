/* Norn's six-operator FM against Plaits itself: Plaits' own engine (float, 47,872 Hz, from the Mutable Instruments
 * checkout; TRIG patched: a trigger's rising edge starts a note, its fall releases it) and Norn's integer port
 * (dx_dsp.h, 88.2 kHz) on the same bank, patch, note, timbre and morph. A key is held 1 s and released for 0.5 s.
 * Scored: the level in eight windows of the 1.5 s (the envelopes: attack, decay, sustain, release) and third-octave
 * band levels (63 Hz .. 16 kHz, Welch-averaged) over the held second. A window is scored where either engine is
 * within 45 dB of the setting's loudest, a band within 30 dB (below that, between the partials, sit Plaits' aliases:
 * it runs at 47.9 kHz, Norn at 88.2, and has fewer); it passes within 2 dB (windows) or 3 dB (bands). Bands above
 * 8 kHz on notes above 500 Hz, where Plaits folds its top sidebands back, are shown, not scored ("~").
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/dx_ref.cc "$MI"/plaits/dsp/engine2/six_op_engine.cc \
 *       "$MI"/plaits/dsp/fm/algorithms.cc "$MI"/plaits/dsp/fm/dx_units.cc "$MI"/plaits/resources.cc \
 *       "$MI"/stmlib/dsp/units.cc "$MI"/stmlib/utils/random.cc -o /tmp/norn_dx_ref
 *   /tmp/norn_dx_ref                       a spread of settings over the three banks, a line each
 *   /tmp/norn_dx_ref 1 12 60 0.5 0.5       one (bank patch note timbre morph), window by window and band by band
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stmlib/utils/buffer_allocator.h"
#include "plaits/dsp/engine2/six_op_engine.h"
#include "plaits/resources.h"
#include "stmlib/dsp/dsp.h"
#include "dx_dsp.h"
#include "fm_tables.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static const double HOLD_S = 1.0, TOTAL_S = 1.5;
static int failures, scored, verbose;
static float ref_buf[48000 * 2], port_buf[88200 * 2];

static void fft(double *re, double *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double a = -2 * M_PI / len, wr = cos(a), wi = sin(a);
        for (int i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                const double ur = re[i + k], ui = im[i + k];
                const double vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                const double t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
    }
}

#define NB 25                                         /* third-octave bands from 63 Hz to 16 kHz */
#define NW 8

/* power per band, Welch: Hann windows, hop half; soft band edges (as ch_ref.cc) */
static void bands(const float *x, int n, double rate, double *out)
{
    const int nf = rate > 60000 ? 16384 : 8192;       /* about 5.6 Hz a bin */
    static double re[16384], im[16384], acc[8193];
    memset(acc, 0, sizeof acc);
    int frames = 0;
    double wsum = 0;
    for (int i = 0; i < nf; i++) { const double w = 0.5 - 0.5 * cos(2 * M_PI * i / nf); wsum += w * w; }
    for (int s = 0; s + nf <= n; s += nf / 2, frames++) {
        for (int i = 0; i < nf; i++) { re[i] = x[s + i] * (0.5 - 0.5 * cos(2 * M_PI * i / nf)); im[i] = 0; }
        fft(re, im, nf);
        for (int k = 0; k <= nf / 2; k++) acc[k] += re[k] * re[k] + im[k] * im[k];
    }
    for (int b = 0; b < NB; b++) out[b] = 0;
    for (int k = 1; k < nf / 2; k++) {
        const double hz = k * rate / nf, pos = 3 * log2(hz / 63.0) + 0.5;
        const int b = (int)floor(pos);
        const double fr = pos - b, p = 2 * acc[k] / (frames * wsum * nf);
        double up = 0, down = 0;
        if (fr > 0.75) { const double c = sin(M_PI * (fr - 0.75)); up = c * c; }
        if (fr < 0.25) { const double c = sin(M_PI * (0.25 - fr)); down = c * c; }
        if (b >= 0 && b < NB) out[b] += p * (1 - up - down);
        if (b + 1 >= 0 && b + 1 < NB) out[b + 1] += p * up;
        if (b - 1 >= 0 && b - 1 < NB) out[b - 1] += p * down;
    }
}

static int render_ref(int bank, int patch, double note, float timbre, float morph)
{
    static char mem[65536];
    memset(mem, 0, sizeof mem);                       /* the engine's staggered-render buffer is not cleared by Init */
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    plaits::SixOpEngine e;
    e.Init(&alloc);
    static const uint8_t *const bank_data[3] = { plaits::syx_bank_0, plaits::syx_bank_1, plaits::syx_bank_2 };
    e.LoadUserData(bank_data[bank]);
    e.Reset();
    plaits::EngineParameters p;
    p.note = (float)note; p.harmonics = (float)((patch + 0.5) / 32.0 / 1.02); p.timbre = timbre; p.morph = morph;
    p.accent = 0.8f;
    const int n = (int)(TOTAL_S * REF_RATE), hold = (int)(HOLD_S * REF_RATE);
    bool env = false;
    for (int i = 0, first = 1; i < n; i += 12, first = 0) {
        float out[12], aux[12];
        p.trigger = i < hold ? (first ? plaits::TRIGGER_RISING_EDGE | plaits::TRIGGER_HIGH : plaits::TRIGGER_HIGH)
                             : plaits::TRIGGER_LOW;
        e.Render(p, out, aux, 12, &env);
        for (int j = 0; j < 12 && i + j < n; j++) ref_buf[i + j] = out[j];
    }
    return n;
}

static int render_port(int bank, int patch, double note, float timbre, float morph)
{
    static dx_voice v;
    memset(&v, 0, sizeof v);
    dx_knobs k;
    const uint32_t inc = (uint32_t)(440.0 * pow(2.0, (note - 69.0) / 12.0) / PORT_RATE * 4294967296.0);
    const int n = (int)(TOTAL_S * PORT_RATE), hold = (int)(HOLD_S * PORT_RATE);
    dx_voice_note(&v);
    for (int i = 0; i < n; i += DX_BLOCK) {
        int16_t out[DX_BLOCK];
        if (i >= hold && v.gate) dx_voice_off(&v);
        dx_knobs_make(&k, bank, (int32_t)((patch + 0.5) / 32.0 / 1.02 * 32767.0), (int32_t)(timbre * 32767.0f),
                      (int32_t)(morph * 32767.0f), inc);
        dx_render(&v, &k, DX_BLOCK, 32767, out, fm_sine_q);
        for (int j = 0; j < DX_BLOCK && i + j < n; j++) port_buf[i + j] = out[j] / 32768.0f;
    }
    return n;
}

static double db(double p) { return 10 * log10(p + 1e-14); }

static void compare(int bank, int patch, double note, float timbre, float morph)
{
    const int nr = render_ref(bank, patch, note, timbre, morph), np = render_port(bank, patch, note, timbre, morph);
    double wr[NW], wp[NW], br[NB], bp[NB];
    for (int w = 0; w < NW; w++) {
        double a = 0, b = 0;
        const int r0 = nr * w / NW, r1 = nr * (w + 1) / NW, p0 = np * w / NW, p1 = np * (w + 1) / NW;
        for (int i = r0; i < r1; i++) a += (double)ref_buf[i] * ref_buf[i];
        for (int i = p0; i < p1; i++) b += (double)port_buf[i] * port_buf[i];
        wr[w] = db(a / (r1 - r0)); wp[w] = db(b / (p1 - p0));
    }
    bands(ref_buf, (int)(HOLD_S * REF_RATE), REF_RATE, br);
    bands(port_buf, (int)(HOLD_S * PORT_RATE), PORT_RATE, bp);
    double wtop = -200, btop = -200;
    for (int w = 0; w < NW; w++) { if (wr[w] > wtop) wtop = wr[w]; if (wp[w] > wtop) wtop = wp[w]; }
    for (int b = 0; b < NB; b++) { br[b] = db(br[b]); bp[b] = db(bp[b]); if (br[b] > btop) btop = br[b]; if (bp[b] > btop) btop = bp[b]; }
    int bad = 0, n = 0;
    double worst_w = 0, worst_b = 0;
    char marks[NW + NB + 2];
    int mk = 0;
    for (int w = 0; w < NW; w++) {
        const double d = wp[w] - wr[w];
        const int use = wr[w] > wtop - 45 || wp[w] > wtop - 45;
        if (use) { n++; if (fabs(d) > fabs(worst_w)) worst_w = d; if (fabs(d) > 2) bad++; }
        marks[mk++] = !use ? '-' : fabs(d) > 2 ? 'X' : '.';
        if (verbose) printf("  window %d (%4.2f s): Plaits %7.1f dB  Norn %7.1f dB  %+5.1f %s\n", w, w * TOTAL_S / NW, wr[w], wp[w], d,
                            !use ? "(quiet)" : fabs(d) > 2 ? "FAIL" : "");
    }
    marks[mk++] = ' ';
    const double f0 = 440.0 * pow(2.0, (note - 69.0) / 12.0);
    for (int b = 0; b < NB; b++) {
        const double hz = 63.0 * pow(2.0, b / 3.0), d = bp[b] - br[b];
        const int use = br[b] > btop - 30 || bp[b] > btop - 30;   /* below that: Plaits' aliases, between the partials */
        const int alias = hz > 8000 && f0 > 500;      /* Plaits folds its top sidebands back here; Norn has room */
        if (use && !alias) { n++; if (fabs(d) > fabs(worst_b)) worst_b = d; if (fabs(d) > 3) bad++; }
        marks[mk++] = !use ? '-' : alias ? '~' : fabs(d) > 3 ? 'X' : '.';
        if (verbose) printf("  band %6.0f Hz: Plaits %7.1f dB  Norn %7.1f dB  %+5.1f %s\n", hz, br[b], bp[b], d,
                            !use ? "(quiet)" : alias ? "(not scored)" : fabs(d) > 3 ? "FAIL" : "");
    }
    marks[mk] = 0;
    scored++;
    if (bad) failures++;
    printf("%-5s bank %d patch %2d %-10s alg %2d fb %d note %3.0f timbre %.2f morph %.2f  worst window %+5.1f band %+5.1f  %s\n",
           bad ? "FAIL" : "match", bank, patch, dx_patch_name[bank][patch], dx_patches[bank][patch].alg + 1,
           dx_patches[bank][patch].fb, note, timbre, morph, worst_w, worst_b, marks);
    (void)n;
}

int main(int argc, char **argv)
{
    if (argc >= 6) {
        verbose = 1;
        compare(atoi(argv[1]), atoi(argv[2]), atof(argv[3]), (float)atof(argv[4]), (float)atof(argv[5]));
        return failures != 0;
    }
    /* a spread: every third patch of each bank at its own note, timbre and morph mostly at the centre */
    static const double notes[5] = { 36, 48, 60, 72, 84 };
    static const float tm[6][2] = { { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.3f, 0.5f }, { 0.7f, 0.5f }, { 0.5f, 0.3f }, { 0.5f, 0.7f } };
    int i = 0;
    for (int b = 0; b < 3; b++)
        for (int p = b; p < 32; p += 3, i++)
            compare(b, p, notes[i % 5], tm[i % 6][0], tm[i % 6][1]);
    printf("%d settings, %d failed\n", scored, failures);
    return failures != 0;
}
