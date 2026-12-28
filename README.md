# Windows 3.1x in Hyper-V

Windows 3.1 in 386 enhanced mode stops at a black screen in a Hyper-V VM. `hvbios.386` is a small driver that fixes
it, without changing any Windows file. This repository also has a few tools for setting up the VM.

**Bring your own copy of Windows and DOS.** There is no Windows code, Windows binary or disk image here, and please
don't add any in issues or pull requests.

## Standalone MS-DOS 6.22

[HVDOS.COM](vxd/DOS.md) runs at the real-mode DOS prompt with HIMEM.SYS. It provides text-mode mouse input, heartbeat, time synchronization and host power requests. It hands VMBus to the Windows driver when enhanced-mode Windows starts.

## Hyper-V socket audio

The [optional PCM build](audio/README.md) connects a Win16 application or standalone DOS program to a Win64 fasmg companion. It plays short clips on the host through Hyper-V sockets. The normal driver builds are unchanged.

## A driver that is growing
[`vxd`](vxd/README.md) also has `hyperv.386`, which does the same and is the start of real Hyper-V support: it talks to the
host over VMBus, gives Windows a mouse whose pointer follows the host's exactly and a 1920x1080 screen, sets the clock,
and lets Hyper-V's Shut Down button close Windows and turn the VM off. It is experimental; `hvbios.386` is the one to
use if you only want Windows to run.

## Write programs for it
[`dev`](dev/README.md) adds 16-bit Windows output to fasmg, and has two example programs that show what development was like in
1992. fasmg runs inside Windows 3.1 too, so you can edit, assemble and run without leaving it.

## Install
1. In an elevated PowerShell, create a VM that starts from your DOS setup floppy (a raw 1.44 MB image named `.vfd`):

       tools\new-win31-vm.ps1 -Disk C:\vm\win31.vhd -NewDiskMB 200 -Floppy C:\vm\dos1.vfd

   Partitioning and formatting inside the VM gives the disk the geometry that Hyper-V expects.
2. Install DOS, then Windows. Until the driver is in, start Windows with `WIN /S` (standard mode; Windows for
   Workgroups 3.11 does not have it, so install the driver before its first start).
3. Put the driver on a floppy image and attach it:

       python tools\make_floppy.py C:\vm\hvbios.vfd vxd\hvbios.386
       Set-VMFloppyDiskDrive -VMName 'Windows 3.1' -Path C:\vm\hvbios.vfd

4. In DOS, `COPY A:\HVBIOS.386 C:\WINDOWS\SYSTEM`, then add this line under `[386Enh]` in `C:\WINDOWS\SYSTEM.INI`:

       device=hvbios.386

5. Start Windows with `WIN`.

Already have a raw disk image from another emulator? `python tools\img2vhd.py in.img out.vhd` converts it, or tells you
why Hyper-V would not boot it.

## A bigger screen
Windows' own VGA driver gives 640x480. The third-party [VBESVGA driver](https://github.com/PluMGMK/vbesvga.drv) works in
Hyper-V up to 1600x1200 with 65,536 colours, the largest mode its video BIOS has (tested with v1.0-beta5).
With [`hyperv.386`](vxd/README.md) the same driver runs at 1920x1080 in 32-bit colour, on Hyper-V's own video device.

## What goes wrong in Hyper-V
| Symptom | Cause | Fix |
| --- | --- | --- |
| Disk from another emulator does not boot | The BIOS ignores the geometry in the VHD footer and derives its own from the disk size. DOS boots through CHS calls. | Partition inside the VM, or check with `img2vhd.py` |
| Enhanced mode: black screen | The BIOS times delays with `RDMSR` on MSR 40000020h, the hypervisor's reference counter. That faults in V86 mode and the kernel does not know the instruction. | `hvbios.386` reads MSRs 40000000h-400000FFh for V86 code |
| Enhanced mode: crash on the first disk access | The BIOS locks its buffer with the Virtual DMA Services (INT 4Bh, AX=8105h), overwrites the descriptor with the ATA result registers, then unlocks through it (AX=8106h). | `hvbios.386` keeps a copy and unlocks through that |
| VM turns off while MS-DOS 4.0 boots | The `IO.SYS` loader reads the disk on a 128-byte stack, too small for this BIOS. | `extras/msdos4-loader-stack.patch` |

A generation 1 VM is required; generation 2 is UEFI only. Hyper-V emulates no sound card, and Windows 3.1x has no
driver for its network adapters, so the VM script removes the adapter.

## What was tested
Windows 3.10 on MS-DOS 4.0 (with the patch), on a Windows 11 host with an AMD Zen 4 CPU: without the driver, a black screen;
with it, Program Manager starts, and a DOS command run from Windows writes to the disk.
`new-win31-vm.ps1` was tested with an existing disk, but not yet with `-NewDiskMB` or a DOS setup floppy. In QEMU, `test/hvtest.asm`
reproduces both BIOS behaviours. The programs in `dev` were built and run in both.

**Separate unified driver tests** covered MS-DOS 6.22, a 500 MiB disk and 64 MiB RAM. See [the DOS notes](vxd/DOS.md).

**Still untested for the original HVBIOS driver** are retail Windows 3.1, 3.11 and Windows for Workgroups 3.11, MS-DOS 5 and 6, Intel hosts, disks
over 64 MB. The driver uses only services from the Windows 3.1 DDK interface, so the others should work.
Reports are welcome.

## Building
The driver is assembled with [flat assembler g](https://github.com/tgrysztar/fasmg) and its x86 includes:

    set INCLUDE=C:\src\fasmg\packages\x86\include
    fasmg vxd\hvbios.asm vxd\hvbios.386

To test it in any emulator, build a version that also serves programs, install it, and run HVTEST in a DOS box. It writes
`C:\HVTEST.TXT`:

    fasmg -i "TESTING=1" vxd\hvbios.asm hvbios.386
    fasmg test\hvtest.asm hvtest.com

HVTEST reads MSR 40000020h. If the emulator does not provide it, Windows itself will fault there.

## Extras
- `extras/xmsa20fx.asm`: lets standard mode start on FreeDOS with HIMEMX and `DOS=HIGH`. Load it before Windows.
- `extras/msdos4-loader-stack.patch`: for Microsoft's [MS-DOS 4.0 source](https://github.com/microsoft/MS-DOS), which is
  MIT licensed, copyright Microsoft Corporation.

Windows and MS-DOS are trademarks of Microsoft. This project is not affiliated with Microsoft.
