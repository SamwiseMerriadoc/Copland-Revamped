# Copland D11E4 Beta B4 "Appalachia" — Power Mac 7100 Failure F-46 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F46-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7100/80 (`pm7100`, NuBus, no Open Firmware, ROM `9B7A3AAD`) under DingusPPC, 136 MB. The code is the Finder's, so the fix ships on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). The Finder's data fork in the batch-10 goldens is `094c654efd30d578…` (D11E4 `96ec7d7b…` plus the earlier op `finder_about_enable`).  
**Status:** **FAILURE F-46 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a Power Mac 7100 starts Copland once; its second start stops at the blinking floppy. The Finder erases the disk's start folder number at every start. It now keeps the number when it names the folder Copland itself starts from. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC program of the system.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With the same disk and the same PRAM, the first start of a Power Mac 7100 reaches the Finder and the second one shows the floppy with the question mark. Nearly every earlier 7100 test began with a fresh copy of the disk, so this was not noticed. One run had shown it: on 2026-12-19 a *Restart* from the menu ended at the same floppy, with the cause left open ([recheck](../testing/PM7100_Shut_Down_Restart_Recheck_2026-12-19.md)).

**Root cause (`VERIFIED`, disassembly and disk contents).** An HFS volume names its start folder twice in the volume header: `drFndrInfo[0]` for the classic system and `drFndrInfo[5]` for Copland. The 7100's ROM uses the first one. Our disks hold only Copland, so both name `Mac OS Folder`. At each start the Finder checks that the first number leads to a System 7 System file and a System 7 Finder. Copland's own files have other types, so the check fails and the Finder writes 0.

**Fix (`VERIFIED`).** New `goldenpatch` op `finder_keep_start_folder`: the first number also counts as valid when it is the same folder as the second. The 7100 then starts twice in a row, and the volume header is unchanged afterwards.

**Who else is affected.** The Power Mac 7500 and the beige G3 start through Open Firmware and do not read the number, so they never showed the failure. A Mac of that kind that loses its settings memory after Copland has run once would need the number (`STRONGLY SUPPORTED`; not tested). Disks made by Power Patcher 0.3 for NuBus machines contain the same Finder code and very likely fail the same way (`STRONGLY SUPPORTED`; not tested on a disk made by that version).

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of the Finder.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The new disk driver causes it."** The failure was first seen on a scratch disk with our own disk loader. `DISPROVEN`: the batch-10 golden, with the usual drivers, fails in the same way (`20261222_135146_cmp_start1`, `20261222_135249_cmp_start2`).
- **"The start program's name in the boot blocks decides it."** The Finder's check has one exception: it accepts any folder if the boot blocks name a start program other than the Finder. A disk whose boot blocks say `Mac OS Loader` still lost its number (`20261222_140500_cmp_start1`), with the boot blocks intact afterwards. `DISPROVEN` as a fix. The exception reads the boot blocks with `PBReadSync` on the disk driver; that this call gives no boot blocks on Copland is `STRONGLY SUPPORTED`, not measured.

### 2.2 What Changes on the Disk (`VERIFIED`)

| `drFndrInfo` | [0] | [1]–[4] | [5] | [6], [7] |
|---|---|---|---|---|
| before start 1 | 16 | 0 | 16 | 0 |
| after start 1, batch 10 | **0** | 0 | 16 | 0 |
| after start 1 and start 2, with the fix | 16 | 0 | 16 | 0 |

16 is the catalog number of `Mac OS Folder`. Putting the 16 back by hand before the second start makes that start succeed (`20261222_135532_cmp_start2`), so the cleared number is the whole cause.

The clearing itself had been noted during the Alpha stage (patch P4), without its cause and without the effect on a machine that starts from it.

### 2.3 The Finder's Check (`VERIFIED`)

`TDisk`'s constructor (code+0x42FCC) calls `VerifySystemFolder` (code+0x498A0) twice, for version 0 (`drFndrInfo[0]`) and then for version 1 (`drFndrInfo[5]`). For each version it looks for two files with creator `MACS`:

| Version | System file type | Finder type |
|---|---|---|
| 0, the classic system | `zsys` | `FNDR` |
| 1, Copland | `xsys` | `ƒNDR` |

If one is missing and the boot-block exception does not apply, it calls `SetSystemFolder(0, version)` (code+0x49A1C), which writes 0 into that version's number only. This is sensible on Apple's own setup, where a System 7.5 folder and a Copland folder share one disk. On a disk with only Copland it removes the number the 7100 needs.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **`goldenpatch` op `finder_keep_start_folder`** (`tools/host/goldenpatch/stage4b.c`), after the F-38 op. It rewrites 25 words of `VerifySystemFolder` in place, code+0x498B8 to +0x49918. The Finder does not grow.
- **The added step:** for version 0, ask `SystemDirID` for version 1 as well; if both name the same folder, leave without clearing.
- **Where the room came from:** two reloads of registers that still hold the arguments, the linker's no-ops after three calls, and three pairs of instructions that have a one-word form. The original checks follow unchanged, moved up.
- **Unchanged:** version 1, a version 0 folder of its own (a disk that also holds System 7), and the boot-block exception.
- **If the Copland folder itself is invalid:** its number is cleared by the second call, as before. The first number then differs from it and is cleared at the next start.
- **Checks:** the input hash, all 25 old words and the output hash (`094c654e…` → `ae7f36aea568f9bb…`).

## 4. Verification Matrix

All runs: DingusPPC `pm7100`, nothing typed, no key held. The second start uses the first start's disk and PRAM.

| Run / Task ID | Disk | Log signature | Verdict |
|---|---|---|---|
| `20261222_135146_cmp_start1`, `20261222_135249_cmp_start2` | batch-10 golden `70b8150f…` | start 1 Finder, start 2 blinking floppy | **FAIL (reproduces)** |
| `20261222_135428_cmp_start1`, `20261222_135532_cmp_start2` | scratch disk with our own loader, number put back by hand between the starts | Finder, Finder | cause confirmed |
| `20261222_140500_cmp_start1`, `20261222_140601_cmp_start2` | the same loader, other start program name in the boot blocks | Finder, blinking floppy | **FAIL** (hypothesis disproven) |
| `20261222_141357_cmp_start1`, `20261222_141457_cmp_start2` | batch-11 candidate `69bcf9c7…` | Finder, Finder; `drFndrInfo` (16,0,0,0,0,16,0,0) after both | **PASS** |
| `20261222_145759_cmp_20261222_145759_restart_b10control` | batch-10 golden `70b8150f…` | Restart from the Finder's menu; the blinking floppy in all 14 pictures up to 140 seconds later; `drFndrInfo` (0,0,0,0,0,16,0,0) | **FAIL (reproduces)** |
| `20261222_144755_cmp_20261222_144755_restart_b11` | batch-11 candidate `69bcf9c7…` | Restart from the Finder's menu; Finder back within 20 seconds; `drFndrInfo` (16,0,0,0,0,16,0,0) | **PASS** |

- **Off the emulator:** the old and the new function were run side by side with their callees replaced by stubs, 576 combinations of folder numbers, file checks and versions. They differ only when the version is 0 and both numbers are the same and not 0.
- **Unit tests:** refusals (wrong hash, wrong word, wrong result), a synthetic pass, and a pass on the real fork, skipped where the fork is absent.
- **Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once):** two starts in a row again reach the Finder (`20261222_143210_cmp_start1`, `20261222_143310_cmp_start2`); CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252.
- **Restart was the first sighting:** on 2026-12-19 the same menu command ended at the blinking floppy (`20261219_181324_restart_dbg_pm7100`, [recheck](../testing/PM7100_Shut_Down_Restart_Recheck_2026-12-19.md)). A Restart is a second start, so the same cause applies.
- **Not tested:** a real Power Mac 7100.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-46; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **To watch (`HYPOTHESIS`):** `drFndrInfo[0]` used to be 0 after the first start and now stays set. Other Finder code that asks for the version 0 folder (moving or deleting files, folder kinds) now gets the Copland folder there.
- **Test rule from this failure:** a start test on a new disk is two starts in a row, not one. The gate has the job from batch 11 on.
