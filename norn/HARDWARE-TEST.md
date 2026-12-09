# Norn: hardware check (0.8.1)

0.8.1 brings back the three keepers' softer faces (closed eyes, one small crease on the lowest), which
builds since 0.5.2 had lost. 0.8.0 added MODAL (struck resonators, partly written in Blackfin assembly); 0.7.0 added ANALOG, KICK, NOISE and PHASE,
which haven't been on the device yet either. It needs the custom core **3.3.2-vp13** or later (already on the OP-1 if
0.6.0 ran). Install `build/norn.knl` and open Norn's engine screen (T1).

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
   - Report: the five numbers, and any "norn muted: too slow" or "audio overload".
5. Load a Norn sound you saved before this version.
   - Expect: the same model as before.

6. Look at the three figures on Norn's screen.
   - Expect: calm faces with closed eyes; no sharp eyes or deep cuts on the lowest one.

Report anything that looks wrong.
