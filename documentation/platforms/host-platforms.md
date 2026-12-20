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

`binutils-m68k-linux-gnu` assembles the Blue Box's small 68K stubs (`source/copland/system/m68k/*.s`) into C headers under `build/gen/m68k/` (owner decision 2026-12-19: generated, never committed). Without it, `make pef` builds the other 17 PEFs and prints a loud SKIP for `68kExceptionVectors.pef`.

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

DingusPPC is built from mist64's `copland-boot` fork at `8dcac6f` with `tools/scripts/dingusppc_copland.patch` applied, using CMake (`-DCMAKE_BUILD_TYPE=Release`). The fork needs its `capstone` and `cubeb` submodules. Put the ROMs in `assets/rom/` and the disk images in `assets/disk-images/`; neither is ever committed. The 7500 ROM is `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` (SHA-256 `098b588dbe12…`). The other machines' ROMs are listed in the [hardware model](../architecture/hardware-model.md).
