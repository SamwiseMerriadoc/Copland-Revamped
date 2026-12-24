# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-63 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F63-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. Dissected on the 7500; the repair was tested on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-12 disks for the failure; library `Components`, SHA-256 `f0064df9466e7680…` before, `c98a6820677790dd…` after. Candidate disks of batches 14 + 15: `pm7500` `f5bff4859321edff404aaf59825c788baa01e32c7016aba4de0a263046f0d221`, Beige G3 `c9b4fb4caa37b5bd9c26bfb88607cc2c7f4e40abfbd221793deb0938e58930aa`, `pm7100` `d76142f988b23c8d81e7981e0ce77c392ccb94b3a1e76fe61849bd02e5fb96ae`.  
**Status:** **FAILURE F-63 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program that has quit stayed on a component's list, and the next program called its code. Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23. It is an F-series failure because the defect is in Copland's own Component Manager.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** After a program that used a shared component has quit, the next program that opens the same component crashes. It was seen with sound: the system beep crashed the second program.

**Root cause (`VERIFIED`).** For every component the Component Manager keeps a list of the programs that have loaded its code. An entry is linked forward and backward. The backward link of a new entry is never written. When the program quits, its entry cannot be taken off the list without it. The entry stays, although its memory is given back, and the next program finds it and jumps to code that is gone.

**Not only sound (`STRONGLY SUPPORTED`, by reading).** The list belongs to the Component Manager, so any component that several programs use is open to it. Only the sound components were tried.

**Fix (`VERIFIED` on the three machines).** The backward link is written. Six words, same length.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Components`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"It is the same fault as the shared sound output."** `DISPROVEN` by trying each repair alone. With only [F-62](F-62_shared-sound-output.md)'s repair at its first stage the system beep still crashed (local run `20261223_044307_pm7500`; harness: "hung in SysBeep"). With only this one, the second program crashed when it closed its sound (`20261223_045053_pm7500`; harness: "hung after B second 12"). With both, the test ends properly (`20261223_044937_pm7500`).

### 2.2 The Missing Link (`VERIFIED`, disassembly)

1. `FindProcessConnectionEntryForCurrentProcess` (code+0x2210) adds an entry for a program at the end of the list. It writes "next" of the old last entry (code+0x2344), but not "previous" (+20) of the new one, which stays 0.
2. `_UnloadComponent` (code+0x5870) takes an entry off with the help of "previous". With 0 there, the entry before it still points to it.
3. The entry then goes to the list of free entries as well. It is on two lists at once.
4. The next program walks the component's list, finds the entry and calls the code address in it.

The first entry of a list has no previous one, so a component that only one program uses works. That is why the fault needs a second program.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `components_connection_list`** (`tools/host/goldenpatch/stage4b.c`): six words from code+0x2338 to code+0x2354. The instructions are put in a different order, and the space gained takes `stw r4,20(r3)` (code+0x2348 in the new order). `Components` is `c98a6820677790ddd7ce6c71e5562d6a7d3ddafc828094260a4c511655d59482` afterwards (input `f0064df9466e76808ced5e8e0ceaf65c2db9acacbfd30662ee121250630f9ca2`). No later operation of batches 14 + 15 changes this library (`STRONGLY SUPPORTED`: each operation checks the hash it expects; the library was not read from the final images).
- **Checks:** the hash of the library before and after, the six old words and six words around them (context).
- **Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`): refusals for a wrong input, a wrong word, wrong surroundings and a wrong result; a second run changes nothing; a pass on a made-up library, and one on the real file, skipped where it is absent.

## 4. Verification Matrix

The failure shows only with two programs and sound, so the tests are the sound tests of [F-62](F-62_shared-sound-output.md): `ova`/`ovb` (overlap), `ovq`/`ovb` (the first quits with a sound queued), `ovc`/`ovb` (the first crashes while it plays). Each ends with a system beep and a new sound of the second program, which is the part that needs this repair.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261223_044307_pm7500` | `pm7500` | batch 12 with F-62's repair at its first stage (local trial) | the second program crashes in the system beep | **FAIL (reproduces)** |
| `20261223_045053_pm7500` | `pm7500` | batch 12 with this repair only (local trial) | the second program crashes when it closes its sound (F-62 alone) | **FAIL (F-62 alone)** |
| `20261223_044937_pm7500` | `pm7500` | both repairs (local trial) | the second program plays on, closes, beeps and plays again | **PASS** |
| Final gate, job `snd-ov`: `20261223_184617_pm7500`, `20261223_184654_pmg3dt`, `20261223_190120_pm7100` | all current builds | candidates `f5bff485…`, `c9b4fb4c…`, `d76142f9…` | B plays on 12 s after A is disposed, closes, `SysBeep` returns (`SysBeep returned`), a new sound plays; 0 nub events | **PASS** (3 of 3) |
| Final gate, job `snd-quit`: `20261223_184901_pm7500`, `20261223_185048_pm7100` | `pm7500`, `pm7100` | the same | the same sequence after A quit with a sound queued; no `0x044d` | **PASS** (2 of 2) |
| Final gate, job `snd-quit`: `20261223_184937_pmg3dt` | `pmg3dt` | the same | hung once after "B second 12", six emulators running at the time, cause `UNKNOWN`; three repeats (local runs `b15h_quit2_pmg3dt` to `b15h_quit4_pmg3dt`, at most three emulators) passed with the beep and the new sound | **HUNG ONCE, then PASS** (3 of 3) |
| Final gate, job `snd-crash`: `20261223_185123_pm7500`, `20261223_185202_pmg3dt`, `20261223_185233_pm7100` | all current builds | the same | A crashes on purpose (task exception `0x044d`, expected); B plays on, closes, beeps, plays again | **PASS** (3 of 3) |
| Final gate, CST (`20261223_180358_cst_pm7500_all`, `20261223_180110_cst_pmg3dt_all`, `20261223_180300_cst_pm7100_all`) and WS-R (`20261223_175815_cst_pm7500_only_1_2_3`, `20261223_175917_cst_pmg3dt_only_1_2_3`, `20261223_180016_cst_pm7100_only_1_2_3`) | all current builds | candidates | CST `VERDICT PASS` on all three; WS-R 126 of 126 on each | **PASS** |

- **About the final gate:** 134 jobs between 2026-12-23 17:49 and 20:38; 129 judged `ok` by the script, 5 `BAD`. Four of those (the three `f67` jobs and `bbz`) were judged `PASS` by hand (a wrong file path in the gate script, and a harness message); the fifth is the `snd-quit` hang above. The three disks did not change during the gate.
- **Debug messages:** the runs with a quitting or crashing first program show two `0x0451` messages "CloseConnection failed" (one repeated as a duplicate). They are debug messages, not task exceptions, and are expected: the clean-up of [F-62](F-62_shared-sound-output.md) closes connections whose code is already gone.
- **Earlier runs not used:** the first batch-14 candidate passed the overlap job as well (`20261223_093826_pm7500`, `20261223_093821_pmg3dt`, `20261223_093740_pm7100`) before it was found to break Lemmings 1.5.2; those disks had no part 5 of F-62 and are not evidence for the final disks.
- **Not tested:** other shared components (pictures, video), and real hardware.
- **Comparison with System 7.5.5:** not yet run.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-63; `CHANGELOG.md`; [documentation index](../README.md) (Failures table). The existing `CHANGELOG.md` line "Component connection list" carries no failure number.
- **Related:** [F-62](F-62_shared-sound-output.md), found first and repaired together with this one.
- **Next failure:** [F-64](F-64_allocate-no-space.md), "There is no space left" in BBEdit.
