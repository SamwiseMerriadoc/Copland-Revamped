# Beta B2-S Standardized Adversarial Stress Test — Failure Ledger & Debug Code Reference

**Date:** 2026-11-24  
**Milestone:** Beta B2-S (Adversarial Stress, Patch Promotion & Phase 2 Subsystem Discovery)  
**Harness:** `copland-os/tests/b2s_stress_env/{copland_stress_env.py,run_b2s_standardized_stress.py,run_b2s_phase2_stress.py}`  
**Active Golden Image (Read-Only `0444`):** `copland_b2s_256mb_ram256_tm_qd_copyfix.img`  
**Active Golden SHA-256:** `eddfe9b9e41ee1d58856e68bb86d920bbe82b85d0be23ef5e9cb2a65580dddf1`  
**Previous Golden Baseline:** `copland_b2s_256mb_ram256_tmfix.img` (`738d30df644271f24c9529d34894262f500bd1a4b6e11714a0d0235c0692552c`)  
**Host Emulator:** DingusPPC (`pm7500`, ROM `9630C68B`, serial LLNub socket capture on `ttya`, automated framebuffer Sad-Mac/freeze classifier)

---

## 1. Executive Summary & Full Test Matrix (Phase 1 + Patch Verification + Phase 2)

### Phase 1 Baseline & F-01 / F-02 Patch Promotion (`STRESS-01`..`STRESS-06`)

| Test ID | Workload | RAM / CPU | Baseline Verdict | Patched Golden Verdict | Primary Failure Code / Signature |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **STRESS-01** | Concurrent 5-App Launch (`GXSlidemaster`, `MonitorsCP`, `AppleTalk Setup`, `Chooser`, `Cmd+F`) | 128 MB / `601` | **DEBUG_ASSERT_HALT** (1) | **SURVIVED** (0) | **F-01 FIXED:** `0x0451` `"qd  "` `"pat != 0"` `":HighLevel:Ports.c":1561` (`_eDisposePixPat`) |
| **STRESS-02** | Menu Bar, 275-Item `System Libraries` Folder & View-Mode/Window Storm | 128 MB / `601` | **SURVIVED** (0) | — | None |
| **STRESS-03** | HFS Folder Creation (`Cmd+N` ×5), Overlapping Duplication (`Cmd+D` ×4) & Bulk Info Thrash | 128 MB / `601` | **FATAL_EXCEPTION** (1) | **SURVIVED** (0) | **F-02 FIXED:** `0x044d` PPC DSI `0x0300` (`TCopy::CheckBeingCopied` → `__ptr_glue`, `r12 = 0xFFFFFFFF`) |
| **STRESS-04** | Low-RAM Starvation (`GXSlidemaster` + Apple Menu, fresh `32 MB` NVRAM) | 32 MB / `601` | **SURVIVED** (0) | — | Initial `0x07FE03D8` loop isolated to stale `128 MB` NVRAM; fresh `32 MB` NVRAM clean |
| **STRESS-04B** | Sub-Floor Low-RAM Starvation (fresh `16 MB` NVRAM) | 16 MB / `601` | **SAD_MAC_HALT** (`0xFB01`) | — | **F-03:** `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020`) |
| **STRESS-05-604e** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `604e` | **SURVIVED** (0) | — | None |
| **STRESS-05-750** | High-RAM Multi-CPU Torture (`MonitorsCP` + `AppleTalk Setup`) | 256 MB / `750` | **SURVIVED** (0) | — | None |
| **STRESS-06** | ADB Keyboard/Mouse Flood & App-Switching Fuzz (`GXSlidemaster` active) | 128 MB / `601` | **SURVIVED** (0) | — | None |

### Phase 2 Subsystem Adversarial Battery (`STRESS-07`..`STRESS-10`, on Active F-01+F-02 Golden Image)

| Test ID | Target Subsystem & Workload | RAM / CPU | Verdict | Faults | Captured Debug / Failure Signature |
| :--- | :--- | :--- | :--- | :---: | :--- |
| **STRESS-07** | Display Color-Depth & Resolution Switching (`MonitorsCP` 256/Thousands/Millions/Grays + `Options...` while `GXSlidemaster` active) | 128 MB / `601` | **SURVIVED** | 0 | None |
| **STRESS-08** | QuickDraw GX Printing (`PDDMaker GX` desktop printer + `GXSlidemaster` launch/print) | 128 MB / `601` | **DEBUG_ASSERT_HALT** | 1 | **F-04:** `0x0451` `Asked to convert an invalid WindowRef` (`t = 59.37s`, `:Source:WindowReference.c`) |
| **STRESS-09** | Finder File Lifecycle (New Folders + Make Alias `Cmd+M` + Live Find `Cmd+F` + Move to Trash & Empty Trash) | 128 MB / `601` | **DEBUG_ASSERT_HALT** | 1 | **F-04:** `0x0451` `Asked to convert an invalid WindowRef` (`t = 80.99s`, `:Source:WindowReference.c`) |
| **STRESS-10** | Open Transport / AppleTalk & Multi-Control-Panel Concurrency (`StartupOpenTptATBC` + `MonitorsCP` + `AppleTalk Setup` + `Chooser` + `About`) | 128 MB / `601` | **SURVIVED** | 0 | None |

---

## 2. Detailed Failure Dossiers, Disassemblies & Patch Status

### Failure F-01: QuickDraw Null-Pattern Assert Halt in `_eDisposePixPat` (`STRESS-01`) — **PROMOTED & VERIFIED**

* **Packet / Code:** `0x0451` (`t = 109.18s`): `Assert Failed, Component "qd  " | Assert "pat != 0" | File ":HighLevel:Ports.c"; Line 1561 #`
* **Binary & Function:** `QuickDraw` PEF (`0x02f3b600`, `sec[0]` @ `0x02f3e280`), **`_eDisposePixPat(PixPatHandle pat)`** (`code+0x26c18..0x26f48`, traceback table at `code+0x26f4c`).
* **Root Cause:** Production null-guard (`cmplwi r3, 0; bne 0x26c88; b 0x26f3c`) already existed at `code+0x26c78..0x26c84`; D11E4's debug build tripped `DebugAssert` at `code+0x26c40` (`li r9, 1561` at disk `0x02f64ee8`) before reaching it.
* **Promoted Patch (`copland_b2s_256mb_ram256_tm_qd_copyfix.img`):** Disk offset **`0x02f64ec0`** (`code+0x26c40`): `41 82 00 08` (`beq 0x26c48`) → `41 82 02 fc` (`beq 0x26f3c`).
* **Verification:** `STRESS-01` passed all 7 steps (`SURVIVED`, `0` faults); visually verified via `04_after_chooser.png` and `05_final_state.png`.

---

### Failure F-02: Fatal Hardware DSI in `Finder` `TCopy::CheckBeingCopied` (`STRESS-03`) — **PROMOTED & VERIFIED**

* **Packet / Code:** `0x044d` (`t = 71.84s`): PowerPC DSI (`exc_vector = 0x0300`, `sub_code = 0x0016b7b7`), `PC = 0x6fc9c0ac` (`__ptr_glue`), `LR = 0x6fbd869c` (`TCopy::CheckBeingCopied`), `CTR = 0x6fbd6450` (`TCopyBehavior::ClassData`), `r3 = 0x00000420`, `r12 = 0xFFFFFFFF`.
* **Binary & Mapping:** `Finder` PEF (`0x1064600`, `sec[0]` @ `0x106a020`), mapped at PEF `0x6fb1e000` → code base **`0x6fb23a20`**.
* **Lifecycle Root Cause:** `TCopyBehavior::CheckBeingCopied(TIcon*)` (`code+0xb2df8`) is the sole direct caller of `TCopy::CheckBeingCopied(TIcon*)` (`code+0xb4c54`). `TCopy::~TCopy()` (`code+0xb4b20..0xb4c2c`) neither zeroes `this->field_0x28` (`40(r30)`) nor clears `TCopyBehavior::fCopy` (`20(r3)`) before `operator delete` (`0xb4c10`), causing stale `0x00000420` to pass `cmplwi r0, 0` and dereference LowMem garbage (`r12 = 0xFFFFFFFF`).
* **Promoted Defensive Patch (`copland_b2s_256mb_ram256_tm_qd_copyfix.img`):** Disk offset **`0x0111ec80`** (`Finder` `code+0xb4c60`, 16 bytes):
  * Original: `80030028 28000000 4182001c 80630028` (`lwz r0,40(r3); cmplwi r0,0; beq 0xb4c84; lwz r3,40(r3)`)
  * Patched:  `80630028 54600017 4081001c 60000000` (`lwz r3,40(r3); rlwinm. r0,r3,0,0,11; ble 0xb4c84; nop`) — rejects `NULL`, all LowMem (`< 0x00100000`, including stale `0x00000420`), and all `>= 0x80000000` (`0xFFFFFFFF`/kernel) pointers in one branch.
* **Verification:** `STRESS-03` passed all 3 steps (`Create_5_Folders_CmdN`, `Duplicate_SystemLogFile_x4`, `SelectAll_GetInfo_Burst`) with **`SURVIVED` (`0` faults)**.

---

### Failure F-03: 16 MB Sub-Floor Sad Picasso Mac Permanent-Pool Exhaustion (`STRESS-04B`) — **ISOLATED**

* **Packet / Code:** `0xFB01` `SAD_MAC_HALT` (`00_16mb_after_boot.png`): `FATAL Error: Memory allocation failed (4194336) permanent pool` (`0x00400020` = `4 MB + 32 B`).
* **Root Cause:** Patched `4 × 1 MB` static `MemAllocatorGlobals` BSS (`0x029d8600`) exceeds remaining contiguous `permanent pool` at `16 MB`. Confirmed operational RAM range of patched image: **`32 MB` – `256 MB`**.

---

### Failure F-04: Window Manager Invalid `WindowRef` Conversion Assert (`STRESS-08` & `STRESS-09`) — **NEW (OPEN)**

* **Severity:** High — Halts execution into LLNub (`0x0451` `DebugAssert`) across two independent desktop/Finder workflows.
* **Triggers:**
  1. **`STRESS-08` (`t = 59.37s`):** Double-clicking `PDDMaker GX` desktop printer followed by double-clicking `Copland HD` / launching `GXSlidemaster`.
  2. **`STRESS-09` (`t = 80.99s`):** Creating folders & aliases (`Cmd+M`, `SURVIVED`), running Live Find (`Cmd+F`, `SURVIVED`), then closing the front window (`Cmd+W`), moving `z2 alias` to Trash (`Cmd+Delete`), and invoking `Outer Banks -> Empty Trash`.
* **Exact LLNub Packet & Debug Code:**
  * **Packet Type:** `0x0451` (`PrintfMsg` / `DebugAssert`), `seq = 5`
  * **Verbatim Debug Message:** `Asked to convert an invalid WindowRef`
* **Binary Forensics (Active Golden Image):**
  * **Enclosing PEF Container:** Copland Window Manager (`Joy!peff` at disk offset **`0x039fa600`**).
  * **Exact Assert String Location:** Disk offset **`0x03a26bb0`**, adjacent to `!= (WindowRef) -1`, `:Source:WindowReference.c`, `thePort != 0`, and `exception_DoesPortBelongToWindow_thePort`.
* **Weak-Point Analysis:** Rapid window close/teardown transitions (closing a desktop printer/Finder/Find window while an adjacent desktop/Trash event is still dispatching) pass a stale or sentinel `WindowRef` (`0` or `(WindowRef)-1`) into `WindowReference.c`'s `WindowRef`-to-internal-window conversion routine, tripping a debug assert.
* **Next Step:** Disassemble Window Manager PEF `0x039fa600` around references to `0x03a26bb0` (`:Source:WindowReference.c`) to verify whether the conversion routine already returns a safe `NULL`/error after the assert (like F-01 and `TimeManager.c:323`).
