/* Host test of Sleipnir's chords and shortcuts.txt.
 *   gcc -Wall -I sleipnir/plugin sleipnir/plugin/test/host_test.c sleipnir/plugin/sh_chord.c sleipnir/plugin/sh_map.c sleipnir/plugin/sh_edit.c -o /tmp/sh_test && /tmp/sh_test
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <string.h>
#include "sh_chord.h"
#include "sh_map.h"
#include "sh_edit.h"

#define MIC 0x2B
#define STOP 0x23
#define T1  0x06
#define T2  0x07
#define SHIFT 0x26
static int failures, ran, ran_hold;
static int act(int hold, int code) { if (code != T1) return 0; ran++; ran_hold = hold; return 1; }
static void check(const char *what, long got, long want)
{
    if (got != want) { printf("FAIL: %s: got %ld, want %ld\n", what, got, want); failures++; }
}
static void check_has(const char *what, const char *text, const char *part)
{
    if (!strstr(text, part)) { printf("FAIL: %s: \"%s\" lacks \"%s\"\n", what, text, part); failures++; }
}

/* settings as a few plugins declare them */
static const char *const curves[] = { "Soft", "Medium", "Hard" };
static const int32_t curve_vals[] = { 10, 20, 30 };
static const char *const modes[] = { "LP IV", "HP" };
static const sh_setting settings[] = {
    { "keyvel", "KEYVEL", "on", "velocity", 0, 0, 0, 0, 1, 1, SH_ONOFF, 0 },
    { "keyvel", "KEYVEL", "curve", "curve", curves, curve_vals, 20, 0, 0, 0, SH_CHOICE, 3 },
    { "filt", "", "mode", "mode", modes, 0, 0, 0, 0, 0, SH_CHOICE, 2 },
    { "filt", "", "depth", "depth", 0, 0, 50, 0, 100, 5, SH_NUMBER, 0 },
};
static int info(int i, sh_setting *out)
{
    if (i < 0 || i >= (int)(sizeof settings / sizeof settings[0])) return -1;
    *out = settings[i];
    return 0;
}

static void chords(void)
{
    sh_chord_t c;
    uint32_t holds[2] = { 0, 0 };
    holds[MIC >> 5] |= 1u << (MIC & 31);
    holds[STOP >> 5] |= 1u << (STOP & 31);
    memset(&c, 0, sizeof c);
    check("T1 alone passes", sh_key(&c, T1, 1, 0, holds, act), 0);
    check("T1 release passes", sh_key(&c, T1, 0, 0, holds, act), 0);
    check("mic alone passes", sh_key(&c, MIC, 1, 0, holds, act), 0);
    check("mic release passes", sh_key(&c, MIC, 0, 0, holds, act), 0);
    check("shift passes", sh_key(&c, SHIFT, 1, 1, holds, act), 0);
    check("shift + mic taken", sh_key(&c, MIC, 1, 1, holds, act), 1);
    check("T1 taken", sh_key(&c, T1, 1, 1, holds, act), 1);
    check("action ran", ran, 1);
    check("with mic", ran_hold, MIC);
    check("T1 release taken", sh_key(&c, T1, 0, 1, holds, act), 1);
    check("T2 has no action: passes", sh_key(&c, T2, 1, 1, holds, act), 0);
    check("T2 release passes", sh_key(&c, T2, 0, 1, holds, act), 0);
    check("stop while mic is the hold: an action key, none", sh_key(&c, STOP, 1, 1, holds, act), 0);
    sh_key(&c, STOP, 0, 1, holds, act);
    check("mic release taken", sh_key(&c, MIC, 0, 1, holds, act), 1);
    check("chord over: T1 passes", sh_key(&c, T1, 1, 1, holds, act), 0);
    sh_key(&c, T1, 0, 1, holds, act);
    check("shift + stop taken", sh_key(&c, STOP, 1, 1, holds, act), 1);
    check("T1 with stop", sh_key(&c, T1, 1, 1, holds, act), 1);
    check("with stop", ran_hold, STOP);
    check("stop up", sh_key(&c, STOP, 0, 1, holds, act), 1);
    check("T1 release after stop up: still taken", sh_key(&c, T1, 0, 1, holds, act), 1);
    check("shift + T2 (not a hold key) passes", sh_key(&c, T2, 1, 1, holds, act), 0);
    sh_key(&c, T2, 0, 1, holds, act);
    check("chords so far: nothing to replay", c.replay, 0);

    /* Shift + a hold key alone (Shift + Help when Help holds shortcuts): replayed on release */
    check("shift + mic alone: taken", sh_key(&c, MIC, 1, 1, holds, act), 1);
    check("mic up: taken", sh_key(&c, MIC, 0, 1, holds, act), 1);
    check("mic up: replay mic", c.replay, MIC + 1);
    check("shift still down", c.replay_shift, 1);
    c.replay = 0;
    c.pass = MIC + 1;                       /* the plugin pushes Shift + mic */
    check("pushed mic press passes", sh_key(&c, MIC, 1, 1, holds, act), 0);
    check("pass used up", c.pass, 0);
    check("pushed mic release passes", sh_key(&c, MIC, 0, 1, holds, act), 0);
    check("no replay of the replay", c.replay, 0);
    check("next shift + mic: a chord again", sh_key(&c, MIC, 1, 1, holds, act), 1);
    check("shift let go first", sh_key(&c, MIC, 0, 0, holds, act), 1);
    check("replay, shift up", c.replay_shift, 0);
    c.replay = 0;

    /* a key pressed in between (an action or not) means the hold key was used: no replay */
    sh_key(&c, MIC, 1, 1, holds, act);
    check("T2 (no action) passes", sh_key(&c, T2, 1, 1, holds, act), 0);
    sh_key(&c, T2, 0, 1, holds, act);
    sh_key(&c, MIC, 0, 1, holds, act);
    check("used: no replay", c.replay, 0);
}

static void parsing(void)
{
    static sh_table t;
    char err[2048];
    const char *good =
        "\xEF\xBB\xBF# notes\n"
        "SHIFT + MIC + T1 = keyvel.on toggle\r\n"
        "  mic + t2 = KEYVEL.CURVE next   # a note\n"
        "\n"
        "STOP + 1 = keyvel.curve hard\n"
        "STOP + 2 = filt.mode lp iv\n"
        "STOP + 3 = filt.depth 75\n"
        "STOP + 4 = filt.depth prev\n"
        "SHIFT + COM + BLUE = keyvel.on off\n";
    check("good: no errors", sh_parse(good, (int)strlen(good), &t, info, err, sizeof err), 0);
    check("good: error text empty", err[0], 0);
    check("good: 7 shortcuts", t.n, 7);
    check("mic is a hold key", t.holds[MIC >> 5] >> (MIC & 31) & 1, 1);
    check("stop is a hold key", t.holds[STOP >> 5] >> (STOP & 31) & 1, 1);
    check("T1 is not", t.holds[0] >> T1 & 1, 0);
    const sh_map_t *m = sh_find(&t, MIC, T1);
    check("mic + T1 found", m != 0, 1);
    if (m) { check("toggle on", sh_apply(m, 0), 1); check("toggle off", sh_apply(m, 1), 0); }
    m = sh_find(&t, MIC, T2);
    if (m) {
        check("curve next from medium", sh_apply(m, 20), 30);
        check("curve next wraps", sh_apply(m, 30), 10);
        check("curve next from unknown", sh_apply(m, 99), 10);
    } else check("mic + T2 found", 0, 1);
    m = sh_find(&t, STOP, 0x2D);
    check("stop + 1: hard", m ? sh_apply(m, 10) : -1, 30);
    m = sh_find(&t, STOP, 0x2E);
    check("stop + 2: LP IV is index 0", m ? sh_apply(m, 1) : -1, 0);
    m = sh_find(&t, STOP, 0x2F);
    check("stop + 3: 75", m ? sh_apply(m, 0) : -1, 75);
    m = sh_find(&t, STOP, 0x10);
    check("stop + 4: prev by a step", m ? sh_apply(m, 50) : -1, 45);
    check("prev stops at min", m ? sh_apply(m, 2) : -1, 0);
    char v[32];
    sh_value_text(&settings[1], 30, v, sizeof v);
    check_has("value text: choice", v, "HARD");
    sh_value_text(&settings[0], 1, v, sizeof v);
    check_has("value text: on", v, "ON");
    sh_value_text(&settings[3], -5, v, sizeof v);
    check_has("value text: number", v, "-5");

    const char *bad =
        "MIC + T1 keyvel.on toggle\n"            /* 1: no = */
        "MIC + T9 = keyvel.on toggle\n"          /* 2: unknown key */
        "T1 = keyvel.on toggle\n"                /* 3: one key */
        "MIC + T1 = nothing.here toggle\n"       /* 4: no setting */
        "MIC + T1 = keyvel.on next\n"            /* 5: wrong action for on / off */
        "MIC + T1 = keyvel.curve loud\n"         /* 6: not a choice */
        "MIC + T1 = filt.depth 101\n"            /* 7: out of range */
        "MIC + T1 = filt.depth\n"                /* 8: no action */
        "MIC + T1 = keyvel.on on\n"              /* 9: fine */
        "MIC + T1 = keyvel.on off\n"             /* 10: used twice */
        "MIC + MIC = keyvel.on off\n"            /* 11: same key */
        "MIC + T2 = keyvel toggle\n"             /* 12: not plugin.setting */
        "SHIFT + MIC + T2 + T3 = keyvel.on on\n";   /* 13: too many keys */
    check("bad: 12 errors", sh_parse(bad, (int)strlen(bad), &t, info, err, sizeof err), 12);
    check("bad: one shortcut kept", t.n, 1);
    check_has("line 1", err, "line 1: no '='");
    check_has("line 2", err, "line 2: unknown key 'T9'");
    check_has("line 3", err, "line 3: two keys");
    check_has("line 4", err, "line 4: no setting 'nothing.here'");
    check_has("line 5", err, "line 5: 'next' for an on / off");
    check_has("line 6", err, "line 6: 'loud' is not one of its choices");
    check_has("line 7", err, "line 7: '101' is outside");
    check_has("line 8", err, "line 8: an action is missing");
    check_has("line 10", err, "line 10: this chord is already used");
    check_has("line 11", err, "line 11: the key to hold and the key to tap are the same");
    check_has("line 12", err, "line 12: 'keyvel' is not plugin.setting");
    check_has("line 13", err, "line 13: too many keys");
    char small[20];
    sh_parse(bad, (int)strlen(bad), &t, info, small, sizeof small);
    check("errors cut at cap", (long)strlen(small), 19);

    static char avail[4096];
    int n = sh_available(info, avail, sizeof avail);
    check("available: length", n, (long)strlen(avail));
    check_has("available: group", avail, "\nKEYVEL\n");
    check_has("available: untitled group", avail, "\nFILT\n");
    check_has("available: on / off", avail, "keyvel.on               VELOCITY        on / off: toggle, on, off");
    check_has("available: choices", avail, "choice: next, prev, SOFT, MEDIUM, HARD");
    check_has("available: number", avail, "number 0 to 100 in steps of 5: next, prev, or a number");
    char tiny[30];
    check("available cut", sh_available(info, tiny, sizeof tiny), 29);
}

static void check_str(const char *what, const char *got, const char *want)
{
    if (strcmp(got, want)) { printf("FAIL: %s:\n  got  \"%s\"\n  want \"%s\"\n", what, got, want); failures++; }
}

static void editing(void)
{
    char b[256];
    /* actions */
    check("on / off: 3 actions", sh_ed_actions(&settings[0]), 3);
    check("choice: next, prev + 3", sh_ed_actions(&settings[1]), 5);
    check("number: 2", sh_ed_actions(&settings[3]), 2);
    sh_ed_action_text(&settings[1], 4, b, sizeof b); check_str("choice text", b, "HARD");
    sh_ed_action_word(&settings[2], 2, b, sizeof b); check_str("choice word as declared", b, "LP IV");
    uint8_t a; int32_t v;
    sh_ed_action(&settings[1], 3, &a, &v); check("medium: set 20", a == SH_SETV && v == 20, 1);
    sh_ed_action(&settings[0], 2, &a, &v); check("off: set 0", a == SH_SETV && v == 0, 1);
    sh_ed_line_text(b, sizeof b, MIC, T1, &settings[0], 0);
    check_str("line text", b, "SHIFT + MIC + T1 = keyvel.on toggle");
    sh_ed_chord_text(STOP, 0x3E, b, sizeof b); check_str("chord text", b, "STOP+ORANGE");

    /* lines */
    strcpy(b, "a\nb\nc");
    check("delete middle", sh_ed_delete_line(b, 5, 2), 3); b[3] = 0; check_str("after middle", b, "a\nc");
    strcpy(b, "a\nb\nc");
    check("delete last", sh_ed_delete_line(b, 5, 3), 4); b[4] = 0; check_str("after last", b, "a\nb\n");
    strcpy(b, "a\nb");
    check("delete past the end: nothing", sh_ed_delete_line(b, 3, 5), 3);
    strcpy(b, "\xEF\xBB\xBF" "a\nb\n");
    check("delete line 1 keeps the BOM", sh_ed_delete_line(b, 7, 1), 5); b[5] = 0; check_str("BOM kept", b, "\xEF\xBB\xBF" "b\n");

    /* assign, replace, take over, clear: the text, then parsed again */
    static sh_table t;
    char err[512], txt[512];
    strcpy(txt, "# mine\nSHIFT + MIC + T1 = keyvel.on toggle\nMIC + T2 = keyvel.curve next\nbroken line");
    int n = (int)strlen(txt);
    sh_parse(txt, n, &t, info, err, sizeof err);
    check("two shortcuts", t.n, 2);
    check("lines kept", t.m[0].line * 10 + t.m[1].line, 23);
    n = sh_ed_assign(txt, n, sizeof txt, &t, &settings[3], 0, STOP, 0x2D);   /* new: filt.depth next on STOP+1 */
    txt[n] = 0;
    check_str("new line appended", txt, "# mine\nSHIFT + MIC + T1 = keyvel.on toggle\nMIC + T2 = keyvel.curve next\nbroken line\n"
                                        "SHIFT + STOP + 1 = filt.depth next\n");
    sh_parse(txt, n, &t, info, err, sizeof err);
    check("three shortcuts", t.n, 3);
    n = sh_ed_assign(txt, n, sizeof txt, &t, &settings[0], 0, MIC, 0x3B);    /* keyvel toggle moves to MIC+BLUE */
    txt[n] = 0;
    check_str("own line replaced", txt, "# mine\nMIC + T2 = keyvel.curve next\nbroken line\n"
                                        "SHIFT + STOP + 1 = filt.depth next\nSHIFT + MIC + BLUE = keyvel.on toggle\n");
    sh_parse(txt, n, &t, info, err, sizeof err);
    n = sh_ed_assign(txt, n, sizeof txt, &t, &settings[2], 2, MIC, T2);      /* MIC+T2 taken from curve next */
    txt[n] = 0;
    check_str("chord taken over", txt, "# mine\nbroken line\n"
                                       "SHIFT + STOP + 1 = filt.depth next\nSHIFT + MIC + BLUE = keyvel.on toggle\n"
                                       "SHIFT + MIC + T2 = filt.mode LP IV\n");
    check("parses with only the old error", sh_parse(txt, n, &t, info, err, sizeof err), 1);
    const sh_map_t *m = sh_find(&t, MIC, T2);
    check("MIC+T2 sets LP IV", m ? sh_apply(m, 1) : -1, 0);
    check("found as action 2", m ? sh_ed_action_of(&settings[2], m) : -9, 2);
    check("count on filt.mode", sh_ed_count(&t, &settings[2]), 1);
    n = sh_ed_clear(txt, n, &t, &settings[3], 0);
    txt[n] = 0;
    check_str("cleared", txt, "# mine\nbroken line\nSHIFT + MIC + BLUE = keyvel.on toggle\nSHIFT + MIC + T2 = filt.mode LP IV\n");
    sh_parse(txt, n, &t, info, err, sizeof err);
    check("clear with nothing there: unchanged", sh_ed_clear(txt, n, &t, &settings[3], 0), n);
    char tight[64];
    strcpy(tight, "SHIFT + MIC + T1 = keyvel.on toggle");
    sh_parse(tight, (int)strlen(tight), &t, info, err, sizeof err);
    check("no room", sh_ed_assign(tight, (int)strlen(tight), sizeof tight, &t, &settings[3], 1, STOP, T2), -1);

    /* the recorder */
    sh_rec_t r;
    memset(&r, 0, sizeof r);
    check("not recording: owns nothing", sh_rec_owns(&r, T1, 1), 0);
    sh_rec_start(&r);
    check("owns presses", sh_rec_owns(&r, T1, 1), 1);
    check("shift passes", sh_rec_key(&r, SHIFT, 1, 1), 0);
    check("hold taken", sh_rec_key(&r, MIC, 1, 1), 1);
    check("hold kept", r.hold, MIC + 1);
    check("hold repeat taken", sh_rec_key(&r, MIC, 1, 1), 1);
    check("unnamed key refused", sh_rec_key(&r, 0x30, 1, 1), 1);
    check("... said so", r.result, SH_REC_NONAME);
    check("... still on", r.on, 1);
    check("key taken", sh_rec_key(&r, T1, 1, 1), 1);
    check("done", r.on == 0 && r.result == SH_REC_DONE && r.key == T1 && r.hold == MIC + 1, 1);
    check("release of T1 owned", sh_rec_owns(&r, T1, 0), 1);
    check("release of T1 taken", sh_rec_key(&r, T1, 0, 1), 1);
    check("release of MIC taken", sh_rec_key(&r, MIC, 0, 1), 1);
    check("release of the unnamed key taken", sh_rec_key(&r, 0x30, 0, 1), 1);
    check("release of shift not owned", sh_rec_owns(&r, SHIFT, 0), 0);
    sh_rec_start(&r);
    check("no shift: taken", sh_rec_key(&r, T2, 1, 0), 1);
    check("... and cancelled", r.on == 0 && r.result == SH_REC_CANCEL, 1);
    check("its release taken", sh_rec_key(&r, T2, 0, 0), 1);
    sh_rec_start(&r);
    sh_rec_key(&r, MIC, 1, 1);
    sh_rec_key(&r, MIC, 0, 1);
    check("hold let go: starts again", r.hold, 0);
    sh_rec_key(&r, STOP, 1, 1);
    check("new hold", r.hold, STOP + 1);
}

/* a renamed plugin: "flt" is now "filt" (core op1_renamed); a line naming the old plugin finds the new one's setting */
static const char *renamed(const char *name) { return strcmp(name, "flt") == 0 ? "filt" : 0; }
static void renames(void)
{
    static sh_table t;
    char err[256];
    const char *txt = "STOP + 1 = flt.depth next\nSTOP + 2 = fl.depth next\n";
    check("without renames: 2 errors", sh_parse(txt, (int)strlen(txt), &t, info, err, sizeof err), 2);
    sh_renamed = renamed;
    check("old name: 1 error (the unknown one)", sh_parse(txt, (int)strlen(txt), &t, info, err, sizeof err), 1);
    check("1 shortcut", t.n, 1);
    check("it is the new plugin's", t.n == 1 && strcmp(t.m[0].s.feature, "filt") == 0, 1);
    sh_renamed = 0;
}

int main(void)
{
    chords();
    parsing();
    renames();
    editing();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
