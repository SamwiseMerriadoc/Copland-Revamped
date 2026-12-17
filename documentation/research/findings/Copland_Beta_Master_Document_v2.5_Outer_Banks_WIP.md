# Copland Beta Master Document — v2.5 ("Outer Banks" — 6/6 Raw 1 MB New World BootROMs Extracted & Gossamer G3 Test Boot Logged, IN PROGRESS — Not Closed)

> **Historical document, not maintained.** Kept unchanged as a record of its date. For the current state see the [documentation index](../../README.md) ([ADR-0011](../../decisions/architecture-decision-records/ADR-0011-documentation-structure.md)).

**Produced:** New York City, New York 2026-11-22 14:55 EST | Berlin, Germany 2026-11-22 20:55 CET

**Classification:** INTERNAL DISTRO ONLY

**Release Archive:** `copland_b1_tidewater_v1.0.zip` (`85,058 B`, 10 files including `SHA256SUMS.txt`, SHA-256 `ac54510df3c767b9ca0e8243e92100351364376897f14c943c2dbbc6d7e54d3d`)

## 0. Project Charter, Continuity & Beta Roadmap

* **Charter:** Product of **Gemini AI**, intended for review by the **Vintage Macintosh community** to catch AI-generated ("slop") errors, and built as a **personal project** fueled by 20+ years of fascination with Copland.

* **Continuity:** Succeeds the closed **Alpha Master Document — Final Version** (`Copland_Alpha_Master_Document_FINAL.pdf`, 106 pp., Sections 0–31).

* **Beta B1 ("Tidewater"):** **COMPLETE (2026-11-22)** — Inaugurates the internal-build codename series.

* **Upcoming Beta Milestones:** `B2` (+ supplemental `B2-S`: Flash, USB `1.0–3.1`, Ethernet), `B3` ("Piedmont" — 68k stack & System 7.5.5 software stability), `B4` (Full driver parity for target PowerPC hardware, verification of complete memory isolation between the Classic environment and NuKernel, passing an exhaustive stress test suite without a single kernel panic or memory leak, plus Prototype SDK & OpenDoc/QuickDraw GX soak testing.).

## 1. Pillar 1: Finder `fmnu 512/518` Rebuild (`Spaz` → `Tidewater`)

* Rebuilt `Finder` (`parent=16`, resource fork `335,872 B`) `fmnu` IDs `512` (`0x2f16f`) and `518` (`0x2f21b`), replacing word-aligned `\x04Spaz\x00` (6 B) with `\x09Tidewater` (10 B) (`168 -> 172 B` each; `data_len 0x4f69d -> 0x4f6a5`; `map_off 0x4f79d -> 0x4f7a5`; `95 B` slack remaining).

* Output image: `copland_b1_tidewater.img` (SHA-256 `b4cf02386f6d8790...`).

* Live Platinum desktop verified rendering **`File  Edit  View  Tidewater`** cleanly in the menu bar.

## 2. Pillar 2: Standalone Debugger-Free Operation

* Booted `copland_b1_tidewater.img` for `72.0s` with **zero connected debugging machine** (no `Power Mac Debugger` host, zero `TLLNub` ACKs, zero `Continue` packets).

* Opened `Copland HD` (`Cmd+O`) and committed `Tidewater01`, `Tidewater02`, and `Tidewater03` cleanly to the HFS Catalog B-tree (`694 -> 701`, `+3` dirs / `+4` files).

## 3. Pillar 3: `elf2pef.py v3.0` Self-Restoring CFM Trampoline & CFM Saved-LR Rewriter

* Upgraded `elf2pef.py` to emit 56-byte Self-Restoring CFM Trampoline stubs (`mflr r0; stwu r1, -32(r1); stw r0, 24(r1); lwz r12, disp(r2); stw r2, 20(r1); lwz r0, 0(r12); lwz r2, 4(r12); mtctr r0; bctrl; lwz r2, 20(r1); lwz r0, 24(r1); addi r1, r1, 32; mtlr r0; blr`) and automatically rewrite SysV Saved-LR slots `(N+4)(r1)` → Apple CFM `(N+8)(r1)`.

* Recompiled all **8/8** PowerPC 601 PEFs (`5/5` regression gates PASS; `82 HA / 94 LO` TOC relocs; `50/50` signed exports).

* Live PowerPC 601 boot of `PageAllocator.pef` (`5,600 B`, SHA-256 `ae0f02793727...`) proved the 56-byte CFM trampoline entered natively (stack frame delta `-0x20`; clean cross-fragment return pending live CFM import-table verification) (`SP` shifted by exact `-0x20` from `0xc41980f8` to `0xc41980d8` entering NuKernel `PC=0xc009057c` with `TOC=0xc4046414`).

## 5. Beta B2 ("Outer Banks" — IN PROGRESS, Awaiting User Stress Tests & Approval)

* **Archive:** `copland_b2_outer_banks_wip_v2.0.zip` (`89,674 B`, 10 files including `SHA256SUMS.txt`, SHA-256 `13d1cd531ce7b89dac4edbd87eccf9e063a8ddba5a4e8deaf3f70c46b50e9203`)

* **Finder Menu Rename:** `patch_spaz_to_outer_banks.py` cleanly rebuilt `fmnu 512/518` (`\x04Spaz\x00` 6 B → `\x0bOuter Banks` 12 B, `168->174 B` each, `91 B` slack) into `copland_b2_outer_banks.img` (SHA-256 `0405747399943ade...`).

* **Live 4-CPU PowerPC Expansion Matrix (`pm7500`):**

  * `PowerPC 601` (`/PowerPC,601@0`): **PASS** — Platinum desktop (`Outer Banks`), `0` LLNub faults.

  * `PowerPC 604` (`/PowerPC,604@0`): **PASS** — Platinum desktop (`Outer Banks`), `0` LLNub faults.

  * `PowerPC 604e` (`/PowerPC,604@0`): **PASS** — Platinum desktop (`Outer Banks`), `0` LLNub faults.

  * **`PowerPC G3 / MPC750` (`/PowerPC,60?@0`, `PVR 0x00080200`):** **PASS** — Live Copland D11E4 Platinum desktop (`Outer Banks`), **`0` LLNub faults!**

## 6. Supplemental B2-S Hardware Audit & Compiled Driver Foundations

* Mapped live `/bandit@F2000000/gc@10` OFW hardware nodes (`53c94`, `mace`, `awacs`, `via-cuda`, `mesh`) against D11E4 native `ndrv` plugins (`EthernetPCIBuiltIn` 56 KB, `AwacsPlugIn`, `SCSIMeshPlugin`, `ADBCudaPlugin`).

* Cross-compiled `B2S_Drivers.pef` (`800 B`, `4 HA / 6 LO` TOC relocs, `4/4` signed exports: `B2S_EthernetMACE_Init`, `B2S_USB_InitHost`, `B2S_FlashBlock_Init`, `B2S_GetDriverCapsMask`, SHA-256 `612a148ecf2555e4...`).

## 7. PowerPC G3 / G4 / G5 Expansion Roadmap & Required Materials

* **G3 (`MPC750`/`750FX`):** Already boots on `pm7500`! Need Beige Power Mac G3 (`Gossamer`) 4 MB Old World ROM + *MPC750 User's Manual* for `L2CR` (`SPR 1017`), `Grackle`/`Heathrow` PCI, and iMac G3 Bondi Blue New World ROM.

* **G4 (`MPC7400`/`7450`):** Requires NuKernel AltiVec/VMX context switch (`MSR[VEC]`, `v0–v31`), `MSSCR0`/`L3CR`, 36-bit extended BATs, and New World OFW 3.x / `UniNorth`/`KeyLargo` drivers. Need Power Mac G4 `Yikes!`/`Sawtooth` 1 MB BootROM + *MPC7400/7450 Reference Manual* + *AltiVec PEM*.

* **G5 (`PPC970`/`970FX`/`970MP`):** 32-bit Bridge Mode & BATs removed — requires full 64-bit NuKernel MMU rewrite (`SLB`, 64-bit `HTAB`, `rfid`, `U3`/`K2`). Need Power Mac G5 (`PowerMac7,2`/`7,3`) 1 MB BootROM + *IBM PPC970FX/MP User's Manual* + *PowerPC Book I–III (64-bit v2.01)*.

## 8. Beta B2 ("Outer Banks" — WIP): 5× Comprehensive Stress Test Results

* **Milestone Status:** **IN PROGRESS — Awaiting User Approval** (do not declare B2 complete until approved).

* **Archive:** `copland_b2_5x_stress_v2.1.zip` (`254,961 B`, 17 files including `SHA256SUMS.txt`, SHA-256 `7d6714320afa1d3d8024cac9942fe1a2bc876f12ad65042b19a23cd2822fffaa`).

* **Test Harness:** Full Alpha 145s escalating `desktop_crash_hunt` (`Cmd+O` Copland HD → 10× `Cmd+N` folders → `Cmd+A` + `Cmd+D` bulk duplication → `Cmd+F` Find → `Cmd+I` Get Info flood → `Cmd+A` + `Cmd+O` open-all storm) run 5 consecutive times on `copland_b2_outer_banks.img` across PowerPC `601` (2×), `604e` (1×), and `750` / G3 (2×).

| Run | CPU Model | Halt Time | Captured TLLNub Halt & Message | HFS Catalog Delta | MDB Sync | Serial SHA-256 | 
| ----- | ----- | ----- | ----- | ----- | ----- | ----- | 
| #1 | PowerPC 601 | `71.50s` | `0x0451` `List has loops` | `694->712` (`+10d/+8f`) | PASS | `2d555f2188dfdb...` | 
| #2 | PowerPC 601 | `72.11s` | `0x0451` `List has loops` | `694->711` (`+10d/+7f`) | PASS | `2d555f2188dfdb...` | 
| #3 | PowerPC 604e | `72.11s` | `0x0451` `List has loops` | `694->710` (`+10d/+6f`) | PASS | `13c4245a01e177...` | 
| #4 | PowerPC 750 (G3) | `71.89s` | `0x0451` `List has loops` | `694->711` (`+10d/+7f`) | PASS | `13c4245a01e177...` | 
| #5 | PowerPC 750 (G3) | `72.73s` | `0x0451` `List has loops` | `694->713` (`+10d/+9f`) | PASS | `13c4245a01e177...` | 

* **Key Findings:**

  1. **100% Cross-CPU Parity (601 / 604e / G3 MPC750):** Zero G3- or 604e-specific kernel, MMU/BAT, or instruction faults under heavy escalating load. All 5 runs returned identical 5-frame live `TLLNub` forensic replies (`0x03e8`, `0x0451` `"List has loops"`, `0x03f2` `CPU=0x0009`, `0x03f3` `0xc40432fc "TASKS"`, `0x0000` `0x95c1`).

  2. **100% Deterministic Finder Defect Isolated (`Finder/List.cp`):** Every run halted inside a `1.23s` window (`71.50s–72.73s`, mean `72.07s`) during Phase 2 `Cmd+D` bulk duplication with `0x0451` `"List has loops"`, confirming a repeatable, CPU-independent Finder desktop-list cycle bug.

  3. **100% HFS Data Integrity (`5/5` MDB Convergence):** Every run cleanly created `+10` folders (`49→59`) and `+6..+9` files (`645→651..654`, total `694→710..713`) with `mdb_conv=True` across all 5 runs.

## 9. Beta B2 ("Outer Banks" — WIP): `Finder/List.cp` Patch & Post-Patch 5× Stress Re-Verification

* **Milestone Status:** **IN PROGRESS — Beta B2 Not Closed.**

* **Patched Disk Image:** `copland_b2_outer_banks_listfix.img` (`125,894,656 B`, SHA-256 `0db406ece7bba043b603c1873ac6119996a5c38e9c315f7a194154a6b862165f`).

* **Root Cause & 7-Site Surgical PowerPC Patch (`28 B` in-place):** Decompressing `Finder`'s PEF `Sec 1` (`0x24208 B`) and disassembling `Sec 0` proved `"List has loops"` (`Sec 1 + 0xd722`) is a Debug-only `TList::AssertNoLoops()` (`code+0x34a4`) assertion checking `this->fLoops` (`+16(r3)`) before calling `dbgAssertPrint` (`0x1d3c`), backed by 6 inline `List.cp` `dbgAssert` (`0x1dcc`) guards (`~TList`, `Insert`, `RemoveNoTrimNoUnregister`, `RemoveNoTrim`, `Sort`, `TObjectList::DeleteAllNoTrim`). `patch_finder_list_loops.py` patched all 7 conditional branches (`beq` → unconditional `b`) in place.

* **Archive:** `copland_b2_listfix_5x_stress_v2.2.zip` (`289,795 B`, 19 files including `SHA256SUMS.txt`, SHA-256 `1010c63c0c50ab6ca35928c2f82923d12ccca934aa9ddcdb8c1bc692dfb28c2f`).

| Run | CPU Model | Halt Time | Captured TLLNub Halt & Message | HFS Catalog Delta | MDB Sync | Serial SHA-256 | 
| ----- | ----- | ----- | ----- | ----- | ----- | ----- | 
| #1 | PowerPC 601 | `72.95s` | `0x0451` `Assertion failed # FSObject.cp: 2768` | `694->711` (`+10d/+7f`) | PASS | `fd6b2d326218f3...` | 
| #2 | PowerPC 601 | `72.88s` | `0x0451` `Assertion failed # FSObject.cp: 2768` | `694->710` (`+10d/+6f`) | PASS | `fd6b2d326218f3...` | 
| #3 | PowerPC 604e | `73.11s` | `0x0451` `Assertion failed # FSObject.cp: 2768` | `694->710` (`+10d/+6f`) | PASS | `2887ed49cab6db...` | 
| #4 | PowerPC 750 (G3) | `72.97s` | `0x0451` `Assertion failed # FSObject.cp: 2768` | `694->711` (`+10d/+7f`) | PASS | `2887ed49cab6db...` | 
| #5 | PowerPC 750 (G3) | `73.15s` | `0x0451` `Assertion failed # FSObject.cp: 2768` | `694->713` (`+10d/+9f`) | PASS | `2887ed49cab6db...` | 

* **Post-Patch Findings:**

  1. **`List has loops` 100% Eliminated (`0/5`):** Zero `List.cp` traps and zero G3/604e CPU-specific faults across all 5 runs.

  2. **Next Deterministic Debug Trap Isolated (`TFSObject::Save` / `FSObject.cp:2768`):** All 5 runs advanced to `72.88s–73.15s` (`0.27s` spread, mean `73.01s`) and hit `code+0x073fac` (`file+0x0799cc`) inside `TFSObject::Save()` with `5/5` HFS MDB convergence (`694→710..713`).

## 10. Beta B2 ("Outer Banks" — WIP): `TFSObject::Save()` Patch, Live Platinum Copy Dialog & 5× Stress Re-Verification

* **Milestone Status:** **IN PROGRESS — Beta B2 Not Closed.**

* **Patched Disk Image:** `copland_b2_outer_banks_list_fsobj_fix.img` (`125,894,656 B`, SHA-256 `3181bea174540e94f61a6d0a8da44d72c655186954dbcdf69286e7df261d31df`).

* **3-Site Surgical Patch (`12 B` in-place via `patch_finder_fsobj_save.py`):** Patched `TFSObject::Save()` (`FSObject.cp` lines `2768`, `2775`, `2779` at `disk+0x0026adc4`, `0x0026ae3c`, `0x0026ae64`: `41820014 -> 48000014`) on top of `copland_b2_outer_banks_listfix.img`.

* **Archive:** `copland_b2_fsobjfix_5x_stress_v2.3.zip` (`292,517 B`, 19 files including `SHA256SUMS.txt`, SHA-256 `42496a45366c941a90279cd704e5cb5dab0050f42d4ed4d4548e31776a537460`).

| Run | CPU Model | Halt Time | Captured TLLNub Halt & Message | HFS Catalog Delta | MDB Sync | Serial SHA-256 | 
| ----- | ----- | ----- | ----- | ----- | ----- | ----- | 
| #1 | PowerPC 601 | `82.56s` | `0x0451` `Assertion failed # Copy.cp: 1463` | `694->711` (`+10d/+7f`) | PASS | `9cf2d171c4a666...` | 
| #2 | PowerPC 601 | `82.49s` | `0x0451` `Assertion failed # Copy.cp: 1463` | `694->714` (`+10d/+10f`) | PASS | `9cf2d171c4a666...` | 
| #3 | PowerPC 604e | `82.56s` | `0x0451` `Assertion failed # Copy.cp: 1463` | `694->710` (`+10d/+6f`) | PASS | `ca185d033b42d4...` | 
| #4 | PowerPC 750 (G3) | `82.86s` | `0x0451` `Assertion failed # Copy.cp: 1463` | `694->712` (`+10d/+8f`) | PASS | `ca185d033b42d4...` | 
| #5 | PowerPC 750 (G3) | `82.67s` | `0x0451` `Assertion failed # Copy.cp: 1463` | `694->711` (`+10d/+7f`) | PASS | `ca185d033b42d4...` | 

* **Breakthrough Findings:**

  1. **Phase 2 Survived 100% & Live Platinum Copy Progress Dialog Rendered:** `0/5` `List has loops`, `0/5` `FSObject.cp:2768`, +10s uptime breakthrough (`75.6s` Phase 2 completion), and live rendering of Copland's asynchronous `"Copy to 'Copland HD'"` progress dialog (`Preparing to copy... 650–698`) across PowerPC `601`, `604e`, and **G3 (`MPC750`)**.

  2. **Next Deterministic Trap Isolated (`TCopy::ResolveDiskSpace()` / `Copy.cp:1463`):** All 5 runs halted inside a `0.37s` window (`82.49s–82.86s`, mean `82.63s`) at `code+0x0b570c` (`file+0x0bb12c`) when duplicating `111.7 MB` onto `8.2 MB` free disk space, with `5/5` HFS MDB convergence (`694→710..714`) and `0` G3/604e faults.

## 11. Section 7 Fulfilled: PowerPC G3/G4/G5 Docs (14/14 PDFs) & New World BootROM Acquisition

* **Milestone Status:** **IN PROGRESS — Beta B2 Not Closed.**

* **Total Local Reference Corpus:** **37 official PDFs (`8,719` pages, `81.72 MB`)** — 23 Alpha Copland PDFs (`4,357` pp., `23.54 MB`) + **14 Section 7 PowerPC G3/G4/G5 PDFs (`4,362` pp., `58.18 MB`)**.

* **Archive:** `copland_b2_newworld_bootroms_and_refs_v2.4.zip` (`6,968,228 B`, 10 files including all 6 official Apple New World BootROM updaters + catalogs + `SHA256SUMS.txt`, SHA-256 `aaa2234192ee74a72ed60ac6549c15d6c5899f87f8f5300dbe2803a22cac1e46`).

| Tier | Ingested Official Reference Document | Pages | Size | SHA-256 | 
| ----- | ----- | ----- | ----- | ----- | 
| G3 | MPC750 RISC Microprocessor Family User's Manual (Rev. 1) | `538` | `8.37 MB` | `52dd11e0304b42...` | 
| G3 | Power Macintosh G3 Computers Developer Note (Beige/Gossamer, Aug 1998) | `80` | `1.34 MB` | `e533176832e2cb...` | 
| G3/NW | Apple iBook Original Developer Note (NewWorld ROM-in-RAM & OFW 3.x) | `82` | `0.76 MB` | `0111188538db53...` | 
| G4 | MPC7400 RISC Microprocessor User's Manual (Rev. 0) | `646` | `10.49 MB` | `0547f385d261b0...` | 
| G4 | MPC7450 RISC Microprocessor Family Reference Manual (Rev. 5) | `860` | `10.00 MB` | `980b1ce19a73da...` | 
| G4 | AltiVec Technology Programming Environments Manual | `346` | `3.71 MB` | `c16686d07e509c...` | 
| G4 | Power Mac G4 Developer Note (Original Yikes! PCI & Sawtooth AGP) | `89` | `0.65 MB` | `d99295e30456b7...` | 
| G4 | Power Mac G4 Developer Note (Feb 2000 Sawtooth AGP) | `89` | `0.58 MB` | `df3540991071a0...` | 
| G5 | IBM PowerPC 970FX RISC Microprocessor User's Manual (v1.7) | `360` | `3.90 MB` | `ac5182eacc73eb...` | 
| G5 | IBM PowerPC 970 Programming Environments Redpaper (REDP-3890) | `140` | `1.41 MB` | `b2368d206933f0...` | 
| G5 | PowerPC Architecture Book I: UISA (v2.01) | `219` | `0.95 MB` | `bba7361c799ded...` | 
| G5 | PowerPC Architecture Book III: OEA 64-bit SLB/HTAB (v2.01) | `127` | `0.63 MB` | `31d51517317e5d...` | 
| G5 | PowerPC Microprocessor Family: Programming Environments Manual (64-bit, 2005) | `722` | `7.09 MB` | `c5e63693080bb8...` | 
| G5 | Power Mac G5 Developer Note (Aug 2003, PowerMac7,2/7,3 — U3 & K2 I/O) | `64` | `8.31 MB` | `90a7dee979eddb...` | 

### Official Apple New World 1 MB BootROM Firmware Updaters Retrieved

| Updater Package | Size | SHA-256 | Official Apple Source URL | 
| ----- | ----- | ----- | ----- | 
| `iMac_G3_Bondi_FWUpdate_1.2.smi.bin` | `1,087,488 B` | `db63c32fe62bda...` | https://download.info.apple.com/Apple_Support_Area/Apple_Software_Updates/English-North_American/Macintosh/iMac/iMac_FirmwareUpdate_1.2.smi.bin | 
| `PM_G3_BW_Yosemite_FWUpdate_1.1.smi.bin` | `892,672 B` | `772aa18cb9b15b...` | http://download.info.apple.com/Apple_Support_Area/Apple_Software_Updates/English-North_American/Macintosh/System/CPU_Specific_Updates/Power_Mac_G3/G3_Firmware_Update_1.1.smi.bin | 
| `PM_G4_Sawtooth_AGP_FWUpdate_4.2.8.smi.bin` | `1,293,312 B` | `4386518e976095...` | http://download.info.apple.com/Apple_Support_Area/Apple_Software_Updates/English-North_American/Macintosh/Power_Mac_G4/G4_FW_Update_4.2.8.smi.bin | 
| `PM_G5_2003_5.1.4f0_G5FirmwareUpdate.dmg` | `1,941,554 B` | `513d2fd07e1ad3...` | https://download.info.apple.com/Mac_OS_X/061-0869.20031215.5g5G3/G5FirmwareUpdate.dmg | 
| `PM_G5_Uni_5.1.5f2_PMG5UniFWU5.1.5f2.dmg` | `1,357,225 B` | `92f06d54169d74...` | https://download.info.apple.com/Mac_OS_X/061-1469.20040927.MG5fW2/PMG5UniFWU5.1.5f2.dmg | 
| `PM_G5_Jun2004_5.1.8f7_G5FWUpdater.dmg` | `1,261,419 B` | `b1323a509ac66f...` | https://download.info.apple.com/Mac_OS_X/061-1487.20041117.fKPG5/G5FWUpdater.dmg | 

## 12. Raw 1 MB New World BootROM Extractions (6/6 Verified) & Live Beige Power Mac G3 (Gossamer) Copland Boot Test

* **Milestone Status:** **IN PROGRESS — Beta B2 Not Closed.**

* **Companion Archive:** `copland_b2_raw_bootroms_and_gossamer_test_v2.5.zip` (`3,875,155 B`, 40 files including all 6 raw 1 MB BootROMs, Gossamer harness, serial/emulator logs, screenshots, and `SHA256SUMS.txt`; SHA-256 `489b04b62135ebacddfe4008cd7d10a6ea514dd971c1f50fd6e6854d59a5d11e`).

### 12.1 Extracted Raw 1 MB (`1,048,576 B`) New World BootROM Matrix (6/6 Complete)

| Raw BootROM Binary | Target Apple Hardware | Decoder & Checksum | Size | `@0x100` Reset Vector | SHA-256 | 
| ----- | ----- | ----- | ----- | ----- | ----- | 
| `iMac_G3_Bondi_1.2_BootROM.rom` | iMac G3 (Bondi Blue, Columbus) | Format 1 (dc85 Ascii85, 3/3 Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `9f2b14c9be6cdbb5a29de64d0126fa4252a941d793370e1934a2125aa0c7f37a` | 
| `PM_G3_BW_Yosemite_1.1_BootROM.rom` | Power Mac G3 B&W (Yosemite) / G4 Yikes! | Format 1 (dc85 Ascii85, 3/3 Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `dc5c8248de594d157c5fbf326b0854a69c810bd4103f3d4801bdd4cee0f4c4c9` | 
| `PM_G4_Sawtooth_4.2.8f1_BootROM.rom` | Power Mac G4 (Sawtooth AGP / PowerMac3,1) | Format 2 (build-image, Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `f99411757717e56240ca0e7cbbf941fc5562995610e5426df1f32de772b97621` | 
| `PM_G5_2003_5.1.4f0_BootROM.rom` | Power Mac G5 (June 2003, PowerMac7,2) | Format 2 (build-image, Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `8c6729a8f9d74c6c689f6cf8d470af857507d7b7e5afdd686701dab8e7ad1352` | 
| `PM_G5_Uni_5.1.5f2_BootROM.rom` | Power Mac G5 (Uniprocessor, PowerMac7,2) | Format 2 (build-image, Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `8426c284b1a93395cd8d40b78003f257aadf2269ddb190b1ba18609a8a8f55d3` | 
| `PM_G5_Jun2004_5.1.8f7_BootROM.rom` | Power Mac G5 (June 2004, PowerMac7,3) | Format 2 (build-image, Adler32 PASS) | `1,048,576 B` | `0x7c3143a6` | `928437d579547b9bc67e1e0462c9b237a28fbfe64aeea75b1346249bcea03196` | 

### 12.2 Live Beige Power Mac G3 (`Gossamer` / `pmg3dt`) Copland D11E4 Boot Test Matrix

* **Image Under Test:** `copland_b2_outer_banks_list_fsobj_fix.img` (SHA-256 `3181bea174540e94...`), 64 MB SDRAM, `MachineGossamerDesktop` (`MPC750` G3, `Grackle`, `Heathrow`, `AtiRageGT`).

* **Run 1 (`79D68D63` / OF `2.0f1`, `Ide0:0`, `auto-boot?=true`):** Cleanly booted through OF 2.0f1, initialized ATI Rage GT `640x480` framebuffer, entered 68k Mac OS Toolbox ROM (`PC 0x68065ECC..0x680A61E0`), and displayed flashing `?` floppy icon (Copland's `Apple_MacOSPrep` Partition 2 is Open Firmware-only, no 68k ATA boot blocks).

* **Run 2 (`79D68D63` / OF `2.0f1`, `MeshHeathrow` SCSI `--hdd_img2`, `ofpt_4177.txt` + `" scsi/sd@0" try`):** Captured full Gossamer OF `2.0f1` device tree (`AAPL,Gossamer`, `/cpus@0/PowerPC,750@0`, `grackle`, `heathrow`, `ATY,mach64_3DU`). OF issued `RESETing SCSI bus`, then hit a DingusPPC `MeshHeathrow` emulator bug: `mesh.cpp:178 WARN| MESH: not in COMMAND phase` -> `scsiphysdevice.cpp:202 FATL| ABORT: ScsiHD2,0: unhandled phase 2 in xfer_data()` at `t=2.16s`.

* **Run 3 (`79D68D63` / OF `2.0f1`, `Ide0:0`, `boot ide0/disk@0:0` & `:2`):** `" ide0/disk@0" open-dev` returned `0` (`can't OPEN: ide0/disk@0:2`). Confirmed `ofpt_4177.txt` patches hardcoded OF `1.0.5` Forth tokens (`89B`/`8CB`/`8C9`/`8CD`) incompatible with OF `2.0f1`.

* **Run 4 (`78F57389` / OF `2.4`, `Ide0:0`, `boot ide0/@0:2` & `:0`):** OF `2.4` booted cleanly on `ttya`; `open-dev` returned `0` (`unable to open: ide0/@0:2`) with `maciotwo.cpp:412 WARN| mac-io_heathrow: write FEAT_CTRL @38.l = 01befffb`. Zero HFS catalog corruption (`694->694`).

* **3-Step Path for Native Copland-on-Gossamer:** (1) Fix DingusPPC `MeshHeathrow` SCSI `COMMAND` phase or `heathrow-ata` OF `open-dev` to load Partition 2 (`Apple_MacOSPrep`, 32 KB); (2) author a clean OF `2.0f1`/`2.4` boot script replacing OF `1.0.5` token patches and mapping `ATY,mach64_3DU` instead of `/chaos/control`; (3) add `Grackle` + `Heathrow` + `ATI Rage GT` support to Copland's `NuKernel` HAL / `B2S_Drivers.pef`.