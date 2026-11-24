# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-24  
**Milestone:** Beta B2-S (Adversarial Stress, Patch Promotion & Phase 2–3 Subsystem Discovery)  
**Harness:** `copland-os/tests/b2s_stress_env/{copland_stress_env.py,run_b2s_standardized_stress.py,run_b2s_phase2_stress.py,run_b2s_phase3_stress.py}`  
**Active Golden Image (Read-Only `0444`):** `copland_b2s_256mb_ram256_tm_qd_copy_wmfix.img`  
**Active Golden SHA-256:** `d5d3c9b01b4a5045dbf99dbb91ad49bdc4462f367c38a3139c3a216b108baf97`  
**Host Emulator:** DingusPPC (`pm7500`, ROM `9630C68B`, serial LLNub socket capture on `ttya`, automated framebuffer Sad-Mac/freeze classifier)

---

## 1. Executive Summary & Full Test Matrix (`STRESS-01`..`STRESS-13`)

### Phase 1 & Phase 2 (`STRESS-01`..`STRESS-10`) — **10/10 Passing on Active Golden Image**

| Test ID | Workload | RAM / CPU | Baseline Verdict | Active Golden Verdict | Failure ID & Status |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **STRESS-01** | Concurrent 5-App Launch (`GXSlidemaster`, `MonitorsCP`, `AppleTalk Setup`, `Chooser`, `Cmd+F`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** (1) | **SURVIVED** (0) | **F-01 FIXED & PROMOTED** (`QuickDraw` `_eDisposePixPat`) |
| **STRESS-02** | Menu Bar, 275-Item `System Libraries` Folder & View-Mode/Window Storm | 128 MB / `601` | **SURVIVED** (0) | **SURVIVED** (0) | — |
| **STRESS-03** | HFS Folder Creation (`Cmd+N` ×5), Overlapping Duplication (`Cmd+D` ×4) & Bulk Info Thrash | 128 MB / `601` | **FATAL_EXCEPTION** (1) | **SURVIVED** (0) | **F-02 FIXED & PROMOTED** (`Finder` `TCopy::CheckBeingCopied` DSI) |
| **STRESS-04** | Low-RAM Starvation (`GXSlidemaster` + Apple Menu, fresh `32 MB` NVRAM) | 32 MB / `601` | **SURVIVED** (0) | **SURVIVED** (0) | Initial `0x07FE03D8` loop isolated to stale `128 MB` NVRAM |
| **STRESS-04B** | Sub-Floor Low-RAM Starvation (fresh `16 MB` NVRAM) | 16 MB / `601` | **SAD_MAC_HALT** (`0xFB01`) | **SAD_MAC_HALT** (`0xFB01`) | **F-03 ISOLATED** (`4194336 permanent pool` — `32 MB` floor) |
| **STRESS-05-604e** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `604e` | **SURVIVED** (0) | **SURVIVED** (0) | — |
| **STRESS-05-750** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `750` | **SURVIVED** (0) | **SURVIVED** (0) | — |
| **STRESS-06** | ADB Keyboard/Mouse Flood & App-Switching Fuzz (`GXSlidemaster` active) | 128 MB / `601` | **SURVIVED** (0) | **SURVIVED** (0) | — |
| **STRESS-07** | Display Color-Depth & Mode Switching (`MonitorsCP` 256/Thousands/Millions/Grays + `Options...`) | 128 MB / `601` | **SURVIVED** (0) | **SURVIVED** (0) | — |
| **STRESS-08** | QuickDraw GX Printing (`PDDMaker GX` desktop printer + `GXSlidemaster`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** (1) | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-09** | Finder Lifecycle (New Folders + Alias `Cmd+M` + Live Find `Cmd+F` + Trash/Empty Trash) | 128 MB / `601` | **DEBUG_ASSERT_HALT** (1) | **SURVIVED** (0) | **F-04 FIXED & PROMOTED** (Paired Window Manager fix) |
| **STRESS-10** | Open Transport / AppleTalk & Multi-Control-Panel Concurrency | 128 MB / `601` | **SURVIVED** (0) | **SURVIVED** (0) | — |

### Phase 3 Deep Torture (`STRESS-11`..`STRESS-13`, on Active F-01+F-02+F-04 Golden Image)

| Test ID | Target Subsystem & Workload | RAM / CPU | Verdict | Faults | Captured Failure Signature |
| :--- | :--- | :--- | :--- | :---: | :--- |
| **STRESS-11** | Actual QuickDraw GX Print-to-PDD (`GXSlidemaster` → `Print to: PDDMaker GX 1.2` → `[Save]`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** | 1 | **F-05 (NEW):** `0x0451` `Nav: 'fHasSystemFolder' failed` (`:Utilities:TVolume.cp:757`, `t = 76.87s`) |
| **STRESS-12** | Trash-with-Files (`del0`..`del2` + `System Log File` copies) & HFS Deletion / Empty Trash | 128 MB / `601` | **SURVIVED** | 0 | None (clean privilege alert & Trash flow) |
| **STRESS-13** | Control Panels, Sound Manager Alert Storm & Full Apple Menu Sweep | 128 MB / `601` | **SURVIVED** | 0 | None |

---

## 2. Detailed Failure Dossiers, Disassemblies & Patch Status

### Failure F-01: QuickDraw Null-Pattern Assert Halt in `_eDisposePixPat` (`STRESS-01`) — **PROMOTED & VERIFIED**

* **Packet / Code:** `0x0451` (`t = 109.18s`): `Assert Failed, Component "qd  " | Assert "pat != 0" | File ":HighLevel:Ports.c"; Line 1561 #`
* **Binary & Function:** `QuickDraw` PEF (`0x02f3b600`, `sec[0]` @ `0x02f3e280`), **`_eDisposePixPat(PixPatHandle pat)`** (`code+0x26c18..0x26f48`).
* **Promoted Patch:** Disk offset **`0x02f64ec0`** (`code+0x26c40`): `41 82 00 08` (`beq 0x26c48`) → `41 82 02 fc` (`beq 0x26f3c`, existing NULL-guard return). `STRESS-01` verified **`SURVIVED` (`0` faults)**.

---

### Failure F-02: Fatal Hardware DSI in `Finder` `TCopy::CheckBeingCopied` (`STRESS-03`) — **PROMOTED & VERIFIED**

* **Packet / Code:** `0x044d` (`t = 71.84s`): PowerPC DSI (`exc_vector = 0x0300`, `sub_code = 0x0016b7b7`), `PC = 0x6fc9c0ac` (`__ptr_glue`), `LR = 0x6fbd869c` (`TCopy::CheckBeingCopied`), `CTR = 0x6fbd6450` (`TCopyBehavior::ClassData`), `r3 = 0x00000420`, `r12 = 0xFFFFFFFF`.
* **Binary & Mapping:** `Finder` PEF (`0x1064600`, `sec[0]` @ `0x106a020`, code base `0x6fb23a20`). `TCopy::~TCopy()` (`code+0xb4b20..0xb4c2c`) neither zeroes `40(r30)` nor detaches `TCopyBehavior::fCopy` (`20(r3)`) before `operator delete` (`0xb4c10`).
* **Promoted Patch:** Disk offset **`0x0111ec80`** (`code+0xb4c60`, 16 bytes): `80030028 28000000 4182001c 80630028` → `80630028 54600017 4081001c 60000000` (`lwz r3,40(r3); rlwinm. r0,r3,0,0,11; ble 0xb4c84; nop`). `STRESS-03` verified **`SURVIVED` (`0` faults)**.

---

### Failure F-03: 16 MB Sub-Floor Sad Picasso Mac Permanent-Pool Exhaustion (`STRESS-04B`) — **ISOLATED**

* **Packet / Code:** `0xFB01` `SAD_MAC_HALT` (`00_16mb_after_boot.png`): `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020` = `4 MB + 32 B` from patched static `MemAllocatorGlobals` BSS `0x029d8600`).
* **Confirmed RAM Envelope:** **`32 MB` – `256 MB`** live-verified across PowerPC `601`, `604e`, and `750` (G3).

---

### Failure F-04: Window Manager Two-Hop Invalid `WindowRef` Assert Chain (`STRESS-08` & `STRESS-09`) — **PROMOTED & VERIFIED**

* **Binary:** Copland Window Manager PEF (`0x039fa600`, `sec[0]` @ `0x039fd620`).
* **Hop 1 (`WindowRefToWindowData`, `:Source:WindowReference.c`, `code+0x1d350..0x1d43c`):**
  * **Packet / Code:** `0x0451`: `Asked to convert an invalid WindowRef` (string @ `0x03a26bb0`) right before production `li r3, 0; return NULL` (`0x1d42c`).
  * **Promoted Patch:** Disk offset **`0x03a1aa30`** (`code+0x1d410`): `40 82 00 0c` → `40 82 00 1c` (`bne 0x1d42c`).
* **Hop 2 (`_eGetWindowCollectionItem`, `:Source:WindowAccessors.c:1098`, `code+0x51e8..0x52b8`):**
  * **Packet / Code:** `0x0451`: `Assert Failed, Component "?*?*" | Assert "theWindow != 0" | Exception "exception_GetWindowCollectionItem_WindowRefToWindowData" | File ":Source:WindowAccessors.c"; Line 1098 #` right before production `li r3, -50; return paramErr` (`0x5258`).
  * **Promoted Patch:** Disk offset **`0x03a0283c`** (`code+0x521c`): `41 82 00 08` → `41 82 00 3c` (`beq 0x5258`).
* **Verification:** Both `STRESS-08` (rendering full `Portable Digital Document Maker` alert + `Printing` menu) and `STRESS-09` passed **`SURVIVED` (`0` faults)**.

---

### Failure F-05: Navigation Services `VolumeCache::Synchronize` Assert During GX Print-to-PDD (`STRESS-11`) — **NEW (OPEN)**

* **Severity:** High — Halts execution into LLNub (`0x0451` `DebugAssert`) when saving a QuickDraw GX Portable Digital Document (PDD).
* **Trigger Sequence:** Launch `GXSlidemaster` → open QuickDraw GX `Print` dialog (`Print to: PDDMaker GX 1.2`, visually verified in `02_page_setup_dialog.png`) → press `Return` on `[Save]` to open the Navigation Services Save-PDD dialog.
* **Exact LLNub Packet & Debug Code:**
  * **Packet Type:** `0x0451` (`PrintfMsg` / `DebugAssert`), `seq = 5`, `t = 76.87s`
  * **Verbatim Debug Message:**
    ```text
    Nav: 'fHasSystemFolder' failed
      File::Utilities:TVolume.cp
      Line:757
    ```
* **Binary Forensics (Active Golden Image):**
  * **Function:** **`VolumeCache::Synchronize(const GetVolParmsInfoBuffer&)`** (`Synchronize__11VolumeCacheFRC21GetVolParmsInfoBuffer`).
  * **Exact Assert Call Sites (`li r8, 757`):** Present in two Navigation Services PEF copies on disk:
    1. PEF `0x0285f600` (`code_sz = 0xbd78`): `code+0x8dc8` → disk offset **`0x02868448`** (string `fHasSystemFolder` @ `0x0286c39e`).
    2. PEF `0x02a54600` (`code_sz = 0x60cb0`): `code+0x52aa8` → disk offset **`0x02aa7128`** (string `fHasSystemFolder` @ `0x02ac4213`).
* **Next Step:** Disassemble `VolumeCache::Synchronize` around `code+0x8dc8` / `code+0x52aa8` to inspect why `fHasSystemFolder` evaluated false on the `256 MB` HFS boot volume (e.g., `GetVolParms` / `FindFolder` check vs. `drFndrInfo[0]`/`[5]`) and whether a safe fallback follows the assert.
