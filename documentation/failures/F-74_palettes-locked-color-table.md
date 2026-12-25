# Copland D11E4 Beta B4 "Appalachia" — Power Mac 7100/80 Failure F-74 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F74-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** Power Mac 7100/80 (`pm7100`), in DingusPPC: dissected and repaired live there. The `Palettes` library is the same file on all three current builds; whether `pm7500` and `pmg3dt` can show the fault is `UNKNOWN` (section 2.6).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Libraries `System Libraries:Palettes` (the fault) and QuickDraw (where it shows).  
**Status:** **FAILURE F-74 CLEARED; REPAIR VERIFIED LIVE ON `pm7100`; IN THE IMAGES FROM B4 BATCH 19 (gate: the display depth test passed on `pm7100`; section 4.6)**

**Failure-series note:** numbered F-74 by the owner, 2026-12-24.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Run folders, logs, pictures, the run driver and the test disks are **not in git** (section 6); run IDs are the names of the run folders.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`).** After the screen has been at 16 or 4 colors or grays, switching back to 256 fails: QuickDraw asserts `CantGrowDeviceCTabHandleErr` and the screen is left scrambled (black and white noise, or pink and yellow). Seen with and without the QuickDraw GX program GXSlidemaster running.
- **Cause (`VERIFIED` by disassembly and a live read of the block header).** `ActivatePaletteCore` in `Palettes` locks the screen device's color table and, when the palette's cached color-table seed matches the table's, branches past the unlock. A locked handle whose neighbour block is in use cannot grow from 16 entries back to 256.
- **Repair.** `goldenpatch` operation `palettes_unlock_ctable`: one branch word, so that this path runs the unlock too.
- **Result (`VERIFIED`).** With the repair, every confirmed switch back to 256 in the three runs `pf_gx_10`, `pf_gx_14` and `pf_gx_13` (9 switches, slide show running) is right, with 0 QuickDraw asserts. Without it, the runs of section 4.3 assert and show a wrong screen.
- **Limits.** `pf_gx_10` was not completed cleanly: its last two rows were never pressed, and the slide show crashed later (a separate, older fault) with 104 task halts.

| item | value |
|---|---|
| `Palettes`, original D11E4 (also the input of the operation) | SHA-256 `2f9ac20ed98456a2946d6cef42462b7e4c33985ca7913da158f00d49462c59fb`, 50,400 bytes |
| `Palettes` with the repair | SHA-256 `0dd9e5b1560c872d88fa0b55e444f60d962e0e1ead4bf355e1333f3c7c6ae61b` |
| Code section | file offset `0xDD0`; the changed word is at code `+0x47C4` (file offset `0x5594`) |
| Disk of the live runs with the repair | the batch 18 candidate `pm7100` image (`f645cfd9…`) with this word changed |

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Where it fails (`VERIFIED`: disassembly and live reads at the assert)

QuickDraw, `InitGDevDriver`, calls `SetHandleSize` on the device's `pmTable` handle for the new depth and then asks `MemError`. At the assert: error `-108`, wanted size `0x808` (256 entries), the block holds `0xA0` bytes (16 entries) and its header has the lock bit set. The handle is locked and the block behind it is in use, so it cannot grow where it is and may not move. QuickDraw leaves the depth change half done.

### 2.2 Who locks it (`VERIFIED` by disassembly)

`Palettes`, `ActivatePaletteCore`, for each screen device (names of the two calls as in the operation's source comment):

```
4778:  bl     0x9d08          ; HLock on the device's color table
4794:  rlwinm. r6,r6,0,18,18  ; palette flag 0x2000
4798:  bne    0x47c8
47bc:  cmplw  cr1,r11,r3      ; cached seed = the table's seed?
47c0:  bne    cr1,0x47c8
47c4:  b      0x49a8          ; D11E4: next device, past the unlock
...
499c:  lwz    r3,124(r1)      ; the table handle
49a0:  bl     0x9978          ; HUnlock
49a8:  ...                    ; next device
```

When the flag is clear and the cached seed matches, nothing has to be changed in the table, and the branch leaves the loop body without unlocking it. The table stays locked from then on.

### 2.3 Why it shows only after a small depth

At 256 colors the table already has its largest indexed size, so a lock does no harm until the table has been made smaller (16 or 4 entries) and must grow again. On a failed switch the screen stays wrong (`VERIFIED` pictures).

### 2.4 Which images carry it

- **Batch 17 (`VERIFIED`).** The batch 17 `pm7100` golden fails at the same step with the same addresses as the batch 18 candidate (runs `g17_b_gray16`, `20261224_143453`, and `g17_gx1`, `20261224_142425`).
- **Batch 18 (`VERIFIED`).** The batch 18 candidate, the same image as the published batch 18 `pm7100` golden (`f645cfd9…`), fails in the runs of sections 4.2 and 4.3.
- **Earlier images (file only).** The `pm7100` images kept back to B3 hold the same original `Palettes` file (`VERIFIED` by hash), so they have the branch. They were not run for this fault. It is Apple's code, not a change of this project.

### 2.5 Hypotheses

| Idea | Finding |
|---|---|
| The slide show causes it | `DISPROVEN`: runs without it fail at the first return to 256 (section 4.2) |
| It is a regression of batch 18 | `DISPROVEN`: batch 17 fails the same way (2.4) |
| Only the first switch back fails | not shown either way; later clicks in the first run missed their row |
| The zone is simply full | `DISPROVEN` for the assert read: the block is locked and the next one is in use |

### 2.6 `pm7500` and `pmg3dt`

`UNKNOWN`. Those machines offer Black & White, 256, Thousands and Millions, not 4 or 16. The working note of the dissection said they cannot hit the fault because Thousands and Millions do not shrink the table; Black & White would make it small as well, and Black & White back to 256 was not run on them without the repair. The library file is the same on all three, and the operation is applied to all three.

## 3. Code, Shim, or Patch Changes

`tools/host/goldenpatch/stage4b.c`, operation `palettes_unlock_ctable` (all three machines). Same size, no catalog edit. It accepts only the original file, checks the old word and the result's SHA-256, and refuses anything else, its own output included.

| code offset | old | new |
|---|---|---|
| `+0x47C4` | `480001e4` (`b 0x49A8`) | `480001d8` (`b 0x499C`) |

At `0x499C` the handle is loaded from `124(r1)`, stored there before the lock, and `r2` is the library's own (restored after the `HLock` call, no call since). Nothing behind the unlock uses the dereferenced pointer. This is a deviation from D11E4.

**Host tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`, `palunlock_*`): a made-up fork (right words, wrong hash, wrong word, wrong result, second run), the two branch words, and the operation on the source disk where it is present (one byte changes, `hfscheck` clean, second run refused). The pinned `pm7500` golden and the op counts of the two full-build tests were raised.

## 4. Verification Matrix

All runs on `pm7100`, 2026-12-24. Each sets depths in Sounds & Monitors and takes a picture after every click; step numbers are those of the logs (the first step is 0). "Confirmed" means the depth list shows the clicked row selected.

### 4.1 With the repair, slide show running

| run | run ID | switches back to 256 | QuickDraw asserts | task halts | note |
|---|---|---|---|---|---|
| `pf_gx_10` | `20261224_182434` | steps 2, 4, 7: right (pictures looked at) | 0 | 104 | 10 steps listed; steps 8 and 9 never confirmed (click missed); the slide show crashed |
| `pf_gx_14` | `20261224_190204` | steps 1, 3, 6: right (pictures looked at) | 0 | 0 | all 7 steps of its sequence |
| `pf_gx_13` | `20261224_192240` | steps 1, 3, 6: right (pictures looked at) | 0 | 0 | the same sequence; finished after `pf_gx_14` |

"QuickDraw asserts" counts that component only. With the slide show running, each switch also logs `!EmptyRgn(rgnToUpdate)`, in runs with the repair (`pf_gx_10`, `pf_gx_13`, `pf_gx_14`) and without it (`pf_gx_ctl`, `ctl2`, `ctl4`) alike; it is not part of this failure and is not examined here.

The pictures `02_256`, `04_256` and `07_256` of `pf_gx_10` show the panel and the desktop drawn normally: steps 2 and 4 in grays, step 7 in colors, with 256 selected. The 104 halts belong to a separate crash of the slide show, which happens on unrepaired images too; its cause is `UNKNOWN`.

### 4.2 Without the repair and without the slide show

| run | run ID | image | first return to 256 |
|---|---|---|---|
| `c18_b_gray16` | `20261224_142853` | batch 18 candidate | assert at step 2 |
| `g17_b_gray16` | `20261224_143453` | batch 17 golden | assert at step 2 |
| `c18_b_col16` | `20261224_144135` | batch 18 candidate | asserts at steps 2 and 4 |
| `c18_b_gray4` (from 4 grays) | `20261224_144437` | batch 18 candidate | asserts at steps 2 and 4 |

With the repair and without the slide show, `pf_gray16_3` (`20261224_151112`) and `pf_col16_3` (`20261224_151459`) went back to 256 from 16 and from 4 with 0 asserts, pictures right.

### 4.3 Without the repair, slide show running (batch 18 candidate)

| run | run ID | returns to 256 | result |
|---|---|---|---|
| `pf_gx_ctl` | `20261224_165256` | steps 2, 4, 7, 9 | 5 asserts (steps 2, 4, 5, 7, 9), screen wrong |
| `pf_gx_ctl2` | `20261224_180855` | steps 2, 4 | assert and wrong screen at both (a third at step 5); stopped by hand later |
| `pf_gx_ctl3` | `20261224_180900` | steps 2, 4 | assert and wrong screen at both; stopped by hand later |
| `pf_gx_ctl4` | `20261224_184900` | steps 1, 3 (both confirmed) | assert and wrong screen at both |

### 4.4 Runs with the repair that did not end well, or prove nothing

- `pf_gx_7` (`20261224_160959`): right at steps 2 and 4, then the harness's clicks took effect minutes late and the screen ended gray without menu bar or windows. 0 asserts, 0 task halts. The cause was not found; the analysis found no `Palettes` code in the processor samples or task stacks (independent of the repair: `STRONGLY SUPPORTED`, not proven).
- `pf_gx_8` (`20261224_164150`): first read as a frozen screen; the guest was waiting for the debugger after the slide show crashed (the driver did not answer the task exception). Stopped by hand.
- `pf_gx_9`: the row of the first switch was never pressed; stopped by hand. `pf_gx_11`, `pf_gx_12` (repair) and `pf_gx_ctl5` (without): the driver ended before the first step. 
- Earlier attempts (`pf_gx`, `pf_gx_2` to `pf_gx_6`) used drivers that could miss clicks and are not counted here; `pf_gx` had 0 asserts.

### 4.5 Not proven

- The full ten-step sequence with the slide show, clean to its end, on the repaired image.
- `pm7500` and `pmg3dt` (section 2.6).
- A clean run of the full sequence in the batch 19 gate (section 4.6): the gate's longer run ended in an older QuickDraw GX fault.

### 4.6 Batch 19 gate on the images (2026-12-25, emulator)

Images `pm7100` `ed789719…` (the other two carry the same library, not tested for this fault). Three tries of the depth run, all with the slide show:

1. First try: no step ran; the Finder was not the front program at the start (a test setup failure, no verdict).
2. Second try: 16 to 256 right 3 of 3, Colors, then 4: right, 0 QuickDraw asserts. The step 4 to 256 was not confirmed: the QuickDraw GX slide show corrupted its memory (`GXSlidemaster`, "GRAPHICS ERROR: ID = $FFDA"), 102 task halts, the Finder icons disappeared. This is the older GX fault the depth test also met in the batch 18 gate (on `pmg3dt`, and on `pm7100` at its second try), not `CantGrowDeviceCTabHandleErr`.
3. Third try (4, 256, 4, 256): all four right, 0 QuickDraw asserts, 0 task halts.

STRESS-07 (the display depth and resolution torture) ended `SURVIVED` with the target exercised on `pm7100` at the first try. In the batch 18 gate it hit `CantGrowDeviceCTabHandleErr` there on both tries.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row in [`LEDGER.md`](LEDGER.md), one line in `CHANGELOG.md`, the failures table of `documentation/README.md`, the development log and the status page.
- Next: the batch 19 gate. The slide show crash stays open on its own.

## 6. Evidence Index

- Library: `Palettes` with the hashes of section 1; disassembly of the original and the patched file.
- Run folders named in section 4, each with its pictures; the driver's logs; the post-mortem notes on `pf_gx_7`.
- None of these is in git: the library and the disks are Apple's or derived from them.
