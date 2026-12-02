# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-29  
**Milestone:** Beta B2-S (Adversarial Stress, Patch Promotion, GX PDD Disk Write & Beige G3 `pmg3dt` Bring-Up)  
**Harness:** `tests/b2s_stress_env/{copland_stress_env.py,run_b2s_standardized_stress.py,run_b2s_phase2_stress.py,run_b2s_phase3_stress.py}`  
**Reproducible Golden Builder:** [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py) (builds reproducible `256 MB` B2-S / Gossamer disk images via HFS Catalog resolution from the `120 MB` `copland_b2_outer_banks.img` archive baseline)  
**Historical Scratch Baseline (Uncommitted `0444`):** `copland_b2s_256mb_ram256_tm_qd_copy_wm_navfix.img` (`SHA-256: 38b8fddc7b2da1b8aeca0897ee8f18f7a79c6aa1c0d8589190e36c30cb11c245`)  
**Host Emulators:** DingusPPC `pm7500` (ROM `9630C68B`) & Beige G3 `pmg3dt` (ROM `79D68D63`, OF 2.0f1; emulator changes committed in [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch))

**F-Series scope (owner decision, 2026-11-30):** the F-Series (`F-01` onward) recorded in this ledger is the **Beta-stage** failure series (Beta B2-S and Beta B3 "Piedmont"). It continues as one sequence through the Beta stage and closes when the project enters its final stages of development, where a new failure series starts (name and numbering set by the owner then).

**FBB sub-series (owner decision, 2026-12-02):** failures caused by the 68K runtime (the Blue Box: 68K programs running under Copland) are filed in a sub-series of the Beta F-Series numbered **`FBB-1`, `FBB-2`, …**, starting with `FBB-1` (`_Pack7` selectors, below). The other comparison defects (`D2`–`D11`) are candidates, subject to reappraisal: each gets an `FBB` number only once dissection shows it lies in the 68K runtime.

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
| **STRESS-07** | Display Color-Depth & Mode Switching (`MonitorsCP` 256/Thousands/Millions/Grays + `Options...`) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) (pre-coverage-repair) | **F-23 DISSECTED & CLEARED LIVE (B3, 2026-11-30)** (`WindowNudging.c` `F-23a`/`F-23b`; residual debug asserts `WindowEvents.c:976`, `CoreClassicButtons.c:590`) |
| **STRESS-08** | QuickDraw GX Printing (`PDDMaker GX` desktop printer + `GXSlidemaster`) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-09** | Finder Lifecycle (New Folders + Alias `Cmd+M` + Live Find `Cmd+F` + Trash/Empty Trash) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-10** | Open Transport / AppleTalk & Multi-Control-Panel Concurrency | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-11B** | End-to-End QuickDraw GX Print-to-PDD (`Copies: 1` → Navigation Services → Save `testpdd` to disk) | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | **F-05 & F-06 FIXED & PROMOTED** (`testpdd` physically verified on HFS!) |
| **STRESS-12** | Trash-with-Files (`del0`..`del2` + `System Log File` copies) & HFS Deletion / Empty Trash | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-13** | Control Panels, Sound Manager Alert Storm & Full Apple Menu Sweep | 128 MB / `601` / `pm7500` | **SURVIVED** (0) | — |
| **STRESS-G3-01 / 02** | Beige G3 Gossamer OF 2.0f1 Boot Stress (`64 MB` & `128 MB` RAM) | 64–128 MB / `750` / `pmg3dt` | **DESKTOP_OK** | **F-08..F-21 CLEARED LIVE**; live `pmg3dt` (`128 MB`) on [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py) `256 MB` Gossamer build (`hfsck -v` clean, `36,600` free blocks, incl. 11 Beta B2 Finder guards): **11 / 11 (`STRESS-01`, `02`, `03`, `06`, `07`, `08`, `09`, `10`, `11`, `12`, `13`) `SURVIVED (0)`**; `STRESS-04` (`32 MB`) hit `WHITE_SCREEN_HALT` (`mem-bump = 0x02000000`). On `pm7500` (`copland_b2s_256mb_pm7500.img`): **13 / 14 `SURVIVED (0)`** (`STRESS-01`..`12` incl. `32 MB` `STRESS-04` and `256 MB` `STRESS-05` `604e`/`750`; `STRESS-13` hit `0x0451` `NB TeardownATConfig - gConfigor is not NULL`). See [Gossamer_B2S_256MB_Verification_Summary.md](Gossamer_B2S_256MB_Verification_Summary.md). |

---

## 2. Detailed Failure Dossiers, Disassemblies & Patch Status

### Failure F-01: QuickDraw `_eDisposePixPat` (`STRESS-01`) — **PROMOTED & VERIFIED**
* **Code:** `0x0451` `"qd  "` `"pat != 0"` `":HighLevel:Ports.c":1561`. **Patch:** `System Libraries:Quickdraw` data fork `+0x298c0` (`120 MB` disk `0x01bbf4c0`, historical `256 MB` scratch `0x02f64ec0`; `41820008` → `418202fc`).

### Failure F-02: Finder `TCopy::CheckBeingCopied` UAF DSI (`STRESS-03`) — **PROMOTED & VERIFIED**
* **Code:** `0x044d` PPC DSI `0x0300`, `PC = 0x6fc9c0ac` (`__ptr_glue`), `LR = 0x6fbd869c` (`TCopy::CheckBeingCopied`), `r3 = 0x00000420`, `r12 = 0xFFFFFFFF`. **Patch:** `Finder` data fork `+0xba680` (`120 MB` disk `0x002aba80`, historical `256 MB` scratch `0x0111ec80`; `80030028 28000000 4182001c 80630028` → `80630028 54600017 4081001c 60000000`).

### Failure F-03: 16 MB Sad Picasso Mac Permanent-Pool Floor (`STRESS-04B`) — **ISOLATED**
* **Code:** `0xFB01` `SAD_MAC_HALT`: `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020`). Operational RAM envelope: **`32 MB` – `256 MB`** on `pm7500` (`64 MB` – `128 MB` on `pmg3dt` with stock `64 KB` permanent pool; `256 MB` RAM on `pmg3dt` hits DSI `0x0300`, while forcing the `2 MB` `Mac OS Loader` permanent-pool override on `pmg3dt` triggers `Dispatcher: No kernel stacks available!`).

### Failure F-04: Window Manager Two-Hop Invalid `WindowRef` Chain (`STRESS-08` & `STRESS-09`) — **PROMOTED & VERIFIED**
* **Hop 1 (`WindowRefToWindowData`):** `0x0451` `Assert "windowRef != 0 && windowRef != (WindowRef) -1"` / `Asked to convert an invalid WindowRef` (`WindowReference.c:328`) in `System Libraries:Windows:Windows` data fork: guards `windowRef == 0` (`+0x203cc` / `120 MB` `0x01e827cc`: `41820018` → `41820080`), `windowRef == -1` (`+0x203dc` / `120 MB` `0x01e827dc`: `41860008` → `41860070`), and `!IsValid` (`+0x20430` / `120 MB` `0x01e82830`, historical `256 MB` scratch `0x03a1aa30`: `4082000c` → `4082001c`).
* **Hop 2 (`_eGetWindowCollectionItem`):** `0x0451` `theWindow != 0` (`WindowAccessors.c:1098`) → `System Libraries:Windows:Windows` data fork `+0x0823c` (`120 MB` `0x01e6a63c`, historical `256 MB` scratch `0x03a0283c`; `41820008` → `4182003c`).

### Failure F-05 & F-06: Navigation Services (`TVolume.cp:757`) & Dialog Manager (`DialogsAuxInfo.c:372`) — **PROMOTED & END-TO-END PDD WRITE VERIFIED**
* **F-05 (`VolumeCache::Synchronize`):** `0x0451` `Nav: 'fHasSystemFolder' failed` → `System Libraries:IconServer` (`+0x08e24`, `120 MB` `0x00d91a24`, historical `256 MB` `0x02868424`) & `System Libraries:Navigation` (`+0x52b04`, `120 MB` `0x00fcdf04`, historical `256 MB` `0x02aa7104`; `409e003c` → `4800003c`).
* **F-06 (`GetDialogItemPtr`):** `0x0451` `theDialog->numNestedCallsToSetupItemList > 0` → `System Libraries:Dialogs` (`+0x03ed0`, `120 MB` `0x009b02d0`, historical `256 MB` `0x023b54d0`; `40810008` → `48000038`).
* **End-to-End Verification (`STRESS-11B`):** Opening `GXSlidemaster` → `File -> Print...` (`Print to: PDDMaker GX 1.2`) → setting `Copies: 1` → Navigation Services `Save as: testpdd` passed **`SURVIVED` (`0` faults)** and physically wrote `testpdd` to the HFS volume (`4` raw image hits: `0x211e95`, `0x22e96b`, `0x22ea17` in HFS catalog B-tree + `0x7dbda29` in allocated data blocks; visually verified via `03_copies_set_to_1.png`, `06_nav_typed_testpdd.png`, `07_after_pdd_spool_complete.png`).

> **Note on `F-07`:** Failure ID `F-07` is intentionally unassigned/skipped in the sequential numbering between `F-06` and Beige G3 bring-up `F-08`.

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

### Failure F-11: Beige G3 (`pmg3dt`) `OFBooter` `readKeyMap` Option-Key Fallback & `LLNub` Startup Halt (`In kernel startup with LL Debugger...`) — **DISSECTED & CLEARED LIVE**
* **Severity:** High (Beige G3 `pmg3dt` NuKernel Startup Debugger Halt) — Reached immediately after `gossamer_of20f1_powersurge_shim.fs` clears F-10.
* **Live Hardware & `LLNub` Trace (`g3_f10_real23`..`real26`):**
  * `dingusppc.log` (`t = 3.446s..3.483s`, post-`go`): `12` pairs of `mac-io_heathrow: write @1d000.b = a0` followed by `mac-io_heathrow: read @1f000.b` and `read @1f010.b` (unmapped Grand Central banked NVRAM probe on Heathrow, which relocated NVRAM to `0xF3060000`).
  * `LLNub #2` (`t = 3.1s`, `seq = 5`, `type = 0x0451`, `66` bytes): `In kernel startup with LL Debugger...` (halting NuKernel before `Im_Initialization`, `StartDFM`, and `PSMotherboard`).
* **Exact Disassembly & Root Cause (`NuKernel` PEF @ `0x28b5600` & `OFBooter` PEF @ `0x1ca4480`):**
  * `NuKernel main()` (`code+0x909c..0x90bc`) calls `KeyIsPressed(58)` (`bl 0x8c08`, testing bit 2 of byte 7 in `BootKeyMap` at `*(gBootInfoPtr + 56)`) and invokes `LLDebugStr("In kernel startup with LL Debugger...")` (`bl 0x5ec48`) if bit 58 (Option key) is set.
  * `OFBooter` (`PEF 0x1ca4480`) `readKeyMap` (`code+0x5280..0x5404`) calls `GetKeyMap` (`0x69e8`), which invokes Open Firmware `call-method "get-key-map"` on `stdin`. Because `pmg3dt` is booted with `input-device=ttya` for serial `LLNub`, `get-key-map` fails (`"GetKeyMap: GET-KEY-MAP failed (no such service)"`).
  * On failure (`code+0x5340..0x5398`), `readKeyMap` logs `"Can't get keyboard map; setting option key down for debugging"` and deliberately executes `li r8, 4` (`0x39000004`) at `code+0x5378` (disk offset `0x1ca99b8`), writing `BootKeyMap[1] = 0x00000004` (bit 58 = Option key) to force NuKernel into `LL Debugger`.
* **Two Independent Live-Verified Clearances (`copland-os/tools/boot/gossamer_f11_f12_llnub_probe.py`):**
  1. **Non-Destructive Scratch Patch (Rule 15):** Patching `0x1ca99b8` (`39 00 00 04` → `39 00 00 00`, `li r8, 4` → `li r8, 0`) zeroes `BootKeyMap` cleanly when `get-key-map` is unavailable. Live `pmg3dt` boot completely skips `"In kernel startup with LL Debugger..."` and executes `PSMotherboard`, `SWIM3` (`swim3.cpp:148`), and `MeshDriver` on Heathrow.
  2. **Targeted `LLNub Continue` Debugger Session (Unpatched Golden Image):** Disassembly of `TLLNub` (`vtable` @ `nk_data+0x95c8`, `DispatchPacket` @ `code+0x456a0`, `Continue__6TLLNubFv` @ `code+0x30f8c`, format string `"L{LLD}W"` — 5 big-endian fields: `L` = 4-byte `procID` (`I`), `L` = 4-byte `teamID` (`I`), `L` = 4-byte `taskID` (`I`), `D` = 8-byte `threadID` (`Q`), `W` = 2-byte `flags` (`H`) totaling 22 bytes) revealed the exact Continue command: **`ptype = 105` (`0x0069`)** with `struct.pack(">IIIQH", 0, 0, 0, 0, 0)`. Sending `cmd=105` live on `pmg3dt` returned `reply type=0x0000, body=0000` (`noErr`) and cleanly stepped past `"In kernel startup with LL Debugger..."` straight into `SWIM3` and `MeshDriver`.

### Failure F-12: Beige G3 (`pmg3dt`) `MeshDriver` Heathrow Chip ID Mismatch (`MESH ID = 0x04, should be 0xE2 for CHRP`) — **DISSECTED & CLEARED LIVE**
* **Severity:** High (Beige G3 `pmg3dt` Heathrow SCSI Bring-Up) — Reached immediately after F-11 is cleared (via either `0x1ca99b8` patch or `LLNub cmd=105`).
* **Live `LLNub` Capture (`0x0451`, `seq = 5/7`):** `'(MESH ID = 0x04, should be 0xE2 for CHRP'` (accompanied by `SWIM3: reading from 0x0 register` in `dingusppc.log`).
* **Exact Disassembly & Root Cause (`MeshDriver` PEF @ disk `0x1c0c600`, `code+0x2270..0x22b8`):**
  * `MeshDriver` probes the MESH chip ID register and compares against `0xE1` (`225`, Grand Central rev 1) at `code+0x2284` and `0xE2` (`226`, Grand Central/CHRP rev 2) at `code+0x2290`.
  * On Beige G3's Heathrow (`MeshController`), the chip ID register returns **`0x04`**, falling through `code+0x2298` (`b 0x22a0`, disk offset `0x1c0eef8`, `48 00 00 08`) into `DebugStr("MESH ID = 0x04, should be 0xE2 for CHRP")`.
* **Live-Verified Fix (`copland-os/tools/boot/gossamer_f11_f12_llnub_probe.py --patch-f12`):**
  * Patching `0x1c0eef8` (`48 00 00 08` → `48 00 00 78`, `b 0x22a0` → `b 0x2310`) — or stepping past with `LLNub cmd=105` — accepts Heathrow's MESH ID `0x04` cleanly and eliminates the `MESH ID = 0x04` halt, advancing into **Failure F-13**.

### Failure F-13: Beige G3 (`pmg3dt`) Dual Root Cause — `SCSI Family` `DFMRemovePlugIns` `DefaultAllocator.c:423` Bug (`F-13A`) & `BanditDriver` vs. Grackle PCI Config Space (`F-13B`) — **DISSECTED**
* **Severity:** High (Beige G3 `pmg3dt` Post-`MeshDriver` PCI & SCSI Family Boundary) — Reached immediately after clearing F-11 and F-12 on `pmg3dt`.
* **Live `LLNub` & Hardware Trace (Rule 14 `0x0451` vs `0x044d` Separated):**
  * `0x0451` (`LLNub #6`, `seq = 9`): `Assert Failed, Component "?*?*", Assert "block->magic == 'dblk'", File ":Allocators:Default:DefaultAllocator.c"; Line 423 #`
  * `0x0451` (`LLNub #8`, `seq = 11`): `Assert "header->type == kBlockType_Free || header->type == kBlockType_Used"`
  * `0x0451` (`LLNub #10`, `seq = 13`): `Assert "inHeader->type == kBlockType_Free || inHeader->type == kBlockType_Used"`
  * `0x044d` (`LLNub #12`, `seq = 15`): Hardware Exception — DSI (`exc_vector = 0x0300`), `PC = 0xC008044C`, `LR = 0xC00804B8`, faulting task `SP = 0x67BEF12C`.
  * `dingusppc.log`: `MESH: 2`, `SWIM3: 1`, `mac-io_heathrow: 278` (up from `38`), followed by `8,987,547` warnings of `ppcmmu.cpp:879 WARN| Access to unmapped physical memory, phys_addr=0xF2800000`.
* **Dissection — Sub-Issue F-13A (`SCSI Family` `PEF 0x1c32600` → `DFMRemovePlugIns` → `DefaultAllocator.c:423`):**
  * Live `dingusdbg>` stack walk of `0x67BEF120..0x67BEF5FF` matched exact LR deltas (`0x10C` and `0x10DC`) to **SCSI Family (`PEF 0x1c32600`)**:
    `SCSIAdmin` (`0xC02DFD3C`, `code+0x43ec`) → `NotificationHandler` (`0xC02DFE48`, `code+0x44f8`) → `FindAndInitializeDriver` (`0xC02E0F24`, `code+0x55d4`) → `DFMRemovePlugIns` (`code+0x55d0`, `bl 0x8a20`) → `PoolDeallocate(0xC4526340)` (`0xC024A9D8`) → `DefaultAllocator.c:423` (`0xC010FF88`).
  * Crucially, `FindAndInitializeDriver` **succeeded** in initializing `MeshDriver` and called **`DFMReportInitStatus('scsi', 0)` at `code+0x55a8`**. Immediately afterward (`code+0x55b0..0x55d0`), because `count = 84(r1) = 2` (`> 1` matched SCSI plugins on the device node), it invoked `DFMRemovePlugIns(entry, 'scsi', 2, 0xC4526340)`, tripping an Apple Copland D11E4 allocator mismatch bug (`block->magic == 'dblk'` on `0xC4526330`).
* **Dissection — Sub-Issue F-13B (`BanditDriver` `PEF 0x1bd3600` Hardcoded `0xF2800000`/`0xF2C00000` vs. Grackle `0xFEC00000`/`0xFEE00000`):**
  * Disassembly of **`BanditDriver` (`PEF 0x1bd3600`) `PCIPluginInitDeviceEntry` (`code+0x1648..0x1700`)** shows it takes the mapped `/bandit` base (`0xF2000000`) and hardcodes PowerSurge Bandit offsets via `oris`:
    * `code+0x1668` (`65 29 00 80`, `oris r9, r9, 0x80`): PCI Config Address = `base | 0x00800000` = **`0xF2800000`**
    * `code+0x1684` (`65 8c 00 c0`, `oris r12, r12, 0xC0`): PCI Config Data = `base | 0x00C00000` = **`0xF2C00000`**
    * `code+0x16a0`/`0x16bc` (`0xE0`): Special Cycle / IntAck = `base | 0x00E00000`
    * `code+0x16d8`/`0x16f4` (`0x1FA`/`0x1FC`): PCI I/O / Control = `base | 0x01FA0000` / `0x01FC0000`
  * On Beige G3 (`pmg3dt`), the PCI host bridge is **Grackle (MPC106)**, whose PCI Config Address and Config Data registers live at **`0xFEC00000`** and **`0xFEE00000`**, leaving `0xF2800000` unmapped and causing `BanditDriver` to spin continuously on unmapped physical memory (`8.98M` warnings in `18s`).
* **Live Fix & Verification (2026-11-24 — BOTH F-13A & F-13B CLEARED LIVE ON `pmg3dt`):**
  * **F-13A (`SCSI Family` `PEF 0x1c32600`, disk `0x1c38508` / `copland_b2_outer_banks.img` `0x228cb08`):** Patched `code+0x55b8` (`40 81 00 24`, PowerPC `bc` `BO=4/BI=1` = `bge cr0, 0x55dc` [branch if `!LT`], → `48 00 00 24` `b 0x55dc`) via `gossamer_f11_f12_llnub_probe.py --patch-f13a`. Eliminated all `DefaultAllocator.c:423` (`block->magic == 'dblk'`) assertions (`0x0451`) and the cascading `0x044d` DSI (`PC = 0xC008044C`).
  * **F-13B (`BanditDriver` `PEF 0x1bd3600` + OF shim `/bandit` `reg` size `0x0D000000`):** Disassembly of `PCIPluginConfigReadByte` (`code+0x01b8..0x01f0`) revealed why `0xF2800000` flooded `8,987,547` warnings — it spins forever in a write-and-readback verify loop (`stw r6,0(r5); lwz r5,0(r4); cmplw r5,r6; bne 0x1b8`) until Config Addr echoes back. Applied 4-instruction Grackle MPC106 Mechanism #1 translation (`--patch-f13b`: raw disk `0x1bd4a20` [`winref`/`b2_outer_banks`: `0x2235020`] `b +0x6f4` [PEF-relative `code+0x15f4`], `0x1bd5138` `oris r5,r5,0x8000`, `0x1bd5188` `addis r9,r9,0x0CC0`, `0x1bd51a4` `addis r12,r12,0x0CE0`) paired with `/bandit` `reg` = `0xF2000000 0x0D000000`.
  * **Live Telemetry:** Unmapped physical memory warnings dropped from **`8,987,547` → `0` (`Unmapped: {}`)**. Patched `BanditDriver` enumerated the entire Beige G3 Grackle PCI bus 0 (`00:0b.0..00:1f.0`), detected Heathrow (`00:10.0`) and ATI Rage (`00:12.0`), initialized `SWIM3` and `Cuda` (`viacuda`), and advanced cleanly to **Failure F-14**.

#### Failure F-14 — `pmg3dt` (`AwacsGCPlugIn` / task `'SNDF'` `RegistryPropertyGet("AAPL,address")` Failure on Native `davbus/sound` Node)
* **Status:** **CLEARED LIVE (2026-11-24 — `0` LLNub frames, `0` unmapped accesses across 30s)**
* **Debug Codes & Signals (Rule 14 — Separated):**
  * **Debug Message (`0x0451` `DebugStr`, `t = 3.41s`):** `LLNub seq=5, type=0x0451 (74 B)`: `"SoundPlugInInit: RegistryPropertyGet failed."`
  * **Hardware Exception (`0x044d` `TaskException`, `t = 3.50s` after `LLNub Continue` `cmd=105`):** `186 B` `0x044d` accompanied by `0x0451` `PrintfMsg`: `"Unhandled task exception at 0xC010A5B8, task 'SNDF', type kUnmappedMemoryException (0x300, data a..."` followed by repeating `0x0451` `"Unhandled non-task exception at 0xC0005D60, task 'SNDF', type kTrapException (0x700, program)"`.
* **Dissection (`AwacsGCPlugIn` `PEF 0x1aab600`, code @ `0x1aaba00`, `SoundPlugInInit +0x05c0..+0x07b4`):**
  * `SoundPlugInInit` calls `RegistryPropertyGet(entry, "AAPL,address", gAddresses, &size=20)` at `+0x0628`, expecting `gAddresses[0] = AWACS` (`0xF3014000`), `gAddresses[1] = Tx DBDMA ch 8` (`0xF3008800`), and `gAddresses[2] = Rx DBDMA ch 9` (`0xF3008900`). On error it calls `DebugStr` (`+0x0648`) and falls through with `gAddresses = {0, 0, 0}` into `OpenDBDMAChannel(0)` (`+0x0674`), triggering the `0x044d` DSI at `0xC010A5B8`.
  * Live OF 2.0f1 inspection of `/pci/mac-io` revealed that Beige G3 natively exposes `/pci/mac-io/davbus@14000` (which already carries `reg = 14000/1000, 8800/100, 8900/100` and `AAPL,interrupts = 11 8 9`) with a child `/pci/mac-io/davbus/sound@0,0` carrying `compatible = "awacs" "screamer"` and `device_type = "sound"` **without** `reg` or `AAPL,address`. `AwacsGCPlugIn` matched the child `davbus/sound` node instead of a direct `gc` child populated by `PSMotherboard`.
* **Live Fix & Verification:** Updated `gossamer_of20f1_powersurge_shim.fs` to remove the duplicate stub `awacs` node, delete `compatible` and `device_type` from `/pci/gc/davbus/sound`, and rename native `/pci/gc/davbus` to `awacs` (`device-type = "sound"`). `PSMotherboard` automatically populated `AAPL,address` and `driver-ist` on `/bandit/gc/awacs`; live `pmg3dt` boot confirmed `AwacsGCPlugIn` initialized Heathrow audio (`mac-io_heathrow: DMA_AUDIO_IN write @00.l = 000000c8` at `t = 26.457s`) with **`0` LLNub events** and **`0` unmapped accesses** over 30s.

#### Failure F-15 — `pmg3dt` (Heathrow MESH IRQ `0x0C` Routing Mismatch & DingusPPC Soft `ResetMesh` `int_mask` Wipe)
* **Status:** **DISSECTED & CLEARED LIVE (2026-11-24 — Heathrow MESH IRQ `0x0C` (`00100000`) delivered live 3x into `MeshDriver` ISR)**
* **Debug Codes & Signals (Rule 14 — Separated):**
  * **LLNub Events (`0x0451` / `0x044d` / `0x044c`):** **`0`** across 30s (`Unmapped: {}`).
  * **Behavioral Signal:** `MeshDriver` initiated a live SCSI `SELECT (0x22)` on target `0` (`MESH: selection completed`), but Heathrow never delivered IRQ `0x0C` to `MeshDriver`, leaving NuKernel in its idle loop (`PC = 0xC0018F5C..0xC0018F6C`).
* **Dissection — Two Compounding Root Causes (`F-15A` + `F-15B`):**
  * **F-15A (`PSMotherboard` `PEF 0x1bf8600` `+0x47dc`, disk `0x1bfcddc`):** `PSMotherboard::initializeInterruptTree` assigns `/bandit/gc/mesh` Grand Central's `DevSCSI1` (`IRQ 0x0D` / bit 13, `00201400`) + `DmaSCSI1` (`DMA IRQ 0x0A`) via `addi r4, r1, 104` (`38 81 00 68`), whereas Heathrow routes MESH to `IRQ 0x0C` (bit 12, `00101400`) + `DMA IRQ 0x00` (`DevSCSI0`/`DmaSCSI0`, `r1+80`).
  * **F-15B (DingusPPC `devices/common/scsi/mesh.cpp:56` `MeshController::reset(false)`):** Live `--log-verbosity 9` tracing showed `MeshDriver` sets `MeshReg::IntMask = 0x07` (`@10090.b`) at `t = 32.002s`, then issues a soft `SeqCmd::ResetMesh` (`@10030.b = 0x0E`) at `t = 32.071s` before `SELECT (0x22)`. DingusPPC's `reset(false)` unconditionally zeroed `this->int_mask = 0`, silently blocking `MeshController::update_irq()` from raising Heathrow IRQ `0x0C`.
* **Live Fix & Verification:** Patched `0x1bfcddc` (`38 81 00 68` → `38 81 00 50`, `--patch-f15a`), disabled stub `53c94`'s `device-type` in `gossamer_of20f1_powersurge_shim.fs`, and moved `this->int_mask = 0;` inside `if (is_hard_reset)` in DingusPPC `mesh.cpp`. Rebuilding `dingusppc` and booting `pmg3dt` verified live Heathrow MESH IRQ `0x0C` delivery and clearing (`mac-io_heathrow: write @28.l = 00100000` x3 at `t = 32.228s`), advancing directly to **Failure F-16**.

#### Failure F-16 — `pmg3dt` (DingusPPC `mesh.cpp` `BusFree` Missing `ACK` Check & `BusStatus0` Missing `SCSI_CTRL_REQ`)
* **Status:** **DISSECTED & CLEARED LIVE (2026-11-24 — Full SCSI-2 Bus Scan, `TEST UNIT READY`, `INQUIRY` via `DBDMA0`, & `READ CAPACITY` reached)**
* **Debug Codes & Signals (Rule 14 — Separated):**
  * **LLNub Events (`0x0451` / `0x044d` / `0x044c`):** **`0`** (`Unmapped: {}`).
* **Dissection — Two DingusPPC `mesh.cpp` Hardware Emulation Bugs:**
  * **Bug 1 (`devices/common/scsi/mesh.cpp:236` `case SeqCmd::BusFree`):** The comment explicitly required *both* `ACK` and `ATN` asserted before rejecting a message, but the `if` condition checked `test_ctrl_lines(SCSI_CTRL_ATN)` without `SCSI_CTRL_ACK`. When `MeshDriver::HWMeshWaitForREQ` (`PEF 0x1c0c600` `+0x1de8`) issued `SeqCmd::BusFree | ATN (0x29)` with `ACK = 0`, `mesh.cpp:243` erroneously called `target_next_step()`, desynchronizing `device 0` out of `MESSAGE_OUT`.
  * **Bug 2 (`devices/common/scsi/mesh.cpp:81` `case MeshReg::BusStatus0`):** Disassembling `MeshDriver +0x24f4..+0x2520` proved `MeshDriver` tests `BusStatus0 & 0x20` (`SCSI_CTRL_REQ`, `rlwinm. r12,r12,0,26,26`) before decoding `BusStatus0 & 0x07` (`MSG|CD|IO`); when `REQ == 0`, it sets `busPhase = 9` (`kBusPhase_NoREQ`) and loops in `HWMeshWaitForREQ`. DingusPPC's `ScsiBus::switch_phase` never asserted `SCSI_CTRL_REQ` on entering `MESSAGE_OUT`/`COMMAND`.
* **Live Fix & Verification:** Fixed `mesh.cpp` to require `ack_was_set && test_ctrl_lines(SCSI_CTRL_ATN)` in `SeqCmd::BusFree` and assert `SCSI_CTRL_REQ` in `MeshReg::BusStatus0` when `this->int_mask != 0` across `ScsiPhase::COMMAND..ScsiPhase::MESSAGE_OUT` (`4..9`, leaving Open Firmware's polled `int_mask == 0` loader untouched). Live `pmg3dt` boot executed end-to-end interrupt-driven SCSI-2 transactions on Heathrow MESH: `TEST UNIT READY (0x00)` on ID 0, full bus scan of IDs `1..6`, `INQUIRY (0x12)` via live Heathrow **`DBDMA0` (`00800080`)**, a second `TEST UNIT READY (0x00)`, and reached **`READ CAPACITY (0x25)`**, isolating **Failure F-17**.

#### Failure F-17 — `pmg3dt` (`MeshDriver` PIO `SeqCmd::DataIn` `0x06` Stall on `READ CAPACITY` `0x25`)
* **Status:** **DISSECTED & CLEARED LIVE (2026-11-24 — 59 consecutive Heathrow MESH SCSI-2 transactions completed, `0` LLNub errors, `0` unmapped accesses)**
* **Debug Codes & Signals (Rule 14 — Separated):**
  * **LLNub Events (`0x0451` / `0x044d` / `0x044c`):** **`0`** across 45s live soak (`Unmapped: {}`).
* **Dissection (`devices/common/scsi/scsibusctrl.cpp` in [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch); formerly scratch `artifacts/copland_emu/`):**
  * On non-DMA PIO `SeqCmd::DataIn (0x06)` (`to_xfer = 8` for `READ CAPACITY 0x25`), `ScsiBusController::sequencer()` (`case ScsiPhase::DATA_IN`, line 115) called `rcv_data()`, which pulled all 8 bytes into the 16-byte FIFO and decremented `to_xfer` to `0`, then exited without transitioning to `SeqState::XFER_END` or calling `step_completed()`, starving `MeshDriver` of its completion IRQ.
  * `ScsiBusController::xfer_from()` also lacked a `cur_state == SeqState::RCV_DATA` guard, partial-FIFO `memmove`, and accurate `bytes_moved` return; `fifo_pop()` called `sequencer()` even after transitioning to `SeqState::IDLE`.
* **Live Fix & Verification:** Patched `scsibusctrl.cpp` to transition to `SeqState::XFER_END` → `SeqState::IDLE` + `step_completed()` when `!is_dma_cmd && int_mask && to_xfer == 0`, fixed `xfer_from()` DMA handling (`is_dma_cmd` retry in `DATA_IN`, `memmove`, `bytes_moved`), and guarded `fifo_pop()` with `cur_state != SeqState::IDLE`. Rebuilding `dingusppc` and booting `pmg3dt` (`256 MB` RAM) completed **59 consecutive post-OF SCSI-2 commands** on Heathrow MESH (up from 3 prior to F-17) with **`0` LLNub events** and **`0` unmapped physical accesses**, displaying the 640×480 8bpp **"Welcome to Mac OS 8"** splash screen on ATI Rage (`0x82000000`, `frame_md5=a93a31675ef7`) before isolating **Failure F-18**.

#### Failure F-18 — `pmg3dt` (Missing `ScsiBusController::xfer_to()` Causing `WRITE(6)` `0x0A` DMA `DataOut` Stall on HFS MDB Mount)
* **Status:** **DISSECTED & CLEARED LIVE (2026-11-25 — 357 consecutive Heathrow MESH SCSI-2 commands completed including live `WRITE(6)`, HFS boot volume mounted, live "Starting up..." boot progress bar drawn on ATI Rage)**
* **Debug Codes & Signals (Rule 14 — Separated):**
  * **LLNub Events (`0x0451` / `0x044d` / `0x044c`):** **`0`** at the F-18 stall (`PC = 0xC0018F5C..0xC0018F6C`).
* **Dissection (`devices/common/scsi/scsibusctrl.{h,cpp}` in [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch); formerly scratch `artifacts/copland_emu/`):**
  * Uncapped `[SCSI_CDB]` logging revealed 60 post-NuKernel SCSI-2 commands (`#658..#717`): `TEST UNIT READY`, `INQUIRY`, `TEST UNIT READY`, `READ CAPACITY`, 55 consecutive `READ(6)` (`0x08`) commands reading the Apple Partition Map (`0x01..0x03`), HFS Master Directory Block (`0x82`), Volume Bitmap (`0x83..0x92`), and Catalog B-Tree (`0x93`, `0x108b..0x1173`), followed by **#717: `WRITE(6)` (`0a 00 00 82 01 00`, 1 sector = 512 bytes to HFS MDB LBA `0x82`)**, which stalled without completing.
  * `ScsiBusController` (`scsibusctrl.h:84`) overrode `xfer_from()` for DMA `DATA_IN` but **completely omitted `xfer_to()`** for DMA `DATA_OUT`, falling through to the no-op base stub `DmaDevice::xfer_to() { return len; }` in `dmacore.h:114`. Meanwhile `ScsiBusController::sequencer()` (`case ScsiPhase::DATA_OUT`) set `cur_state = SeqState::SEND_DATA` without invoking `channel_obj->xfer_retry()`. As a result, `DBDMA0` `OUTPUT_LAST` discarded the 512-byte HFS MDB sector without pushing it to the disk or triggering `SeqState::XFER_END` / `step_completed()`.
* **Live Fix & Verification:** Implemented `ScsiBusController::xfer_to()` (symmetric with `Sc53C94::xfer_to()` and `xfer_from()`) and added `if (this->is_dma_cmd && this->channel_obj) this->channel_obj->xfer_retry();` in `case ScsiPhase::DATA_OUT`. Rebuilding `dingusppc` and booting `pmg3dt` (`256 MB` RAM) cleared the `WRITE(6)` stall, mounted `Copland HD`, completed **357 consecutive post-NuKernel SCSI-2 commands** (`#658..#1014`, up from 59), and drew Copland's live **"Starting up..." boot progress bar** on ATI Rage (`frame_md5`: `a93a31675ef7` → `f23d76468e27`, diff bbox `(170, 361, 467, 377)`), advancing directly to **Failure F-19**.

#### Failure F-19 — `pmg3dt` (`.Display_Video_ATI_mach64` `ATI_DAC_CNTL` Monitor Sense & Missing `/bandit/ATY,mach64_3DU` `AAPL,boot-display` → `OldDisplay` `-2419` / `0xF1000100` Fallback)
* **Status:** **DISSECTED & CLEARED LIVE (2026-11-28 — Zero ATI Driver Binary Patches Required)**
* **Root Causes Identified:**
  1. **Hardware `ATI_DAC_CNTL` (`0x00C4`) Monitor Sense Missing (`devices/video/atirage.cpp` in [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch)):** Unmodified `.Display_Video_ATI_mach64` drives monitor sense pins via `ATI_DAC_CNTL` (`0x00C4`) byte 3 (`ATI_DAC_GIO_STATE` bits `24..26`, `ATI_DAC_GIO_DIR` bits `27..29`) rather than `ATI_GP_IO` alone. Without handling writes to `ATI_DAC_CNTL` via `disp_id->read_monitor_sense(gio_state, gio_dir)`, `.Display_Video_ATI_mach64` read back `0` (`kDisplayNotConnected`) and returned an unconnected monitor ID.
  2. **OF `2.0f1` `AAPL,boot-display` Property Placement & Persistence (`copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs`):** `OldDisplay` queries `FBufGetFrameBuffers('boot', 1, ...)`, which checks `plugin->flags[+116] & 1` set by `FBufServer::InitializePlugIn` from `"AAPL,boot-display"` on the display plugin's NameRegistry node (or matching `"FrameBufferID"` from `/AAPL,boot-display`). Writing `" AAPL,boot-display"` / `" AAPL,frame-buffer-address"` on `/bandit/ATY,mach64_3DU` *after* `open-dev` silently failed to persist in OF `2.0f1`, whereas setting `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` **before** `open-dev` persisted cleanly into the NameRegistry.
  3. **`/platinum` `reg` Requirement Check:** Removing `" reg" property` from `/platinum` triggered `PSMotherboard::updateDeviceTree(box=4)` `DFM-` `< IO System startup failure>` at `+2.56s`, confirming `/platinum` must keep `" disabled" device-type` + `" reg" property` (`F1000000 1000 F1800000 400000`).
* **Live Fix & Verification:**
  * Updated `ATIRage::ATIRage()` and `ATIRage::write_reg()` (`case ATI_DAC_CNTL:`) in `devices/video/atirage.cpp` (committed in [dingusppc_copland.patch](../../tools/scripts/dingusppc_copland.patch)) and rebuilt `dingusppc`.
  * Updated `copland-os/tools/boot/gossamer_of20f1_powersurge_shim.fs` to add `0 encode-int " AAPL,boot-display" property` and `82000000 encode-int " AAPL,frame-buffer-address" property` on `/bandit/ATY,mach64_3DU` before `open-dev`.
  * Booting `pmg3dt` (`64 MB` RAM, zero ATI binary patches, no `BanditDriver` `dev0_guard`) on both `copland_b2_outer_banks_winref_fix.img` and `copland_b2_1gb_tester.img` cleared `"OldDisplay can't find a FrameBufferID. No working graphics plugin?"` and `DMGetNextResolution failed, status == -2419` completely, initialized ATI Rage `640x480` 8bpp, painted the desktop top pattern strip (`frame_05_2d1492742de7.png` at `+1.61s`), and advanced to **Failure F-20**.

#### Failure F-20 — `pmg3dt` (`Emulated68KContext` `Init68KEmulator` `+16 -> +40` Offset Mismatch on ROM `79D68D63` → `ProcessServer` `-2557` / `:PreemptiveSPI.c:540`)
* **Status:** **DISSECTED & CLEARED LIVE (`VERIFIED`, 2026-11-28 — Live Copland Finder Desktop Reached with `0` LLNub Events on `copland_b2_1gb_tester.img`)**
* **Debug Codes & Signals:**
  * **LLNub Assert #1 (`+6.04s`, `0x0451`):** `Assert "status == noErr" ... File ":PreemptiveSPI.c"; Line 540 #` (`r3 = r4 = 0xFFFFF603` = `-2557`, `nrNotFoundErr` from `GetProcessManagerObject()` failing `RegLookupEntry` for `Operating System:Runtime:Process Manager:ProcessServer`).
  * **LLNub Assert #2 (`+9.14s`, `0x0451`, after `cmd=105 Continue`):** `Assert "errorStatus == noErr" ... File ":Errors.c"; Line 112 #`.
* **Dissection:**
  * Stack walk on `:PreemptiveSPI.c:540` (`0x01437c1c`, `r1 = 0x0101F76C`) traced `_eGetToolboxCriticalSectionCount()` (`0x688AA804`) ← `TERM_AppEnvFrag` (`0x68F4E090`, PEF `0x0531c00`) ← `CFragManager` teardown (`_sCFragDeleteContext`/`_sCFragReleaseClosure`, `0xC0099EA8..0xC009A35C`) ← `InitializeProcess()` (`0x689374C0`, `:ProcessInit.c`, PEF `0x142a400`), where `CFragPrepareFragment("AppEnvFrag")` returned `0xFFFFF4FB` (`-2821` = `cfragInitFunctionErr`) in `InitializeOneConnection` (`0x06E4C84`).
  * Trapping `0x06E4C84` isolated the failing initializer to **`Emulated68KContext`** (`PEF 0x1FDCC00` in `winref_fix`, mapped at `0x696EA000`, `INIT_` at `+0x2D0` = `0x696EA2D0`) returning **`-4` (`unimpErr`)** at `+0x66C` (`+0x38C..+0x670`).
  * At `+0x41C..+0x460` (`winref_fix` `0x1FDD01C..0x1FDD060`), `Emulated68KContext` resolves 68k opcode `0xFE0E` (`rom[0x3FF070] = 0x63c5da7c`, yielding `ROM 0x36DA7C`), adds `16` bytes via `addi r6, r6, 16` (`winref_fix` `0x1FDD03C` = `38 c6 00 10`; `1gb_tester` `0x3B82C3C` = `38 c6 00 10`), and expects `Init68KEmulator` (`0x4CE73982`).
  * On the Nov 1997 Beige G3 ROM (`1997-11 - 79D68D63 - Power Mac G3 desktop.ROM`), Apple inserted **24 bytes (6 extra instructions at `ROM 0x36DA8C..0x36DAA0`)** between the `0xFE0E` `dcbf` helper (`ROM 0x36DA7C..0x36DA88`) and `Init68KEmulator` (`ROM 0x36DAA4 = 0x4CE73982`), shifting the offset from `+16` to **`+40`** (`0x28`).
* **Live Fix & Verification:**
  * Patched `addi r6, r6, 16` (`38 c6 00 10`) → `addi r6, r6, 40` (`38 c6 00 28`) in `Emulated68KContext` (`winref_fix`: `0x1FDD03C`, `1gb_tester`: `0x3B82C3C`) via `gossamer_f11_f12_llnub_probe.py --patch-f20`.
  * Live `pmg3dt` (`64 MB` RAM) boot completely eliminated `:PreemptiveSPI.c:540` and `:Errors.c:112` on both images (`LLNub events: 0` on `copland_b2_1gb_tester.img`, advancing to **Failure F-21**).

#### Failure F-21 — `pmg3dt` (`PSMotherboard` Required `/platinum` Node & `FBufPlatinumPlugin` `0xF1800000` `MainScreen` Takeover)
* **Status:** **DISSECTED & CLEARED LIVE (`VERIFIED`, 2026-11-28 — Live Copland Finder Desktop Drawn on ATI Rage `0x82000000` with `0` LLNub Events & `0` Unmapped Accesses)**
* **Behavioral Signal:** Once F-20 cleared, Copland reached NuKernel idle (`0xc0018f5c..0xc0018f6c`), but ATI Rage (`0x82000000`) stopped updating after the boot splash while `ppcmmu.cpp:879` logged `27,474`–`35,058` unmapped writes across `0xF1800000..0xF18F4B20` and reads at `0xF1000100..0xF10003A0`.
* **Dissection:**
  * Although [gossamer_of20f1_powersurge_shim.fs](../../tools/boot/gossamer_of20f1_powersurge_shim.fs) marked the synthetic `/platinum` node as `" disabled" device-type` (retained only because `PSMotherboard::updateDeviceTree(box=4)` failed with `li r3, 1` → `DFM-` `IO System startup failure` when absent or missing 2-tuple `reg`), Copland's `FBufPlatinumPlugin` (`1gb_tester` `PEF 0x190a800`) matched `/platinum` by `name == "platinum"` and ignored `device-type`.
  * Inspection of `FBufPlatinumPlugin::GraphicsInitialize` (`1gb_tester` `0x190adf4`) and `PSMotherboard::updateDeviceTree` (`winref_fix` `0x2250a80..0x2250ad0`, `1gb_tester` `0x1a34e80..0x1a34ed0`) showed that `updateDeviceTree` already skips optional `sixty6` cleanly (`1gb_tester` `0x1a3545c`), whereas missing `platinum` branched to `li r3, 1; b 0x1a354b0` instead of disposing the parent node ID and continuing.
* **Live Fix & Verification:**
  * Patched `PSMotherboard::updateDeviceTree` (`winref_fix`: `0x2250A98`, `1gb_tester`: `0x1A34E98`, `38 60 00 01` → `48 00 00 30`, `gossamer_f11_f12_llnub_probe.py --patch-f21`) to skip `/platinum` cleanly when absent, and removed the synthetic `/platinum` node from [gossamer_of20f1_powersurge_shim.fs](../../tools/boot/gossamer_of20f1_powersurge_shim.fs).
  * Live `pmg3dt` (`64 MB` RAM) boot on `copland_b2_1gb_tester.img` achieved **`LLNub events: 0`** and **`Unmapped physical warnings: 0`**, rendering the live Copland Mac OS 8 / Outer Banks desktop (`frame_05_d07762c79af6.png` at `+9.20s` and `frame_05_59d28eb9730e.png` with `Copland HD` + `Trash`); `copland_b2_outer_banks_winref_fix.img` also reached `frame_05_59d28eb9730e.png` (`Unmapped physical warnings: 0`) after continuing past `Nav: 'fHasSystemFolder' failed File::Utilities:TVolume.cp Line:757` (`+8.99s`).

#### Failure F-22 — `pmg3dt` (`> 128 MB` RAM `gGrandCentralBase` HTAB Eviction → `DisableInts + 0x18` `0xC02CD73C` Unhandled `0x0300` DSI)
* **Status:** **DISSECTED & CLEARED LIVE (`VERIFIED`, 2026-11-29 — Live Copland Finder Desktop Reached Across `64 MB`, `128 MB`, `192 MB`, and `256 MB` RAM with `0` LLNub Events)**
* **Debug Codes & Signals:**
  * **LLNub `0x03e8` → `0x044d` (`TaskHalted`, `len=186`):** Immediately after ATI Rage `640×480` 8bpp initialization (`~11.31s–11.56s`), `192 MB` (`128+64`, `task-2830`) and `256 MB` (`128+128`, `task-2606`, `task-2614`, `task-2626`) halted with `exceptKind = 0x0010`, vector `0x0300` (`DSI`), faulting at `0xC02CD73C` (`PSMotherboard::DisableInts + 0x18`, `lwz r5, 0x24(r4)`), where `r4 = gGrandCentralBase = 0x71000000 + RAM_SIZE` (`0x7D000000` at `192 MB`, `0x81000000` at `256 MB`).
* **Dissection & Disproven Hypotheses:**
  * *Disproven:* `0x81000000` physical Heathrow MMIO collision (`regions` in `task-2495` confirmed no physical region at `0x80000000`/`0x81000000`; `task-2510` confirmed `0x02e40700` contains `8000 0E04 F300 01B0` at `initializeInterruptTree` exit; `192 MB` `task-2830` reproduced the identical fault on `0x7D000000` in segment `sr7`).
  * *Disproven:* `PageFault` nonzero return at `0x02732C9C` (`0x02732C9C`, `0x02737BD8`, `0x027380E4`, and `0x0272EC90` all failed to trap before `TLLNub::BReportLLException` at `0x0275D580`).
  * **Verified Mechanism:** `gGrandCentralBase` is unmapped from the hardware HTAB between `initializeInterruptTree` (`0x01A33584`) and `START_PowerSurgeMotherboard` (`0x01A36030`) in both `128 MB` and `256 MB` (`task-2665`, `task-2834`, `task-2856`), with an empty 64-bucket `SW-HTAB` (`0x3a40..0x3b40`, `task-2852`). Whereas `64 MB` and `128 MB` (`task-2878` at `t = 14s`) fault `gGrandCentralBase` back in cleanly, `> 128 MB` (`192 MB` and `256 MB`, `sdr1 = 0x02E0001F`) fails at `DisableInts + 0x18` (`0xC02CD73C`).
* **Live Fix & Verification (`DBAT3` Trampoline in `PSMotherboard`):**
  * Installed a 10-instruction RAM-size-agnostic `DBAT3` trampoline in the dead F-21 `/platinum` branch (`0x01A34E9C..0x01A34EC0`), branched from `initializeInterruptTree` exit (`0x01A33584: 38600000 -> 48001918`, returning to `0x01A33588`), reading `gGrandCentralBase` dynamically (`lwz r3, -0x28(r2); lwz r3, 8(r3)`) and pinning `gGrandCentralBase..+512 KB → 0xF3000000` (`WIMG = 0101`, `PP = 10`) in unused `DBAT3`.
  * Verified live Copland Finder desktop (`Copland HD`, `0` LLNub events) across **`256 MB`** (`task-2948`), **`192 MB`** (`task-2953`), **`128 MB`** (`task-2964`), and **`64 MB`** (`task-2959`) RAM. See [F-22 Deep Dive](../research/findings/Copland_Beige_G3_Failure_F22_Deep_Dive.md).

---

### Harness Coverage Audit & Repair (2026-11-29/30)
* **Finding (`VERIFIED`, screenshot + catalog evidence):** the full re-run matrix on current-HEAD golden images was crash-free (`pm7500` **14/14**, `pmg3dt` **12/12** `SURVIVED (0)`), but three tests never reached their targets: `STRESS-07` (Monitors CP never opened — the Finder-return click landed on GXSlidemaster's window), `STRESS-08` (a modal PDDMaker GX alert absorbed every step; GX never launched), `STRESS-12` (duplicating the open `System Log File` raised an "access privileges" alert that swallowed the trash/empty steps).
* **Root causes in the harness (`VERIFIED`):** (1) DingusPPC opened on the host Wayland display (`WAYLAND_DISPLAY` leak) so `xdotool` input was lost; (2) the guest cursor drifts from the host pointer (relative motion + Mac OS mouse acceleration; ~(+15, +23) px on `pmg3dt`) so open-loop clicks miss; (3) double-clicks are unreliable on `pmg3dt`; (4) GXSlidemaster's slideshow loop misses quick clicks; (5) a blocked serial send crashed the session.
* **Fixes:** `copland_stress_env.py` gained closed-loop `seek_pointer()` / `seek_click()` / `menu_select()` (three-frame cursor location that masks animated content, edge-clamp re-homing), keyboard-only `open_by_name()`, `SDL_VIDEODRIVER=x11`, and a `SERIAL_SEND_TIMEOUT` (`0xFFFE`) fault class; `STRESS-07/08/12` were rewritten to record **`target_exercised` evidence** (frame saturation; dialog open/close + PDD file in the HFS catalog; HFS catalog/MDB counters).
* **Result:** `STRESS-08` **target exercised** on `pm7500` and `pmg3dt` (5/5 Print/Page Setup dialogs + `Desktop Folder:…stress08pdd…` PDD file written, `0` faults); `STRESS-12` **target exercised** on both (`183`–`186` CNIDs consumed, folder count back to golden, `0` trashed names left in the catalog); `STRESS-07` now reaches Monitors CP and exposes **Failure F-23 (candidate)** below.

#### Failure F-23 (Candidate) — Monitors CP Colour-Depth Change → `WindowNudging.c` Asserts → Unhandled `kTrapException (0x700)` Loop
* **Status:** **DISSECTED & CLEARED LIVE (Beta B3 "Piedmont", 2026-11-30, `VERIFIED` on `pm7500` 128 MB `601` and `pmg3dt` 128 MB `750`).** Isolated 2026-11-30 and deferred to B3 by [ADR-0008](../decisions/architecture-decision-records/ADR-0008-b2s-closure-and-b3-deferrals.md); dissection and fix below; full report: [F-23 Deep Dive](../research/findings/Copland_B3_Failure_F23_Deep_Dive.md). Isolation evidence: [F23_candidate_2026-11-30.json](evidence/F23_candidate_2026-11-30.json).
* **Trigger:** `STRESS-07` — with GXSlidemaster running, select *Grays* in Monitors CP.
* **Signals (`--auto-continue-llnub`, `pm7500`, run `20261130_012130`):** `0x0451` "about to adjust" (`t = 99.30 s`) → `Assert "result == noErr"` `:Source:WindowNudging.c` line `685` (`exception_DefaultNudgeWindowHandler_GetProcessInformation`) and line `397` (`exception_SendNudgeWindowEvent_AESendEventToSelf`) → "Unhandled task exception at `0xC010C348` … `kTrapException (0x700, program)`" → repeating "Unhandled non-task exception at `0xC0005D60` … `kTrapException (0x700, program)`" (~every 10 s, no recovery); 98 faults incl. 36 serial-send timeouts. Strict mode halts at the first `0x0451` on both machines.


#### Note on F-23 (2026-11-30, B3 CST bring-up) — the trap loop is probably a harness artifact
* **Finding (`STRONGLY SUPPORTED`):** F-23's "Unhandled task exception at `0xC010C348` … `kTrapException`" followed by the endless "Unhandled non-task exception at `0xC0005D60`" loop matches the signature produced by a **harness LLNub defect** found while bringing up the CST suite: the harness ACKed every retransmitted copy of a nub packet, the stale second ACK failed the *next* `DoNubTransaction` (−27130), and the kernel then reported that `DebugStr`/`LLDebugStr` trap as unhandled. `0xC010C348` is `DebugStr`'s `twle r1,r1` (Debugger library code base `0xC010C300`, `VERIFIED` by CFM lookup in CST runs; `DebugStr` trap at code+0x48, `VERIFIED` by disassembly). The `WindowNudging.c:685/397` assertions themselves are real.
* **Fix already in the harness:** ACK and Continue each guest sequence number once; paced nub replies (`copland_stress_env.py`, see [CST_Suite_Specification.md](CST_Suite_Specification.md) §5). **First F-23 dissection step:** re-run `STRESS-07` with the fixed harness.
* **Re-run with the fixed harness (2026-11-30, `pm7500` 128 MB `601`, `VERIFIED`):**
  * Strict mode (run `20261130_171248`): unchanged; halt at the first `0x0451` "about to adjust", then `WHITE_SCREEN_HALT`. That message is a Display Manager (`System Libraries:Displays`) DebugStr. Power Mac Debugger 2.1d13 keeps the task halted after a PrintfMsg until the host sends Continue (`HandleLogStringEvent`; see [PMD findings](../research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md)), so strict mode is a debugger that never resumes.
  * `--auto-continue-llnub` (run `20261130_171500`): **no `kTrapException`, no `0xC0005D60` loop, no `0x044d`**. The trap loop was the duplicate-ACK harness defect (now `VERIFIED` on `pm7500`).
  * The asserts are real and repeat on every depth change: `WindowNudging.c:685` (`DefaultNudgeWindowHandler` `GetProcessInformation` fails) → `:397` (`AESendEventToSelf`) → `:320` → `:121` → `WindowEvents.c:976` (`!EmptyRgn(rgnToUpdate)`); later `CoreClassicButtons.c:590` (`false`). The system survives; 39 PrintfMsg events, all continued.
  * Line 685 is the first failure in each cascade; the root cause is `UNKNOWN`.
  * **`pmg3dt` (128 MB `750`, `copland_b2s_256mb_gossamer.img`, run `20261130_173824`, `--auto-continue-llnub`, `VERIFIED`):** identical cascade (`685` → `397` → `320` → `121` → `WindowEvents.c:976`, then `CoreClassicButtons.c:590`), **no `kTrapException` loop, no `0x044d`**. The trap loop is a harness artifact on both machines; the asserts are a real OS defect on both.
  * Invalid attempt excluded: run `20261130_173559` booted the pm7500 image on `pmg3dt` ("IO System startup failure"); the harness now defaults `pmg3dt` to the Gossamer image.

#### F-23 Dissection & Fix (2026-11-30, Beta B3 "Piedmont") — `DISSECTED & CLEARED LIVE`
* **Trap loop (`DISPROVEN` as an OS failure):** harness duplicate-ACK defect (above); gone with ACK-once on both machines (`20261130_171500`, `20261130_173824`).
* **`F-23a` — `WindowNudging.c:685` (`VERIFIED`):** `DefaultNudgeWindowHandler` (`System Libraries:Windows:Windows`, SHA-256 `2a3cac6e…`, code `+0x12b94`) calls `GetProcessInformation` with an uninitialised stack `ProcessInfoRec` (`r1+0x48`). The `Processes` client (`30f464ce…`, `_eGetProcessInformation` `+0xdf0`) returns `paramErr` (−50) unless `processInfoLength == 0x3c` (`cmplwi cr6,r6,0x3c` at `0x10000ea4`). The same library's `SetupContextLayer` sets length `0x3c`, `processName = nil` and `processAppSpec = nil` first. **Fix:** a 56-byte in-place rewrite of code `+0x12bb4..+0x12beb` that adds the three stores and keeps every assert (line `680` included).
* **`F-23b` — `WindowNudging.c:708` (`VERIFIED`):** with `F-23a` in (runs `20261130_181459` `pm7500`, `20261130_181702` `pmg3dt`), the cascade moved to line `708` (`AEGetParamPtr_kAEBoundingRegion`). Both senders (`SendNudgeWindowEvent`, `NudgeWindowRangeInOtherContext`) put `'brgn'`/`'obnd'` as `'rgnc'` (`typeRegionClass`), while both receivers (`DefaultNudgeWindowHandler`, `NudgeWindowRangeInContextHandler`) request `'type'` (`typeType`). **Fix:** the four receiver `desiredType` immediates now request `'rgnc'` (code `+0x11dec`, `+0x11e64`, `+0x12d20`, `+0x12d98`).
* **Patches:** `F-23a`/`F-23b` in [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py) (`apply_b2s_patches`). Rebuilt B3 images differ from the previous goldens in exactly 57 bytes: `pm7500` `43795141…`, Gossamer `178327e8…`.
* **Verification (`VERIFIED`):** `STRESS-07 --auto-continue-llnub`, `pm7500` run `20261130_182119` and `pmg3dt` run `20261130_182323` — **no `WindowNudging.c` assert**, no `0x044d`, depth changes visible on screen, and the system keeps running. Remaining PrintfMsgs: "about to adjust" (Display Manager DebugStr), `WindowEvents.c:976` and `CoreClassicButtons.c:590`; the verdict stays `DEBUG_ASSERT_HALT` under Rule 14.
* **Remaining debug output triaged as benign (owner request, `VERIFIED`; no F-numbers):** each was traced to its caller live with the new `--capture-assert-context` (nub ReadRegisters/ReadMemory/FindEmbeddedSymbol; [llnub_inspect.py](../../tests/b2s_stress_env/llnub_inspect.py)), then read in the binary.
  * "about to adjust": an unconditional `DebugStr` in Displays `DM_RedrawAll`, reached from Monitors CP `.ChangeColorBW` → `SetDepth` → `DMSetDisplayMode`.
  * `WindowEvents.c:976`: DesktopAnimation `deskAnimUpdatedProperty+0x270` calls `InvalWindowRgn` with an empty `fDesktopRgn`; `PostUpdateEvent` reports it and does nothing.
  * `CoreClassicButtons.c:590`: Monitors CP `.FlashControl` calls `HiliteControl(ctl, 1)`; captured hilite `0x0001`; CoreClassicButtons accepts only 0/10/255 and draws it normal (cosmetic: no button flash).
  * They are listed in `KNOWN_BENIGN_PRINTF`: recorded, continued, not counted (`--count-known-benign-asserts` restores counting). **STRESS-07 is now `SURVIVED (0)`** on the B3 + F-23 images: `pm7500` runs `20261130_190519` (auto-continue) and `20261130_190803` (strict); `pmg3dt` runs `20261130_193232` and `20261130_193512`. Details: [F-23 Deep Dive §2.6](../research/findings/Copland_B3_Failure_F23_Deep_Dive.md).
* **Regression (CST, op 105 `W = 1`):** `pm7500` `20261130_182806`, `pmg3dt` `20261130_184951`: CST-01..14 PASS and 132/132 propagated on both; CST-15 = F-24, identical to the pre-change baselines.
* **Golden images promoted (owner approval):** `copland_b3_piedmont_256mb_pm7500.img` `43795141…` and `copland_b3_piedmont_256mb_gossamer.img` `178327e8…`; the previous images are kept locally as `*.pre_f23.img`.
* **Harness (owner decision):** first-chance task exceptions now go to the task's handler with ACK + op 105 `W = 1` ("Propagate Exception"; KernelCore `LLNubMain` returns "not handled", `VERIFIED` by disassembly); legacy type-0 reply via `--task-exception-reply decline`.

#### Failure F-24 — 68K (Blue Box) Access Fault Kills the Cooperative Application
* **Status (2026-12-01): DISSECTED & CLEARED LIVE on `pm7500` and `pmg3dt` (`VERIFIED`)** — see "F-24 Cleared" below and the [F-24 Deep Dive](../research/findings/Copland_B3_Failure_F24_Deep_Dive.md).
* **Original status:** **ISOLATED by CST-15 (`VERIFIED` reproduction, `pm7500` 128 MB `601`, 3/3 runs, 2026-11-30); NOT YET DISSECTED.** Number **F-24 confirmed by the owner (2026-11-30)**: the first failure isolated in the Beta B3 era, continuing the Beta-stage F-Series; evidence: [F24_candidate_2026-11-30.json](evidence/F24_candidate_2026-11-30.json).
* **Trigger:** CST-15 — a 68K routine (`move.l 8(sp),(a0)`, via `CallUniversalProc`) stores into an application-owned area set to user read-only.
* **Signals:** DSI (`0x044d`, vector `0x0300`) at `0x68061034` in the 68K emulator core → second DSI at `0x6806D700` → recursive `kIllegalInstructionException` (`0x0700`) at `0x6F306E44`, stack pointer falling `~0x3F0` per recursion → "Unhandled task exception at `0x6F306E44`, task `'CSTS'`, type `kIllegalInstructionException`". The application dies; the system survives (Finder desktop). Baseline 68K accesses (RW store/load, RO load) are correct.
* **Verified facts:** `0x6F306E44` is in the `Emulator` fragment (`RunEmulator+0x43C`), the word after a function's `blr` at the start of an OSType constant table (`'Dbl '`, `'Flt '`): control is transferred into data. The installed task exception handler is not changed by Mixed Mode (NULL / the CST handler) and is never invoked for this fault.
* **Earlier hypotheses (superseded by the dissection below):** an invalid emulator upcall entry; or DingusPPC DSI-state differences.

#### F-24 Dissection (2026-11-30, in progress) — mechanism `VERIFIED` on `pm7500` and `pmg3dt`
* **Method:** new harness option `--capture-halts-after REGEX` / `--capture-reads` (`run_cst.py`, `copland_stress_env.py`). It reads registers, the back chain and arbitrary memory over the nub at each `0x044d` TaskHalted, before propagating it. Runs: `20261130_194728` / `20261130_195257` (`pm7500`, CST-15 only), `20261130_200003` (`pmg3dt`).
* **Chain (`VERIFIED`):**
  1. **DSI #1**: PC `0x68061034` (`stw r4,0(r16)`), `r16 = 0x04491010` (the RO area), `r4 = 0xDEADDEAD`. Expected.
  2. The `Emulator` fragment's special-context exception handler (installed with `InstallSpecialContextExceptionHandler`; code `+0xadc`, SHA-256 `6e0541ab…`) sets an "in exception" flag (`ori r6,r6,0x800` on `204(context)`), records exception kind `9` and the fault address (context `+0x84 = 9`, `+0x88 = 0x04491010`), redirects the saved PC into the 68K emulator's exception entry, and returns "handled".
  3. The emulator then delivers a **68K bus error**. The Blue Box 68K vector table (read live) holds `0x000A0000` in vector 2 (bus error, `0x8`) and vector 3 (address error, `0xC`); vectors 4–9 are `0xFFFFFFFF`; Line-A (`0x28`) is valid.
  4. **DSI #2**: the emulator fetches the first 68K handler instruction, `lha r27,0(r24)` with `r24 = 0x000A0000` (PC `0x6806D700` on `pm7500`, `0x6806D740` on `pmg3dt`). The kernel has no mapping there (nub reads return `0xEE` filler).
  5. The flag is still set, so the handler takes its double-fault exit, `bne` to code `+0xb74` = `RunEmulator+0x43C`: an `0x00000000` word tagged `'Dbl '` (followed by `'Flt '`). The resulting `kIllegalInstructionException` re-enters the same handler, which recurses (stack −`0x3F0` per level) until the task dies.
* **Classification:** the earlier "control transferred into data" reading is **DISPROVEN**: `RunEmulator+0x43C` is the emulator's deliberate double-fault trap. **Root cause (`STRONGLY SUPPORTED`):** D11E4's Blue Box has no usable 68K bus-error / address-error handler (vectors → unmapped `0x000A0000`), so no 68K access fault can be delivered. This is Copland data, not CPU behaviour, so a DingusPPC cause is unlikely.
* **Who writes `0x000A0000`: `UNKNOWN`.** `LowMem` `InitLowMemForSys` fills `0x0–0x240F` with `0xFF` and does not set vectors 2/3. No PowerPC store of that constant, and no vector-table template, was found in any fragment or resource fork.
* **Documented intent:** *Copland Technical Overview* (1995-05-05, ch. 3): a process that does not handle an exception "such as an access fault" is terminated and its resources reclaimed. The end result (application dies, system survives) matches; the route (double-fault recursion) and CST-15's expectation (native task handler recovers the fault) do not.
* **Kernel contract (`VERIFIED`):**
  * KernelCore `RunExceptionHandler` (code `+0xc068`) runs the current context's own handler when one is installed; the special context's handler is at `*(TCB+0x1dc)+0x18`. Only when none is installed does it fall back to the parent (task) context's handler.
  * A non-`noErr` return goes straight to "Unhandled … exception" plus task termination, with no chaining. `_scInstallExceptionHandler` (`+0xbdec`) always targets the task-level context (kind 0/1/5), skipping special contexts.
  * This matches the D11E4 *Microkernel and Core System Services* reference (p. 8-13): a handler's non-`noErr` result terminates the task and, for a main task, the process. 68K code is not expected to install native handlers.
  * Routing a 68K fault to the task's native handler would therefore be **new kernel behaviour**, not a D11E4 bug fix.
* **Fix direction:** the owner chose "route to the task handler, else terminate cleanly" (2026-11-30). Re-confirmation is pending, given the kernel contract above.

#### F-24 Native A/B (2026-12-01): BusErrProbe on both native 7.5.5 references and on Copland (`VERIFIED`)
* **Probe:** BusErrProbe (`tests/b3_native_reference/busprobe/`), a 68K application. It runs these tests:
  * T1 reads vectors `0x8`/`0xC`;
  * T2/T3 perform loads and stores to unmapped addresses with the program's own handler at `0x8`;
  * T4 performs an unhandled load.
* **Native (68K reference: Quadra 800; PPC reference: Power Mac 7500):** vectors are valid (`000304D6`/`000304D8`; `0006FA76`/`0006FA78`). Faults are delivered to the program's handler (frame format 7 and $B respectively) and resume. An unhandled fault gives "…unexpectedly quit, because an error of type 1 occurred" and the system continues.
  * The 7.5.5 handler is a `bsr.s` stub table feeding a dispatcher at `0x30484`. The dispatcher sets `DSErrCode` (`0x0AF0`), then takes the Process Manager application path, the debugger chain, or `_SysError` (disassembled live).
* **Copland B3 `pm7500` (run `20261201_131409_busprobe_pm7500`):**
  * T1: `vec08 = vec0C = 0x000A0000`; `SysVersion 0x0800`.
  * T2/T3: **all faults delivered** to the program's handler, format $B, resumed.
  * T4: recursive `kIllegalInstructionException` at `0x6F312E44` (`RunEmulator+0x43C`) and "Unhandled task exception … task 'BEPr'". No alert; the system survives.
* **Conclusion:** the Blue Box's fault-delivery path works. F-24 is the **absence of system 68K exception handlers** (vectors 2–3 → `0x000A0000`, 4–9 → `0xFFFFFFFF`).
* **Fix direction (re-scoped; APPROVED by the owner 2026-12-01, with R3 = report System 7.5.5 to 68K programs):** restore native-equivalent handlers. No kernel routing; the 2026-11-30 "full routing" direction is withdrawn in the proposal. CST-15 is revised so the 68K side installs its own handler. See [F-24 Re-Scope](../research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md).

#### F-24 Root-Cause RE (2026-12-01, R1 groundwork)
* **Method:** temporary, environment-gated DingusPPC store watch on guest effective addresses `0x8`–`0x2F`. It logs PC, LR, registers and the code words around the store. Runs `20261201_134935` to `…_140148` on `pm7500`. The diagnostic was removed afterwards, the tree was verified against `dingusppc_copland.patch`, and the diff is kept in `build/ghidra/f24/`.
* **Who writes `0x000A0000` (`VERIFIED`):** D11E4 **`System Libraries:Quickdraw` → `InitializeCursors`** (SHA-256 `8f2f2dae…`, Ghidra `0x1005F21C`, code offset `0x5F5B4`):
  * it allocates the cursor-globals record `CG` (`NewPtrSysClear(0x16)`) and stores it at `ExpandMem+0x1E0`;
  * it then writes Fixed `10.0` (`10 << 16`) to `CG[1]+8` and `CG[1]+0xC`;
  * `CG[1]` is only allocated afterwards, by `AllocCursor` → `vAllocCrsr` (`CG[1] = NewPtrClear(0x46)`), so the two stores go through NULL onto 68K vectors 2 and 3.

  This is a **statement-order bug in D11E4 QuickDraw**, and `0x000A0000` was never a handler address. The re-scope's option (a), "an intended page at `0xA0000`", is **`DISPROVEN`**. No QuickDraw cursor function was found reading `CG[1]+8`/`+0xC` (heuristic search over 15 functions).
* **Earlier vector writes (`VERIFIED`):** LowMem's fill writes `0xFFFFFFFF` to every vector. Then `System Libraries:68kEnvironment:68kEnvironment` → `Initialize68KEnvironment` (SHA-256 `a8ceeeb1…`) installs **only** the interrupt autovectors (`LMSetAutoInt1..7`), `LMSetUnassigned2` and Line-A (`LMSetLine1010` → a 68K stub in the same fragment that escapes to native code with an `FE04` opcode). **D11E4 never installs 68K handlers for vectors 2–9.**
* **D11E4 68K error paths (`VERIFIED`, tiny probe applications):**
  * `_SysError(1)` from a Blue Box application prints **"SysError (1) not yet implemented"** in a loop (run `20261201_140402`);
  * setting `DSErrCode` + `_ExitToShell` quits silently with no Finder alert (run `20261201_140554`);
  * Copland's Finder does contain the native alert text ("The application “^2” has unexpectedly quit, ^1." / "because an error of type ^0 occurred"); how it is triggered is `UNKNOWN`.

#### F-24 R1 Implemented (2026-12-01, staged, not promoted)
* **F-24q:** QuickDraw `InitializeCursors` NULL stores become `nop` (patcher). On `pm7500` the vectors read `0xFFFFFFFF`; CST is identical to baseline (`20261201_141718`).
* **R1:** the new C99 library **`68kExceptionVectors`** is imported weakly by `68kEnvironment` (patcher `--blue-box-68k-vectors`) and installs vectors 2–9 → Mixed Mode descriptors → `ExitTask(0, 7.5.5 error number)`. On the staged `pm7500` image (`206e8257…`, bit-reproducible), BusErrProbe T4 ends the application with status 1, and **the F-24 double-fault recursion no longer occurs**. `'obit'` reaches the Finder with `errn` 1.
* **Still open:** the Finder cannot load its alert text (`txt#` 4000 not in the current resource chain; asserts `TextObjectUtilitiesBlue.c:172`, `MoreTypes.cp:1704`), so the "unexpectedly quit" alert is not drawn. CST-15 needs its approved revision. The `pmg3dt` runs are pending. See [F-24 Re-Scope §9](../research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md).
  * *Superseded 2026-12-01:* the resource-chain explanation is **`DISPROVEN`** as the cause. The two asserts are debug-build error-text noise and also occur on the final image, where the alert is drawn (run `20261201_162200`). The real gate is below.

#### F-24 Cleared (2026-12-01) — `F-24f` + CST-15 revision; images promoted
* **Alert gate (`VERIFIED`, PC trace run `20261201_161400`):**
  * the Finder's `PresentAlert` (`0x100A79D0`) calls `Alert` only if `TThread::CanInteractWithUser` is true;
  * that reads the event's `'inte'` attribute (`'alwi'` → true, default `'cans'` → false for the Finder);
  * ProcessServer's `'obit'` carries no `'inte'`, and Copland's `AESendEventCore` ignores send-mode interaction bits. So `CanInteractWithUser` returned 0 and `Alert` was skipped.
  * Ineffective variants, both `DISPROVEN`: v1 (send mode `0x1030`) and v2 (an `'auto'` parameter, read from a `'null'` descriptor).
* **`F-24f` (patcher, applied with `--blue-box-68k-vectors`):** ProcessServer (`66e3175d…` → `413f8db2…`, 45,840 → 45,916 B) gets:
  * one appended import, `AppleEventsPreemptive:AEPutAttributePtr` (index 55);
  * a new TOC slot (data `+0x3D00`, `r2+0x3B94`) with relocations `A000 3D00 6037`;
  * a 63-instruction rewrite of `sendAppDiedMessage` that puts `'inte'` = `'alwi'` on the `'obit'`.
* **CST-15 revised (owner-approved):**
  * (i) every protected 68K access runs with the 68K code's own bus-error handler, and must arrive as one format-$B frame with the accessed address;
  * (ii) "CST Fault Helper" (68K, launched by the Finder from Startup Items) takes one unhandled bus error after CST Runner creates "CST Go", and the harness checks the alert on screen and clicks OK.
  * Design findings along the way: the D11E4 Finder accepts `'odoc'` for an application without launching it, and a `DelayFor` wait starves cooperative Blue Box applications (`WaitNextEvent` is used instead).
* **Verification:**

  | Run | Machine | Result |
  | --- | --- | --- |
  | `20261201_164300` | `pm7500` | CST-01..15 PASS, UNEXPECTED 0 |
  | `20261201_164506` | `pmg3dt` | CST-01..15 PASS, UNEXPECTED 0 |
  | `20261201_162200` | `pm7500` | BusErrProbe: "…unexpectedly quit, because an error of type 1 occurred" |
  | `20261201_164655` | `pmg3dt` | BusErrProbe: same alert |
  | `20261201_165139` | `pm7500` | STRESS-07 `SURVIVED (0)` |
  | `20261201_164846` | `pmg3dt` | STRESS-07 `SURVIVED (0)` |

  CST-08..11 halt counts are unchanged; CST-15 dropped from 65 halts (recursion) to 5.
* **Promoted:** `copland_b3_piedmont_256mb_pm7500.img` `d9f05ca3…` and `copland_b3_piedmont_256mb_gossamer.img` `6d8c77ce…`, both bit-reproducible from `04057473…`. The previous images are kept as `*.pre_f24.img` (`43795141…` / `178327e8…`).
* **Carried forward (not failures):** comparison runner / A-10.
* **Owner decisions after clearing (2026-12-01):**
  * R3 is dropped unless a program's behaviour depends on the reported version.
  * The canonical `68kExceptionVectors.pef` is tracked (`config/pef/canonical/`), because GCC 13.3 and 16.2 build different bytes.

### B3 Native Comparison A-01..A-10 (plan B3-NATIVE-CMP-01, 2026-12-01/02) — FBB Sub-Series (68K Runtime)
* **What ran:** the same ten 68K programs and identical scripted actions on three machines. The 68K reference is QEMU `q800`, genuine 7.5.5. The PPC reference is DingusPPC `pm7500`, 7.5.5. Copland is B3 on `pm7500` at 256 colours. Every program gets one fresh boot.
  * Runner: `tests/b3_native_reference/compare/` (`run_compare.py`, `machines.py`, `scenarios.py`, `make_copland_programs_image.py`, `montage_compare.py`).
  * Copland image: the PPC reference's program files copied onto a copy of the promoted `pm7500` golden, giving `build/compare/copland_b3_programs_pm7500.img` (`1edbc640…`). The golden is untouched (Rule 15).
  * Montages: `build/compare/montage/a01/`.
* **Runs** (all under `build/compare/runs/`):

  | Scenario | 68K ref | PPC ref | Copland `pm7500` |
  | --- | --- | --- | --- |
  | A-01/A-02 (first and second launch) | `20261201_181726` | `20261201_192026`, re-run `20261201_202719` | `20261201_173618`, re-run `20261201_205018` |
  | A-03 (document round trip) | `20261201_205733` | `20261201_220113` | `20261201_230222` |
  | A-04 (TattleTech CPU page) | `20261201_211738` | `20261201_222120` | `20261201_231437` |
  | A-05 (BusErrProbe) | `20261201_211947` | `20261201_222438` | `20261201_231819` |
  | A-06 (ResEdit, System copy) | `20261201_212222` | `20261201_222709` | `20261201_232121` |
  | A-07 (After Dark idle, SoundMaster) | `20261201_212904` | `20261201_222958` | `20261201_232831` |
  | A-08 (Lemmings, Glider PRO) | `20261201_213911` | `20261201_223955` | `20261201_233933` |
  | A-09 (Disinfectant full scan) | `20261201_215002` | `20261201_225050` | `20261201_234713` |
  | A-10 (recovery after a crash) | `20261201_215243` | `20261201_225322` | `20261201_235548` |

  Copland nub output for each program is in the session `result.json` under `build/b2s_stress_env/runs/<ts>_cmp_<run>/`.
* **References:** neither reference produced nub or system-error output. Both pass every scenario except the script gaps listed at the end of this section.
* **Copland defects** (Copland fails where both references pass; `VERIFIED` from screenshots and nub output unless marked otherwise):

  | ID | Defect | Scenarios | Signature | Root cause | Status |
  | --- | --- | --- | --- | --- | --- |
  | **FBB-1** (was D1) | TattleTech 2.84 hangs after its splash screen | A-01, A-04 (2/2) | `Mixed Mode fatal error: selector not found in RD, E->N. RD @ 0x6F6E63E0, attempted selector = 0x3, trap-table vector = 0xA9EE`, then `SysError (-2526) not yet implemented` ×3,727 | The `_Pack7` (`0xA9EE`) routine descriptor, built from a mini-PEF in `68kEnvironment:IntermediateLibsBundle` (`02cf8f3b…`), imports only `NumberFormatting: NumToString_TrapTableGlue, StringToNum_TrapTableGlue`. Selectors 2–4 (`PStr2Dec`, `Dec2Str`, `CStr2Dec`) have no entry. `MathLib` exports `dec2str`/`str2dec`/`num2dec`. **`VERIFIED` (2026-12-02):** the descriptor template is in `68kEnvironment:TrapTable` (`90993e6e…`) data `+0xD3A0`: `AAFE 07 00`, selectorInfo `0x8E`, routineCount `1` (two routines), records `ISA PowerPC, flags 0x2C, procDescriptor 002D:0000 / 002D:0001, selector 0 / 1` — bundle library `0x2D` is the Pack7 mini-PEF (bundle offset `0xC900`), whose `ProcPtrData` holds the two `NumberFormatting` glue pointers. No record exists for selectors 2–4. | **ISOLATED, number confirmed by the owner (2026-12-02)** |
  | D2 | ClarisWorks 4.0: "This copy of ClarisWorks is locked or the disk is full. Please unlock the file or create more room on the disk and launch again." | A-01, A-03, A-10 (3/3) | No nub output. No file locked; 45–56 MB free. | **Dissection (2026-12-02), `VERIFIED` unless marked:** (1) `Files` error trace in the ClarisWorks session: `_eFSWrite` → `_eFilesWriteSync` returns **`-61` (`wrPermErr`)** to ClarisWorks' native code (LR `0x76169CAC`); no other new File Manager error. (2) LaunchProbe (`tests/b3_native_reference/launchprobe/`, 3 copies × 3 machines): the application's own resource file is open with write access on both 7.5.5 references (FCB flags `0x0300`) and read-only on Copland (`0x0200`, file number `0xFFFFFFFF`); `OpenRF(app, fsRdWrPerm)` returns `opWrErr` + `CurApRefNum` on 7.5.5 and **`-5000`** on Copland; `GetEOF`/`FSWrite` on `CurApRefNum` work on 7.5.5 and return **`-51` (`rfNumErr`)** on Copland; `AddResource` + `UpdateResFile` on the own file work on all three. (3) The `-5000` path: `Files:_ePBOpenRFSync` → `OpenRFComn` → `ForkOpenCommon` → `FileOpenErrorMapping` (`0xF500FFCA` → `-5000`), raised by `HFSFileSystem:CheckPrivileges` (`+0xB250`) via `StreamOpen`/`StreamOpenFork` (runtime return trace). `ForkOpenCommon` maps `fsRdWrPerm` to exclusive write `(0x1E00, deny 0x1C00)`, `fsCurPerm` to write-then-read-only fallback, and has no classic `opWrErr` + existing-path case. The fork is already held with write access because `CoreResources:CreateBackingObject` always opens a resource container's backing stream read/write first; the container is created at launch by `ProcessServer:ReadProcessResources` (`RMCOpenResFile(…, 100, …)`, kept for the process's life). (4) `DISPROVEN` fixes (scratch images): ProcessServer perm `0x64`→`0x65` broke the Finder launch (CFM `-2821`); clearing the read deny bits in `RMCGetPathConstraintsFromPerms` changed nothing. **Root cause (`STRONGLY SUPPORTED`):** Copland's classic File Manager layer does not give a 68K/classic application a File Manager path to its own resource file (7.5.5: `CurApRefNum` is a writable FCB), so ClarisWorks' write through its own file fails. The exact ClarisWorks open is being traced. | Candidate; mechanism largely dissected |
  | D3 | HyperCard 2.3 crashes at launch ("…unexpectedly quit…") | A-01, A-03 (2/2) | `ClassicClipboard.c:382 exception_UnloadScrap_FSWriteFail`, then `0x044d` / `Unhandled task exception at 0x6EE10170, task 'WILD', type kUnmappedMemoryException (0x300, data access)`; halt sub-code `0x298` (not the fault address, corrected 2026-12-02) | **Dissection (2026-12-02):** `Clipboard:OpenClipboardFile` creates and opens the scrap file (`VERIFIED`, decompile + `Files` error trace). `UnloadScrap` then calls `FSWrite(ref, ScrapSize, *ScrapHandle)` with `ScrapSize = 0` (`VERIFIED`, low memory read at the halt: `ScrapSize 0`, `ScrapHandle 0x01551FF0`, `ScrapCount 1`, `ScrapState 1`). Copland `Files:_eFSWrite` returns **`-50`** (`VERIFIED`, trace); 7.5.5 returns `noErr` for a 0-byte write (`STRONGLY SUPPORTED`). The crash follows in `68kEnvironment:MixedMode` code `+0x30E0` (Mixed Mode call entry, `lhz r12,0(r11)` testing for the `0xAAFE` descriptor tag) with `r11 = 0xFFFFFFFF` passed by HyperCard's native code (LR `0x7610FB68`): an error-path callback, a consequence of the `-50` (`STRONGLY SUPPORTED`). | Candidate; root cause narrowed to the `Files` write path |
  | D4 | MacDraw Pro 1.5 crashes at launch | A-01, A-03 (2/2) | `Unhandled task exception at 0x6EDCF794, task 'dPro', type kUnmappedMemoryException (0x300, data access)`, DAR `0x00107B71` | `UNKNOWN` | Candidate |
  | D5 | ResEdit 2.1.3: the second launch in a session fails (the first works) | A-01 (1/1) | `SysError (15) not yet implemented` ×2,347 (15 = `dsLoadErr`, segment loader) | `UNKNOWN` | Candidate |
  | D6 | Lemmings 1.5.2: "Lemmings is missing resources or has been damaged!" | A-01, A-08 (2/2) | No nub output. Data and resource fork lengths match the reference. | **Dissection (2026-12-02):** the alert (`ALRT`/`DITL 1002`) follows `_ResError` checks in Lemmings' 68K code, e.g. after `_GetMenu(1000…1003)` at `CODE 2 +0x494…+0x52E` (`VERIFIED`, disassembly). A temporary DingusPPC function-entry tracer shows the `ResError` Lemmings reads returning **`-192` (`resNotFound`)**, left behind by D11E4 code Lemmings did not call directly (`VERIFIED`, runs `20261202_015641`…`_024207`): (a) **`HIPanelsBundle:HILists` `HashMenuShadow`** (HILists `7bf3dea3…`; called from `HIMenu::InitMenu`) calls `GetResInfo((**menu).menuProc, nil, &type, nil)` to see whether the menu definition is an `'MDEF'` resource; on Copland `menuProc` is nil, so every `GetMenu` leaves `ResErr = -192` (54 calls in one session; `RsrcContext_StandardExit` from `_eRMGetResInfo`); on 7.5.5 `menuProc` is the `MDEF 0` resource; (b) `EPPC:INIT_EPPC` (EPPC `b79ba20e…`, per-process library init) calls `Get1Resource('STR#', -16415)`, which is absent from Copland's System file (7.5.5 has it: "MacOS", "ZSYSeppc") and is looked up in the application's file anyway; (c) `Palettes:INIT_Palettes` (Palettes `2f9ac20e…`) calls `Get1Resource('pltt', 0)` for the application default palette. Copland's `UseResFile` does reset `ResErr` on success (`_eRMUseResFile` → `StandardExit(0)`, `VERIFIED`). **Experiments (scratch images):** patching (b) alone (run `20261202_020308`) or (b)+(c) (`20261202_021342`) did not help; (a)+(b)+(c) (`20261202_024745`): **Lemmings starts** (title screen, scroller, music credits); **(a) alone (`20261202_030053`): Lemmings starts** — (a) is the cause (`VERIFIED`); (b) and (c) are latent leaks of the same kind, not needed for Lemmings, left unpatched. **Fix (owner-approved 2026-12-02):** patcher option `--classic-compat` (`install_hilists_menuproc_guard`): a 16-byte stub appended to the HILists code section (`stw r2,0x14(r1); cmpwi r3,0; beqlr; b <GetResInfo glue>` at code `+0xBEDC`) and the `+0xB300` call redirected to it (HILists `7bf3dea3…` → `bcc598f8…`, 75,328 → 75,344 B). Staged images: pm7500 `8a261695…`, Gossamer `2007bfae…` (without the option the patcher still rebuilds `d9f05ca3…`). Program-test verification on the staged image (run `20261202_031353`, A-01/A-02): ClarisWorks, HyperCard, MacDraw Pro, Disinfectant, TattleTech and ResEdit ran (results not yet reviewed); the batch was **stopped by the owner at 03:41 before Lemmings and the `pmg3dt` run** — resume from there. CST paused by the owner (2026-12-02). (a) was tested by skipping the call (HILists code `+0xB300` `bl` → `nop`), which is not a final fix (programs with custom `MDEF`s need the check); the proposed fix is a nil test before the call. **New findings with Lemmings running:** the scripted "Let's Go" click opened Lemmings' access-code dialog (on 7.5.5 it starts level 1), cause `UNKNOWN`; and > 14,000 debug asserts `CEEvents.c:486 "PPostEvent is obsolete! qEl is a dummy which has no effect."` (Copland's `PPostEvent` returns a dummy queue element). | Candidate; **root cause `VERIFIED`, fix staged** |
  | D7 | ~~Classic control panels do not open~~ ("The control panel “After Dark 3.0” cannot be opened. The System Software being"; SoundMaster 1.8.5 the same) | A-01 re-run (2/2), A-07 | No nub output | **`VERIFIED`: D11E4 Finder policy.** `TCDev::Command` (Finder code `+0x37018`, Ghidra `0x10037018`, Finder data `96ec7d7b…`) answers every `'open'` (`0x6F70656E`) of a `'cdev'` with `'txt#' 4900` and alert `0x8A2` ("…The System Software being used does not support control panels."), and opens nothing. D11E4 has no classic control-panel host. | **DROPPED (owner decision, 2026-12-02):** classic control panels are removed from the test programs (After Dark, SoundMaster, scenario A-07). Copland's native control-panel support is being reviewed instead. |
  | D8 | The Standard File Open dialog starts at the Desktop, not in the application's folder (7.5.5 starts in the application's folder) | A-01, A-06 (2/2, ResEdit) | No nub output. A-06 could not reach the test file. | `UNKNOWN` | Candidate |
  | D9 | Alert text cut off ("The System Software being") | with D7 | — | `VERIFIED`: `'txt#' 4900` stores the text in two pieces; the first is `0x44` bytes ("…The System Software being") and only it is drawn. | Minor; moot while D7 is dropped |
  | D10 | Disinfectant's disk selector is drawn as plain text, not a popup | A-01, A-09 | — | `UNKNOWN` (possibly the popup CDEF) | Minor |
  | D11 | Disinfectant reports `Copland HD:Mac OS Folder:Fonts:Osaka` as "resource fork … damaged or in an unknown format" | A-09 | 1 error in 1,181 files | `UNKNOWN` (possibly a newer D11E4 font format) | Minor |

* **New debug asserts** (no visible effect on their own): QuickDraw `ContextG…` `pnPixPat` application-heap check (Disinfectant); `MenuAccessors.c:3478 exception_DeleteMenuItem_OutOfRange1` (TattleTech); `TextObjectUtilitiesBlue.c:172 NIL_TEXT_OBJECT_LIST` and `MoreTypes.cp:1704` (while an "unexpectedly quit" alert is up; known from F-24); `CoreUtils.cp:112 fMagicCookie == 0xBAD0BEEF` ×8 and `DrawText.c:515 RETURN_FALSE4` (`nfntFontRecPtr != 0`) at the end of the Disinfectant scan. `WindowEvents.c:976` is known benign.
* **Works on Copland:**
  * Disinfectant: launch, quit, and a full scan (1,181 files, 0 infected).
  * BusErrProbe (A-05): the same "error of type 1" alert as both references, with the log read back from disk. Copland names the application where 7.5.5 says "unknown".
  * A-10: the system stays usable after a 68K crash. The ClarisWorks half is blocked by D2.
  * ResEdit: the first launch works.
* **SysVersion (R3):** no difference traced to version reporting, so R3 stays dropped. D2 and D6 refuse to start with their own messages, so a version or environment check behind them is not ruled out until they are dissected.
* **Classic control panels dropped (owner decision, 2026-12-02):** After Dark 3.0 and SoundMaster 1.8.5 are removed from the test programs and scenario A-07 is withdrawn (see D7).
* **Native control panels in Copland (review, 2026-12-02; owner asked whether the SDK could support them):**
  * **Model: a control panel is an ordinary application.**
    * `VERIFIED` from the image: D11E4's own panels are `APPL`s. `MonitorsCP.ppc` (`Mac OS 8 Applications`, imports `InterfaceLib`/`DisplayLib`/`MathLib`, still carries classic `mach`/`nrct`) and `AppleTalk Setup` (Apple Menu Items, native Copland libraries).
    * `:Mac OS Folder:Control Panels:` exists and is empty.
    * Apple's documents agree. The D11E4 release notes list "ColorSync control panel application" and "Sound & Displays (replaces Monitors)" as yet to come; *Mac OS 8 Revealed* (1996): "Control panels aren't supported in Mac OS 8", with cooperative programs, server programs and the Patch Manager as the replacements.
  * **No plug-in or host framework** (`STRONGLY SUPPORTED`): no classic `'cdev'` host anywhere in D11E4. `StandardPanels`' `ControlPanelClassData` is a dialog element wrapping one Control Manager control, not a control-panel framework (`VERIFIED` from its functions).
  * **Background half (the classic INIT's job):** `SystemProcess:LaunchBackgroundApps` launches every `'appe'` file in the Extensions folder at boot (`VERIFIED`, decompile; examples: `NotificationServer`). `ServerMgr`, `PatchesCore`/`PatchesServer` are present. No Trigger Manager library is present.
  * **SDK implication:** custom control panels are buildable today as Copland applications (`elf2pef` + `make_cfm_app.py`), with an optional `'appe'` background helper. **Owner decision (2026-12-02): both a control-panel application template and a background-helper template are added to the B4 Prototype SDK plan** ([roadmap](../mvp/roadmap.md)); not started.
* **Glider PRO dropped (owner decision, 2026-12-02):** removed from the test-program list and from A-01/A-08. It asked for its key disk on the PPC reference and on Copland but not on the 68K reference, with identical program files; that cause is left `UNKNOWN`. The Copland programs image was rebuilt without it (`9f7985ea…`, 336 files, 109 MB free). The A-01..A-10 runs above used `1edbc640…`.
* **Reference script gaps (not Copland findings):** MacDraw Pro and HyperCard round trips on the PPC reference, A-04 on the 68K reference, and the After Dark Demo button on the PPC reference. In each case the other reference passes and Copland fails before reaching that step.
* **Not yet run:** Copland `pmg3dt`.

