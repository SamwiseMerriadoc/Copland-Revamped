# Copland D11E4 Beta B4 — All Current Builds Failure F-78 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F78-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** `pm7500` Power Mac 7500, `pmg3dt` Beige G3, `pm7100` Power Mac 7100/80 (all current builds)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 / batch 19 candidate and laboratory copies of it with the network probe module)  
**Status:** **FAILURE F-78 DISSECTED, REPAIRED, PROMOTED IN B4 BATCH 20 (`Open Transport, uninitialised object byte`)** — a closed endpoint could leave its stream open in the kernel  

---

## 1. Executive Summary

- **Symptoms** (`VERIFIED`, laboratory runs of 2026-12-24): `OTCloseProvider` returned 0, but the protocol module was never asked to close the stream. In a loop of 54 TCP and 3 UDP endpoints, 2 closes were lost on `pm7500`, 2 on `pmg3dt` and 36 on `pm7100` (33 TCP, 3 UDP). No task exception. The lost stream stays open, with its port bound.
- **Root cause** (`VERIFIED`): the Open Transport client object of a stream (26 bytes, called TSTREAM in the code's traceback names) comes from shared client memory that is not cleared. Its constructor writes byte +25 and never byte +24. `OTStreamClose` reads bit 4 of byte +24 and, if it is set, only signals and returns: the close is not sent to the kernel.
- **Repair**: one instruction of the constructor, so that it clears bytes +24 and +25 together (`goldenpatch` operation `opentransport_stream_close_byte`). Run on laboratory copies of all three builds; in the images from B4 batch 20, on which the network probe was not run again. Why `pm7100` loses far more closes than the other two is put down to different leftover contents of the shared heap (`STRONGLY SUPPORTED`, not measured byte by byte).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **The stream head's open count (perimeter lock) keeps the close from the module.** The idea: the kernel counts opens and only the last close reaches the module. The probe of the lost closes showed that they never reach the kernel: the client leaves `OTStreamClose` by the signal exit (runs `20261224_233639_chooser_net11_7500_pm7500`, `20261224_234843_chooser_net11_7100_pm7100`).
- **A client-wide state makes later closes fail.** The idea: after some event the client stops sending closes. The same records show the decision is taken from one byte of the object being closed (bit 4 of its own byte +24); closes of other objects in the same program are sent normally between lost ones, and the one-word repair of the constructor alone removes every loss.

### 2.2 Mechanism (`VERIFIED`)

`Mac OS Folder:System Libraries:OpenTransportLib`, data fork 630,782 bytes, SHA-256 `0906cc1a74af9578decfd8dd91811e3ab62a57a4c85435dc7f392034b72f192a`, identical on the three images. Fragment `OTNativeClientLib` starts at fork offset 70928; its code section at +128.

- The constructor (code+0x272c) takes memory that `OTAllocSharedClientMem` gets with `PoolAllocateGlobal(size, clear = 0)` (`OTNtvUtilLib` code+0x14/0x18). It writes +0, +4, +8, +16 and the byte +25 (= 1). Byte +24 is not written.
- `OTStreamClose` (code+0x36b8) tests bit 4 (counted from the least significant) of byte +24 with `OTAtomicTestBit`. Set: `SetSignal`, return 0 (code+0x3748 to 0x3760). Clear: the close is queued and sent (code+0x377c).
- Probe records: every lost close has `bit4=1` and the signal exit; every delivered one has `bit4=0` and is queued.
- The two places that create a TSTREAM (code+0x2cdc and +0x52a4) both call this constructor.

### 2.3 What was looked at besides (`VERIFIED` for the items named, otherwise `UNKNOWN`)

Other objects from uncleared memory in `OTNativeClientLib` and `OTClientLib` were checked for fields read before they are written. No second case was proven. The six 4-byte cells of `OTClientLib` are cleared before use; the provider object's field +12, which `Close` writes through, is stored on each successful open path. The request and message buffers were not fully followed (`UNKNOWN`). The record passed to port-yield notifiers has a word (+4 of the part handed over) that the allocating function does not write; no read of it by Open Transport was found (`UNKNOWN`).

No installed 68K client of Open Transport was found: every code fragment container on the disk is PowerPC (`peffpwpc`), and no Shared Library Manager file is on it (`STRONGLY SUPPORTED`, static search). How the 68K AppleTalk drivers in `StartupOpenTptATBC` reach streams was not traced (`UNKNOWN`).

## 3. Code, Shim, or Patch Changes

- `tools/host/goldenpatch/stage4b.c`: operation `opentransport_stream_close_byte`. It accepts only the input SHA-256 above, checks the three neighbouring words, and checks the result's SHA-256 `6231385f52403d8ce383fb964624d87241a180fa85ea3baec724abd3b1e8afec`. Run twice it changes nothing.
- The patch, fork offset 0x13CFC (`OTNativeClientLib` code+0x276c): `99 07 00 19` (`stb r8,25(r7)`) → `B1 07 00 18` (`sth r8,24(r7)`). `r8` is 1, so the halfword store leaves byte +24 = 0 and byte +25 = 1. The object is 26 bytes and the address is even.
- `tools/host/goldenpatch/stage4b_test.h`, `tests/unit/test_goldenpatch_rsrc_guard.c` (seven `stclose` cases), `CMakeLists.txt`, the operation counts in `test_goldenpatch_moved_file.c` and `test_goldenpatch_partial_cleanup.c` and the candidate disk pin.

## 4. Verification Matrix

Laboratory images: network probe module installed; 128 MB. "Closed" counts closes the module saw.

| Run | Machine | Image | Log | Opened (TCP + UDP) | Closed | Left open | Verdict |
|---|---|---|---|---|---|---|---|
| `20261224_224000_chooser_net7lab_7500_pm7500` | `pm7500` | before | `net7lab_pm7500.log` | 54 + 3 | 55 | **2** | close lost |
| `20261224_224016_chooser_net7lab_g3_pmg3dt` | `pmg3dt` | before | `net7lab_pmg3dt.log` | 54 + 3 | 55 | **2** | close lost |
| `20261224_223913_chooser_net7lab_7100_pm7100` | `pm7100` | before | `net7lab_pm7100.log` | 54 + 3 | 21 | **36** | close lost |
| `20261224_235539_chooser_net13_pm7500_pm7500` | `pm7500` | one word changed | `net13_pm7500.log` | 54 + 3 | 57 | 0 | loop result PASS, no 0x044d |
| `20261224_235545_chooser_net13_pmg3dt_pmg3dt` | `pmg3dt` | one word changed | `net13_pmg3dt.log` | 54 + 3 | 57 | 0 | loop result PASS, no 0x044d |
| `20261224_235605_chooser_net13_pm7100_pm7100` | `pm7100` | one word changed | `net13_pm7100.log` | 54 + 3 | 57 | 0 | loop result PASS, no 0x044d |

The loop's own "PASS" was also printed before the repair: the program could not see the loss, only the module's log could. The harness verdict of the `net13` runs is `DEBUG_ASSERT_HALT` because the probe's lines are debugger messages (0x0451); they are not task exceptions.

Host tests (2026-12-25): the seven `stclose` cases pass, among them the real constructor and `OTStreamClose` through the PowerPC interpreter on a block filled with 0xFF, 0x73, 0x74 or 0x00 (before the change the first three take the signal exit; after it all four queue the close). With the change taken out the three passing cases fail. Whole suite: 767 tests, one failure, `unit_sha256_golden_match` (the golden image in `assets` is the promoted one, not this candidate); one skipped. Disks for the three machines were built from the batch 19 images plus this operation (`hfscheck`: 0 problems); they have **not** been started.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, index link, current status and chronology updated (promoted in B4 batch 20; the batch 20 gate ran no network job).
- Next failure: none isolated. Open: the request buffers named in 2.3.
