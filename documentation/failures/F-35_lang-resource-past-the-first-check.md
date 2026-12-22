# Copland D11E4 Beta B4 "Appalachia" — Failure F-35 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F35-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection. Seen on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). In the batch-7 goldens `CoreResources` is `b4e5a8574352332c…` (165,072 bytes): D11E4 plus the F-33 and FBB-20 ops.  
**Status:** **FAILURE F-35 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a damaged `'lang'` resource that passed the check added for F-33 made the resource server panic, and the next file opened brought the whole system down. Such a resource is now ignored. Promoted 2026-12-22 05:02 (B4 batch 8).

**Failure-series note:** found by WS-R on 2026-12-20 and numbered by the owner the same day ([first runs, §4.1](../research/findings/WSS_WS-R_First_Runs_2026-12-20.md)). It continues [F-33](F-33_printer-utility-lang-resource.md) and shares its fix with [F-36](F-36_resource-map-offsets.md).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Opening a file with this resource raises `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest`. The open itself returns error 708. The next file opened, whatever it is, ends in `kStackOverflowException` at `0xC01D7CCC` and a fatal page fault: the system is dead.

**Root cause (`VERIFIED`).** Copland stores its language data in a `'lang'` resource that contains a complete resource map of its own, starting at byte 0x2C. The F-33 check looks at that map's first offsets only. The code that reads the languages follows every entry, without limits.

**Fix (`VERIFIED`).** The F-33 check now also walks the whole inner map with the routine written for F-36. A bad resource is refused on F-33's own path: the file opens as a file without language data.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The next file is part of the cause."** `DISPROVEN` by the first runs: four different files died after it, and each passes on its own.
- **"F-33's check is wrong."** `DISPROVEN`: it does what it was written for. The resource in question is built to pass it, with every other byte set to `$FF`.

### 2.2 The Captured Chain (`VERIFIED`, run `20261222_021955_cst_pm7500_only_1_2_3`)

1. `InitLangResourceData` (`CoreResources`, class `TLangContainer`) asks for each language entry with `LNGGetNextResource` (`LanguagesBoot`).
2. `LNGGetNextResource` follows an offset of `$FFFF` and reads outside the buffer (exception 0x300). The server has no handler, and `TCoreServer::HandleRequest` panics.
3. The panic leaves the server half set up: the damaged container stays in its list. On the next open the server jumps to `0x2EA48801`, which is not code (exception 0x400).
4. The exception handling itself then faults again and again (six more halts in the log) until the kernel stack is used up. That is the `kStackOverflowException`, and the end of the system.

Steps 1 and 2 are read from the captured registers and stack. That the damaged container causes the jump in step 3, and that step 4 is a recursion of the handler, is `STRONGLY SUPPORTED`: the return address of the jump lies in the server's code, and the halts repeat.

## 3. Code, Shim, or Patch Changes

**The same op as F-36:** `coreresources_map_body_check` (op 62, `tools/host/goldenpatch/stage4b.c`). [F-36 §3](F-36_resource-map-offsets.md) describes the routine. For `'lang'` resources:

- **Hook:** the "good" exit of the F-33 stub (code+0x24F58) runs `map_body_ok` in mode 1 on the inner map (resource start + 0x2C), when the resource holds one.
- **Mode 1 reads what `LanguagesBoot` reads:** the type count from the start of the type list, all offsets unsigned. Unlike mode 0 it also checks that each entry's data fits.
- **On failure** it takes the F-33 stub's own refusal: both buffers are freed and the file counts as not localized.
- No `'lang'` resource on the goldens or the program disks contains such a map, so mode 1 was tested on made-up maps only: by the unit tests, and by WS-R in the guest.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | Result for `lang-c-passff` |
|---|---|---|---|
| `20261222_021955_cst_pm7500_only_1_2_3` | `pm7500` | batch 7 | **FAIL (reproduces)**: panic, then system death at the next open |
| `20261222_031057_cst_pm7500_only_1_2_3` | `pm7500` | first batch-8 candidate | **PASS**, no message; every later file opens |
| `20261222_031105_cst_pmg3dt_only_1_2_3` | `pmg3dt` | the same | **PASS** |
| `20261222_031113_cst_pm7100_only_1_2_3` | `pm7100` | the same | **PASS** |

- Until now the case was left out of WS-R's gate runs, because it ended the run. From batch 8 on it is part of them.
- **Gate of batch 8** (2026-12-22, 03:26 to 05:01, three emulators at once): CST PASS on all three builds (runs `20261222_044727`, `20261222_042830`, `20261222_044526`), WS-R 112 of 125 on each with only the 13 F-38 cases failing, the comparison scenarios, the trap and low-memory probes and six PowerPC programs PASS, `make check` 176 of 176.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-35; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md).
- **Known limit:** the server still does not recover from a panic. The fix removes the two known ways into it (F-35, F-36), not the weakness behind it.
- **Next failure:** F-38, the compressed resources; see [F-36 §5](F-36_resource-map-offsets.md).
