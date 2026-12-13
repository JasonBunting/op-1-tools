# Pattern+ couch sheet and tests

0.8.4: a key held off the Pattern+ screen plays the chain from its first entry (or, with no chain or one page on, loops the page last on screen) and changes nothing on the Pattern+ screen; see the key playback test below. 0.8.3 leaves the cursor alone when a held key's playback stops. 0.8.2 takes the settings (swing, section and direction) out of undo. 0.8.0 adds velocity mode: green push on the grid, then green sets velocities outright; see the velocity mode test below. 0.7.0 adds rhythms: white push on the grid opens a view with stock Endless's 48 trigger patterns, which drop (Mute) or push back (Delay) the notes that land on a rest; see the rhythm test below. 0.6.7 keeps a backup of each slot from before its last save; Shift + green push in the saved view restores it. 0.6.6 asks before saving over a used slot, and every question (load, start new, paste over, overwrite) now fills the screen. 0.6.5 gives each entered note its velocity, from the keyboard (with Hundekraft's keyvel) or a MIDI keyboard. 0.6.4 visits repeated chain pages once when walking the cursor, and starts HOLD from the underlined entry in the chain view. 0.6.3 adds Shift + scissors to delete a page. 0.6.2 puts `NEW` at the top of the saved view and goes back to the grid after loading or saving. 0.6.1 moves staying on one page from holding Help to pushing orange, and gives Help back to the core. 0.6.0 makes every edit undoable, with redo; see the undo and redo test below. The grid, pages and basic chain playback have passed on the device. 0.5.2 is for Hundekraft 3.3, where the synth octave arrows now transpose what a sequencer plays, as on stock; see the octave test below. 0.5.3 is a rebuild for Hundekraft 3.3.1, whose pop-up messages show capital letters, so its two save warnings start with "Pattern+". 0.5.4 is a rebuild for Hundekraft 3.3.2, with no changes. 0.5.1 adds stock's live edit: Shift + left / right while playing frees the cursor from the playhead. 0.5.0 made the cursor walk along the chain, and added Help as a key you hold to keep the cursor and HOLD on one page. Cutting, copying and pasting patterns between pages, with undo, came in 0.4. Saving is automatic and comes back after a power off; saved collections are a separate list you can name, load and start over from.

## Before you trust it with a good idea

Saving hasn't been tried on the device yet, so run the **Saving test** below first.

## Build

From the repository root, in Git Bash or WSL:

```bash
bash tools/build.sh patternplus
```

Host test of the logic:

```bash
gcc -Wall -I patternplus/plugin patternplus/plugin/test/host_test.c patternplus/plugin/pp_player.c patternplus/plugin/pp_store.c -o /tmp/pp_test && /tmp/pp_test
```

## Install

Open the Hundekraft workshop, go to **Your plugins**, add `build/patternplus.knl`, then review and send it. It replaces the earlier build. A harmless `ppluschk` database table from the first checkpoint stays on the device.

## Controls on the Pattern+ screen

| Control | Action | Source |
| --- | --- | --- |
| Note key | Sounds the note and moves the left arrow | Stock |
| Shift + note key | Adds a note. Stopped: at the cursor, then the cursor moves on. Playing: at the playhead. If that note is already there, erases it and the cursor stays. The note keeps the velocity it was played with | Stock, except erasing and velocity |
| Left / right, or blue turn | Moves the cursor while stopped. With a chain, going past the end of a page's section moves on to the next page in the chain, and past its start back to the previous one, wrapping around. Repeats in a row are visited once | Stock, except the chain |
| Shift + left / right, while stopped | Highlights steps on this page from the cursor, for lift, scissors and drop | New |
| Shift + left / right, while playing | Live edit: the cursor leaves the playhead and moves one step. After that, left / right, blue, Shift + note key and Shift + blue work at the cursor while the pattern plays. With a chain, the grid stays on this page and `FREE` shows | Stock |
| Orange push | With a chain: keeps the cursor on this page and makes HOLD loop just one page. Shows `PAGE`. Push again to return to the chain. Without one: `NO CHAIN` | New |
| Shift + blue turn | Moves the cursor while stopped, clearing each column it leaves | Stock |
| Green turn | Swing. The number stays bright while it is anything but 50% | Stock |
| Shift + green turn | Rotates the notes inside the section | Stock |
| White turn | Section length | Stock |
| Shift + white turn | Moves the section | Stock |
| Orange turn | Right = HOLD on and play, left = HOLD off. Stopping leaves the cursor where the playhead was | Stock, except where the cursor ends up |
| Shift + orange turn | Direction | Stock |
| Shift + blue push | Previous page | New |
| Shift + green push | Next page, or a new blank page after the last one | New |
| Shift + white push | Next view: grid, chain, saved, then grid again. Playback isn't disturbed | New |
| Green push | Velocity mode on or off (below) | New |
| White push | Opens the rhythm view (below) | New |
| Shift + orange push | Playing: makes the grid follow the playing page again and ends live edit. Stopped: undoes the last edit | New |
| Blue push | Stopped: redoes the last edit undone | New |
| Lift | Stopped: copies this page's pattern: its notes, section, swing and direction. With steps highlighted: copies those steps | New |
| Drop | Stopped: pastes the pattern onto this page. Asks first if the page already has notes. With steps copied: pastes them at the cursor, over what is there | New |
| Shift + drop | Stopped: pastes the pattern onto a new last page. With steps copied: inserts them at the cursor, pushing the rest right | New |
| Scissors | Stopped: cuts this page's pattern, leaving the page blank. Pages never move, and the chain never changes. With steps highlighted: cuts those steps | New |
| Shift + scissors | Stopped: deletes this page. Later pages move down a letter; the chain loses this page's entries and follows the rest. Undo brings it back | New |
| Green push / orange push, while asked | Green confirms, orange cancels | New |

In the chain view, a page with no notes on it shows in red. It plays a bar of silence at its own length.

In the chain view:

| Control | Action |
| --- | --- |
| Blue turn, or left / right | Moves the underline along the chain |
| Green turn | Picks a page. On an existing entry, this changes that entry |
| Green push | Adds the picked page at the underline |
| White push | Removes the entry at the underline |
| Orange turn | HOLD, as in the grid, but starting from the underlined entry |
| Orange push | Stay on one page, as in the grid. `PAGE` shows next to HOLD |
| Shift + orange push / blue push | Stopped: undo / redo, as in the grid |

In velocity mode (`VEL` and a number under the grid; everything not listed works as usual):

| Control | Action |
| --- | --- |
| Green turn | The value, 1 to 127. Also changes the highlighted notes, or the picked one |
| Shift + green turn | The same, by tens |
| Shift + note key | Adds the note at the value, however hard it is played. If that note is already there, it takes the value and isn't erased. The cursor moves on either way |
| Note key | Stopped, with that note on the cursor's step: picks it (a white ring) and shows its velocity. Moving the cursor lets it go |
| Green push | Back to velocity as played |

In the rhythm view:

| Control | Action |
| --- | --- |
| White turn | Picks the rhythm. All the way left is `OFF` (a single dot: plays as written) |
| Shift + white turn | Rotates the rhythm one step at a time. `TURN 2` |
| Green turn | `MUTE` (a rest skips that step's notes) or `DELAY` (a rest makes the notes wait, as stock Endless) |
| Orange turn | HOLD, as in the grid |
| White push | Back to the grid |
| Shift + green push | Stopped, in Mute: asks `WRITE INTO A?`, then clears the steps the rhythm mutes on the page on screen and turns the rhythm off |
| Orange push, Shift + orange push, blue push | As in the grid |

In the saved view:

| Control | Action |
| --- | --- |
| Blue turn, or left / right | Moves the arrow along `NEW` and slots 1 to 8. An unused slot shows `-` |
| White push | On a used slot, asks `OVERWRITE SLOT 3?` first. Saves all pages and the chain to this slot, then asks for a name. Blue and green pick a letter, white push adds it, left deletes, orange push finishes, and the grid comes back. Pressing a mode key cancels |
| Shift + green push | Restores this slot's backup (what it held before its last save) after asking `RESTORE SLOT 3?`. The two swap. `NO BACKUP` if it has none |
| Green push | Asks before loading this slot, which replaces your current work and stops playback, then shows the grid. On `NEW`, the same, with an empty pattern: one empty page, no chain. Saved slots are untouched |
| Green push / orange push, while asked | Green confirms, orange cancels. The question stays until you answer, move the arrow or leave the view |
| Orange turn | Does nothing. Anything playing keeps playing |

Saving onto a used slot asks first, and replaces it after you finish the name. Two slots can have the same name; the number tells them apart. Synth and Drum each have their own 8 slots. Green text marks the slot you last loaded or saved.

If the automatic save can't be read at power on, `Pattern+ save unreadable, copy kept` appears, and Pattern+ starts with an empty page. The unreadable save is copied to `patternplus/unreadable-s.txt` (Synth) or `unreadable-d.txt` (Drum) before anything is saved over it. If that copy can't be written, `Pattern+ autosave off, save to slot` appears after your next few changes: your work isn't being saved automatically until the copy succeeds, so save it to a slot. You can't easily cause this on purpose, so there's no test step for it.

The grid's other controls, including Shift + note key, do nothing in the chain and saved views.

On any screen but Pattern+'s (Synth, Drum, T2, T3, T4 and so on), holding a note key plays the page transposed, or changes the transposition if HOLD is on. With a chain and one page off, it plays from the first step of the chain's first entry and follows the chain; with no chain, or one page on, it loops the page last on screen from its first step. Nothing on the Pattern+ screen changes: page, cursor, highlight, live edit and one page stay as you left them.

## Differences from stock in this build

1. **Lift, drop and scissors** copy, paste and cut patterns between pages instead of stock's own uses.
2. **Left / right and blue while playing** do nothing until you start live edit with Shift + left / right. Stock shows the cursor fighting the playhead; I left that out.
3. **Shift + blue while playing** does nothing until you start live edit.
4. **Font:** the swing, HOLD and page labels use Hundekraft's stroke font, so they won't match stock exactly.
5. **Notes per step:** a step holds at most 6 notes in Synth and 12 in Drum, the OP-1's voice counts. A further Shift + note key shows a red dot for a second and adds nothing.
6. **Velocity:** each note plays at the velocity it was entered with; stock plays every note at full velocity.
7. **Rhythm:** stock Pattern has none; it's stock Endless's trigger patterns. Stock's 31st is all rests; Pattern+ has 4 evenly spread dots in 15 steps there.

## Chain behavior, provisional

1. A chain with entries in it plays from its first entry when you start from the grid, and from the underlined entry when you start from the chain view. An empty chain loops the selected page, as before. A chain made while a page loops starts at its first entry once that page finishes its bar.
2. Pages change when a page finishes its cycle, including its direction and section. Repeats of a page share its notes, so editing B changes every B.
3. The grid follows the playing page. Changing page by hand during chain playback stops that and shows `FREE`, and the cursor works on any page that isn't playing. Shift + orange push, or starting playback again, resumes following.
4. Limits: 16 pages (A to P), 32 chain entries, one chain per mode.
5. Staying on one page (orange push) when you start HOLD plays the page on screen instead of the first entry. After you push orange again, the chain carries on from that page. A key held off the screen honors it too: it loops the page on screen.

## Key playback test (0.8.4)

Not yet tried on the device. In Synth mode, nothing playing. Make pages A, B and C, each with a different note on its
first step, and the chain `C > A`.

1. On the grid, go to page B and put the cursor on step 6. Push orange so `PAGE` shows.
2. Press the Synth key. Hold a note key for a few seconds. Expected: only B's note, over and over, transposed to the
   key you hold.
3. Let go and press the sequencer key. Expected: page B, the cursor on step 6, `PAGE` still showing. Push orange so
   `PAGE` goes.
4. Press the Synth key. Hold a note key for a few seconds. Expected: you hear C's note first, then A's, then C's
   again.
5. Let go, then hold a different key. Expected: it starts again from C's first step.
6. Let go and press the sequencer key. Expected: page B, the cursor on step 6.
7. Empty the chain in the chain view and go back to the grid on page B. Press the Synth key and hold a note key.
   Expected: B's note, over and over. Let go, and press the sequencer key. Expected: page B, the cursor where you
   left it.

## Velocity mode test (0.8.0)

Not yet tried on the device. In Synth mode, on an empty page, stopped, with the cursor on the first step and a sound
that changes clearly with velocity.

1. Push green. Expected: `VEL 96` in green under the grid.
2. Hold Shift and press three different note keys, one hard, one soft, one hard. Expected: three dots of the same green, on the first three steps.
3. Turn green left a few clicks. Expected: `VEL` goes down by one a click. Hold Shift and turn green left until it reads below 40. Expected: it goes down by ten a click.
4. Hold Shift and press two more keys. Expected: two darker dots. Turn orange right. Expected: three louder notes, then two softer ones. Turn orange left.
5. Turn blue left until the cursor is on the first step. Turn green to `VEL 30`. Hold Shift and press the first note's own key. Expected: its dot goes dark, it is not erased, and the cursor moves to step 2.
6. Push Shift + orange. Expected: `UNDONE`, and the first note is as bright as before.
7. With the cursor on the first step, press the first note's key without Shift. Expected: a white ring round its dot, and `VEL 96`. Turn green left ten clicks, one at a time. Expected: `VEL 86`.
8. Push Shift + orange once. Expected: the ring goes; press the key again and it reads `VEL 96`: the ten clicks were one undo. (Pausing between clicks is fine.)
9. Turn blue left until the cursor is on the first step. Hold Shift and press right four times, then let go. Expected: the blue band over all five notes. Turn green. Expected: all five dots turn the same green.
10. Push Shift + orange. Expected: all five go back to what they were, bright ones and dark ones. Push blue. Expected: all the same again.
11. Turn orange right, hold Shift and press a note key. Expected: a dot at the playhead, at the `VEL` value. Turn orange left.
12. Push green. Expected: `VELOCITY AS PLAYED`. Hold Shift and press the key of a note already under the cursor. Expected: it is erased, as before.
13. Turn green. Expected: the swing changes, not the velocity. Hold Shift and turn green. Expected: the notes rotate.

## Steps test (0.7.3)

Not yet tried on the device. On page A, stopped, enter notes on the first four steps, each a different key.

1. Turn blue left or right to put the cursor on step 2. Hold Shift and press right twice. Expected: steps 2 to 4 are
   lit with a dark blue band.
2. Let go of Shift and press lift. Expected: `COPIED 3 STEPS`, and the band goes.
3. Move the cursor to step 9 and press drop. Expected: `PASTED 3 STEPS`, and steps 2 to 4's notes appear on 9 to 11.
4. Move the cursor to step 2 and press Shift + drop. Expected: `INSERTED 3 STEPS`; the copied notes are on 2 to 4,
   and the notes that were on 2 to 4 are now on 5 to 7.
5. Push Shift + orange. Expected: the insert is undone.
6. Put the cursor on step 1, hold Shift, press right once, let go and press scissors. Expected: `CUT 2 STEPS`, and
   steps 1 and 2 are blank.
7. Go to page B (Shift + green push), move the cursor and press drop. Expected: the two steps land on B.
8. With nothing highlighted, press lift. Expected: `COPIED B`: the whole page, as before.
9. Turn orange right, then hold Shift and press left. Expected: live edit as before (the cursor leaves the
   playhead), no band.

## Velocity storage test (0.7.2)

Not yet tried on the device. 0.7.2 keeps a velocity only for notes played softer than full. Nothing should sound
different. Before installing it, on 0.7.1, enter a few notes with keyvel on: some soft, some hard, on pages A and B.

1. Install 0.7.2 and open Pattern+. Expected: the same notes, and they play back soft and loud as before.
2. Turn the OP-1 off and on. Expected: still the same.
3. Go to page A, stopped, and push Shift + scissors to delete it. Expected: what was B is now A, and its soft notes
   still play soft.
4. Push Shift + orange to undo. Expected: A and B back, each with its soft notes.
5. Turn keyvel off, enter notes on a new page, then turn the OP-1 off and on. Expected: they come back, at full
   velocity.

## Double stop test (0.7.4)

Not yet tried on the device. On a page with notes:

1. Turn orange right, let it play into the page, then press stop twice. Expected: playback stops, and the blue
   cursor line goes to the first step.
2. With a chain, open a later page, put the cursor in its middle, and press stop twice. Expected: the grid shows the
   chain's first page, cursor on its first step.
3. Move the cursor to the middle, press stop once, then press lift, then stop once more. Expected: the cursor doesn't move: only two stops in a row count.

## Stop test (0.7.1)

Not yet tried on the device. On a page with notes, nothing playing:

1. Turn orange right, wait a few steps, then turn orange left. Expected: the blue cursor line is where the white
   playhead line was when it stopped, not where it was before playing.
2. Hold a note key off the Pattern+ screen (in Synth, with the sequencer on), let it play a few steps, then let go.
   Open the Pattern+ screen. Expected: the cursor is where step 1 left it, not where the key's playback stopped
   (since 0.8.3; older builds moved it).
3. Turn orange right on a chain, let it reach another page, then stop. Expected: the grid shows the page it stopped
   on, with the cursor where it stopped.

## Rhythm test (0.7.0)

Not yet tried on the device. In Synth mode, select `patternplus` and start with an empty pattern (saved view, `NEW`). Use a short, plucky sound so each step is easy to hear.

**Set up.**

1. Hold Shift and press these note keys in order, one per step, to fill all 16 steps with a rising scale: C, D, E, F, G, A, B, high C, then the same eight again.
2. Turn orange right. Expected: the scale plays as written. Leave it playing.

**Mute.**

3. Push white. Expected: the screen shows `RHYTHM` at the top and one dot, with `OFF` at the right. The music keeps playing.
4. Turn white right twice. Expected: four dots, two big and two small (`o.o.` in the order big, small, big, small), with `NO 2`, `4 STEPS`, `TURN 0` and `MUTE` at the right. Every other note goes silent: C, E, G, B... The green dot moves along the four dots in time.
5. Turn Shift + white right once. Expected: `TURN 1`, the big dots move one place right, and now the other notes play: D, F, A...
6. Turn white right until `NO 10` (7 steps: big, small, big, big, small, big, big). Expected: the gaps fall in different places each time round the page, and only line up again after 7 times round.
7. Turn white all the way left. Expected: `OFF`, and every note plays again.

**Delay.**

8. Turn white right twice for `NO 2` again, then turn green right. Expected: `DELAY`. The scale now plays every note, with a silent step after each one, so the page takes twice as long: C, gap, D, gap, E...
9. Turn green left. Expected: `MUTE`, and every other note drops out again.

**Grid and start over.**

10. Push white. Expected: back to the grid, with `MUTE` in green at the bottom right. The playhead still moves over every step, and the muted ones are silent.
11. Turn orange left, then right. Expected: the rhythm starts again from its first dot: C plays first.
12. Turn orange left to stop.

**Write it in.**

13. Push white, then hold Shift and push green. Expected: a full screen asking `WRITE INTO A?`, `MUTED STEPS ARE CLEARED`, with YES on green and NO on orange.
14. Push orange. Expected: `CANCELLED`, nothing changed.
15. Hold Shift and push green again, then push green. Expected: `WRITTEN INTO A  RHYTHM OFF`, and the rhythm shows `OFF`. Push white: every other step on the grid is now empty.
16. Turn orange right. Expected: the same sound as step 4, now from the grid itself. Turn orange left.
17. Hold Shift and push orange. Expected: `UNDONE`, and the whole scale is back.

**Refusals.**

18. Push white, turn white right twice, turn green right for `DELAY`, then hold Shift and push green. Expected: `DELAY MUTES NOTHING  USE MUTE`.
19. Turn orange right, then hold Shift and push green. Expected: `STOP FIRST`. Turn orange left.

**Chain, Drum and saving.**

20. Make a page B with a different scale and a chain A > B (Shift + white push to the chain view). Set the rhythm to `NO 2` in `DELAY` and play. Expected: both pages play with a gap after each note, and the rhythm carries straight on from A into B.
21. Press the Drum mode key and push white in Pattern+. Expected: Drum has its own rhythm, `OFF`, whatever Synth has.
22. Turn the OP-1 off and on. Expected: Synth's rhythm, rotation and mode are as you left them.
23. Save to a slot, set the rhythm `OFF`, then load the slot. Expected: the rhythm comes back. Loading a slot saved before 0.7.0 gives `OFF`.

## Octave test (0.5.2, Hundekraft 3.3)

1. On the Synth screen, with Pattern+ as the synth sequencer, make a page with a few notes and start HOLD (orange right).
2. Listen to a note you know. Press the octave up arrow once while it plays. Expected: the whole pattern now plays one
   octave higher, from the next note on. The notes on the grid don't change.
3. Press the octave down arrow twice. Expected: one octave lower than where it started.
4. Stop and start again. Expected: it plays at the current octave, not two octaves off. (On 3.3 a Pattern+ older than
   0.5.2 plays synth notes shifted by the octave twice.)
5. Drums: on the Drum screen, the same steps should change nothing: drum pads keep their sounds and pitch.

## Notes per step test (0.5.5)

Not yet tried on the device. In Synth mode, select `patternplus`, with an empty page and nothing playing.

1. Hold Shift and press six different note keys, turning blue left one step after each so they all land on the first column. Expected: six dots stacked on the first column.
2. Turn blue left one step so the cursor is on the first column again. Hold Shift and press a seventh key that isn't on that column yet. Expected: a red dot shows on that key's row in the first column for about a second, then disappears. No dot stays, and the cursor doesn't move.
3. Hold Shift and press one of the six keys already on the column. Expected: that dot is erased, as usual.
4. Hold Shift and press the seventh key from step 2 again. Expected: it's added as a normal dot, since there's room now.
5. Turn orange right. While the playhead is on the first column, hold Shift and press another new key. Expected: a red dot flashes on the first column and nothing is added. Turn orange left.
6. Switch to Drum mode and do steps 1 and 2 with twelve keys, then a thirteenth. Expected: the thirteenth shows the red dot.

## Undo and redo test (0.6.0; settings left out since 0.8.2)

Not yet tried on the device. In Synth mode, select `patternplus`, with an empty page and nothing playing.

1. Hold Shift and press three different note keys. Three dots go on the first three columns.
2. Press Shift + orange push. Expected: `UNDONE`, the third dot goes, and the cursor is back on the third column.
3. Push blue. Expected: `REDONE`, and the third dot is back.
4. Push blue again. Expected: `NOTHING TO REDO`.
5. Turn green right several clicks, so swing reads about 60%. Then turn white left a few clicks to shorten the section, and hold Shift and turn orange right one click to change the direction arrow.
6. Press Shift + orange push. Expected: the third dot goes. The swing, the short section and the direction arrow stay as you set them.
7. Turn green right one click, then push blue. Expected: `REDONE`, the third dot is back, and the swing stays where you turned it. Press Shift + orange push, hold Shift and press a note key, then push blue. Expected: `NOTHING TO REDO`, because a new edit forgets what was undone.
8. Press Shift + green push to make page B, then press Shift + orange push. Expected: B is gone and the page counter reads `/A` again.
9. Make the chain `A > A` in the chain view. Still in the chain view, press Shift + orange push. Expected: `UNDONE` on the bottom line, and the chain is just `A`. Push blue: `A > A` again.
10. Turn orange right to play. Hold Shift and press a new note key. Press Shift + orange push. Expected: nothing is undone; it only makes the grid follow the playing page, as before. Push blue: `STOP FIRST`.
11. Turn orange left. Press Shift + orange push. Expected: the note added while playing goes.
12. **The case that lost work:** make an empty page, copy a page with notes using lift, go to the empty page and paste with drop, add two notes, then press Shift + orange push. Expected: only the last note goes; the pasted notes stay.

## Delete a page test (0.6.3)

Not yet tried on the device. In Drum mode, select `patternplus`, with nothing playing.

1. Make pages A, B, C and D, each with a different beat. Build the chain `A > B > C > B > D`, then come back to the grid.
2. Go to B and press Shift + scissors. Expected: `DELETED B`. The grid shows what was C, now called B, and the page counter reads `/C`.
3. Open the chain view. Expected: `A > B > C`, which plays the old A, C and D.
4. Back in the grid, press Shift + orange push. Expected: `UNDONE`, B is back with its beat, the counter reads `/D`, and the chain is `A > B > C > B > D` again.
5. Push blue. Expected: `REDONE`, and B is gone again.
6. Delete pages until only A is left, then press Shift + scissors once more. Expected: `ONLY PAGE`, and A stays.
7. Turn orange right and press Shift + scissors. Expected: `STOP FIRST`.

## Chain walk and start test (0.6.4)

Not yet tried on the device. In Synth mode, select `patternplus`, with nothing playing.

1. Make pages A, B, C and D, each with a different note on its first step. Build the chain `A > B > B > B > C > C > B > A > A > D`, then come back to the grid on A.
2. Turn blue right slowly through each page's last step. Expected: the grid shows A, B, C, B, A, D, then A again. Each page comes up once per run of repeats.
3. Turn blue left the same way. Expected: the same pages in reverse.
4. Open the chain view, move the underline to the first `C`, and turn orange right. Expected: the box starts on that `C`, and the chain carries on from there: C, C, B, A, A, D, then round to A. Turn orange left.
5. Go back to the grid and turn orange right. Expected: it starts from the first `A`, as before. Turn orange left.
6. In the chain view, move the underline past the last entry, to the empty slot, and turn orange right. Expected: it starts from the first `A`.

## Velocity test (0.6.5)

Not yet tried on the device. Saves from older builds load, with their notes at full velocity; after loading one, check that your old patterns are all still there. In Synth mode, select `patternplus`, with an empty page and nothing playing, and a sound that changes clearly with velocity (Dimension worked for keyvel).

**OP-1 keys, with keyvel.** Install and turn on Hundekraft's keyvel plugin first.

1. Hold Shift and press a note key very softly, then the same key hard, then softly again, so three notes go on the first three steps.
2. Turn orange right. Expected: soft, loud, soft. Turn orange left.
3. Press Shift + orange push to undo the third note, then push blue to redo it. Turn orange right. Expected: still soft, loud, soft.
4. Turn the OP-1 off and on and play it again. Expected: the same.

**OP-1 keys, without keyvel.** Turn keyvel off.

5. Enter two more notes, one soft and one hard. Expected: both play at full velocity, like stock.

**MIDI keyboard.** Plug a MIDI keyboard into the OP-1.

6. Hold the OP-1's Shift and play a note softly on the MIDI keyboard, then another hard. Expected: two notes go on the grid, at the cursor, and play back soft and loud. If nothing goes on the grid, try notes in the middle of the MIDI keyboard: only the 24 notes the OP-1's keyboard covers can be entered.

## Review fixes test

Not yet tried on the device. These cover fixes from a code review. Each step says what an older build did, so you can tell the fix from the fault.

**Swing on a 3-step section.** In Synth mode, select `patternplus`, with one page, no chain and nothing playing.

1. Hold Shift and press a note key three times, so the first three columns each have a dot. Turn white left until the bright part of the grid covers only those three columns. Turn green right until it reads `66%`.
2. Turn orange right. Expected: the steps go long, short, long, short without a break, so each time round the long step lands on a different one of the three notes. It never stumbles or doubles up where the section repeats. Older builds played long, short, long and then long again at the repeat.
3. If you have the tape's metronome clicking, let it run for a minute. Expected: the pattern stays lined up with the click. Older builds drifted late. Skip this if the metronome is a bother to set up.
4. Turn orange left. Hold Shift and turn white right one step, so the section starts on the second column. Add a dot to any empty column inside it with Shift + note key. Turn orange right. Expected: the first step you hear is the long one. Older builds started with the short one.
5. Turn orange left. Hold Shift and turn orange until the arrow points left. Turn orange right. Expected: again the first step is the long one.

**Leaving a mode with HOLD on.** Put a dot on every column of a Synth page, and set green back to `50%`.

6. Turn orange right. While it plays, press the Drum key, wait about a second, then press the Synth key. Expected: nothing rings on while you're in Drum, and the pattern sounds a note the moment you're back, with no gap. Older builds were silent for up to one step after coming back.

**A chain made while a page loops.** Make pages A and B with different notes and no chain. Go to A.

7. Turn orange right so A loops. Press Shift + white push for the chain view. Turn green to A and push green, then turn green to B and push green. Expected: no green box on either letter until A reaches the end of its bar. Then the box sits on `A` and A plays once more, then the box moves to `B`. Older builds boxed `A` straight away and went to B first.
8. Turn orange left. Press Shift + white push twice to get back to the grid.

**The paste question belongs to its page.** Still stopped, with the chain `A > B` from step 7.

9. On A, press lift, then press drop. The question screen shows `PASTE OVER A?`.
10. Turn blue right, press left and right, and press lift. Expected: nothing happens and the question stays. Push orange: the grid comes back on A with `CANCELLED`, A unchanged.

**Undo goes back one edit at a time.** (0.6.0 changed this: older builds undid only cut and paste.)

11. Go to A with Shift + blue push and press scissors: `CUT A`.
12. Press Shift + green push to go to B. Hold Shift and press a note key B doesn't have yet, and remember which column it went on.
13. Press Shift + orange push. Expected: `UNDONE`, and the grid shows B without the note from step 12.
14. Press Shift + orange push again. Expected: the grid shows A with its notes back.

**Loading straight after opening the saved view.** You need a named slot from the Saving test.

15. Press Shift + white push twice to reach `SAVED`, then at once push green on the named slot and push green again to confirm. Expected: `LOADED`, every time you try it. Older builds sometimes cleared the question and loaded nothing.

**Starting from a computer, optional.** Skip this unless the OP-1 is connected to a computer or sequencer that sends it start and stop.

16. With the chain `A > B` and nothing playing, go to B. Press play on the computer. Expected: the grid stays on B. Older builds jumped to A.

## Chain cursor and one-page test (0.5.0; orange push since 0.6.1)

In Synth mode, select `patternplus`, with nothing playing.

1. Make pages A, B, C and D. Put a different note on the first step of each. Give B a section of 4 steps with the white encoder.
2. Build the chain `A > B > A > C` in the chain view, then come back to the grid on A.
3. Turn blue right slowly. After A's last step the grid shows B with the cursor on its first step. After B's 4th step it shows A again, then C, then A once more. Turning left goes back through the same pages in reverse.
4. Go to D with Shift + green push. Turn blue right past its last step. The cursor goes back to D's first step, because D isn't in the chain.
5. Go back to A. Push orange: `PAGE` shows under the page letter. Turn blue right past A's last step. The cursor goes back to A's first step. Push orange again and `PAGE` goes away.
6. Turn orange right. The chain plays A, B, A, C. While A is playing, push orange. A repeats. Push orange again partway through A: A finishes, then B plays. No notes should keep ringing.
7. Turn orange left to stop. Go to C, push orange, and turn orange right. C repeats. Push orange: C finishes, then A plays, then the chain carries on as usual.
8. Press Help on the Pattern+ screen. Expected: whatever the core shows for Help, as on other sequencers. Nothing about Pattern+ changes.
9. Remove every chain entry, go back to the grid and push orange. Expected: `NO CHAIN`.

## Live edit test

Not yet tried on the device. In Synth mode, select `patternplus`, with one page, no chain and a few notes on it.

1. Turn orange right. The white playhead moves across the grid.
2. Press left, then turn blue. Nothing happens.
3. Hold Shift and press right once. A second, pale blue line appears one step right of where the playhead was, and stays there while the playhead keeps moving. Does the pattern keep playing in time?
4. Let go of Shift. Press left and right, and turn blue. The pale blue line moves; the playhead isn't affected.
5. Hold Shift and press a note key. A dot appears at the pale blue line, not at the playhead, and the line moves on one step. You hear it next time the playhead passes.
6. Hold Shift and turn blue left two steps. The line passes back over the dot and erases it.
7. Press Shift + orange push. The pale blue line goes away. Hold Shift and press a note key: the dot lands at the playhead again.
8. Do step 3 again, then turn orange left and right. The pale blue line is gone and the cursor is back on the playhead.
9. On stock Pattern, do steps 1 to 6. Tell me anything that differs, and how stock leaves live edit.
10. Build the chain `A > B` and play it. While A plays, hold Shift and press right. `FREE` shows, the grid stays on A while B plays, and the pale blue line is still free when A comes round. Shift + orange push follows the chain again.

## Saving test

**Automatic**

1. Enter some notes on a page, make a second page, and build a short chain.
2. Turn the OP-1 off and on, then select `patternplus`. Your pages and chain are back, on the page you were on, and nothing is playing. Waiting a few seconds before powering off gives the background save time to finish. Tell me if a quick power off loses anything.
3. Do the same in Drum mode. Synth and Drum keep separate work.

**Collections**

4. Press Shift + white push twice to reach `SAVED`. The top line reads `NEW`, and unused slots read `-`.
5. Turn blue to slot 1, push white, enter a name, and push orange to finish. Expected: the grid comes back with `SAVED` under it. Go back to the saved view: the name is in green.
6. Turn blue to `NEW` and push green. The screen changes to a question: `START NEW?` in large letters, a green `YES` and an orange `NO` at the bottom. Push orange: the saved view comes back with `CANCELLED`, and your work is untouched. Push green twice: the empty grid comes back with `NEW` under it.
7. Enter different notes. Back in `SAVED`, turn blue to slot 2 and save it under another name.
8. Turn blue to slot 1, push green, and read the question: `LOAD SLOT 1?` with slot 1's name under it. Push green. Expected: the grid comes back with `LOADED`, showing slot 1's work. Do the same for slot 2.
9. Turn the OP-1 off and on. Both names are still there, and each loads correctly.
10. Start a save, then press a mode key instead of finishing the name. Nothing changes.
11. Load a slot while a pattern plays. It stops with no stuck notes.
12. Turn blue to slot 1 and push white. Expected: `OVERWRITE SLOT 1?` fills the screen, with slot 1's name under it. Push orange: `CANCELLED`, and no name entry opens. Push white, then green: name entry opens with slot 1's name. Finish with orange: `SAVED`.
13. Push white on slot 1 again, and while the question shows, press the Synth key, then come back to `patternplus`. Expected: no question; slot 1 is unchanged.
14. Push white on an unused slot. Expected: name entry opens straight away, with no question.
15. Save slot 3 under the same name as slot 1. Expected: both slots show that name; loading each brings back its own work.

**Backup (0.6.7)**

16. Turn blue to an unused slot, save it as `FIRST` with a few notes, then press Shift + green push on it. Expected: `NO BACKUP`.
17. Change the notes, push white on that slot, push green, and save it as `SECOND`. Then press Shift + green push on it. Expected: `RESTORE SLOT n?` fills the screen with `FIRST` under it. Push green: `RESTORED`, and the slot reads `FIRST`, no longer green.
18. Push green to load it. Expected: the first notes.
19. Press Shift + green push again and say yes. Expected: the slot reads `SECOND` again, and loading it brings the changed notes.
20. Turn the OP-1 off and on, and do step 19 once more. Expected: it still swaps.

## Cut, copy and paste test

In Drum mode, select `patternplus`, with nothing playing. The message line is under the grid.

1. Make pages A, B, C and D with Shift + green push. Give each a different beat, and give D a shorter section and a different swing.
2. Build the chain `A > B > C > D > C > B > A` in the chain view, then come back to the grid.
3. On D, press scissors. `CUT D` shows and D's grid is empty. Open the chain view: every D is red, and the chain is otherwise unchanged. Come back to the grid.
4. Go to B with Shift + blue push and press drop. The question screen shows `PASTE OVER B?` and stays. Push orange: `CANCELLED`, and B is unchanged.
5. Press drop again and push green: `PASTED ON B`. B now has D's old beat, section and swing. C is unchanged.
6. Go to D and press drop. It pastes straight away, with no question, because D was blank. The chain view's Ds are no longer red.
7. Press Shift + orange push three times: `UNDONE` each time. D is blank again, then B's own beat is back, then D's beat is back.
8. Push blue: `REDONE`, and D is blank again. Press Shift + orange push: D's beat is back.
9. On C, press lift: `COPIED C`. Press Shift + drop: `PASTED ON NEW E`, and you're on E with C's beat. Press Shift + orange push: E is gone, and the page counter reads `/D` again.
10. Start the pattern and press lift: `STOP FIRST`. Stop it.
11. Switch to Synth mode and press drop: `NOTHING COPIED`. Synth and Drum each have their own clipboard and undo.
12. Back in Drum mode, cut a page that's in the chain and play the chain. That page plays a bar of silence.

## Chain test

Note what happens if a step doesn't match. On a fresh start, in Synth or Drum mode, select `patternplus`.

**Build `A > B > B > C > D`**

1. Make four pages with different notes. On A, hold Shift and press a key or two. Press Shift + green push for B and add different notes. Do the same for C and D.
2. Press Shift + white push. The screen shows `CHAIN`, an underlined letter, and `NO CHAIN  PAGE LOOPS`.
3. Turn green left until the letter is A, then press green. `A` appears and the underline moves on.
4. Turn green right to B and press green twice. Turn green to C and press green. Turn green to D and press green. The chain reads `A > B > B > C > D`. Is everything readable and in the right place? A mirror screenshot helps most.

**Play it**

5. Turn orange right. HOLD lights and a green box sits on `A`, then moves along the chain and back to the start. Do you hear both Bs in full, in order? Does the box stop on each B separately?
6. Press Shift + white push while it plays. The grid appears and shows each page as it plays, with the playhead, and the letter at lower right changes. Does the timing stay steady through the switch? Switch back and forth a few times.

**Editing while playing**

7. In the grid, press Shift + blue push or Shift + green push to go to a page. `FREE` appears under the letter and the grid stays put while the music moves on. When that page isn't playing, turn blue and add a note with Shift + key: it goes at the cursor.
8. Press Shift + orange push. `FREE` goes away and the grid goes back to the playing page. Tell me whether this behavior feels right, and whether `FREE` is clear enough.
9. Back in the chain view, turn blue to the first `B`, then turn green to change it to D. The change is heard next time around. Press white to remove it. Removing the entry that's playing lets it finish, then the next one plays.
10. Turn orange left to stop, then right to start. Playback starts from the first entry.

**Nothing gets stuck**

11. No note should keep ringing after each of these while the chain plays:
    1. Turn HOLD off.
    2. Press the sequencer on/off key, then press it again. Where does it carry on from?
    3. Switch between Synth and Drum. The other mode has its own pages and chain.
    4. Pick another sequencer in the selector.
12. Remove every entry from the chain. The current page should just loop, as before.

**Erasing with Shift + note**

13. Stopped: hold Shift and press a key, turn blue left one step, then hold Shift and press the same key. The dot disappears and the cursor stays on that column.
14. Hold Shift and press two different keys on one column, turning blue left one step between them. Turn blue left one step and erase one of them. The other stays.
15. Turn orange right. While it plays, hold Shift and press a key: a dot appears at the playhead. When the playhead comes back to that column, press the same key again with Shift. The dot disappears. Does this feel right?

**Also new in this build**

16. Drums use stock's pitch. Notes now last the whole step and play at stock's velocity. On a synth with a long sound, compare a pattern against stock Pattern by ear: does anything sound different?

## Grid and pages test

These steps passed on the earlier build.

**Look**

1. Select `patternplus` in the sequencer selector. The screen looks like stock Pattern, with a large `A/A` below the direction arrow.
2. Compare it with stock Pattern. Is anything out of place, or a wrong color or size? A mirror screenshot of the Pattern+ screen would help most.
3. Is the page letter easy to read, and does it stay clear of everything else?

**Same as stock**

4. Press a note key without Shift. The note sounds, the left arrow moves, and nothing starts playing.
5. Hold Shift and press four different keys. Each adds a dot and the cursor moves on. Do the keys sound while you enter them, as they do on stock?
6. Turn orange right. HOLD lights, the playhead moves, and you hear your notes. Compare with stock Pattern by ear, and tell me if any of these differ:
   1. Tempo: the time one step takes.
   2. Note length: how long each note rings.
   3. Loudness.
7. While it plays, try swing, rotate, length, moved section and all three directions. Each should match stock.
8. Turn green all the way both ways. It stops at 20% and 80%, matching stock.
9. Press tape Stop. The pattern keeps playing, as on stock. Turn orange left: it stops.

**Transposing**

The TE guide (section 7.6, "Play and hold a sequence") says to switch to Synth, Drum, Tape or Mixer mode and press a key to transpose, and that the C key plays the original pitch. It doesn't say which C, and the keyboard has two.

10. Select stock Pattern and enter one note: hold Shift and press the lower C (the left one). Press the Synth key to leave the Pattern screen, then hold the lower C. Is the pitch the same as when you entered it, or an octave off?
11. Without leaving the Synth screen, hold the upper C (the right one). Same pitch, or an octave off? Whichever C matched is stock's original-pitch key.
12. Repeat steps 10 and 11 on Pattern+. Pattern+ should use the same C as stock.
13. Select stock Pattern and enter a note. On the Synth screen, press the right arrow key once to shift the keyboard up an octave, then hold the C from step 10 or 11. Does the sequence play an octave higher? Repeat on Pattern+.

**Pages**

14. With notes on A, press Shift + green push. The label reads `B/B` and the grid is blank.
15. Enter different notes on B, then press Shift + blue push. The label reads `A/B` and A's notes are intact.
16. Press Shift + blue push again on A. It stays on A.
17. Press Shift + green push to return to B. No new page appears.
18. Keep pressing Shift + green push until `H/H`, then once more. `FULL` shows briefly and nothing else changes.
19. Set a different length or swing on two pages, then switch between them. Each keeps its own settings.
20. Play A with HOLD on and press Shift + green push. The grid shows B at once and the sound moves to B when A finishes its loop. Try playing and switching a few times, and tell me whether this feels right.

**Nothing gets stuck**

21. No note should keep ringing after each of these while playing:
   1. Turn HOLD off.
   2. Press the sequencer on/off key. Press it again: does playback carry on from where you'd expect?
   3. Switch between Synth and Drum.
   4. Pick another sequencer in the selector.

**Drum mode**

22. In Drum mode, select `patternplus`, enter notes and play them. It should keep separate pages from Synth mode. Does the grid behave like stock's Drum grid?
23. On stock, how many notes will one column take? Try adding them on Pattern+ too.
