# Boundless

A sequencer type for Hundekraft 3.3.2: one long grid per mode that scrolls right as you go, instead of pages and
chains. It is built from [Pattern+](../patternplus/README.md) and plays the same way, and the screen is only the grid.

Status: proof of concept, 0.3.1 (renamed from Scroll; carries on from it since 0.2.2); 0.1.0 played well on the device. Named for stock Endless, and
because stock Pattern has bounds. It may become a mode of Pattern+ later.

1. **The grid:** 1,024 steps (64 bars of 16), up to 2,048 notes per mode. Bar numbers sit under the grid; a white
   line marks where playback loops: the end of the last bar with notes.
2. **Velocity:** each note keeps the velocity it was entered with (keyvel or a MIDI keyboard). A note is drawn
   brighter the harder it was played. Full-velocity notes take no room in a save. Green push turns on velocity
   mode, where green sets the velocity of new notes, of highlighted notes, or of one note picked with its key.
3. **Undo and redo** of every note, erase, paste and velocity change.
4. **Saving:** the work follows every change, as Pattern+'s does. Orange push opens the SAVED screen: eight named
   slots per mode, each with a backup of what it held before, as Pattern+'s.
5. **Copy, cut and paste:** highlight with Shift + left / right, then lift, scissors, drop (over) or Shift + drop (insert). With nothing highlighted, lift and scissors take every bar.

## Cursor and playhead

These are two different things; keep them apart.

1. **The cursor** exists only while the Boundless screen is up and being used: it is where you edit, and where HOLD
   (orange) starts playing. Stopping HOLD leaves the cursor where playback was; stop twice sends it to the first step.
2. **The playhead** is what plays. A note key held on any other screen (Synth, Drum, T2, T3, T4, and so on) plays the
   grid from its first step, transposed to that key, for as long as it is held, as stock Pattern does. Every new
   press starts at the first step again. This playback never reads or moves the cursor, or changes anything else the Boundless screen shows.

| Path | What |
| --- | --- |
| `plugin/` | The plugin (C): screen and input in `boundless.c`, grid and playback in `sc_player.c`, saving in `sc_store.c`. |
| `plugin/test/host_test.c` | Host test of editing, undo, playback and saving. |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | The controls and the device tests. |

## Build and install

Set up the build once as described in [Build](../README.md#build) in the main README. Then, from the repository root:

1. Build it:
   ```bash
   tools/build.sh boundless
   ```
2. Install `build/boundless.knl` from the Hundekraft workshop's **Your plugins**, as for Pattern+.
3. Pick it as the sequencer type on the OP-1, where it shows as `BOUNDLESS`.

### Coming from Scroll

Boundless carries on from Scroll (with our core 3.3.2-vp15 or later; `plugin.json` says `"upgrades_from": "scroll"`).
The first time the OP-1 starts with Boundless installed, it copies Scroll's grids (synth and drum) and its save slots
to Boundless, once; Scroll's own data is left as it was. Sounds that had Scroll as their sequencer get Boundless.
Remove Scroll's plugin file: while both are installed, those sounds keep Scroll.

Host test, in WSL:

```bash
gcc -Wall -I boundless/plugin boundless/plugin/test/host_test.c boundless/plugin/sc_player.c boundless/plugin/sc_store.c -o /tmp/sc_test && /tmp/sc_test
```

## License

GPL-3.0-or-later with the OP-1 firmware permission, as Pattern+; see [LICENSE](plugin/LICENSE) and
[NOTICE](plugin/NOTICE).
