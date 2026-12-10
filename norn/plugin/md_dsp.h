/* Norn's modal resonator: Plaits' modal engine (plaits/dsp/engine/modal_engine.cc with
 * plaits/dsp/physical_modelling/modal_voice.cc and resonator.cc/.h; Emilie Gillet, MIT; see NOTICE) in integers for
 * the OP-1. OUT (md_render), the strike (Plaits with TRIG patched): each note strikes 24 resonating modes through a
 * low-pass. Plaits' AUX (md_render_aux) is that strike alone, after its low-pass and before the modes: a knock.
 *   harmonics : the structure: the modes' spacing, from bunched and bell-like through harmonic (a string) to spread
 *               and metallic
 *   timbre    : the brightness: the strike's low-pass and how fast the high modes die
 *   morph     : the damping: a short knock (left) to a long ring (right)
 *
 * Numbers: signals and states Q28; the knob-side maths in md_h (a 15-bit mantissa and a power of two). Changes from
 * Plaits:
 *   1. the modes run at 44.1 kHz, half the voice's rate (Plaits: 47.9 kHz), every frequency kept in hertz, then are
 *      interpolated up; modes above 0.45 of 44.1 kHz (19.8 kHz) are left out (Plaits keeps them, nearly silent, at
 *      its 0.499 cap);
 *   2. each mode is a different filter with the same poles and response as Plaits' (its TPT state-variable band-pass),
 *      one whose decay rests on a single coefficient: Plaits' longest rings need the decay to six figures, which the
 *      TPT form in integers loses (md_modes); and each mode's gain goes in at its input (the same for still knobs);
 *   3. the coefficients are worked out when anything has changed, a quarter of the modes a 64-sample block (all on a
 *      strike; Plaits: every 12 samples), in 15-bit mantissas; the filters sit where Plaits' fast tan puts them
 *      (md_gtab);
 *   4. the strike's impulse goes into the low-pass's states rather than through it (the same, without its huge
 *      value), and the limiter's rates are scaled to 44.1 kHz.
 * The resonator loop (md_modes) is plain C here; on the OP-1 it is md_modes.S, which must give the same bits
 * (test/md_asm_test.c checks it).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef MD_DSP_H
#define MD_DSP_H
#include <stdint.h>
#include "nr_math.h"

#define MD_BLOCK    128                    /* the voice's block at 88.2 kHz */
#define MD_N        64                     /* the modes' block at 44.1 kHz */
#define MD_MODES    24
#define MD_PARTS    4                      /* the modes made a block while the knobs move: a quarter */
#define MD_LIM_ATT  58152939               /* the limiter's attack, 0.05 a sample at 47.9 kHz, at 44.1 kHz (Q30) */
#define MD_LIM_REL  23312                  /* and release, 0.00002 */
#define MD_OUT_GAIN 26214                  /* the limiter's 0.8 (Plaits' out_gain -1: limiter at 1, then 0.8) */
#define MD_AUX_GAIN 26214                  /* Plaits' aux_gain, 0.8 (no limiter) */
#define MD_HLP      1852                   /* Plaits' harmonics smoothing, 0.01 every 12 samples at 47.9 kHz, over
                                            * 64 at 44.1 kHz (Q15) */

/* one mode: its states and coefficients, in the layout md_modes.S reads (24 bytes; see md_modes) */
typedef struct {
    int32_t bp, lp;                        /* the states, Q28 */
    int32_t nd;                            /* -d, 32 bits (d = nd 2^(sv - 32)) */
    int16_t mf, ga, nmf, on;               /* f, g h a and -f (c = m 2^(sv - 16)); on: below the cap */
    int16_t sv, pad;                       /* the shift (left; negative: right) */
} md_mode;

/* md_h: the knob-side maths, a 15-bit mantissa (all the filter keeps) and a power of two: m 2^e, m in [2^14, 2^15)
 * (or 0). A product is one 16 x 16 multiply on the Blackfin; truncated, each operation is within 2^-14. */
typedef struct { int32_t m, e; } md_h;
static inline md_h md_hnorm(int32_t m, int32_t e)
{
    md_h r;
    if (m <= 0) { r.m = 0; r.e = -1000; return r; }
    const int s = __builtin_clrsb(m) - 16;
    if (s >= 0) { r.m = m << s; r.e = e - s; } else { r.m = m >> -s; r.e = e - s; }
    return r;
}
static inline md_h md_hmul(md_h a, md_h b)                 /* a and b not 0 */
{
    const int32_t p = (int32_t)(int16_t)a.m * (int16_t)b.m;  /* [2^28, 2^30) */
    md_h r;
    if (p >= 1 << 29) { r.m = p >> 15; r.e = a.e + b.e + 15; } else { r.m = p >> 14; r.e = a.e + b.e + 14; }
    return r;
}
static inline md_h md_hadd(md_h a, md_h b)                 /* a and b not 0 */
{
    if (a.e < b.e) { const md_h t = a; a = b; b = t; }
    const int d = a.e - b.e;
    int32_t m = a.m + (d < 16 ? b.m >> d : 0);
    md_h r; r.e = a.e;
    if (m >= 1 << 15) { m >>= 1; r.e++; }
    r.m = m;
    return r;
}
static inline int md_hlt(md_h a, md_h b) { return a.e < b.e || (a.e == b.e && a.m < b.m); }
static inline int32_t md_hfix(md_h a, int q)               /* a as an integer of q fractional bits */
{
    const int s = a.e + q;
    if (!a.m || s <= -31) return 0;
    return s >= 0 ? a.m << s : a.m >> -s;
}
/* 2^(y / 65536) */
static inline md_h md_hexp2(int32_t y16)
{
    const int32_t c = (y16 + 0xFFFF) >> 16;                /* ceil */
    return md_hnorm(nr_exp2n((c << 16) - y16), c - 30);
}
/* 1 / a and 1 / sqrt(a): tables over [1, 2) in 64 steps and [1, 4) in 96 (Q16), interpolated */
static const int32_t md_hrecip_tab[65] = {
    65536, 64528, 63550, 62602, 61681, 60787, 59919, 59075, 58254, 57456, 56680, 55924,
    55188, 54471, 53773, 53092, 52429, 51782, 51150, 50534, 49932, 49345, 48771, 48210,
    47663, 47127, 46603, 46091, 45590, 45100, 44620, 44151, 43691, 43240, 42799, 42367,
    41943, 41528, 41121, 40721, 40330, 39946, 39569, 39199, 38836, 38480, 38130, 37787,
    37449, 37118, 36792, 36472, 36158, 35849, 35545, 35246, 34953, 34664, 34380, 34100,
    33825, 33554, 33288, 33026, 32768 };
static const int32_t md_hrsqrt_tab[97] = {
    65536, 64535, 63579, 62664, 61788, 60947, 60140, 59364, 58617, 57898, 57205, 56535,
    55889, 55265, 54661, 54076, 53510, 52961, 52429, 51912, 51411, 50923, 50450, 49989,
    49541, 49104, 48679, 48265, 47861, 47467, 47082, 46707, 46341, 45983, 45633, 45292,
    44957, 44630, 44310, 43997, 43691, 43390, 43096, 42808, 42525, 42248, 41977, 41710,
    41449, 41192, 40940, 40693, 40450, 40211, 39977, 39746, 39520, 39297, 39078, 38863,
    38651, 38443, 38238, 38036, 37837, 37642, 37449, 37260, 37073, 36889, 36708, 36529,
    36353, 36179, 36008, 35840, 35673, 35509, 35347, 35188, 35030, 34875, 34722, 34571,
    34421, 34274, 34128, 33985, 33843, 33703, 33564, 33427, 33292, 33159, 33027, 32897,
    32768 };
static inline md_h md_hrecip(md_h a)
{
    const int32_t i = (a.m >> 8) - 64, fr = a.m & 255;
    const int32_t r = md_hrecip_tab[i] - (((md_hrecip_tab[i] - md_hrecip_tab[i + 1]) * fr) >> 8);
    return md_hnorm(r, -30 - a.e);
}
static inline md_h md_hrsqrt(md_h a)
{
    int32_t x = a.m, t = a.e + 14;                         /* a = (x / 2^14) 2^t */
    if (t & 1) { x <<= 1; t -= 1; }                        /* x / 2^14 in [1, 4), t even */
    const int32_t i = (x - (1 << 14)) >> 9, fr = (x >> 1) & 255;
    const int32_t r = md_hrsqrt_tab[i] - (((md_hrsqrt_tab[i] - md_hrsqrt_tab[i + 1]) * fr) >> 8);
    return md_hnorm(r, -16 - t / 2);
}

/* Plaits' lut_stiffness (Q24) and the modes' amplitudes (resonator.cc's approximate cosine at 0.015, x 0.25, Q30) */
static const int32_t md_stiffness[65] = {
    -1048576, -983040, -917504, -851968, -786432, -720896, -655360, -589824, -524288, -458752, -393216, -327680,
    -262144, -196608, -131072, -65536, 0, 0, 0, 0, 16938, 40535, 67147, 97158, 131003, 169172, 212218, 260762,
    315508, 377248, 446875, 525398, 613951, 713818, 826443, 953456, 1096695, 1258232, 1440407, 1645855, 1877549,
    2138843, 2433517, 2765837, 3140610, 3563262, 4039909, 4577448, 5183658, 5867313, 6638307, 7507796, 8488364,
    9594201, 10841311, 12247741, 13833846, 15622578, 16777848, 16871825, 17582612, 19864067, 24446104, 33554432,
    33554432 };
static const int32_t md_amp[MD_MODES] = {
    268435456, 267952256, 266506160, 264107552, 260773744, 256528704, 251403024, 245433600, 238663392, 231141184,
    222921104, 214062368, 204628720, 194688128, 184312128, 173575456, 162555392, 151331280, 139983968, 128595128,
    117246768, 106020608, 94997472, 84256728 };

/* Where Plaits puts a filter: its fast tan (stmlib OnePole::tan<FREQUENCY_FAST>) gives tan_fast(pi f) for f in its
 * units (hz / 47872.34), which an exact tan at 44.1 kHz gives at fo = atan(tan_fast(pi f)) / pi x 47872.34 / 44100.
 * md_gtab holds tan(pi fo) / f, for f = 0 .. 0.5 in steps of 1/512 (Q26), held from MD_FCAP up: f there has fo at
 * 0.45 of 44.1 kHz, the modes' cap. */
#define MD_FCAP 496661620                  /* 0.4626, Q30 */
static const int32_t md_gtab[257] = {
    228863127, 228866448, 228876413, 228893025, 228916288, 228946209, 228982795, 229026057, 229076006,
    229132656, 229196023, 229266123, 229342977, 229426604, 229517027, 229614272, 229718365, 229829333,
    229947208, 230072021, 230203806, 230342599, 230488438, 230641362, 230801414, 230968635, 231143072,
    231324771, 231513783, 231710158, 231913950, 232125213, 232344004, 232570384, 232804412, 233046153,
    233295670, 233553032, 233818309, 234091570, 234372890, 234662345, 234960012, 235265971, 235580305,
    235903097, 236234435, 236574406, 236923103, 237280619, 237647048, 238022490, 238407044, 238800814,
    239203904, 239616421, 240038477, 240470183, 240911654, 241363009, 241824367, 242295851, 242777586,
    243269701, 243772326, 244285596, 244809646, 245344616, 245890647, 246447886, 247016479, 247596579,
    248188338, 248791914, 249407468, 250035162, 250675165, 251327644, 251992775, 252670734, 253361701,
    254065860, 254783398, 255514506, 256259380, 257018218, 257791221, 258578598, 259380557, 260197314,
    261029086, 261876098, 262738575, 263616750, 264510859, 265421142, 266347845, 267291218, 268251516,
    269228999, 270223932, 271236586, 272267236, 273316164, 274383655, 275470003, 276575506, 277700468,
    278845199, 280010016, 281195241, 282401205, 283628242, 284876697, 286146919, 287439266, 288754101,
    290091798, 291452736, 292837304, 294245896, 295678918, 297136783, 298619913, 300128738, 301663699,
    303225245, 304813837, 306429944, 308074045, 309746633, 311448207, 313179283, 314940382, 316732044,
    318554815, 320409257, 322295945, 324215467, 326168423, 328155429, 330177116, 332234130, 334327130,
    336456793, 338623814, 340828902, 343072786, 345356210, 347679941, 350044763, 352451478, 354900912,
    357393910, 359931341, 362514095, 365143085, 367819250, 370543553, 373316983, 376140557, 379015318,
    381942340, 384922723, 387957603, 391048144, 394195545, 397401038, 400665892, 403991412, 407378943,
    410829867, 414345609, 417927637, 421577463, 425296646, 429086792, 432949557, 436886650, 440899834,
    444990928, 449161808, 453414412, 457750744, 462172871, 466682930, 471283129, 475975753, 480763164,
    485647805, 490632206, 495718986, 500910855, 506210622, 511621197, 517145598, 522786953, 528548507,
    534433627, 540445809, 546588683, 552866019, 559281735, 565839905, 572544767, 579400728, 586412376,
    593584489, 600922044, 608430229, 616114451, 623980353, 632033822, 640281006, 648728326, 657382495,
    666250530, 675339772, 684657908, 694212984, 704013437, 714068107, 724386271, 734977667, 745852521,
    757021582, 768496153, 780288127, 792410031, 804875060, 817697133, 830890933, 844471967, 858456624,
    872862235, 887707146, 903010791, 916023556, 916023556, 916023556, 916023556, 916023556, 916023556,
    916023556, 916023556, 916023556, 916023556, 916023556, 916023556, 916023556, 916023556, 916023556,
    916023556, 916023556, 916023556, 916023556, 916023556 };
static inline md_h md_hg(md_h f)
{
    const int32_t x = md_hfix(f, 24);                      /* f x 512, Q15 */
    const int i = x >> 15, fr = (x >> 7) & 255;
    const int32_t w = md_gtab[i] + (((md_gtab[i + 1] - md_gtab[i]) >> 8) * fr);
    return md_hmul(f, md_hnorm(w, -26));
}

typedef struct {
    md_mode mode[MD_MODES];
    int32_t ls1, ls2, lrg, lg, lh;         /* the strike's low-pass: states and coefficients, Q28 */
    int32_t xlast;                         /* its last sample, for x[n] + x[n-1] */
    int32_t ia1, ia2, iy;                  /* a strike's impulse into that low-pass's states and first sample */
    int32_t hlp;                           /* the smoothed harmonics (structure), Q15 << 8 */
    int32_t peak, last;                    /* the limiter (Q24); the last sample at 44.1 kHz (Q15 << 8) */
    uint32_t kinc; int32_t kh, kt, km;     /* the inputs the coefficients were made from */
    uint8_t trig, start, exc, made;
    uint8_t pend, part;                    /* the quarters of the modes still to make (bits 0 .. 3); the next */
} md_voice;

typedef struct { int32_t h, t, m; uint32_t inc; } md_knobs;

static inline void md_voice_note(md_voice *v) { v->trig = 1; }

static inline void md_knobs_make(md_knobs *k, int32_t harm, int32_t timbre, int32_t morph, uint32_t inc0)
{
    k->h = nr_clamp(harm, 0, 32767); k->t = nr_clamp(timbre, 0, 32767); k->m = nr_clamp(morph, 0, 32767);
    k->inc = inc0;
}

/* 1 - 2 x Q30 helpers: x (1 - x) etc. are done in Q30 integers */
static inline int32_t md_q30(int32_t a, int32_t b) { return nr_mulhi(a, b) << 2; }

/* mode i's coefficients, for its frequency f (Plaits' units) and q */
static inline void md_make_mode(md_mode *m, int i, md_h f, md_h q)
{
    const md_h hone = { 1 << 14, -14 }, hfcap = { MD_FCAP >> 14, -16 };
    if (!md_hlt(f, hfcap)) {                                                            /* above the cap: out */
        if (m->on) { m->on = 0; m->bp = m->lp = 0; }
    } else {
        const int32_t att = (1 << 30) - 2 * md_hfix(f, 30);                             /* 1 - 2 f, Q30 */
        const md_h r = md_hrecip(md_hadd(hone, md_hmul(f, q)));                         /* 1 / (1 + f q) */
        const md_h g = md_hg(f), g2 = { g.m, g.e + 1 };                                 /* tan(pi fo), 2 g */
        const md_h den = md_hadd(hone, md_hmul(g, md_hadd(r, g)));                      /* 1 + r g + g^2 */
        const md_h h = md_hrecip(den);
        /* Plaits' TPT band-pass has poles of radius^2 1 - d and the response g h (1 - z^-2) / den; md_modes'
         * filter, with f and d below and its input x[n] + x[n-1] times g h a, has the same (see md_modes) */
        const md_h f2 = md_hmul(g2, md_hrsqrt(den));                                    /* 2 g sqrt(h) */
        const md_h d2 = md_hmul(md_hmul(g2, r), h);                                     /* 2 g r h */
        const md_h ga = md_hmul(md_hmul(md_hmul(g, h), md_hnorm(md_amp[i], -30)), md_hnorm(att > 1 ? att : 1, -30));
        /* f = mf 2^(sv - 16); d = nd 2^(sv - 32), nd 32 bits; g h a = ga 2^(sv - 16) (d, g h a <= f) */
        const int sv = f2.e + 16, sd = 16 - (f2.e - d2.e), dga = f2.e - ga.e;
        m->mf = (int16_t)f2.m; m->nmf = (int16_t)-f2.m;
        m->nd = -(sd > 16 ? 0x7FFFFFFF : sd >= 0 ? d2.m << sd : sd > -31 ? d2.m >> -sd : 0);
        m->ga = (int16_t)(dga < 0 ? 32767 : dga < 16 ? ga.m >> dga : 0);
        m->sv = (int16_t)sv;
        m->on = 1;
    }
}

/* the coefficients: Plaits' ModalVoice and Resonator, for structure s, brightness b and damping d (Q15) and the note
 * (an increment at 88.2 kHz); the modes' for a quarter of them (which 0 .. 3: modes 4 k + which), all (4) or none
 * (-1: AUX plays no modes), the strike's always */
static void md_make(md_voice *v, uint32_t inc, int32_t s15, int32_t b15, int32_t d15, int which)
{
    /* the accent (0.8, Plaits with LEVEL unpatched) lifts brightness and damping a fifth of the way to 1 */
    const int32_t b = (b15 << 15) + (32768 - b15) * 6554, d = (d15 << 15) + (32768 - d15) * 6554;     /* Q30 */
    /* f0 in Plaits' units: hz / 47872.34 = inc x 88200 / 47872.34 / 2^32 */
    const md_h f0 = md_hmul(md_hnorm((int32_t)(inc >> 1) | 1, -31), md_hnorm(989130977, -29));   /* 1.8424 */
    /* the stiffness and the stretch of the third harmonic (NthHarmonicCompensation(3, s)) */
    const int32_t sx = s15 << 6, si = sx >> 15, sf = sx & 32767;                           /* x 64 */
    const int32_t st0 = md_stiffness[si] + (nr_mulhi(md_stiffness[si + 1] - md_stiffness[si], sf << 16) << 1);
    const int32_t k93 = 998579896, k98 = 1052266988;                                       /* 0.93, 0.98 Q30 */
    int32_t st = st0, stretch = 1 << 24;
    const int32_t c3 = (1 << 24) + st0 + md_q30(st0, st0 < 0 ? k93 : k98);
    const md_h fc = md_hmul(f0, md_hrecip(md_hnorm(c3 > (1 << 20) ? c3 : 1 << 20, -24)));
    /* q: 500 x 2^(damping x 79.7 / 12 x 2), x q_loss a mode */
    md_h q = md_hmul(md_hnorm(500, 0), md_hexp2(nr_mulhi(d, 3482152)));                  /* 13.2833 Q16, x 4 */
    int32_t br = md_q30(md_q30(b, (1 << 30) - md_q30(s15 << 15, 322122547)), (1 << 30) - md_q30(d, 322122547));
    const int32_t ql30 = md_q30(br - md_q30(br, br) + br, 912680550) + 161061274;          /* b (2 - b) 0.85 + 0.15 */
    const md_h ql = md_hnorm(ql30, -30);
    for (int i = 0; i < MD_MODES; i++) {
        if (which < 0) break;
        if (which == MD_PARTS || (i & (MD_PARTS - 1)) == which) {
            const md_h f = md_hmul(md_hmul(fc, md_hnorm(i + 1, 0)), md_hnorm(stretch > 0 ? stretch : 1, -24));
            md_make_mode(&v->mode[i], i, f, q);
        }
        stretch += st;
        st = md_q30(st, st < 0 ? k93 : k98);
        q = md_hmul(q, ql);
    }
    /* the strike: a low-pass at 2 f0 x 2^((b (2 - b) - 0.5) 60 / 12), q 1.5 (Plaits' ModalVoice with TRIG patched) */
    const md_h one = { 1 << 14, -14 }, cap = { 32702, -16 }, fcap = { MD_FCAP >> 14, -16 };   /* 0.499, 0.4626 */
    const int32_t bb = b - md_q30(b, b) + b - (1 << 29);                                    /* b (2 - b) - 0.5, Q30 */
    md_h cut = md_hmul(md_hnorm(f0.m, f0.e + 1), md_hexp2((bb >> 14) * 5));                 /* 5 octaves */
    if (!md_hlt(cut, cap)) cut = cap;
    const md_h lg = md_hg(md_hlt(cut, fcap) ? cut : fcap);
    const md_h lrg = md_hadd(md_hnorm(715827883, -30), lg);                                 /* 1 / q + g */
    const md_h lh = md_hrecip(md_hadd(one, md_hmul(lg, lrg)));
    v->lg = md_hfix(lg, 28); v->lrg = md_hfix(lrg, 28); v->lh = md_hfix(lh, 28);
    /* the impulse: (0.12 + 0.08 x 0.8)(1 - d / 2) 2^(cut^2 x 2) / cut, x 44100 / 47872.34 (the same area at our rate),
     * put into the states as the low-pass's first sample would: s1 += 2 g h A, s2 += 2 g^2 h A, out += g^2 h A */
    const int32_t c30 = md_hfix(cut, 30);
    const md_h amp = md_hmul(md_hnorm((1 << 30) - (d >> 1), -30), md_hnorm(197568495, -30)); /* 0.184 */
    const md_h A = md_hmul(md_hmul(amp, md_hexp2(md_q30(c30, c30) >> 13)),
                           md_hmul(md_hrecip(cut), md_hnorm(989130977, -30)));              /* x 0.9212 */
    const md_h gha = md_hmul(md_hmul(lg, lh), A);
    v->ia1 = md_hfix(gha, 29);                                                              /* 2 g h A, Q28 */
    v->iy = md_hfix(md_hmul(gha, lg), 28);
    v->ia2 = v->iy << 1;
}

/* The resonators: n samples of every mode that is on, each sample's bp summed into acc (Q28); xx the input as x[n] +
 * x[n-1] (Q28, or none). Per mode (bp first, then lp from the new bp: two shears, so the radius of the poles is
 * sqrt(1 - d) whatever f's rounding):
 *   v = (lp (-f) + xx ga) >> 16 + (bp (-d)) >> 32, shifted by sv;  bp += v;  acc += bp
 *   w = (bp f) >> 16, shifted by sv;  lp += w
 * as the Blackfin's two 40-bit accumulators make it: each 32 x 16 product exact, bp x d (32 bits) without its low x
 * low part, the sum, the shift and every add saturated to 32 bits (very low notes struck every few milliseconds pile
 * up past them; they clip rather than wrap). md_modes.S does exactly this on the OP-1. Its response, x to bp, is
 * g h a (1 - z^-2) / (1 + (d - 2 + f^2) z^-1 + (1 - d) z^-2): with md_make's f = 2 g sqrt(h) and d = 2 g r h, that is
 * Plaits' TPT band-pass, g h (1 - z^-2) / (1 + h (2 g^2 - 2) z^-1 + h (1 - r g + g^2) z^-2), times a. */
static inline int32_t md_sat(int64_t x)
{
    return x > 0x7FFFFFFF ? 0x7FFFFFFF : x < -0x7FFFFFFF - 1 ? -0x7FFFFFFF - 1 : (int32_t)x;
}
static inline int32_t md_ash(int32_t x, int s) { return s >= 0 ? md_sat((int64_t)x << s) : x >> -s; }
static void md_modes_c(md_mode *md, const int32_t *xx, int32_t *acc, int n)
{
    for (int i = 0; i < MD_MODES; i++) {
        md_mode *m = &md[i];
        if (!m->on) continue;
        int32_t bp = m->bp, lp = m->lp;
        const int32_t dh = m->nd >> 16, dl = m->nd & 0xFFFF;
        for (int j = 0; j < n; j++) {
            const int32_t bh = bp >> 16, bl = bp & 0xFFFF;
            int64_t a = (int64_t)lp * m->nmf + (int64_t)bh * dh * 65536 + (int64_t)bl * dh + (int64_t)bh * dl;
            if (xx) a += (int64_t)xx[j] * m->ga;
            bp = md_sat((int64_t)bp + md_ash(md_sat(a >> 16), m->sv));
            acc[j] = md_sat((int64_t)acc[j] + bp);
            lp = md_sat((int64_t)lp + md_ash(md_sat(((int64_t)bp * m->mf) >> 16), m->sv));
        }
        m->bp = bp; m->lp = lp;
    }
}
#if defined(__bfin__) && !defined(MD_C_ONLY)
void md_modes(md_mode *md, const int32_t *in, int32_t *acc, int n);                   /* md_modes.S */
#else
#define md_modes md_modes_c
#endif

/* the strike's low-pass, MD_N samples at 44.1 kHz (Q28): in = x[n] + x[n-1] for the modes, raw = x[n] (either may be
 * 0); written only while it sounds (v->exc) */
static inline __attribute__((always_inline)) void md_strike(md_voice *v, int strike, int32_t *in, int32_t *raw)
{
    if (strike) v->exc = 1;
    if (v->exc) {
        int32_t s1 = v->ls1, s2 = v->ls2;
        const int32_t g = v->lg, rg = v->lrg, h = v->lh;
        for (int j = 0; j < MD_N; j++) {
            const int32_t hp = nr_mul28(-nr_mul28(rg, s1) - s2, h);
            const int32_t gh = nr_mul28(g, hp), bp = gh + s1;
            s1 = gh + bp;
            const int32_t gb = nr_mul28(g, bp), lp = gb + s2;
            s2 = gb + lp;
            int32_t x = lp;
            if (strike && j == 0) { x += v->iy; s1 += v->ia1; s2 += v->ia2; }
            if (in) in[j] = x + v->xlast;                                                   /* x[n] + x[n-1] */
            if (raw) raw[j] = x;
            v->xlast = x;
        }
        const int32_t a1 = s1 < 0 ? -s1 : s1, a2 = s2 < 0 ? -s2 : s2;
        if (!strike && a1 < 1 << 12 && a2 < 1 << 12) {             /* -96 dB (rounding parks them near 0) */
            v->exc = 0; s1 = s2 = 0; v->xlast = 0;
        }
        v->ls1 = s1; v->ls2 = s2;
    }
}

/* n = MD_BLOCK samples at 88.2 kHz, gain Q15 (out_gain applied too) */
static inline void md_render(md_voice *v, const md_knobs *k, int n, int32_t gain, int16_t *out)
{
    (void)n;
    if (!v->start) { v->start = 1; v->hlp = k->h << 8; v->peak = 1 << 23; }
    v->hlp += nr_mulhi((k->h << 8) - v->hlp, MD_HLP << 17);
    const int32_t hs = v->hlp >> 8;
    const int strike = v->trig;
    v->trig = 0;
    /* the coefficients when an input changes: a quarter of the modes a block (each within 2.9 ms; all of them would
     * cost a third of the voice), all of them on a strike */
    if (!v->made || k->inc != v->kinc || hs != v->kh || k->t != v->kt || k->m != v->km) {
        v->kinc = k->inc; v->kh = hs; v->kt = k->t; v->km = k->m;
        v->pend = (1 << MD_PARTS) - 1;
    }
    if (v->pend) {
        int w = MD_PARTS;
        if (v->made && !strike) {
            w = v->part;
            while (!((v->pend >> w) & 1)) w = (w + 1) & (MD_PARTS - 1);
            v->part = (uint8_t)((w + 1) & (MD_PARTS - 1));
        }
        md_make(v, v->kinc, v->kh, v->kt, v->km, w);
        v->pend = w == MD_PARTS ? 0 : (uint8_t)(v->pend & ~(1 << w));
        v->made = 1;
    }
    /* the strike's low-pass */
    int32_t in[MD_N], acc[MD_N];
    md_strike(v, strike, in, 0);
    for (int j = 0; j < MD_N; j++) acc[j] = 0;
    md_modes(v->mode, v->exc || strike ? in : 0, acc, MD_N);
    /* the limiter at 44.1 kHz (peak above 1: the gain 1 / peak, with out_gain and the volume), then up to 88.2 kHz
     * by halfway points. gq: that gain, Q16 of og / peak; p: the sample, Q15 << 8 */
    const int32_t og = (gain * MD_OUT_GAIN) >> 15;
    int32_t peak = v->peak, last = v->last;
    for (int j = 0; j < MD_N; j++) {
        const int32_t y = acc[j] >> 4;                                                      /* Q24 */
        const int32_t a = y < 0 ? -y : y, e = a - peak;
        peak += nr_mulhi(e, e > 0 ? MD_LIM_ATT << 2 : MD_LIM_REL << 2);
        int32_t gq = og << 16;
        if (peak > 1 << 24) {                                                               /* peak = X 2^(6 - s) */
            const int s = __builtin_clrsb(peak), x = peak << s;                             /* X in [1, 2), Q30 */
            const int32_t i = (x >> 24) - 64, fr = (x >> 16) & 255;
            const int32_t r = md_hrecip_tab[i] - (((md_hrecip_tab[i] - md_hrecip_tab[i + 1]) * fr) >> 8);
            gq = (og * r) >> (6 - s);
        }
        const int32_t p = nr_mulhi(y, gq);
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->peak = peak; v->last = last;
}

/* Plaits' AUX: the strike after its low-pass, without the modes (aux_gain applied; no limiter: clipped at full scale
 * after the gain, as Plaits' output is). The strike's coefficients are made when the note, brightness or damping
 * change. */
static inline void md_render_aux(md_voice *v, const md_knobs *k, int n, int32_t gain, int16_t *out)
{
    (void)n;
    const int strike = v->trig;
    v->trig = 0;
    v->start = 1;
    if (!v->made || k->inc != v->kinc || k->t != v->kt || k->m != v->km) {
        v->kinc = k->inc; v->kh = k->h; v->kt = k->t; v->km = k->m;
        md_make(v, v->kinc, v->kh, v->kt, v->km, -1);
        v->made = 1;
    }
    int32_t raw[MD_N];
    const int sounding = v->exc || strike;
    md_strike(v, strike, 0, raw);
    const int32_t gq = ((gain * MD_AUX_GAIN) >> 15) << 16;
    int32_t last = v->last;
    for (int j = 0; j < MD_N; j++) {
        /* Q24, held to +-1.25: x 0.8 is full scale */
        const int32_t y = sounding ? nr_clamp(raw[j] >> 4, -(5 << 22), 5 << 22) : 0;
        const int32_t p = nr_mulhi(y, gq);                                                  /* Q15 << 8 */
        out[2 * j] = (int16_t)nr_clamp((last + p) >> 9, -32768, 32767);
        out[2 * j + 1] = (int16_t)nr_clamp(p >> 8, -32768, 32767);
        last = p;
    }
    v->last = last;
}
#endif
