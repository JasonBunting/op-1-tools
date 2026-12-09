/* Sleipnir (Odin's eight-legged horse, the quickest way between worlds): shortcuts for the OP-1, an AutoHotkey of
 * sorts. The shortcuts are lines in a text file the user edits on a computer in disk
 * mode (plugins/sleipnir/shortcuts.txt, sh_map.h): hold Shift and a hold key, then tap a key, and a setting changes.
 * available.txt beside it lists every setting; errors.txt lists the lines that were refused.
 * The clock screen's T2 page (Shift + Help, T2) edits the same file on the OP-1: pick a setting and an action, press
 * the chord (sh_edit.h). Each edit rewrites shortcuts.txt, so the file and the page always agree.
 * Needs our local core (3.3.2-vp15 or later) for op1_setting_change, op1_setting_info, op1_disk_folder and op1_renamed; an older
 * core leaves the plugin out (unknown import).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "op1_feature.h"
#include "op1_synth.h"
#include "seq/seq_text.h"                   /* sq_text, sq_line, sq_vbar: the core's stroke text */
#include "sh_chord.h"
#include "sh_map.h"
#include "sh_edit.h"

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
const char *op1_renamed(const char *name);          /* local core vp15+: a renamed plugin's new name */
int op1_key_push(int code, int down);               /* op1_keyfilter.h: a key event into R246's queue (not on its dispatch) */

#define SH_NAME  "sleipnir"
#define SH_DIR   "/yaffs2/user/disk/sleipnir/"
#define SH_OLD   "/yaffs2/user/disk/shortcuts/shortcuts.txt"   /* where 0.2 kept it, when the plugin was Shortcuts */
#define SH_TEXT  8192                       /* shortcuts.txt read at most */
#define SH_OUT   16384                      /* available.txt, errors.txt */

static sh_chord_t sh_chord;
static sh_table sh_tables[2];
static sh_table *volatile sh_live;          /* what the KeyHandler reads; the main loop fills the other and swaps */
static char sh_text[SH_TEXT + 1], sh_out[SH_OUT], sh_old[SH_OUT];
static int sh_text_n;                       /* shortcuts.txt's length in sh_text, as last loaded */
static char sh_toast_text[40];

static const char sh_starter[] =
    "# Sleipnir's shortcuts for the OP-1. Edit them on the clock screen's T2 page (Shift + Help, T2),\n"
    "# or edit this file on a computer in disk mode: it is in the plugins/sleipnir folder.\n"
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

static void sh_load(int quiet)              /* main loop; quiet 1: toast errors only, 2: no toast */
{
    int n = sh_read(SH_DIR "shortcuts.txt", sh_text, SH_TEXT);
    if (n < 0 && (n = sh_read(SH_OLD, sh_text, SH_TEXT)) >= 0) {   /* the first run after the rename: bring the file over */
        sh_write(SH_DIR "shortcuts.txt", sh_text, n);
        op1_file_unlink(SH_OLD);
    }
    if (n < 0) {                            /* first run, or deleted on the computer: the starter file */
        n = sh_slen(sh_starter);
        for (int i = 0; i < n; i++) sh_text[i] = sh_starter[i];
        sh_write(SH_DIR "shortcuts.txt", sh_text, n);
    }
    sh_text_n = n;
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
    if ((errors && quiet < 2) || !quiet) op1_toast(sh_toast_text);
}

static void sh_changed(void) { sh_load(0); }

static const op1_disk_folder_t sh_folder = { SH_NAME, ".txt", SH_TEXT, sh_changed };

/* ---- the editor: clock T2 page ----
 * Rows: every setting a shortcut can change (available.txt's), 5 shown. Blue turns the row, green its action; white
 * push records a chord (hold Shift, hold a key, tap a key; a key without Shift cancels), orange push clears the row's
 * shortcut for that action. A chord another shortcut has asks first: white replaces it, orange keeps it.
 * Threads: push / turn / input on the KeyHandler, drawing on the GUI, file edits on the main loop (OP1_EV_SERVICE). */
#define ED_MAX 160
#define ED_VIS 5
enum { ED_BROWSE, ED_REC, ED_ASK };
enum { ED_OP_NONE, ED_OP_ASSIGN, ED_OP_CLEAR };
static int16_t ed_idx[ED_MAX];             /* op1_setting_info indexes of the rows (no copies: the plugin's memory is small) */
static volatile int ed_n, ed_sel, ed_top, ed_act;
static volatile uint8_t ed_mode, ed_hold, ed_key;
static sh_rec_t ed_rec;
static volatile uint8_t ed_op;              /* KeyHandler asks, the main loop does it and clears it */
static int ed_op_sel, ed_op_act, ed_op_hold, ed_op_key;
static const char *volatile ed_msg;         /* a short note in the footer, for ed_msg_frames frames */
static volatile int ed_msg_frames;
static int32_t ed_acc[4];

static void ed_say(const char *m) { ed_msg = m; ed_msg_frames = 60; }

static void ed_list(void)                   /* main loop, at boot: the settings, as available.txt lists them */
{
    sh_setting s;
    int n = 0;
    for (int i = 0; n < ED_MAX && sh_info(i, &s) == 0; i++)
        if (s.feature && s.id && sh_ed_actions(&s) > 0) ed_idx[n++] = (int16_t)i;
    ed_n = n;
}
static int ed_get(int row, sh_setting *s)   /* -> 0 and *s */
{
    if (row < 0 || row >= ed_n || sh_info(ed_idx[row], s)) return -1;
    return 0;
}

static void ed_select(int i)                /* a row, and the first of its actions that has a shortcut */
{
    const int n = ed_n;
    if (!n) return;
    i = i < 0 ? 0 : i >= n ? n - 1 : i;
    ed_sel = i;
    if (ed_top > i) ed_top = i;
    if (ed_top < i - ED_VIS + 1) ed_top = i - ED_VIS + 1;
    sh_setting s;
    int a = 0;
    if (!ed_get(i, &s))
        for (int k = 0; k < sh_ed_actions(&s); k++) if (sh_ed_find_target(sh_live, &s, k)) { a = k; break; }
    ed_act = a;
}

static void ed_queue(int op, int hold, int key)   /* KeyHandler */
{
    if (ed_op) { ed_say("BUSY, TRY AGAIN"); return; }
    ed_op_sel = ed_sel; ed_op_act = ed_act; ed_op_hold = hold; ed_op_key = key;
    ed_op = (uint8_t)op;                    /* last: the main loop reads the fields after this */
}

static void ed_recorded(void)               /* KeyHandler: after the recorder took a press */
{
    if (ed_rec.result == SH_REC_CANCEL) { ed_mode = ED_BROWSE; ed_say("CANCELLED"); return; }
    if (ed_rec.result == SH_REC_NONAME) { ed_say("THAT KEY HAS NO NAME"); return; }
    if (ed_rec.result != SH_REC_DONE) return;
    const int hold = ed_rec.hold - 1, key = ed_rec.key;
    ed_mode = ED_BROWSE;
    sh_table *t = sh_live;
    sh_setting st;
    if (ed_get(ed_sel, &st)) return;
    const sh_setting *s = &st;
    const sh_map_t *mine = sh_ed_find_target(t, s, ed_act), *other = t ? sh_find(t, hold, key) : 0;
    if (other && other == mine) { ed_say("ALREADY SET"); return; }
    if (!mine && !other && t && t->n >= SH_MAPS) { ed_say("FULL: 32 SHORTCUTS"); return; }
    if (other) { ed_hold = (uint8_t)hold; ed_key = (uint8_t)key; ed_mode = ED_ASK; return; }
    ed_queue(ED_OP_ASSIGN, hold, key);
}

static void ed_push(int knob)               /* KeyHandler; -1: the page shows */
{
    if (knob < 0) {
        ed_acc[0] = ed_acc[1] = ed_acc[2] = ed_acc[3] = 0;
        if (ed_mode == ED_ASK) ed_mode = ED_BROWSE;
        return;
    }
    if (!ed_n || knob > 3 || op1_shift_held()) return;
    if (ed_mode == ED_ASK) {
        if (knob == 2) { ed_mode = ED_BROWSE; ed_queue(ED_OP_ASSIGN, ed_hold, ed_key); }
        else if (knob == 3) { ed_mode = ED_BROWSE; ed_say("KEPT"); }
        return;
    }
    if (ed_mode != ED_BROWSE) return;
    if (knob == 2) { sh_rec_start(&ed_rec); ed_mode = ED_REC; }
    else if (knob == 3) {
        sh_setting s;
        if (!ed_get(ed_sel, &s) && sh_ed_find_target(sh_live, &s, ed_act)) ed_queue(ED_OP_CLEAR, 0, 0);
        else ed_say("NO SHORTCUT TO CLEAR");
    }
}

static void ed_turn(int knob, int delta)    /* KeyHandler */
{
    if (knob < 0 || knob > 1 || ed_mode != ED_BROWSE || !ed_n) return;
    const int d = op1_eng_detents(&ed_acc[knob], delta);
    if (!d) return;
    if (knob == 0) { ed_select(ed_sel + d); return; }
    sh_setting s;
    const int n = ed_get(ed_sel, &s) ? 0 : sh_ed_actions(&s);
    if (n > 0) ed_act = ((ed_act + d) % n + n) % n;
}

static void ed_run(void)                    /* main loop: the edit the KeyHandler asked for */
{
    const int op = ed_op;
    if (!op) return;
    sh_setting st;
    if (ed_get(ed_op_sel, &st)) { ed_op = ED_OP_NONE; return; }
    const sh_setting *s = &st;
    int n = op == ED_OP_ASSIGN ? sh_ed_assign(sh_text, sh_text_n, SH_TEXT, sh_live, s, ed_op_act, ed_op_hold, ed_op_key)
                               : sh_ed_clear(sh_text, sh_text_n, sh_live, s, ed_op_act);
    if (n < 0) { sh_load(2); ed_say("FILE FULL: NOT SAVED"); }   /* (the reload puts back what the edit cut) */
    else {
        sh_write(SH_DIR "shortcuts.txt", sh_text, n);
        sh_load(2);
        ed_say(op == ED_OP_ASSIGN ? "SAVED" : "CLEARED");
    }
    ed_op = ED_OP_NONE;
}

/* drawing (320 x 160 units, Q10), as the settings page: title, rule, rows on a dark bar when selected */
static const uint8_t ed_c_blue[4] = { 0x4D, 0x9E, 0xFF, 0xFF }, ed_c_green[4] = { 0x00, 0xED, 0x95, 0xFF },
                     ed_c_white[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, ed_c_red[4] = { 0xFF, 0x4E, 0x3F, 0xFF },
                     ed_c_grey[4] = { 0x8C, 0x8C, 0x8C, 0xFF }, ed_c_dim[4] = { 0x4A, 0x4A, 0x4A, 0xFF },
                     ed_c_bar[4] = { 0x26, 0x26, 0x26, 0xFF };
#define ED_U(v) OP1_Q10(v)
#define ED_S    1536                        /* row text: 1.5 units a grid step, 9 units a character */
#define ED_SF   1331                        /* footer text: 1.3 */
#define ED_W    0x600
static int32_t ed_tw(const char *t, int n, int32_t s)    /* ink width of n characters (Q10 units) */
{
    int32_t x = 0, last = 0;
    for (int i = 0; i < n && t[i]; i++) { last = (t[i] == '1' || t[i] == '.') ? 4 * s : 6 * s; x += last; }
    return x ? x - last + 4 * s : 0;
}
static void ed_upper(char *d, const char *s, int max)
{
    int i = 0;
    for (; s && s[i] && i < max; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i];
    d[i] = 0;
}
static void ed_cat(char *d, int cap, const char *s)
{
    int i = 0;
    while (d[i]) i++;
    while (s && *s && i < cap - 1) d[i++] = *s++;
    d[i] = 0;
}
static void ed_num(char *d, int v)          /* small positive numbers */
{
    char b[6]; int n = 0, i = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 5);
    while (n) d[i++] = b[--n];
    d[i] = 0;
}

static void ed_draw_rows(void *r, sh_table *t)
{
    for (int k = 0; k < ED_VIS && ed_top + k < ed_n; k++) {
        const int i = ed_top + k, sel = i == ed_sel;
        sh_setting st;
        if (ed_get(i, &st)) continue;
        const sh_setting *s = &st;
        const int32_t y = ED_U(35 + 17 * k);
        if (sel) sq_vbar(r, ED_U(8), y - ED_U(4), ED_U(308), y + ED_U(13), ed_c_bar);
        char nm[9], lb[24], ch[40];
        ch[0] = 0;
        ed_upper(nm, s->title && *s->title ? s->title : s->feature, 8);
        ed_upper(lb, s->label && *s->label ? s->label : s->id, 23);
        const sh_map_t *m = sel ? sh_ed_find_target(t, s, ed_act) : sh_ed_first(t, s);
        if (m) {
            sh_ed_chord_text(m->hold, m->key, ch, sizeof ch);
            const int more = sh_ed_count(t, s) - 1;
            if (!sel && more > 0) { char b[8]; ed_num(b, more); ed_cat(ch, sizeof ch, " +"); ed_cat(ch, sizeof ch, b); }
        } else if (sel) ed_cat(ch, sizeof ch, "-");
        const int32_t vr = ED_U(304), vw = ed_tw(ch, 40, ED_S), lx = ED_U(92);
        int m2 = 0;
        while (lb[m2]) m2++;
        while (m2 > 0 && lx + ed_tw(lb, m2, ED_S) > vr - vw - ED_U(8)) m2--;
        while (m2 > 0 && lb[m2 - 1] == ' ') m2--;
        lb[m2] = 0;
        sq_text(r, ED_U(12), y, ED_S, nm, ED_W, sel ? ed_c_blue : ed_c_grey);
        sq_text(r, lx, y, ED_S, lb, ED_W, sel ? ed_c_blue : ed_c_white);
        sq_text(r, vr - vw, y, ED_S, ch, ED_W, sel ? ed_c_red : ed_c_white);
    }
    if (ed_n > ED_VIS) {                    /* where the shown rows are */
        const int32_t t0 = ED_U(31), h = ED_U(17 * ED_VIS), a = t0 + h * ed_top / ed_n, b = t0 + h * (ed_top + ED_VIS) / ed_n;
        sq_line(r, ED_U(311), t0, ED_U(311), t0 + h, 0x400, ed_c_dim);
        sq_line(r, ED_U(311), a, ED_U(311), b, 0x400, ed_c_grey);
    }
}

static void ed_update(void *scr, int dt)    /* GUI thread, every frame while the page shows */
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    sh_table *t = sh_live;
    const int n = ed_n;
    sq_text(r, ED_U(12), ED_U(8), OP1_Q10(2), "SLEIPNIR SHORTCUTS", ED_W, ed_c_white);
    if (n) {
        char pos[12];
        ed_num(pos, ed_sel + 1); ed_cat(pos, sizeof pos, "/");
        char b[6]; ed_num(b, n); ed_cat(pos, sizeof pos, b);
        sq_text(r, ED_U(308) - ed_tw(pos, 12, ED_SF), ED_U(10), ED_SF, pos, ED_W, ed_c_grey);
    }
    sq_line(r, ED_U(12), ED_U(28), ED_U(308), ED_U(28), 0x400, ed_c_dim);
    if (!n) { sq_text(r, ED_U(12), ED_U(40), ED_S, "NO SETTINGS YET", ED_W, ed_c_grey); return; }
    ed_draw_rows(r, t);
    char a[40], line[64];
    sh_setting st;
    a[0] = 0;
    if (!ed_get(ed_sel, &st)) sh_ed_action_text(&st, ed_act, a, sizeof a);
    const int32_t y1 = ED_U(126), y2 = ED_U(143);
    if (ed_mode != ED_ASK) {
        sq_text(r, ED_U(12), y1, ED_SF, "ACTION", ED_W, ed_c_grey);
        sq_text(r, ED_U(70), y1, ED_SF, a, ED_W, ed_c_green);
    }
    if (ed_msg_frames > 0) ed_msg_frames--;
    const char *msg = ed_msg_frames > 0 ? ed_msg : 0;
    if (ed_mode == ED_REC) {
        line[0] = 0;
        if (msg) ed_cat(line, sizeof line, msg);                 /* "THAT KEY HAS NO NAME" */
        else if (ed_rec.hold) {
            ed_cat(line, sizeof line, "SHIFT+"); ed_cat(line, sizeof line, sh_key_name(ed_rec.hold - 1));
            ed_cat(line, sizeof line, "+ ... NOW TAP A KEY");
        } else ed_cat(line, sizeof line, "HOLD SHIFT + HOLD A KEY + TAP A KEY");
        sq_text(r, ED_U(12), y2, ED_SF, line, ED_W, ed_c_white);
    } else if (ed_mode == ED_ASK) {
        const sh_map_t *o = t ? sh_find(t, ed_hold, ed_key) : 0;
        line[0] = 0;
        sh_ed_chord_text(ed_hold, ed_key, line, sizeof line);
        ed_cat(line, sizeof line, " IS ");
        if (o) { char x[24]; ed_upper(x, o->s.label && *o->s.label ? o->s.label : o->s.id, 14); ed_cat(line, sizeof line, x); }
        sq_text(r, ED_U(12), y2 - ED_U(17), ED_SF, line, ED_W, ed_c_white);
        sq_text(r, ED_U(12), y2, ED_SF, "WHITE REPLACE   ORANGE KEEP", ED_W, ed_c_white);
    } else if (msg) sq_text(r, ED_U(12), y2, ED_SF, msg, ED_W, ed_c_white);
    else sq_text(r, ED_U(12), y2, ED_SF, "WHITE SET CHORD   ORANGE CLEAR", ED_W, ed_c_grey);
}
static void ed_init(void *scr) { (void)scr; }
static const op1_screen_t ed_screen = { ed_init, ed_update };
static const op1_page_t ed_page = { 2, "usbout.svg", &ed_screen, ed_push, ed_turn };   /* empty svg: drawn in code */
static const char *const sh_claims[] = { "page:t2", 0 };

/* Shift + a hold key that started no chord: the press and release go to the OP-1 now, as Shift + that key (Shift
 * pressed around it if it was already let go). op1_key_push can't run on the KeyHandler's own dispatch, so the main
 * loop does it; the pushed press passes sh_key once (sh_chord.pass). */
static volatile uint8_t sh_replay, sh_replay_shift;    /* key + 1, set on the KeyHandler thread */
static void sh_replay_run(void)
{
    const int k = sh_replay;
    if (!k) return;
    const int shift = sh_replay_shift;
    sh_replay = 0;
    sh_chord.pass = (uint8_t)k;
    if (!shift) op1_key_push(SH_SHIFT, 1);
    if (!op1_key_push(k - 1, 1)) sh_chord.pass = 0;        /* queue full: dropped, so no press to let by */
    op1_key_push(k - 1, 0);
    if (!shift) op1_key_push(SH_SHIFT, 0);
}

static void sh_event(int id, int32_t arg)
{
    (void)arg;
    if (id == OP1_EV_SERVICE) { sh_replay_run(); ed_run(); return; }
    if (id == OP1_EV_MODE) { ed_rec.on = 0; if (ed_mode != ED_BROWSE) ed_mode = ED_BROWSE; return; }
    if (id != OP1_EV_BOOT_DONE) return;     /* every plugin's settings are declared by now */
    sh_renamed = op1_renamed;               /* "mouth.voice" finds bragi.voice (core vp15+) */
    if (op1_disk_folder(&sh_folder)) op1_toast("SLEIPNIR: NO DISK FOLDER");   /* the core refused it */
    sh_write(SH_DIR "available.txt", sh_out, sh_available(sh_info, sh_out, SH_OUT));
    sh_load(1);
    ed_list();
    ed_select(0);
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
    if (in->type != OP1_IN_KEY) return 0;
    if (sh_rec_owns(&ed_rec, in->code, in->pressed)) {   /* the editor is recording a chord (or this releases a key it took) */
        const int took = sh_rec_key(&ed_rec, in->code, in->pressed, in->shift);
        if (in->pressed && took) ed_recorded();
        return took;
    }
    sh_table *t = sh_live;
    if (!t) return 0;
    const int took = sh_key(&sh_chord, in->code, in->pressed, in->shift, t->holds, sh_act);
    if (sh_chord.replay) {                  /* Shift + a hold key, let go with nothing pressed: send it on (main loop) */
        sh_replay_shift = sh_chord.replay_shift;
        sh_replay = sh_chord.replay;
        sh_chord.replay = 0;
    }
    return took;
}

const op1_feature_t FEATURE_sleipnir = { .api = OP1_FEATURE_API, .priority = 1000, .name = SH_NAME,
                                          .event = sh_event, .input = sh_input, .page = &ed_page, .claims = sh_claims };
