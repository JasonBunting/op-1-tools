/* See pp_player.h: one mode's pages and chain as checked, versioned text. Never raw structs: a build with a different
 * layout must still read old saves or refuse them. Text is hex only, so it is safe inside the SQL the saver builds.
 * Layout, every number two hex digits except as noted:
 *   "PP4" count sel pitch_key chain_len chain[chain_len]
 *   then for each page: start len swing dir notes[16] (six digits each). When any of its notes is softer than full,
 *   dir has 80 added and a velocity follows for each of its notes, by column, then key, lowest first (00: full)
 *   then the rhythm: pattern rotation mode
 *   then the sum of all the characters before it, four digits.
 * "PP3" (0.7.0 to 0.7.1) writes the velocities for every page, with no 80. "PP2" (0.6.5 to 0.6.7) is the same without
 * the rhythm, and "PP1" (0.6.4 and older) also without the velocities. All still load (the older two with no rhythm).
 * A column holds at most PP_VOICES_DRUM notes (Pattern+ never enters more), which bounds the text at PP_STORE_MAX.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "pp_player.h"

#define PP_HEADER 11
#define PP_PAGE_CHARS (8 + PP_COLS * 6)
#define PP_CHECK_CHARS 4
#define PP_TRIG_CHARS  6

static char *put_hex(char *p, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) {
        int d = v >> (i * 4) & 15;
        *p++ = (char)(d < 10 ? '0' + d : 'A' + d - 10);
    }
    return p;
}
/* -1 on anything that isn't an upper-case hex digit */
static int32_t get_hex(const char *p, int digits)
{
    int32_t v = 0;
    for (int i = 0; i < digits; i++) {
        char c = p[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return v;
}
static uint32_t sum_chars(const char *s, int n)
{
    uint32_t sum = 0;
    for (int i = 0; i < n; i++) sum += (uint8_t)s[i];
    return sum & 0xFFFF;
}
static int bits(uint32_t v)
{
    int n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

#define PP_SOFT 0x80                                    /* on a page's dir: velocities follow */
static int soft_page(int mode, int page)                /* any note on it softer than full */
{
    const pp_page_t *g = &pp_bank[mode & 1].pages[page];
    for (int c = 0; c < PP_COLS; c++) {
        uint32_t n = g->notes[c];
        for (int k = 0; n; k++, n >>= 1) if ((n & 1) && pp_vel(mode, page, c, k)) return 1;
    }
    return 0;
}
int pp_serialize(int mode, char *out, int cap)
{
    const pp_bank_t *b = &pp_bank[mode & 1];
    int count = b->count, chain_len = b->chain_len, notes = 0;
    for (int i = 0; i < count; i++)
        if (soft_page(mode, i))
            for (int c = 0; c < PP_COLS; c++) notes += bits(b->pages[i].notes[c]);
    if (cap < PP_HEADER + chain_len * 2 + count * PP_PAGE_CHARS + notes * 2 + PP_TRIG_CHARS + PP_CHECK_CHARS) return 0;
    char *p = out;
    *p++ = 'P'; *p++ = 'P'; *p++ = '4';
    p = put_hex(p, (uint32_t)count, 2);
    p = put_hex(p, b->sel, 2);
    p = put_hex(p, b->pitch_key, 2);
    p = put_hex(p, (uint32_t)chain_len, 2);
    for (int i = 0; i < chain_len; i++) p = put_hex(p, b->chain[i], 2);
    for (int i = 0; i < count; i++) {
        const pp_page_t *g = &b->pages[i];
        int soft = soft_page(mode, i);
        p = put_hex(p, g->start, 2);
        p = put_hex(p, g->len, 2);
        p = put_hex(p, g->swing, 2);
        p = put_hex(p, g->dir | (soft ? PP_SOFT : 0), 2);
        for (int c = 0; c < PP_COLS; c++) p = put_hex(p, g->notes[c], 6);
        if (!soft) continue;
        for (int c = 0; c < PP_COLS; c++) {
            uint32_t n = g->notes[c];
            for (int k = 0; n; k++, n >>= 1) if (n & 1) p = put_hex(p, (uint32_t)pp_vel(mode, i, c, k), 2);
        }
    }
    p = put_hex(p, b->trig, 2);
    p = put_hex(p, b->trig_rot, 2);
    p = put_hex(p, b->trig_mode, 2);
    p = put_hex(p, sum_chars(out, (int)(p - out)), PP_CHECK_CHARS);
    return (int)(p - out);
}

/* the save's version, 1 to 4, once everything in it is checked; 0 if it isn't a good save. Nothing changes here, so
 * a rejected save leaves the current work alone. */
static int valid(const char *s, int len)
{
    if (len < PP_HEADER + PP_CHECK_CHARS || s[0] != 'P' || s[1] != 'P' || s[2] < '1' || s[2] > '4') return 0;
    int version = s[2] - '0';
    int count = get_hex(s + 3, 2), sel = get_hex(s + 5, 2), pitch = get_hex(s + 7, 2), chain_len = get_hex(s + 9, 2);
    if (count < 1 || count > PP_PAGES || sel < 0 || sel >= count || pitch < 0 || pitch >= PP_KEYS) return 0;
    if (chain_len < 0 || chain_len > PP_CHAIN_MAX) return 0;
    if (len < PP_HEADER + chain_len * 2 + count * PP_PAGE_CHARS + PP_CHECK_CHARS) return 0;
    if (get_hex(s + len - PP_CHECK_CHARS, PP_CHECK_CHARS) != (int32_t)sum_chars(s, len - PP_CHECK_CHARS)) return 0;
    const char *p = s + PP_HEADER, *end = s + len - PP_CHECK_CHARS;
    for (int i = 0; i < chain_len; i++, p += 2) {
        int page = get_hex(p, 2);
        if (page < 0 || page >= count) return 0;
    }
    for (int i = 0; i < count; i++) {
        if (end - p < PP_PAGE_CHARS) return 0;
        int start = get_hex(p, 2), n = get_hex(p + 2, 2), swing = get_hex(p + 4, 2), dir = get_hex(p + 6, 2), notes = 0;
        int soft = version < 2 ? 0 : version < 4 ? 1 : dir >= 0 && (dir & PP_SOFT);
        if (version >= 4 && dir >= 0) dir &= ~PP_SOFT;
        p += 8;
        if (start < 0 || n < 1 || start + n > PP_COLS) return 0;
        if (swing < PP_SWING_MIN || swing > PP_SWING_MAX || dir < 0 || dir >= PP_DIRS) return 0;
        for (int c = 0; c < PP_COLS; c++, p += 6) {
            int32_t col = get_hex(p, 6);
            if (col < 0 || col >= 1L << PP_KEYS || bits((uint32_t)col) > PP_VOICES_DRUM) return 0;
            notes += bits((uint32_t)col);
        }
        if (!soft) continue;
        if (end - p < notes * 2) return 0;
        for (int v = 0; v < notes; v++, p += 2) {
            int vel = get_hex(p, 2);
            if (vel < 0 || vel > 127) return 0;
        }
    }
    if (version >= 3) {
        if (end - p != PP_TRIG_CHARS) return 0;
        int t = get_hex(p, 2), rot = get_hex(p + 2, 2), m = get_hex(p + 4, 2);
        if (t < 0 || t >= PP_TRIGS || rot < 0 || rot >= pp_trig_len(t) || m < 0 || m >= PP_TRIG_MODES) return 0;
        p += PP_TRIG_CHARS;
    }
    return p == end ? version : 0;
}

int pp_parse(int mode, const char *s, int len)
{
    int version = s ? valid(s, len) : 0;
    if (!version) return -1;
    pp_clear(mode);
    pp_bank_t *b = &pp_bank[mode & 1];
    int count = get_hex(s + 3, 2), chain_len = get_hex(s + 9, 2);
    const char *p = s + PP_HEADER;
    for (int i = 0; i < chain_len; i++, p += 2) b->chain[i] = (uint8_t)get_hex(p, 2);
    for (int i = 0; i < count; i++) {
        pp_page_t *g = &b->pages[i];
        g->start = (uint8_t)get_hex(p, 2);
        g->len = (uint8_t)get_hex(p + 2, 2);
        g->swing = (uint8_t)get_hex(p + 4, 2);
        int dir = get_hex(p + 6, 2), soft = version < 2 ? 0 : version < 4 ? 1 : dir & PP_SOFT;
        g->dir = (uint8_t)(version >= 4 ? dir & ~PP_SOFT : dir);
        p += 8;
        for (int c = 0; c < PP_COLS; c++, p += 6) g->notes[c] = (uint32_t)get_hex(p, 6);
        if (!soft) continue;                                /* none kept: full velocity (pp_clear left none) */
        for (int c = 0; c < PP_COLS; c++) {
            uint32_t n = g->notes[c];
            for (int k = 0; n; k++, n >>= 1) if (n & 1) { pp_set_vel(mode, i, c, k, get_hex(p, 2)); p += 2; }
        }
    }
    if (version >= 3) {                                     /* older: pp_clear left no rhythm */
        b->trig = (uint8_t)get_hex(p, 2);
        b->trig_rot = (uint8_t)get_hex(p + 2, 2);
        b->trig_mode = (uint8_t)get_hex(p + 4, 2);
    }
    b->count = (uint8_t)count;
    b->sel = (uint8_t)get_hex(s + 5, 2);
    b->play_page = b->sel;
    b->pitch_key = (uint8_t)get_hex(s + 7, 2);
    b->chain_len = (uint8_t)chain_len;
    b->chain_pick = b->sel;
    return 0;
}
