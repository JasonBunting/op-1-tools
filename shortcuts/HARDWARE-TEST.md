# Shortcuts: device test (0.2.1)

Not yet tried on the device. This version copies files during disk mode, which is new code in the core: back up the
OP-1 first, and always eject the disk on the computer before leaving disk mode.

First install core 3.3.2-vp11 (or later) from the local workshop, then `shortcuts.knl`, and make sure Hundekraft's keyvel plugin
is installed.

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
