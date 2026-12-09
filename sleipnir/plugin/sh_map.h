/* Sleipnir: the shortcuts.txt mappings, free of firmware calls so a host test can run it.
 * A line:  SHIFT + HOLD + KEY = feature.setting ACTION     (SHIFT may be left out; # starts a comment)
 * ACTION: on / off settings: toggle, on, off; choices: next, prev or a choice's name; numbers: next, prev (a step)
 * or a number. Names, keys and actions ignore case.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef SH_MAP_H
#define SH_MAP_H
#include <stdint.h>

#define SH_MAPS 32
enum { SH_ONOFF = 1, SH_CHOICE = 2, SH_NUMBER = 3 };           /* setting types, as op1_setting_info */
enum { SH_TOGGLE = 1, SH_SETV, SH_NEXT, SH_PREV };             /* actions; on and off are SH_SETV 1 / 0 */

typedef struct {                            /* a setting a shortcut can change (op1_setting_info's fields) */
    const char *feature, *title, *id, *label;
    const char *const *choices;
    const int32_t *values;                  /* 0: a choice's index is its value */
    int32_t def, min, max, step;
    uint8_t type, n;
} sh_setting;

typedef struct {
    uint8_t hold, key, act, pad;
    int32_t value;                          /* SH_SETV */
    uint16_t line, pad2;                    /* its line in shortcuts.txt, 1.. (the editor replaces it) */
    sh_setting s;
} sh_map_t;

typedef struct {
    sh_map_t m[SH_MAPS];
    int n;
    uint32_t holds[2];                      /* a bit per hold key's code */
} sh_table;

/* the settings: index 0.. -> 0 and *out, -1 past the last */
typedef int (*sh_info_fn)(int index, sh_setting *out);
/* the plugin that replaced a renamed one (core op1_renamed: plugin.json "upgrades_from"), or 0; set by sleipnir.c, so
 * a line naming the old plugin ("mouth.voice") finds the new one's setting ("bragi.voice"). 0: no renames. */
extern const char *(*sh_renamed)(const char *name);

int sh_key_code(const char *name, int len);                 /* a key's name -> its code, -1 unknown */
const char *sh_key_name(int code);                          /* 0 for a key without a name */
int sh_same_ci(const char *a, const char *b);

/* text -> t (replaced), errors as lines "line N: ..." in err (terminated, cut at cap) -> how many errors */
int sh_parse(const char *text, int len, sh_table *t, sh_info_fn info, char *err, int cap);
const sh_map_t *sh_find(const sh_table *t, int hold, int key);
int32_t sh_apply(const sh_map_t *m, int32_t cur);          /* the setting's new value */
int sh_value_text(const sh_setting *s, int32_t v, char *out, int cap);   /* "ON", a choice's name, a number -> length */

/* available.txt: every setting, grouped by plugin -> length (cut at cap, terminated) */
int sh_available(sh_info_fn info, char *out, int cap);
#endif
