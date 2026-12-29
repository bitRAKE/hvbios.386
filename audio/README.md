# Hyper-V socket audio for Windows 3.1 and DOS 6.22

For native Windows application playback see [HVWAVE.DRV installation and usage](WaveOut.md) and [waveOut verification](WaveTest.md). The native driver shares the host and VxD with the direct clients below.

This optional build sends short mono PCM clips from a Win16 application or a real-mode DOS program to the Windows host. The Win64 console companion plays them on the default wave output device in the current desktop session. The drivers, clients and host are written in fasmg. PowerShell handles building and host registration.

```text
HVPLAY.EXE -> HYPERV.386 --+
                           +-> VMBus socket -> HV31HOST.EXE -> waveOut
HVPLAY.COM -> HVDOS.COM ---+
```

Use one client at a time. The direct players use a private interface. Ordinary Windows applications can use HVWAVE.DRV through MMSYSTEM. Sound Blaster port emulation, recording, mixing and gapless streaming are outside this implementation.

## Try the packaged build

Use a **copy** of the existing Generation 1 guest with the unified driver already configured. The tests used one vCPU and 64 MiB static RAM. The package contains a host program in `bin` and a nonbootable transfer floppy `HV31PCM.vfd`. The floppy holds the two guest drivers, two players and a test WAV. No network adapter is needed.

1. On the host, open **64-bit PowerShell as administrator** in the extracted package directory. Register the service once and get the intended VM's ID. Replace the example VM name.

   ```powershell
   .\bin\Register-HV31.ps1
   (Get-VM -Name 'Win31-Test').Id.ToString('B')
   ```

2. Open **ordinary PowerShell** in the same folder in your desktop session. Paste the ID including braces when prompted. Keep this window open. Check for `LISTEN HVA1` **before** booting with the new drivers.

   ```powershell
   $vmId = Read-Host 'Paste the VM ID including braces'
   .\bin\HV31HOST.EXE $vmId
   ```

3. Attach the VFD to the VM's floppy drive. Start from the hard disk and press F5 at MS-DOS startup to skip startup commands. Check that Windows and HVDOS are unloaded. On the existing Win31-622 layout, first make sure the two backup names are unused, then run these commands **once**. Stop on any copy error.

   ```bat
   COPY C:\DOS\HVDOS.COM C:\DOS\HVDOS.BAK
   COPY C:\WINDOWS\SYSTEM\HYPERV.386 C:\WINDOWS\SYSTEM\HYPERV.BAK
   COPY A:\HVDOS.COM C:\DOS\HVDOS.COM
   COPY A:\HYPERV.386 C:\WINDOWS\SYSTEM\HYPERV.386
   ```

   Confirm overwrites only for the two driver destinations. Keep the existing `device=hyperv.386` under `[386Enh]` in SYSTEM.INI and the existing HVWIN.DRV. Standalone DOS uses HIMEM.SYS without EMM386 or a second mouse driver. Its startup branch runs `C:\DOS\HVDOS.COM` once. The socket build reserves 168 KiB of XMS, 48 KiB more than the normal DOS build.

4. Reboot from the hard disk. Choose Windows 3.1 in 386 enhanced mode or standalone DOS. Check for `ACCEPT VM matched`. Use Program Manager's **File > Run** for Windows and the real DOS prompt for DOS. Specify the extension because the players share a base name.

   | Guest | Built-in two pulses | WAV file |
   | --- | --- | --- |
   | Windows 3.1 | `A:\HVPLAY.EXE` | `A:\HVPLAY.EXE A:\CHECK.WAV` |
   | MS-DOS 6.22 | `A:\HVPLAY.COM` | `A:\HVPLAY.COM A:\CHECK.WAV` |

   Expect `PASS PCM checksum and playback completion` in the guest and `waveOut completion 0` in the console. The pulses have checksum `515638D4` and the supplied WAV has checksum `B69325EE`. Leave the listener running and boot the other menu entry to test the second driver separately.

5. To roll back, boot with F5 again and restore both .BAK files to their original paths. Stop the companion with Ctrl+C. To remove a registration made by this helper, run `.\bin\Register-HV31.ps1 -Remove` in elevated PowerShell. The helper checks the registration name before removal.

### Troubleshooting

- **No Hyper-V audio connection** means no usable channel. Check the VM ID, guest driver version, registration and listener, then reboot the guest. Each driver attempts one connection at VMBus startup. There is no background reconnect. A timed-out or interrupted clip can leave the connection out of sync. Restart both ends in that case.
- For a custom file, pass one unquoted 8.3 path to a standard RIFF/WAVE PCM file, mono, unsigned 8-bit or signed little-endian 16-bit, 8,000 through 48,000 Hz. The **whole file** must fit in 49,152 bytes. The parser expects the format chunk before the data chunk. Missing, unreadable and unsupported files share the format error.
- If the checksum passes but you hear nothing, check the host default output and application volume. Success confirms buffer completion through the audio API. The guest cannot check speakers or volume.
- One companion binds the service and services one guest connection at a time. It checks the peer VM ID before reading any PCM. Every program with access to the guest API shares this stream. Use with a trusted guest.

## Build from source

From the source root, point the script at a fasmg checkout containing `core\fasmg.exe` and `packages\x86\include`. The release ZIP puts that source root under `source`. The build does not install anything.

```powershell
.\audio\Build.ps1 -FasmgRoot 'C:\git\~tgrysztar\fasmg' -Destination .\build\audio
```

This defines `HVSOCK=1` for both drivers. Omit the definition for ordinary driver builds. Use `-Automatic` with a separate destination to replace the players' UI with result files. The built-in tests write `C:\WINPCM.TXT` or `C:\DOSPCM.TXT`. A file argument writes `C:\WAVLOG.TXT` on either system. Copy results before repeating a test. The host and drivers are the same in both modes.

## Programming interface

Get the far entry point with INT 2Fh, AX=1684h, BX=4856h, ES:DI initially zero. Reject a null pointer. Use the protected-mode entry from Win16 or the resident real-mode entry from standalone DOS. Probe AX=9 before sending. See `audio/hvplay.asm` for a complete caller.

| AX in | Operation | AX out |
| --- | --- | --- |
| 9 | Query the local channel | 5348h when ready |
| 7 | Copy CX bytes from ES:DI, 1 through 1024, within one segment | 1 queued, 0 retry, FFFFh unavailable or invalid |
| 8 | Read one reply byte | 0 through FFh data, 100h retry, FFFFh closed |

The channel uses a guest-initiated TL connect to `31445541-facb-11e6-bd58-64006a7986d3`. The driver matches the offered service and guest endpoint, opens a pair of six-page rings and carries in-band pipe data. Each direction has 20 KiB for packets after its index page. The guest buffers up to 256 bytes of replies. An oversized reply or malformed pipe header closes the local receive path. The socket is a byte stream. Packet boundaries have no framing significance.

The application protocol is defined in `dev/include/wire.inc`. All fields are little-endian DWORDs. Send a 24-byte header with ASCII `HVA1`, caller tag (WIN1, DOS1 or a native waveOut sequence number), PCM byte count, sample rate, bits per sample and checksum, followed by the raw mono samples. The host permits 1 through 65,536 bytes with complete samples. Compute the checksum from zero by rotating left five bits and adding the next unsigned byte modulo 2^32 for each byte. The host rejects malformed or mismatched input by closing the stream.

Wait for the 16-byte reply containing `ACK1`, echoed tag, status and calculated checksum before starting another clip. Status zero requires successful playback completion. A nonzero value reports a wave output error or FFFFh for playback timeout. Idle connections can wait indefinitely between clips. The host limits individual blocking transfers within a clip to 15 seconds and waits up to 12 seconds for playback. The guest retries with a Win16 message timer or DOS interrupt wait and a 15-second deadline.

For protocol background see [Microsoft's Hyper-V socket guide](https://learn.microsoft.com/en-us/windows-server/virtualization/hyper-v/make-integration-service) and the Linux [Hyper-V socket transport](https://github.com/torvalds/linux/blob/master/net/vmw_vsock/hyperv_transport.c) and [VMBus definitions](https://github.com/torvalds/linux/blob/master/include/linux/hyperv.h).

