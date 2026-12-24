# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-66 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F66-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The code is the Resource Manager library and is the same on all three. Live runs on the batch-13 disk were made on the 7500.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Failing baseline: the batch-13 disks. Candidate: the disks of batches 14 + 15, `pm7500` SHA-256 `f5bff485…`, Beige G3 `c9b4fb4c…`, `pm7100` `d76142f9…`. The `Resources` library is D11E4's own, with this project's patch.  
**Status:** **FAILURE F-66 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23 (decision 10 of that morning, "Changes saved without a question"). The Resource Manager's own bit, "map changed" (`mapChanged`, 0x20), was never set.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** ResEdit 2.1.3 saves changes to a resource file without asking "Save changes?". The first runs were made in the Shut Down study (F-58): ResEdit quit at once, in all three runs of the Cancel study on the batch-13 disk (local runs `20261223_111008_resedit_cancel`, `20261223_112702_resedit_save`, `20261223_121641_resedit_dontsave`: "the program quit without waiting for an answer", `GONE` within a second, no question on the screen). On System 7.5.5 the same program asks.

**Root cause (`VERIFIED`, by reading the code and by probe programs).**

- A program learns that a resource file has unsaved changes from the file's attribute word, bit `mapChanged` (0x20), read with `GetResFileAttrs`. ResEdit tests this bit in 12 places.
- D11E4's `Resources` library never sets the bit. The file record's attribute byte (+24) is written only by `SetResFileAttrs` and `SetResFileReadOnlyState`. `AddResource`, `ChangedResource`, `RemoveResource`, `SetResInfo` and `SetResAttrs` leave it alone. System 7.5.5 sets it in all five.
- The other half: `CloseResFile` and the end of a program always write all changes, whatever the bit says. A program that clears the bit to say "Don't Save" is ignored.
- ResEdit sets the bit itself when it creates or edits a resource, and then it does ask. Its Cut command (Cmd-X on a selected resource) calls only `RemoveResource`, so nothing sets the bit there. That is the case that fails.

**Fix (`VERIFIED` in the probe on all three machines).** `goldenpatch` operation `resources_map_changed` makes the five calls set the bit as System 7.5.5 does, keeps the bits 0x40 and 0x20 out of the container's attribute byte, and lets `CloseResFile` and the end of a program write only while the bit is set. In the candidate, ResEdit asks "Save "KCS Doc" before closing?" at Shut Down after a Cut (local run `20261223_194910_pm7500_resedit_cancel_shutdown`, picture looked at).

**Still open.** The save question was seen on one machine (`pm7500`); the three-way test of the Cancel study (Cancel, Save, Don't Save with ResEdit) has not been repeated with the file contents checked (section 4). The probe cases after its first 88 steps were run on System 7.5.5 afterwards (section 2.4, last bullet).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The Shut Down helper sends no 'may I ask a question' flag, so ResEdit stays silent" (the `inte` attribute of F-24 and F-58).** `DISPROVEN`: even ResEdit's own Cmd-Q on the batch-13 disk asked nothing after a Cut (side session, 2026-12-23 09:56). The event flag is not the cause.
- **"ResEdit never asks on Copland."** `DISPROVEN`: after a resource was created and text typed, ResEdit did ask at Cmd-Q, with the map attributes 0x60 on disk (side session, 10:31, claim 553). ResEdit sets 0x20 itself on create and edit (section 2.2).
- **"A cleared bit is honoured at close as a discard."** `DISPROVEN` as a statement about Copland: on a Copland batch-13 disk the changes were written although the program had cleared 0x20 (probe run `20261223_110558`, cases A to D, with the raw disk read). On System 7.5.5 the changes are not written (section 2.4).

### 2.2 What ResEdit Does (`VERIFIED`, disassembly by the side session, claims 554 to 559)

- On create or edit, ResEdit sets 0x20 itself (`CODE` 1 +0x3248).
- At close it asks if `GetResFileAttrs` & 0x20 is set (`CODE` 2 +0x15B4).
- Cut uses only `RmveResource`, so nothing in ResEdit sets the bit there. With D11E4's library nothing else does either.
- On save ResEdit adds 0x40 to the attributes. Copland's `RsrcFile_Update` wrote the byte unchanged, so 0x60 stayed on disk; System 7.5.5 wrote 0x00.

### 2.3 What the Library Does (`VERIFIED`, code reading and probe)

Offsets are in the `Resources` library's code section (PEF), batch-13 build, SHA-256 `ecaec6d5…` (the pin in the patcher).

- Attribute byte of the file record at +24. Writers: `_eRMSetResFileAttrs` (0x21C8) and `_eRMSetResFileReadOnlyState` (0x2B94). `_eRMAddResource` (0x1C6C), `_eRMChangedResource` (0x1DB8) and `_eRMRemoveResource` (0x1F58) do not touch it.
- `CloseResFile` (`_eRMCloseResFile` +0x292C) → glue 0x11460 → the library's own exported `UpdateResFile` (its address in the table of contents is data+0x3B8) → `RsrcFile_Update`. So a close always updates (`VERIFIED`, read, 11:25).
- `RsrcFile_TermNormal` (+0x99B8) calls `RsrcFile_Update` at the end of a program in the same way.
- Probe on the batch-13 disk (run `20261223_110558`, the same probe as on System 7.5.5): no call sets 0x20; `CloseResFile` writes the changes although 0x20 was cleared; `UpdateResFile` leaves 0x20 on the disk. One of the six probe programs did not end ("5 of 6 END", the reason is not in the records: `UNKNOWN`).

### 2.4 How System 7.5.5 Behaves (`VERIFIED`, probe on the reference machine, local run `win755 20261223_103032`, 88 steps, 68K and PowerPC probe equal line for line)

- 0x20 is set by `ChangedResource`, `SetResInfo` and `SetResAttrs`.
- 0x60 is set by `AddResource`, `RemoveResource` and `ChangedResource` after a size change. The same with a read-only map (0xA0/0xE0); `UpdateResFile` then gives −199.
- `WriteResource` leaves the bits alone. `UpdateResFile` gives 0x00.
- Clearing 0x20 by hand before `CloseResFile` means the change is not written (cases A, B, D).
- A protected resource: `ChangedResource` gives −198 and `RemoveResource` −196.
- Case C (remove, clear 0x20, close; 0x40 is left) leaves an **empty** resource file on System 7.5.5. This looks like a fault of 7.5.5 itself and is not copied (`STRONGLY SUPPORTED`; the reason is not measured).
- Cases F to P and the "added and written" case I (`VERIFIED`, local run `20261223_204248` on System 7.5.5, 20:42 to 20:46, compared by the coordinator with the gate's `rmp` run on `pm7500`; the 68K and the PowerPC probe give the same lines): the container's contents are equal, with the order of the entries ignored, in step 18g and in cases A, B, D, E, G, H, I, J, K, L, M, O and P. Cases C, F and N differ. Case C is described above. In case F (change, clear the bit, explicit `UpdateResFile`, close) System 7.5.5 leaves resource 128 as it was (data `1111…` and attribute `0000` on disk; the resource in memory still reads `0002`, changed, after the update); Copland writes the change (`C3C3C3C3 1111…`, attribute `0000`). That is a deviation of this repair that the owner has not decided on (match 7.5.5, or keep). Case N belongs to F-68. The lengths of the container differ in cases B, C, I, J and M (7.5.5 compacts the file differently); no data is lost in either system.

### 2.5 Findings of the Review (`VERIFIED`, read)

All callers that change the resource directory are covered: `ChangedResource`, `SetResInfo`, `SetResAttrs`, `AddResource`, `RemoveResource`. `SetResourceSize` and `WritePartialResource` write to the container directly; the flush at close finishes them. The Finder's desktop-file flush also tests these bits and can now run; it only matters for disks with the old "Desktop" file (a fallback without the desktop database).

## 3. Code, Shim, or Patch Changes

Candidate source commit: `TEMP F-66: Resources sets mapChanged and honours a cleared bit (resources_map_changed)` (batch-15 work tree; the same change was rebased on the merged tree). Eight files, 815 lines added.

- **`tools/host/goldenpatch/stage4b.c`, operation `resources_map_changed`** (`Resources` data fork of `:System Libraries:Resources`). Input pin `ecaec6d5…` (refused if it differs); output pin SHA-256 `303652bd93c006e2aafe2b1bd9b521a4b03b4204b0eba47aa445cf6944e8977e`. Ten words in the code section become a branch to appended code (the code section is grown). The operations of F-68 (`coreresources_tree_links`, `resources_renamed_lookup`) follow in the table, so the hash on the final disk is `UNKNOWN` (not read).

  | Site (code offset) | Original word | New code |
  |---|---|---|
  | `_eRMChangedResource` 0x1E30 | `lwz r3,64(r1)` | on success set 0x20 |
  | `_eRMSetResAttributes` 0x1490 | `lwz r3,56(r1)` | on success set 0x20 |
  | `_eRMSetResInfo` 0x1F08 | `sth r3,64(r1)` | on success set 0x20 |
  | `_eRMAddResource` 0x1D64 | `lwz r3,104(r1)` | success path: set 0x60 |
  | `_eRMRemoveResource` 0x1FF0 | `stw r3,56(r1)` | on success set 0x60 |
  | `RsrcFile_Update` 0xA410 | `bl RMCSetFileAttributes` | the container does not get 0x60 |
  | `RsrcFile_Update` 0xA434 | `sth r3,56(r1)` | after a good update clear 0x60 in the record |
  | `NewFile` 0xA78C | `lwz r3,88(r1)` | mask 0x60 after loading the attributes |
  | `_eRMCloseResFile` 0x292C | `bl UpdateResFile` | update only while 0x20 is set; else flush (below) |
  | `RsrcFile_TermNormal` 0x99B8 | `bl RsrcFile_Update` | the same |

- **The flush when 0x20 is cleared.** Nothing is marshalled from the changes. What `WriteResource` has already taken (the entry's committed data, entry +20; not added, not removed) is still written with those bytes, and the container is flushed. A read-only file is left alone. An explicit `UpdateResFile` is not gated.
- **Disk.** The new code does not fit in the library's allocation blocks. `grow_data_fork` in the same file gives the fork a longer last extent, or a further extent from the allocation pointer, and updates the volume bitmap, the free count and the catalog record.
- **Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`, wired in `CMakeLists.txt`): `rsrcmap_patch_ok`, `rsrcmap_rules`, `rsrcmap_real_ok` (the reference bytes of a local work folder, skipped on a host without it), `growfork_ok` and thirteen refusal cases (`rsrcmap_twice`, `_wrong_hash`, `_wrong_result`, and one `_wrong_<site>` case for each of the ten sites: `changed`, `attrs`, `info`, `add`, `remove`, `setattr`, `updated`, `newfile`, `close`, `term`). The pass count of the whole run for this commit is `UNKNOWN` (notes: "113 ops", 434 or 435 tests were quoted for other trees).
- **Differences from System 7.5.5 (`VERIFIED`, probe).** `ChangedResource` after a size change gives 0x60 there and 0x20 here (probe step 14b). An added resource that was only written and then had its bit cleared is not kept here (case I); the same case on 7.5.5 gives the same contents. The order of the entries in the container's map differs (cases A and B list 132 down to 128 here and 128 up to 132 on 7.5.5; step 18g is ordered differently, not as a plain reversal; the contents are equal). Case C ends with 5 resources here and with none on 7.5.5; in case F 7.5.5 does not write the change and Copland does.
- **Zero** changes to ResEdit, to the Finder or to the emulator.

## 4. Verification Matrix

Probe program: `RMProbe68K` and `RMProbePPC`, the same steps; each log ends with `RMPROBE END`. Dates of the container ("md=") differ from run to run and are not compared.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| local run `win755 20261223_103032` (88 steps) | System 7.5.5 reference machine | 7.5.5 | bits as in section 2.4; 68K = PPC | **reference** |
| `20261223_110558` (wincop) | `pm7500` | batch 13 | no call sets 0x20; close writes after 0x20 was cleared; `UpdateResFile` leaves 0x20 | **FAIL (reproduces)** |
| `20261223_111008_resedit_cancel`, `20261223_112702_resedit_save`, `20261223_121641_resedit_dontsave` | `pm7500` | batch 13 (the last: measuring program) | ResEdit quits without a question after a Cut | **FAIL (reproduces)** |
| `f66 20261223_121403` (probe, 125 steps, ends `RMPROBE END`; log "RESULT 2 of 2 logs complete") | `pm7500` | first build of the repair | 0x20/0x60 set and cleared as designed; case A: file left alone; 68K = PPC | **PASS** |
| gate `rmp pm7500` (17:49 to 20:38 gate; probe run `20261223_180657`) | `pm7500` | candidate `f5bff485…` | 188 steps, both logs end; 68K = PPC except dates | **PASS** |
| gate `rmp pmg3dt` (`20261223_184649`) | `pmg3dt` | candidate `c9b4fb4c…` | the same; log equal to the 7500's except dates | **PASS** |
| gate `rmp pm7100` (`20261223_190900`) | `pm7100` | candidate `d76142f9…` | the same | **PASS** |
| gate `can-resedit-cancel-shutdown pm7500` (`20261223_194910`; an earlier run `20261223_162750` on an earlier build gave the same result) | `pm7500` | candidate | ResEdit: new resource, text typed, select all, Cut; Shut Down. The question "Save "KCS Doc" before closing?" appears (Yes, No, Cancel). Cancel: the Mac stays on. Shut Down again, "No": the Mac goes down. Summary "as expected". The log also holds debug-message (0x0451) assert lines, not traced: `Lists.c` and `MemoryCall.c` when the question appears, `ResourceShadow.c` (lines 364, 368) and `ResourceContext.c` (line 285) at the last shutdown, and "no picture 7_after_second" | **PASS for the question** |

Findings in the probe logs of the candidate (`VERIFIED`):

- Cases A, B and D (change, add, change and release; 0x20 cleared; close): the container's contents are unchanged. As on 7.5.5.
- Case E (change, close): written. Case F (change, clear, explicit `UpdateResFile`, close): written. Case G (change, `WriteResource`, handle changed again, clear, close): the committed bytes are written. Case H (cleared, released, set again, close): written.
- Case I (add, write, clear, close): the resource is not kept; 7.5.5 gives the same contents.
- Cases J to P (rename, swap, remove, overwrite, `UpdateResFile`): the probe ends at step 188 on all three machines; they belong to F-68.
- The 68K and PowerPC probes give the same lines except dates on all three machines.

**Differences from System 7.5.5 seen in the matching cases (`VERIFIED`).** In A and D the container's modification date does not change here, while on 7.5.5 it does (contents equal). In B the container is 454 bytes here and 486 on 7.5.5 (contents equal). Case C differs, as in section 3. Whether the date or length difference matters to any program: `UNKNOWN`.

**The same gate.** 134 jobs were run on the three candidate disks (gate log of 2026-12-23, 17:49 to 20:38). The gate script marked five jobs BAD: the three `f67` jobs and `bbz` were judged PASS by hand (a wrong file path in the script and a harness message), and `snd-quit` on `pmg3dt` hung once with six emulators running and passed in three repeats (`STRONGLY SUPPORTED`, judged by the coordinator, not in the gate log). None of the five touches this failure. The CST and WSR jobs, `rmp` and the Cancel jobs were `ok`.

**Not yet done.**

- The three-way ResEdit test of the Cancel study (Cancel, Save, Don't Save), repeated on a disk with this repair, with the resource file read back from a copy of the disk. The gate job above ran one path, and the listing of the file after it ("KCS Doc after") shows a resource fork of 14,943 bytes without a value from before to compare with: whether "No" kept the file unchanged is `UNKNOWN`.
- ResEdit on `pmg3dt` and `pm7100`.
- Comparison of the whole ResEdit session with System 7.5.5: not run (only the probe was compared).
- The owner's decision on case F (see section 2.4).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and `documentation/README.md` index link (the three lines are in `F-66.rows.md`); the development log of 2026-12-23 has the entry "F-66: the Resource Manager never set `mapChanged`".
- The CHANGELOG line and the development log say the same as this report since the promotion.
- Related: F-68 (a new ID from `SetResInfo` was never saved) uses the same library and its cases J to P; with a cleared bit the new ID is dropped with the other changes. F-64 explains why BBEdit's Save failed on the batch-13 disk.
- **Next:** F-67 (ResEdit's "Create New Resource" in an empty file did nothing, repaired in `Lists`) — the part of the same ResEdit session that precedes the case above.
