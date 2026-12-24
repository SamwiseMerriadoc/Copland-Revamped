# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-54 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F54-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The fault was reproduced on the 7500 only; the repair was tried on all three. Guest RAM of the gate runs: 128 MB (`VERIFIED`: the emulator arguments in each run's `dingusppc.log` and `ram_mb` 128 in its `result.json`; `pm7500` and `pmg3dt` one 128 MB bank, `pm7100` two banks of 64 MB; checked on the shutdown runs of all three machines).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), candidate disks of batches 14 + 15: `pm7500` `f5bff485…`, `pmg3dt` `c9b4fb4c…`, `pm7100` `d76142f9…` (SHA-256 prefixes); library `HFSFileSystem` (System Libraries).  
**Status:** **FAILURE F-54 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-22. Repair chosen by her on 2026-12-23: "write the mark at the end; the next change to the disk removes it" (option A of her decision list).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** After Shut Down or Restart the start-up disk is not marked as cleanly closed. The Master Directory Block (MDB) of the volume has attribute bit 0x0100 ("unmounted cleanly"). Every start clears it, and the end of a session never sets it again. A system that reads the disk afterwards may take the missing mark for a power failure (`HYPOTHESIS`: the development log says System 7.5.5 and Linux do; not yet run here).

**Cost (`VERIFIED` in four runs, not exhaustive).** No data was lost in the four runs of 2026-12-22 on the 7500 (a file made about 1 s before Shut Down was on the disk; `fsck.hfs -n -f` clean). Not tested then: an open file with unwritten data, the G3 and the 7100, another system mounting the disk. Copland itself starts the same with or without the mark (ledger statement; its own check of a writable start-up volume at every mount is described in the development log).

**Root cause (`VERIFIED`, code and live runs).** The Finder's `ShutDownApplication` calls `TDisk::Flush`, then `PBUnmountVol`, ignores the result and switches off. `VolumeUnmount` in `HFSFileSystem` flushes the volume, then asks `IsVolumeQuiescent` whether every object has an empty fork queue. At Shut Down 421 of 694 objects have open forks (virtual-memory files, libraries, fonts, the System file, the Finder). So the call stops with result `0xF5000903` ("busy") at code+0xDAB8, before the code at code+0xDAF0 that would set the bit.

**Fix (`VERIFIED` on all three machines).** At that busy exit the library now flushes once more, writes the MDB to the device with the bit set, and leaves the volume's record in memory without the bit. The next block written to that volume takes the bit off the disk again first. The bit is therefore on the disk only while nothing has changed it since the flush. This is a deviation from D11E4, by the owner's choice.

**Still open.** Taking the bit off can fail with an I/O error (a dying disk): the write then goes on and the mark stays (`VERIFIED` as a design point in review, no live test). Which of the 421 open objects is the one that makes the volume busy: UNKNOWN. Comparison with System 7.5.5 (what its unmount does and when it sets the bit): not yet run.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The disk is modified at Shut Down, so the date shows it."** `DISPROVEN` as a sign: the volume's modification date (`drLsMod`, VCB+14) never moves in these runs, with or without a change; the write counter (`drWrCnt`) does (7 before, 205 after in the first run of 2026-12-22).
- **"Only the end-user disk does it."** `DISPROVEN`: the same on the end-user and the developer disk (4 runs on the 7500).
- **"Data is lost."** `DISPROVEN` in the four runs above (see section 1); not proven for open files with unwritten data.

### 2.2 What the Unmount Does (`VERIFIED`, disassembly and live reads of the MDB)

- Every mount clears bit 0x0100 of `drAtrb`: before the first start `0x0100`, after it `0x0000`.
- `VolumeUnmount` at Shut Down and Restart stops with `0xF5000903` at `IsVolumeQuiescent` (+0xEBF0) before the code at +0xDAF0 sets the bit again. The cheapest place for a repair is the branch at +0xDAB8 (to +0xDCD0, the busy exit).
- `VolumeFlush_CBFields` (code+0x1E448) walks every open fork (`FlushForkFileCB`) and then writes the MDB into the cache (`FlushMDB`). So a file that grew while open is in the catalog before the mark. D11E4 calls it at +0xDAFC under the same locks.
- The Finder ignores the refusal, so the user sees nothing.

### 2.3 Why the Mark Cannot Simply Stay (`VERIFIED`, design reasoning and host tests)

Catalog, extents and the allocation bitmap reach the disk without first merging the MDB. So a mark written once at the end would stay on the disk after a later write that never touches the MDB. Hence both block-write procedures of the volume (`HFSWriteBlockSGProc`, code+0x1C48C, and its asynchronous twin, code+0x1C5A0) get a guard that reads the MDB, takes the bit off and then lets the write go on.

### 2.4 A Side Effect Found in the Put Away Test (`VERIFIED`)

A refused Put Away of a second disk reaches the same busy exit. So the mark is also set on a disk that stays in use. The next change to it takes the mark off (section 4, `putaway` runs). That is why the owner's rule ("the next change removes it") had to be proven on a second disk, not only at Shut Down.

## 3. Code, Shim, or Patch Changes

Zero changes to the Finder. One `goldenpatch` operation, `hfsfs_busy_unmount_mark`, in the library `System Libraries:HFSFileSystem` (`tools/host/goldenpatch/stage4b.c`). Local commits `f38a6ca` and `113993c` on the candidate tree (the same change, rebased on batch 13).

- **Input / output hash of the library** (from the source): input `af786f5470512f48afb19b81567dd6ec3a8c4e41571e7612dd9e2ba6888ff6dc`, output `104437786d44c99986e89fb6867e344f27f2493d6271b1ae86e9e05bcaedf534`.
- **The busy exit (code+0xDAB8 → 0xDCD0):** new code appended to the library. It does nothing, and the call ends busy as before, in these cases: a locked or read-only volume, a volume with a "No Copland Mount" marker, any error on the way (read of the MDB, wrong signature, write, flush), or more than eight volumes marked at once. Otherwise it merges and flushes once more, writes the 512-byte MDB to the device (block 2 as `ReadMDBRaw` reads it) with `drAtrb | 0x0100`, flushes the connection, and remembers the volume in one of 8 new data words. The volume's record in memory (`vcb+142`) keeps the bit off.
- **The guard of the two write procedures** (first word of each replaced by a branch): if the volume is remembered, the MDB is read from the device, bit 0x0100 is cleared and written back, the volume is forgotten, and the original write goes on. A failure here lets the write go on and the mark stays (see section 1, "Still open").
- **Host tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`): the operation on a synthetic and on the real library (`hfsum_patch_ok`, `hfsum_real_ok`), the rules (`hfsum_rules`), a second run (`hfsum_twice`), refusals with a wrong hash, result, busy state, procedure and async twin (`hfsum_wrong_*`), and the new code run word by word with one injected fault per rule. Test counts of the candidate: `make check` 505 of 505 (log note of 17:36 for the candidate with the Window Manager repair). At review on 2026-12-23 10:46 (batch-15 tree before the rebase): 433 of 433.

## 4. Verification Matrix

All 12 gate jobs of the final gate of 2026-12-23 (17:49 to 20:38, candidate disks above, local run `gate8`) ran once and ended `PASS`; none was repeated. "Boot" is the start-up disk; "second" is a 40 MB disk with SimpleText, mounted beside it. The test reads the MDB ten times a second and logs every change of the bit. `hfscheck` found 0 problems on every disk read back (on the second disks it adds one harmless note about a nonzero start-block field in one file record). The `0x0451` debug messages in the `second` and `putaway` jobs are `aedm` asserts of the Apple Event layer that come at every program open and Put Away (also in batch-13 logs); no `0x044d` task exception occurred in any F-54 job (counted in the logs).

**Before (reproduction of 2026-12-22, `pm7500`):** runs `20261222_204900`, `20261222_205200`, `20261222_212719`, `20261222_212940` (from the ledger; the logs of these runs were not read): Shut Down leaves bit 0x0100 off, in 4 of 4. Later check on a copy of the disk: bit 0x0100 before the first start, 0x0000 after it and after Shut Down.

| Run / Task ID (local run) | Machine | Case | Log signature (bit history of the MDB) | Verdict |
|---|---|---|---|---|
| `20261223_183704_pm7500_shutdown` | `pm7500` | Shut Down from the menu | boot: 0 → 1 at the chosen Shut Down; final `drAtrb=0x0100`; 0 problems | **PASS** |
| `20261223_185129_pmg3dt_shutdown` | `pmg3dt` | the same | boot: 0 → 1; final `0x0100`; 0 problems | **PASS** |
| `20261223_192449_pm7100_shutdown` | `pm7100` | the same | boot: 0 → 1; final `0x0100`; 0 problems | **PASS** |
| `20261223_184005_pm7500_restart` | `pm7500` | Restart | boot: 0 → 1; the log says "no new mount seen": the 7500 stays dark after any restart in this test set-up (known limit, see F-58). Final `0x0100` | **PASS** for the mark; the new mount is not shown |
| `20261223_185315_pmg3dt_restart` | `pmg3dt` | Restart | boot: 0 → 1; "no new mount seen"; why the G3 shows none: UNKNOWN | **PASS** for the mark; the new mount is not shown |
| `20261223_192830_pm7100_restart` | `pm7100` | Restart | boot: 0 → 1 (19:30:18) → 0 (19:30:24): the restarted system mounted the disk and took the mark off, as it must | **PASS** |
| `20261223_184235_pm7500_second` | `pm7500` | Shut Down with a program from "Second" open | boot 0 → 1 and second 0 → 1 (at the same second); both final `0x0100` | **PASS** |
| `20261223_185742_pmg3dt_second` | `pmg3dt` | the same | boot and second 0 → 1; both final `0x0100` | **PASS** |
| `20261223_193009_pm7100_second` | `pm7100` | the same | boot and second 0 → 1; both final `0x0100` | **PASS** |
| `20261223_190541_pm7500_putaway` | `pm7500` | Put Away of "Second" while its program is open, then a new folder on it, then a hard stop | second: 0 → 1 at the refused unmount (`drWrCnt` 30), → 0 when the folder is made (`drWrCnt` 32); folder present on the disk read back; final second `0x0000`, boot `0x0000` | **PASS** |
| `20261223_190249_pmg3dt_putaway` | `pmg3dt` | the same | second: 0 → 1 (30) → 0 (32); folder present | **PASS** |
| `20261223_193254_pm7100_putaway` | `pm7100` | the same | second: 0 → 1 (30) → 0 (32); folder present | **PASS** |

Earlier runs on earlier disks (pm7500, batch-15 tree of 11:22, before the merge of 13:06, local run `f54`): `20261223_113540_pm7500_shutdown` PASS, `20261223_113842_pm7500_restart` PASS, `20261223_121733_pm7500_second` PASS. The first `putaway` runs there were INVALID (`20261223_121434`, `20261223_122031`, typed keys hit the wrong window; the pointer never reached the disk's icon). In the first gate passes the putaway job was BAD = INVALID twice (pm7500 at 14:55, pmg3dt at 15:08, on the earlier gate) until the test script was corrected: it did not answer "Are you sure you want to remove the disk" and the refusal alert swallowed the next keys; the folder was made on the wrong disk. These were faults of the test, not of the repair. The point "the next change takes the mark off after a refused Put Away" was first proven on the 7100 at 15:46 and then in the final gate on all three.

**Not run:** an open file with unwritten data at Shut Down; a real Mac or Linux mounting the disk afterwards; a disk that fails while the mark is taken off; more than eight volumes; the comparison with System 7.5.5: not yet run.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and the `documentation/README.md` index row of F-54 (in `F-54.rows.md`); development log entry of 2026-12-23 exists in the candidate tree ("F-54: the cleanly closed mark at Shut Down").
- The Finder's "Shut Down" path is [F-58](F-58_shut-down-asks-to-save.md): both repairs act on the same Shut Down.
- **Next:** none isolated by this work. Open points: which object makes the volume busy; the I/O-error case; the comparison with System 7.5.5.
