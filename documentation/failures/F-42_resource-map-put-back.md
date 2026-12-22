# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-42 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F42-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection. The code is machine-independent (`Resources`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `Resources` in the batch-10 goldens is `5103af733b0e8674…`.  
**Status:** **FAILURE F-42 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a resource file that a program takes off the search chain and puts back by hand was never searched again. It is now. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Some programs and libraries take their own resource file off the search chain and put it back by writing the low-memory variable `TopMapHndl` and the link in the map. On Copland the file stays unsearched after it is back: `GetResource` for an item in it returns nothing, and `Resources` reports assertions in `ResourceShadow.c` (lines 283, 285) and `ResourceSearch.c`.

**Root cause (`VERIFIED`, disassembly).** Copland keeps its own copy of the chain. When it notices that low memory has changed, `RecreateShadow` marks the files that left the chain as "not searched" (priority 6). Nothing takes that mark away when a file comes back.

**Fix (`VERIFIED`).** New `goldenpatch` op `resources_rejoin_chain_priority`: a file that is on the new chain and still carries the mark gets its normal priority back before the chain is linked again.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Resources` (file offset = code + 0x80).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The resource itself is missing or damaged."** `DISPROVEN`: the same call finds it before the file is taken off the chain (`20261222_141252`: handle returned before, `NULL` after).

### 2.2 The Mark That Stays (`VERIFIED`)

`RecreateShadow` (code+0xD7B4) runs when `TopMapHndl` differs from Copland's copy. In a file's block, +0x20 says "was on the old chain", +0x21 "is on the new chain", and +0x24 is the search priority (0 normal, 6 not searched).

1. Files of the old chain that are not on the new one get priority 6 and leave the search list.
2. The new chain is walked, and each file on it gets +0x21 set.
3. The relink loop (code+0xD9DC) links the files for as long as their priority is 0. It stops at the first file with priority 6, so that file keeps its old links and everything behind it is cut off as well.

Every path in `Resources` that sets priority 6 also takes the file off the chain. A file that is on the chain with priority 6 can therefore only have been put back by hand, so the correction reaches no other case.

### 2.3 What System 7.5.5 Does (`STRONGLY SUPPORTED`)

On System 7.5.5 the low-memory list *is* the search chain, so a file put back is searched again at once. A library that uses this method works there. The step itself was not traced on 7.5.5.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `resources_rejoin_chain_priority`** (`tools/host/goldenpatch/stage4b.c`): a window of 20 words at code+0xD900 to +0xD94C, 18 of them changed. In step 2 the loop now also sets a priority of 6 back to 0. The room comes from a dead store of the status and a few register reloads. No branch enters the window except at its first word.
- **Checks:** the input hash, all old words and the output hash (`5103af73…` → `e5e9c18c6b182726…`).
- **Unit tests:** refusals, a synthetic pass, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

The test program opens two resource files, takes the second off the chain by hand, puts it back and asks for a resource that only that file has.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_141252_X-B11_copland_pm7500_slot2` | `pm7500` | batch-10 golden `93b7166b…` | before: handle returned, 3 resources counted; after: `handle=00000000`, 1 counted; assertions in `ResourceShadow`, `ResourceSearch` | **FAIL (reproduces)** |
| `20261222_142737_X-B11_copland_pm7500_slot2` | `pm7500` | first batch-11 candidate `a15ff4ac…` (F-41 to F-45 only) | the file put back is searched and its resource found | **PASS** |
| `20261222_143520_X-B11_copland_pm7500_slot2`, `20261222_143148_X-B11_copland_pmg3dt_slot1`, `20261222_143413_X-B11_copland_pm7100_slot3` | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | the file put back is searched and its resource found; no assertion | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- **Not tested:** real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-42; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **Next failure:** [F-43](F-43_fragregisterfilelibs-export.md).
