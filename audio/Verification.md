# HV31 PCM verification

On 28 December 2026 the native Hyper-V socket path completed four playbacks on Generation 1 Hyper-V VMs. Each test VM had one virtual processor, 64 MiB static RAM and no network adapter. Tests used disposable copies of Win31-HyperV.vhd. The host companion ran in an ordinary desktop session. Temporary VM management and service registration ran elevated.

| Guest | Mono format | PCM bytes | Checksum | Time in waveOut | Last observed byte position before completion | Guest |
| --- | --- | ---: | --- | ---: | ---: | --- |
| Windows 3.1 enhanced | 11,025 Hz, 8-bit | 24,576 | 515638D4 | 2,235 ms | 24,369 | PASS |
| Windows 3.1 enhanced | 22,050 Hz, 16-bit | 26,460 | B69325EE | 625 ms | 25,882 | PASS |
| MS-DOS 6.22 standalone | 11,025 Hz, 8-bit | 24,576 | 515638D4 | 2,250 ms | 24,416 | PASS |
| MS-DOS 6.22 standalone | 22,050 Hz, 16-bit | 26,460 | B69325EE | 610 ms | 25,948 | PASS |

The first clip ran at startup. The second command ran about 45 seconds after VM start over the same accepted connection. Both transfers exceed the usable transmit ring size. The host logged byte position at roughly 5 ms intervals while waiting and observed WHDR_DONE with status zero on each clip. The position column is the last sample before completion. It does not count missing samples. These are playback times, including polling, and do not measure end-to-end latency. No microphone or independent output recording was used.

Each guest compared its checksum and tag with the host response and required success. The test used the automated client builds, which save results instead of displaying the normal dialog or console output. The host and guest logs are in the evidence directory of the ZIP. The initial Windows timer regression was fixed and the two Windows results above are from a fresh run after the fix.

## Additional checks

- Standalone DOS rejected a three-byte invalid WAV before transfer, then played CHECK.WAV on the same connection.
- A separate DOS boot with no companion returned "No Hyper-V audio connection". Hyper-V heartbeat remained active.
- The Win16 timer path was also exercised with a simulated delayed reply in QEMU. All four PCM results above used real Hyper-V sockets.
- Independent checksum calculations from the assembled pulse data and WAV sample bytes matched the table.
- Rebuilt socket drivers and automated players matched the tested guest files byte for byte. Normal builds without HVSOCK matched the existing repository driver binaries. The Win64 PE build timestamp and dependent PE checksum vary on reassembly.
- The test VMs were removed and the temporary service registration was removed. The original VM and VHD were left unchanged.

## Scope

The companion received PCM from the two dedicated clients. Compatibility with arbitrary Windows multimedia applications, direct DOS sound card access, concurrent playback, multi-VM service, long-running streams, live reconnect and transitions between DOS and Windows on a shared boot were outside these tests.

