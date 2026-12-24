# Copland D11E4 Beta B4 "Appalachia" — All-Machine KernelCore Failure F-71 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F71-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds share one KernelCore: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`). Reproduced live on `pm7500` (DingusPPC, Open Firmware 1.0.5, PowerPC 601) and, for the ordinary-program case, on `pmg3dt` and `pm7100`; the repair was run live on all three (section 4.2, one run per case). The code is the same file on all three (section 2.7).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Fragment `System Libraries:KernelCore`, SHA-256 `c254b84dc28ff712db4a90c0d926416f28c3cb0877a8b7897b799fce5694b6a0` (431,232 bytes): the pristine D11E4 file `8181a099…` plus the one-instruction F-29 patch `kernelcore_evnt_max`. The probe disks of rounds 3 to 8 were built on the old `pm7500` golden `f5bff485…0d221` (before batch 16); the batch 16 goldens (`dbe81e10…` `pm7500`, `4a6fc618…` `pmg3dt`, `1c8acde4…` `pm7100`) carry the same KernelCore.  
**Status:** **FAILURE F-71 DISSECTED & CLEARED LIVE; PROMOTED 2026-12-24 18:06 (B4 batch 18) (`VERIFIED` code reading, 28 live runs on 2026-12-24, one run per case, and six gate runs on the promoted images; the repair is a goldenpatch operation, host-tested and run in the emulator on `pm7500`, `pmg3dt` and `pm7100`)**  

**Failure-series note:** numbered F-71 by the owner, 2026-12-24.

Evidence classes (AGENTS.md rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. `0x0451` text lines (PrintfMsg, DebugStr, DebugAssert) are kept apart from `0x044d` task exceptions (rule 14); `0x044c` is TaskCreated and not a fault. Probe programs, logs, run folders and test disks are **not in git** (section 6); run IDs are the names of the run folders.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`, `pm7500`).** A kernel process is deleted with `DeleteKernelProcess` while one of its tasks waits in `ReceiveMessageSync` with a finite time limit; afterwards new tasks are created. Within a fraction of a second (run 8a) to about ten seconds (run 8f) of host time the kernel takes a data-access exception (`ppc_vector 0x0300`) in its own timer interrupt path, reported as a `0x044d` TaskHalted. Two fault shapes occur, both reading the same dead object: `UnblockTaskWithResult(NULL, 0)` at PC `0xC001B0C4` (reads address `0xC`), and `lm_d_prepend` at PC `0xC001D29C` (stores to address `4`) called from `InsertIntoTimerQueue`. Without new tasks the only visible effect is a non-fatal `0x0451` DebugAssert `MessageReceiveTimerExpired:  Bad BlockQueueElementPtr!` at the original due time (run 6E).
- **Cause (`VERIFIED` by disassembly; the live reads support each link except one, section 2.5).** `ScheduleTermination` ends a blocked task by calling the termination handler of the queue the task sleeps on, then `UnblockTaskWithResult(S, -2417)`. The two handlers for message waits, `TerminationHandlerForMsgReceiveQueue` (`0xC0059564`) and `TerminationHandlerForMsgSendQueue` (`0xC00591E4`), never cancel the task's sync-timer element; neither does `DestroyTask` (`0xC001A6EC`). The element is embedded in the task block (task + 596) and stays linked in the kernel timer queue after the block is freed. When the block is reused its element reads all zero while its neighbours still point to it; the kernel then dispatches it as "type 0, task NULL" or walks into it while inserting. Who zeroes the element is **not** established beyond the live reads (section 2.5).
- **Repair (verified live, one run per case).** The goldenpatch operation `kernelcore_msg_timer_cancel` makes both handlers call a 7-word stub in zero padding that does what `TerminateQueueBlocked` already does: `if (H[12]) CancelSyncTimer(T, flag)`. Same-size repair, 36 bytes differ (section 3). With it, 18 live runs on the three machines all ran to the end: no kernel fault, no `Bad BlockQueueElementPtr!`, no unplanned `0x044d` (section 4.2). The same programs on the unrepaired kernel faulted in 7 of 10 runs; the three that did not are the crash case with a 30 s helper, whose timer expired before the observer started (section 4.2.3).
- **Reach in normal use: shown for a program that quits; probably rare in the system's own code.** A program whose helper task waits in a 30 s `ReceiveMessageSync` and which then quits with `ExitToShell` faults the unrepaired kernel on all three machines, without any task being created afterwards (`VERIFIED`, `P2q`, section 4.2). The crash case (an illegal instruction ends the program) reaches the same stale element when the helper's limit is long enough to expire while other work runs (`pm7500`, `P2c60`, `STRONGLY SUPPORTED`); with a 30 s limit it did not fault in any of three runs. The system's own code passes `kDurationForever` at 259 of 293 message call sites; 3 are finite constants; 31 are computed (UNKNOWN) (section 2.8).
- **Fixed in the promoted images (B4 batch 18, 18:06).** The operation is in the golden pins; the batch gate ran `R8k` and `P2q` on the promoted images of all three machines (section 4.2.5). Clean controls ran on the repaired image only (`R9kf`, `R9kfS` with no timer, `R8kc` with a cooperative stop: all passed); the unrepaired kernel was not run with them.

### 1.1 System, environment and symptoms

| item | value |
|---|---|
| Machine / emulator | `pm7500` (rounds 3 to 9), `pmg3dt` and `pm7100` (round 9 only), DingusPPC, 3072 MB cap per slot (`emu_slot.sh` line of each log) |
| Kernel | KernelCore `c254b84d…b6a0`, code section at file offset `0x1370`, runtime base `0xC0002000` |
| Probe | a "kprobe" test program and its host runner (not published) |
| Fault class | `0x044d`, vector `0x0300`, in interrupt context (`IntervalHandler` ← `RunSIH`), whole-system effect (the machine halts at that task) |
| Silent class | `0x0451` `MessageReceiveTimerExpired:  Bad BlockQueueElementPtr!`, execution continues (run 6E) |
| Worse class | **HYPOTHESIS** (code reading only): a new owner of the freed block that arms its own sync timer inserts an element that is still linked, so the queue holds it twice. The faults seen are the milder half of this. |

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Candidates closed and hypotheses disproven (`DISPROVEN` unless noted)

| Idea | Test | Result |
|---|---|---|
| The blocked sender of step 14 is needed | run 8a (R8k) has no sender and faults | `DISPROVEN` as necessary |
| The Server Manager (lookup storm, its timers) is needed | run 8a (kernel-only recipe, no Server Manager) faults | `DISPROVEN` |
| The fault is the expiry of the stale timer | the faults came 0.03 s (8a), 2.1 s (8b), 9.7 s (8f) of host time after the delete, the receive limits were 30 s and 60 s guest | `DISPROVEN`: the fault happens when the zeroed element is reached, not when it is due (2.4) |
| Round 3's fault was the client's own `LookupServer` timer arming | 8a's registers equal round 3's; the element being inserted, `0xC403FAD0`, is the kernel's static time-slice timer (2.3) | `DISPROVEN` (corrects `DECODE_044d.md`) |
| (S) the Server Manager's `LookupServer` waiter timer is the crash (round 5) | disks R8s / R8c, runs 8d / 8e | **NOT REPRODUCED**, closed (2.9). Not disproven in general. |
| A task deleted while blocked WITHOUT a timeout is harmful | not tested; by the code no timer element exists (`Sleep` with `0x7FFFFFFF`, 2.4) | R9kf and R9kfS on the repaired image: no fault (4.2); not run on the unrepaired kernel |

### 2.2 Runs: faulting and non-faulting (g = guest ms stamp of the log, t = runner host seconds)

All on `pm7500`, probe disks on the old golden `f5bff485…`. Label map: 8a = R8k, 8b = R8kS, 8c = R8kc, 8d = R8s, 8e = R8c, 8f = R7e re-run.

| run (disk) | recipe | delete | new tasks | fault | path | element |
|---|---|---|---|---|---|---|
| kprobe3 (round 3) | step 14, many tasks, step 18 | step 14 | many | `0x044d`, `lm_d_prepend` PC `0xC001D29C` (same registers as 8a; frames not captured, so the path is `STRONGLY SUPPORTED`) | `InsertIntoTimerQueue` | `0xC42332F4` |
| kprobe4 (round 4) | step 14 … step 23, soak | step 14 | many | `0x044d`, `UnblockTaskWithResult(NULL)` PC `0xC001B0C4` | `ProcessTimer` type 0 | `0xC42332F4` |
| kprobe7e (R7e) | steps 0, 14, 35 (storm, `kDurationForever`), 37, 29 | g=3466 (t 89.36) | storm `klk0..5` g=3624 (t 90.0) | t 93.48, 4.1 host s after the delete | `ProcessTimer` type 0, PC `0xC001B0C4` | `0xC4232E94` |
| **kprobe8a (R8k)** | step 38 mode 2: kernel process, 1 server task `ReceiveMessageSync(…, 30000 ms)`, 1 echo, delete, 6 new tasks `knt0..5` | g=3491..3528 (t 89.51–89.54) | g=3541 (t 89.57) | **t 89.60, 0.03 host s after the creation line**; no later g stamp | `ProcessTimer` (case 7, time slice) → `InsertIntoTimerQueue` → `lm_d_prepend`, PC `0xC001D29C`, LR `0xC001D264` | `0xC4232E94` |
| **kprobe8b (R8kS)** | step 14 itself (60 s receive + blocked sender with an 8 s send limit), then 6 new tasks | `DeleteKernelProcess(server kproc)=0(noErr) in 31 ms` g=3534 (t 89.62) | g=3557 (t 89.70) | t 91.78, 2.1 host s later | `ProcessTimer` type 0, PC `0xC001B0C4`, LR `0xC000FC1C` | `0xC4232E94` |
| **kprobe8f (R7e again)** | disk R7e unchanged | g=3495 (t 89.3) | storm g=3639 (t 89.95) | t 99.01, 9.7 host s after the delete | `ProcessTimer` type 0, PC `0xC001B0C4` | `0xC4232E94` |
| kprobe6E | step 14, soak 70 s, **no probe-created tasks** | step 14 (g≈3499) | none | **no fault**; `OTHER 0x0451 'MessageReceiveTimerExpired:  Bad BlockQueueElementPtr!'`, listed twice and identical (the debugger link delivers every line twice, as the run list notes for the KPROBE lines, so probably one assert) | the stale type-2 element fires at its due time | exists (the assert proves a type-2 dispatch) |
| kprobe8c (R8kc) | as 8a but with a cooperative `KT_STOP` message first | **no delete happens**: `DeleteKernelProcess=-2419(kernelIDErr)` | 6 + 6 new tasks | no fault | none | none |
| kprobe8d / 8e | Server Manager pairs (S) and control | none | — | no fault | — | — |
| rounds 5, 6 A B C D F, R7a–d | step 14 OFF | — | — | no kernel fault | — | — |

**What run 8c shows, and what it does not.** The log lines, quoted from the log of run 8c:

```
057 KPROBE: [g=3580] k_min: cooperative KT_STOP=0(noErr) at g=3580 (the server returns by itself)
061 KPROBE: [g=3592] k_min: DeleteKernelProcess=-2419(kernelIDErr), returned at g=3592
393 KPROBE: [g=85011] k_min: heartbeat END: survived 80 s, no fault
SUMMARY kprobe lines=449 finished=True task-exceptions(0x044d)=0 task-created(0x044c)=0 waited=37.1s
```

After the stop message the server returned by itself and its process was already gone, so `DeleteKernelProcess` returned `kernelIDErr` and **terminated nothing**. Run 8c therefore shows that the *cooperative path* (the message arrival cancels the timer through `SignalSync` → `CancelSyncTimer`, section 2.4) leaves no stale element and that new tasks and an 80 s heartbeat past the original due time (g≈33180) are clean. It is **not** a clean control for "the delete of a process whose task is stopped some other way", and not for "no fault when nothing is blocked at the delete". What fills the gap: run 6E (delete with the task blocked, no new tasks: only the assert) plus the code reading (2.4). The missing clean control is the planned disk pair **R9kf / R9kfS** (forever waits, then delete and new tasks): **NOT RUN** (4.2).

The difference that separates the faulting runs from the others: a task blocked in a **finite** message wait is terminated by `DeleteKernelProcess` **and** new tasks are created afterwards. `VERIFIED` as an association over four faulting runs (8a, 8b, 8f, and round 7e) and run 6E (the first without the second); 8c does not test the first. The mechanism in 2.4–2.5 explains it.

### 2.3 Decode of the `0x044d` records (`VERIFIED`: `raw_hex` and `halt_context` of `kprobe_lines.json`; layout in `DECODE_044d.md` §1)

| field | 8a (R8k) | 8b (R8kS) | 8f (R7e again) |
|---|---|---|---|
| seq | 69 | 75 | 139 |
| nub exc type / vector | `0x0400` / `0x0300` | `0x0010` / `0x0300` | `0x0010` / `0x0300` |
| elapsed (unit UNKNOWN) | 1 | 71432 | 310351 |
| PC | **`0xC001D29C`** `lm_d_prepend`+0x50 | **`0xC001B0C4`** `UnblockTaskWithResult`+0x18 | `0xC001B0C4` |
| LR | `0xC001D264` | `0xC000FC1C` (`ProcessTimer`, return of `bl UnblockTaskWithResult` in the type-0 case) | `0xC000FC1C` |
| CR / CTR | `0x55000093` / `0xC0262CC8` | `0x93000095` / `0xC0262CFC` | `0x93000095` / `0xC0262CFC` |
| r1 / r2 | `0xC4990F98` / `0xC4030E90` | `0xC4990FD8` / `0xC4030E90` | `0xC4990FD8` / `0xC4030E90` |
| object registers | r4=r6=r9=r12=`0xC403FAD0` (element being inserted); r5=r7=r10=`0xC4232E94` (cursor = stale element); **r11=0**; r3=`0xB030` | r3=r4=0 (`UnblockTaskWithResult(NULL,0)`); r5=r9=r10=`0xC4232E94`; r6=0 (type); r7=`0xC40373C0` (jump table); r8=`0xC000FC0C` (case 0); r11=`0xC4168094`; r12=`0xC402F3D0` | same; r11=`0xC44DCEB0` |
| faulting address (derived) | **4** (`stw` through `0(r11)+4`, r11=0) | **0xC** (`lwz r4,12(r3)`, r3=0) | `0xC` |
| frames (nub symbol lookup) | `lm_d_prepend` ← `InsertIntoTimerQueue` (ret `0xC0010148`) ← `ProcessTimer` (ret `0xC000FE58`) ← `IntervalHandler` (`0xC000FF74`) ← `RunSIH` (`0xC0014030`) | `UnblockTaskWithResult` ← `ProcessTimer` ← `IntervalHandler` ← `RunSIH` | same |

Facts derived from them:
- **Element `0xC4232E94` = task block `0xC4232C40` + 596** (arithmetic `VERIFIED`; 596 = 548 + 8 + 40: the sync-timer element embedded in the task block, 2.4). The runner's `halt_context.reads` hold it in all three runs: **0x80 bytes at `0xC4232E94` read all zero** except the last word `0xC4232C40` at +0x7C (= the block's own address; the field is not analysed, `HYPOTHESIS` that it is the block's self pointer).
- **The block start**: 8a reads `000020796b6e7430 c4452530 c44ba9c0 …`, the second word is `knt0` (the first of the six new tasks); 8f reads `0000207a 6b6c6b30 …`, the second word is `klk0` (the first storm lookup task). So the block of the killed server task was **reused by the first new task** in the same run (`VERIFIED`). In 8b the block start reads `0002c2d6 00000029 00000032 ffffffff …`, not a task header: what reused it is **UNKNOWN**; the element still reads zero.
- **`0xC403FAD0` is the kernel's static time-slice timer element**: `StartTimeSlicing` (`0xC0011484`) fills it through TOC slot −1324, type byte 7 at +8 (`VERIFIED` by reading the code and the data section). `ProcessTimer` case 7 re-arms it with `InsertIntoTimerQueue` after every slice.
- Queue head (global through TOC slot −1344 = `0xC4030950`): 8a `next=0xC44D7130 prev=0xC44DCF30`; 8b `next=0xC4168094 prev=0xC44DCF30`; 8f `next=0xC44DCEB0 prev=0xC44DCF30`. The tail `0xC44DCF30` is the same far-future element in rounds 5 to 8 (identity UNKNOWN).

### 2.4 The mechanism in KernelCore (`VERIFIED` by disassembly)

Method: `powerpc64-linux-gnu-objdump -D -b binary -m powerpc:common -EB --adjust-vma=0xC0002000` over the code section; function names from the traceback tables; import names resolved from the loader relocations (TOC slot → imported symbol). No Ghidra.

**Re-read for this report** (disassembly of the code section and the loader relocations): `DestroyTask`, `CreateTaskInternal` (task-block allocation, the `BlockZeroUncached` sites), `ScheduleTermination`, both termination handlers' frames, `CancelTaskTimerForTermination`, the call-site scans, the repair bytes and stub, the exception-vector copier. **Carried from the analysis of the same day and not re-disassembled for it:** the descriptor table, the `_scDeleteKernelProcess` / `TerminateATaskSync` chain, `Sleep` / `SetSyncTimer` internals, `StartTimeSlicing`, the jump-table types.

**Objects.**
- Task block `T`, 1064 bytes, allocated by `CreateTaskInternal` (`0xC0019C04`) with `PoolAllocateKernel(1064, 1)` at `0xC0019E98`; its own address is stored at `T+516`, and `DestroyTask` frees that word with `PoolDeallocateKernel` at `0xC001AA54`.
- Blocking record `S` (the "BlockQueueElement") at `T+556` (user level) or `T+708` (task at SWI level, `T[546] != 0`). Sleep header `H = S+24`: `H[4]` = receive/send control block, **`H[12]` = armed byte** (1 when a timer was set). Timer element `E = S+40` = `T+596` (or `T+748`): `E[8]` type, `E[11]` queued flag, `E[20..27]` expiry, `E[28]` = `S`.
- Timer types (`E[8]`, `ProcessTimer` jump table at data `0xC40373C0`): 0 plain timed sleep → `UnblockTaskWithResult(E[28], 0)`; 1 queue/event-flag timeout; **2 message receive → `MessageReceiveTimerExpired`**; **3 message send → `MessageSendTimerExpired`**; 4 semaphore; 5 user `SetTimer`; 6 SIH timer; 7 time slice.
- `Sleep(queue, timeout, type)`: timeout 0 → −2401; `0x7FFFFFFF` (`kDurationForever`) → `H[12]=0` and **no timer element is armed**; otherwise `H[12]=1`, block, `SetSyncTimer`.

**All ten block-queue descriptors** (data-section scan; the handler is the TVect at `desc[4]`):

| tag | handler | cancels the sync timer? |
|---|---|---|
| `'EFLG'` | `RemoveForTermination` | yes (`bl CancelSyncTimer` at `0xC000CBE8`) |
| `'QBLK'` | `TerminateQueueBlocked` | yes (`0xC0011E54`, guarded by `H[12]`) |
| `'DLYQ'` | `CancelTaskTimerForTermination` (`0xC0011110`) | yes: removes the element unconditionally and clears `E[11]` |
| `'MSRD'` / `'MSWR'` | `Semaphore_Reader_Terminated` / `_Writer_Terminated` | yes, through `SignalSync` (`0xC0013C7C` → `CancelSyncTimer`) |
| `'HELD'`, `'OTRM'`, `'CTRM'` | `TerminateHeldBlocked`, `DeleteKernelProcessTaskQueueHandler`, `DeleteCurrentKernelProcessQueueHandler` | no timer exists in these waits (`STRONGLY SUPPORTED`; `HELD` not analysed in depth) |
| **`'MRCV'`** | **`TerminationHandlerForMsgReceiveQueue` (`0xC0059564`)** | **NO** |
| **`'MSND'`** | **`TerminationHandlerForMsgSendQueue` (`0xC00591E4`)** | **NO** |

**`CancelTaskTimerForTermination` and "no call site".** A scan of every `bl`/`b` in the code section finds **no direct call** to `0xC0011110`. That holds only for direct calls: the function is the `'DLYQ'` termination handler and is reached **through the function pointer** in that queue's descriptor, called from `ScheduleTermination`; for the elements of other tasks it is therefore reached transitively from `ScheduleTermination`. By contrast `CancelSyncTimer` (`0xC0010318`) has eight direct call sites (`0xC000CBE8`, `0xC000CF7C`, `0xC000D8D4`, `0xC0011900`, `0xC0011E54`, `0xC001211C`, `0xC0012A6C`, `0xC0013CDC`); none lies in `ScheduleTermination`, `TerminateATaskSync`, `DestroyTask` or the two message handlers (`VERIFIED` by the same scan).

**The termination path** (each step `VERIFIED`):
1. `DeleteKernelProcess` (syscall 13) → `_scDeleteKernelProcess` (`0xC000EFC8`). For a process other than the caller's: loop { `GetRootTaskIDSync`; `_scTerminateTask(tid, option 3, …)`; `WaitForTaskTerminationSync` } while it has tasks, then `CleanupKernelProcess`.
2. `_scTerminateTask` (`0xC001AFE0`) → `TerminateTaskSync` (`0xC001AF3C`) → `TerminateATaskSync` (`0xC001ADA4`) → **`ScheduleTermination` (`0xC00144A0`)**.
3. `ScheduleTermination`: `fn = S[8][12][4]` (queue → descriptor → handler TVect); if `fn != 0` it calls `fn(S)` through the pointer glue at `0xC00613B0` (call at `0xC0014564`); **if the result is non-zero it calls `UnblockTaskWithResult(S, -2417)`** (`li r4,-2417` at `0xC0014578`, call at `0xC001457C`). Nothing in it cancels `E`.
4. `TerminationHandlerForMsgReceiveQueue(S)`: rebuilds `T`, checks `S` against `T+708 / T+556` (assert text otherwise), `H = S+24`, `rcv = H[4]`; if `rcv[44]` bit 0 (the "receive armed" bit) is set it clears it with `BitAndAtomicAligned(-2, …)` and returns 1, else 0. It never reads `H[12]` and never calls `CancelSyncTimer`. The send handler has the same shape (it clears its own flag bit with `BitAndAtomicAligned`). Both keep `T` at `56(r1)`, the flag byte at `60(r1)` and `H` at `68(r1)` (stores at `0xC005957C`/`0xC005959C`/`0xC005960C` and `0xC00591FC`/`0xC005921C`/`0xC005928C`).
5. The woken task finishes; **`DestroyTask` (`0xC001A6EC`, code offset `0x186EC`)** removes it from its queues (`qm_remove` of `T+444`), releases the stack (`ReleaseKernelStack`), the process semaphore and the ID (`DeleteID`), and frees the block with `PoolDeallocateKernel(T[516])` at `0xC001AA54`. It contains no timer cancel.

**The cooperative path that works** (`VERIFIED` code; run 8c shows it live): a message arrival runs `MessageSignalReceiver` (`0xC005C564`): `if rcv[44]&1 { SignalSync(S, result) … }`; `SignalSync`: `CheckSyncTimerExpired`; if not expired and `H[12]` set → `CancelSyncTimer(T, swiFlag)`, which (when `E[11] != 0`) `lm_d_remove`s `E`. The expiry path (`MessageReceiveTimerExpired`) tests and clears the same `rcv[44]` bit. So `rcv[44]` arbitrates three parties (signal, timer, terminate); only the first two clean up the timer element.

**How the stale element becomes a crash** (code reading, `STRONGLY SUPPORTED`; the reads of 2.3 verify the reuse and the zero content):
- The timer queue is a doubly linked list sorted by expiry at `E+20`, earliest first; `IntervalHandler` looks only at `head->next`; `InsertIntoTimerQueue` (`0xC0010084`) walks **from the tail backwards**, calling `HasExpired(cursor+20, new+20)` and inserting after the first cursor that is not later.
- Insertion that reaches the zeroed `E`: expiry 0 compares as earlier than everything, `lm_d_prepend(E, new)` reads `E->next` (0) and stores through it → **store to address 4** (8a, round 3). It faults only when `E->next == 0`.
- Dispatch: when the elements ahead of `E` are gone, `E` is `head->next`; `HasExpired(0, now)` → `lm_d_remove(E)` → `ProcessTimer(E)` → type byte 0 → `UnblockTaskWithResult(E[28] = NULL, 0)` → `lwz r4,12(r3)` at address `0xC` (8b, 8f, 7e, round 4). Which neighbour event comes first decides which fault appears (UNKNOWN per run).
- So the fault is tied to **when the zeroed element is reached**, not to its original due time; this resolves the R7e puzzle (4.1 host s, not the 60 s limit).

### 2.5 Who zeroes the element: what is established and what is not

An earlier draft said that `BlockZeroUncached` inside `DestroyTask` or at task creation zeroes the freed task block. **That is not what the code does.**

- `VERIFIED` (all five direct call sites of `BlockZeroUncached`, glue at `0xC0060AB0`): `InitializeTimerManager+0x40` (`0xC00115D0`), `InitializeStartupTask+0x28` (`0xC0019210`), `CreateTaskInternal+0x280` and `+0x368` (`0xC0019E84`, `0xC0019F6C`), `_scSendMessageAsync+0xEC` (`0xC0058170`). **`DestroyTask` has none.** The two in `CreateTaskInternal` clear **stack** memory: the first clears the new task's stack area (base `116(r1)`, size `108(r1)`: the caller's size, or 4096 / 65536 bytes by default), the second a 260-byte local buffer at `r1+128`. Neither touches the 1064-byte task block.
- `VERIFIED` (reads): in 8a, 8b and 8f the 0x80 bytes at `E` read zero, and the same shape (zero, last word = the block address `0xC42330A0` of that run) is in the run 7e element read at `0xC42332F4`.
- `VERIFIED` (reads): in 8a and 8f the block start holds the name of the first new task, so the block was **reused** by `CreateTaskInternal`; the block is requested with `PoolAllocateKernel(1064, 1)`. What the second argument means (a zero-fill request?) is **`HYPOTHESIS`**: the pool fragment was not read.
- `STRONGLY SUPPORTED`: the element is **not** zeroed at free time. In run 6E the type-2 handler `MessageReceiveTimerExpired` ran (the assert text proves a type-2 dispatch), so at the due time the element still had its type byte 2 after `DestroyTask` had freed the block; no probe task was created in 6E (whether the pool reused the block for something else is not known).
- `UNKNOWN`: **who zeroes the element in 8a, 8b and 8f.** Candidates: the pool's zero-fill at allocation (`HYPOTHESIS`, above), or a writer of the new owner. In 8b the reuser is not even a task header (2.3). The repair does not depend on the answer: it removes the element while it is intact (2.4, section 3).

### 2.6 `Bad BlockQueueElementPtr!` (`VERIFIED` code reading, run 6E log)

`MessageReceiveTimerExpired` (`0xC005C614`), `MessageSendTimerExpired`, `UnblockTaskWithResult` (`0xC001B0AC`), `CheckSyncTimerExpired` and both termination handlers contain the same consistency check: `T = S[12]`, and `S` must equal `T+708` or `T+556`; otherwise `DebugAssert("Bad BlockQueueElementPtr!")` is raised (a `0x0451` message through `0xC0061278`). It is a **diagnostic, not a guard**: execution continues with the same pointers. In run 6E the stale type-2 element fired with `S` pointing into the freed block, the assert printed and the code ran on through still-mapped memory without a fault. The faulting cases are those whose first access is the dereference before the check: type 0/1 `UnblockTaskWithResult(NULL)` reads `S[12]` first, and no timer kind tests `E[28] == 0`.

### 2.7 Same kernel on all three machines (`VERIFIED`)

`System Libraries:KernelCore` extracted from the three batch 16 goldens (`copland_b3_piedmont_256mb_pm7500.img`, `…_gossamer.img` for `pmg3dt`, `…_pm7100.img`) hashes to `c254b84d…b6a0` on each. The pristine D11E4 file is `8181a099…`; the difference is the F-29 site. A KernelCore repair therefore lands on all three builds alike; no machine-specific code exists in the affected routines. The live runs on `pmg3dt` and `pm7100` (section 4.2) behave as on `pm7500`: the unrepaired kernel faults at the timer-expiry site (`UnblockTaskWithResult`, PC `0xC001B0C4`) after a program quits; the repaired one runs to the end.

### 2.8 Reach in normal use: what is proven and what is a reading

**Paths into `DeleteKernelProcess` / `TerminateTask`** (`VERIFIED`: static scan of the import tables of all 435 PEF files of the old golden, callers located through the import glue): `System Libraries:AppEnvFrag` calls `DeleteKernelProcess(CurrentKernelProcessID(), 0, −1)` in `TERM_AppEnvFrag`, the termination routine of the application environment (normal program exit; the "current process" branch posts a notification and blocks on `'CTRM'`); `Server Libraries:ProcessServer` calls `DeleteKernelProcess` at `+0x89C`, `TerminateTask` at `+0x9D8`, and `internalKillProcess` (+0x44, Force Quit); `System Libraries:Processes` calls `ExitKernelProcess` in `DebuggerHookRoutine` (crash and unhandled exception); `Multiprocessing` (`MPTerminateTask`, `MPExit`), `KernelFramework` (daemon destructors) and a dozen more fragments call `TerminateTask` / `DeleteKernelProcess`. So **normal quit, crash and Force Quit end in `DeleteKernelProcess`**, which terminates each remaining task through `ScheduleTermination`: `VERIFIED` by reading, **not observed live in a normal program**. The hop from the current-process branch to ProcessServer's handler is `STRONGLY SUPPORTED`, not traced.

**How many of those tasks can be in a timed message wait** (scan result `VERIFIED`; the conclusion `STRONGLY SUPPORTED` at best): of the 293 direct call sites of `SendMessageSync` (timeout in `r10`) and `ReceiveMessageSync` (`r9`) in 435 fragments, classified by the last write to that register within 40 instructions: **259 `kDurationForever`**, **3 finite constants** (`FrameBufferBlue ShimIO` 10 000 ms, `FrameBufferServer DoPluginPower` 5000 ms, `OFAServices SendOFAMessage` 60 000 ms) and **31 computed (UNKNOWN)**. Kernel-queue waits (`WaitOnKernelQueue`, event waits, `DelayFor`) are cancelled by their own handlers. Calls through function pointers and from 68K / Blue Box code were not scanned.

**Assessment (a reading, not proven):** an ordinary user hits it only if a task is inside one of the few finite message waits at the instant its process is deleted, and the next task creation then detonates it: probably rare. It is certain for code that parks a task in a finite `ReceiveMessageSync` / `SendMessageSync` and later deletes the process or task. **The two decisive experiments ran (section 4.2).** `P2q`, a program with a helper task in a 30 s receive that quits with `ExitToShell`, ends in the kernel fault on the unrepaired kernel on all three machines, without any later task creation; the repaired kernel runs to the end on all three (`VERIFIED`, one run per case). `P2c`, the same program ending in an illegal instruction (the system shows its "unexpectedly quit" alert): with a 30 s helper no fault on any machine without the repair, because the helper's timer expired before the observer created its tasks (timing `VERIFIED`; the reading that an expiry on untouched memory does no visible harm is a `HYPOTHESIS`); with a 60 s helper on `pm7500` the unrepaired kernel faults at the expiry, in `ProcessTimer`'s final disposal of the element (a third shape, section 4.2.2), and the repaired one does not. So a normal quit leaves the stale timer (`VERIFIED`) and so does a crash (`STRONGLY SUPPORTED`). The reach stays limited by how rarely the system's own code waits with a finite limit.

### 2.9 Candidate (S), the Server Manager waiter timer: CLOSED as NOT REPRODUCED

Round 8 pairs B were served after 6166 / 6140 ms (8d, A with a 3 s / 2 s limit) and 6148 / 6172 ms (8e, A forever), no early wake-up, no fault. Quoted lines from the log of run 8d:

```
157 KPROBE: [g=9720] pair 1: B done rc=0(noErr) object=1032f after 6166 ms (call g=3554, back g=9720; the server needs ~6.2 s)
159 KPROBE: [g=9741] pair 1: B was served after 6166 ms (no early wake-up)
193 KPROBE: [g=32082] lk_early END: survived, no fault in the soak
```

`EARLY TIMEOUT` appears in none of run8a–f (`grep -c` = 0). The code facts stay `VERIFIED`: `WaitForServerCreated` arms `SetTimer` with a NULL timer-ID pointer for a finite limit, the fragment imports no `CancelTimer`, `HandleWaitTimeoutEvent` wakes the waiter without testing that it is still queued. Caveat: A's own waiter was never seen in the list, so the premise "B's waiter reused A's block" was not demonstrated. **Round 5's single `DListRemove` crash in `ServerMgr` (PC `0x740D8D7C`) stays `UNEXPLAINED`**; one crash in roughly 13 runs with Server Manager lookups (count from the earlier analysis), not reproduced in R7c/R7d (its exact step order). Note for run 8f: it printed Server Manager `0x0451` asserts (`FindServerElementFailed … ServerMgr.c Line 997`, `SendMessageSyncFailed … Servers.c Line 349`) before the `0x044d`; the same appear in 7e; they are the failed concurrent lookups of the storm, not the kernel fault.

### 2.10 Why it escaped earlier tests

- The system's own code uses `kDurationForever` at almost every message call (2.8), so the finite-wait precondition is rare in the shipped programs.
- The failing sequence needs three things in order: a task in a finite message wait, deletion of its process (not a cooperative stop), and later task creation that reuses the block. No stress or CST item is known to do that; whether any earlier run ever printed the silent `Bad BlockQueueElementPtr!` line was not searched (`UNKNOWN`).
- Without new tasks the effect is a non-fatal `0x0451` text, not a `0x044d`.
- It was found only by deleting a process around a blocked task on purpose, with a probe, while chasing round 5's Server Manager crash.

### 2.11 What is not proven (honest list)

- Which neighbour operation leaves `E->next` zero or non-zero in each run, and which timer was ahead of `E` at the fault: `UNKNOWN` (no queue dump exists; the nub's reads captured the head and `E` only).
- Who zeroes the element, and what reused the block in 8b: `UNKNOWN` (2.5).
- Whether a deleted blocked *sender* leaks the same way: yes, `VERIFIED` (run `R9ks` without the repair faults like `R8k`; one run).
- Whether the worse variant (a reused block's new owner re-arming the still-linked element) happens: `HYPOTHESIS`.
- Machine independence: the ordinary-program case (`P2q`) faults without the repair and passes with it on all three machines (`VERIFIED`, one run each); the minimal case `R8k` ran with the repair on all three but without it on `pm7500` only.
- Why the `P2q` faults come 0.2 to 7.8 s after the quit, not at the helper's due time (about 8 to 21 s later): `UNKNOWN`; `HYPOTHESIS`: they are the next timer insertion or expiry after the teardown.
- Whether the 30 s crash case is harmless without the repair: `UNKNOWN`. It did not fault in three runs, but the stale element expired unobserved, and the 60 s case faulted.
- Every result is one run per case; the run-to-run variation seen in rounds 7 and 8 has not been ruled out for the passes.

## 3. Code, Shim, or Patch Changes

**Images:** promoted in B4 batch 18 (18:06): `pm7500` `3ca09ba8…`, Gossamer `909633cb…`, `pm7100` `f645cfd9…`. **Source:** goldenpatch operation `kernelcore_msg_timer_cancel`:
`tools/host/goldenpatch/stage4b.c` (`apply_kernelcore_msg_timer_cancel`), `tools/host/goldenpatch/stage4b_test.h`, `tests/unit/test_goldenpatch_rsrc_guard.c`, `tests/unit/test_goldenpatch_moved_file.c`, `tests/unit/test_goldenpatch_partial_cleanup.c`, `CMakeLists.txt`. In batch 18 the golden pins include it: the golden-hash test applies 133 operations on `pm7500`, and the moved-file test expects 146 operations on Gossamer and 132 otherwise.

### 3.1 The repair (a same-size repair, not appended code)

The operation is ordered after `kernelcore_evnt_max`, applies to all three machines, and is guarded by the post-`evnt_max` KernelCore: **input `c254b84dc28ff712db4a90c0d926416f28c3cb0877a8b7897b799fce5694b6a0`, result `59ceddafb8debdfba34859f94eee524013e1d7be024066ab921667aa9ac29e19`, file size 431,232 bytes unchanged.** Three sites, all or none (code-relative offsets; runtime = `0xC0002000` + offset):

| site | where | old | new |
|---|---|---|---|
| stub | code+`0x4A14` (`0xC0006A14`), 28 bytes of the zero run | `00000000` ×7 | `80A10044 88C5000C 2C060000 4D820020 80610038 8881003C 480098EC` |
| receive handler | code+`0x57644` (`0xC0059644`) | `38600001 5463063E` (`li r3,1; clrlwi r3,r3,24`) | `4BFAD3D1 38600001` (`bl 0xC0006A14; li r3,1`) |
| send handler | code+`0x572E0` (`0xC00592E0`) | `38600001 5463063E` | `4BFAD735 38600001` |

The stub (disassembly `VERIFIED` from the patched code section):

```
c0006a14  lwz   r5,68(r1)        ; H
c0006a18  lbz   r6,12(r5)        ; H[12], the armed byte
c0006a1c  cmpwi r6,0
c0006a20  beqlr                  ; no timer was armed: return to the handler
c0006a24  lwz   r3,56(r1)        ; T
c0006a28  lbz   r4,60(r1)        ; the SWI-level flag byte
c0006a2c  b     0xc0010318       ; tail call CancelSyncTimer; returns to the site + 4
```

It is the sequence of `TerminateQueueBlocked` (`0xC0011E3C`..`0xC0011E54`), which reads `H[12]` and calls `CancelSyncTimer(56(r1), 60(r1))`. **Total difference between the two files: 36 bytes** (20 in the stub, 8 + 8 at the sites; `cmp -l` of the code sections and of the files against an independently built expected file, `VERIFIED`, SHA-256 `59ceddaf…`).

**Where the run sits.** The 32-byte zero run at code+`0x4A14` lies between two exception-vector handlers (the `rfi` at `0xC0006A10` before it, the next handler at `0xC0006A34`) in the block that the kernel copies to low memory: the copier at code+`0x4160` is `lwz r3,-3032(r2); li r4,15240; lwz r5,-3028(r2); subf r5,r3,r5; bl copy`, destination `0x3B88`; the run lands at `0x3C40..0x3C5F`, between the `rfi` at `0x3C3C` and the next handler at `0x3C60`. The stub is called at its code-section address, so the copy in low memory is never executed.

**Why LR is dead and r2/r4/r5/r6 are free at both sites** (`VERIFIED` by disassembly): both handlers restore LR from their frame at exit (`lwz r0,8(r1); mtlr r0; blr` at `0xC0059658` and `0xC00592F4`), so the `bl` may clobber it; `r2` is reloaded by `lwz r2,20(r1)` just before each site (`0xC0059640`, `0xC00592DC`); after the sites only `li r3,1` and the branch to the epilogue follow. The dropped `clrlwi` is harmless because `li r3,1` is already a byte value.

**Why the run is not otherwise used** (`VERIFIED` by a static scan: no code word, no data word and no branch refers to it; the kernel never writes there: its init clears `0x3228..0x3B3C` and builds lists from `0x3400` and from `0x3FE4`): **HYPOTHESIS** that there is no computed access, because only a static scan was done. The file has no known checksum check; the earlier operation `kernelcore_evnt_max` changed code the same way and boots.

### 3.2 Host tests (passed)

11 ctest cases (`unit_goldenpatch_rsrc_kct_*`: patch_ok, branch_words, real_ok, real_twice (must fail on a second application), and guard cases for wrong hash, wrong receive site, wrong send site, wrong first/last stub word, wrong result, applied twice) in `tests/unit/test_goldenpatch_rsrc_guard.c`; the moved-file test with the operation relocated passes, and `test_goldenpatch_partial_cleanup` checks the batch 18 candidate's `pm7500` hash with the operation in it. No emulator was started for any of it; the live runs are in section 4.2.

### 3.3 Risks of the repair

1. **Interrupt level:** `CancelSyncTimer` tests `E[11]` and then `lm_d_remove`s; the kernel's existing cancelling handlers assume the SIH cannot interleave a sync routine (`HYPOTHESIS`; unchanged by the patch, and if false the existing handlers would share the window).
2. **Timer already fired:** if `ProcessTimer` is between `lm_d_remove` and `MessageReceiveTimerExpired`, `E[11]` is already clear (`ProcessTimer` clears it first), so `CancelSyncTimer` skips the removal: safe (`STRONGLY SUPPORTED`, code reading).
3. **Double cancel:** `CancelSyncTimer` does not clear `E[11]` after removing, and `lm_d_remove` on zero links would fault. The stub runs only in the branch where the handler has just won the `rcv[44]` arbitration, so once per sleep; no blanket cancel is added to `ScheduleTermination` or `DestroyTask` because the handlers that already cancel (`EFLG`, `QBLK`, `MSRD`, `MSWR`) would then cancel twice.
4. **Send handler:** its tail is reached only for a sender that still owns the message; a sender that returns 0 keeps its timer until `MessageSendTimerExpired` or a reply (unchanged).
5. **Stub in an emulator:** the cancel branch ran in the 18 repaired live runs (section 4.2) without a fault. The "no timer" branch (`beqlr`) is `STRONGLY SUPPORTED` as run by `R9kf` and `R9kfS` (no timer element exists there), which passed; neither was run on the unrepaired kernel.
6. Pristine and old-stage images (hash `8181a099…`) are not touched by the operation (guard).

Not recommended as the fix (kept for the record): making `ProcessTimer` skip a NULL task covers only the dispatch crash, not the insertion crash or the re-arm of a still-linked element; removing the element in `DestroyTask` before `PoolDeallocateKernel` is complete but needs interrupts disabled around test and removal and is a second layer at best.

## 4. Verification Matrix

### 4.1 What was run (no repair involved), `pm7500`, old golden `f5bff485…`

| Run | Disk | Log signature | Verdict |
|---|---|---|---|
| `20261224_055130_kprobe_kprobe8a_pm7500` | R8k | `k_min: g=3541 creating 6 new tasks (each ends at once)` is the last line; `SUMMARY … finished=False task-exceptions(0x044d)=1`; PC `0xC001D29C` | **FAIL (reproduced)** |
| `20261224_055506_kprobe_kprobe8b_pm7500` | R8kS | last line `creating 6 new tasks` g=3557; `0x044d` PC `0xC001B0C4` | **FAIL (reproduced)** |
| `20261224_060155_kprobe_kprobe8f_pm7500` | R7e | `storm V0 …` g=3639; `0x044d` PC `0xC001B0C4` | **FAIL (reproduced)** |
| `20261224_052759_kprobe_kprobe7e_pm7500` | R7e | same registers, element `0xC4232E94` | FAIL |
| `20261224_043008_kprobe_kprobe6E_pm7500` | E | `0x0451` `MessageReceiveTimerExpired:  Bad BlockQueueElementPtr!`; `finished=True task-exceptions(0x044d)=0` | silent variant |
| `20261224_055740_kprobe_kprobe8c_pm7500` | R8kc | `DeleteKernelProcess=-2419(kernelIDErr)`; `heartbeat END: survived 80 s, no fault` | PASS, **not a clean control** (2.2) |
| `…_kprobe8d_…` / `…_kprobe8e_…` | R8s / R8c | `B was served after 6166 ms (no early wake-up)`; `finished=True task-exceptions(0x044d)=0` | PASS, (S) not reproduced |

Rounds 3 to 5 and the step-14-off runs are in the table of section 2.2. No screenshots were taken for these probes (log and nub evidence only).

### 4.2 Live runs, 2026-12-24 (28 runs; one run per case)

Programs: the "kprobe" test program (an observer that creates 12 tasks and prints a heartbeat for 80 s of guest time) and, for the P2 cases, `p2quit` / `p2crash` run first. DingusPPC, `pm7500` (Open Firmware 1.0.5), `pmg3dt` and `pm7100`. `fix` disks carry KernelCore `59ceddaf…` (the repaired images of the batch 18 candidate); `nofix` disks carry the batch 16 golden KernelCore `c254b84d…`. `g` is the program's own guest time in ms, `t` the runner's host seconds. The guest clock ran 2.85 to 3.1 times faster than the host clock on `pm7500` and `pm7100`, and 3.9 to 4.2 times on `pmg3dt` (measured on the heartbeat lines). **Pass criteria**, from the run list written before the runs: the final line `all done` appears; no `0x044d` except the planned one of `P2c`; no `Bad BlockQueueElementPtr!` `0x0451` line; heartbeat and soaks survive the former due times.

#### 4.2.1 With the repair: 18 runs, 18 passes

| Machine | Case | What it does | Run | Result |
|---|---|---|---|---|
| `pm7500` | `R8k` | task in a 30 s receive, process deleted, 12 new tasks | `20261224_075518` | `heartbeat END: survived 80 s, no fault`, 160 `alive` lines, `all done` |
| `pm7500` | `R9ks` | the same with a blocked sender (30 s send limit) | `20261224_075457` | as `R8k`; the 160 `alive` lines run past the former due time |
| `pm7500` | `R9kf` | receiver with `kDurationForever` (no timer; control) | `20261224_080127` | as `R8k` |
| `pm7500` | `R9kfS` | sender with `kDurationForever` (no timer; control) | `20261224_080127` | as `R8k` |
| `pm7500` | `R8kS` | step 14 (60 s receive, blocked sender with 8 s limit), then new tasks | `20261224_083825` | as `R8k`; heartbeat ran past the former due time g≈63157 |
| `pm7500` | `R8kc` | cooperative stop first (control) | `20261224_090053` | as `R8k` |
| `pm7500` | `P2q` | program with a helper in a 30 s receive quits, then the observer | `20261224_080546` | no `0x044d` in the first phase; observer passes; `all done` |
| `pm7500` | `P2q60` | the same with a 60 s helper | `20261224_115913` | as `P2q` |
| `pm7500` | `P2c` | the same, the program ends in an illegal instruction | `20261224_114113` | one `0x044d`, vector `0x0700`, PC `0x753FF080`, task `P2cr`: the planned crash; the alert "has unexpectedly quit ... -2,418" shown; observer passes; `all done` |
| `pm7500` | `P2c60` | the same with a 60 s helper | `20261224_114902` | as `P2c` |
| `pm7500` | `R7e` | blocked-sender step, then a storm of 6 concurrent server lookups, final 75 s soak | `20261224_114926` | no `0x044d`; `soak final END: survived 75 s`; `all done, steps run=5`. The Server Manager asserts of rounds 7 and 8 still appear (`FindServerElementFailed`, `ServerMgr.c` Line 997; `SendMessageSyncFailed`, `Servers.c` Line 349; 30 events each); they are the failed concurrent lookups of the storm (section 2.9), not this defect |
| `pm7500` | `E` | step 14, a 70 s soak spanning the former due time, then a 75 s soak, no new tasks | `20261224_115111` | no `Bad BlockQueueElementPtr!` up to g=150167 (round 6 printed it at g≈63000 on the unrepaired kernel); `soak final END: survived 75 s`; `all done, steps run=5` |
| `pmg3dt` | `R8k` | as `pm7500` `R8k` | `20261224_115137` | pass |
| `pmg3dt` | `P2q` | as `pm7500` `P2q` | `20261224_115503` | pass |
| `pmg3dt` | `P2c` | as `pm7500` `P2c` | `20261224_114636` | pass; planned `0x044d`: vector `0x0700`, PC `0x7B5A9080`, task `P2cr` |
| `pm7100` | `R8k` | as `pm7500` `R8k` | `20261224_115533` | pass |
| `pm7100` | `P2q` | as `pm7500` `P2q` | `20261224_115646` | pass |
| `pm7100` | `P2c` | as `pm7500` `P2c` | `20261224_114842` | pass; planned `0x044d`: vector `0x0700`, PC `0x55777080`, task `P2cr` |

The `0x0451` text "Unhandled task exception at 0x753FF080, task 'P2cr', type kIllegalInstructionException (0x700, program)" accompanies each `P2c` crash; no other `0x0451` text appears in the repaired runs apart from the `R7e` asserts above.

#### 4.2.2 Without the repair: 10 runs, 7 faults

| Machine | Case | Run | Result |
|---|---|---|---|
| `pm7500` | `R8k` | `20261224_080344` | fault after `creating 6 new tasks`: `0x044d`, vector `0x0300`, PC `0xC001D29C` (`lm_d_prepend`) called from `InsertIntoTimerQueue` ← `ProcessTimer` ← `IntervalHandler`; r5 = r7 = r10 = `0xC4234B24` |
| `pm7500` | `R9ks` (sender) | `20261224_074339` | the same fault, same registers: the send handler has the same defect |
| `pm7500` | `P2q` | `20261224_075731` | 3.8 s after the program's last line, before the observer was opened: PC `0xC001B0C4` (`UnblockTaskWithResult`), LR `0xC000FC1C` (`ProcessTimer`); r5 = r10 = `0xC4234B24`, r7 = `0xC40373C0` |
| `pm7500` | `P2q60` | `20261224_115849` | 0.2 s after the last line: PC `0xC001D29C`, `InsertIntoTimerQueue` ← `ProcessTimer`; r5 = r7 = r10 = `0xC4234B24`; "Unhandled non-task exception ... kUnresolvablePageFaultException", "fatal system error" |
| `pmg3dt` | `P2q` | `20261224_115139` | 2.4 s after the last line: PC `0xC001B0C4`, LR `0xC000FC1C`; r5 = r10 = `0xC4231C84`, r7 = `0xC40373C0`; fatal in task `idle`; 32 `ADBServer.c` Line 347 asserts follow (a consequence) |
| `pm7100` | `P2q` | `20261224_115604` | 7.8 s after the last line: PC `0xC001B0C4`, LR `0xC000FC1C`; r5 = r10 = `0xC4119884`, r7 = `0xC40373C0`; the fault repeats: 96 `0x044d` events in 5.7 s |
| `pm7500` | `P2c60` | `20261224_114859` | see below: a third shape, 20.6 s after the crash |
| `pm7500` | `P2c` | `20261224_114054` | no fault; planned `0x044d` only; observer passes |
| `pmg3dt` | `P2c` | `20261224_114114` | no fault; planned `0x044d` only; observer passes |
| `pm7100` | `P2c` | `20261224_114657` | no fault; planned `0x044d` only; observer passes |

The element is `0xC4234B24` in every `pm7500` fault, so the allocator layout is repeatable on that machine. Every unrepaired fault shows the shapes of section 2.3 (`UnblockTaskWithResult` at expiry, `InsertIntoTimerQueue` at insertion). The `P2q` faults on all three machines come 0.2 to 7.8 s after the program quit, earlier than the helper's due time (30 s or 60 s of guest time is 8 to 21 s of host time); why they come then is `UNKNOWN` (section 2.11).

**The third shape (`P2c60`, `pm7500`).** After the planned crash, 20.6 s later (60 s of guest time, the helper's limit, and 1.1 s after the observer started), the kernel printed `Assert Failed ... block->magic == 'dblk' ... DefaultAllocator.c; Line 423` (`0x0451`), then took `0x044d`, vector `0x0300`, PC `0xC0114EC8` in `DefaultAllocator_DisposeFixed` ← `DefaultAllocator_Dispose` ← `PoolDeallocateKernel` ← `ProcessTimer` (return address `0xC000FE90`) ← `IntervalHandler` ← `RunSIH`. r7 = `0xC4234B24`, the stale element of every other `pm7500` fault, and r5 = `0xC4234B14`, 16 bytes before it. `STRONGLY SUPPORTED` that this is F-71: the same element address, the same caller (`ProcessTimer`), the same trigger (a process with a helper in a timed receive ended), only on the unrepaired kernel, and the repaired kernel passed the same program (`P2c60` with the repair). The disassembly of `ProcessTimer` (`VERIFIED`) shows that after dispatching on the type byte `E[8]` it calls `PoolDeallocateKernel(E)` when byte `E[9]` is non-zero; that the recycled block's byte 9 was non-zero, and so the dead element was disposed of a second time, is a `HYPOTHESIS`.

#### 4.2.3 The crash case with a 30 s helper did not fault without the repair

In three runs (`P2c` on `pm7500`, `pmg3dt`, `pm7100`) the unrepaired kernel did not fault, and no `Bad BlockQueueElementPtr!` line appeared. `VERIFIED` by the time stamps: the helper's limit (30 s of guest time) ran out 7.6 to 10.5 s of host time after the crash, while the observer's first line came 19.4 to 19.6 s after the crash on all three machines, so the stale element expired before any observer task existed. The `P2c60` run, where the 60 s limit ran out about 1 s after the observer started and the kernel faulted, supports the reading that the damage needs other activity around the stale element (`STRONGLY SUPPORTED` by the contrast; the mechanism is a `HYPOTHESIS`). The 30 s result is therefore not evidence that a crash is harmless on the unrepaired kernel.

#### 4.2.5 Gate runs on the promoted images (batch 18, 2026-12-24)

The batch 18 gate ran `R8k` and `P2q` on disks made from the staged images, the images promoted at 18:06, once per machine. All six finished (`finished=True`, task exceptions `0x044d` = 0), the observer's heartbeat ended "survived 80 s, no fault" in both phases, and no log has `Bad BlockQueueElementPtr!` (`VERIFIED` by the gate's judge and the logs). Runs: `pm7500` `20261224_132954_kprobe_b18_kt_pm7500_R8k_pm7500`, `20261224_133211_kprobe_b18_kt_pm7500_P2q_pm7500`; `pmg3dt` `20261224_133251_kprobe_b18_kt_pmg3dt_R8k_pmg3dt`, `20261224_133453_kprobe_b18_kt_pmg3dt_P2q_pmg3dt`; `pm7100` `20261224_133254_kprobe_b18_kt_pm7100_R8k_pm7100`, `20261224_133504_kprobe_b18_kt_pm7100_P2q_pm7100`. Still one run per case. The full CST (15, 15 and 13 items) and WS-R (126 of 126) passed on the same images on all three machines (development log).

#### 4.2.4 What the runs show and what they do not

- `VERIFIED` (one run per case): the unrepaired kernel faults after `DeleteKernelProcess` with a task in a finite receive or send wait (`R8k`, `R9ks`) and after an ordinary program quits (`P2q`, all three machines); the repaired kernel ran every one of these cases, and the crash cases, to the end on `pm7500`, `pmg3dt` and `pm7100`.
- Not shown: that the repair is complete for cases not run (the 31 computed timeout sites of 2.8; other fault shapes); that no rare timing variant remains (every case ran once); the unrepaired kernel with the `kDurationForever` controls; `R7e`, `E`, `R8kS`, `R8kc`, `R9kf` and `R9kfS` on `pmg3dt` and `pm7100`; `R8k` without the repair on `pmg3dt` and `pm7100`.
- Required before promotion, and done in the batch 18 gate on the promoted images: a full CST run on all current builds (rule 7: `pm7500`, `pmg3dt`, `pm7100`) and the batch's WS-R set (CST PASS on all three, WS-R 126 of 126).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row (`documentation/failures/LEDGER.md`), CHANGELOG line (the existing 2026-12-24 line of the operation, now linking this deep dive; not duplicated), index link (`documentation/README.md`, Failures table) added. The development-log entry of 2026-12-24 names F-71. Current status lists F-71 as cleared with the batch 18 promotion; the chronology has a row for that promotion (row 63).
- **Open questions:** (1) answered for a program that quits (`VERIFIED`) and, with a long enough helper limit, for a crash (`STRONGLY SUPPORTED`); (2) who zeroes the element (2.5); (3) the 31 computed timeout sites; (4) answered for `P2q` and `R8k`, see 4.2; (5) the worse queue-corruption variant (`HYPOTHESIS`); (6) why the `P2q` faults come before the due time (2.11); (7) repeats of every case, and the full CST and WS-R runs on the repaired images, at the batch gate.
- **Design rule for project code (precaution, independent of the repair):** do not `DeleteKernelProcess` / `TerminateTask` a task that may be blocked in a call with a finite limit; stop it with a message and wait for its end; use `kDurationForever` plus a stop message (the NetStack design).
- Next failure isolation: round 5's Server Manager `DListRemove` crash (`PC 0x740D8D7C`) stays unexplained (2.9); the 31 unresolved timeout sites are the data needed to size this defect.

## 6. Evidence Index

**In git (repository-relative):** `tools/host/goldenpatch/stage4b.c` (`apply_kernelcore_msg_timer_cancel`), `tools/host/goldenpatch/stage4b_test.h`, `tests/unit/test_goldenpatch_rsrc_guard.c`, `tests/unit/test_goldenpatch_moved_file.c`, `tests/unit/test_goldenpatch_partial_cleanup.c`, `CMakeLists.txt`, `CHANGELOG.md`, `documentation/history/development-log/2026-12.md`.

**Not in git (kept on the build machine):**

| What | Which |
|---|---|
| working notes | the finding, decoding and timer notes of 2026-12-24 |
| logs | of rounds 3 to 8 |
| run folders (`kprobe_lines.json`, `result.json`, `dingusppc.log`) | `20261224_055130_kprobe_kprobe8a_pm7500`, `…_055506_…8b…`, `…_055740_…8c…`, `…_055953_…8e…`, `…_060155_…8f…`, `…_060255_…8d…`, `…_052759_…7e…`, `…_043008_…6E…` |
| probe source and disks | the kprobe program (rounds 8 and 9) and its `pm7500` disks |
| KernelCore under study | `c254b84d…` as extracted, and the expected result `59ceddaf…` |
| live runs | the run list, the runner copy, the 28 run folders named in 4.2 (`kprobe_lines.json`, `result.json`, screenshots) and the disks with their SHA-256 |

**Method note:** disassembly with `powerpc64-linux-gnu-objdump -D -b binary -m powerpc:common -EB --adjust-vma=0xC0002000` on the code section; import names from the loader relocations of `KernelCore.pef`.
