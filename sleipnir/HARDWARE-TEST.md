# Sleipnir: device test (0.3.1)

Not yet tried on the device. 0.3.0 adds the editor page (steps 17 to 27). This version copies files during disk mode, which is new code in the core: back up the
OP-1 first, and always eject the disk on the computer before leaving disk mode.

The plugin was called Shortcuts before 0.3.0. If Shortcuts is installed, remove it first in the workshop's **Your
plugins**. First install core 3.3.2-vp15 (or later) from the local workshop, then `sleipnir.knl`, and make sure Hundekraft's keyvel plugin
is installed.

**The rename (only if Shortcuts was installed before)**

0. After installing, hold Shift, hold MIC and tap T1. Expected: a velocity toast, as before: your old
   `shortcuts.txt` came over. In disk mode later, expect a `plugins/sleipnir` folder and no `plugins/shortcuts`.

**The starter shortcut (no computer needed)**

1. Go to Synth mode. Hold Shift, then hold MIC, then tap T1. Let go of all three. Expected: a toast saying
   `VELOCITY ON` (or `VELOCITY OFF` if it was on).
2. Do it again. Expected: the other toast.
3. Tap T1 on its own. Expected: what T1 always does, and no toast.

**The folder on the disk**

4. Connect the OP-1 to the computer and enter disk mode as you usually do. Open the OP-1's disk. Expected: a `plugins` folder with a `shortcuts` folder inside, holding `shortcuts.txt` and
   `available.txt`, and no `errors.txt`.
5. Open `available.txt`. Expected: a list grouped by plugin; under KEY VELOCITY, lines for `keyvel.on`,
   `keyvel.sens`, `keyvel.curve` (choices SOFT, LINEAR, HARD) and `keyvel.floor`.
6. Open `shortcuts.txt` in Notepad. Expected: the notes at the top and `SHIFT + MIC + T1 = keyvel.on toggle`.

**A new shortcut**

7. Add these two lines at the end, then save:
   ```
   SHIFT + MIC + T2 = keyvel.curve next
   SHIFT + STOP + 1 = keyvel.curve HARD
   ```
8. Eject the disk on the computer, then leave disk mode on the OP-1. Expected: a toast saying `3 SHORTCUTS`, and
   the OP-1 does not restart.
9. Hold Shift, hold MIC, tap T2 a few times. Expected: toasts `CURVE SOFT`, `CURVE LINEAR`, `CURVE HARD`, then
   round again.
10. Hold Shift, hold STOP, tap 1. Expected: `CURVE HARD`. Let go, then press STOP alone. Expected: what STOP
    always does.

**A mistake**

11. Enter disk mode again. Expected: `shortcuts.txt` still has your line. Add a line `SHIFT + MIC + T9 = keyvel.on
    toggle`. Save, eject, leave disk mode. Expected: a toast saying `1 SHORTCUT ERROR`.
12. Enter disk mode again. Expected: `errors.txt` in the folder, saying `line ...: unknown key 'T9'`.
13. Delete that line, save, eject, leave disk mode. Expected: `3 SHORTCUTS`. Enter disk mode once more. Expected: no
    `errors.txt`. Leave disk mode.

**Nothing else is touched**

14. Turn the OP-1 off and on. Expected: Shift + MIC + T2 still works.
15. In disk mode, check the disk's other folders (drum, synth, tape, album). Expected: as before.
16. Leave disk mode after changing nothing. Expected: no toast, no restart, and the shortcuts still work.

**The editor page**

17. Hold Shift and press Help, then press T2. Expected: a page titled `SLEIPNIR SHORTCUTS`, a number like `1/12` at the top
    right, five rows below, and at the bottom `ACTION` with a green word, and `WHITE SET CHORD   ORANGE CLEAR` in grey.
    The core's spinning demo is gone from this page.
18. Turn the blue knob. Expected: the highlighted row moves one row per click, and the list scrolls past the fifth
    row. Rows that have a shortcut show its chord on the right, for example `MIC+T1` beside KEYVEL VELOCITY.
19. Move to KEYVEL VELOCITY. Expected: the action reads `TOGGLE` and the row shows `MIC+T1` in orange. Turn the green
    knob one click at a time. Expected: `ON`, `OFF`, then `TOGGLE` again; the chord shows `-` on ON and OFF.
20. Set the action to `ON`. Push the white knob. Expected: the bottom line reads `HOLD SHIFT + HOLD A KEY + TAP A KEY`.
21. Hold Shift, hold MIC, tap T3. Let go of all three. Expected: `SAVED` at the bottom, and the row shows `MIC+T3`.
22. Leave the clock screen (press Synth). Hold Shift, hold MIC, tap T3. Expected: a toast `VELOCITY ON`.
23. Back on the page (Shift + Help, T2), select KEYVEL CURVE, set the action to `NEXT`, push white, then hold Shift,
    hold MIC and tap T1 (the chord the starter line uses). Expected: two lines at the bottom: `MIC+T1 IS VELOCITY`
    and `WHITE REPLACE   ORANGE KEEP`. Push orange. Expected: `KEPT`, and nothing changes.
24. Do step 23 again, but push white. Expected: `SAVED`; KEYVEL CURVE now shows `MIC+T1`, and KEYVEL VELOCITY's
    TOGGLE shows `-`.
25. Push white, then press T4 without Shift. Expected: `CANCELLED`, and T4 does nothing else.
26. On KEYVEL CURVE with action `NEXT`, push orange. Expected: `CLEARED`, and the row shows `-`. Push orange again.
    Expected: `NO SHORTCUT TO CLEAR`.
27. Enter disk mode and open `shortcuts.txt`. Expected: the notes at the top unchanged, the lines you didn't touch
    where they were, the `SHIFT + MIC + T1 = keyvel.on toggle` line gone, and `SHIFT + MIC + T3 = keyvel.on on` at
    the end. No `errors.txt`.

**Renamed plugins (0.3.1)**

28. With Bragi installed in place of Mouth (Bragi's device test, section 1), keep or add the line
    `SHIFT + MIC + COM = mouth.voice next` in `shortcuts.txt`. Press Shift + MIC + COM. Expected: Bragi's VOICE flips
    (the `babble` tag on Bragi's screen appears or goes away). No `errors.txt` entry for that line.

## Shift + a hold key keeps its own job (0.3.3)

29. Make sure a shortcut uses HELP as its hold key (on the T2 page: pick any setting, push white, then hold Shift,
    hold Help, tap T1). Leave the clock screen (press Synth).
30. Hold Shift, press and let go of Help, then let go of Shift. Expected: the clock screen opens, as Shift + Help
    always did (as you let go of Help, not as you press it).
31. Press Synth. Hold Shift, press Help, let go of Shift first, then let go of Help. Expected: the clock screen opens
    too.
32. Press Synth. Hold Shift, hold Help, tap T1. Expected: the shortcut's toast, and the clock screen does NOT open.
33. Press Synth. Hold Shift, hold MIC (a hold key from step 2), let go of MIC without tapping anything. Expected:
    whatever Shift + MIC did before Sleipnir, nothing stuck, and the next key press works normally.
