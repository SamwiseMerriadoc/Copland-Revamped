# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-65 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F65-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The hang was shown on the 7500 and the Beige G3; the repair was tested on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia") with this project's own power management; the promoted images of batch 12 and batch 13 carry the fault. Library `Power` `fd7536a1c41e8b7f…` and server `PowerServer` `5d20816ebad7b7a1…` in the repair (batch 12: `PowerServer` `25203678da8df53c…`; the hash of batch 12's `Power` is not in hand). Candidate disks of batches 14 + 15: `pm7500` `f5bff4859321edff404aaf59825c788baa01e32c7016aba4de0a263046f0d221`, Beige G3 `c9b4fb4caa37b5bd9c26bfb88607cc2c7f4e40abfbd221793deb0938e58930aa`, `pm7100` `d76142f988b23c8d81e7981e0ce77c392ccb94b3a1e76fe61849bd02e5fb96ae`.  
**Status:** **FAILURE F-65 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program that reports "the user is active" never went on. Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23. **This is a defect of this project's own code, not of Apple's.** It is in the promoted images of batches 12 and 13.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program calls `UpdateSystemActivity` to say that the user is active, so that the screen stays bright. The call does not return and the program hangs. The rest of the Mac goes on. On the batch-12 disk, `IdleUpdate` came back after 1 tick and `UpdateSystemActivity` did not return before the run was stopped (signal 15, exit code 130, about 4 minutes after its start).

**Root cause (`VERIFIED`, source and live test).** Our power library sends the request to our power server without giving room for an answer. The server answers with a number (a time) anyway. The kernel refuses to deliver an answer for which there is no room, and the server took no notice of the refusal. The program waits for ever.

**Who is hit.** Programs that use this call, for example games and players that keep the screen bright. No real program has been seen to use it, so nobody has reported the hang; it was found by the project's own light-sleep test.

**Fix (`VERIFIED` on the three machines).** Two changes: the library always gives room for the answer, and the server sends the status alone when the answer cannot be delivered. Each alone would be enough by the code (`STRONGLY SUPPORTED`); the records hold no run with only one of them.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The disk keeps restarting during light sleep."** `DISPROVEN` as a separate fault: in the first test of light sleep the disk started about every 80 s, but only after the test program had hung in this call. With the repair, the `slp-idle` jobs show 3 disk starts for the 3 reads of the test on each machine (section 4). The `slp-now` jobs show 4 starts on the 7500 and the 7100 for the same 3 reads; the extra start was not explained (`UNKNOWN`).

### 2.2 An Answer Without Room (`VERIFIED`, source and live test)

1. `UpdateSystemActivity` and `IdleUpdate` send the same request, "user activity" (selector `kPMSelUserActivity`). `IdleUpdate` wants the time back and gives room for it. `UpdateSystemActivity` passed no buffer.
2. The server answers this request with four bytes in both cases.
3. `ReplyToMessage` returns an error if the sender gave no room. The message stays open.
4. The library waits without a time limit.

That is why `IdleUpdate` came back at once in the same run, and `UpdateSystemActivity` did not (`VERIFIED`, local run `20261223_063339_pm7500`: `IdleUpdate` at tick 2463, its result line at 2464, `UpdateSystemActivity` called at 2465 and never answered).

### 2.3 Why the Tests Had Missed It (`VERIFIED`)

The unit tests of batches 12 and 13 used a stand-in for the kernel that accepted any answer. The live tests called `IdleUpdate`. The stand-in now refuses an answer that is larger than the room for it, as the kernel does (`tests/unit/test_power_library_host.c`).

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/power_library.c`:** `pm_send` always passes a buffer of four bytes, whether the caller wants the answer or not.
- **`source/copland/system/power_server.c`:** if the answer with data is refused, the status goes alone (`pm_api_message`). A client is never left waiting.
- **Fragments:** `Power` and `PowerServer` (`config/pef/canonical/Power.pef` `fd7536a1c41e8b7f6ea22115622581bd7b951c6fc1e06c97455cd90682958a48`, `config/pef/canonical/PowerServer.pef` `5d20816ebad7b7a13ab65d762e406368ad1295a23832e65225f673f0aa1ddfc6`, as pinned in `tools/host/goldenpatch/stage4b.c`), installed by `goldenpatch` (`power_family_install`; the server is replaced again where `disk_rest` needs the build with the disk time).
- **Unit tests:** a request without room is answered; every selector that answers with data was gone through (`tests/unit/test_power_library_host.c`, `tests/unit/test_power_server_host.c`).

## 4. Verification Matrix

The light-sleep test (`sleep.c`, jobs `slp-idle` and `slp-now`) puts the Mac into light sleep (after an idle time of 60 s, or at once with `PMEnterIdleState`), reads 64 KB three times with the disk at rest, and ends by waking the Mac with `UpdateSystemActivity(1)`. The call has to return with 0 for the test to reach its end.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261223_063339_pm7500` | `pm7500` | batch 12 golden | `IdleUpdate` returns within 1 tick, `UpdateSystemActivity` is called and never answers (the run was stopped by a signal 15 after about 4 minutes, exit code 130, verdict "stopped before the program finished") | **FAIL (reproduces)** |
| `20261223_061343_pmg3dt` | `pmg3dt` | batch-14 trial without the repair | the light-sleep test sleeps, the disk stops and starts, 3 reads right, then `UpdateSystemActivity(1)` never returns | **FAIL (reproduces)** |
| `20261223_065605_pm7500` | `pm7500` | with the repair | `UpdateSystemActivity err=0` after 1 tick | **PASS** |
| Final gate, job `slp-idle` (tags `b15h_sl_idle_pm7500`, `b15h_sl_idle_pmg3dt`, `b15h_sl_idle_pm7100`; ended 20:38:11, 20:15:37, 20:21:04) | all current builds | candidates `f5bff485…`, `c9b4fb4c…`, `d76142f9…` | 3 of 3 cycles read 65,536 bytes with `err=0`; the disk stopped and started again (3 stops and 3 starts logged on each machine); `REST wake by UpdateSystemActivity err=0`; `END reached` | **PASS** (3 of 3) |
| Final gate, job `slp-now` (tags `b15h_sl_now_pm7500`, `b15h_sl_now_pmg3dt`, `b15h_sl_now_pm7100`; ended 20:38:24, 20:19:54, 20:25:02) | all current builds | the same | the same, after `PMEnterIdleState(sleep)` (4 stops and 4 starts logged on the 7500 and the 7100, 3 on the Beige G3) | **PASS** (3 of 3) |
| Final gate, job `item` (Finder "Sleep" item; run dirs `20261223_203127_cmp_20261223_203127_b15h_item_pm7500`, `20261223_192052_cmp_20261223_192052_b15h_item_pmg3dt`, `20261223_192119_cmp_20261223_192119_b15h_item_pm7100`) | all current builds | the same | `RESULT PASS` on all three. This test does not call `UpdateSystemActivity`; it reaches the same power server through the Sleep Helper that the Finder starts | **PASS** (not a test of this call) |
| Final gate, job `energy` (run dirs `20261223_185427_b15h_en_pm7500`, `20261223_185630_b15h_en_pmg3dt`, `20261223_202407_b15h_en_pm7100`) | all current builds | the same | `RESULT PASS` on all three. This test does not call `UpdateSystemActivity` either (the screen wakes with the mouse) | **PASS** (not a test of this call) |
| Final gate, CST (`20261223_180358_cst_pm7500_all`, `20261223_180110_cst_pmg3dt_all`, `20261223_180300_cst_pm7100_all`) and WS-R (`20261223_175815_cst_pm7500_only_1_2_3`, `20261223_175917_cst_pmg3dt_only_1_2_3`, `20261223_180016_cst_pm7100_only_1_2_3`) | all current builds | the same | CST `VERDICT PASS` on all three; WS-R 126 of 126 on each | **PASS** |

- **About the final gate:** 134 jobs between 2026-12-23 17:49 and 20:38; 129 judged `ok` by the script, 5 `BAD`: the three `f67` jobs and `bbz` were judged `PASS` by hand (a wrong file path in the gate script, and a harness message); `snd-quit` on `pmg3dt` hung once with six emulators running and passed three repeats (see [F-62](F-62_shared-sound-output.md)). The three disks did not change during the gate.
- **Light-sleep jobs as a test of this failure:** the `UpdateSystemActivity err=0` line is the evidence; the disk stops and starts are those of light sleep itself, which this failure does not cover.
- **Not tested:** real hardware, an existing program that uses the call, and either of the two changes alone.
- **Comparison with System 7.5.5:** not yet run.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-65; `CHANGELOG.md`; [documentation index](../README.md) (Failures table). The existing `CHANGELOG.md` line "A program no longer hangs in `UpdateSystemActivity`" says "no failure number yet".
- **Users of batches 12 and 13:** the repair comes with the images of batches 14 + 15. There is no work-around for a program that uses the call.
- **Next failure:** none isolated here. The next free numbers are F-69 and FBB-25 (owner decision records).
