# Windows 3.1 native waveOut verification

Tested 29 December 2026 on disposable copies of the Win31-622 images. Both used 64 MiB RAM and one virtual processor. The guest had MMSYSTEM.DLL and TIMER.DRV, with wave=hvwave.drv under [drivers]. The test ran automatically from WIN.INI. The regular Hyper-V host listener ran without elevation in the desktop session.

## Generation 1 Hyper-V

One AF_HYPERV connection matched the disposable VM ID. The same connection carried Windows system sounds and all four application buffers. The existing host and VxD transport sources were unchanged. Every entry below returned waveOut completion status zero.

| Source | PCM bytes | Mono sample rate | Bits | HVA1 checksum | Host playback ms |
| --- | ---: | ---: | ---: | --- | ---: |
| Windows startup, TADA.WAV | 27,760 | 22,050 | 8 | 10C80C0A | 1,265 |
| HWWTEST first buffer | 24,576 | 11,025 | 8 | 515638D4 | 2,235 |
| HWWTEST second buffer | 4,096 | 11,025 | 8 | 28AB1C6B | 391 |
| HWWTEST first buffer | 24,576 | 22,050 | 16 | 90C48350 | 578 |
| HWWTEST second buffer | 4,096 | 22,050 | 16 | 486241A8 | 110 |
| Windows shutdown, CHIMES.WAV | 15,876 | 22,050 | 8 | EC06B95B | 734 |

An independent reader extracted the PCM bytes of both WAV files from the test disk and verified the rate, sample width, size and checksum against the host log. Host playback time includes completion polling. Guest timer intervals differed from host time and should not be used for latency measurements. No microphone or independent acoustic recording was made.

## Windows API checks

The HWWTEST application uses only public Win16 APIs. It identified the device, rejected stereo, queried formats, opened through WAVE_MAPPER and prepared two buffers. It paused, queued both headers, checked that close refused the queued stream, restarted and verified completion in order. Position matched the expected bytes, samples and milliseconds. Another paused write followed by reset returned the outstanding header and cleared position. Both headers were unprepared and the device closed. Each format required one OPEN, three DONE and one CLOSE callback with the correct handle and header pointers. Both passes succeeded on Hyper-V and QEMU.

The 19-byte guest log consists of seven ASCII status bytes, four byte counters (open, done, close, mismatch), a WORD error code, a WORD guest elapsed time and a DWORD byte position. The normal successful prefix is PASS 2S. Each stage must pass before the next runs. The record stores the final stage's counters.

## QEMU

* A test-only transport fixture emitted full HVA1 records to a debug port and supplied delayed replies. The captured 85,224 bytes included five records, each with a 24-byte header. Their tags, rates, lengths, sample widths and independently computed checksums matched the first five Hyper-V records.
* The stress variant queued a 49,152-byte header with a two-pass loop, then a 4,096-byte header. The application verified a 102,400-byte position and three returned headers including reset. The capture showed both 32,768 + 16,384 splits, followed by the last buffer. The capture also included the startup WAV.
* A separate QEMU boot with the shipping driver and no Hyper-V endpoint enumerated zero output devices. QEMU did not provide a real Hyper-V socket or establish host audio playback.

The ZIP includes logs and the checksum verifier. The QEMU captures contain the Windows startup sample and are omitted. The virtual machines used disposable disks. The temporary Hyper-V VM and registration were removed. Both original images were verified unchanged.

## Reproduction

The tested assembler was fasmg g.l8vn, checkout e888130. The driver uses the project's DDK16, MMDDK, MMSYSTEM, NE and wire headers with the x86 toolkit's cpu/80386.inc in 16-bit mode and macro/struct.inc. See WaveOut.md for the build and deployment commands. HYPERV.386, HVWAVE.DRV and HWWTEST.EXE were compared with the files on the tested Hyper-V image. The ZIP contains the exact HV31HOST.EXE used in testing. Reassembling the Win64 PE may change its timestamp and checksum.

Run the included evidence check from the package directory.

```powershell
python source\test\check_wave.py evidence\hyperv.log --host evidence\host.log
```

This verification covers the listed formats, queue operations and system sounds. It does not establish gapless playback, precise mid-buffer pause, recovery from a disconnected host or compatibility with every Windows application.
