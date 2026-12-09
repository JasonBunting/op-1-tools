#!/usr/bin/env python3
"""Add plugin.json "upgrades_from" to a packed .knl: extension tag 8, the plugin this one replaces (our core vp15+,
kennel/kn_upgrade.c: the old plugin's settings, patterns and folders are copied once, and its saved sounds load as this
one). The stock packer doesn't know the field, so tools/pack-plugin.sh calls this after packing.

  python3 tools/knl_upgrades_from.py FILE.knl OLDNAME

The extension table is the file's last part (pack.py places it last): the entry goes before its terminator and the
header's size and CRC (zlib CRC-32 of the whole file, its own 4 bytes as zero) are updated. A file that already carries the
entry is left alone when the name matches, refused when it differs. Older cores skip tag 8."""
import re
import struct
import sys
import zlib

TAG = 8
O_SIZE, O_CRC, O_EXT = 8, 12, 140                     # header fields: file size (from the header), CRC, extension table


def header_offset(data):
    if data[:4] == b'KNPL':
        return 0
    end = data.find(b'\0')                       # a file that starts with its screen SVG: header after its NUL, aligned
    if end < 0:
        raise SystemExit('not a kennel plugin')
    off = (end + 1 + 3) & ~3
    if data[off:off + 4] != b'KNPL':
        raise SystemExit('not a kennel plugin (magic)')
    return off


def main(path, old):
    if not re.fullmatch(r'[a-z0-9]{1,15}', old):
        raise SystemExit(f'upgrades_from "{old}": 1-15 of a-z and 0-9')
    data = bytearray(open(path, 'rb').read())
    h = header_offset(data)
    eo = struct.unpack_from('<I', data, h + O_EXT)[0]
    if not eo:
        raise SystemExit(f'{path}: no extension table (needs author or version in plugin.json)')
    o = eo
    while True:
        tag, n = struct.unpack_from('<HH', data, o)
        if tag == 0:
            break
        if tag == TAG:
            have = bytes(data[o + 4:o + 4 + n]).rstrip(b'\0').decode('ascii')
            if have != old:
                raise SystemExit(f'{path}: already upgrades from "{have}", not "{old}"')
            return
        o += 4 + ((n + 3) & ~3)
    if o + 4 != len(data):
        raise SystemExit(f'{path}: the extension table is not the last part; not changed')
    val = old.encode('ascii') + b'\0'
    entry = struct.pack('<HH', TAG, len(val)) + val + bytes(-len(val) % 4)
    data[o:o] = entry
    size = struct.unpack_from('<I', data, h + O_SIZE)[0]
    if size != len(data) - len(entry):                # the whole file, its SVG prefix included
        raise SystemExit(f'{path}: header size {size} does not match the file; not changed')
    struct.pack_into('<I', data, h + O_SIZE, size + len(entry))
    struct.pack_into('<I', data, h + O_CRC, 0)
    struct.pack_into('<I', data, h + O_CRC, zlib.crc32(bytes(data)) & 0xFFFFFFFF)
    open(path, 'wb').write(data)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2])
