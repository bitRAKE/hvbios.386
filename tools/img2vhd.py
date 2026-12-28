#!/usr/bin/env python3
"""Turn a raw hard disk image (QEMU, DOSBox-X, 86Box) into a fixed VHD:  img2vhd.py in.img out.vhd

Hyper-V's BIOS ignores the geometry written in a VHD. It works out heads and sectors from the disk size. DOS boots
through CHS calls, so an image partitioned with another geometry does not boot; this script checks and says so."""
import struct, sys, time, uuid
from pathlib import Path


def geometry(sectors):
    """Heads and sectors per track, from the CHS calculation in Microsoft's VHD specification."""
    if sectors >= 65535 * 16 * 63:
        return 16, 255
    cth = sectors // 17
    heads = max(4, (cth + 1023) // 1024)
    if cth < heads * 1024 and heads <= 16:
        return heads, 17
    return (16, 31) if sectors // 31 < 16 * 1024 else (16, 63)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    raw = Path(sys.argv[1]).read_bytes()
    if len(raw) % 512 or raw[510:512] != b"\x55\xAA":
        sys.exit("not a raw, partitioned hard disk image")
    sectors = len(raw) // 512
    want = geometry(sectors)
    for i in range(4):
        kind, start = raw[446 + 16 * i + 4], struct.unpack_from("<I", raw, 446 + 16 * i + 8)[0]
        if kind in (1, 4, 6, 0xE):
            spt, heads = struct.unpack_from("<HH", raw, start * 512 + 24)
            if (heads, spt) != want:
                sys.exit(f"partition {i + 1} was made for {heads} heads, {spt} sectors; Hyper-V will present {want[0]} heads, "
                         f"{want[1]} sectors.\nInstall DOS on a new disk inside Hyper-V and copy the files over instead.")
    heads, spt = want
    foot = bytearray(512)
    struct.pack_into(">8sIIQI4sI4sQQHBBII16sB", foot, 0, b"conectix", 2, 0x10000, 0xFFFFFFFFFFFFFFFF,
                     int(time.time()) - 946684800, b"i2v ", 0x10000, b"Wi2k", len(raw), len(raw),
                     min(65535, sectors // (heads * spt)), heads, spt, 2, 0, uuid.uuid4().bytes, 0)
    struct.pack_into(">I", foot, 64, ~sum(foot) & 0xFFFFFFFF)
    Path(sys.argv[2]).write_bytes(raw + foot)
    print(f"{sys.argv[2]}: {len(raw)} bytes, {heads} heads, {spt} sectors per track")


if __name__ == "__main__":
    main()
