#!/usr/bin/env python3
"""Put files on a blank 1.44 MB floppy image:  make_floppy.py out.vfd FILE...   (8.3 names, root directory)

Hyper-V (.vfd), QEMU and DOSBox-X can all attach the result, e.g. make_floppy.py hvbios.vfd ../vxd/hvbios.386"""
import struct, sys
from pathlib import Path

SECTORS, SPF, ROOT = 2880, 9, 224
DATA = (1 + 2 * SPF) * 512 + ROOT * 32
STAMP = struct.pack("<HH", 0, (1992 - 1980) << 9 | 4 << 5 | 6)      # 6 April 1992


def entry(name, attr, first, size):
    base, _, ext = name.partition(".")
    if name not in (".", "..") and not (0 < len(base) <= 8 and len(ext) <= 3):
        sys.exit(f"{name}: needs an 8.3 name")
    raw = name.ljust(11) if name in (".", "..") else base.ljust(8) + ext.ljust(3)
    return raw.encode("ascii") + bytes([attr]) + bytes(10) + STAMP + struct.pack("<HI", first, size)


def floppy(files):
    """files: {'DIR/NAME.EXT': bytes}. Returns the image."""
    vol = bytearray(SECTORS * 512)
    vol[:62] = (b"\xEB\x3C\x90" + b"HVBIOS  "
                + struct.pack("<HBHBHHBHHHII", 512, 1, 1, 2, ROOT, SECTORS, 0xF0, SPF, 18, 2, 0, 0)
                + struct.pack("<BBBI", 0, 0, 0x29, 0x19920406) + b"NO NAME    FAT12   ")
    vol[62:66] = b"\xCD\x18\xEB\xFE"        # not bootable: INT 18h, then stop
    vol[510:512] = b"\x55\xAA"
    fat = [0xFF0, 0xFFF]

    def allocate(size):
        first, n = len(fat), (size + 511) // 512
        if first + n > (len(vol) - DATA) // 512 + 2:
            sys.exit("floppy full")
        fat.extend([first + k + 1 for k in range(n - 1)] + [0xFFF] * (n > 0))
        return first if n else 0

    def write(first, data):
        vol[DATA + (first - 2) * 512:DATA + (first - 2) * 512 + len(data)] = data

    tree = {}
    for path, data in files.items():
        *dirs, leaf = path.upper().split("/")
        node = tree
        for d in dirs:
            node = node.setdefault(d, {})
        node[leaf] = data

    def directory(node, me=None, parent=0):
        out = b"" if me is None else entry(".", 0x10, me, 0) + entry("..", 0x10, parent, 0)
        for name, item in node.items():
            if isinstance(item, dict):
                first = allocate((len(item) + 2) * 32)
                write(first, directory(item, first, me or 0))
                out += entry(name, 0x10, first, 0)
            else:
                first = allocate(len(item))
                if item:
                    write(first, item)
                out += entry(name, 0x20, first, len(item))
        return out

    root = directory(tree)
    if len(root) > ROOT * 32:
        sys.exit("too many files in the root directory")
    vol[(1 + 2 * SPF) * 512:(1 + 2 * SPF) * 512 + len(root)] = root
    packed = bytearray(SPF * 512)
    for i, v in enumerate(fat):
        o = i * 3 // 2
        pair = packed[o] | packed[o + 1] << 8
        pair |= v << 4 if i & 1 else v
        packed[o], packed[o + 1] = pair & 0xFF, pair >> 8
    for k in range(2):
        vol[(1 + k * SPF) * 512:(1 + (k + 1) * SPF) * 512] = packed
    return bytes(vol)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    Path(sys.argv[1]).write_bytes(floppy({Path(n).name: Path(n).read_bytes() for n in sys.argv[2:]}))
    print(f"{sys.argv[1]}: {len(sys.argv) - 2} file(s)")
