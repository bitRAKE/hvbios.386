"""Offline regression probes for the Windows 3.1 unified Hyper-V VxD.

python check_vxd.py REPO FASMG X86_INCLUDE
Requires Python 3.10+ and unicorn 2.x. Only assembles into a temporary directory.
Use --strict to return 1 for observed deviations. No VM, Windows disk or UAC needed.
The tests exercise individual routines with simulated inputs, not the Windows VMM.
"""

import argparse
import datetime
import hashlib
import os
import struct
import subprocess
import tempfile
from pathlib import Path

from unicorn import UC_ARCH_X86, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_32, Uc
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_EFLAGS,
    UC_X86_REG_EIP,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
)

names = [
    "bios.old_gp",
    "bios.on_gp",
    "devices.poll",
    "mouse.channel",
    "vmbus.release",
    "mouse.head",
    "channel.send",
    "channel.signal",
    "vmbus.hypercall",
    "ring.packet",
    "heartbeat.channel",
    "services.retry",
    "vmbus.reply",
    "vmbus.wait",
    "video.handle",
    "video.megabytes",
    "time.now",
    "time.channel",
    "video.current",
    "vmbus.pages",
    "video.point",
    "video.shape_bits",
    "mouse.target",
    "ring.put",
    "ring.get",
    "ring.size",
    "ring.length",
    "ring.contents",
    "mouse.queue_add",
    "mouse.queue",
    "mouse.queued",
    "video.shown",
    "video.ready",
    "video.owner",
    "video.update",
    "video.channel",
    "video.width",
    "video.height",
    "video.pitch",
    "video.used",
    "video.tables",
    "video.linear",
    "video.tick",
    "video.changes_wanted",
    "video.phase",
    "video.bands",
    "video.band",
    "video.mode",
    "video.bytes",
    "video.sizes",
    "video.count",
    "video.on_int10",
    "time.base",
    "time.report",
    "time.zone_known",
    "time.counter",
    "video.all",
    "services.handle",
    "shutdown.channel",
    "windows.task",
    "windows.pending",
    "windows.wanted",
    "video.pointer_again",
    "video.shape_size",
    "video.pointer",
]
if not __debug__:
    raise SystemExit("Please run without -O so assertions are enabled.")
parser = argparse.ArgumentParser(description=__doc__)
for arg in ("repo", "fasmg", "include"):
    parser.add_argument(arg, type=lambda s: Path(s).resolve())
parser.add_argument("--strict", action="store_true")
args = parser.parse_args()
src = args.repo / "vxd"
env = dict(
    os.environ,
    INCLUDE=os.pathsep.join(map(str, [args.include, args.repo / "dev/include", src])),
)


def data(b):
    return b[struct.unpack_from("<I", b, 0x100)[0] :]


with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)

    def build(path):
        out = tmp / (path.stem + ".386")
        subprocess.run(
            [str(args.fasmg), str(path), str(out)], cwd=tmp, env=env, check=True
        )
        return out.read_bytes()

    binary = build(src / "hyperv.asm")
    print("Release SHA256", hashlib.sha256(binary).hexdigest())
    if (src / "hyperv.386").exists():
        print("Binary matches local copy:", binary == (src / "hyperv.386").read_bytes())
    wrapper = tmp / "labels.asm"
    wrapper.write_text(
        "include 'hyperv.asm'\ndb (-($-LE.image)) and 3 dup 0\ndb 'PROBEMAP'\n"
        + "".join("dd " + x + "-LE.image\n" for x in names),
        encoding="ascii",
    )
    tagged = data(build(wrapper))
    code = data(binary)
    assert tagged[: len(code)] == code
    assert tagged[len(code) : len(code) + 8] == b"PROBEMAP"
    sym = dict(zip(names, struct.unpack_from(f"<{len(names)}I", tagged, len(code) + 8)))
# The single-object LE image already contains object-relative fixup values.
# Loading it at zero in Unicorn leaves all absolute operands unchanged.
REG = {
    "a": UC_X86_REG_EAX,
    "b": UC_X86_REG_EBX,
    "c": UC_X86_REG_ECX,
    "d": UC_X86_REG_EDX,
    "si": UC_X86_REG_ESI,
    "di": UC_X86_REG_EDI,
    "bp": UC_X86_REG_EBP,
}
STOP, STACK, RING, BUF, CLIENT, PAGES = (
    0x1F000,
    0x1E000,
    0x20000,
    0x30000,
    0x40000,
    0x50000,
)


def addr(i):
    return sym[i] if isinstance(i, str) else i


def fresh():
    global u
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0, 0x100000)
    u.mem_write(0, code)


def put(i, n, size=4):
    u.mem_write(addr(i), n.to_bytes(size, "little"))


def get(i, size=4):
    return int.from_bytes(u.mem_read(addr(i), size), "little")


def call(name, **kw):
    for k, v in kw.items():
        u.reg_write(REG[k], v)
    put(STACK, STOP)
    u.reg_write(UC_X86_REG_ESP, STACK)
    u.reg_write(UC_X86_REG_EFLAGS, 2)
    u.emu_start(addr(name), STOP, count=1000000)
    assert (
        u.reg_read(UC_X86_REG_EIP) == STOP and u.reg_read(UC_X86_REG_ESP) == STACK + 4
    )
    return u.reg_read(UC_X86_REG_EFLAGS) & 1


issues = []


def check(label, ok, observed):
    print(("PASS" if ok else "REVIEW"), label, "-", observed)
    if not ok:
        issues.append(label)


fresh()
count = 0
for size in [4096, 12288, 16384]:
    put("ring.size", size)
    for start in [0, size - 8, size - 16, size - 24, size - 40, size - 104]:
        for n in [0, 1, 7, 8, 17, 20, 34, 290, 2088, 2400]:
            put(RING, start)
            put(RING + 4, start)
            payload = bytes((i * 13 + 1) % 256 for i in range(n))
            u.mem_write(BUF, payload + b"\0" * 7)
            assert not call("ring.put", di=RING, si=BUF, c=n, d=0)
            assert not call("ring.get", di=RING)
            assert get("ring.length") == (n + 7) & ~7
            assert u.mem_read(sym["ring.contents"], n) == payload
            assert get(RING) == get(RING + 4) == (start + 24 + ((n + 7) & ~7)) % size
            count += 1
    put(RING, 0)
    put(RING + 4, 32)
    assert call("ring.put", di=RING, si=BUF, c=8, d=0) and get(RING) == 0
check(
    "Ring wrap and exact-full guard", True, f"{count} round trips, 3 exact-full cases"
)
fresh()
put("ring.size", 4096)
u.mem_write(BUF, b"A" * 17 + b"B" * 7)
call("ring.put", di=RING, si=BUF, c=17, d=0)
pad = bytes(u.mem_read(RING + 4096 + 16 + 17, 7))
check("Zero-fill alignment padding", not any(pad), repr(pad))
# Simulate the pending bit becoming set immediately before release of the slot.
# Stop before WRMSR, counting the EOM attempt without relying on emulated MSR semantics.
for late in [False, True]:
    fresh()
    put(BUF, 1)
    put(BUF + 5, int(not late), 1)
    writes = []

    def pending(uc, kind, a, size, val, ctx, late=late):
        if late and a == BUF and val == 0:
            put(BUF + 5, 1, 1)

    def trace(uc, pc, size, ctx, writes=writes):
        if uc.mem_read(pc, 2) == b"\x0f\x30":
            writes.append(uc.reg_read(REG["c"]))
            uc.reg_write(UC_X86_REG_EIP, pc + 2)

    u.hook_add(UC_HOOK_MEM_WRITE, pending, begin=BUF, end=BUF + 3)
    u.hook_add(UC_HOOK_CODE, trace)
    call("vmbus.release", si=BUF)
    check(
        "EOM with " + ("late" if late else "initial") + " pending bit",
        writes == [0x40000084],
        f"{len(writes)} EOM writes",
    )
fresh()
for pos, buttons in [(10, 0), (20, 1), (80, 1), (90, 0), (120, 0)]:
    call("mouse.queue_add", a=pos, d=buttons)
q = [
    struct.unpack("<II", u.mem_read(sym["mouse.queue"] + 8 * i, 8))
    for i in range(get("mouse.queued"))
]
check(
    "Preserve button coordinates through a drag", (20, 1) in q and (90, 0) in q, str(q)
)
fresh()
put("video.bytes", 8 << 20)
put("video.count", 2)
u.mem_write(sym["video.sizes"], struct.pack("<4H", 1920, 1080, 3840, 2160))
for idx in [0, 1, 2, 3]:
    fail = call("video.mode", a=0x4700 + idx)
    assert fail == (idx >= 2)
    if not fail:
        assert u.reg_read(REG["si"]) == 1920 * (2 + 2 * idx)
check(
    "8 MiB mode filter",
    True,
    "1080p accepted at both depths and 4K rejected at both depths",
)
fresh()
put("video.ready", 1, 1)
put("video.owner", 42)
put("video.shown", 1, 1)
put("video.current", 0x4719, 2)
put(CLIENT + 28, 0x4F03)
chained = call("video.on_int10", bp=CLIENT, b=42)
check(
    "VBE current-mode query while synthetic mode is shown",
    not chained and get(CLIENT + 28, 2) == 0x4F and get(CLIENT + 16, 2) == 0x4719,
    "chains to BIOS" if chained else "handled",
)
fresh()
put("vmbus.pages", PAGES)
vring = PAGES + get(sym["video.channel"] + 24)
put(vring + 4, 8)  # only eight free bytes
put(sym["video.channel"] + 16, 1)
put(sym["video.channel"] + 36, 1)
put("video.ready", 1, 1)
put("video.owner", 42)
call("video.update")
check(
    "Full ring prevents show",
    not get("video.shown", 1),
    f"write index {get(vring)}, shown {get('video.shown', 1)}",
)
fresh()
put("vmbus.pages", PAGES)
put(vring + 4, 8)
put("video.owner", 42)
call("video.update")
check(
    "No reshow after channel rescind",
    not get("video.shown", 1),
    f"ready {get('video.ready', 1)}, shown {get('video.shown', 1)}",
)
fresh()
put("vmbus.pages", PAGES)
put("video.shown", 1, 1)
put("video.width", 1920)
put("video.pitch", 7680)
put("video.height", 1080)
put("video.used", 1080 * 7680)
put(sym["video.channel"] + 16, 1)
put(sym["video.channel"] + 36, 1)
put("video.phase", 1, 1)
put("video.changes_wanted", 1, 1)
for i in range(2):
    put(sym["video.tables"] + i * 4, BUF + 4096 * i)
dirty = list(range(0, 400, 17)) + [1023, 1024, 2024]
for i in dirty:
    put(BUF + 4 * i, 0x41)
put(vring + 4, 8)
call("video.tick")
bands = [
    struct.unpack("<4I", u.mem_read(sym["video.band"] + 16 * i, 16))
    for i in range(get("video.bands", 1))
]
assert len(bands) == 16 and get("video.all", 1) == 1
for i in dirty:
    assert any(
        x == 0
        and w == 1920
        and y <= i * 4096 // 7680
        and min(1080, ((i + 1) * 4096 + 7679) // 7680) <= bottom <= 1080
        for x, y, w, bottom in bands
    )
    assert get(BUF + 4 * i) == 1
check(
    "Dirty bands across tables, overflow and full ring",
    True,
    "all test pages covered, full retry armed",
)
fresh()
# Simulate a shape update while no packet can be queued.
put("vmbus.pages", PAGES)
put(vring + 4, 8)
put("video.shown", 1, 1)
put(sym["video.channel"] + 16, 1)
put(sym["video.channel"] + 36, 1)
put("video.shape_size", 274)
call("video.pointer_again")
check(
    "Cursor visibility follows successful submission",
    not get("video.pointer", 1),
    f"write index {get(vring)}, visible {get('video.pointer', 1)}",
)
fresh()
# Short service packet. Keep an event pending so no Win16 code or VMM call is needed.
# The pre-zeroed scratch area contains no shutdown body.
put("windows.task", 1)
put("windows.pending", 1)
put("vmbus.pages", PAGES)
put("ring.length", 32)
put(sym["ring.contents"] + 4, 20)
put(sym["ring.contents"] + 12, 3, 2)
put(sym["ring.contents"] + 25, 3, 1)
sch = sym["shutdown.channel"]
put(sch + 68, 3)
put(sym["ring.contents"] + 14, 3)
put(sch + 16, 1)
put(sch + 36, 1)
put(PAGES + get(sch + 24) + 4, 8)
call("services.handle", b=sch)
check(
    "Ignore shutdown without its body",
    get("windows.wanted") == 0,
    f"pending request mask {get('windows.wanted'):#x}",
)
fresh()
# Exceed the old 32-entry limit with alternating button states.
for i in range(33):
    call("mouse.queue_add", a=i + 1, d=1 - i % 2)
states = [get(sym["mouse.queue"] + 8 * i + 4) for i in range(get("mouse.queued"))]
check(
    "33 button transitions",
    states == [1 - i % 2 for i in range(33)],
    f"queue length {len(states)}, last states {states[-3:]}",
)

fresh()
# Return zero from time.counter, matching the FAKE build, to freeze each sample.
u.mem_write(sym["time.counter"], bytes.fromhex("31c031d2c3"))
put("time.zone_known", 1, 1)
for y, m, d in [
    (1980, 1, 1),
    (2000, 2, 29),
    (2026, 12, 31),
    (2099, 12, 31),
    (2100, 3, 1),
]:
    stamp = datetime.datetime(y, m, d, 23, 59, 58)
    seconds = int((stamp - datetime.datetime(1980, 1, 1)).total_seconds())
    put("time.base", seconds * 10_000_000, 8)
    call("time.report", bp=CLIENT)
    parts = (
        get(CLIENT + 24, 2),
        get(CLIENT + 21, 1),
        get(CLIENT + 20, 1),
        get(CLIENT + 17, 1),
        get(CLIENT + 16, 1),
        get(CLIENT + 4, 2),
    )
    check("Calendar " + str(stamp.date()), parts == (y, m, d, 23, 59, 58), str(parts))
# Cross the end of the circular queue and keep one position per button edge.
fresh()
put("mouse.head", 62)
for pos, buttons in [(1, 0), (2, 1), (3, 1), (4, 1), (5, 0), (6, 0), (7, 0)]:
    call("mouse.queue_add", a=pos, d=buttons)
samples = [
    struct.unpack("<II", u.mem_read(sym["mouse.queue"] + 8 * ((62 + i) % 64), 8))
    for i in range(get("mouse.queued"))
]
check(
    "Circular mouse queue",
    samples == [(1, 0), (2, 1), (4, 1), (5, 0), (7, 0)],
    str(samples),
)

# Verify that the old write pointer must still equal the peer read pointer
# after publication, and an event retry cannot duplicate the packet.
fresh()
put("vmbus.pages", PAGES)
channel = sym["video.channel"]
put(channel + 16, 6)
put(channel + 36, 1)
put("vmbus.hypercall", BUF)
u.mem_write(BUF, bytes.fromhex("31c0c3"))  # successful signal


def send():
    return call("channel.send", b=channel, si=CLIENT, c=8, d=0)


event = PAGES + 0x4800
assert not send() and get(event) == 64
put(event, 0)
assert not send() and get(event) == 0
put(vring + 4, get(vring))
put(vring + 8, 1)
assert not send() and get(event) == 0
put(vring + 4, get(vring))
put(vring + 8, 0)
put("vmbus.hypercall", BUF + 16)
u.mem_write(BUF + 16, bytes.fromhex("b801000000c3"))
assert not send() and get(channel + 60) == 1
end = get(vring)
put("vmbus.hypercall", BUF)
u.mem_write(BUF, bytes.fromhex("31c0c3"))
call("channel.signal", b=channel)
check(
    "Event suppression and retry",
    get(channel + 60) == 0 and get(vring) == end,
    "four sends and one retry",
)

# A failed heartbeat response must survive overwriting the shared receive area.
fresh()
hb = sym["heartbeat.channel"]
put(hb + 16, 8)
put(hb + 36, 1)
put(hb + 68, 3)
put("vmbus.pages", PAGES)
tx = PAGES + get(hb + 24)
put(tx + 4, 8)
put("ring.length", 48)
msg = sym["ring.contents"]
put(msg + 4, 36)
put(msg + 12, 1, 2)
put(msg + 14, 3)
put(msg + 18, 16, 2)
put(msg + 25, 3, 1)
put(msg + 28, 41, 8)
put(sym["ring.packet"] + 8, 0xABCDEF0123456789, 8)
call("services.handle", b=hb)
assert get(get(hb + 64)) == 48 and get(tx) == 0
u.mem_write(msg, b"\0" * 48)
put(tx + 4, 0)
put(tx + 8, 1)
assert not call("services.retry", b=hb, si=123)
assert u.reg_read(REG["si"]) == 123
assert get(tx + 4096 + 8, 8) == 0xABCDEF0123456789
assert get(tx + 4096 + 16 + 28, 8) == 42
call("services.retry", b=hb)
check(
    "Retained heartbeat reply",
    get(tx) == 72 and get(get(hb + 64)) == 0,
    "single reply, original transaction ID, sequence 42",
)

# Deliver two stale OPEN replies, then the expected channel and open ID.
fresh()
put("vmbus.pages", PAGES)
put(channel + 16, 6)
slot = PAGES + 0x2200
pending_replies = [(5, 5, 1), (6, 5, 2), (6, 6, 0)]
reads = []


def clock_hook(uc, pc, size, ctx):
    if uc.mem_read(pc, 2) != b"\x0f\x32":
        return
    reads.append(pc)
    if len(reads) > 1 and pending_replies:
        relid, oid, status = pending_replies.pop(0)
        u.mem_write(slot, struct.pack("<IB11x5I", 1, 20, 6, 0, relid, oid, status))
    uc.reg_write(REG["a"], len(reads) * 1000000)
    uc.reg_write(REG["d"], 0)
    uc.reg_write(UC_X86_REG_EIP, pc + 2)


u.hook_add(UC_HOOK_CODE, clock_hook)
assert not call("vmbus.wait", a=6, b=channel)
check(
    "Late channel replies",
    not pending_replies and get(sym["vmbus.reply"] + 16) == 0,
    "two mismatches skipped",
)
reads.clear()
pending_replies.extend([(5, 5, 1)] * 50)
assert call("vmbus.wait", a=6, b=channel)
check(
    "Absolute wait deadline",
    len(reads) == 31,
    f"{len(reads) - 1} simulated 100ms ticks",
)

# Malformed dimensions followed by one usable size. The stack check in call
# catches unbalanced exits on rejected entries.
fresh()
put("video.megabytes", 8)
put("ring.length", 160)
put(msg, 1)
put(msg + 4, 151)
put(msg + 8, 14)
put(msg + 12, 151)
put(msg + 144, 3, 1)
u.mem_write(msg + 147, struct.pack("<6H", 0, 720, 65535, 65535, 800, 600))
call("video.handle")
check(
    "Video size validation",
    get("video.count") == 1 and get("video.sizes") == 800 + (600 << 16),
    "zero and oversized entries discarded",
)
# A frozen v4 sample must account for transit time. Version 3 uses receive time.
for version, body, expected in [(3, 25, 100), (4, 24, 102)]:
    fresh()
    put("vmbus.pages", PAGES)
    ch = sym["time.channel"]
    put(ch + 16, 11)
    put(ch + 36, 1)
    put(ch + 68, version)
    put(PAGES + get(ch + 24) + 8, 1)
    put("time.zone_known", 1, 1)
    u.mem_write(
        sym["time.counter"], b"\xb8" + struct.pack("<I", 30000000) + b"\x31\xd2\xc3"
    )
    put("ring.length", 56)
    put(msg + 4, body + 20)
    put(msg + 12, 4, 2)
    put(msg + 14, version)
    put(msg + 18, body, 2)
    put(msg + 25, 3, 1)
    put(msg + 28, (138426 * 86400 + 100) * 10000000, 8)
    put(msg + 36, 10000000, 8)
    put(msg + (44 if version == 4 else 52), 2, 1)
    call("services.handle", b=ch)
    call("time.now")
    check(
        f"Time sync v{version}",
        u.reg_read(REG["a"]) == expected,
        f"{u.reg_read(REG['a'])} seconds",
    )


# Model Map_Flat returning a stable ES:DI bitmap. No VMM is running here.
fresh()
site = code.index(bytes.fromhex("cd201c000100"), sym["video.point"])
u.mem_write(site, b"\xb8" + struct.pack("<I", BUF) + b"\x90")
put("mouse.target", 1)
put("video.owner", 42)
put("video.ready", 1, 1)
put(CLIENT, 1)
u.mem_write(BUF, struct.pack("<6H", 1, 2, 32, 32, 4, 257) + bytes(range(256)))
call("video.point", bp=CLIENT)
assert get(CLIENT + 28, 2) == 1 and get("video.shape_size") == 274
changes = []


def changed(uc, kind, a, size, val, ctx):
    changes.append(a)


u.hook_add(
    UC_HOOK_MEM_WRITE,
    changed,
    begin=sym["video.shape_size"],
    end=sym["video.shape_bits"] + 255,
)
call("video.point", bp=CLIENT)
check("Identical 32x32 cursor", not changes, f"{len(changes)} writes to cached shape")
put(BUF + 267, 42, 1)
call("video.point", bp=CLIENT)
assert get(sym["video.shape_bits"] + 255, 1) == 42

# Unsupported RDMSR requests chain to the previous V86 fault handler.
fresh()
put("bios.old_gp", BUF)
u.mem_write(BUF, b"\xc3")
put(CLIENT + 40, 0xF000)
put(CLIENT + 36, 0x100)
put(CLIENT + 24, 0x40000021)
u.mem_write(0xF0100, b"\x0f\x32")
visited = []


def gp_trace(uc, pc, size, ctx):
    assert uc.mem_read(pc, 2) != b"\x0f\x32"
    if pc == BUF:
        visited.append(pc)


u.hook_add(UC_HOOK_CODE, gp_trace)
call("bios.on_gp", bp=CLIENT)
check(
    "Unsupported MSR chains",
    visited == [BUF] and get(CLIENT + 36) == 0x100,
    "previous handler reached with original IP",
)
# A full mouse queue must apply backpressure before consuming another report.
fresh()
put("vmbus.pages", PAGES)
mouse = sym["mouse.channel"]
put(mouse + 36, 1)
put("mouse.queued", 64)
rx = PAGES + get(mouse + 24) + get(mouse + 28)
put("ring.size", 12288)
assert not call("ring.put", di=rx, si=BUF, c=24, d=0)
call("devices.poll", b=mouse)
assert get(rx + 4) == 0
put("mouse.queued", 63)
call("devices.poll", b=mouse)
check(
    "Queue backpressure",
    get(rx + 4) == 48,
    "packet consumed only after space became available",
)
# Invalid version counts must not consume stale scratch data.
fresh()
put("vmbus.pages", PAGES)
put(hb + 36, 1)
put(hb + 68, 3)
put(tx + 8, 1)
put("ring.length", 40)
put(msg + 4, 28)
put(msg + 18, 8, 2)
put(msg + 25, 3, 1)
put(msg + 28, 2, 2)
put(msg + 30, 3, 2)
call("services.handle", b=hb)
check(
    "Truncated negotiation",
    get(tx) == 0 and get(hb + 68) == 3,
    "no reply or version change",
)

print("Review observations:", len(issues))
if args.strict and issues:
    raise SystemExit(1)
