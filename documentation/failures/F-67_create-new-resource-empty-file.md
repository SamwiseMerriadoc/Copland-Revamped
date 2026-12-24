# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-67 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F67-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The fault was seen and the first repair tried live on the 7500; the repaired disks of all three machines were run in the gate. Guest RAM of these runs: 128 MB (`VERIFIED`: `ram_mb` 128 in the run's `result.json` and the emulator arguments in its `dingusppc.log`; checked on the old and new runs and on the gate runs of `pm7500` and `pmg3dt`; the `pm7100` gate run has two banks of 64 MB).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), candidate disks of batches 14 + 15: `pm7500` `f5bff485…`, Beige G3 `c9b4fb4c…`, `pm7100` `d76142f9…` (SHA-256 prefixes). The repaired file is `System Libraries:Lists`.  
**Status:** **FAILURE F-67 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23 at about 10:55, after the cause was found and the System 7.5.5 behaviour was measured.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** In ResEdit, a new empty file is made (File, New) and Resource, "Create New Resource", is chosen. The type is typed (here `TEXT`) and Return is pressed. Nothing happens. No editor window opens and no resource is stored. The same command works in a file that already has resources (run `20261223_102148_rsP_pm7500`, noted in the session log: TEXT 128 created in a file with resources; nothing in an empty file). In the empty file the debugger channel shows `0x0451` assert messages from `:Lists.c`, at lines 389, 1061, 1197 and 1319, and one from `:Source:WindowEvents.c`, line 976 (run `20261223_112950_old`). No `0x044d` task exception is reported in any run named here.

**Root cause (`VERIFIED` by reading and by probes on both systems).** The Lists library's `LGetCell` call stores a length of 0 in the caller's length variable when the cell does not exist. System 7.5.5 leaves that variable as it was. ResEdit asks for a cell that is not there (the first row of an empty list) and reads the 0 as "a free cell". It then skips adding a row. The type is never stored in the list and `AddResource` is never called. Nothing in ResEdit is wrong.

**Fix (`VERIFIED`).** One instruction in Lists, the store of the 0, becomes a `nop`. Run on the `pm7500` disk: Create New Resource opens "TEXT/styl ID = 128", the typed text is saved, and the file holds it afterwards. The three candidate disks give the same result in the final gate. What is `UNKNOWN`: the same ResEdit steps on System 7.5.5 itself (not yet run), and whether a program that calls `LGetCell` for a missing cell and relies on the old 0 exists (none was found in the programs read, see 2.4).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"ResEdit's Create New Resource is broken in general."** `DISPROVEN`: in a file that already holds resources the command works (run `20261223_102148_rsP_pm7500`, TEXT 128 on disk, as recorded in the session log; the run's own files were not re-read for this report).
- **"The new editor window opens and only the display fails."** `DISPROVEN` by the file: after the old run the file's resource fork holds no `hello f67` (see 4).
- **"The List Manager asserts are only noise."** Not supported: they are the visible mark of the fault. The asserts that name `validCell==true` come from asking for cells that do not exist (2.2). They are `0x0451` debug messages, not task exceptions.

### 2.2 The Cell Lookup (`VERIFIED`)

- **Where.** `System Libraries:Lists` (the input fork has SHA-256 `77833f6b…`; the repaired fork `ba39e027…`). The function is `_eLGetCell`, which starts at code offset `0x2274` (read in the disassembly of the local run folder `f67`). The branch of the missing cell is at `0x22F4`, `b 0x2360`. The only branch into `0x2360` found in the function is that one (read by the session; the log says "only 0x22F4 branches to 0x2360").
- **The code, as read:**

| Code offset | Word | Instruction | Meaning |
|---|---|---|---|
| `0x22F4` | `0x4800006C` | `b 0x2360` | the cell is not valid |
| `0x2360` | `0x8061006C` | `lwz r3,108(r1)` | load the pointer to the caller's length |
| `0x2364` | `0x38800000` | `li r4,0` | value 0 |
| `0x2368` | `0xB0830000` | `sth r4,0(r3)` | **store 0 in `*dataLen`** |
| `0x236C` | `0x38210050` | `addi r1,r1,80` | return |

- **ResEdit's side (`STRONGLY SUPPORTED`, read by a second session and confirmed in the run logs).** The sorted insert in ResEdit's `CODE 2` asks `LGetCell` at offsets `+0x50E`, `+0x582`, `+0x598` and `+0x61A`. In an empty list the answer is "no such cell" with a length of 0. The program takes that as an empty cell it may use and goes past `LAddRow`.

### 2.3 What System 7.5.5 Does (`VERIFIED`, local runs `20261223_105027` on 7.5.5 and `20261223_110558` on Copland, both in the PowerPC probe `LMPPC.txt`; the 68K probe `LM68.txt` agrees on 7.5.5)

A test program calls `LGetCell` with a length preset to 4 and a buffer filled with `A5`. The value is the length after the call.

| Call | 7.5.5 | Copland before the repair |
|---|---|---|
| `LGetCell(0,-1)`, empty list | 4 | 0 |
| `LGetCell(0,0)`, empty list | 4 | 0 |
| `LGetCell(0,5)`, empty list | 4 | 0 |
| `LGetCell(0,3)`, `(1,0)`, `(-1,0)`, `(0,-1)` in a list of 3 rows | 4 | 0 |
| `LGetCell(0,1)`, an existing empty cell | 0 | 0 |

For a cell that does not exist the buffer keeps its fill value, on both systems. The probe's part "C: ResEdit's sequence" shows the result. On 7.5.5: `LGetCell(0,-1)` leaves length 4, `LAddRow(1,0)` is called, the cell gets `TEXT`, the selection works; the probe ends with `LMPROBE END steps=43`. On Copland: `LGetCell(0,-1)` gives length 0, and the probe prints "LAddRow skipped: dataLen is 0", the same decision ResEdit takes; it ends with `LMPROBE END steps=42`. The 68K probe on Copland stops at `LAddRow(0,0)` in part A without an end line; the session logged this as a separate fault of `LLastClick` from a 68K program, numbered [FBB-24](FBB-24_struct-results-68k.md) at 11:44, and it has nothing to do with F-67.

Other values the session measured on 7.5.5 in the same probes and recorded in the log (not changed by this repair): `LGetCellDataLocation` of an invalid cell gives -1 and -1 on both systems; `LRect` of a cell outside the list is the computed rectangle on 7.5.5 (`rect=58,10,74,110` for `(0,3)` in the three-row list), where Copland gives `0,0,0,0`. That `LRect` difference stays open and is not part of F-67.

### 2.4 Other Callers (`STRONGLY SUPPORTED`, read at their call sites)

The development log records that Finder, Chooser, Printing, ColorPicker, AppearanceCPBundle and MonitorsCP ask `LGetCell` only for cells they have checked or know to exist, or do not depend on the 0, and that the drawing procedure runs only for existing cells (Lists code `+0x4AE0`). The methods of the icon list panel in AppearanceCPBundle take their cell from an index without a check of their own. That is the one theoretical caller that could see the change. It was put into the live run (steps `14_appearance` and `15_click*`), but most clicks of that part were not done (4). Whether the panel behaves the same is therefore `UNKNOWN`. A caller that needed the 0 for a missing cell would now see its own old value; no such caller is known.

### 2.5 What the Repair Does Not Remove (`VERIFIED`)

After the repair the debugger channel still shows `0x0451` messages from `:Lists.c` (lines 389, 1061 and 1197) and `WindowEvents.c` line 976 in the same ResEdit steps: 12 `0x0451` lines in the repaired run against 26 in the old one (run logs `new.log` and `old.log` of the local run folder `f67t`). The asserts at 1319 (`SetCellDataFailed`) are gone. The remaining ones come from the same empty list when ResEdit draws it; they are asserts in Copland's code that 7.5.5 does not have. They do not stop anything. Their cause is not analysed: `UNKNOWN`.

## 3. Code, Shim, or Patch Changes

No change to the emulator. One `goldenpatch` operation, no binary patch outside it.

- `tools/host/goldenpatch/stage4b.c`, operation `lists_missing_cell_length` (local commit `9b9130f`, in the candidate's history; first made as `8c81dbc`): in `:System Libraries:Lists`, code offset `0x2368`, `0xB0830000` (`sth r4,0(r3)`) becomes `0x60000000` (`nop`). The four neighbouring words (`0x22F4`, `0x2360`, `0x2364`, `0x236C`) are checked as context. The assert before the store stays. An existing empty cell still gets length 0. The input fork must have SHA-256 `77833f6b8ddc52413bfcb93cd5aac80c06fccbde80d32a0f51385aa71b93f78a` and the output is `ba39e027fe2bc88da825fa0ac67954745852cfe3b90e97bc120229b785bce31e`; the tool refuses otherwise. A second run leaves the fork as it is.
- Tests in `tests/unit/test_goldenpatch_rsrc_guard.c`: `celllen_wrong_hash`, `celllen_wrong_context`, `celllen_wrong_store`, `celllen_wrong_result` (each must refuse), `celllen_twice`, `celllen_patch_ok` and `celllen_real_ok` (compares with reference bytes made from the real library, kept locally). The session's check of 11:22 recorded 443 of 443 at the first build of the batch (whether it already counted these seven cases: not stated); the count of the final candidate tree: `UNKNOWN`.
- Documentation of the change: `CHANGELOG.md` and the development log of December 2026 carry an entry dated 2026-12-23.

This is a deviation from D11E4, chosen to match System 7.5.5.

## 4. Verification Matrix

| Run / Task ID | Machine | Disk | What was done | Result | Verdict |
|---|---|---|---|---|---|
| `20261223_102148_rsP_pm7500` (side session's run, from the log) | `pm7500` | batch 13 | Create New Resource in a file with resources, then in an empty file | works with resources; nothing in an empty file; asserts 1061, 1061, 1319, 1319, 1197 only | **FAIL in the empty file (reproduces)** |
| local run `20261223_105027` | System 7.5.5 | reference | List Manager probe, 68K and PowerPC | missing cell leaves the length alone; `LMPROBE END steps=43` | reference behaviour |
| local run `20261223_110558` | `pm7500` | batch 13 (`cop_pm7500_all2`) | the same probe | length becomes 0; ResEdit's sequence skips `LAddRow`; PowerPC probe `END steps=42` | **FAIL (differs from 7.5.5)** |
| `20261223_112950_old` | `pm7500` | without the repair | ResEdit: new file `F67File`, Create New Resource, `TEXT`, Return, type `hello f67`, save, quit | no editor window (picture `10_saved.png`: only the empty file window); 26 `0x0451` lines, 0 `0x044d`; the file's resource fork is 286 bytes and holds no `hello f67` (`SAVED NO`, 1 file) | **FAIL** |
| `20261223_121458_new` | `pm7500` | with the repair | the same steps | window "TEXT/styl ID = 128 from F67File" opens with `hello f67`; 12 `0x0451` lines, 0 `0x044d`; resource fork 319 bytes and holds `hello f67` (`SAVED yes`, 1 file) | **PASS** |
| `20261223_183036_gate8_pm7500` (job 18:30:36 to 18:37:04) | `pm7500` | candidate `f5bff485…` | the same script | steps done; result image `SAVED yes`, 1 file, resource fork 319; 12 `0x0451`, 0 `0x044d` | **PASS (judged by hand)** |
| `20261223_184949_gate8_pmg3dt` (18:49:48 to 18:56:29) | `pmg3dt` | candidate `c9b4fb4c…` | the same script | steps done; `SAVED yes`, 1 file, 319; 12 `0x0451`, 0 `0x044d` | **PASS (judged by hand)** |
| `20261223_192327_gate8_pm7100` (19:23:27 to 19:28:58) | `pm7100` | candidate `d76142f9…` | the same script | steps done; `SAVED yes`, 1 file, 319; 12 `0x0451`, 0 `0x044d` | **PASS (judged by hand)** |

How the gate job read: the script `f67.py` ends with "RESULT steps done" and the job's judge wants a line `SAVED yes` from `f67_saved.py`. The gate's own judge said **BAD** for all three jobs because the script looked for the result images in the wrong folder (`FileNotFoundError` in each job log) while the images were written next to `f67.py`. The three images were then read by hand with the same script: `SAVED yes`, 1 file, resource fork 319 bytes, on all three machines (`VERIFIED`, run again for this report). The verdict above is the hand judgement, not the gate script's. The job was not run again.

- **Same asserts in all runs after the repair.** All four repaired runs print the same 12 `0x0451` lines; no `0x044d` appears. These are debug messages and not failures of the test, but they are not gone (2.5).
- **Parts of the script that did not run cleanly.** In every run some of the pointer moves in the later "Appearance" part ended "click not done, step INVALID" (the pointer was not found; step INVALID in the gate jobs: `pm7500` 1, `pmg3dt` 3, `pm7100` 0, although each job logged several "pointer seek failed; re-homing" lines; the two earlier runs `old` and `new`: 2 each). Those steps come after the save and the quit. They did not touch ResEdit. The repair's one theoretical risk, the Appearance icon list (2.4), was therefore not exercised fully: `UNKNOWN`.
- **Earlier gate on other disks** (13:09 to 17:10, before a later merge): the same job saved `yes` on `pm7100` (15:30) and `pmg3dt` (17:06, second try; the first try at 14:57 was `SeekMissed` on ResEdit's animated splash, not a Copland fault, and the `pm7500` job's judge read the wrong folder in the same way). Not used for the status.
- **Not tested:** the same ResEdit steps on System 7.5.5 (comparison: not yet run); real hardware; the Appearance panel with the repair.
- **Disk check:** `hfscheck` on the gate result images was not read for the final gate (`UNKNOWN`); for the earlier gate the session recorded 0 problems on the `pm7500` image.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-67; `CHANGELOG.md` line; [documentation index](../README.md) (Failures table). The development log of December 2026 carries the entry "F-67".
- **Related:** F-66 (ResEdit's saving without a question; same program, different cause: the resource file's "changed" bit), F-68 (a new resource ID is not saved). [FBB-24](FBB-24_struct-results-68k.md) (the 68K `LLastClick`, noted at 11:13 as a separate record and numbered at 11:44). One more List Manager difference measured on the way has no number: `LRect` outside the list (`0,0,0,0` on Copland, the computed rectangle on 7.5.5).
- **Next failure:** none isolated from this record. Open from it: the asserts that remain in 2.5.
