# Copland D11E4 Multitasking — Technical Workup and Preemption Feasibility

**Document ID:** `COPLAND-D11E4-MULTITASKING-WORKUP`  
**Date:** 2026-12-07  
**Target Platform:** Power Mac 7500 (`pm7500`, OF 1.0.5, PowerPC 601) and Beige G3 (`pmg3dt`, OF 2.0f1, PowerPC 750) under DingusPPC; promoted B3 images `cd70858f…` (`pm7500`) and `ba449fb4…` (`pmg3dt`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont").  
**Status:** Workup complete; owner decisions recorded in §6.5. The scheduler and the cooperative layer are reverse-engineered (`VERIFIED`) and measured live on both machines with a purpose-built probe (`VERIFIED`). The feasibility assessment (§6) is engineering judgement built on that evidence; each option is classified. No change to the OS was made. Requested by the owner on 2026-12-07 as the first item before Beta B4 "Appalachia".

---

## 1. Executive Summary

**Short answer.** Copland D11E4 already has a preemptive, priority-based kernel scheduler. It preempts every task, including the task that runs Mac OS applications. What is cooperative is one layer above the kernel: **all applications share one "Blue Box" kernel process and one address space, and only the application holding a baton may run Toolbox code.** The baton changes hands only when the application calls `WaitNextEvent`/`EventAvail`/`YieldToAnyProcess`-style routines.

Findings:

1. **The kernel scheduler (`VERIFIED`, KernelCore disassembly + probe).**
   - There are 32 priority levels with a ready bitmap. A task that wakes at a higher level preempts the running task at once.
   - Tasks at application level or below (App, UI Helper, App Non-UI, App CPU-Bound, Background) are **timesliced round-robin with a 10 ms quantum**.
   - Server and driver levels run until they block.
2. **Preemptive tasks inside an application work today (`VERIFIED`).**
   - Three probe tasks at App priority each got about a third of the CPU in 10–20 ms slices (MT-02).
   - A preemptive task at App priority took about half of the CPU from the application's own main task (MT-04).
3. **Applications multitask cooperatively among themselves (`VERIFIED`).**
   - An application that spins without yielding for 1.5 s gave the Finder and every other application 0 % CPU. Only kernel, server and interrupt tasks ran (MT-05 spin).
   - When it called `WaitNextEvent` instead, the Finder and the other application ran (13 % and 10 %) and the machine idled 36 % (MT-05 WNE).
4. **Why the application layer is cooperative (`VERIFIED` design facts).**
   - **API classes.** D11E4's own headers class 2 856 + 177 Toolbox declarations "cooperative only" (QuickDraw, QuickDraw GX, QuickTime, TextEdit, Fonts and others) and 1 748 as System 7 holdovers that are deprecated in Mac OS 8 (Windows, Menus, Dialogs, Files, LowMem and others). Only 1 111 + 268 are safe from preemptive tasks (Kernel, the new File Manager, BlockStorage, Synchronization, Math64, parts of Collections and Apple Events).
   - **Process switch.** It swaps a table of about 66 low-memory ranges (`SaveAppLowMem`/`RestoreAppLowMem`) and the application's VBL tasks, at the yield point only.
   - **Shared state.** All applications share one address space (`0x4151`), the 68K emulator context and cross-process Toolbox structures. FBB-7 and FBB-8 were failures of exactly this sharing.
5. **Feasibility of full, system-wide preemptive multitasking (§6).**
   - **F1:** preemptive worker tasks for native code using the preemptive API subset. Already available; needs documentation and SDK headers only. **Feasible, low risk.**
   - **F2:** a timesliced baton: force a Blue Box application switch at a safe point when its quantum expires. **Feasible as a prototype for 68K applications** (`HYPOTHESIS`); medium-to-high risk; weeks of work.
   - **F3:** one Blue Box per application, each with its own address space and Toolbox. **Not feasible within project scope** (`STRONGLY SUPPORTED`): it needs a shared window/event server that D11E4 does not have.
   - **F4:** make the Toolbox itself preemption-safe. **Not feasible.** That was Apple's post-Copland roadmap, never built.
   - The decision is the owner's; see §6.5.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Sources

| Source | Identity | Use |
| --- | --- | --- |
| `System Libraries:KernelCore` | SHA-256 `8181a09947a4855cdd8254f39d35e576ada3b3d36e03d2222c48fca14ab80f9d`, TOC `0x10060278` | scheduler, queues, cooperative task |
| `System Libraries:Processes` | `30f464ce77c5592392794009a03c62797cdc77bf2fd7d330b45333e6ef5cdf07` | `_eYieldProcess`, `SwitchProcessIn/Out`, cooperative interrupts |
| `Server Libraries:ProcessServer` | `413f8db2a4dbc7e878adf18eb70d0ee9487a2e1900be60655d0db25134de40b3` | scheduling server, terminations |
| `System Libraries:ProcessesPreemptive` | `44ddc0a8423d54e6997dbe0f85faea68f2c686fd849d91cb263ab728773befbb` | preemptive Process Manager subset |
| `System Libraries:LowMem` | `963bb0196c4bace4c3d1263bc67b6e91ec873849791c11dfc9ddce1fbb718e9e` | switched low-memory table |
| D11E4 interface headers | `assets/reference/d11e4_headers` (local) | API class macros |
| MT probe | `tests/mt_probe/` (this work), `build/mt_probe/MTProbe.bin` `d00fcb75…` | live measurements |

All binaries were extracted read-only from the promoted `pm7500` golden into `build/ghidra/bin/` (git-ignored). Addresses below are Ghidra addresses (code section at `0x10000000`).

### 2.2 API classes in the D11E4 headers (`VERIFIED`)

`ConditionalMacros.h` defines six markers. A scratch count over every declaration in the D11E4 headers gave:

| Marker | Meaning (header text, paraphrased) | Declarations |
| --- | --- | --- |
| `FOR_SYSTEM8_PREEMPTIVE` | new in Mac OS 8; callable from any task | 1 111 |
| `FOR_SYSTEM7_AND_SYSTEM8_PREEMPTIVE` | in both; callable from any task | 268 |
| `FOR_SYSTEM8_COOPERATIVE` | new in Mac OS 8; cooperative tasks only | 177 |
| `FOR_SYSTEM7_AND_SYSTEM8_COOPERATIVE` | "In Mac OS 8, but only for cooperative tasks" | 2 856 |
| `FOR_SYSTEM7_AND_SYSTEM8_DEPRECATED` | still present in Mac OS 8, deprecated | 1 748 |
| `FOR_SYSTEM7_ONLY` | not in Mac OS 8 | 838 |
| unmarked | — | 414 |

The largest groups by header:

- **Cooperative only:** `GXGraphics.h` 409, `QuickTimeComponents.h` 395, `Movies.h` 395, `Quickdraw.h` 229, `ImageCompression.h` 106, `TextEdit.h` 54 + 9, `Fonts.h` 31 + 5, `Displays.h` 59.
- **Deprecated:** `LowMem.h` 365, `Files.h` 262, `Windows.h` 65, `Menus.h` 58, `Dialogs.h` 46.
- **Preemptive:** `Kernel.h` 85 + 20, `FileManagerSPI.h` 106, `BlockStorage.h` 67, `Synchronization.h` 50, `Dictionary.h` 75, `AEDataModel.h` 43 + 27, `Collections.h` 14 + 27.

D11E4 also ships separate preemptive builds of four libraries: `AppleEventsPreemptive`, `ProcessesPreemptive`, `UserInputPreemptive` and `CollectionsPreemptive` (`VERIFIED`, present on the image).

**What this means.** Apple's own design for Copland drew the line in the interface: the user-interface Toolbox (drawing, windows, menus, dialogs, text, fonts, QuickTime) is cooperative-only. Only kernel services, the new file system, storage, synchronization and data-model calls were meant for preemptive tasks.

There is no runtime guard. A string scan of the extracted libraries found no "called from preemptive task" checks in QuickDraw, Fonts, Windows or Menus (`STRONGLY SUPPORTED`: absence of evidence in strings, not a code audit). Only Apple Events tracks it (`AEDataModel`: `SetCooperativeThread`, `IsRunningCooperativeThread`).

### 2.3 The kernel scheduler (`VERIFIED`, KernelCore)

**Priority levels.**

- `InitializeScheduler` builds 32 run queues (16 bytes each, base at TOC −0x518) and a ready bitmap (TOC −0x514).
- A task's internal priority is 0–31, where **lower is more urgent**.
- In this document *level* = 31 − internal, which is what `GetTaskInformation` and the probe report.

**Symbolic priorities.** `TaskOptionsToPriority` maps the `kTask…Priority` options through the byte table at `0x10066A80` (`00 01 03 05 07 08 09 0A … 1E`):

| Symbolic priority | Level | Timesliced? |
| --- | --- | --- |
| idle task | 0 | — |
| `Background` | 1 | yes |
| `AppCPUBound` | 3 | yes |
| `AppNonUI` | 5 | yes |
| `App` (every application main task) | 7 | yes |
| `UIHelper` | 8 | yes |
| `LowServer` / `Server` / `HighServer` | 9 / 10 / 11 | **no** |
| `LowDriver` / `Driver` / `HighDriver` | 12 / 13 / 14 | **no** |
| `RT1` … `RT16` | 15 … 30 | **no** |
| paging task `page` | 31 | **no** |

**Timeslicing.**

- `SetATaskPrioritySync` sets task flag `0x10` (at task + `0x35C`) when internal ≥ 31 − threshold. The threshold is the global at `0x10066A70`, value **8**.
- So levels 0–8 carry the flag and higher levels do not.
- `RescheduleTask(1)` moves the running task to the tail of its run queue only if the flag is set.

**Quantum.**

- `StartKernel` calls `StartTimeSlicing(10)` at `0x10017530`.
- The timer handler (`ProcessTimer` case 7, `0x1000DDDC`) calls `RescheduleTask(1)` and re-arms itself one quantum later.
- **Quantum = 10 ms.**

**Preemption on wake.** `Unblock` puts the woken task on its run queue. It sets the reschedule flag when the woken task's internal priority is lower (more urgent) than the current task's.

**Tunable.** `_scSetKernelSchedulingInfo` / `_scGetKernelSchedulingInfo` (exported by `Kernel` as `SetKernelSchedulingInfo` / `GetKernelSchedulingInfo`) read and replace the priority table and the threshold. The timeslice boundary can be moved without patching code (`VERIFIED` that the entry points exist and touch these globals; not exercised live).

**Idle.** `IdleTask` is a counter loop at level 0.

### 2.4 The cooperative layer (`VERIFIED`, KernelCore + Processes + ProcessServer)

**Kernel side.**

- KernelCore keeps one **current cooperative task** (`*_DAT_1005FCC4`).
- `WaitOnQueueSync` / `NotifyQueueSync` call `SetCurrentCooperativeTaskSync` when the queue carries flag `0x80000000`. Handing over the baton is therefore a side effect of a message on a cooperative queue.
- A queue with flag `0x40000000` is a cooperative-interrupt queue. Delivering to it calls `HoldCurrentCooperativeTaskSync`, which **suspends the application at any instruction**.
- `RunCooperativeInterruptsSync` then runs the Process Manager's `Intr` task (level 15) to execute 68K/PPC interrupt-time handlers (VBL, sound, Time Manager) while the application is held.

**Process Manager side (`Processes`, `_eYieldProcess`).**

1. `SwitchProcessOut`: `SaveAppLowMem` and `VBLDisable` (the application's VBL tasks stop while it is switched out).
2. `NotifyKernelQueue(schedQ, self, 'yld ')` to the Process Manager's scheduling queue.
3. Loop on `WaitOnKernelQueue`. While switched out it serves `'ipcd'` callbacks with a temporary `SetCooperativeTask` + `SwitchProcessIn`.
4. When it receives the baton: `SwitchProcessIn` (`RestoreAppLowMem`) and return to the application.

**ProcessServer.** It decides who gets the baton next (`reschedule`, `schedulingHint`, `PutProcessToSleep`). It also terminates a task whose cooperative interrupt faulted ("Terminating task for cooperative interrupt exception: task %d (0x%x)"; this is the FBB-8 path).

**LowMem (`System Libraries:LowMem`).**

- `InitLowMemForSys` creates one area at address 0 of size `0x2698` in the Blue Box kernel process. That is the classic low-memory page, shared by every application.
- It then registers **70 calls / 66 distinct (address, size) entries, 818 bytes in total**, as per-application ("switched") low memory, for example `0x8F2` size `0xE8` and `0xA98` size `0x40`.
- The registering helper is `FUN_10013E84`, presumed to be the internal `RegisterAppLowMem` (`STRONGLY SUPPORTED`).
- `CreateSwitchSpace` allocates one save buffer per application from that table. `RegisterAppLowMem` / `RegisterAppExpandMem` let other components add entries.
- Everything not in the table is **global across applications**.

### 2.5 Runtime census (`VERIFIED`, probe MTP-01)

On both machines:

**Server processes** each have their own address space: `sysl` `410F`, `psrv` `4124`, `680C6`, `416B`, `814F`, `818B`. The `krnl` process holds 51 tasks.

**Every application shares the cooperative address space `0x4151`** (`0x413D` on `pmg3dt`):

- `proc` (Process Manager; tasks `Intr` level 15, `bvol`, `cewu`);
- `MACS` (Finder);
- one unnamed process;
- `CSTF` (CST-15 68K fault helper);
- `CSTS` (the probe).

Each application process has a main task (options `0x402004`, level 7) plus helper tasks `s7as`, `aevt` and `EPPC`.

Native PowerPC applications are Blue Box processes too: the probe is a native CFM application and lives in `0x4151` beside the 68K Finder.

### 2.6 Live measurements (`VERIFIED`)

**Probe.** `tests/mt_probe/mt_probe.c` reuses the CST runner framework.

- Workers are kernel tasks (`CreateTask` in the application's own kernel process) that spin on `UpTime` until a deadline.
- Any interval longer than 1 ms between two readings is counted as a gap, meaning the task was not running.
- MT-05 reads per-task CPU time with `GetTaskInformation` before and after a window.
- All times are emulated time-base microseconds. They are not real-hardware timings (`UNKNOWN` how they compare).

**Runs.** `pm7500` `20261207_100221_cst_pm7500_all` and `pmg3dt` `20261207_100336_cst_pmg3dt_all`. The probe replaced `build/cst/CSTRunner.bin` for these runs only; the real runner was restored and checked with `cmp`. Both runs end `SUITE END pass=5 fail=0`. The harness verdict FAIL is expected, because CST IDs are absent.

| Test | Set-up | `pm7500` | `pmg3dt` | Reading |
| --- | --- | --- | --- | --- |
| MT-02 | 3 workers at `App` for 600 ms | shares 31/32/33 %; 42–45 gaps each; slice max 9.1–14.7 ms | 33/34/27 %; 37–40 gaps; slice max 10.3–20.6 ms | round-robin timeslicing, ~10 ms quantum |
| MT-03 | 2 workers at `Server` for 300 ms | w0 97 % (one slice of 220 ms); w1 started after the deadline, 0 iterations | w0 98 % (slice 246 ms); w1 0 | run-to-block; w0 even kept the creating application task from creating w1 |
| MT-04 | app main task spins 600 ms; workers at `Background`, `AppNonUI`, `App` | app 47 %, `App` worker 51 %, `Background` (level 1) and `AppNonUI` 0 | app 43 %, `App` worker 56 %, the others 0 | strict priority between levels; the application's own task is timesliced against an equal-level task |
| MT-05 spin | app spins 1.5 s, no yield | app 97 %, `Intr` 2 %, kernel tasks < 1 %, Finder 0 | app 96 %, `Intr` 2 %, Finder 0 | no other application runs |
| MT-05 WNE | `WaitNextEvent(0, …, sleep 0)` for 1.5 s | 96 calls, avg 15.6 ms, max 338 ms; idle 36 %, Finder 13 %, `CSTF` 10 %, probe 25 % | 92 calls, avg 16.4 ms, max 346 ms; idle 36 %, Finder 13 %, `CSTF` 10 %, probe 23 % + `aevt` 4 % | the baton goes round the applications; one call can be away for a third of a second |

Notes:

- MT-03: w0 started at 1 247 347 µs and w1 at 1 551 490 µs, after w0 ended. A `Server`-level task preempted the application task that created it and kept it off the CPU for the whole 300 ms window.
- MT-05 WNE: the CPU idles even though applications want time. An application gives up the baton for at least one full round of the other applications; the 338 ms maximum is one such round.

## 3. Code, Shim, or Patch Changes

No OS change. New test sources (research tool, committed by owner decision):

| File | Purpose |
| --- | --- |
| `tests/mt_probe/mt_probe.c` | MTP-01…05 (census, timeslicing, server priority, app vs workers, spin vs `WaitNextEvent`) |
| `tests/mt_probe/mt_probe.json` | `elf2pef` manifest (CST runner + `GetKernelProcessesInSystem`, `GetKernelProcessInformation`, `GetTasksInKernelProcess`, `GetTaskInformation`; export `MT_TaskEntry`) |
| `tests/mt_probe/build_mt_probe.sh` | builds `build/mt_probe/MTProbe.bin` with the CST toolchain |
| `tests/mt_probe/run_mt_probe.sh`, `README.md` | build, swap in for one `run_cst.py` session, restore the real runner |

To rerun: `tests/mt_probe/run_mt_probe.sh <machine>`. Check run `20261207_103410_cst_pm7500_all` (through the script): 5/5 PASS, MT-02 shares 31/31/33 %, runner restored byte-identical.

The probe is not a CST test and is not part of "all current builds".

## 4. Verification Matrix

| Claim | Evidence | Class |
| --- | --- | --- |
| 32 levels, ready bitmap, preempt on wake | KernelCore `InitializeScheduler`, `Unblock` | `VERIFIED` |
| Levels ≤ 8 timesliced, threshold 8 | `SetATaskPrioritySync`, `0x10066A70`, `RescheduleTask`; MT-02 vs MT-03 | `VERIFIED` |
| Quantum 10 ms | `StartTimeSlicing(10)` at `0x10017530`; MT-02 slice max ≈ 9–20 ms | `VERIFIED` |
| Symbolic → level table | `0x10066A80`; MT-04 `Background` worker reports level 1, app tasks 7, `Intr` 15, `page` 31 | `VERIFIED` |
| One baton among applications | `_eYieldProcess`, `SetCurrentCooperativeTaskSync`; MT-05 spin (Finder 0 %) | `VERIFIED` |
| Applications held for interrupt-time code | `HoldCurrentCooperativeTaskSync`, `RunCooperativeInterruptsSync`; MT-05 `Intr` 2 %; FBB-8 | `VERIFIED` |
| Shared address space for all applications | MTP-01 census, both machines | `VERIFIED` |
| 66 switched low-memory ranges, 818 bytes | `InitLowMemForSys` decompile | `VERIFIED` (registering helper's identity `STRONGLY SUPPORTED`) |
| No runtime guard against Toolbox calls from preemptive tasks | string scan only | `STRONGLY SUPPORTED` |
| Emulated timings match hardware | — | `UNKNOWN` |

## 5. How Copland multitasks — the picture in one place

```text
 level 31  page                       ┐
 15..30    RT tasks, Intr (15)         │ preemptive, run until they block
 12..14    drivers (SIM0 13 …)         │
  9..11    servers (psrv srvr, sync …) ┘
  ---------------------------------------- threshold 8
  8        UIHelper                    ┐
  7        App: every application's    │ preemptive + 10 ms round-robin
           main task, aevt, s7as …      │
  1..5     Background … AppNonUI        ┘
  0        idle
                       ▲
  Above the kernel, inside Blue Box address space 0x4151:
  only the task holding the cooperative baton runs Toolbox code;
  the others wait in _eYieldProcess until WaitNextEvent hands it on.
```

The kernel will preempt the baton holder for anything more urgent, and for an equal-level preemptive task. It will never give the baton to another application. An application that never yields stops every other application, but not the servers, drivers or its own preemptive workers.

## 6. Feasibility of full, system-wide preemptive multitasking

"Full, system-wide" is taken to mean that **every application, including 68K and unmodified native applications, gets the CPU in turn whether or not the others yield**. Kernel tasks and server processes already have that. The gap is application against application.

### 6.1 Barriers (all `VERIFIED` as facts; their weight is judgement)

1. **Toolbox reentrancy.** QuickDraw, Fonts, TextEdit, Windows, Menus, Dialogs, the Memory Manager's application heaps and the Resource Manager chain are single-threaded by contract (§2.2). Switching applications while one is inside such a call lets the next application corrupt the shared state.
2. **Global low memory.** Only 818 bytes in 66 ranges are switched. All other low memory, and Toolbox globals inside the shared libraries, are shared by every application. They are kept consistent only because switches happen at known points.
3. **One address space, one 68K emulator context.** All applications share `0x4151` and the emulator's register context. FBB-8 showed what happens when code runs in the middle of another context without saving all of it.
4. **Shared cross-process structures.** FBB-7 (font family sets freed while another process still used them) is an example of state that assumes cooperative hand-off.
5. **Application expectations.** Classic applications assume nothing else runs between their own toolbox calls (for example `GetMouse` / `StillDown` tracking loops, direct screen drawing). These assumptions are `HYPOTHESIS` for any particular application, but well documented for the platform.

### 6.2 Option F1 — preemptive worker tasks for native code (available now)

- **What:** native applications create kernel tasks (`CreateTask`, `kTaskAppPriority` or lower) for computation and I/O, using only `FOR_SYSTEM8_PREEMPTIVE` / `…_PREEMPTIVE` calls, and talk to the main task through kernel queues or event groups. This is how D11E4 was designed to be used.
- **Evidence:** MT-02 and MT-04 ran this way on both machines with no faults.
- **Work:** documentation, a sample, and possibly a C99 header subset in the project SDK. About 1–3 days.
- **Risk:** low.
- **Limits:** it does nothing for 68K applications or for applications that do not use it.

### 6.3 Option F2 — timesliced baton at safe points (prototype-grade)

- **What:** when the baton holder has had it for more than one quantum (for example 10–50 ms), force the equivalent of `_eYieldProcess` at a point where the application is in its own code, not inside the Toolbox.
- **Why it may work (`HYPOTHESIS`, with `VERIFIED` parts):**
  - The pieces exist: the kernel already holds the cooperative task at arbitrary points for interrupts (`HoldCurrentCooperativeTaskSync`), and `SwitchProcessOut/In` already swap the per-application state cheaply (818 bytes plus VBL state).
  - For 68K applications, the emulator knows when the PC is in application code and when an A-trap is being dispatched, so "between traps" is a natural safe point.
  - Native applications have no such marker. A safe point would be the Mixed Mode / CFM glue at a Toolbox library boundary, which is harder.
- **Unknowns:**
  - Whether shared Toolbox state is consistent between any two traps (`UNKNOWN`). The Memory Manager, Resource Manager and QuickDraw keep state across calls, but in globals that are mostly switched; that has to be audited trap by trap.
  - Whether applications that draw directly or poll hardware break (`UNKNOWN`).
  - How the Finder and the Process Manager's `'ipcd'` service react to involuntary yields (`UNKNOWN`).
- **Work:**
  - A prototype for 68K applications only, a few weeks: an emulator hook plus a Process Manager / ProcessServer patch.
  - A product-quality version with a compatibility pass over the program set (A-01…A-10, the 7.5.5 references): longer, `UNKNOWN`.
- **Risk:** medium-to-high. Every failure would look like random data corruption. A switch on the owner's side (per-application opt-in or global off) should be part of any design.
- **Precedent:** classic Mac OS never did this. Mac OS X's Classic environment kept applications cooperative inside one Blue Box and only preempted the Blue Box as a whole. That is what Copland already does for the Blue Box against servers (`STRONGLY SUPPORTED`, public platform history).

### 6.4 Options F3 and F4 — not feasible in project scope

- **F3, one Blue Box per application** (own address space, own low memory, own Toolbox instance):
  - The kernel supports many address spaces; servers use them.
  - But windows, menus, the event queue and the screen are shared Toolbox state with no server behind them in D11E4. Separate Blue Boxes would need a new cross-process window, event and layer server, effectively a new window system.
  - `STRONGLY SUPPORTED` as infeasible within the Beta stages.
- **F4, preemption-safe Toolbox** (locks or per-task globals throughout QuickDraw, Windows, Menus, Fonts and others):
  - This is the work D11E4's headers mark as future ("deprecated", "cooperative only").
  - It would mean rewriting thousands of routines in Apple binaries.
  - Not feasible.

### 6.5 Owner decisions (2026-12-07)

1. **F1 is the multitasking model for Beta B3.** Native code that needs concurrency uses preemptive kernel tasks and the preemptive API subset. Applications keep multitasking cooperatively among themselves.
2. **F4 (a preemption-safe Toolbox) goes on the Long-Term Development plan** ([roadmap](../../mvp/roadmap.md)). It will be explored separately, after the Golden Master.
3. F2 and F3 are not pursued.
4. **The MT probe is kept as a research tool** and committed (`tests/mt_probe/`, with `run_mt_probe.sh` and a README).

## 7. Synchronized Documentation & Next Steps

- Progress: `documentation/progress/development-log.md` and `current-status.md` (2026-12-07 entry). Index: `documentation/README.md`.
- Not an F-series failure: no ledger or history Stage.
- Next work item (owner order, 2026-12-07): build and test emulated images for the NuBus 6100/7100/8100 family, the Performa 611x CD family and the PCI 7200/7500/8500/9500 family.
- Open questions: hardware timing versus emulated time (`UNKNOWN`); live check of `SetKernelSchedulingInfo` (moving the timeslice threshold) — not yet exercised.
