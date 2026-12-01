# QEMU m68k build for the 68K System 7.5.5 reference (Beta B3)

The 68K reference machine is QEMU's `q800` (Macintosh Quadra 800, MC68040). It runs System 7.5.5 so that Copland's 68K compatibility can be compared against a native 68K Mac. This folder builds the QEMU it uses.

## What is changed

There is one patch: `qemu-8.2.9-q800-icount-no-calibration-hack.patch`, against `hw/misc/mac_via.c`.

**The problem.** Stock QEMU's q800 VIA1 overwrites the ROM's timer calibration after boot. It replaces the low-memory globals `TimeDBRA` (0x0D00) and `TimeSCCDB` (0x0D02) with fixed values: a real Quadra 800's numbers multiplied by 3, i.e. `0x2A00*3` and `0x079D*3`. It also adds jitter to the VIA T2 timer during A/UX calibration. Upstream does this because a free-running emulator executes the calibration loops too fast for them to produce usable numbers.

**Why the override is wrong for this machine.** The reference machine runs with `-icount shift=6,sleep=on,align=on`. In that mode every guest instruction is 64 ns of guest time, which is about 15.6 M instructions/s, locked to real time. The ROM's own calibration is therefore meaningful. The stock override would then misstate the machine's speed by about 2×, making Toolbox delay loops wait about twice as long as intended, and tools such as TattleTech report a fake "129 MHz".

**What the patch does.** When `-icount` is active, it skips that override entirely. Without `-icount`, behaviour is identical to upstream.

## Source

- `qemu-8.2.9.tar.xz` from <https://download.qemu.org/>
- SHA-256 `ab52db09c34feea88b15c704ddd5f01dded35b959d65f0aeb97031e1ba165e69`. The Containerfile checks this.
- GPG signature verified on 2026-12-01: "Good signature from Michael Roth", key `CEAC C9E1 5534 EBAB B82D 3FA0 3353 C9CE F108 B584`.

## Build

The tarball is not committed. Put it and the patch in a build-context directory, then run:

```bash
podman build -t localhost/s755-qemu68k:8.2.9-cal -f tools/qemu-m68k/Containerfile <context-dir>
```

The build is rootless and runs inside Fedora 40. It produces `/opt/qemu-copland/bin/qemu-system-m68k` in the image.

## Verification (2026-12-01)

Each configuration was booted from the same disk with System 7.5.5. The values are low-memory reads through the QEMU monitor:

| Build, mode | TimeDBRA (0xD00) | TimeSCCDB (0xD02) | TimeSCSIDB (0xB24) | TattleTech 2.84 "CPU Speed" |
| --- | --- | --- | --- | --- |
| Stock Fedora 8.2.9, free-running | 0x7E00 (faked) | 0x16D7 (faked) | 0x202B | 129.02 MHz (fake) |
| Stock Fedora 8.2.9, `-icount shift=6` | 0x7E00 (faked) | 0x16D7 (faked) | 0x1E63 | 129.02 MHz (fake; TattleTech run at shift=5, same TimeDBRA) |
| **Patched, `-icount shift=6`** | **0x3CC6 = 15,558** | **0x1E63 = 7,779** | **0x1E63 = 7,779** | **62.23 MHz** |
| Real Quadra 800 (values from QEMU's source) | 0x2A00 = 10,752 | 0x079D = 1,949 | — | ≈43.0 MHz by the same formula |

What the table shows:

- **Simple CPU loops run about 1.45× a real Quadra 800 at shift=6.** That is the closest available setting: shift=7 would be 0.73×.
- **Loops that touch I/O chips run comparatively faster than on real hardware** (SCC: about 4×). A real Mac adds bus wait states on those accesses; QEMU counts every access as a single instruction.
- **The guest clock tracks real time** when `align=on` is set.

## Use

The reference machine's `boot.sh` runs this image in podman. The ROM (Quadra 800, checksum F1ACAD13) and all disk images are local-only and are never committed.
