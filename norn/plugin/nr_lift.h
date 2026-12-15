/* The treble lift for models worked out at 44.1 kHz and brought to the voice's 88.2 kHz by halfway points (modal
 * OUT, filter's both outputs, noise and analog AUX). The halfway points lose cos^2(pi f / 88200): 1.1 dB at
 * 10 kHz, 1.9 at 12.8, 3.0 at 16. A block from such a model is x[j] at its odd samples, the halfway points between;
 * this lifts x with y[j] = x[j-1] + 0.1 (2 x[j-1] - x[j] - x[j-2]) (+1.4, 1.9 and 2.5 dB there) and makes the halfway
 * points again: within 0.5 dB up to 16 kHz, 23 us later.
 * Numbers: samples 16 bits; the bracket is at most 2^17, times 3277 (0.1, Q15) under 2^29.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef NR_LIFT_H
#define NR_LIFT_H
#include <stdint.h>

typedef struct { int32_t x1, x2, y1; } nr_lift_st;

/* n (even) samples in place. on = 0: the block is left alone, only the history kept, so it can come on mid-note */
static void nr_lift(nr_lift_st *s, int16_t *out, int n, int on)
{
    int32_t x1 = s->x1, x2 = s->x2, y1 = s->y1;
    if (!on) {
        s->x2 = out[n - 3]; s->x1 = s->y1 = out[n - 1];
        return;
    }
    for (int j = 0; j < n; j += 2) {
        const int32_t x = out[j + 1];
        int32_t y = x1 + (((2 * x1 - x - x2) * 3277 + 16384) >> 15);
        y = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
        out[j] = (int16_t)((y1 + y) >> 1);
        out[j + 1] = (int16_t)y;
        x2 = x1; x1 = x; y1 = y;
    }
    s->x1 = x1; s->x2 = x2; s->y1 = y1;
}
#endif
