# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-68 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F68-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The fault was seen on the 7500 (a 68K and a PowerPC test program). The repair was tried live on the 7500 and, in the gate, on all three machines. Guest RAM of these runs: the harness default of 128 MB (not printed in the run logs, so `STRONGLY SUPPORTED`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), candidate disks of batches 14 + 15: `pm7500` `f5bff485…`, Beige G3 `c9b4fb4c…`, `pm7100` `d76142f9…` (SHA-256 prefixes). The repaired files are `System Libraries:Resources` and `System Libraries:CoreResources`.  
**Status:** **FAILURE F-68 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23 at about 11:44 ("Yes, both", together with FBB-24). The second defect found on the way (the index of CoreResources, section 2.4) has no number of its own; it is part of this repair.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program gives a resource a new ID with `SetResInfo` and then updates or closes the file. The call returns no error, but the new ID never reaches the file. In local run `20261223_110558` (batch-13 disk, before any repair of this series), `SetResInfo(130 -> 230 'Renamed')` returned 0. After the update and a close, the file still held ID 130 and had no ID 230 (probe step 18g). The notes also record assert messages at `ResourceDirectory.c` lines 1902, 2041, 2044 and 2047 in that run (the notes write "x4"; the log itself was not re-read for this report).

**More symptoms (`STRONGLY SUPPORTED`, reading of the code; the probe of that run had no cases for them).** Data written after the rename was lost, a `RemoveResource` after the rename removed nothing, and a new ID that another resource already had could overwrite that resource.

**Root cause (`VERIFIED` in the code; two parts).**
1. `RsrcDir_SetInfo` writes the new ID over the old one in the directory entry. Eleven places then ask CoreResources for the resource by the ID in that entry. The container still has the old ID, so the lookup finds nothing and the update writes nothing.
2. Behind it, a second D11E4 defect: `TBinaryTree::Delete` in CoreResources leaves the left and right links of the node it takes out, and `Insert` does not clear them. A record that moves to a new ID comes back with its old children, and the index of the file gets a loop. Nothing reached this code before the first repair. With only the first repair, the probe hung in `CloseResFile` (local runs `20261223_122549`, `20261223_123502`).

**Fix (`VERIFIED`).** Two `goldenpatch` operations:
- `coreresources_tree_links`: `Delete` clears both links of the node it returns.
- `resources_renamed_lookup`: the directory entry keeps the container's ID until the update. The update moves every renamed resource to a free ID first, then to its new ID (so two resources can swap). A new ID that stays taken is refused: the resource stays at its old ID, with its data, and loses nothing.

Both probes (68K and PowerPC) run to their end on all three machines, with the same file contents as the accepted lines, in the gate of 2026-12-23 (17:49 to 20:38).

**Compared with System 7.5.5 afterwards** (section 2.6): cases F to P were run on 7.5.5 at 20:42 to 20:46. The contents are equal in all of them except case N and F-66's case F. In case N 7.5.5 makes a second resource with the ID 129 and Copland keeps the renamed resource at 128; no data is lost in either. Whether to match 7.5.5 is the owner's decision.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Tell the container at once when the ID changes."** `DISPROVEN` as a repair (design review, notes 11:31): a program that cleared `mapChanged` to discard its changes ("Don't Save") would still have the new ID in the file. The old ID is therefore kept until the update.
- **"One step is enough: change the ID of the record in the index."** `DISPROVEN` by live run: with only `resources_renamed_lookup`, the probe stopped after step 14b (local run `20261223_122549`, 1,026 bytes of the 68K log, the PowerPC probe never started, 0 bytes; repeated as `20261223_123502`, same stop, no halt and no crash, so an endless loop, not a fault).
- **"The hang is a fault of the first repair's own new code."** `STRONGLY SUPPORTED` as disproven: the model of the index (section 2.4) gives the same loop with the unchanged tree code, and the probe ran to its end once only `Delete` was changed (section 4).
- **"System 7.5.5 saves the rename in the same way for every case."** `DISPROVEN` for case N (section 2.6); equal in the other cases of the probe.

### 2.2 The Directory Entry and Its Lookups (`VERIFIED`, code of the `Resources` library; offsets are code offsets)

- `RsrcDir_SetInfo` stores the new ID at +0x4FBC (`sth r5,4(r6)`, the word the patch replaces).
- Eleven `lha r5,4(rX)` instructions pass the entry's ID to the container: +0x50EC, +0x5334, +0x56C8, +0x57FC, +0x5934, +0x5BD8, +0x5F14, +0x886C, +0x8CB4, +0x8FC0 and +0x9020. The last one is the ID the information pass sets; the first ten are lookups.
- `RsrcDir_Update` calls `AddMarkedResourcesToContainer` at +0x4CE0 (where the move to free IDs is hooked in), and returns 0 on success (epilogue +0x4D04). `RsrcFile_Update` checks its result at +0xA3FC (the `nop` after `bl RsrcDir_Update`), where the error hand-over sits.
- `NewResourceEntry` is at +0x7858 and the dispose routine at +0x7A80; both load the entry size 36 (`li r6,36`). The size becomes 44.
- Fields of the 44-byte entry after the repair: +36 the ID the container has, +38 a flag, +40 the ID the container had when the update began.

That these are all the places that use the entry's ID comes from reading the code (notes 11:31, 11:56; `STRONGLY SUPPORTED`). The assert lines of run `20261223_110558` were not re-read for this report.

### 2.3 Why a Plain Move Is Not Enough: Index Keys (`VERIFIED` in the code comment and host tests)

CoreResources keys its records by type and ID in a binary tree. A second record with the same key is silently left out of the tree, and a record outside the tree is not written. So no two records may hold one ID, at any moment of the update. The update therefore does three steps before it adds or writes anything:
1. Every renamed resource goes to a free ID, tried from 16384 (`0x4000`) upward.
2. A new ID that stays taken is refused: it belongs to a resource that is not renamed away, to one being added, or to an earlier renamed one that wants the same ID. A refused resource goes back to its old ID, which can refuse another in turn; this repeats until nothing changes. If its old ID was meanwhile given to an added resource, it keeps the free ID in the file.
3. The others get their new IDs.

A refused resource keeps the program's ID in memory and its flag. Its data and other changes are saved where the container has it, and a later update saves the new ID once it is free. A failing step puts every ID back, and `UpdateResFile` reports the error. With `mapChanged` cleared (F-66's design), `RsrcDir_Update` does not run, so the new ID is dropped with the other changes.

### 2.4 The Index Loop in CoreResources (`STRONGLY SUPPORTED`: disassembly and a model; live proof of the repaired result in section 4)

- `TBinaryTree::Delete` is at code+0x129B0, `Insert` at +0x12CE8 and `SetRecordID` at +0x113E4. `SetResourceInfo` of the container does Delete, `SetRecordID` (writes the ID only), Insert.
- `Delete` returns the node with its own left (+4) and right (+8) links unchanged. `Insert` hangs a node in as a leaf and does not touch them.
- The model `tree_model.py` (local scratch, read from the disassembly, run again for this report) gives, for a tree of keys 128, 130, 131, 132, 200 and the step "130 to 230 through a temporary key":

| Tree code | After the rename, walked in order |
|---|---|
| as D11E4 has it | `131, 132, 200, 230, 131, 132, 200, 230, …` (a loop; 128 is lost) |
| links cleared on Delete | `128, 131, 132, 200, 230` |

  The one-step rename (no temporary key) loops in the same way with the old code. With cleared links, 3,000 random trees of 20 keys with 30 renames each were walked correctly (0 wrong).
- The model is a model: that the real code behaves like it is shown by the live runs of section 4 (the hang before, none after). The real code is not a few lines of Apple code to quote here.
- Repair (`coreresources_tree_links`): five words at code offsets 0x12AA4, 0x12B84 (the two branches into the middle of the exit now go to 0x12C84, the exit's start), and 0x12C88, 0x12C8C, 0x12C90, which become `li r0,0`, `stw r0,4(r3)`, `stw r0,8(r3)`. No caller uses the links of a deleted node: they take the next one first (reading, `STRONGLY SUPPORTED`).

### 2.5 The Probe (`VERIFIED`)

`RMProbe68K` and `RMProbePPC` (the same steps as a 68K and as a PowerPC program) write `RM68.txt` and `RMPPC.txt`. Steps 1 to 18 test the five calls that change a file, then cases A to P each open the file again from a clean copy and print "on disk" with the resources found in the file after the close. Cases relevant to this failure:

| Case | Steps | Accepted result on Copland |
|---|---|---|
| J | 128 to 230, clear `mapChanged`, close | file unchanged (5 resources, old IDs) |
| K | swap 128 and 129, update, close | 128 `was129` (12 B) and 129 `was128` (8 B) |
| L | 128 to 230, change, write, close | 230 `Renamed`, 8 B, new data |
| M | 128 to 230, `RemoveResource`, close | 4 resources left (128 and 230 gone) |
| N | 128 to 129 (which exists), update, close | 5 resources; 129 unchanged; the renamed one stays at 128 with the name `Renamed` |
| O | 128 to 230 to 330, close | 330 `Again` |
| P | 128 to 230, add a new 128, update, close | 6 resources: 230 `Renamed` and 128 `New` |

Step 10 and step 18g: 130 to 230 `Renamed`, after update and close, 18g lists `[230 "Renamed" len=16 …]` and no 130. The 68K and PowerPC logs equal each other except for the `md=` modification dates.

### 2.6 Comparison With System 7.5.5 (`VERIFIED` where a log exists, otherwise `UNKNOWN`)

Two 7.5.5 logs: the older probe of 88 steps (local run `20261223_103032`, 68K), which holds steps 1 to 18 and cases A to E, and the full probe (local run `20261223_204248`, 20:42 to 20:46, 68K and PowerPC, compared with the gate's `rmp` run on `pm7500`; the 68K and the PowerPC probe give the same lines). Against them:

- **Equal:** the resources, names, lengths, attributes and data of step 18g and of cases A, B, D and E (`VERIFIED`: the five lists, compared after sorting). This includes the central point of F-68: after step 10 and the close, 7.5.5 has `230 "Renamed"` and no 130, as the repaired Copland now has.
- **Case C differs** (remove, clear `mapChanged`, close): 7.5.5 ends with an empty map, count 0. Copland keeps all five resources. This is the design of F-66 (`mapChanged` cleared means "discard"), not changed by F-68.
- **Case N** (128 to 129 which exists; `VERIFIED`, run `20261223_204248`): Copland refuses the new ID and keeps all five resources, the renamed one at its old ID 128 with the new name. System 7.5.5 also keeps five resources, but makes a second resource with the ID 129 named "Renamed" and leaves none at 128, so it has two resources with one ID, as the source comment said. No data is lost in either. The refusal is the owner's order of 12:45 ("keep it at its old ID"), not a copy of 7.5.5. Whether to match 7.5.5 is her decision; it does not block the promotion.
- **Step 14b:** the file attributes after `ChangedResource` are `0060` on 7.5.5 and `0020` on Copland (the `0x40` bit is not set; notes: `mapCompact`). Not touched by F-68.
- **Order of the "on disk" list** differs. In cases A and B Copland lists the highest ID first (132 to 128) and 7.5.5 the lowest first. In step 18g the order is 132, 131, 230, 128, 200 on Copland and 128, 230, 131, 132, 200 on 7.5.5 (not a plain reversal). Cases A and B of the unrepaired run `20261223_110558` also list the highest ID first, so the order is not a result of F-68.
- **Cases F to P** (`VERIFIED`, run `20261223_204248`): the contents are equal, with the order of the entries ignored, in cases G, H, I, J, K, L, M, O and P and in step 18g and cases A, B, D and E. Besides N, only case F of F-66 differs (7.5.5 does not write the change; Copland does). The lengths of the container differ in B, C, I, J and M; no data is lost.

## 3. Code, Shim, or Patch Changes

Zero changes to a PEF outside the two libraries named below; the changes are `goldenpatch` operations (`tools/host/goldenpatch/stage4b.c`), applied in this order after `resources_map_changed` (F-66). Local commits on batch 13 in the candidate tree: first build `ae48a8a` (`resources_renamed_lookup` alone), final `45d4d53` (both operations, the refusal rule).

1. **`coreresources_tree_links`** (`System Libraries:CoreResources`). Input SHA-256 `6fdb8b6b0b62dbeca1fac057b0d98abacf8d642eda0ca2593681f8de216edb4f` (the output of `coreresources_map_body_check`), output `42355f6db1fc42914a51487c2bf36d667386ba1220b8d50a23b44a1a5444844b`. Five words, section 2.4. The fork keeps its size.
2. **`resources_renamed_lookup`** (`System Libraries:Resources`). Input SHA-256 `303652bd93c006e2aafe2b1bd9b521a4b03b4204b0eba47aa445cf6944e8977e` (the output of `resources_map_changed`), output `6ff7306ef82a286e0a92317bae6e5ad5517c597cd597f0262c22f2452580bff5`. Seventeen words of the library are replaced (the two entry sizes `li r6,36` to `li r6,44` at +0x7858 and +0x7A80, the field set-up at +0x78DC, `RsrcDir_SetInfo` at +0x4FBC, the call at +0x4CE0, the error site at +0xA3FC, and the eleven lookups of section 2.2), and new code is added to the library. The data fork grows once more; the size of the growth is `UNKNOWN` (not read).
3. **Operation count.** The candidate has 116 numbered operations on `pm7500` and 129 on Gossamer (two more than the 114 and 127 before; the expected counts in `tests/unit/test_goldenpatch_moved_file.c`). Golden pins after the batch 14 + 15 merge, from the notes: `pm7500` `a54908ed…`, Gossamer `7682aa67…`, `pm7100` `a6a982e2…`. These are not the hashes of the candidate disks above, which were staged later.
4. **Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`, registered in `CMakeLists.txt`): 21 cases named for F-68. `treelinks_patch_ok` and `treelinks_tree` run the real `TBinaryTree` code (from the reference copy, never tracked) in a small interpreter before and after the patch. `rsrcren_rules` runs eleven scenes of the move and refusal rules (swap, chain, two wanting one ID, a new resource on the old or the new ID, a removed entry, a swap with a third resource). `rsrcren_patch_ok` and the `*_real_ok` cases check the real files. Sixteen negative cases (`treelinks_*`, `rsrcren_*` with `WILL_FAIL`) each damage one word or hash. Whole suite: 519 of 519 at the merge on 12:13 to 13:06 (notes); 468 of 468 on a clean copy at 20:43 (a different, later tree).

## 4. Verification Matrix

Flags and slots are in the local run folders. The image hashes of the local runs are those of the files as they stand now; their modification times (12:13, 12:41 and 12:57) precede the runs. "End" is the probe's last line `RMPROBE END steps=188`.

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| local run `20261223_110558` | `pm7500` | batch-13 disk, no repair of this series | 128 MB (default) | probe `RM68`, `RMPPC` (88 steps) | step 10 returns 0; 18g: ID 130 present, 230 absent; asserts `ResourceDirectory.c` 1902/2041/2044/2047 (notes) | in the run folder | **FAIL (reproduces)** |
| local run `20261223_122549` | `pm7500` | first build, `resources_renamed_lookup` only (SHA-256 `93afb131…`) | 128 MB | same | 68K log stops after step 14b (1,026 bytes); PowerPC log empty | in the run folder | **FAIL** |
| local run `20261223_123502` | `pm7500` | the same | 128 MB | with halt recording | the same stop; no halt, no crash | in the run folder | **FAIL (endless loop)** |
| local run `20261223_124207` | `pm7500` | plus `coreresources_tree_links` (`8779ba8f…`) | 128 MB | same | both END (11,723 bytes each); 230 `Renamed` on disk; case N lost the renamed resource (4 of 5 left) | in the run folder | **PASS for the rename, FAIL for case N**; sent back |
| local run `20261223_130523` | `pm7500` | final repair (`f1ce7320…`) | 128 MB | same | both END (11,773 bytes each); case N keeps 5; all "on disk" lines equal to the accepted file | in the run folder | **PASS** (accepted as the reference) |
| gate job `rmp`, local run `20261223_180657_pm7500_RM68_RMPPC` (18:06:57 to 18:10:02) | `pm7500` | tools disk made from the staged `f5bff485…` | 128 MB | `probes.py RM68 RMPPC` | both END 11,773 bytes; "PROBE RM68 same as accepted", "PROBE RMPPC same as accepted" | in the run folder | **PASS** |
| gate job `rmp`, local run `20261223_184649_pmg3dt_RM68_RMPPC` (18:46:49 to 18:49:48) | `pmg3dt` | from `c9b4fb4c…` | 128 MB | same | the same | in the run folder | **PASS** |
| gate job `rmp`, local run `20261223_190900_pm7100_RM68_RMPPC` (19:09:00 to 19:11:58) | `pm7100` | from `d76142f9…` | 128 MB | same | the same | in the run folder | **PASS** |

Notes on the matrix:
- **What the gate judge compares.** `probes_check.py` compares only the "on disk" lines with the accepted files (`gate/ref`, copied from the run `20261223_130523`). Step lines and return codes are not compared by the judge. For this report all lines of the three gate runs were also compared with the accepted files after removing the `md=` dates: they are identical (`VERIFIED`).
- **Earlier gate.** Runs of the same job on earlier disks of the same batch (`20261223_140804`, `20261223_145329`, `20261223_150821`) were judged "ok" too. They are not the candidate and are not counted.
- **The RAM and the three tools disks.** The tools disks of the gate runs are made from the staged disks; their own hashes are `UNKNOWN` (only the staged hashes were written to the gate record).
- **Gate overall.** 134 jobs, 129 ok and 5 BAD at 20:38. The five were judged by hand: the three `f67` jobs and `bbz` as PASS (a wrong file path in the gate script, and a harness message), and `snd-quit` on `pmg3dt`, which hung once with six emulators running and passed three repeats with at most three emulators. None of the five is a probe of this failure; all `rmp` jobs passed.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and the Failures table row of `documentation/README.md`: in `F-68.rows.md` beside this report. The candidate tree has a CHANGELOG line and a development-log entry for F-68 (commit `45d4d53`); both need the corrections below.
- **Records that disagreed (fixed at the promotion):**
  1. The CHANGELOG line and the development log say the final repair "ran on the emulated 7500 with the first build ... this one not yet" and "the refusal rule has host tests only". Later records show the live run of the final repair (local run `20261223_130523`) and the gate on all three machines.
  2. The source comment and the development log say System 7.5.5 "keeps two resources with one ID". The 7.5.5 run of 20:42 supports it for case N (section 2.6).
  3. The first version of the development log says the entry "keeps two resources with one ID, as on 7.5.5" as a limit; the final repair refuses instead.
- **Open:** the owner's decisions on case N (this report) and on cases C and F (F-66).
- **Next:** F-69 is the next free number. No further failure isolated from this work.
