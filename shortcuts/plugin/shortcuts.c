/* Shortcuts: an AutoHotkey for the OP-1. The shortcuts are lines in a text file the user edits on a computer in disk
 * mode (plugins/shortcuts/shortcuts.txt, sh_map.h): hold Shift and a hold key, then tap a key, and a setting changes.
 * available.txt beside it lists every setting; errors.txt lists the lines that were refused.
 * Needs our local core (3.3.2-vp8 or later) for op1_setting_change, op1_setting_info and op1_disk_folder; an older
 * core leaves the plugin out (unknown import).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "op1_feature.h"
#include "sh_chord.h"
#include "sh_map.h"

/* our core (kn_setpage.c, kn_diskdir.c), not in the SDK the build reads */
int op1_setting_change(const char *feature, const char *id, int32_t value);
typedef struct {
    const char *feature, *title, *id, *label, *unit;
    const char *const *choices;
    const int32_t *values;
    int32_t def, min, max, step;
    uint8_t type, n, pad[2];
} op1_setting_info_t;
int op1_setting_info(int index, op1_setting_info_t *out);
typedef struct { const char *name, *ext; uint32_t max; void (*changed)(void); } op1_disk_folder_t;
int op1_disk_folder(const op1_disk_folder_t *f);

#define SH_NAME  "shortcuts"
#define SH_DIR   "/yaffs2/user/disk/shortcuts/"
#define SH_TEXT  8192                       /* shortcuts.txt read at most */
#define SH_OUT   16384                      /* available.txt, errors.txt */

static sh_chord_t sh_chord;
static sh_table sh_tables[2];
static sh_table *volatile sh_live;          /* what the KeyHandler reads; the main loop fills the other and swaps */
static char sh_text[SH_TEXT + 1], sh_out[SH_OUT], sh_old[SH_OUT];
static char sh_toast_text[40];

static const char sh_starter[] =
    "# Shortcuts for the OP-1. Edit this file on a computer in disk mode: it is in the plugins/shortcuts folder.\n"
    "#\n"
    "# A line:   SHIFT + HOLD + KEY = plugin.setting ACTION\n"
    "#   Hold Shift and HOLD, then tap KEY.\n"
    "#   Keys: T1 T2 T3 T4, 1 to 8, MIC, COM, SEQ, REC, PLAY, STOP, LIFT, DROP, SCISSORS, LEFT, RIGHT,\n"
    "#         HELP, TEMPO, SYNTH, DRUM, TAPE, MIXER, and the encoder pushes BLUE, GREEN, WHITE, ORANGE.\n"
    "#   ACTION: for an on / off setting: toggle, on or off\n"
    "#           for a choice: next, prev, or the choice's name\n"
    "#           for a number: next, prev (one step), or a number\n"
    "# Every setting, with its choices, is in available.txt next to this file.\n"
    "# A line the OP-1 can't use is listed in errors.txt after you leave disk mode.\n"
    "# A # starts a note: the rest of the line is ignored.\n"
    "\n"
    "SHIFT + MIC + T1 = keyvel.on toggle\n";

static int sh_info(int index, sh_setting *out)
{
    op1_setting_info_t i;
    if (op1_setting_info(index, &i)) return -1;
    out->feature = i.feature; out->title = i.title; out->id = i.id; out->label = i.label;
    out->choices = i.choices; out->values = i.values;
    out->def = i.def; out->min = i.min; out->max = i.max; out->step = i.step;
    out->type = i.type; out->n = i.n;
    return 0;
}

static int sh_slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

static int sh_read(const char *path, char *buf, int cap)  /* -> length, -1 no file */
{
    int fd = op1_file_open(path, OP1_FILE_READ);
    if (fd < 0) return -1;
    int n = 0, r;
    while (n < cap && (r = op1_file_read(fd, buf + n, cap - n)) > 0) n += r;
    op1_file_close(fd);
    return n;
}

static void sh_write(const char *path, const char *s, int n)   /* only when it differs: spares the flash */
{
    int old = sh_read(path, sh_old, SH_OUT);
    if (old == n) {
        int i = 0;
        while (i < n && sh_old[i] == s[i]) i++;
        if (i == n) return;
    }
    int fd = op1_file_open(path, OP1_FILE_WRITE | OP1_FILE_CREATE | OP1_FILE_TRUNC);
    if (fd < 0) return;
    op1_file_write(fd, s, n);
    op1_file_close(fd);
}

static void sh_load(int quiet)              /* main loop */
{
    int n = sh_read(SH_DIR "shortcuts.txt", sh_text, SH_TEXT);
    if (n < 0) {                            /* first run, or deleted on the computer: the starter file */
        n = sh_slen(sh_starter);
        for (int i = 0; i < n; i++) sh_text[i] = sh_starter[i];
        sh_write(SH_DIR "shortcuts.txt", sh_text, n);
    }
    sh_table *t = sh_live == &sh_tables[0] ? &sh_tables[1] : &sh_tables[0];
    int errors = sh_parse(sh_text, n, t, sh_info, sh_out, SH_OUT);
    sh_live = t;
    if (errors) sh_write(SH_DIR "errors.txt", sh_out, sh_slen(sh_out));
    else op1_file_unlink(SH_DIR "errors.txt");
    char *d = sh_toast_text;
    int v = errors ? errors : t->n;
    char num[4], k = 0;
    do { num[(int)k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 3);
    while (k) *d++ = num[(int)--k];
    const char *tail = errors ? (errors == 1 ? " SHORTCUT ERROR" : " SHORTCUT ERRORS") : (t->n == 1 ? " SHORTCUT" : " SHORTCUTS");
    while (*tail) *d++ = *tail++;
    *d = 0;
    if (errors || !quiet) op1_toast(sh_toast_text);
}

static void sh_changed(void) { sh_load(0); }

static const op1_disk_folder_t sh_folder = { SH_NAME, ".txt", SH_TEXT, sh_changed };

static void sh_event(int id, int32_t arg)
{
    (void)arg;
    if (id != OP1_EV_BOOT_DONE) return;     /* every plugin's settings are declared by now */
    if (op1_disk_folder(&sh_folder)) op1_toast("SHORTCUTS: NO DISK FOLDER");   /* the core refused it */
    sh_write(SH_DIR "available.txt", sh_out, sh_available(sh_info, sh_out, SH_OUT));
    sh_load(1);
}

static int sh_act(int hold, int key)        /* KeyHandler thread */
{
    sh_table *t = sh_live;
    const sh_map_t *m = t ? sh_find(t, hold, key) : 0;
    if (!m) return 0;
    int32_t v = sh_apply(m, op1_setting_value(m->s.feature, m->s.id));
    if (op1_setting_change(m->s.feature, m->s.id, v)) { op1_toast("SETTING NOT FOUND"); return 1; }
    static char text[40];                   /* the toast keeps the pointer */
    int n = 0;
    for (const char *s = m->s.label; s && *s && n < 22; s++) text[n++] = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
    text[n++] = ' ';
    sh_value_text(&m->s, v, text + n, (int)sizeof text - n);
    op1_toast(text);
    return 1;
}

static int sh_input(const op1_input *in)
{
    sh_table *t = sh_live;
    if (in->type != OP1_IN_KEY || !t) return 0;
    return sh_key(&sh_chord, in->code, in->pressed, in->shift, t->holds, sh_act);
}

const op1_feature_t FEATURE_shortcuts = { .api = OP1_FEATURE_API, .priority = 1000, .name = SH_NAME,
                                          .event = sh_event, .input = sh_input };
