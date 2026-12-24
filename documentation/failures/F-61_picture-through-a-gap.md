# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-61 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F61-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds carry the same library: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The defect was measured, and its repair tested, on the 7500 only (section 4).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"); library `Quickdraw`, SHA-256 `4d3d8281b8254eb3…` before batch 13's F-59 repair, `28476ef8fbb39a5a…` after it, `b23f8e9e8e050432…` after this repair. Candidate disks of batches 14 + 15: `pm7500` `f5bff4859321edff404aaf59825c788baa01e32c7016aba4de0a263046f0d221`, Beige G3 `c9b4fb4caa37b5bd9c26bfb88607cc2c7f4e40abfbd221793deb0938e58930aa`, `pm7100` `d76142f988b23c8d81e7981e0ce77c392ccb94b3a1e76fe61849bd02e5fb96ae`.  
**Status:** **FAILURE F-61 DISSECTED & CLEARED LIVE (`VERIFIED` on the 7500)** — a picture in thousands of colours changed dots it should leave alone. Promoted 2026-12-23 09:18 (B4 batch 13); the repair is unchanged and was checked again in the gate of batches 14 and 15 (promoted 2026-12-23 21:10).

**Failure-series note:** numbered by the owner on 2026-12-23 (about 10:07), after the promotion. It is an F-series failure because the defect is in Copland's own QuickDraw.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A picture in thousands of colours (16 bits per dot) is drawn on a screen in millions of colours (32 bits), and something lies in front of it, or it is drawn through a mask with a gap. The dots in the gap should stay as they are. Copland mixes the colour of the dot drawn just before into them. In the test program, all 21 dots that had to stay were changed (16 of 16, 4 of 4, 1 of 1); the dots that were drawn were right. No real program has been seen to show it.

**Root cause (`VERIFIED`, disassembly and emulation).** One QuickDraw routine keeps the dot drawn last in a register and means to clear it before a dot that is left out. The clearing is a shift by 32 places. The compiler turned it into a rotation by 0 places, which does nothing.

**Fix (`VERIFIED` on the 7500).** One instruction: a left-out dot is written back exactly as it was read. Not tested on a screen of 32 bits on the other two machines (section 4).

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Quickdraw`.

### 2.1 How It Was Found (`VERIFIED`)

The routine was one of 18 that were run on their own under `qemu-ppc` for [F-59](F-59_clipped-picture-row-end.md) and compared with a reference drawn dot by dot. It was the only one that still had wrong dots after that repair, and they were inside the row, not behind its end (development log, 2026-12-22).

### 2.2 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"It is the same defect as F-59."** `DISPROVEN`: the F-59 repair changes nothing here (local run `20261223_015634_pm7500`: the same 21 wrong dots). F-59 is a store behind the row; this is a wrong value inside it.
- **"Rectangular clipping is affected too."** `DISPROVEN` for the cases tried: with a rectangle every dot is right (the two control cases of every run). That the routine runs only when the visible part is not a rectangle is `STRONGLY SUPPORTED` (reading), not tested.

### 2.3 The Clearing That Does Nothing (`VERIFIED`, disassembly and emulation)

`SBCopyDir16To32Clip` (code+0x56310) builds each 32-bit word from the word before it.

1. Between two dots the old word is meant to be pushed out: a shift to the left by 32. At code+0x5654C this is a `rlwinm` with a rotation of 0 and a full mask, so the register keeps its value.
2. For a dot that is drawn, that does no harm: the register is loaded anew.
3. For a dot that is left out, code+0x56630 combines the register with the old dot of the screen (`or r3,r3,r4`). The result is "previous dot OR old dot".

If the previous dot was black (all bits 0), the result is right by accident.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `quickdraw_16to32_left_out_dots`** (`tools/host/goldenpatch/stage4b.c`): code+0x56630, `7C632378` (`or r3,r3,r4`) to `7C832378` (`mr r3,r4`). `Quickdraw` is `b23f8e9e8e05043278fdcb960348797462e2573d625e4415a343779f77848132` afterwards (input `28476ef8fbb39a5a…`, the output of `quickdraw_clip_row_end`). No later operation of batches 14 + 15 changes this library (`STRONGLY SUPPORTED`: every operation checks the hash it expects, and none names this output).
- The dead shift stays. The path that draws a dot does not need it.
- **Checks:** the hash of the library before and after, and the old word.
- **Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`): refusals for a wrong input, a wrong word, a wrong result and a second run; a pass on a made-up library, and one on the real file, skipped where it is absent.
- **On the disks:** the merged candidate disk of 2026-12-23 16:46 held a `Quickdraw` of `b23f8e9e…`, as did the disks of batch 13 (session record, 17:04). The final candidate disks were built at 17:48 from a tree whose later changes do not touch `Quickdraw` (`STRONGLY SUPPORTED`; the library was not read from the final images).

## 4. Verification Matrix

The test program (`Case1632`) draws 16-bit pictures in five cases on a 32-bit screen, through masks with gaps, and reads the 21 dots of the gaps back. It counts a dot as wrong when a left-out dot differs from its old value or a drawn dot is wrong.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261223_015611_pm7500` | `pm7500` | batch-12 candidate | all 21 left-out dots changed (16 of 16, 4 of 4, 1 of 1); drawn dots right | **FAIL (reproduces)** |
| `20261223_015634_pm7500` | `pm7500` | the same with the F-59 repair | the same 21 dots changed | **FAIL (reproduces)** |
| `20261223_020631_pm7500` | `pm7500` | the same with this repair | 0 of 21 left-out dots changed, 5 of 5 cases right | **PASS** |
| scratch test under `qemu-ppc` | — | the routine, before and after | after: no dot wrong and none outside | **PASS** |
| Batch-13 gate: `20261223_071834_pm7500` | `pm7500` | the promoted batch-13 disk | 5 of 5 cases `ok`, 0 left-out dots changed | **PASS** |
| Batch-13 gate: CST `20261223_090520`, `20261223_074528`, `20261223_074455`; WS-R `20261223_072143`, `20261223_071832`, `20261223_071905` | all current builds | the promoted batch-13 disks | CST PASS on all three; WS-R 126 of 126 on each | **PASS** |
| Final gate, job `c1632` (tag `b15h_c1632_pm7500`, run `20261223_193055_pm7500`, 19:30:55 to 19:31:20) | `pm7500` | candidate `f5bff485…` | 5 of 5 cases `ok`, 0 left-out dots changed, 0 inside dots wrong, QDError 0; no nub events | **PASS** |
| Final gate, job `c1632` (run `20261223_193730_pm7100`, 19:37:30 to 19:38:00) | `pm7100` | candidate `d76142f9…` | 5 of 5 cases `ok`, but the main device could not be set to 32 bits (`HasDepth(32 colour)` = 0, the test ran at 8 bits) | **CONTROL ONLY: the repaired path is not reached on this machine** |
| Final gate, job `c1632` | `pmg3dt` | candidate `c9b4fb4c…` | not queued in this gate; no run of this test on the Beige G3 is in the records | **NOT RUN (UNKNOWN)** |
| Final gate, CST (`20261223_180358_cst_pm7500_all`, `20261223_180110_cst_pmg3dt_all`, `20261223_180300_cst_pm7100_all`) and WS-R (`20261223_175815_cst_pm7500_only_1_2_3`, `20261223_175917_cst_pmg3dt_only_1_2_3`, `20261223_180016_cst_pm7100_only_1_2_3`) | all current builds | the three candidate disks | CST `VERDICT PASS` on all three; WS-R 126 of 126 case files passed on each (26 with debug messages, 0 excluded) | **PASS** |

- **About the final gate:** 134 jobs between 2026-12-23 17:49 and 20:38. The script judged 129 `ok` and 5 `BAD`. The five were judged by hand: the three `f67` jobs and `bbz` are `PASS` (a wrong file path in the gate script, and a harness message); `snd-quit` on `pmg3dt` hung once with six emulators running and passed three repeats (see [F-62](F-62_shared-sound-output.md)). The three disks did not change during the gate (no "CHANGED" line in the gate log).
- **Debug messages and exceptions:** the c1632 runs show 0 nub events. The WS-R runs show debug messages (`0x0451`) in 26 case files, which the suite counts as not a failure; no task exception (`0x044d`) is part of this failure.
- **The inner line of the WS-R jobs:** the log of each WS-R job also holds a line `VERDICT FAIL` of the stress run that carried it (3 of the 15 CST cases only; "missing: CST-03", `SUITE END pass=3 fail=0`). The job's own verdict, `WS-R: 126 of 126 … VERDICT PASS`, is the one the gate judges.
- **Not tested:** a 32-bit screen on the Beige G3 and the 7100 (the 7100 has no 32-bit depth in this test), a real program that draws 16-bit pictures through a mask, and real hardware.
- **Comparison with System 7.5.5:** not yet run.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-61; `CHANGELOG.md`; [documentation index](../README.md) (Failures table). The existing `CHANGELOG.md` line and development-log entry say "no failure number yet" and need the number.
- **Related:** [F-59](F-59_clipped-picture-row-end.md), in the same family of routines.
- **Next failure:** [F-62](F-62_shared-sound-output.md), the sound of a second program.
