# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-24 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB24-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** DingusPPC with the project's patch, all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`). The failure was shown live on `pm7500`; the repair was then run on all three machines in the batch gate. Guest RAM of these runs: 128 MB (`VERIFIED`: `ram_mb` 128 in each run's `result.json` and the emulator arguments in its `dingusppc.log`; `pm7500` and `pmg3dt` one 128 MB bank, `pm7100` two banks of 64 MB; checked on the unrepaired run, the repaired runs and the three gate runs).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box (68K runtime). Candidate disks of batches 14 + 15: `pm7500` `f5bff485…`, `pmg3dt` `c9b4fb4c…`, `pm7100` `d76142f9…` (full SHA-256 in the gate record).  
**Status:** **FAILURE FBB-24 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15). One separate fault seen on the way (a crash of the 68K probe while it quits) is **not** part of this failure; see 2.5.

**Failure-series note:** numbered by the owner on 2026-12-23 at about 11:44 (answer "Yes, both" to the two new faults found that morning; the other one is F-68). FBB is the 68K-runtime sub-series of the Beta F-series.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A 68K program that calls `TEGetPoint`, `FindScriptRun` or `LLastClick` gets a wrong answer, or damages memory. The test program SRProbe68K, run on the unrepaired disk (`pm7500`, local run `20261223_115355`), writes its header and the line `TE teLength=16`, and stops. Its log is 23 bytes and has no end line. The first call after that line is the first `TEGetPoint`. The same test written as a PowerPC program (SRProbePPC) runs to its end on the same disk (493 bytes, `SRPROBE END steps=11`).

**Root cause (`STRONGLY SUPPORTED`; read in the libraries, the unrepaired death at the first `TEGetPoint` is `VERIFIED`).** Three native routines return a structure, so the native calling convention passes them a hidden first argument: the address of the result. The 68K trap table binds them as plain calls, and Mixed Mode passes no such address.
- `LLastClick` returns a Cell. Its result would be written into the list's master pointer.
- `TEGetPoint` returns a Point. The result would be written to the address that the offset argument holds.
- `FindScriptRun` returns a 2-byte result. It would be written over the caller's text.

Apple's own glue routines for two of these exist in the libraries but are not bound. The one in Lists (`LLastClick_TrapTableGlue`) is wrong: it returned `(h << 16) | (v | 0xFFFF)` instead of the Cell.

**Fix (`VERIFIED` live on all three machines, see 4).** Two new `goldenpatch` operations: `lists_last_click_glue` (one word in Lists) and `intermediatelibs_struct_results` (three DILs of IntermediateLibsBundle reach a glue). No Copland code is replaced and no binary patch is applied outside these two operations. After the repair every value the 68K probe writes is the value the PowerPC twin writes, and the low-memory words 0 to 19 are unchanged.

**System 7.5.5 (`VERIFIED`, one run, local run `20261223_204534`, 20:46 to 20:48).** SRProbe68K and SRProbePPC end with `END` and write logs of 522 and 493 bytes. After the list handle and the line `low memory` are left out, the logs equal the accepted lines of Copland in every line except the three `TEGetPoint` lines: on 7.5.5 `h` is one larger (`26,11`, `26,43`, `58,38` against `26,10`, `26,42`, `58,37`), in both the 68K and the PowerPC log. The cause of that 1 pixel is `UNKNOWN` (`HYPOTHESIS`: a different window or text origin on the reference machine; not examined). The 68K and the PowerPC log agree with each other on 7.5.5, as they do on Copland.

**Not known (`UNKNOWN`).** What the unrepaired `LLastClick` and `FindScriptRun` do live: the probe died before reaching them. Whether any other 68K call returns a structure: none found by reading (2.4), not run.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The empty PowerPC log of the repaired run is a PowerPC fault."** `DISPROVEN`. In run `20261223_115738` SRPPC wrote 0 bytes, because the alert of the quitting 68K probe was still on screen and kept SRProbePPC from starting (notes, 12:03). When the order was reversed (PowerPC probe first, local run `20261223_121904`) it wrote its 493 bytes and `END`.
- **"One of the three repaired routines is in the quit crash."** `DISPROVEN`. See 2.5: none of them is in the call chain.

### 2.2 The Mechanism (`STRONGLY SUPPORTED`, read)

Source of the facts: the project's own record of the reading (development log 2026-12-23) and the tests that rebuild the libraries (unit tests `lastclick_*` and `structres_*`).

| Routine | Result | Where the native routine writes without the hidden address |
|---|---|---|
| `LLastClick` | Cell | the list's master pointer |
| `TEGetPoint` | Point | the address in the offset argument |
| `FindScriptRun` | 2 bytes | the caller's text |

- Lists exports `LLastClick_TrapTableGlue` for the 68K binding. It built a value in `r6`, stored it at `72(r1)` and returned that (`lwz r3,72(r1)`), while the stored Cell is at `64(r1)`.
- TextEdit's DIL (`TextEditDIL`) imports `TEGetPoint`; Lists' DIL (`ListsDIL`) imports `LLastClick`. TextUtils exports no glue for `FindScriptRun`.
- PowerPC programs call these libraries directly, with the hidden argument, and are not affected. That is why the PowerPC twin of the probe gives right values on the unrepaired disk.

### 2.3 The Live Test (`VERIFIED`)

The probe is a pair of programs of the same steps, one 68K and one PowerPC: it makes a text edit record (16 characters), calls `TEGetPoint` three times, `FindScriptRun` twice, makes a list of 5 rows, calls `LLastClick` twice, adds a row, and writes one line per step. The 68K version also checks that low-memory words 0 to 19 are unchanged. A window is made first (`NewWindow`, invisible, storage given by the system) and made the current port.

| Local run | Disk | 68K log | PowerPC log |
|---|---|---|---|
| `20261223_115355` | unrepaired | 23 bytes, ends after `TE teLength=16` (no end line) | 493 bytes, `END steps=11` |
| `20261223_115738` | repaired | 522 bytes, `END steps=12`, `low memory 0..19 unchanged=1` | 0 bytes (alert in the way, see 2.1) |
| `20261223_121904` | repaired | 522 bytes, `END steps=12`, `low memory 0..19 unchanged=1` | 493 bytes, `END steps=11` |

The repaired 68K lines, line by line the same as the PowerPC lines (one more line on the 68K side, the low-memory check, hence 12 and 11 steps):
- `TEGetPoint` offset 0, 5, 16 give `v,h` = 26,10 / 26,42 / 58,37.
- `FindScriptRun` for the 10-character text gives `status=0000`, `lenUsed=0000000A`; for the 3-character text `lenUsed=00000003`; the text bytes are unchanged.
- `LLastClick` gives `FFFFFFFF` (no click) and then `00030001`.
- `LAddRow(1,0)` gives 0; the list bounds go from `0,0,5,1` to `0,0,6,1`.

The list handle value in the lines (`*lh=`) is a heap address and is left out of the comparison.

### 2.4 Other Calls That Could Return a Structure (`STRONGLY SUPPORTED`, read, not run)

The development log records that every record of the trap table was compared with the argument registers of the native routine, and that no other record binds a routine that returns a structure. `Fix2X`, `Frac2X`, `X2Fix` and `X2Frac` are wrong in the table on disk and are already replaced at run time (FBB-3). No DIL imports `BlockMove`, `BlockMoveData`, `CaseConversionDispatch` or `Get/SetBgndMouseHandler`. The list of records compared is not part of the records read for this report: its length is `UNKNOWN`.

### 2.5 The Crash While the 68K Probe Quits (`VERIFIED` as to what it is not; cause `UNKNOWN`)

**What happens (`VERIFIED`).** On every repaired disk, SRProbe68K writes its whole log, including `END`, and then the program ends in an alert "-2,418" ("unexpectedly quit"). The notes of 12:03 give a data access exception (DSI) with DAR `0021A4B0` and PC `74B1C7F8` in QuickDraw. Local run `20261223_121904` (call chain run) and the three gate runs below have the same call chain, frame by frame, with the same stack pointer value `01F834E0` in the faulting frame:

From the innermost frame outwards (the debugger's back chain in the gate logs and the call chain run): `LocalToGlobal` (fault), `IntersectingDevicesEachWindow`, `EachWindow`, `FindIntersectingDevices`, `ActivatePaletteCore`, `ActivatePalette`, `AdjustToNewWindowActivation`, `ShowHideLayer`, `HideLayer`, then a frame that the symbol lookup names `PBFlushVolSync` (probably a wrong name for the code of the quit path; `UNKNOWN`) and a frame without a name. That the chain starts at the `ExitToShell` hook is `STRONGLY SUPPORTED` (the notes of 12:03 place the crash in `ExitToShell`; the same frames are those of FBB-11 section 6).

The PC is `74B1C7F8` on `pm7500` in the notes (12:03), in the call chain run (12:21) and in the gate run (18:21). On the other two machines the PC differs only by the load address (`7ACBA7F8` on `pmg3dt`, `54E947F8` on `pm7100`), with the same offset `…7F8`.

**It is not FBB-24 (`VERIFIED`).**
1. The log already holds all 12 steps and `END` when the crash comes; the three repaired routines have all returned and written correct values.
2. None of `LLastClick`, `TEGetPoint` or `FindScriptRun`, none of their glues and none of the DIL code is in the call chain. The chain is the program's exit through the Window Manager and QuickDraw.
3. The unrepaired probe cannot be compared: it dies earlier (2.3), so on the old disk it never reached its exit. The notes record the same: "it is UNKNOWN whether our repair causes it". The rest of the evidence says the repair is not involved, but no run on the old disk shows a probe that quits (the planned run of the same probe without the three calls on the old disk is not in the records: `UNKNOWN`).

**Whether it belongs to FBB-11's repair of the port (the question asked).** The chain is the one that FBB-11 section 6 (addendum 2026-12-23) describes, name for name from `ExitToShell` to `LocalToGlobal`: a quitting 68K program, the `ExitToShell` hook hides the layer, the palette code walks the windows and `LocalToGlobal` reads the current port. So the crash is in the same family (`STRONGLY SUPPORTED`). But FBB-11's repair does **not** cover it, and the gate shows that (`VERIFIED`):
- FBB-11 section 6 added `LeaveDeadStackPort()` to R1. It makes the Window Manager port current only if the current port lies in the range of the released 68K stack. Its test program has a dialog record on its own stack.
- SRProbe68K makes its window with `NewWindow` and no storage, so the window record is in the heap, not on the stack, and the range test does not match. Whether the current port is in the range: `UNKNOWN` (the port address was not logged).
- The three gate runs of 2026-12-23 18:18 to 19:23 were made on the candidate disks, which include the repair of section 6 (candidate `pm7500` `f5bff485…` is the one built for that repair, notes 17:36). They crash in the same chain with the same PC offset. The older gate runs (14:11, 14:56, 15:11, before section 6) were not read for this report.
- The faulting value is a different one: the section 6 crash read the dead dialog `01FC54E0`; here the notes give DAR `0021A4B0`. What lives at `0021A4B0`: `UNKNOWN`.

So the answer is: **not FBB-24; the same family as FBB-11 section 6, but a case the section 6 repair does not cover** (probably a window or port that is not in the released stack; `HYPOTHESIS`). The promotion review (notes 17:55) already recorded a follow-up after the batch: unlink the dead window records before `HideLayer`. Whether that covers this case is `UNKNOWN`. The two next steps the notes name (dispose of the window, list and edit record before `ExitToShell` in a second build; run the same probe without the three calls on the old disk) were not run in the records read.

**Why the gate did not stop on it.** The gate compares the two log files with the accepted lines (`SR68.txt`, `SRPPC.txt`) and nothing after `END`; a crash after `END` does not change its verdict. The crash is therefore present in all three gate runs and not counted in them. This is a limit of the test, not a pass of the quit.

### 2.6 The Accepted Lines (`VERIFIED`)

The accepted lines used by the gate (`SR68.txt` 522 bytes, `SRPPC.txt` 493 bytes) are byte for byte the logs of local run `20261223_121904`. That is the run of the repaired disk of the morning: the gate compares the candidate with the repaired disk's own earlier output and with the PowerPC twin, **not** with System 7.5.5. The values themselves are plausible by construction (the PowerPC programs call the same libraries natively). The 7.5.5 run of 20:46 (section 1) agrees on every value except the `h` of `TEGetPoint`, which is one larger there.

## 3. Code, Shim, or Patch Changes

All in `tools/host/goldenpatch/stage4b.c` (the project's patcher), two operations at the end of the table. Nothing else changes: no emulator patch, no change to R1.

**`lists_last_click_glue`** (after `lists_missing_cell_length`; library Lists, data fork). One word, `LLastClick_TrapTableGlue`:

| Offset | Before | After | Meaning |
|---|---|---|---|
| `0x7B6C` | `0x80610048` | `0x80610040` | `lwz r3,72(r1)` → `lwz r3,64(r1)`: return the stored Cell |

The words at `0x7B4C`, `0x7B68` and `0x7B70` are checked as context and stay. Lists' hash after this operation: `d0a0c105e9f4d42f974183bb373d3f6d910f1efdb92403809346c5b2894394a0`. A second run leaves the library as it is.

**`intermediatelibs_struct_results`** (library IntermediateLibsBundle, both forks). Mixed Mode passes no result address, so the three 68K calls must reach a glue:
- `ListsDIL` imports `LLastClick_TrapTableGlue` instead of `LLastClick`.
- `TextEditDIL` imports `TEGetPoint_TrapTableGlue` instead of `TEGetPoint`.
- `TextUtilsDIL` gets a glue of its own for `FindScriptRun`, because TextUtils exports none: 19 words in a new code section of the DIL, a transition vector in the DIL's data (words 41 and 42 of its 40-slot table), and slot 3 of the table points at that vector. The glue takes the three arguments, passes the address of a 2-byte result first, and returns the result in the low half of `r3`. Code of the glue (a few lines): `mr r6,r5` / `mr r5,r4` / `mr r4,r3` / `addi r3,r1,56` / `bctrl` / `lhz r3,56(r1)`.
- An export in TextUtils itself was not chosen, because its export tables and packed data would have to be rebuilt; a routine in the project's own library would need a trap table entry changed at run time (development log).
- **Layout:** the three containers grow, so they are written anew at the end of the bundle's data fork (16-byte aligned) and only their `cfrg` offset and length change; all other containers stay where they are. PowerPC programs call TextUtils directly and are not affected.
- **Checks in the operation:** input hashes of both forks (data `a7c8c977…`, resource `8f13be94…`); the PEF headers, the loader and the relocation tables are checked before anything is written; output hashes data `64b7622f…`, resource `240a3ec2…`. A second run leaves the bundle as it is.
- Sizes of the forks before and after: `UNKNOWN` (not in the records read).

**Operations and tests.** 114 operations in the build of 11:51 (notes). Unit tests: `lastclick_twice`, `lastclick_patch_ok`, `lastclick_glue`, `lastclick_real_ok`, `lastclick_wrong_hash`, `lastclick_wrong_context`, `lastclick_wrong_word`, `lastclick_wrong_result`, `structres_patch_ok`, `structres_real_ok`, `structres_wrong_hash`, `structres_wrong_rsrc_hash`, `structres_wrong_result`, `structres_half`, `structres_wrong_import`, `structres_wrong_reloc` (case names in `tests/unit/test_goldenpatch_rsrc_guard.c`; the refusal cases are also listed in `CMakeLists.txt`). The test files `ListsLastClick_*` and `StructLibs_*` of `build/b12ops` must be present or two tests skip (merge note in the notes). `make check`: 459 of 459 in the build of 11:51 (notes); an MSVC warning (C4702, unreachable code) in the same code was fixed afterwards.

**Repository state.** The change is in local commits of the candidate tree (`17db111`, from `707e6a1`); neither is pushed.

## 4. Verification Matrix

Machine runs are named by the local run folder (scratch evidence, not published).

| Run | Machine | Disk | What was done | Result (log lines) | Verdict |
|---|---|---|---|---|---|
| local run `20261223_115355` | `pm7500` | unrepaired | SRProbe68K, then SRProbePPC | 68K: 23 bytes, stops after `TE teLength=16`; PPC: 493 bytes, `END steps=11` | **FAIL (reproduces)** |
| local run `20261223_115738` | `pm7500` | repaired | same | 68K: 522 bytes, `END steps=12`, `low memory 0..19 unchanged=1`; PPC: 0 bytes (alert) | 68K **PASS**; PPC **INVALID** (alert in the way) |
| local run `20261223_121904` | `pm7500` | repaired | PowerPC probe first, then 68K, with the debugger chain | PPC 493 bytes `END steps=11`; 68K 522 bytes `END steps=12`; both equal the accepted lines; quit crash with the chain of 2.5 | **PASS** (values); quit crash noted |
| local run `20261223_181839_pm7500_SRPPC_SR68` (gate `srp`, 18:18:38 to 18:21:34) | `pm7500` | candidate `f5bff485…` | same | PPC 493 bytes `END`; 68K 522 bytes `END`; `PROBE SR68 same as accepted`, `PROBE SRPPC same as accepted`; quit crash, PC `74B1C7F8` | **PASS** (judge `ok`) |
| local run `20261223_184754_pmg3dt_SRPPC_SR68` (gate `srp`, 18:47:54 to 18:50:47) | `pmg3dt` | candidate `c9b4fb4c…` | same | same lines as the 7500 | **PASS** (judge `ok`) |
| local run `20261223_192038_pm7100_SRPPC_SR68` (gate `srp`, 19:20:38 to 19:23:27) | `pm7100` | candidate `d76142f9…` | same | same lines as the 7500 | **PASS** (judge `ok`) |
| unit tests | host | — | `make check` | 459 of 459 (build of 11:51) | **PASS** |
| local run `20261223_204534` | System 7.5.5 | reference | SR68 and SRPPC | both `END`, 522 and 493 bytes; equal to the accepted lines except `TEGetPoint` `h` one larger (section 1) | reference behaviour; 1-pixel difference `UNKNOWN` |

- The gate had 134 jobs; the three `srp` jobs were judged `ok` by the script, with no hand judging.
- **Not tested:** other 68K programs that call the three routines (no program of the programs disks was checked for them); the unrepaired `LLastClick` and `FindScriptRun` live; real hardware.
- **Regressions:** the gate's other jobs ran on the same disks; FBB-24's two operations add no entry to them. The record of the gate as a whole is in the batch report, not here.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row FBB-24; `CHANGELOG.md` line; [documentation index](../README.md) (Failures table). The CHANGELOG line and the development log entry of 2026-12-23 say the same as this report since the promotion.
- **Related:** [FBB-3](FBB-3_fixmath-extended.md) (the four conversion routines wrong in the same trap table), [FBB-11](FBB-11_macdraw-cancel-stack.md) section 6 (the family of the quit crash in 2.5).
- **Next failure:** the quit crash of SRProbe68K in 2.5, not numbered: it is the owner's call whether it gets a number or goes under FBB-11. Evidence that isolates it: the same chain and PC offset on all three machines after the section 6 repair, and a window that is not in the released stack.
