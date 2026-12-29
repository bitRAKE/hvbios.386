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
# Preserve the toolkit's relative paths. STRUCT.INC imports UTILITY/XCALM.INC.
for path in [*(inc / "cpu").glob("*.inc"),
             *(inc / "macro" / n for n in ("@@.inc", "struct.inc", "proc32.inc")),
             fasmg / "packages/utility/xcalm.inc"]:
    files["FASMG/" + path.relative_to(fasmg / "packages").as_posix().upper()] = path.read_bytes()
sources = ["dev/build.bat", "dev/DDK.md", "dev/hello/hello.asm", "dev/tour/tour.asm", "dev/sysinfo/sysinfo.asm", "test/dosprobe.asm",
           "test/ddk16.asm", "test/ddkvxd.asm",
           "vxd/hvbios.asm", "vxd/hyperv.asm", "vxd/hvdos.asm", "vxd/hvinfo.asm"]
for folder in ("dev/include", "vxd/include", "vxd/hyperv", "vxd/dos"):
    sources.extend(sorted(p.relative_to(here).as_posix() for p in (here / folder).glob("*.inc")))
for source in sources:
    name = source if source.startswith("dev/") else "dev/" + source
    text = (here / source).read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    files[name.upper()] = text
folders = sorted({"/".join(p.split("/")[:i]).upper() for p in files for i in range(1, p.count("/") + 1)})
bat = ["@ECHO OFF"]
for f in folders:
    f = f.replace("/", "\\")
    bat += [f"MD C:\\{f}"] + ([f"COPY A:\\{f}\\*.* C:\\{f}"] if any(p.upper().rsplit("/", 1)[0] == f.replace("\\", "/") for p in files) else [])
bat += ["ECHO Now run C:\\DEV\\BUILD.BAT in an MS-DOS Prompt under Windows."]
files["INSTALL.BAT"] = "\r\n".join(bat + [""]).encode("ascii")
Path(sys.argv[2]).write_bytes(floppy(files))
print(f"{sys.argv[2]}: {len(files)} files")
