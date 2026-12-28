"""Check the 200 samples written by DOSPROBE > MOUSE.BIN.
For the corner assertions, send (0,0) and the opposite corner, then press,
drag and release the primary button during the eleven-second test.
"""
import argparse
import struct
from pathlib import Path

record = struct.Struct("<6H")


def check(data, corners):
    if len(data) != 200 * record.size:
        raise ValueError("expected 200 mouse samples")
    samples = list(record.iter_unpack(data))
    positions = {(x, y) for _, _, x, y, _, _ in samples}
    if any(x > 639 or y > 199 for x, y in positions):
        raise ValueError("coordinates outside default range")
    if corners and not {(0, 0), (639, 199)} <= positions:
        raise ValueError("missing a corner")
    if any(b & ~7 for _, b, *_ in samples):
        raise ValueError("invalid button state")
    if not any(b & 1 for _, b, *_ in samples) or samples[-1][1] & 1:
        raise ValueError("expected a primary button press followed by release")
    if corners and len({(x, y) for _, b, x, y, *_ in samples if b & 1}) < 2:
        raise ValueError("expected a drag")
    callbacks, mask = samples[-1][-2:]
    if callbacks < 3 or mask & 7 != 7:
        raise ValueError("missing motion, press or release callback")
    print(f"PASS. {len(samples)} samples, {len(positions)} positions, {callbacks} callbacks, mask {mask:#x}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("samples", type=Path)
    parser.add_argument("--corners", action="store_true")
    args = parser.parse_args()
    check(args.samples.read_bytes(), args.corners)
