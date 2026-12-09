/* Bragi: a singing, babbling voice for the OP-1 under Hundekraft. A vocal-fold pulse through five formant
 * resonators whose frequencies come from CHIMERA's vocal-tract model (fm_tables.h); the DSP is fm_dsp.h.
 *   blue   : vowel, "ee" (left) .. "ah" .. "oo" (right)     press: TALK speed: off, 1/2 .. 1/32 of the OP-1 tempo
 *   green  : body, bass .. baritone .. tenor .. alto .. soprano  press: WORD: the key picks it, or word 1 .. 16
 *   white  : breath (fully right whispers)                  press: WILD: how far and how sharply it babbles
 *   orange : vibrato depth, then speed (warble)         press: PAUSES: OFF / ON, ARTICULATE's gap after each word
 * Page 2 uses word 7, so there is no hidden preset trim.
 * Orange's page 2 is Bragi's own (blue, green and white take words 5..7): the engine input hook takes orange's push
 * and, while it is on, its turns; PAUSES is saved with the sound in the engine record, value 0: ON (the default, so a
 * sound without a record pauses as before), 1: OFF. It is a set-and-forget choice, so page 2 suits it (CLAUDE.md:
 * LFOs reach page 1 only).
 * Settings page (clock T3): VOICE picks the sound: ARTICULATE (fm_dsp.h) or BABBLE (fm05_dsp.h: 0.5.0's DSP, kept for
 * good as a voice of its own: brighter, babbling without pauses). Stored values are permanent: ARTICULATE 0, BABBLE 1
 * (listed alphabetically). Shortcuts can flip it ("bragi.voice next"). Both keep their own voices; the one not playing waits
 * where it was. BABBLE is the default (0.7.0; ARTICULATE before); the screen shows "articulate" while ARTICULATE plays.
 * Hundekraft 3.3.2. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see
 * LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "fm_dsp.h"
#include "fm05_dsp.h"

#define FM_GAIN 1831                     /* one voice: rms about 2500 of 32767 on every vowel and body (level_fit) */
#define FM05_GAIN 2645                   /* BABBLE's (0.5.0's), with its own loudness table */

static fm_voice voices[OP1_VOICES];
static fm05_voice voices05[OP1_VOICES];

/* the VOICE setting (plugin.json "settings", default 1): 1 plays BABBLE. Any thread. */
static int fm_old(void) { return op1_setting_value("bragi", "voice") == 1; }

/* PAUSES (orange page 2), from the slot's engine record: value 0 ON (default), 1 OFF. Any thread. */
static uint32_t fm_owner(void) { static uint32_t o; if (!o) o = op1_engine_rec_owner("bragi"); return o; }
static int fm_pauses(int slot) { const int16_t *r = op1_engine_record(slot, fm_owner()); return !(r && r[0] == 1); }
static volatile uint8_t fm_orange_page;              /* orange on its page 2: PAUSES */

/* page 2 in steps, one per encoder detent (OP1_PRESS_PAGE_STEPS: step i's word is (2i+1) * 32768 / (2n), and an unset
 * word, 0, is step 0) */
#define FM_WORD_STEPS  (FM_WORDS + 1)    /* the key, then words 1 .. 16 */
#define FM_PCT_STEPS   11                /* 0, 10 .. 100% */
static int fm_step(int32_t word, int n) { int s = (int)((word < 0 ? 0 : word) * n >> 15); return s >= n ? n - 1 : s; }
static void fm_page2(const int16_t *w, fm_talk_knobs *tk, int *wild_pct)
{
    tk->speed = fm_step(w[OP1_ENG_PAGE_WORD(0)], FM_TALK_STEPS);
    tk->word = fm_step(w[OP1_ENG_PAGE_WORD(1)], FM_WORD_STEPS);
    int wp = fm_step(w[OP1_ENG_PAGE_WORD(2)], FM_PCT_STEPS) * 10;
    tk->wild = wp * 32767 / 100;
    if (wild_pct) *wild_pct = wp;
}

static void fm_note_on(void *self, const int16_t *params)
{
    (void)params;
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) return;
    if (!voices[i].rng) fm_voice_seed(&voices[i], i);
    fm_voice_note(&voices[i]);
    fm05_voice_note(&voices05[i]);                         /* both start the note, so a switch mid-note keeps playing it */
}

static void fm_note_off(void *self)
{
    int i = op1_voice_index(self);
    if (i >= 0 && i < OP1_VOICES) voices[i].released = voices05[i].released = 1;   /* no new syllable in the release */
}

static void fm_render_cb(void *self, int16_t *out, const int16_t *params)
{
    int i = op1_voice_index(self);
    if (i < 0 || i >= OP1_VOICES) { for (int j = 0; j < OP1_BLOCK; j++) out[j] = 0; return; }
    fm_voice *v = &voices[i];
    const int32_t *inc = OP1_PITCH_INC;
    fm_talk_knobs tk;
    fm_page2(params, &tk, 0);
    tk.nopause = !fm_pauses(op1_current_slot());
    op1_beat_t beat;
    op1_beat_clock(&beat);
    int32_t vowel, closure;
    if (fm_old()) {                                        /* BABBLE: 0.5.0, exactly as it was (fm05_dsp.h) */
        fm05_voice *o = &voices05[i];
        fm05_talk_knobs ot = { tk.speed, tk.word, tk.wild };
        int32_t lv = fm05_talk(o, params[0], &ot, (uint32_t)inc[0], beat.len > 0 ? beat.len >> 14 : 22050, &vowel, &closure);
        o->show_vowel = vowel; o->show_closure = closure;
        int32_t vl = op1_voice_vel_gain(self);
        fm05_knobs ok;
        fm05_knobs_make(&ok, vowel, params[1], params[2], params[3], vl);
        fm05_close(&ok, o->kind, closure);
        int32_t g = (FM05_GAIN * vl) >> 15;
        g = (((g * lv) >> 15) * ok.level) >> 15;
        fm05_render(o, &ok, inc, OP1_BLOCK, g, out, OP1_SINE_TABLE);
        for (int f = 0; f < FM_FORMANTS; f++) v->hz[f] = o->hz[f];   /* what the screen reads (the kinds share numbers) */
        v->show_vowel = o->show_vowel; v->show_closure = o->show_closure; v->kind = o->kind; v->vib = o->vib; v->blk = o->blk;
        return;
    }
    int32_t level = fm_talk(v, params[0], &tk, (uint32_t)inc[0], beat.len > 0 ? beat.len >> 14 : 22050, &vowel, &closure);
    v->show_vowel = vowel; v->show_closure = closure;
    int32_t vel = op1_voice_vel_gain(self);
    fm_knobs k;
    fm_knobs_make(&k, vowel, params[1], params[2], params[3], vel);
    fm_track(&k, (uint32_t)inc[0]);
    fm_close(&k, v->kind, closure);
    int32_t gain = (FM_GAIN * vel) >> 15;
    gain = (((gain * level) >> 15) * k.level) >> 15;
    fm_render(v, &k, inc, OP1_BLOCK, gain, out, OP1_SINE_TABLE);
}

/* KeyHandler: orange's push turns its page 2 on and off; there, a turn right sets PAUSES ON, left OFF (one detent does
 * it; the choices read OFF, ON, left to right). Everything else goes on as without the hook. */
static int32_t fm_orange_acc;
static int fm_input(int page, int ev, int a, int b)
{
    if (page != OP1_ENG_T1 || a != 3) return 0;
    if (ev == OP1_ENG_PUSH) { if (b) { fm_orange_page ^= 1; fm_orange_acc = 0; } return 1; }
    if (ev != OP1_ENG_TURN || !fm_orange_page) return 0;
    const int d = op1_eng_detents(&fm_orange_acc, b);
    if (!d) return 1;
    const int slot = op1_current_slot(), on = d > 0;
    if (on != fm_pauses(slot)) {
        const int16_t rec[1] = { (int16_t)(on ? 0 : 1) };
        op1_engine_record_store(slot, "bragi", rec, 1);
    }
    return 1;
}

const op1_engine_ext2_t ENGINE_bragi = {
    { { fm_note_on, fm_render_cb, fm_note_off,
        { OP1_PRESS_PAGE_STEPS(FM_TALK_STEPS), OP1_PRESS_PAGE_STEPS(FM_WORD_STEPS),
          OP1_PRESS_PAGE_STEPS(FM_PCT_STEPS), OP1_PRESS_NONE } }, 0, 0, 0 },
    fm_input,
    0,
    0,
};

/* ======================= screen (GUI thread) =======================
 * The core only gives an engine its page 2 while the engine's own screen is shown, hence this screen (layout after
 * Hundekraft's dddd). bragi.svg holds the woodcut head (gen_head.py), three poses: hf straight on, hl turned left,
 * hr turned right; one shows at a time. Drawn here:
 *   the head's moves: within every 2 to 3 seconds it turns left or right (at random), leans a little that way, holds
 *            a moment and comes back; a note starting on a round vowel ("oh", "oo") may add a turn;
 *   a mouth, in the gap under the moustache: a black opening with a red tongue and a line of teeth; wide for "ee",
 *            open for "ah", a small round "o" for "oo"; a little bigger for bass, smaller for soprano; pressed shut,
 *            puckered or smiling on talk syllables (the first sounding voice, or the knobs when nothing sounds);
 *            it leans with the head;
 *   a vowel strip, "ee" .. "oo": blue's place (a blue mark) and every sounding voice's vowel (a dot);
 *   the bottom row: each knob's name and value; a knob on page 2 shows its page-2 name and a doubled line. */
#include "op1_synth.h"
#include "seq/seq_text.h"   /* sq_linemin: whole pixels on the running panel's grid (SDK docs/screen-art.md "Pixel grid") */
#define Q(v) ((v) << 10)
#define TS 12
static const uint8_t c_blue[4] = { 0x4D, 0x9E, 0xFF, 0xFF }, c_green[4] = { 0x00, 0xED, 0x95, 0xFF },
                     c_white[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, c_red[4] = { 0xFF, 0x3A, 0x5D, 0xFF },
                     c_grey[4] = { 0x6F, 0x71, 0x73, 0xFF };
static const uint8_t *const col4[4] = { c_blue, c_green, c_white, c_red };
enum { TX_LAB, TX_VAL = 4, TX_EE = 8, TX_AH, TX_OO, TX_OLD, TX_N };
static uint32_t tx[TX_N][OP1_TEXT_SIZE / 4];
static char shown[TX_N][14];
static uint8_t tx_made;
static int32_t seen_blk[OP1_VOICES];

/* every line: its width made whole pixels (at least 1), straight ones on the panel's pixel grid, so they stay sharp
 * on each OP-1 screen panel */
static void ln(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, const uint8_t *c)
{
    if (x0 == x1 && y0 == y1) return;
    sq_linemin(r, x0, y0, x1, y1, w, c, 1);
}
static void txt(void *r, int i, const char *s)
{
    static const int32_t ident[9] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    int same = 1;
    for (int j = 0; j < 14; j++) { if (shown[i][j] != s[j]) { same = 0; break; } if (!s[j]) break; }
    if (!same) { op1_text_set(tx[i], s); int j = 0; for (; j < 13 && s[j]; j++) shown[i][j] = s[j]; shown[i][j] = 0; }
    op1_text_draw(tx[i], r, ident);
}
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, int x) { char t[6]; int n = 0; do t[n++] = (char)('0' + x % 10); while ((x /= 10)); while (n) *p++ = t[--n]; *p = 0; return p; }
static void pct(char *p, int32_t v) { put(num(p, (v * 100 + 16383) >> 15), "%"); }
/* an ellipse of n segments around (cx, cy) Q10, radii rx, ry Q10 (under 64 px, so the products fit 32 bits) */
static void ellipse(void *r, int32_t cx, int32_t cy, int32_t rx, int32_t ry, int n, int32_t w, const uint8_t *c)
{
    int32_t px = cx + rx, py = cy;
    for (int i = 1; i <= n; i++) {
        int32_t a = 8192 * i / n;
        int32_t x = cx + ((rx * OP1_SINE_TABLE[(a + 2048) & 8191]) >> 15);
        int32_t y = cy + ((ry * OP1_SINE_TABLE[a & 8191]) >> 15);
        ln(r, px, py, x, y, w, c);
        px = x; py = y;
    }
}
static int32_t clampi(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : (x > hi ? hi : x); }

/* the integer square root of x >= 0 */
static int32_t isqrt(int32_t x)
{
    uint32_t r = 0, b = 1u << 30, v = (uint32_t)(x < 0 ? 0 : x);
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return (int32_t)r;
}

/* ---- the head (bragi.svg, gen_head.py) and its mouth ---- */
#include "bragi_head.h"
static const uint8_t c_black[4] = { 0x01, 0x01, 0x01, 0xFF }, c_ivory[4] = { 0xF0, 0xE9, 0xD6, 0xFF };
static void *head[3];                    /* hf straight on, hl left, hr right */
static int head_pose = -1;               /* the one shown */
static int32_t lean, lean_to;            /* the lean now and where it's going: 8192 a turn, minus to the left */
static int32_t hold_ms, next_ms = 2500;  /* how long a turn holds; when the next comes anyway */
static int turn_pose;                    /* 1 left, 2 right */
static uint32_t rnd_state = 0x9E3779B9u;
static int32_t rnd(int32_t n)          /* 0 .. n-1 (n under 65536), by a multiply: no library division */
{ rnd_state = rnd_state * 1664525u + 1013904223u; return (int32_t)(((rnd_state >> 16) * (uint32_t)n) >> 16); }

/* a turn: left or right at random, leaning 4..8 degrees that way, held 0.6..1.3 s; the next within 2..3 s anyway.
 * 8 degrees at most keeps the beard above the vowel strip's marks (gen_head.py INK) */
static void head_turn(void)
{
    turn_pose = 1 + rnd(2);
    int32_t a = 91 + rnd(92);                                    /* 4..8 degrees, 8192 a turn */
    lean_to = turn_pose == 1 ? -a : a;
    hold_ms = 600 + rnd(700);
    next_ms = 2000 + rnd(1000);
}

/* (x, y) Q10 turned by the head's lean around its neck (offsets under 64 units, so 32 bits hold the sums) */
static op1_pt lean_pt(int32_t x, int32_t y, int32_t s15, int32_t c15)
{
    int32_t dx = x - HEAD_PIVOT_X, dy = y - HEAD_PIVOT_Y, s = s15 >> 1, c = c15 >> 1;   /* Q14: 32-bit products */
    return (op1_pt){ HEAD_PIVOT_X + ((dx * c - dy * s) >> 14), HEAD_PIVOT_Y + ((dx * s + dy * c) >> 14) };
}

/* The mouth, in Q10 screen units, hanging from (cx, top): half-width w, opening o, round15 (0 a slot, 32767 an "o"),
 * smile (corners up), tongue15 (how high the tongue sits). The opening is filled with black strokes across it,
 * then the tongue (red) and the upper teeth (an ivory line); everything leans with the head (s15, c15). */
#define MOUTH_N 12
static void draw_mouth(void *r, int32_t cx, int32_t top, int32_t w, int32_t o, int32_t round15, int32_t smile,
                       int32_t tongue15, int32_t s15, int32_t c15)
{
    int32_t half = o >> 1, cy = top + half;
    op1_pt up[MOUTH_N + 1], dn[MOUTH_N + 1];
    for (int i = 0; i <= MOUTH_N; i++) {
        int32_t u = -1024 + 2048 * i / MOUTH_N;                         /* Q10 */
        int32_t a = 1024 - ((u * u) >> 10);                             /* 1 - u^2 */
        int32_t e = isqrt(a << 10);                                     /* sqrt(1 - u^2): a round opening */
        int32_t sh = a + (((e - a) * round15) >> 15);
        int32_t lift = (smile * ((u * u) >> 10)) >> 10;
        int32_t x = cx + ((w * u) >> 10), h = (half * sh) >> 10;
        up[i] = lean_pt(x, cy - h - lift, s15, c15);
        dn[i] = lean_pt(x, cy + h - lift, s15, c15);
    }
    int32_t col = (2 * w) / MOUTH_N + Q(1) / 2;                        /* each stroke a little wider than its column */
    for (int i = 0; i <= MOUTH_N; i++) {                                 /* the opening, column by column */
        if (up[i].x == dn[i].x && up[i].y == dn[i].y) continue;
        op1_raster_line(r, &up[i], &dn[i], col, c_black);
    }
    for (int i = 0; i < MOUTH_N; i++) {                                  /* and its edge, smooth */
        op1_raster_line(r, &up[i], &up[i + 1], 0x500, c_black);
        op1_raster_line(r, &dn[i], &dn[i + 1], 0x500, c_black);
    }
    if (o > Q(2)) {                                                      /* the tongue: higher for front vowels */
        int32_t base = cy + half - Q(1) / 2, tw = (w * 9) >> 4, hgt = (((o * 3) >> 2) * tongue15) >> 15;
        for (int i = 1; i < 8; i++) {
            int32_t u = -1024 + 256 * i, a = 1024 - ((u * u) >> 10);
            int32_t x = cx + ((tw * u) >> 10);
            op1_pt p0 = lean_pt(x, base, s15, c15), p1 = lean_pt(x, base - ((hgt * a) >> 10), s15, c15);
            op1_raster_line(r, &p0, &p1, (tw >> 2) + Q(1) / 2, c_red);
        }
    }
    if (o > Q(3)) {                                                      /* upper teeth: a thin ivory edge */
        int32_t ty = cy - half + (o >> 3) + Q(1) / 2, tx = w >> 1;
        op1_pt t0 = lean_pt(cx - tx, ty, s15, c15), t1 = lean_pt(cx + tx, ty, s15, c15);
        op1_raster_line(r, &t0, &t1, 0x300, c_ivory);
    }
}

#define STRIP_X0 40
#define STRIP_X1 280
#define STRIP_Y  88
static int32_t strip_x(int32_t vowel15) { return Q(STRIP_X0) + ((vowel15 * (STRIP_X1 - STRIP_X0)) >> 5); }

static void fm_screen_init(void *scr)
{
    static const char *const id[3] = { "hf", "hl", "hr" };
    for (int i = 0; i < 3; i++) head[i] = op1_find_node(scr, id[i]);
    head_pose = -1;                                        /* set every pose's visibility on the first frame */
}

static void fm_screen_update(void *scr, int dt)
{
    int slot = OP1_SCREEN_SLOT & 7;
    static int last_slot = -1;
    if (slot != last_slot) { fm_orange_page = 0; last_slot = slot; }   /* as the core does for the other pages */
    int16_t k[4];
    op1_synth_knobs_live(slot, k);
    const int16_t *w = op1_synth_knobs(slot);
    if (!tx_made) {
        for (int i = 0; i < 4; i++) {
            op1_text_ctor(tx[TX_LAB + i], Q(8 + 78 * i), 114, TS, col4[i]);
            op1_text_ctor(tx[TX_VAL + i], Q(8 + 78 * i), 127, TS, c_white);
        }
        op1_text_ctor(tx[TX_EE], Q(STRIP_X0 - 8), STRIP_Y + 4, TS, c_grey);
        op1_text_ctor(tx[TX_AH], Q(STRIP_X0 + (STRIP_X1 - STRIP_X0) * 5 / 8 - 8), STRIP_Y + 4, TS, c_grey);
        op1_text_ctor(tx[TX_OO], Q(STRIP_X1 - 8), STRIP_Y + 4, TS, c_grey);
        op1_text_ctor_a(tx[TX_OLD], Q(312), 4, TS, c_grey, 2);  /* right edge at the bottom row's; left at 246 cut the "e" */
        tx_made = 1;
    }
    /* which voices are sounding: their block count moved since the last frame */
    int lead = -1;
    uint8_t live[OP1_VOICES];
    for (int i = 0; i < OP1_VOICES; i++) {
        int32_t b = voices[i].blk;
        live[i] = b != seen_blk[i];
        seen_blk[i] = b;
        if (live[i] && lead < 0) lead = i;
    }

    /* the mouth: its shape comes from the vowel alone (a man's formants: F2 sets the width, F1 the opening; "aw",
     * "oh", "oo" round it into a small "o"), a little bigger for bass and smaller for soprano; a talk syllable presses
     * it shut, a "w" puckers it, a "y" smiles; breath parts the lips a little; it wobbles with the vibrato. Its sizes
     * are in the art's pixels (HEAD_SCALE_Q10 makes them screen units), so it always fits the gap under the moustache:
     * half-width 8 .. 16, opening 2 .. 15, at most 17. */
    int32_t vowel = k[0], closure = 0, kind = FM_SYL_VOWEL;
    if (lead >= 0 && voices[lead].hz[0]) {
        vowel = clampi(voices[lead].show_vowel, 0, 32767); closure = voices[lead].show_closure; kind = voices[lead].kind;
    }
    fm_knobs kk;
    fm_knobs_make(&kk, vowel, 5461, 0, 0, 0);                 /* green 5461: the man, exactly */
    int32_t f1 = kk.hz[0] >> 8, f2 = kk.hz[1] >> 8;
    int32_t t1 = clampi((f1 - 300) * 1024 / 450, 0, 1024), t2 = clampi((f2 - 900) * 1024 / 1400, 0, 1024);   /* Q10 */
    int32_t round_v = clampi((vowel - 20480) * 32767 / 12287, 0, 32767);   /* the vowel's own roundness */
    int32_t round15 = round_v;
    int32_t smile = ((1024 - (round15 >> 5)) * t2) >> 10;      /* front vowels smile a little: Q10 of 1 */
    if (kind == FM_SYL_W) round15 = clampi(round15 + closure, 0, 32767);
    if (kind == FM_SYL_Y) smile += closure >> 5;
    int32_t size = 1106 - (k[1] * 164 >> 15);              /* Q10: 1.08 (bass) .. 0.92 (soprano) */
    int32_t mw = ((Q(8) + 8 * t2) * size) >> 10;           /* Q10 art pixels */
    int32_t o = ((Q(2) + 13 * t1) * size) >> 10;
    o -= ((o - Q(1)) * closure) >> 15;
    if (kind == FM_SYL_STOP || kind == FM_SYL_PUFF || kind == FM_SYL_NASAL) o -= (o * closure) >> 15;   /* pressed shut */
    o += (Q(2) * k[2]) >> 15;                              /* breath parts the lips */
    if (lead >= 0) {                                       /* it wobbles with the vibrato: up to +-20% at full orange */
        int32_t wob = (OP1_SINE_TABLE[(voices[lead].vib >> 19) & 8191] * (k[3] >> 2)) >> 15;   /* +-8191 */
        o += ((o / 5) * wob) >> 13;
    }
    mw += ((((Q(13) / 2) * size >> 10) - mw) * (round15 >> 5)) >> 10;   /* rounding: toward a small "o" */
    o += ((((Q(11) * size) >> 10) - o) * (round15 >> 5)) >> 10;
    o = clampi(o, Q(1) - 205, Q(17));

    /* the head's moves (dt is the frame's ms): a turn within every 2..3 s; a note starting on a round vowel may add
     * one; the pose comes back to straight on once the lean has eased home */
    static int prev_lead = -1;
    if (dt < 1) dt = 1;
    if (dt > 100) dt = 100;                                /* a stalled frame must not jump */
    if (lead >= 0 && prev_lead < 0 && round_v > 19661 && hold_ms <= 0 && rnd(2)) head_turn();
    prev_lead = lead;
    next_ms -= dt;
    if (next_ms <= 0) head_turn();
    if (hold_ms > 0) { hold_ms -= dt; if (hold_ms <= 0) lean_to = 0; }
    int32_t step = ((lean_to - lean) * clampi(dt * 7, 0, 1000)) / 1000;   /* eases there, about 1/7 s */
    lean = step ? lean + step : lean_to;
    int pose = hold_ms > 0 || lean > 34 || lean < -34 ? turn_pose : 0;   /* back to straight on under 1.5 degrees */
    if (pose != head_pose) {
        for (int i = 0; i < 3; i++) if (head[i]) op1_node_set_visible(head[i], i == pose);
        head_pose = pose;
    }
    int32_t s15 = OP1_SINE_TABLE[lean & 8191], c15 = OP1_SINE_TABLE[(lean + 2048) & 8191];
    if (head[pose]) op1_node_rotate(head[pose], HEAD_PIVOT_X, HEAD_PIVOT_Y, s15, c15);
    op1_screen_draw(scr, dt);                              /* the head, as just set; everything else draws over it */
    void *r = op1_raster();
    draw_mouth(r, HEAD_MOUTH_X, HEAD_MOUTH_Y, (mw * HEAD_SCALE_Q10) >> 10, (o * HEAD_SCALE_Q10) >> 10, round15,
               ((smile * Q(5) / 2) >> 10) * HEAD_SCALE_Q10 >> 10, 6554 + ((t2 * 11469) >> 10), s15, c15);

    /* the vowel strip */
    ln(r, Q(STRIP_X0), Q(STRIP_Y), Q(STRIP_X1), Q(STRIP_Y), 0x400, c_grey);
    for (int i = 0; i < FM_VOWELS; i++) {
        int32_t x = Q(STRIP_X0) + Q(STRIP_X1 - STRIP_X0) * i / (FM_VOWELS - 1);
        ln(r, x, Q(STRIP_Y - 2), x, Q(STRIP_Y + 2), 0x400, c_grey);
    }
    int32_t bx = strip_x(k[0]);
    ln(r, bx, Q(STRIP_Y - 9), bx, Q(STRIP_Y - 1), 0xC00, c_blue);
    for (int i = 0; i < OP1_VOICES; i++)
        if (live[i]) ellipse(r, strip_x(clampi(voices[i].show_vowel, 0, 32767)), Q(STRIP_Y - 5), Q(2), Q(2), 6, 0x800, c_white);
    txt(r, TX_EE, "ee"); txt(r, TX_AH, "ah"); txt(r, TX_OO, "oo");
    if (!fm_old()) txt(r, TX_OLD, "articulate");           /* the VOICE setting plays ARTICULATE, not the default */

    /* the bottom row; a doubled line marks a knob on page 2 */
    for (int i = 0; i < 4; i++) {
        ln(r, Q(8 + 78 * i), Q(110), Q(78 + 78 * i), Q(110), 0x800, col4[i]);
        if (i < 3 ? op1_eng_page[i] : fm_orange_page) ln(r, Q(8 + 78 * i), Q(106), Q(78 + 78 * i), Q(106), 0x800, col4[i]);
    }
    char v[16];
    static const char *const vname[FM_VOWELS] = { "ee", "ih", "ay", "eh", "a", "ah", "aw", "oh", "oo" };
    fm_talk_knobs tk;
    int wild;
    fm_page2(w, &tk, &wild);
    if (op1_eng_page[0]) {
        static const char *const speed[FM_TALK_STEPS] = { "off", "1/2", "1/4", "1/4t", "1/8", "1/8t", "1/16", "1/16t", "1/32" };
        txt(r, TX_LAB, "talk"); put(v, speed[tk.speed]);
    } else { txt(r, TX_LAB, "vowel"); put(v, vname[clampi((k[0] * (FM_VOWELS - 1) + 16384) >> 15, 0, FM_VOWELS - 1)]); }
    txt(r, TX_VAL, v);
    if (op1_eng_page[1]) { txt(r, TX_LAB + 1, "word"); if (tk.word) num(v, tk.word); else put(v, "key"); }
    else {
        txt(r, TX_LAB + 1, "body");
        put(v, k[1] < 6554 ? "bass" : k[1] < 13107 ? "baritone" : k[1] < 19661 ? "tenor" : k[1] < 26214 ? "alto" : "soprano");
    }
    txt(r, TX_VAL + 1, v);
    if (op1_eng_page[2]) { txt(r, TX_LAB + 2, "wild"); put(num(v, wild), "%"); }
    else { txt(r, TX_LAB + 2, "breath"); pct(v, k[2]); }
    txt(r, TX_VAL + 2, v);
    if (fm_orange_page) { txt(r, TX_LAB + 3, "pauses"); put(v, fm_pauses(slot) ? "on" : "off"); }
    else if (k[3] > 16384) { txt(r, TX_LAB + 3, "warble"); pct(v, (k[3] - 16384) * 2); }
    else { txt(r, TX_LAB + 3, "vibrato"); pct(v, k[3] * 2); }
    txt(r, TX_VAL + 3, v);
}

const op1_screen_t SCREEN_bragi = { fm_screen_init, fm_screen_update };
