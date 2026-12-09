# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-9 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB9-REPORT`  
**Date:** 2026-12-07  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC. Native reference: System 7.5.5 (TattleTech 2.84 quits normally).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime). Evidence images: scratch `c28_programs.img` … `c32_programs.img`, `p58_programs.img`.  
**Status:** **FAILURE FBB-9 CLEARED (owner finalized 2026-12-09, on the FBB-8 change of 2026-12-07); cause `STRONGLY SUPPORTED`, not `VERIFIED`.** TattleTech A-04 ×15 on `p58`: 0 exception exits and 0 task halts. **30-run confirmation (2026-12-08, B4):** A-04 ×30 on the B4 image `3ac82237…`: 0 exits, 0 halts; P(0 in 30) ≈ 1.5%, below the 5% threshold. Owner finalized CLEARED 2026-12-09 (`B4_FBB9_DECISION_MEMO.md`).

**Failure-series note:** FBB-9 belongs to the FBB sub-series of the Beta F-Series. The owner gave it a new number on 2026-12-07. It separates TattleTech's 68K exception at quit from FBB-6, whose fix (a clean "unexpectedly quit" exit instead of a Finder crash) stays as it is. She declared it provisionally fixed on the evidence in §4, then finalized it CLEARED on 2026-12-09 after the 30-run confirmation.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, [FBB-6 Deep Dive](Copland_B3_Failure_FBB6_Deep_Dive.md) §4).**

- TattleTech 2.84 sometimes takes a 68K exception when it quits. It is mostly a bus error (emulator PC `0x68066350`, `0x6806D700`, `0x6806624C`, `0x6806626C`), once an address error.
- It happened in **18 of 138** TattleTech runs on `c28`–`c32` (5 of 40 on `c32`).
- At the bus error, A5 was sometimes wrong (CurrentA5 + 1 or CurrentA5 − 2).
- Since FBB-6, these exits end with the Finder's "unexpectedly quit" alert. On 7.5.5 the program quits normally.
- FBB-6 left the cause `UNKNOWN`, and the owner deferred its dissection on 2026-12-05.

**Cause (`STRONGLY SUPPORTED`).** TattleTech installs 68K VBL tasks. D11E4's `Retrace` `ContextWrapper` runs them on the cooperative interrupt task, but saves and restores only D0–D3, A0–A3 and A6 (mask `0x4F0F`, [FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md) §2.1). A VBL task that changes A5, A7 or the PC returns them changed to the interrupted program. That fits the A5 that moved at the bus errors.

- What is not established: no run captured a VBL task changing A5 right before a TattleTech exception.

**Fix.** None of its own. The FBB-8 change (all 17 emulator registers saved in `SoundBundle` and `Retrace`) is applied.

**Result (`VERIFIED` for the runs; `STRONGLY SUPPORTED` as a fix).**

- 15 of 15 TattleTech runs on `p58` quit cleanly: no exception exit, no task halt.
- At the earlier rate (18/138), 15 clean runs would happen by chance about 13% of the time. That is why the owner made the clearance provisional.
- **30-run confirmation (2026-12-08, B4).** 30 of 30 TattleTech runs on the B4 programs image `3ac82237…` (derived from the promoted `pm7500` golden) quit cleanly: 0 exits, 0 halts, no "unexpectedly quit" alerts. At the earlier rate, P(0 exits in 30) = 0.0151 (1.5%) — below the 5% threshold. The owner finalized it CLEARED on 2026-12-09 (`B4_FBB9_DECISION_MEMO.md`).

## 2. Diagnostic Investigation & Reverse Engineering Findings

- **TattleTech installs VBL tasks (`VERIFIED`, 68K code scan for `_VInstall`, 2026-12-07).** Lemmings does too. Among the other programs, the scan found `_VInstall` only in some ClarisWorks Assistants (Address List, Home Finance, Registrar), which the regressions do not run.
- **The wrapper loses A5 and A7 (`VERIFIED`, disassembly).** See FBB-8 §2.1.
- **A5 at the exception (`VERIFIED`, FBB-6 §2 and §4).** It was odd (`0x041DC393` with CurrentA5 `0x041DC392`) in 8 of the 18 exits. In other exits A5 was valid (A5 = CurrentA5) or CurrentA5 − 2. So the exception does not depend only on A5, but a wrong register set at resume covers all three patterns (`HYPOTHESIS` for the valid-A5 exits).
- **Ruled out earlier (FBB-6):** the crash itself (now a clean exit); the R1 exit path's handling of an odd A5.

## 3. Code, Shim, or Patch Changes

None specific to FBB-9. The change is FBB-8's `install_interrupt_wrappers_full_context` in `tools/image-analysis/b2s_golden_patcher.py` ([FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md) §3).

## 4. Verification Matrix

| Runs | Image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| 138 runs, `c28`–`c32` (FBB-6 §4) | before FBB-8 | TattleTech launch/quit | 18 exception exits | baseline |
| `20261207_075127`, `075510`, `075853`, `080236`, `080620`, `081003`, `081346`, `081729`, `082113`, `082459`, `082842`, `083225`, `083609`, `083952`, `084338` (A-04 ×15) | `p58` | TattleTech launch/quit, exception-exit trace (scratch `tt_batch.sh`) | 0 exits, 0 task halts; debug asserts only | **PASS** ×15 |
| `20261207_084749` (A-01) | `p58` | TattleTech within all seven programs | 0 task halts; `DragHandler.c:885` at quit, as on earlier images | **PASS** |
| CST batch | staged `pm7500`, `pmg3dt`, `pm7100` | full CST | `20261207_093753`, `093943`, `094132` ([FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md) §4.1) | **PASS** ×3 |
| `20261208_171039`, `171423`, `171806` + chain `20261208_210426`–`224249` (A-04 ×30) | B4 `b4_pm7500_programs.img` (`3ac82237…`, derived from the promoted `pm7500` golden) | TattleTech launch/quit | 0 exits, 0 halts, no "unexpectedly quit" alerts; known NUB debug asserts only | **PASS** ×30 |

Probability note: with a per-run exit rate of 18/138 ≈ 0.13, P(0 exits in 15) ≈ (1 − 0.13)^15 ≈ 0.13. The 2026-12-08 30-run series gives P(0 exits in 30) = 0.0151 (1.5%), below the 5% threshold — the "make it final" figure of §5 has been reached; the owner finalized it CLEARED on 2026-12-09.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: TattleTech section (FBB-9, CLEARED 2026-12-09). History: Stage 37 (provisional), Stage 42 (finalization). Progress: `current-status.md`, `development-log.md` (2026-12-07). Index: `documentation/README.md`. `CHANGELOG.md`.
- **To make it final:** about 30 more TattleTech runs on the promoted image (≈2 hours) would bring the chance figure to about 2%. Alternatively, a trace of A5 across VBL calls before an exit would prove the mechanism. Either is for the owner to schedule. **Done (2026-12-08):** the 30-run path executed on the B4 image (`3ac82237…`): 30/30 CLEAN, P ≈ 1.5%. The trace alternative remains unrun. Finality: the owner finalized CLEARED on 2026-12-09 (memo).
- **Open (FBB-6 §5):** what `0x01DFBFE0` is (the A5 in MixedMode's current context inside the R1 exception path) — `UNKNOWN`.
