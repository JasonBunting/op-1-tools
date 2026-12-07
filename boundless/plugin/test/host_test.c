/* Host test of Boundless's grid, editing, undo, playback and saving.
 *   gcc -Wall -I boundless/plugin boundless/plugin/test/host_test.c boundless/plugin/sc_player.c boundless/plugin/sc_store.c -o /tmp/sc_test && /tmp/sc_test
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include <stdio.h>
#include <string.h>
#include "sc_player.h"

static int failures, ons, sounding, last_key, last_vel, next_id;
static int open_ids[4096];
static int played_step[512], nplayed;

int sc_out_on(int mode, int key, int transpose, int vel)
{
    (void)mode; (void)transpose;
    last_key = key; last_vel = vel;
    int id = next_id++ % 4096;
    open_ids[id] = 1;
    ons++; sounding++;
    if (nplayed < 512) played_step[nplayed++] = sc_bank[mode & 1].pos;
    return id;
}
void sc_out_off(int id)
{
    if (!open_ids[id]) { printf("FAIL: note-off for an id that is not sounding: %d\n", id); failures++; }
    open_ids[id] = 0;
    sounding--;
}
static void check(const char *what, int got, int want)
{
    if (got != want) { printf("FAIL: %s: got %d, want %d\n", what, got, want); failures++; }
}
static void fresh(void)
{
    memset(sc_bank, 0, sizeof sc_bank);
    memset(open_ids, 0, sizeof open_ids);
    ons = sounding = last_key = last_vel = next_id = nplayed = 0;
    sc_init(0);
    sc_init(1);
}
static void ticks(int mode, int n) { while (n--) sc_tick(mode); }
static int has(int mode, int step, int key) { return sc_bank[mode].steps[step] >> key & 1; }

static void test_entry_and_velocity(void)
{
    fresh();
    check("enter", sc_note_entry(0, 3), SC_OK);
    check("note there", has(0, 0, 3), 1);
    check("cursor moved", sc_bank[0].cursor, 1);
    check("full velocity by default", sc_vel(0, 0, 3), 127);
    check("nothing kept for full", sc_bank[0].vcount, 0);
    sc_note_velocity(0, 0, 3, 40);
    check("velocity", sc_vel(0, 0, 3), 40);
    check("one kept", sc_bank[0].vcount, 1);
    sc_note_velocity(0, 0, 3, 127);
    check("full again drops it", sc_bank[0].vcount, 0);
    sc_note_velocity(0, 0, 3, 40);
    sc_cursor_to(0, 0);
    sc_note_entry(0, 3);                                    /* erase */
    check("erased", has(0, 0, 3), 0);
    check("its velocity goes", sc_bank[0].vcount, 0);
    check("total", sc_bank[0].total, 0);
    check("cursor stays", sc_bank[0].cursor, 0);
}
static void test_voices_and_full(void)
{
    fresh();
    for (int k = 0; k < SC_VOICES_SYNTH; k++) { sc_cursor_to(0, 5); sc_note_entry(0, k); }
    sc_cursor_to(0, 5);
    check("synth voices", sc_note_entry(0, 20), SC_VOICES);
    for (int k = 0; k < SC_VOICES_DRUM; k++) { sc_cursor_to(1, 5); sc_note_entry(1, k); }
    sc_cursor_to(1, 5);
    check("drum voices", sc_note_entry(1, 20), SC_VOICES);
    fresh();
    for (int s = 0; s < SC_NOTES_MAX / 2; s++) { sc_cursor_to(0, s); sc_note_entry(0, 1); sc_cursor_to(0, s); sc_note_entry(0, 2); }
    check("notes total", sc_bank[0].total, SC_NOTES_MAX);
    sc_cursor_to(0, 1023);
    check("full", sc_note_entry(0, 9), SC_FULL);
}
static void test_end(void)
{
    fresh();
    check("empty: a bar", sc_bank[0].end, 16);
    sc_cursor_to(0, 40);
    sc_note_entry(0, 1);
    check("to the end of bar 3", sc_bank[0].end, 48);
    sc_cursor_to(0, 1023);
    sc_note_entry(0, 1);
    check("the last step", sc_bank[0].end, 1024);
    check("cursor stays on the grid", sc_bank[0].cursor, 1023);
    sc_note_entry(0, 1);                                    /* erased */
    check("back", sc_bank[0].end, 48);
    check("last step", sc_last_step(0), 40);
}
static void test_play(void)
{
    fresh();
    sc_cursor_to(0, 0);  sc_note_entry(0, 2);
    sc_note_velocity(0, 0, 2, 50);
    sc_cursor_to(0, 17); sc_note_entry(0, 4);               /* bar 2: loops at 32 */
    sc_cursor_to(0, 0);
    sc_set_hold(0, 1);
    ticks(0, 1);
    check("first step plays", last_key, 2);
    check("at its velocity", last_vel, 50);
    ticks(0, 24 * 17);
    check("step 17", last_key, 4);
    check("full velocity", last_vel, 127);
    check("its step", played_step[nplayed - 1], 17);
    nplayed = 0;
    ticks(0, 24 * 15);
    check("looped to the first", nplayed, 1);
    check("first again", played_step[0], 0);
    check("no undo while playing", sc_undo(0), SC_RUNNING);
    sc_cursor_to(0, 99);
    check("cursor stays while playing", sc_bank[0].cursor, 0);
    ticks(0, 24 * 5);
    int at = sc_bank[0].pos;
    sc_set_hold(0, 0);
    check("silent", sounding, 0);
    check("stopped: the cursor stays where it played", sc_bank[0].cursor, at);
    sc_key_down(0, 7);
    check("starts from the cursor", sc_bank[0].pos, at);
    ticks(0, 1 + 24 * 3);
    sc_key_up(0, 7);
    check("a key's release too", sc_bank[0].cursor, at + 3);
    sc_cursor_to(0, 20);                                     /* from step 20, looping back to the first step at 32 */
    nplayed = 0;
    sc_set_hold(0, 1);
    ticks(0, 1 + 24 * 12);
    check("looped back to the first step", sc_bank[0].pos, 0);
    check("played step 0 after the loop", nplayed > 0, 1);
    sc_set_hold(0, 0);
    sc_cursor_to(0, 40);                                     /* past the notes: from the first step */
    sc_set_hold(0, 1);
    check("past the last bar: from the first", sc_bank[0].pos, 0);
    sc_set_hold(0, 0);
    sc_cursor_to(0, 9);
    sc_silence_all(0);
    check("stopping when stopped moves nothing", sc_bank[0].cursor, 9);
}
static void test_play_entry(void)
{
    fresh();
    sc_cursor_to(0, 0); sc_note_entry(0, 1);
    sc_cursor_to(0, 0);
    sc_set_hold(0, 1);
    ticks(0, 24 * 5 + 1);
    int at = sc_bank[0].pos, cur = sc_bank[0].cursor;
    sc_note_entry(0, 9);
    check("entered at the playhead", has(0, at, 9), 1);
    check("cursor unmoved", sc_bank[0].cursor, cur);
    sc_set_hold(0, 0);
}
static void test_swing(void)
{
    fresh();
    sc_cursor_to(0, 0); sc_note_entry(0, 1);
    sc_add_swing(0, 10);                                    /* 60%: 28.8 -> 28 ticks, then 20 */
    sc_set_hold(0, 1);
    ticks(0, 1);
    check("long first", sc_bank[0].step_len, 28);
    ticks(0, 28);
    check("short second", sc_bank[0].step_len, 20);
    sc_set_hold(0, 0);
    sc_add_swing(0, 100);
    check("swing max", sc_bank[0].swing, SC_SWING_MAX);
}
static void test_undo(void)
{
    fresh();
    for (int s = 0; s < 4; s++) sc_note_entry(0, s);       /* steps 0..3, keys 0..3 */
    sc_note_velocity(0, 3, 3, 33);
    sc_cursor_to(0, 0);
    sc_erase_move(0, 2);                                    /* erases 0 and 1 */
    sc_erase_move(0, 1);                                    /* 2: joins */
    check("erased", sc_bank[0].total, 1);
    check("undo erase", sc_undo(0), SC_OK);
    check("one undo brings all three back", sc_bank[0].total, 4);
    check("redo erase", sc_redo(0), SC_OK);
    check("erased again", sc_bank[0].total, 1);
    sc_undo(0);
    check("undo note 4", sc_undo(0), SC_OK);
    check("note 4 gone", has(0, 3, 3), 0);
    check("its velocity gone", sc_bank[0].vcount, 0);
    check("cursor on it", sc_bank[0].cursor, 3);
    sc_redo(0);
    check("redo keeps its velocity", sc_vel(0, 3, 3), 33);
    for (int i = 0; i < 3; i++) sc_undo(0);
    check("first note only", sc_bank[0].total, 1);
    sc_undo(0);
    check("nothing", sc_bank[0].total, 0);
    check("empty", sc_undo(0), SC_EMPTY);
    check("end back", sc_bank[0].end, 16);
    sc_redo(0);
    sc_note_entry(0, 20);
    check("a new edit forgets redo", sc_redo(0), SC_EMPTY);
    fresh();                                                /* a full history drops the oldest */
    for (int i = 0; i < 2000; i++) { sc_cursor_to(0, i % 512); sc_note_entry(0, 5); }
    int n = 0;
    while (sc_undo(0) == SC_OK) n++;
    check("undos kept", n, SC_HISTORY / 9);
}
static void test_save(void)
{
    static char buf[SC_STORE_MAX], buf2[SC_STORE_MAX];
    fresh();
    sc_cursor_to(0, 0);   sc_note_entry(0, 1);
    sc_cursor_to(0, 0);   sc_note_entry(0, 5);
    sc_cursor_to(0, 300); sc_note_entry(0, 7);
    sc_note_velocity(0, 300, 7, 64);
    sc_add_swing(0, 5);
    sc_set_pitch(0, 11);
    int len = sc_serialize(0, buf, sizeof buf);
    /* SC1 0B 37 002, 000 000022, 92C 000080 40, check */
    check("length", len, 10 + 9 + 9 + 2 + 4);
    check("no velocities for full notes", buf[10], '0');
    check("velocities flagged", buf[19], '9');
    check("parse", sc_parse(1, buf, len), 0);
    check("notes", sc_bank[1].steps[0] == 0x22 && sc_bank[1].steps[300] == 0x80, 1);
    check("velocity", sc_vel(1, 300, 7), 64);
    check("full", sc_vel(1, 0, 5), 127);
    check("swing", sc_bank[1].swing, 55);
    check("pitch", sc_bank[1].pitch_key, 11);
    check("total", sc_bank[1].total, 3);
    check("end", sc_bank[1].end, 304);
    check("same text", sc_serialize(1, buf2, sizeof buf2), len);
    check("same text", memcmp(buf, buf2, len), 0);
    buf[12] = 'X';
    check("bad digit", sc_parse(1, buf, len), -1);
    buf[12] = '0';
    buf[len - 1] ^= 1;
    check("bad check", sc_parse(1, buf, len), -1);
    check("refused leaves it", sc_bank[1].total, 3);
    /* the longest: every step used, every note soft, 2048 notes */
    fresh();
    for (int s = 0; s < SC_STEPS; s++)
        for (int k = 0; k < 2; k++) { sc_cursor_to(1, s); sc_note_entry(1, k); sc_note_velocity(1, s, k, 1 + (s + k) % 126); }
    len = sc_serialize(1, buf, sizeof buf);
    check("longest", len, SC_STORE_MAX);
    check("longest parses", sc_parse(0, buf, len), 0);
    check("all back", sc_bank[0].total, SC_NOTES_MAX);
    check("velocity back", sc_vel(0, 1000, 1), 1 + 1001 % 126);
    check("too small", sc_serialize(1, buf, len - 1), 0);
}

static void test_clipboard(void)
{
    fresh();
    for (int s = 0; s < 4; s++) { sc_cursor_to(0, s * 2); sc_note_entry(0, s); }   /* steps 0, 2, 4, 6: keys 0..3 */
    sc_note_velocity(0, 4, 2, 30);
    sc_cursor_to(0, 2);
    sc_select_move(0, 1);
    sc_select_move(0, 2);                                   /* 2..5 */
    int at, n;
    check("selected", sc_selection(0, &at, &n) && at == 2 && n == 4, 1);
    sc_select_move(0, -4);                                  /* back past the anchor: 1..2 */
    check("either way", sc_selection(0, &at, &n) && at == 1 && n == 2, 1);
    sc_select_move(0, 4);                                   /* 2..5 again */
    check("copy", sc_copy(0), SC_OK);
    check("copy drops the highlight", sc_selection(0, &at, &n), 0);
    check("clip", sc_clip_len(), 4);
    sc_cursor_to(0, 20);
    check("paste over", sc_paste(0, 0), SC_OK);
    check("pasted notes", has(0, 20, 1) && has(0, 22, 2) && sc_bank[0].total == 6, 1);
    check("pasted velocity", sc_vel(0, 22, 2), 30);
    check("end follows", sc_bank[0].end, 32);
    check("cursor just past the paste", sc_bank[0].cursor, 24);
    check("undo paste", sc_undo(0), SC_OK);
    check("gone", sc_bank[0].total, 4);
    check("redo paste", sc_redo(0), SC_OK);
    check("back", sc_vel(0, 22, 2), 30);
    sc_undo(0);
    /* paste over replaces: blank clipboard steps clear what is there */
    sc_cursor_to(0, 3);
    sc_paste(0, 0);                                         /* 3..6: step 4 and 6 replaced */
    check("over: 4 now empty", sc_bank[0].steps[4], 0);
    check("over: 5 has key 2", has(0, 5, 2), 1);
    check("over: 6 now empty", sc_bank[0].steps[6], 0);
    sc_undo(0);
    check("over undone", has(0, 4, 2) && has(0, 6, 3) && sc_vel(0, 4, 2) == 30, 1);
    /* insert pushes the rest right */
    sc_cursor_to(0, 4);
    check("insert", sc_paste(0, 1), SC_OK);
    check("inserted at 4", has(0, 4, 1) && has(0, 6, 2), 1);
    check("old 4 moved to 8", has(0, 8, 2) && sc_vel(0, 8, 2) == 30, 1);
    check("old 6 moved to 10", has(0, 10, 3), 1);
    check("before untouched", has(0, 0, 0) && has(0, 2, 1), 1);
    sc_undo(0);
    check("insert undone", has(0, 4, 2) && has(0, 6, 3) && sc_bank[0].steps[8] == 0 && sc_vel(0, 4, 2) == 30, 1);
    check("total", sc_bank[0].total, 4);
    sc_redo(0);
    check("insert redone", has(0, 8, 2) && has(0, 4, 1), 1);
    sc_undo(0);
    /* cut */
    sc_cursor_to(0, 0);
    sc_select_move(0, 2);
    check("cut", sc_cut(0), SC_OK);
    check("cut leaves blank", sc_bank[0].steps[0] | sc_bank[0].steps[2], 0);
    check("rest stays", has(0, 4, 2), 1);
    check("clip holds it", sc_clip_len(), 3);
    sc_undo(0);
    check("cut undone", has(0, 0, 0) && has(0, 2, 1), 1);
    /* no selection: every bar */
    sc_cursor_to(0, 9);
    sc_copy(0);
    check("all bars", sc_clip_len(), 16);
    fresh();
    check("nothing to copy", sc_copy(0), SC_EMPTY);
    /* limits */
    sc_cursor_to(0, 0); sc_note_entry(0, 1);
    sc_cursor_to(0, 1020); sc_note_entry(0, 1);
    sc_cursor_to(0, 0); sc_select_move(0, 7);
    sc_copy(0);
    sc_cursor_to(0, 10);
    check("insert past the end refused", sc_paste(0, 1), SC_FULL);
    check("refused: nothing moved", has(0, 1020, 1), 1);
    sc_cursor_to(0, 1020);
    check("over at the end: clipped", sc_paste(0, 0), SC_OK);
    check("clipped: one note at 1020", has(0, 1020, 1) && sc_bank[0].total == 2, 1);
    fresh();                                                /* drum steps into synth */
    for (int k = 0; k < 8; k++) { sc_cursor_to(1, 0); sc_note_entry(1, k); }
    sc_cursor_to(1, 0); sc_select_move(1, 0);
    sc_copy(1);
    check("drum's eight into synth", sc_paste(0, 0), SC_VOICES);
    check("into drum", sc_paste(1, 1), SC_OK);
    /* too big for the history: done, history forgotten */
    fresh();
    for (int s = 0; s < 1000; s++) { sc_cursor_to(0, s); sc_note_entry(0, 1 + s % 2); }
    sc_copy(0);                                             /* every bar: 1000 steps */
    sc_cursor_to(0, 1);                                     /* over itself, one step on: before and after don't fit */
    check("big paste", sc_paste(0, 0), SC_NOUNDO);
    check("big paste done", has(0, 1, 1) && has(0, 2, 2), 1);
    check("nothing to undo", sc_undo(0), SC_EMPTY);
}

int main(void)
{
    test_entry_and_velocity();
    test_voices_and_full();
    test_end();
    test_play();
    test_play_entry();
    test_swing();
    test_undo();
    test_save();
    test_clipboard();
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
