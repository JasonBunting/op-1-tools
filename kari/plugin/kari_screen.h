/* Kári's screen: the live parts of the main graphic (the curls' highlights, the mic marks, the microphone), shared
 * by kari.c and the host preview (test/screen_preview.c). The includer defines KA_LINE(r, x0, y0, x1, y1, w, rgba)
 * (Q10 screen units, w in display px Q10) and Q(v), and includes rc_dsp.h and kari_art.h first.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef KARI_SCREEN_H
#define KARI_SCREEN_H
static const uint8_t ka_horn[4] = { 0x71, 0x9C, 0xFA, 0xFF }, ka_bass[4] = { 0xEF, 0xEF, 0xF1, 0xFF },
                     ka_mic[4] = { 0x00, 0xD9, 0x9B, 0xFF };   /* the art's colours */
/* the point at fraction f (0 .. 65535, outer entry to inner tip) along a curl, Q10 */
static void ka_at(const int16_t (*c)[2], int n, int32_t f, int32_t *x, int32_t *y)
{
    if (f < 0) f = 0;
    if (f > 65535) f = 65535;
    const int32_t at = f * (n - 1), i = at >> 16, t = at & 0xFFFF;
    const int j = i < n - 1 ? i + 1 : i;
    *x = c[i][0] * 16 + (((c[j][0] - c[i][0]) * 16 * (t >> 4)) >> 12);
    *y = c[i][1] * 16 + (((c[j][1] - c[i][1]) * 16 * (t >> 4)) >> 12);
}
static int32_t isqrt(int32_t v) { int32_t r = 0, b = 1 << 30; if (v <= 0) return 0; while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }
static uint8_t mixc(int32_t a, int32_t b, int32_t t) { return (uint8_t)(a + (((b - a) * t) >> 15)); }   /* t Q15 */
/* a curl's highlight: 10.5% of its length centred on the phase, clipped at the ends, in 12 pieces; it fades from the
 * curl's own colour to white over the first and last 7% of a turn */
static void highlight(void *r, const int16_t (*c)[2], int n, uint32_t ph, const uint8_t *base)
{
    const int32_t f = (int32_t)(ph >> 16), a = f - 3441 < 0 ? 0 : f - 3441, b = f + 3441 > 65535 ? 65535 : f + 3441;
    int32_t fade = f < 4588 ? f * 32767 / 4588 : (f > 65535 - 4588 ? (65535 - f) * 32767 / 4588 : 32767);
    const uint8_t col[4] = { mixc(base[0], 255, fade), mixc(base[1], 255, fade), mixc(base[2], 255, fade), 255 };
    int32_t x0, y0, x1, y1;
    ka_at(c, n, a, &x0, &y0);
    for (int k = 1; k <= 12; k++) {
        ka_at(c, n, a + (b - a) * k / 12, &x1, &y1);
        KA_LINE(r, x0, y0, x1, y1, 0x800, col);
        x0 = x1; y0 = y1;
    }
}
/* a mic mark: a tick across the curl where its rotor faces the microphone at `angle` (the rotor's phase there is
 * -angle), 2 px long, up to 8 px with heard (0 .. 32767) */
static void mic_mark(void *r, const int16_t (*c)[2], int n, uint32_t angle, int32_t heard, const uint8_t *col)
{
    const int32_t f = (int32_t)((0u - angle) >> 16);
    int32_t x, y, xa, ya, xb, yb;
    ka_at(c, n, f, &x, &y); ka_at(c, n, f - 600, &xa, &ya); ka_at(c, n, f + 600, &xb, &yb);
    const int32_t tx = (xb - xa) >> 4, ty = (yb - ya) >> 4, l = isqrt(tx * tx + ty * ty);   /* Q6 */
    if (!l) return;
    const int32_t half = Q(1) + 3 * (heard >> 5);       /* Q10: 1 .. 4 px each side */
    const int32_t nx = -ty * (half >> 6) / l * 64, ny = tx * (half >> 6) / l * 64;
    KA_LINE(r, x - nx, y - ny, x + nx, y + ny, 0x800, col);
}
/* the microphone, capsule centred at x (Q10): the art's 17 x 29 capsule and stalk raised 24, x 0.4 */
static void mic_icon(void *r, int32_t x, const uint8_t *col)
{
    const int32_t rq = 3482, yt = 60006, yb = 64922;   /* radius 3.4, the arcs' centres y 58.6 and 63.4 (Q10) */
    int32_t px = x + rq, py = yt;
    for (int k = 1; k <= 6; k++) {                      /* the top, right to left */
        const uint32_t a = (uint32_t)k * 0x15555555u;   /* 30 degrees a step */
        const int32_t cx = x + (rq >> 5) * rc_cos(KA_SINE, a) / 1024, cy = yt - (rq >> 5) * rc_cos(KA_SINE, a - 0x40000000u) / 1024;
        KA_LINE(r, px, py, cx, cy, 0x500, col); px = cx; py = cy;
    }
    KA_LINE(r, px, py, px, yb, 0x500, col); py = yb;
    for (int k = 1; k <= 6; k++) {                      /* the bottom, left to right */
        const uint32_t a = 0x80000000u + (uint32_t)k * 0x15555555u;
        const int32_t cx = x + (rq >> 5) * rc_cos(KA_SINE, a) / 1024, cy = yb - (rq >> 5) * rc_cos(KA_SINE, a - 0x40000000u) / 1024;
        KA_LINE(r, px, py, cx, cy, 0x500, col); px = cx; py = cy;
    }
    KA_LINE(r, px, py, px, yt, 0x500, col);
    KA_LINE(r, x, Q(67) + 205, x, Q(74), 0x500, col);   /* the stalk, 67.2 .. 74 */
    for (int k = 0; k < 3; k++) KA_LINE(r, x, Q(59 + 2 * k), x, Q(59 + 2 * k) + 256, 0x400, col);   /* the grille */
}
/* everything live in the main graphic, from a position's state; sides 1 (synth, drum: the left microphones) or 2 */
static void ka_live(void *r, const rc_state *s, int sides)
{
    const uint32_t hph = s->rh.ph, bph = s->rb.ph;      /* one 32-bit read each of what the audio thread last wrote */
    const int32_t blend = s->blend;                     /* 0 near .. 32767 far */
    for (int k = 0; k < sides; k++) {
        for (int f = 0; f < 2; f++) {                   /* the horn's near and far microphones */
            const rc_mic *m = &RC_MICS[2 * k + f];
            const int32_t face = (32767 + rc_cos(KA_SINE, hph + m->angle)) >> 1;   /* 0 away .. 32767 facing */
            const int32_t share = f ? blend : 32767 - blend;
            mic_mark(r, KA_HORN, KA_HORN_N, m->angle, ((share >> 8) * (face >> 8)) << 1, ka_mic);
        }
        const rc_bassmic *b = &RC_BASSMICS[k];
        mic_mark(r, KA_BASS, KA_BASS_N, b->angle, (32767 + rc_cos(KA_SINE, bph + b->angle)) >> 1, ka_mic);
    }
    highlight(r, KA_HORN, KA_HORN_N, hph, ka_horn);
    highlight(r, KA_BASS, KA_BASS_N, bph, ka_bass);
    mic_icon(r, Q(288) + ((blend * 3) >> 2), ka_mic);    /* x 288 (near) .. 312 (far), clear of the horn's caption */
}
#endif
