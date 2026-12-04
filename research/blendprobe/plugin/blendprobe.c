/* blendprobe: a throwaway synth engine that measures what an on-device sample-blending plugin would have to work with.
 * It makes no sound. Its screen shows:
 *   1. every synth slot's sampler recording as this engine sees it from the main loop: its length and a fingerprint,
 *      so you can see whether another slot's recording stays readable;
 *   2. how long each main-loop pass is allowed to take: blue picks a slice of work (0, 1, 2, 5, 10, 20, 50 ms) that the
 *      engine's main-loop service does every pass, made of real fixed-point 512-point FFTs; the screen shows passes a
 *      second, the longest gap between passes, FFTs a second and cycles per FFT;
 *   3. the big buffer the core granted it (asked for 512 KiB, minimum 0), written and read back once.
 * Hold any key with this engine selected to measure the CPU clock (from the spacing of render calls); until then
 * times assume 400 MHz. The slice works on every screen, not only this one; it starts at 0 at every boot.
 *   blue turn  : the slice                          green push : reset the counts, check the buffer again
 * Hundekraft 3.3.2. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE
 * and NOTICE). */
#include "op1_plugin.h"
#include "op1_synth.h"
#include "op1_feature.h"
#include "bp_dsp.h"

#define BP_VERSION "0.1.1"
#define BP_SLOTS 8
static const uint8_t slice_ms[] = { 0, 1, 2, 5, 10, 20, 50 };
#define BP_SLICES ((int)sizeof slice_ms)

OP1_BIGBUF(bp_buf, 0, 512 * 1024);

/* set by the KeyHandler (input), read by the main loop */
static volatile uint8_t slice_i;
static volatile uint8_t req_reset = 1;                  /* a reset (and buffer check) on the first pass */

/* the CPU clock, from render (audio thread): one voice's call spacing, summed */
static uint32_t v_last[OP1_VOICES];
static volatile uint32_t cal_sum, cal_n;

/* main loop results, read by the screen */
static volatile uint32_t mhz10 = 4000;                  /* 400.0 until measured */
static volatile uint8_t mhz_measured;
static volatile uint32_t passes_s, ffts_s, fft_cyc, gap_max;
static volatile int32_t buf_state = -1;                 /* -1 not checked, 0 ok, else mismatched words */
static volatile int32_t slot_len[BP_SLOTS];             /* -1 no buffer, else samples recorded */
static volatile uint16_t slot_sum[BP_SLOTS];
static volatile uint32_t scans;

/* main loop state */
static int32_t f_re[BP_N], f_im[BP_N];
static uint32_t last_start, win_start, win_passes, win_ffts, win_fft_cyc, pass_no;

static void check_buffer(void)
{
    uint32_t *w = (uint32_t *)bp_buf.ptr;
    const uint32_t n = bp_buf.size / 4;
    if (!w || !n) { buf_state = -1; return; }
    for (uint32_t i = 0; i < n; i++) w[i] = i * 2654435761u;
    int32_t bad = 0;
    for (uint32_t i = 0; i < n; i++) if (w[i] != i * 2654435761u) bad++;
    buf_state = bad;
}

static void scan_slot(int s)
{
    const uint8_t *sb = op1_sample_buffer(s);
    const int16_t *d = sb ? op1_sample_data(sb) : 0;
    if (!sb || !*(int16_t *const *)sb) { slot_len[s] = -1; slot_sum[s] = 0; return; }
    const int32_t len = bp_recorded(op1_sample_peaks(sb), OP1_PEAK_BUCKETS, OP1_SAMPLE_MAX);
    slot_len[s] = len;
    slot_sum[s] = (uint16_t)(len ? bp_checksum(d, len) : 0);
    scans++;
}

static void one_fft(void)
{
    static uint32_t ph;
    for (int i = 0; i < BP_N; i++) { f_re[i] = OP1_SINE_TABLE[(ph + (uint32_t)i * 37u) & 8191] >> 1; f_im[i] = 0; }
    ph += 101;
    bp_fft(f_re, f_im, OP1_SINE_TABLE, 0);
}

static void bp_service(int ev, int32_t arg)
{
    (void)arg;
    if (ev != OP1_EV_SERVICE) return;
    const uint32_t now = op1_cycles();
    if (req_reset) {
        req_reset = 0;
        gap_max = 0; last_start = 0; win_start = now; win_passes = win_ffts = win_fft_cyc = 0;
        cal_sum = cal_n = 0; mhz_measured = 0; mhz10 = 4000;
        check_buffer();
    }
    if (cal_n >= 64) { mhz10 = bp_mhz10(cal_sum / cal_n); mhz_measured = 1; }
    const uint32_t per_ms = mhz10 * 100u;                    /* cycles a millisecond */

    if (last_start) { uint32_t g = now - last_start; if (g > gap_max) gap_max = g; }
    last_start = now;
    win_passes++;
    if (now - win_start >= per_ms * 1000u) {                 /* a second: publish */
        passes_s = win_passes; ffts_s = win_ffts; fft_cyc = win_ffts ? win_fft_cyc / win_ffts : 0;
        win_start = now; win_passes = win_ffts = win_fft_cyc = 0;
    }
    if ((pass_no++ & 15) == 0) scan_slot((int)((pass_no >> 4) & 7));   /* a slot every 16 passes */

    const uint32_t target = slice_ms[slice_i < BP_SLICES ? slice_i : 0] * per_ms;
    const uint32_t t0 = op1_cycles();
    while (target && op1_cycles() - t0 < target) {
        const uint32_t a = op1_cycles();
        one_fft();
        win_fft_cyc += op1_cycles() - a;
        win_ffts++;
    }
}

/* ---- the engine: silent; render only times itself ---- */
static void bp_note_on(void *self, const int16_t *params) { (void)params; int i = op1_voice_index(self); if (i >= 0 && i < OP1_VOICES) v_last[i] = 0; }
static void bp_render(void *self, int16_t *out, const int16_t *params)
{
    (void)params;
    for (int j = 0; j < OP1_BLOCK; j++) out[j] = 0;
    const int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) return;
    const uint32_t now = op1_cycles(), d = now - v_last[i];
    if (v_last[i] && d > 100000u && d < 1500000u) {          /* 69 .. 1033 MHz: consecutive calls only */
        if (cal_n >= 1024) { cal_sum >>= 1; cal_n >>= 1; }
        cal_sum += d; cal_n++;
    }
    v_last[i] = now;
}

/* KeyHandler: blue turns the slice, green push resets; every other turn and push on the page is taken too, so the
 * sound's words never change */
static int32_t acc_blue;
static int bp_input(int page, int ev, int a, int b)
{
    if (page != OP1_ENG_T1) return 0;
    if (ev == OP1_ENG_TURN) {
        if (a == 0) {
            int s = slice_i + op1_eng_detents(&acc_blue, b);
            slice_i = (uint8_t)(s < 0 ? 0 : s >= BP_SLICES ? BP_SLICES - 1 : s);
        }
        return 1;
    }
    if (ev == OP1_ENG_PUSH) { if (a == 1 && b) req_reset = 1; return 1; }
    return 0;
}

const op1_engine_ext2_t ENGINE_blendprobe = {
    { { bp_note_on, bp_render, 0, { OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE } }, 0, 0, 0 },
    bp_input,
    0,
    bp_service,
};

/* ---- screen (GUI thread) ---- */
#define Q(v) ((v) << 10)
#define ROWS 8
static const uint8_t c_white[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, c_grey[4] = { 0x8A, 0x8C, 0x8E, 0xFF },
                     c_blue[4] = { 0x4D, 0x9E, 0xFF, 0xFF }, c_green[4] = { 0x00, 0xED, 0x95, 0xFF };
static uint32_t tx[ROWS][OP1_TEXT_SIZE / 4];
static char shown[ROWS][48];
static uint8_t made;

static void txt(void *r, int i, const char *s)
{
    static const int32_t ident[9] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    int same = 1;
    for (int j = 0; j < 48; j++) { if (shown[i][j] != s[j]) { same = 0; break; } if (!s[j]) break; }
    if (!same) { op1_text_set(tx[i], s); int j = 0; for (; j < 47 && s[j]; j++) shown[i][j] = s[j]; shown[i][j] = 0; }
    op1_text_draw(tx[i], r, ident);
}
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, uint32_t x) { char t[10]; int n = 0; do t[n++] = (char)('0' + x % 10); while ((x /= 10)); while (n) *p++ = t[--n]; *p = 0; return p; }
static char *tenths(char *p, uint32_t x10) { p = num(p, x10 / 10); *p++ = '.'; return num(p, x10 % 10); }
static char *hex4(char *p, uint32_t x)
{
    for (int i = 3; i >= 0; i--) { int d = (x >> (4 * i)) & 15; *p++ = (char)(d < 10 ? '0' + d : 'a' + d - 10); }
    *p = 0; return p;
}
static char *slot_text(char *p, int s)
{
    p = num(p, (uint32_t)s + 1); *p++ = ' ';
    const int32_t l = slot_len[s];
    if (l < 0) return put(p, "--");
    p = tenths(p, (uint32_t)(l * 10 + 22050) / 44100); *p++ = ' ';   /* seconds: "3 2.9 5f2a", 3 to a row in 34 chars */
    return hex4(p, slot_sum[s]);
}

static void bp_screen_init(void *scr) { (void)scr; }

static void bp_screen_update(void *scr, int dt)
{
    if (!made) {
        op1_text_ctor(tx[0], Q(8), 6, 12, c_grey);
        op1_text_ctor(tx[1], Q(8), 6 + 19, 12, c_blue);
        op1_text_ctor(tx[2], Q(8), 6 + 19 * 2, 12, c_white);
        op1_text_ctor(tx[3], Q(8), 6 + 19 * 3, 12, c_white);
        op1_text_ctor(tx[4], Q(8), 6 + 19 * 4, 12, c_green);
        for (int i = 5; i < ROWS; i++) op1_text_ctor(tx[i], Q(8), 6 + 19 * i, 12, c_white);
        made = 1;
    }
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    const uint32_t per_ms = mhz10 * 100u;
    char s[72], *q;
    /* rows stay within 36 characters: the stock font is wide (capitals), about 38 fit across */
    q = put(s, "blendprobe " BP_VERSION "  in slot "); num(q, (uint32_t)(OP1_SCREEN_SLOT & 7) + 1);
    txt(r, 0, s);
    q = put(s, "slice "); q = num(q, slice_ms[slice_i < BP_SLICES ? slice_i : 0]); q = put(q, "ms  ");
    q = num(q, passes_s); q = put(q, "/s  max "); q = num(q, per_ms ? gap_max / per_ms : 0); put(q, "ms");
    txt(r, 1, s);
    q = put(s, "fft "); q = num(q, ffts_s); q = put(q, "/s  "); q = num(q, fft_cyc); put(q, " cyc");
    txt(r, 2, s);
    q = put(s, "cpu "); q = tenths(q, mhz10); put(q, mhz_measured ? " mhz measured" : " mhz? hold a key");
    txt(r, 3, s);
    if (buf_state < 0) q = put(s, bp_buf.ptr ? "buffer not checked" : "buffer none");
    else {
        q = put(s, "buf "); q = num(q, bp_buf.size);
        if (buf_state == 0) q = put(q, " ok"); else { q = put(q, " bad "); q = num(q, (uint32_t)buf_state); }
    }
    q = put(q, "  scans "); num(q, scans);
    txt(r, 4, s);
    for (int row = 0; row < 3; row++) {                     /* slots 1-3, 4-6, 7-8 */
        q = s; *q = 0;
        for (int i = row * 3; i < row * 3 + 3 && i < BP_SLOTS; i++) { if (i > row * 3) q = put(q, "  "); q = slot_text(q, i); }
        txt(r, 5 + row, s);
    }
}

const op1_screen_t SCREEN_blendprobe = { bp_screen_init, bp_screen_update };
