# Copland D11E4 Beta B4 "Appalachia" — Failure F-37 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F37-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection. Seen on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). In the batch-7 goldens `FontObjectsBundle` is `7f57b901d512d120…`: D11E4 (`3695f54e…`) plus the FBB-7 and F-34 ops.  
**Status:** **FAILURE F-37 DISSECTED & CLEARED LIVE (`VERIFIED`)** — one damaged TrueType font (`'sfnt'`) made every later font call stop in the debugger. Such a font is now refused, and the others keep working. Promoted 2026-12-22 05:02 (B4 batch 8).

**Failure-series note:** found by WS-R on 2026-12-20 and numbered by the owner the same day ([first runs, §4.3](../research/findings/WSS_WS-R_First_Runs_2026-12-20.md)).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** All nine damaged `'sfnt'` cases of WS-R trap inside `HOpenResFile`, at the same address (`0xC010C304`).

**Root cause (`VERIFIED`).** A TrueType font starts with a table directory: a version, a table count, and 16 bytes per table. Copland reads it without checking that it is there, or that the count fits the font's size. The result goes into a global cache, and every font call checks everything in that cache. So **one** bad font stops all later font calls, good fonts included.

**Fix (`VERIFIED`).** The directory is checked against the font's real size before it enters the cache. All nine cases pass on all three machines.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the `FontObjectsBundle` code section.

### 2.1 Empirical Disproof of Initial Hypotheses

- **"Every damaged font is a failure of its own."** `DISPROVEN` by the cache: after the first bad font, the check of the whole cache fails on every font call, so the later cases say nothing about their own data.
- **"The trap is a deliberate debugger break"** (the hypothesis of the first runs): **confirmed.** The captured registers lie in `FontDebugMessage`, which writes to the system log and calls `Debugger()`. On an end-user image, where `Debugger()` returns, the system goes on, but the code still walks past the end of the damaged directory (`STRONGLY SUPPORTED`, from the disassembly; not run).

### 2.2 The Directory Read (`VERIFIED`)

`FTResourceGetDirectory` (code+0x7550) reads the first 28 bytes of the font.

- It accepts the result "fewer bytes than asked" (−607). For a resource under 12 bytes the table count is then whatever was on the stack.
- It never compares the count with the font's size, and never looks at the version.
- It allocates `12 + 16 × count` bytes and puts the directory into the cache.

### 2.3 Why One Font Stops All Others (`VERIFIED`, run `20261222_021854_cst_pm7500_only_1_2_3`)

`TCValidate` checks every cached directory on each font call. The first bad entry leads to `FontDebugMessage`, whichever font the call was about.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules:** `fontobjects_directory_check` (op 63, `tools/host/goldenpatch/stage4b.c`). `7f57b901…` → `85f60dd5e414c777…`, same size.

- **In place**, 72 words at code+0x75AC. Apple's code there reloaded the same values many times, which left room for the checks.
- **New order:** ask for the font's size first. Then refuse it, on Apple's own path for a failed read, if
  - it is shorter than 12 bytes, or its size cannot be read;
  - the version is 0;
  - the table count is over 4,096, or the directory does not fit the font.
- **Checks:** input hash, all 72 old words, ten words of the functions it calls or returns to, output hash.
- **Unit tests:** refusal cases, a synthetic pass and a real-fork pass.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | The nine `'sfnt'` cases |
|---|---|---|---|
| `20261222_021854_cst_pm7500_only_1_2_3` | `pm7500` | batch 7 | **FAIL (reproduces)**, call chain captured |
| `20261222_031057_cst_pm7500_only_1_2_3` | `pm7500` | first batch-8 candidate | **PASS** |
| `20261222_031105_cst_pmg3dt_only_1_2_3` | `pmg3dt` | the same | **PASS** |
| `20261222_031113_cst_pm7100_only_1_2_3` | `pm7100` | the same | **PASS** |

- **Messages that remain (not failures):** six of the nine log one assert, `dir != 0` (`fontObject.c` line 297): the font code notes that it got no directory, and returns an error. `sfnt-c-lenhuge` logs seven asserts about a size that is too large.
- **Gate of batch 8** (2026-12-22, 03:26 to 05:01, three emulators at once): CST PASS on all three builds (runs `20261222_044727`, `20261222_042830`, `20261222_044526`), WS-R 112 of 125 on each with only the 13 F-38 cases failing, the comparison scenarios, the trap and low-memory probes and six PowerPC programs PASS, `make check` 176 of 176.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-37; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md).
- **Known limit:** the check covers the directory, not the tables it points to. WS-R's cases with bad table offsets and lengths pass; damage inside a table was not tested.
- **Next failure:** F-38, the compressed resources; see [F-36 §5](F-36_resource-map-offsets.md).
