"""Assemble the driver probes and check the on-disk NE and LE tables."""

import argparse
import os
import re
import subprocess
from pathlib import Path
from struct import pack, unpack_from
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def word(data, pos):
    return unpack_from("<H", data, pos)[0]


def dword(data, pos):
    return unpack_from("<I", data, pos)[0]


def exports(data):
    ne = dword(data, 60)
    assert data[ne : ne + 2] == b"NE"
    pos = ne + word(data, ne + 0x26)
    names = {}
    while data[pos]:
        length = data[pos]
        name = data[pos + 1 : pos + 1 + length].decode("ascii")
        pos += 1 + length
        number = word(data, pos)
        pos += 2
        assert number not in names
        names[number] = name
    del names[0]  # module
    assert len(names) == word(data, ne + 0x30)
    pos = ne + word(data, ne + 4)
    end = pos + word(data, ne + 6)
    ordinal = 1
    entries = {}
    while data[pos]:
        count, kind = data[pos : pos + 2]
        pos += 2
        if not kind:
            ordinal += count
            continue
        assert kind == 0xFF
        for _ in range(count):
            assert data[pos : pos + 4] == b"\x01\xcd\x3f\x01"
            entries[ordinal] = word(data, pos + 4)
            ordinal += 1
            pos += 6
    assert pos + 1 == end and names.keys() == entries.keys()
    return names, entries


def pages(data):
    le = dword(data, 60)
    assert data[le : le + 2] == b"LE"
    return data[dword(data, le + 0x80) :]


def all_calls(kit):
    # Second pass over raw headers, independent of the generated include.
    # Device numbers in VMM.INC, plus the two multimedia OEM assignments.
    devices = {
        "vmm": 1,
        "vpicd": 3,
        "vdmad": 4,
        "vtd": 5,
        "v86mmgr": 6,
        "pageswap": 7,
        "vdd": 10,
        "vsd": 11,
        "vmd": 12,
        "vkd": 13,
        "vcd": 14,
        "blockdev": 16,
        "ebios": 18,
        "vnetbios": 20,
        "dosmgr": 21,
        "shell": 23,
        "vmpoll": 24,
        "dosnet": 26,
        "vdd2": 28,
        "int13": 32,
        "pagefile": 33,
        "vsbd": 0x445,
        "vadlibd": 0x446,
    }
    code = [
        "include 'cpu/p5.inc'",
        "include 'include/vxd.inc'",
        "include 'vxd31.inc'",
        "vxd 'ALLCALLS',0,1,control",
        "control:",
    ]
    expected = bytearray()
    for device, number in devices.items():
        path = kit / ("MULTIMED/INC" if number > 255 else "386/INCLUDE") / (device.upper() + ".INC")
        raw = path.read_text(encoding="latin1")
        names = re.findall(r"^\s*" + device + r"_Service\s+(\w+)", raw, re.MULTILINE | re.IGNORECASE)
        assert names and (device != "vmm" or len(names) == 242)
        for index, name in enumerate(names):
            code.append("DDKcall " + name)
            expected.extend(pack("<BBHH", 0xCD, 0x20, index, number))
    assert len(expected) == 416 * 6
    return "\n".join(code) + "\n", expected


def check_layouts(assemble):
    # Sizes and offsets emitted as words by MASM 5.10B and 16-bit Microsoft C.
    rows = (ROOT / "test/ddk_abi.tsv").read_text(encoding="ascii").splitlines()[1:]
    assert len(rows) == 408
    assert {row.split()[0] for row in rows} == {"gdi", "mm", "vxd"}
    for family in ("gdi", "mm", "vxd"):
        checks = [
            f"assert {symbol} = {value}"
            for row in rows
            for group, symbol, value in [row.split("\t")]
            if group == family
        ]
        if family == "vxd":
            head = "include 'cpu/p5.inc'\ninclude 'include/vxd.inc'\ninclude 'vxd31.inc'\n"
            body = "vxd 'CHECK',0,1,start\nstart: ret\n"
        else:
            head = "include 'win16.inc'\n"
            head += (
                "include 'display.inc'\n"
                if family == "gdi"
                else "include 'mmsystem.inc'\ninclude 'mmddk.inc'\n"
            )
            body = "library 'CHECK'\nentry CODE:start\nsegment CODE code preload\nstart: retf\nsegment DATA data preload\ndb 0\n"
        result = assemble(head + "\n".join(checks) + "\n" + body)
        if family == "mm":
            assert b"MMSYSTEM" not in result
    print("408 reference sizes and offsets passed in three standalone builds")


def check(assemble, kit):
    check_layouts(assemble)
    ne = assemble(ROOT / "test/ddk16.asm")
    names, offsets = exports(ne)
    assert names == {
        1: "BITBLT",
        5: "ENABLE",
        101: "INQUIRE",
        500: "USERREPAINTDISABLE",
        501: "WODMESSAGE",
    }
    assert offsets == {1: 4, 5: 9, 101: 23, 500: 28, 501: 31}
    assert b"\x08MMSYSTEM\x0eDRIVERCALLBACK" in ne and b"STACKENTER" not in ne
    prefix = (
        "include 'win16.inc'\nlibrary 'LARGE'\nentry CODE:start\nsegment CODE code preload\nstart: retf\n"
    )
    end = "\nsegment DATA data preload\ndb 0\n"
    many = "".join(f"exportat {i},start,fn{i}\n" for i in range(1, 258))
    names, offsets = exports(assemble(prefix + many + "exportat 65535,start,last" + end))
    assert len(names) == 258 and names[256] == "FN256" and names[65535] == "LAST"
    for invalid in (0, 1, 2, 65536):
        assemble(prefix + f"exportat 2,start\nexportat {invalid},start,bad" + end, reject=True)
    print("NE names, offsets, sparse and consecutive bundles, invalid ordinals and imports passed")

    data = pages(assemble(ROOT / "test/ddkvxd.asm"))
    assert word(data, 4) == 0x30A and data[12:20] == b"DDKVXD  " and dword(data, 24) == 56
    assert data[56:58] == b"\xf8\xc3"
    expected = bytes.fromhex(
        "cd2001000100 cd20f1000100 cd2001000300 cd2000000400 "
        "cd200d000a00 cd2001004504 cd2005004604 6a01 6a10 cd204f000100 83c408 c3"
    )
    assert data[58 : 58 + len(expected)] == expected
    print("LE descriptor, register services and C argument order/cleanup passed")
    code, expected = all_calls(kit)
    actual = pages(assemble(code))
    assert actual[56 : 56 + len(expected)] == expected
    print("All 416 dynamic link encodings across 23 DDK service tables passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fasmg", type=Path, help="fasmg checkout root")
    parser.add_argument("kit", type=Path, help="Windows 3.1 DDK root")
    args = parser.parse_args()
    fg = args.fasmg.resolve()
    includes = [fg / "packages/x86/include", ROOT / "dev/include", ROOT / "vxd"]
    env = dict(os.environ, INCLUDE=os.pathsep.join(map(str, includes)))
    with TemporaryDirectory() as tmp:

        def assemble(source, reject=False):
            if isinstance(source, str):
                path = Path(tmp) / "probe.asm"
                path.write_text(source, encoding="ascii")
                source = path
            output = Path(tmp) / "probe.bin"
            result = subprocess.run(
                [fg / "core/fasmg.exe", source, output],
                cwd=ROOT,
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            log = result.stdout + result.stderr
            if reject:
                assert result.returncode and "export ordinals must increase" in log, log
            else:
                assert result.returncode == 0, log
                return output.read_bytes()

        check(assemble, args.kit.resolve())


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Assertions required, remove -O")
    main()
