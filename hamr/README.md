# Hamr

A synth engine for the original OP-1 running Hundekraft 3.3.2 that turns two of your saved sampler sounds into
one hybrid voice and morphs between them live. Named for the hamr, the shape or skin a Norse shapeshifter takes on.

Each recording is cut into single waveform cycles, one every 23 ms, with its pitch and loudness kept as curves. A note
mixes the two recordings' cycles at the same moment, at a pitch and loudness in between, so a gull and a viola become
one voice rather than two layered sounds. All of it, analysis included, happens on the OP-1.

Status: 0.1.0, built, not yet on the device. It needs our local core 3.3.2-vp5 or later (it adds `op1_dir_list`, a
folder listing, in `D:\src\op-1\my repos\hundekraft-vpitch`); on any other core the OP-1 leaves the plugin out. The groundwork (what
the OP-1 allows, and listening tests of the method) is in [research/blendprobe](../research/blendprobe/README.md).

| Doc | What |
| --- | --- |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | The device test for 0.1.0. |

## Controls (0.1.0)

1. **Blue:** blend, A 0% to B 100%. Push for page 2: turn to pick sound A from your saved sampler sounds.
2. **Green:** (position, later). Push for page 2: turn to pick sound B.
3. **White:** speed, 0 (frozen) to 1x (middle) to 2x.
4. **Orange:** (at the end, later). A note stops at the sounds' end.

Keys play at their pitch; C4 is the blend of the two sounds' own pitches, which move as they did when recorded. The
pair is saved with the sound. Each sound is analysed once, the first time it is picked, and kept in
`/yaffs2/user/hamr/`; saving a sound again under the same name is noticed (its size and first 32 KB) and analysed
again. Only a sound's first 3 seconds are used.

## Files

| File | What |
| --- | --- |
| `plugin/hamr.c` | The engine: the main-loop service (list, analysis, cache, loading), playback, page 2, the screen. |
| `plugin/hm_dsp.h` | The DSP: pitch tracking, cycles, band-limited tables, playback. Fixed point. |
| `plugin/hm_tables.h` | log2 and exp2 tables, written by `plugin/gen_tables.py`. |
| `plugin/test/host_test.c` | Host test, and WAVs of two recordings to hear. |

Build with `tools/build.sh hamr` (makes `build/hamr.knl`). Host test, in WSL from the repository root:

```bash
gcc -O2 -Wall -Wextra -I hamr/plugin hamr/plugin/test/host_test.c -lm -o /tmp/hm_test && /tmp/hm_test
```

With two recordings (16-bit PCM WAVs, any rate), it also writes each alone, blends at 25, 50 and 75%, the 50% blend
an octave up, and frozen, to `build/hamr/`, rendered as the OP-1 plays them (88.2 kHz voices, decimated to 44.1 kHz):

```bash
/tmp/hm_test build/hamr "build/cycle/real seagull sounds.wav" "build/cycle/string viola sounds.wav" gull viola
```
