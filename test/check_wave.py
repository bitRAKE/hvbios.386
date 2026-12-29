"""Verify native waveOut test evidence using only Python's standard library."""

import argparse
import re
import struct
from pathlib import Path


def checksum(pcm):
    total = 0
    for byte in pcm:
        total = (((total << 5) | (total >> 27)) + byte) & 0xFFFFFFFF
    return total


def capture(data):
    frames = []
    while data:
        magic, tag, length, rate, bits, digest = struct.unpack_from("<4s5I", data)
        assert magic == b"HVA1" and 0 < length <= 32768
        pcm = data[24 : 24 + length]
        assert len(pcm) == length and checksum(pcm) == digest
        frames.append((tag, length, rate, bits, digest))
        data = data[24 + length :]
    return frames


def host(log):
    assert "ACCEPT VM matched" in log and "Malformed" not in log
    pattern = (
        r"Clip ([0-9A-F]+)\nBytes (\d+)\nHz (\d+)\nBits (\d+)\nChecksum ([0-9A-F]+)\n"
        r"Playback ms \d+\nPosition before completion \(bytes\) \d+\nwaveOut completion 0\n"
    )
    rows = re.findall(pattern, log)
    assert len(rows) == log.count("Clip ")
    return [(int(tag, 16), int(n), int(hz), int(bits), int(d, 16)) for tag, n, hz, bits, d in rows]


def verify(data, frames, stress):
    prefix, opened, done, closed, bad, error, ticks, position = struct.unpack("<7s4BHHI", data)
    assert prefix == (b"PASS 1S" if stress else b"PASS 2S"), data
    assert (opened, done, closed, bad, error) == (1, 3, 1, 0, 0)
    assert position == (102400 if stress else 28672)
    print(f"Final pass: {position} bytes, {ticks} guest ms, OPEN, 3 DONE (including reset), CLOSE")
    # Known test vectors for tone.inc and its 16-bit conversion.
    expected = [
        (24576, 11025, 8, 0x515638D4),
        (4096, 11025, 8, 0x28AB1C6B),
        (24576, 22050, 16, 0x90C48350),
        (4096, 22050, 16, 0x486241A8),
    ]
    if stress:
        tone = bytes(
            128 if not 2048 <= i % 12288 < 6144 else 116 + min(i % 48, 48 - i % 48) for i in range(49152)
        )
        expected = [
            (len(t), 11025, 8, checksum(t))
            for t in (tone[:32768], tone[32768:], tone[:32768], tone[32768:], tone[2048:6144])
        ]
    for i, (tag, n, hz, bits, d) in enumerate(frames, 1):
        assert tag == 0x31000000 + i
        print(f"{tag:08X} {n:6} bytes {hz:5} Hz {bits:2} bits {d:08X}")
    actual = [r[1:] for r in frames]
    assert any(actual[i : i + len(expected)] == expected for i in range(len(actual))), actual


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Assertions required")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("guest", type=Path, help="WAVETEST.LOG from HWWTEST")
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--host", type=Path, help="HV31HOST stdout from the test boot")
    src.add_argument("--qemu", type=Path, help="QEMU debugcon byte stream")
    parser.add_argument("--stress", action="store_true")
    args = parser.parse_args()
    items = host(args.host.read_text(encoding="ascii")) if args.host else capture(args.qemu.read_bytes())
    verify(args.guest.read_bytes(), items, args.stress)
