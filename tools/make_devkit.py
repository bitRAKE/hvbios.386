#!/usr/bin/env python3
"""Make a floppy with fasmg for DOS, its x86 includes and the sources in this repository:

    make_devkit.py FASMG_FOLDER out.vfd

FASMG_FOLDER is a copy of https://github.com/tgrysztar/fasmg. In the VM, run A:\\INSTALL, then C:\\DEV\\BUILD."""
import subprocess, sys, tempfile
from pathlib import Path
from make_floppy import floppy

if len(sys.argv) != 3:
    sys.exit(__doc__)
fasmg, here = Path(sys.argv[1]), Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as t:
    exe = Path(t) / "fasmg.exe"
    subprocess.run([fasmg / "core/fasmg.exe", fasmg / "core/source/dos/fasmg.asm", exe], check=True)
    files = {"FASMG/FASMG.EXE": exe.read_bytes(), "FASMG/LICENSE.TXT": (fasmg / "core/license.txt").read_bytes()}
inc = fasmg / "packages/x86/include"
for p in [*(inc / "cpu").glob("*.inc"), *(inc / "macro").glob("@@.inc")]:        # the CPU files include each other
    files[f"FASMG/INCLUDE/{p.parent.name}/{p.name}".upper()] = p.read_bytes()
for source, target in (("dev/build.bat", ""), ("dev/include/ne.inc", "INCLUDE/"), ("dev/include/win16.inc", "INCLUDE/"),
                       ("dev/hello/hello.asm", "HELLO/"), ("dev/tour/tour.asm", "TOUR/"), ("vxd/hvbios.asm", "VXD/")):
    text = (here / source).read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")      # Notepad needs CR LF
    files[f"DEV/{target}{Path(source).name}".upper()] = text
folders = sorted({"/".join(p.split("/")[:i]).upper() for p in files for i in range(1, p.count("/") + 1)})
bat = ["@ECHO OFF"]
for f in folders:
    f = f.replace("/", "\\")
    bat += [f"MD C:\\{f}"] + ([f"COPY A:\\{f}\\*.* C:\\{f}"] if any(p.upper().rsplit("/", 1)[0] == f.replace("\\", "/") for p in files) else [])
bat += ["ECHO Now run C:\\DEV\\BUILD.BAT in an MS-DOS Prompt under Windows."]
files["INSTALL.BAT"] = "\r\n".join(bat + [""]).encode("ascii")
Path(sys.argv[2]).write_bytes(floppy(files))
print(f"{sys.argv[2]}: {len(files)} files")
