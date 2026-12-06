# Scroll (working name)

A sequencer type for Hundekraft 3.3.2: one long grid per mode that scrolls right as you go, instead of pages and
chains. It is built from [Pattern+](../patternplus/README.md) and plays the same way, and the screen is only the grid.

Status: proof of concept, 0.2.0; 0.1.0 played well on the device.

1. **The grid:** 1,024 steps (64 bars of 16), up to 2,048 notes per mode. Bar numbers sit under the grid; a white
   line marks where playback loops: the end of the last bar with notes.
2. **Velocity:** each note keeps the velocity it was entered with (keyvel or a MIDI keyboard). A note is drawn
   brighter the harder it was played. Full-velocity notes take no room in a save.
3. **Undo and redo** of every note and erase.
4. **Saving:** the work follows every change, as Pattern+'s does. Orange push opens the SAVED screen: eight named
   slots per mode, each with a backup of what it held before, as Pattern+'s.
5. **Copy, cut and paste:** highlight with Shift + left / right, then lift, scissors, drop (over) or Shift + drop (insert). With nothing highlighted, lift and scissors take every bar.

| Path | What |
| --- | --- |
| `plugin/` | The plugin (C): screen and input in `scroll.c`, grid and playback in `sc_player.c`, saving in `sc_store.c`. |
| `plugin/test/host_test.c` | Host test of editing, undo, playback and saving. |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | The controls and the device tests. |

## Build and install

Set up the build once as described in [Build](../README.md#build) in the main README. Then, from the repository root:

1. Build it:
   ```bash
   tools/build.sh scroll
   ```
2. Install `build/scroll.knl` from the Hundekraft workshop's **Your plugins**, as for Pattern+.
3. Pick it as the sequencer type on the OP-1, where it shows as `SCROLL`.

Host test, in WSL:

```bash
gcc -Wall -I scroll/plugin scroll/plugin/test/host_test.c scroll/plugin/sc_player.c scroll/plugin/sc_store.c -o /tmp/sc_test && /tmp/sc_test
```

## License

GPL-3.0-or-later with the OP-1 firmware permission, as Pattern+; see [LICENSE](plugin/LICENSE) and
[NOTICE](plugin/NOTICE).
