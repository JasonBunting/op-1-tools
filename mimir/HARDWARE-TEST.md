# Mimir: device test (0.1.0)

Not yet tried on the device. Mimir only reads the flash and writes into its own folder, but it is new code: first
back up what disk mode shows (the `tape`, `album`, `synth` and `drum` folders) to the computer as usual.

Needs core 3.3.2-vp15 or later. Remove dbcopy in the workshop's **Your plugins** first: it takes about 55 KB of the
plugins' shared memory at every boot, which is what left the MIDI sequencer without memory. Then install
`mimir.knl` and let the OP-1 restart.

**The backup**

1. After the restart, wait for the screens. Expected: a toast `MIMIR: BACKING UP`. Touch nothing (a knob turn starts
   a save while the databases are being copied).
2. Wait. Expected: a toast `MIMIR: DONE 13 MB`, or about that. Note how many seconds it took, and whether sound or
   the screen stuttered meanwhile.
3. Pick the sequencer that showed "midi seq: not enough memory" with dbcopy 0.4.0, and play a few notes with it.
   Expected: it works, and no memory message.

**On the computer**

4. Enter disk mode. Note whether it takes noticeably longer than usual. Open the OP-1's disk. Expected:
   `plugins/mimir/` holding `backup.tar`, `manifest.txt` and `files.txt`, and no `failed.txt`.
5. Copy the `mimir` folder to the computer, then run, in WSL or any Python 3:
   ```bash
   python3 mimir/verify.py path/to/mimir
   ```
   Expected: `... files (... bytes) and ... folders in backup.tar.`, the list of what was left out (the tape images,
   `kn_undo`, Mimir's own folder), and `backup.tar is whole and matches the manifest.` Send me its output.
6. Open `backup.tar` (7-Zip, or `tar -tf backup.tar`). Expected: folders starting `yaffs2/user/`,
   `yaffs2/plugins/`, `yaffs2/mod/`, and `yaffs2/content/op1_factory.db`, with `yaffs2/user/op1.db` among them.
7. Eject the disk on the computer without changing anything, and leave disk mode. Then turn the OP-1 off and on.
   Expected: no Mimir toast (the backup is kept).

**A new backup**

8. In disk mode, delete `backup.tar` from `plugins/mimir/`. Eject, leave disk mode. Expected: the OP-1 restarts,
   then `MIMIR: BACKING UP` and `MIMIR: DONE ...` as in steps 1 and 2.

**Disk mode before it finishes**

9. Delete `backup.tar` again as in step 8. When `MIMIR: BACKING UP` shows after the restart, enter disk mode at once.
   Expected: a toast `MIMIR: FAILED, SEE FAILED.TXT`; on the disk, `plugins/mimir/` holds `failed.txt` saying disk
   mode started before it finished, and no `backup.tar` or `manifest.txt`.
10. Eject, leave disk mode, turn the OP-1 off and on. Expected: a full backup, as in steps 1 and 2, and no
    `failed.txt` in disk mode afterwards.

**Clearing it**

11. In disk mode, make an empty file named `clear.tar` in `plugins/mimir/` (on Windows: a new text document, renamed
    to `clear.tar` with the extension shown). Eject, leave disk mode. Expected: the OP-1 restarts and shows
    `MIMIR: BACKUP CLEARED`.
12. Enter disk mode. Expected: `plugins/mimir/` holds only `clear.tar`. Delete `clear.tar` there to have Mimir take a
    backup again at the next boot, or leave it and remove Mimir in **Your plugins**.
