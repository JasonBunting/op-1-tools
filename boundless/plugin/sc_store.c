/* See sc_player.h: one mode's grid as checked, versioned text. Text is hex only, so it is safe inside the SQL the saver
 * builds. Layout, every number hex:
 *   "SC1" pitch_key (2) swing (2) steps (3): how many steps hold notes
 *   then for each such step, in order: its number (3), plus 800 when velocities follow; its notes (6); then, if so, a
 *   velocity for each of its notes, lowest key first (2 each, 00: full)
 *   then the sum of all the characters before it (4).
 * Steps with only full-velocity notes write no velocities at all.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")      /* the firmware has no memcpy / memset */
#include "sc_player.h"

#define SC_HEADER 10
#define SC_CHECK  4
#define SC_VELS   0x800

static char *put_hex(char *p, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) {
        int d = v >> (i * 4) & 15;
        *p++ = (char)(d < 10 ? '0' + d : 'A' + d - 10);
    }
    return p;
}
static int32_t get_hex(const char *p, int digits)       /* -1 on anything that isn't an upper-case hex digit */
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
static int soft(int mode, int step)                     /* any note below full velocity */
{
    uint32_t n = sc_bank[mode & 1].steps[step];
    for (int k = 0; n; k++, n >>= 1) if ((n & 1) && sc_vel(mode, step, k) < SC_VELOCITY) return 1;
    return 0;
}

int sc_serialize(int mode, char *out, int cap)
{
    const sc_bank_t *b = &sc_bank[mode & 1];
    int used = 0, need = SC_HEADER + SC_CHECK;
    for (int s = 0; s < SC_STEPS; s++) {
        if (!b->steps[s]) continue;
        used++;
        need += 9 + (soft(mode, s) ? bits(b->steps[s]) * 2 : 0);
    }
    if (cap < need) return 0;
    char *p = out;
    *p++ = 'S'; *p++ = 'C'; *p++ = '1';
    p = put_hex(p, b->pitch_key, 2);
    p = put_hex(p, b->swing, 2);
    p = put_hex(p, (uint32_t)used, 3);
    for (int s = 0; s < SC_STEPS; s++) {
        uint32_t n = b->steps[s];
        if (!n) continue;
        int vels = soft(mode, s);
        p = put_hex(p, (uint32_t)s | (vels ? SC_VELS : 0), 3);
        p = put_hex(p, n, 6);
        if (!vels) continue;
        for (int k = 0; n; k++, n >>= 1)
            if (n & 1) { int v = sc_vel(mode, s, k); p = put_hex(p, v < SC_VELOCITY ? (uint32_t)v : 0, 2); }
    }
    p = put_hex(p, sum_chars(out, (int)(p - out)), SC_CHECK);
    return (int)(p - out);
}

/* 1 once everything in it is checked; nothing changes here, so a rejected save leaves the current work alone */
static int valid(const char *s, int len)
{
    if (len < SC_HEADER + SC_CHECK || s[0] != 'S' || s[1] != 'C' || s[2] != '1') return 0;
    int pitch = get_hex(s + 3, 2), swing = get_hex(s + 5, 2), used = get_hex(s + 7, 3);
    if (pitch < 0 || pitch >= SC_KEYS || swing < SC_SWING_MIN || swing > SC_SWING_MAX || used < 0 || used > SC_STEPS) return 0;
    if (get_hex(s + len - SC_CHECK, SC_CHECK) != (int32_t)sum_chars(s, len - SC_CHECK)) return 0;
    const char *p = s + SC_HEADER, *end = s + len - SC_CHECK;
    int prev = -1, total = 0;
    for (int i = 0; i < used; i++) {
        if (end - p < 9) return 0;
        int field = get_hex(p, 3), step = field & ~SC_VELS;
        int32_t n = get_hex(p + 3, 6);
        p += 9;
        if (field < 0 || step <= prev || step >= SC_STEPS || n <= 0 || bits((uint32_t)n) > SC_VOICES_DRUM) return 0;
        prev = step;
        total += bits((uint32_t)n);
        if (!(field & SC_VELS)) continue;
        int k = bits((uint32_t)n);
        if (end - p < k * 2) return 0;
        for (; k; k--, p += 2) {
            int v = get_hex(p, 2);
            if (v < 0 || v > 127) return 0;
        }
    }
    return p == end && total <= SC_NOTES_MAX;
}

int sc_parse(int mode, const char *s, int len)
{
    if (!s || !valid(s, len)) return -1;
    sc_clear(mode);
    sc_bank_t *b = &sc_bank[mode & 1];
    b->pitch_key = (uint8_t)get_hex(s + 3, 2);
    b->swing = (uint8_t)get_hex(s + 5, 2);
    int used = get_hex(s + 7, 3), last = -1;
    const char *p = s + SC_HEADER;
    for (int i = 0; i < used; i++) {
        int field = get_hex(p, 3), step = field & ~SC_VELS;
        uint32_t n = (uint32_t)get_hex(p + 3, 6);
        p += 9;
        b->steps[step] = n;
        b->total = (uint16_t)(b->total + bits(n));
        last = step;
        if (!(field & SC_VELS)) continue;
        for (int k = 0; n; k++, n >>= 1) {
            if (!(n & 1)) continue;
            int v = get_hex(p, 2);
            p += 2;
            if (v > 0 && v < SC_VELOCITY) {                 /* in order, so each goes on the end */
                b->vcode[b->vcount] = (uint16_t)(step << 5 | k);
                b->vval[b->vcount] = (uint8_t)v;
                b->vcount++;
            }
        }
    }
    b->end = (uint16_t)(last < 0 ? SC_BAR : (last / SC_BAR + 1) * SC_BAR);
    return 0;
}
