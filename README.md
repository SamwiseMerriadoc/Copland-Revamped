# Copland OS — Reverse Engineering, Emulation & Restoration

Research, reverse engineering, C99 PowerPC 601 CFM PEF reconstruction, and reproducible DingusPPC emulation for **Apple Mac OS Copland (D11E4, June 1996)**.

> Apple ROMs, Copland disk images and other Apple binaries are **not** part of this repository. You need your own copies to run anything in the emulator.

## Current Status

- **Stage:** Beta B2 ("Outer Banks") and Beta B2-S are closed ([ADR-0008](documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md)). **Beta B3 ("Piedmont") — OPEN**: 68K compatibility and System 7.5.5 applications ([closure gates](documentation/progress/blockers.md)). Next: Beta B4 ("Appalachia") — see the [roadmap](documentation/mvp/roadmap.md).
- **Latest details:** [Current Status](documentation/progress/current-status.md) · [Development Log](documentation/progress/development-log.md) · [Failure Ledger](documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md)

### Verified capabilities

**Patched Apple Copland D11E4 binaries (live emulation):**

- **Three emulated machines boot Copland to the Finder** and pass the full B3 Copland Stress Suite (CST-01…15, [specification](documentation/testing/CST_Suite_Specification.md)) with 0 unexpected faults: Power Mac 7500 (`pm7500`, Open Firmware 1.0.5), Beige G3 (`pmg3dt`, Open Firmware 2.0f1) and Power Mac 7100/80 (`pm7100`, no Open Firmware). Latest full pass on all three: 2026-12-07.
- **Blue Box (classic 68K environment):** System 7.5.5-era programs are compared side by side with two native System 7.5.5 reference machines (DingusPPC Power Mac 7500 and QEMU Quadra 800). A crashing 68K program now ends with the native "unexpectedly quit" alert, as on 7.5.5 ([F-24](documentation/research/findings/Copland_B3_Failure_F24_Deep_Dive.md)). ResEdit, Lemmings and TattleTech run; other programs are still being fixed (`FBB-*` failures in the ledger).
- **More RAM (2026-12-07):** the images boot with up to 1024 MB (Power Mac 7500/7200/8500 image) and 768 MB (Beige G3 image), the machines' maximums ([F-28](documentation/research/findings/Copland_PCI_Failure_F28_Deep_Dive.md), [F-29](documentation/research/findings/Copland_PCI_Failure_F29_Deep_Dive.md)).
- **In progress:** more Power Mac models (6100, 8100, 7200, 8500, 9500).

**The project's own code:**

- **C99 PowerPC 601 PEF toolchain:** `elf2pef.py` v3.5 (CFM entry thunks, [ADR-0007](documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)) builds **11** PEF libraries, among them `68kExceptionVectors` (68K exception handlers for the Blue Box), `GestaltHardware`, a rebuilt `BlockStorageServer`, `B2S_Drivers` and `LocalDiagnostics`.
- **DingusPPC extensions** ([tools/scripts/dingusppc_copland.patch](tools/scripts/dingusppc_copland.patch)): Beige G3 boot fixes, a PCI OHCI USB controller, and the Power Mac 7100 memory layout and interrupt mode.
- **ABI-shape stubs not yet live-replaced in NuKernel:** `PageAllocator`, `PoolAllocator`, `ServerMgr`, `ProcessServer`, `FrameBufferServer`, `DeviceManagerServer` and others remain freestanding C99 reconstructions pending live verification.

## Supported Host Platforms

| Platform | Host C99 Build & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation | Guide |
| --- | --- | --- | --- | --- |
| **Fedora 45 (`x86_64`)** | **VERIFIED** (main development host) | **VERIFIED** (`powerpc64-linux-gnu-gcc -m32`) | **VERIFIED** | [Fedora Guide](documentation/platforms/fedora.md) |
| **Debian 12 (`x86_64`)** | **VERIFIED** (2026-11-22) | **VERIFIED** | **VERIFIED** | [Debian Guide](documentation/platforms/debian.md) |
| **Windows 11** | **VERIFIED** (MSVC, 2026-11-22) | Under WSL 2 | Under WSL 2 (Ubuntu 24.04) | [Beta B3 Windows Setup Guide](documentation/platforms/Beta_B3_Windows_Setup_Guide.md) · [MSVC notes](documentation/platforms/windows-11.md) |

## Quick Start

```bash
make info     # Check installed CMake, GCC, the PowerPC cross-compiler and Python
make check    # Build host libraries, run CTest and unit tests, build the 11 PEFs, lint, check docs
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

The project's own code and documentation are released under the [MIT License](LICENSE). Third-party software the project builds on (for example the DingusPPC emulator, see [third_party/README.md](third_party/README.md)) keeps its own licence. Apple ROMs, Copland disk images and other Apple software are not part of this repository and are not covered by this licence.
