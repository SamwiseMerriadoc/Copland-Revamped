# Copland D11E4 Beta B4 "Appalachia" — All-Machine HFSFileSystem Failure F-76 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F76-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`), DingusPPC.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia", batch 18 goldens `3ca09ba8…` / `909633cb…` / `f645cfd9…`). Fragment `System Libraries:HFSFileSystem`, data fork SHA-256 `0d4af9fa62d7849adffc572849453276a1b99a3f5fdc76f271649aabd4aebdcc`, the same on all three.  
**Status:** **FAILURE F-76 DISSECTED; REPAIRED IN B4 BATCH 19** (`VERIFIED` live on test disks on all three machines; the batch 19 gate on the images: the exchange probe passed on all three machines at the first try, the ClarisWorks save run on all three, File Synchronization on all three (the beige G3 at the second try, see the development log)).

**Failure-series note:** number given on 2026-12-24 under the owner's permission to declare F numbers while away. It is not an FBB failure: the fault is in the native HFS file system.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`).** After two files change places (`FSpExchangeFiles`, `PBExchangeFiles`, `FSObjectExchange`), reading one of them returns the other content, or a mix, if its blocks had been read before. It is wrong at once, after `FlushVol` and after 30 seconds, and right again after a restart, except where a write followed the exchange: there the wrong bytes reached the disk.
- **Cause (`VERIFIED` by disassembly, supported by the live runs).** `ObjectExchange` swaps what the two catalog records say each file holds. The disk cache keeps blocks of closed forks under the file number, and nothing drops them: `CacheTrashForkBlks` walks only the queue of a current open.
- **Who has it.** Every published version up to and including B4 batch 18 (and every earlier build). **What a user may notice:** a program that saves by swapping two files (a safe save) can show the old content of the file at once, until the next start; and if the program writes into that file before the next start, the wrong bytes are saved. File Synchronization, which wrote a second time after the swap, could write the wrong content onto the other folder.
- **Repair (`VERIFIED` live; in the images from batch 19).** goldenpatch operation `hfsfs_exchange_drops_cache`: before the swap, both forks of both files are flushed and dropped from the cache.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Ruled-out hypotheses (`DISPROVEN`)

- *Only the second writer of File Synchronization is affected.* The published File Synchronization wrote the content a second time after the exchange; the probe shows that a plain exchange with no second write already reads wrong (run `20261224_222832_pm7500`).
- *Only the classic (68K-style) API is affected.* A native probe that calls `FSObjectExchange` directly read 8 of 8 forks wrong on all three machines (`20261224_222832_pm7500_native`, `20261224_222906_pm7100_native`, `20261224_223050_pmg3dt_native`).

### 2.2 Mechanism (`VERIFIED`, code-section offsets of `HFSFileSystem`)

| Offset | What it does |
|---|---|
| `0x6170`–`0x6618` | `ObjectExchange`: checks, volume write lock (`0x6268`), both catalog records read, the fork fields swapped, both records replaced (`0x109a4`, at `0x64d4` and `0x64fc`) |
| `0x5b74` | `SwapForkControlBlockLists`: moves the open forks' control blocks to the other object |
| `0x1d6f0` / `0xaff0` / `0xb1a8` | `FlushForkFileCB`, `GrabOpenCBs`, `CleanUpOpenCBs` |

The cache key is (volume, file number, fork tag, block). `CacheCloseFork` keeps a closed fork's blocks; operation 39 (`fscommon_trash_closed_buffers`) lets `TrashBlockRange` reach them, but `ObjectExchange` never asked for it. The file number stays with the name, so the retained blocks answer for the new content.

### 2.3 Live picture on the published builds (`VERIFIED`)

"Exchange Probe" (a PowerPC program; `PBExchangeFiles` and `FSpExchangeFiles`), five sizes from 100 to 90,000 bytes. Runs `20261224_222832_pm7500`, `20261224_222846_pm7100`, `20261224_222946_pmg3dt`, the same picture on all three:

- 270 judged fork reads, 76 marked WRONG. **4 of the 76 were a mistake of the probe** (it expected a reference that was open during the exchange to keep reading its old content; it follows the content to the other file). **The honest count is 72 wrong reads.**
- Wrong: forks read before the exchange (at once, after a flush, after 30 s), after deleting the other file, through `PBExchangeFiles`, after closing and opening again, and after a ten-byte write.
- Right: forks not read since the start, forks written again in full after the exchange, and everything after a restart **except** the two data forks that had the ten bytes written into them: they stayed wrong on the disk (lasting damage).
- No kernel event and no exception in any start.

### 2.4 Open references (`STRONGLY SUPPORTED`; documentation is silent)

The local Apple documents do not say what a reference that is open during an exchange reads. `Files.h` has no comment on it; the D11E4 "File Navigation and Access" document (19960430, `FSObjectExchange`) says fork properties and modification date are swapped and each file keeps its persistent reference; classic Inside Macintosh: Files is not among the local documents. That the reference follows the content rests on D11E4's own code (`SwapForkControlBlockLists`, and `.debug::FCBExchangeRefs` in the Files library). A run on the System 7.5.5 reference would settle what 7.5.5 does.

### 2.5 Further faults in the same function (found by reading, not seen live)

1. **A fork open with unwritten lengths.** The swap words were taken from the catalog, which may be behind an open fork; `SwapForkControlBlockLists` then writes the open fork's lengths into the record that describes its content after the swap. Without a flush first, the two records could claim the same blocks. The repair's flush covers this.
2. **The second record replacement fails.** The first record then already holds the other file's extents, so both files would name the same blocks. The repair puts the first record back.
3. **Overflow extents are not exchanged.** Since confirmed live, numbered and repaired as [F-77](F-77_exchange-overflow-extents.md). The reading: `ObjectExchange` swaps the three extents held in each catalog record and calls nothing that reads or changes the extents B-tree, whose records are keyed by file number. A fork with more than three extents would keep its own later extents after taking the other file's first three. This is not part of F-76's repair.

## 3. Code, Shim, or Patch Changes

- `tools/host/goldenpatch/stage4b.c`, operation `hfsfs_exchange_drops_cache` (after `hfsfs_gone_disk_close`): the call at code `+0x62AC` goes to new code that, for both files, both fork types (property version 2, which every fork control block of the File Manager carries), takes the open control block (or makes one from the catalog record), flushes an open fork (`FlushForkFileCB`), flushes the cache (`CacheFlushFork`) and drops the fork's range (`CacheTrashRange`, up to the physical length rounded up to the cache block). An error there stops the exchange with nothing swapped. A second patch in the second-replacement error path (`+0x6514`) restores the first record. The region `+0x5B74`–`+0x6618` is pinned (the word at `+0x62FC` is left to `hfsfs_paging_limit_protect` of another change when it is a branch).
- After an independent review (2026-12-25): the drop length was not rounded up to the cache block, and dead passes for version 1 were removed. The test now also covers open forks of the second file, a dirty block in one, and a length that ends inside a block. The runs in section 4 were made before this change.
- Resulting data fork (before the review change): `dbf4f6a9bffd6e56b92ee2b5794eae1d40110e056b54c0fbcc52a38c85e64fb6`. With the paging operation applied first: `b7bc069bcc5f69262380bdb2ba211a81f8ceee37b17c85d95555c6bf976c60e9`. The other order is refused by that operation's pin.
- `source/copland/system/file_sync_engine.h` / `file_sync_panel.c`: File Synchronization no longer writes the content a second time, and an older file that is open (`ioFlAttrib` bit `0x80`) is left alone and counted as a conflict. Whether that bit is set for every way a program can hold a file open is `UNKNOWN`: by reading it is set for forks opened through the classic calls; a native stream or mapping probably does not set it.
- Tests: `tests/unit/test_goldenpatch_hfs_exchange.c` (the patched code in a PowerPC interpreter with a cache model, 119 checks at the review commit; skipped without the D11E4 asset) and `tests/unit/test_file_sync_panel_host.c` (194 checks).

## 4. Verification Matrix

| Run | Machine | Disk | What | Result |
|---|---|---|---|---|
| `20261224_222832_pm7500`, `…222846_pm7100`, `…222946_pmg3dt` | all three | published | probe, three starts | 72 wrong reads (section 2.3) |
| `…222832_pm7500_native`, `…222906_pm7100_native`, `…223050_pmg3dt_native` | all three | published | `FSObjectExchange` | 8 of 8 wrong |
| `20261224_230632_pm7500`, `…230434_pm7100`, `…230529_pmg3dt` | all three | operation applied | probe with a new case: a fork open for writing and longer than the catalog says, written again after the exchange | 294 judged reads, **0 wrong**; no events; `hfscheck` 0 problems |
| `…230355_pm7500_native`, `…230444_pm7100_native`, `…230613_pmg3dt_native` | all three | operation applied | `FSObjectExchange` | 16 judged reads, **0 wrong**; `hfscheck` 0 problems |

128 MB, `emu_slot.sh`; logs `build/b20_work/xchg/logs/med6_*.log` and `med7_*.log` (local). No screenshots are used as evidence: the probe writes its results to a file on the disk.

**Not run:** the repaired File Synchronization, a safe save by a shipping program, a 68K program's `_ExchangeFiles`, the Internet panel with its earlier library, and many exchanges in a row. Test disks and queue lines for these are prepared (`med8`).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, index link, development log and current status (source tree only) updated.
- The overflow extents reading (section 2.5, item 3) is [F-77](F-77_exchange-overflow-extents.md). Later live runs (`med7`, `med8`) are listed there and in the test logs; the `med8` File Synchronization runs are invalid (their first step failed) and count for nothing.
