# Copland OS — Reverse Engineering, Emulation & Restoration

Research, reverse engineering, C99 PowerPC 601 CFM PEF reconstruction, and reproducible DingusPPC emulation for **Apple Mac OS Copland (D11E4, June 1996)**.

## Current Status
- **Stage:** **Beta Milestone B2 ("Outer Banks") — IN PROGRESS (Not Closed)**
- **Verified Capabilities:**
  - Unattended standalone boot to Platinum Desktop (`pm7500`, PowerPC `601`, `604`, `604e`, and `750` G3) with `0` `TLLNub` faults.
  - `elf2pef.py v3.0` 56-byte Self-Restoring CFM Trampoline + Apple CFM Saved-LR rewriter (`9/9` freestanding C99 PEF modules compiling with `-Werror`).
  - `Finder/List.cp` (7 sites) and `TFSObject::Save()` (3 sites) surgical binary patches surviving Phase 2 100% and rendering live Platinum Copy dialogs.
  - All `6/6` raw `1 MB` New World BootROMs extracted and Adler32-verified; Beige G3 (`Gossamer` / `pmg3dt`) Open Firmware `2.0f1` & `2.4` probed live.

## Supported Host Platforms
| Platform | Host C99 Build & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation | Guide |
| --- | --- | --- | --- | --- |
| **Debian 12 (`x86_64`)** | **VERIFIED** | **VERIFIED (`9/9`)** | **VERIFIED** | [Debian Guide](documentation/platforms/debian.md) |
| **Fedora Linux** | Documented (untested locally) | Container / cross-GCC | Documented | [Fedora Guide](documentation/platforms/fedora.md) |
| **Windows 11 (MSVC)** | Documented (untested locally) | WSL2 | Not yet supported | [Windows 11 Guide](documentation/platforms/windows-11.md) |

## Quick Start
```bash
make info     # Check installed CMake, GCC, powerpc-linux-gnu-gcc, Python
make check    # Build Release host library, run CTest, build 9 PPC601 PEFs, lint, check docs
make debug    # Build Debug configuration
make clean    # Remove build/ outputs safely
```

## Documentation & Contribution
- **Documentation Index:** [documentation/README.md](documentation/README.md)
- **Architecture & ADRs:** [Architecture Overview](documentation/architecture/overview.md) | [ADRs](documentation/decisions/architecture-decision-records/README.md)
- **MVP & Progress:** [MVP Roadmap](documentation/mvp/roadmap.md) | [Current Status](documentation/progress/current-status.md)
- **Contributing:** [CONTRIBUTING.md](CONTRIBUTING.md) | [AGENTS.md](AGENTS.md)
