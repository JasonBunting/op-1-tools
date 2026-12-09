/* See sh_chord.h.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "sh_chord.h"

int sh_key(sh_chord_t *c, int code, int pressed, int shift, const uint32_t *holds, int (*act)(int hold, int code))
{
    if (code < 0 || code >= SH_CODES) return 0;
    if (!pressed) {                         /* a release goes where its press went */
        if (!c->taken[code]) return 0;
        c->taken[code] = 0;
        if (code + 1 == c->holding) {
            if (!c->used) { c->replay = (uint8_t)(code + 1); c->replay_shift = (uint8_t)(shift != 0); }
            c->holding = 0;
        }
        return 1;
    }
    if (code == SH_SHIFT) return 0;                         /* Shift itself always passes */
    if (c->pass && code + 1 == c->pass) { c->pass = 0; return 0; }   /* the replayed Shift + key: to the OP-1 */
    if (c->holding) c->used = 1;
    if (!shift) return 0;
    if (!c->holding && (holds[code >> 5] >> (code & 31) & 1)) {   /* the chord starts; if nothing follows, it's replayed */
        c->holding = (uint8_t)(code + 1);
        c->used = 0;
        c->taken[code] = 1;
        return 1;
    }
    if (!c->holding || !act(c->holding - 1, code)) return 0;   /* no action on that key: it acts as usual */
    c->taken[code] = 1;
    return 1;
}
