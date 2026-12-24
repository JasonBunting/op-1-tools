# Norn: hardware check (0.13.0)

0.13.0 adds SPEECH and the three FM cells (FM BASS, FM KEYS, FM PADS): all 24 models. Steps 1 and 32 to 36.
0.12.0 adds two models, STRING and ENSEMBLE (Plaits' string machine): steps 1 and 28 to 31.
0.11.0 adds two models, CHORDS and SWARM (steps 1 and 24 to 27).
0.10.2 keeps the treble correction tried in 0.10.1 on all the time, and blue's second page is OUT and AUX again (step
23).
0.10.0 adds seven models (HARMONIC, WAVETABLE, PARTICLE, SNARE, HI-HAT, FILTER, CHIP) and a new model display: a grid
of three rows of eight under MODEL (steps 1 and 16 to 22). 0.9.0 added the second output: push blue and pick OUT or
AUX (steps 7 to 13). It needs the custom core **3.3.2-vp13** or later. Install `build/norn.knl` and open Norn's
engine screen (T1).

1. Turn blue all the way left, then right one click at a time, watching the small grid under the word MODEL.
   - Expect: ANALOG, SHAPER, 2-OP FM, FORMANT, HARMONIC, WAVETABLE, CHORDS, SPEECH, SWARM, NOISE, PARTICLE, STRING,
     MODAL, KICK, SNARE, HI-HAT, FILTER, PHASE, FM BASS, FM KEYS, FM PADS, TERRAIN, ENSEMBLE, CHIP, one per click.
     Further clicks right stay on CHIP.
   - Expect: the grid is three rows of eight short bars, all of them lit grey. One bar is blue and moves one
     place with each click, along the top row, then the middle row, then the bottom row. No bar stays dim.
   - Expect: the grid does not touch the model's name above it or the figures below it.
   - Expect: the longest names (WAVETABLE, HARMONIC, PARTICLE) end before green's number to their right begins.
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
11. With AUX on, go through all twenty-four models with blue. On each, play a few keys and turn green, white and orange end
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
12. CPU on AUX, once for each of the twenty-four models: with AUX on, pick the model with blue and turn green, white and
    orange fully right. Hold **Shift** and press **Help**, then press **T1**: the resource monitor. Turn **blue**
    until the bottom line starts with **2/6 synth**. Hold six keys and write down the number after "synth". Press
    **T1** to go back to Norn for the next model.
    - Report: the twenty-four numbers, and any "norn muted: too slow" or "audio overload". TERRAIN and SHAPER are the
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
16. On each of HARMONIC, WAVETABLE, PARTICLE, FILTER and CHIP, play a few keys and turn green, white and orange end to
    end, slowly and then quickly.
    - Expect: sound on every one, no clicks or stuck notes, no silence at any knob position (PARTICLE with white
      fully left is a few drops a second, not silence).
17. SNARE and HI-HAT: on each, tap a key several times, then turn orange fully right and tap again.
    - Expect: a drum hit for every tap that dies away by itself; with orange right it rings longer. HI-HAT sounds
      nearly the same on every key; SNARE is tuned by the key.
18. SNARE with orange fully right: press six keys one after another, quickly.
    - Expect: no more than four hits ring at once (the oldest is cut, with no click), no "audio overload".
19. CHIP: turn green to the middle and white fully left. Press one key eight times.
    - Expect: the pitch changes from press to press, walking through a chord and coming round again.
    Then turn green fully left and press three different keys.
    - Expect: each key plays its own pitch.
20. PARTICLE: turn orange slowly from fully right to fully left while holding a key.
    - Expect: ringing grains on the right, plain clicks near the centre, a soft wash on the left; no bang or
      dropout as orange crosses the centre.
21. CPU, once for each of the seven new models: pick it with blue (OUT), turn green, white and orange fully right,
    open the resource monitor as in step 12, hold six keys and write down the number after "synth".
    - Report: the seven numbers, and any "norn muted: too slow" or "audio overload". PARTICLE and SNARE are the
      ones most likely to be high.
22. After step 21, switch the OP-1 off and on, open Norn and play PARTICLE.
    - Expect: Norn loads and plays as before (it uses more memory than 0.9.0 did).
23. Push blue and turn it left and right.
    - Expect: two choices only, OUT and AUX (no OUT NEW or AUX NEW). A sound saved during the 0.10.1 test on OUT NEW
      plays OUT, and one saved on AUX NEW plays AUX.
24. CHORDS: play one key, then turn green, white and orange end to end, slowly.
    - Expect: a chord from the one key. Green changes the chord (eleven of them); white moves the chord upward a
      note at a time without clicks; orange goes from organ-like sounds (left half) to a sweep of glassy waves
      (right half). No silence at any position.
25. CHORDS: hold five keys, then press a sixth.
    - Expect: the sixth plays and the oldest of the five stops. No "audio overload".
26. SWARM: hold one key. Turn green fully left, then slowly right; then white and orange end to end.
    - Expect: fully left on green, one plain buzzy note; turning right, it widens into a thick, detuned cloud. White
      changes how restless it is. Orange in the right third is smooth gliding tones; further left it breaks into
      shorter and shorter grains. Push blue, choose AUX: the same, but soft and pure instead of buzzy.
27. CPU for the two: on CHORDS, then on SWARM, hold as many keys as play (five, six) with all knobs at the centre,
    then with orange turned back and forth, and read the monitor (Shift + Help, T1).
    - Report: `synth` and `pk` for each, and any "norn muted: too slow" or "audio overload".
28. STRING: play single keys low, middle and high. Turn green, white and orange end to end, plucking as you go.
    - Expect: a plucked string on every key. Green fully left buzzes like a sitar, about a quarter of the way is a
      plain string, further right turns to piano wire and then a metal bar. White makes the pluck brighter. Orange
      goes from a short muted pluck to a long ring. No clicks, no stuck or runaway notes.
29. STRING: turn orange fully right and hold one key for twenty seconds.
    - Expect: the note rings on and slowly gets a little louder, without distorting. Release: it stops.
30. ENSEMBLE: play one key and turn green, white and orange end to end; then hold four keys and press a fifth.
    - Expect: a chord from one key, like an old string machine. Green changes the chord, white opens the filter
      (and the shimmer is strongest at both ends of white), orange changes the tone from saw-like to hollow. The
      fifth key plays and the oldest of the four stops. No "audio overload".
31. CPU for the two: on STRING hold six keys, on ENSEMBLE hold four keys high on the keyboard while turning white
    back and forth, and read the monitor (Shift + Help, T1).
    - Report: `synth` and `pk` for each, and any "norn muted: too slow" or "audio overload".
32. SPEECH: turn green fully left and hold a key; turn green slowly to about a third of the way; turn white and
    orange end to end.
    - Expect: a robot vowel that holds while the key is down, changing character as green moves. White goes from a
      giant's voice to a child's. Orange changes the vowel.
33. SPEECH: turn green to the right half. Press a key, wait, turn orange a little, press again. Try several places
    on green.
    - Expect: each key speaks one word and stops. Orange picks the word. Green's five regions are colours, numbers,
      letters, the NATO alphabet, and synth words. Six keys at once speak six words without "audio overload".
34. FM BASS, FM KEYS, FM PADS: on each, turn green end to end, playing a key at each click.
    - Expect: green's number goes 1 to 32, a different sound at each. No silent patch, no stuck note, no click at
      the key.
35. FM KEYS, patch 1: play and release keys; turn white and orange end to end while playing.
    - Expect: an electric piano. White makes it brighter. Orange makes its decay faster (left) or slower (right).
      Releasing a key lets the note die away naturally instead of cutting it. On FM PADS some patches ring for
      several seconds after release: set T2's release long to hear it.
36. CPU: on SPEECH (green a third of the way, white fully right) and on FM BASS patch 27, hold six keys and read the
    monitor (Shift + Help, T1). Then switch the OP-1 off and on, open Norn and play.
    - Report: `synth` and `pk` for each, any "norn muted: too slow" or "audio overload", and whether Norn loads
      after the restart (the plugin is half as large again as 0.12.0).
