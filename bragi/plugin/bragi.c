/* Bragi: a singing, babbling voice for the OP-1 under Hundekraft. A vocal-fold pulse through five formant
 * resonators whose frequencies come from CHIMERA's vocal-tract model (fm_tables.h); the DSP is fm_dsp.h.
 *   blue   : vowel, "ee" (left) .. "ah" .. "oo" (right)     press: TALK speed: off, 1/2 .. 1/32 of the OP-1 tempo
 *   green  : body, giant .. man .. woman .. child .. tiny    press: WORD: the key picks it, or word 1 .. 16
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
 * where it was. The screen shows "babble" while BABBLE plays.
 * Hundekraft 3.3.2. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see
 * LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "fm_dsp.h"
#include "fm05_dsp.h"

#define FM_GAIN 1831                     /* one voice: rms about 2500 of 32767 on every vowel and body (level_fit) */
#define FM05_GAIN 2645                   /* BABBLE's (0.5.0's), with its own loudness table */

static fm_voice voices[OP1_VOICES];
static fm05_voice voices05[OP1_VOICES];

/* the VOICE setting (plugin.json "settings"): 1 plays BABBLE. Any thread. */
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
 * Hundekraft's dddd). bragi.svg is empty; everything is drawn here:
 *   a mouth: lips, teeth and tongue; wide and smiling for "ee", open for "ah", puckered for "oo"; sized by the body
 *            (giant biggest); pressed shut, puckered or smiling on talk syllables (the first sounding voice, or the
 *            knobs when nothing sounds);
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

/* The mouth, in Q10 px around (cx, cy): half-width w, opening o (lips apart), upper and lower lip thickness hu, hl,
 * round15 (0 a slot, 32767 an "o"), smile (corners up, Q10 px), tongue15 (how high the tongue sits, Q15).
 * Four curves across u = -1 .. 1 meet at the corners: the upper lip's outline (with a dip in the middle), the
 * opening's top and bottom, and the lower lip's outline; teeth and the tongue show when it's open enough. */
#define MOUTH_N 16
static void draw_mouth(void *r, int32_t cx, int32_t cy, int32_t w, int32_t o, int32_t hu, int32_t hl, int32_t round15,
                       int32_t smile, int32_t tongue15)
{
    op1_pt uo[MOUTH_N + 1], ui[MOUTH_N + 1], li[MOUTH_N + 1], lo[MOUTH_N + 1];
    for (int i = 0; i <= MOUTH_N; i++) {
        int32_t u = -1024 + 2048 * i / MOUTH_N;                         /* Q10 */
        int32_t a = 1024 - ((u * u) >> 10);                             /* 1 - u^2: the lips' fullness */
        int32_t e = isqrt(a << 10);                                     /* sqrt(1 - u^2): a round opening */
        int32_t sh = a + (((e - a) * round15) >> 15);                   /* the opening's shape */
        int32_t au = u < 0 ? -u : u;
        int32_t bow = au < 205 ? (((hu * 9) >> 4) * (205 - au)) / 205 : 0;   /* the dip in the upper lip */
        int32_t lift = (smile * ((u * u) >> 10)) >> 10;                 /* corners up */
        int32_t x = cx + ((w * u) >> 10), half = ((o >> 1) * sh) >> 10;
        uo[i] = (op1_pt){ x, cy - half - ((hu * a) >> 10) + bow - lift };
        ui[i] = (op1_pt){ x, cy - half - lift };
        li[i] = (op1_pt){ x, cy + half - lift };
        lo[i] = (op1_pt){ x, cy + half + ((hl * a) >> 10) - lift };
    }
    for (int i = 0; i < MOUTH_N; i++) {
        ln(r, uo[i].x, uo[i].y, uo[i + 1].x, uo[i + 1].y, 0xA00, c_white);
        ln(r, lo[i].x, lo[i].y, lo[i + 1].x, lo[i + 1].y, 0xA00, c_white);
        ln(r, ui[i].x, ui[i].y, ui[i + 1].x, ui[i + 1].y, 0x600, c_white);
        ln(r, li[i].x, li[i].y, li[i + 1].x, li[i + 1].y, 0x600, c_white);
    }
    if (o > Q(5)) {                                                     /* upper teeth: an edge and three gaps */
        int32_t ty = cy - (o >> 1) + (o >> 3) + Q(1), tx = (w * 9) >> 4, th = o >> 3;
        ln(r, cx - tx, ty, cx + tx, ty, 0x400, c_grey);
        for (int t = -1; t <= 1; t++) ln(r, cx + ((tx * t) >> 1), ty, cx + ((tx * t) >> 1), ty - th - Q(1), 0x400, c_grey);
    }
    if (o > Q(8)) {                                                     /* the tongue: higher for front vowels */
        int32_t base = cy + (o >> 1) - Q(1), tw = (w * 9) >> 4, hgt = (((o * 3) >> 2) * tongue15) >> 15;
        int32_t px = cx - tw, py = base;
        for (int i = 1; i <= 8; i++) {
            int32_t u = -1024 + 256 * i, a = 1024 - ((u * u) >> 10);
            int32_t x = cx + ((tw * u) >> 10), y = base - ((hgt * a) >> 10);
            ln(r, px, py, x, y, 0x600, c_red);
            px = x; py = y;
        }
    }
}

#define STRIP_X0 40
#define STRIP_X1 280
#define STRIP_Y  88
static int32_t strip_x(int32_t vowel15) { return Q(STRIP_X0) + ((vowel15 * (STRIP_X1 - STRIP_X0)) >> 5); }

static void fm_screen_init(void *scr) { (void)scr; }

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
        op1_text_ctor(tx[TX_OLD], Q(266), 4, TS, c_grey);
        tx_made = 1;
    }
    op1_screen_draw(scr, dt);
    void *r = op1_raster();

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
     * "oh", "oo" round it), its size from the body (a giant's is the biggest); a talk syllable presses it shut, a "w"
     * puckers it, a "y" smiles; breath parts the lips a little; it wobbles with the vibrato */
    int32_t vowel = k[0], closure = 0, kind = FM_SYL_VOWEL;
    if (lead >= 0 && voices[lead].hz[0]) {
        vowel = clampi(voices[lead].show_vowel, 0, 32767); closure = voices[lead].show_closure; kind = voices[lead].kind;
    }
    fm_knobs kk;
    fm_knobs_make(&kk, vowel, 5461, 0, 0, 0);                 /* green 5461: the man, exactly */
    int32_t f1 = kk.hz[0] >> 8, f2 = kk.hz[1] >> 8;
    int32_t t1 = clampi((f1 - 300) * 1024 / 450, 0, 1024), t2 = clampi((f2 - 900) * 1024 / 1400, 0, 1024);   /* Q10 */
    int32_t round15 = clampi((vowel - 20480) * 32767 / 12287, 0, 32767);
    int32_t smile = ((1024 - (round15 >> 5)) * t2) >> 10;      /* front vowels smile a little: Q10 of 1 */
    if (kind == FM_SYL_W) round15 = clampi(round15 + closure, 0, 32767);
    if (kind == FM_SYL_Y) smile += closure >> 5;
    int32_t bp = k[1] * FM_BODIES - 16384;                 /* -0.5 .. 2.5 bodies, Q15, as fm_knobs_make */
    int32_t size = 1280 - (bp + 16384) * 717 / 98304;      /* Q10: 1.25 (giant) .. 0.55 (tiny) */
    int32_t mw = (((Q(26) + 36 * t2) * (1024 - (round15 >> 7))) >> 10) * size >> 10;  /* half-width, up to 78 px */
    int32_t o = ((Q(3) + 30 * t1) * size) >> 10;
    o -= ((o - Q(1)) * closure) >> 15;
    if (kind == FM_SYL_STOP || kind == FM_SYL_PUFF || kind == FM_SYL_NASAL) o -= (o * closure) >> 15;   /* pressed shut */
    o += (Q(2) * k[2]) >> 15;                              /* breath parts the lips */
    if (lead >= 0) {                                       /* it wobbles with the vibrato: up to +-25% at full orange */
        int32_t wob = (OP1_SINE_TABLE[(voices[lead].vib >> 19) & 8191] * (k[3] >> 2)) >> 15;   /* +-8191 */
        o += ((o >> 5) * wob) >> 10;
    }
    int32_t thick = 1024 + (round15 >> 6);                 /* rounded lips push out: x1 .. x1.5 */
    int32_t hu = (((Q(5) * thick) >> 10) * size) >> 10, hl = (((Q(9) * thick) >> 10) * size) >> 10;
    draw_mouth(r, Q(160), Q(40), mw, o, hu, hl, round15, (smile * Q(6) >> 10) * size >> 10, 6554 + ((t2 * 11469) >> 10));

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
    if (fm_old()) txt(r, TX_OLD, "babble");                /* the VOICE setting plays BABBLE */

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
        int32_t bp = k[1] * FM_BODIES - 16384;                         /* as fm_knobs_make: -0.5 .. 2.5 bodies */
        txt(r, TX_LAB + 1, "body");
        put(v, bp < -8192 ? "giant" : bp < 16384 ? "man" : bp < 49152 ? "woman" : bp < 73728 ? "child" : "tiny");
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
