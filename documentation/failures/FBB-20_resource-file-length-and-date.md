# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-20 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB20-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the probes; PowerPC System 7.5.5 reference machine for the native answer. The code is machine-independent (`FSCommon`, `CoreResources`), so the fix ships on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). In the batch-6 goldens `FSCommon` is `eb91ab37fd496f57…` (188,880 bytes) and `CoreResources` is `94f44b03ec497d5f…` (164,928 bytes), each D11E4 plus one earlier op.  
**Status:** **FAILURE FBB-20 DISSECTED & CLEARED LIVE (`VERIFIED`)** — while a resource file was open, D11E4 lengthened it on disk to the end of its last 4 KB page and gave it a new modification date, even when nobody changed it. Both now behave as on System 7.5.5. **Promoted 2026-12-22 02:19 (B4 batch 7).**

**Failure-series note:** numbered by the owner on 2026-12-21, split off from [FBB-16](FBB-16_sound-queue-full-status-register.md), whose program noticed it. The owner chose to trace it and fix it at the source (option C), and to leave a file alone when nothing in it changed ("Skip if unchanged").

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Speedometer 3.06 checks the length of its own resource fork and warns that it has been changed: the fork reads 348,160 bytes instead of 345,667. A normal close trims the fork back; a crash leaves the padding on disk. Every open and close also changes the file's modification date, even an open for reading only.

**Root causes (`VERIFIED`, disassembly and probe).** Three separate places, all in D11E4's own code:
1. **`FSCommon`** raises a mapped file's logical length to the end of the page it has just read.
2. **`CoreResources`** sets the length again when the file closes, changed or not, and that write stamps the date.
3. **`CoreResources`** marks a file as changed whenever the Resource Manager passes it the file's attribute byte, which happens on every update or close of a writable file.

**Fix (`VERIFIED`).** Two new `goldenpatch` ops, `fscommon_mapped_eof_growth` and `coreresources_exact_length`. An unchanged file keeps its length and its date. A changed file gets the exact length and a new date.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of the library named.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The program lengthens its own file."** `DISPROVEN`: the probe program only opens a file and reads one resource, and the file still grows.
- **"An equal-length test in the HFS code is enough to keep the date."** `DISPROVEN` by the disassembly: the length write at close is the only place found that stamps the date for a Resource Manager edit, so such a test would also lose the date of a real edit that keeps the size.
- **"Skipping the length write for an unchanged file is enough."** `DISPROVEN` by run `20261221_230111_X-EOF_copland_pm7500_slot2`: opening for writing and closing without an edit still changed the date. That led to the third cause (§2.4).

### 2.2 The Length Grows on a Page Read (`VERIFIED`, `FSCommon`)

`DoBackingRead` (code+0xA124) fills a page of a mapped file. The block at code+0xA600 then raises the file's logical length to the end of that page when a flag test on the request passes. For the kernel's paging files that is needed. For an ordinary file it is wrong: reading the last page of a 2,982-byte fork makes it 4,096 bytes long. `CoreResources` reads the resource map through the mapping, so this happens as soon as a file is opened, even for reading only.

### 2.3 The Close Always Writes the Length (`VERIFIED`, `CoreResources`)

The destructor of `TModernContainer` sets the file's length to the container's length (code+0x195B4 to +0x195F8). It does this for every file, and the file system stamps a new modification date on any length write, even one that changes nothing. The class keeps a "has changed" flag (`this`+119), set by its eight editing calls and read nowhere in the library.

### 2.4 Every Writable File Counts as Changed (`VERIFIED`, `CoreResources`)

On every update or close of a writable file, the Resource Manager passes the file's attribute byte to `SetFileAttributes` (code+0x167BC to +0x167F0). D11E4 stores it and marks the container as changed, even if the value is the same as before.

## 3. Code, Shim, or Patch Changes

**Two binary patches, in the image builder; no change to our C99 OS modules.** Both are in `tools/host/goldenpatch/stage4b.c`.

- **`fscommon_mapped_eof_growth`** (op 59). Nine words in place at code+0xA600: the length is raised on a page read only for the kernel's own scratch (paging) files. `eb91ab37…` → `34cff96045afe394…`, same size.
- **`coreresources_exact_length`** (op 60), after `coreresources_lang_check`. `94f44b03…` → `b4e5a8574352332c…`, 144 bytes longer. Three changes:
  - **A, close:** 18 words in place. The length, and with it the date, is written only when the "has changed" flag is set.
  - **B, update:** `UpdateResFile` calls a 32-word routine added at the end of the code. If the container changed and the fork is too short for it, the routine lengthens the fork. Without it a file that grew inside its last disk block would stay too short on disk until it is closed. It never shortens a fork, because the file is still mapped.
  - **C, attributes:** 14 words in place. The attribute byte is stored, and the file marked as changed, only when the value differs.
- **Checks:** input hash, every old word that is replaced, and output hash, for both ops.
- **Unit tests:** four refusal cases for op 59 and nine for op 60, a synthetic pass and a real-fork pass for each. The real-fork passes are skipped where the forks are absent.

## 4. Verification Matrix

All Copland runs: DingusPPC `pm7500`, 128 MB. The probe is a small 68K program. It creates resource files of known length, opens, reads, edits and closes them in different ways, and logs length and date after each step.

| Step | System 7.5.5 | Copland before | Copland with the fix |
|---|---|---|---|
| 2,982-byte fork while open | 2,982 | 4,096 | 2,982 |
| The probe's own fork while it runs | unchanged | lengthened | unchanged |
| Open for reading, close | date kept | **new date** (note below) | date kept |
| Open for writing, close, no edit | date kept | **new date** | date kept |
| `UpdateResFile` with no change | date kept | **new date** | date kept |
| Set the attributes to the same value | date kept | **new date** | date kept |
| Edit a resource, same size | new date | new date | new date |
| Add 500 bytes, after `UpdateResFile` | 3,506 | 4,096 | 3,506 |
| Add 500, 6,000 or 40,000 bytes, after the close | 3,506 / 9,006 / 43,006, contents match | the same | the same |

**Note on dates.** HFS dates count whole seconds, and the steps are about a second apart, so two equal dates can also mean two steps in the same second. In baseline run `20261221_225835` the read-only open moved the date by one second; in `20261221_231540` it fell in the same second as the step before. "Date kept" with the fix rests on the whole series: the date stays the same across every step without an edit and moves at the edit.

| Run / Task ID | Machine | Image | Verdict |
|---|---|---|---|
| `20261221_225835_X-EOF_copland_pm7500_slot2`, `20261221_231540_X-EOF_copland_pm7500_slot2` | `pm7500` | batch-6 image `6c128f5b…` | **FAIL (reproduces)** |
| `20261221_230111_X-EOF_copland_pm7500_slot2`, `20261221_231850_X-EOF_copland_pm7500_slot2` | `pm7500` | first candidate, without change C | lengths correct, dates not |
| `20261221_232159_X-EOF_copland_pm7500_slot2` | `pm7500` | second candidate, with change C | **PASS** |
| `20261221_234035_X-EOF_refppc` | System 7.5.5 | reference disk | reference answer |
| `20261222_010259_X-EOF_copland_pm7500_slot3` | `pm7500` | batch-7 staged image `6f0e4e59…` (gate) | **PASS** (gate): same lengths, date kept in every step without an edit |
| `20261222_011050_pm7500_b4b7_ia` | `pm7500` | batch-7 staged image + programs (gate) | **PASS** for Speedometer 3.06: it opens to its own start window; the "This application has changed since it was created" warning of batches 4 to 6 is gone (screenshot `speedometer306_2_plus10s.png`) |

- **Batch-7 gate (2026-12-21 23:53 to 2026-12-22 01:26, images `6f0e4e59…` / `2c73e4a1…` / `eabd3a12…`, three machines at once; `VERIFIED`):** CST 15/15 on `pm7500` (`20261222_010608_cst_pm7500_all`), 15/15 on `pmg3dt` (`20261222_005511_cst_pmg3dt_all`) and 13/13 on `pm7100` (`20261222_011127_cst_pm7100_all`); 72 of 72 task halts answered on each. WS-R gives 94 of 124 on each machine, with the same verdict, fault kind and stage as batch 6 in every case. A-01, A-03, A-10 and X-HCM pass on all three machines, A-05 and X-MDPC on `pm7500`, with no debugger message that batch 6 does not have. PowerPC programs on `pm7500`: SoundApp PPC and Navigator did not open in the gate's own run (`20261222_011050_pm7500_b4b7_ia`), most likely because the test's open keystroke was lost (`STRONGLY SUPPORTED`, screenshots), and the test did not notice. The test now checks each launch and tries up to three times. Repeated on batch 7 and on the batch-6 golden side by side (`20261222_015803_pm7500_b4b7_iav_b7`, `20261222_015809_pm7500_b4b7_iav_b6`), all six programs open on both, with identical debugger messages; the one difference is Speedometer, which starts and quits normally on batch 7.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) rows FBB-20 and FBB-16; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md).
- **Known limits (`VERIFIED`, older than this fix):**
  - System 7.5.5 lengthens the file as soon as a resource is added, Copland only at `UpdateResFile`.
  - When a file grows past its last disk block, Copland reports the length rounded up to the block until the file is closed (12,288 instead of 9,006 in the probe). The close sets the exact length.
- **Next failure:** FBB-14, FBB-21 and F-35 to F-38 stay open ([ledger](LEDGER.md)); capture runs for them follow this promotion.
