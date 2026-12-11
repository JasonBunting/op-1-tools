# Mimir

A backup plugin for Hundekraft 3.3.2: it copies what disk mode can't reach (the databases, the sounds' own files and
every plugin's files) into one tar file that disk mode hands to the computer. It was written for moving an OP-1 from
Hundekraft to Fenrir, after [dbcopy](../research/dbcopy/plugin/dbcopy.c), the probe that showed it could be done.
Named for the Norse god whose well held what was remembered.

Status: prototype, 0.1.0, not yet tried on the device. It needs our custom core (3.3.2-vp15 or later, for
`op1_disk_folder`). It only reads: putting a backup back on the OP-1 is not written yet.

| Path | What |
| --- | --- |
| `plugin/` | The plugin (C): the OP-1 side in `mimir.c`, the walk, tar writer and manifest in `mm_core.c`. |
| `plugin/test/host_test.c` | Host test of the walk, the tar, the CRCs and the manifest over a made-up flash. |
| `verify.py` | Checks a backup on the computer: whole, and every file as it was on the OP-1. |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | The device tests. |

## What it does

The first boot with Mimir installed, once the screens are up, it writes three files into its folder on the flash,
`/yaffs2/user/disk/mimir/`. The next time you enter disk mode they are on the USB disk in `plugins/mimir/`:

1. `backup.tar`: the files, in a plain tar that any computer opens. Paths inside are the OP-1's, without the leading
   `/`, such as `yaffs2/user/op1.db`.
2. `manifest.txt`: one line per file and folder, with its size and CRC-32, and a line for everything left out and
   why. Its last line records the size and CRC-32 of `backup.tar` itself, so a copy can be checked.
3. `files.txt`: every name under `/yaffs2` with its size, as dbcopy 0.4.0 wrote it.

A toast says `MIMIR: BACKING UP` when it starts and `MIMIR: DONE 12 MB` (the size of what it copied) when it ends.
The copy runs a little on every pass of the OP-1's main loop, so the OP-1 keeps working meanwhile.

**What goes in:** everything under `/yaffs2/user` (`op1.db` and `tape.db` with their journals, the sound slots and
saved presets in `user/audio`, each extra tape's `tape.db`, plugin-owned files and folders, other plugins' disk
folders), `/yaffs2/plugins` (the installed `.knl` files), `/yaffs2/opus` and `/yaffs2/mod`, and reference copies of
`/yaffs2/content/op1_factory.db` and `kerntable.db` (factory files: a restore leaves them alone).

**What stays out:** the tape images (`tape_c.raw`, 384 MB each; disk mode's `tape` folder gives the current tape's
tracks, so back those up there first), `user/kn_undo` (undo history of tape edits), Mimir's own folder,
`lost+found`, and any single file over 64 MB. On the OP-1 this was tried against (the 2026-12-10 dbcopy list),
that leaves about 12.5 MB, 10.7 MB of it sounds.

**One backup, kept.** Later boots leave the backup alone, so a backup taken before a firmware change is still there
after it. To take a new one, delete `backup.tar` from `plugins/mimir/` on the computer, eject, and leave disk mode:
the OP-1 restarts and takes a new backup. That deletion, and an empty `clear.tar` (below), are the only things that
come back from the computer; other files added or changed in the folder are ignored. A backup that didn't finish (power off, or disk mode entered first) is
taken again at the next boot.

**Check it on the computer** (Python 3, nothing to install):

```bash
python3 mimir/verify.py path/to/plugins/mimir
```

It reports the files and folders in the backup, lists what was left out, and exits with status 1 if `backup.tar` is
not whole or any file differs from what the OP-1 read.

## What it costs

1. **Memory:** about 10 KB, all in the plugin's own static memory (an 8 KB copy buffer, the walk, the manifest line),
   which the plugin arena counts when the core sizes it at boot. It takes nothing from the shared slack with
   `op1_alloc`. dbcopy 0.4.0 took about 55 KB from that slack, and the MIDI sequencer then failed with "not enough
   memory" (decision B8 in Fenrir's `docs/decisions.md`).
2. **Flash:** the backup itself (about 12.5 MB here) stays on the flash until you remove it, and each disk mode
   visit writes it into the USB disk's image, `tape_c.raw`, which is sparse: that space stays in use after disk mode
   ends. Mimir refuses to start unless the flash has room for twice the backup plus 8 MB, and then writes
   `failed.txt` saying how much it needed and how much was free.
3. **Time:** entering disk mode takes longer while the backup is in the folder, since the whole of it is copied to
   the USB disk each time.

**When you no longer need the backup:** in disk mode, put an empty file named `clear.tar` in `plugins/mimir/`, eject
and leave disk mode. At the next boot Mimir deletes the backup from the flash (toast `MIMIR: BACKUP CLEARED`) and
takes no new one while `clear.tar` is there. Then remove Mimir in the workshop's **Your plugins**. Removing the
plugin first would leave the backup on the flash with nothing that can delete it.

## Limits

1. The databases are copied while the OP-1 runs. A save during the copy (turning a knob starts one) can leave a copy
   of `op1.db` that doesn't match its journal. Touch nothing until the `DONE` toast. A file whose size changed while
   it was copied is marked in the manifest.
2. Names: a path longer than 255 characters, or too long for a tar header (a name part over 100 characters), is left
   out and listed in the manifest.
3. No restore yet: see the open question in Fenrir's `docs/migration-from-hundekraft.md`.

## Build

Set up the build once as described in [Build](../README.md#build) in the main README. Then, from the repository root:

```bash
tools/build.sh mimir
```

Install `build/mimir.knl` from the Hundekraft workshop's **Your plugins**.

Host test, in WSL (the second line checks the test's backup the way `verify.py` checks a real one):

```bash
gcc -Wall -Wextra -I mimir/plugin mimir/plugin/test/host_test.c mimir/plugin/mm_core.c -o /tmp/mm_test && /tmp/mm_test /tmp/mm_out
python3 mimir/verify.py /tmp/mm_out.tar /tmp/mm_out.txt
```

## License

GPL-3.0-or-later with the OP-1 firmware permission, as the other plugins; see [LICENSE](plugin/LICENSE) and
[NOTICE](plugin/NOTICE). `verify.py` is under the same terms.
