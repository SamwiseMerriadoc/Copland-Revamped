# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-4 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB4-REPORT`  
**Date:** 2026-12-06 (failure found and cleared 2026-12-04; report written at the B3 image promotion)  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige G3 (`pmg3dt`, Open Firmware `2.0f1`) under DingusPPC. Native reference: System 7.5.5 on the emulated Power Mac 7500 (PowerPC).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime).  
**Status:** **FAILURE FBB-4 DISSECTED & CLEARED (`VERIFIED`); IN THE PROMOTED B3 IMAGES OF 2026-12-06.** HyperCard 2.3 starts without the `_LayerDispatch` Mixed Mode fatal. (Its next failure, missing menus, was FBB-5, also cleared.)

**Failure-series note:** FBB-4 belongs to the FBB sub-series of the Beta F-Series. The owner gave the number and chose the fix ("R1 front end") on 2026-12-04.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, run `20261204_094143`, scratch `hcm2`).** After the trap-table mirror work removed HyperCard's earlier `'WILD'` crash, HyperCard 2.3 stopped with `Mixed Mode fatal error: bad calling convention, E->N`, then the `SysError (-2526)` loop. HyperCard never showed a window.

**Root cause (`VERIFIED`).** HyperCard calls `_LayerDispatch` (`0xA829`) selectors 3 and 6 at start-up. In D11E4's trap table those selectors are **placeholder records** (procInfo `0x00000006`, library 1, entry 0). D11E4 never implemented them: `Windows` exports `GetCurLayer`, `SetCurLayer` and `SwapCurLayer` only as `DebugAssert(false)` stubs. Calling a placeholder record ends the Blue Box.

**Fix (owner decision 2026-12-04: "R1 front end").** The `68kExceptionVectors` library replaces the `_A829` toolbox entry with a 15-word 68K front end. Selector 3 goes to native glue for `GetCurLayer` (Copland's `GetContextPrimaryLayer()`), selector 6 to glue for `GetSubWindows` (`GetLayerWindowList(layer)`), and every other selector to D11E4's own descriptor (selector 2, `IsLayer`, is unchanged).

**Result (`VERIFIED`, run `20261204_110904`).** HyperCard launches twice with no Mixed Mode fatal and no `SysError (-2526)`, and reaches its own start-up.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 `$A829` is `_LayerDispatch` (`VERIFIED`)

- D11E4's TrapTable has 19 selector records for `_A829` (−8…−1, 0–7, 10, 11, 13, 21). Only selector 2 is wired: procInfo `0xD0`, library index `0x53`, slot `0x35`.
- The 68K DIL name table (IntermediateLibsBundle data fork `+0x80`) gives `0x53` = `WindowsDIL`, whose relocations map slot `0x35` to the import `IsLayer` (from `Windows`).
- Every other `_A829` selector is a placeholder: procInfo `0x00000006`, library 1 (SelfDIL), entry 0.

### 2.2 What HyperCard calls (`VERIFIED`, HyperCard 2.3 PEF `861e2f59…`, Ghidra)

- Selectors 3, 6 and 2 go through the same glue (`lwz r3,0xEA4(0)`, `CallUniversalProc`, selector in `D0`). procInfos: selector 3 = `0xF8` (no parameter, 4-byte result); selector 6 = `0x3F8` (one 4-byte parameter, 4-byte result); selector 2 = `0x3D8`.
- At start-up HyperCard sets `hasLayers = NGetTrapAddress($A829) != NGetTrapAddress($A89F)` and, if true, stores the result of selector 3. A helper returns selector 6 of that value when `hasLayers`, otherwise the low-memory `WindowList` (`$9D6`). All 12 callers walk the result as a window list through `nextWindow` (`+0x90`).
- So selector 3 = `GetCurLayer` and selector 6 = `GetSubWindows(layer)` (`STRONGLY SUPPORTED`: call shapes and usage; no 7.5.5 symbol evidence in hand). The selector-3 placeholder is the fatal (`STRONGLY SUPPORTED`: HyperCard's first `_A829` call).

### 2.3 D11E4 never implemented them (`VERIFIED`, `Windows`, Ghidra)

- `GetCurLayer`, `SetCurLayer`, `SwapCurLayer` are `DebugAssert(false)` stubs (`ContextGlobals.c` lines `0x314`, `0x306`, `0x30d`) that return 0. Routing the selectors to them would halt in the nub.
- `IsLayer` is real (it walks `gFirstLayer`). Copland's own layer model offers `GetContextPrimaryLayer()` and `GetLayerWindowList(layer)`.

### 2.4 Systemic (`VERIFIED`, TrapTable data scan)

242 placeholder records in 31 traps, including `_A829` (18), `_A854` (29+), `_A88F` (30+), `_ABFC` (26), `_A822`, `_A825`, `_A800`, `_AADD` (7) and single-record traps `_A091`, `_A092`, `_A09D`, `_A0B8`, `_AAFA`, `_AAFB`, `_AB9B`, `_ABC3`, `_ABF7`. Any 68K call that reaches one takes down the Blue Box. Each is fixed only where a program's call is evidenced (FBB-1…FBB-4).

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/blue_box_68k_exception_vectors.c`**, block "FBB-4" (about lines 1063–1178), `InstallLayerDispatchFrontEnd()`, run at Blue Box start-up before the trap-table mirror copies:
  - replaces the `_A829` toolbox entry, only if it is still D11E4's MixedMode RD, with a 68K front end: `cmpi.w #3,d0; beq …; cmpi.w #6,d0; beq …; jmp <D11E4 RD>`;
  - selector 3 → RD for `BlueBox68K_GetCurLayer` (procInfo `0x30`); selector 6 → RD for `BlueBox68K_GetSubWindows` (procInfo `0xF0`);
  - the glue finds `Windows` through CFM at call time; `GetSubWindows` returns nil unless the argument is a Windows layer (`'JEC '` at `+0x40`), because `GetLayerWindowList` asserts on anything else.
- **Built into** `config/pef/canonical/68kExceptionVectors.pef` (`520d0b5e…`, promoted 2026-12-06).

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261204_110904` | `pm7500`, scratch `c8`, library `394b1bb1…` | two HyperCard launches | no Mixed Mode fatal, no `SysError (-2526)`; `cmp_hc_a01_launch.png` shows HyperCard's start-up; one debug assert `TrapAddress.c:649` from `NGetTrapAddress($A829)` | **PASS** |
| `20261205_004709` (A-01) | `pm7500`, scratch `c27` (with FBB-5) | full regression | all seven programs complete, no task exception (ledger, regression on `c27`) | **PASS** |
| `20261206_100915` (A-01) | `pm7500`, staged `s38bss` | HyperCard launch/quit | 18 steps, 0 task halts, baseline-equal | **PASS** |
| `20261206_110345` (A-01) | `pmg3dt`, staged `g38bss` | HyperCard launch/quit | 18 steps, 0 task halts | **PASS** |
| `20261206_121521`, `20261206_121714` (CST) | promoted candidates `s39` / `g39` | full CST | `SUITE END pass=13 fail=0`, 0 unexpected | **PASS** |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: HyperCard section ("Status: FBB-4 …"). History: Stage 35. Progress: `current-status.md`, `development-log.md` (2026-12-06). Index: `documentation/README.md`.
- Previous: [FBB-3 Deep Dive](Copland_B3_Failure_FBB3_Deep_Dive.md). Next: [FBB-5 Deep Dive](Copland_B3_Failure_FBB5_Deep_Dive.md) (HyperCard has no menus).
- Kept for later (owner): the other placeholder records, fixed only when a program's call is evidenced.
