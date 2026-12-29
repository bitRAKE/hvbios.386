"""Generate fasmg interfaces from the English Windows 3.1 16-bit DDK tree."""

import argparse
import re
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]


def read(path):
    return path.read_text(encoding="latin1").replace("\x1a", "")


def lines(path):
    for raw in read(path).splitlines():
        line = " ".join(raw.partition(";")[0].split())
        if line:
            yield line


def records(path, names=None, rename=None):
    """Translate fixed MASM layouts. Never silently drop an unfamiliar field."""
    names = names.split() if names else None
    found = set()
    for name, body in re.findall(
        r"^(\w+) struc\n(.*?)^\1 ends", "\n".join(lines(path)), re.IGNORECASE | re.MULTILINE | re.DOTALL
    ):
        if names and name not in names:
            continue
        found.add(name)
        yield ""
        yield f"struct {(rename or {}).get(name, name)}, packed"
        for index, line in enumerate(body.splitlines()):
            field = re.fullmatch(r"(?:(\w+) )?(d[bwd]) (.*)", line, re.IGNORECASE)
            if not field:
                raise ValueError((path, name, line))
            member, dtype, expr = field.groups()
            count = ""
            dup = re.fullmatch(r"(.+?) dup *\([?0]\)", expr, re.IGNORECASE)
            if member == "DDB_Name":
                count = "8 dup "
            elif member == "SIS_Version" and expr == "3, 0":
                count = "2 dup "
            elif dup:
                n = dup[1].upper()
                count = {"SIZE PTTYPE": "4", "MODLISTMAX": "ModListMax"}.get(n, n) + " dup "
            elif not re.fullmatch(r"[\w?]+", expr):
                raise ValueError((path, name, expr))
            yield f"    {member or 'reserved' + str(index)} {dtype.lower()} {count}?"
        yield "ends"
    if names and found != set(names):
        raise ValueError((path, set(names) - found))


def constants(path):
    for line in lines(path):
        match = re.fullmatch(r"(\w+) (?:equ|=) (?:(?:D?WORD|BYTE) PTR )?(.+)", line, re.IGNORECASE)
        if match:
            yield match[1], re.sub(r"^(\d+)[dD]$", r"\1", match[2])


NUMBER = re.compile(r"-?(?:[0-9][\da-f]*h|[01]+b|\d+)", re.IGNORECASE)


def ordinals(path):
    for line in lines(path):
        match = re.match(r"(\w+) +@(\d+)", line)
        if match:
            yield match.groups()


def frames(folder, exports):
    """FAR PASCAL arguments above saved BP and CS:IP. Ignore private helpers."""
    yield ""
    yield "; BP offsets from the 4PLANE sample. argbytes is the RETF operand."
    declarations = {"BitBlt": list(lines(folder / "GENLOCAL.INC"))}
    for path in sorted(folder.glob("*.ASM")):
        source = "\n".join(lines(path))
        for name, body in re.findall(
            r"^cproc (\w+),[^\n]*\n(.*?)^cbegin\b", source, re.IGNORECASE | re.MULTILINE | re.DOTALL
        ):
            if name in exports and name not in ("BitBlt", "UserRepaintDisable"):
                declarations[name] = body.splitlines()
    for name, body in declarations.items():
        fields = [s for s in body if s.lower().startswith("parm")]
        if not fields:
            continue
        offset = 6
        for field in reversed(fields):
            kind, member = field.split()
            width = {"parmw": 2, "parmd": 4}[kind.lower()]
            yield f"DDI.{name}.{member} = {offset}  ; {width} bytes"
            offset += width
        yield f"DDI.{name}.argbytes = {offset - 6}"


def display(kit):
    gdi = kit / "286/INC/GDIDEFS.INC"
    yield "; Include after win16.inc. DDI.ord uses the 4-plane VGA sample's exports."
    yield "; GDIDEFS.INC - driver bitmap is distinct from the application BITMAP."
    for key, value in constants(gdi):
        if key == "lbPattern":
            continue  # structure member alias
        if not NUMBER.fullmatch(value):
            if not value.isidentifier():
                raise ValueError((key, value))
            value = "DDI." + value
        yield f"DDI.{key} = {value}"
    yield from records(
        gdi,
        "BITMAP PTTYPE BOXTYPE GDIINFO FONTINFO SCALABLEFONTINFO TEXTXFORM DRAWMODE",
        {"BITMAP": "DDKBITMAP"},
    )
    yield from records(gdi.with_name("WINDEFS.INC"), "CURSORINFO cursorShape")
    yield ""
    yield "; VGA.DEF - includes sample-specific exports."
    folder = kit / "286/DISPLAY/4PLANE"
    exports = dict(ordinals(folder / "VGA/VGA.DEF"))
    for name, number in exports.items():
        yield f"DDI.ord.{name} = {number}"
    yield from frames(folder, exports)


def multimedia(kit):
    mm = kit / "MULTIMED/INC"
    yield "; Include after win16.inc and mmsystem.inc."
    yield "; MMDDK.INC - driver messages and flags."
    for key, value in constants(mm / "MMDDK.INC"):
        if not re.fullmatch(r"[\w +()-]+", value):
            raise ValueError((key, value))
        yield f"{key} = {value}"
    yield ""
    yield from records(mm / "MMDDK.INC", "OFFSEL LOHI")
    yield ""
    yield "; MMDDK.H - lpstrParams is a far LPCSTR (the MASM include says DW)."
    header = re.sub(r"/\*.*?\*/", "", read(mm / "MMDDK.H"), flags=re.DOTALL)
    widths = {
        "HWAVE": "dw",
        "HMIDI": "dw",
        "UINT": "dw",
        "DWORD": "dd",
        "const WAVEFORMAT FAR*": "dd",
        "LPTIMECALLBACK": "dd",
        "LPCSTR": "dd",
    }
    for body, name in re.findall(r"typedef struct [^{]*\{([^}]+)\}\s*(\w+);", header):
        yield f"struct {name}, packed"
        for field in body.strip().rstrip(";").split(";"):
            dtype, member = " ".join(field.split()).rsplit(" ", 1)
            yield f"    {member} {widths[dtype]} ?"
        yield "ends"
        yield f"sizeof.LP{name} = 4"
        yield ""
    yield "; SOUNDDEVMSGPROC, FAR PASCAL, after push bp / mov bp,sp."
    yield "MM.param2 = 6"
    yield "MM.param1 = 10"
    yield "MM.instance = 14"
    yield "MM.message = 18"
    yield "MM.device = 20"
    yield "MM.argbytes = 16"
    yield ""
    yield "; SNDBLST.DEF sample ordinals (other drivers may differ)."
    for name, number in ordinals(kit / "MULTIMED/SNDBLST/SNDBLST.DEF"):
        yield f"MM.ord.{name} = {number}"
    yield ""
    yield "; Driver services, resolved on use."
    functions = re.findall(r"\bWINAPI\s+(\w+)\s*\(", header)
    yield "import MMSYSTEM, " + ", ".join(functions)


def services(path):
    device = None
    for line in lines(path):
        begin = re.match(r"Begin_Service_Table (?!MACRO)(\w+)", line, re.IGNORECASE)
        if begin:
            device = begin[1]
            index = 0
        elif device and line.lower().startswith("end_service_table"):
            device = None
        elif device and line.lower().startswith(device.lower() + "_service "):
            entry = re.fullmatch(device + r"_Service (\w+)(,.*)?", line, re.IGNORECASE)
            if not entry:
                raise ValueError((path, line))
            yield device, entry[1], index, (entry[2] or "").lstrip(", ")
            index += 1
    if device:
        raise ValueError(f"Unterminated service table in {path}")


def vxd(kit):
    inc = kit / "386/INCLUDE"
    mm = kit / "MULTIMED/INC"
    main = inc / "VMM.INC"
    paths = [main] + [p for p in sorted(inc.glob("*.INC")) if p != main and list(services(p))]
    paths += [inc / "VMDAVGA.INC", mm / "VSBD.INC", mm / "VADLIBD.INC"]
    base = read(PROJECT / "vxd/include/vxd.inc")
    existing = set(re.findall(r"^(\w+)\s*:?=", base, re.MULTILINE))
    table = base.split("iterate <service,number>,")[1].split("end iterate")[0]
    existing.update(re.findall(r"(\w+),\d", table))

    def define(key, value):
        if key in existing:
            return f"assert {key} = {value}"
        existing.add(key)
        return f"{key} = {value}"

    yield "; Include after include/vxd.inc. Service names are low-word ordinals."
    yield "; DDKcall pairs a service with its declaring device. ICODE is initialization only."
    yield "include 'macro/struct.inc'"
    yield "macro DDKcall? service*, arguments&"
    yield "    VxDcall DDKdevice.service, service, arguments"
    yield "end macro"
    ids = {}
    for path in paths:
        yield ""
        yield "; " + path.name
        for key, value in constants(path):
            if key == "VDD_VerNum" and value == "0300h":
                continue  # target VGA31
            if key in ("True", "False"):
                continue
            if NUMBER.fullmatch(value) or value.startswith("Multimedia_OEM_ID + "):
                yield define(key, value)
                if key.lower().endswith("_device_id"):
                    ids[key.lower()] = key
            elif key in {
                "VMStat_Use32_Mask",
                "P_AVAIL",
                "RW_Data_Type",
                "R_Data_Type",
                "Code_Type",
                "D_PAGE32",
                "VCD_CB_Windows_Bits",
                "VMD_Type_Serial_w_port",
                "CallOnUpDwn",
                "VSBD_Init_Order",
                "VADLIBD_Init_Order",
            } or key.startswith(("PgT_", "GRB_", "SS_")):
                yield define(key, value)
    for path in paths:
        entries = list(services(path))
        if entries:
            yield ""
            yield "; " + path.name + " services"
        for device, name, index, qualifier in entries:
            note = f"  ; {qualifier}" if qualifier and qualifier != "LOCAL" else ""
            yield define(name, str(index)) + note
            yield f"DDKdevice.{name} = {ids[device.lower() + '_device_id']}"
    for path in [
        main,
        inc / "VPICD.INC",
        inc / "VDMAD.INC",
        inc / "VMDAVGA.INC",
        inc / "INT31.INC",
        inc / "INT2FAPI.INC",
        mm / "VADLIBD.INC",
    ]:
        yield ""
        yield "; " + path.name + " layouts (no initializer defaults)"
        yield from records(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kit", type=Path)
    parser.add_argument("--check", action="store_true", help="compare without writing")
    args = parser.parse_args()
    for name, generate in [("display", display), ("mmddk", multimedia), ("vxd31", vxd)]:
        target = PROJECT / "dev/include" / (name + ".inc")
        body = ["; Generated by tools/make_ddk.py from the Windows 3.1 DDK.", *generate(args.kit)]
        result = "\n".join(body) + "\n"
        if args.check:
            if target.read_text(encoding="ascii") != result:
                raise SystemExit(f"Out of date: {target}")
        else:
            target.write_bytes(result.replace("\n", "\r\n").encode("ascii"))
        print(target.name, len(body), "lines")
