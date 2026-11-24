# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-24  
**Milestone:** Beta B2-S (Adversarial Stress & Weak-Point Discovery)  
**Harness:** `copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py` & `copland_stress_env.py`  
**Environment:** Isolated per-run scratch clones from read-only (`0444`) golden image `copland_b2s_256mb_ram256_tmfix.img`  
**Golden Image SHA-256:** `738d30df644271f24c9529d34894262f500bd1a4b6e11714a0d0235c0692552c`  
**Host Emulator:** DingusPPC (`pm7500`, ROM `9630C68B`, serial LLNub socket capture on `ttya`, automated framebuffer Sad-Mac/freeze classifier)

---

## 1. Executive Summary & Test Matrix

Eight live adversarial stress boots (`STRESS-01` through `STRESS-06`, including fresh-NVRAM retests at `32 MB` and `16 MB`, and `STRESS-05` on both PowerPC `604e` and PowerPC `750` G3 CPUs) were executed against the clean Beta B2-S baseline to deliberately force OS failures, expose weak points in Copland D11E4's system code, and capture exact debug/exception codes.

| Test ID | Workload | RAM / CPU | Verdict | Faults | Primary Failure Code / Signature |
| :--- | :--- | :--- | :--- | :---: | :--- |
| **STRESS-01** | Concurrent 5-App Launch & Memory Pressure (`GXSlidemaster` + `MonitorsCP` + `AppleTalk Setup` + `Chooser`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** | 1 | `0x0451` `Assert Failed`: Component `"qd  "`, `"pat != 0"`, `":HighLevel:Ports.c":1561` (`t = 109.18s`) |
| **STRESS-02** | Menu Bar, 275-Item `System Libraries` Folder & Window/View-Mode Storm | 128 MB / `601` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-03** | HFS Folder Creation (`Cmd+N` ×5), Rapid Duplication (`Cmd+D` ×4) & Bulk Info Thrash | 128 MB / `601` | **FATAL_EXCEPTION** | 1 | `0x044d` Hardware DSI (`exc_vector = 0x0300`, `sub_code = 0x0016b7b7`, `PC = 0x6fc9c0ac`, `LR = 0x6fbd869c`, `t = 71.84s`) |
| **STRESS-04** *(Initial, stale 128 MB NVRAM)* | Low-RAM Starvation Torture | 32 MB / `601` | **BOOT_FAILED** *(NVRAM artifact)* | 0 (pre-LLNub) | `ppcmmu.cpp:879` infinite unmapped phys RAM loop at `0x07FE03D8`..`0x07FE03DC` (`128 MB - 128 KB`) |
| **STRESS-04** *(Retest, fresh 32 MB NVRAM)* | Low-RAM Starvation Torture (`GXSlidemaster` + Apple Menu) | 32 MB / `601` | **SURVIVED** | 0 | None (booted Platinum desktop + QuickDraw GX cleanly; confirms `32 MB` works) |
| **STRESS-04B** *(Fresh 16 MB NVRAM)* | Sub-Floor Low-RAM Starvation Torture | 16 MB / `601` | **SAD_MAC_HALT** | 1 (`0xFB01`) | Sad Picasso Mac: `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020` = `4 MB + 32 B`) |
| **STRESS-05-604e** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `604e` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-05-750** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `750` | **SURVIVED** | 0 | None (clean survival) |
| **STRESS-06** | ADB Keyboard/Mouse Flood & App-Switching Fuzz (`GXSlidemaster` active) | 128 MB / `601` | **SURVIVED** | 0 | None (clean survival) |

**Headline Yield:** **3 confirmed OS/boot-loader failures documented** (`1` fatal hardware Data Storage Interrupt `0x044d`, `1` QuickDraw `DebugAssert` halt `0x0451`, `1` `16 MB` Sad Picasso Mac permanent-pool allocation halt `0xFB01`), plus `1` isolated PM7500 ROM/NVRAM downgrade artifact (`0x07FE03D8`). Verified operational RAM envelope for the patched Beta B2-S image: **`32 MB` – `256 MB`** across PowerPC `601`, `604e`, and `750` (G3).

---

## 2. Detailed Failure Dossiers & Debug Codes

### Failure F-01: QuickDraw Null-Pattern Assertion Halt (`STRESS-01`)

* **Severity:** High — Halts execution into the LLNub kernel debugger (`0x0451` `DebugAssert`).
* **Trigger Sequence:** Boot `128 MB` / `601` → Open `Copland HD` → Open `Mac OS 8 Applications` → Launch `GXSlidemaster` → Launch `MonitorsCP.ppc` concurrently → Launch `AppleTalk Setup` from Apple Menu → Launch `Chooser` from Apple Menu while `GXSlidemaster` (`Graphics: Miscellaneous` slide) is active on screen.
* **Exact LLNub Packet & Debug Code:**
  * **Packet Type:** `0x0451` (`PrintfMsg` / `DebugAssert`)
  * **Sequence:** `seq = 5` | **Timestamp:** `t = 109.18s`
  * **Verbatim Debug Message:**
    ```text
    Assert Failed, Component	"qd  "
    Assert	"pat != 0"
    File ":HighLevel:Ports.c"; Line 1561 #
    ```
* **Binary Forensics (Golden Image):**
  * **Enclosing PEF Container:** QuickDraw shared library (`Joy!peff`, `pwpc`, 3 sections) at disk offset `0x02f3b600` (`sec[0]` code offset `0x2c80`, length `0x687ac`; `sec[1]` data offset `0x6b42c`, packed `0x45e2`).
  * **Exact Assert Call Site:** Unique PowerPC instruction `li r9, 1561` (`0x39200619`) in `sec[0]` at **code offset `0x26c68`** (raw disk offset **`0x02f64ee8`**).
  * **Surrounding Assert Strings in `Ports.c` (`0x02fa9af6` / `0x02fa9ff0`):** Adjacent to `CantAllocatePatXMapErr`, `CantGrowColorTableHandleErr`, and `(theErr = MemError()) == noErr`, confirming this path allocates or assigns a pattern (`PatPtr`/`PixPatHandle`) for a GrafPort / CGrafPort.
* **Weak-Point Analysis:** Under concurrent multi-application launch (specifically launching `Chooser` while `GXSlidemaster`, `MonitorsCP.ppc`, and `AppleTalk Setup` already hold active QuickDraw/QuickDraw GX graphics contexts), a QuickDraw `Ports.c` routine receives a `NULL` pattern pointer (`pat == 0`) and immediately aborts via a debug-build `DebugAssert` instead of returning a graceful error code.
* **Visual Verification:** `04_after_chooser.png` confirms `GXSlidemaster`'s `Graphics: Miscellaneous` window remained frozen on screen when `Chooser` triggered the QuickDraw assert.
* **Candidate Remediation:** Disassemble `PEF 0x02f3b600` around `code+0x26c68` (`0x02f64ee8`) to inspect whether the function guards `pat == 0` after the assert or dereferences `pat` immediately; either guard/fallback to a default pattern or trace why `Chooser`'s port initialization returned null under multi-app load.

---

### Failure F-02: Fatal Hardware Data Storage Interrupt During Concurrent HFS Duplication (`STRESS-03`)

* **Severity:** Critical — Unhandled PowerPC hardware exception (`0x044d`, DSI vector `0x0300`), crashing the Finder/File Manager copy task into LLNub.
* **Trigger Sequence:** Boot `128 MB` / `601` → Open `Copland HD` → Create 5 new folders (`Cmd+N` ×5, `SURVIVED`) → Rapidly issue 4 overlapping `Cmd+D` duplications on `SystemLogStore` while Finder's asynchronous copy dialog (`3 ... [Stop]`) and inline icon rename (`Mac OS Folder|`) are active.
* **Exact LLNub Packet & Hardware Exception Codes:**
  * **Packet Type:** `0x044d` (`ExceptionOccurred` / Fatal Hardware Exception)
  * **Sequence:** `seq = 5` | **Raw Length:** `186` bytes | **Timestamp:** `t = 71.84s`
  * **Header Word 0:** `0x00000010`
  * **PowerPC Exception Vector:** **`0x0300`** (**Data Storage Interrupt — DSI**, unmapped or protected memory access)
  * **Sub-Code / Task Context:** `0x0016b7b7`
  * **Fault Header Word (`+0x22..+0x25`):** `0x00000024` (consistent with a **NULL pointer + `0x24` struct-field dereference**)
* **Decoded PowerPC Register State at Crash (`0x044d` payload):**
  * **Control Registers:** `PC (SRR0) = 0x6fc9c0ac`, `LR = 0x6fbd869c`, `CR = 0x42000024`, `CTR = 0x6fbd6450`, `XER = 0x20000000`
  * **Key General-Purpose Registers:** `r0 = 0x00000420`, `r1 (SP) = 0x0158d0e0`, `r2 (RTOC) = 0x03341120`, `r3 = 0x00000420`, `r4 = 0x0337c5c0`, `r5 = 0x00000000`, `r6 = 0x0334c1bc`, `r7 = 0x000009d8`, `r8 = 0x0337c5c0`, `r9 = 0x00000000`, `r10 = 0xffffc000`, `r11 = 0x0000c001`, `r12 = 0xffffffff`, `r22 = 0x034cb8e0`, `r23 = 0x034d7f40`, `r24 = 0x00000000`, `r25 = 0x00000001`, `r26 = 0x0337c5c0`, `r27 = 0x024a4490`, `r28 = 0x00000001`, `r29 = 0x024c3330`, `r30 = 0x03346470`, `r31 = 0x0337c5c0`
* **Weak-Point Analysis:** Copland's multithreaded Finder copy engine exhibits a re-entrancy / race condition when multiple `Cmd+D` duplication commands are queued rapidly against the same window while icon selection/renaming is in flight. A shared record or copy-state pointer (`r5`/`r9`/`r24 = 0x00000000`) is dereferenced at offset `+0x24`, faulting with a hardware DSI (`0x0300`) at `PC = 0x6fc9c0ac`.
* **Visual Verification:** `02_after_duplicates.png` captures `Copland HD` (`9 items`, `121.9 MB in disk`, `134 MB available`) with newly created folders `t3`/`t4`, active rename caret `Mac OS Folder|`, and the Finder copy progress dialog (`3 ... [Stop]`) frozen behind the front window.
* **Candidate Remediation:** Attach `dingusdbg>` on a targeted repro of `STRESS-03` to disassemble `0x6fc9c0ac`, dump the stack backtrace from `r1 = 0x0158d0e0`, and map `0x6fc9c0ac` / `0x6fbd869c` to the exact Finder/File Manager PEF export.

---

### Failure F-03: 16 MB Sub-Floor Sad Picasso Mac Permanent-Pool Exhaustion (`STRESS-04B`)

* **Severity:** High (Boot-Loader RAM Floor Limit) — Deterministic fatal boot halt inside `Mac OS Loader` prior to LLNub handoff.
* **Trigger Sequence:** Boot golden B2-S image on `pm7500` (`601`) at **`16 MB` RAM** (`--rambank1_size 16`, `Hammerhead: total RAM size = 16777216 bytes`, `0x0..0xFFFFFF`) using freshly initialized `16 MB` NVRAM/PRAM (`nvram_16mb.bin` / `pram_16mb.bin`).
* **Exact Failure Signature (`0xFB01` `SAD_MAC_HALT`):**
  * **Verbatim On-Screen Error (`00_16mb_after_boot.png`):**
    ```text
    FATAL Error: Memory allocation failed (4194336) permanent pool
    ```
  * **Allocation Forensics:** `4,194,336` bytes = **`0x00400020`** (`4 MB + 32 B` header/alignment) — the exact size of the patched `4 × 1 MB` `MemAllocatorGlobals` static BSS section (`0x029d8600`, `totalSize = 0x400008`) attempting to allocate from `Mac OS Loader`'s `permanent pool` (`0x01ca7f60`).
* **Weak-Point Analysis:** Static BSS expansion to `4 MB` unlocked `128 MB` and `256 MB` RAM and still boots cleanly at `32 MB` and `64 MB`, but exceeds remaining contiguous `permanent pool` space at `16 MB`. Supporting `16 MB` through `256 MB` in a single binary requires dynamic RAM-scaled sizing for `MemAllocatorGlobals` rather than a fixed `4 MB` static BSS.
* **Note on Initial `STRESS-04` (`32 MB`) Boot Failure:** The initial `32 MB` run hit a `ppcmmu.cpp:879` unmapped physical memory loop at `0x07FE03D8` (`128 MB - 128 KB`). Retesting `32 MB` with freshly initialized `32 MB` NVRAM/PRAM eliminated the loop completely and booted `32 MB` + `GXSlidemaster` (`Graphics: Design Goals` → `Graphics: Integration`) with **`0` faults**, confirming the `0x07FE03D8` loop was a stale `128 MB` NVRAM/PRAM downgrade artifact rather than a Copland OS defect.

---

## 3. Harness Hardening: Automated Framebuffer Sad-Mac & Freeze Detection

Because `STRESS-04B` halted inside `Mac OS Loader` before LLNub serial telemetry initialized, `events == 0` initially masked the Sad Picasso Mac until visual inspection. `copland_stress_env.py` now includes:

* **`analyze_framebuffer(png_path)` (`0xFB01`):** Samples Platinum menu-bar luminance (`top_bright`), loader mid-gray border (`top_midgray`, `border_midgray`), center Picasso-blue ratio (`picasso_blue`), and black-screen ratio (`black_ratio`) on every `snapshot()` call, automatically classifying `SAD_MAC_HALT`, `BLACK_SCREEN_HALT`, `NO_MENU_BAR_STALL`, or `DESKTOP_OK`. Verified against all 37 captured Beta B2-S screenshots (`34/34` `DESKTOP_OK`, `3/3` `SAD_MAC_HALT`, `0` false positives/negatives).
* **`detect_framebuffer_freeze(prev_fb, cur_fb)` (`0xFB02`):** Computes a 64-bit SHA-256 pixel digest (`frame_sha16`) per snapshot and flags `FRAMEBUFFER_FREEZE` when `snapshot(..., expect_change=True)` sees zero framebuffer delta across an action.
* **RAM-Matched NVRAM Seeding (`_seed_nvram_files`):** Selects `nvram_{ram_mb}mb.bin` / `pram_{ram_mb}mb.bin` when present (plus optional `wipe_nvram=True`), preventing cross-RAM NVRAM contamination.

---

## 4. Surviving Workloads & Reproducibility

Five live runs survived with **`0` faults**: `STRESS-02` (275-item `System Libraries` storm at `128 MB`), `STRESS-04` retest (`32 MB`, fresh NVRAM), `STRESS-05-604e` (`256 MB`, `604e`), `STRESS-05-750` (`256 MB`, `750` G3), and `STRESS-06` (ADB input flood fuzz at `128 MB`).

To reproduce any individual test cleanly:
```bash
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 1   # STRESS-01 (Ports.c:1561)
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 3   # STRESS-03 (0x044d DSI)
python3 copland-os/tests/b2s_stress_env/run_b2s_standardized_stress.py --tests 4   # STRESS-04 (32 MB fresh NVRAM)
```
