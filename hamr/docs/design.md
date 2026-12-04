# Hamr: design draft

A synth engine that turns two of your saved sampler sounds into one hybrid voice by
the cycle method you heard in `build/real/`, and lets you morph between them live. Everything happens on the OP-1.

Facts it rests on (blendprobe and the listening tests, 2026-12-01; the saved-sound files, 2026-12-02): it can read
any synth slot's recording and any file under `/yaffs2/user/`; it gets 512 KiB; work on the main loop in 20 ms
slices isn't noticeable; OP-1-sized cycle tables (512 points every 1024 samples, about 130 KB a recording) sound like
full size.

## 1. How you use it

1. Record sounds with the sampler and save them, as you do now (say a gull and a viola). They join your saved
   sounds; the slots they were recorded in are free again.
2. On any slot, pick Hamr. Push a knob for page 2: turn blue to step through your saved sampler sounds by name and pick
   **A** (the gull), turn green to pick **B** (the viola).
3. It analyses each the first time it's picked, in the background, 10–30 seconds, with a progress bar on its screen.
   You can keep playing other sounds meanwhile.
4. Play keys. Turn **blend** to move from the gull to the viola, live, even during a held note. The LFO can move it.

Each analysed sound is kept in a file, so picking it again, or a restart, is instant. Saving a sound again under the
same name is noticed (its fingerprint changes) and it is analysed again. The two names are saved with Hamr's sound,
so saving the Hamr sound keeps the pair.

## 2. Knobs

| Knob | Page 1 | Page 2 (push) |
| --- | --- | --- |
| Blue | **blend**: A 0% … B 100% | **source A**: your saved sampler sounds, by name |
| Green | **position**: where in the recordings a note starts | **source B**: your saved sampler sounds, by name |
| White | **speed**: 0 (frozen: the note holds one moment, a plain wavetable) … 1x (as recorded) … 2x | **pitch follow**: 0 flat at the key's pitch … 100% the sources' own glides and vibrato |
| Orange | **at the end**: stop (plays while held, like the sampler's first mode), play once (to the end after release), loop, back and forth, hold the last moment | **tone**: darker … as recorded |

Blend and position are the two things you'd turn while playing; speed 0 turns it into a morphing wavetable synth,
speed 1 into a sampler-like voice that sings the recordings' shape.

Defaults, like the stock sampler (2026-12-02): speed 1x, at the end "stop", pitch follow 100%.

## 3. What plays

1. Each key: a wavetable voice. At each moment it takes A's and B's cycles at the same point in their recordings,
   mixes them by blend, plays them at the key's pitch (C4 = the blend of the two recordings' own pitches, as in the
   listening test, unless pitch follow is 0), and at the loudness in between the two recordings' loudness curves.
2. The stock T2 envelope shapes each note on top.
3. Six voices, as every synth here.

## 4. How it's built

1. A non-sampler synth engine with a main-loop service (the sampler kind can't have one), its own screen, page 2 by
   knob push. Follow, tone and end mode are saved with the sound (the engine's record); the two source names (folder
   and name, up to about 90 characters each) in its 192 bytes of engine data.
2. **Analysis** (main loop, a slice at a time): pitch tracking with smoothing, one 512-point cycle every 1024 samples,
   each turned to start at the fundamental's phase 0, at unit loudness with its loudness kept as a curve. Fixed point.
3. **Memory**: the 512 KiB buffer holds both sources' tables (about 270 KB) plus room for the next pair being analysed.
   Files under `/yaffs2/user/` keep each analysed recording, keyed by its fingerprint.
4. **Playback** (audio thread): four table reads per sample per voice (two cycles of A, two of B), mixed, at the
   key's pitch. Cheap; measured on the device before anything else is added.
5. **Aliasing**: high keys play harmonics past what 44.1 kHz can hold. Plan: a second, band-limited copy of the tables
   for high notes, if memory allows; else tone darkens with pitch. Decided after hearing it.
6. **Sources: saved sounds, not slots** (decided 2026-12-02).
   1. Where they are: `/yaffs2/user/audio/preset_synth/<folder>/<name>.raw` (Hundekraft's own saves go in the
      `snapshot` folder), each with a row in `op1.db`'s `synth_user` table (the patch JSON). Every saved synth sound
      has a `.raw`; only sampler sounds' have bytes (others are 0 bytes), so "size > 0" lists exactly the samples.
      (Hundekraft's `kn_preset_tools.c`; the file is a copy of the slot's `user/audio/synth/synth_N.raw`.)
   2. Format: no header, 16-bit little-endian, mono, 44.1 kHz, up to 6 s (529,200 bytes). Checked on the stock
      firmware's `synth_7.raw` (exactly 6 s, clean as little-endian). The drum kits' `.raw` is the same: the AIF's
      sample data.
   3. Plugins can already read files under `/yaffs2/user/`. Missing: listing a folder. Add `op1_dir_list` to our
      core's kit, wrapping the firmware's folder listing the core already uses (`kn_presets.c`). The list is read
      when page 2 opens (main loop), names only, sorted.
   4. Not yet known: whether a short recording's file is trimmed or padded to 6 s (the sampler's start and end
      points are in the patch JSON). A device check settles it.
   5. Memory: one source at a time is read and analysed, so a 6-second file (517 KiB) is read in pieces, never whole.
   6. Length: the tables hold the first 3 seconds of each sound (your limit; about 130 KB each, both together fit
      with room for analysis). A longer sound plays its first 3 seconds. Longer would mean smaller tables.

## 5. Screen

The two sources' cycles at the current moment, A on the left in one colour and B on the right in another, and the
blended cycle large in the middle, moving as you play and turn blend; a thin line for where the note is in the
recordings. While analysing: a progress bar and the sound's name. On page 2: the A and B names, the one being turned
highlighted. With no saved sampler sounds: "save a sampler sound first".

## 6. Open questions for you

1. ~~The name.~~ Hamr (2026-12-01): the shape or skin a Norse shapeshifter takes on.
2. ~~The knob layout above: right things, right places?~~ Yes, as drafted (2026-12-02).
3. ~~Pitch follow's default~~ 100%, the sources' own movement, as the sampler (2026-12-02).
4. ~~Held note: move or freeze?~~ Moves at speed 1, ending "stop", as the sampler (2026-12-02).
5. Later, maybe: Ultra's sampled attack (the real first moment of a sound, before the cycles take over). The cycle
   method loses breath and plucks; this brings them back. Not in the first version.

## 7. Building it, in order

1. Fixed-point analysis and playback on the PC, checked against the floating-point prototype by ear.
2. `op1_dir_list` in our core, and a device check of a short saved recording's file (trimmed or padded to 6 s).
3. The plugin with two fixed saved sounds, blend and speed only, to measure CPU on the device.
4. The rest of the knobs, the page-2 list, the screen, the analysis files.
5. Manual, hardware test.

Done for 0.1.0 (2026-12-02): steps 1 and 2 (the fixed-point version in `plugin/hm_dsp.h`, WAVs in `build/hamr/`;
`op1_dir_list` in the local core 3.3.2-vp5), and 3 with the page-2 list, the analysis files and a text screen instead
of fixed sounds. Listening check of `build/hamr/`: liked, every file (2026-12-02). Waiting: the device test (`HARDWARE-TEST.md`).
Tables: a pyramid of 256 down to 8 points a frame (504 in all, the same memory as one 512-point table), each band-limited
by FFT at analysis time, so playback picks the largest that stays under 30 kHz at the note's pitch: no FFT at play time.
