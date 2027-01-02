# Copland D11E4 Beta B4 — Power Mac 7500 Failure F-85 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F85-REPORT`  
**Date:** 2027-01-01  
**Target Platform:** seen on `pm7500` Power Mac 7500 (DingusPPC, PowerPC 601; nothing on real hardware). The code at fault is the same `KernelCore` on `pmg3dt` and `pm7100`, and the scratch reproducer crashed both  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4, batch 22 candidate disks: `pm7500` `d8eb9c92…`, `pmg3dt` `b875aeb4…`, `pm7100` `cdf5233a…`)  
**Status:** **FAILURE F-85 DISSECTED & REPAIRED ON THE BATCH 22 DISKS (`race`); TESTED IN THE QUICK ROUND OF 2027-01-01; NOT PROMOTED** — a rare fatal system error when two kernel paths take task stacks from the same free list; the repair has been proven only on a widened scratch reproducer, not on the rare event itself

---

## 1. Executive Summary

- **What was observed** (`VERIFIED`): the whole system stops with the non-task exception text `Unhandled non-task exception at 0xC0018594 … kUnmappedMemoryException (0x300, data access)` (carried in a `0x0451` message, Rule 14; the exception itself is a kernel fault, not a task exception). It happens a few seconds into a program launch or during boot, rarely. Four run folders that still exist on the reference host hold it (`20261202_212026`, `20261208_050511`, `20261222_094752`, `20261227_002709`, all `pm7500`); a fifth run (`20261202_205753`) is named in the records as a sighting, but its folder holds no `0xC0018594` line (`UNKNOWN`, 2.5).
- **Cause** (`VERIFIED`, in two forms): `GetStackFromFreeList` (`KernelCore` code `0xC0018560`, 120 bytes) reads the head of a free list of task stacks and then the head's own link word, with interrupts on. The reclamation daemon can run between the two reads, take that stack and return its pages; the second read (`0xC0018594`) then hits an unmapped page in the kernel. A second form (`VERIFIED` live, not single-stepped to the end): the daemon deletes two stacks, the stack daemon makes a new stack at the first one's address, and the interrupted reader's swap succeeds with a stale link and puts a deleted stack back on the list; the crash follows later as a storm of `ExceptionHandling: Reentered exception handling before safe`.
- **Repair:** `goldenpatch` operation `kernelcore_stack_pop_atomic` replaces the routine in its own 120 bytes. It clears the external-interrupt bit of the MSR, takes the head and counts the list down with reservations, and gives the caller's MSR back. The operation is in all three batch 22 candidate disks (`VERIFIED`, 3.3).
- **What the tests show:** on a scratch disk that widens the window on purpose, Apple's routine crashed at `0xC0018594` in every one of 19 runs (all three machines) and the repair passed every one of 49 runs (`VERIFIED`, 4.1). On the real batch 22 disks, the full Copland Stress Suite passed on all three machines, the ResEdit scenario A-01 passed nine of nine runs, and the quick round of 205 jobs and 12 repeats had no system death (`VERIFIED`, 4.2).
- **What they cannot show** (`VERIFIED` arithmetic, 4.3): the unrepaired system reached the fatal exception in roughly 4 to 5 of about 2,800 kept `pm7500` run folders of December. At that rate the round of 2027-01-01 had about an 85 % chance of showing nothing even without the repair. The round proves that the repaired routine does not disturb CST, launches or repeats; it does not prove that the rare crash is gone. That rests on the scratch reproducer and on the code.
- **Open:** the repair protects one processor (the emulated machines have one). Which of the two forms each old sighting was is `UNKNOWN`. Promotion into the golden disks is pending.

## 2. Diagnostic Investigation & Reverse Engineering Findings

Method: the text disassembly of `KernelCore` (code section base `0xC0002000` at run time; offsets below are code offsets unless "file" is written), a private DingusPPC build that logs every call of the routine with the MSR, and scratch disks made with a private patch script (never in a shipped image, Rule 15). Scratch records are local and not committed; the shipped facts are the patch, its tests and the run folders named in 4.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Result |
|---|---|
| The routine only runs where interrupts are already off, so the window cannot be open | `DISPROVEN`: in 6,000 recorded calls the C routine ran in supervisor mode with interrupts on 5,999 times (MSR `0xB030`) and off once (`0x3030`). The two assembler takers (exception entry `0xC0004898`, system call `0xC0005750`) ran with interrupts off every time. An older sample (run `20261221_114005`) shows a timer interrupt taken exactly at `0xC0018594` with MSR `0xB030`. |
| The "stack daemon" removes stacks | `DISPROVEN`: `StackDaemon` (`0xC0018A24`) only makes stacks. Stacks are removed by `PruneStacks` (`0xC00183FC`), called only from `ReclamationDaemon` (`0xC0019ABC`) every 5,000 ms. |
| The second fault in the 2026-12-02 and 12-27 runs (`0xC00143E0` in task `'CAcl'`; `0xC005CC4C` in `'srvr'`) is a separate bug | Not separate (`STRONGLY SUPPORTED`): it comes after the first exception in every run that has both and is taken as its result; it was not chased first. |
| Interrupts off makes the read itself fault | Not seen (`STRONGLY SUPPORTED`): in two complete instrumented boots (about 14,000 data faults each) none was taken inside `0xC0018560`..`0xC00185D7`. The kernel's quick data-fault path works without interrupts, and a stack on the list is resident by the code. Not proven. |

### 2.2 Who touches the lists (`VERIFIED`, read in the disassembly)

| Routine | Code address | Role |
|---|---|---|
| `GetStackFromFreeList` | `0xC0018560`, 120 bytes | the C taker; three call sites (`0xC00184C8` and `0xC0018508` in `PruneStacks`, `0xC0018798` in `GetKernelStack`) |
| `GetKernelStack` | `0xC001875C` | callers: Unblock, ExitSwiMode, ScheduleTermination (4 KB list), `CallAcceptanceFunction` `0xC0056F74` (12 KB list), InitializeMessageSystem |
| `PruneStacks` | `0xC00183FC` | while the free count exceeds the limit: take one, `DeleteStack` (`0xC0018000`), which releases the pages (`_scReleaseData`) |
| `StackDaemon` / `ReplenishStacks` | `0xC0018A24` / `0xC001821C` | make stacks up to max(8, limit − 4) |
| assembler takers | `0xC0004898`, `0xC0005750` (also `0xC0002064`, `0xC0004FEC`) | take from the same lists with `lwarx`/`stwcx.` on exception and system call entry, interrupts off |

The list is a head word and a count word. The swap and count helpers are compare-and-swap (`0xC00608D0`) and count-down (`0xC0061110`). The head and the count are updated separately, and the head carries no version tag.

### 2.3 Form 1: the stack vanishes between the two reads (`VERIFIED`)

`0xC001857C` reads the head; `0xC0018594` (`lwz r4,0(r6)`) reads the link word inside it. In the instrumented run `wc6`, 29 takes were interrupted between the two reads and had their stack deleted meanwhile. In 27 the page was still readable and the routine retried. Two faulted: head `0x6826FFC0` read at instruction count 2007490007, deleted at 2007545084, link read at 2007652556; and head `0x68287FC0` read at 2097322427, deleted at 2097406076, link read at 2097531403. Each ended with the exception text above (596 and 599 repeated fault records). The counts are the emulator's instruction counter, not processor cycles. The window is a few instructions wide and pruning runs every 5 s, and only when more stacks than the limit are free, which is why the event is rare.

### 2.4 Form 2: the stack comes back (`VERIFIED` live on Apple's routine, crash link `STRONGLY SUPPORTED`)

Fast-pruning disk, Apple's routine, no added delay, run `ch2L4` (local scratch record): a task read head `0x682F7FC0` (link `0x682FBFC0`) and was interrupted; the daemon deleted `0x682F7FC0` and then `0x682FBFC0`; the stack daemon made a new stack at `0x682F7FC0` with link `0x682F3FC0`; the task's swap then succeeded with the old link, so the deleted `0x682FBFC0` was on the list and `0x682F3FC0` was lost. After a later prune round `0x682FBFC0` was the head. Of 45,766 takes in that run, 3 were interrupted at this place. The order of the records links the broken list to the storm (exception entry needs a 12 KB stack from the same list); it was not single-stepped. Of eight such runs (no delay, fast pruning), four passed and four ended with verdict FAIL; the report of the runs calls all four deaths in the storm, of which only `ch2L4` and the picture of `ch2_1` were examined here (the others are `STRONGLY SUPPORTED`).

### 2.5 The old sightings (`VERIFIED` for four, `UNKNOWN` for the fifth)

| Run folder | Scenario | Verdict | Exception text in `result.json` |
|---|---|---|---|
| `20261202_205753` | comparison A-01, `pm7500` | `DEBUG_ASSERT_HALT` | none at `0xC0018594` (named in the records as a sighting; `UNKNOWN`) |
| `20261202_212026` | same session | `FATAL_EXCEPTION` | `0xC0018594` task `'MACS'` (2×), then `0xC00143E0` `'CAcl'` (4×) |
| `20261208_050511` | comparison A-09 | `DEBUG_ASSERT_HALT` | `0xC0018594` task `'strt'` (2×) |
| `20261222_094752` | `odx68` | `FATAL_EXCEPTION` | `0xC0018594` task `'MACS'` (4×) |
| `20261227_002709` | comparison A-01, ResEdit 2.1.3 second launch, batch 21 gate | `FATAL_EXCEPTION` | `0xC0018594` task `'CpSH'` (4×), then `0xC005CC4C` `'srvr'` (4×) |

`KernelCore` is identical in batches 20 and 21. All five are `pm7500`. Which of the two forms each one was is `UNKNOWN`: those logs do not hold the later records. Repeats of the 12-27 scenario on 2026-12-27 (batch 21 ten runs, batch 20 five runs) all passed, 0 of 15.

### 2.6 Ways to repair

| Way | Verdict |
|---|---|
| Take the stack with interrupts off, in the routine's own 120 bytes | Chosen: closes both forms, the smallest change, the same as the kernel's other takers |
| Delay the unmap by one prune cycle (second list) | Not built: needs a new list head and daemon changes; leaves the reuse form |
| Hazard counter held by readers | Not built: leaves the reuse form; needs helpers on every exit |
| Catch the data fault and restart the loop | Rejected: hides every future fault at that address |
| A lock around both routines | Not chosen: whether every caller may sleep was not confirmed (`UNKNOWN`) |

## 3. Code, Shim, or Patch Changes

### 3.1 The operation

`tools/host/goldenpatch/stage4b.c`, operation `kernelcore_stack_pop_atomic` (after `kernelcore_msg_timer_cancel`), with readable source in `tools/host/goldenpatch/patch_source/kernelcore_stack_pop_atomic.S` (checked byte for byte against the array `kc_pop_new`). Site: code `+0x16560`, 30 words (120 bytes, same size, no catalog change). Input: `KernelCore` data fork after `kernelcore_msg_timer_cancel`, SHA-256 `59ceddaf…`; output `a5972751…`; the first old word (`mflr r0`, `0x7C0802A6`) and the last (`blr`) are checked too.

| Words | Instruction | Meaning |
|---|---|---|
| 1–4 | `mfmsr r5; rlwinm r6,r5,0,17,15; mtmsr r6; isync` | external interrupts off, caller's MSR in `r5` |
| 5–10 | `lwarx r4,0,r3; cmplwi r4,0; beq; lwz r7,0(r4); stwcx. r7,0,r3; bne` | take the head with its link, retry on a lost reservation |
| 11–15 | `addi r8,r3,4; lwarx; addi −1; stwcx.; bne` | count the list down |
| 16–18 | `mtmsr r5; mr r3,r4; blr` | give the MSR back, return the stack (0 = empty) |
| 19–30 | 12 × `nop` | rest of the old routine, never reached |

Only `r3`–`r8` and CR are used; no frame, no call. A caller that already runs with interrupts off keeps that state. The result is a deviation from D11E4 and is recorded as such. **Zero** other binary changes belong to this failure.

### 3.2 Host tests

Eight host tests (`kcp_*`, in `tests/unit/test_goldenpatch_rsrc_guard.c`, with the real-file case in `tests/unit/test_goldenpatch_moved_file.c`): refusals (wrong input, first word, last word, result), the exact result, an interpreter that runs the patched words while another task takes, reuses or pushes at **every** instruction for every list length, a negative control (without "interrupts off" the same test finds the unmapped read at exactly three points), the lost reservation of the count (fails without its retry), and the real file (only the 120 bytes change). `VERIFIED` by the records of the merge check (1,089 tests, 0 failed; gcc 13 887 of 887); not re-run for this report.

### 3.3 In the batch 22 disks (`VERIFIED`)

The `goldenpatch` logs of the merge list the operation (`OP 92` for `pm7500`, `OP 105` for `pmg3dt`). For this report the first 20 bytes of the new routine (`7CA000A6 54A6045E 7CC00124 4C00012C 7C801828`) were searched in the six images the quick round used: found at image byte offset `15306448` in `pm7500.img`, `gossamer.img`, `pm7100.img` and the three `programs_*.img` test disks. The `pm7100` disk is built by the builder script from the `pm7500` candidate, so its presence is consistent.

## 4. Verification Matrix

### 4.1 The widened reproducer (scratch disks, `VERIFIED` from the run records, 2026-12-31)

"Wide" = Apple's routine plus a delay loop between the two reads; "churn2" = pruning every 20 ms and a limit of minimum + 1 (Apple: 5,000 ms, + 8); one run = boot to the desktop plus CST-04 (task storm). Scratch disks only, never shipped.

| Disk | Machine | Runs | Result |
|---|---|---|---|
| Apple's routine + delay 20,000, first churn setting (runs died before the invalid point, see below) | `pm7500` | 6 | 6 × exception at `0xC0018594` |
| Apple's routine + delay 20,000, churn2 | `pm7500` | 6 | 6 × exception at `0xC0018594` |
| same | `pmg3dt` / `pm7100` | 2 / 2 | all crash at `0xC0018594` |
| Apple's routine + delay 2,000, churn2 | three machines | 1 each | all crash at `0xC0018594` |
| Apple's routine, no delay, churn2 | `pm7500` | 8 | 4 pass, 4 FAIL (storm form, 2.4) |
| repair + delay 20,000, churn2 | `pm7500` | 32 | 32 pass (runs `wf20k1`–`30`, `wf20kL`, `wf20kR`) |
| same | `pmg3dt` / `pm7100` | 3 / 3 | all pass |
| repair + delay 2,000, churn2 | three machines | 1 each | all pass |
| repair, no delay, churn2 | `pm7500` | 8 | 8 pass |
| moved-branch disk of the merge, normal pruning | `pm7500` | 1 | pass (`moved7500`) |

Pruning was really active with the repair: run `wf20kR` deleted 13,611 stacks in one boot (4,874 of 4 KB, 8,737 of 12 KB). CST-04 on normal disks, repaired against unchanged: `pm7500` 1,623 / 1,628 / 1,630 ms against 1,611 / 1,644 ms; `pmg3dt` 1,645 against 1,648 ms; `pm7100` 1,616 against 1,613 ms (no slowdown). The first churn setting without the matching fill is **not** a valid test (the stack daemon wakes itself for ever with or without the repair); three early crash runs that ended before that point remain valid. An early run that stopped without a verdict is counted nowhere.

### 4.2 The batch 22 disks, quick round of 2027-01-01 (`VERIFIED`)

All runs are from the tree at commit `6587f5e2`, clean, 128 MB of RAM, DingusPPC SHA-256 `4bc1c250…`. The disks are the candidates in 3.3.

| Run ID | Machine | Image | Log signature | Screenshot evidence | Verdict |
|---|---|---|---|---|---|
| `20270101_213024_cst_pm7500_all` | `pm7500` | `d8eb9c92…` | CST-01..15 all PASS, 69 task halts reported, 0 unexpected | run folder | **PASS** |
| `20270101_212817_cst_pmg3dt_all` | `pmg3dt` | `b875aeb4…` | CST-01..15 all PASS, 71 halts, 0 unexpected | run folder | **PASS** |
| `20270101_213658_cst_pm7100_all` | `pm7100` | `cdf5233a…` | CST-03..15 PASS, CST-01 and 02 not applicable (no Open Firmware in that ROM), 72 halts, 0 unexpected | run folder | **PASS** |
| `20270101_184211_A-01_02_copland_pm7500_slot6`, `_185245_…_slot4`, `_190118_…_slot1` | `pm7500` | test disk `5bbd0ed8…` | ResEdit 2.1.3 launched twice per run (six launches), closed with Command-Q, picture check passes | pictures differ 106,612–119,888 pixels below the menu bar between launch and close | **PASS** ×3 |
| `20270101_185232_A-01_02_copland_pmg3dt_slot1`, `_185401_…_slot6`, `_190210_…_slot6` | `pmg3dt` | test disk `0e1cf43c…` | same | same check | **PASS** ×3 |
| `20270101_184340_A-01_02_copland_pm7100_slot3`, `_184027_…_slot5`, `_185924_…_slot5` | `pm7100` | test disk `0bd28ded…` | same | same check | **PASS** ×3 |

- **Nine of nine** ResEdit A-01 runs passed (18 launches), including the second-launch step on which the 2026-12-27 crash happened. In three `pm7500` runs the debugger reported one assert (`!EmptyRgn(rgnToUpdate)`, `WindowEvents.c` line 976) at the first launch; it is a notification, not a system stop, and not part of this failure (its cause is `UNKNOWN`).
- **Round:** the quick round listed 205 jobs, all ended, 12 were repeated. Verdict of the round: **FAIL** for reasons unrelated to this failure (four jobs failed twice: `f83c` on `pm7500` and `pm7100`, `f54-restart` on `pm7100`, `usbprn` on `pmg3dt`; two known limits, `boot32` on the G3 and `d16` on the 7100). The round's own line reads "0 with a system death in the main pass, 0 system deaths in repeats". A separate search of 322 run folders of 2027-01-01 for `Unhandled non-task`, `0xC0018594` and `Reentered exception handling` found nothing.
- The CST logs of 2027-01-01 state the source image hash of each machine (`d8eb9c92…`, `b875aeb4…`, `cdf5233a…`); the run folders hold a copy.

### 4.3 What these runs can and cannot prove (`VERIFIED` arithmetic, `HYPOTHESIS` where marked)

- **Before the repair:** 4 confirmed and 5 recorded sightings, all on `pm7500`, since 2026-12-02. Kept run folders of 2026-12-02 to 12-30: 2,793 `pm7500` stress-environment folders (1,056 `pm7500` comparison folders, 368 of them A-01). Folders are not boots and old ones are packed or removed, so this is a rough rate, about 1 in 560 (5 of 2,793) or 1 in 700 (4 of 2,793) per run folder; per A-01 folder about 3 in 368. Repeats of the 12-27 scenario on 2026-12-27: 0 of 15.
- **The round:** about 88 jobs ran on `pm7500` (85 listed plus three repeats; a job is not always one boot). The other two machines have not shown the fault in any kept record. At 1 in 560, the expected number of sightings without any repair is about 0.16, so **zero sightings had about an 85 % chance anyway**; for the nine ResEdit runs the chance was above 95 %. Zero in 217 runs of all machines (68 %) shows nothing either. The round is evidence that the repair did not break CST, programs, Restart or Shut Down (`VERIFIED`); it is **not** evidence that the rare crash is gone.
- **What does carry the claim:** the code reading (2.2, 2.3), the scratch reproducer that crashes 19 of 19 without the repair (with the delay) and passes 49 of 49 with it (4.1), the interpreter test that finds the unmapped read at exactly three points without "interrupts off" and none with it (3.2), and the recorded 13,611 prunes in one repaired boot. A clean observed rate can only be shown by many normal-disk boots; none has been run. `HYPOTHESIS`: a few hundred further A-01 runs on the promoted disks would be needed for a visible drop.
- **Not covered:** a multiprocessor machine (none is emulated), real hardware, and the reuse form on the shipped routine beyond the scratch runs.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line (January 2027) and index link added with this report. The status changes at promotion: the batch 22 golden hashes (`d8eb9c92…`, `b875aeb4…`, `cdf5233a…`) become the promoted disks and the words "not promoted" here and in the ledger row are replaced then. Chronology and current-status change with the promotion, not now.
- Next: a run of many normal-disk A-01 launches on the promoted `pm7500` (the only machine that has shown the event) to watch the rate; a trace of which form (2.3 or 2.4) each future sighting is. A multiprocessor model in a later stage would need the repair revisited (4.3).
