/* Norn's chiptune model against Plaits itself (in the manner of ref_compare2.cc). Three parts:
 *   1. the chords: ct_tables.h against Plaits' ChordBank (sorted ratios, how many notes the arpeggiator walks);
 *   2. the arpeggiator: ct_arp_clock against Plaits' Arpeggiator, step for step, every pattern and chord size (the
 *      random pattern too: both draw from the same generator, seeded alike);
 *   3. the sound, by third-octave band levels (25 Hz .. 10 kHz, Welch-averaged spectra) and loudness: Plaits' own
 *      engine (float, 47,872 Hz) with TRIG patched and a trigger for each of eight notes a quarter second long, and
 *      Norn's port (88.2 kHz) with a note-on for each, at the same key, chord, pattern and shape. OUT, or with "aux"
 *      first, the triangle.
 *   MI="/mnt/d/src/github/music production/eurorack"
 *   g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/ct_ref.cc "$MI"/plaits/dsp/engine2/chiptune_engine.cc \
 *       "$MI"/plaits/dsp/chords/chord_bank.cc "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc \
 *       "$MI"/stmlib/utils/random.cc -o /tmp/norn_ct_ref
 *   /tmp/norn_ct_ref            every setting;   /tmp/norn_ct_ref 60 10 1 0.5   one (key, chord, pattern, morph), band by band
 *   /tmp/norn_ct_ref aux        the same for AUX
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plaits/dsp/engine2/chiptune_engine.h"
#include "stmlib/utils/random.h"
#include "ct_dsp.h"

static const double REF_RATE = 47872.34, PORT_RATE = 88200.0;
static const int NOTES = 8;
static const double NOTE_S = 0.25;
static int failures, verbose, aux_mode;
static float ref_buf[48000 * 3], port_buf[88200 * 3];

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

#define NB 27                                         /* third-octave bands from 25 Hz to 10 kHz */
#define B0 25.0
static double band_lo(int b) { return B0 * pow(2.0, (b - 0.5) / 3.0); }

static void bands(const float *x, int n, double rate, double *out)
{
    const int nf = rate > 60000 ? 16384 : 8192;       /* about 5.6 Hz a bin; windows of 0.19 s over quarter-second notes */
    static double re[16384], im[16384], acc[8193];
    memset(acc, 0, sizeof acc);
    int frames = 0;
    double wsum = 0;
    for (int i = 0; i < nf; i++) { const double w = 0.5 - 0.5 * cos(2 * M_PI * i / nf); wsum += w * w; }
    for (int s = 0; s + nf <= n; s += nf / 4, frames++) {
        for (int i = 0; i < nf; i++) { re[i] = x[s + i] * (0.5 - 0.5 * cos(2 * M_PI * i / nf)); im[i] = 0; }
        fft(re, im, nf);
        for (int k = 0; k <= nf / 2; k++) acc[k] += re[k] * re[k] + im[k] * im[k];
    }
    for (int b = 0; b < NB; b++) out[b] = 0;
    for (int k = 1; k < nf / 2; k++) {
        const double hz = k * rate / nf;
        for (int b = 0; b < NB; b++)
            if (hz >= band_lo(b) && hz < band_lo(b + 1)) { out[b] += 2 * acc[k] / (frames * wsum * nf); break; }
    }
}

static float knob_chord(int c) { return (float)((c + 0.5) / 11.22); }
static float knob_pattern(int p) { return (float)((p + 0.5) / 12.0); }

/* the eight notes' pitches, and the highest pitch among them (OUT: the square's own, with its sync ratio; AUX: the
 * triangle's step rate), from the port's run */
static double top_hz, played[NOTES];

static int render_ref(double note, int chord, int pattern, float morph, uint32_t seed)
{
    static char mem[4096];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    static plaits::ChiptuneEngine e;
    e.Init(&alloc);
    e.Reset();
    stmlib::Random::Seed(seed);
    plaits::EngineParameters p;
    memset(&p, 0, sizeof p);
    p.note = (float)note; p.harmonics = knob_chord(chord); p.timbre = knob_pattern(pattern); p.morph = morph; p.accent = 0.8f;
    const int per = (int)(REF_RATE * NOTE_S) / 12 * 12, n = per * NOTES;
    float out[12], aux[12];
    bool env = false;
    for (int i = 0; i < n; i += 12) {
        p.trigger = i % per == 0 ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW;   /* TRIG patched: a key */
        e.Render(p, out, aux, 12, &env);
        for (int j = 0; j < 12; j++) ref_buf[i + j] = (aux_mode ? aux[j] : out[j]) * 0.5f;   /* out_gain, aux_gain */
    }
    return n;
}

static int render_port(double note, int chord, int pattern, float morph, uint32_t seed)
{
    const double hz = 440.0 * pow(2.0, (note - 69) / 12);
    const uint32_t inc = (uint32_t)(hz / PORT_RATE * 4294967296.0);
    const int per = (int)(PORT_RATE * NOTE_S) / CT_BLOCK * CT_BLOCK, n = per * NOTES;
    static ct_voice v;
    memset(&v, 0, sizeof v);
    memset(&ct_arp, 0, sizeof ct_arp);
    ct_arp.rng = seed;
    ct_knobs k;
    ct_knobs_make(&k, (int32_t)(knob_chord(chord) * 32768), (int32_t)(knob_pattern(pattern) * 32768), (int32_t)(morph * 32767), inc);
    if (k.chord != chord || k.pattern != pattern) { printf("FAIL: knob read chord %d pattern %d\n", k.chord, k.pattern); failures++; }
    int16_t out[CT_BLOCK];
    top_hz = 0;
    for (int i = 0; i < n; i += CT_BLOCK) {
        const int fresh = i % per == 0;
        if (fresh) ct_voice_note(&v);
        if (aux_mode) ct_render_aux(&v, &k, CT_BLOCK, 32767, out); else ct_render(&v, &k, CT_BLOCK, 32767, out);
        const double f = aux_mode ? hz / 2 * (1 << v.oct) * 32 /* its steps */ : hz * v.ratio / 65536.0 * (1 << v.oct) * (k.mult > 65536 ? k.mult / 65536.0 : 1);
        if (f > top_hz) top_hz = f;
        if (fresh) played[i / per] = aux_mode ? hz / 2 * (1 << v.oct) : hz * v.ratio / 65536.0 * (1 << v.oct);
        for (int j = 0; j < CT_BLOCK; j++) port_buf[i + j] = out[j] / 32767.0f;
    }
    return n;
}

static void compare(double note, int chord, int pattern, float morph)
{
    double a[NB], b[NB];
    const int nr = render_ref(note, chord, pattern, morph, 12345u), np = render_port(note, chord, pattern, morph, 12345u);
    bands(ref_buf, nr, REF_RATE, a);
    bands(port_buf, np, PORT_RATE, b);
    double ta = 0, tb = 0, top = 0;
    for (int i = 0; i < NB; i++) { ta += a[i]; tb += b[i]; if (a[i] > top) top = a[i]; }
    double sq = 0, worst = 0; int nbands = 0, worst_b = 0;
    for (int i = 0; i < NB; i++) {
        if (a[i] < top * 1e-3) continue;              /* within 30 dB of the loudest band: below, Plaits' aliasing */
        int holds = 0;                                /* a band none of the notes has a harmonic in holds only the
                                                       * analysis's skirts and the moments between notes */
        for (int q = 0; q < NOTES; q++) if (floor(band_lo(i + 1) / played[q]) * played[q] >= band_lo(i)) holds = 1;
        if (!holds) continue;
        int edge = 0;                                 /* a strong harmonic within 12 Hz of the band's edge: the two
                                                       * analyses' windows (5.8 and 5.4 Hz a bin) split it differently */
        for (int q = 0; q < NOTES; q++) for (int h = 1; h <= 8; h++)
            if (fabs(h * played[q] - band_lo(i)) < 12 || fabs(h * played[q] - band_lo(i + 1)) < 12) edge = 1;
        if (edge) continue;
        const double d = 10 * log10((b[i] + 1e-20) / (a[i] + 1e-20));
        sq += d * d; nbands++;
        if (fabs(d) > fabs(worst)) { worst = d; worst_b = i; }
        if (verbose) printf("    %6.0f Hz  %7.2f  %7.2f dB  (%+.2f)\n", B0 * pow(2.0, i / 3.0), 10 * log10(a[i] + 1e-20),
                            10 * log10(b[i] + 1e-20), d);
    }
    const double rmsd = nbands ? sqrt(sq / nbands) : 0, loud = 10 * log10((tb + 1e-20) / (ta + 1e-20));
    /* a square whose own pitch (the note's, or the synced one's above it) passes a quarter of Plaits' Nyquist has only
     * a few of its harmonics below Plaits' 24 kHz: the rest fold back into the bands there and not at 88.2 kHz, and
     * above 11,968 Hz Plaits holds the pitch with four samples a cycle. Shown, not scored. AUX the same once the
     * triangle's 32 steps come faster than that (its step rate, 32 x its pitch: where Plaits starts fading them). */
    const int alias = top_hz > (aux_mode ? 24000 : 6000);
    const int bad = !alias && (rmsd > 2.0 || fabs(worst) > 5.0 || fabs(loud) > 2.0);
    printf("%s key %3.0f chord %2d pattern %2d morph %.2f: loudness %+5.2f dB, bands rms %4.2f dB, worst %+5.2f dB at %.0f Hz\n",
           bad ? "FAIL" : alias ? "-   " : "ok  ", note, chord, pattern, morph, loud, rmsd, worst, B0 * pow(2.0, worst_b / 3.0));
    failures += bad;
}

/* part 1: the chord table */
static void chords(void)
{
    static char mem[4096];
    stmlib::BufferAllocator alloc(mem, sizeof mem);
    plaits::ChordBank bank;
    bank.Init(&alloc);
    bank.Reset();
    for (int c = 0; c < plaits::kChordNumChords; c++) {
        for (int pass = 0; pass < 3; pass++) bank.set_chord(knob_chord(c));   /* through its hysteresis */
        bank.Sort();
        if (bank.chord_index() != c) { printf("FAIL: Plaits reads chord %d as %d\n", c, bank.chord_index()); failures++; }
        if (bank.num_notes() != ct_chord_notes[c]) { printf("FAIL: chord %d has %d notes, Plaits %d\n", c, ct_chord_notes[c], bank.num_notes()); failures++; }
        for (int i = 0; i < 4; i++)
            if (fabs(ct_chord_ratio[c][i] / 65536.0 - bank.sorted_ratio(i)) > 2e-5) {
                printf("FAIL: chord %d note %d ratio %.5f, Plaits %.5f\n", c, i, ct_chord_ratio[c][i] / 65536.0, bank.sorted_ratio(i));
                failures++;
            }
    }
    if (CT_CHORDS != plaits::kChordNumChords) { printf("FAIL: %d chords, Plaits %d\n", CT_CHORDS, plaits::kChordNumChords); failures++; }
}

/* part 2: the arpeggiator, 300 steps of each pattern over each chord size, the pattern changed on the way too */
static void arps(void)
{
    for (int n = 1; n <= 4; n++)
        for (int p = 0; p < CT_PATTERNS; p++) {
            plaits::Arpeggiator a;
            a.Init();
            stmlib::Random::Seed(777u + (uint32_t)p);
            memset(&ct_arp, 0, sizeof ct_arp);
            ct_arp.rng = 777u + (uint32_t)p;
            for (int s = 0; s < 300; s++) {
                const int pat = s < 150 ? p : (p * 7 + s / 25) % CT_PATTERNS, nn = s < 200 ? n : 1 + (n + s / 20) % 4;
                a.set_mode(plaits::ArpeggiatorMode(pat / 3));
                a.set_range(1 << (pat % 3));
                a.Clock(nn);
                ct_arp_clock(nn, (pat * 11) >> 5, 1 << (pat - 3 * ((pat * 11) >> 5)));
                if (a.note() != ct_arp.note || a.octave() != ct_arp.oct) {
                    printf("FAIL: %d notes pattern %d step %d: note %d octave %d, Plaits %d %d\n", nn, pat, s, ct_arp.note,
                           ct_arp.oct, a.note(), a.octave());
                    failures++;
                    break;
                }
            }
        }
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "aux")) { aux_mode = 1; argc--; argv++; }
    if (argc == 5) {
        verbose = 1;
        compare(atof(argv[1]), atoi(argv[2]), atoi(argv[3]), (float)atof(argv[4]));
        return failures != 0;
    }
    chords();
    arps();
    printf(failures ? "chords and arpeggiator: %d FAILED\n" : "chords and arpeggiator: identical to Plaits\n", failures);
    const double notes[] = { 36, 48, 60, 72 };
    const int ch[] = { 0, 3, 6, 10 };
    const float m[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    for (double n : notes) for (int c : ch) for (int p = 0; p < CT_PATTERNS; p++) {
        if (aux_mode) compare(n, c, p, 0.5f);
        else for (float o : m) compare(n, c, p, o);
    }
    printf(failures ? "%d FAILED\n" : "all match\n", failures);
    return failures != 0;
}
