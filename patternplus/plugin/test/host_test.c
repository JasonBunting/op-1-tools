/* Host test of Pattern+'s pages, grid editing and playback.
 *   gcc -Wall -I patternplus/plugin patternplus/plugin/test/host_test.c patternplus/plugin/pp_player.c patternplus/plugin/pp_store.c -o /tmp/pp_test && /tmp/pp_test
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <string.h>
#include "pp_player.h"
#define PP_HEADER_TEST 11
#define PP_PAGE_TEST   (8 + PP_COLS * 6)  /* where a page's velocities start */

static int failures, ons, offs, sounding, last_key, last_transpose, last_vel, next_id, tick_of_last_on, now;
static int open_ids[1024];
static int played[256], nplayed;                            /* keys played, in order, since fresh() */

int pp_out_on(int mode, int key, int transpose, int vel)
{
    (void)mode;
    last_vel = vel;
    int id = next_id++ % 1024;
    open_ids[id] = 1;
    ons++; sounding++; last_key = key; last_transpose = transpose; tick_of_last_on = now;
    if (nplayed < 256) played[nplayed++] = key;
    return id;
}
void pp_out_off(int id)
{
    if (!open_ids[id]) { printf("FAIL: note-off for an id that is not sounding: %d\n", id); failures++; }
    open_ids[id] = 0;
    offs++; sounding--;
}
static void check(const char *what, int got, int want)
{
    if (got != want) { printf("FAIL: %s: got %d, want %d\n", what, got, want); failures++; }
}
static void fresh(void)
{
    memset(pp_bank, 0, sizeof pp_bank);
    memset(open_ids, 0, sizeof open_ids);
    ons = offs = sounding = last_key = last_transpose = next_id = tick_of_last_on = now = nplayed = 0;
    pp_init(0);
    pp_init(1);
}
static void ticks(int mode, int n) { while (n--) { now++; pp_tick(mode); } }
static pp_page_t *page(int mode, int i) { return &pp_bank[mode].pages[i]; }

/* a save text with its check digits made right again, so a test reaches the check it means to */
static void fix_sum(char *s, int len)
{
    unsigned sum = 0;
    for (int i = 0; i < len - 4; i++) sum += (unsigned char)s[i];
    for (int i = 3; i >= 0; i--, sum >>= 4) s[len - 4 + i] = "0123456789ABCDEF"[sum & 15];
}
static void fill_all(int mode)
{
    pp_bank_t *b = &pp_bank[mode];
    while (b->count < PP_PAGES) pp_page_next(mode);
    for (int i = 0; i < PP_PAGES; i++) {
        pp_page_t *g = &b->pages[i];
        for (int c = 0; c < PP_COLS; c++) {                 /* as many notes as a column may hold, half of them soft */
            uint32_t n = 0xFFFu << ((i + c) % 13);
            g->notes[c] = n;
            for (int k = 0; k < PP_KEYS; k++)
                if ((n >> k & 1) && (i + c + k) % 2 == 0) pp_set_vel(mode, i, c, k, 1 + (i * 7 + c * 3 + k) % 126);
        }
        g->start = (uint8_t)i; g->len = (uint8_t)(PP_COLS - i); g->swing = (uint8_t)(PP_SWING_MIN + i * 3); g->dir = (uint8_t)(i % PP_DIRS);
    }
    for (int i = 0; i < PP_CHAIN_MAX; i++) b->chain[i] = (uint8_t)(i % PP_PAGES);
    b->chain_len = PP_CHAIN_MAX;
    b->sel = 5; b->pitch_key = 19;
}

/* the columns visited for n steps, as a page's notes (one distinct key per column) play them */
static void expect_order(const char *what, const int *want, int n)
{
    for (int c = 0; c < PP_COLS; c++) page(0, pp_bank[0].sel)->notes[c] = 1u << c;
    pp_set_hold(0, 1);
    now++; pp_tick(0);
    for (int i = 0; i < n; i++) {
        check(what, last_key, want[i]);
        int before = ons;
        while (ons == before && now < 100000) ticks(0, 1);
    }
    pp_set_hold(0, 0);
}

int main(void)
{
    /* --- entry: the cursor moves on with each note, wraps, and notes stack if you come back --- */
    fresh();
    pp_note_entry(0, 3);
    pp_note_entry(0, 4);
    check("first note in column 0", page(0, 0)->notes[0], 1 << 3);
    check("second note in column 1", page(0, 0)->notes[1], 1 << 4);
    check("cursor moved on", pp_bank[0].cursor, 2);
    pp_move_cursor(0, -2);
    pp_note_entry(0, 9);
    check("notes stack in a column", page(0, 0)->notes[0], 1 << 3 | 1 << 9);
    pp_move_cursor(0, -3);
    check("cursor wraps", pp_bank[0].cursor, 14);
    check("no line 16: wrap stays in 0..15", pp_bank[0].cursor < PP_COLS, 1);

    /* --- HOLD stopped anywhere, the cursor stays where the playhead was; a key's playback leaves it alone; stopping
     * when stopped moves nothing --- */
    fresh();
    pp_note_entry(0, 3);
    pp_set_hold(0, 1);
    ticks(0, 1 + 24 * 6);
    check("playing step 6", pp_bank[0].pos, 6);
    pp_set_hold(0, 0);
    check("cursor where it stopped", pp_bank[0].cursor, 6);
    pp_key_down(0, 7);
    ticks(0, 1 + 24 * 9);
    pp_key_up(0, 7);
    check("a key's release leaves the cursor", pp_bank[0].cursor, 6);
    pp_move_cursor(0, 2);
    pp_silence_all(0);
    check("stopping when stopped moves nothing", pp_bank[0].cursor, 8);
    pp_cursor_home(0);
    check("double stop: first step", pp_bank[0].cursor, 0);

    /* --- erase clears what the cursor leaves --- */
    fresh();
    pp_note_entry(0, 3);
    pp_note_entry(0, 3);
    pp_note_entry(0, 3);
    pp_move_cursor(0, -3);
    pp_erase_move(0, 2);
    check("erased 0", page(0, 0)->notes[0], 0);
    check("erased 1", page(0, 0)->notes[1], 0);
    check("kept 2", page(0, 0)->notes[2], 1 << 3);

    /* --- pages: A then blank B, A intact; only a deliberate step creates; limit --- */
    fresh();
    pp_note_entry(0, 3);
    check("next creates", pp_page_next(0), 1);
    check("on B", pp_bank[0].sel, 1);
    check("B starts blank", page(0, 1)->notes[0], 0);
    check("B has defaults", page(0, 1)->len, PP_COLS);
    pp_note_entry(0, 5);
    pp_page_prev(0);
    check("A intact", page(0, 0)->notes[0], 1 << 3);
    pp_page_prev(0);
    check("previous on A stays on A", pp_bank[0].sel, 0);
    check("moving to an existing page creates nothing", pp_page_next(0), 0);
    check("still two pages", pp_bank[0].count, 2);
    while (pp_bank[0].count < PP_PAGES) pp_page_next(0);
    while (pp_bank[0].sel + 1 < PP_PAGES) pp_page_next(0);
    check("at the limit", pp_page_next(0), -1);
    check("limit changes nothing", pp_bank[0].sel, PP_PAGES - 1);
    check("limit keeps the count", pp_bank[0].count, PP_PAGES);
    check("modes are separate", pp_bank[1].count, 1);

    /* --- section, rotation inside it only --- */
    fresh();
    pp_add_length(0, -6);
    check("length", page(0, 0)->len, 10);
    pp_move_section(0, 3);
    check("section moved", page(0, 0)->start, 3);
    pp_move_section(0, 99);
    check("section clamps", page(0, 0)->start, 6);
    pp_add_length(0, 99);
    check("length clamps to the grid", page(0, 0)->start + page(0, 0)->len, PP_COLS);
    pp_add_length(0, -99);
    check("length at least 1", page(0, 0)->len, 1);
    fresh();
    page(0, 0)->start = 2; page(0, 0)->len = 3;
    page(0, 0)->notes[0] = 1; page(0, 0)->notes[2] = 2; page(0, 0)->notes[3] = 4; page(0, 0)->notes[4] = 8;
    page(0, 0)->notes[5] = 16;
    pp_rotate(0, 1);
    check("outside the section stays", page(0, 0)->notes[0], 1);
    check("outside the section stays", page(0, 0)->notes[5], 16);
    check("wrapped", page(0, 0)->notes[2], 8);
    check("moved", page(0, 0)->notes[3], 2);
    pp_rotate(0, -1);
    check("rotate back", page(0, 0)->notes[2], 2);

    /* --- direction order --- */
    fresh();
    { static const int w[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1 };
      expect_order("forward", w, 18); }
    fresh();
    page(0, 0)->start = 2; page(0, 0)->len = 3;
    { static const int w[] = { 2, 3, 4, 2, 3 }; expect_order("forward section", w, 5); }
    fresh();
    page(0, 0)->start = 2; page(0, 0)->len = 3; page(0, 0)->dir = PP_DIR_REVERSE;
    { static const int w[] = { 4, 3, 2, 4, 3 }; expect_order("reverse", w, 5); }
    fresh();
    page(0, 0)->start = 2; page(0, 0)->len = 4; page(0, 0)->dir = PP_DIR_CYCLE;
    { static const int w[] = { 2, 3, 4, 5, 4, 3, 2, 3, 4 }; expect_order("cycle", w, 9); }
    fresh();
    page(0, 0)->start = 2; page(0, 0)->len = 2; page(0, 0)->dir = PP_DIR_CYCLE;
    { static const int w[] = { 2, 3, 2, 3 }; expect_order("cycle of two", w, 4); }
    fresh();
    page(0, 0)->start = 7; page(0, 0)->len = 1; page(0, 0)->dir = PP_DIR_CYCLE;
    { static const int w[] = { 7, 7, 7 }; expect_order("cycle of one", w, 3); }

    /* --- swing: pairs still add up, so the beat holds --- */
    fresh();
    page(0, 0)->swing = 62;
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_set_hold(0, 1);
    ticks(0, 1);
    int t0 = tick_of_last_on;
    { int n = ons; while (ons == n) ticks(0, 1); }
    check("long step at 62%", tick_of_last_on - t0, 29);
    { int n = ons; while (ons == n) ticks(0, 1); }
    check("pair length unchanged by swing", tick_of_last_on - t0, PP_PAIR_TICKS);

    /* --- swing below 50: a short first step still releases, and the pair still adds up --- */
    fresh();
    check("no swing by default", page(0, 0)->swing, PP_SWING_NONE);
    pp_add_swing(0, -99);
    check("swing minimum", page(0, 0)->swing, 20);
    pp_add_swing(0, 99);
    check("swing maximum", page(0, 0)->swing, 80);
    page(0, 0)->swing = 20;
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_set_hold(0, 1);
    ticks(0, 1);
    t0 = tick_of_last_on;
    { int n = ons; while (ons == n) { ticks(0, 1); check("one note at a time", sounding <= 1, 1); } }
    check("short step at 20%", tick_of_last_on - t0, 9);
    { int n = ons; while (ons == n) ticks(0, 1); }
    check("pair length at 20%", tick_of_last_on - t0, PP_PAIR_TICKS);

    /* --- swing goes by the order played: an odd start and an odd length still keep the beat --- */
    fresh();
    page(0, 0)->start = 1; page(0, 0)->len = 3; page(0, 0)->swing = 66;
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_set_hold(0, 1);
    ticks(0, 1);
    t0 = tick_of_last_on;
    { int n = ons; while (ons == n) ticks(0, 1); }
    check("odd start: the long step comes first", tick_of_last_on - t0, 31);
    { int n = ons; while (ons < n + 5) ticks(0, 1); }
    check("odd length: two loops are three pairs", tick_of_last_on - t0, 3 * PP_PAIR_TICKS);
    check("odd length: back at the start", pp_bank[0].pos, 1);

    /* --- a held mode left mid-step plays that step again, whole, when it is back --- */
    fresh();
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_set_hold(0, 1);
    ticks(0, 6);
    check("away: first step sounding", ons, 1);
    ticks(1, 3);
    check("away: silenced", sounding, 0);
    ticks(0, 1);
    check("back: the step sounds again", ons, 2);
    check("back: the same step", pp_bank[0].pos, 0);
    t0 = tick_of_last_on;
    { int n = ons; while (ons == n) ticks(0, 1); }
    check("back: at full length", tick_of_last_on - t0, PP_PAIR_TICKS / 2);
    check("back: then the next step", pp_bank[0].pos, 1);

    /* --- a chain made while one page loops starts at its first entry --- */
    fresh();
    pp_page_next(0);
    pp_bank[0].sel = 0;
    page(0, 0)->notes[0] = 1; page(0, 1)->notes[0] = 2;
    pp_set_hold(0, 1);
    pp_bank[0].chain_pick = 0; pp_chain_insert(0);
    pp_bank[0].chain_pick = 1; pp_chain_insert(0);
    check("looping page is no occurrence", pp_bank[0].chain_pos, -1);
    ticks(0, 1 + PP_COLS * PP_PAIR_TICKS / 2);
    check("chain starts at its first entry", pp_bank[0].chain_pos, 0);
    check("first entry's page plays", pp_bank[0].play_page, 0);
    ticks(0, PP_COLS * PP_PAIR_TICKS / 2);
    check("then the second", pp_bank[0].play_page, 1);
    pp_set_hold(0, 0);

    /* --- notes pair; a chord lasts its whole step and releases together, as stock --- */
    fresh();
    page(0, 0)->notes[0] = 1 << 2 | 1 << 5 | 1 << 9;
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("chord", sounding, 3);
    ticks(0, PP_PAIR_TICKS / 2 - 1);
    check("chord lasts to the end of the step", sounding, 3);
    ticks(0, 1);
    check("next step ends the chord", sounding, 0);
    check("all released", offs, 3);

    /* --- transposition, no restart under HOLD, held key without HOLD --- */
    fresh();
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_key_down(0, PP_ROOT_KEY);
    ticks(0, 1);
    check("root key plays as written", last_transpose, 0);
    ticks(0, 24);
    int pos = pp_bank[0].pos;
    pp_key_down(0, PP_ROOT_KEY + 2);
    check("second key doesn't restart", pp_bank[0].pos, pos);
    ticks(0, 24);
    check("second key transposes", last_transpose, 2);
    pp_key_up(0, PP_ROOT_KEY);
    check("still running with one key down", pp_running(0), 1);
    pp_key_up(0, PP_ROOT_KEY + 2);
    check("stopped", pp_running(0), 0);
    check("release silences", sounding, 0);
    { int n = ons; ticks(0, 200); check("nothing after release", ons, n); }

    /* --- no duplicate first step when restarting --- */
    fresh();
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_key_down(0, 7);
    ticks(0, 1);
    pp_key_up(0, 7);
    pp_key_down(0, 7);
    ticks(0, 1);
    check("one note per start", ons, 2);
    check("position restarted", pp_bank[0].pos, 0);

    /* --- running: cursor frozen, notes go to the playhead without moving anything --- */
    fresh();
    pp_set_hold(0, 1);
    ticks(0, 1 + 24 * 3);
    check("playhead", pp_bank[0].pos, 3);
    pp_move_cursor(0, 5);
    check("cursor frozen", pp_bank[0].cursor, 0);
    pp_note_entry(0, 11);
    check("live entry at the playhead", page(0, 0)->notes[3], 1 << 11);
    check("live entry leaves the cursor", pp_bank[0].cursor, 0);

    /* --- live edit: Shift + arrow frees the cursor from the playhead; playback carries on --- */
    pp_live_move(0, 1);
    check("live edit on", pp_bank[0].live, 1);
    check("cursor starts from the playhead", pp_bank[0].cursor, 4);
    check("playhead unmoved", pp_bank[0].pos, 3);
    pp_move_cursor(0, 2);
    check("plain arrows move it now", pp_bank[0].cursor, 6);
    check("notes go to the cursor", pp_edit_col(0), 6);
    pp_note_entry(0, 5);
    check("entered at the cursor", page(0, 0)->notes[6], 1 << 5);
    check("cursor moves on", pp_bank[0].cursor, 7);
    pp_erase_move(0, -1);
    pp_erase_move(0, -1);
    check("erase works at the cursor", page(0, 0)->notes[6], 0);
    ticks(0, 24);
    check("still playing", pp_bank[0].pos, 4);
    check("cursor stays put", pp_bank[0].cursor, 5);
    pp_live_move(0, -1);
    check("Shift + arrow again just moves", pp_bank[0].cursor, 4);
    pp_resume_follow(0);
    check("resume ends live edit", pp_bank[0].live, 0);
    check("back on the playhead", pp_edit_col(0), 4);
    pp_live_move(0, 1);
    pp_set_hold(0, 0);
    pp_set_hold(0, 1);
    check("restarting ends live edit", pp_bank[0].live, 0);
    pp_set_hold(0, 0);
    pp_live_move(0, 1);
    check("stopped: no live edit", pp_bank[0].live, 0);
    /* with a chain, the grid stays on the page while the chain goes on, and the cursor is still free when it returns */
    fresh();
    pp_page_next(0); pp_page_prev(0);
    page(0, 0)->len = 2; page(0, 1)->len = 2;
    pp_bank[0].chain[0] = 0; pp_bank[0].chain[1] = 1; pp_bank[0].chain_len = 2;
    pp_set_hold(0, 1);
    ticks(0, 1);
    pp_live_move(0, 1);
    check("chain: cursor on A's second step", pp_bank[0].cursor, 1);
    check("chain: stops following", pp_bank[0].follow, 0);
    ticks(0, 48);
    check("chain: B plays", pp_bank[0].play_page, 1);
    check("chain: grid stays on A", pp_bank[0].sel, 0);
    ticks(0, 48);
    check("chain: A plays again", pp_bank[0].play_page, 0);
    check("chain: cursor still free", pp_edit_col(0), 1);
    pp_resume_follow(0);
    check("chain: following again", pp_bank[0].follow, 1);
    pp_set_hold(0, 0);
    ticks(0, 1);

    /* --- page change while playing waits for the end of the page --- */
    fresh();
    page(0, 0)->len = 2;
    pp_page_next(0);
    page(0, 1)->notes[0] = 1 << 20;
    pp_page_prev(0);
    page(0, 0)->notes[0] = 1 << 1;
    page(0, 0)->notes[1] = 1 << 2;
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("A first", last_key, 1);
    pp_page_next(0);
    check("still playing A", pp_bank[0].play_page, 0);
    ticks(0, 24);
    check("A finishes", last_key, 2);
    ticks(0, 24);
    check("B after A's end", last_key, 20);
    check("playing B", pp_bank[0].play_page, 1);

    /* --- mode change, stop and rewind leave nothing sounding; HOLD survives a stop --- */
    fresh();
    page(0, 0)->notes[0] = 1;
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("synth sounding", sounding, 1);
    ticks(1, 1);
    check("ticks in drum release the synth note", sounding, 0);

    fresh();
    pp_key_down(1, 5);
    pp_key_up(0, 5);
    check("the other mode's release changes nothing", pp_running(1), 1);
    pp_key_up(1, 5);
    check("key released", pp_running(1), 0);

    fresh();
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_set_hold(0, 1);
    ticks(0, 1 + 24);
    check("sounding before stop", sounding, 1);
    pp_silence_all(0);
    check("stop silences", sounding, 0);
    check("stop turns HOLD off", pp_bank[0].hold, 0);
    check("stop rewinds", pp_bank[0].pos, 0);
    pp_key_down(0, 19);
    pp_set_hold(0, 1);
    check("transposed while playing", pp_bank[0].transpose, 12);
    pp_silence_all(0);
    check("stop clears the transposition", pp_bank[0].transpose, 0);
    pp_key_down(0, 19);
    pp_key_up(0, 19);
    check("letting go clears it", pp_bank[0].transpose, 0);
    pp_key_down(0, 19);
    pp_set_hold(0, 1);
    pp_key_up(0, 19);
    check("HOLD keeps it", pp_bank[0].transpose, 12);
    pp_set_hold(0, 0);
    check("HOLD off clears it", pp_bank[0].transpose, 0);
    check("has notes", pp_has_notes(0), 1);
    page(0, 0)->start = 4; page(0, 0)->len = 2;
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = c == 4 || c == 5 ? 0 : 1;
    check("notes outside the section don't count", pp_has_notes(0), 0);
    page(0, 0)->start = 0; page(0, 0)->len = PP_COLS;
    {   /* a key held off the screen: a chain plays from its first entry's first step, else the page shown does; the
         * screen's page, cursor, highlight, live edit and one-page key stay as they were */
        fresh();
        pp_bank_t *b = &pp_bank[0];
        pp_page_next(0); pp_page_next(0);                        /* A B C, each with its letter's key on step 1 */
        for (int i = 0; i < 3; i++) page(0, i)->notes[0] = 1u << i;
        b->chain[0] = 2; b->chain[1] = 0; b->chain_len = 2;      /* C > A */
        b->sel = 1; b->cursor = 5; b->solo = 1; b->chain_pos = 1; b->play_page = 0;
        pp_select_move(0, 2);
        check("one page: has notes", pp_has_notes(0), 1);
        pp_key_down(0, PP_ROOT_KEY);
        ticks(0, 1);
        check("one page: the page shown", last_key, 1);
        ticks(0, 24 * PP_COLS);
        check("looping", last_key, 1);
        pp_key_up(0, PP_ROOT_KEY);
        check("one page stays on", b->solo, 1);
        b->solo = 0;
        check("a chain: has notes, whatever the page shown", pp_has_notes(0), 1);
        pp_key_down(0, PP_ROOT_KEY);
        ticks(0, 1);
        check("a chain: its first entry", last_key, 2);
        ticks(0, 24 * PP_COLS);
        check("then the chain", last_key, 0);
        check("the page shown stays", b->sel, 1);
        pp_key_up(0, PP_ROOT_KEY);
        check("and the cursor", b->cursor, 7);
        check("and the highlight", b->sel_on, 1);
        check("and the playing entry", b->play_page == 0 && b->chain_pos == 1, 1);
        pp_key_down(0, PP_ROOT_KEY + 1);
        ticks(0, 1);
        check("a new press starts over", last_key, 2);
        check("from the first step", b->pos, 0);
        pp_rewind(0);
        pp_key_up(0, PP_ROOT_KEY + 1);
        check("a rewind while keyed keeps what to put back", b->play_page == 0 && b->chain_pos == 1, 1);
        b->chain_len = 0;
        page(0, 1)->notes[3] = 1; page(0, 1)->start = 3; page(0, 1)->len = 4;
        pp_key_down(0, PP_ROOT_KEY);
        check("no chain: the page shown, from its first step", b->play_page == 1 && b->pos == 3, 1);
        pp_set_hold(0, 1);
        pp_key_up(0, PP_ROOT_KEY);
        check("HOLD takes over", pp_running(0) && !b->keyed, 1);
        pp_set_hold(0, 0);
    }
    fresh();
    for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1;
    pp_rewind(0);
    check("rewind silences", sounding, 0);
    {   /* stopped, a rewind (a MIDI start reaches both modes) leaves the page shown alone */
        pp_bank_t *b = &pp_bank[0];
        uint8_t hold = b->hold, down = (uint8_t)b->down, len = b->chain_len, c0 = b->chain[0], sel = b->sel, count = b->count;
        b->hold = 0; b->down = 0;
        while (b->count < 3) pp_page_next(0);
        b->chain[0] = 0; b->chain_len = 1; b->sel = 2;
        pp_rewind(0);
        check("stopped rewind keeps the page", b->sel, 2);
        b->hold = 1;
        pp_rewind(0);
        check("running rewind goes to the chain's start", b->sel, 0);
        b->hold = hold; b->down = down; b->chain_len = len; b->chain[0] = c0; b->sel = sel; b->count = count;
        pp_rewind(0);
    }
    pp_set_hold(0, 0);
    ticks(0, 200);
    check("every note released", offs, ons);
    check("nothing left sounding", sounding, 0);

    /* --- chain: A > B > B > C, two steps per page, twice around; both Bs complete --- */
    fresh();
    pp_page_next(0); pp_page_next(0);
    for (int i = 0; i < 3; i++) { page(0, i)->len = 2; page(0, i)->notes[0] = 1u << i; page(0, i)->notes[1] = 1u << (i + 8); }
    pp_view_toggle(0);
    check("view shows the chain", pp_bank[0].view, 1);
    { static const int8_t want[] = { 0, 1, 1, 2 };
      pp_chain_pick(0, -9);
      for (int i = 0; i < 4; i++) { pp_chain_pick(0, want[i] - pp_bank[0].chain_pick); check("insert", pp_chain_insert(0), 0); }
      check("chain length", pp_bank[0].chain_len, 4);
      pp_set_hold(0, 1);
      ticks(0, 1);
      for (int lap = 0; lap < 2; lap++)
          for (int i = 0; i < 4; i++) {
              check("chain plays the occurrence", pp_bank[0].chain_pos, i);
              check("first step's note", last_key, want[i]);
              check("grid follows", pp_bank[0].sel, want[i]);
              ticks(0, 24);
              check("second step's note", last_key, want[i] + 8);
              ticks(0, 24);
          }
    }
    /* switching views doesn't disturb playback */
    { int pos = pp_bank[0].pos, at = pp_bank[0].chain_pos, el = pp_bank[0].elapsed;
      pp_view_toggle(0); pp_view_toggle(0);
      check("view keeps pos", pp_bank[0].pos, pos); check("view keeps occurrence", pp_bank[0].chain_pos, at); check("view keeps timing", pp_bank[0].elapsed, el); }
    /* manual navigation suspends following; the cursor is free on a page that isn't playing; resume returns */
    pp_view_toggle(0);
    while (pp_bank[0].play_page != 0) ticks(0, 1);
    pp_page_next(0);
    check("following suspended", pp_bank[0].follow, 0);
    check("shows the chosen page", pp_bank[0].sel, 1);
    { int cur = pp_bank[0].cursor;
      pp_move_cursor(0, 1);
      check("cursor free off the playhead", pp_bank[0].cursor, cur + 1); }
    while (pp_bank[0].play_page != 2) ticks(0, 1);
    check("stays while suspended", pp_bank[0].sel, 1);
    pp_resume_follow(0);
    check("resume shows the playing page", pp_bank[0].sel, 2);
    check("following resumed", pp_bank[0].follow, 1);
    pp_view_toggle(0);
    /* removing the occurrence playing: it finishes, and its successor plays */
    pp_set_hold(0, 0); ticks(0, 1); pp_set_hold(0, 1); ticks(0, 1);
    check("restart from the first entry", pp_bank[0].chain_pos, 0);
    pp_bank[0].chain_cursor = 0;
    pp_chain_remove(0);
    check("removed", pp_bank[0].chain_len, 3);
    check("still the page that was playing", pp_bank[0].play_page, 0);
    ticks(0, 48);
    check("then the successor", pp_bank[0].chain_pos, 0);
    check("which is B", pp_bank[0].play_page, 1);
    /* inserting before the occurrence playing keeps it the one playing */
    pp_bank[0].chain_cursor = 0; pp_bank[0].chain_pick = 2;
    pp_chain_insert(0);
    check("occurrence moved along", pp_bank[0].chain_pos, 1);
    check("same page", pp_bank[0].chain[1], 1);
    /* limits */
    pp_set_hold(0, 0); ticks(0, 1);
    pp_bank[0].chain_cursor = pp_bank[0].chain_len;
    while (pp_bank[0].chain_len < PP_CHAIN_MAX) check("fill", pp_chain_insert(0), 0);
    check("full", pp_chain_insert(0), -1);
    check("cursor stays on the chain", pp_bank[0].chain_cursor < PP_CHAIN_MAX, 1);
    pp_bank[0].chain_cursor = PP_CHAIN_MAX;
    pp_chain_move(0, 1);
    check("cursor stops at the last slot", pp_bank[0].chain_cursor, PP_CHAIN_MAX - 1);
    pp_chain_pick(0, -99);
    check("pick stops at A", pp_bank[0].chain_pick, 0);
    pp_chain_pick(0, 99);
    check("pick stops at the last page", pp_bank[0].chain_pick, pp_bank[0].count - 1);
    /* emptying the chain goes back to looping the selected page, with nothing left sounding */
    pp_set_hold(0, 1); ticks(0, 5);
    pp_bank[0].chain_cursor = 0;
    while (pp_bank[0].chain_len) pp_chain_remove(0);
    pp_chain_remove(0);
    pp_bank[0].sel = 2;
    ticks(0, 100);
    check("no chain: the selected page", pp_bank[0].play_page, 2);
    pp_set_hold(0, 0);
    ticks(0, 1);
    check("chain: every note released", offs, ons);

    /* --- #8: the cursor walks the chain A > B > A > C by section ends; D, not in it, wraps on itself --- */
    fresh();
    for (int i = 0; i < 3; i++) pp_page_next(0);
    page(0, 0)->start = 2; page(0, 0)->len = 3;             /* A: steps 2..4 */
    page(0, 1)->len = 2;                                    /* B: 0..1 */
    page(0, 2)->start = 4; page(0, 2)->len = 4;             /* C: 4..7 */
    { static const uint8_t c[] = { 0, 1, 0, 2 };
      for (int i = 0; i < 4; i++) pp_bank[0].chain[i] = c[i];
      pp_bank[0].chain_len = 4; }
    pp_bank[0].sel = 0; pp_bank[0].cursor = 2;
    pp_move_cursor(0, 2);
    check("within A", pp_bank[0].cursor, 4); check("still A", pp_bank[0].sel, 0);
    pp_move_cursor(0, 1);
    check("on to B", pp_bank[0].sel, 1); check("B's first step", pp_bank[0].cursor, 0); check("occurrence 1", pp_bank[0].edit_occ, 1);
    pp_move_cursor(0, 2);
    check("on to the second A", pp_bank[0].sel, 0); check("A's first step", pp_bank[0].cursor, 2); check("occurrence 2", pp_bank[0].edit_occ, 2);
    pp_move_cursor(0, 3);
    check("then C, not B again", pp_bank[0].sel, 2); check("C's first step", pp_bank[0].cursor, 4);
    pp_move_cursor(0, 4);
    check("wraps to A", pp_bank[0].sel, 0); check("first occurrence", pp_bank[0].edit_occ, 0); check("at A's start", pp_bank[0].cursor, 2);
    pp_move_cursor(0, -1);
    check("back wraps to C", pp_bank[0].sel, 2); check("C's last step", pp_bank[0].cursor, 7);
    pp_move_cursor(0, -4);
    check("back to the second A", pp_bank[0].sel, 0); check("its last step", pp_bank[0].cursor, 4); check("occurrence 2 again", pp_bank[0].edit_occ, 2);
    /* the single-page key: wraps on the page */
    pp_set_solo(0, 1);
    pp_move_cursor(0, 1);
    check("solo stays on A", pp_bank[0].sel, 0); check("solo moves in the grid", pp_bank[0].cursor, 5);
    pp_set_solo(0, 0);
    pp_move_cursor(0, -1);
    pp_move_cursor(0, 1);
    check("released: chain again", pp_bank[0].sel, 2);
    pp_bank[0].sel = 3; pp_bank[0].cursor = 15;
    pp_move_cursor(0, 1);
    check("D wraps on itself", pp_bank[0].sel, 3); check("D's column 0", pp_bank[0].cursor, 0);
    /* repeats in a row are one visit: A > B > B > B > C > C > B > A > A > D walks A, B, C, B, A, D, and round to A */
    fresh();
    for (int i = 0; i < 3; i++) pp_page_next(0);
    for (int i = 0; i < 4; i++) page(0, i)->len = 1;
    { static const uint8_t c[] = { 0, 1, 1, 1, 2, 2, 1, 0, 0, 3 };
      for (int i = 0; i < 10; i++) pp_bank[0].chain[i] = c[i];
      pp_bank[0].chain_len = 10; }
    pp_bank[0].sel = 0; pp_bank[0].cursor = 0;
    { int got = 0;                                          /* the pages visited, a hex digit each */
      for (int i = 0; i < 7; i++) { pp_move_cursor(0, 1); got = got * 16 + pp_bank[0].sel; }
      check("repeats skipped", got, 0x1210301); }
    pp_move_cursor(0, -1);
    check("back to A", pp_bank[0].sel, 0); check("A's occurrence 0", pp_bank[0].edit_occ, 0);
    pp_move_cursor(0, -1);
    check("back wraps to D", pp_bank[0].sel, 3);
    pp_move_cursor(0, -1);
    check("back to A once", pp_bank[0].sel, 0); check("the nearer A", pp_bank[0].edit_occ, 8);
    pp_move_cursor(0, -1);
    check("then B", pp_bank[0].sel, 1);
    /* a chain of one page, repeated: the cursor wraps on that page */
    pp_bank[0].chain[0] = pp_bank[0].chain[1] = 2; pp_bank[0].chain_len = 2;
    pp_bank[0].sel = 2; pp_bank[0].edit_occ = 0; pp_bank[0].cursor = 0;
    pp_move_cursor(0, 1);
    check("one page repeated: stays", pp_bank[0].sel, 2); check("one page repeated: wraps", pp_bank[0].cursor, 0);

    /* --- starting from the chain view: from the underlined entry; from the grid, from the first --- */
    fresh();
    pp_page_next(0); pp_page_next(0);
    for (int i = 0; i < 3; i++) page(0, i)->notes[0] = 1u << i;
    { static const uint8_t c[] = { 0, 1, 2 }; for (int i = 0; i < 3; i++) pp_bank[0].chain[i] = c[i]; pp_bank[0].chain_len = 3; }
    pp_set_hold_from(0, 1, 2);
    check("from the underline: C", pp_bank[0].sel, 2); check("from the underline: entry", pp_bank[0].chain_pos, 2);
    ticks(0, 1); check("C plays", last_key, 2);
    pp_set_hold_from(0, 1, 0);
    check("already playing: no restart", pp_bank[0].chain_pos, 2);
    pp_set_hold(0, 0);
    pp_set_hold(0, 1);
    check("from the grid: A", pp_bank[0].sel, 0); check("from the grid: entry", pp_bank[0].chain_pos, 0);
    pp_set_hold(0, 0);
    pp_set_hold_from(0, 1, 3);
    check("underline on the free slot: from A", pp_bank[0].sel, 0);
    pp_set_hold(0, 0);

    /* --- #8: the single-page key loops one page under HOLD; releasing it mid-loop goes on along the chain --- */
    fresh();
    pp_page_next(0); pp_page_next(0);
    for (int i = 0; i < 3; i++) { page(0, i)->len = 2; page(0, i)->notes[0] = 1u << i; }
    for (int i = 0; i < 3; i++) pp_bank[0].chain[i] = (uint8_t)i;
    pp_bank[0].chain_len = 3;
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("chain starts at A", pp_bank[0].play_page, 0);
    pp_set_solo(0, 1);
    for (int lap = 0; lap < 3; lap++) { ticks(0, 48); check("solo loops A", pp_bank[0].play_page, 0); check("A's note", last_key, 0); }
    ticks(0, 24);                                           /* mid-loop */
    pp_set_solo(0, 0);
    check("finishes A first", pp_bank[0].play_page, 0);
    ticks(0, 24);
    check("then B", pp_bank[0].play_page, 1); check("B's note", last_key, 1);
    check("grid follows", pp_bank[0].sel, 1);
    pp_set_hold(0, 0); ticks(0, 1);
    /* starting with the key held loops the page shown, then the chain goes on after it */
    pp_bank[0].sel = 1;
    pp_set_solo(0, 1);
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("starts on the page shown", pp_bank[0].play_page, 1);
    ticks(0, 96);
    check("still B", pp_bank[0].play_page, 1);
    pp_set_solo(0, 0);
    ticks(0, 48);
    check("then C", pp_bank[0].play_page, 2);
    pp_set_hold(0, 0);
    ticks(0, 1);
    check("#8: every note released", offs, ons);

    /* --- Shift + a note already there erases just that note --- */
    fresh();
    pp_note_entry(0, 3);
    check("entry moves the cursor", pp_bank[0].cursor, 1);
    pp_move_cursor(0, -1);
    pp_note_entry(0, 5);
    check("stacks", page(0, 0)->notes[0], 1 << 3 | 1 << 5);
    pp_move_cursor(0, -1);
    pp_note_entry(0, 3);
    check("erases only that note", page(0, 0)->notes[0], 1 << 5);
    check("erasing keeps the cursor", pp_bank[0].cursor, 0);
    pp_note_entry(0, 3);
    check("enters it again", page(0, 0)->notes[0], 1 << 5 | 1 << 3);

    /* --- a column holds no more notes than the mode has voices: synth 6, drum 12 --- */
    for (int m = 0; m < 2; m++) {
        int voices = m ? PP_VOICES_DRUM : PP_VOICES_SYNTH;
        memset(pp_bank, 0, sizeof pp_bank);
        pp_init(m);
        for (int k = 0; k < voices; k++) {
            pp_bank[m].cursor = 0;
            check("up to the voices", pp_note_entry(m, k), 0);
        }
        uint32_t full = (1u << voices) - 1;
        check("full column", (int)page(m, 0)->notes[0], (int)full);
        pp_bank[m].cursor = 0;
        check("one more refused", pp_note_entry(m, voices), -1);
        check("refused: column unchanged", (int)page(m, 0)->notes[0], (int)full);
        check("refused: cursor stays", pp_bank[m].cursor, 0);
        check("erasing a full column", pp_note_entry(m, 0), 0);
        check("erased", (int)page(m, 0)->notes[0], (int)(full & ~1u));
        pp_bank[m].cursor = 0;
        check("room again", pp_note_entry(m, voices), 0);
        pp_bank[m].cursor = 0;
        check("full again", pp_note_entry(m, voices + 1), -1);
        /* the same at the playhead */
        pp_bank[m].cursor = 5;
        pp_set_hold(m, 1);
        check("playing: refused at the playhead", pp_note_entry(m, voices + 1), -1);
        check("playing: column unchanged", (int)page(m, 0)->notes[0], (int)(full & ~1u) | 1 << voices);
        pp_silence_all(m);
    }
    /* while playing: at the playhead; the erased note still gets its note-off */
    fresh();
    page(0, 0)->notes[0] = 1 << 4;
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("note sounding", sounding, 1);
    pp_note_entry(0, 4);
    check("erased at the playhead", page(0, 0)->notes[0], 0);
    pp_note_entry(0, 6);
    check("added at the playhead", page(0, 0)->notes[0], 1 << 6);
    ticks(0, 24);
    check("erased note released", sounding, 0);
    { int n = ons; ticks(0, 24 * 15 - 1); check("nothing else plays", ons, n);
      ticks(0, 1); check("added note plays next time", last_key, 6); }
    pp_set_hold(0, 0);
    ticks(0, 1);
    check("erase: every note released", offs, ons);

    /* --- saving: everything comes back, in the mode it belongs to --- */
    { static char text[PP_STORE_MAX + 8], again[PP_STORE_MAX + 8], bad[PP_STORE_MAX + 8];
      static pp_bank_t saved;
      fresh();
      fill_all(0);
      int n = pp_serialize(0, text, sizeof text);
      check("largest save fits", n, PP_STORE_MAX);
      check("too small a buffer refuses", pp_serialize(0, text, n - 1), 0);
      n = pp_serialize(0, text, sizeof text);
      memcpy(&saved, &pp_bank[0], sizeof saved);
      check("reads in another mode", pp_parse(1, text, n), 0);
      check("pages back", pp_bank[1].count, PP_PAGES);
      check("selected page back", pp_bank[1].sel, 5);
      check("pitch arrow back", pp_bank[1].pitch_key, 19);
      check("chain back", pp_bank[1].chain_len, PP_CHAIN_MAX);
      for (int i = 0; i < PP_CHAIN_MAX; i++) check("chain entry", pp_bank[1].chain[i], saved.chain[i]);
      check("same text again", pp_serialize(1, again, sizeof again), n);
      check("identical", memcmp(text, again, n), 0);
      for (int i = 0; i < PP_PAGES; i++) {
          check("start", pp_bank[1].pages[i].start, saved.pages[i].start);
          check("len", pp_bank[1].pages[i].len, saved.pages[i].len);
          check("swing", pp_bank[1].pages[i].swing, saved.pages[i].swing);
          check("dir", pp_bank[1].pages[i].dir, saved.pages[i].dir);
          for (int c = 0; c < PP_COLS; c++) check("notes", (int)pp_bank[1].pages[i].notes[c], (int)saved.pages[i].notes[c]);
      }
      check("velocities kept", pp_bank[1].vcount, saved.vcount);
      check("velocities", memcmp((const void *)pp_bank[1].vcode, (const void *)saved.vcode, saved.vcount * 2) |
                          memcmp((const void *)pp_bank[1].vval, (const void *)saved.vval, saved.vcount), 0);
      check("only soft notes take room", saved.vcount, PP_PAGES * PP_COLS * PP_VOICES_DRUM / 2);
      /* a PP1 save (0.6.4 and older): no velocities, so none given */
      { static char old[PP_HEADER_TEST + PP_COLS * 6 + 8 + 4 + 1];
        char *o = old;
        o += sprintf(o, "PP1" "01" "00" "07" "00");       /* one page, A shown, the arrow on C, no chain */
        o += sprintf(o, "00" "10" "32" "00");             /* start, length, swing, direction */
        for (int c = 0; c < PP_COLS; c++) o += sprintf(o, "%06X", c == 3 ? 0x81 : 0);
        o += sprintf(o, "0000");
        fix_sum(old, (int)(o - old));
        check("PP1 loads", pp_parse(1, old, (int)(o - old)), 0);
        check("PP1 notes", (int)pp_bank[1].pages[0].notes[3], 0x81);
        check("PP1 swing", pp_bank[1].pages[0].swing, 50);
        check("PP1: no velocity", pp_vel(1, 0, 3, 0) | pp_vel(1, 0, 3, 7), 0);
        check("saved again as PP4", pp_serialize(1, again, sizeof again) > 0 && again[2] == '4', 1); }
      /* PP4 writes velocities only for a page with a soft note; PP3 wrote them for every page, and still loads */
      { static char t4[PP_STORE_MAX + 8];
        fresh();
        pp_note_entry(0, 2);
        pp_note_entry(0, 3);
        int full = pp_serialize(0, t4, sizeof t4);
        check("all full: no velocities", full, PP_HEADER_TEST + PP_PAGE_TEST + 6 + 4);
        check("no flag", t4[PP_HEADER_TEST + 6], '0');
        pp_note_velocity(0, 0, 1, 3, 33);
        int soft = pp_serialize(0, t4, sizeof t4);
        check("one soft: every note's velocity", soft, full + 2 * 2);
        check("flagged", t4[PP_HEADER_TEST + 6], '8');
        check("full written as 00", t4[PP_HEADER_TEST + PP_PAGE_TEST] == '0' && t4[PP_HEADER_TEST + PP_PAGE_TEST + 1] == '0', 1);
        check("loads", pp_parse(1, t4, soft), 0);
        check("soft back", pp_vel(1, 0, 1, 3), 33);
        check("full back", pp_vel(1, 0, 0, 2), 0);
        t4[2] = '3'; t4[PP_HEADER_TEST + 6] = '0';           /* as PP3 wrote it: no flag, velocities anyway */
        fix_sum(t4, soft);
        check("PP3 loads", pp_parse(1, t4, soft), 0);
        check("PP3 soft back", pp_vel(1, 0, 1, 3), 33);
        check("PP3 direction", pp_bank[1].pages[0].dir, PP_DIR_FORWARD); }
      /* a smaller collection leaves nothing of the larger one behind */
      fresh();
      pp_note_entry(0, 2);
      int small = pp_serialize(0, again, sizeof again);
      fill_all(1);
      check("small reads", pp_parse(1, again, small), 0);
      check("one page", pp_bank[1].count, 1);
      check("no chain", pp_bank[1].chain_len, 0);
      check("its note", (int)pp_bank[1].pages[0].notes[0], 1 << 2);
      check("later columns empty", (int)pp_bank[1].pages[0].notes[1], 0);
      check("later pages empty", (int)pp_bank[1].pages[1].notes[0], 0);
      pp_page_next(1);
      check("next page is blank", (int)pp_bank[1].pages[1].len, PP_COLS);
      /* bad saves are refused and change nothing */
      fresh();
      fill_all(0);
      n = pp_serialize(0, text, sizeof text);
      fresh();
      pp_note_entry(0, 9);
      memcpy(&saved, &pp_bank[0], sizeof saved);
      #define REFUSED(what) do { check(what, pp_parse(0, bad, n), -1); check(what " keeps the work", memcmp(&saved, &pp_bank[0], sizeof saved), 0); } while (0)
      check("null", pp_parse(0, 0, 0), -1);
      check("empty", pp_parse(0, text, 0), -1);
      check("truncated", pp_parse(0, text, n - 1), -1);
      check("too long", pp_parse(0, text, n + 1), -1);
      memcpy(bad, text, n); bad[0] = 'X'; fix_sum(bad, n); REFUSED("wrong format");
      memcpy(bad, text, n); bad[2] = '5'; fix_sum(bad, n); REFUSED("newer version");
      memcpy(bad, text, n); bad[n - 10] = '3'; bad[n - 9] = '0'; fix_sum(bad, n); REFUSED("no such rhythm");
      memcpy(bad, text, n); bad[n - 6] = '0'; bad[n - 5] = '2'; fix_sum(bad, n); REFUSED("no such rhythm mode");
      memcpy(bad, text, n); bad[n - 1] = bad[n - 1] == '0' ? '1' : '0'; REFUSED("bad check");
      memcpy(bad, text, n); bad[40] = bad[40] == '0' ? '1' : '0'; REFUSED("one changed character");
      memcpy(bad, text, n); bad[3] = '1'; bad[4] = '1'; fix_sum(bad, n); REFUSED("too many pages");
      memcpy(bad, text, n); bad[5] = '1'; bad[6] = '0'; fix_sum(bad, n); REFUSED("selected page doesn't exist");
      memcpy(bad, text, n); bad[7] = '1'; bad[8] = '8'; fix_sum(bad, n); REFUSED("bad pitch");
      memcpy(bad, text, n); bad[11] = '1'; bad[12] = '0'; fix_sum(bad, n); REFUSED("chain names a missing page");
      { int page0 = 11 + PP_CHAIN_MAX * 2;
        memcpy(bad, text, n); bad[page0 + 2] = '0'; bad[page0 + 3] = '0'; fix_sum(bad, n); REFUSED("zero length");
        memcpy(bad, text, n); bad[page0 + 2] = '1'; bad[page0 + 3] = '1'; fix_sum(bad, n); REFUSED("section past the end");
        memcpy(bad, text, n); bad[page0 + 4] = '0'; bad[page0 + 5] = '0'; fix_sum(bad, n); REFUSED("bad swing");
        memcpy(bad, text, n); bad[page0 + 6] = '0'; bad[page0 + 7] = '3'; fix_sum(bad, n); REFUSED("bad direction");
        memcpy(bad, text, n); bad[page0 + 8] = 'g'; fix_sum(bad, n); REFUSED("not hex");
        memcpy(bad, text, n); bad[page0 + PP_PAGE_TEST] = '8'; fix_sum(bad, n); REFUSED("velocity past 127");
        memcpy(bad, text, n); bad[page0 + 8] = 'F'; fix_sum(bad, n); REFUSED("more notes than velocities, or a column too full"); }
      /* loading while playing stops cleanly */
      fresh();
      page(0, 0)->notes[0] = 1;
      n = pp_serialize(0, text, sizeof text);
      pp_set_hold(0, 1);
      ticks(0, 1);
      check("playing before load", sounding, 1);
      check("loads", pp_parse(0, text, n), 0);
      check("load silences", sounding, 0);
      check("load stops", pp_running(0), 0);
      ticks(0, 50);
      check("nothing plays after load", sounding, 0);
      check("load: every note released", offs, ons);
      /* new */
      fill_all(0);
      pp_clear(0);
      check("new: one page", pp_bank[0].count, 1);
      check("new: no chain", pp_bank[0].chain_len, 0);
      check("new: blank", (int)pp_bank[0].pages[0].notes[0], 0);
      check("new: settings", pp_bank[0].pages[0].len, PP_COLS);
      /* the views cycle and leave playback alone */
      fresh();
      pp_view_toggle(0); check("chain view", pp_bank[0].view, PP_VIEW_CHAIN);
      pp_view_toggle(0); check("saved view", pp_bank[0].view, PP_VIEW_SAVED);
      pp_view_toggle(0); check("back to the grid", pp_bank[0].view, PP_VIEW_GRID);
    }

    /* --- page copy, cut, paste and undo --- */
    {
        pp_bank_t *b = &pp_bank[1];
        fresh();
        check("paste with nothing copied", pp_page_paste(1), PP_OP_EMPTY);
        check("undo with nothing done", pp_undo(1), PP_OP_EMPTY);
        pp_page_next(1); pp_page_next(1); pp_page_next(1);       /* A B C D */
        for (int i = 0; i < 4; i++) { page(1, i)->notes[0] = 1u << i; page(1, i)->swing = (uint8_t)(30 + i); }
        page(1, 2)->len = 8; page(1, 2)->dir = PP_DIR_REVERSE;
        /* copy C, paste over A: everything about the page comes along, and C keeps its own */
        b->sel = 2;
        check("copy", pp_page_copy(1), PP_OP_OK);
        b->sel = 0;
        check("paste", pp_page_paste(1), PP_OP_OK);
        check("pasted notes", (int)page(1, 0)->notes[0], 1 << 2);
        check("pasted swing", page(1, 0)->swing, 32);
        check("pasted length", page(1, 0)->len, 8);
        check("pasted direction", page(1, 0)->dir, PP_DIR_REVERSE);
        check("C still there", (int)page(1, 2)->notes[0], 1 << 2);
        check("drum clipboard only", pp_page_paste(0), PP_OP_EMPTY);
        check("undo paste", pp_undo(1), PP_OP_OK);
        check("A back", (int)page(1, 0)->notes[0], 1);
        check("A's swing back", page(1, 0)->swing, 30);
        check("redo paste", pp_redo(1), PP_OP_OK);
        check("redo: C's pattern on A", (int)page(1, 0)->notes[0], 1 << 2);
        check("redo: A selected", b->sel, 0);
        check("nothing more to redo", pp_redo(1), PP_OP_EMPTY);
        pp_undo(1);
        /* paste as a new page */
        check("paste new", pp_page_paste_new(1), PP_OP_OK);
        check("paste new: count", b->count, 5);
        check("paste new: selected", b->sel, 4);
        check("paste new: notes", (int)page(1, 4)->notes[0], 1 << 2);
        check("undo paste new", pp_undo(1), PP_OP_OK);
        check("undo paste new: count", b->count, 4);
        check("undo paste new: slot blank", pp_page_blank(1, 4), 1);
        check("undo paste new: A selected again", b->sel, 0);
        check("redo paste new", pp_redo(1), PP_OP_OK);
        check("redo paste new: count", b->count, 5);
        check("redo paste new: selected", b->sel, 4);
        check("redo paste new: notes", (int)page(1, 4)->notes[0], 1 << 2);
        pp_undo(1);
        /* cut D and paste it over B: a move. Pages stay put and the chain, about positions, never changes */
        { static const uint8_t c[] = { 0, 1, 2, 3, 2, 1, 0 }; for (int i = 0; i < 7; i++) b->chain[i] = c[i]; b->chain_len = 7; }
        b->sel = 3;
        check("cut D", pp_page_cut(1), PP_OP_OK);
        check("cut: forgets the redo", pp_redo(1), PP_OP_EMPTY);
        check("cut: D blank", pp_page_blank(1, 3), 1);
        check("cut: D's settings reset", page(1, 3)->swing, PP_SWING_NONE);
        check("cut: still four pages", b->count, 4);
        check("cut: chain untouched", b->chain_len, 7);
        check("cut: D still in the chain", b->chain[3], 3);
        b->sel = 1;
        check("paste over B", pp_page_paste(1), PP_OP_OK);
        check("B has D's pattern", (int)page(1, 1)->notes[0], 1 << 3);
        check("B has D's swing", page(1, 1)->swing, 33);
        check("C unmoved", (int)page(1, 2)->notes[0], 1 << 2);
        check("chain still untouched", b->chain[1] << 12 | b->chain[2] << 8 | b->chain[3] << 4 | b->chain[5], 0x1231);
        check("paste again", pp_page_paste(1), PP_OP_OK);   /* changes nothing, so it is no edit */
        /* undo: the paste, the cut, then the pages made at the start */
        check("undo paste", pp_undo(1), PP_OP_OK);
        check("B's own pattern back", (int)page(1, 1)->notes[0], 1 << 1);
        check("undo cut", pp_undo(1), PP_OP_OK);
        check("D's pattern back", (int)page(1, 3)->notes[0], 1 << 3);
        check("D selected", b->sel, 3);
        check("undo making D", pp_undo(1), PP_OP_OK);
        check("three pages", b->count, 3);
        check("C selected", b->sel, 2);
        pp_undo(1); pp_undo(1);
        check("nothing older", pp_undo(1), PP_OP_EMPTY);
        check("one page", b->count, 1);
        check("redo all three", pp_redo(1) | pp_redo(1) | pp_redo(1), PP_OP_OK);
        check("four pages again", b->count, 4);

        /* notes: each one an edit; undo puts the cursor where it was */
        fresh();
        pp_note_entry(1, 3);
        pp_note_entry(1, 4);
        pp_note_entry(1, 4);                                     /* the cursor moved on: a second note */
        check("three notes", (int)(page(1, 0)->notes[0] | page(1, 0)->notes[1] | page(1, 0)->notes[2]), 1 << 3 | 1 << 4);
        check("undo note", pp_undo(1), PP_OP_OK);
        check("undo note: gone", (int)page(1, 0)->notes[2], 0);
        check("undo note: cursor back", b->cursor, 2);
        pp_undo(1); pp_undo(1);
        check("undo notes: page blank", pp_page_blank(1, 0), 1);
        check("undo notes: cursor at the first", b->cursor, 0);
        check("redo note", pp_redo(1), PP_OP_OK);
        check("redo note: back", (int)page(1, 0)->notes[0], 1 << 3);
        /* the user's case: paste onto a blank page, add notes, undo takes back the notes first */
        fresh();
        page(1, 0)->notes[0] = 1;
        pp_page_copy(1);
        pp_page_next(1);
        pp_page_paste(1);
        b->cursor = 5;
        pp_note_entry(1, 9);
        pp_undo(1);
        check("pasted page keeps the paste", (int)page(1, 1)->notes[0], 1);
        check("the added note goes", (int)page(1, 1)->notes[5], 0);
        /* erasing a note by entering it again is an edit too */
        b->cursor = 0;
        pp_note_entry(1, 0);
        check("erased", (int)page(1, 1)->notes[0], 0);
        pp_undo(1);
        check("erase undone", (int)page(1, 1)->notes[0], 1);

        /* turns of one knob on one page are one edit; another knob starts another */
        fresh();
        pp_note_entry(1, 0);                                     /* something for the rotation to move */
        for (int i = 0; i < 5; i++) pp_rotate(1, 1);
        b->cursor = 9;
        page(1, 0)->notes[9] = 2;                                /* something for the erase to clear */
        pp_erase_move(1, 1);
        for (int i = 0; i < 3; i++) pp_rotate(1, 1);
        pp_undo(1);
        check("undo the last turns", (int)page(1, 0)->notes[5], 1);
        pp_undo(1);
        check("undo the erase", (int)page(1, 0)->notes[9], 2);
        page(1, 0)->notes[9] = 0;
        pp_undo(1);
        check("undo the first turns", (int)page(1, 0)->notes[0], 1);
        pp_undo(1);
        check("nothing else", pp_undo(1), PP_OP_EMPTY);
        /* a turn that changes nothing is no edit */
        pp_rotate(1, 1);
        check("rotating a blank page: no edit", pp_undo(1), PP_OP_EMPTY);
        page(1, 0)->notes[2] = 1;
        pp_rotate(1, 1); pp_rotate(1, -1);
        check("turned back: no edit", pp_undo(1), PP_OP_EMPTY);
        page(1, 0)->notes[2] = 0;
        /* settings are not edits: nothing to undo, redo is kept, and undoing other edits leaves them alone */
        pp_add_swing(1, 5);
        check("swing: nothing to undo", pp_undo(1), PP_OP_EMPTY);
        check("swing stays", page(1, 0)->swing, 55);
        pp_add_length(1, -8); pp_move_section(1, 4); pp_add_dir(1, 1);
        check("section, direction: nothing to undo", pp_undo(1), PP_OP_EMPTY);
#define SETTINGS(s, l, w, d) (page(1, 0)->start == (s) && page(1, 0)->len == (l) && page(1, 0)->swing == (w) && page(1, 0)->dir == (d))
        check("they stay", SETTINGS(4, 8, 55, 1), 1);
        b->cursor = 0;
        pp_note_entry(1, 0);
        b->cursor = 0;
        pp_erase_move(1, 1);
        pp_add_swing(1, 5);
        pp_erase_move(1, 1);                                     /* joins the erase before the swing turn */
        pp_add_swing(1, 1);
        pp_add_length(1, 2);
        pp_undo(1);
        check("erase undone", (int)page(1, 0)->notes[0], 1);
        check("not the settings", SETTINGS(4, 10, 61, 1), 1);
        pp_add_swing(1, 1); pp_move_section(1, 1); pp_add_dir(1, 1);
        check("redo survives turning settings", pp_redo(1), PP_OP_OK);
        check("redone, at the settings now", page(1, 0)->notes[0] == 0 && SETTINGS(5, 10, 62, 2), 1);
        pp_undo(1);
        /* a cut takes the settings with it, so undoing it brings them back: all, so the section fits the page */
        pp_page_cut(1);
        check("cut: settings reset", SETTINGS(0, PP_COLS, PP_SWING_NONE, 0), 1);
        pp_add_swing(1, 3); pp_add_length(1, -1);
        pp_undo(1);
        check("cut undone: its settings back", SETTINGS(5, 10, 62, 2), 1);
        page(1, 0)->start = 8; page(1, 0)->len = 8;
        pp_page_copy(1);
        page(1, 0)->start = 0;                                   /* only the start differs from the clipboard's */
        pp_page_paste(1);
        pp_move_section(1, -8); pp_add_length(1, 8);
        pp_undo(1);
        check("paste undone: the section fits", SETTINGS(0, 8, 62, 2), 1);
        pp_redo(1);
        check("paste redone: the section fits", SETTINGS(8, 8, 62, 2), 1);
#undef SETTINGS
        /* a page that goes and comes back keeps the swing it had last */
        pp_page_next(1);
        pp_add_swing(1, 9); pp_add_length(1, -5); pp_add_dir(1, 2);
        pp_undo(1);
        check("new page undone", b->count, 1);
        pp_redo(1);
        check("new page back, with its swing", page(1, 1)->swing, 59);
        check("and its section and direction", page(1, 1)->len == PP_COLS - 5 && page(1, 1)->dir == 2, 1);
        pp_page_delete(1);
        pp_undo(1);
        pp_add_swing(1, 1);
        pp_redo(1);
        check("deleted again", b->count, 1);
        pp_undo(1);
        check("and back, with its last swing", page(1, 1)->swing, 60);
        fresh();
        /* the same knob on another page is another edit */
        pp_page_next(1);
        page(1, 0)->notes[0] = page(1, 1)->notes[0] = 1;
        pp_rotate(1, 1);
        b->sel = 0;
        pp_rotate(1, 1);
        pp_undo(1);
        check("A's rotation undone", (int)page(1, 0)->notes[0], 1);
        check("B's kept", (int)page(1, 1)->notes[1], 1);
        /* erasing */
        fresh();
        pp_note_entry(1, 1); pp_note_entry(1, 2); pp_note_entry(1, 3);
        b->cursor = 0;
        pp_erase_move(1, 1); pp_erase_move(1, 1);
        check("erased two", (int)(page(1, 0)->notes[0] | page(1, 0)->notes[1]), 0);
        pp_undo(1);
        check("erasing undone at once", (int)(page(1, 0)->notes[0] | page(1, 0)->notes[1]), 1 << 1 | 1 << 2);

        /* the chain: inserts, removes, and picks on one entry */
        fresh();
        pp_page_next(1); pp_page_next(1);                        /* A B C */
        b->chain_pick = 0; pp_chain_insert(1);
        b->chain_pick = 1; pp_chain_insert(1);                   /* A > B */
        b->chain_cursor = 0;
        pp_chain_pick(1, 1); pp_chain_pick(1, 1);                /* C > B; the second turn is past the last page */
        check("picked C", b->chain[0], 2);
        b->chain_cursor = 1;
        pp_chain_remove(1);                                      /* C */
        check("removed", b->chain_len, 1);
        pp_undo(1);
        check("undo remove", b->chain_len << 8 | b->chain[0] << 4 | b->chain[1], 0x221);
        check("undo remove: cursor", b->chain_cursor, 1);
        pp_undo(1);
        check("undo picks at once", b->chain[0], 0);
        check("undo picks: cursor", b->chain_cursor, 0);
        pp_undo(1); pp_undo(1);
        check("undo inserts", b->chain_len, 0);
        check("pages still there", b->count, 3);
        pp_redo(1); pp_redo(1); pp_redo(1);
        check("redo picks", b->chain_len << 8 | b->chain[0] << 4 | b->chain[1], 0x221);

        /* edits made while playing are kept; undo and redo wait for stop */
        fresh();
        pp_note_entry(1, 2);
        pp_set_hold(1, 1);
        pp_note_entry(1, 5);
        check("no undo while playing", pp_undo(1), PP_OP_RUNNING);
        check("no redo while playing", pp_redo(1), PP_OP_RUNNING);
        pp_set_hold(1, 0);
        pp_undo(1);
        check("the note added while playing goes", (int)page(1, 0)->notes[1] | (int)page(1, 0)->notes[0], 1 << 2);

        /* full: the oldest go */
        fresh();
        for (int i = 0; i < 1000; i++) pp_note_entry(1, i % 3);
        { int n = 0; while (pp_undo(1) == PP_OP_OK) n++; check("undo count when full", n, PP_HISTORY / 9); }
        /* the only page: cut leaves it blank */
        fresh();
        page(1, 0)->notes[3] = 5; page(1, 0)->len = 4;
        pp_page_cut(1);
        check("only page: one page", b->count, 1);
        check("only page: blank", pp_page_blank(1, 0), 1);
        check("only page: settings", page(1, 0)->len, PP_COLS);
        check("only page: undo", pp_undo(1), PP_OP_OK);
        check("only page: notes back", (int)page(1, 0)->notes[3], 5);
        /* nothing while playing */
        page(1, 0)->notes[0] = 1;
        pp_page_copy(1);
        pp_set_hold(1, 1);
        check("no copy while playing", pp_page_copy(1), PP_OP_RUNNING);
        check("no paste while playing", pp_page_paste(1), PP_OP_RUNNING);
        check("no paste new while playing", pp_page_paste_new(1), PP_OP_RUNNING);
        check("no cut while playing", pp_page_cut(1), PP_OP_RUNNING);
        check("no undo while playing", pp_undo(1), PP_OP_RUNNING);
        pp_set_hold(1, 0);
        /* full: no new page */
        while (b->count < PP_PAGES) pp_page_next(1);
        check("paste new when full", pp_page_paste_new(1), PP_OP_FULL);
        /* a clear or a load forgets the clipboard and undo; a save does not */
        { char t[PP_STORE_MAX + 1]; check("save", pp_serialize(1, t, sizeof t) > 0, 1); }
        check("save keeps the clipboard", pp_page_paste(1), PP_OP_OK);
        pp_clear(1);
        check("clear forgets the clipboard", pp_page_paste(1), PP_OP_EMPTY);
        check("clear forgets undo", pp_undo(1), PP_OP_EMPTY);
    }

    /* --- deleting a page: later pages move down a letter, the chain follows, undo brings it all back --- */
    {
        pp_bank_t *b = &pp_bank[0];
        fresh();
        check("only page: not deleted", pp_page_delete(0), PP_OP_EMPTY);
        pp_page_next(0); pp_page_next(0); pp_page_next(0);       /* A B C D */
        for (int i = 0; i < 4; i++) page(0, i)->notes[0] = 1u << i;
        { static const uint8_t c[] = { 0, 1, 2, 1, 3 }; for (int i = 0; i < 5; i++) b->chain[i] = c[i]; b->chain_len = 5; }
        b->chain_cursor = 4;
        pp_set_hold(0, 1);
        check("not while playing", pp_page_delete(0), PP_OP_RUNNING);
        pp_set_hold(0, 0);
        b->sel = 1;                                              /* starting moved it to the chain's first */
        check("delete B", pp_page_delete(0), PP_OP_OK);
        check("three pages", b->count, 3);
        check("C is now B", (int)page(0, 1)->notes[0], 1 << 2);
        check("D is now C", (int)page(0, 2)->notes[0], 1 << 3);
        check("the old last slot is blank", pp_page_blank(0, 3), 1);
        check("chain: A > B > C", b->chain_len << 12 | b->chain[0] << 8 | b->chain[1] << 4 | b->chain[2], 0x3012);
        check("chain cursor kept in range", b->chain_cursor, 3);
        check("the page after is selected", b->sel, 1);
        check("undo delete", pp_undo(0), PP_OP_OK);
        check("undo: four pages", b->count, 4);
        check("undo: B back", (int)page(0, 1)->notes[0], 1 << 1);
        check("undo: D back", (int)page(0, 3)->notes[0], 1 << 3);
        check("undo: chain back", b->chain_len << 16 | b->chain[1] << 12 | b->chain[2] << 8 | b->chain[3] << 4 | b->chain[4], 0x51213);
        check("undo: B selected", b->sel, 1);
        check("redo delete", pp_redo(0), PP_OP_OK);
        check("redo: three pages", b->count, 3);
        check("redo: chain", b->chain_len, 3);
        /* the last page: the one before is selected */
        b->sel = 2;
        pp_page_delete(0);
        check("last deleted: two pages", b->count, 2);
        check("last deleted: B selected", b->sel, 1);
        check("last deleted: chain A > B", b->chain_len << 8 | b->chain[0] << 4 | b->chain[1], 0x201);
        /* a page made after a delete reuses a blank slot */
        check("new page", pp_page_next(0), 1);
        check("new page is blank", pp_page_blank(0, 2), 1);
    }

    /* --- velocity: given after the entry, played, kept by undo, redo, rotation, cut and paste --- */
    {
        pp_bank_t *b = &pp_bank[0];
        fresh();
        pp_note_entry(0, 4);                                     /* column 0 */
        check("no velocity yet", pp_vel(0, 0, 0, 4), 0);
        pp_note_velocity(0, 0, 0, 4, 40);
        check("velocity given", pp_vel(0, 0, 0, 4), 40);
        pp_note_velocity(0, 0, 0, 5, 90);
        check("no note there: nothing", pp_vel(0, 0, 0, 5), 0);
        pp_note_velocity(0, 0, 0, 4, 0);
        check("out of range: nothing", pp_vel(0, 0, 0, 4), 40);
        pp_note_entry(0, 7);                                     /* column 1, no velocity given */
        pp_set_hold(0, 1);
        ticks(0, 1);
        check("plays at its velocity", last_vel, 40);
        ticks(0, 24);
        check("none given: stock's 127", last_vel, PP_VELOCITY);
        pp_set_hold(0, 0);
        /* undo and redo bring the note back as played */
        pp_undo(0); pp_undo(0);
        check("undone: velocity cleared", pp_vel(0, 0, 0, 4), 0);
        pp_redo(0);
        check("redone: as played", pp_vel(0, 0, 0, 4), 40);
        /* erasing clears it; undo puts it back */
        b->cursor = 0;
        pp_note_entry(0, 4);
        check("erased: velocity cleared", pp_vel(0, 0, 0, 4), 0);
        pp_undo(0);
        check("erase undone: as played", pp_vel(0, 0, 0, 4), 40);
        /* the velocity moves with its note */
        pp_rotate(0, 3);
        check("rotated", pp_vel(0, 0, 3, 4), 40);
        check("rotated: none left behind", pp_vel(0, 0, 0, 4), 0);
        pp_undo(0);
        check("rotation undone", pp_vel(0, 0, 0, 4), 40);
        pp_page_copy(0);
        pp_page_next(0);
        pp_page_paste(0);
        check("pasted with it", pp_vel(0, 1, 0, 4), 40);
        pp_page_cut(0);
        check("cut: cleared", pp_vel(0, 1, 0, 4), 0);
        pp_undo(0);
        check("cut undone", pp_vel(0, 1, 0, 4), 40);
        pp_erase_move(0, 1);
        check("erasing with blue clears it", pp_vel(0, 1, 0, 4), 0);
        pp_undo(0);
        check("erasing undone", pp_vel(0, 1, 0, 4), 40);
        pp_page_delete(0);
        pp_undo(0);
        check("delete undone", pp_vel(0, 1, 0, 4), 40);
        pp_bank[0].sel = 0;                                     /* deleting A: B's velocities move to A with it */
        pp_page_delete(0);
        check("moved down with its page", pp_vel(0, 0, 0, 4), 40);
        check("none left behind", pp_vel(0, 1, 0, 4), 0);
        pp_undo(0);
        check("A back, B's velocity back on B", pp_vel(0, 1, 0, 4), 40);
        check("A's own back", pp_vel(0, 0, 0, 4), 40);
    }

    /* --- highlighting steps: copy, cut, paste over, insert; stopped only --- */
    {   fresh();
        for (int c = 0; c < 4; c++) pp_note_entry(0, c);   /* columns 0..3: keys 0..3 */
        pp_note_velocity(0, 0, 3, 3, 25);
        pp_bank[0].cursor = 1;
        pp_select_move(0, 1);
        pp_select_move(0, 1);                               /* 1..3 */
        int at, n;
        check("highlighted", pp_selection(0, &at, &n) && at == 1 && n == 3, 1);
        pp_select_move(0, 99);
        check("stays on the page", pp_bank[0].cursor, PP_COLS - 1);
        pp_select_move(0, -(PP_COLS - 1 - 3));              /* back to 1..3 */
        check("copy", pp_range_copy(0), PP_OP_OK);
        check("copy drops the highlight", pp_selection(0, &at, &n), 0);
        check("steps copied", pp_bank[0].clip_cols, 3);
        pp_bank[0].cursor = 8;
        check("paste over", pp_range_paste(0, 0), PP_OP_OK);
        check("pasted", page(0, 0)->notes[8] == 1 << 1 && page(0, 0)->notes[10] == 1 << 3, 1);
        check("velocity with it", pp_vel(0, 0, 10, 3), 25);
        pp_undo(0);
        check("paste undone", page(0, 0)->notes[8] | page(0, 0)->notes[10], 0);
        pp_bank[0].cursor = 2;
        check("insert", pp_range_paste(0, 1), PP_OP_OK);
        check("inserted at 2", page(0, 0)->notes[2] == 1 << 1 && page(0, 0)->notes[4] == 1 << 3, 1);
        check("old 2 and 3 pushed to 5 and 6", page(0, 0)->notes[5] == 1 << 2 && page(0, 0)->notes[6] == 1 << 3, 1);
        check("pushed velocity", pp_vel(0, 0, 6, 3), 25);
        pp_undo(0);
        check("insert undone", page(0, 0)->notes[2] == 1 << 2 && page(0, 0)->notes[5] == 0 && pp_vel(0, 0, 3, 3) == 25, 1);
        pp_bank[0].cursor = 14;                             /* inserting near the end: what passes the end is lost */
        pp_range_paste(0, 1);
        check("clipped at the page's end", page(0, 0)->notes[14] == 1 << 1 && page(0, 0)->notes[15] == 1 << 2, 1);
        pp_undo(0);
        pp_bank[0].cursor = 0;
        pp_select_move(0, 1);
        check("cut", pp_range_cut(0), PP_OP_OK);
        check("cut blank", page(0, 0)->notes[0] | page(0, 0)->notes[1], 0);
        check("rest stays", page(0, 0)->notes[2], 1 << 2);
        pp_undo(0);
        check("cut undone", page(0, 0)->notes[0] == 1 && page(0, 0)->notes[1] == 2, 1);
        check("nothing highlighted", pp_range_copy(0), PP_OP_EMPTY);
        pp_page_copy(0);
        check("a page copy is not steps", pp_bank[0].clip_cols, 0);
        check("steps paste needs steps", pp_range_paste(0, 0), PP_OP_EMPTY);
        pp_bank[0].cursor = 0;
        pp_select_move(0, 1);
        pp_set_hold(0, 1);
        check("playing drops the highlight", pp_selection(0, &at, &n), 0);
        pp_select_move(0, 1);
        check("no highlighting while playing", pp_selection(0, &at, &n), 0);
        pp_set_hold(0, 0);
        fresh();                                            /* drum steps into synth */
        for (int k = 0; k < 8; k++) { pp_bank[1].cursor = 0; pp_note_entry(1, k); }
        pp_bank[1].cursor = 0;
        pp_select_move(1, 0);
        pp_range_copy(1);
        pp_bank[0].clip = pp_bank[1].clip; pp_bank[0].clip_cols = 1; pp_bank[0].has_clip = 1;
        check("eight into synth", pp_range_paste(0, 0), PP_OP_VOICES);
    }

    /* --- the rhythm --- */
    {
        pp_bank_t *b = &pp_bank[0];
        /* the table: 48 patterns, the single dot first, by length; stock's all-rest 31st replaced */
        check("single dot", pp_trig_len(0), 1);
        int rising = 1;
        for (int t = 1; t < PP_TRIGS; t++) if (pp_trig_len(t) < pp_trig_len(t - 1) || pp_trig_len(t) > PP_TRIG_MAX) rising = 0;
        check("by length, within the limit", rising, 1);
        check("the longest", pp_trig_len(PP_TRIGS - 1), PP_TRIG_MAX);
        fresh();
        b->trig = 31;
        check("31 has 15 steps", pp_trig_len(31), 15);
        int dots = 0;
        for (int i = 0; i < 15; i++) dots += pp_trig_dot(0, i);
        check("31 plays: 4 in 15", dots, 4);
        check("31 starts on a dot", pp_trig_dot(0, 0), 1);

        /* each column holds its own key, so what plays says which columns played */
        #define RHYTHM(t, rot, m, steps) do { fresh(); for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1u << c; \
            b->trig = (t); b->trig_rot = (rot); b->trig_mode = (m); pp_set_hold(0, 1); ticks(0, 24 * (steps) - 1); pp_set_hold(0, 0); } while (0)
        #define PLAYED(what, ...) do { int w[] = { __VA_ARGS__ }, n = (int)(sizeof w / sizeof *w); check(what " count", nplayed, n); \
            for (int i = 0; i < n && i < nplayed; i++) check(what, played[i], w[i]); } while (0)
        RHYTHM(0, 0, PP_TRIG_MUTE, 4);
        PLAYED("no rhythm: as written", 0, 1, 2, 3);
        RHYTHM(2, 0, PP_TRIG_MUTE, 8);                       /* o.o. */
        PLAYED("mute: the grid moves on", 0, 2, 4, 6);
        RHYTHM(2, 0, PP_TRIG_DELAY, 8);
        PLAYED("delay: the grid waits", 0, 1, 2, 3);
        RHYTHM(2, 1, PP_TRIG_MUTE, 8);                       /* rotated: .o.o */
        PLAYED("rotated", 1, 3, 5, 7);
        RHYTHM(1, 0, PP_TRIG_MUTE, 20);                      /* oo. over 16 columns: the rhythm loops on its own */
        PLAYED("loops on its own", 0, 1, 3, 4, 6, 7, 9, 10, 12, 13, 15, 0, 2, 3);
        RHYTHM(1, 0, PP_TRIG_DELAY, 6);
        PLAYED("delay: oo.", 0, 1, 2, 3);
        check("rests release what played", offs, ons);
        /* starting again starts the rhythm again */
        pp_set_hold(0, 1);
        nplayed = 0;
        ticks(0, 24 * 3 - 1);
        pp_set_hold(0, 0);
        PLAYED("starts over", 0, 1);
        /* a delay over a page end: the next page waits too (a chain A > B, one column each) */
        fresh();
        pp_add_length(0, -15);
        page(0, 0)->notes[0] = 1 << 5;
        pp_page_next(0);
        pp_add_length(0, -15);
        page(0, 1)->notes[0] = 1 << 9;
        b->chain[0] = 0; b->chain[1] = 1; b->chain_len = 2;
        b->trig = 2; b->trig_mode = PP_TRIG_DELAY;
        pp_set_hold(0, 1);
        ticks(0, 24 * 8 - 1);
        pp_set_hold(0, 0);
        PLAYED("chain: delay", 5, 9, 5, 9);
        b->trig_mode = PP_TRIG_MUTE;
        nplayed = 0;
        pp_set_hold(0, 1);
        ticks(0, 24 * 8 - 1);
        pp_set_hold(0, 0);
        PLAYED("chain: mute", 5, 5, 5, 5);
        /* settings: rotation stays inside the pattern; the pattern stops at its ends */
        fresh();
        pp_trig_pick(0, 2);
        pp_trig_rotate(0, -1);
        check("rotation wraps", b->trig_rot, 3);
        pp_trig_pick(0, -1);
        check("rotation inside the new length", b->trig_rot, 0);
        pp_trig_pick(0, -9);
        check("pattern stops at none", b->trig, 0);
        pp_trig_pick(0, 99);
        check("pattern stops at the last", b->trig, PP_TRIGS - 1);
        pp_trig_set_mode(0, 5);
        check("mode stops at delay", b->trig_mode, PP_TRIG_DELAY);
        /* the rhythm view is not in Shift + white's round */
        pp_rhythm_view(0, 1);
        check("rhythm view", b->view, PP_VIEW_RHYTHM);
        pp_view_toggle(0);
        check("from the rhythm view: the chain", b->view, PP_VIEW_CHAIN);
        pp_rhythm_view(0, 0);
        check("back to the grid", b->view, PP_VIEW_GRID);

        /* writing it in: the muted columns go, the rhythm goes off, undo brings the notes back */
        fresh();
        for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1u << c;
        check("nothing to write", pp_trig_bake(0), PP_OP_EMPTY);
        b->trig = 2; b->trig_mode = PP_TRIG_DELAY;
        check("delay writes nothing", pp_trig_bake(0), PP_OP_FULL);
        b->trig_mode = PP_TRIG_MUTE;
        pp_set_hold(0, 1);
        check("not while playing", pp_trig_bake(0), PP_OP_RUNNING);
        pp_set_hold(0, 0);
        check("written", pp_trig_bake(0), PP_OP_OK);
        int kept = 0;
        for (int c = 0; c < PP_COLS; c++) kept |= (page(0, 0)->notes[c] != 0) << c;
        check("muted columns cleared", kept, 0x5555);
        check("rhythm off", b->trig, 0);
        pp_undo(0);
        check("undo brings them back", (int)page(0, 0)->notes[1], 1 << 1);
        /* only the section, in its direction: reverse from its end; cycle clears only what every visit mutes */
        fresh();
        for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1u << c;
        pp_move_section(0, 0); pp_add_length(0, -11);            /* columns 0..4 */
        page(0, 0)->dir = PP_DIR_REVERSE;
        b->trig = 2;
        pp_trig_bake(0);
        kept = 0;
        for (int c = 0; c < PP_COLS; c++) kept |= (page(0, 0)->notes[c] != 0) << c;
        check("reverse: from the end", kept, 0xFFE0 | 1 << 4 | 1 << 2 | 1 << 0);
        fresh();
        for (int c = 0; c < PP_COLS; c++) page(0, 0)->notes[c] = 1u << c;
        pp_add_length(0, -12);                                   /* columns 0..3: visits 0 1 2 3 2 1 */
        page(0, 0)->dir = PP_DIR_CYCLE;
        b->trig = 2;                                             /* o.o.o.: plays 0, 2, 2 */
        pp_trig_bake(0);
        kept = 0;
        for (int c = 0; c < PP_COLS; c++) kept |= (page(0, 0)->notes[c] != 0) << c;
        check("cycle", kept, 0xFFF0 | 1 << 0 | 1 << 2);

        /* saved and loaded; older saves load with none */
        { static char text[PP_STORE_MAX + 8];
          fresh();
          page(0, 0)->notes[0] = 1;
          pp_set_vel(0, 0, 0, 0, 50);                            /* so its velocity is written, as PP2 always did */
          b->trig = 23; b->trig_rot = 4; b->trig_mode = PP_TRIG_DELAY;
          int n = pp_serialize(0, text, sizeof text);
          check("rhythm saved", pp_parse(1, text, n), 0);
          check("pattern back", pp_bank[1].trig, 23);
          check("rotation back", pp_bank[1].trig_rot, 4);
          check("mode back", pp_bank[1].trig_mode, PP_TRIG_DELAY);
          text[2] = '2';                                         /* the same as a PP2 save: no rhythm at the end */
          text[PP_HEADER_TEST + 6] = '0';                        /* and no soft flag */
          memmove(text + n - 10, text + n - 4, 4);
          n -= 6;
          fix_sum(text, n);
          check("PP2 loads", pp_parse(1, text, n), 0);
          check("PP2: no rhythm", pp_bank[1].trig, 0);
          check("PP2: its note", (int)pp_bank[1].pages[0].notes[0], 1);
          text[2] = '3';
          fix_sum(text, n);
          check("PP3 without a rhythm refused", pp_parse(1, text, n), -1); }
    }

    /* --- velocities set outright: entry, an existing note, a picked note, a highlight --- */
    fresh();
    check("enter at 40", pp_vel_enter(0, 3, 40), 0);
    check("at 40", pp_vel(0, 0, 0, 3), 40);
    pp_move_cursor(0, -1);
    pp_vel_enter(0, 3, 90);
    check("there already: takes the value", page(0, 0)->notes[0] == 1u << 3 && pp_vel(0, 0, 0, 3) == 90, 1);
    check("and the cursor moves on", pp_bank[0].cursor, 1);
    pp_undo(0);
    check("undo: its old velocity", page(0, 0)->notes[0] == 1u << 3 && pp_vel(0, 0, 0, 3) == 40, 1);
    pp_undo(0);
    check("undo: the note goes", (int)page(0, 0)->notes[0] == 0 && pp_bank[0].vcount == 0, 1);
    pp_redo(0); pp_redo(0);
    check("redo both", pp_vel(0, 0, 0, 3), 90);
    fresh();
    pp_page_next(0);                                        /* soft notes on the pages either side must not move */
    pp_page_next(0);
    pp_page_prev(0); pp_page_prev(0);
    pp_vel_enter(0, 9, 15);
    pp_page_next(0); pp_page_next(0);
    pp_bank[0].cursor = 0;
    pp_vel_enter(0, 8, 16);
    pp_page_prev(0);
    for (int i = 0; i < 3; i++) { pp_bank[0].cursor = 4; pp_vel_enter(0, i, i == 2 ? 127 : 30 + i); }
    pp_bank[0].cursor = 6;
    pp_vel_enter(0, 5, 77);
    pp_bank[0].cursor = 4;
    check("nothing picked", pp_vel_apply(0, 9), 0);
    check("pick reads it", pp_vel_pick(0, 1), 31);
    for (int v = 32; v < 41; v++) pp_vel_apply(0, v);
    check("only that note", pp_vel(0, 1, 4, 0) == 30 && pp_vel(0, 1, 4, 1) == 40 && pp_vel(0, 1, 4, 2) == 0, 1);
    pp_undo(0);
    check("a turn is one undo", pp_vel(0, 1, 4, 1), 31);
    check("undo unpicks", pp_vel_apply(0, 9), 0);
    pp_bank[0].cursor = 4;
    check("a full note reads 127", pp_vel_pick(0, 2), 127);
    { int top = pp_bank[0].hist_top;
      pp_vel_apply(0, 126); pp_vel_apply(0, 127);
      check("turned back: no edit", pp_bank[0].hist_top, top); }
    pp_select_move(0, 3);
    check("a highlight takes over from the pick", pp_vel_apply(0, 60), 4);
    pp_vel_apply(0, 61);
    check("all 61", pp_vel(0, 1, 4, 0) == 61 && pp_vel(0, 1, 4, 1) == 61 && pp_vel(0, 1, 4, 2) == 61 && pp_vel(0, 1, 6, 5) == 61, 1);
    check("the other pages keep theirs", pp_vel(0, 0, 0, 9) == 15 && pp_vel(0, 2, 0, 8) == 16, 1);
    pp_add_length(0, -1);                                   /* a setting between is no edit: still the same turn */
    pp_vel_apply(0, 60); pp_vel_apply(0, 61);
    pp_add_length(0, 1);
    pp_rotate(0, 1);                                        /* another edit between: not the same turn */
    pp_vel_apply(0, 62);
    check("all 62, moved on one", pp_vel(0, 1, 5, 0) == 62 && pp_vel(0, 1, 7, 5) == 62, 1);
    pp_undo(0);
    check("its own undo", pp_vel(0, 1, 5, 0) == 61 && pp_vel(0, 1, 7, 5) == 61, 1);
    pp_undo(0);
    check("then the rotation", pp_vel(0, 1, 4, 0) == 61 && pp_vel(0, 1, 6, 5) == 61, 1);
    pp_undo(0);
    check("undo: each its own", pp_vel(0, 1, 4, 0) == 30 && pp_vel(0, 1, 4, 1) == 31 && pp_vel(0, 1, 4, 2) == 0 && pp_vel(0, 1, 6, 5) == 77, 1);
    check("the other pages still do", pp_vel(0, 0, 0, 9) == 15 && pp_vel(0, 2, 0, 8) == 16, 1);
    pp_page_prev(0);
    pp_redo(0);
    check("redo: on its page", pp_bank[0].sel == 1 && pp_vel(0, 1, 6, 5) == 61, 1);
    /* more soft notes than are kept: refused whole, nothing changed */
    fresh();
    for (int i = 0; i < PP_PAGES; i++) {
        if (i) pp_page_next(1);
        for (int c = 0; c < PP_COLS; c++) page(1, i)->notes[c] = 0xFFF;
        pp_bank[1].cursor = 0;
        pp_select_move(1, PP_COLS - 1);
        int r = pp_vel_apply(1, 50);
        if (i < 10) check("a page of 192", r, 192);
        else check("past the limit", r, PP_OP_FULL);
    }
    check("kept", pp_bank[1].vcount, 1920);
    check("a refused page stays full", pp_vel(1, 15, 3, 3), 0);
    check("full velocity still fits", pp_vel_apply(1, 127), 192);
    /* playing: at the playhead, no picking */
    fresh();
    pp_note_entry(0, 3);
    pp_set_hold(0, 1);
    ticks(0, 1);
    check("no picking while playing", pp_vel_pick(0, 3), 0);
    pp_vel_enter(0, 3, 55);
    check("set while playing", pp_vel(0, 0, 0, 3), 55);
    pp_set_hold(0, 0);

    /* --- ticks before the player is set up --- */
    memset(pp_bank, 0, sizeof pp_bank);
    pp_tick(0);
    pp_rewind(0);
    pp_silence_all(0);

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
