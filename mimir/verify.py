#!/usr/bin/env python3
"""Check a Mimir backup copied off the OP-1: backup.tar against manifest.txt.

    python3 verify.py PLUGINS_MIMIR_FOLDER          (the folder holding backup.tar and manifest.txt)
    python3 verify.py backup.tar manifest.txt

It checks that the backup finished, that backup.tar has the size and CRC-32 the OP-1 recorded (so the copy to the
computer is whole), and that every file in it has the size and CRC-32 of the file it was read from. It changes
nothing. Exit status 0 when all of that holds.
Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later (see plugin/LICENSE and plugin/NOTICE).
"""
import os
import re
import sys
import tarfile
import zlib


def crc_of(f, size):
    crc = 0
    while size:
        b = f.read(min(size, 1 << 16))
        if not b:
            break
        crc = zlib.crc32(b, crc)
        size -= len(b)
    return crc & 0xFFFFFFFF


def main(argv):
    if len(argv) == 2 and os.path.isdir(argv[1]):
        tar_path, man_path = os.path.join(argv[1], "backup.tar"), os.path.join(argv[1], "manifest.txt")
    elif len(argv) == 3:
        tar_path, man_path = argv[1], argv[2]
    else:
        print(__doc__)
        return 2
    problems, notes = [], []
    files, dirs = {}, set()
    done = None
    with open(man_path, encoding="utf-8", errors="replace") as m:
        for line in m:
            line = line.rstrip("\n")
            k = re.match(r"# complete: backup\.tar (\d+) bytes, crc32 ([0-9a-f]{8})$", line)
            if k:
                done = (int(k.group(1)), int(k.group(2), 16))
                continue
            if not line or line.startswith("#"):
                continue
            part = line.split("\t")
            kind, size, crc, path = part[:4]
            why = part[4] if len(part) > 4 else ""
            if kind == "file":
                files[path.lstrip("/")] = (int(size), int(crc, 16), why)
                if why:
                    notes.append(f"{path}: {why}")
            elif kind == "dir":
                dirs.add(path.strip("/"))
            elif kind in ("skip", "note"):
                notes.append(f"{kind} {path}: {why}")
    if not done:
        print("The manifest has no closing line: this backup never finished. Take a new one.")
        return 1
    size = os.path.getsize(tar_path)
    with open(tar_path, "rb") as t:
        crc = crc_of(t, size)
    if size != done[0]:
        problems.append(f"backup.tar is {size} bytes; the OP-1 wrote {done[0]}. The copy is not whole.")
    elif crc != done[1]:
        problems.append(f"backup.tar's CRC-32 is {crc:08x}; the OP-1 recorded {done[1]:08x}. The copy is damaged.")
    seen_files, seen_dirs = set(), set()
    try:
        with tarfile.open(tar_path, "r:") as tar:
            for m in tar:
                name = m.name.rstrip("/")
                if m.isdir():
                    seen_dirs.add(name)
                    continue
                if not m.isfile():
                    problems.append(f"{m.name}: not a file or a folder")
                    continue
                seen_files.add(name)
                want = files.get(name)
                if not want:
                    problems.append(f"{name}: in backup.tar but not in the manifest")
                    continue
                f = tar.extractfile(m)
                got = crc_of(f, m.size)
                if m.size != want[0] or got != want[1]:
                    problems.append(f"{name}: {m.size} bytes, CRC-32 {got:08x}; the manifest says {want[0]}, {want[1]:08x}")
    except tarfile.TarError as e:
        problems.append(f"backup.tar can't be read as a tar: {e}")
    for name in sorted(set(files) - seen_files):
        problems.append(f"{name}: in the manifest but not in backup.tar")
    for name in sorted(dirs - seen_dirs):
        problems.append(f"{name}/: in the manifest but not in backup.tar")
    total = sum(v[0] for v in files.values())
    print(f"{len(files)} files ({total:,} bytes) and {len(dirs)} folders in backup.tar.")
    if notes:
        print("Notes from the OP-1 (left out on purpose, or worth a look):")
        for n in notes:
            print("  " + n)
    if problems:
        print("PROBLEMS:")
        for p in problems:
            print("  " + p)
        return 1
    print("backup.tar is whole and matches the manifest.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
