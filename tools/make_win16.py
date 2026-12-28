#!/usr/bin/env python3
"""Generate and verify the Windows 3.10 fasmg interfaces from a local source tree.

Requires DOSBox-X, the DEV/TOOLS compiler from the Windows tree, a matching
installed SYSTEM directory, and fasmg with its x86 packages. Default: verify
the checked-in files. Pass --write to update them after validation.
"""

import argparse
import os
import re
import shutil
import struct
import subprocess
import tempfile
from collections import defaultdict
from pathlib import Path

groups = {
    "core": ["windows", "winnet"],
    "dialog": ["commdlg", "cderr"],
    "shell": ["shellapi"],
    "dde": ["dde", "ddeml"],
    "version": ["ver", "lzexpand"],
    "toolhelp": ["toolhelp"],
    "mm": ["mmsystem"],
    "ole": ["ole"],
    "print": ["print"],
}
loc = {
    "commdlg": "sdk/commdlg",
    "cderr": "sdk/commdlg",
    "ddeml": "dev/inc",
    "ole": "sdk/ole/client",
    "toolhelp": "core/debug/toolhelp",
}


def text(p):
    return p.read_bytes().decode("latin1").replace("\r", "").replace("\x1a", "")


def header(n):
    return root / loc.get(n, "core/inc") / (n + ".h")


def setup():
    for n in [h for names in groups.values() for h in names]:
        shutil.copyfile(header(n), here / (n + ".h"))
    for n in [
        "CL.EXE",
        "CL.ERR",
        "CL.MSG",
        "C1.EXE",
        "C1.ERR",
        "C2.EXE",
        "C2.ERR",
        "C3.EXE",
        "C3.ERR",
    ]:
        if (root / "dev/tools" / n).exists():
            shutil.copyfile(root / "dev/tools" / n, here / n)


def execute(commands):
    conf = here / "verify.conf"
    conf.write_text(
        '[sdl]\noutput=surface\n[dosbox]\nmemsize=32\n[cpu]\ncore=dynamic\ncputype=pentium\ncycles=max\n[dos]\nxms=true\nems=false\nfiles=100\nenvironment size=4096\n[autoexec]\nmount c "'
        + str(here)
        + '"\nc:\nset path=C:\\;Z:\\\nset tmp=c:\\\nset include=C:\\\n'
        + "\n".join(commands)
        + "\nexit\n"
    )
    with open("box.log", "wb") as out:
        subprocess.run(
            [
                dosbox,
                "-silent",
                "-fastlaunch",
                "-nopromptfolder",
                "-nogui",
                "-conf",
                str(conf),
            ],
            env=dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"),
            stdout=out,
            stderr=subprocess.STDOUT,
            timeout=140,
            check=True,
        )


def prefix(g):
    ns = groups[g] if g == "core" else ["windows"] + groups[g]
    return "#define NOWINDOWSX\n#define USECOMM\n#define OEMRESOURCE\n" + "".join(
        '#include "' + n + '.h"\n' for n in ns
    )


def prep():
    """Use the same 16-bit preprocessing environment for declarations and expressions."""
    setup()
    cmd = []
    for g in groups:
        Path(g + ".c").write_text(prefix(g))
        cmd.append(f"cl /nologo /P /AS /Zp {g}.c > {g}.log")

    execute(cmd)


def dump(p):
    """Read Intel OMF records without their trailing checksum."""
    d = p.read_bytes()
    i = 0
    while i < len(d):
        k, n = struct.unpack_from("<BH", d, i)
        yield k, d[i + 3 : i + 2 + n]
        i += n + 3


def block(g):
    # Do not rescan the prerequisite WINDOWS.H for each extension.
    s = text(Path(g + ".i"))
    if g != "core":
        s = s.split('#line 1 "' + groups[g][0] + '.h"')[-1]
    return " ".join(re.sub(r"(?m)^#.*", "", s).split())


def structs(g):
    for m in re.finditer(
        r"typedef struct\s*(\w*)\s*\{((?:[^{}]|\{[^{}]*\})*)\}\s*([^;]+);", block(g)
    ):
        yield m.groups()


def exports(p):
    d = p.read_bytes()
    n = struct.unpack_from("<I", d, 0x3C)[0]

    def w(a):
        return struct.unpack_from("<H", d, a)[0]

    if d[n : n + 2] != b"NE":
        return
    module = ""
    for a in [n + w(n + 0x26), struct.unpack_from("<I", d, n + 44)[0]]:
        if not a:
            continue
        while d[a]:
            x = d[a + 1 : a + 1 + d[a]].decode("latin1")
            a += 1 + d[a]
            ord = w(a)
            a += 2
            if not module:
                module = x
            if ord:
                yield x, module, ord


def expdict(path):
    ex = defaultdict(list)
    for n in [
        "KRNL386.EXE",
        "USER.EXE",
        "GDI.EXE",
        "SHELL.DLL",
        "COMMDLG.DLL",
        "DDEML.DLL",
        "VER.DLL",
        "LZEXPAND.DLL",
        "TOOLHELP.DLL",
        "MMSYSTEM.DLL",
        "OLECLI.DLL",
        "OLESVR.DLL",
        "KEYBOARD.DRV",
        "SYSTEM.DRV",
        "MMSOUND.DRV",
        "COMM.DRV",
    ]:
        for x, m, o in exports(path / n):
            ex[x.upper()].append((m, x, o))
    return ex


def funcs(g):
    s = re.sub(r"\{.*?\}\s*[\w *,]*;", ";", block(g))
    for item in s.split(";"):
        m = re.match(r"\s*(?!typedef\b)(.*?)(\w+)\s*\((.*)\)$", item)
        if m:
            yield m.groups()


def candidates(g):
    # Function-like macros and the C type/calling-convention macros are
    # excluded. The second /P pass resolves conditional definitions.
    vals = {}
    for n in groups[g]:
        s = re.sub(
            r"/\*.*?\*/", "", text(header(n)).replace("\\\n", ""), flags=re.DOTALL
        )
        for name, val in re.findall(
            r"(?m)^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+([^\n]*)", s
        ):
            if (
                not name.startswith("_")
                and re.fullmatch("[A-Z0-9_]+", name)
                or name in ("LPTx", "WF_80x87", "EV_RingTe")
            ) and val.strip():
                vals[name] = val.strip()
    return vals


def expand():
    cmds = []
    for g in groups:
        src = (
            prefix(g)
            + "\n"
            + "".join(
                f"#ifdef {n}\nSDK{i} {n}\n#endif\n" for i, n in enumerate(candidates(g))
            )
        )
        Path("x" + g[:7] + ".c").write_text(src)
        cmds.append(f"cl /nologo /P /AS /Zp x{g[:7]}.c > x{g[:7]}.log")
    execute(cmds)


def constants(g):
    vals = candidates(g)
    names = list(vals)
    matches = re.findall(r"(?m)^SDK(\d+) (.*)$", text(Path("x" + g[:7] + ".i")))
    if not matches:
        raise RuntimeError("No constants for " + g)
    for i, e in matches:
        n = names[int(i)]
        yield n, e.strip(), vals[n]


def records(g):
    # MMTIME is the one structure containing a union of nested records.
    if g == "mm":
        yield "MMTIME", "UINT wType; UNION u;"
    for tag, b, n in structs(g):
        yield n.split(",")[0].strip(), b


def members(b):
    for f in b.strip().split(";"):
        f = f.strip()
        if not f:
            continue
        if ":" in f:
            for name, count in re.findall(r"(\w+)\s*:\s*(\d+)", f):
                yield name, "bits", int(count)
            continue
        ptr = re.search(r"_pascal\s*\*\s*(\w+)\s*\)", f)
        if ptr:
            yield ptr[1], "FARPROC", None
        else:
            m = re.fullmatch(r"(.+?)(\w+)\s*(\[[^\]]+\])?", f)
            if not m:
                raise ValueError(f)
            yield m[2], m[1].strip(), m[3]


def numbers(g):
    for n, e, v in constants(g):
        if not re.search(r"[\d']", e) or '"' in e:
            continue
        # MAKEINTRESOURCE is a segment-zero far pointer. Measure its
        # numeric ID directly to avoid pointer fixups in the OMF table.
        if "void" in e:
            m = re.search(r"(?:MAKEINTATOM|MAKEINTRESOURCE|ID)\(\s*(\w+)\s*\)", v)
            if not m:
                raise ValueError((n, v))
            yield n, m[1]
        else:
            yield n, n
    for enum in re.findall(r"typedef enum\s*\{([^}]*)\}", block(g)):
        for item in enum.split(","):
            if item.strip():
                n = item.split("=")[0].strip()
                yield n, n


def types(g):
    for item in re.findall(r"\btypedef ([^;{}()]*);", block(g)):
        m = re.search(r"(\w+)$", item)
        if (
            m
            and m[1] not in ("WAVECALLBACK", "MIDICALLBACK")
            and not item.startswith("struct ")
        ):
            yield m[1]
    yield from re.findall(r"typedef [^;{}()]*\([^;()]*\*\s*(\w+)\s*\)\s*\(", block(g))
    yield from re.findall(r"typedef enum\s*\{[^}]*\}\s*(\w+)", block(g))
    if g == "core":
        yield "LONG"


# Addressable union views are also checked by the compiler.
views = [
    "ms",
    "sample",
    "cb",
    "smpte.hour",
    "smpte.min",
    "smpte.sec",
    "smpte.frame",
    "smpte.fps",
    "smpte.dummy",
    "midi.songptrpos",
]


def queries(g):
    if g == "mm":
        for view in views:
            yield "MMTIME.u." + view, "(unsigned)&((MMTIME*)0)->u." + view

    yield from numbers(g)
    for n in types(g):
        yield "sizeof." + n, "sizeof(" + n + ")"
    for n, b in records(g):
        yield "sizeof." + n, "sizeof(" + n + ")"
        for a, t, c in members(b):
            if t == "bits":
                continue
            addr = f"(({n}*)0)->{a}"
            yield n + "." + a, "(unsigned)&" + addr
            yield "sizeof." + n + "." + a, "sizeof(" + addr + ")"
            if c:
                yield "width." + n + "." + a, "sizeof(" + addr + "[0])"


def flag_probes():
    """For each C bitfield, initialize just that field to its maximum value."""
    for g in ("core", "dde"):
        for name, b in records(g):
            fields = list(members(b))
            flags = [(i, a, c) for i, (a, t, c) in enumerate(fields) if t == "bits"]
            if not flags:
                continue
            rows = []
            for i, a, c in flags:
                row = ["0"] * len(fields)
                row[i] = str((1 << c) - 1)
                rows.append("{" + ",".join(row) + "}")
            source = prefix(g) + name + " masks[] = {\n" + ",\n".join(rows) + "\n};\n"
            Path(name[:8] + ".c").write_text(source)
            yield g, name, flags


def read_data(name):
    raw = bytearray()
    if not Path(name + ".obj").exists():
        raise RuntimeError(text(Path(name + ".log"))[:400])
    for k, d in dump(Path(name + ".obj")):
        if k == 0xA0:
            assert d[0] == 2 and int.from_bytes(d[1:3], "little") == len(raw)
            raw.extend(d[3:])
        assert k != 0xA2 and (k != 0x9C or not raw), (name, k)
    return raw


def measure():
    # Force the compiler to encode values as contiguous DWORDs in _DATA.
    # Two sentinels and the LEDATA offsets guard against truncation, fixups
    # inside the table or changes in the compiler's object layout.
    chunks = {}
    cmd = []
    for g in groups:
        q = list(queries(g))
        for i in range(0, len(q), 450):
            name = f"q{len(chunks):02}"
            chunks[name] = g, q[i : i + 450]
            source = prefix(g) + "unsigned long table[] = {0x456789ABL,\n"
            source += (
                "".join("(unsigned long)(" + e + "),\n" for k, e in q[i : i + 450])
                + "0x23456789L};\n"
            )
            Path(name + ".c").write_text(source)
            cmd.append(f"cl /nologo /c /AS /Zp {name}.c > {name}.log")
    flags = list(flag_probes())
    for _, n, _ in flags:
        cmd.append(f"cl /nologo /c /AS /Zp {n[:8]}.c > {n[:8]}.log")
    execute(cmd)
    data = {g: {} for g in groups}
    for name, (g, chunk) in chunks.items():
        raw = read_data(name)
        values = struct.unpack("<" + "I" * (len(chunk) + 2), raw)
        assert values[0] == 0x456789AB and values[-1] == 0x23456789
        for (key, _), v in zip(chunk, values[1:-1]):
            data[g][key] = v
    for g, n, fields in flags:
        raw = read_data(n[:8])
        size = data[g]["sizeof." + n]
        assert len(raw) == size * len(fields)
        for i, (_, field, _) in enumerate(fields):
            data[g][n + "_" + field] = int.from_bytes(
                raw[i * size : (i + 1) * size], "little"
            )
    return data


files = {
    "core": "winapi",
    "dialog": "commdlg",
    "shell": "shellapi",
    "dde": "ddeml",
    "version": "ver",
    "toolhelp": "toolhelp",
    "mm": "mmsystem",
    "ole": "ole",
    "print": "print",
}


def fmt(v):
    if v >= 0xFFFF8000:
        return str(v - 0x100000000)
    if v < 10:
        return str(v)
    h = f"{v:X}"
    return ("0" if h[0].isalpha() else "") + h + "h"


def api(g, ex):
    if g == "core":
        for x in ("InitTask", "WaitEvent", "InitApp"):
            yield (
                x,
                ex[x.upper()][0],
                "startup",
                "registers" if x == "InitTask" else "WORD",
            )
    for r, x, a in funcs(g):
        if "typedef" in r or not re.search("_(?:pascal|cdecl)", r):
            continue
        key = "_WSPRINTF" if x == "wsprintf" else x.upper()
        if key not in ex:
            if x not in (
                "DebugOutput",
                "DebugFillBuffer",
                "IsTwoByteCharPrefix",
                "GetWindowsDir",
                "GetSystemDir",
            ) and not x.startswith("Prof"):
                raise ValueError("Missing export: " + x)
            continue
        assert len(ex[key]) == 1
        yield x, ex[key][0], r.strip(), a


def imports(g, ex, table):
    modules = defaultdict(list)
    used = set()
    for x, (mod, sym, ordinal), r, a in api(g, ex):
        if x in used:
            continue
        used.add(x)
        modules[mod].append(x if sym == x.upper() else f"{x}='{sym}'")
        table.append("\t".join([files[g] + ".inc", mod, x, sym, str(ordinal), r, a]))
    out = []
    for m, items in modules.items():
        line = f"import {m},"
        for e in items:
            if len(line) + len(e) > 98:
                out.append(line + "\\")
                line = "\t"
            line += " " + e + ","
        out.extend([line[:-1], ""])
    return out


def create(out, data, ex):
    inc = out / "include"
    inc.mkdir(parents=True, exist_ok=True)
    table = ["Include\tModule\tName\tExport\tOrdinal\tReturn and convention\tArguments"]
    tests = ["include 'winall.inc'", "virtual at 0"]
    seen = {}
    known = set()
    (inc / "winall.inc").write_text(
        "; All Windows 3.1 API families.\n"
        + "".join(f"include '{n}.inc'\n" for n in ["win16"] + list(files.values())[1:]),
        encoding="ascii",
    )
    for g, d in data.items():
        hdr = [
            "; Generated by tools/make_win16.py from "
            + ", ".join(h.upper() + ".H" for h in groups[g])
            + ".",
            "; Include win16.inc first." if g != "core" else "; Included by win16.inc.",
            "",
        ]

        def emit(file, lines, hdr=hdr):
            (inc / (file + ".inc")).write_text(
                "\n".join(hdr + lines).rstrip() + "\n", encoding="ascii"
            )

        lines = []
        for n, e in numbers(g):
            if n in seen:
                assert seen[n] == d[n] and n in data["core"]
                continue
            seen[n] = d[n]
            v = d[n] if n != "CW_USEDEFAULT" else d[n] & 65535
            lines.append(f"{n} = {fmt(v)}")
            tests.append(f"assert ({n} and 0FFFFFFFFh) = {v}")
        for n, e, v in constants(g):
            if '"' in e:
                assert re.fullmatch(r'"[^"]*"', e)
                lines.append(f"define {n} {e}")
        lines.append("")
        if g == "core":
            emit("winconst", lines)
            lines = []
        for t in dict.fromkeys(types(g)):
            key = "sizeof." + t
            lines.append(f"{key} = {d[key]}")
        lines.append("")
        for n, b in records(g):
            size = d["sizeof." + n]
            pos = bits = 0
            flags = []
            lines.append(f"struct {n}, packed")
            tests.extend([f"assert sizeof.{n} = {size}", f"sample_{n} {n}"])
            known.add(n)
            for a, t, c in members(b):
                if t == "bits":
                    if bits == 0:
                        tests.append(f"assert {n}.flags = {pos}")
                        lines.append("\tflags dw ?")
                        pos += 2
                    mask = ((1 << c) - 1) << bits
                    assert d[n + "_" + a] == mask << (8 * (pos - 2))
                    flags.append(f"{n}_{a} = {fmt(mask)}")
                    tests.append(f"assert {n}_{a} = {mask}")
                    bits += c
                    continue
                key = n + "." + a
                # STR is a CPU instruction and callback is a Win16 macro.
                if a in ("str", "CallBack"):
                    a += "_"
                label = n + "." + a
                assert pos == d[key], (key, pos, d[key])
                tests.append(f"assert {label} = {pos}")
                tests.append(f"assert sample_{label} - sample_{n} = {pos}")
                length = d["sizeof." + key]
                width = d["width." + key] if c else length
                pos += length
                if t in known and not c:
                    decl = t
                else:
                    if width not in (1, 2, 4):
                        width = 1
                    unit = {1: "db", 2: "dw", 4: "dd"}[width]
                    count = length // width
                    assert count * width == length
                    decl = unit + (" ?" if count == 1 else f" {count} dup ?")
                lines.append(f"\t{a}\t{decl}\t; {t}" + (c or ""))
            assert bits in (0, 16) and pos == size, (n, size, pos)
            lines.extend(["ends", *flags, ""])
            if n == "MMTIME":
                for view in views:
                    name = "MMTIME.u." + view
                    lines.append(f"{name} = {d[name]}")
                    tests.append(f"assert {name} = {d[name]}")
                lines.append("")
        if g == "core":
            emit("wintypes", lines)
            lines = []
        lines.extend(imports(g, ex, table))
        emit(files[g], lines)
    tests.extend(
        [
            "end virtual",
            "program 'SDKTEST','ABI and linker checks only'",
            "entry CODE:start",
            "segment CODE code preload",
            "start:",
            " mov ax,4C00h",
            " int 21h",
            "segment DATA data preload",
        ]
    )
    tests.extend(" dd " + row.split("\t")[2] for row in table[1:])
    assert len(known) == 169 and len(seen) == 3379 and len(table) == 1006, (
        "unexpected SDK coverage"
    )
    (out / "check.asm").write_text("\n".join(tests) + "\n", encoding="ascii")
    (out / "api.tsv").write_text("\n".join(table) + "\n", encoding="ascii")
    print(len(seen), "numbers,", len(known), "structures,", len(table) - 1, "imports")


def inspect(p):
    # Resolve each import relocation through both NE tables.
    d = p.read_bytes()

    def w(a):
        return struct.unpack_from("<H", d, a)[0]

    ne = struct.unpack_from("<I", d, 60)[0]
    assert d[ne : ne + 2] == b"NE"
    names = ne + w(ne + 42)

    def string(off):
        a = names + off
        return d[a + 1 : a + 1 + d[a]].decode("ascii")

    modules = [string(w(ne + w(ne + 40) + 2 * i)) for i in range(w(ne + 30))]
    calls = []
    for i in range(w(ne + 28)):
        pos, size, flags, _ = struct.unpack_from("<4H", d, ne + w(ne + 34) + 8 * i)
        start = pos << w(ne + 50)

        a = start + size
        if flags & 256:
            for j in range(w(a)):
                kind, tag, offset, mod, target = struct.unpack_from(
                    "<BBHHH", d, a + 2 + 8 * j
                )
                if tag & 3 in (1, 2):
                    mod = modules[mod - 1]
                    if tag & 3 == 2:
                        target = string(target)
                calls.append((i, offset, kind, tag, mod, target))
    return calls


def verify(out, dev, fasmg):
    inc = out / "include"
    for n in ("ne.inc", "win16.inc"):
        shutil.copyfile(dev / "include" / n, inc / n)
    env = dict(
        os.environ,
        INCLUDE=os.pathsep.join([str(fasmg / "packages/x86/include"), str(inc)]),
    )

    def assemble(path):
        dest = path.with_suffix(".exe")
        subprocess.run([fasmg / "core/fasmg.exe", path, dest], env=env, check=True)
        return inspect(dest)

    fixups = assemble(out / "check.asm")
    rows = (out / "api.tsv").read_text().splitlines()[1:]
    expected = [tuple(row.split("\t")[i] for i in (1, 3)) for row in rows]
    assert [(m, t) for _, _, _, _, m, t in fixups] == expected
    assert all(kind == 3 and tag == 2 for _, _, kind, tag, _, _ in fixups)
    print(len(fixups), "NE import targets verified")
    # Extensions must not silently depend on one another. None of their
    # declarations may pull unused imports into the executable.
    for name in list(files.values())[1:] + [None]:
        path = out / "single.asm"
        includes = "include 'win16.inc'\n"
        if name:
            includes += f"include '{name}.inc'\n"
        path.write_text(
            includes
            + "program 'SINGLE','Import check'\nentry CODE:start\nsegment CODE code preload\nstart:\n int 20h\nsegment DATA data preload\n dw 0\n"
        )
        assert not assemble(path), name


def main():
    global root, here, dosbox
    if not __debug__:
        raise RuntimeError("Run Python without -O to enable validation")
    p = argparse.ArgumentParser(description=__doc__)
    for opt in ("source", "system", "dosbox", "fasmg"):
        p.add_argument("--" + opt, required=True, type=Path)
    p.add_argument("--write", action="store_true")
    args = p.parse_args()
    root = args.source.resolve()
    dosbox = args.dosbox.resolve()
    fasmg = args.fasmg.resolve()
    system = args.system.resolve()
    dev = Path(__file__).resolve().parents[1] / "dev"
    original = Path.cwd()
    with tempfile.TemporaryDirectory() as work:
        here = Path(work).resolve()
        try:
            os.chdir(here)
            prep()
            expand()
            out = here / "generated"
            create(out, measure(), expdict(system))
            verify(out, dev, fasmg)
            changed = []
            for path in [out / "api.tsv", *sorted((out / "include").glob("*.inc"))]:
                if path.name in ("ne.inc", "win16.inc"):
                    continue
                target = dev / path.relative_to(out)
                if not target.exists() or text(path) != text(target):
                    changed.append(target.name)
                    if args.write:
                        shutil.copyfile(path, target)
            if changed and not args.write:
                raise SystemExit("Stale files: " + ", ".join(changed))
            print(
                "Updated: " + ", ".join(changed)
                if changed
                else "All generated files match"
            )
        finally:
            os.chdir(original)


if __name__ == "__main__":
    main()
