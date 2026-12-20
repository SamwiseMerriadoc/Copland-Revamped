# B4 Whole-System Test Suite: Design (draft)

| Field | Value |
| --- | --- |
| Document ID | `WSS-DESIGN-2026-12-19` |
| Status | **ADOPTED, 2026-12-19 ([ADR-0012](../decisions/architecture-decision-records/ADR-0012-whole-system-test-suite.md)).** The owner accepted all eight open recommendations of §7 (decision 4 was already decided) and then adopted the suite. Being built in the order of §5.1: step 0 is done (2026-12-20); nothing runs in the emulator yet. |
| Date | 2026-12-19 |
| Author | Claude (Fable); reviewed by Claude (Opus) 2026-12-19: owner decisions of that evening applied, trap-probe evidence corrected |
| Asked by | Owner, 2026-12-19: "is it prudent to have the Fable Model produce a new and more strenuous set of standardized tests meant \[to\] test every single aspect of the operating system, from kernel to GUI interactions, software usage, etc?" |
| Machines | "All current builds": `pm7500`, `pmg3dt`, `pm7100` ([CST specification](CST_Suite_Specification.md) §3.1) |
| Builds on | [CST specification](CST_Suite_Specification.md), [7.5.5 comparison plan](B3_Native_7.5.5_Comparison_Plan.md), [isolation and soak design](B4_Isolation_and_Soak_Design.md), [test strategy](test-strategy.md), [ADR-0009 remaining-Python plan](../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md) |
| Working name | Whole-System Suite, **WSS**; test IDs `WS-<family>-<nn>`. The name is the owner's to change (§7). |

Evidence classes ([AGENTS.md](../../AGENTS.md) rule 2): `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. In this document `VERIFIED` means "read today in the cited file". No test was run for this design. Every time figure is an **estimate**, with its basis in §2.

## 1. Short answer

Yes, it is prudent. But a larger CST would not help. The CST tests the kernel, protection, two Toolbox managers and the 68K path with inputs we wrote ourselves. Today's failures came from somewhere else: from **inputs other people wrote** (programs, their resources, their arguments).

- The CST passed on all three builds on 2026-12-19 (runs `20261219_205923_cst_pm7500_all`, `20261219_210115_cst_pmg3dt_all`, `20261219_210306_cst_pm7100_all`; each `cst_report.json` reads verdict PASS, nothing missing, nothing failed) (`VERIFIED`).
- The ten failures numbered that day (F-30 … F-34, FBB-13 … FBB-17) all trace to real programs or to a program's crash, not to a CST result ([ledger](../failures/LEDGER.md), [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §1, §3, §5, §7, [Chooser findings](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md)) (`VERIFIED`).

So the design is ten test **families** of different kinds, in three tiers by cost. The CST stays as it is: the two-minute gate.

## 2. Timing basis for all estimates

| Fact | Source | Class |
| --- | --- | --- |
| A full CST takes about 2 minutes per machine | The three run IDs above start 1 min 52 s and 1 min 51 s apart, run back to back | `STRONGLY SUPPORTED` (spacing of run IDs, not a measured duration) |
| A boot plus one in-guest probe takes about 1 minute | [RAM limits record](Model_RAM_Limits_2026-12-19.md) §2: consecutive run IDs 51 to 62 s apart | `STRONGLY SUPPORTED` |
| One scripted program session takes 2 to 3 minutes | [F-31 deep dive](../failures/F-31_pm7100-disk-copy-dctl-range.md) §4: runs `20261219_203430` and `20261219_203644`, 2 min 14 s apart. The task brief gives the same range | `STRONGLY SUPPORTED` |
| A launch batch of 7 programs takes about 19 minutes per machine | [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §5: runs `170103`, `172021`, `173958` | `STRONGLY SUPPORTED` |
| One emulator at a time; boot only with 3 GB available, in a `MemoryMax=3G` scope | Workspace `START_HERE.md`; [tests/b3_lunub/README.md](../../tests/b3_lunub/README.md) | `VERIFIED` |

"Machine-time" below means emulator wall-clock time on one machine. Three machines cost three times as much, one after the other.

## 3. Coverage matrix

What each existing suite covers today, layer by layer. "CST" is CST-01 … CST-15. "CMP" is the 7.5.5 comparison A-01 … A-10. "ISO/SOAK" is designed and approved in scope, but not built. "Records" are one-off studies, not standing tests.

| # | Layer or subsystem | Covered today (`VERIFIED` in the cited file unless marked) | Gap | Failures that fell in the gap |
| --- | --- | --- | --- | --- |
| 1 | **Boot, Open Firmware** | CST-01/02: firmware allocator and device tree, on `pm7500` and `pmg3dt`; N/A on `pm7100` ([CST spec](CST_Suite_Specification.md) §2, §3.1). Record: 14 model setups boot at smallest and largest RAM, boot only ([RAM limits](Model_RAM_Limits_2026-12-19.md)). Record: five forced stops, `pm7500` ([forced stops](Play_Disk_Forced_Stops_2026-12-19.md)) | No standing boot test of end-user images. No boot matrix in any gate. Restart and Shut Down are not in a gate. `pm7100` has no test below the kernel | F-28, F-29 (found by RAM size, not by a suite) |
| 2 | **NuKernel: areas, tasks, IPC, synchronization, timers** | CST-03 … CST-07 ([CST spec](CST_Suite_Specification.md) §2). Research probe MTP-01 … 05, not a gate ([tests/mt_probe/README.md](../../tests/mt_probe/README.md)) | Valid arguments only, apart from one stale send (CST-05). No sweep of bad IDs or bad pointers. No ID-space exhaustion. Minutes, not hours (SOAK is designed) | F-29 (kernel lock IDs ran out) |
| 3 | **Memory protection, address-space isolation** | CST-08 … CST-11 and CST-15. The uncovered parts are listed in the [isolation design](B4_Isolation_and_Soak_Design.md) §1 | ISO-1 … ISO-6: designed, not built | — |
| 4 | **Block storage, file system** | CST-13: one 1 MiB file, 200 rewrites, EOF rules, 100-file churn ([CST spec](CST_Suite_Specification.md) §2) | One client at a time. No disk-full, locked-file or busy-file cases. No volume or drive queries. The Device Manager is not tested at all | F-27 (`PBControl`, refNum 0), F-31 (`GetDCtlEntry(0)`) |
| 5 | **Resource server (CoreResources, Resource Manager)** | Nothing in the CST. CMP A-06: ResEdit browses a System file copy ([comparison plan](B3_Native_7.5.5_Comparison_Plan.md) §5) | No test opens a resource file that Apple did not write. No malformed map, no private types | F-33 (`'lang'`), FBB-10 (shadow map) |
| 6 | **Fonts** | Nothing | Font registration runs on every resource file opened ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.4). No test feeds it a font record | F-34 (`FOND`), FBB-7 |
| 7 | **CFM and Mixed Mode** | CST-14: 2,000 PPC→68K calls, 500 round trips. CST-10 finds system code through CFM | No loader failure paths (missing library, missing symbol, weak import). No check that D11E4 exports what programs import. Only the calling conventions the CST itself uses | `NewGestaltValue` and `TEGetHiliteRgn` missing; Netscape 7.02's unresolved weak import ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §1, §4, §5) |
| 8 | **Blue Box, trap dispatch** | CST-14: 100 `_TickCount` traps. CST-15: bus errors. CMP: seven 68K programs, BusErrProbe, LaunchProbe ([comparison plan](B3_Native_7.5.5_Comparison_Plan.md) §3, §4, §8) | One trap out of the whole table. D11E4's trap table holds 528 descriptors that carry the "unimplemented" convention ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.3); which of them 7.5.5 programs use is `UNKNOWN`. No test installs a trap. No 68K program beyond the seven | FBB-1, FBB-4 (selectors), FBB-14 (`$ABF9`), FBB-15, FBB-16, FBB-17 |
| 9 | **Toolbox managers** | CST-12: Memory Manager, temporary memory, kernel pool. CST-13: File Manager. CMP A-04: Gestalt as TattleTech shows it | No direct test of QuickDraw, Window, Menu, Dialog, Control, TextEdit, Scrap, Apple Events, Gestalt, Device, Sound, Process, Alias, Drag or printing. The B2-S suites reached some of these through the Finder; the owner decided on 2026-12-19 to remove them (ADR-0009 group A2) | F-01, F-04, F-32 (Apple Event descriptor), FBB-2, FBB-3, FBB-5, FBB-11 |
| 10 | **Finder** | CST-15 (ii): the Finder launches a helper and shows the "unexpectedly quit" alert. Record: one menu-bar sweep on `pm7100` and `pm7500`; `pmg3dt` not swept ([menu sweep](Menu_Bar_Sweep_2026-12-15.md)) | No Finder test in any gate. Alias, Get Info, copy, Trash and bundle reading are not tested | F-02, F-27, F-32 (alias crash), F-33 and F-34 (the Finder reading a program's bundle) |
| 11 | **Input and display** | CMP sets 256 colours per run. B2-S STRESS-06 and STRESS-07 covered input flood and depth switching ([archived ledger](../archive/testing/B2S_Standardized_Stress_Failure_Ledger_to_2026-12-17.md)); proposed for removal | No current test. The only screen check in a gate is the CST-15 alert | F-19, F-26, FBB-13 (dead window stays drawn) |
| 12 | **Networking** | Nothing. `pm7500` and `pmg3dt` have no working port in the emulator; `pm7100` opens AppleTalk with no network attached ([Chooser findings](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md) §4) | Only the "no network" paths can be tested: every program and call must fail cleanly | F-30 |
| 13 | **End-user images: debugger off, crash log** | Matrix R1 … R5 and BSW: crash, liveness, SystemProcess, Chooser ([tests/b3_lunub/README.md](../../tests/b3_lunub/README.md)). Crash log proven on all three builds ([crash log findings](../research/findings/Crash_Log_and_Power_Debugger_2026-12-18.md) §1) | The standing gate (CST) runs on goldens. Program tests on end-user images are scratch drivers, not a suite. Whether the CST can run on an end-user image is `UNKNOWN`; the guest also writes a `CST Results` file ([CST spec](CST_Suite_Specification.md) §3), so a verdict from the disk looks possible (`HYPOTHESIS`) | Any assert froze a machine with no host ([menu sweep](Menu_Bar_Sweep_2026-12-15.md) §4) |
| 14 | **Cross-machine agreement** | The CST runs on all three. Nothing compares the machines' results with each other | A difference between machines is itself a finding, and nothing looks for it | F-31: the same call returned `'samB'` on `pm7100` and 0 on `pm7500` ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.1) |
| 15 | **Host tools, image builder** | CTest unit tests, `make toolchain-eq`, `make docs` ([test strategy](test-strategy.md) items 1, 4, 6) | Out of scope here: already gated by `make check` | — |

**The three largest gaps** (rows 5–6, 8–9 and 10–13, read together):

1. **System code that parses other people's data on every file open** (resources, fonts). Two failures that take the whole system or the Finder down; one is still open.
2. **Breadth of the programming interface**: traps, selectors, library exports, and their behaviour on edge arguments. The CST calls two managers with valid arguments.
3. **Real programs on end-user images, on all three machines**, as a standing test. This is where every failure of 2026-12-19 was found, and it is done by hand with scratch scripts.

## 4. Test families

Rules common to all families:

- **Rule 14.** Every run writes `result.json` and screenshots. LLNub `0x0451` messages are counted apart from `0x044d` task exceptions.
- **Rule 15.** Every run boots a fresh copy of its image. The 12-15 sweep saw the Chooser open on a play disk that had been used before; fresh copies did not reproduce it ([Chooser findings](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md) §4). A used disk can hide a failure.
- **Two image kinds.** Goldens (nub on: full debug messages) and end-user images (nub off). On an end-user image the only signals are the crash log, screenshots and files written by probes.
- **File reporting.** Every in-guest probe writes its lines to a file and flushes it. The host reads the file from the post-run disk. This is required for 68K probes, because 68K `_DebugStr` does not reach the host: its trap entry is 68K code that starts with `RTS` (`$4E75`), and TrapProbe's own `_DebugStr` lines never appeared in runs `20261219_205048` and `20261219_205314` (`VERIFIED`, scratch probe run `20261219_212300_fbb14tap_pm7500`, which wrote its results to a file).
- **Begin marker.** A probe writes `BEGIN <case>` and flushes before each case. If the system dies, the host knows which case killed it, reboots, and resumes with a plan that skips it. The CST's `CST Plan` file already restricts a boot to chosen tests ([tests/b3_stress_suite/README.md](../../tests/b3_stress_suite/README.md)).
- **INVALID is a result.** Three of the 12-19 bisect runs were invalid because type-to-select opened the wrong item ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §3). Every GUI step must check its precondition. A step whose precondition fails is `INVALID`, never PASS or FAIL.
- **Every numbered failure gets a case.** When a failure is cleared, one case that reproduces it joins a family. Until it is cleared, the case is listed as a known failure with its number (§7 decision 3).
- **Cross-machine rule.** A case whose result differs between the three machines is a finding, unless the difference is classified (machine identity, Open Firmware absent).

### 4.1 WS-L: link closure (host only, no emulator)

**What.** For each program in the corpus, list its PEF imports and check each one against the exports of the D11E4 fragments. PPC Testers §2 did this by hand with scratch scripts, against 664 fragments.

| | |
| --- | --- |
| Pass | Every required import of every corpus program resolves. A program with unresolved imports is listed with the first missing library and symbol, and is expected to show the loader's message in WS-P, not a crash |
| Would have caught | `NewGestaltValue`, `TEGetHiliteRgn`, the `CarbonLib`, `AppearanceLib`, `ATSUnicodeLib`, `OTInetClientLib` stops ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §1, §2, §5): all predictable without a boot |
| Machine-time | None |
| Needs | `pefdump` (C99, exists); an export table of the golden's fragments, built once per promotion; the corpus manifest (§4.3) |

It also gives metric M3 (§6) for free.

**Built 2026-12-20** (`wsscorpus links`, `make wss-links`; [step 0c findings](../research/findings/WSS_Step0c_Link_Closure_2026-12-20.md)). With decision 3 the pass rule above becomes: the prediction must agree with each row's `expect` (a program expected at the loader must have a missing required import; any other must have none). On all three goldens, 34 rows agree, 4 are not established yet, none differs. The predictions match all seven loader stops seen in earlier runs; Internet Explorer's and SoundApp's messages word for word (`VERIFIED`).

### 4.2 WS-R: resource fuzzing on file open

**Built 2026-12-20** (the in-guest way in; the Finder way in is not yet built): [tests/wss/README.md](../../tests/wss/README.md#ws-r-resource-fuzzing-on-file-open); first runs on all three builds: [findings](../research/findings/WSS_WS-R_First_Runs_2026-12-20.md).

**What.** D11E4 runs system parsers over every resource file it opens. `DetermineLocalization` reads every `'lang'` resource; font registration reads every `FOND` ([F-33 deep dive](../failures/F-33_printer-utility-lang-resource.md) §2; [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.4) (`VERIFIED`). The F-33 deep dive §5 already asks for this test.

- **Step 0, desk work** (corpus manifest done 2026-12-20: [tests/wss/README.md](../../tests/wss/README.md), 38 programs, all hashes checked; resource-type survey done 2026-12-20 as a first, static survey: [WSS step 0a](../research/findings/WSS_Step0a_Resource_Types_Parsed_On_Open_2026-12-20.md); it adds `'FONT'`, `'sfnt'`, the Finder's bundle and icon types, and the compressed-resource decompressors, and does not find `SIZE`, `vers` or `cfrg` on the open path). List every resource type that the open path and the Finder's bundle reading parse. Start from `OpenResFileCommon`, `RsrcFile_Open` and the Finder's `InstallBundle` (named in the two call chains). Known: `'lang'`, `FOND`. Everything else is `UNKNOWN` until surveyed; likely candidates are `BNDL`, `FREF`, the icon families, `SIZE`, `vers`, `cfrg` and the other font types (`HYPOTHESIS`).
- **Cases, per type.** (a) empty; (b) shorter than its header; (c) every offset field set past the end; (d) counts set to the largest value; (e) fixed-seed random bytes, as the CST's PRNG is fixed-seed; (f) a **private-data shape**: plain text, or a small record from another program's format, under the system's type. For `'lang'` and `FOND` the shapes are described in the two findings; the cases are written from those descriptions, not copied from the programs.
- **The resource map itself.** Bad type-list offset, bad name-list offset, a reference past the data, a map marked read-only.
- **Two ways in.** (1) An in-guest runner calls `HOpenResFile` and `CloseResFile` on each file. Both failures' call chains pass through `OpenResFileCommon` or `HOpenResFile`, so this reaches the same code (`STRONGLY SUPPORTED`). (2) The Finder opens the folder that holds the files, which adds its own bundle reading.

| | |
| --- | --- |
| Pass | For every file: the open returns `noErr` or an error code; no `0x044d`; no `TCoreServer` panic line; the crash log is empty; the runner reaches `SUITE END`; a known-good file still opens afterwards |
| Would have caught | F-33, F-34 (`STRONGLY SUPPORTED`: both are case (f)). The resource-map cases aim at FBB-10's class (`HYPOTHESIS`) |
| Machine-time (estimate) | 3 to 10 minutes per machine: one boot for the in-guest list, one for the Finder pass, one more per system-killing case found |
| Needs | A C99 host generator on `libcoplandhost` (`rsrc.h` builds resource forks; `hfs_write.h` exists); an in-guest C99 runner on the CST runtime. **No assets beyond the golden**: the fuzz files are synthetic, so the generator can be committed and its output unit-tested without assets (Rule 17) |

### 4.3 WS-P: program corpus sweep

**What.** Real programs: launch, use, quit, on all three machines and both image kinds.

**The corpus manifest.** One tracked text file. Per program: name, version, kind (68K, PowerPC, fat, installer), SHA-256 of both forks, where the owner's local copy lives (a path under a git-ignored folder), and the expected result. The programs themselves are never committed. The harness refuses a file whose hash does not match. A program that is absent locally is reported `SKIP (asset missing)`, loudly. The two findings documents already name 33 programs and installers by my count (7 in CMP A-01, 13 in PPC Testers §1, 6 installers in §4, 7 in §5); the bundled programs on the image add to that (their number is `UNKNOWN` to me).

**Three depths:**

| Depth | What it does | Driver needed |
| --- | --- | --- |
| **P0 launch census** | The program goes into `Startup Items` of a fresh copy, with a small **sentinel** program. After a fixed wait the sentinel lists the running processes into a file and writes a liveness marker, as `LIVENESS` does in [tests/b3_lunub/README.md](../../tests/b3_lunub/README.md). The host takes a screenshot and reads the files and the crash log from the disk | None: this is how the CST starts its runner |
| **P1 launch and quit** | P0, then Cmd-Q, then a liveness probe (Apple menu opens), then a second launch | Typing only |
| **P2 scripted use** | The CMP scenarios (A-01 … A-10) and new ones: open a document, save, reopen, print to file | Pointer and screen matching (ADR-0009 group E) |

| | |
| --- | --- |
| Pass (P0) | The program is in the sentinel's process list (or, for a program expected to stop, its expected alert matches the reference crop); liveness marker present; crash log empty; no unexpected `0x044d`; on goldens the count of `0x0451` asserts is recorded, not judged |
| Pass (P1, P2) | P0, plus: after quit the program is gone, the Finder answers the probe, the desktop region matches its pre-launch reference, the second launch passes too |
| Would have caught | FBB-15, FBB-16, FBB-17, F-31 (Disk Copy on `pm7100`), F-33, F-34 and the installers' first screens at P0. F-30 at P0 through the process list (the Chooser ends without a crash, so only "is it still running" shows it). F-32 and FBB-14 need the installers' later steps: P2. This is how all of them were in fact found, by hand |
| Machine-time (estimate) | P0: 1.5 to 2 minutes per program. P1/P2: 2 to 3 minutes. A smoke set of 8 programs at P0: about 15 minutes per machine. The full 33 at P1: about 80 to 100 minutes per machine and image kind |
| Needs | The manifest; the sentinel (in-guest C99); disk read-back of the crash log (`:Mac OS Folder:Preferences:Crash Log`); for P2 the GUI driver in C99 |

### 4.4 WS-A: API conformance probes

**What.** Small in-guest programs that call one manager each with edge and malformed arguments, and write what came back.

**The oracle.** The comparison plan's rule: a behaviour is a defect when a 7.5.5 program can observe it and it differs from the 7.5.5 references ([comparison plan](B3_Native_7.5.5_Comparison_Plan.md) §1). So each case is one of two kinds:

- **Contract case**: the documented result is known (an error code, NIL). Pass is that result.
- **Survival case**: garbage in. Pass is "no exception outside the calling program, the system stays up". A crash that 7.5.5 shows too is recorded, not counted as a Copland failure (§7 decision 6).

**First probe sets**, chosen from the failure record:

| Set | Cases | From |
| --- | --- | --- |
| A-DEV Device Manager | `GetDCtlEntry` for refNum 0, 1, −1, −128, −129, 32767; `PBControl` and `PBStatus` with refNum 0 and with unused units; every mounted volume's `ioVDRefNum` | F-27, F-31 |
| A-AE Apple Events | Descriptors whose `dataHandle` is NIL, an ordinary handle, an odd address, a disposed descriptor; `AEPutAttributeDesc`, `AESend`, coercions on each | F-32 |
| A-TRAP Trap Manager (68K) | Install a handler on an unused trap, call it, remove it; `GetToolTrapAddress` and `GetOSTrapAddress` for every trap number; dispatch-trap selectors one past the last valid one | FBB-1, FBB-4, FBB-14 |
| A-GEST Gestalt | Undefined selectors; `NewGestalt` and `ReplaceGestalt` with a program's own selector; every selector 7.5.5 defines | FBB-14 (`'cith'`), A-04 |
| A-RES Resource Manager | `GetResource` on missing types and IDs; a resource file opened twice, read-only, by two programs; `UpdateResFile` on a read-only map | FBB-10, the `ResourceFile.c` line 542 assert |
| A-FONT, A-QD, A-WIN, A-MENU, A-DLOG, A-TE, A-SCRAP, A-SND, A-PROC, A-ALIAS | One set per manager: NIL and disposed handles, zero and negative sizes, empty and inverted rectangles, a window or menu created and disposed twice | F-01, F-04, FBB-2, FBB-5, FBB-7, FBB-11 |
| A-KRN Kernel calls | Each call the CST uses, with a deleted ID, a NIL pointer and an ID of the wrong kind | F-29's class |

| | |
| --- | --- |
| Pass | Every contract case returns its documented result; every survival case ends with the system up; the three machines agree case by case |
| Would have caught | F-31 by the `GetDCtlEntry(0)` contract case, on every machine, with no program needed. F-27. F-32 (`STRONGLY SUPPORTED`: the two crashing descriptors are known shapes). FBB-14: the scratch 68K probe that proved it is this test |
| Machine-time (estimate) | 3 to 6 minutes per machine once built: the native sets in one boot like the CST, the 68K sets in a second boot |
| Needs | Native sets: the CST in-guest runtime (C99). 68K sets: assembler now (`m68k` binutils in the Podman image; the host package waits for the owner); 68K C when Track 2 of the [68K toolchain brief](../development/B4_68K_Toolchain_Research_Brief.md) exists. Hand-written 68K probes are long (`LaunchProbe.s` is 1,093 lines), so the 68K sets start small |

### 4.5 WS-D: differential runs against 7.5.5

**What.** Run the **same probe binaries** on the two 7.5.5 references and on Copland, and compare their result files line by line. The comparison plan did this for BusErrProbe (§4) and found F-24's whole shape in one table.

- **Trap census.** For every trap number: implemented or not. The method is the same on both systems: a trap is unimplemented when `_GetToolTrapAddress` / `_GetOSTrapAddress` returns `_Unimplemented`'s address. On Copland the scratch `TrapAddrProbe` showed this for seven unused toolbox traps and `$A89F` itself, all `0x75167FB0` (run `20261219_212300_fbb14tap_pm7500`, `VERIFIED`); each trap still has its own descriptor in TrapTable ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.3). Output: the list of traps that 7.5.5 has and D11E4 marks unimplemented.
- **Gestalt census.** Every selector the references answer, with its value.
- **WS-A's 68K sets**, run on all three.
- **CMP A-01 … A-10** stay as they are and become WS-P depth P2.

The references do not change. Their results are captured once per probe version and kept as text; only Copland is re-run.

| | |
| --- | --- |
| Pass | Every difference is classified (architecture, environment, emulator, machine identity, tolerated by the owner) or is a defect. Zero unclassified differences |
| Would have caught | FBB-14's class before any installer met it (`HYPOTHESIS`: depends on `$ABF9`-style private traps, which no census lists; the census lists the 528 marked traps that programs may expect). FBB-1, FBB-2, FBB-3, FBB-4: each was a trap or selector 7.5.5 has |
| Machine-time (estimate) | Copland side: 2 to 4 minutes per machine. Reference side: about 5 minutes per reference, once per probe version |
| Needs | The probes above; the reference images (local, never committed); a C99 line-diff with a classification table |

### 4.6 WS-F: fault injection

| ID | Fault | Pass |
| --- | --- | --- |
| F-1 | **A program crashes in each state**: window open, modal dialog up, file open for writing, inside 68K code, inside a preemptive task, during a resource-file open. **Three times in one boot.** | Only that program ends; the alert shows; the crash log gains exactly one correct line each time; the desktop region under the dead window equals its pre-launch reference; a second program then launches and works |
| F-2 | Disk full during a write; a locked file; a file open elsewhere | The documented error code; the volume passes `fsck_hfs` with nothing beyond the golden's known lines ([forced stops](Play_Disk_Forced_Stops_2026-12-19.md) §1) |
| F-3 | Programs launched at each machine's smallest RAM | A clean "not enough memory" result, or the program runs. No system crash |
| F-4 | Emulator killed in the middle of a write, then a boot | The next boot reaches the desktop; `fsck_hfs` as in F-2 |
| F-5 | Hardware a program expects is missing: no AppleTalk, no network | The program shows its own alert or runs without the feature. It does not vanish without a message |
| F-6 | A non-essential file is missing: a preferences file, a library only one program needs | The loader's or the program's message. No crash |

| | |
| --- | --- |
| Would have caught | FBB-12 (the cleanup ran once per boot; F-1 crashes three times). FBB-13 (the desktop-region check). F-30 (F-5) |
| Machine-time (estimate) | 10 to 15 minutes per machine |
| Needs | A crasher program with a state argument (in-guest C99; [tests/b3_lunub/README.md](../../tests/b3_lunub/README.md) has the simple form); reference crops; typing for the alert's OK button; `fsck.hfs` on the host |

### 4.7 WS-G: GUI interaction scripts

**What.** The Finder and the bundled programs, driven as a user would.

- G-1: the menu-bar sweep of 2026-12-15 as a standing script, on all three machines (it never ran on `pmg3dt`).
- G-2: Finder file work: new folder, duplicate, make alias, open the alias, Get Info, Trash, Empty Trash. These are the B2-S STRESS-03, -09 and -12 subjects, which lose their suite with group A2 (removal decided by the owner on 2026-12-19).
- G-3: every Apple-menu item and control panel: open, close.
- G-4: display depth changes; G-5: input flood (STRESS-06, -07 subjects).
- G-6: Shut Down and Restart.

| | |
| --- | --- |
| Pass | After every step: the liveness probe of the menu sweep (desktop click, Apple menu, crop compared with a reference); no unexpected `0x044d`; crash log empty; on end-user images no freeze (frame still changes) |
| Would have caught | F-30 (Chooser, on fresh copies). The Finder alias crash of F-32. The SystemProcess and Chooser-close asserts, months before play mode met them. F-27 (Get Info) |
| Machine-time (estimate) | 30 to 45 minutes per machine for G-1 … G-6. The basis is weak: the menu sweep's own duration is not recorded in its document (`UNKNOWN`); the figure assumes about 40 steps of 30 to 60 s |
| Needs | The GUI driver in C99: pointer seeking, typing, crop matching. This is the ADR-0009 group E decision (§7 decision 4) |

### 4.8 WS-K: kernel and server stress

Extends the CST's kernel block. It does not replace ISO or SOAK, which the owner made a separate suite.

| ID | Test | Pass |
| --- | --- | --- |
| K-1 | Exhaustion with recovery: create ports, objects, event groups, timers and locks until refusal | Refusal is an error code, never a panic; after release the same number can be created again |
| K-2 | Several programs at once: N copies of a worker program do file, resource and font work together | No error, no mismatch, all workers finish. (Whether Toolbox calls are legal from preemptive tasks is `UNKNOWN`, so the workers are separate cooperative programs) |
| K-3 | Open files until refusal; fill the disk, verify, delete, recover | The documented errors; free space returns |
| K-4 | Launch storm: 10 small programs launched together, quit together, five rounds | All launch; all quit; the counters of the soak design (free pages, heap free) return to within its 2 % bound |
| K-5 | A server's client dies while a request is open | The server answers the next client |

| | |
| --- | --- |
| Would have caught | F-29's class (K-1). F-33's second half, a server left dead by one bad request, is K-5's subject (`HYPOTHESIS`) |
| Machine-time (estimate) | 4 to 8 minutes per machine |
| Needs | The CST runtime; the worker program; the soak design's counters |

### 4.9 WS-B: boot and configuration matrix

- B-1: every model setup at smallest and largest RAM, with the hardware probe: the 2026-12-19 record as a standing test.
- B-2: each end-user image the patcher produces: boot to the desktop, sentinel liveness marker, crash log empty.
- B-3: Restart and Shut Down on each of the three builds.
- B-4: boot with an empty or damaged NVRAM and PRAM file.

| | |
| --- | --- |
| Pass | B-1 as in the [RAM limits record](Model_RAM_Limits_2026-12-19.md) §1. B-2 … B-4: desktop reached, marker written, nothing in the crash log |
| Would have caught | F-28 and F-29 at once (they were found by raising RAM by hand) |
| Machine-time (estimate) | B-1: about 35 minutes for the 30 boots (the record's run IDs span 15:33 to 16:08). B-2 … B-4: about 10 minutes per machine |
| Needs | `HWProbe` (exists, [tests/hw_probe/run_hw_probe.sh](../../tests/hw_probe/run_hw_probe.sh)); `enduserpatch` images; the sentinel |

### 4.10 WS-U: uninitialized-memory sensitivity

**Why.** F-31 crashed only where the word before the unit table happened to hold `'samB'`; on `pm7500` it held 0 and the defect was invisible ([PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.1) (`VERIFIED`). And DingusPPC clears guest RAM to zero when it allocates it (`new uint8_t[size]()` with the comment "allocate and clear to zero", in the local emulator tree's `devices/memctrl/memctrlbase.cpp`) (`VERIFIED`, read today; the tree is local, not tracked). Zero is the kindest value: a NIL check passes by luck. A real machine does not start that way.

**Two methods:**

1. **Emulator fill.** An emulator option that fills RAM with a pattern at power-on: `0x00` (today), `0xA5A5A5A5`, `0xFFFFFFFF`, and an odd, unmapped-looking address such as `0x50FF8001`. A change to `tools/scripts/dingusppc_copland.patch` (emulator C++, not Python). What survives the ROM's and Open Firmware's own start-up is `UNKNOWN`: the first thing to measure is how much of the pattern an in-guest scan still finds at the desktop.
2. **In-guest scribbler.** A start-up program that takes all free memory it can (`NewPtr` until `memFullErr`, temporary memory), fills it, and releases it. Later allocations that are not cleared then return the pattern. No emulator change, but it cannot reach memory the kernel hands out zero-filled.

**The test.** Run WS-A, WS-R and the WS-P smoke set under each pattern.

| | |
| --- | --- |
| Pass | Every case gives the same result under every pattern. A result that changes with the pattern is a finding, even when no run crashed |
| Would have caught | F-31 on `pm7500` (`HYPOTHESIS`: only if that word is never written during start-up; WS-A catches F-31 directly either way) |
| Machine-time (estimate) | A multiplier: about 20 to 25 minutes per machine per extra pattern (the three families it re-runs) |
| Needs | The emulator option (owner decision 5), or the scribbler |

## 5. Build order and tiers

### 5.1 Build order, by risk found per hour of work

| Step | What | Why here | Emulator needed to build it |
| --- | --- | --- | --- |
| 0 | **Desk work:** corpus manifest; WS-L link closure; the survey of resource types parsed on open. **Done 2026-12-20** ([tests/wss/README.md](../../tests/wss/README.md)) | No emulator, so it can go on while a CST or another session runs. Gives the denominators of §6 | No |
| 1 | **WS-R** resource fuzzing | The class with the worst outcomes (system panic, Finder down), one failure still open (F-34), asset-free, and built from parts that exist | Short runs |
| 2 | **WS-P at depth P0** on goldens and end-user images | The method that found every failure of 12-19, made standing. Needs no pointer automation | Yes |
| 3 | **WS-A** native sets A-DEV, A-AE, A-RES, A-GEST; the 68K set A-TRAP | Turns four known failure classes into checks that need no third-party program | Short runs |
| 4 | **WS-F** F-1 (crash in each state, three times) | FBB-12 and FBB-13 are both crash-cleanup failures; end users meet crashes first | Yes |
| 5 | **WS-D** trap and Gestalt census | One run per reference, then a standing diff | Yes, references too |
| 6 | **WS-P at P1/P2 and WS-G** | Needs the C99 GUI driver (decision 4) | Yes |
| 7 | **WS-K, WS-B** | Extends what the CST and the RAM record already do | Yes |
| 8 | **WS-U** | Needs steps 1–3 to exist, and the emulator option | Yes |

**The first three to build are steps 1 to 3: WS-R, WS-P at P0, WS-A.** Together they would have caught, or did catch by hand, F-31, F-33, F-34, FBB-14, FBB-15, FBB-16, FBB-17 and (through the process list) F-30. They need only in-guest C99 on the CST runtime and host C99 on `libcoplandhost`.

### 5.2 Tiers

| Tier | When | Contents | Machine-time (estimate) |
| --- | --- | --- | --- |
| **T1 promotion gate** | Before every promotion, after the CST, on all three builds | CST; WS-R; WS-A; WS-P smoke (8 programs, P0) on the staged image and on one end-user image built from it | CST 2 min + about 25 to 30 min per machine: **about 1.5 machine-hours for the three** |
| **T2 nightly** | Unattended, when no other session uses the emulator | Full WS-P at P1 on both image kinds; WS-F; WS-G; WS-K; WS-D (Copland side) | About 5 to 6 hours per machine: **one machine per night**, the three in rotation |
| **T3 milestone close** (Rule 21) | At each milestone close | T1 and T2 on all three builds; WS-B full matrix; WS-U under every pattern; WS-D references refreshed; then the adversarial step below | About 8 to 10 hours per machine, **about 1 to 1.5 machine-days in all**, before ISO and SOAK |

**The Rule 21 step at T3.** Rule 21 asks that all tests be re-evaluated "to force failures of the OS by any means necessary". For this suite that means, at each close: (1) every failure numbered since the last close has a case; (2) each family gains new cases aimed at the code those failures touched; (3) the coverage figures of §6 are published with the closure, with what fell and what rose; (4) every `INVALID` and `SKIP` of the period is listed, so a test that quietly stopped testing is seen.

ISO and SOAK stay a separate suite, as decided on 2026-12-19; the soak's 8 hours per machine on goldens and end-user images come on top in Gamma Dev (the stage called the Golden Master when this was decided; renamed 2026-12-20).

### 5.3 How it plugs into ADR-0009 Phase 4 (`cstd`)

The remaining-Python plan lists what `cstd` must still write: per-run scratch copy and provenance, image preparation, `[CST]` telemetry parsing, verdicts and `cst_report.json`, halt captures, the CST-15 screen check and the screenshot archive. Slices 1 and 2 (`cstverdict.c`, `shotarchive.c`) are done ([plan](../development/ADR-0009_Remaining_Python_Plan_2026-12-19.md) §2 C, §4) (`VERIFIED`).

- **No new Python.** Every committed part of this suite is C99, POSIX `sh`, Forth, or in-guest C99 and 68K assembly.
- **The in-guest parts fit today.** `HWProbe` and `MTProbe` already run by taking the CST runner's place for one session, behind an `sh` wrapper ([tests/hw_probe/run_hw_probe.sh](../../tests/hw_probe/run_hw_probe.sh), [tests/mt_probe/README.md](../../tests/mt_probe/README.md)). WS-R, WS-A and WS-K can be committed the same way now and move to `cstd` when it passes its gate. Until then their host verdict is the read-back result file plus `cstverdict`.
- **Three additions to `cstd`'s scope**, each small next to what is already planned:
  1. **A generic result-file verdict**: read a probe's file from the post-run disk (`hfs.h` reads HFS), parse `BEGIN`/`RESULT`/`SUITE END` lines of any prefix, not only `[CST]`. `cstverdict.c` is already pure logic with no I/O, so this is a generalisation of it.
  2. **Crash-log read-back** as a standard field of `result.json` on every run, on both image kinds.
  3. **Resume after a system death**: reboot and write a plan that skips the case named by the last `BEGIN`.
- **The GUI families wait for group E.** WS-P at P1/P2, WS-G and part of WS-F need pointer seeking and screen matching. The owner decided on 2026-12-19 to port group E (the comparison harness) to C99, so these families follow that port (decision 4, decided). The CST-15 screen check that `cstd` must write anyway is the first piece of the same code.
- **Order inside Phase 4** is unchanged: report and telemetry parser, the session, the firmware stages, the screen check. This suite adds work after the session slice, not before it.

## 6. What "every single aspect" cannot mean, and what to measure instead

**It cannot mean exhaustive.**

- The golden holds 664 code fragments (PPC Testers §2). The number of their exports is `UNKNOWN` to me today; each export takes arguments whose combinations have no end.
- Timing is not cycle-exact in DingusPPC, so races that depend on real speeds cannot be shown absent. F-26 was a race.
- Two of three machines have no network port in the emulator. Networking can only be tested as "fails cleanly".
- There is no oracle for Copland-only behaviour. Apple's own D11E4 books mark many results "To Be Provided" ([CST spec](CST_Suite_Specification.md) §8). For those calls only survival can be judged, not correctness.
- D11E4 is a pre-release. Some things are Apple's own gates (Find is disabled by design, [menu sweep](Menu_Bar_Sweep_2026-12-15.md) §3). A test must know them, or it reports Apple's decisions as our failures.
- A passing suite proves the cases in it. The CST passed on the day ten failures were numbered.

**What to measure instead.** Six figures, published at every T3 and kept in one tracked table:

| Metric | Numerator / denominator | How it is collected |
| --- | --- | --- |
| **M1 Programs exercised** | Manifest programs with a PASS at each depth (P0, P1, P2), per machine and image kind / all manifest programs × 3 machines × 2 image kinds | From the WS-P `result.json` files. `SKIP (asset missing)` counts against it |
| **M2 Traps and selectors exercised** | Trap numbers (and selectors of dispatch traps) called by at least one probe or corpus program / all trap numbers 7.5.5 implements (the WS-D census) | Static part: a host scan of each corpus program's 68K `CODE` for trap words (approximate: data can look like traps, and compressed `CODE` must be unpacked first). Dynamic part: on goldens, D11E4 itself reports each unimplemented trap reached ("0x…/0x… is unimplemented", [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.3); the harness counts those lines per program. A full dynamic count needs an instrumented scratch build of our own trap stubs; whether those stubs see every trap is `UNKNOWN` |
| **M3 Library exports exercised** | Exports imported by at least one corpus program or probe / all exports of the golden's fragments | Static, from WS-L (`wsscorpus links`; 2026-12-20: 2,483 of 27,153, 9.1 %, the same on the three goldens). A dynamic version (was each export's entry ever executed) needs an executed-address bitmap from the emulator and the load bases from the nub; that is a later option, on goldens only |
| **M4 Resource types parsed on open** | Types with the full case set (a)–(f) in WS-R / types the step-0 survey finds parsed on open | From the survey list and the generator's case table |
| **M5 Failure classes held** | Numbered failures (whole ledger) with a standing case that passes / all numbered failures | From the ledger and the case table. Open failures appear as known failures |
| **M6 Agreement** | Cases with the same result on all three machines, and under every WS-U pattern / all cases | From the result files. The disagreements are listed by name |

None of these is "percent of the operating system tested". Together they say which programs, which entry points and which inputs have been tried, and they make the untested part a list that can be read.

## 7. Decisions for the owner

**Owner, 2026-12-19: every recommendation below is accepted** (decisions 1–3 and 5–9; decision 4 had been decided earlier that evening). So: a separate suite named WSS with the CST unchanged; WS-R and WS-A join the promotion gate first, the full T1 once WS-P at P0 has run cleanly for a week; a known-failure list keyed to ledger numbers; the emulator gains a RAM fill-pattern option only, defaulting to today's behaviour; garbage-input crashes get a number only under rule (b), with the server/Finder exception; the corpus manifest is committed (names, versions, hashes, never programs); 7.5.5 reference results are committed as text; T2 runs every night, yielding to any session that needs the emulator and to the soak.

1. **Go ahead, and as what?**
   Options: (a) a separate suite beside the CST and ISO/SOAK, with the CST unchanged; (b) new CST stages (CST-16 onward); (c) not now.
   **Recommendation: (a)**, as you decided for ISO/SOAK. The CST stays the two-minute gate. The name "WSS" and the `WS-` IDs are yours to change.

2. **How much time may the promotion gate take?**
   Your standing approval promotes after `make check` and a full CST on all three builds, about 6 minutes of emulator time. Options: (a) leave the gate as it is and run this suite only nightly; (b) add tier T1, about 1.5 machine-hours per promotion (estimate); (c) add only WS-R and WS-A, about 15 to 30 minutes for the three machines (estimate).
   **Recommendation: (c) first, (b) once WS-P at P0 has run cleanly for a week.**

3. **Does a failing case block a promotion while its failure is still open?**
   The suite would fail on its first day: F-32, F-34 and FBB-13 … FBB-17 are open. Options: (a) a known-failure list keyed to ledger numbers; only a **new** failure, or a known one that changes, blocks; (b) nothing is promoted until every case passes.
   **Recommendation: (a).** A fix removes its entry from the list in the same batch.

4. **The GUI driver (ADR-0009 group E).** **Decided by the owner on 2026-12-19: port to C99.** WS-P at P1/P2, WS-G and part of WS-F follow that port; until then, the families that need no pointer (WS-L, WS-R, WS-A, WS-K, WS-P at P0) come first.

5. **May the emulator patch gain test-only options?**
   WS-U wants a RAM fill pattern at power-on; M3's dynamic form wants an executed-address bitmap. Options: (a) both; (b) the fill pattern only; (c) neither, in-guest scribbler only.
   **Recommendation: (b).** The option defaults to today's behaviour, so play mode and end users see no change.

6. **What counts as a failure when the input is garbage?**
   Fuzzing and survival cases will crash things that System 7.5.5 crashes on too. Options: (a) every crash gets a number; (b) a number only when a real program triggers it or the 7.5.5 references survive the same input; the rest go into a separate "hardening" list without numbers; (c) hardening findings are not recorded.
   **Recommendation: (b).** Exception: any input that stops a **server or the Finder** is numbered whatever 7.5.5 does, because one file then takes the system down (F-33, F-34).

7. **The corpus: which programs, and may the manifest be public?**
   The manifest would list program names, versions and SHA-256 hashes, never the programs. Options: (a) commit it; (b) keep it local. And: which programs join beyond the 33 already named, and from which sources (each new download source needs your approval, as the Internet Archive did on 12-18).
   **Recommendation: (a)**; start with the 33 plus the image's bundled programs; you add the rest.

8. **Reference results from System 7.5.5: commit them?**
   WS-D keeps the references' probe output as text (trap implemented or not, Gestalt values). They are our measurements of Apple's system, not Apple's files. Options: (a) commit; (b) local only, like the reference images.
   **Recommendation: (a)**, text only, no screenshots of the references.

9. **Nightly runs.**
   Tier T2 needs the emulator for 5 to 6 hours a night (estimate), one machine per night. Options: (a) every night, unattended, report in the morning; (b) only on nights you name; (c) no nightly tier, T2 runs only at milestone close.
   **Recommendation: (a)**, yielding to any session that needs the emulator, and to the soak in Gamma Dev.

## 8. What this design could not verify

- No test was run. Every "would have caught" is reasoning from the findings documents, classed as marked.
- The complete list of resource types D11E4 parses on open: only `'lang'` and `FOND` are `VERIFIED`. Step 0 finds the rest.
- The number of exports in the 664 fragments: WS-L counted them on 2026-12-20 (658 importable PowerPC fragments, 27,153 exports; the 664 counted fragment names of every kind). The number of trap numbers 7.5.5 implements: `UNKNOWN`; WS-D produces it.
- Whether the CST runner gives a usable verdict on an end-user image from its `CST Results` file alone: `HYPOTHESIS`.
- Whether a RAM fill pattern survives start-up, and whether Toolbox calls may be made from preemptive tasks: `UNKNOWN`.
- The trap-address results come from one scratch run (`20261219_212300_fbb14tap_pm7500`, probe source git-ignored); they are not yet written into a tracked findings document. The brief's statement that all unimplemented traps share one descriptor was wrong: `_GetToolTrapAddress` returns one address for all of them, but [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7.3 shows each has its own (528 such descriptors, 493 with handler index 1).
- The menu sweep's duration, and so WS-G's estimate.
- The scratch drivers (`build/ppc_testers_20261218/ab_batch1b.sh`, `tap_run.sh`) were read as examples of method only. Nothing was copied from them.
- This file is not yet linked from `documentation/README.md` (Testing table) or the B4 list; the author's write scope for this draft was this one file.
