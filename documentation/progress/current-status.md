# Current Project Status

- **Last Updated:** 2026-11-22
- **Active Stage:** **Beta Milestone B2 ("Outer Banks") — IN PROGRESS (Not Closed)**
- **Pause Checkpoint:** Repository restructuring & standardization completed; Copland Beta B2 remains paused right after `v2.5 WIP` (6/6 raw 1 MB BootROM extractions + Beige G3 Gossamer boot test).

## Platform Build & Test Status
| Platform | Host C99 Library & CTest | PPC601 PEF Cross-Build | Live DingusPPC Emulation |
| --- | --- | --- | --- |
| **Debian 12 (`x86_64`)** | **VERIFIED** (`Release` & `Debug` PASS) | **VERIFIED** (`9/9` PEFs PASS) | **VERIFIED** (`pm7500` `601/604/604e/750`) |
| **Fedora Linux** | Documented (CI configured, not run locally) | Requires `powerpc-linux-gnu-gcc` container | Documented |
| **Windows 11 (MSVC)** | Documented (`CMakePresets.json` + CI, not run locally) | Requires WSL2 | Not yet supported (`AF_UNIX`/`Xvfb` Linux-only) |

## Immediate Priorities Upon Resuming Beta B2
1. Fix DingusPPC `MeshHeathrow` SCSI `COMMAND` phase (`mesh.cpp:178`) or `heathrow-ata` OF `open-dev` to boot `Apple_MacOSPrep` on Beige G3 (`pmg3dt`), **or**
2. Address the Phase 3 `TCopy::ResolveDiskSpace()` (`Copy.cp:1463`) disk-space wall on `pm7500 --cpu 750`.
