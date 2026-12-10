# Norn: hardware check (0.9.0)

0.9.0 adds the second output: push blue and pick OUT or AUX, Plaits' second sound for each model (steps 7 to 12).
0.8.1 brought back the three keepers' softer faces. 0.8.0 added MODAL (struck resonators, partly written in Blackfin
assembly); 0.7.0 added ANALOG, KICK, NOISE and PHASE, which haven't been on the device yet either. It needs the custom
core **3.3.2-vp13** or later (already on the OP-1 if 0.6.0 ran). Install `build/norn.knl` and open Norn's engine
screen (T1).

1. Turn blue all the way left, then right one click at a time.
   - Expect: 2-OP FM, ANALOG, FORMANT, KICK, MODAL, NOISE, PHASE, SHAPER, TERRAIN, one per click. Further clicks right
     stay on TERRAIN.
2. On each of ANALOG, KICK, MODAL, NOISE and PHASE, play a few keys and turn green, white and orange end to end.
   - Expect: sound on every model (KICK plays a drum hit per key, best on low notes; MODAL rings like a struck bell,
     string or metal bar, longer with orange to the right); no clicks, crackle or dropouts.
3. On MODAL, turn orange fully right, then play the lowest key fast and repeatedly for a few seconds.
   - Expect: a loud, ringing tone that stays clean; no harsh noise bursts.
4. CPU, once for each of ANALOG, KICK, MODAL, NOISE and PHASE: on Norn's screen pick the model with blue and turn
   green, white and orange fully right. Hold **Shift** and press **Help**, then press **T1**: the resource monitor.
   Turn **blue** until the bottom line starts with **2/6 synth**. Hold six keys and write down the number after
   "synth". Press **T1** to go back to Norn for the next model.
   - Report: the five numbers, and any "norn muted: too slow" or "audio overload". KICK plays one note at a time
     (step 14), so its number is for one voice: expect it near half of the others'.
5. Load a Norn sound you saved before this version.
   - Expect: the same model as before.

6. Look at the three figures on Norn's screen.
   - Expect: calm faces with closed eyes; no sharp eyes or deep cuts on the lowest one.

7. Load a Norn sound you saved before this version and look at the top left of the screen.
   - Expect: MODEL and the model's name, with no small AUX beside it; it sounds as it did.
8. Push blue (press the knob down once).
   - Expect: the top left changes from MODEL to OUTPUT, showing OUT.
9. Turn blue one click right, then two more clicks right, then one click left, then one more click left.
   - Expect: AUX after the first click and still AUX after the next two; OUT after the click left, and still OUT after
     the last one.
10. Turn blue one click right (AUX) and push blue again.
    - Expect: the top left shows MODEL again, with the model's name and a small AUX beside it. Turning blue now
      changes the model, and the small AUX stays.
11. With AUX on, go through all nine models with blue. On each, play a few keys and turn green, white and orange end
    to end. Then push blue, turn it one click left (OUT), push blue again, and play the same keys.
    - Expect on AUX, each a clearly different sound from OUT, with no clicks, crackle or dropouts:
      - 2-OP FM: a smooth, deep tone an octave lower.
      - ANALOG: a harsher, hollow, buzzy tone; white is named SYNC and orange SHAPE.
      - FORMANT: a different vowel-like tone; green is named MODE and orange CONTOUR.
      - KICK: a rounder, cleaner drum hit; green is named SWEEP.
      - MODAL: only a short knock or tick, no ringing; green does nothing.
      - NOISE: whistling, two-toned noise; green is named INTERVAL.
      - PHASE: like OUT but rougher, slowly shifting on held notes.
      - SHAPER: a hollower, different buzz.
      - TERRAIN: a brighter, buzzier tone.
    - Also: holding a key while switching between OUT and AUX restarts the note cleanly, with no stuck or silent
      note afterwards.
12. CPU on AUX, once for each of the nine models: with AUX on, pick the model with blue and turn green, white and
    orange fully right. Hold **Shift** and press **Help**, then press **T1**: the resource monitor. Turn **blue**
    until the bottom line starts with **2/6 synth**. Hold six keys and write down the number after "synth". Press
    **T1** to go back to Norn for the next model.
    - Report: the nine numbers, and any "norn muted: too slow" or "audio overload". TERRAIN and SHAPER are the
      ones most likely to be high.
13. Save the sound with AUX on to a sound key, pick another sound, then come back to it.
    - Expect: the small AUX is still beside the model's name, and it sounds the same.

Report anything that looks wrong.
14. The kick plays one note at a time. Pick KICK with blue (OUT), turn orange fully right (a long tail), and press a
    low key, then, while it still rings, a key an octave higher.
    - Expect: the second hit cuts the first one's tail, with no click; you never hear two kicks ringing together.
    Then hold six keys at once.
    - Expect: one kick (the last key to land), no dropouts, no "audio overload". Repeat both with AUX on.
15. Pick ANALOG with blue and hold a six-note chord, then turn blue one click at a time to KICK and on to MODAL.
    - Expect: on KICK the chord becomes a single kick; on MODAL, new keys play chords again.
