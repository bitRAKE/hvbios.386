# HVWAVE.DRV for Windows 3.1

HVWAVE is an installable 16-bit waveform output driver for Windows 3.1 in 386 enhanced mode. It routes ordinary MMSYSTEM clients, including Windows system sounds, to the existing HV31HOST companion. The application does not need to know about Hyper-V.

```text
waveOut / sndPlaySound -> MMSYSTEM.DLL -> HVWAVE.DRV
    -> socket-enabled HYPERV.386 -> AF_HYPERV -> HV31HOST.EXE -> host waveOut
```

## Installation on a copy of Win31-622

The transfer floppy HVWAVE.vfd is a data disk. The package's bin folder contains the host tools. Use the tested Generation 1 configuration with one virtual processor, 64 MiB static memory and the existing unified driver installation. This driver has no DOS installation step.

1. In elevated 64-bit PowerShell at the extracted package root, register the socket service and obtain the test VM ID. Use the actual name of your VM.

   ```powershell
   .\bin\Register-HV31.ps1
   (Get-VM -Name 'Win31-Test').Id.ToString('B')
   ```

2. In a normal desktop PowerShell session start the listener and enter that ID with braces. Wait for `LISTEN HVA1` before booting. The host plays through the current default audio device.

   ```powershell
   $vmId = Read-Host 'VM ID including braces'
   .\bin\HV31HOST.EXE $vmId
   ```

3. Attach the transfer floppy. Boot the hard disk and press F5 when MS-DOS starts to bypass Windows and HVDOS. Check that the backup names below and HVWAVE.DRV are unused. Preserve any pre-existing versions separately. Run the following commands at the DOS prompt, checking each copy before continuing.

   ```bat
   COPY C:\WINDOWS\SYSTEM.INI C:\WINDOWS\SYSWAVE.BAK
   COPY C:\WINDOWS\SYSTEM\HYPERV.386 C:\WINDOWS\SYSTEM\HVPREWAV.BAK
   COPY A:\HYPERV.386 C:\WINDOWS\SYSTEM\HYPERV.386
   COPY A:\HVWAVE.DRV C:\WINDOWS\SYSTEM\HVWAVE.DRV
   EDIT C:\WINDOWS\SYSTEM.INI
   ```

4. Set or replace only the `wave` line under the existing `[drivers]` section. Preserve the timer, MIDI and other entries. Keep `device=hyperv.386` under `[386Enh]` and preserve the existing `mmsystem.dll` and `hvwin.drv` entries on the `[boot]` drivers line.

   ```ini
   [drivers]
   timer=timer.drv
   wave=hvwave.drv
   ```

5. Reboot into Windows 3.1 enhanced mode. Look for `ACCEPT VM matched` on the host. With sounds enabled the shell should play TADA.WAV. Try Sound Recorder or use **File > Run** in Program Manager to run `A:\HWWTEST.EXE`. The test assumes HVWAVE is wave device zero. It overwrites `C:\WAVETEST.LOG`, a small binary record beginning with PASS or FAIL. The host should show four additional records with `waveOut completion 0`. The program exits without a dialog.

Restore the two backup files to their original names from an F5 boot to roll back. Stop the companion. Use `.\bin\Register-HV31.ps1 -Remove` in elevated PowerShell only if the registration was created for this setup and other clients no longer need it.

## Driver behavior

* One output device, one open stream, mono integer PCM at 8,000 through 48,000 Hz. Eight-bit samples are unsigned and 16-bit samples are signed little-endian. No sample-rate conversion is performed. Check the format with WAVE_FORMAT_QUERY. Stereo, compression, recording, hardware volume, pitch and rate controls are unsupported.
* The driver exports DriverProc and wodMessage at 1 and 2. MMSYSTEM handles header preparation and page locking. Driver code and data are fixed and page locked while the periodic multimedia timer is active. Writes queue WAVEHDRs in order. The timer stages a private copy and sends up to eight 1,024-byte packets per tick. On completion the driver returns the original header pointer through DriverCallback. The code uses the new Win16 DDK records and 386 instructions in 16-bit segments.
* HVA1 acknowledges a complete record after host playback. A record holds up to 32 KiB. Position advances at acknowledgments in bytes, samples or milliseconds. The host opens and closes its output device for each record. Buffer boundaries can produce gaps. This first implementation is most useful for system sounds and short clips.
* Pause stops new records. A record already in flight can finish, including after reset. At 8 kHz 8-bit, one full record lasts about 4.1 seconds. Reset returns queued headers immediately, clears the position and drains an outstanding record from private storage. The timer may remain allocated until the next clean close or driver shutdown. A single header may use both loop flags. Loops spanning separate headers are unsupported.
* Without a connection at enumeration the driver reports zero devices. An invalid response, timeout or transport error returns the queued headers, leaves failed bytes out of position and disables further writes. A DONE notification releases buffer ownership and does not by itself establish successful playback. Check the host log. Restart the listener and guest after a transport failure.
* The older HVPLAY.EXE bypasses MMSYSTEM and shares the same connection. Avoid using it while the native driver is active. There is no guest mixer, stream multiplexing or automatic reconnect. The host registration is shared, and HV31HOST accepts a single specified VM.

## Development and testing

From the repository root (source in the ZIP), run the following.

```powershell
$fg = 'C:\git\~tgrysztar\fasmg'
.\audio\Build.ps1 -FasmgRoot $fg -Destination .\build\audio
python tools\make_floppy.py .\build\HVWAVE.vfd .\build\audio\HYPERV.386 .\build\audio\HVWAVE.DRV .\build\audio\HWWTEST.EXE
```

The production build uses the existing host and socket-enabled VxD. The test is a standard MMSYSTEM application with CALLBACK_TASK. An executable's code segment cannot serve as a Win16 multimedia function callback. That callback type requires a fixed DLL code segment.

To exercise the Windows API in QEMU, assemble a separate test-only driver and optionally the longer loop test. Copy these files into a disposable QEMU image with the same SYSTEM.INI wave entry. Preserve the QEMU image's existing boot and display drivers. Only the Hyper-V image needs HYPERV.386.

```powershell
$env:INCLUDE = "$fg\packages\x86\include;$PWD\dev\include;$PWD\vxd"
& "$fg\core\fasmg.exe" -i QEMU_TEST=1 audio\hvwave.asm .\build\HVWAVE.DRV
& "$fg\core\fasmg.exe" -i STRESS=1 audio\hwwtest.asm .\build\HWWTEST.EXE
```

Use QEMU's `-debugcon file:q.pcm`. The fixture emits the full wire stream to port E9h and simulates delayed acknowledgments. It does not provide audio or an actual Hyper-V socket. Inspect the saved guest log and capture with `python test\check_wave.py WAVETEST.LOG --qemu q.pcm` and add `--stress` for the loop test. For the no-device check use the production driver in QEMU and assemble the test with `-i NOHOST=1` instead. Never deploy the QEMU_TEST build on Hyper-V.

For the real socket run, capture the companion's stdout as ASCII or UTF-8. Use `python test\check_wave.py WAVETEST.LOG --host host.log`. The verifier checks callbacks, byte position, the four known PCM vectors and the host status. The complete native run is documented in WaveTest.md.
