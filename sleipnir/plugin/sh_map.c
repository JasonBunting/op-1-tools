/* See sh_map.h.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "sh_map.h"

static const struct { const char *name; uint8_t code; } keys[] = {
    { "HELP", 0x00 }, { "TEMPO", 0x01 }, { "METRONOME", 0x01 }, { "SYNTH", 0x02 }, { "DRUM", 0x03 },
    { "TAPE", 0x04 }, { "MIXER", 0x05 }, { "T1", 0x06 }, { "T2", 0x07 }, { "T3", 0x08 }, { "T4", 0x09 },
    { "LIFT", 0x0A }, { "DROP", 0x0B }, { "SPLIT", 0x0C }, { "SCISSORS", 0x0C },
    { "1", 0x2D }, { "2", 0x2E }, { "3", 0x2F }, { "4", 0x10 }, { "5", 0x11 }, { "6", 0x12 }, { "7", 0x13 },
    { "8", 0x14 }, { "SEQ", 0x15 }, { "REC", 0x21 }, { "PLAY", 0x22 }, { "STOP", 0x23 }, { "LEFT", 0x24 },
    { "RIGHT", 0x25 }, { "MIC", 0x2B }, { "COM", 0x2C }, { "BLUE", 0x3B }, { "GREEN", 0x3C }, { "WHITE", 0x3D },
    { "ORANGE", 0x3E }, { "RED", 0x3E },
};
#define N_KEYS ((int)(sizeof keys / sizeof keys[0]))

static char up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

/* a name of len characters equals the terminated z, case ignored */
static int eq_n(const char *a, int len, const char *z)
{
    int i = 0;
    for (; i < len; i++) if (!z[i] || up(a[i]) != up(z[i])) return 0;
    return !z[i];
}

int sh_same_ci(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && up(*a) == up(*b)) { a++; b++; }
    return !*a && !*b;
}

int sh_key_code(const char *name, int len)
{
    for (int i = 0; i < N_KEYS; i++) if (eq_n(name, len, keys[i].name)) return keys[i].code;
    return -1;
}

const char *sh_key_name(int code)
{
    for (int i = 0; i < N_KEYS; i++) if (keys[i].code == code) return keys[i].name;
    return 0;
}

/* ---- text out ---- */
typedef struct { char *p, *end; } out_t;               /* end: the last byte, kept for the terminator */
static void put_n(out_t *o, const char *s, int n) { for (int i = 0; i < n && o->p < o->end; i++) *o->p++ = s[i]; *o->p = 0; }
static void put(out_t *o, const char *s) { if (s) put_n(o, s, slen(s)); }
static void put_up(out_t *o, const char *s) { for (; s && *s && o->p < o->end; s++) *o->p++ = up(*s); *o->p = 0; }
static void put_int(out_t *o, int32_t v)
{
    char b[12];
    int n = 0;
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    do { b[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) put(o, "-");
    while (n) put_n(o, &b[--n], 1);
}
static void pad_to(out_t *o, char *start, int col) { while (o->p - start < col && o->p < o->end) put(o, " "); }

static int choice_index(const sh_setting *s, int32_t v)
{
    if (!s->values) return v >= 0 && v < s->n ? (int)v : -1;
    for (int i = 0; i < s->n; i++) if (s->values[i] == v) return i;
    return -1;
}
static int32_t choice_value(const sh_setting *s, int i) { return s->values ? s->values[i] : i; }

int sh_value_text(const sh_setting *s, int32_t v, char *out, int cap)
{
    if (cap < 1) return 0;
    out_t o = { out, out + cap - 1 };
    *out = 0;
    if (s->type == SH_ONOFF) put(&o, v ? "ON" : "OFF");
    else if (s->type == SH_CHOICE) { int i = choice_index(s, v); if (i >= 0 && s->choices) put_up(&o, s->choices[i]); else put_int(&o, v); }
    else put_int(&o, v);
    return (int)(o.p - out);
}

int32_t sh_apply(const sh_map_t *m, int32_t cur)
{
    const sh_setting *s = &m->s;
    if (m->act == SH_SETV) return m->value;
    if (s->type == SH_ONOFF) return !cur;
    int dir = m->act == SH_PREV ? -1 : 1;
    if (s->type == SH_CHOICE) {
        if (!s->n) return cur;
        int i = choice_index(s, cur);
        i = i < 0 ? 0 : (i + dir + s->n) % s->n;
        return choice_value(s, i);
    }
    int32_t step = s->step > 0 ? s->step : 1, v = cur + dir * step;
    return v < s->min ? s->min : v > s->max ? s->max : v;
}

const sh_map_t *sh_find(const sh_table *t, int hold, int key)
{
    for (int i = 0; i < t->n; i++) if (t->m[i].hold == hold && t->m[i].key == key) return &t->m[i];
    return 0;
}

/* ---- parsing ---- */
static void copy_setting(sh_setting *d, const sh_setting *s)
{
    const char *a = (const char *)s;
    char *b = (char *)d;
    for (int i = 0; i < (int)sizeof *s; i++) b[i] = a[i];
}

const char *(*sh_renamed)(const char *name);

static int find_in(sh_info_fn info, const char *f, int fl, const char *id, int il, sh_setting *out)
{
    for (int i = 0; info(i, out) == 0; i++)
        if (out->feature && out->id && eq_n(f, fl, out->feature) && eq_n(id, il, out->id)) return 0;
    return -1;
}
static int find_setting(sh_info_fn info, const char *f, int fl, const char *id, int il, sh_setting *out)
{
    if (!find_in(info, f, fl, id, il, out)) return 0;
    if (!sh_renamed || fl < 1 || fl > 15) return -1;
    char old[16];                                     /* a renamed plugin: its new name */
    for (int i = 0; i < fl; i++) old[i] = f[i];
    old[fl] = 0;
    const char *now = sh_renamed(old);
    int nl = 0;
    while (now && now[nl]) nl++;
    return now ? find_in(info, now, nl, id, il, out) : -1;
}

static int parse_int(const char *s, int n, int32_t *v)
{
    int i = 0, neg = 0;
    uint32_t x = 0;
    if (i < n && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
    if (i >= n) return -1;
    for (; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        if (x > 214748364) return -1;
        x = x * 10 + (uint32_t)(s[i] - '0');
        if (x > 0x7FFFFFFF) return -1;
    }
    *v = (int32_t)(neg ? -x : x);
    return 0;
}

static void trim(const char **s, int *n)
{
    while (*n && is_space(**s)) { (*s)++; (*n)--; }
    while (*n && is_space((*s)[*n - 1])) (*n)--;
}

static int fail(out_t *o, int line, const char *a, const char *b, int bn, const char *c)
{
    put(o, "line "); put_int(o, line); put(o, ": "); put(o, a);
    if (b) put_n(o, b, bn);
    put(o, c); put(o, "\n");
    return 1;
}

/* one line (no comment, trimmed, not empty) -> 0, or 1 and an error written */
static int parse_line(const char *s, int n, int line, sh_table *t, sh_info_fn info, out_t *o)
{
    int eq = 0;
    while (eq < n && s[eq] != '=') eq++;
    if (eq >= n) return fail(o, line, "no '=': write SHIFT + MIC + T1 = keyvel.on toggle", 0, 0, "");
    int code[4], nk = 0, at = 0;
    while (at <= eq) {                                         /* the keys, between '+' */
        int b = at;
        while (at < eq && s[at] != '+') at++;
        const char *k = s + b;
        int kl = at - b;
        trim(&k, &kl);
        at++;
        if (!kl) return fail(o, line, "a key is missing before '='", 0, 0, "");
        if (!nk && eq_n(k, kl, "SHIFT")) continue;
        int c = sh_key_code(k, kl);
        if (c < 0) return fail(o, line, "unknown key '", k, kl, "' (keys: T1-T4, 1-8, MIC, COM, SEQ, REC, PLAY, STOP, ...)");
        if (nk >= 2) return fail(o, line, "too many keys: write SHIFT + HOLD + KEY", 0, 0, "");
        code[nk++] = c;
    }
    if (nk < 2) return fail(o, line, "two keys are needed after SHIFT: a key to hold and a key to tap", 0, 0, "");
    if (code[0] == code[1]) return fail(o, line, "the key to hold and the key to tap are the same", 0, 0, "");
    const char *r = s + eq + 1;
    int rl = n - eq - 1;
    trim(&r, &rl);
    int sp = 0;
    while (sp < rl && !is_space(r[sp])) sp++;
    int dot = 0;
    while (dot < sp && r[dot] != '.') dot++;
    if (!sp) return fail(o, line, "a setting is missing after '='", 0, 0, "");
    if (dot >= sp || !dot || dot == sp - 1) return fail(o, line, "'", r, sp, "' is not plugin.setting (see available.txt)");
    const char *a = r + sp;
    int al = rl - sp;
    trim(&a, &al);
    sh_setting st;
    if (find_setting(info, r, dot, r + dot + 1, sp - dot - 1, &st)) return fail(o, line, "no setting '", r, sp, "' (see available.txt)");
    if (!al) return fail(o, line, "an action is missing after '", r, sp, "'");
    int act = 0;
    int32_t v = 0;
    if (st.type == SH_ONOFF) {
        if (eq_n(a, al, "toggle")) act = SH_TOGGLE;
        else if (eq_n(a, al, "on")) { act = SH_SETV; v = 1; }
        else if (eq_n(a, al, "off")) act = SH_SETV;
        else return fail(o, line, "'", a, al, "' for an on / off setting: write toggle, on or off");
    } else if (eq_n(a, al, "next")) act = SH_NEXT;
    else if (eq_n(a, al, "prev")) act = SH_PREV;
    else if (st.type == SH_CHOICE) {
        for (int i = 0; i < st.n && !act; i++)
            if (st.choices && eq_n(a, al, st.choices[i])) { act = SH_SETV; v = choice_value(&st, i); }
        if (!act) return fail(o, line, "'", a, al, "' is not one of its choices (see available.txt)");
    } else if (st.type == SH_NUMBER) {
        if (parse_int(a, al, &v)) return fail(o, line, "'", a, al, "' is not next, prev or a number");
        if (v < st.min || v > st.max) return fail(o, line, "'", a, al, "' is outside the setting's range (see available.txt)");
        act = SH_SETV;
    } else return fail(o, line, "that setting can't be changed by a shortcut", 0, 0, "");
    if (sh_find(t, code[0], code[1])) return fail(o, line, "this chord is already used on an earlier line", 0, 0, "");
    if (t->n >= SH_MAPS) return fail(o, line, "more than 32 shortcuts", 0, 0, "");
    sh_map_t *m = &t->m[t->n++];
    m->hold = (uint8_t)code[0]; m->key = (uint8_t)code[1]; m->act = (uint8_t)act; m->pad = 0; m->value = v;
    m->line = (uint16_t)line; m->pad2 = 0;
    copy_setting(&m->s, &st);
    t->holds[code[0] >> 5] |= 1u << (code[0] & 31);
    return 0;
}

int sh_parse(const char *text, int len, sh_table *t, sh_info_fn info, char *err, int cap)
{
    out_t o = { err, err + (cap > 0 ? cap - 1 : 0) };
    if (cap > 0) *err = 0;
    t->n = 0;
    t->holds[0] = t->holds[1] = 0;
    int errors = 0, line = 0, at = 0;
    if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) at = 3;   /* Notepad's BOM */
    while (at < len) {
        int b = at;
        while (at < len && text[at] != '\n') at++;
        line++;
        const char *s = text + b;
        int n = at - b, c = 0;
        at++;
        while (c < n && s[c] != '#') c++;
        n = c;
        trim(&s, &n);
        if (n) errors += parse_line(s, n, line, t, info, &o);
    }
    return errors;
}

/* ---- available.txt ---- */
int sh_available(sh_info_fn info, char *out, int cap)
{
    if (cap < 1) return 0;
    out_t o = { out, out + cap - 1 };
    *out = 0;
    put(&o, "# Every setting a shortcut can change. Sleipnir writes this file when the OP-1 starts.\n"
            "# Use one in shortcuts.txt like this:  SHIFT + MIC + T1 = keyvel.on toggle\n");
    const char *last = 0;
    sh_setting s;
    for (int i = 0; info(i, &s) == 0; i++) {
        if (!s.feature || !s.id || s.type < SH_ONOFF || s.type > SH_NUMBER) continue;
        if (!last || !sh_same_ci(last, s.feature)) {
            put(&o, "\n");
            if (s.title && *s.title) put_up(&o, s.title); else put_up(&o, s.feature);
            put(&o, "\n");
            last = s.feature;
        }
        char *start = o.p;
        put(&o, s.feature); put(&o, "."); put(&o, s.id);
        pad_to(&o, start, 24);
        put_up(&o, s.label);
        pad_to(&o, start, 40);
        if (s.type == SH_ONOFF) put(&o, "on / off: toggle, on, off");
        else if (s.type == SH_CHOICE) {
            put(&o, "choice: next, prev");
            for (int k = 0; k < s.n && s.choices; k++) { put(&o, ", "); put_up(&o, s.choices[k]); }
        } else {
            put(&o, "number "); put_int(&o, s.min); put(&o, " to "); put_int(&o, s.max);
            if (s.step > 1) { put(&o, " in steps of "); put_int(&o, s.step); }
            put(&o, ": next, prev, or a number");
        }
        put(&o, "\n");
    }
    return (int)(o.p - out);
}
