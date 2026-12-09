/* See sh_edit.h.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "sh_edit.h"

static char up(char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

typedef struct { char *p, *end; } out_t;               /* end: the last byte, kept for the terminator */
static void put(out_t *o, const char *s, int upper)
{
    for (; s && *s && o->p < o->end; s++) *o->p++ = upper ? up(*s) : *s;
    *o->p = 0;
}
static int start(out_t *o, char *out, int cap) { if (cap < 1) return 0; o->p = out; o->end = out + cap - 1; *out = 0; return 1; }

/* ---- actions ---- */
static const char *const onoff_words[3] = { "toggle", "on", "off" }, *const step_words[2] = { "next", "prev" };

int sh_ed_actions(const sh_setting *s)
{
    if (s->type == SH_ONOFF) return 3;
    if (s->type == SH_CHOICE) return 2 + (s->choices ? s->n : 0);
    if (s->type == SH_NUMBER) return 2;
    return 0;
}

void sh_ed_action(const sh_setting *s, int i, uint8_t *act, int32_t *value)
{
    *value = 0;
    if (s->type == SH_ONOFF) {
        if (i == 0) *act = SH_TOGGLE;
        else { *act = SH_SETV; *value = i == 1; }
        return;
    }
    if (i == 0) { *act = SH_NEXT; return; }
    if (i == 1) { *act = SH_PREV; return; }
    *act = SH_SETV;                                    /* a choice */
    *value = s->values ? s->values[i - 2] : i - 2;
}

static const char *action_name(const sh_setting *s, int i)
{
    if (i < 0 || i >= sh_ed_actions(s)) return "";
    if (s->type == SH_ONOFF) return onoff_words[i];
    return i < 2 ? step_words[i] : s->choices[i - 2];
}
int sh_ed_action_text(const sh_setting *s, int i, char *out, int cap)
{
    out_t o;
    if (!start(&o, out, cap)) return 0;
    put(&o, action_name(s, i), 1);
    return (int)(o.p - out);
}
int sh_ed_action_word(const sh_setting *s, int i, char *out, int cap)
{
    out_t o;
    if (!start(&o, out, cap)) return 0;
    put(&o, action_name(s, i), 0);                     /* a choice's name as declared (the parser ignores case) */
    return (int)(o.p - out);
}

int sh_ed_action_of(const sh_setting *s, const sh_map_t *m)
{
    for (int i = 0; i < sh_ed_actions(s); i++) {
        uint8_t a; int32_t v;
        sh_ed_action(s, i, &a, &v);
        if (a == m->act && (a != SH_SETV || v == m->value)) return i;
    }
    return -1;
}

/* ---- the table ---- */
int sh_ed_same_setting(const sh_setting *a, const sh_setting *b)
{
    return sh_same_ci(a->feature, b->feature) && sh_same_ci(a->id, b->id);
}

const sh_map_t *sh_ed_find_target(const sh_table *t, const sh_setting *s, int action)
{
    if (!t) return 0;
    for (int i = 0; i < t->n; i++)
        if (sh_ed_same_setting(&t->m[i].s, s) && sh_ed_action_of(s, &t->m[i]) == action) return &t->m[i];
    return 0;
}

int sh_ed_count(const sh_table *t, const sh_setting *s)
{
    int n = 0;
    for (int i = 0; t && i < t->n; i++) n += sh_ed_same_setting(&t->m[i].s, s);
    return n;
}

const sh_map_t *sh_ed_first(const sh_table *t, const sh_setting *s)
{
    for (int i = 0; t && i < t->n; i++) if (sh_ed_same_setting(&t->m[i].s, s)) return &t->m[i];
    return 0;
}

int sh_ed_chord_text(int hold, int key, char *out, int cap)
{
    out_t o;
    if (!start(&o, out, cap)) return 0;
    put(&o, sh_key_name(hold), 1);
    put(&o, "+", 0);
    put(&o, sh_key_name(key), 1);
    return (int)(o.p - out);
}

/* ---- the recorder ---- */
void sh_rec_start(sh_rec_t *r) { r->on = 1; r->hold = 0; r->key = 0; r->result = SH_REC_NONE; }

int sh_rec_owns(const sh_rec_t *r, int code, int pressed)
{
    if (code < 0 || code >= SH_CODES) return 0;
    return pressed ? r->on : r->taken[code];
}

int sh_rec_key(sh_rec_t *r, int code, int pressed, int shift)
{
    if (code < 0 || code >= SH_CODES) return 0;
    if (!pressed) {                                    /* a release goes where its press went */
        if (!r->taken[code]) return 0;
        r->taken[code] = 0;
        if (code + 1 == r->hold) r->hold = 0;          /* let go of the hold key: start the chord again */
        return 1;
    }
    if (!r->on || code == SH_SHIFT) return 0;          /* Shift is part of the chord: it passes */
    r->taken[code] = 1;
    if (!shift) { r->on = 0; r->result = SH_REC_CANCEL; return 1; }
    if (code + 1 == r->hold) return 1;                 /* (repeat) */
    if (!sh_key_name(code)) { r->result = SH_REC_NONAME; return 1; }
    if (!r->hold) { r->hold = (uint8_t)(code + 1); r->result = SH_REC_NONE; return 1; }
    r->key = (uint8_t)code; r->on = 0; r->result = SH_REC_DONE;
    return 1;
}

/* ---- shortcuts.txt ---- */
int sh_ed_line_text(char *out, int cap, int hold, int key, const sh_setting *s, int action)
{
    out_t o;
    if (!start(&o, out, cap)) return 0;
    char w[40];
    put(&o, "SHIFT + ", 0); put(&o, sh_key_name(hold), 0); put(&o, " + ", 0); put(&o, sh_key_name(key), 0);
    put(&o, " = ", 0);
    for (const char *f = s->feature; f && *f && o.p < o.end; f++) *o.p++ = low(*f);
    *o.p = 0;
    put(&o, ".", 0);
    for (const char *f = s->id; f && *f && o.p < o.end; f++) *o.p++ = low(*f);
    *o.p = 0;
    put(&o, " ", 0);
    sh_ed_action_word(s, action, w, sizeof w);
    put(&o, w, 0);
    return (int)(o.p - out);
}

int sh_ed_delete_line(char *text, int len, int line)
{
    int at = 0, n = 1;
    if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) at = 3;   /* the BOM stays */
    while (n < line && at < len) { if (text[at++] == '\n') n++; }
    if (n != line || at >= len) return len;            /* no such line */
    int end = at;
    while (end < len && text[end] != '\n') end++;
    if (end < len) end++;                              /* and its newline */
    for (int i = 0; end + i < len; i++) text[at + i] = text[end + i];
    return len - (end - at);
}

int sh_ed_clear(char *text, int len, const sh_table *t, const sh_setting *s, int action)
{
    const sh_map_t *m = sh_ed_find_target(t, s, action);
    return m ? sh_ed_delete_line(text, len, m->line) : len;
}

int sh_ed_assign(char *text, int len, int cap, const sh_table *t, const sh_setting *s, int action, int hold, int key)
{
    char line[120];
    int n = sh_ed_line_text(line, sizeof line, hold, key, s, action);
    const sh_map_t *mine = sh_ed_find_target(t, s, action), *other = t ? sh_find(t, hold, key) : 0;
    int a = mine ? mine->line : 0, b = other && other != mine ? other->line : 0;
    if (a < b) { int x = a; a = b; b = x; }            /* the later line first: the earlier one's number holds */
    int after = len;
    if (a) after = sh_ed_delete_line(text, after, a);
    if (b) after = sh_ed_delete_line(text, after, b);
    int nl = after > 0 && text[after - 1] != '\n';     /* the last line had no newline */
    if (after + nl + n + 1 > cap) return -1;          /* the deletions stand: the caller reloads the file */
    if (nl) text[after++] = '\n';
    for (int i = 0; i < n; i++) text[after++] = line[i];
    text[after++] = '\n';
    return after;
}
