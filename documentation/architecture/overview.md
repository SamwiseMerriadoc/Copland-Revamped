# Architecture Overview

**Current as of 2026-12-17** (Beta B4 "Appalachia"). Rewritten in [ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md) phase P5; the 2026-11-22 page is [archived](../archive/architecture/overview_to_2026-12-17.md). Machines and boot paths: [hardware model](hardware-model.md). What is open today: [current status](../progress/current-status.md).

The project runs Apple's last Copland developer release, **D11E4 (June 1996)**, on emulated Power Macs. Apple's code stays as released except for recorded fixes. The project adds three things: a reproducible way to build disk images, a patched emulator, and the tools to test and debug what runs inside.

```mermaid
flowchart LR
    subgraph Host["Host computer (Linux; Windows via WSL 2)"]
        Build["make / CMake<br/>C99 host library + tests<br/>12 PowerPC PEFs"]
        Tools["C99 host tools<br/>goldenpatch · hfsinject · enduserpatch<br/>elf2pef · mkcfmapp · pefdump · copland_play"]
        Py["Python still in use<br/>CST harness (ADR-0009 phases 4–5)"]
        Emu["DingusPPC<br/>mist64 copland-boot 8dcac6f<br/>+ our 27-file patch"]
    end
    subgraph Images["Disk images (local, never committed)"]
        Src["copland_b2_outer_banks.img<br/>(traced to the D11E4 release)"]
        Gold["Goldens: pm7500 · Gossamer · pm7100"]
    end
    subgraph Guest["Copland D11E4 inside the emulator"]
        Boot["Open Firmware or PDM ROM<br/>→ 2ldr / Mac OS Loader"]
        NK["NuKernel microkernel<br/>+ servers"]
        BB["Blue Box (68K programs)<br/>+ Finder"]
        Nub["Low-Level Nub (TLLNub)<br/>on the serial port"]
    end
    Src --> Tools --> Gold --> Emu --> Boot --> NK --> BB
    Build --> Tools
    NK --- Nub
    Nub <-->|"serial socket"| Py
    Nub <-->|"serial socket"| Tools
```

## Building the disk images

- **Source image:** every golden starts from `copland_b2_outer_banks.img`, whose contents are traced file by file to the original `Copland D11E4.sit` ([lineage report](../research/findings/Copland_D11E4_Image_Lineage_and_EndUser_Patcher_Feasibility.md)).
- **`goldenpatch` (C99, `tools/host/goldenpatch/`):** applies the recorded fixes in a fixed order (the B2-S baseline, then the F- and FBB-series fixes; see the [failure ledger](../failures/LEDGER.md)). It also installs project-built PEFs: the Blue Box 68K exception vectors, `GestaltHardware`, the rebuilt `BlockStorageServer` and, since batch 12, the power management, sound output and "Sounds & Monitors" files. Their exact bytes are kept in [`config/pef/canonical/`](../../config/pef/canonical/README.md), because the image fingerprints depend on them. It reproduces the frozen Python patcher's output byte for byte (ADR-0009 phase 3). Staged builds with modified PEFs still use the frozen Python patcher.
- **The goldens** live in `assets/disk-images/` and are never committed: `pm7500` (`3ca09ba8…`) and `gossamer` (`909633cb…`), promoted 2026-12-24 (B4 batch 18).
- **The 7100 golden** (`f645cfd9…`) is built from the `pm7500` golden by `tools/scripts/build_pm7100.sh` ([`pm7100disk`](../../tools/host/pm7100disk/README.md)). It adds a SCSI driver partition, two `System` resources and the loader settings.
- **End-user images** (images people run with no debugger host): `enduserpatch` (C99) applies end-user-only stages such as `--no-debugger-traps` ([Study C](../research/findings/Study_C_Debugger_Free_Options_2026-12-15.md)). It refuses to write to the goldens. End-user images also get the faceless "Debugger Switch" in `Mac OS Folder:Extensions` (`source/copland/system/debugger_switch.c`), which switches the debugger nub off after boot ([Study C addendum](../research/findings/Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md)) and writes each program crash to "Crash Log" in Preferences, and the "Power Debugger" control panel in `Mac OS Folder:Control Panels` (`source/copland/system/power_debugger.c`), which holds the two settings the switch reads at start-up ([Crash Log and Power Debugger](../research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md)).

## The emulator

- **DingusPPC** is built locally from mist64's `copland-boot` fork (`8dcac6f`) with our patch `tools/scripts/dingusppc_copland.patch` (27 files). The patch covers SCSI phases and timing (53C94, MESH), CPU options, the 7100's AMIC and memory layout, a sound-drain fix, ATI video, a serial socket for the nub, frame capture and USB (OHCI).
- **Machines:** `pm7500`, `pmg3dt` and `pm7100` are "all current builds" ([CST specification](../testing/CST_Suite_Specification.md) §3.1). Model rows for the 6100, 7200, 8100, 8500 and 9500 reuse those images.
- **No other emulator runs Copland.** The [other-emulator study](../research/findings/Copland_Alternative_Emulators_Study.md) covers QEMU, SheepShaver, PearPC and MAME. The `pm7500` golden also boots on mist64's fork without our patch.

## Inside the guest

- **Boot:** Open Firmware with typed boot words (`pm7500`), a Forth shim (`pmg3dt`) or the PDM ROM alone (`pm7100`), then Apple's `2ldr` or Mac OS Loader, then NuKernel. Details: [hardware model](hardware-model.md).
- **NuKernel and its servers:** Apple's microkernel with the file system, Code Fragment Manager, Process Manager and driver servers. The project's sources for reconstructed or rebuilt parts are in `source/copland/`:
  - `kernel/`: allocators and local diagnostics;
  - `system/`: servers, `GestaltHardware`, the Blue Box exception vectors;
  - `drivers/`: `BlockStorageServer`, USB mass storage, the frame buffer and device managers, and `B2S_Drivers` skeletons.

  `make pef` builds all 12 as PowerPC 601 PEFs (`config/pef/*.json`); three go into the goldens.
- **Blue Box:** the 68K environment that runs System 7.5.5-era programs. The "done" bar is behaving as on a native machine, checked against real 7.5.5 references (QEMU 68K and DingusPPC).
- **Low-Level Nub:** D11E4's kernel debugger stub on the serial port. Every assert or unhandled exception waits for a host answer. The test harness and `copland_play` answer it: they continue messages and pass exceptions to the program. With no host, the system freezes; the debugger-free work is an open item in [current status](../progress/current-status.md).

## Testing and debugging

- **Copland Stress Suite (CST-01…15):** `tests/b3_stress_suite/`. A host runner (`run_cst.py`) boots a scratch copy, and an in-guest runner reports through the nub. A batch on "all current builds" runs every machine, one at a time.
- **Unit tests and checks:** `make check` builds the host library and its CTests, the 12 PEFs, lint, and the documentation check (`make docs`: every Markdown link and `#anchor`, C99 `mdlinkcheck`, plus the Discord watch list). CI runs `make check` on Ubuntu; Fedora 40 runs the CTests, lint and `make docs`; Fedora 45 runs the PEF equivalence gate; Windows (MSVC) runs the CMake build and CTests.
- **Reverse engineering:** Ghidra 12.1.4 with GhidraMCP and traceback-table names, run locally. Apple-derived output is never committed.

## Where things are

| Path | What |
| --- | --- |
| `source/copland/`, `include/copland/` | Project-built Copland components (C99, freestanding) |
| `tools/host/` | C99 host tools on `libcoplandhost` |
| `tools/scripts/dingusppc_copland.patch` | Our DingusPPC patch |
| `tests/` | CST suite, B2-S stress harness, unit and regression tests, 68K reference |
| `config/pef/` | PEF manifests and the canonical PEFs |
| `assets/` (local) | ROMs and disk images; never committed |
| `documentation/` | [Index](../README.md) |
