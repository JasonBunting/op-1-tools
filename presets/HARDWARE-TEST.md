# Presets: device test (core 3.3.2-vp6)

About 20 minutes. Effect and LFO presets live in the core, so there's no plugin file to add. Things to send back are
marked **send**; a photo of the screen does for any of them.

## 0. Install

1. In PowerShell, switch the local workshop to the new core:
   `D:\src\op-1\my repos\local-workshop\use-site.ps1 -Site 3.3.2-vp6`
2. Open http://localhost:8766 in Chrome or Edge, connect the OP-1, and run **Review changes**. It updates the core
   to 3.3.2-vp6. Let the OP-1 restart.

## 1. The lists still work as before

1. Press the synth key, then sound key **1**.
2. Press Shift + T3. Expect the effect list as always. Turn the blue knob: each effect is heard as you reach it, as
   before. Turn the green knob: nothing happens yet (no presets).
3. Press T3 to leave. Press Shift + T4 and do the same with the LFO list, then press T4.
4. Press the mixer key, then Shift + T3 (the master effect list). Expect it exactly as before, with no list on the
   green side even after you've saved presets in step 2. **Send** if anything differs.

## 2. Save an effect preset

1. In synth mode, sound key 1: press Shift + T3, turn blue to **delay**, press T3.
2. Turn all four knobs well away from where they started, so the delay sounds clearly different. Play a few notes.
3. Press Shift + T3 again, then push the **red** knob.
4. Expect a letter grid titled **SAVE EFFECT**. Type `long` (blue turns one letter, green one row, blue push adds
   it), then push **red**.
5. Expect a toast **saved**. The list now shows a list on the right (the green side) for delay, with **default**
   and **long**, and long highlighted. **Send** a photo.
6. Press T3 to leave.

## 3. Load it on another sound

1. Press sound key **2**. Press Shift + T3, turn blue to **delay**.
2. Turn **green** to **long**. Expect the delay to sound like the one you set up, at once.
3. Press T3 and look at the four knobs on the delay screen. Expect them where you left them in step 2.2.
4. Press Shift + T3, turn green back to **default**. Expect the plain delay again.
5. Turn green to **long** again, press T3. Hold sound key 2 to save the sound as usual. Switch to sound key 1 and
   back to 2. Expect the long delay is still there.

## 4. Drum mode, and after a restart

1. Press the drum key, any kit. Press Shift + T3, turn blue to **delay**. Expect **default** and **long** on the
   green side too. Turn green to **long**: the drums get the same delay.
2. Turn the OP-1 off and on. Open Shift + T3 again. Expect **long** still there.

## 5. Rename, overwrite, delete

1. In the effect list, with **long** highlighted, push **white**. Expect a grid titled **RENAME** with `long` in it.
   Delete the letters (left arrow key), type `echo`, push red. Expect **renamed**, and the entry now reads **echo**.
2. Highlight **default** and push white. Expect a toast **not a preset**, nothing else.
3. Load **echo**, leave the list, change one knob, open the list again (it opens on **default**: that's expected for
   now), and save with red under the name `echo` again. Expect **overwritten**, and still one **echo**.
4. Highlight **echo**, hold Shift, and hold **white**. Expect the save clock to run down. Let go of white halfway:
   expect the clock to go away and **echo** to stay.
5. Do it again and keep holding until the clock finishes. Expect **deleted**, and delay back to a plain row (no
   list on the right).

## 6. An LFO preset

1. Synth mode, sound key 1: press Shift + T4, pick any LFO, press T4, set it so it clearly moves something.
2. Press Shift + T4, push **red**, name it `wobble`, push red. Expect **saved** and the LFO's row with **default**
   and **wobble** on the green side.
3. Sound key 2: Shift + T4, turn blue to that LFO, green to **wobble**. Expect the same movement.
4. Repeat with one of the LFO plugins (quad, pond or matrix) if you have one. **Send** whether it loads right.

## 7. A custom effect

1. Pick one of your effect plugins in Shift + T3 (one that isn't a stock effect), set its knobs, save it as `mine`.
2. Load `mine` on another sound. Expect the plugin's own screen with your settings. **Send** if it shows the stock
   filter instead.

## 8. Matrix presets and long note lengths (core 3.3.2-vp20)

About 15 minutes. This needs the vp20 core and our own build of matrix in place of the Opus one.

1. In PowerShell: `D:\src\op-1\my repos\local-workshop\use-site.ps1 -Site 3.3.2-vp20`
2. Open http://localhost:8766 (Ctrl+F5), connect the OP-1. Leave **matrix** ticked: since 2026-12-14 that card is
   our build, and a send deletes the Opus matrix file if the OP-1 still has it. Run **Review changes** and let the
   OP-1 restart. Expect no "plugin file not loaded" message.
3. Synth mode, a sound key whose LFO was already matrix (if you have one): press T4. Expect your old matrix rows,
   unchanged. **Send** if they're gone or different.
4. Any sound key: press Shift + T4, turn blue to **matrix**, press T4. Expect row 1: a sine on the blue engine knob
   at 1/4.
5. Hold Shift and turn the **blue** knob slowly to the left, one click at a time. Expect the rate to step 1/2t, 1/2,
   1/1, 2/1, 4/1, then **8/1**, **16/1**, **32/1**, and stop there. Turn right: it walks back the same way and
   stops at 1/32. **Send** a photo at 32/1.
6. Set 16/1, set the tempo to 120 on the metronome screen, come back to T4 and hold a note.
   The blue knob's sweep should take 16 bars there and back (32 seconds at 120). **Send** roughly how long it took.
7. Still on row 1, without Shift: turn green to **saw up** and white to a much bigger amount. Keep 16/1. Press
   Shift + T4, push **red**, name it `riser`, push red. Expect **saved**.
8. Another sound key: Shift + T4, blue to **matrix**, green to **riser**. Press T4. Expect row 1 exactly as you
   saved it (saw up, your amount, 16/1). **Send** if you see matrix's starting settings instead (a sine at 1/4).
9. Restart the OP-1 and repeat step 8 on a third sound key. Expect the same.

## Send back

1. Anything in sections 1 to 8 that didn't happen as written.
2. Whether turning green to a preset makes a click or a blip of the plain effect before the preset's sound.
