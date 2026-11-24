# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-24  
**Milestone:** Beta B2-S (Adversarial Stress & Weak-Point Discovery)  
**Harness:** `copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py`  
**Environment:** Isolated per-run scratch clones from read-only (`0444`) golden image `copland_b2s_256mb_ram256_tmfix.img`  
**Golden Image SHA-256:** `738d30df644271f24c9529d34894262f500bd1a4b6e11714a0d0235c0692552c`  
**Host Emulator:** DingusPPC (`pm7500`, ROM `9630C68B`, serial LLNub socket capture on `ttya`)

---

## 1. Executive Summary & Test Matrix

Seven live adversarial stress boots (`STRESS-01` through `STRESS-06`, with `STRESS-05` executed on both PowerPC `604e` and PowerPC `750` G3 CPUs) were executed against the clean Beta B2-S baseline to deliberately force OS failures, expose weak points in Copland D11E4's system code, and capture exact LLNub debug/exception codes.

| Test ID | Workload | RAM / CPU | Verdict | Faults | Primary Failure Code / Signature |
| :--- | :--- | :--- | :--- | :---: | :--- |
| **STRESS-01** | Concurrent 5-App Launch & Memory Pressure (`GXSlidemaster` + `MonitorsCP` + `AppleTalk Setup` + `Chooser`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** | 1 | `0x0451` `Assert Failed`: Component `"qd  "`, `"pat != 0"`, `":HighLevel:Ports.c":1561` (`t = 109.18s`) |
| **STRESS-02** | Menu Bar, 275-Item `System Libraries` Folder & Window/View-Mode Storm | 128 MB / `601` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-03** | HFS Folder Creation (`Cmd+N` ×5), Rapid Duplication (`Cmd+D` ×4) & Bulk Info Thrash | 128 MB / `601` | **FATAL_EXCEPTION** | 1 | `0x044d` Hardware DSI (`exc_vector = 0x0300`, `sub_code = 0x0016b7b7`, `PC = 0x6fc9c0ac`, `LR = 0x6fbd869c`, `t = 71.84s`) |
| **STRESS-04** | Low-RAM Starvation Torture | 32 MB / `601` | **BOOT_FAILED** | 0 (pre-LLNub) | Early boot hang: `ppcmmu.cpp:879` infinite unmapped physical RAM loop at `0x07FE03D8`..`0x07FE03DC` (`128 MB - 128 KB`) |
| **STRESS-05-604e** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `604e` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-05-750** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `750` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-06** | ADB Keyboard/Mouse Flood & App-Switching Fuzz (`GXSlidemaster` active) | 128 MB / `601` | **SURVIVED** | 0 | None (clean survival) |

**Headline Yield:** **3 distinct, reproducible failures forced** (`1` fatal hardware Data Storage Interrupt `0x044d`, `1` QuickDraw `DebugAssert` halt `0x0451`, `1` 32 MB low-RAM boot hang), while `256 MB` RAM on both `604e` and `750` (G3), the 275-item folder view-mode storm, and the ADB input-flood fuzzing all survived with `0` faults.

---

## 2. Detailed Failure Dossiers & Debug Codes

### Failure F-01: QuickDraw Null-Pattern Assertion Halt (`STRESS-01`)

* **Severity:** High — Halts execution into the LLNub kernel debugger (`0x0451` `DebugAssert`).
* **Trigger Sequence:** Boot `128 MB` / `601` → Open `Copland HD` → Open `Mac OS 8 Applications` → Launch `GXSlidemaster` → Launch `MonitorsCP.ppc` concurrently → Launch `AppleTalk Setup` from Apple Menu → Launch `Chooser` from Apple Menu while `GXSlidemaster` (`Graphics: Miscellaneous` slide) is active on screen.
* **Exact LLNub Packet & Debug Code:**
  * **Packet Type:** `0x0451` (`PrintfMsg` / `DebugAssert`)
  * **Sequence:** `seq = 5`
  * **Timestamp:** `t = 109.18s`
  * **Verbatim Debug Message:**
    ```text
    Assert Failed, Component	"qd  "
    Assert	"pat != 0"
    File ":HighLevel:Ports.c"; Line 1561 #
    ```
* **Binary Forensics (Golden Image):**
  * **Enclosing PEF Container:** QuickDraw shared library (`Joy!peff`, `pwpc`, 3 sections) at disk offset `0x02f3b600` (`sec[0]` code offset `0x2c80`, length `0x687ac`; `sec[1]` data offset `0x6b42c`, packed `0x45e2`).
  * **Exact Assert Call Site:** Unique PowerPC instruction `li r9, 1561` (`0x39200619` / `li rX, 0x0619`) in `sec[0]` at **code offset `0x26c68`** (raw disk offset **`0x02f64ee8`**).
  * **Surrounding Assert Strings in `Ports.c` (`0x02fa9af6` / `0x02fa9ff0`):** Adjacent to `CantAllocatePatXMapErr`, `CantGrowColorTableHandleErr`, and `(theErr = MemError()) == noErr`, confirming this path allocates or assigns a pattern (`PatPtr`/`PixPatHandle`) for a GrafPort / CGrafPort.
* **Weak-Point Analysis:** Under concurrent multi-application launch (specifically launching `Chooser` while `GXSlidemaster`, `MonitorsCP.ppc`, and `AppleTalk Setup` already hold active QuickDraw/QuickDraw GX graphics contexts), a QuickDraw `Ports.c` routine receives a `NULL` pattern pointer (`pat == 0`) — likely from a failed pattern/port allocation or uninitialized GrafPort state during rapid context switching — and immediately aborts via a debug-build `DebugAssert` instead of returning a graceful error code.
* **Visual Verification:** `04_after_chooser.png` confirms `GXSlidemaster`'s `Graphics: Miscellaneous` window remained frozen on screen at the moment `Chooser` triggered the QuickDraw assert.
* **Candidate Remediation:** Disassemble `PEF 0x02f3b600` around `code+0x26c68` (`0x02f64ee8`) to inspect whether the function safely guards `pat == 0` after the assert or dereferences `pat` immediately; either guard/fallback to a default white/black pattern or trace why `Chooser`'s port initialization returned a null pattern under multi-app load.

---

### Failure F-02: Fatal Hardware Data Storage Interrupt During Concurrent HFS Duplication (`STRESS-03`)

* **Severity:** Critical — Unhandled PowerPC hardware exception (`0x044d`, DSI vector `0x0300`), crashing the Finder/File Manager copy task into LLNub.
* **Trigger Sequence:** Boot `128 MB` / `601` → Open `Copland HD` → Create 5 new folders (`Cmd+N` ×5, `SURVIVED`) → Rapidly issue 4 overlapping `Cmd+D` duplications on `SystemLogStore` while Finder's asynchronous copy dialog (`3 ... [Stop]`) and inline icon rename (`Mac OS Folder|`) are active.
* **Exact LLNub Packet & Hardware Exception Codes:**
  * **Packet Type:** `0x044d` (`ExceptionOccurred` / Fatal Hardware Exception)
  * **Sequence:** `seq = 5`, Raw Length: `186` bytes
  * **Timestamp:** `t = 71.84s`
  * **Header Word 0:** `0x00000010`
  * **PowerPC Exception Vector:** **`0x0300`** (**Data Storage Interrupt — DSI**, unmapped or protected memory access)
  * **Sub-Code / Task Context:** `0x0016b7b7`
  * **Fault Header Word (`+0x22..+0x25`):** `0x00000024` (consistent with a **NULL pointer + `0x24` struct-field dereference**)
* **Decoded PowerPC Register State at Crash (`0x044d` payload):**
  * **Control Registers:**
    * `PC (SRR0)` = `0x6fc9c0ac` (shared library / Finder code region)
    * `LR`        = `0x6fbd869c` (caller `0xc3a10` bytes below `PC`)
    * `CR`        = `0x42000024`
    * `CTR`       = `0x6fbd6450`
    * `XER`       = `0x20000000`
  * **Key General-Purpose Registers:**
    * `r0` = `0x00000420`, `r1 (SP)` = `0x0158d0e0`, `r2 (RTOC)` = `0x03341120`
    * `r3` = `0x00000420`, `r4` = `0x0337c5c0`, `r5` = `0x00000000`, `r6` = `0x0334c1bc`, `r7` = `0x000009d8`
    * `r8` = `0x0337c5c0`, `r9` = `0x00000000`, `r10` = `0xffffc000`, `r11` = `0x0000c001`, `r12` = `0xffffffff`
    * `r22` = `0x034cb8e0`, `r23` = `0x034d7f40`, `r24` = `0x00000000`, `r25` = `0x00000001`, `r26` = `0x0337c5c0`
    * `r27` = `0x024a4490`, `r28` = `0x00000001`, `r29` = `0x024c3330`, `r30` = `0x03346470`, `r31` = `0x0337c5c0`
* **Weak-Point Analysis:** Copland's multithreaded Finder copy engine (which runs concurrent copy progress windows under NuKernel threads) exhibits a classic re-entrancy / race condition when multiple `Cmd+D` duplication commands are queued rapidly against the same window while icon selection/renaming is in flight. A shared record or file-copy state pointer (`r5`/`r9`/`r24` = `0x00000000`) is dereferenced at a small struct offset (`0x24`), faulting with a hardware DSI (`0x0300`) at `PC = 0x6fc9c0ac`.
* **Visual Verification:** `02_after_duplicates.png` captures the exact crash state: `Copland HD` (`9 items`, `121.9 MB in disk`, `134 MB available`) shows newly created folders `t3` and `t4`, an active text-edit caret on `Mac OS Folder|`, and the Finder copy progress dialog (`3 ... [Stop]`) frozen behind the front window.
* **Candidate Remediation:** Attach `dingusdbg>` on a targeted repro of `STRESS-03` to inspect the live instruction at `0x6fc9c0ac`, dump the stack backtrace from `r1 = 0x0158d0e0`, and map `0x6fc9c0ac` / `0x6fbd869c` to the exact Finder/File Manager PEF export.

---

### Failure F-03: 32 MB Low-RAM Boot Hang / Unmapped Physical Memory Loop (`STRESS-04`)

* **Severity:** Medium-High (Configuration / Boot-Path Weak Point) — Complete boot failure prior to Open Firmware `0 >` / LLNub handoff.
* **Trigger Sequence:** Boot golden B2-S image on `pm7500` (`601`) with `--rambank1_size 32` (`Hammerhead: total RAM size = 33554432 bytes`, mapped `0x00000000..0x01FFFFFF`).
* **Exact Failure Signature (`dingusppc_excerpt.log`):**
  * Hammerhead initializes `32 MB` (`0x0..0x1FFFFFF`), ROM probes memory banks cleanly at `t = 0.111s`, then enters an infinite tight fault loop accessing unmapped physical memory at **`0x07FE03D8`** and **`0x07FE03DC`** (`128 MB - 128 KB`), generating `651 MB` of `ppcmmu.cpp:879 WARN| Access to unmapped physical memory` log entries within `12.06s` before boot timeout.
* **Weak-Point Analysis:** Physical address `0x07FE03D8` corresponds to the top of a **`128 MB`** physical RAM map (`0x08000000 - 0x20000`), matching the RAM geometry of the `128 MB` boot that generated the golden `nvram.bin`/`pram.bin` seed (or PM7500 ROM/Open Firmware cached memory-top state). When RAM is reduced from `128 MB` to `32 MB` while retaining `128 MB` NVRAM/PRAM state, the boot path dereferences stale top-of-RAM pointers beyond physical `0x01FFFFFF` without re-validating against Hammerhead's actual `32 MB` ceiling.
* **Candidate Remediation:** Retest `STRESS-04` with a wiped/fresh `nvram.bin` and `pram.bin` to separate PM7500 ROM/NVRAM RAM-size caching from Copland's own `32 MB` minimum RAM floor (note: the B2-S `MemAllocatorGlobals` patch expanded static allocator BSS from `1 MB` to `4 MB` + `2 MB` permanent pool, which should still fit comfortably in `32 MB` once NVRAM is reset).

---

## 3. Surviving Workloads & Verified Strengths

Four of the seven adversarial runs survived with **`0` faults** (`0` `0x0451`, `0` `0x044d`, `0` `0x044c`):

1. **`STRESS-02` (`128 MB`, `601`) — 275-Item `System Libraries` Folder & Window Storm:** Opened `Mac OS Folder:System Libraries` (275 items), cycled view modes, and hammered `Get Info`, `Find`, `Show Clipboard`, and rapid window open/close sequences with `0` faults.
2. **`STRESS-05-604e` (`256 MB`, PowerPC `604e`) — High-RAM Multi-CPU Torture:** Cleanly booted to Platinum desktop at `256 MB` RAM on `604e` and ran `MonitorsCP.ppc` + `AppleTalk Setup` with `0` faults.
3. **`STRESS-05-750` (`256 MB`, PowerPC `750` G3) — High-RAM Multi-CPU Torture:** Cleanly booted to Platinum desktop at `256 MB` RAM on a `750` (G3) CPU and rendered full Platinum UI (`MonitorsCP.ppc` verified in `02_final_256mb_750.png`) + `AppleTalk Setup` with `0` faults.
4. **`STRESS-06` (`128 MB`, `601`) — ADB Keyboard/Mouse Flood & App-Switching Fuzz:** Rapid key-chord, menu-bar, and mouse-click flood while `GXSlidemaster` was active survived with `0` faults.

---

## 4. Reproducibility & Artifact Index

All stress runs are isolated under `artifacts/copland_emu/b2s_stress_env/runs/` (preserving the read-only golden store untouched):
* `stress_summary_1_2_3.json` — Machine-readable summary for `STRESS-01`, `STRESS-02`, `STRESS-03`
* `stress_summary_4_5_6.json` — Machine-readable summary for `STRESS-04`, `STRESS-05-604e`, `STRESS-05-750`, `STRESS-06`
* `20261124_195010_STRESS_01_concurrent_5apps/screenshots/04_after_chooser.png` — Visual proof of `STRESS-01` halt
* `20261124_195426_STRESS_03_hfs_copy_thrash/screenshots/02_after_duplicates.png` — Visual proof of `STRESS-03` DSI crash mid-copy
* `20261124_195559_STRESS_04_low_ram_32mb/dingusppc_excerpt.log` — Compact forensic excerpt of `STRESS-04` unmapped `0x07FE03D8` loop
* `20261124_195746_STRESS_05_256mb_750/screenshots/02_final_256mb_750.png` — Visual proof of `256 MB` PPC `750` (G3) survivor

To reproduce any individual test cleanly:
```bash
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 1   # STRESS-01 (Ports.c:1561)
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 3   # STRESS-03 (0x044d DSI)
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 4   # STRESS-04 (32 MB boot)
```
