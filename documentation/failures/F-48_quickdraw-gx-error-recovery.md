# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-48 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F48-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection. `GXCoreGraphics` is the same file on all three current builds, so the fix ships on all of them.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `GXCoreGraphics` in the batch-11 goldens is `798cef2fbd358616…`, unchanged from D11E4.  
**Status:** **FAILURE F-48 DISSECTED & CLEARED LIVE (`VERIFIED`, all current builds)** — the second QuickDraw GX error in a program crashed the program. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program that uses QuickDraw GX (Copland's drawing and printing library) and passes it two wrong references, one after the other, "unexpectedly quits" (error −2418). One such error is harmless: GX reports it and the program goes on. Every GX error after the first can crash the program.

**Root cause (`VERIFIED`, disassembly and log-breaks).** When a GX call meets an error, GX leaves it by jumping back to a recovery point that the outermost GX call set. GX counts how deep it is inside its own calls, to know which call is the outermost. After such a jump, `ResetPublicEntry` sets that counter to 1 where it should be 0, and to 0 where it should be 1. After the first error, GX therefore takes every new call for an inner one and sets no new recovery point. The next error jumps back into the first failed call, which finished long ago. Its place on the stack has been used for other things.

**Fix (`VERIFIED` on all current builds).** New `goldenpatch` op `gx_reset_public_entry_depth`: ten words in `ResetPublicEntry` that store the two values the right way round. All 563 places that call it are covered, because there is only one copy of the routine.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `GXCoreGraphics` (code+0x3F6D8 is file offset 0x4A468). Addresses such as 0x74F05928 are from the runs named in section 4.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The program that crashed is to blame."** `DISPROVEN`: a small test program that does nothing but make two wrong GX calls crashes the same way on a clean batch-11 disk. The wrong reference is the program's mistake; the crash is not.
- **"GX printing always crashes at the end."** `DISPROVEN`: GXSlidemaster opens its print dialogs, cancels and quits without an error or an exception (`20261222_173416_gxs_pm7500`).

### 2.2 How GX Recovers from an Error (`VERIFIED`, disassembly)

1. Each public GX routine starts with `SetupPublicEntry` (code+0x3F57C). It raises a counter in the program's GX record (offset 48) and returns the new depth.
2. Only at depth 1 does the routine set the recovery point (`__setjmp`, offset 52 of the same record). `DoPublicExit` (code+0x3F730) lowers the counter at the end.
3. `GXPostGraphicsError` (code+0x3F854) is a public routine itself. If the depth is above 1 when it ends, it jumps to the recovery point (`longjmp`) with a value *v*. *v* is 1 for "give up" and 2 for "try once more", which only error −27947 uses.
4. The routine that set the recovery point then calls `ResetPublicEntry(v)` (code+0x3F68C). For *v* = 1 it returns 1, and the routine leaves **without** `DoPublicExit`. For *v* = 2 it returns 0, and the routine runs its body again, which ends **with** `DoPublicExit`.

So the counter must be 0 after "give up" and 1 after "try once more". `ResetPublicEntry` stores 1 and 0. That the two values were simply swapped is `STRONGLY SUPPORTED`: it follows from what the callers do next.

All 563 callers leave without `DoPublicExit` when the routine returns 1: 437 in `GXCoreGraphics`, 15 in `GXMemory`, 52 in `GXLayout`, 22 in `GXTranslator` and 37 in `GXFonts` (the last group `STRONGLY SUPPORTED`).

### 2.3 The Crash, Step by Step (`VERIFIED`, log-breaks)

The test program makes the first wrong call from eight nested calls deep, fills the stack below its main routine with `0x5A5A5A5A`, and makes the second wrong call.

1. `GXDisposeViewDevice(2)` posts −27837 (`invalid_viewDevice_reference`). The jump back is correct. `ResetPublicEntry(1)` leaves the depth at 1.
2. `GXDisposeViewGroup(4)` enters at depth 2 and sets no recovery point. It posts −27836 (`invalid_viewGroup_reference`).
3. The jump goes to the old recovery point: execution resumes in `GXDisposeViewDevice` at 0x74F05928, with a stack pointer whose saved registers all read `0x5A5A5A5A`.
4. That routine reloads its table of contents register from the destroyed frame. Its next call reads an address made from it: `0x044d`, `kUnmappedMemoryException` at 0x74FCB69C, and the program ends with error −2418.

If both wrong calls come from the same stack depth, the old frame happens to coincide with the live one and nothing bad is seen (`20261222_183053_gxp_pm7500`). This is why the fault is not visible in every program.

### 2.4 What Is Not Known (`UNKNOWN`)

Whether Apple's QuickDraw GX for System 7.5 has the same fault: our System 7.5.5 reference has no QuickDraw GX.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `gx_reset_public_entry_depth`** (`tools/host/goldenpatch/stage4b.c`): ten words at code+0x3F6D8 to +0x3F6FC. The new code stores (*v* ≠ 1) as the depth and returns the same value as before (1 for *v* = 1, otherwise 0). The three words after the new return are never reached and stay as they were.
- **Checks:** the input hash, all old words and the output hash (`798cef2f…` → `a59ab5f4faacbd35…`).
- **Unit tests:** refusals for a wrong hash, wrong first and last words, a wrong result and a second run; a synthetic pass; a pass on the real file, skipped where the file is absent.
- **Left alone:** GX's "tried once already" flag (offset 29) is not cleared after "give up". No effect is known.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_183053_gxp_pm7500` | `pm7500` | batch-11 golden `6bf1206f…` + test program 1 | after −27837 the depth stays at 1; the second error uses the same recovery point 0x039ED264 and resumes at 0x74F05928 | **FAIL (mechanism)** |
| `20261222_183434_gxp2_pm7500` | `pm7500` | batch-11 golden `6bf1206f…` + test program 2 | `0x044d` `kUnmappedMemoryException` at 0x74FCB69C; "unexpectedly quit, error −2418" | **FAIL (reproduces)** |
| `20261222_190353_gxfix2_pm7500` | `pm7500` | batch-12 candidate `9a73103d…` + test program 2 | log-breaks: after −27837 the next call enters at depth 1; `GXDisposeViewGroup` sets its own recovery point (frame 0x03FA394C) and −27836 jumps back into that same frame; the program goes on and ends | **PASS** |
| `20261222_192815_pm7500` | `pm7500` | batch-12 candidate `4e2d9562…` + test program 3 | −27837, −27836, 20 more pairs, `GXExitGraphics returned`, END | **PASS** |
| `20261222_192831_pmg3dt` | `pmg3dt` | batch-12 candidate `43222490…` + test program 3 | the same lines | **PASS** |
| `20261222_192842_pm7100` | `pm7100` | batch-12 candidate `687da21d…` + test program 3 | the same lines | **PASS** |
| `20261222_193041_odfix_pm7500` | `pm7500` | batch 11 plus a side project's program, with only the fixed `GXCoreGraphics` added | closing a window posts four errors in a row (−27837, −27836, twice); each call sets its own recovery point and gets its own jump back; no `0x044d`; the program goes on. Without the fix it crashed at the second error | **PASS** |
| `20261222_193031_pm7500` | `pm7500` | power candidate `2dad95d1…`, without the fix + test program 3 | last line `> GXDisposeViewGroup(4), the second error`; "unexpectedly quit, … error of type −2,418" | **FAIL (control)** |
| `20261222_192850_pmg3dt` | `pmg3dt` | power candidate `4678490c…`, without the fix + test program 3 | the same last line; `0x044d` task exception | **FAIL (control)** |
| `20261222_192912_pm7100` | `pm7100` | power candidate `19ecd105…`, without the fix + test program 3 | the same last line; `0x044d` task exception | **FAIL (control)** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

Test program 2 reports through the debugger; its lines did not arrive in the run with the fix, so that run is judged by its log-breaks and its screen. Test program 3 makes the same calls and writes each step to a file on the disk.

- **Not tested:** the full batch gate; real hardware; error −27947 ("try once more"), which no test program produces.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-48; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Open:** a test program with its own GX error function crashed on its second error too (`20261222_183053_gxp_pm7500`, illegal instruction). The cause was not separated from the test program's own code, so it is not part of this failure.
- **Next failure:** [F-49](F-49_menu-title-memory.md).
