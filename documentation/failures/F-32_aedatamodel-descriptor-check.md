# Copland D11E4 Beta B4 "Appalachia" — All Current Builds Failure F-32 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F32-REPORT`  
**Date:** 2026-12-20  
**Target Platform:** `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601), `pmg3dt` Beige G3 (Open Firmware 2.0f1, PowerPC 750) and `pm7100` Power Mac 7100/80 (no Open Firmware), under DingusPPC. The defect is in one machine-independent library (`System Libraries:AEDataModel`), byte-identical on the three goldens.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `AEDataModel` PEF SHA-256 `81046974f7b90bd5…` (D11E4 original, 81,134 B), read from the three goldens at the time (`pm7500` `86635e03…`, Gossamer `1b058230…`, `pm7100` `20ca8604…`); the goldens were only read. Evidence images: scratch copies of the goldens with the probe programs and a patched `AEDataModel` injected.  
**Status:** **FAILURE F-32 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-20 (`VERIFIED`)** — fixed in code (stage4b op `aedatamodel_desc_check`); verified by probe on all three builds and with the real programs that crashed. Full CST and WS-R passed on the staged images on all three builds and they were promoted on 2026-12-20 at 19:57 (`pm7500` `76b242e7…`, Gossamer `6b13605c…`, `pm7100` `805e84e0…`; §4). A descriptor whose `dataHandle` is not one of the library's own records no longer faults inside `AEDataModel`; nine guarded sites return −1704 (`errAENotAEDesc`) instead.  

**Failure-series note:** the dissection was first recorded unnumbered in [PPC Testers §7.2](../research/findings/PPC_Testers_2026-12-18.md#72-the-vise-installer-crash-and-the-finder-alias-crash-one-apple-event-path-2026-12-19). The owner numbered it F-32 and chose the fix ("reject a bad descriptor") on 2026-12-19; on 2026-12-20 she chose the error code −1704 `errAENotAEDesc` and the scope "All 8 spots, test first". Testing found a ninth entry (site C7, §2.5), which is within that intent. The design and analysis notes are Claude's scratch analysis, 2026-12-20, and are not committed; their facts are in §2 and §3.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).**
- The Finder's "Control Panels" alias crashes the Finder at `0xC0073F8C` (`kUnmappedMemoryException`, data address `0x009A000A`, LR `0xC0079D30`; crash log, run `20261218_183151_eualias_enduser_pm7500`).
- The VISE installers (Photoshop 4.0.1, and the Photoshop 5.0 / 5.0.2 updater windows that reach the quit-other-programs step) crash task `VIS3` at `0xC007A2F0` (`kUnmappedMemoryException` or `kExcludedMemoryException`; data address `0x61657674`, `'aevt'` read as a pointer; LR `0xC00752E8`). Photoshop 4.0.1 was captured on `pm7500` (scratch driver run `20261219_161132_vise_cap_pm7500`); the 5.0.2 updater crashes at the same address.
- Both are `AEDataModel` code reading through an invalid descriptor's `dataHandle`. The runtime code base is `0xC006C080` on `pm7500`.

**Root cause (`VERIFIED`, decompiled code plus a nub capture).** In Copland, an `AEDesc`'s `dataHandle` is not a Mac OS handle but a pointer to a 0x18-byte record that `AEDataModel` allocates itself, with the tag `'aevt'` at +0, the tree depth at +4, the root node pointer at +8 and the allocator at +0x14. 7.5-style programs can put anything in that field. The library trusts it: it reads `dataHandle + 4` and `dataHandle + 8` through five small accessors that return pointers and so have no error channel. How each program came to hold a bad descriptor is `UNKNOWN`.

**Fix (`VERIFIED` by probe).** Nine guard sites in `AEDataModel` call one shared `Valid(desc)` helper first. A `dataHandle` is accepted when it is word aligned, `Kernel:CheckUserAccess` reports its 0x18 bytes readable, its first word is `'aevt'`, and its root is 0 or an aligned readable word. Otherwise the call returns −1704. In the probe programs (scratch, §4) the nine-site library gives the same result on all three builds: 16 of 16 positive controls PASS; 40 of 40 new negatives and 24 of 24 old negatives return −1704; valid record copies still pass.

**Real programs (`VERIFIED`, §4).** The Finder alias now shows the Finder's own error alert ("an error of type −1,700") instead of crashing, with or without a debugger. The Photoshop 4.0.1 installer continues installing on all three builds. The 5.0.2 updater gets past the step that crashed and reports its own error. The alias still does not open its folder: why the Finder builds a foreign descriptor there is the next question (§5). Stale descriptors, `AEGetAppleEventCommonData` and the `AESubDesc` calls are not covered (§5).

## 2. Diagnostic Investigation & Reverse Engineering Findings

All offsets are code-section offsets of `AEDataModel` (code section 0 at file offset `0x80`, `0xF4D8` B; Ghidra address = `0x10000000` + offset; runtime address = `0xC006C080` + offset on `pm7500`).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"`AEValidateAllocator` is the library's descriptor check."** `DISPROVEN` (disassembly, +0x3C): it maps an allocator argument (0, or the imported system allocator) to the real allocator and returns any other value unchanged. It never looks at a descriptor.
- **"One choke point can carry the guard."** `DISPROVEN`: the five record accessors (`AEGetDescNodeTreeDepth` +0x7E10, `AEGetDescNodeTreeRoot` +0x7EAC, `AEUpdateDescNodeTreeDepth` +0x7F48, `AESetDescNodeTreeRoot` +0x8004, `AEGetDescNodeTreeAllocator` +0x80A8) return pointers, with no error channel, and `AEDisposeDesc` reads the record directly. Making `AEDescIsNull` (+0x7DD4) report a bad descriptor as null was considered and rejected: it would run the check on every call, change an exported function, and make `AEDuplicateDesc` return `noErr` with the destination half built.
- **"The VISE crash is on the installer's event."** `DISPROVEN` for the faulting descriptor (arithmetic on the capture's registers, run `20261219_161132_vise_cap_pm7500`): `AEPutDescCommon` has a 0x120-byte frame at `sp 0x035C5340`, and `r3 = 0x035C53AC` at the fault is `sp + 0x6C`, the sub-descriptor of the call's **value** argument (the `'psn '` value of the `'from'` attribute), not the sub-descriptor of the target event at `sp + 0x3C`. [PPC Testers §7.2](../research/findings/PPC_Testers_2026-12-18.md#72-the-vise-installer-crash-and-the-finder-alias-crash-one-apple-event-path-2026-12-19) names the event; a dated correction was added there on 2026-12-20. The value's own `dataHandle` was not read (`UNKNOWN`).
- **"A two-site guard is enough."** `DISPROVEN` (probe case 13, `AECoerceDesc` of a descriptor to its own type): the two-site build faults at `0xC0073EF0` on all three builds (`after_seq31_*`). Same-type `AECoerceDesc` takes `_eAEDuplicateDesc` and bypasses both funnels.
- **"Eight sites are enough."** `DISPROVEN` (probe case 63, `AECreateAppleEvent` with a forged target): the eight-site build faults at `0xC0073EF0` on all three builds (`p8_new_*`), through `AECreateAttrsNodeTree` (§2.5).

### 2.2 How the Library Builds and Reads a Descriptor (`VERIFIED`)

- **One allocator.** Exactly one routine allocates a record: `AECreateDescFromNodeTree` (+0x7550) allocates 0x18 B with the tag `'desc'` (+0x7574), stores `'aevt'` at +0 (`stw` of `0x61657674`, +0x75A4), the depth at +4, the root at +8, the allocator at +0x14, and publishes the pointer into the descriptor last (+0x75D4). A byte scan of the code finds the `'desc'` tag only at the allocation and at the free in `_eAEDisposeDesc` (+0x7818). Its six callers (`AEConvertAEDFToDescPtr`, `AECreateListCommon`, `_eAEConvertStreamToDesc`, `_eAEConvertSubDescToDesc`, `_eAECreateDesc`, `_eAEDuplicateDesc`) are every way a descriptor is made. So every descriptor the library makes has `'aevt'` at `dataHandle + 0` (`STRONGLY SUPPORTED`: a library outside `AEDataModel` could in principle forge a record, but `AppleEventsPreemptive`, the one importer seen, only calls the exports).
- **Nothing checks the magic today.** The `'aevt'` word at the record's +0 is never read for a test.
- **The magic does not survive disposal as a defence.** `_eAEDisposeDesc` frees the block and clears the descriptor but does not wipe the block, so a freed, not yet reused record still reads as valid (§5).
- **The Finder crash:** `0xC0073F8C` is `AEGetDescNodeTreeRoot` +0x60 (`lwz r3,8(r4)`), called from `_eAEConvertDescToSubDesc` +0x6C (return +0xDCB0 = `0xC0079D30`), with `dataHandle` = `0x009A0002`.
- **The VISE crash:** `0xC007A2F0` is `_eAEGetSubDescBasicType` +0x1C (`lwz r6,0(r5)`), reached from `AEPutDescCommon` (return +0x9268 = `0xC00752E8`) after the value's `ConvertDescToSubDesc` at +0x91FC; `r5 = 0x61657674`.
- **No error channel at the funnels' callers is a problem only for one function:** `AEGetAppleEventCommonData` (+0x4D80, exported) returns `root + 0x28`. It cannot return an error and is not guarded (§5).

### 2.3 The Sweep: Every Read of a Caller's Descriptor (`VERIFIED`, call-graph script over the original code)

A scripted sweep of every `bl` to the five accessors and to the `AEGetAppleEventCommonData` / `AEDisposeAppleEventCommonData` helpers found 43 call sites, classified by whether a guard comes first:

| Class | Sites | Meaning |
| --- | --- | --- |
| (a) validated on every path | 29 | covered by one of the nine guards below |
| (b) internal | 11 | descriptors the function itself created or derived from a checked one |
| (c) caller-supplied, unchecked | 3 | 2 (both in `AECreateAttrsNodeTree`) are now covered by C7; 1 is `AEGetAppleEventCommonData`'s own read: no error channel, residual |

Outside the accessors, `desc->dataHandle` is read only by `_eAEDescIsNull` (null test) and `_eAEDisposeDesc` (+0x77D0, covered by C2). The `AESubDesc` calls (`AEGetSubDesc*`, `AECountSubDescItems`, `AEGetNthSubDesc`, `AEGetKeySubDesc`) trust a node pointer, not an `AEDesc` record, so `Valid` cannot check them: out of scope.

### 2.4 The Validity Test and Why It Is Safe (`VERIFIED` for the kernel probe; `STRONGLY SUPPORTED` for "never refuses a valid descriptor")

`Valid(desc)`, the shared helper appended to the code section:

```
D = desc->dataHandle                      ; the caller has already tested AEDescIsNull
if (D & 3)                          bad   ; no system call
if (CheckUserAccess(D, 0x18, 1))    bad   ; the record is readable (kind 1)
if (*(uint32_t *)D != 'aevt')       bad   ; the library's own record
root = *(uint32_t *)(D + 8)
if (root != 0) { if (root & 3) bad; if (CheckUserAccess(root, 4, 1)) bad }
good
```

`Kernel:CheckUserAccess` is one system call (`li r0,0x35; sc; blr`, Kernel code +0x1488) and returns a status instead of raising a task exception. Its results were measured before any patching, with a scratch probe program (`CUAProbe`, run set `CUAProbe_all_pm7500`, 12 of 12 cases logged, no fault):

| Probe address | Length | Status |
| --- | --- | --- |
| a real descriptor record | 0x18 | 0 |
| the probe's own code | 0x18 | 0 |
| the stack, and stack + 1 | 0x18 | 0 |
| address 0 | 0x18 | 0 (Copland address 0 is readable) |
| `0x61657674` (`'aevt'` as an address) | 0x18 | −2408 |
| `0x009A0002` (the Finder's value) | 0x18 | −50 |
| the first byte past an area's end; the first word of a deleted area; a probe straddling an area's end; the last word of a deleted area | 4 / 4 / 8 / 4 | −50 for all four |
| the last word inside an area | 4 | 0 |

- **No valid descriptor is refused (`STRONGLY SUPPORTED`).** Every record is a 4-byte-aligned heap block (six observed addresses, all multiples of 4) with `'aevt'` at +0. A root of 0 is accepted without a probe, because rejecting it could break a path nobody traced and the original would fault on it anyway.
- **A kernel-mode caller reading records in a supervisor-only area would be refused (`UNKNOWN`):** no such caller is known; the full CST on the staged images is the check (§4).
- **Cost is not measured (`UNKNOWN`):** about 45 instructions per `Valid` and up to two system calls (one if the root is 0, none if misaligned). `AEDisposeDesc` (C2) runs on every temporary descriptor and is where a slowdown would show.
- **What the check cannot catch:** a stale descriptor and a block reused for another record (§5).

### 2.5 The Nine Sites (`VERIFIED`, disassembly of the original and of each stub)

Each guard replaces one instruction with a branch to an appended stub that runs `Valid`, executes the displaced instruction and branches back, or takes the failure exit. All words around each site are checked by the op before it patches (§3).

| Site | Offset | Function (exports covered) | Descriptor guarded | On failure |
| --- | --- | --- | --- | --- |
| A | +0xDC84 | `_eAEConvertDescToSubDesc` (the sub-descriptor funnel: `AEPutDescCommon` value and target, `ConvertDescToSubDescForRead`, `AECoerceDesc` of a different type, `AEGetArray`, `AEGetDescData`, `AESizeOfDescData`, stream writes) | saved argument 1, after the null test | `li r3,-1704` and the function's epilogue at +0xDCD4 |
| B | +0xDB68 | `_eAEConvertAppleEventAttributesToSubDesc` (an attribute put on an event) | saved argument 1, after the null and `'aevt'` type tests | the function's own `li r3,-1704` exit at +0xDB40 |
| C1 | +0x78B8 | `_eAEDuplicateDesc` (`AEDuplicateDesc`; `AECoerceDesc` to the same type; the target and reply descriptors of `AECreateAppleEvent`) | source, after the null test | result slot = −1704, then the function's own `result != 0` tail at +0x79FC (clears the destination) |
| C2 | +0x7784 | `_eAEDisposeDesc` (`AEDisposeDesc`) | the descriptor, after the null test | `AEClearDesc` on it, then −1704 through the epilogue at +0x7840 |
| C3 | +0x6608 | `_eAEConvertDescToAEDF` (`AEConvertDescToAEDF`) | the descriptor, after its null test | the function's own `li r3,-1704` at +0x6600 (it already returned −1704 for a null) |
| C4 | +0x4EC4 | `AddUnusedParameter` (first read in `AEPutParamDesc`, `AEPutParamPtr`) | the event, after the null test | the null exit at +0x4EBC (returns 0); the caller's next call, `AEPutKeyDesc/Ptr`, hits site A and returns −1704 |
| C5 | +0x508C | `RemoveUnusedParameter` (first read in `AEGetParamDesc`, `AEGetParamPtr`, `AESizeOfParam`) | the event, after the null test | the null exit at +0x5084 (returns 0); the next call, `AEGetKeyDesc` or `AESizeOfKeyDesc`, is guarded and returns −1704 |
| C6 | +0xBF9C | `_eAECreateStreamToAppendDescList` (`AEPutArray`, `AECreateStreamToAppendDescList`) | the list descriptor | `*stream = 0`, −1704, epilogue at +0xC1CC. This function has no null test and a null list only faults there, so a null `dataHandle` fails without a probe |
| C7 | +0x43B0 | `AEConvertDescToAppleEvent` (behind `AECreateAppleEvent`, `AECustomCreateAppleEvent`, `AEConvertAEDFToAppleEvent` and the stream constructor) | the target address descriptor at 0x80(r1) | −1704 through the epilogue at +0x4764; a null `dataHandle` also fails without a probe. A null target was never supported: D11E4's own accessors `AEGetDescNodeTreeDepth` and `AEGetDescNodeTreeRoot` assert on a null `dataHandle` (`aemd` lines 573 and 588, `VERIFIED`: `li r9,573` at +0x7E5C, `li r9,588` at +0x7EF8) and then read low memory; address 0 is readable on Copland, so the original did not fault, it read garbage |

**C7 and why it sits there (`VERIFIED`).** `AECreateAttrsNodeTree` (its only caller is `AEConvertDescToAppleEvent`, +0x45C8) calls `AEGetDescNodeTreeDepth` and `AEGetDescNodeTreeRoot` on the target descriptor unchecked (+0x48E0, +0x48F0). That is what the eight-site build left (case 63). The guard is at the top of `AEConvertDescToAppleEvent`, not in `AECreateAttrsNodeTree`: by +0x45C8 the result event already exists (+0x43E4), and the failure exit there would leak it. At +0x43B0 nothing is allocated, and `li r3,0` is the only instruction displaced.

**How the error reaches a program (`VERIFIED` from the callers' code).** The failures propagate through callers that already test their status. The VISE path is `_eAEPutAttributeDesc` → `_eAESendEventQueueReply` (in `AppleEventsPreemptive`), which on a non-zero result calls `DebugAssert` (line `0x14B`) and returns the error: `AESend` then fails with −1704 instead of crashing. With debugger traps off (the end-user configuration), the end-user alias run `20261220_162743_f32alias_eu_pm7500` ended in the same Finder alert with no task halt (§4); what `DebugAssert` does internally there is `UNKNOWN`.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **`goldenpatch` op `aedatamodel_desc_check`** (`tools/host/goldenpatch/stage4b.c`, `apply_aedatamodel_desc_check` and `aedm_desc_check_pef`; the op's comments hold the sites). It runs after `chooser_no_appletalk` (F-30).
  - **Input pin:** it refuses any `AEDataModel` whose data fork is not `81046974f7b90bd55342cc2407ddf67973deff35d0d97ee29b158ef6547d06de` (81,134 B), whose code section is not `0xF4D8` B, or in which any of 50 words around the nine sites differs from the original; it dies if the grown fork would exceed the file's physical length (81,920 B).
  - **Patched `AEDataModel` data fork (`VERIFIED`):** `81046974…` (81,134 B) → `91d3a72e511c9d10c1bc0cd5d183d73553fef346b33b8269a1b2395126049bab` (81,714 B; the image's limit is 81,920 B), read back from the batch-2 staged `pm7500` image.
  - **Import:** one new import, `Kernel:CheckUserAccess` (`ch_pef_append_import`; the TOC word is reached with a 16-bit displacement from the TOC base `0x1E0`). The stubs call it inline with the PEF transition-vector idiom (`lwz r12,slot(r2)`, save and swap `r2`, `bctrl`, restore `r2`), because the library has no glue for a new import. The patch is the project's usual path for a new import (FBB-5, F-33).
  - **Appended code:** 520 bytes at the end of the code section (code grows from `0xF4D8` to `0xF6E0`; the loader grows by one library entry, one symbol and the strings, and the data section by one TOC word, as the unit test checks). Layout: stub A, stub B, the failure exit of A, `Valid` (62 words with its two call sequences), two padding words, the stubs C1–C6, then C7.
  - **Sites:** nine single-word replacements, each a `b` into the stub: +0xDC84 (`lwz r4,0x38(r1)`), +0xDB68 (`lwz r7,0x38(r1)`), +0x78B8 (`lwz r3,0x78(r1)`), +0x7784 (`lwz r4,0x58(r1)`), +0x6608 (`lwz r3,0x78(r1)`), +0x4EC4 (`lwz r3,0x78(r1)`), +0x508C (`lwz r3,0x68(r1)`), +0xBF9C (`lwz r3,0x6C(r1)`), +0x43B0 (`li r3,0`). Each stub re-executes the displaced instruction, so the original path is unchanged for a valid descriptor.
  - **Registers:** `Valid` clobbers `r0`, `r3`–`r12`, CTR, LR and CR0 only. The code after each site reloads from the stack (checked at each of the nine sites), and each stub runs in the function's own frame after the function has set `r2`.
- **Unit test:** `tests/unit/test_goldenpatch_rsrc_guard.c`, the F-32 block (`aedm_wrong_hash`, `aedm_wrong_bytes`, `aedm_too_big`, `aedm_patch_ok`), on a synthetic PEF with no D11E4 asset: it checks that the code grows by 520 B, that exactly the nine sites change, that every stub word matches an independently hand-assembled list, that the padding is zero, and that the `Kernel` / `CheckUserAccess` import and the TOC slot are present. `make check` result for this change: PASS (58 of 58 tests, 2026-12-20, before the promotion).
- **DEVIATION from D11E4:** a foreign descriptor fails with −1704 instead of faulting. Stale descriptors still pass.
- **End users** get the fix with the next Golden Patcher release (its patch step is this `goldenpatch`); a release needs the owner's approval. End-user images built from this checkout carry `AEDataModel` `91d3a72e…` (2026-12-20).

## 4. Verification Matrix

**Scratch probes (`VERIFIED`).** Two PowerPC programs, `CUAProbe` and `AEDescProbe`, built like the CST guest programs and kept in a scratch directory that is not committed. They log every case before the call (`BEGIN`) and after it (`RESULT`), flushed to disk, so a fault leaves a `BEGIN` without a `RESULT`. The "run" column names the scratch run set (the output folder under the scratch probe directory) and its start time on 2026-12-20; these are not CST-harness run IDs, and the RAM size is not recorded in the run sets (`UNKNOWN`).

`AEDescProbe` forges a descriptor of type `f` and passes it to a call `c`: f0 `{TEXT, 0x009A0002}`; f1 a block on the stack; f2 a readable zero block; f3 a block with `'aevt'` at +0 and root `0x61657674`; f4 **a copy of a real record (the false-negative control, which must still pass)**; f5 a stale descriptor after `AEDisposeDesc` (skipped by design, §5). Cases 10–45 are the original six calls; 60–119 are ten calls for the new sites (`id = 60 + 10·f + c`). Controls 0–9 and 50–56 are valid calls.

| Run set (2026-12-20, start) | Machine | Build under test | What ran | Log signature | Verdict |
|---|---|---|---|---|---|
| `CUAProbe_all_pm7500` (12:26) | `pm7500` | unpatched | 12 `CheckUserAccess` cases | 12 `RESULT`, statuses in §2.4, no fault | **MEASURED** |
| `AEDescProbe_case10_pm7500` (12:43) | `pm7500` | unpatched | f0 × `AEPutParamDesc` (value) | fault at `0xC0073F8C`, `kUnmappedMemoryException`: the Finder alias crash reproduced | **FAIL (before)** |
| `AEDescProbe_case28_pm7500` (12:45) | `pm7500` | unpatched | f3 × `AEPutParamDesc` (value) | fault at `0xC007A2F0`, `kExcludedMemoryException`: the VISE crash reproduced | **FAIL (before)** |
| `AEDescProbe_case15_pm7500` (12:48) | `pm7500` | unpatched | f0 × `AEPutAttributeDesc` (target event) | fault at `0xC0073F8C`, `kUnmappedMemoryException` | **FAIL (before)** |
| `AEDescProbe_seq_pm7500` (12:34) | `pm7500` | unpatched | controls 0–6 | 7 `RESULT`, all PASS | **PASS (controls)** |
| `after_seq31_pm7500`, `_pmg3dt`, `_pm7100` (12:57, 13:35, 14:09) | all three | two sites (A, B) | cases 0–6 and 10–30 (31 launches, one per case) | 10 `RESULT`, 3 × −1704; case 13 (`AECoerceDesc`, same type) faults at `0xC0073EF0` on each machine | **FAIL (two-site build)** |
| `p8_ctl_*` (14:58, 15:05, 15:12) | all three | eight sites | 16 controls | 16 `RESULT`, 16 PASS, no −1704 | **PASS** |
| `p8_old_*` (15:00, 15:07, 15:15) | all three | eight sites | cases 10–45 | 33 `RESULT`, 24 × −1704; case 43 (a stale descriptor) faults at `0xC0214FEC` (the residual of §5) | **PASS for f0–f4; f5 stops the launch, as expected** |
| `p8_new_*` (15:03, 15:10, 15:17) | all three | eight sites | cases 60–119 | 3 `RESULT` × −1704 (60–62); case 63 (`AECreateAppleEvent`, forged target) faults at `0xC0073EF0` | **FAIL (eight-site build): C7 added** |
| `p9_ctl_pm7500`, `_pmg3dt`, `_pm7100` (15:40, 15:47, 15:55) | all three | nine sites | 17 controls | 16 `RESULT`, 16 PASS, 0 × −1704; case 56 faults at `0xC0073920` (§5, not a guard) | **PASS (16/16 controls)** |
| `p9_old_pm7500`, `_pmg3dt`, `_pm7100` (15:43, 15:50, 15:57) | all three | nine sites | cases 10–45 | 36 `RESULT` = 24 × −1704 (f0–f3 × 6 calls), 6 valid copies (f4: five × 0, one × −1703), 6 × `SKIPPED` (f5); no exception | **PASS** |
| `p9_new_pm7500`, `_pmg3dt`, `_pm7100` (15:45, 15:52, 15:59) | all three | nine sites | cases 60–119 | 49 `RESULT`: 40 × −1704 (f0–f3 × 10 calls); f4: 7 × 0, 1 × −1701, 1 × `SKIPPED` (case 101, AEDisposeDesc of a copy, by design); case 109 faults at `0xC0073920` and ends the launch, so the stale cases 110–119 were not reached (§5, not a guard) | **PASS (40/40 negatives)** |
| `u_56_109_pm7500` (16:25) | `pm7500` | **unpatched** library | cases 56, 109 | case 56 faults at `0xC0073920`, `kReadOnlyMemoryException`, the same as with the patch; case 109 was not reached (the first fault ends the launch) | **FAIL, pre-existing; not F-32** |

Notes on the table:
- **−1703 and −1701 are expected.** The −1703 is `AEGetNthPtr` on a non-list; the −1701 (case 105) is `AEGetParamDesc` of a parameter the event does not hold. Both are the library's own statuses on a valid record copy; neither is a guard.
- **The nine-site result is identical on `pm7500`, `pmg3dt` and `pm7100`** (counts above, same case lists, same statuses).
- **Which nine-site fork these runs used (`VERIFIED`):** a scratch fork injected into scratch copies of the goldens. It is byte-identical to the fork the committed op writes into the staged images (`91d3a72e…`, read back from the staged `pm7500` image), so these runs tested the shipped bytes.
- **The four probe cases that stand in for "all calls at all sites" are a sample, not a proof:** 40 negatives over nine sites; case 63's history shows the sweep (§2.3) found a site the probe list had missed.

**Real programs (2026-12-20; run directories under `build/ppc_testers_20261218/drive_runs/`) and gates.** The real-program runs used the very disks that crashed on 12-18 and 12-19, with `AEDataModel` replaced by the nine-site fork and nothing else changed, so the before/after comparison is direct.

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261220_162533_f32alias_dev_pm7500` | `pm7500` | the 12-18 crash disk (`golden_alias_pm7500.img`, `1af2bdd6…`) with only `AEDataModel` replaced by `91d3a72e…` | 128 MB | drive server, developer configuration (host answers the nub); Apple menu → Control Panels (the 12-18 steps) | no task halt; three `aedm` asserts (`fromType == typeAppleEvent`…, `aePutDescCommonErr == noErr`, `dataSize == sizeof(AEDesc)`) | `a3_after_30s.png`: the Finder's alert "An unexpected error occurred, because an error of type −1,700 occurred." with OK | **PASS** (crash at `0xC0073F8C` gone); the alias still does not open the folder (§5) |
| `20261220_162743_f32alias_eu_pm7500` | `pm7500` | the 12-18 end-user crash disk (`eu_alias_pm7500.img`, `50728a74…`) with only `AEDataModel` replaced | 128 MB | the same steps; the image's debugger switch is off, so no assert reaches the host | no task halt, no nub message | `a3_after_30s.png`: the same −1,700 alert | **PASS** (crash gone; the error path runs without a debugger) |
| `20261220_162955_f32ps4_pm7500` | `pm7500` | the 12-18 installer disk (`inst_A2_pm7500.img`, `daee59eb…`) with only `AEDataModel` replaced | 128 MB | developer configuration; the 12-19 `vise_cap` steps: splash → Return → Return → Skip → Return | no task halt; at Continue: `aedm` `aePutDescCommonErr == noErr`, `aevt` `status == noErr` (`SendEventQueuedCantSetReplyAddress`) and earlier dialog asserts | `ps4_5_after_continue.png`, `ps4_6_later.png`: "Installing: Adobe Photoshop 4.0.1", then "Please insert the disk: Disk 2" | **PASS** (crash at `0xC007A2F0` gone; the installer continues) |
| `20261220_163317_f32ps4_pmg3dt` | `pmg3dt` | `inst_A_pmg3dt.img` with only `AEDataModel` replaced | 128 MB | the same | the same asserts, no task halt | `ps4_6_later.png`: "Please insert the disk: Disk 2" | **PASS** |
| `20261220_163640_f32ps4_pm7100` | `pm7100` | `inst_A_pm7100.img` with only `AEDataModel` replaced | 136 MB (128 + 8) | the same | the same asserts, no task halt | `ps4_6_later.png`: "Please insert the disk: Disk 2" | **PASS** |
| `20261220_163957_f32ps5_pm7500` | `pm7500` | `inst_B_pm7500.img` with only `AEDataModel` replaced | 128 MB | the 12-18 `instB` steps: the 5.0 installer, then the 5.0.2 updater, Continue at "No other applications can be running" | no task halt; at Continue the same `aedm` / `aevt` asserts | `ps5_02.png`: 5.0 is an upgrade and finds no Photoshop 4 (its own verification alert); `ps502_04.png`: the updater's own alert "An error occurred that prevented the installation from completing. File not found:" (no Photoshop 5.0 installed) | **PASS** (crash at `0xC007A2F0` gone; the programs' own errors) |
| `20261220_194658_cst_pm7500_all` | `pm7500` | staged `76b242e7…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194658_cst_pm7500_all/` | **PASS** |
| `20261220_194849_cst_pmg3dt_all` | `pmg3dt` | staged `6b13605c…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194849_cst_pmg3dt_all/` | **PASS** |
| `20261220_195040_cst_pm7100_all` | `pm7100` | staged `805e84e0…` | 136 MB (128 + 8) | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-03–15 PASS (CST-01/02 N/A: no Open Firmware); `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_195040_cst_pm7100_all/` | **PASS** |
| `20261220_195221_cst_pm7500_only_1_2_3` | `pm7500` | staged `76b242e7…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_195519`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195221_cst_pm7500_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195324_cst_pmg3dt_only_1_2_3` | `pmg3dt` | staged `6b13605c…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_102340`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195324_cst_pmg3dt_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195423_cst_pm7100_only_1_2_3` | `pm7100` | staged `805e84e0…` plus the WS-R cases | 136 MB (128 + 8) | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_101600`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195423_cst_pm7100_only_1_2_3/` | **PASS (known-failure rule)** |
| Promotion, 2026-12-20 19:57 | all three | goldens now `pm7500` `76b242e75fc9…`, Gossamer `6b13605cda1a…`, `pm7100` `805e84e09ba5…`; the previous goldens kept as `*.pre_b4b2.img` | — | owner's standing approval (promote after the gate) | `sha256sum` of each golden equals the staged image | — | **PROMOTED** |

- **What the real-program rows must show:** no task exception at `0xC0073F8C` or `0xC007A2F0`; what each program does after it receives −1704 is `UNKNOWN`, and a new symptom there is the next failure, not part of F-32. The Finder, HyperCard (68K), the seven standard programs and the Finder's open / Quit / Restart all send or receive Apple Events and are the false-positive check for `Valid`; the CST has no Apple Event case.
- **The end-user path (`VERIFIED` for the Finder alias):** with the image's debugger switch off, the error path ran to the Finder's alert with no nub message (`20261220_162743`). The VISE path on an end-user image is not run (`UNKNOWN`); the batch's end-user boot test opens only the About box.
- **End users** get this fix only through a new Golden Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced at promotion (2026-12-20):** the [ledger](LEDGER.md) row F-32 (cleared, promoted), `CHANGELOG.md`, the [documentation index](../README.md), [current status](../progress/current-status.md), [chronology](../history/chronology.md) stage 48, the December development log, and the corpus manifest (the two Photoshop installer rows no longer marked F-32); the [findings text in §7.2](../research/findings/PPC_Testers_2026-12-18.md#72-the-vise-installer-crash-and-the-finder-alias-crash-one-apple-event-path-2026-12-19) has a dated correction (2026-12-20) naming the `'from'` value, not the event, as the faulting descriptor (§2.1).
- **Known gaps of this fix (out of scope, by the owner's scope and by design):**
  - **Stale descriptors.** A descriptor whose record was freed and not reused still shows `'aevt'` and passes. Probe case 43 on the eight-site build faults at `0xC0214FEC` (`p8_old_*`); the stale cases are `SKIPPED` in the nine-site run so that they do not end a launch. A registry of live records would catch them; it needs hooks at create and dispose, a table per context and locking, and was judged larger and riskier (`HYPOTHESIS` that it would be exact).
  - **`AEGetAppleEventCommonData`** (exported; returns `root + 0x28`, no error channel) cannot be guarded. Its only importer in the tree is `AppleEventsPreemptive`; its internal callers are all class (a) or (b).
  - **The `AESubDesc` calls** trust a node pointer, not an `AEDesc`; a forged `AESubDesc` still faults.
  - **A block reused for another record** looks valid; none was seen.
  - **Cost** of `Valid` is not measured.
- **Next question (unnumbered, not F-32):** the Finder's "Control Panels" alias now ends in the Finder's error alert (type −1,700) instead of opening the folder, as it does on 7.5.5. The `aedm` asserts name a descriptor of the wrong type and size (`fromType == typeAppleEvent`…, `dataSize == sizeof(AEDesc)`). Why the Finder builds a foreign descriptor on this path (the old `dataHandle` `0x009A0002`) is `UNKNOWN`. It is a candidate to dissect after batch 2.
- **Probe cases 56 and 109: a fault in the probe's own build, not a failure (`VERIFIED`, 2026-12-20):** both fault at `0xC0073920`, `kReadOnlyMemoryException`, in `AEDataModel`'s `_eAEDuplicateDesc` code at +0x78A0 (`stw r5,0(r6)`, the copy of the descriptor's type into the destination), with `r6 = 0x7590E098`, an address in the probe's own code. Case 56 faults the same way with the unpatched library (`u_56_109_pm7500`). The call is `AEConvertAEDFToAppleEvent`, whose ninth argument, `result`, travels on the stack. The SysV convention our compiler uses puts it at `8(r1)`; the Mac OS convention puts it at `56(r1)`. `elf2pef` copies stack words across only for imports named in the manifest's `import_stack_words` (`tools/host/elf2pef/elf2pef.c`, the import glue stubs). The probe's manifest (`aedescprobe.json`) named none. So `AEDataModel` read whatever was at `56(r1)`. Neither D11E4 nor `elf2pef` is at fault. With the manifest corrected (`"import_stack_words": {"AEConvertAEDFToAppleEvent": 1}`; the glue now copies `104(r1)` to `56(r1)`), the two cases were re-run on 2026-12-20 between 20:04 and 20:13 (`20261220_200411_f32_p9fix_pm7500`, `20261220_200639_f32_p9fix_pmg3dt`, `20261220_200902_f32_p9fix_pm7100`, and `20261220_201125_f32_ufix_pm7500` with the unpatched library). On every build, case 56 passes with all three statuses 0. Case 109, the valid copy at C7 and so a control for false refusals, returns status 0. This completes C7's AEDF route: the ninth site refuses nothing valid there (`VERIFIED`). C7 itself is already shown on the `AECreateAppleEvent` route (cases 63, 73, 83, 93 and the valid copy 103).
- **Pre-existing, not related:** the `AESend_failure` asserts seen while typing in HyperCard's message box (A-03 runs 2026-12-05 to 2026-12-08, 13–14 each) are not from this path.
- **Suggested test:** the resource-fuzzing family WS-R of the [whole-system suite design](../testing/B4_Whole_System_Test_Suite_Design.md) covers resource formats; an Apple Event descriptor-forging family (the `AEDescProbe` cases above) would cover this class.
