# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-3 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB3-REPORT`  
**Date:** 2026-12-06 (failure found and cleared 2026-12-03; report written at the B3 image promotion)  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige G3 (`pmg3dt`, Open Firmware `2.0f1`) under DingusPPC. Native reference: QEMU Quadra 800 running System 7.5.5 (68040).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime).  
**Status:** **FAILURE FBB-3 DISSECTED & CLEARED (`VERIFIED`); IN THE PROMOTED B3 IMAGES OF 2026-12-06.** MacDraw Pro 1.5 shows scale `100` and 1-inch grid lines, as on 7.5.5.

**Failure-series note:** FBB-3 belongs to the FBB sub-series of the Beta F-Series. The owner gave the number on 2026-12-03.

---

## 1. Executive Summary

**Symptoms (`VERIFIED`, step-driven MacDraw runs, 2026-12-03, e.g. `20261203_181420`).** MacDraw Pro 1.5 shows a wrong drawing scale (`-0.0` or `?` instead of `100`) and grid lines every ~50 px instead of 72 px. A second launch sometimes opened a blank window that ignored Cmd-Q. There is no nub message.

**Root cause (`VERIFIED`).** D11E4's toolbox trap table describes the four 68K FixMath traps that take or return an `Extended` (`_Fix2X` `A843`, `_X2Fix` `A844`, `_Frac2X` `A845`, `_X2Frac` `A846`) wrongly. It routes them straight to native, `double`-based `FixMath` routines with Mixed Mode procInfos (`0xC0`, `0x30`) that cannot express a floating-point argument or result. So `X2Fix`/`X2Frac` convert whatever happens to be in `f1`, `Fix2X`/`Frac2X` never write the 68K result, and every call leaves 4 bytes on the 68K stack.

**Fix (owner decision 2026-12-03: R1 library glue).** The `68kExceptionVectors` library puts a 68K stub in each of the four trap-table entries. Each stub reaches a native C99 routine through a routine descriptor with a correct procInfo. The conversions are exact integer C99 and follow D11E4 FixMath's rounding.

**Result (`VERIFIED`, run `20261203_190340`).** Native `X2Fix` is no longer reached. Both launches show scale `100` and 72 px grid lines, quit with Cmd-Q, and no blank second-launch window appears.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 The lead: two application globals (`VERIFIED`)

- MacDraw's globals `A5−2712` / `A5−2708` were compared at the same point (MacDraw's `ExitToShell` patch). A fresh launch held `00000000` (run `20261203_180741`); an in-session second launch held `80000000` (run `20261203_175345`).
- MacDraw `CODE 89 +0x89C` sets both from `_X2Fix` of the extended constant 0.5 (`3FFE 8000000000000000` at `CODE 89 +0x1730`); `CODE 180 +0x164` compares them with `0x10000`.
- Native `X2Fix` (`FixMath` `dd0817fa…`, code `+0x350`) takes a `double` and returns `0x80000000` only for a negative overflow or a NaN. So the trap was not converting 0.5.

### 2.2 The descriptors (`VERIFIED`)

`68kEnvironment:TrapTable` (data, `90993e6e…`) holds a 32-byte `RoutineDescriptor` plus the trap word per entry. Calibrated against `_GetResource` (`0x2F0`), `_EventAvail` (`0x390`) and `_Random` (`0x20`), all correct:

| Trap | Data offset | procInfo | Native target | 68K signature |
| --- | --- | --- | --- | --- |
| `_Fix2X` `A843` | `0x8CC8` | `0xC0` (one 4-byte parameter, no result) | `Fix2X(Fixed)` → `double` in `f1` | result address pushed first, then `Fixed` |
| `_X2Fix` `A844` | `0x8CE8` | `0x30` (4-byte result, no parameter) | `X2Fix(double f1)` | `Fixed` result space, then a pointer to an 80-bit extended |
| `_Frac2X` `A845` | `0x8D08` | `0xC0` | `Frac2X(Fract)` → `double` | as `_Fix2X` |
| `_X2Frac` `A846` | `0x8D28` | `0x30` | `X2Frac(double f1)` | as `_X2Fix` |

They reach native `FixMath` through `IntermediateLibsBundle:FixMathDIL` (data offset `0x6800`, an 18-entry `ProcPtrData` table). `_FP68K`/`_Elems68K` (`A9EB`/`A9EC`) are 68K code and are not affected.

### 2.3 Runtime trace (`VERIFIED`, run `20261203_181420`, DingusPPC `COPLAND_FNTRACE`)

- Five `X2Fix` calls per MacDraw launch, all from the generic 68K→native dispatcher (`lr 6EE1AC24`).
- `f1` on entry held leftover data (`FFFFFFFF6F3AD800`, `000000000850616C`, `0`, `FFFFFFFF61006000`). Results were `80000000, 0, 0, 0, 80000000` in both launches; 0.5 should give `00008000`.
- Visible effect: the 68K reference (run `20261201_181726`, `mdp_a01_document`) shows scale `100` and 72 px grid lines; Copland showed `-0.0` or `?` and ~50 px.
- The blank second-launch window is intermittent. That it follows from these garbage values is `STRONGLY SUPPORTED`: it did not appear in the verification run or in the A-01 runs after the fix.

### 2.4 A rejected first build (`STRONGLY SUPPORTED` cause)

Putting the `_X2Fix`/`_X2Frac` descriptors directly into the trap table made MacDraw quit with "error of type 1" before the glue was entered (runs `20261203_184321`, `_185303`, `_185940`); the stubs-only variant was fine (`20261203_185550`). The trap dispatcher expects D11E4's library/entry-index form (flags `0x2C`) in the table itself, so the library always installs 68K stubs.

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/blue_box_68k_exception_vectors.c`**, block "FBB-3" (about lines 439–631), `InstallFixMathExtendedTraps()`:
  - `_X2Fix` / `_X2Frac`: stub `jmp <descriptor>`, procInfo `0xF0`;
  - `_Fix2X` / `_Frac2X`: the stub copies the result address and argument, calls a Pascal procedure (procInfo `0x3C0`) and pops only the argument, as the 68K caller expects (MacDraw `CODE 1 +0x24F0 ADDQ.L #4,SP`);
  - conversions in exact integer C99 (the library is built soft-float): floor(v·2^n + 0.5), saturating, `0x80000000` for NaN, matching D11E4 FixMath.
- **Host test:** against the x86 80-bit `long double`, 10,000,064 cases, 0 mismatches.
- **Built into** `config/pef/canonical/68kExceptionVectors.pef` (`520d0b5e…`, promoted 2026-12-06).

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261203_190340` | `pm7500`, scratch, then staged `5edc01ec…` | two MacDraw launches | 0 native `X2Fix` calls; scale `100`, 72 px grid; Cmd-Q quits | **PASS** |
| `20261203_190830` (A-01) | `pm7500`, programs image `c1f0cdda…` | full regression | no FixMath-related change elsewhere (MacDraw scenario drift was harness pointer drift, fixed in `machines.py`) | **PASS** |
| `20261206_100915` (A-01) | `pm7500`, staged `s38bss` | MacDraw launch/quit | 33 steps, 0 task halts, baseline-equal | **PASS** |
| `20261206_110345` (A-01) | `pmg3dt`, staged `g38bss` | MacDraw launch/quit | 33 steps, 0 task halts | **PASS** |
| `20261206_120234` (A-03) | `pm7500`, `s38ts` | MacDraw save and reopen | "MDP Roundtrip" reopened by typed name, drawing intact | **PASS** |
| `20261206_121521`, `20261206_121714` (CST) | promoted candidates `s39` / `g39` | full CST | `SUITE END pass=13 fail=0`, 0 unexpected | **PASS** |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: MacDraw section and row **FBB-3**. History: Stage 35. Progress: `current-status.md`, `development-log.md` (2026-12-06). Index: `documentation/README.md`.
- Previous: [FBB-2 Deep Dive](Copland_B3_Failure_FBB2_Deep_Dive.md). Next: [FBB-4 Deep Dive](Copland_B3_Failure_FBB4_Deep_Dive.md) (HyperCard `_LayerDispatch`).
- Open, unnumbered: why the guest cursor did not follow the vertical motion during the MacDraw drag (`UNKNOWN`; harness side).
