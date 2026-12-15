# Norn: the AUX output (spec; built in 0.9.0)

Plaits has two outputs that play at once from the same note and knobs: OUT, the model's main sound, and AUX, a
related second sound from the same model. Norn plays OUT only. This spec adds a way to hear AUX instead, so a part can be
recorded once with OUT and once with AUX, on two tape tracks, and played back as both, as a patched Plaits would.

Status: written 2026-12-09 at the user's request; built the same day as Norn 0.9.0 (not yet on the device). Built
differently from this spec:

1. Changing the output during a note starts that note again (the voice's state belongs to one output's code); the
   spec said nothing would restart.
2. Noise, analog and kick AUX are worked out at 44.1 kHz and doubled by halfway points, as modal's OUT is: at
   88.2 kHz they cost 1.7 to 2.7 times a voice's budget on the simulator.
3. Analog AUX's two oscillators share one pulse width (Plaits holds each off its edges by its own frequency).
4. Modal's structure knob does nothing on AUX (no modes play there).
5. The kick's AUX still costs about 43,000 simulator packets a block against a budget of about 31,000; the kick's
   OUT, unchanged, costs about 94,000. So the kick plays one voice at a time on both outputs (`plugin/norn_cap.h`).
6. The comparison's limits for each model are listed in the README.

## What AUX is, per model

From Plaits' source (D:\src\op-1\my repos\mutable-instruments, `plaits/dsp/engine*/`):

| Model | Plaits engine | AUX |
| --- | --- | --- |
| shaper | `waveshaping_engine.cc` | A sine blended into a second fold curve (`lut_fold_2`), the blend set by the overtone amount: a different, often hollower fold of the same wave |
| 2-op fm | `fm_engine.cc` | A sine one octave below the note: a clean sub |
| formant | `grain_engine.cc` | Plaits' "Z" oscillator: a different formant voice, not the two grainlets of OUT |
| analog | `virtual_analog_engine.cc` | "Monster sync": two hard-synced variable waves, the second detuned by HARMONICS, subtracted; harsher than OUT's square plus saw |
| phase | `phase_distortion_engine.cc` | The modulator running free (two sines), not locked to the note's phase: rougher, more drifting |
| kick | `bass_drum_engine.cc` | The synthetic bass drum (`synthetic_bass_drum.h`), a different kick from OUT's analog one |
| modal | `modal_engine.cc` / `modal_voice.cc` | The strike alone, low-passed, before the resonators: a short knock or click |
| noise | `noise_engine.cc` | Two band-pass filters a set interval apart on the clocked noise: whistling, vowel-like |
| terrain | `wave_terrain_engine.cc` | A sine whose phase is pushed around by a second reading of the terrain (`aux_s`): a different tone from the same landscape |

## The control

1. **Page 2 of blue: `out` / `aux`.** Push blue to turn its page 2 on (`OP1_PRESS_PAGE` in `ENGINE_norn`'s press
   array); turning blue there flips between `out` and `aux`, one click each. It saves in preset word 5, blue's page-2
   word (`op1_plugin.h`), so every sound keeps its choice. Sounds saved before this have 0 there, which reads as `out`.
2. **Why page 2, not page 1:** the choice is set-and-forget (CLAUDE.md, "Designing controls"), and LFOs can't reach
   page 2, so an LFO can't flip it mid-note. An LFO sweeping between OUT and AUX could be fun, but most AUX sounds are at
   very different levels from OUT, so the switch would jump in level.
3. **Not more models on blue:** nine more entries ("kick aux" and so on) would fit in blue's 32 permanent ids, but would
   double the list and mix a setting into the model choice. Page 2 keeps blue's list as it is.
4. **The screen:** the top strip's MODEL value adds a small `aux` marker when AUX is on, so a sound playing AUX can't be
   mistaken for OUT. The weave stays as it is.
5. **Check before building:** Norn's hidden preset level trim reads word 7 "for engines without a page 2"
   (`op1_plugin.h`, `op1_preset_trim`). Confirm that turning on blue's page 2 doesn't change how word 7 is read; if it
   does, keep the trim elsewhere or drop it.

## The sound work

1. **One output at a time.** An OP-1 synth voice has one output, so each voice renders OUT or AUX, never both. Where
   OUT and AUX share their early stages (shaper, analog, phase, noise, terrain), the AUX path computes only what AUX needs.
2. **Level:** set each model's AUX gain so it sits near OUT's loudness at default knobs, as Plaits' own out/aux gains do.
   Some AUX are much quieter (modal's strike alone, the FM sub); match by ear and by RMS.
3. **CPU:** measure every model's AUX on the Blackfin simulator (bcore emu `--count-packets`, see
   `blackfin-bare-metal-test` notes) and then on the device. Some are cheaper than OUT (FM's sub, modal's strike: modal
   AUX needs no resonators at all), others may cost more (the synthetic kick, the Z oscillator). Each must stay within the
   35% synth budget with six voices.
4. **Tests:** extend `ref_compare.cc` / `ref_compare2.cc` to compare each AUX with Plaits' AUX at the same settings, and
   `models2_test.c` to cover AUX for safety (finite, in range, no pinned samples, smooth block edges).
5. **Switching while notes play:** flipping `out`/`aux` mid-note restarts nothing; the next block simply renders the
   other output. Check for a click at the switch, and fade over one block if there is one.

## Recording both: how to use it

1. Record the part to tape with Norn on `out`.
2. Push blue, turn it to `aux`, and record the same part again on a second tape track.
3. Play both tracks: the two layers sound together, as Plaits' two outputs do.

Tips, to go in the manual's "Coming from Plaits" chapter:

1. **Play from a sequencer** (Pattern+, Endless and the like), not by hand, so both takes line up exactly.
2. **Keep the knobs where they were.** An LFO on a knob starts fresh on each take, so the two passes won't move together
   unless the LFO restarts with each note.
3. **Expect close, not identical.** Some models have free-running or random parts, so the two passes aren't sample-for-
   sample copies of one live Plaits. It's rarely audible, and it can make the pair sound wider.
4. **Use the tracks.** Each layer has its own tape track, so set its level, pan one left and one right, or effect them
   separately: more than a patched Plaits does without a mixer.

## Done when

1. Blue's page 2 shows and saves `out` / `aux`; old sounds play `out`.
2. Every model's AUX matches Plaits' AUX in the reference comparisons, and passes the safety test.
3. Every model's AUX is measured on the device and within budget.
4. The manual covers the control and the recording tips; HARDWARE-TEST has a step per model; plugin.json version bumped.
