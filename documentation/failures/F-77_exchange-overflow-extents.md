# Copland D11E4 Beta B4 "Appalachia" — All-Machine HFSFileSystem Failure F-77 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F77-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`), DingusPPC.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia", batch 18 goldens). Fragment `System Libraries:HFSFileSystem`, data fork SHA-256 `0d4af9fa62d7849adffc572849453276a1b99a3f5fdc76f271649aabd4aebdcc`.  
**Status:** **FAILURE F-77 DISSECTED; REPAIRED IN B4 BATCH 19.** Found by reading, confirmed live. The final version of the repair (the one in the batch 19 images, `HFSFileSystem` `978c89df…`) passes the host test and passed nine live runs on 2026-12-25 (section 4); the gate's own file-exchange runs on the images: the exchange probe passed on all three machines at the first try; the fragmented-file run passed on all three at the second try (the first try used a probe that does not fragment files, so it did not test the repair): 10 files compared, 0 differing, 0 disk-check problems after each of three starts (section 4).

**Failure-series note:** number given by delegation on 2026-12-24 (the owner's permission to declare F numbers while away). Native HFS file system, so not FBB.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`).** After two files with more than three extents in a fork change places, both are damaged on the disk: each keeps its own further extents behind the other's first three. The guest stops at "SearchBTreeExtents: BTree Iterate Before Beg of File" / "Files: Unexpected error code in OSStatusToOSErr".
- **Cause (`VERIFIED`).** `ObjectExchange` swaps the three extents in each catalog record. The further extents are records of the extents file, keyed by file number, and are not touched.
- **Who has it.** Every published version up to and including B4 batch 18 (and every earlier build). **What a user may notice:** a program that saves a large, fragmented file by swapping it with a temporary copy can leave both files damaged: parts of one file's content under the other's name, space that no file owns, and a stop of the system or program with the message "SearchBTreeExtents: BTree Iterate Before Beg of File". A disk check finds the damage afterwards. Files in three pieces or fewer are not affected.
- **What remains.** There is no journal. If the power is cut (or the machine stops) in a short window while the two files change places, between the first block of the extents file written and the last block of the catalog file written, the disk can be left damaged in the same way. The window is short and bounded; only a journal or an ordered write would close it.
- **Repair (in the images from batch 19).** goldenpatch operation `hfsfs_exchange_moves_extents`: the records move with the contents.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Ruled-out hypotheses (`DISPROVEN`)

- *The damage comes from F-76's repair.* The reading was made from D11E4's own code, which calls nothing of the extents B-tree; the host test shows the same fault with F-76's operation alone for every shape with more than three extents, and none for three or fewer.

### 2.2 Live (`VERIFIED`)

"Exchange Probe", many-exchange variant with filler files between the appends, on disks with F-76's repair. Runs `20261224_232146_pmg3dt_many`, `20261224_232311_pm7100_many`, `20261224_233652_pm7500_many`. The disks passed `hfscheck` before; afterwards 9 problems each: both data forks allocated 73,728 / 81,920 bytes with extents covering 24,576 / 32,768, six orphaned overflow records, 24 allocation blocks marked used and owned by no file.

### 2.3 The code (`VERIFIED` by disassembly; code-section offsets)

`ObjectExchange` (`0x6170`–`0x6618`) writes the two catalog records with `CatalogReplaceRecord` at `0x64d4` and `0x64fc`, under the volume write lock taken at `0x6268`. The extents file is `*(*(volume+40)+20)`; its key is {length 7, fork type `0x00`/`0xFF`, file number, first block}, its record three extents. The B-tree routines (`BTSearchRecord`, `BTIterateRecord`, `BTInsertRecord`, `BTReplaceRecord`, `BTDeleteRecord`, `BTGetInformation`, glue at `0x21dac`, `0x21d4c`, `0x21e24`, `0x21f8c`, `0x21ecc`, `0x21aac`) are FSCommon's. In FSCommon, a search that finds nothing returns the search key in the result iterator, and "next" then returns the first greater record. Extend and truncate change the extents file under the volume lock alone; no separate lock was found.

Open forks hold only the three resident extents; further ones are looked up by the file number of the object the fork control block is on, so they follow once `SwapForkControlBlockLists` has moved the block. No other cached extent list was found (`STRONGLY SUPPORTED`).

## 3. Code, Shim, or Patch Changes

Operation `hfsfs_exchange_moves_extents` (after `hfsfs_exchange_drops_cache`; either order works, and it is also safe without it). The two catalog writes call new code, compiled from `tools/host/goldenpatch/ppc/hfs_exchange_extents.c` with `build.sh` into the committed `hfs_exchange_extents.h`, which records the compiler and the SHA-256 of each source. The operation checks the glue it calls, `ObjectExchange`'s code, `FlushExtents` and two of D11E4's uses of the memory pool's table-of-contents word (`code+0x1f4`, `code+0x2440`).

1. If no fork of either file has a third extent in its catalog record, only the two catalog writes are made; the extents file is not opened.
2. Otherwise both files' records (both forks) are read into memory, at most 1,024 together.
3. Before any change: enough free nodes in the extents file (records to insert + tree depth + 2) and a saved copy of the second catalog record.
4. Records that only one file has are inserted under the other number.
5. Records that both have with the same fork and first block are replaced in place with each other's extents.
6. The two catalog records are written. If the second write fails, the first file's record is put back here.
7. The old keys of step 4 are deleted.
8. The extents file is flushed with D11E4's `FlushExtents` (`code+0x1bee0`), and directly after it the catalog file with `SysBTreeFlush` (`code+0x1fdc8`), as the volume flush does at `0x1e81c`. The same pair follows the putting back when the extents tree was touched. Nothing is flushed when no fork has overflow records.

**Why both sets are read first, and no spare file number.** A record can never be inserted where the other file still has one, so shared keys are replaced from memory. A spare number would keep a copy on the disk during that step, but D11E4 does not flush between its writes and the cache writes in its own order, so the copy would not be certain to be there; it would cost three more passes over the tree.

**The flushes (`VERIFIED` by disassembly).** D11E4's three other changes of the extents tree (truncate, extend, replace; `0x19ee4`, `0x1a5b0`, `0x1b7ac`) each call `FlushExtents(volume)`, which runs `SysBTreeFlush` on the extents file: `BTFlushPath`, then `SysPathFlush` (`0x1fe6c`), which takes the file's write lock, calls `CacheFlushFork` and releases the lock on success and on error. None of the three flushes the catalog. Flushing the extents file alone would leave "extents exchanged, catalog old" on the disk until the next volume flush. So both are flushed, the catalog with the arguments of the volume flush (`*(*(volume+40)+0)`, `0x1e81c`).

- **The catalog file's lock is free there.** `ObjectExchange` and everything it calls in this library (14 functions) take only the volume lock and the two object lock chains; `CatalogSearchRecord`, `CatalogReplaceRecord` and its one caller, `ServiceUserRequest`, take no lock. `SysPathFlush` releases the lock it takes on both of its ways out.
- **No lock order arises between the two files.** Each flush takes and releases its own lock, so the two are never held together. The sequence differs from the volume flush, which does the catalog first and the extents file fourth.
- **The same entry exists elsewhere.** `ObjectDelete` holds the volume and an object write lock when it reaches `FlushExtents` (through `FileDeallocate`); `VolumeFlush` holds the volume write lock when it flushes the catalog. No existing caller flushes the catalog while holding object locks; this is safe because no function that takes a system file's lock (`SysPathCreate`, `Open`, `Close`, `Delete`, `Flush`, the mount's path opening, `FlushPath`) asks for the volume lock or a user object's lock, itself or through what it calls.

The results are not used. After step 7 the files are exchanged: an error there would make `ObjectExchange` skip `SwapForkControlBlockLists` and report a failure that did not happen; the blocks stay in the cache for the volume flush.

**Errors before the commit point.** The commit point is step 7 done. One failing call before it (too few free nodes: `dskFulErr`; no memory, or more than 1,024 records: `mFulErr`; a B-tree call or a catalog write: `ioErr`) puts the earlier steps back and returns the error; both files are then as before. File Synchronization removes its temporary file, leaves the older file as it was and counts an error (by reading). What the Finder and ClarisWorks do with such an error is `UNKNOWN`.

**Errors not covered.**

- A second failure while putting back (an error that stays, such as a pulled disk) is not handled: the calls' results are ignored, and the files can be left damaged.
- After the two catalog writes, `ObjectExchange` can still fail in `SwapForkControlBlockLists` and in releasing its locks. It then returns an error although the files are exchanged, and open forks may not have moved. D11E4 does the same; with this repair the moved overflow records are part of the state that is left.

**Limits (kept).** 1,024 records of both files together, about 1,500 fragments or more; beyond it `mFulErr`. The free-node test is strict (B-tree inserts can enlarge the extents file), so a nearly full extents file can give `dskFulErr` for an exchange that would have fitted. Both refuse before any change. The pairing of records is a linear search, so the time grows with the square of the record count.

**Locks, and readers that do not take them.** `ObjectExchange` holds the volume's write lock and both files' object write locks. Reads through the File Manager take the volume lock and wait. The cache's own lookup of a fork's blocks, used for mapped files and paging, goes through `HFSForkMapBlockProc` to `SearchBTreeExtents`, which takes none of these locks (`VERIFIED` by disassembly: no lock call on that path). A page read of a mapped file A or B, beyond its first three extents, can therefore meet the extents tree between steps 4 and 7 and be given the wrong blocks. Whether such a read can be scheduled in that window is `UNKNOWN`. D11E4's truncate and extend change the same tree under the same lack of exclusion.

**Read-only volume (`VERIFIED` by disassembly).** `ObjectExchange` takes the volume lock (`0x6268`) and calls `CheckVolumeLock` (`0x6290`), which returns `vLckdErr` for a volume locked in hardware or software, before the object locks, the catalog and the new code. Nothing in the extents tree is touched.

**Power cut.** There is no journal. D11E4 already has a window between its two catalog writes. A lookup takes the record with the greatest key at or below the block sought (`0x1b2c8`: "previous" after a search that finds nothing). A record inserted under the other file's number can therefore **shadow** that file's own record: after a cut, reads can go to the wrong blocks, and a later write can then overwrite the other file. Deleting the surplus records alone does not repair this.

| Cut after | State on the disk | Repair |
|---|---|---|
| step 4, or part of it | catalog old; surplus records under the other number, which can shadow real ones: wrong blocks or the guest stop | delete the surplus, then check both forks against their records |
| step 5, or between the two writes of one pair | shared keys partly exchanged or one record's old extents nowhere, surplus records as above | partly by hand, partly only from the bitmap |
| first catalog write | first file names the second's head blocks, as does the second; its own head extents are in no record | partly |
| second catalog write | catalog exchanged, old keys still there and able to shadow | delete the surplus, then check |
| step 7 | consistent in the cache | — |

Until step 8 the changes are in the cache. The page cleaner can write any of those blocks at any time, in any order, so a cut during steps 4 to 7 can leave any of these:

| State on the disk | Effect | Repair |
|---|---|---|
| nothing written | both files as before | none |
| surplus records under the other number (after step 4, or old keys not yet deleted after step 6), catalog old or new | they can shadow real ones: wrong blocks or the guest stop | delete the surplus, then check both forks against their records |
| shared keys partly exchanged (step 5), or one record's old extents nowhere | files damaged | partly by hand, partly only from the bitmap |
| one catalog record written | both records name one file's head blocks; the other's are in no record | partly |
| extents and catalog written in part | the two disagree | partly |

Step 8, in this order:

| Cut | State on the disk |
|---|---|
| during the extents flush | the tree partly written; the catalog old unless the page cleaner wrote it |
| between the two flushes | extents exchanged, catalog old: **both files damaged** |
| during the catalog flush | extents exchanged, catalog partly written |
| after the catalog flush | consistent |

**A short window remains.** It runs from the first block of the extents file written until the last block of the catalog file written. The flushes make it short and bounded; they do not remove it, and only a journal or an ordered write would. After a putting back the same pair follows, so the restored state reaches the disk together, with the same window.

## 4. Verification Matrix

| Check | What | Result |
|---|---|---|
| `tests/unit/test_goldenpatch_hfs_exchange.c` | the patched code in a PowerPC interpreter against a model of the extents file (key order, search answers, free nodes); 11 shapes of 0 to 90 extents, data and resource forks, one file only, both with the same first blocks, two exchanges each | with F-76 alone 9 shapes fail; with both operations 0 faults, in either order |
| same | each failable call failing in turn (the largest shape tried), too few free nodes, 1,030 records | error returned, both files as before; a failing flush (either one) changes nothing in the result; both flushes follow every change of the tree, extents first, once each; no flush without overflow records |
| same, this operation without F-76 | 11 shapes, the failing calls, a failing second catalog write | 0 faults; without the restore of step 6, 10 of the 11 shapes fail the second-write case |
| `unit_goldenpatch_generated_header` | the header's recorded source hashes against the sources | pass; fails when a source is changed |
| `make check` | 2026-12-25 | 687 of 687 (124 skipped, as before) |

**Live (`VERIFIED`), with the final version of the repair** (the one in the batch 19 images, `HFSFileSystem` `978c89df…`): nine runs on 2026-12-25 between 01:20 and 01:39, three kinds on each of `pm7500`, `pm7100` and `pmg3dt`: a file in one piece (one start), fragmented files with about 60 overflow records (three starts) and the exchange probe (three starts). All nine passed: the contents were right in every comparison, and `hfscheck` found 0 problems after every start (21 checks in all). The runs also record the extents tree's node count and depth. An earlier version of the repair, before the review's changes (flush, putting the first record back, pinned values), had passed nine runs of the same three kinds the same day. The gate's own file-exchange runs on the images: the exchange probe passed on all three machines at the first try; the fragmented-file run passed on all three at the second try (the first try used a probe that does not fragment files, so it did not test the repair): 10 files compared, 0 differing, 0 disk-check problems after each of three starts.

**Not tested:** node splits and merges by the host test (they happen inside FSCommon; the model has no nodes); a mapped or paged read during an exchange; power cuts.

Resulting data fork SHA-256 and golden hash: see the commit's test pins (`PM7500_GOLDEN_SHA256` = `2ab0ba5c…`, 144 operations on the batch 18 base).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, index link, development log and current status (source tree only).
- Next: the `med10` runs on all three machines.
