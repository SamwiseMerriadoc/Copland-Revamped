# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-8 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB8-REPORT`  
**Date:** 2026-12-07  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC; checked by the full CST on `pm7500`, Beige G3 (`pmg3dt`, Open Firmware `2.0f1`) and Power Mac 7100/80 (`pm7100`). Native reference: System 7.5.5 on the emulated Power Mac 7500 and on the 68K reference machine (QEMU `q800`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime). Evidence images are scratch builds of the comparison image with the test programs installed (`build/compare/scratch/p50_programs.img` … `p58_programs.img`).  
**Status:** **FAILURE FBB-8 DISSECTED & CLEARED (`VERIFIED` on scratch image `p58`); IN THE PROMOTED B3 IMAGES OF 2026-12-07** (full CST PASS on all current builds, §4.1). Lemmings 1.5.2 plays Level 1 and quits with Command-Q. FBB-9 (TattleTech's exception at quit) is cleared by the same change — finalized CLEARED by the owner 2026-12-09 on the 30-run confirmation ([FBB-9 Deep Dive](Copland_B3_Failure_FBB9_Deep_Dive.md)).

**Failure-series note:** FBB-8 belongs to the FBB sub-series of the Beta F-Series (68K-runtime failures found by the System 7.5.5 comparison). The owner gave the number on 2026-12-07 and chose the fix (Option A, the full-register mask). Her earlier choice, a `KernelCore` change (option 1), was shown not to work (§2.4).

---

## 1. Executive Summary

**Symptom (`VERIFIED`, runs `20261207_035139` … `20261207_044041`, scratch `p50`).** About 10 s after the Level 1 click, Lemmings 1.5.2 "unexpectedly quit" with "an error of type 3". On System 7.5.5 the level plays.

**Root cause (`VERIFIED`).**

- D11E4 runs a 68K program's sound callbacks and VBL tasks on the Processes **cooperative interrupt task** ('Intr', kernel process 4). That task uses the program's own emulator context while the program's task is held.
- Two wrappers save and restore only part of the 68K state around each call: `SoundBundle` `SoundCooperativeTaskWrapper` and `Retrace` `ContextWrapper`. Both pass mask `0x4F0F` to `GetEmulatorRegisterMultiple` and `SetEmulatorRegisterMultiple`. That mask covers D0–D3, A0–A3 and A6, but not D4–D7, A4, A5, A7 or the PC.
- Lemmings, waiting in a `_TickCount` delay loop, then resumes with the interrupt task's PC (`0x014BBC86`, on that task's stack) and hits an illegal instruction.
- Our F-24 R1 handler ends it with the "error of type 3" alert.

**Fix (owner Option A, 2026-12-07).** Four instruction words: in both wrappers, `li r3,0x4F0F` becomes `li r3,-1`, so all 17 emulator registers are saved and restored. Golden patcher `install_interrupt_wrappers_full_context`.

**Result (`VERIFIED`, run `20261207_074244`, scratch `p58`).**

- Level 1 plays: the timer counts down from 4-26 to 3-54, and the lemmings walk.
- Command-Q returns to the Finder with no alert and no task exception.
- The sound handler ran 6,356 times; failing runs reached only 110–173 calls.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Where the sound and VBL work runs (`VERIFIED`, binaries and traces)

| Fragment | SHA-256 (D11E4 original) | Function / code offset |
| --- | --- | --- |
| `System Libraries:SoundBundle` | `2b1fc13e696016349d1dfd9a7eda4fc1cb35e90db11cb295e8d566e4fdf2e321` | `SoundCooperativeTaskWrapper` `+0xE990`; mask loads `+0xE9CC`, `+0xE9EC` |
| `System Libraries:Retrace` | `40553330409a5abf527fd30fab27eddbe680a37f280d6c5419c24a07bd4e7e37` | `ContextWrapper`; mask loads `+0xC0C`, `+0xC3C` (file offset = code offset + `0x80`) |
| `System Libraries:KernelCore` | `8181a099…` | `CheckMemoryException` `+0x26400`; `RunCooperativeInterruptsSync`, `HoldCurrentCooperativeTaskSync`, `UnholdHeldCooperativeTaskSync` |

- **How the sound path is set up.** `SoundBundle` `SetupHardware` registers `SCWrapper` with Processes `RegisterCooperativeInterruptHandler` (type `'snd '`).
- **How a callback runs.** Processes `CooperativeInterruptTask` (kernel process `0x0004`, stack `014BBxxx`) calls `SCWrapper` → `SoundCooperativeTaskWrapper` → `GetEmulatorRegisterMultiple` → `InterruptRoutine` (the program's 68K sound callback). The kernel holds the program's task meanwhile.
- **Hold/unhold pairing is correct.** In run `20261207_063744` (hold trace), every wrapper call is bracketed by a matching hold/unhold pair.
- **Mask `0x4F0F` (`VERIFIED`, disassembly).** Both wrappers load it right before the Get and the Set calls (`38604f0f`). The callback runs on the program's stack (A7 is not moved), and A7 and the PC are not restored afterwards.

### 2.2 The failure chain (`VERIFIED`, runs `20261207_062420` deletion trace, `20261207_063744` hold trace)

1. After the Level 1 click, Lemmings sits in a delay loop calling `_TickCount` (its code at `0x03E4A4DA`).
2. After a sound or VBL call, Lemmings resumes at 68K PC `0x014BBC86`, which is on the 'Intr' task's PowerPC stack (a Mixed Mode return trampoline). It resumes in its own task, with its frame on `035C59xx`. The bad PC is the same in every failing run.
3. The illegal instruction there goes to our F-24 R1 handler, which shows "error of type 3" and tears the process down.
4. The teardown runs `CleanupKernelProcessAreas` (`DeleteArea` on areas `0x3C2xx`) and `DeleteAddressSpace(0x4151)`. That second call only drops one reference: all Blue Box tasks share the address space.
5. The sound callback fires once more and reads the freed Emulator data at `0x03820098`. That fault ('coop' → `TerminateTask`) is **secondary**.

### 2.3 Bisection (`VERIFIED`, scratch images, X-LEMM scenario)

| Build | Change | Run | Result |
| --- | --- | --- | --- |
| `p51`, `p52` | Retrace only: full mask (p51); also VBL 1 KB below the saved A7 (p52) | 2026-12-07 night | FAIL |
| `p54` | SoundBundle only: mask `0x1CF0F` + private 2 KB 68K stack | `20261207_064920` | FAIL (same PC `0x014BBC86`) |
| `p55` | p52 + p54 | `20261207_070742` (+ repeat) | **PASS** ×2 |
| `p56` | p51 + p54 (no VBL stack move) | `20261207_072516` | **PASS** |
| `p57` | p52 + SoundBundle mask `0x1CF0F`, no private stack | `20261207_073347` | **PASS** |
| **`p58`** | **mask only, both wrappers (`li r3,-1`)** | **`20261207_074244`** | **PASS** |

Both wrappers must save the full state. The stack moves are not needed.

### 2.4 Disproven hypotheses

- **Retrace/VBL alone (`DISPROVEN`).** p51/p52 fail. The patched Retrace code was confirmed to run (run `20261207_033919`).
- **Separate address space for the interrupt task (`DISPROVEN`).** Probe runs `20261207_054454` (`p53f`) and `20261207_055613` (`p53g`): 'Intr', the held 'MACS' and every other Blue Box task share address space ID `0x4151`. Both tasks have the same segment register 0 (`2000003A`). This is why the owner's option 1 (a `KernelCore` `CheckMemoryException` retry in the held task's process, prototype `p53`) cannot work.
- **The `0x03820098` fault as the cause (`DISPROVEN`).** It comes after the teardown (§2.2, step 5).

## 3. Code, Shim, or Patch Changes

- **`tools/image-analysis/b2s_golden_patcher.py`**, applied with `--classic-compat`:
  - Constants `WRAPPER_MASK_OLD` (`38604f0f`) and `WRAPPER_MASK_NEW` (`3860ffff`).
  - `SOUNDBUNDLE_SHA256` with `SOUNDBUNDLE_MASK_SITES = (0xE9CC, 0xE9EC)`, and `RETRACE_SHA256` with `RETRACE_MASK_SITES = (0xC0C, 0xC3C)`.
  - `_wrapper_full_context_pef` refuses any input that is not D11E4's original and checks the old word at each site. `soundbundle_full_context_pef` and `retrace_full_context_pef` build on it, and `install_interrupt_wrappers_full_context` applies them. Patch IDs: `FBB-8-SoundCooperativeTaskWrapper-full-context` and `FBB-8-Retrace-ContextWrapper-full-context`.
  - Outputs: `SoundBundle` `e4bea6d5b69a744d216090288e655dd77e6e76e2bc6446474fee43c71a4a6f4b` and `Retrace` `3de0f072c1cfb696af45d2a2379d61ce145dfc985d1d40fb9c1e191a72a65dc1`. These are byte-identical to `p58` (`VERIFIED`).
- **Rationale:** this is the smallest change that makes the wrappers behave as 7.5.5 does: an interrupt-level 68K routine runs and the interrupted program resumes with all its registers. It applies to every 68K program's sound callbacks and VBL tasks. No debug assert is skipped, and nothing changes size.
- **`tests/unit/test_b2s_golden_patcher.py`:** `FBB8InterruptWrapperTests` (words, refusal of unknown input, real-PEF diff limited to the four sites).

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261207_074244` (X-LEMM) | `pm7500`, scratch `p58` | Level 1 + Command-Q | timer 4-26 → 3-54; Finder after quit; zero `0x044d`; asserts only `PPostEvent is obsolete`, `TrapAddress.c:649` | **PASS** |
| `20261207_070742` + repeat | `pm7500`, `p55` | same | same | **PASS** |
| `20261207_084749` (A-01) | `pm7500`, `p58` | all seven programs | 0 task halts; assert types as on `p40`, plus TattleTech's known `DragHandler.c:885` | **PASS** |
| `20261207_075127` … `084338` (A-04 ×15) | `pm7500`, `p58` | TattleTech launch/quit | 0 exception exits, 0 halts (FBB-9) | **PASS** |
| CST batch (§4.1) | staged `pm7500`, `pmg3dt`, `pm7100` | full CST | see §4.1 | **PASS** ×3 |

### 4.1 Full CST on all current builds

The staged images are from `build/staging_2026-12-07/`, built from `copland_b2_outer_banks.img` (`04057473…`) with the promoted build flags:

| Machine | Image | Run | Result |
| --- | --- | --- | --- |
| `pm7500` | `cd70858f…` | `20261207_093753` | **PASS**: CST-01..15, `SUITE END pass=13 fail=0`, 72 halts propagated, 0 unexpected |
| `pmg3dt` | `ba449fb4…` | `20261207_093943` | **PASS**: CST-01..15, 72 propagated, 0 unexpected |
| `pm7100` | `6a74dfa9…` (built from the staged pm7500 image) | `20261207_094132` | **PASS**: CST-01/02 N/A, CST-03..15 PASS (alert check PASS), 72 propagated, 0 unexpected |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: Lemmings section (FBB-8). History: Stage 37. Progress: `current-status.md`, `development-log.md` (2026-12-07). Index: `documentation/README.md`. `CHANGELOG.md` (Unreleased, 2026-12-07).
- Related: [FBB-7 Deep Dive](Copland_B3_Failure_FBB7_Deep_Dive.md) (ResEdit fonts), [FBB-9 Deep Dive](Copland_B3_Failure_FBB9_Deep_Dive.md) (TattleTech quit, cleared 2026-12-09), [F-24 Deep Dive](Copland_B3_Failure_F24_Deep_Dive.md) (R1 handler that reports the exception).
- **Open:** Lemmings' `PPostEvent is obsolete` asserts (thousands per level, `CEEvents.c:486`) are debug output only. Event posting works, as on the earlier images.
- **Kept for later (owner, 2026-12-03):** whether the Blue Box can start only when a 68K program opens.
