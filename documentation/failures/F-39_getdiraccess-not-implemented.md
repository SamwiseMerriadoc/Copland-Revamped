# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-39 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F39-REPORT`  
**Date:** 2026-12-21  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the before/after probe. The code is machine-independent (`Files`), so the fix ships on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `Files` in the batch-5 goldens is `d9800073f66313e6…` (D11E4 plus the earlier op `files_zero_write`), 202,776 bytes, code section at file offset `0x3130`.  
**Status:** **FAILURE F-39 DISSECTED & CLEARED LIVE (`VERIFIED`)** — D11E4 answered `PBHGetDirAccess` with −50 and a debugger message. System 7.5.5 also answers −50 on a volume without access control ([§2.5](#25-what-system-755-answers-verified)), so the result code was right and only the message was wrong. By the owner's decision of 2026-12-22 the message is gone and the −50 stays. Promoted 2026-12-22 13:20 (B4 batch 10). The first fix, promoted 2026-12-21 23:31 (B4 batch 6), had switched the call on; it is replaced.

**Failure-series note:** the owner asked for the call to be implemented and numbered on 2026-12-21. It is an F-series failure because the defect is in a native PowerPC library, not in the 68K runtime.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A native program that asks for a folder's access rights gets the debugger message `Files: _ePBHGetDirAccessSync: Not implemented. This is an Apple internal-only message` and the result −50 (`paramErr`); none of the answer fields is written. It was first noted on 2026-12-18, when StuffIt Expander ran on the OpenCarbon proof of concept ([§6](../research/findings/OpenCarbon_Proof_of_Concept_2026-12-18.md#6-open-items-and-limits), item 4), and came back on 2026-12-21 in a side session's program tests. On an image with the debugger on, the message stops the calling task until something continues it.

**Root cause (`VERIFIED`, disassembly).** The entry points `_ePBHGetDirAccessSync` and `_ePBHGetDirAccessAsync` compare a constant 0 with a constant flag. The flag is 0, so they always take the "Not implemented" branch. The code behind the branch is complete: it dispatches File System selector `$32` to `GetDirAccessComn`, which finds the folder and reports full access.

**Fix (`VERIFIED`).** `goldenpatch` op `files_getdiraccess_quiet_refusal` changes one instruction at each entry, so that D11E4's own code returns −50 without the message. It replaces the first fix, `files_getdiraccess_enable` (batches 6 to 9), which made the call return `noErr` and access `0x87070707`.

**Difference from System 7.5.5 (`VERIFIED`, measured after the gate).** On the 7.5.5 reference machine the same call on its startup disk returns −50 and writes nothing. The old result code was therefore the native one for such a volume; the debugger message was not.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Files`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Copland has no implementation, so one has to be written."** `DISPROVEN` by the disassembly in §2.3: the worker is in the library and is reached through the selector table.
- **"Only the native entry is closed; 68K programs get an answer."** `DISPROVEN` by the baseline probe run `20261221_202733_X-F39_copland_pm7500_slot3`: the 68K probe also gets −50 (`FFCE`) with every field untouched.

### 2.2 The Closed Entry (`VERIFIED`)

`_ePBHGetDirAccessSync` (code+0xB5D8):

```
code+0xB604  38800000  li    r4,0
code+0xB608  2C840000  cmpwi cr1,r4,0        ; the flag: 0 = not implemented
code+0xB60C  4086002C  bne   cr1,code+0xB638 ; the real path, never taken
code+0xB610  …         DebugStr("Files: _ePBHGetDirAccessSync: Not implemented…")
code+0xB624  3880FFCE  li    r4,-50          ; ioResult = paramErr
```

`_ePBHGetDirAccessAsync` (code+0xB6DC) has the same three words at code+0xB704, with the flag at code+0xB708.

Every parameter-block entry in this library is built this way, with its own message string. In the calls D11E4 finished (`PBHGetVolParms`, `PBHMapID`, `PBHMapName`) the flag is 1; in this call it is 0.

### 2.3 The Working Path Behind It (`VERIFIED`)

From code+0xB638 the synchronous entry fills a request block, sets `ioTrap` from `$A260` and selector `$32`, calls the common dispatcher and returns `ioResult`. The asynchronous entry allocates its 24-byte request first and returns −108 when that fails.

The worker is `GetDirAccessComn` (code+0x1076C to 0x10814):
1. It resolves `ioVRefNum`, `ioDirID` and `ioNamePtr` through `FSSpecParmsToFSObjectRef` (code+0x21460).
2. On success it sets `ioACOwnerID` = 0, `ioACGroupID` = 0 and `ioACAccess` = `0x87070707`, and releases the object reference.
3. On failure it returns −43 (`fnfErr`).

It never writes `ioACUser` (`VERIFIED`, disassembly and probe). `0x87070707` means that the user owns the folder, and that owner, group and everyone may search it, see its files and change it. That is a fixed answer for a volume without access control, not a lookup.

### 2.4 The Neighbours (`VERIFIED`)

`PBHSetDirAccess` and `PBHGetLogInInfo` are closed by the same flag, but their workers `SetDirAccessComn` (code+0xFBF4) and `GetLogInInfoComn` (code+0xFB00) are 8-byte stubs. Opening them would gain nothing, so they stay closed.

### 2.5 What System 7.5.5 Answers (`VERIFIED`)

The same two probe programs ran on the PowerPC System 7.5.5 reference machine (run `20261221_232925_X-F39_refppc`):

| | System 7.5.5 | Copland before | Copland after |
|---|---|---|---|
| `HGetVolParms`: `vMAttrib` | `000010E0` | `200024C0` | `200024C0` |
| `HGetVolParms`: access control bit (`bAccessCntl`) | 0 | 0 | 0 |
| `PBHGetDirAccess`, root folder, 68K and PowerPC | −50, nothing written | −50, nothing written | 0, access `87070707` |
| `PBHGetDirAccess`, System Folder | −50, nothing written | −50, nothing written | 0, access `87070707` |

- Both systems say in advance that the volume has no access control. A program that checks this first never makes the call.
- A program that calls anyway gets an error on 7.5.5 and "full access" on Copland. If it takes success to mean that the volume has access privileges, it could behave differently. No program tested in the gate did (`VERIFIED` for those programs only).
- The answer on a 7.5.5 volume that is shared with File Sharing was not measured (`UNKNOWN`).
- **Owner's decision (2026-12-22):** return −50 without the debugger message, as 7.5.5 does. Programs should run as they do on a native machine.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **`goldenpatch` op `files_getdiraccess_quiet_refusal`** (op 58 on `pm7500`, `tools/host/goldenpatch/stage4b.c`). It refuses any `Files` other than `d9800073…`, checks ten words at each entry, changes one, and checks the hash of the result.

| Entry | Code offset | Before | After |
|---|---|---|---|
| `_ePBHGetDirAccessSync` | code+0xB610 | `8062FDF4` (`lwz r3,-524(r2)`, the start of the `DebugStr` call) | `48000010` (`b +0x10`, to the code that stores −50) |
| `_ePBHGetDirAccessAsync` | code+0xB710 | `8062FDF4` | `48000010` |

- **Result:** `Files` `82004bf3769932f4…`, same size. The two flags stay as D11E4 has them.
- **Unit tests:** the refusal cases, one synthetic pass and one pass on the real fork, which is skipped where the fork is absent (`tests/unit/test_goldenpatch_rsrc_guard.c`).
- **The first fix, no longer used:** op `files_getdiraccess_enable` changed the flag at code+0xB608 and code+0xB708 from `2C840000` to `2C840001` (`Files` `6dd506ef295c4905…`).

## 4. Verification Matrix

All runs: DingusPPC, 128 MB unless stated. The probe is two small scratch programs, one 68K and one PowerPC, that fill the answer fields with `A5` bytes, make the call and write what comes back to a log file.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261221_202733_X-F39_copland_pm7500_slot3` | `pm7500` | batch-4 golden (unpatched `Files`) | root folder, 68K and PowerPC; System Folder, PowerPC: `result=FFCE owner=A5A5A5A5 group=A5A5A5A5 access=A5A5A5A5` | **FAIL (reproduces)** |
| `20261221_203104_X-F39_copland_pm7500_slot3` | `pm7500` | the same + this fix | the same three calls: `result=0000 owner=00000000 group=00000000 access=87070707` | **PASS** |
| `20261221_200217_odf39_pm7500` | `pm7500` | side session's program image + this fix | the "Not implemented" message is gone; 0 nub messages | **PASS** |
| `20261221_225504_X-F39_copland_pm7500_slot2` | `pm7500` | staged batch-6 image `6c128f5b…` | the three calls: `result=0000 owner=00000000 group=00000000 access=87070707` | **PASS** |
| `20261221_232925_X-F39_refppc` | System 7.5.5 reference | baseline 7.5.5 disk | `result=FFCE`, every field `A5`; `bAccessCntl=0` | reference answer |
| `20261221_232632`, `20261221_225215`, `20261221_230722` (CST) | `pm7500`, `pmg3dt`, `pm7100` | staged batch-6 images | 15 of 15, 15 of 15, 13 of 13; 72 of 72 task halts answered; `suite_end_seen` | **PASS** |
| `20261221_232825`, `20261221_225406`, `20261221_230821` (WS-R) | `pm7500`, `pmg3dt`, `pm7100` | the same | 94 of 124 on each, every case with batch 5's verdict | no new failure |
| `20261222_113507_X-F39_copland_pm7500_slot1` | `pm7500` | batch-10 image `93b7166b…` (the message removed, −50 kept) | as 7.5.5: `result=FFCE`, every field `A5`; no debugger message | **PASS** |
| Gate of batch 10 (2026-12-22, 11:24 to 13:14) | all current builds | the promoted images | CST PASS on all three (`20261222_125354`, `20261222_113508`, `20261222_113503`); WS-R 112 of 125 on each, only the 13 F-38 cases failing; comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 205 of 205, one of them for work that is not committed yet | **PASS** |

- The probe's System Folder call comes only from the PowerPC program: it finds the folder with `FindFolder`. `PBHGetVInfo` reports no blessed folder on Copland, so the 68K program skips that call (both runs; `VERIFIED`, not a result of this fix).
- The gate also ran A-01, A-03, A-10 and X-HCM on all three machines and A-05 and X-MDPC on `pm7500`: all PASS. `make check`: 112 of 112. Promoted goldens: `pm7500` `6c128f5b…`, Gossamer `8fd33185…`, `pm7100` `fd3fea80…`; `hfscheck` finds 0 problems on each.
- End-user images built from this checkout (`20261221_233749_eub4_pm7500`, `20261221_233754_eub4_pmg3dt`, `20261221_233759_eub4_pm7100`) hold the fixed library and boot to the Finder on all three machines with 0 debugger events.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-39; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md) (stage 52); the December [development log](../history/development-log/2026-12.md).
- **Known limits:** the asynchronous entry is changed the same way but was not called by the probe (`STRONGLY SUPPORTED`, disassembly), and like D11E4 it calls no completion routine when it refuses; `PBHSetDirAccess` and `PBHGetLogInInfo` still answer "Not implemented".
- **Next failure:** FBB-20 (D11E4 lengthens resource forks on disk) and an Apple event call that refuses an empty target address, both planned for batch 7. F-35 to F-38, FBB-14 and FBB-21 stay open ([ledger](LEDGER.md)).
