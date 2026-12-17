# Target Hardware Model & Boot Sequence

> **Out of date (noted 2026-12-17).** This page describes the machines as of 2026-11-22. Since then the Beige G3 reaches the Finder desktop (F-08…F-22, 2026-11-29) and the Power Mac 7100/80 was added; the machines tested today are listed in the [CST specification](../../testing/CST_Suite_Specification.md) §3.1. A refresh is planned ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md), phase P5).

## Verified Old World Baseline (`pm7500`)
- **CPU:** PowerPC `601` (verified), `604` (verified), `604e` (verified), `750` / G3 (`MPC750`, verified on `pm7500`).
- **Chipset:** `Bandit` PCI host bridge, `GrandCentral` (`gc@10`) I/O controller (`53c94` external SCSI, `mesh` internal Fast SCSI, `mace` Ethernet, `awacs` audio, `via-cuda` ADB/RTC/NVRAM), `Chaos/Control` framebuffer.
- **ROM:** 4 MB Power Mac 7500 Old World ROM v2 (`098b588dbe12...`) with Open Firmware `1.0.5`.

## Beige Power Mac G3 (`pmg3dt` / Gossamer) — Investigated
- **CPU / Chipset:** Native `MPC750` G3, `Grackle` northbridge, `Heathrow` southbridge (`mesh`, `bmac`, `heathrow-ata`), `ATY,mach64_3DU` (`AtiRageGT` 2 MB).
- **Status:** Open Firmware `2.0f1` (`79D68D63`) and `2.4` (`78F57389`) boot cleanly; blocked at `MeshHeathrow` SCSI `COMMAND` phase (`mesh.cpp:178`) and `ofpt_4177.txt` OF `1.0.5` token incompatibility.

## Copland D11E4 Boot Sequence (`VERIFIED`)
```mermaid
sequenceDiagram
    participant OF as Open Firmware 1.0.5
    participant P2 as Apple_MacOSPrep (Part 2)
    participant NK as Mac OS Loader / NuKernel
    participant UI as Platinum Finder
    OF->>OF: Apply /chaos/control assigned-addresses + ofpt_4177.txt
    OF->>P2: " scsi/sd@0" try (load-base 0x600000)
    P2->>NK: 2ldr -> nkld -> NuKernel + 68k Nanokernel
    NK->>UI: Mount Copland HD (694 HFS records) -> Platinum Desktop
```
