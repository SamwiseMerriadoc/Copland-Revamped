# Copland D11E4 — Consolidated `256 MB` B2-S & Gossamer Verification Summary

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../README.md) ([ADR-0011](../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

**Date:** 2026-11-29  
**Builder Tool:** [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py)  
**Unit Test:** [test_b2s_golden_patcher.py](../../tests/unit/test_b2s_golden_patcher.py)  
**Emulator Build:** Patched DingusPPC built from `third_party/dingusppc/` (`8dcac6fb` + [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch))  
**Firmware:** `assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` (`pmg3dt`) & `assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` (`pm7500`, uncommitted local assets)

---

## 1. Reproducible Golden Image Build Telemetry (Asset-Free Manifest)

| Artifact / Field | Value | Classification |
| :--- | :--- | :--- |
| Source Baseline Image | `copland_b2_outer_banks.img` (`125,894,656` B, `120 MB` archive baseline) | `VERIFIED` |
| Source SHA-256 | `0405747399943ade7c786b0933dc106cef3345d274137726bd6432c93cef4c78` | `VERIFIED` |
| Gossamer `256 MB` Output | `build/gossamer_live/copland_b2s_256mb_gossamer.img` (`268,435,456` B) | `VERIFIED` |
| Gossamer `256 MB` SHA-256 | `c195505f080c909f7862c7480033de57b8e98326aaf891c67e696a6923ff7539` | `VERIFIED` |
| `pm7500` `256 MB` Output | `build/gossamer_live/copland_b2s_256mb_pm7500.img` (`268,435,456` B) | `VERIFIED` |
| `pm7500` `256 MB` SHA-256 | `d923a650cb7c8802ebe01457c882d57ec57cf7dba89b2a9b12842f1fa108fd97` | `VERIFIED` |
| Expanded HFS Geometry | `drAlBlkSiz = 4096`, `drNmAlBlks = 65517`, `drFreeBks = 36600` (`149,913,600` B free), `drXTFlSize = drCTFlSize = 983040` (`1920` nodes each), `repacked_files = 645` | `VERIFIED` |
| Filesystem Integrity (`/usr/bin/hfsck -v ... 1`) | Exit code `0`, `0` errors across MDB, Volume Bitmap, Extents Overflow (`0` records), and Catalog B*-tree (`depth=4`, `nrecs=950`) | `VERIFIED` |

### Applied Catalog-Resolved & Pattern-Verified Patches
- **Pre-Expansion Gossamer (`--gossamer`, `winref` table via [gossamer_f11_f12_llnub_probe.py](../../tools/boot/gossamer_f11_f12_llnub_probe.py)):** `F-11` (`0x3ec7b8`), `F-12` (`0x2265cf8`), `F-13A` (`0x228cb08`), `F-13B` (`0x2235020`, `0x2235738`, `0x2235788`, `0x22357a4`), `F-15A` (`0x224ebdc`), `F-20` (`0x1fdd03c`), `F-21` (`0x2250a98`).
- **Baseline Infrastructure:**
  - `BASE-TimeManager-323`: `System Libraries:Timer` (`+0xa7c`, `80e2ffe8` → `4800011c`).
  - `BASE-MemAllocatorGlobals`: `System Libraries:MemAllocatorGlobals` (`sec0.totalSize` `0x100008` → `0x400008`, exported spaces updated to `1 MB` strides: `0x0`, `0x8`, `0x100008`, `0x200008`, `0x300008`).
  - `BASE-MemAllocators`: `System Libraries:MemAllocators` (`5` `lis rX, 4` chunk limits rewritten to `lis rX, 0x10` at `+0x16a8`, `+0x51ac`, `+0x51cc`, `+0x5268`, `+0x5288`).
  - *`Mac OS Loader` Permanent Pool Finding:* Forcing the `64 KB → 2 MB` `Mac OS Loader` permanent-pool override (`--perm-pool-2mb`) stalls `Microkernel initialization starting...` on both `pm7500` and `pmg3dt` (or hits `Dispatcher: No kernel stacks available!` on `pmg3dt` when only 3 sites are patched). Keeping `--no-perm-pool-2mb` (now default on both profiles) passes `32 MB`–`256 MB` (`604e` & `750`) on `pm7500` and `64 MB`–`128 MB` on `pmg3dt` (`256 MB` RAM on `pmg3dt` hits DSI `0x0300` at `t = 11.91s`; `32 MB` on `pmg3dt` hits `mem-bump = 0x02000000` `WHITE_SCREEN_HALT`).
- **Beta B2 Finder Guards + Failure-Series Fixes:**
  - Beta B2 `Finder` debug-assert guards (`7x` `List.cp` via [patch_finder_list_loops.py](../../tools/reverse-engineering/patch_finder_list_loops.py), `3x` `FSObject.cp` lines `2768/2775/2779` via [patch_finder_fsobj_save.py](../../tools/reverse-engineering/patch_finder_fsobj_save.py), and `Copy.cp:1463` `TCopy::ResolveDiskSpace`).
  - `F-01`: `System Libraries:Quickdraw` (`+0x298b8`, `_eDisposePixPat` `41820008` → `418202fc`).
  - `F-02`: `Mac OS Folder:Finder` (`+0xba680`, `TCopy::CheckBeingCopied` null + `< 1 MB` guard).
  - `F-04`: `System Libraries:Windows:Windows` (`WindowRefToWindowData` full `0`/`-1`/`IsValid` guard at `+0x203c8`, `+0x2042c`; `_eGetWindowCollectionItem` at `+0x8234`).
  - `F-05`: `System Libraries:IconServer` (`+0x8e1c`) & `System Libraries:Navigation` (`+0x52afc`).
  - `F-06`: `System Libraries:Dialogs` (`+0x3ec8`).

---

## 2. Consolidated Live Stress & OHCI Verification Outcomes (`2026-11-29`)

| Suite / Probe | Target Image / Config | RAM / CPU / Machine | Verdict | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **`STRESS-01`, `02`, `03`, `06`** (Phase 1) | `copland_b2s_256mb_gossamer.img` | 128 MB / `750` / `pmg3dt` | **4 / 4 SURVIVED** | `0` faults across all sub-steps |
| **`STRESS-07`, `08`, `09`, `10`** (Phase 2) | `copland_b2s_256mb_gossamer.img` | 128 MB / `750` / `pmg3dt` | **4 / 4 SURVIVED** | `0` faults across all sub-steps |
| **`STRESS-11`, `12`, `13`** (Phase 3) | `copland_b2s_256mb_gossamer.img` | 128 MB / `750` / `pmg3dt` | **3 / 3 SURVIVED** | `0` faults across all sub-steps (**11 / 11 SURVIVED on `pmg3dt`**) |
| **`STRESS-01`, `02`, `03`, `06`** (Phase 1) | `copland_b2s_256mb_pm7500.img` | 128 MB / `601` / `pm7500` | **4 / 4 SURVIVED** | `0` faults across all sub-steps (`nvram.bin` seed) |
| **`STRESS-04`** (Low-RAM) | `copland_b2s_256mb_pm7500.img` | 32 MB / `601` / `pm7500` | **SURVIVED** | `0` faults |
| **`STRESS-05-604e`, `STRESS-05-750`** (High-RAM) | `copland_b2s_256mb_pm7500.img` | 256 MB / `604e` & `750` / `pm7500` | **2 / 2 SURVIVED** | `0` faults on both CPUs |
| **`STRESS-07`, `08`, `09`, `10`** (Phase 2) | `copland_b2s_256mb_pm7500.img` | 128 MB / `601` / `pm7500` | **4 / 4 SURVIVED** | `0` faults across all sub-steps |
| **`STRESS-11`, `12`** (Phase 3) | `copland_b2s_256mb_pm7500.img` | 128 MB / `601` / `pm7500` | **2 / 2 SURVIVED** | `0` faults |
| **`STRESS-13`** (Phase 3) | `copland_b2s_256mb_pm7500.img` | 128 MB / `601` / `pm7500` | `DEBUG_ASSERT_HALT` | `0x0451` (`t = 75.3s`): `NB TeardownATConfig - gConfigor is not NULL` (**13 / 14 SURVIVED on `pm7500`**) |
| **`run_b2s_ohci_usb_probe.py`** | `pmg3dt` + `--pci_A1=OhciUsb` (`BAR0=0x81800000`) | 64 MB / `750` / `pmg3dt` | **13 / 13 PASS** | Open Firmware MMIO read/write persistence (`b'COPLUSB!'` at LBA 12) |
| **`run_b2s_pm7500_ohci_boot.py`** | `copland_b2s_256mb_pm7500.img` + `OhciUsb` | 64 MB / `601` / `pm7500` | **6 / 6 PASS** | `cat=694->695`, `faults=0`, desktop screenshot verified |
| **PPC601 Cross-Build (`make pef`, 9/9 PEFs)** | Fedora 45 (`powerpc64-linux-gnu-gcc 16.2.1 -m32 -mcpu=601`) | Host (`x86_64` -> `PPC601`) | **9 / 9 PASS** | All 9 PEFs built in `build/pef/` (`B2S_Drivers.pef` `21,872 B`, `21/21` exports; `PageAllocator.pef` `4,768 B`, `64B mema ABI PASS`) |
| **Compiled PPC601 `B2S_Drivers` OHCI MMIO (`qemu-ppc-static`)** | `build/pef/b2s_drivers.ppc.o` linked to static PPC32 ELF | User-mode PPC | **PASS (`exit 0`)** | Verified `B2S_USB_BindMmioOps`, `InitHost`, `ProbeOhciHardware`, `MmioWriteSector`/`MmioReadSector` roundtrip (`LBA 12`, `512 B`) |
| **Rebuilt `PageAllocator.pef` Guest Inject (`hfs_inject_pef.py`)** | `diag_pef_pagealloc.img` (`hfsck -v` `0` errors) | 128 MB / `750` / `pmg3dt` | `DEBUG_ASSERT_HALT` | Loaded cleanly by Copland CFM (`0x0451` `t = 4.41s`: `:Allocators:Default:DefaultAllocator.c:168` `err == noErr`) |
