# Boundless: controls and device tests

## Controls

| Control | Does |
| --- | --- |
| Shift + note key | Adds the note at the cursor, which then moves one step right. If that note is already there, erases it and the cursor stays. Playing: at the playhead |
| Note key | Moves the pitch arrow at the left, as on Pattern+. Off the Boundless screen: plays the grid from the first step, transposed, while held. The cursor plays no part: see Cursor and playhead in the README |
| Left / right arrows | Cursor one step (stopped). Held: after a moment it keeps going, about 20 steps a second |
| Shift + left / right | Highlights steps from the cursor (stopped). Held: keeps highlighting |
| Blue turn | Cursor one step (stopped) |
| Shift + blue turn | Erases each step the cursor leaves (stopped) |
| White turn | Cursor one bar, 16 steps (stopped) |
| Lift | Copies the highlighted steps; with none, every bar up to the white line |
| Scissors | Cuts them (copies, then leaves them blank); with none, every bar |
| Drop | Pastes at the cursor, over what is there; the cursor ends just past it, so another drop follows on |
| Shift + drop | Inserts at the cursor, pushing everything after it right; the cursor ends just past it |
| White push | Cursor to the first step |
| Shift + white push | Cursor just past the last note |
| Green turn | Swing, shown under the grid |
| Green push | Velocity mode on or off (below) |
| Orange turn | HOLD on (right) or off (left). Playing starts at the cursor; stopping leaves the cursor where playback was |
| Stop twice | Cursor to the first step, as tape goes to its start (stopped) |
| Shift + orange push | Undo (stopped) |
| Blue push | Redo (stopped) |
| Orange push | Opens the SAVED screen; again, closes it |
| On SAVED: blue / white turn, arrows | Pick NEW or a slot |
| On SAVED: green push | Loads the slot (or NEW: an empty grid), after asking |
| On SAVED: white push | Saves to the slot, after asking if it's used, then the name |
| On SAVED: Shift + green push | Restores the slot's backup (what it held before its last save) |
| Questions | Green push yes, orange push no |

Playback starts at the cursor and, at the white line (the end of the last bar with notes), loops back to the first step and plays the whole grid from there (0.1.9). With the cursor past the white line, it starts from the first step.

In velocity mode (`VEL` and a number under the grid; everything not listed works as usual):

| Control | Does |
| --- | --- |
| Green turn | The value, 1 to 127. Also changes the highlighted notes, or the picked one |
| Shift + green turn | The same, by tens |
| Shift + note key | Adds the note at the value, however hard it is played. If that note is already there, it takes the value and isn't erased. The cursor moves on either way |
| Note key | Stopped, with that note on the cursor's step: picks it (a white ring) and shows its velocity. Moving the cursor lets it go |
| Green push | Back to velocity as played |

## Coming from Scroll (0.2.2)

Do this first, on an OP-1 that has Scroll with some grids and save slots, and core 3.3.2-vp15.

1. Before installing: in Synth mode, open Scroll and note roughly what the grid holds (which bars have notes). Do the
   same in Drum mode. Push orange and note which save slots are used.
2. In the workshop, remove **scroll**, add `build/boundless.knl`, and send. Expected: the OP-1 restarts.
3. In Synth mode, open the sequencer. Expected: `BOUNDLESS` is the sequencer type (not finger), with Scroll's grid.
4. In Drum mode. Expected: the same, with Scroll's drum grid.
5. Push orange. Expected: the same save slots, with their names; load one. Expected: its grid.
6. Change the grid, switch the OP-1 off and on. Expected: your change is still there (the copy happened once).

## Playing from a key test (0.3.1)

Not yet tried on the device. In Synth mode, with notes in the first few bars, stopped.

1. Open Boundless and turn white right twice, so the cursor is in bar 3. Press the Synth key.
2. Hold a note key for a few seconds, then let go. Expected: the grid plays from its first step, transposed, and stops
   when you let go.
3. Hold a note key again. Expected: it starts from the first step again, not where it stopped.
4. While holding it, press a second note key. Expected: the pitch changes, and playback carries on without restarting.
5. Let go of both, then press the sequencer key. Expected: the cursor is still in bar 3.
6. Turn orange right. Expected: playback starts from the cursor, in bar 3. Turn orange left. Expected: the cursor is
   where it stopped.

## Velocity mode test (0.3.0)

Not yet tried on the device. In Synth mode, on an empty grid (push orange, push green on `NEW`, then green for yes),
stopped, with a sound that changes clearly with velocity.

1. Push green. Expected: `VEL 96` in green under the grid.
2. Hold Shift and press three different note keys, one hard, one soft, one hard. Expected: three dots of the same green, on the first three steps.
3. Turn green left a few clicks. Expected: `VEL` goes down by one a click. Hold Shift and turn green left until it reads below 40. Expected: it goes down by ten a click.
4. Hold Shift and press two more keys. Expected: two darker dots. Turn orange right. Expected: three louder notes, then two softer ones. Turn orange left.
5. Push white to go to the first step. Turn green to `VEL 30`. Hold Shift and press the first note's own key. Expected: its dot goes dark, it is not erased, and the cursor moves to step 2.
6. Push Shift + orange. Expected: `UNDONE`, and the first note is as bright as before.
7. With the cursor on the first step, press the first note's key without Shift. Expected: a white ring round its dot, and `VEL 96`. Turn green left ten clicks, one at a time. Expected: `VEL 86`.
8. Push Shift + orange once. Expected: the ring goes; press the key again and it reads `VEL 96`: the ten clicks were one undo. (Pausing between clicks is fine.)
9. Push white to go to the first step. Hold Shift and press right four times, then let go. Expected: the blue band over all five notes. Turn green. Expected: all five dots turn the same green.
10. Push Shift + orange. Expected: all five go back to what they were, bright ones and dark ones. Push blue. Expected: all the same again.
11. Turn orange right, hold Shift and press a note key. Expected: a dot at the playhead, at the `VEL` value. Turn orange left.
12. Push green. Expected: `VELOCITY AS PLAYED`. Hold Shift and press the key of a note already under the cursor. Expected: it is erased, as before.
13. Turn green. Expected: the swing changes, not the velocity.

## First test (0.1.0, bar numbers moved in 0.1.1)

Not yet tried on the device. In Synth mode, pick `BOUNDLESS` as the sequencer type and open its screen.

**The screen**

1. Expected: only the grid, across nearly the whole screen, with a white arrow at the left, a light blue cursor line
   on the first step, a white line 16 steps in, and `1` under the 16th step, just before that line. Nothing else.

**Entering and scrolling**

2. Hold Shift and press four different note keys. Expected: four green dots on the first four steps, and the cursor
   on the fifth.
3. Turn white right three clicks. Expected: the grid scrolls left as the cursor moves 48 steps; bar numbers `1`, `2`
   and `3` go by under the grid, each under the last step of its bar.
4. Hold Shift and press a note key. Expected: a dot at the cursor, and the white line jumps to the end of bar 4.
5. Push white. Expected: back to the first step, with the first four dots in view.
6. Push Shift + white. Expected: the cursor jumps to just after the dot in bar 4.

**Playing**

7. Push white (to the first step), then turn orange right. Expected: the four notes play, then silence through bars 2 and 3, then the
   bar 4 note, then it starts over. The screen scrolls along with the white playhead line.
8. While it plays, hold Shift and press a note key. Expected: a dot appears at the playhead and plays the next time
   round.
9. Turn green right a few clicks. Expected: `SWING 5x%` under the grid, and the playing swings.
10. Turn orange left. Expected: it stops, and the light blue cursor line is where the white playhead was (0.1.3).
11. Turn white left to bar 3, then turn orange right. Expected: it starts from there, plays the bar 4 note, then goes
    back to the first step and plays the whole grid, first four notes included (0.1.9). Turn orange left.

**Erasing, undo and redo**

12. Push white. Hold Shift and turn blue right four clicks. Expected: the first four dots disappear.
13. Push Shift + orange. Expected: `UNDONE`, and all four dots come back together.
14. Push blue. Expected: `REDONE`, and they go again. Push Shift + orange again to bring them back.
15. Turn orange right, then push Shift + orange. Expected: `STOP FIRST`. Turn orange left.

**Velocity** (with Hundekraft's keyvel plugin on, or a MIDI keyboard, holding the OP-1's Shift)

16. Move to an empty bar. Hold Shift and press a key very softly, then hard, then softly. Expected: the soft dots are
    darker green than the hard one.
17. Play it. Expected: soft, loud, soft.

**Saving**

18. Turn the OP-1 off and on and open Boundless again. Expected: the same grid, swing and velocities.

**Drums**

19. In Drum mode, repeat steps 2 and 7. Expected: the same, with drum sounds.

**Copy, cut and paste (0.1.6)**

19. In Synth, push white, and enter notes on the first four steps. Push white again. Hold Shift and press right
    seven times. Expected: a dark blue band over the first eight steps.
20. Let go of Shift and press lift. Expected: `COPIED 8 STEPS`, and the band goes.
21. Turn white right to bar 3 and press drop. Expected: `PASTED 8 STEPS`, the four notes appear in bar 3, and the cursor is just after the pasted eight steps (0.1.8). Press drop again. Expected: another copy right after the first.
22. Push white, then press Shift + drop. Expected: `INSERTED 8 STEPS`; everything that was there moved 8 steps
    right, and the white line moved with it.
23. Push Shift + orange. Expected: the insert is undone.
24. Push white, hold Shift, press right three times, let go and press scissors. Expected: `CUT 4 STEPS`, and the
    first four steps are blank. Push Shift + orange to bring them back.
25. With nothing highlighted, press lift. Expected: `COPIED` and the number of steps up to the white line.
26. Turn orange right and press lift. Expected: `STOP FIRST`.

**Double stop (0.1.9)**

31. Turn white right to bar 3, then press stop twice. Expected: the cursor goes to the first step.
32. Turn white right to bar 3, press stop, press lift, then stop again. Expected: the cursor stays in bar 3: only two
    stops in a row count.

**Save slots (0.2.0)**

33. Enter a few notes. Push orange. Expected: the SAVED screen: `NEW`, then slots `1` to `8`, each `-`.
34. Turn blue right one click to slot 1 and push white. Expected: the name entry. Type a name and finish. Expected:
    `SAVED`, back to the grid.
35. Push orange, push green on `NEW`, then green again for yes. Expected: `NEW` and an empty grid.
36. Push orange, pick slot 1 (shown green, as the one loaded last), push green, then green. Expected: `LOADED`, and the
    notes are back.
37. Add a note, push orange, pick slot 1, push white, then green for yes, then finish the name. Expected: `SAVED`.
38. Push orange, pick slot 1, push Shift + green, then green. Expected: `RESTORED`; loading slot 1 now gives the grid
    without the extra note.
39. Push orange, pick slot 2 (empty), push green. Expected: `NOTHING SAVED HERE`. Push orange to close.
40. In Drum mode, push orange. Expected: Drum's own slots, separate from Synth's.

**Held arrows (0.1.7)**

27. Push white. Hold right. Expected: one step at once, then after about half a second the cursor runs right, and the
    grid scrolls with it. Let go. Expected: it stops at once.
28. Hold left. Expected: it runs back the same way and stops at the first step.
29. Hold Shift, then hold right for a second, and let go of both. Expected: a long blue band from where the cursor
    started.
30. Tap right a few times quickly. Expected: one step per tap, no runs.
