# The Hyper-V driver

`hyperv.386` is one driver that is meant to take over more and more of what Hyper-V offers its guests. It is a VxD: 32-bit
code that Windows 3.1x runs at the highest privilege level, which is what hypercalls require.

| File | What it is |
| --- | --- |
| `hyperv.asm` | the driver: control messages and the interface for programs |
| `hyperv/bios.inc` | BIOS workarounds with early detection of the Hyper-V reference counter |
| `hyperv/vmbus.inc` | hypercalls and VMBus, the connection to the host that every device uses |
| `hyperv/channel.inc` | the ring buffers between one device and the host |
| `hyperv/devices.inc` | the list of devices, and the timer that serves them |
| `hyperv/mouse.inc` | the mouse |
| `hyperv/video.inc` | the screen and the mouse pointer |
| `hyperv/services.inc` | shutdown, time sync and heartbeat |
| `hyperv/power.inc` | finds out in the ACPI tables how to turn the computer off |
| `hyperv/windows.inc` | sends requests to the Windows half |
| `hyperv/fake.inc` | plays the host, for tests in an emulator |
| `hvwin.asm` | `HVWIN.DRV`, the 16-bit Windows half: hands over Windows functions, passes on the pointer, ends Windows, sets the clock |
| `hvoff.asm` | `HVOFF.COM`, turns the computer off or restarts it once Windows has ended |
| `hyperv/log.inc` | messages in memory, and on COM1 if asked for |
| `include/vxd.inc` | writes the VxD file format with fasmg; usable for any driver |
| `hvinfo.asm` | DOS program that shows the driver's messages |
| `hvbios.asm` | the BIOS part alone, for those who want nothing else |

## Build

    fasmg hyperv.asm hyperv.386
    fasmg hvinfo.asm hvinfo.com
    fasmg hvwin.asm hvwin.drv
    fasmg hvoff.asm hvoff.com
    fasmg -i "SERIAL=1" hyperv.asm hyperv.386      (also sends the messages to COM1, for debugging)

fasmg's `packages/x86/include` folder and this repository's `dev/include` have to be in the `INCLUDE` environment variable.

For offline regression tests, install Python 3.10 or later and Unicorn 2.x. From the repository root run

    python -m pip install unicorn==2.1.4
    python test/check_vxd.py . C:\src\fasmg\core\fasmg.exe C:\src\fasmg\packages\x86\include --strict

These tests assemble into a temporary directory and exercise the driver's machine code with simulated inputs.
They need neither a guest disk nor administrator rights. Update the test offsets when changing the channel layout.

## Install

Copy `hyperv.386` to `WINDOWS\SYSTEM`, and add this line to the `[386Enh]` section of `SYSTEM.INI`, in place of the one
for `hvbios.386` if you have it:

    device=hyperv.386

For everything but the heartbeat, copy `hvwin.drv` there too, and add it to the `drivers=` line in the `[boot]` section,
after a space:

    drivers=mmsystem.dll hvwin.drv

For shutdown and restart, copy `hvoff.com` to the `WINDOWS` directory itself.

For the screen, install the [VBESVGA display driver](https://github.com/PluMGMK/vbesvga.drv) as its own documentation says,
and set the size in `SYSTEM.INI` (24 stands for 16.7 million colours):

    [vbesvga.drv]
    Width=1920
    Height=1080
    Depth=24

Then run `HVINFO` in an MS-DOS Prompt. If Windows does not start any more, start it with `WIN /S` (standard mode, which
loads no such drivers) or remove the line in DOS with an editor.

## What works today
At startup the driver connects to VMBus, lists the devices that the host offers, and opens the ones it knows. When Windows
ends it closes channels, requests a VMBus unload and restores the saved hypervisor registers. If the host rescinds a
channel, restart Windows to enumerate it again. The driver does not open hot-added devices during the session.

The release driver only emulates V86 reads of the partition reference counter (40000020h), after checking the Hv#1
interface and counter access at Device_Init. The TESTING build skips that detection for the emulator test.

**The mouse** reports positions instead of movements, so the pointer in Windows is where the host's pointer is: no
capture, no acceleration. The way of an event:

    host -> ring buffer -> HYPERV.386, 100 times a second -> mouse_event in USER.EXE

`mouse_event` has accepted absolute positions since before Windows 3.1. `HVWIN.DRV` tells `HYPERV.386` where that function is.
`mouse.drv` stays installed and works as before if the Hyper-V mouse is missing.

A 64-entry circular queue keeps the position of every button transition. Consecutive motion samples can be
merged. When the queue fills, the driver leaves further reports in the receive ring until Windows catches up.

Limits: DOS programs in full screen get no mouse, and the wheel is ignored, because Windows 3.1x has no message for it.

**The screen** can have any size that the host lists and that fits into the 8 MB of video memory, up to 1920x1080 in 32-bit
colour; the video BIOS ends at 1600x1200 in 16-bit colour. There is no new display driver for that. `VBESVGA.DRV` already draws at any size and
gets its modes from the BIOS through INT 10h, the VESA way. `HYPERV.386` answers these calls: it puts its own modes in front of
those of the BIOS, and sets them by a message to the host. Without the device they are missing from the list, and the display
driver takes the most similar mode of the BIOS.

    VBESVGA.DRV -> INT 10h -> HYPERV.386 -> "the screen is 1920x1080 now" -> host
    any program -> video memory -> dirty bits in the page tables -> HYPERV.386 -> "lines 40 to 63 have changed" -> host

The host only redraws what it is told about. Nobody has to report that: the processor marks every page that is written to, and
the driver collects the marks up to 50 times a second, even without a synthetic mouse. DOS programs in full screen use the BIOS's screen, as before.

**The pointer** is drawn by the host, over the picture. `HVWIN.DRV` puts a jump into the display driver's `SetCursor` and passes
on each shape. The jump sits behind the first instruction, `MOV AX,data segment`: Windows fills in the
number when it loads the driver, and drivers made from Microsoft's sample read it back from the code when they draw.

Limits: a colour pointer is left to the display driver again until Windows is restarted. When a program moves the pointer by
itself, the host's stays where it is until the mouse moves.

**Shut Down** and **restart** in Hyper-V (also `Stop-VM` and `Restart-VM -Type Reboot`) end Windows the regular way and then
turn the VM off or restart it. The way of a request:

    host -> HYPERV.386 -> PostAppMessage to Program Manager -> HVWIN.DRV -> ExitWindowsExec -> HVOFF.COM -> ACPI

- Programs are asked first, as always: with unsaved text, Notepad asks whether to save it, and *Cancel* cancels the shutdown.
- With an MS-DOS Prompt open, Windows 3.1x refuses to end and says so. The VM keeps running.
- Nothing is forced, even if the host asks for that.
- Program Manager does not save its settings on this way out, even with *Save Settings on Exit* checked.
- The Windows driver serves 386 enhanced mode. [HVDOS.COM](DOS.md) serves the standalone MS-DOS 6.22 prompt.

**The clock** is set when Windows starts and then once a minute, so a time set by hand does not last. To prevent that, turn
off *Time synchronization* in the VM's integration services. The driver takes the time zone from the difference between
the clock chip, which Hyper-V runs on the host's local time, and the UTC time the host sends. Time sync v4 also
uses the partition reference timestamp to compensate for delivery delay. Older hosts can use the legacy layout.
A host sync request triggers a new estimate of the time zone. Ordinary samples retain the existing estimate.

**The heartbeat** makes Hyper-V show the VM as OK.

What a Windows 11 host (hypervisor 10.0.26100) offers:

- Every VMBus version from 0.13 to 5.3 is accepted. The driver uses 4.0.
- 14 channels: mouse, keyboard, video, IDE and SCSI disk, shutdown, time sync, heartbeat, data exchange, backup,
  dynamic memory, remote desktop, and two for activation.
- Everything can be polled. Hyper-V delivers interrupts through the local APIC, which Windows 3.1x does not know, but a
  synthetic interrupt source in *polling* mode only fills in a page of memory, and ring buffers need no interrupt at all.

On another hypervisor, or none, the driver only does what the BIOS part does.

## Next
1. **Mouse in Windows DOS boxes and DOS graphics modes**, **keyboard**.
2. **Disk**, then perhaps network.

## Testing
- `HVTEST` (see the main README) also works with this driver: build it with `-i "TESTING=1"`. With an unmodified Windows 3.10
  kernel in QEMU, all its checks pass with the driver, and Windows stops at the first one without it.
- `-i "FAKE=1"` builds a driver with a make-believe host: its pointer opens Program Manager's File menu and then keeps
  moving. It also sets the clock two minutes ahead and sends a heartbeat. `FAKE=2` then turns the computer off after about
  10 seconds, `FAKE=3` restarts it. The screen part needs QEMU's standard VGA; it shows a copy of the video memory, in which only
  the lines are renewed that the driver reports, so a missed change can be seen. That tests everything from the ring buffer to Windows in any emulator.
- The debugging version of the Windows kernel reports a driver's mistakes on COM1, with the address. It found the worst bug so
  far: Windows calls a driver with the direction flag as the interrupted program left it.
- In Hyper-V at 1600x1200, with input from the host's `Msvm_SyntheticMouse`: the pointer landed on the exact pixel at every
  point tried, corners included. Clicks, double-clicks, dragging, DOS boxes, and leaving and restarting Windows work.
- The screen was tested at 1920x1080 in 32-bit colour, on a host that speaks version 3.5 of the video protocol, in Hyper-V's own
  viewer: menus, dialogs, an MS-DOS Prompt in full screen and in a window, leaving and restarting Windows, restart and shutdown.
- The pointer's shapes and positions were checked in QEMU, and the host accepts them. How it looks in the viewer has
  not been checked by eye yet. Colour pointers are not tested.
- The fake host in QEMU also passed restart at 1280x720 in 16-bit colour. This mode still needs a live Hyper-V check.
  Display drivers other than VBESVGA (v1.0-beta5) are untested.
- Shutdown, restart, the clock and the heartbeat were tested in the same VM: with nothing open, with an MS-DOS Prompt open,
  and with unsaved text in Notepad. The file system was intact after every shutdown. Turning off
  through ACPI works in Hyper-V and in QEMU.
- Not tested: a change to or from summer time while Windows runs, and saving or pausing the VM.
- Open: one time in six, the screen was garbled for a moment while a DOS box opened, with a mode of the BIOS. It could not be reproduced, and
  the cause is unknown.
- In a Generation 1 Hyper-V VM with one processor and 32 MB, the release and serial builds ran both the BIOS and
  VMBus paths on a local Windows 3.10 kernel without the built-in RDMSR workaround. Both showed 1920x1080 at 32 bpp,
  matched all seven host mouse coordinates and powered off on request. Heartbeat, shutdown and time synchronization
  reported OK. The serial build confirmed time sync v4 and VMBus unload. Retail media and Intel hosts remain untested.
- COM1 messages: `Set-VMComPort` connects the port to a named pipe. Do that with the VM off; on a running VM it fails and
  resets the VM.

The device ID 4856h ("HV") is not registered with anyone. The protocol comes from Microsoft's published hypervisor
specification and the message layouts in FreeBSD's Hyper-V drivers and in Microsoft's OpenVMM; no code was copied.
