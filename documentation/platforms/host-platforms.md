# Host Platforms

**Current as of 2026-12-17.** One page for every host the project builds on. It replaces the separate Fedora, Debian and Windows 11 notes ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md) phase P5; the old notes are archived: [Fedora](../archive/platforms/fedora_to_2026-12-17.md), [Debian](../archive/platforms/debian_to_2026-12-17.md), [Windows 11](../archive/platforms/windows-11_to_2026-12-17.md)). Build commands, presets and play mode are in [build instructions](../development/build-instructions.md). Beginners on Windows: the [Beta B3 Windows Setup Guide](Beta_B3_Windows_Setup_Guide.md).

| Host | Host C99 build and CTest | PowerPC PEF cross-build | DingusPPC with Copland | CI on every push |
| --- | --- | --- | --- | --- |
| Fedora 45 (`x86_64`), the main development host | `VERIFIED` | `VERIFIED` (`powerpc64-linux-gnu-gcc -m32 -mcpu=601`) | `VERIFIED` | Yes |
| Debian 12 (`x86_64`) | `VERIFIED` (2026-11-22) | `VERIFIED` (`powerpc-linux-gnu-gcc`) | `VERIFIED` (2026-11-22) | Ubuntu runner |
| Windows 11 | `VERIFIED` in CI (MSVC, Windows Server 2022 runner); not yet run on a Windows 11 desktop | Under WSL 2 | Under WSL 2 (Ubuntu 24.04), per the setup guide | Yes (MSVC) |

## Fedora 45

Verified with GCC 16.2.1, `powerpc64-linux-gnu-gcc` 16.2.1 (`-m32 -mcpu=601`) and CMake 4.3.0. It builds the host targets (`Release` and `Debug`), all 18 PowerPC 601 PEFs (`make pef`), the CTests, the Python fixtures and DingusPPC.

```bash
sudo dnf install -y gcc gcc-c++ cmake make git python3 gcc-powerpc64-linux-gnu binutils-m68k-linux-gnu qemu-user-static-ppc SDL2-devel xorg-x11-server-Xvfb xdotool ImageMagick hfsutils
make check    # host Release build + CTest + the 18 PEFs + lint + docs
make debug    # host Debug build + CTest + the 18 PEFs
```

The `Makefile` picks `powerpc-linux-gnu-gcc` when it is present (Debian) and otherwise `powerpc64-linux-gnu-gcc -m32` (Fedora). No PowerPC `libc` headers are needed, because `source/copland/` compiles with `-ffreestanding`.

`binutils-m68k-linux-gnu` assembles the Blue Box's small 68K stubs (`source/copland/system/m68k/*.s`) into C headers under `build/gen/m68k/` (owner decision 2026-12-19: generated, never committed). Without it, `make pef` builds the other PEFs and prints a loud SKIP for `68kExceptionVectors.pef`, and the CST guest programs and the 68K run-time probe are skipped.

## Debian 12 and Ubuntu

Verified on Debian 12 with GCC 12.2.0, `powerpc-linux-gnu-gcc` 12.2.0 and CMake 3.25.1. CI builds on Ubuntu.

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake git python3 libsdl2-dev gcc-powerpc-linux-gnu binutils-m68k-linux-gnu xvfb xdotool imagemagick
make check
make debug
```

`binutils-m68k-linux-gnu` is in Ubuntu 24.04's universe component (2.42) and is installed by CI. Whether Debian 12 ships it has not been checked; without it, `make pef` skips `68kExceptionVectors.pef` loudly, as on Fedora.

## Windows 11

- **To run Copland:** use WSL 2 with Ubuntu 24.04, as the [Beta B3 Windows Setup Guide](Beta_B3_Windows_Setup_Guide.md) describes step by step.
- **Native build of the host library (MSVC):** this needs Visual Studio 2022 or its Build Tools, with "Desktop development with C++" and the Windows 11 SDK, plus CMake 3.20 or later. vcpkg is needed only to build DingusPPC's SDL2 dependencies natively.

  ```powershell
  cmake --preset windows-msvc-x64
  cmake --build --preset windows-msvc-x64
  ctest --test-dir build/windows-x64 -C Release --output-on-failure
  ```

- **Limits:**
  - There is no PowerPC cross-compiler under MSVC, so `make pef` runs in WSL 2.
  - The test harness and play mode reach the emulator's serial port through a Unix socket and use X11. A native Windows run would need a TCP or named-pipe serial link in DingusPPC.

## The emulator, on every host

DingusPPC is built from mist64's `copland-boot` fork at `8dcac6f` with `tools/scripts/dingusppc_copland.patch` applied, using CMake (`-DCMAKE_BUILD_TYPE=Release`). The fork needs its `capstone` and `cubeb` submodules. For sound, the headers of PulseAudio or ALSA must be installed **before** `cmake` runs (Fedora: `pulseaudio-libs-devel` or `alsa-lib-devel`; Ubuntu: `libpulse-dev` or `libasound2-dev`). Without them the build succeeds and the emulator stays silent; its log then says `Could not initialize Cubeb library`. Put the ROMs in `assets/rom/` and the disk images in `assets/disk-images/`; neither is ever committed. The 7500 ROM is `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` (SHA-256 `098b588dbe12…`). The other machines' ROMs are listed in the [hardware model](../architecture/hardware-model.md).

### Log-and-continue breakpoints (`--log-break`)

The patch adds breakpoints that record the CPU state and keep running. They are off by default and cost nothing when off: `ppc_exec()` tests one flag on entry and otherwise runs the same loop as before. Setting `--log-break` makes it run a separate copy of the loop that checks the PC before each instruction (a 256-byte table first, then the address list). Use it for a live look at a hot code path without stopping the guest.

| Option | Meaning |
| --- | --- |
| `--log-break ADDR[,ADDR...]` | Hex guest addresses (`0x` optional). Matching is on the effective PC, the address the CPU sees, before the instruction at it runs. A per-process or per-fragment address therefore matches in every process that executes it. |
| `--log-break-file PATH` | Where records go. Default `dingusppc_logbreak.log` in the working directory, next to `dingusppc.log`. The file is opened for append and flushed after each record. |
| `--log-break-dump ADDR:LEN[,...]` | Memory to add to every record. ADDR and LEN are hex, LEN is 1 to 0x100. An effective address; bytes that cannot be read are written as `??`. |
| `--log-break-max N` | Records per address (default 16, 0 = no limit). When an address reaches N it writes a `LIMIT` line and is no longer checked. |

It works in the normal run mode (`-r`); the built-in debugger's own stepping paths ignore it. Reads go through the debugger's safe path and never fault the guest. Only RAM and ROM are read, never device registers.

Each record is a block of lines that start with `LB rec=<n>`, so `grep 'rec=7 '` pulls out one record:

```
LB rec=<n> hit=<k> addr=<pc> icycles=<count>
LB rec=<n> GPR r0=... r1=... (four lines of eight)
LB rec=<n> SPR lr= ctr= cr= xer= msr= srr0= srr1=
LB rec=<n> BC n=<0..7> sp= back= lr=      (back chain from r1; lr = saved LR at 8(sp))
LB rec=<n> MEM addr= len= hex=            (one line per --log-break-dump entry)
LB rec=<n> END
```

The back chain stops at 8 frames, at a back pointer that does not grow, or at an unreadable frame (`BC n=<k> sp=... unreadable`).

Memory is read with the CPU's translation state at the moment of the hit. At an exception vector (MSR IR/DR off) the kernel stack's effective address is therefore not translated, and the back chain shows `unreadable`; set the breakpoint on the handler's later, translated code for a back chain. Checked on a live boot on 2026-12-21 (`pm7500` golden `78069901…`, run `20261221_073540_cmp_20261221_073540_vec`): `--log-break 900,500 --log-break-max 3 --log-break-dump 900:10` wrote six records with the kernel's `SRR0`/`SRR1` and the vector's code (`7c7343a6`, `mtspr SPRG3,r3`), and the boot reached the desktop in the same time as without the option (57.4 s against 57.3 s).
