# Architecture Overview

> **Out of date (noted 2026-12-17).** This page describes the project as of 2026-11-22: Python tools, 9 PEFs, `pm7500`/`pmg3dt` only. It does not yet cover the Power Mac 7100, the Blue Box work or the C99 host tools (ADR-0009). A refresh is planned ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md), phase P5); until then see [Current Status](../../progress/current-status.md).

## System Architecture

```mermaid
flowchart TB
    subgraph Host["Host OS (Debian / Fedora / Windows 11)"]
        Make["Root Makefile & CMake"]
        Diag["copland_local_diag (C99 Host Unit Test)"]
        Tools["Python Tools (elf2pef.py v3.0, HFS Injector, Patchers)"]
        Emu["DingusPPC (pm7500 / pmg3dt, SDL2)"]
    end
    subgraph Target["Emulated PowerPC Target (Copland D11E4)"]
        OF["Open Firmware 1.0.5 + ofpt_4177.txt"]
        Ldr["2ldr / Mac OS Loader / NuKernel"]
        PEFs["9 Reconstructed PowerPC 601 CFM PEF Modules"]
        Finder["Platinum Finder (List.cp + FSObject.cp patched)"]
    end
    Make --> Diag
    Make --> Tools
    Tools -->|"Generates & injects PEF"| Ldr
    Emu --> OF --> Ldr --> PEFs --> Finder
```

## Key Components
- **`source/copland/kernel/`**: `PageAllocator`, `PoolAllocator`, `copland_local_diag` (non-blocking ring buffer).
- **`source/copland/system/`**: `ServerMgr`, `ProcessServer`, `CodeFragmentServer`, `HFSFileSystem`, `NameRegistryServer`.
- **`source/copland/drivers/`**: `BlockStorageServer`, `FrameBufferServer`, `DeviceManagerServer`, `B2S_Drivers` (MACE/USB/Flash skeletons).
- **`tools/binary-analysis/elf2pef.py`**: PowerPC 601 ELF-to-PEF converter implementing the 56-byte Self-Restoring CFM Trampoline (`ADR-0002`).
