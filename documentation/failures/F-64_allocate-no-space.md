# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-64 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F64-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds carry the same library: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. Seen and measured on the 7500; the repair was tested on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"); library `Files` `a263e53f4f037166…` as in batches 11 to 13, `30c3e5cc2f3a5651…` after this repair. Candidate disks of batches 14 + 15: `pm7500` `f5bff4859321edff404aaf59825c788baa01e32c7016aba4de0a263046f0d221`, Beige G3 `c9b4fb4caa37b5bd9c26bfb88607cc2c7f4e40abfbd221793deb0938e58930aa`, `pm7100` `d76142f988b23c8d81e7981e0ce77c392ccb94b3a1e76fe61849bd02e5fb96ae`.  
**Status:** **FAILURE F-64 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program was told that the disk is full when it was not. Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23. It is an F-series failure because the defect is in Copland's own File Manager.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** BBEdit 4.0.4 cannot save a document that has grown a little: "There is no space left on the destination disk", on a disk with plenty of room. In the test program, 19 of 51 calls gave the wrong answer on the unchanged disk (16 of 42 `Allocate` calls and 3 of 9 `AllocContig` calls).

**Root cause (`VERIFIED`).** A file takes up whole blocks on the disk, so its last block usually has unused room. A program reserves space with `Allocate`. Copland takes the unused room into account when it asks the disk for more, and then wrongly subtracts it from what it was given. The rest looks smaller than what the program wanted, so the call reports "disk full" (−34), although the space has been reserved.

**Who is hit (`STRONGLY SUPPORTED`).** Any program that reserves space before it writes and takes the answer seriously. `AllocContig` has the same defect (`VERIFIED`: 3 of its 9 test calls failed the same way).

**Fix (`VERIFIED` on the three machines).** The room is no longer subtracted. Two words in `Files`. On the System 7.5.5 reference machine the same test gave the same answers as the repaired Copland (as recorded 2026-12-23, with the limit in section 4).

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Files`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The disk really is short of space."** `DISPROVEN`: the space was reserved by the very call that reported the error (the file grew by a block, for example `phys 4096 -> 8192`, with `err=-34`).
- **"BBEdit asks for too much."** `DISPROVEN`: it asks for the size of the text. Its save is `FSpOpenDF`, `GetEOF`, `Allocate` (text size), `SetEOF` (0), `FSWrite`, and it gives up on any error of `Allocate`.
- **"It has to do with Shut Down."** `DISPROVEN`: it was met while testing [F-58](F-58_shut-down-asks-to-save.md), but a plain Save shows it as well.

### 2.2 One Subtraction Too Many (`VERIFIED`, disassembly)

`AllocateCommon` (code+0x13E40) does the work for `Allocate` and `AllocContig`.

1. *Slack* = blocks taken up by the file minus its length.
2. It asks the file system for "wanted + slack", counted from the end of the file. That is right: the slack is there already, and "wanted" comes in new blocks behind it.
3. The HFS file system answers with the growth of the blocks taken up. The slack is not in that number.
4. From code+0x141FC on, the slack is subtracted from this answer all the same.
5. The result is less than what was wanted, so code+0x14264 sets −34.

Example from the test: a file of 1 byte in a block of 4,096 has 4,095 bytes of slack. The program wants 500 bytes. The file gets a second block, a growth of 4,096. Minus the slack that leaves 1, and 1 is less than 500: "disk full", although the block was reserved. On the unchanged disk the log shows `Allocate eof=1/0 want=500 err=-34 got=1 phys 4096 -> 8192 (+4096)`.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `files_allocate_count`** (`tools/host/goldenpatch/stage4b.c`), two words:
  - code+0x14104, `80E1003C` to `9081008C` (`stw r4,140(r1)`): the slack is set to 0 after the request has used it. `r4` is 0 at this point.
  - code+0x14108, `81070008` to `81050008`: the next load takes the same pointer from `r5`.
- `Files` is `30c3e5cc2f3a565157f0c44411160d2ece6813f273893b340c4a6eedba4bac2c` afterwards (input `a263e53f4f037166273fd4847ec26e0a2ca90dce61b55d69da154ff78bd57a27`, the output of `files_async_record_release`). No later operation of batches 14 + 15 changes this library (`STRONGLY SUPPORTED`: each operation checks the hash it expects; the library was not read from the final images).
- **Checks:** the hash of the library before and after, the two old words and five words around them (context).
- **Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`): refusals for a wrong input, a wrong word, wrong surroundings and a wrong result; a second run changes nothing; a pass on a made-up library, and one on the real file, skipped where it is absent.

## 4. Verification Matrix

The test program (`AllocProbe`) makes 51 calls: 42 `Allocate` calls (files of 0, 1, 500, 4,095, 4,096, 4,097 and 8,000 bytes, each asked for 1, 500, 501, 4,096, 5,000 and 40,000 bytes) and 9 `AllocContig` calls. A call counts as wrong when it reports an error or returns fewer bytes than asked for. The answers were not compared with a table written down beforehand.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261223_044422_pm7500` | `pm7500` | a test disk without this repair | `ALLOC bad=19` of 51 calls | **FAIL (reproduces)** |
| `20261223_044450_pm7500` | `pm7500` | the same with this repair | `ALLOC bad=0` of 51 | **PASS** |
| `20261223_044031_bbedit` | `pm7500` | the same with this repair | BBEdit saves the changed document (as recorded in the session notes) | **PASS** |
| `20261223_044636_bbedit` | `pm7500` | the same with this repair | BBEdit and SimpleText both ask and save at Shut Down, then the Mac switches off (as recorded) | **PASS** |
| System 7.5.5, 2026-12-23 09:31 (reference-machine record) | Power Mac reference machine | System 7.5.5 | 51 of 51 calls answer like the repaired Copland | **PASS (reference)** |
| Final gate, job `alloc`: `20261223_184725_pm7500`, `20261223_184427_pmg3dt_2`, `20261223_184203_pm7100` | all current builds | candidates `f5bff485…`, `c9b4fb4c…`, `d76142f9…` | `ALLOC bad=0` on all three: 42 `Allocate` and 9 `AllocContig` calls, every one `err=0` with at least the asked count; 0 nub events; `END reached` | **PASS** (3 of 3) |
| Final gate, CST (`20261223_180358_cst_pm7500_all`, `20261223_180110_cst_pmg3dt_all`, `20261223_180300_cst_pm7100_all`) and WS-R (`20261223_175815_cst_pm7500_only_1_2_3`, `20261223_175917_cst_pmg3dt_only_1_2_3`, `20261223_180016_cst_pm7100_only_1_2_3`) | all current builds | candidates | CST `VERDICT PASS` on all three; WS-R 126 of 126 on each | **PASS** |
| Final gate, jobs `can-bbedit-save-shutdown` (`pm7500`, 19:44 to 19:48) | `pm7500` | candidate `f5bff485…` | BBEdit saves at Shut Down: the document reads back as changed, "after save: WENT DOWN (expected)" (`po_shut_down`) | **PASS** |

- **About the final gate:** 134 jobs between 2026-12-23 17:49 and 20:38; 129 judged `ok` by the script, 5 `BAD`: the three `f67` jobs and `bbz` were judged `PASS` by hand (a wrong file path in the gate script, and a harness message); `snd-quit` on `pmg3dt` hung once with six emulators running and passed three repeats (see [F-62](F-62_shared-sound-output.md)). The three disks did not change during the gate.
- **A limit of the comparison:** the System 7.5.5 disk has blocks of 24 KB. The cases of 4,096 and 5,000 bytes, which differ on blocks of 4 KB, cannot be told apart there.
- **A limit of the gate:** the final gate does not run BBEdit's plain Save without Shut Down; the `alloc` job and the Shut Down job above stand for it.
- **Debug messages seen, cause `UNKNOWN`:** every BBEdit run of the final gate (the save run and the three Cancel runs; 44 to 83 lines each) shows debug messages "Files: Unexpected error code in OSStatusToOSErr", also in runs that do not save. No SimpleText or ResEdit run shows them. They were not traced here, and it is not known whether batch 13's disk shows them too.
- **Not tested:** real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-64; `CHANGELOG.md`; [documentation index](../README.md) (Failures table). The existing `CHANGELOG.md` line "Allocate slack count" carries no failure number.
- **Related:** [F-58](F-58_shut-down-asks-to-save.md), whose test led to it.
- **Next failure:** [F-65](F-65_user-activity-never-returns.md), a power call that never returns.
