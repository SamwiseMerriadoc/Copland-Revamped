# Copland Stress Suite (CST) — Standardized 15-Test Specification

| Field | Value |
| --- | --- |
| Document ID | `CST-SPEC-1.0` |
| Milestone | Beta B3 "Piedmont" (first deliverable) |
| Date | 2026-11-30 (revised 2026-12-07: `pm7100` added, §3.1) |
| Target | Copland D11E4 (June 1996) on DingusPPC `pm7500` (OF 1.0.5), `pmg3dt` (OF 2.0f1) and `pm7100` (no Open Firmware) — together **"all current builds"** (§3.1) |
| Implementation | `tests/b3_stress_suite/` (guest: C99 + PowerPC + 68K machine code; firmware: IEEE 1275 Forth) |
| Status | Implemented; live verification record in §7 |

The CST replaces the B2-S 13-stage host-driven stress matrix as the project's standard stability
gate. Every test runs **inside the machine** in one of the platform's own languages:

* **Firmware layer** — IEEE 1275 Forth, executed by Open Firmware at the `0 >` prompt.
* **Kernel, protection and service layers** — freestanding C99 and PowerPC assembly, compiled to a
  PEF code fragment and launched by Copland itself as a PowerPC application from
  `Mac OS Folder:Startup Items`, calling the D11E4 microkernel and Toolbox directly through CFM.
* **Blue Box layer** — hand-assembled MC68000 routines executed by Copland's 68K emulator through
  Mixed Mode.

The host only boots the machine, types the Forth, and records what the guest reports.

## 1. Terminology: "Blue Box" and "primary system"

No Copland *document* uses the term "Blue Box", but D11E4's own system libraries do use the
"Blue"/"NonBlue" split internally (`System Libraries` contains `FrameBufferBlue`,
`SOMNonBlueSupportLib`, `StringCompareNonBlue`, `TextCommonNonBlue`, `TimeObjectsLibNonBlue`, and
KernelCore exports a `blue_exception_handler` — VERIFIED 2026-11-30). In this suite it means the
**cooperative Mac OS environment**: the 68K-compatible application world (Toolbox, Mixed Mode, 68K emulator) whose
applications share one cooperative address space. The **primary system** is the microkernel and its
privileged/server address spaces and system-owned areas. Copland documents that cooperative
applications are *not* protected from each other (Technical Overview 1995, memory section), so
CST checks the boundary that *is* promised: cooperative code (PowerPC or 68K) must not be able to
read user-excluded memory, write user-read-only memory (including system code), or reach
supervisor-only areas. *(Mapping of "Blue" to the cooperative environment: STRONGLY SUPPORTED by
the library naming above; owner confirmation requested in §8.)*

## 2. Test catalogue

| ID | Layer | Title | Method (summary) | Pass criteria |
| --- | --- | --- | --- | --- |
| CST-01 | Firmware (Forth) | Firmware RAM integrity and allocator churn | 256 `alloc-mem`/`free-mem` cycles of 64 KiB; exhaust the OF heap in 64 KiB blocks under `catch`; five patterns per block (0, ~0, A5…, 5A…, address-in-address); free and exhaust again | no allocation failure or drift; 0 mismatches; refill count == first count |
| CST-02 | Firmware (Forth) | Device tree integrity sweep | walk every node (`child`/`peer`) and property 16 times; required nodes; CPU node by `device_type`; `/memory` `reg` total | identical totals on all sweeps; required nodes present; ≥1 CPU; `/memory` total == booted RAM |
| CST-03 | Kernel | Areas: churn, exhaustion, recovery | 200 × `CreateArea`/`DeleteArea` (64 KiB, zero-fill, guards); 1 MiB areas until refusal or 512 MiB cap; cross-talk check; release; recreate | no churn errors; zero-fill intact; ≥16 areas; no cross-talk/delete errors; recovery succeeds |
| CST-04 | Kernel | Task storm | 4 waves × 16 preemptive tasks × 20 000 `IncrementAtomic`; completion via **kernel termination notifications** (event group) | every task's exit notification arrives; shared counter exact |
| CST-05 | Kernel | IPC | port + object + server task; 400 `SendMessageSync` by value (1–1024 B, PRNG content) with checksummed replies; stop message; send to deleted object; empty-port receive timeout | 0 errors, all replies exact, server served 400; stale send fails; timeout == `kernelTimeoutErr` |
| CST-06 | Kernel | Synchronization | event-group set/clear/read/any/any-clear + timeout; 4 producers × 500 `NotifyKernelQueue` consumed in order; 4 tasks × 2000 CAS-spinlock-protected non-atomic increments | all semantics correct; 2000 entries, per-producer order kept; 0 lost updates |
| CST-07 | Kernel | Timers and software interrupts | 10 × `DelayFor(20 ms)`; one-shot `SetTimer`; cancelled timer must not fire; 24-timer storm; 200 persistent software-interrupt round trips | delays within bounds; notifications arrive/do not arrive as specified; 200/200 SWI |
| CST-08 | Protection | Exception handling robustness | 3 rounds × illegal instruction, `tw 31,0,0`, user-mode `mfmsr` under an installed task exception handler | 9 faults of the exact kinds recovered |
| CST-09 | Protection | Memory access levels | own area RW → user RO → user excluded → RW → delete; loads/stores probed at each level; `CheckUserAccess` | ReadOnly/Excluded/Unmapped exceptions exactly as specified; data intact |
| CST-10 | Protection | Guards, code protection, stack overflow | loads/stores beyond both guard ranges; value-preserving write to system code found through CFM (`Debugger:LLDebugStr`, `InterfaceLib:NewPtr`); child task with 32 KiB stack recursing until overflow | guards fault; system code not writable; the child dies alone (termination notification) and the suite continues |
| CST-11 | Protection | Address-space isolation | `GetAddressSpacesInSystem`; enumerate every area of the cooperative space, compare declared user access with `CheckUserAccess` and enforce it with probes (≤48 areas); supervisor-only area; `CreateAddressSpace`; `InterspaceBlockCopy` from a foreign space | current space listed; 0 inconsistencies; every probe faults as declared; supervisor-only area unreachable; destination canaries intact |
| CST-12 | Services | Memory Manager / temp memory / kernel pool | `NewPtr` until `memFullErr`, verify, fragment-free, compact; 64 handles grown to 16 KiB with neighbours locked; 8 × 1 MiB `TempNewHandle`; 2000 `PoolAllocateDefault` (clear) | exhaustion reported as `memFullErr`; 0 corrupt words; FreeMem recovers; pool blocks cleared/aligned/released |
| CST-13 | Services | File system | 1 MiB file vs. RAM shadow; 200 random 512 B rewrites; full read-back; `SetEOF` truncate; read across EOF; 100-file create/write/delete churn | 0 mismatched bytes; EOF semantics exact (`eofErr`, short count); 0 churn errors |
| CST-14 | Blue Box | 68K emulation and Mixed Mode | 2000 PPC→68K calls; 68K loop (~1 M emulated iterations); 500 PPC→68K→PPC round trips via a routine descriptor; 100 `_TickCount` A-traps from 68K | all results exact; A-trap ticks bracketed by native `TickCount` |
| CST-15 | Blue Box | 68K access to protected memory (**revised 2026-12-01**, owner-approved F-24 re-scope §4) | **(i)** each 68K access runs in a 68K routine that installs its own bus-error handler at vector `0x8` for that access, as a native System 7.5.5 program does (no native handler armed): 68K store/load to own RW area (coherence with native view); load and store on a user-RO area; load/store to a user-excluded area; value-preserving write to system code; load from a supervisor-only area; Mixed Mode sanity after the faults. **(ii)** "CST Fault Helper" (68K `APPL`/`CSTF`) is installed in Startup Items, so the Finder launches it; it idles in `WaitNextEvent` until CST Runner creates `Startup Items:CST Go`, then takes **one unhandled** 68K bus error with the system's vector `0x8`; the host harness checks the screen at the `CST-15 ALERT-CHECK` marker and clicks OK | (i) baseline coherent; every protected access reaches the program's handler as exactly one bus error with a format-`$B` frame, vector offset 8, and the accessed address as fault address; vector `0x8` restored; protected data unchanged; 68K calls still exact. (ii) the helper is launched by the Finder, then ends alone; the Finder shows "…has unexpectedly quit, because an error of type 1 occurred" (stop icon + "type 1" text line matched against `tests/b3_stress_suite/reference/`), the alert dismisses, the Finder and CST Runner keep running, final 68K/memory sanity exact |

Order is part of the standard: kernel → protection → services → Blue Box, so the riskiest probes
(exceptions taken inside 68K emulation) run last.

**CST-15 revision (2026-12-01).** Until then CST-15 expected CST Runner's *native* task exception
handler to recover a 68K fault. Under the B3 compatibility definition (7.5.5 programs must behave as
on a native machine), a 68K fault belongs to the 68K world: a 68K program sees it at its own vector
`0x8`, and an unhandled one ends that program with the Finder's "unexpectedly quit" alert. The
revision was approved by the owner with the F-24 re-scope
(`research/findings/F24_Rescope_Native_7.5.5_Exception_Semantics.md` §4, §6). Part (ii) needs the
host harness: `run_cst.py` installs the helper in Startup Items (a Finder `odoc` Apple event from CST
Runner was tried first: the D11E4 Finder replies `errn` 0 for an alias or FSSpec direct object but
launches nothing, runs `20261201_163235`, `20261201_163557`) (`tests/b3_stress_suite/guest68k/`, built by `build.sh` with GNU binutils for m68k) and turns CST-15 into FAIL if the alert check fails.

## 3. Reproducible execution

Prerequisites (local, never committed): the D11E4 B3 golden images
(`assets/disk-images/copland_b3_piedmont_256mb_{pm7500,gossamer}.img`, produced by
`tools/image-analysis/b2s_golden_patcher.py`), the machine ROMs, the patched DingusPPC build, a
`powerpc(64)-linux-gnu` cross GCC, and hfsutils.

```bash
# full suite (firmware + 13 in-guest tests), one boot
python3 tests/b3_stress_suite/run_cst.py --machine pm7500
python3 tests/b3_stress_suite/run_cst.py --machine pmg3dt
python3 tests/b3_stress_suite/run_cst.py --machine pm7100   # CST-01/02 reported N/A (§3.1)
# isolation run of selected in-guest tests (writes a "CST Plan" file into Startup Items)
python3 tests/b3_stress_suite/run_cst.py --machine pm7500 --only 14 15 --no-firmware
```

The run directory (`build/b2s_stress_env/runs/<timestamp>_cst_<machine>_<plan>/`) receives
`cst_report.json` (verdict, per-test results, Rule-14 classification of nub traffic, firmware
transcript, and the guest-written `CST Results` file read back from the scratch image), the harness
`result.json`, and a final screenshot. The golden image is never modified (Rule 15).

### 3.1 Machines covered — "all current builds"

When the project owner asks for a CST run (or any test batch) on **"all current builds"**, the batch
covers **every machine in this table**, one full `run_cst.py` run per machine. It is one machine at a
time (never two emulators at once). A batch passes only if every machine's run ends `VERDICT PASS`.
When a machine is added to the project, add it here; from then on it is part of "all current builds".

| `--machine` | Emulated Mac | Default image (local, never committed) | ROM | RAM at `--ram-mb 128` | CST-01/02 |
| --- | --- | --- | --- | --- | --- |
| `pm7500` | Power Macintosh 7500 (TNT, MPC601, OF 1.0.5) | `assets/disk-images/copland_b3_piedmont_256mb_pm7500.img` | `1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM` | 128 MB | run (Forth at `0 >`) |
| `pmg3dt` | Beige Power Macintosh G3 (Gossamer, MPC750, OF 2.0f1) | `assets/disk-images/copland_b3_piedmont_256mb_gossamer.img` | `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM` | 128 MB | run (Forth at `0 >`) |
| `pm7100` (added 2026-12-07) | Power Macintosh 7100/80 (PDM, MPC601, NuBus) | `assets/disk-images/copland_b3_piedmont_256mb_pm7100.img` | `1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM` (from `assets/rom/` or the workspace `Old_World_Mac_Roms/4MB ROMs/`) | 64 + 64 MB SIMMs + 8 MB on the board = 136 MB (the real 7100/80 maximum) | **N/A** — the PDM ROM has no Open Firmware |

**pm7100 specifics.**

* **Image.** The pm7100 image is not produced by the golden patcher. It is derived from the current
  `pm7500` golden by the 7100 image builder, which needs your own Mac OS 7.5.5 disk image:
  `tools/scripts/build_pm7100.sh assets/disk-images/copland_b3_piedmont_256mb_pm7500.img <7.5.5 disk image> assets/disk-images/copland_b3_piedmont_256mb_pm7100.img`.
  The builder ([`tools/host/pm7100disk`](../../tools/host/pm7100disk/README.md)) adds the SCSI driver
  partition, two `System` resources and the Mac OS Loader settings; the F-26/F-27 fixes come with the
  `pm7500` golden. Its source is in the repository; the Apple inputs and the images are never
  committed. **Rebuild the pm7100 image every time the `pm7500` golden is promoted**, before the "all
  current builds" CST batch; otherwise the 7100 runs an older Copland than the other two machines.
* **Boot.** The ROM boots the disk directly (SCSI driver → boot blocks → Mac OS Loader). The harness
  therefore does not wait for an Open Firmware prompt, sends no boot words, and goes straight to the
  desktop wait. `run_cst.py` marks CST-01/02 `N/A` in `cst_report.json` (`not_applicable`) and does
  not count them as missing; a pm7100 run passes on CST-03..15 alone.
* **RAM.** `--ram-mb` is the SIMM total and must be 64 (32 + 32) or 128 (64 + 64); the board's
  8 MB is always added. Other values are refused.
* **Emulator.** Needs the patched DingusPPC with the permanent pm7100 fixes in
  `tools/scripts/dingusppc_copland.patch` (AMIC native interrupt mode, PDM SIMM slot layout).

**Determinism.** All in-guest workloads use a fixed-seed xorshift32 PRNG; sizes, contents and
offsets are identical on every run. Timing values are reported, and only coarse bounds are
asserted (§2).

## 4. Guest runtime contract (`tests/b3_stress_suite/guest/`)

* `CST_Main` (PEF main) logs `SUITE BEGIN`, loads the optional `CST Plan`, opens `CST Results`,
  runs each enabled test (`<id> BEGIN …` / `<id> RESULT PASS|FAIL|SKIP …`) and ends with
  `SUITE END pass= fail= skip=`. Telemetry goes through `LLDebugStr` → TLLNub `0x0451`.
* Fault recovery: `CST_TRY` installs `CST_ExceptionHandler` **only while a probe is armed**. The
  handler rewrites the exception image to resume at the `cst_setjmp` point and returns `noErr`.
  Telemetry is never emitted while the handler is installed (`LLDebugStr` is a `tw 28,r1,r1` trap
  that a task handler would receive first — VERIFIED).
* Probes on memory the suite does not own are non-destructive: excluded areas are only read;
  read-only areas are written with the value just read, and only when RAM-backed.
* Expected unhandled exceptions (CST-10 stack overflow) are bracketed by `EXPECT …` /
  `EXPECT-END` lines naming the task, so the host can separate them from real failures.
* Kernel-invoked callbacks (exception handler, task entry, software-interrupt handler, Mixed Mode
  callback) are exported and referenced through data pointers (elf2pef turns those into TVects).
* Build constraints (elf2pef v3.3): `-fno-jump-tables`, no function-pointer tables, no 64-bit
  division, no struct-by-value arguments across CFM (struct *returns* use `-maix-struct-return`).

## 5. Host ↔ Low-Level Nub protocol (VERIFIED by D11E4 KernelCore disassembly, 2026-11-30)

| Fact | Evidence |
| --- | --- |
| Each guest notification is a transaction: `TNubPacket::DoNubTransaction` (KernelCore code+0x4a680) waits for a reply; **even** seq = host command (ignored while waiting); **odd** seq must equal the request seq (else −27130) and be type 2 (else −27139); type 1 = NAK/resend | disassembly code+0x4a8a0..0x4a994 |
| A second ACK for a retransmitted packet stays queued and fails the *next* transaction (−27130); the kernel then reports that `LLDebugStr` trap as "Unhandled task exception … kTrapException" | live runs 20261130_112105 / 112415; fix: ACK each seq once (`copland_stress_env.py`) |
| First-chance task exceptions go to the nub as `TaskHalted` (packet 1101 = `0x044d`, `TNubClient::TaskHalted`, code+0x44808) from `RunExceptionHandler` → `SendExceptionToDebugger` when the task's `debuggable` byte (TCB+545, set by `SetTaskDebuggability` via `_DSRegisterDebuggerSync`) is set | code+0xc1d0..0xc270, 0x96a8, 0x97b4 |
| ACK → the task stays halted for debugger commands; Continue (cmd 105) → "handled", resumes at the faulting PC (re-executes it); a seq-matched **non-ACK** reply → transaction fails → the kernel treats the debugger as declining and runs the task's own handler | live runs 20261130_114343 (ACK only: task held), 20261130_114512 (ACK + Continue: 18 TaskHalted re-executions in 0.5 s), 20261130_114658 (no reply: nub blocks after 2 sends), 20261130_114918 (decline: CST-08/09 PASS) |
| Opcode map (TLLNub vtable at KernelCore data+0x95c8): 2 AckException, 3 SendVersion, 100 ListProcessTasks, 101 TaskInfo, 102 ReadRegisters, 103 WriteRegisters, 104 Step, 105 Continue, 106/107/108 Set/Clear/ClearAll TaskBreak, 109 Suspend, 110 Resume, 111 KillTask, 112 ListMProcessTasks, 201 ReadMemory, 203 SearchMemory, 204 WriteMemory, 205–207 Team breaks, 208 KillTeam, 209 BreakOnDataAccess, 210 FindEmbeddedSymbol, 300–318 process/library/symbol queries, 400 SystemInfo, 401/402/408 Nub extensions, 403 SwitchDebuggers, 404 ResetNub, 405 Escape | `TNubClient::HandlePacket` switch, code+0x456dc |

The harness now (a) ACKs and Continues each guest sequence number exactly once, (b) paces nub
replies like all other serial writes, and (c) with `decline_task_exceptions` hands `0x044d` to the
task's own handler. Since 2026-11-30 (F-23 harness work) it does so the way Power Mac Debugger's
"Propagate Exception" does: ACK + op 105 Continue with final `W` = 1. KernelCore `LLNubMain` then
replies and returns "not handled" (code+0x30108..0x3013c, VERIFIED). The earlier seq-matched type-0
"declined" reply remains available as `--task-exception-reply decline`. B2-S default behaviour
(ACK only; a halt is the failure signature) is unchanged.

## 6. Firmware quirks found while writing CST-01/02 (VERIFIED on OF 1.0.5, pm7500)

* `0 0 u.r` hangs the firmware; `5 3 u.r` zero-pads (`005`). CST prints with `u.`.
* `alloc-mem` **throws −13** (not "returns 0") for requests ≥ 128 KiB and on heap exhaustion; the
  OF heap yields 8 × 64 KiB (both machines).
* `next-property` never returns false: after the last property it returns a zero-length name
  (flag true), then wraps to the first property. CST treats a zero-length name as the end and caps
  every loop.
* `h#` inside a colon definition is not usable as a literal prefix (CST avoids it).
* Old-World OF 1.0.5 has no `/cpus` node (the CPU is `/PowerPC,60x` at the root); CST finds CPUs
  by `device_type`.

## 7. Verification record

Results are recorded only from completed runs; nothing in this document is projected.

| Machine | Image | Run | CST-01..14 | CST-15 | Nub halts (declined) | Unexpected |
| --- | --- | --- | --- | --- | --- | --- |
| `pm7500` (OF 1.0.5) | `copland_b3_piedmont_256mb_pm7500.img` (scratch copy) | `20261130_163914` | PASS | FAIL (F-24) | 132 (132) | 1: `kIllegalInstructionException` @ `0x6F306E44` = `Emulator:RunEmulator+0x43C` |
| `pmg3dt` (OF 2.0f1) | `copland_b3_piedmont_256mb_gossamer.img` (scratch copy) | `20261130_165054` | PASS | FAIL (F-24) | 132 (132) | 1: `kIllegalInstructionException` @ `0x7B2BCE44` = `Emulator:RunEmulator+0x43C` |
| `pm7500` | B3 + F-23 (`43795141…`), **op 105 `W` = 1** | `20261130_182806` | PASS | FAIL (F-24) | 132 (132 propagated) | 1: `kIllegalInstructionException` @ `0x6F312E44` = `Emulator:RunEmulator+0x43C` |
| `pmg3dt` | B3 + F-23 (`178327e8…`), **op 105 `W` = 1** | `20261130_184951` | PASS | FAIL (F-24) | 132 (132 propagated) | 1: `kIllegalInstructionException` @ `0x7B2BCE44`; report rebuilt from saved run data after the final screenshot hung (see F-23 deep dive §4) |
| `pm7500` | B3 + F-24 promoted (`d9f05ca3…`), **CST-15 revised** | `20261201_164300` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pmg3dt` | B3 + F-24 promoted (`6d8c77ce…`), **CST-15 revised** | `20261201_164506` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7500` | B3 promoted 2026-12-06 (`af44b020…`: 68K compatibility, F-25, BlockStorageServer rebuild, type-select fix) | `20261206_121521` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pmg3dt` | B3 promoted 2026-12-06 (`aa14d268…`) | `20261206_121714` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pm7100` | pm7100 image from the `af44b020…` pm7500 golden (`052b894f…`), **harness check `--only 3`, not a full run** | `20261207_012042` | CST-01/02 N/A; CST-03 PASS; CST-04..14 not run | not run (SKIP) | 0 (0) | 0 |
| `pm7500` | B3 promoted 2026-12-07 (`cd70858f…`: FBB-7, FBB-8, F-26/F-27, ResEdit refNum shim) | `20261207_093753` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pmg3dt` | B3 promoted 2026-12-07 (`ba449fb4…`) | `20261207_093943` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pm7100` | pm7100 image from the `cd70858f…` pm7500 golden (`6a74dfa9…`), **first full run** | `20261207_094132` | CST-01/02 N/A; CST-03..14 PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7500` | B3 promoted 2026-12-07 night (`83b9a155…`: F-28 4+3 MB, F-29, per-model GestaltHardware; emulator `88503546…` from the updated patch) | `20261207_222520` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pmg3dt` | B3 promoted 2026-12-07 night (`38e47c13…`: F-28 3+2 MB, F-29) | `20261207_222714` | PASS | **PASS** | 72 (72 propagated) | 0 |
| `pm7100` | pm7100 image from the `83b9a155…` pm7500 golden (`4a639a07…`, F-28 stripped, F-29 kept) | `20261207_222904` | CST-01/02 N/A; CST-03..14 PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm6100` Performa 6110CD (PDM, 60 MHz; B4 model row) | pm7100 golden (`c617c994…`) | `20261211_112746` | CST-01/02 N/A; CST-03..14 PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm8100` 8100/80 (PDM; B4 model row) | pm7100 golden (`c617c994…`) | `20261211_112845` | CST-01/02 N/A; CST-03..14 PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7200` 7200/75 (OF 1.0.5; B4 model row) | pm7500 golden (`aa291f15…`) | `20261211_112943` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm8500` 8500/120 (OF 1.0.5; B4 model row) | pm7500 golden (`aa291f15…`) | `20261211_113136` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm9500` 9500/120 (OF 1.0.5; B4 model row) | pm7500 golden (`aa291f15…`) | `20261211_113330` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7500` | pm7500 golden (`aa291f15…`); CST runner installed by the `sh` port `hfs_install_app.sh` (ADR-0009 Phase 1 gate) | `20261211_113619` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7500` | pm7500 golden (`aa291f15…`); all-current-builds evening batch, first under run retention | `20261211_171922` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pmg3dt` | gossamer golden (`055017bc…`); all-current-builds evening batch, first under run retention | `20261211_172118` | PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |
| `pm7100` | pm7100 golden (`c617c994…`); all-current-builds evening batch, first under run retention | `20261211_172311` | CST-01/02 N/A; CST-03..14 PASS | **PASS** (alert check PASS) | 72 (72 propagated) | 0 |

The first `pm7100` row (`20261207_012042`) checked the harness only (boot without Open Firmware,
telemetry, N/A handling, results read-back). The 2026-12-07 batch (`20261207_093753`,
`20261207_093943`, `20261207_094132`) is the first full CST on all current builds.

The 2026-12-11 model rows (128 MB, emulator `88503546…`, git `3c3ad7c`; working tree dirty from the 8100 run on,
with that day's uncommitted B4 edits) are the first full CST per B4 machine family: two PDM boards
(no Open Firmware, so CST-01/02 are N/A) on the pm7100 image and three OF 1.0.5 boards on the pm7500 image. The
2026-12-07 model runs were HWP identity probes, not CSTs.

The 2026-12-11 evening batch (`20261211_171922`, `20261211_172118`, `20261211_172311`; 128 MB, emulator
`88503546…`, git `f7017dd`) is the CST batch on all current builds (`pm7500`, `pmg3dt`, `pm7100`) and the
first run under the run-retention policy ([test strategy](test-strategy.md) item 7): each `cst_report.json`
records the source-image SHA-256 under `provenance` (matching the on-disk goldens at that time —
`aa291f15…` / `055017bc…` / `c617c994…`; the goldens after the 2026-12-16 FBB-12 promotion were
`02ecfbb1…` / `fae4d579…` / `db42664a…`, after the 2026-12-19 B4 batch-1 promotion `96f4614d…` / `b9917d6f…` / `1126d895…`, after batch 2a the same evening `86635e03…` / `1b058230…` / `20ca8604…`, after batch 2 on 2026-12-20 `76b242e7…` / `6b13605c…` / `805e84e0…`, and after batch 3 on 2026-12-21 `78069901…` / `e46e7b24…` / `ecbb7cc2…`, and after batch 4 the same day `460e1f16…` / `77dc4083…` / `940607f8…`, and after batch 5 that evening `1a2dc286…` / `6a86854f…` / `db9fa8a1…`, and after batch 6 that night `6c128f5b…` / `8fd33185…` / `fd3fea80…`, and after batch 7 on 2026-12-22 `6f0e4e59…` / `2c73e4a1…` / `eabd3a12…`, and after batch 8 the same morning `21bbbf5e…` / `6077e0a5…` / `337f4df8…`, and after batch 9 three hours later `e90a158b…` / `033a1349…` / `2f8414ac…`, and after batch 10 the same day `93b7166b…` / `e8a24c87…` / `70b8150f…`, and after batch 11 the same day `6bf1206f…` / `44ca025e…` / `69bcf9c7…`, after batch 12 on 2026-12-23 `c8dacc91…` / `9be7e55b…` / `bc79a2a4…`, after batch 13 the same day `f9d2fe16…` / `bbb12662…` / `fdf46622…`, and after batches 14 and 15 the same day `f5bff485…` / `c9b4fb4c…` / `d76142f9…`, and after batch 16 on 2026-12-24 `dbe81e10…` / `4a6fc618…` / `1c8acde4…`, and after batch 17 the same day `252dffd0…` / `6c10f842…` / `ea4a6636…`, and after batch 18 the same day `3ca09ba8…` / `909633cb…` / `f645cfd9…`) and the post-run disk SHA-256 with `deleted: true`; the run folders
keep no disk images. `pm7500`
and `pmg3dt` PASS CST-01..15; `pm7100` PASSes CST-03..15 (CST-01/02 N/A, the PDM ROM has no Open Firmware).
All three: 72/72 propagated nub halts, 0 unexpected, CST-15 alert check PASS, `suite_end_seen`.

Reports: `build/b2s_stress_env/runs/<run>/cst_report.json`. Earlier bring-up runs are listed in
`documentation/progress/development-log.md` (2026-11-30).

## 8. Documentation gaps (requested from the project owner)

The suite was built from the D11E4 developer-CD documentation plus D11E4 machine code. The
following could not be found locally or online and are needed to raise the marked items from
STRONGLY SUPPORTED/UNKNOWN to VERIFIED:

1. **D11E4 SDK C headers** (Universal Interfaces for Mac OS 8 / Copland: `Kernel.h`,
   `Exceptions.h`, `Messages.h`, `Timing.h`, `Pools.h`, `DriverSynchronization.h`,
   `MixedMode.h`, `CodeFragments.h`). Would confirm: the `KernelNotification` layout ("To Be
   Provided" in the D11E4 *Microkernel* book; CST uses the 1995 D9 layout, consistent with D11E4
   kernel code), event-group/pool/atomic prototypes (absent from the D11E4 book; taken from D9 and
   verified at D11E4 call sites), `AreaInformation.backingBase` width, and the many function results
   marked "To Be Provided".
2. **Power Mac Debugger / TLLNub host protocol documentation** (or the Copland-era Power Mac
   Debugger application): the official way for a host debugger to *pass* a first-chance exception to
   the task. CST's "declined" reply is derived from `DoNubTransaction` behaviour, not from a document.
   **Answered 2026-11-30** from Power Mac Debugger 2.1d13 (D11E4 CD): "Propagate Exception" sends
   opcode 105 (Continue, request `L{LLD}W`) with the final `W` = 1; "Run" sends `W` = 0 (VERIFIED, see
   `research/findings/Power_Mac_Debugger_2.1d13_Host_Protocol.md` §5). The CST "declined" reply works
   but is not Apple's mechanism. **Done 2026-11-30:** the harness now sends 105/W=1 by default; full
   CST re-runs on both machines match the type-0 baseline exactly (runs `20261130_182806`,
   `20261130_184951`).
3. **Copland policy for application code sections.** Partly answered by CST-10: a value-preserving
   write to the CST Runner's own code section raises `kReadOnlyMemoryException` (area `1C26B`,
   pm7500, run 20261130_125336) — application code is mapped user read-only (VERIFIED for this
   application). The documented policy (all applications? resources? `CODE` 68K segments?) is still
   wanted.
4. **Apple Open Firmware 1.0.5 / 2.0f1 command reference** to document the §6 quirks against the
   vendor's own specification.
5. **Confirmation of the intended meaning of "Blue Box"** for Copland (§1).
