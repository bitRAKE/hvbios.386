# HVDOS.COM for standalone MS-DOS 6.22

HVDOS is the resident DOS build of the unified Hyper-V driver. It shares the Windows driver's VMBus transport, channel and ring logic, HID mouse negotiation and event queue, integration service protocols, ACPI discovery and logging. The Windows build remains HYPERV.386 with HVWIN.DRV.

## Use

On a Generation 1 VM with one processor and 64 MiB static RAM, boot real-mode MS-DOS 6.22 with HIMEM.SYS. Leave EMM386 disabled and omit MOUSE.COM. Copy HVDOS.COM to C:\DOS and keep HVINFO.COM on PATH. Run HVDOS once at the standalone DOS prompt or after DOSKEY in the DOS branch of AUTOEXEC.BAT. Run HVINFO to see the channel log. Use HVINFO > LOG.TXT to save it.

If Windows starts automatically, place the HVDOS command after WIN /3 returns, where the standalone DOS menu choice also lands. Windows keeps its own driver. The DOS resident listens for INT 2Fh notifications 1605h and 1606h to disconnect before Windows takes over and reconnect on return. Starting HVDOS twice reports the existing instance. Reboot to remove it. To skip startup commands for recovery, press F5 at the DOS startup menu.

- DOS reports mouse coordinates, buttons, press and release counts, motion and callbacks through INT 33h. Text modes 0 through 3 and 7 have a software cursor. Default coordinates span 0..639 and 0..199. Clients can change the range. The keyboard and display still use the BIOS.
- The timer polls at the BIOS tick rate, approximately 18.2 Hz. The guest answers heartbeat and negotiates time synchronization. Clock changes are applied at a DOS shell idle point using DOS date and time services.
- Request Shut Down from Hyper-V while COMMAND.COM is idle. The driver checks the shell PSP during INT 28h, rejects power requests without a recent shell idle indication, and performs the disk flush and power action only at a shell idle point. Exit applications before shutdown. This check cannot establish that every resident utility has saved its data.
- Only use the driver with the tested real-mode memory layout. It needs 120 KiB of locked XMS, temporarily more during allocation. It selects a block with address bit 20 clear throughout, so masking A20 cannot redirect the ring buffers into conventional memory. It switches to a private 32-bit protected-mode stack for VMBus operations, then restores the real-mode environment. IRQ code calls no DOS functions.
- This is a subset of the DOS mouse interface. Graphics cursor drawing, wheel extensions, V86 memory managers, DOS extenders, synthetic keyboard, synthetic disk and networking are outside this build. DOS boxes inside Windows continue to use the Windows input path.

## Build with fasmg

Set INCLUDE to the fasmg packages\x86\include directory and the repository's dev\include and vxd directories. From vxd run

    fasmg hvdos.asm hvdos.com
    fasmg hvinfo.asm hvinfo.com
    fasmg ..\test\dosprobe.asm dosprobe.com

The project development floppy can also build all three from a DOS box under enhanced-mode Windows. The assembler needs DPMI. The resulting HVDOS.COM runs under plain DOS.

## Test

Use disposable guest disks. A normal QEMU TCG machine has no Hyper-V VMBus. The release driver reports this and returns without installing interrupt handlers. For a simulated host, assemble a separate test binary with

    fasmg -i "FAKE=1" -i "SERIAL=1" hvdos.asm sim.com

Run SIM followed promptly by DOSPROBE > MOUSE.BIN. The synthetic host moves, presses and releases the pointer. FAKE=2 requests shutdown near ten seconds and FAKE=3 requests restart. Keep those builds off normal guest disks. SERIAL=1 writes diagnostics to COM1.

For the live test, use the release or serial build and DOSPROBE > MOUSE.BIN. During the eleven-second probe move to both corners, press the primary button, drag, and release. Copy the file out after shutdown. Run python test/check_dos.py MOUSE.BIN --corners on the host. Omit --corners for the simulated host. Check HVINFO before WIN /3 and immediately after leaving Windows for a second set of channel announcements. Verify the guest reaches Off on a host shutdown request.
