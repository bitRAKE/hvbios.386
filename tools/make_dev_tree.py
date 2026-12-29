#!/usr/bin/env python3
"""Stage C:\\DEV in an empty directory for a DOS 6.22 / Windows 3.1 VM.

Usage: make_dev_tree.py WINDOWS_SOURCE FASMG_ROOT EMPTY_DESTINATION
Requires Windows and the Windows build of fasmg. Supply your own source media.
"""

import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

if len(sys.argv) != 4:
    sys.exit(__doc__)
tree, fg, dest = [Path(n).resolve() for n in sys.argv[1:]]
repo = Path(__file__).resolve().parents[1]
dest.mkdir(parents=True, exist_ok=True)
if any(dest.iterdir()):
    sys.exit("Use an empty staging directory")


def put(name, data):
    path = dest / name
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        raise ValueError(name)
    path.write_bytes(data)


def dos(data):
    return data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def write(name, s):
    put(name, dos(s.strip().encode("ascii") + b"\n"))


for src, folder in [
    ("dev/tools", "TOOLS"),
    ("dev/inc", "INC"),
    ("dev/lib", "LIB"),
    ("core/inc", "WININC"),
    ("build/tools", "BUILD/TOOLS"),
    ("win386d/tools", "WIN386/TOOLS"),
    ("win386d/include", "WIN386/INCLUDE"),
    ("win386d/dosinc", "WIN386/DOSINC"),
    ("win386d/lib", "WIN386/LIB"),
]:
    shutil.copytree(tree / src, dest / folder)
for f in (
    "sdk/commdlg/commdlg.h",
    "sdk/commdlg/cderr.h",
    "sdk/ole/client/ole.h",
    "core/debug/toolhelp/toolhelp.h",
):
    put("WININC/" + Path(f).name, (tree / f).read_bytes())
for src in (
    "dev/include/*.inc",
    "dev/hello/*.asm",
    "dev/tour/*.asm",
    "dev/sysinfo/*.asm",
    "dev/api.tsv",
    "dev/DDK.md",
    "test/dosprobe.asm",
    "test/ddk16.asm",
    "test/ddkvxd.asm",
    "vxd/include/*.inc",
    "vxd/hyperv/*.inc",
    "vxd/dos/*.inc",
    "vxd/hvbios.asm",
    "vxd/hyperv.asm",
    "vxd/hvdos.asm",
    "vxd/hvinfo.asm",
    "vxd/hvwin.asm",
    "vxd/hvoff.asm",
):
    for path in repo.glob(src):
        name = path.relative_to(repo).as_posix().removeprefix("dev/")
        put(name, dos(path.read_bytes()))
put("LICENSE.TXT", dos((repo / "LICENSE").read_bytes()))
build = (repo / "dev/build.bat").read_text().replace(r"C:\FASMG", r"C:\DEV\FASMG")
for n, ext in [("HVWIN", "DRV"), ("HVOFF", "COM")]:
    if (dest / "vxd" / (n + ".asm")).exists():
        build += rf"C:\DEV\FASMG\FASMG VXD\{n}.ASM {n}.{ext}" + "\n"
write("BUILD.BAT", build.replace("SET INCLUDE=", "SET LIB=\nSET INCLUDE="))
inc = fg / "packages/x86/include"
for path in [
    *(inc / "cpu").glob("*.inc"),
    *(inc / "macro" / n for n in ("@@.inc", "struct.inc", "proc32.inc")),
    fg / "packages/utility/xcalm.inc",
]:
    put("FASMG/" + path.relative_to(fg / "packages").as_posix(), path.read_bytes())
core = fg / "core"
# Preserve a byte-exact source archive alongside the editable 8.3 copy.
needed = [
    *(core / "source").glob("*.inc"),
    *(core / "source/dos").glob("*.*"),
    core / "source/libc/struct.inc",
    core / "examples/x86/include/80386.inc",
    core / "examples/x86/include/format/mz.inc",
    core / "license.txt",
    *(core / "docs").glob("*.txt"),
]
rename = {f.name: f.stem[:8] + f.suffix for f in needed if len(f.stem) > 8}
assert len(set(rename.values())) == len(rename)
with zipfile.ZipFile(dest / "FASMG/SOURCE.ZIP", "w", zipfile.ZIP_DEFLATED) as z:
    for path in sorted(
        set(needed)
        | {f for f in (core / "source").rglob("*") if f.suffix in (".asm", ".inc")}
    ):
        z.write(path, path.relative_to(core))
for path in needed:
    data = path.read_bytes()
    if path.suffix in (".asm", ".inc"):
        for old, new in rename.items():
            data = data.replace(old.encode(), new.encode())
    put(
        "FASMG/"
        + (path.relative_to(core).parent / rename.get(path.name, path.name)).as_posix(),
        dos(data),
    )
write("FASMG/NAMES.TXT", "\n".join(a + " -> " + b for a, b in rename.items()))
write(
    "FASMG/REBUILD.BAT",
    r"""
@ECHO OFF
C:
CD \DEV\FASMG
FASMG.EXE SOURCE\DOS\FASMG.ASM NEW.EXE
IF ERRORLEVEL 1 GOTO BAD
FC /B FASMG.EXE NEW.EXE
GOTO END
:BAD
ECHO Assembly failed
:END
""",
)
write(
    "ENV.BAT",
    r"""
@ECHO OFF
C:
CD \DEV
PATH C:\DOS;C:\WINDOWS;C:\WINDOWS\SYSTEM;C:\;C:\DEV\FASMG;C:\DEV\TOOLS
SET INCLUDE=C:\DEV\WININC;C:\DEV\INC
SET LIB=C:\DEV\LIB
""",
)
write(
    "README.TXT",
    r"""
Windows 3.1 development under MS-DOS 6.22

From an MS-DOS Prompt inside Windows in 386 enhanced mode
  C:\DEV\ENV.BAT            set up this prompt for the Microsoft tools and fasmg
  C:\DEV\BUILD.BAT          build HELLO, TOUR, SYSINFO and the Hyper-V samples
  C:\DEV\FASMG\REBUILD.BAT  assemble fasmg as NEW.EXE and compare with FC /B

BUILD switches INCLUDE to the fasmg headers. Run ENV again before using CL.
The DOS fasmg binary needs a 32-bit DPMI host. Windows /3 provides one.
Builds stay under C:\DEV. They do not install drivers or edit system files.

TOOLS, INC, LIB      Source disc DEV tools, C headers and libraries
WININC               Windows system and selected SDK headers
WIN386               386 tools, includes and libraries
BUILD\TOOLS          Alternate debug and retail build tools
FASMG                DOS assembler, toolkit, docs and license
FASMG\SOURCE\DOS     Editable DOS sources with 8.3 include names
FASMG\SOURCE.ZIP     Original source names and self-host dependencies
FASMG\NAMES.TXT      Filename mapping for DOS
INCLUDE              Win16 fasmg headers. Start with win16.inc or winall.inc
DDK.MD               Display, multimedia and VxD guide. DDK16 and DDKVXD are build probes only.
API.TSV              Tab-separated Win16 import names and prototype index
HELLO, TOUR, SYSINFO Windows sample programs
VXD, TEST            Hyper-V and DOS sources

Keep the Microsoft tools and headers with your licensed source installation.
""",
)
exe = fg / "core/fasmg.exe"
subprocess.run(
    [exe, core / "source/dos/fasmg.asm", dest / "FASMG/FASMG.EXE"], check=True
)
for path in dest.rglob("*"):
    if not re.fullmatch(r"[\w@$~-]{1,8}(\.[\w@$~-]{1,3})?", path.name):
        raise ValueError(path)
print("Staged", sum(f.is_file() for f in dest.rglob("*")), "files")
