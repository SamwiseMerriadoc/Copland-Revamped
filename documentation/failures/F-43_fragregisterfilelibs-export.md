# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-43 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F43-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection. The file is the same on all three current builds, so the fix ships on all of them.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `PrivateInterfaceLib` in the batch-10 goldens is `3b0b080a8c8e36c9…` (272 bytes).  
**Status:** **FAILURE F-43 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a call that System 7.5.5 offers in `PrivateInterfaceLib` was missing there, so programs that register folders of libraries silently did nothing. The call is now offered. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the gap is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program that keeps its parts as shared libraries in folders of its own can register those folders with `FragRegisterFileLibs`. On Copland it finds none of its parts later (errors −2804 and −29846). No error is seen at the registration itself.

**Root cause (`VERIFIED`).** The program looks the call up in `PrivateInterfaceLib`, where System 7.5.5 has it. Copland has the routine, but only in `CodeFragments`. The look-up fails with −2802, and the program skips the registration.

**Fix (`VERIFIED`).** New `goldenpatch` op `privateinterfacelib_fragregisterfilelibs`: `PrivateInterfaceLib` passes the name on to `CodeFragments`, in the same way as its two existing names.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Copland lacks the routine."** `DISPROVEN`: `CodeFragments` exports it and it works. Only the second place to look for it is missing.

### 2.2 The Two Libraries (`VERIFIED`)

`PrivateInterfaceLib` contains no code. Its only section is the loader section, and both of its exports (`LMGetKeyMap`, `IUMagWString`) are re-exports, names that another library provides. System 7.5.5's `PrivateInterfaceLib`, in the ROM, re-exports `FragRegisterFileLibs` from its Code Fragment Manager with the same interface as Copland's routine.

### 2.3 A Debugger Message (`VERIFIED`)

Copland's own routine sends the message "…RegisterFileLibs should not be used in Copland." to the debugger at every call, then does its work. Developer images show the message once for each folder; images without the debugger discard it. The message is left as it is.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `privateinterfacelib_fragregisterfilelibs`** (`tools/host/goldenpatch/stage4b.c`): a third re-export, built with the repository's own helper `ch_pef_add_reexport`. The file grows from 272 to 352 bytes, within the space it already has on the disk.
- **Unchanged:** the two old exports, and the resource fork, whose `'cfrg'` entry says "whole fork".
- **Checks:** the input and output hashes of the data fork (`3b0b080a…` → `3f1fb9516df216f3…`) and the hash of the resource fork.
- **Unit tests:** refusals, a synthetic pass, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_141252_X-B11_copland_pm7500_slot2` | `pm7500` | batch-10 golden `93b7166b…` | `FindSymbol FragRegisterFileLibs err=-2802`; the two old names 0 | **FAIL (reproduces)** |
| `20261222_142737_X-B11_copland_pm7500_slot2` | `pm7500` | first batch-11 candidate `a15ff4ac…` (F-41 to F-45 only) | all three names found | **PASS** |
| `20261222_143520_X-B11_copland_pm7500_slot2`, `20261222_143148_X-B11_copland_pmg3dt_slot1`, `20261222_143413_X-B11_copland_pm7100_slot3` | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | `FindSymbol FragRegisterFileLibs err=0`; a registration returns 0 | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- **Not tested:** taking a registration back; real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-43; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **Next failure:** [F-44](F-44_copied-apple-event-shares-block.md).
