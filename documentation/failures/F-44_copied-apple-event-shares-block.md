# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-44 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F44-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection; PowerPC System 7.5.5 reference machine for the native answer. The code is machine-independent (`AppleEventsLib`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `AppleEventsLib` in the batch-10 goldens is `1a017ddad5bcb1e6…`.  
**Status:** **FAILURE F-44 DISSECTED & CLEARED LIVE (`VERIFIED`)** for the crash: a program that copies an Apple event byte by byte no longer brings itself and the Finder down. One difference from System 7.5.5 remains (section 5). **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Some programs keep a copy of an Apple event by copying the bytes of its handle. On Copland, when either the copy or the original is disposed, the other one becomes invalid. The next use of it crashes the program, and the Finder crashes after it.

**Root cause (`VERIFIED`, disassembly and probe).** In System 7.5.5 an event is complete in its handle. Copland stores a pointer inside the handle, at data+4, to a separate block with the native form of the event. A byte copy carries the same pointer, so two events share one block, and disposing either of them frees it.

**Fix (`VERIFIED`).** New `goldenpatch` op `appleeventslib_desc_info_owner`: the block remembers which handle it belongs to, and only that handle frees it. If the copy goes first, the original stays fully usable, as on System 7.5.5. If the original goes first, the copy is refused cleanly with −1704 and nothing crashes.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `AppleEventsLib` (file offset = code + 0x80).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The heap is damaged by the program itself."** `DISPROVEN` by the probe: a small program that only builds an event, copies its bytes and disposes one of the two crashes in the same way.

### 2.2 One Block, Two Events (`VERIFIED`)

1. An event's handle holds the classic image and, at data+4, a pointer to an info block of 0x1C bytes. The block starts with the magic number `949A9396`; +0xC leads to the native descriptor.
2. The first dispose frees the block, and the Memory Manager writes its own free-list links into it.
3. The second dispose follows the old pointer, finds a heap link where the native descriptor was, and disposes that. This clears a word in the heap's own header, and the next heap operation fails.

### 2.3 What System 7.5.5 Answers (`VERIFIED`)

The same probe on System 7.5.5: data+4 is 0, and a byte copy is a full event of its own. All reads and disposes succeed in every order.

| Case | Order | System 7.5.5 | Copland before | With this fix |
|---|---|---|---|---|
| 1 | no copy (control) | clean | clean | clean |
| 2 | the copy is disposed first, then the original is read and disposed | clean | crash | clean, all values correct |
| 3 | the original is disposed first, then the copy is read and disposed | clean | crash | the copy's reads return −1704; no crash |
| 4 | control without a byte copy | clean | clean | clean |

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `appleeventslib_desc_info_owner`** (`tools/host/goldenpatch/stage4b.c`), after `appleeventslib_handler_result_sign` ([FBB-21](FBB-21_simpletext-not-handled-sign.md)): 57 words, all in place.
  - The routine that stores the block's address in a handle also stores the handle in the block, once.
  - The routine that frees the block does so only for that handle, and it wipes the magic number and the owner first.
  - The routine that looks the block up refuses a handle without a valid block.
  - A failed conversion clears its result, and two readers that went on with a failed result now stop.
- **Checks:** the input hash, all 57 old words and the output hash (`1a017dda…` → `c540afa6a69212b6…`).
- **Unit tests:** refusals, a synthetic pass, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

Two small programs of our own: AECopy runs the four cases above; AEDescProbe runs 16 control cases and six cases with copies of records.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_045023_aecopy1` and two more starts | `pm7500` | batch-8 golden `21bbbf5e…` | case 2 does not reach its end | **FAIL (reproduces)** |
| AECopy on the reference machine, 2026-12-22 05:14 | System 7.5.5 | reference disk | all four cases clean | reference answer |
| `20261222_141744_X-AE-aecopy_copland_pm7500_slot1` | `pm7500` | batch-11 candidate `6bf1206f…` | cases 1 to 4 reach their end; case 2: all reads 0; case 3: six reads −1704, dispose 0 | **PASS** |
| `20261222_142353_X-AE-aedesc_copland_pm7500_slot1` | `pm7500` | batch-11 candidate `6bf1206f…` | 16 controls pass; copies of records answer as before the fix | **PASS** |
| `20261222_144147_X-AE-aecopy_copland_pm7500_slot2`, `20261222_143814_X-AE-aecopy_copland_pmg3dt_slot1`, `20261222_144035_X-AE-aecopy_copland_pm7100_slot3` (AECopy) | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | as the candidate run | **PASS** |
| `20261222_151557_X-AE-aedesc_copland_pm7500_slot2`, `20261222_144420_X-AE-aedesc_copland_pmg3dt_slot1`, `20261222_144637_X-AE-aedesc_copland_pm7100_slot3` (AEDescProbe) | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | as the candidate run | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- The first AECopy run was reported as failed by its judge, which compared two memory addresses that differ from run to run. The judge was corrected and the same logs were judged again; it still refuses the logs from before the fix.
- **Not tested:** a 68K program that copies an event (`UNKNOWN`); real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-44; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **Open (step 2):** a copy that outlives its original should still be readable, as on System 7.5.5. That needs the native form rebuilt from the copy's own bytes. A design exists; nothing is built.
- **Known limit:** a program that replaces its own event handle with a duplicate leaves one info block unused until it quits (a small leak instead of a crash).
- **Next failure:** [F-45](F-45_floating-palette-greys-menus.md).
