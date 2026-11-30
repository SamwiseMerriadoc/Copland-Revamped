# Copland OS — Reverse Engineering, Emulation & Restoration

Research, reverse engineering, C99 PowerPC 601 CFM PEF reconstruction, and reproducible DingusPPC emulation for **Apple Mac OS Copland (D11E4, June 1996)**.

## Current Status
- **Stage:** **Beta Milestone B2 ("Outer Banks") — COMPLETE & CLOSED (2026-11-22)**; **Beta Milestone B2-S — CLOSED (2026-11-30, [ADR-0008](documentation/decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md))**; **Beta B3 ("Piedmont") — OPEN** ([closure gates](documentation/progress/blockers.md))
- **Verified Capabilities (Rule 16 Separation):**
  - **Patched Apple Copland D11E4 Binaries (Live Emulation):** `copland_b2_outer_banks_winref_fix.img` (`List.cp`, `FSObject.cp`, `Copy.cp:1463`, `WindowReference.c:328` patched) survived **5/5 consolidated 145 s escalating stress runs** (`601`, `604e`, `750` G3) with `0` `TLLNub` faults, `5/5` MDB convergence, and `694 -> 752..754` HFS catalog growth. Also booted cleanly on `pm7500` alongside DingusPPC's new PCI `OhciUsb` card (`0` faults).
  - **DingusPPC Hardware Emulation Extensions:** Beige G3 (`pmg3dt`, OF `2.0f1`) SCSI/DBDMA/Reset fixes + `gossamer_of20f1_boot_shim.fs` reaching Copland's `Tertiary Loader`; new PCI OHCI 1.0 USB host controller (`OhciUsb`, `1045:C861`, Class `0x0C0310`) with `--usb_msc_img` host-backed write-through persistence (`13/13` live checks PASS on `pmg3dt`).
  - **Host-Verified C99 Modules & PEF Toolchain (`9/9` PEFs with `-Werror`):** `elf2pef.py v3.1` (56-byte Self-Restoring CFM Trampoline with a 64-byte frame + per-TVect CFM entry thunks; [ADR-0007](documentation/decisions/architecture-decision-records/ADR-0007-cfm-entry-thunks.md)); `LocalDiagnostics.pef`, `B2S_Drivers.pef` (`17/17` exports: MACE Ethernet, USB 1.0–3.1 Host Bridge, Flash FTL), and `BlockStorageServer` Mapping Plug-In (`'BSIO'`) verified via `3/3` host CTests + synthetic HFS/PEF CI fixture tests.
  - **ABI-Shape Stubs (Not Yet Live-Replaced in NuKernel):** `PageAllocator`, `PoolAllocator`, `ServerMgr`, `ProcessServer`, `FrameBufferServer`, `DeviceManagerServer`, `CodeFragmentServer`, `HFSFileSystem`, and `NameRegistryServer` remain freestanding C99 ABI reconstructions pending live D11E4 CFM import-table verification.

## Supported Host Platforms
| Platform | Host C99 Build & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation | Guide |
| --- | --- | --- | --- | --- |
| **Debian 12 (`x86_64`)** | **VERIFIED** | **VERIFIED (`9/9`)** | **VERIFIED** | [Debian Guide](documentation/platforms/debian.md) |
| **Fedora Linux** | Documented (CI container) | Container / cross-GCC | Documented | [Fedora Guide](documentation/platforms/fedora.md) |
| **Windows 11 (MSVC)** | **VERIFIED** (`2026-11-22`, VS2022 `/W4 /WX`, CMake 4.4.3) | WSL2 | Not yet supported | [Windows 11 Guide](documentation/platforms/windows-11.md) |

## Quick Start
```bash
make info     # Check installed CMake, GCC, powerpc-linux-gnu-gcc, Python
make check    # Build Release host libraries, run CTest + synthetic HFS/PEF fixture, build 9 PEFs, lint, check docs
make debug    # Build Debug configuration
make clean    # Remove build/ outputs safely
```

## Documentation & Contribution
- **Documentation Index:** [documentation/README.md](documentation/README.md)
- **Architecture & ADRs:** [Architecture Overview](documentation/architecture/overview.md) | [ADRs](documentation/decisions/architecture-decision-records/README.md)
- **MVP & Progress:** [MVP Roadmap](documentation/mvp/roadmap.md) | [Current Status](documentation/progress/current-status.md)
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) | [AGENTS.md](AGENTS.md)
