# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-1 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB1-REPORT`  
**Date:** 2026-12-06 (failure found 2026-12-01, cleared 2026-12-02; report written at the B3 image promotion)  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige G3 (`pmg3dt`, Open Firmware `2.0f1`) under DingusPPC. Native references: DingusPPC Power Mac 7500 running System 7.5.5 (PowerPC) and QEMU Quadra 800 running System 7.5.5 (68040).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime).  
**Status:** **FAILURE FBB-1 DISSECTED & CLEARED (`VERIFIED`); IN THE PROMOTED B3 IMAGES OF 2026-12-06.** TattleTech 2.84 no longer stops with the `_Pack7` Mixed Mode fatal, and the new `Dec2Str` results match both 7.5.5 references exactly.

**Failure-series note:** FBB-1 is the first number of the **FBB sub-series** of the Beta F-Series (failures in the 68K runtime found by the System 7.5.5 comparison; owner decision 2026-12-02). It was comparison defect D1 until the owner numbered it.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, comparison runs A-01 and A-04, 2026-12-01).** TattleTech 2.84 hangs after its splash screen. The nub log shows:

```text
Mixed Mode fatal error: selector not found in RD, E->N. RD @ 0x6F6E63E0, attempted selector = 0x3, trap-table vector = 0xA9EE
SysError (-2526) not yet implemented          (x 3,727)
```

On System 7.5.5 the same program shows its General Hardware page.

**Root cause (`VERIFIED`).** Copland's routine descriptor for the 68K trap `_Pack7` (`0xA9EE`, the Binary-Decimal Conversion Package) describes only selectors 0 and 1 (`NumToString`, `StringToNum`). Selectors 2–4 (`PStr2Dec`, `Dec2Str`, `CStr2Dec`) have no record. A 68K call to any of them ends the whole Blue Box: Mixed Mode raises a fatal error, then `SysError (-2526)` loops forever.

**Fix (owner decision 2026-12-02, option A).** The project's `68kExceptionVectors` library (R1) points `_Pack7` at a 68K stub when the Blue Box starts. Selectors 0–1 go to D11E4's own descriptor; selectors 2–4 go to a new descriptor of C99 routines built on `MathLib`'s `str2dec`/`dec2str`.

**Result (`VERIFIED`).** The fatal is gone; TattleTech runs on, and was then stopped by FBB-2 (a separate gap). After FBB-2, TattleTech shows its General Hardware page. LaunchProbe's `Dec2Str` cases give the same strings as both 7.5.5 references.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 The descriptor (`VERIFIED`, 2026-12-02)

- The `_Pack7` descriptor template is in `68kEnvironment:TrapTable` (data fork SHA-256 `90993e6e…`), data offset `+0xD3A0`: `AAFE 07 00`, `selectorInfo 0x8E`, `routineCount 1` (that is, two routines).
- Its records are `ISA PowerPC, flags 0x2C, procDescriptor 002D:0000` and `002D:0001`, for selectors 0 and 1. Bundle library `0x2D` is the Pack7 mini-PEF inside `68kEnvironment:IntermediateLibsBundle` (`02cf8f3b…`, bundle offset `0xC900`).
- The mini-PEF imports only `NumberFormatting: NumToString_TrapTableGlue, StringToNum_TrapTableGlue`, and its `ProcPtrData` holds just those two glue pointers.
- No record exists for selectors 2–4. `MathLib` exports `dec2str`, `str2dec` and `num2dec`, which do the actual conversions.

### 2.2 Why the program stops (`VERIFIED`)

The fatal message names the selector (`0x3` = `Dec2Str`) and the trap vector (`0xA9EE`). Mixed Mode's 68K-to-native path searches the descriptor for the selector, finds no record and raises its fatal error. After that the Blue Box only repeats `SysError (-2526) not yet implemented`, so the program never returns.

### 2.3 What 7.5.5 returns (`VERIFIED`, LaunchProbe 1.7/1.8)

- `Dec2Str` takes its `decform` by address. Passed that way, both 7.5.5 references agree on every test case (runs `20261202_134455` PPC and `20261202_134931` 68K): float 10 of 3.14159 gives `" 3.141590000e+0"`, fixed 5 gives `"3.14159"`, and so on for the five cases.
- These strings became the acceptance test for the new routines.

### 2.4 Ruled out

- A missing `MathLib` or `NumberFormatting` library: `DISPROVEN`. Both libraries are present and export the needed routines; only the descriptor lacks the selectors.

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/blue_box_68k_exception_vectors.c`**, block "FBB-1" (about lines 177–388), `InstallPack7DecimalSelectors()`, called from the library's CFM init:
  - replaces toolbox entry `0x1EE` (`_Pack7`) with a 68K stub that dispatches on the selector word: 0–1 jump to D11E4's original descriptor, 2–4 to a new routine descriptor;
  - the new routines implement `PStr2Dec`, `Dec2Str` and `CStr2Dec` in C99 over `MathLib`'s `str2dec`/`dec2str`, passing `decform` by address as 7.5.5 does.
- **Built into** `config/pef/canonical/68kExceptionVectors.pef` (`520d0b5e…`, promoted 2026-12-06), installed by `tools/image-analysis/b2s_golden_patcher.py --blue-box-68k-vectors`.
- Apple's files are not changed by this fix.

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261202_114232` (A-01), `20261202_114553` (A-04) | `pm7500`, staged FBB-1 image (`40ed1563…`, library `1c0dad2b…`) | `_Pack7` selector-3 fatal | No `selector not found … 0xA9EE` message; TattleTech stops later at FBB-2 | **PASS** |
| `20261202_131910` | `pm7500`, combined staged image `2ef21238…` (FBB-1 + FBB-2) | TattleTech start-up | General Hardware page shown | **PASS** |
| `20261202_141643` | `pm7500`, LaunchProbe 1.8 | `Dec2Str` values | All five strings equal both 7.5.5 references | **PASS** |
| `20261206_100915` (A-01) | `pm7500`, staged `s38bss` (= promoted `af44b020…` except one Dialogs word) | TattleTech launch/quit | 12 steps, 0 task halts, same as baseline | **PASS** |
| `20261206_110345` (A-01) | `pmg3dt`, staged `g38bss` (= promoted `aa14d268…` except one Dialogs word) | TattleTech launch/quit | 12 steps, 0 task halts | **PASS** |
| `20261206_121521`, `20261206_121714` (CST) | promoted candidates `s39` / `g39` | full CST-01…15 | `SUITE END pass=13 fail=0`, 0 unexpected | **PASS** |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: "B3 Native Comparison A-01..A-10", row **FBB-1**. History: Stage 35. Progress: `current-status.md`, `development-log.md` (2026-12-06). Index: `documentation/README.md`.
- **Next failure:** FBB-2 (`_SoundDispatch` `MACEVersion`), found as soon as FBB-1 was fixed. See [FBB-2 Deep Dive](Copland_B3_Failure_FBB2_Deep_Dive.md).
- **Systemic note:** D11E4's trap table has many incomplete descriptors (242 placeholder records in 31 traps, counted during FBB-4). They are fixed only where a program's call is evidenced.
