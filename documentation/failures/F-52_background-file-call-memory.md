# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-52 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F52-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`), Beige Power Mac G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The code is machine-independent (`Files`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; library `:System Libraries:Files`, SHA-256 `82004bf3769932f4…`.  
**Status:** **FAILURE F-52 DISSECTED & CLEARED LIVE (`VERIFIED`: memory measured on `pm7500`, file calls on all current builds)** — every background file call left a small record in memory for good. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library. It was found as the rest that [F-49](F-49_menu-title-memory.md) left.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With F-49 fixed, an idle end-user disk on the Power Mac 7500 still lost about 0.1 MB of free space a minute.

**Root cause (`VERIFIED`, disassembly and memory contents).** For every file call that a program makes in the background (`PBGetCatInfoAsync`, `PBReadAsync` and all calls like them), the library `Files` creates a small record that describes the call. Nothing ever releases it.

**Fix.** New `goldenpatch` op `files_async_record_release`: the record is released once the call has ended and, if the program gave one, its completion routine has returned.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Files`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The new power management code causes it."** `DISPROVEN`: the same records fill the memory files of the one-hour run on the batch-11 end-user disk (`20261222_181625_pm7500`), which has none of that code.
- **"The completion routine can simply release the record."** `DISPROVEN` as a design, before anything was built: that routine can run while the record is still in the queue (section 2.4).

### 2.2 What Fills the Memory (`VERIFIED`)

The virtual memory files written while the system is idle hold thousands of blocks of 80 bytes (17,061 new ones in twelve minutes): a record of 24 bytes and the memory manager's own data around it. All of them name the same call, `PBGetCatInfoAsync`, and the same parameter block. The results are "file not found" (−43) and success. About 22 such calls a second make up the measured loss.

**Who makes the calls (`VERIFIED`, traced in run `20261222_194333_fils2`):** the Finder. Its routine `PBGetCatalogInfo` (code+0x143BC in the Finder) makes every call that uses this parameter block. The Finder walks three folders again and again: the desktop, the Trash and the folder of the desktop printer. "File not found" is simply the end of each walk. A quarter of the background catalog calls in that trace come from another caller that has not been identified.

**Why it never stops (`VERIFIED` on `pm7500`, runs `20261222_213449_w1`, `20261222_214148_w2`, `20261222_214518_w3`):** the disk's modification date never moves while Copland runs. After each walk the Finder stores that date as the folder's "last looked at" time and walks the folder again if the folder itself is newer. A folder changed after the frozen date is therefore always newer. The second start of the same disk behaves the same way (run `20261222_202043_d2b`: 3,296 calls in one idle minute, all from the Finder). An earlier version of this report said that the development disk is spared because it already holds these folders. That is `DISPROVEN`: a fresh development disk is quiet only because nothing on it is newer than its date, and the same walk starts after one alias has been made on it (run `_w3`). Which part of Copland should keep the date current is not known. The walk costs processor time but, with this fix, no memory.

### 2.3 Where They Are Lost (`VERIFIED`, disassembly)

1. Every background call allocates its record with `MMemoryAllocateDefault` (code+0x1AC88) and passes it to `IORequestIssue` (code+0x19A0C). There are 84 such places. The 94 ordinary calls keep their record on the caller's stack instead.
2. `MMemoryDeallocateDefault` (code+0x1ACEC) is called from three places only (`UnmountVolComn`, `PathResolveRelative`, `DTDBGetAPPLListObjectRef`). None of them handles these records.

### 2.4 The Life of a Record (`VERIFIED`, disassembly)

| Step | Routine | What it does |
|---|---|---|
| 1 | `IORequestIssue` | puts the record into the queue and wakes the file task |
| 2 | `IORequestAsyncTaskHandler` (code+0x19C5C) | takes the first record without removing it and calls step 3 |
| 3 | `IORequestProcess` (code+0x19E58) | makes the call. Without a completion routine it stores the result; with one it sends the record on to the program |
| 4 | `IORequestPerContextCompletionRoutine` (code+0x1A058) | stores the result and calls the program's completion routine |
| 5 | `IORequestAsyncTaskHandler` | removes the record from the queue and reads its flags again |

Two traps follow, and the fix has to avoid both:

- **Step 4 can run before step 5.** Releasing the record in step 4 would release something that is still in the queue.
- **`IORequestIssue` read the record's flags again after it had put the record into the queue** (code+0x19BA0). By then the file task may be done with it.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `files_async_record_release`** (`tools/host/goldenpatch/stage4b.c`): 171 words in `Files`, without growing it. The room comes from repeated error checks in the same routines.
  - `IORequestIssue` copies the flags before it puts the record into the queue.
  - `IORequestProcess` no longer sends the record on; it only notes that a completion routine is wanted.
  - `IORequestAsyncTaskHandler` removes the record first. Then it wakes an ordinary caller, sends the record on to the completion routine, or releases it. It gives up the queue's lock before it sends or releases.
  - `IORequestPerContextCompletionRoutine` releases the record after the program's routine has returned.
  - Records on a caller's stack are never released: the handler tests the flag for an allocated record.
- **Memory allocator:** blocks of this size come from `SmallBlockAllocator`, which uses atomic list operations (`STRONGLY SUPPORTED`, disassembly; the atomic routines themselves were not checked). Releasing from the file task is therefore as safe as the allocations that already come from several tasks.
- **Checks:** the input hash, all old words and the output hash (`a263e53f4f037166…`).
- **Unit tests:** refusals for a wrong hash and wrong words, a second run, and a pass on the real file, skipped where the file is absent.
- **Simulation:** the real routines ran under `qemu-ppc` with the system calls replaced. Ordinary, background and queued calls pass, with and without a completion routine. Without the copied flags the queued background call hangs, which confirms the second trap.

## 4. Verification Matrix

**Idle runs:** the Finder at the desktop. Free space is read from the volume header of the running disk.

| Run / Task ID | Image | Log signature | Verdict |
|---|---|---|---|
| `20261222_185811_pm7500` (15 minutes) | batch-12 candidate with F-49's fix, `9a73103d…` | free space 131.39 → 130.39 MB in about ten minutes; new blocks 0.59 MB in minutes 5 to 10 | **FAIL (reproduces)** |
| `20261222_194349_pm7500` (20 minutes) | the same with this fix, `c5eab52d…` | free space 131.89 MB at minute 3 and at minute 19; new blocks 0.08 MB in minutes 5 to 10 | **PASS** |
| `20261222_195855_pm7500` (15 minutes) | strict control: the same disk without only this fix, `4e2d9562…` | free space 131.64 → 130.39 MB in twelve minutes; records in the memory files 7 → 17,068 | **FAIL (reproduces)** |
| `20261222_201020_pm7500` (15 minutes) | with this fix, `c5eab52d…` | free space 131.89 MB at both times; records 5 → 5 | **PASS** |
| `20261222_195106_pmg3dt` (15 minutes) | power candidate without the fixes for F-49 and F-52, `4678490c…` | free space 141.16 → 140.97 MB in about twelve minutes; this run cannot tell the two losses apart | **FAIL** |
| `20261222_194349_pmg3dt` (15 minutes) | with both fixes, `652ab6b9…` | free space 141.16 MB at both times | **PASS** |

**File calls under load:** a test program makes 3,748 background calls: one at a time, 24 at once, mixed with ordinary calls, and 500 in a chain started from the completion routine. It checks every result, the data that was read, and that each completion routine runs exactly once.

| Run / Task ID | Target | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_195641_pm7500` | `pm7500` | with this fix, `c5eab52d…` | 0 faults; 1,600 of 1,600 completions; chain 500 of 500 | **PASS** |
| `20261222_195727_pmg3dt` | `pmg3dt` | with this fix, `652ab6b9…` | the same | **PASS** |
| `20261222_195749_pm7100` | `pm7100` | with this fix, `ad08ad8c…` | the same | **PASS** |
| `20261222_195823_pm7500` | `pm7500` | control without this fix, `4e2d9562…` | the same results at the same speed: the calls themselves always worked, only the memory was lost | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **Not tested:** the memory measurement on `pm7100`; real hardware; the full batch gate.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-52; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Open:** which part of Copland should update the disk's modification date (without it the Finder walks changed folders without end, section 2.2), and who makes the other quarter of the calls.
- **Next failure:** [F-53](F-53_saved-display-settings.md).
