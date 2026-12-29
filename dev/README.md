# Writing Windows 3.1 programs with fasmg

See the [Windows 3.1 DDK guide](DDK.md) for VxD, display and multimedia driver interfaces and sparse NE exports.

See the [Win16 header guide](WIN16.md) and [API index](api.tsv) for packed structures, calling conventions, optional headers and verification.

[flat assembler g](https://github.com/tgrysztar/fasmg) has a DOS version that needs a 32-bit DPMI host. Windows 3.1x in
386 enhanced mode is one, so fasmg runs in an MS-DOS Prompt with nothing else installed. What it lacked was the "new
executable" (NE) format of 16-bit Windows. `include/ne.inc` adds that.

| File | |
| --- | --- |
| `include/ne.inc` | NE output: segments, fixups, imports, exports, resources |
| `include/win16.inc` | API names, constants, `invoke`, `callback` |
| include/winall.inc | Core plus the eight optional Windows API families |
| sysinfo/sysinfo.asm | Desktop information and a Windows common file dialog |
| include/dos.inc | Real-mode DOS, XMS, vectors and Windows broadcasts |
| include/pm386.inc | Segment and descriptor table layouts for the DOS mode switch |
| include/mouse33.inc | DOS mouse calls, axes and button records |
| include/hyperv.inc | Shared Hyper-V MSRs, messages and ring fields |
| `hello/hello.asm` | The smallest well-behaved program, 480 bytes |
| `tour/tour.asm` | A window, menu, dialog, icon and timer in 4,400 bytes; it shows how Windows 3.1 worked |

## Build inside Windows 3.1
On the host, with a copy of the fasmg repository:

    python tools\make_devkit.py C:\src\fasmg C:\vm\devkit.vfd
    Set-VMFloppyDiskDrive -VMName 'Windows 3.1' -Path C:\vm\devkit.vfd

In an MS-DOS Prompt in the VM:

    A:\INSTALL
    C:\DEV\BUILD

Then edit `C:\DEV\TOUR\TOUR.ASM` in Notepad, build again, and start `C:\DEV\TOUR.EXE` with File, Run. That was the working day.
BUILD also produces HVBIOS.386, HYPERV.386, HVDOS.COM, HVINFO.COM and DOSPROBE.COM. See [standalone DOS support](../vxd/DOS.md) for loading the resident driver after leaving Windows.

## Build on the host

    set INCLUDE=C:\src\fasmg\packages\x86\include;%CD%\dev\include
    fasmg dev\tour\tour.asm tour.exe

64-bit Windows cannot run the result; the VM can.

## What to look for
Start `TOUR.EXE` twice.

- **Shared code, private data.** Both windows show the same CS and different DS. The second copy sees the first one as its
  "previous instance", and uses the window class that the first one registered.
- **Taking turns.** Demo, *Hog the CPU* loops for three seconds without asking for a message. The timers of both windows stop,
  and so does everything else in Windows. *Share the CPU* does the same with `PeekMessage` in the loop, and the timers keep
  counting. One careless program was enough to freeze the desktop.
- **Segments.** A pointer is a selector and a 16-bit offset. Stack, static data and local heap share one 64 KB segment.
- **Free system resources.** USER and GDI kept their objects in 64 KB heaps, for all programs together. They could run out
  with megabytes of memory free.
- **Callbacks.** Windows calls your window procedure with the wrong DS. See `callback` in `win16.inc` for how exported
  functions, `MakeProcInstance` and three patched bytes solve it.
- **No protection.** The hourglass, the 32 timers, the resources: every program was trusted to give things back.

HELLO and TOUR use 286 instructions and can run in standard mode. fasmg itself needs 386 enhanced mode.

## NE output
Use program for an executable or library for a DLL or installable driver. Resources use numeric identifiers. Fixups cover far calls, pointers to imports and segment selectors. The generated headers supply named imports. For extra entries you can specify an ordinal, as HVWIN does for mouse_event.
