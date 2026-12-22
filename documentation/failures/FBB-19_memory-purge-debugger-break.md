# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-19 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB19-REPORT`  
**Date:** 2026-12-21  
**Target Platform:** Seen on `pm7100` Power Mac 7100/80 (no Open Firmware, PowerPC 601), 128 MB, under DingusPPC, in the native comparison scenario A-03 (MacDraw Pro). The defect is in machine-independent code: D11E4's Memory Manager (`System Libraries:Memory`). Why only the `pm7100` runs hit it is `UNKNOWN`; it depends on the heap layout (§2.3).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box running MacDraw Pro 1.5 (68K). Images: the batch-2 `pm7100` golden (`805e84e0…`) and the batch-3 staged `pm7100` image (`ecbb7cc2…`), both only read through scratch copies. Library: `Memory`, D11E4 original `04d02601ae7e2a07…`; the goldens carry `68a4e58557e92b8c…` (D11E4 plus the FBB-5 handle check), with the same bytes at the site below.  
**Status:** **FAILURE FBB-19 CLEARED (fix C, `VERIFIED` live); PROMOTED 2026-12-21 20:36 (B4 batch 5)** — The Memory Manager called `Debugger()` as a diagnostic while it made room in a heap, and the program died only because nothing continued the break. Fix C (stage4b op 57, `memory_purge_debugger_and_memazerr`) removes this diagnostic, keeps the library's other five `Debugger()` sites, and gives `c_SetPtrSize` and `c_PtrZone` a defined `memAZErr` (−113) after their break (§3). MacDraw Pro then passed six A-03 runs of six on `pm7100` with no task halt (§4). F-37's break at the same address is still to be reviewed.

**Failure-series note:** FBB-19 belongs to the FBB sub-series (68K-runtime failures). It was found during the FBB-18 promotion gate on 2026-12-20/21 ([FBB-18 deep dive §5](FBB-18_hypercard-menu-dividers.md#5-synchronized-documentation--next-failure-isolation)) and numbered by the owner on 2026-12-21.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** In some A-03 runs on `pm7100`, just after MacDraw Pro's Save dialog closes:
- TLLNub reports a first-chance `0x044d` task halt at `0xC010C304`, task `'dPro'`, `kTrapException`;
- then the guest prints `Unhandled task exception at 0xC010C304, task 'dPro', type kTrapException (0x700, program)` (`0x0451`);
- MacDraw Pro quits with −2,418.

The file it saved is byte-identical to the passing runs'. The rate is the same on the batch-2 golden (3 of 8 runs) and on the batch-3 staged image (3 of 9), so no recent change caused it.

**Root cause (`VERIFIED` code path).**
- **The call chain.** Two capture runs caught the halt with the same back chain: MacDraw Pro's `MoreMasters` → `_eMoreMasters` → `c_MoreMasters` → `AllocateMoreMasters` → `NewAlignedBlock` → `MakeAlignedSpaceLow` → `MakeAlignedSpace` → `PurgeAndMakeAlignedSpace` (link register `+0x43C`).
- **The break.** At that point `PurgeAndMakeAlignedSpace` calls the imported `Debugger()`, the kernel's debugger break at `0xC010C300`.
- **What the break checks.** The function first finds a run of free and purgeable blocks big enough for the request. Before it purges and slides that run, it skips any relocatable, non-purgeable blocks at the run's start. It calls `Debugger()` for each one as a "did not expect this" diagnostic, then continues correctly. The Memory Manager itself is not in error.
- **Why MacDraw Pro dies.** A debugger would stop and wait for the developer to continue. The comparison harness instead passes the exception on to the task (`task_exception_reply: propagate`, as Apple's debugger does with "Propagate Exception"), the task has no handler for a trap exception, and the program is killed. End-user images are different: Power Patcher builds them with `enduserpatch --no-debugger-traps`, which turns the `Debugger()` stub's trap into a no-op, so there the break returns at once and the Memory Manager carries on (`STRONGLY SUPPORTED` from the code, §2.4; not run on an end-user image).

**Open.**
- Which heap state starts the run at such a block (`STRONGLY SUPPORTED` from the code; not captured).
- Why only `pm7100` runs showed it (`UNKNOWN`).
- What an end user's machine does at this break: by the code it continues (§2.4); not measured live.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **A batch-3 regression.** The trap happens at the same rate on the batch-2 golden: 3 of 8 against 3 of 9 (run lists in [FBB-18 §5](FBB-18_hypercard-menu-dividers.md#5-synchronized-documentation--next-failure-isolation)).
- **A damaged saved file.** The file saved in a failing run is byte-identical to the passing runs' file.
- **A fault in the Memory Manager.** The code after the break handles the case correctly (§2.2). The break is a diagnostic, not a guard in front of an error path.

### 2.2 The break in `PurgeAndMakeAlignedSpace` (`VERIFIED`, disassembly)

`System Libraries:Memory` (`04d02601…`), function `PurgeAndMakeAlignedSpace`, code `+0xF67C`–`+0xFE18`. Block headers hold flags at `+4`: bit `0x80000000` relocatable, `0x40000000` (other block kinds), `0x00800000` locked, `0x00400000` purgeable. The size is at `+8`. The flag meanings are read from how the function treats each kind.

1. **First pass.** Starting at the heap's purge pointer, the function walks the blocks:
   - free blocks and unlocked purgeable blocks count toward the space it needs;
   - unlocked, non-purgeable relocatable blocks are stepped over (they will be slid);
   - a locked block restarts the run after it.
   It stops when the run is big enough for the size and alignment asked.
2. **Before purging** (when the caller asked for no purge in that pass), a loop skips relocatable blocks at the run's start that are not purgeable:

```
+0xFA84  lwz   r4,72(r1)        ; block
+0xFA88  lwz   r10,4(r4)
+0xFA8C  srwi. r10,r10,31       ; relocatable?
+0xFA90  beq   +0xFADC          ; no: done skipping
+0xFA98  lwz   r8,4(r9)
+0xFA9C  rlwinm. r8,r8,10,31,31 ; purgeable (0x00400000)?
+0xFAA0  beq   +0xFAA8          ; no: the diagnostic
+0xFAA4  b     +0xFADC
+0xFAA8  li    r11,4            ; debug level 4 …
+0xFAAC  cmpwi cr7,r11,4        ; … is always 4 in this build
+0xFAB0  bne   cr7,+0xFABC
+0xFAB4  bl    Debugger         ; import, glue at +0x164D0
+0xFABC  …                      ; block += size; loop
```

3. **After the loop,** it purges and slides from the first block that is not such a block (`PurgeAndSlideBlocksDown`).

The `Memory` library has six `Debugger()` call sites; this is the one in the back chain. The four words at `+0xFAA8` are the same in the D11E4 original and in all three current goldens.

### 2.3 What happens at the break (`VERIFIED` events; end-user effect `HYPOTHESIS`)

Capture run `20261221_004715_cmp_20261221_004715_A-03_copland_pm7100`:
- `0x044d` at t = 431.34 s, its raw record containing `c010c300`;
- then the guest's `Unhandled task exception at 0xC010C304, task 'dPro', type kTrapException (0x700, program)` (twice in the log: the message and its duplicate);
- then `GXGraphics - graphics client not disposed` as the program is torn down.

The comparison harness answers a first-chance task halt by passing the exception on (`tests/b3_native_reference/compare/machines.py`: `decline_task_exceptions`, `task_exception_reply: propagate`), so the guest treats the break as an exception the task does not handle. A developer at Apple's debugger would have continued, and the Memory Manager would have gone on.

Whether the run's start lands on a relocatable, non-purgeable block depends on the heap's layout. That fits the intermittent rate and the Save dialog timing: `MoreMasters` runs when the program needs more master pointers (`STRONGLY SUPPORTED`).

### 2.4 The trap, and what end-user images do with it (`VERIFIED` statically; live end-user run `UNKNOWN`)

- **Which routine traps.** `Memory` imports `Debugger` from the `Debugger` library (`System Libraries:Debugger`, D11E4 `0309ad75…`, 4,432 bytes). That library exports `Debugger` as the stub at code `+0x000`: `li r3,0; tw 20,r1,r1; blr`. Its code section is 16-byte aligned, so the trap word sits at an address ending in `4`, as the reported `0xC010C304` does.
- **End-user images.** `enduserpatch --no-debugger-traps` (`tools/host/enduserpatch/enduserpatch.c`) turns the 13 trap words of that library into `nop`; code `+0x004` is one of them. Power Patcher runs that stage on every image it builds (`tools/power-patcher/gp_core.c`, step 5). On such an image `Debugger()` returns at once, and `PurgeAndMakeAlignedSpace` goes on as in §2.2.
- **So FBB-19 is a developer-image failure.** It ends a program only on images that keep the debugger traps: the goldens, CST and the comparison harness.

### 2.5 The other five `Debugger()` calls in `Memory` (`VERIFIED`, disassembly; fix C review)

`Memory` calls `Debugger()` from six places. The other five are in the classic Memory Manager's entry points (`04d02601…`; the goldens' copy has the same bytes there):

| Function | Code offset of the call | When it breaks | What it does after the break |
|---|---|---|---|
| `c_HandleZone` | `+0x1B3C` | The handle is outside the system zone and outside the temp zone (`IsAddressInSysZone`, `IsAddressInTempZone`). | Returns the native allocator's zone (the one `c_NewHandle` passes to `MemNewHandle`) with `noErr`. Defined. |
| `c_SetPtrSize` | `+0x2A04` | The pointer is outside both zones. | Returns without resizing. **The result word at `60(r1)` is never set on this path**, so the caller gets whatever was on the stack. |
| `c_PtrZone` | `+0x2CCC` | The pointer is outside both zones. | Returns. **Neither the zone (`56(r1)`) nor the result word (`64(r1)`) is set on this path.** |
| `c_MaxMem` | `+0x2F00` | The zone passed is the native default allocator (`xDefaultAllocator`, copied to a global by `INIT_Memory`). | Grow = 1 MB, result `noErr`; the size output is not written on this path. |
| `c_CompactMem` | `+0x3188` | The zone passed is the native default allocator. | Returns 1 MB, result `noErr`. Defined. |

- **What sets them off.** The temp zone is the one that holds program partitions (`STRONGLY SUPPORTED`: `HandleZone` is common in 68K programs and has never broken in a run). So these five fire only for an address outside all classic memory, or for the native allocator passed as a classic zone. Those are a caller's mistakes, not normal operation. FBB-19's call is different: it fires in a legitimate heap state.
- **On end-user images,** where the trap is a no-op, the code after each break runs. For `c_SetPtrSize` and `c_PtrZone` that returns an unset result to the caller. That is a latent D11E4 defect, seen in no run so far.
- **F-37** traps at the same address, so it too is a `Debugger()` call. Which caller makes it is not known yet; a capture run is queued (§5). The only font library that imports `Debugger()` is FontObjects, from its assertion helper `FontDebugMessage` (code `+0x7C00`, one call at `+0x7C60`; 90 functions call the helper).

## 3. Code, Shim, or Patch Changes

**Shipped:** `goldenpatch` stage4b op 57, `memory_purge_debugger_and_memazerr` (`tools/host/goldenpatch/stage4b.c`, written by Sonnet and reviewed by Opus, AGENTS.md rule 8). It rewrites the `Memory` data fork from `68a4e585…` to exactly `99c3eb46…` (`MEMPURGE_IN_SHA256` / `MEMPURGE_OUT_SHA256`; the three changes below). Before writing, it checks the input hash, then the five old words at the change sites. It also checks the output hash, and refuses on any mismatch. Refusal tests: `unit_goldenpatch_mempurge_wrong_hash`, `…_wrong_bytes`, `…_wrong_first`, `…_wrong_last`, `…_wrong_result`; positive tests `mempurge_patch_ok` and `mempurge_real_ok` (the real library, skipped without local assets). The pm7500 patcher run now has 65 numbered ops (`PM7500_OPS`, `test_goldenpatch_partial_cleanup.c`).

Options sent on 2026-12-21; **the owner chose C** the same day:

| Option | Change | Effect |
|---|---|---|
| **A (recommended)** | `Memory` code `+0xFAA8`: `39 60 00 04` (`li r11,4`) → `39 60 00 00` (`li r11,0`). One word; the `bne` then skips the `Debugger()` call. | The Memory Manager skips such blocks silently, as it already does after the break. Same as a build without this diagnostic. |
| B | Leave D11E4 as is; have the harness continue `Debugger()` breaks instead of passing them on. | Tests stop failing, but an end user's machine would still kill the program if the break acts as an unhandled exception there. |
| C | A, plus a review of the other five `Debugger()` sites in `Memory` and of F-37, which stops at the same address (`0xC010C304`). | Wider; finds other diagnostics that end users would see as crashes. |


**Fix C (2026-12-21; first built into a scratch library, then shipped as op 57 above):**
1. **This diagnostic.** The one word of option A, in the goldens' `Memory` (`68a4e585…`, D11E4 plus the FBB-5 handle check; its code section starts at file offset `0x80`, so the word is at file offset `0xFB28`): `39 60 00 04` → `39 60 00 00`. Scratch result `build/fbb19/Memory.fixA.pef`, `8092170b…`. It goes into the next batch as a `goldenpatch` op, written by Sonnet (AGENTS.md rule 8).
2. **The other five calls stay.** They flag a caller's mistake (§2.5), which is what a developer image is for, and end-user images already skip them.
3. **`c_SetPtrSize` and `c_PtrZone`** return an unset result after their break (§2.5). The owner approved a defined error on 2026-12-21: `memAZErr` (−113, "address in zone check failed"). There was no room for two more instructions, so each block's zone test is rewritten more compactly. It now calls the library's own `IsAddressInSysZone` (`+0x669C`) and `IsAddressInTempZone` (`+0x67BC`), which make the same comparisons as the inline code they replace. The break stays, and the freed words become `nop`. No other code branches into either block (scanned).
   - **`c_SetPtrSize`, code `+0x29A4`–`+0x2A0C` (27 words):** after the break, `li r3,-113; sth r3,60(r1); b +0x2BF0`.
   - **`c_PtrZone`, code `+0x2C6C`–`+0x2CD4` (27 words):** after the break, the zone output is set to 0, then `li r3,-113; sth r3,64(r1); b +0x2D38`.
   - **Scratch result:** `build/fbb19/Memory.fixC.pef`, `99c3eb46…`, holding all three changes. Its disassembly was checked, and the helpers and the `Debugger()` glue sit at the same offsets in the goldens' relaid code.
4. **F-37** is reviewed once its capture shows which `Debugger()` caller it is.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Verdict |
|---|---|---|---|---|---|---|
| `20261220_223928`, `20261220_235840`, `20261221_003101` | `pm7100` | batch-2 golden `805e84e0…` (scratch copies) | 128 MB | compare harness, A-03 | `0x044d` at `0xC010C304`, `'dPro'`, then −2,418 | **FAIL** (3 of 8) |
| `20261220_220709`, `222315`, `225546`, `234236`, `20261221_001449` | `pm7100` | batch-2 golden | 128 MB | same | no halt | **PASS** |
| `20261220_215008`, `20261220_223121`, `20261220_224739` | `pm7100` | batch-3 staged `ecbb7cc2…` | 128 MB | same | same trap | **FAIL** (3 of 9) |
| `20261221_124814` (gate), `20261221_160517` (follow-up) | `pm7100` | batch-4 staged programs image `28779147…` (promoted 2026-12-21) | 128 MB | same | gate: MacDraw Pro passes (ClarisWorks failed on a driver mix-up); follow-up: `0x044d` at `0xC010C304`, `'dPro'`, then −2,418 (`mdp_mdp_open_dialog.png`) | **FAIL** (1 of 2) |
| `20261221_004715`, `20261221_005522` | `pm7100` | batch-3 staged | 128 MB | `capture_halts_after` on the `WindowAccessors.c:690` assert | back chain `PurgeAndMakeAlignedSpace`+`0x43C` … `MoreMasters` | **CAPTURED** |

| `20261221_190743`, `193336`, `194801`, `200308`, `200441`, `201837` (batch-5 gate, `_slot1`/`_slot3`) | `pm7100` | batch-5 staged programs image `76ea1a89…` (`Memory` `99c3eb46…`; base image `db9fa8a1…`, promoted 2026-12-21 20:36) | 128 MB | compare harness, A-03, one `emu_slot.sh` slot each (AGENTS.md rule 10) | `mdp: PASS`, `task_halts: 0`; no `0x044d` and no `0xC010C304` in `result.json` | **PASS** (6 of 6) |
| `20261221_190323_A-03_copland_pm7500_slot2`, `20261221_193331_A-03_copland_pmg3dt_slot3` | `pm7500`, `pmg3dt` | batch-5 staged programs images | 128 MB | same | MacDraw Pro, ClarisWorks and HyperCard PASS | **PASS** |

**Fix verified (2026-12-21, `VERIFIED`).** Before the fix, MacDraw Pro failed in 7 of 19 A-03 runs on `pm7100` (the batch-2, batch-3 and batch-4 rows above). With fix C it passed six runs in a row without a task halt; by chance alone that would happen about 6 % of the time. The rest of the batch-5 gate matched batch 4: CST PASS on all three builds, WS-R 94 of 124 on each (the same failures; Gossamer's three F-36 cases show the known second PC, `0x7AD52258`), X-HCM, A-01, A-05, A-10 and X-MDPC PASS, and the IA programs as in batch 4. `make check` passed 106 of 106. The end-user images (where the trap is already a no-op, §2.4) are booted after the promotion.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row FBB-19; `CHANGELOG.md`; the [documentation index](../README.md) (Failures table); the December development log.
- **Promoted** with B4 batch 5 on 2026-12-21 20:36: goldens pm7500 `1a2dc286…`, Gossamer `6a86854f…`, pm7100 `db9fa8a1…`; the batch-4 goldens are kept as `*.pre_b4b5.img`. Also synced: the status page, chronology row 51, the architecture overview, the CST specification's hash history and the Windows guide note.
- **Still open:** MacDraw Pro once on an end-user image, to settle §2.3 live; the latent results of `c_SetPtrSize` and `c_PtrZone` on end-user images are now defined (§3).
- **Next failure:** F-37 (every `'sfnt'` traps during the open) stops at the same kernel debugger break, `0xC010C304`. It may be another `Debugger()` diagnostic rather than a fault; check its back chain first.
