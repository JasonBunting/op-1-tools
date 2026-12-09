# Sleipnir

Shortcuts for the OP-1, named for Odin's eight-legged horse, the quickest way between worlds. A small AutoHotkey: hold **Shift** and a hold key, then tap a key, and a setting changes. The shortcuts
are lines in a text file, which you edit on the OP-1 itself (the clock screen's T2 page) or on a computer.

1. **The file:** in disk mode the OP-1's disk has a `plugins/sleipnir` folder with three files:
   1. `shortcuts.txt`, your shortcuts, one per line:
      ```
      SHIFT + MIC + T1 = keyvel.on toggle
      SHIFT + MIC + T2 = keyvel.curve next
      SHIFT + STOP + 1 = keyvel.curve HARD
      ```
      Actions: `toggle`, `on`, `off` for an on / off setting; `next`, `prev` or a choice's name for a choice; `next`,
      `prev` (a step) or a number for a number. `#` starts a note. The first run writes a starter file with
      `SHIFT + MIC + T1 = keyvel.on toggle` and the rules.
   2. `available.txt`: every setting a shortcut can change (every plugin's settings page), with its choices. Written
      each time the OP-1 starts.
   3. `errors.txt`: only when a line couldn't be used, naming the line and why.
2. **Leaving disk mode** reads the file again; a toast says how many shortcuts there are, or how many lines failed.
3. **Keys:** T1 to T4, 1 to 8, MIC, COM, SEQ, REC, PLAY, STOP, LIFT, DROP, SCISSORS, LEFT, RIGHT, HELP, TEMPO, SYNTH,
   DRUM, TAPE, MIXER, and the encoder pushes BLUE, GREEN, WHITE, ORANGE. Shift + a hold key still does its own job when no key is
   tapped while it's held (0.3.3): Sleipnir passes it on as you let go of the hold key, so it acts on release, not
   on press. On its own, without Shift, a hold key works as usual. A tapped key with no shortcut passes through.
4. **Needs our custom core** (not published; ask in an issue), 3.3.2-vp15 or later (vp8 added these; vp10 fixed the
   disk folder when disk mode was started with Shift held; vp11 takes folder names up to 15 characters, and
   the old name `shortcuts` had 9: before it the folder was refused): `op1_setting_change` (tells the plugin at once, as its settings page
   does), `op1_setting_info` (the list), `op1_disk_folder` (the folder on the disk) and, since 0.3.1 and vp15,
   `op1_renamed`: a line naming a plugin that was renamed since (`mouth.voice`, Mouth being Bragi now) works on the
   new plugin's setting, so old lines keep working. An older core won't load the plugin.
5. **The editor page** (0.3.0): Shift + Help for the clock screen, then T2. Every setting from `available.txt` is a
   row. Blue turns the row, green the action (TOGGLE / ON / OFF, NEXT / PREV / a choice); push white, then hold Shift,
   hold a key and tap a key to set that chord; push orange to clear it. A chord another shortcut has asks first (white
   replaces, orange keeps). Each change rewrites `shortcuts.txt` at once: the old line goes, the new one is added at the
   end, and comments and other lines stay. The page claims `page:t2`, so it replaces the core's demo there.

Status: 0.3.3 (Shift + a hold key keeps its own job; 0.3.2: page title SLEIPNIR SHORTCUTS; 0.3.1: lines follow renamed plugins; 0.3.0: the editor page; renamed from Shortcuts: remove the old Shortcuts plugin first, and its
`shortcuts.txt` moves to the new folder on the first start), awaiting the device test on vp15 or later. See the [manual](manual/manual.html).

| Path | What |
| --- | --- |
| [manual/manual.html](manual/manual.html) | The manual. |
| `plugin/` | The plugin (C): files, actions and the T2 page in `sleipnir.c`, the file's lines in `sh_map.c`, chords in `sh_chord.c`, the editor's recorder and file edits in `sh_edit.c`. |
| `plugin/test/host_test.c` | Host test of the chords, the file, the list and the editor's edits. |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | The device test. |

## The disk folder

The OP-1 clears anything it doesn't know from the disk's top level, so the files live on its flash
(`/yaffs2/user/disk/sleipnir/`). Our core copies them to `plugins/sleipnir` when disk mode starts and copies new
or changed `.txt` files (8 KB at most) back when it ends; a file deleted on the computer is deleted from the OP-1 too,
but deleting the whole folder changes nothing. Any plugin can have such a folder (`op1_disk_folder`, core
`kennel/kn_diskdir.c`).

## Build and install

Set up the build once as described in [Build](../README.md#build) in the main README, then `tools/build.sh shortcuts`
and install `build/sleipnir.knl` from the workshop's **Your plugins**.

Host test, in WSL:

```bash
gcc -Wall -I sleipnir/plugin sleipnir/plugin/test/host_test.c sleipnir/plugin/sh_chord.c sleipnir/plugin/sh_map.c sleipnir/plugin/sh_edit.c -o /tmp/sh_test && /tmp/sh_test
```

## License

GPL-3.0-or-later with the OP-1 firmware permission; see [LICENSE](plugin/LICENSE) and [NOTICE](plugin/NOTICE).
