# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-41 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F41-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection. The code is machine-independent (`Windows`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `Windows` in the batch-10 goldens is `5fd566691b56622f…`.  
**Status:** **FAILURE F-41 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program whose file type is not one of four known ones could not open a window. It now gets a window layer like any other program. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Some programs run as a process whose file type is not `APPL`, for example a document that is a program of its own. On Copland such a program launches, starts its toolbox and then never gets past its first `NewCWindow`: `Windows` reports an assertion in `ContextGlobals.c` (line 698), and its window list is inconsistent from then on.

**Root cause (`VERIFIED`, disassembly).** `SetupContextLayer` makes a window layer only for processes of four file types. Every other type falls through to the assertion and gets no layer, so its windows have nowhere to go.

**Fix (`VERIFIED`).** New `goldenpatch` op `windows_context_layer_type`, one word: the fall-through now leads to the same layer code. System 7.5.5 has no such restriction.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Windows` (file offset = code + 0x3020).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The missing layer also causes the faults seen when such a program quits."** `DISPROVEN`: with the fix the assertion is gone, and a Finder fault after the program's end stayed. It came from a different place and has its own investigation.

### 2.2 The Four Types (`VERIFIED`)

`SetupContextLayer` compares the process type with `ƒNDR` (branch at code+0xC18), `APPC` (code+0xC2C), `APPL` (code+0xC40) and `FNDR` (code+0xC54). Each branches to the layer code at code+0xC5C. The word after the last comparison is the way out for everything else:

```
code+0x0C54  419E0008  beq    code+0xC5C     ; 'FNDR': make the layer
code+0x0C58  480000A0  b      code+0xCF8     ; any other type: assertion, no layer
```

### 2.3 What System 7.5.5 Does (`VERIFIED`)

A document program of another type opens and runs on the System 7.5.5 reference machine as a process of its own, with a window and menus.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `windows_context_layer_type`** (`tools/host/goldenpatch/stage4b.c`): code+0xC58 `480000A0` → `48000004`, a branch to the next instruction, which is the layer code.
- **Checks:** the input hash, the old word and the output hash (`5fd56669…` → `881d0c70a0a0ea15…`).
- **Unchanged:** the four known types take exactly the same path as before.
- **Unit tests:** refusals (wrong hash, word or result), a synthetic pass, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

The test is a small program of our own that starts a copy of itself with the type `tstp`; the copy opens a window.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_141252_X-B11_copland_pm7500_slot2` | `pm7500` | batch-10 golden `93b7166b…` | child runs (`74737470`), last line before `NewCWindow`; assertion in `ContextGlobals`; no window within 180 s | **FAIL (reproduces)** |
| `20261222_142737_X-B11_copland_pm7500_slot2` | `pm7500` | first batch-11 candidate `a15ff4ac…` (F-41 to F-45 only) | the child of type `tstp` opens its window, draws in it and quits; screenshot `f41_child_up.png` | **PASS** |
| `20261222_143520_X-B11_copland_pm7500_slot2`, `20261222_143148_X-B11_copland_pmg3dt_slot1`, `20261222_143413_X-B11_copland_pm7100_slot3` | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | the child opens its window and quits normally; no assertion | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- **Not tested:** which other file types occur among real programs (`UNKNOWN`); real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-41; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **Next failures:** [F-42](F-42_resource-map-put-back.md) to [F-45](F-45_floating-palette-greys-menus.md) were found behind this one.
