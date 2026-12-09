# Bragi, the poet

A synth engine for the original OP-1 running Hundekraft 3.3.2: a voice that sings vowels and babbles made-up words.
Each note is a vocal-fold pulse shaped by five formants (the resonances that make "ee" sound like "ee"). The formant
frequencies come from [CHIMERA](https://github.com/jamesondh/chimera-vocal-synth)'s vocal-tract model, for a man, a
woman and a child. Six voices; every voice wanders slightly in pitch on its own, so chords sound like a small choir.
Talk mode makes words that sound like words but aren't: short runs of syllables with "b", "p", "m", "s", "w" and
"y"-like starts, a gap, and the same word again.

Status: 0.7.1, in progress. Host tests pass; waiting for its first full pass on the OP-1 ([HARDWARE-TEST.md](HARDWARE-TEST.md)).

Bragi is the Norse god of poetry. Until 0.6.0 this engine was called Mouth.

The [manual](manual/manual.html) covers playing it; this README is the short version, plus building and testing.

## Install

1. **The engine:** in the workshop, add `build/bragi.knl` under **Your plugins** and send it to the OP-1.
2. **The sounds (optional, recommended):** the eight presets in `presets/bragi/`, several with an LFO already set up.
   1. On the OP-1, hold **Shift** and press **COM**, then press **T3**. The OP-1 shows up on the computer as a disk.
   2. On the computer, copy the `presets/bragi` folder into the OP-1 disk's `synth` folder, so the disk has
      `synth/bragi/babble.aif` and the rest (the same layout as Hundekraft's preset collections).
   3. Eject the disk. The OP-1 restarts by itself, loads the new sounds, and waits for a key press.

   If the OP-1 says **Failed to create synth patch** for each sound while it syncs, it is full: it holds a limited
   number of user synth sounds, and it deletes the ones it can't take. On Hundekraft this limit was reached with about
   220 sounds on the disk, well under the 300 Hundekraft's preset collection mentions. Delete preset folders you don't
   use from the disk's `synth` folder, copy the `bragi` folder again, and eject. An existing sound with the same file
   name may keep its old settings.

### Coming from Mouth

Bragi carries on from Mouth (with our core 3.3.2-vp15 or later; its `plugin.json` says `"upgrades_from": "mouth"`):

1. The first time the OP-1 starts with Bragi installed, it copies Mouth's VOICE setting to Bragi. It does this once;
   Mouth's own setting is left as it was.
2. Every sound saved with Mouth (the eight current sounds, snapshots and presets, including `synth/mouth`) loads as
   Bragi, with its PAUSES setting. Saved again, it is saved as Bragi.
3. Sleipnir lines that name `mouth.voice` work on Bragi's VOICE.
4. Remove Mouth's plugin file from the OP-1 (before or after installing Bragi): while both are installed, sounds saved
   with Mouth still load as Mouth. The old `synth/mouth` presets folder can go too, once `synth/bragi` is there.

## Controls

Every knob has a second page: press it until it clicks to switch, press again to switch back. Page 2 knobs move one
step per click. The bottom row of the screen always shows which page each knob is on.

| Knob | Page 1 | Page 2 (press) |
| --- | --- | --- |
| Blue | **vowel**: ee, ih, ay, eh, a, ah, aw, oh, oo, gliding between them | **talk**: off, or syllables at 1/2, 1/4, 1/4t, 1/8, 1/8t, 1/16, 1/16t, 1/32 of the OP-1 tempo |
| Green | **body**: bass, baritone, tenor, alto, soprano, a fifth of the knob each (moves the formants smoothly, not the pitch: the names only label where it is) | **word**: "key" (each key says its own word) or word 1–16 (every key says the same one) |
| White | **breath**: more air; fully right whispers | **wild**: 0–100%. Low mumbles around the blue vowel with soft edges; high jumps between vowels with sharp "b", "p", "m", "s", "w", "y"-like edges and an uneven rhythm |
| Orange | **vibrato**: the left half sets its depth (up to a semitone, fading in after each note starts); the right half speeds it into a warble | **pauses**: on (the default), a silent gap after each word; off, the word repeats straight on. Saved with the sound; ARTICULATE only (BABBLE never pauses) |

Talk follows the OP-1's tempo (the BPM setting or MIDI clock) and starts with each note, so notes from the sequencer
land their syllables on the beat. A word is two to five syllables, then a silent gap one syllable long; a held key
says its word over and over. When you let go of a key, talk stops making new syllables and the note fades on its
last vowel (or stays silent, if you let go in the gap). Every vowel and body plays at about the same loudness.

## Two voices: ARTICULATE and BABBLE

Bragi has two voices. The OP-1's settings page (Shift + Help, then T3) has a **BRAGI** page with one row, **VOICE**:

1. **ARTICULATE**: fuller, with a strong low end; talk speaks in words with a short pause between them
   (orange's page 2 turns the pauses off).
2. **BABBLE** (the default since 0.7.0): brighter and edgier, and talk babbles on without pauses. It is 0.5.0's sound
   (from when Bragi was called Mouth), kept as is (`plugin/fm05_dsp.h`, sample for sample).

If you picked a voice yourself before 0.7.0 (on Mouth too), you keep it; only an untouched VOICE becomes BABBLE.
The switch is instant, even mid-note, and the screen shows `articulate` in its top-right corner while ARTICULATE plays. Every
knob and talk setting means the same in both. With the Sleipnir plugin, one key chord can flip it: add a line like
`SHIFT + MIC + COM = bragi.voice next` to `shortcuts.txt`, or use `bragi.voice ARTICULATE` and `bragi.voice BABBLE` to pick one.

## Screen

1. **Top:** Bragi's woodcut head, with a moving mouth in his beard: a black opening, a red tongue and a line of
   teeth. Wide for "ee", open with the tongue low for "ah", a small round "o" for "oh" and "oo"; a little bigger for
   bass, smaller for soprano. It follows the first sounding voice: talk syllables press it shut ("b", "p", "m"),
   pucker it ("w") or smile ("y"), and it closes in the gap after a word; breath parts it; the vibrato makes it
   wobble. With no key held, it follows the knobs. Every 2 to 3 seconds he turns his head left or right (at random),
   leans a little, and looks back; a note starting on "oh" or "oo" may turn it too.
2. **Middle:** a strip from "ee" to "oo". The blue mark is where blue points (an LFO on blue moves it); a white dot
   shows each sounding voice's vowel.
3. **Bottom:** each knob's name and value in its colour. A knob on page 2 shows its page-2 name and a second line.

## Making it talk with the OP-1's LFOs

The stock LFOs can turn Bragi's knobs for you, which makes it sound like it is talking even with talk off. On a synth
sound, press **T4** to switch the LFO on or off, and **Shift + T4** to choose its type. Each LFO's own screen uses the
four knobs as follows (from TE's OP-1 guide):

1. **Value** (the one the presets use): blue speed, green amount, white destination, orange parameter. Pick the synth
   as the destination and blue as the parameter: the vowel sweeps back and forth ("wah-wah", or slow sighing at low
   speeds). Point it at green instead and the voice grows and shrinks between bodies.
2. **Element**: blue picks what drives it: the g-force sensor (tilt the OP-1), an external input (the radio, line in
   or the mic), the synth's envelope, or the synth's level. Green amount, white destination, orange parameter. With
   the envelope as the source and blue as the parameter, every note opens its vowel as it starts, like "wow". With
   the mic, your own voice moves Bragi's vowel.
3. **Random**: blue amount, green speed, white destination, orange attack/decay. It moves every knob of the
   destination at once (vowel, body, breath and vibrato): use a small amount for a restless voice.
4. **Tremolo**: blue speed, green pitch, white volume, orange envelope. Pitch and volume only; Bragi's own vibrato
   usually does this better.

Tip: the blue mark on Bragi's screen shows where the LFO has pushed the vowel, so you can see it working. Combining
both is the most word-like: talk on (page 2) for syllables, and a slow Value LFO on blue so the words drift.

## Presets

| Sound | What it does |
| --- | --- |
| babble | The default voice talking at 1/8, with a slow vowel sweep from the LFO |
| choir ah | No talk; play chords for a small choir |
| giant monk | A huge, dark "oh", an octave down |
| chatterbox | A tiny voice talking fast and wild |
| whisper talk | Breath only, saying word 3 on every key |
| robot words | No vibrato or breath, choppy: a machine trying to talk |
| talking wah | No talk; a wide, fast LFO on the vowel does the talking |
| warble diva | A fast warble on long, slow syllables |

The LFO settings in the presets are written by number (Hundekraft's own presets use the same ones for "synth, blue
knob"); their speed and depth are set by ear on a PC, so `HARDWARE-TEST.md` checks them on the OP-1.

## Testing on the OP-1

See [HARDWARE-TEST.md](HARDWARE-TEST.md): every step says exactly what to press and what you should see or hear.

## For developers

| File | What |
| --- | --- |
| `plugin/bragi.c` | The engine (knobs, voices, level, page 2) and its screen. |
| `plugin/bragi.svg`, `plugin/bragi_head.h` | The woodcut head in three poses (straight on, left, right), and where it sits; written by `plugin/gen_head.py` from `plugin/bragi-art-front.png` and `plugin/bragi-art-turn.png`. `bragi.c` draws the rest. |
| `plugin/fm_dsp.h` | The pulse, the five resonators, vibrato, drift and talk. Integer only. |
| `plugin/fm_tables.h` | Formants for nine vowels and three bodies, generated by `plugin/gen_tables.py`. |
| `plugin/fm_levels.h` | The loudness evening per vowel and body, generated by `plugin/test/level_fit.c`. |
| `plugin/fm05_dsp.h`, `plugin/fm05_levels.h` | The BABBLE voice: 0.5.0's DSP and loudness table, unchanged but for an `fm05_` prefix. |
| `plugin/presets.py` | Writes the presets in `presets/bragi/`. |
| `plugin/test/host_test.c` | Host test: coefficients, stability, loudness, talk (tempo, words, release), voice stealing; writes WAVs. |
| `manual/` | The manual (`manual.html`, its style and key images; screenshots go in `img/`). |
| `HARDWARE-TEST.md` | The device test. |

To redraw the head after changing its art or place, run `python plugin/gen_head.py` (needs `opencv-python`); it
refuses ink that would leave the screen or reach the vowel strip.

Build with `tools/build.sh bragi` (makes `build/bragi.knl`). Host test and level fit, in WSL from the repository root
(WAVs go to `build/`):

```bash
gcc -O2 -Wall -I bragi/plugin bragi/plugin/test/host_test.c -lm -o /tmp/fm_test && /tmp/fm_test build
```

```bash
gcc -O2 -Wall -I bragi/plugin bragi/plugin/test/level_fit.c -lm -o /tmp/fm_fit && /tmp/fm_fit bragi/plugin/fm_levels.h
```

Run the level fit twice after any change to the sound (the second pass refines), then the host test. Regenerate the
presets with `python bragi/plugin/presets.py`, and the formant table from CHIMERA's
`crates/chimera/src/phonetics/vowelTargets.generated.json` with `python bragi/plugin/gen_tables.py <that file>`.
