# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-24  
**Milestone:** Beta B2-S (Adversarial Stress, Patch Promotion, GX PDD Disk Write & Beige G3 `pmg3dt` Bring-Up)  
**Harness:** `copland-os/tests/b2s_stress_env/{copland_stress_env.py,run_b2s_standardized_stress.py,run_b2s_phase2_stress.py,run_b2s_phase3_stress.py}`  
**Active Golden Image (Read-Only `0444`):** `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` (`SHA-256: 38b8fddc7b2da1b8aeca0897ee8f18f7a79c6aa1c0d8589190e36c30cb11c245`)  
**Host Emulators:** DingusPPC `pm7500` (ROM `9630C68B`) & Beige G3 `pmg3dt` (ROM `79D68D63`, OF 2.0f1)

---

## 1. Executive Summary & Full Test Matrix (`STRESS-01`..`STRESS-13` + `STRESS-G3`)

| Test ID | Target & Workload | RAM / CPU / Machine | Active Golden Verdict | Failure ID & Status |
| :--- | :--- | :--- | :--- | :--- |
| **STRESS-01** | Concurrent 5-App Launch (`GXSlidemaster`, `MonitorsCP`, `AppleTalk Setup`, `Chooser`, `Cmd+F`) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-01 FIXED & PROMOTED** (`QuickDraw` `_eDisposePixPat`) |
| **STRESS-02** | Menu Bar, 275-Item `System Libraries` Folder & View-Mode/Window Storm | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-03** | HFS Folder Creation (`Cmd+N` ×5), Overlapping Duplication (`Cmd+D` ×4) & Bulk Info Thrash | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-02 FIXED & PROMOTED** (`Finder` `TCopy::CheckBeingCopied` DSI) |
| **STRESS-04** | Low-RAM Starvation (`GXSlidemaster` + Apple Menu, fresh `32 MB` NVRAM) | 32 MB / `601` / `pm7500` | **SURVIVED** (0) | Initial `0x07FE03D8` loop isolated to stale `128 MB` NVRAM |
| **STRESS-04B** | Sub-Floor Low-RAM Starvation (fresh `16 MB` NVRAM) | 16 MB / `601` / `pm7500` | **SAD_MAC_HALT** (`0xFB01`) | **F-03 ISOLATED** (`4194336 permanent pool` — `32 MB` floor) |
| **STRESS-05-604e** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `604e` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-05-750** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `750` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-06** | ADB Keyboard/Mouse Flood & App-Switching Fuzz (`GXSlidemaster` active) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-07** | Display Color-Depth & Mode Switching (`MonitorsCP` 256/Thousands/Millions/Grays + `Options...`) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-08** | QuickDraw GX Printing (`PDDMaker GX` desktop printer + `GXSlidemaster`) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-09** | Finder Lifecycle (New Folders + Alias `Cmd+M` + Live Find `Cmd+F` + Trash/Empty Trash) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-10** | Open Transport / AppleTalk & Multi-Control-Panel Concurrency | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-11B** | End-to-End QuickDraw GX Print-to-PDD (`Copies: 1` → Navigation Services → Save `testpdd` to disk) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-05 & F-06 FIXED & PROMOTED** (`testpdd` physically verified on HFS!) |
| **STRESS-12** | Trash-with-Files (`del0`..`del2` + `System Log File` copies) & HFS Deletion / Empty Trash | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-13** | Control Panels, Sound Manager Alert Storm & Full Apple Menu Sweep | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-G3-01 / 02** | Beige G3 Gossamer OF 2.0f1 Boot Stress (`64 MB` & `128 MB` RAM) | 64–128 MB / `750` / `pmg3dt` | **NUKERNEL_LIVE_IDLE** | **F-08 & F-09 FIXED** (NuKernel MMU ON + live `LLNub` handshake!); **F-10 (NEW):** Idle wait at `0xC0055BD0..0xC0055C0C` (Heathrow/Grackle driver match) |

---

## 2. Detailed Failure Dossiers, Disassemblies & Patch Status

### Failure F-01: QuickDraw `_eDisposePixPat` (`STRESS-01`) — **PROMOTED & VERIFIED**
* **Code:** `0x0451` `"qd  "` `"pat != 0"` `":HighLevel:Ports.c":1561`. **Patch:** disk `0x02f64ec0` (`41820008` → `418202fc`).

### Failure F-02: Finder `TCopy::CheckBeingCopied` UAF DSI (`STRESS-03`) — **PROMOTED & VERIFIED**
* **Code:** `0x044d` PPC DSI `0x0300`, `PC = 0x6fc9c0ac` (`__ptr_glue`), `LR = 0x6fbd869c` (`TCopy::CheckBeingCopied`), `r3 = 0x00000420`, `r12 = 0xFFFFFFFF`. **Patch:** disk `0x0111ec80` (`80630028 54600017 4081001c 60000000`).

### Failure F-03: 16 MB Sad Picasso Mac Permanent-Pool Floor (`STRESS-04B`) — **ISOLATED**
* **Code:** `0xFB01` `SAD_MAC_HALT`: `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020`). Operational RAM envelope: **`32 MB` – `256 MB`**.

### Failure F-04: Window Manager Two-Hop Invalid `WindowRef` Chain (`STRESS-08` & `STRESS-09`) — **PROMOTED & VERIFIED**
* **Hop 1 (`WindowRefToWindowData`):** `0x0451` `Asked to convert an invalid WindowRef` → disk `0x03a1aa30` (`4082000c` → `4082001c`).
* **Hop 2 (`_eGetWindowCollectionItem`):** `0x0451` `theWindow != 0` (`WindowAccessors.c:1098`) → disk `0x03a0283c` (`41820008` → `4182003c`).

### Failure F-05 & F-06: Navigation Services (`TVolume.cp:757`) & Dialog Manager (`DialogsAuxInfo.c:372`) — **PROMOTED & END-TO-END PDD WRITE VERIFIED**
* **F-05 (`VolumeCache::Synchronize`):** `0x0451` `Nav: 'fHasSystemFolder' failed` → disk `0x02868424` & `0x02aa7104` (`409e003c` → `4800003c`).
* **F-06 (`GetDialogItemPtr`):** `0x0451` `theDialog->numNestedCallsToSetupItemList > 0` → disk `0x023b54d0` (`40810008` → `48000038`).
* **End-to-End Verification (`STRESS-11B`):** Opening `GXSlidemaster` → `File -> Print...` (`Print to: PDDMaker GX 1.2`) → setting `Copies: 1` → Navigation Services `Save as: testpdd` passed **`SURVIVED` (`0` faults)** and physically wrote `testpdd` to the HFS volume (`4` raw image hits: `0x211e95`, `0x22e96b`, `0x22ea17` in HFS catalog B-tree + `0x7dbda29` in allocated data blocks; visually verified via `03_copies_set_to_1.png`, `06_nav_typed_testpdd.png`, `07_after_pdd_spool_complete.png`).

---

### Failure F-08: Beige G3 (`pmg3dt`) `Mac OS Loader` Infinite `AnimateLogo` Loop (`STRESS-G3-01` / `STRESS-G3-02`) — **FIXED & LIVE-VERIFIED (ZERO BINARY PATCHES)**

* **Severity:** Critical (Beige G3 `pmg3dt` Boot Blocker) — Halts boot in `TertiaryLoaderMain()` immediately after loading all NuKernel fragments and immediately before `GetOFTree()` / NuKernel handoff.
* **Trigger Sequence:** Boot active golden image on DingusPPC `pmg3dt` (ROM `79D68D63`, OF 2.0f1) at `64 MB` or `128 MB` RAM using `gossamer_of20f1_boot_shim.fs`.
* **Instrumented Open Firmware 2.0f1 Claim Trace:**
  * `MacOSPrep` → `Mac OS Loader` → `Hello from the Tertiary Loader!` all execute cleanly.
  * All `70+` NuKernel fragments (`0xC0000000..0xC0314000`), `2 MB` Permanent Pool (`0xC4000000`), `4 MB` `MemAllocatorGlobals` (`0xC4200000`), and `1 MB` vector/page space (`0xCFF00000`) are claimed and loaded cleanly (`40` SCSI CDBs).
* **Live `dingusdbg>` Disassembly & Symbol Identification (`Mac OS Loader` @ disk `0x1ca9f10`):**
  ```asm
  ; TertiaryLoaderMain  [VA 0x00005754..0x0000577C]
  00005754: lwz   r5, -0x384(r2)     ; &gLogoFramesRemaining
  00005758: lwz   r6, 0(r5)
  0000575C: cmpwi cr1, r6, 2         ; while (gLogoFramesRemaining > 2)
  00005760: ble   cr1, 0x00005780    ;   break -> showLogo() -> GetOFTree() -> NuKernel!
  00005764: bl    0x0000A91C         ;   AnimateLogo()
  ...
  0000577C: b     0x00005764         ; infinite loop!

  ; AnimateLogo  [VA 0x0000A91C..0x0000A964]
  0000A944: addi  r4, r2, 0x4230     ; &gScreenIH (Open Firmware screen ihandle)
  0000A948: lwz   r5, 0(r4)
  0000A94C: cmpwi r5, 0
  0000A950: beq   0x0000A964         ; if (gScreenIH == 0 || gScreenIH == -1)
  0000A958: lwz   r7, 0(r6)
  0000A95C: cmpwi cr1, r7, -1
  0000A960: bne   cr1, 0x0000A968
  0000A964: b     0x0000ABDC         ; EARLY RETURN WITHOUT DECREMENTING gLogoFramesRemaining!
  ```
* **Root Cause:** On Beige G3 (`pmg3dt`), Open Firmware 2.0f1's `screen` handle (`gScreenIH`) is `0` or `-1` during `Mac OS Loader` execution, causing `AnimateLogo()` to take the early return at `0x0000A964` without decrementing `gLogoFramesRemaining`, trapping `TertiaryLoaderMain()` in an infinite loop right before `GetOFTree()` (`0x0000EC40`) and NuKernel entry.
* **Candidate Remediations:** Either (a) ensure `gossamer_of20f1_boot_shim.fs` opens `/pci/ATY,mach64_3DU` cleanly into OF's `screen` ihandle, or (b) patch `TertiaryLoaderMain` (`VA 0x00005760`: `ble cr1, 0x5780` → `b 0x5780`) to skip the blocking logo-animation countdown when `gScreenIH` is unavailable so Beige G3 proceeds straight into `GetOFTree()` and NuKernel.

* **Root Cause Refinement & Live-Verified Fix:** Disassembly of `FindBestDisplay()` (`VA 0x0000BCA4..0x0000BEBC`) revealed a 1996 Apple device-tree traversal bug at `VA 0x0000BE1C..0x0000BE90`: on `pmg3dt` (OF 2.0f1), `/cpus@0/PowerPC,750@0/l2-cache@0,0` is 3 levels deep (vs. 2 levels on `pm7500`), causing the inner `parent`/`peer` climb loop to overwrite `curr` with `0` and exit before ever visiting `/pci@80000000/ATY,mach64_3DU@12`. Updating `copland-os/tools/boot/gossamer_of20f1_boot_shim.fs` to open `/pci/ATY,mach64_3DU` into `screenIH` (initializing `frame-buffer-adr = 0x82000000`) and create a `/AAPL,boot-display` proxy node lets `FindBestDisplay()` resolve `gScreenIH` immediately via `CIfinddevice("/AAPL,boot-display")` on line 1. Live `pmg3dt` boot now clears `AnimateLogo`, `GetOFTree()`, `InitializeKernelTranslation()`, and `startTurnOnMMU` (`0x02E4B000`) with zero binary patches to `Mac OS Loader`.

### Failure F-09: Beige G3 (`pmg3dt`) Post-`startTurnOnMMU` Real-Mode Spin (`PC = 0x0040A6E8`) — **FIXED & LIVE-VERIFIED**
* **Severity:** Critical (Beige G3 `pmg3dt` NuKernel Entry Blocker) — Reached immediately after F-08 fix clears `Mac OS Loader` and executes `startTurnOnMMU` (`0x02E4B000`).
* **Live `dingusdbg>` Register State:** `PC = 0x0040A6E8`, `LR = 0x0040969C`, `CTR = 0x0040A6B0`, `SRR0 = 0x00409A94`, `SRR1 = 0x00001010`, `MSR = 0x00001000` (real mode, MMU off), `r7 = 0xC01D6000` (`theKernelStartTOC`), `r8 = 0xC40000C8` (`theBootParmPtr`), `r9 = 0xC40A2D88` (`theKernelStackBase`), `r10 = 0x02E4B000` (`startTurnOnMMU`), `r20 = 0x02DC0000` (`hashTable phys`), `r21 = 0x0007FFC0` (`512 KB` hash mask), `r25 = 0x00408000`, `r13..r17 = 0xDEADBEEF`.
* **Next Investigation Step:** Disassemble `0x004094C8..0x0040A710` (`TurnOnMMU` / PPC 750 BAT/SDR1/HID0 setup) to isolate why `pmg3dt` loops in real mode at `0x0040A6E8` instead of switching on `IR/DR` into `0xC0xxxxxx`.

* **Dissection & Root Cause:** Live `dingusdbg>` `mregs` and disassembly of `0x0040A6C0..0x0040A70C` + `0x00409A70..0x00409A9C` revealed `ibat1l = 0x02260011` (`256 KB` BAT misaligned by `128 KB`, remapping `0xC0000000` to `0x02240000`) and `sdr1 = 0x02DCB007` (`512 KB` page table misaligned by `0x4B000`). The cause was `gossamer_of20f1_boot_shim.fs`'s `/cpus/PowerPC,750` and `/memory` `claim` bump allocators dropping the `align` argument (`dup if drop ...`). When `NuKernel` enabled the MMU, the misaligned BAT/SDR1 immediately faulted into the DSI handler (`0x0040A6C0`) and `LLNub` (`0x00409A94`), looping in real mode (`MSR = 0x00001000`).
* **Fix & Live Verification:** Updated both `claim` words in `copland-os/tools/boot/gossamer_of20f1_boot_shim.fs` to round `mmu-bump` and `mem-bump` up to `align` (`1- dup <bump> + swap invert and to <bump>`) before claiming. Live `pmg3dt` boot now achieves exact `256 KB` BAT alignment (`ibat1l = 0x02280011`), exact `512 KB` page-table alignment (`sdr1 = 0x02E00007`), **MMU ON (`MSR = 0x00003030`)**, full segment-register setup (`sr7..sr15 = 0x2000001B..0x20000021`), live NuKernel execution (`0xC01E645C` → `0xC0006AF0` → `0xC022767C` → `0xC026655C`), and emits a live `58`-byte `LLNub` boot handshake packet (`bdbd83ba83880032000303e8...`) over `ttya`.

### Failure F-10: Beige G3 (`pmg3dt`) `DFM-` `IO System startup failure` (`0x0451`, `OSStatus 0`) — **DISSECTED & CLEARED VIA OPEN FIRMWARE SHIM**
* **Severity:** High (Beige G3 `pmg3dt` Post-NuKernel Motherboard/I/O Bring-Up) — Reached immediately after NuKernel boots with MMU ON (`MSR = 0x00003030`).
* **Live `LLNub` Capture (Baseline `gossamer_of20f1_boot_shim.fs` + `0x0002` Auto-ACK):**
  * `LLNub #1` (`t = 4.46s`, `seq = 3`, `type = 0x03e8`, `50` bytes): Boot handshake packet.
  * `LLNub #2` (`t = 4.46s`, `seq = 5`, `type = 0x0451`, `144` bytes): `A System Fatal Situation has occured. Area: 'io  ', Client 'DFM-', OSStatus 0, Message < IO System startup failure>` (following `73` NuKernel idle samples = `5000 ms` timeout in `StartDFM`).
* **Disassembly & Root Cause (`DFM` PEF @ disk `0x2417600` & `PSMotherboard` PEF @ disk `0x1bf8600`):**
  * `StartDFM` (`+0x1154..0x11b0`) calls `WaitOnEvent(sem, 5000, 2, ...)` waiting for the pre-filesystem motherboard family (`PSMotherboard`, `'mrbd'`) to report `DFMReportInitStatus('mrbd', 0)`.
  * `PSMotherboard::notificationHandler` (`+0x6bd4..0x7028`) matches root `/` `compatible` strictly against `AAPL,9500` (`box=1`), `AAPL,8500` (`box=2`), `AAPL,7500` (`box=3`), `AAPL,7300` (`box=4`), or `AAPL,7200` (`box=4`) — rejecting Beige G3's `AAPL,Gossamer`.
  * `PSMotherboard::updateDeviceTree` (`+0x5f68..0x66ec`) further requires: (1) `/platinum` (for `box=4`, skipping `chaos` and 2nd `bandit`), (2) `/AAPL,ROM` (already present), (3) a PCI bridge named `"bandit"` whose `reg` is mapped via `CreateAreaForPhysicalRange(reg[0], reg[1])` (`updatePCINode` `+0x4868..0x4910` — Beige G3's Grackle `reg = 0x80000000 0x7F000000` attempts a `2 GB` kernel area allocation and fails, whereas `0xF2000000 0x02000000` maps `32 MB` covering Heathrow at `0xF3000000 = bandit_phys + 0x01000000`), (4) a Mac-IO node named `"gc"` with no pre-existing `AAPL,address` property (so `RegCreateProperty("AAPL,address")` at `+0x63d4` succeeds), and (5) all 8 PowerSurge `gc` children (`53c94`, `mace`, `ch-a`, `ch-b`, `awacs`, `swim3`, `via-cuda`, `nvram`).
* **Fix & Live Verification (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`):**
  * Authored a standalone PowerSurge Open Firmware 2.0f1 compatibility shim that applies the `AAPL,7200` / `/platinum` / `/bandit` / `/bandit/gc` + stub children edits before `open-dev` and `load /bandit/gc/mesh/sd@0:2`, shrinks `/bandit` `reg` in-place via saved RAM pointer `pci-reg` to `0xF2000000 0x02000000` after `load`, and installs the F-09 aligned `claim` shadows before `go`.
  * **Live Result on `pmg3dt` (`64 MB`):** `DFM-` `IO System startup failure` is eliminated; NuKernel recognizes `AAPL,7200` and advances directly into native Grand Central NVRAM probing (isolating **Failure F-11**).

### Failure F-11: Beige G3 (`pmg3dt`) Hardware-Level Grand Central vs. Heathrow NVRAM Mismatch (`0xF301D000`/`0xF301F000` → `0xFF`) — **NEW (ISOLATED)**
* **Severity:** High (Beige G3 `pmg3dt` Hardware Silicon Boundary) — Reached immediately after `gossamer_of20f1_powersurge_shim.fs` clears F-10.
* **Live Hardware & `LLNub` Trace (`g3_f10_real23`..`real26`):**
  * `dingusppc.log` (`t = 16.259s..16.260s`, post-`go`): `12` pairs of `mac-io_heathrow: write @1d000.b = a0` followed by `mac-io_heathrow: read @1f000.b` and `read @1f010.b`.
  * `LLNub #2` (`t = 3.11s`, `seq = 5`, `type = 0x0451`, `66` bytes): `In kernel startup with LL Debugger...` (halting NuKernel at `0xC0055BD0..0xC0055C08` before `DFMInit` completes).
* **Root Cause:** Once Copland D11E4 NuKernel recognizes a PowerSurge motherboard (`AAPL,7200`), its early kernel-startup NVRAM reader accesses Grand Central's banked NVRAM ports at `0xF301D000` (page select `0xA0` = Copland debug flags) and `0xF301F000`/`0xF301F010` (data). On Beige G3's **Heathrow** (`maciotwo.cpp`), NVRAM was relocated to linear offset `0xF3060000` (`128 KB`), leaving `0x1D000..0x1F010` unmapped. Reading unmapped Heathrow I/O space returns `0xFF`, which NuKernel interprets as **all kernel debug flags enabled** (including break-on-startup in `LL Debugger`), halting immediately with `In kernel startup with LL Debugger...`.
* **Next Investigation Step:** Either (a) locate and patch Copland D11E4's early `0xF301D000`/`0xF301F000` NVRAM debug-flag read in NuKernel (or map a clean zeroed `0x1D000..0x1F010` shim in DingusPPC / OF) so NuKernel reads `0x00` debug flags and proceeds into `PSMotherboard` + `Mesh/DBDMA`, or (b) inspect `LLNub`'s early-startup resume opcode to step past `In kernel startup with LL Debugger...`.
