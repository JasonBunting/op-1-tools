/* Host preview of Kári's main graphic: runs the real DSP (rc_dsp.h) on silence and the screen's own live drawing
 * (kari_screen.h) at 30 frames a second, and logs every live line for test/screen_preview.py to draw over kari.svg.
 *   gcc -O2 -Wall -Wextra -I kari/plugin kari/plugin/test/screen_preview.c -lm -o /tmp/kari_preview
 *   /tmp/kari_preview > build/kari/screen/frames.txt
 * Output, one record a line: "F <name> <horn hz x100> <bass hz x100> <mics q15> <motion>" starts a frame, then
 * "L x0 y0 x1 y1 w r g b" per line (Q10 screen units, w in display px Q10).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "rc_dsp.h"
#include "kari_art.h"

static int16_t sine[8192];
#define KA_SINE sine
#define Q(v) ((v) << 10)
#define KA_LINE(r, x0, y0, x1, y1, w, c) (void)(r), \
    printf("L %d %d %d %d %d %d %d %d\n", (int)(x0), (int)(y0), (int)(x1), (int)(y1), (int)(w), (c)[0], (c)[1], (c)[2])
#include "kari_screen.h"

static int32_t hz100(int32_t sp) { return (int32_t)(((uint32_t)sp * 441u + 214748u) / 429497u); }
static const char *const motion[4] = { "brake", "slow", "medium", "fast" };

/* run the effect for t seconds with these knobs, a frame every 1/30 s (every 23 blocks of 64) */
static void run(rc_state *s, const char *name, double t, const int32_t q[7], int sides, int every)
{
    int16_t l[RC_N], r[RC_N];
    const int blocks = (int)(t * 44100 / RC_N);
    for (int b = 0; b < blocks; b++) {
        rc_control(s, q);
        memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        if (sides == 2) rc_render_stereo(s, l, r, sine); else rc_render_mono(s, l, sine);
        if (every && b % 23 == 0) {
            printf("F %s %d %d %d %s\n", name, hz100(s->rh.sp), hz100(s->rb.sp), (int)s->blend, motion[rc_mode(q[0])]);
            ka_live(0, s, sides);
        }
    }
}

int main(void)
{
    for (int i = 0; i < 8192; i++) sine[i] = (int16_t)lrint(32767 * sin(2 * M_PI * i / 8192));
    rc_state s;
    /* slow -> fast -> brake, mono (a synth), mics 25% */
    int32_t q[7] = { 12288, 8192, 0, 32767, 16384, 16384, 32767 };
    rc_init(&s);
    run(&s, "slow", 2, q, 1, 1);
    q[0] = 28672; run(&s, "fast", 4, q, 1, 1);
    q[0] = 4096; run(&s, "brake", 6, q, 1, 1);
    /* the microphone near, middle, far, on medium, then the master (both sides) */
    static const int32_t mics[3] = { 0, 16384, 32767 };
    static const char *const mname[3] = { "mic_near", "mic_middle", "mic_far" };
    for (int k = 0; k < 3; k++) {
        int32_t m[7] = { 20480, mics[k], 0, 32767, 16384, 16384, 32767 };
        rc_init(&s);
        run(&s, mname[k], 1.0, m, 1, 0);
        run(&s, mname[k], 0.03, m, 1, 1);
    }
    int32_t m[7] = { 28672, 8192, 0, 32767, 16384, 16384, 32767 };
    rc_init(&s);
    run(&s, "master_fast", 1.0, m, 2, 0);
    run(&s, "master_fast", 0.03, m, 2, 1);
    return 0;
}
