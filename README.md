# Copland OS — Reverse Engineering, Emulation & Restoration

Research, reverse engineering, C99 PowerPC 601 CFM PEF reconstruction, and reproducible DingusPPC emulation for **Apple Mac OS Copland (D11E4, June 1996)**.

> Apple ROMs, Copland disk images and other Apple binaries are **not** part of this repository. You need your own copies to run anything in the emulator.

## Download the Golden Patcher (preview)

The Golden Patcher makes a Copland start-up disk for your Power Macintosh (through a BlueSCSI adapter) or for an emulator, from your own copy of the D11E4 release. It includes no Apple or Copland files: you need your own `Copland D11E4.sit` and your Macintosh's ROM.

**[Windows](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Golden-Patcher-Windows-x64.zip)** (10 or later, 64-bit) · **[Mac OS X](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Golden-Patcher-Mac-OS-X-arm64.zip)** (15 or later, Apple silicon) · **[Linux](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases/latest/download/Golden-Patcher-Linux-x86_64.tar.gz)** (x86_64, GTK 4.10 or later)

The downloads are not signed, so Windows and Mac OS X ask once before the first start; the README in each download says how. This is a preview: the Windows and Mac OS X downloads have not yet built a disk on a real Windows PC or Mac. [All releases](https://github.com/SamwiseMerriadoc/Copland-Revamped/releases) · [How the patcher works](tools/golden-patcher-proto/README.md)

## Current Status

- **Stage:** **Beta B4 ("Appalachia") — OPEN** since 2026-12-08: hardware parity across more Power Mac models, isolation and soak verification; its exit gate is the Python removal of [ADR-0009](documentation/decisions/architecture-decision-records/ADR-0009-python-deprecation-and-native-tooling.md) ([roadmap](documentation/mvp/roadmap.md)). Beta B3 ("Piedmont", 68K compatibility and System 7.5.5 applications) closed 2026-12-08 ([ADR-0010](documentation/decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)); Beta B2 ("Outer Banks") and Beta B2-S are closed ([ADR-0008](documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)).
- **Latest details:** [Current Status](documentation/progress/current-status.md) · [Development Log](documentation/progress/development-log.md) · [Failure Ledger](documentation/failures/LEDGER.md)

### Verified capabilities

**Patched Apple Copland D11E4 binaries (live emulation):**

- **Three emulated machines boot Copland to the Finder** and pass the full B3 Copland Stress Suite (CST-01…15, [specification](documentation/testing/CST_Suite_Specification.md)) with 0 unexpected faults: Power Mac 7500 (`pm7500`, Open Firmware 1.0.5), Beige G3 (`pmg3dt`, Open Firmware 2.0f1) and Power Mac 7100/80 (`pm7100`, no Open Firmware). Latest full pass on all three: 2026-12-08 (the B3 release images). The Beige G3 now reports itself as a Power Mac G3 (Gestalt 510).
- **Blue Box (classic 68K environment):** System 7.5.5-era programs are compared side by side with two native System 7.5.5 reference machines (DingusPPC Power Mac 7500 and QEMU Quadra 800). A crashing 68K program ends with the native "unexpectedly quit" alert, as on 7.5.5 ([F-24](documentation/failures/F-24_blue-box-68k-bus-error.md)). The seven programs of the comparison set — ClarisWorks, HyperCard, MacDraw Pro, Disinfectant, TattleTech, ResEdit and Lemmings — launch, work and quit on `pm7500` and `pmg3dt` with no task halts (2026-12-08); failures FBB-1 to FBB-11 are cleared ([failure ledger](documentation/failures/LEDGER.md)). Known differences that remain (HyperCard's System menu, a late Finder repaint) are carried into B4.
- **More RAM (2026-12-07):** the images boot with up to 1024 MB (Power Mac 7500/7200/8500 image) and 768 MB (Beige G3 image), the machines' maximums ([F-28](documentation/failures/F-28_pci-boot-above-340mb.md), [F-29](documentation/failures/F-29_pci-high-ram-lock-ids.md)).
- **In progress (B4):** more Power Mac models. The 6100, 7100, 8100, 7200, 7500, 8500 and 9500 families, including the Performa 611x, boot to the Finder and report their own machine type (2026-12-07). Known limitation: on a 6100 with two SIMM banks, a disk DMA transfer that crosses the banks aborts in the emulator, so the 6100/66 AV and DOS were verified at 32 MB.
- **USB storage:** a USB mass-storage volume on the emulated OHCI card mounts on the Finder desktop (`pmg3dt`, 2026-12-08); copying, eject and `pm7500` are B4 work.

**The project's own code:**

- **C99 PowerPC 601 PEF toolchain:** `elf2pef.py` v3.5 (CFM entry thunks, [ADR-0007](documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)) builds **12** PEF libraries, among them `68kExceptionVectors` (68K exception handlers for the Blue Box), `GestaltHardware`, a rebuilt `BlockStorageServer`, `B2S_Drivers`, `BSUSBMassStorage` and `LocalDiagnostics`.
- **DingusPPC extensions** ([tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch)): Beige G3 boot fixes, a PCI OHCI USB controller, and the Power Mac 7100 memory layout and interrupt mode.
- **ABI-shape stubs not yet live-replaced in NuKernel:** `PageAllocator`, `PoolAllocator`, `ServerMgr`, `ProcessServer`, `FrameBufferServer`, `DeviceManagerServer` and others remain freestanding C99 reconstructions pending live verification.

## Supported Host Platforms

| Platform | Host C99 Build & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation | Guide |
| --- | --- | --- | --- | --- |
| **Fedora 45 (`x86_64`)** | **VERIFIED** (main development host) | **VERIFIED** (`powerpc64-linux-gnu-gcc -m32`) | **VERIFIED** | [Host Platforms: Fedora](documentation/platforms/host-platforms.md#fedora-45) |
| **Debian 12 (`x86_64`)** | **VERIFIED** (2026-11-22) | **VERIFIED** | **VERIFIED** | [Host Platforms: Debian](documentation/platforms/host-platforms.md#debian-12-and-ubuntu) |
| **Windows 11** | **VERIFIED in CI** (MSVC, Windows Server 2022 runner, every push); not yet run on a Windows 11 desktop | Under WSL 2 | Under WSL 2 (Ubuntu 24.04) | [Beta B3 Windows Setup Guide](documentation/platforms/Beta_B3_Windows_Setup_Guide.md) · [MSVC notes](documentation/platforms/host-platforms.md#windows-11) |

## Quick Start

```bash
make info     # Check installed CMake, GCC, the PowerPC cross-compiler and Python
make check    # Build host libraries, run CTest and unit tests, build the 12 PEFs, lint, check docs
make debug    # Build the Debug configuration
make clean    # Remove build/ outputs
```

With your own ROMs and images in `assets/` (see the [build instructions](documentation/development/build-instructions.md)), the stress suite runs one machine at a time:

```bash
python3 tests/b3_stress_suite/run_cst.py --machine pm7500
```

## Documentation & Contribution

- **Documentation Index:** [documentation/README.md](documentation/README.md)
- **Architecture & ADRs:** [Architecture Overview](documentation/architecture/overview.md) | [ADRs](documentation/decisions/architecture-decision-records/README.md)
- **Roadmap & Progress:** [Roadmap](documentation/mvp/roadmap.md) | [Current Status](documentation/progress/current-status.md)
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) | [AGENTS.md](AGENTS.md)

## License

The project's own code and documentation are released under the [MIT License](LICENSE). Third-party software the project builds on (for example the DingusPPC emulator, see [third_party/README.md](third_party/README.md)) keeps its own licence. In particular, [tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch) modifies DingusPPC and is therefore licensed under the GNU GPL v3.0, not MIT. The end-user patcher prototype in [tools/golden-patcher-proto](tools/golden-patcher-proto/README.md) links GNU libhfs and is therefore licensed under the GNU GPL v2.0 or later ([COPYING](tools/golden-patcher-proto/COPYING)), not MIT. Apple ROMs, Copland disk images and other Apple software are not part of this repository and are not covered by this licence.
