# Copland D11E4 Beta B4 "Appalachia" — Failure F-36 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F36-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection. The code is machine-independent (`CoreResources`), and the failure was seen on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). In the batch-7 goldens `CoreResources` is `b4e5a8574352332c…` (165,072 bytes): D11E4 plus the F-33 and FBB-20 ops.  
**Status:** **FAILURE F-36 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a file with a damaged resource map made the resource server follow bad offsets, panic, and sometimes crash the program that opened it. Such a file is now refused with an ordinary error. Promoted 2026-12-22 05:02 (B4 batch 8).

**Failure-series note:** found by WS-R, the damaged-file test suite, on 2026-12-20 and numbered by the owner the same day ([first runs, §4.2](../research/findings/WSS_WS-R_First_Runs_2026-12-20.md)). [F-35](F-35_lang-resource-past-the-first-check.md) is the same weakness inside a `'lang'` resource; one routine fixes both.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Eight of WS-R's damaged resource maps end in `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest` (`TCoreServer.cp` line 359). For three of them the program that opens the file also faults inside `HOpenResFile`.

**Root cause (`VERIFIED`, disassembly and captured call chains).** Copland checks a resource file before it opens it, but only the four numbers in the file's header. The type list, the reference lists, the name offsets and the data offsets inside the map are then followed without any limit.

**Fix (`VERIFIED`).** A new routine walks every offset in the map before the file is opened. If one leads outside the file, the open is refused with error 707, the code Copland already returns for a bad header. All eight cases now pass on all three machines.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the `CoreResources` code section.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The open has no check at all."** `DISPROVEN`: `TModernContainer::Validate` (code+0x16D5C) runs before every open, through the class's virtual slot +0xE4, called by `InitContainerCommon`. It compares the header's data and map offsets and lengths with the fork's length. That is why WS-R's bad *headers* already passed.
- **"The panic is a separate fault in the server."** `DISPROVEN` by the captured chains (§2.3): the panic is the server's answer to an access outside the mapped file, made while it reads the map.

### 2.2 What Is Never Checked (`VERIFIED`)

After `Validate`, `InitContainerData` (code+0x15B0C) reads the type count at map+0x1C as a signed word, plus one, and builds one record per type and one per resource. It takes these offsets as they are:

| Field | Used for | Check in D11E4 |
|---|---|---|
| map+0x18 | start of the type list | none |
| map+0x1A | start of the name list | none |
| type entry +4, +6 | number of references, start of the reference list | none |
| reference +2 | name offset | none |
| reference +4 (24 bits) | data offset | none |

### 2.3 The Captured Chains (`VERIFIED`, run `20261222_022551_cst_pm7500_only_1_2_3`)

- **In the server:** `GetResourceInfo` → `TRecord::GetRecordName` → `RMCPStrCpy` reads a name outside the file (exception 0x300). The server has no handler for it, and `TCoreServer::HandleRequest` panics.
- **In the program:** the open then goes on with a name that was never filled in. `SetName` in `Resources` passes a wrong length to `BlockMove`, which runs into unmapped memory at `0x0448F000`. This is the fault inside `HOpenResFile` of `map-nl-off`, `map-reflist-loop` and `map-name-off-past`.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules:** `coreresources_map_body_check` (op 62, `tools/host/goldenpatch/stage4b.c`), after `coreresources_exact_length`. `b4e5a857…` → `6fdb8b6b0b62dbec…`, 448 bytes longer.

- **`map_body_ok(base, size, mode)`**, 85 words at the end of the code. A leaf routine: no stack, only volatile registers. Every comparison is unsigned and written so that no sum can wrap. Mode 0 reads a resource file exactly as `CoreResources` does; mode 1 reads a `'lang'` resource (F-35).
- **Hook in `Validate`** (code+0x16EC0): when the header checks have passed, the routine runs over the mapped fork. A failure stores 707, the header check's own result, so callers see an error they already know.
- **Two deliberate limits.** Offsets are compared with the whole fork, not with the map length in the header, so a sloppy but harmless file still opens. A resource's own length word is not checked, because D11E4 already survives a wrong one (`map-ref-len-huge`).
- **Checks:** input hash, nine words around the hooks, output hash.
- **Unit tests:** refusal cases, a synthetic pass and a real-fork pass. The machine words were also run against a C version of the routine on 60,000 random maps, with no disagreement.

### 3.1 Healthy Files (`VERIFIED`)

A C version of the check was run over every resource fork on six disks: 496 on each of the three goldens, and 302, 928 and 227 on three System 7.5.5 disks. It refuses none of the System 7.5.5 files and **one** file on the goldens: `Preferences:FONDShadow`, a leftover of the font system whose map is empty. The only code found that opens it deletes and recreates it first. The gate's boots show no effect.

## 4. Verification Matrix

WS-R opens each damaged file, reads its resources, closes it, and opens a control file at the start and end.

| Case | Before | With the fix |
|---|---|---|
| `map-tl-off`, `map-typecount-max`, `map-reflist-off`, `map-ref-data-past`, `map-random-body` | server panic | refused, no message |
| `map-nl-off`, `map-reflist-loop`, `map-name-off-past` | server panic, and a fault inside the open | refused, no message |

| Run / Task ID | Machine | Image | Verdict |
|---|---|---|---|
| `20261222_022551_cst_pm7500_only_1_2_3` | `pm7500` | batch 7 | **FAIL (reproduces)**, call chains captured |
| `20261222_031057_cst_pm7500_only_1_2_3` | `pm7500` | first batch-8 candidate | F-36 cases **PASS**; WS-R 112 of 125 |
| `20261222_031105_cst_pmg3dt_only_1_2_3` | `pmg3dt` | the same | the same |
| `20261222_031113_cst_pm7100_only_1_2_3` | `pm7100` | the same | the same |

- WS-R was 94 of 124 with batch 7. The 13 cases that still fail are all compressed resources (F-38). WS-R's own verdict stays FAIL until those are fixed.
- **Gate of batch 8** (2026-12-22, 03:26 to 05:01, three emulators at once): CST PASS on all three builds (runs `20261222_044727`, `20261222_042830`, `20261222_044526`), WS-R 112 of 125 on each with only the 13 F-38 cases failing, the comparison scenarios, the trap and low-memory probes and six PowerPC programs PASS, `make check` 176 of 176.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-36; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md).
- **Open point (`UNKNOWN`):** `Validate` can also be called on a file that is already open (`RMCValidate`). Whether it could then see a changed, not yet written map, and refuse it, was not tested. No caller other than the open path is known.
- **Next failure:** F-38, the compressed resources. Its cause is known (the two decompression routines have no limits); how far the fix should go is the owner's choice.
