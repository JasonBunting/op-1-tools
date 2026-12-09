/* 0.5.0's loudness table (when Bragi was called Mouth) (commit 4b8b11b's fm_levels.h, renamed fm05_); do not edit. Loudness evening per body and vowel (Q15, applied as a gain). */
#ifndef FM05_LEVELS_H
#define FM05_LEVELS_H
#include <stdint.h>
static const int16_t fm05_levels[FM_BODIES][FM_VOWELS] = {
    { 32767, 16006, 14784, 21433, 21050, 15262, 14666, 13387, 23238 },   /* man; unevened rms 966 .. 1363 */
    { 17569, 18156, 22720, 23004, 21318,  9933, 15804, 19327, 13954 },   /* woman; unevened rms 1802 .. 2269 */
    { 18091, 23000, 26233, 24160, 25266, 13552, 13573, 21652, 19258 },   /* child; unevened rms 1750 .. 1644 */
};
#endif
