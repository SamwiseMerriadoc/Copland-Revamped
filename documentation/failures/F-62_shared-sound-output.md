# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-62 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F62-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. Dissected on the 7500; the repair was measured on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-12 disks for the failure; library `SoundBundle`. Candidate disks of batches 14 + 15: `pm7500` `f5bff4859321edff404aaf59825c788baa01e32c7016aba4de0a263046f0d221`, Beige G3 `c9b4fb4caa37b5bd9c26bfb88607cc2c7f4e40abfbd221793deb0938e58930aa`, `pm7100` `d76142f988b23c8d81e7981e0ce77c392ccb94b3a1e76fe61849bd02e5fb96ae`.  
**Status:** **FAILURE F-62 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a program crashed on its own sound after another program with sound had quit. Cleared and promoted 2026-12-23 21:10 (B4 batches 14 and 15).

**Failure-series note:** numbered by the owner on 2026-12-23. It is an F-series failure because the defect is in Copland's own Sound Manager. The second fault met on the way is in the Component Manager and has its own number, [F-63](F-63_component-connection-list.md).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** One program plays a sound and quits. The next program that asks for the sound volume, or closes its own sound, crashes (exception 0x0300, a read from memory that is gone). Programs that overlap are hit as well: both play, the first quits, the second crashes when it closes its sound. It happens on the published batch 12 and on older disks, so it did not come with this project's sound driver.

**Root cause (`VERIFIED`).** All programs share one open sound output, which is right. But the output belongs to the program that used it first: its component, its memory and its code. When that program quits, all three are gone while the others still use them. The volume table of the mixer has the same flaw, and a program that quits with a sound still playing is never cleaned up, although Apple wrote the routine for it.

**Fix (`VERIFIED` on the three machines).** The output now belongs to SystemProcess, the first process, which never quits. Programs share it as before. The repair has five parts (section 3). A first version of part 5 was missing and broke Lemmings 1.5.2 (section 2.6).

**Open (`UNKNOWN`).** One run of the final gate hung once on the Beige G3 with six emulators running (section 4). Its cause is not known.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the first code fragment of `SoundBundle`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The second program hangs."** `DISPROVEN`: the debugger's record had an exception 0x0300 all along (memory snapshot of the 7500, batch-12 disk). The test harness reports "hung" because the program stops writing lines; the cause is the crash.
- **"It is enough not to keep a note of the default output."** `DISPROVEN` by a trial with four changed instructions: every program then opened its own output, and the second one hung in `SndNewChannel`. The sound server serves one opener only. Apple's design needs the shared output.
- **"Registering the output for everyone is enough."** `DISPROVEN`: `SndNewChannel` then failed with −108. A shared output can be used by another program once it is open, but not opened by one: its library calls would use the wrong program's resource data (asserts `ResourceLoad.c` 204 and `ResourceContext.c` 285 at the stack of the failing open).

### 2.2 Who Owns the Output (`VERIFIED`, snapshot and disassembly)

1. `INIT_Sound` (code+0xF044) runs in every program and registers a sound output component of its own.
2. `__GetDefaultSoundOutput` (code+0x6578) stores the component of the program that asks first in a block shared by all programs (code+0x6640, code+0x679C).
3. In the snapshot that component's code address was `0x0429C978` and its data `0x0482BFE0`. Both belonged to the program that had quit, and neither was mapped any more.
4. The next `GetDefaultOutputVolume` calls it, and the program crashes.

### 2.3 The Mixer's Volume Table (`VERIFIED`)

With the output kept alive, two programs that both change the volume still crashed the second one, in `GenerateVolumeTable` of the mixer. The table's memory area belongs to the program that adds a sound beyond the first, although the routine that makes it has "global" in its name.

### 2.4 A Clean-up Nobody Calls (`VERIFIED`)

A program that quits while its sound is queued leaves the queue behind, and the sound interrupt goes on reading the samples of a program that is gone (exception 0x0300 in SystemProcess on a trial disk). `SndAppDead` (code+0x4C30) disposes of the channels of such a program. No library in D11E4 calls it (scan of all imports).

### 2.5 A Fault of the First Repair (`VERIFIED`, found by the format test)

With the output in SystemProcess, all 8-bit sounds were right, but every 16-bit and every compressed sound was silent (error −201 in 11 of the 24 test sounds). A converter that is first needed while another program is current could not be loaded into SystemProcess (cause read from stacks: the mixer then runs with SystemProcess's instance of `SoundBundle` and its resource data). The batch-12 disk played 24 of 24, so this came from the repair. It now loads all converters once, at the start.

### 2.6 A Regression of the First Repair: Callbacks on the Wrong 68K Context (2026-12-23)

**Symptom (`VERIFIED`).** With F-62 in, Lemmings 1.5.2 failed on the first batch-14 candidate: two task halts at the start of level 1, the 68K registers of its drawing loop wrong (a base pointer near 0), or its music sequencer dead. On the 7500 the batch-13 disk passed (local run `20261223_115919_A-01_02_copland_pm7500_slot6`), batch 13 with only the F-64 change passed (`20261223_120253_A-01_02_copland_pm7500_slot3`), batch 13 with only the F-63 and F-62 changes failed (`20261223_120253_A-01_02_copland_pm7500_slot5`), and the first batch-14 disk failed (`20261223_120243_A-01_02_copland_pm7500_slot4`).

**Root cause (`STRONGLY SUPPORTED` by the code; the repair is the test of it).** `SoundBundle`, `MixedMode` and the 68K emulator keep data per program: each program has its own 68K register context. `SoundCooperativeTaskWrapper` (code+0xE990) saves and restores all registers around the sound interrupt (the [FBB-8](FBB-8_lemmings-interrupt-mask.md) repair), with the `MixedMode` of the instance that registered it, which is the program that opened the output. Before F-62 that was the program playing the sound. With F-62 it is SystemProcess, so the wrong context was saved. A program's callbacks still run in the program's own instance, so their 68K code overwrote the registers of the code it had interrupted.

### 2.7 A Crash That F-62 Only Moved (2026-12-23, `VERIFIED`)

The first run of the final gate on the merged disk crashed MacDraw Pro 1.5 when a dialog was dismissed (local run `20261223_164614_X-MDPC_copland_pm7500_slot3`, task exception `0x044d`, vector 300). A bisect showed it passed only with batch 13's `SoundBundle` and `Components`. The cause was not F-62: `SoundBundle` is larger, which moved the load address of `QuickDraw`, and with the other address a dead port left in a released 68K stack was dereferenced (an open gap of [FBB-11](FBB-11_macdraw-cancel-stack.md)). Proof: local runs `20261223_173658_X-MDPC_copland_pm7500_slot4` (old code: crash), `20261223_173700_X-MDPC_copland_pm7500_slot5` (old code with batch 13's sound: pass, but the port was still dead) and `20261223_173702_X-MDPC_copland_pm7500_slot6` (the repair: pass). The repair is in `68kExceptionVectors`, not in the sound files.

## 3. Code, Shim, or Patch Changes

**`goldenpatch` op `sound_shared_output`** (`tools/host/goldenpatch/stage4b.c`), all parts or none:

- **`INIT_Sound`:** only the first process goes on; later programs return at once.
- **A small routine at code+0xC188** opens every sound converter once in SystemProcess and keeps one silent channel open. It takes the place of `TryRomBeep`, which beeps only on a Mac Plus or SE and returns 0 on every Power Mac; it still returns 0.
- **`__MakeSoundComponentChain`** no longer saves and restores the current resource file. With the converters loaded, nothing in between changes it. Measured on a trial disk: with the calls, 500 `ResourceContext.c` line 285 messages and 6 `ResourceShadow` messages in a run of 24 sounds; without them none.
- **Termination routine** of the fragment: `SndAppDead`, so that it runs whenever a program ends.
- **The mixer** (resource `nift` −16561): the first call makes the volume table for all 20 sounds; later calls return at once.
- **The calls of a program's routines (part 5, added 2026-12-23):** the seven `CallUniversalProc` calls at code+0x365C (`CloseCompletionCommon`), 0x7CC0 (`ProcessCmd`, `callBackCmd`), 0xB4B0 (`DoubleBufferComplete`) and 0xB684, 0xB6B0, 0xB7A8, 0xB7D4 (`NextDoubleBuffer`) go through one routine of 28 instructions. It saves all registers with the calling instance's `MixedMode` (`GetEmulatorRegisterMultiple`, mask −1: D0–D7, A0–A7 and the CCR, 17 longs), makes the call, restores them and returns the result. It takes the place of `SetStatusRegister` and its traceback table (code+0xC3A8..0xC418): not exported, not named by any import or resource, and nothing calls, branches to or points to it. The wrapper in `SoundCooperativeTaskWrapper` stays.

**Hashes.** After `sound_shared_output`: `SoundBundle` data fork `80a2b36b89a4914a5b36a615a8ccb89f67ab0356c61ebe6309a82d01472fde27`, resource fork `a30f3952072e1e3da9cf77e6fa9959f6bf840f2dc6e9b012e34343e722b12b5e`. The next operation, `sound_output_rate` (44.1 kHz, not part of this failure), changes both: on the finished disk the data fork is `c5819274118baaa017579dbb55f579106a5929d7a275bd8e7d733eb23c78e2e9` and the resource fork `36087f62b51736541227d67daae02817e54ecdac7c926178498d75a29c11d9ae`. No later operation of batches 14 + 15 changes `SoundBundle` (`STRONGLY SUPPORTED`: each operation checks the hash it expects; the library was not read from the final images). A disk with only one of the two forks changed is refused.

**A deviation from D11E4:** the sound output is open from the start of the Mac on. The chip is not kept running by it: the emulator's recording holds only the time in which something plays (`STRONGLY SUPPORTED`; the idle state was not measured directly).

**Host tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`): synthetic and real `SoundBundle`, refusals, a second run, every changed word, a changed word at the first and last call and in the replaced room refused, and the new routine run in the test's PowerPC interpreter (a fake callback changes all 17 registers and they come back; arguments, result and r2 pass).

## 4. Verification Matrix

Test programs: `vol` and `vol2` (two programs, one after the other, read and set the volume and play), `ova` and `ovb` (overlapping: B plays 12 s on after A has quit, closes, beeps, plays again), `ovq` (A quits with a sound queued), `ovc` (A crashes while it plays; its task exception `0x044d` is expected and passed on). Every run is a gate job; tag `b15h_<job>_<machine>`.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261223_041647_pm7500` | `pm7500` | batch 12 | both programs play, the first quits, the second crashes when it closes its sound (harness: "hung after B second 12") | **FAIL (reproduces)** |
| `20261223_050318_pm7500` | `pm7500` | batch 12 | first program quits with a sound queued: the second stops at once (harness: "hung after A quits") | **FAIL (reproduces)** |
| `20261223_050545_pm7500` | `pm7500` | batch 12 | first program crashes while it plays: the second stops when it closes its sound | **FAIL (reproduces)** |
| Final gate, job `snd-vol`: `20261223_184434_pm7500`, `20261223_184521_pmg3dt`, `20261223_184557_pm7100` | all current builds | candidates `f5bff485…`, `c9b4fb4c…`, `d76142f9…` | second program reads the volume (`00C000C0`), plays, closes, reads it again; no error, 0 nub events | **PASS** (3 of 3) |
| Final gate, job `snd-ov`: `20261223_184617_pm7500`, `20261223_184654_pmg3dt`, `20261223_190120_pm7100` | all current builds | the same | B plays on 12 s after A is disposed, closes, `SysBeep` returns, a new sound plays; no error, 0 nub events | **PASS** (3 of 3) |
| Final gate, job `snd-quit`: `20261223_184901_pm7500`, `20261223_185048_pm7100` | `pm7500`, `pm7100` | the same | A quits with a sound queued; B plays to second 12, closes, beeps, plays again; no `0x044d`; six event lines: `0x03e8` once, `0x0000` twice, and `0x0451` "CloseConnection failed" (twice, one of them repeated as a duplicate) | **PASS** (2 of 2) |
| Final gate, job `snd-quit`: `20261223_184937_pmg3dt` | `pmg3dt` | the same | B plays to second 12, then no new line for about 40 s of guest time; the script judged it `BAD`. Debugger snapshot: program `OvB`, pc `0x7AEC9394` | **HUNG ONCE (cause UNKNOWN)** |
| Repeats of `snd-quit` on `pmg3dt` (local runs `b15h_quit2_pmg3dt`, `b15h_quit3_pmg3dt`, `b15h_quit4_pmg3dt`, 20:39 to 20:40, at most three emulators) | `pmg3dt` | the same | all three: B plays to second 12, `SysBeep` returns, the tone follows, `END reached`, 6 events as above | **PASS** (3 of 3) |
| Final gate, job `snd-crash`: `20261223_185123_pm7500`, `20261223_185202_pmg3dt`, `20261223_185233_pm7100` | all current builds | the same | A crashes on purpose (task exception `0x044d`, unmapped memory 0x300, task `OvAA`, expected); B plays on, closes, beeps, plays again; plus two debug messages `0x0451` "CloseConnection failed" | **PASS** (3 of 3) |
| Final gate, job `fmt`: tags `b15h_fmt_pm7500`, `b15h_fmt_pmg3dt`, `b15h_fmt_pm7100` | all current builds | the same | 24 of 24 test sounds play: 8-bit at seven rates, 16-bit mono and stereo, MACE 3:1 and 6:1, IMA 4:1; 25 of 25 separators found. 20 lines are measured `ok`; 4 lines (`X16M_44_15K`, `CHORD4`, `SQUARE_C5`, `RATE_1_5`) are flagged `CHECK` by the plain measure, as at the hand judgement of 07:08, and the script compares that set | **PASS** (3 of 3) |
| Final gate, job `setinfo`: tags `b15h_setinfo_pm7500`, `b15h_setinfo_pmg3dt`, `b15h_setinfo_pm7100` | all current builds | the same | Get/Set of the default output's values reach the open output and are restored; an unknown selector gives −205; no task exception | **PASS** (3 of 3) |
| Final gate, jobs `rate` and `fmt44` (44.1 kHz; tags `b15h_fmt44_pm7500`, `b15h_fmt44_pmg3dt`; rate runs `20261223_181042_r44h_pm7500`, `20261223_182134_r44h_pmg3dt`, `20261223_192847_r44h_pm7100`) | all current builds (`fmt44` on the first two) | the same | `RESULT PASS` for the rate job on all three; output rates 22050 and 44100 seen on the first two, the 15 kHz tone at 15001 Hz | **PASS** (not part of F-62; it depends on the shared output) |
| Lemmings 1.5.2 on trial disks, 7500: `20261223_122257_A-01_02_copland_pm7500_slot2`, `20261223_122115_A-01_02_copland_pm7500_slot6`, `20261223_122349_A-01_02_copland_pm7500_slot4` | `pm7500` | a trial disk with part 5 (before `sound_output_rate`) | `lem: PASS` in all three; started and quit twice in each | **PASS** (3 of 3) |
| Final gate, job `cmp-A-01`: `20261223_175839_A-01_02_copland_pm7500_slot2`, `20261223_174959_A-01_02_copland_pmg3dt_slot6`, `20261223_175358_A-01_02_copland_pm7100_slot5` | all current builds | candidates | `lem: PASS` on all three (with ClarisWorks, HyperCard, MacDraw Pro, Disinfectant, TattleTech, ResEdit) | **PASS** (3 of 3) |
| Final gate, job `cmp-X-MDPC`, first run `20261223_174931_X-MDPC_copland_pm7500_slot5` and later runs on all three | all current builds | candidates | `mdpc: PASS` (see 2.7) | **PASS** |
| Final gate, CST (`20261223_180358_cst_pm7500_all`, `20261223_180110_cst_pmg3dt_all`, `20261223_180300_cst_pm7100_all`) and WS-R (`20261223_175815_cst_pm7500_only_1_2_3`, `20261223_175917_cst_pmg3dt_only_1_2_3`, `20261223_180016_cst_pm7100_only_1_2_3`) | all current builds | candidates | CST `VERDICT PASS` on all three; WS-R 126 of 126 on each | **PASS** |

- **About the final gate:** 134 jobs between 17:49 and 20:38; the script judged 129 `ok` and 5 `BAD`: `snd-quit` on `pmg3dt` (above), the three `f67` jobs and `bbz`. The last four were judged `PASS` by hand (a wrong file path in the gate script, and a harness message). The three disks did not change during the gate.
- **The one hang:** it came with six emulators running at once; the three repeats ran with at most three and passed. The session record calls it "not a Copland failure by rule 10". That is `HYPOTHESIS` (a slow host); one hang in four runs of the same job on this machine, and no cause was read. Treat it as an observation that is not explained.
- **Earlier runs not used:** the first batch-14 candidate passed the sound jobs on all three machines (`20261223_093742_pm7500` and the runs of that hour) and then failed Lemmings (section 2.6). Those disks had no part 5, so they are history, not evidence for the final disks.
- **Known and harmless:** when a program dies with an open sound, the Component Manager reports "CloseConnection failed" twice (`0x0451`, debug messages). The clean-up closes connections whose code has already been removed. Before the repair nothing was closed at all.
- **Not covered:** a program that plays at component level (`SoundComponentPlaySourceBuffer`) with its own 68K `moreRtn` or `completionRtn`. Those are called by the mixer, not through the seven calls. The Sound Manager's own blocks hold only PowerPC routines.
- **Not tested:** real hardware, sound recording (its calls are empty in D11E4), and any real program other than Lemmings 1.5.2 playing sound next to a second program.
- **Comparison with System 7.5.5:** not yet run.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-62; `CHANGELOG.md`; [documentation index](../README.md) (Failures table). The existing `CHANGELOG.md` line "Shared sound output" and the development-log entry carry no failure number yet.
- **Related:** [F-63](F-63_component-connection-list.md). Both repairs are needed: with only one of them the test with two programs still crashes. [FBB-8](FBB-8_lemmings-interrupt-mask.md) (the wrapper) and [FBB-11](FBB-11_macdraw-cancel-stack.md) (2.7).
- **Next failure:** [F-63](F-63_component-connection-list.md), the Component Manager's list.
