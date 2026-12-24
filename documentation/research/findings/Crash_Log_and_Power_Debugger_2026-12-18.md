# Crash Log and the "Power Debugger" Control Panel

| Field | Value |
| --- | --- |
| Document ID | `CRASH-LOG-2026-12-18` |
| Date | 2026-12-18 |
| Requested by | Owner: "have Copland write the program name, exception type and address to a file when a program crashes … Yes, do that. Also produce the control panel for test users who may not be using our exact harness set-up." Later the same day: the panel is titled "Power Debugger"; both options take effect only after a restart; Save asks for confirmation with "Yes, Save" and "Cancel". |
| Builds on | [Study C addendum: run-time nub switch](Study_C_Addendum_Runtime_Nub_Switch_2026-12-18.md) (the hidden Debugger Switch, `KernelDebugUtil` `'LNUB'`) |
| Machines | All three current builds: `pm7500`, `pmg3dt`, `pm7100` |
| Images | Scratch copies of the goldens, and the end-user patcher's own images (§5.5). The goldens are unchanged. The end-user patcher prototype installs both programs since 2026-12-18 (owner: "Go ahead and add them now"); the golden patcher does not, by design. |
| Status | **Works on all three builds** (crash log and panel). Committed (`5f45ea3`). Shipped by the end-user patcher prototype; tested on its `pm7500` and Beige G3 images (§5.5). |

Evidence classes: `VERIFIED`, `STRONGLY SUPPORTED`, `HYPOTHESIS`, `UNKNOWN`, `DISPROVEN`. Research, not a failure series: no F-numbers.

## 1. Summary

- D11E4 already has the hook a crash log needs. The `DebuggerSupport` library lets one program register as the system's high-level debugger. The kernel then sends that program every task exception as a message and waits for its answer before going on (§2).
- The crash logger is part of the hidden **Debugger Switch** (`source/copland/system/debugger_switch.c`, 9,280 bytes). At start-up it sets the low-level nub from the settings file. If the crash log is on (the default), it stays in the background and appends one line per crash to **"Crash Log"** in the Preferences folder (§3):

  ```
  2026-12-18 17:45:45  CRASH TEST (task 'CSTS')  kIllegalInstructionException at 0x752DB080  LR 0x752DB208
  ```

- The **"Power Debugger"** control panel (`source/copland/system/power_debugger.c`, 6,960 bytes) is an ordinary program in "Control Panels". It has two checkboxes, "Low-level debugger" and "Crash log", and writes them to "Power Debugger Preferences". It applies nothing itself: both settings take effect at the next start-up (§4).
- **Result** (§5): on all three builds a crashing program is logged with the right name, exception kind, address and caller. It still ends with the standard "unexpectedly quit" alert, and the machine keeps running. With the low-level debugger switched on in the settings, the crash also reaches the nub as before. On end-user images the logger recorded real crashes (the Photoshop 4.0.1 and Netscape 7.02 installers, Disk Copy 6) and a Finder crash after which the Finder was restarted (§5.3).

## 2. How D11E4 reports a crash (read from the binaries)

Binaries:
- `System Libraries:DebuggerSupport`, 3,280 bytes, SHA-256 `b9d4227234035f0f…`;
- `System Libraries:KernelCore`, SHA-256 `c254b84dc28ff712…`;
- both from the `pm7500` golden.

Code offsets are relative to code section 0. The functions were read in `powerpc64-linux-gnu-objdump` disassembly, with Ghidra decompiles as a reading aid.

### 2.1 DebuggerSupport (VERIFIED, disassembly)

| Export | Code | What it does |
| --- | --- | --- |
| `DSRegisterDebugger()` | `0x000` | `CreatePort(0, &port)`, `CreateObject(port, 0, 0, &object)`, then `KernelDebugUtil(0, {0, object})`. On error it deletes both and returns the error. |
| `DSWaitForException(record, timeout)` | `0x184` | `ReceiveMessageSync(port, 1, …, timeout)`, then fills a 9-word record: `[0]` first word of the message (the task ID), `[1]` sending kernel process, `[2]` address space, `[3]` message ID, `[4]` exception kind, `[5]` machine state, `[6]` registers, `[7]` FPU state, `[8]` info word. `[5..7]` are moved into the receiver's address space. |
| `DSResumeFromException(messageID, result)` | `0x39c` | `ReplyToMessage(messageID, result, 0, 0)` |
| `DSUnregisterDebugger()` | `0x0f4` | `DeletePort`, `DeleteObject`, `KernelDebugUtil(0, {1, object})` |
| `DSGetTaskState(a, b)` | `0x4f8` | `KernelDebugUtil(0, {9, object, a, b})` |

The import glue maps TOC −36 … −12 to `KernelDebugUtil`, `ReceiveMessageSync`, `CreatePort`, `CreateObject`, `DeleteObject`, `ReplyToMessage` and `DeletePort`, in import-slot order.

### 2.2 KernelCore (VERIFIED, disassembly)

`RunExceptionHandler` (`0x00c068`) calls `SendExceptionToDebugger` (`0x00c574`) when a debugger is registered:
- `SendExceptionToDebugger` copies the 648-byte exception record (`CopyExceptionRecord`);
- it sends the copy with message type 1 and timeout `0x7FFFFFFF` (no limit);
- it copies the record back after the reply, so a debugger could change registers.

Reply handling (`0x00c270`–`0x00c29c`):
- 0 or −2,499 is returned as the result: the exception counts as handled;
- any other reply lets the kernel continue exactly as it would with no debugger: the program's own handler, then `-2418` and the "unexpectedly quit" alert.

When the task has no handler of its own, the debugger is sent the exception a second time (`0x00c3a0`–`0x00c3bc`).

Kind 16 (task creation) goes through the same function: with no debugger registered it returns 0 at once (`0x00c248`–`0x00c258`); with one, the debugger is asked first, and any answer other than −2,499 then also gives 0 (`0x00c288`–`0x00c2ac`). Whether kind 15 (task termination) reaches the debugger was not read. The order of the 17 exception-kind names was read from KernelCore's strings:

`kUnknownException`, `kIllegalInstructionException`, `kTrapException`, `kAccessException`, `kUnmappedMemoryException`, `kExcludedMemoryException`, `kReadOnlyMemoryException`, `kUnresolvablePageFaultException`, `kPrivilegeViolationException`, `kTraceException`, `kInstructionBreakpointException`, `kDataBreakpointException`, `kIntegerException`, `kFloatingPointException`, `kStackOverflowException`, `kTaskTerminationException`, `kTaskCreationException`.

`ConfigureLowLevelNub` (`0x054a34`):
- flags bit 0 sets the nub-enabled byte (TOC −2948). `InitLLNubExceptionHandling` sets that byte to 1 at boot, and `RunExceptionHandler` checks it before printing "Unhandled %s exception at 0x%X, task '%.4s', type %s (0x%X, %s)" through the nub;
- bit 2 sets a second byte (TOC −2888), which `PreflightAccess` and `AccessMemIndirectly` read. `main` sets it at boot only when boot option 59 is present.

So the registered debugger is independent of the nub: it receives crashes with the nub on or off.

### 2.3 The answer must come from a kernel task (STRONGLY SUPPORTED, one run)

First probe (`build/crash_log/cl_probe.c`, scratch):
- the probe registered from an ordinary program and polled `DSWaitForException` with a zero timeout between `WaitNextEvent` calls;
- run `20261218_163133_pm7500_clprobe`: registration returned 0 and the poll returned `kernelTimeoutErr` (−2415) as expected;
- but the **next startup program never started**, and the menu bar stayed empty for the whole 3 minutes.

Reading (HYPOTHESIS for the mechanism, consistent with §2.2): launching a program creates tasks, and the kernel reports each task creation to the registered debugger and waits. The launch holds the cooperative scheduler, so a debugger that can only answer from the cooperative side never gets to run. Every launch then stops.

The logger therefore answers from its own kernel task (`CreateTask` in its own kernel process, as the CST runner's worker tasks do). That task never calls the Toolbox. With this design every later run launched its programs normally (§5).

## 3. The crash logger (Debugger Switch)

At start-up the Debugger Switch:
1. reads "Power Debugger Preferences";
2. switches the nub off unless the file says `nub=1` (as before, `KernelDebugUtil` `'LNUB'`, flags 0);
3. if the file says `log=0`, returns, which ends it, as the first version did.

Otherwise (the default) it registers with `DSRegisterDebugger` and starts the kernel task `'Crsh'`.

The kernel task:
- waits in `DSWaitForException` with no time limit;
- answers every message at once with `DSResumeFromException(id, -2418)`, which lets the kernel carry on exactly as with no debugger registered;
- for a crash (any kind except 15 and 16), first puts the task name, exception kind, PC, LR and, for memory exceptions, the data address in a four-entry queue. The task name comes from `GetTaskInformation` on the task ID.

A second notice in a row for the same task, address and kind is not queued again: that is the kernel's last-chance call (§2.2).

The cooperative side:
- wakes once a second (`WaitNextEvent`, null events only);
- refreshes a 16-entry list of the running programs' names by signature;
- appends one line per queued crash to "Crash Log" (`TEXT`/`ttxt`, opens in SimpleText; the file is created when missing);
- writes a crash that keeps repeating (same program, kind and address) once, then sums the repeats up in one line ("the crash above happened N more times") when a different crash arrives, after ten quiet seconds, or once a minute while it keeps repeating;
- stops appending at 64 KB.

The repeat handling came from the Apple-menu test (§5.2): there the Finder took a trap exception every 1.5 s, and the first build wrote over 100 lines in 90 s.

About three seconds after writing a line, the logger checks whether that task still exists (`GetTaskInformation`). If it does, it adds "the program kept running after the exception above". Reason: the kernel reports an exception before the program's own handler runs (§2.2), so an exception the program recovers from would be logged like a crash. No such exception has been seen yet; in every test so far the task was gone (§5.3).

The name list is needed because a crashed program has already left the Process Manager's list by the time its line is written. First test (run `20261218_163559_pm7500_cl_v2`, earlier build): the line had the task name only. Each program's main task is named after its creator (`'CSTS'` for CRASH TEST, `'ddsk'` for Disk Copy), which is how a task finds its program in the list. A program that crashes before the list catches it (the Netscape installer and Disk Copy in §5.3), or a task that matches no program, is logged by its task name alone; for a program's main task that is its creator code. A Desktop Database lookup was tried and dropped: on D11E4 `PBDTGetAPPLSync` answered −36 (ioErr) for Disk Copy's creator (§5.3).

Cost on a 30-year-old machine: the kernel task is blocked except while a crash is reported. The background side is about 8 Process Manager calls once a second. With `log=0` nothing stays resident.

## 4. The "Power Debugger" control panel

D11E4 ships no control panels and no control-panel shell: its Control Panels folder is empty. The panel is therefore an ordinary program, creator `CpDP`. It builds its dialogs in memory, so it needs no resources.

Main dialog:
- movable, titled "Power Debugger";
- "Low-level debugger" checkbox, with the explanation: "Sends each crash to a debugger host on the modem port. With no host connected, the computer stops at the next crash. Leave it off unless a host is connected. Applies after the next restart.";
- "Crash log" checkbox, with its explanation and "Applies after the next restart.";
- Cancel and Save.

**Save** opens a confirmation with the caution icon and two buttons, "Yes, Save" and "Cancel" (owner decision):
- with the debugger ticked, the text adds that the computer will stop at the next crash unless a debugger host is connected;
- "Yes, Save" writes the file and quits;
- Cancel returns to the panel with the choices kept.

Settings file "Power Debugger Preferences" (`TEXT`/`ttxt`, Preferences folder):

```
Power Debugger Preferences 1
nub=0
log=1
```

Defaults when the file is missing: debugger off, crash log on.

Build lesson (VERIFIED, session `20261218_162616_panel2` with register capture): the first build crashed inside `NewDialog` (`_eNewColorDialog` → `CreatePrivateDialogForOldDialogRef`, kUnmappedMemoryException). `NewDialog`'s ninth argument (the item list) is passed on the stack, and the manifest lacked `"import_stack_words": {"NewDialog": 1}`, which OpenCarbon's manifest has. With that line the panel works. Every import with more than eight arguments needs this entry.

## 5. Tests

Five builds of the Debugger Switch were booted on 2026-12-18, plus a diagnostic build kept in scratch:

| Build (SHA-256 prefix) | Size | Change |
| --- | --- | --- |
| `3626aa1e66364706…` | 7,968 B | first build with the kernel task, the queue and the name cache (§5.1) |
| `74633c4fd02d87b4…` | 8,880 B | repeats collapsed into one line; the log stops at 64 KB; the duplicate check fixed (its clock only moved on errors) |
| `2af519f3020793ee…` | 8,896 B | a crash that keeps repeating is summed up once a minute |
| `9e25bafc2a5d2043…` | 9,712 B | a name fallback from the Desktop Database (did not work, removed) and the "kept running" note (§5.3) |
| `65860c3d10c295d7…` | 9,280 B | `2af519f3…` plus the "kept running" note |
| `692de5594d3804ee…` | 9,552 B | **current since 2026-12-22:** waits for the Finder before it ends, which matters only with the crash log off ([log](../../history/development-log/2026-12.md)) |

The Power Debugger build is `f9fbac1aa9a275ff…` throughout. A rebuild changes only the PEF header's time stamp (bytes `0x10`–`0x13`), so its SHA-256 differs while the code is identical (VERIFIED, byte comparison of two builds of `65860c3d…`'s source).

**Configuration.** §5.1 used goldens plus the Debugger Switch, without `enduserpatch --no-debugger-traps`. That is enough for CRASH TEST, whose crash is an illegal instruction, but not for real programs: with the nub off and the traps live, every assert ends the program at the debugger trap (`0xC010C348`, kTrapException). The first real-program sessions (`20261218_175802_clreal1_pm7100`, `20261218_180335_clreal2_pm7100`) therefore logged the Photoshop 4.0.1 installer, the Netscape 7.02 installer and the Finder dying at that trap, not at their own faults. Real programs were then tested on end-user images (configuration B, §5.3).

### 5.1 CRASH TEST

Each run used a fresh scratch copy of the machine's golden, with:
- the Debugger Switch (`appe`, Extensions);
- the Power Debugger (Control Panels);
- the CRASH TEST program from `tests/b3_lunub` in Startup Items. It waits 60 s for a marker that never comes, then executes an illegal instruction.

Runner: `build/ppc_testers_20261218/run_clprobe.py` (scratch); 180 s per run, ACK-only harness, memory gate and 3 GB scope. Debugger Switch build `3626aa1e66364706…`.

| Run | Machine | Settings file | Nub messages | Crash Log | Screen |
| --- | --- | --- | --- | --- | --- |
| `20261218_164509_pm7500_cl_v2` | `pm7500` | none (debugger off, log on) | none | `CRASH TEST (task 'CSTS') kIllegalInstructionException at 0x752DB080 LR 0x752DB208` | "CRASH TEST has unexpectedly quit … −2,418"; Finder running |
| `20261218_164914_pm7500_cl_v3nub` | `pm7500` | `nub=1`, `log=1` | "Unhandled task exception at 0x752DB080, task 'CSTS', type kIllegalInstructionException (0x700, program)" | the same line | the same alert |
| `20261218_165315_pmg3dt_cl_v2` | `pmg3dt` | none | none | the same, at `0x7B485080`, LR `0x7B485208` | the same alert |
| `20261218_165711_pm7100_cl_v2` | `pm7100` | none | none | the same, at `0x55653080`, LR `0x55653208` | the same alert |

Address check (VERIFIED): in `CrashTest.pef` the illegal instruction is at code offset 0 and its call (`bl 0x0`) at offset `0x184`, so the return address is `0x188`. On every machine the logged LR minus the logged PC is exactly `0x188`.

Panel, `pm7500` (session `20261218_164043_pd1`):
- the panel opens;
- the confirmation appears with each checkbox state;
- Cancel returns to the panel;
- "Yes, Save" writes `nub=0` / `log=1` (read back from the disk after shutdown) and quits to the Finder.

Screenshots: `screenshots/2026-12-18/20261218_164043_cmp_20261218_164043_pd1_power_debugger_*` (commit `72a5e60`, posted to the screenshot channel at the owner's request).

The panel was then opened on `pmg3dt` (session `20261218_175509_pdpanel_pmg3dt`: panel, confirmation, Cancel) and `pm7100` (session `20261218_175802_clreal1_pm7100`: panel, Cancel). It looks and behaves the same on all three builds (VERIFIED).

### 5.2 A crash that repeats

The Apple-menu session `20261218_173544_alias3_pm7500` (§6) made the Finder take the debugger trap about every 1.5 s, and the first build wrote over 100 lines in 90 s. With build `74633c4f…` the same session (`20261218_180717_alias3_pm7500`) wrote the first trap once, then "the crash above happened 23 more times", then the different crashes that followed: 23 lines in all (VERIFIED). Build `2af519f3…` adds a summary line once a minute while a crash keeps repeating.

### 5.3 End-user images (configuration B)

Images: `enduserpatch <golden or program image> --out … --no-debugger-traps`, plus the Debugger Switch and the Power Debugger. Driver sessions (scratch `drive_server.py`), screenshots kept out of `screenshots/`.

| Session | Machine | Test | Crash Log | Screen |
| --- | --- | --- | --- | --- |
| `20261218_183151_eualias_enduser_pm7500` | `pm7500` | choose "Control Panels" (the alias) in the Apple menu | `Finder (task 'MACS') kUnmappedMemoryException at 0xC0073F8C LR 0xC0079D30 data address 0x009A000A` | no window opens; the Finder is back within 5 s (restarted, see below) |
| `20261218_183354_eureal1_pm7100` | `pm7100` | Photoshop 4.0.1 installer (VISE), then the Netscape 7.02 installer | `Install Adobe Photoshop® (task 'VIS3') kUnmappedMemoryException at 0xC007A2F0 LR 0xC00752E8 data address 0x61657674`; `(task 'NSIn') kIllegalInstructionException at 0x012EA468 LR 0x55D7B310` | each installer quits with an alert |
| `20261218_183817_eureal2_pm7100` | `pm7100` | Disk Copy 6 | `(task 'ddsk') kExcludedMemoryException at 0x55DA6A48 LR 0x55DA6A24 data address 0x73616D42` | Disk Copy quits with an alert |

Readings:
- The Photoshop installer crashes at the address seen in the installer pass (`0xC007A2F0`), now with the program's name. The Netscape installer jumps to `0x012EA468`, an unresolved weak import. These are the programs' own faults, not the logger's.
- Two data addresses are four ASCII letters: `0x61657674` is `'aevt'` and `0x73616D42` is `'samB'`. HYPOTHESIS: a four-character code used as a pointer. Not dissected.
- The Netscape installer and Disk Copy got no name: each crashed before the once-a-second program list saw it (a program that crashes before its first event call gives the logger no time to look).

Build `9e25bafc…` repeated rows 1 and 3 (sessions `20261218_185622_eualias2_enduser_pm7500`, `20261218_185826_eureal3_pm7100`): the same lines, no "kept running" note and still no name for Disk Copy. A scratch diagnostic build wrote the return codes into the log (sessions `20261218_190200_diag_alias_pm7500`, `20261218_190405_diag_dc_pm7100`):

| Case | `GetTaskInformation` about 2 s later | Desktop Database |
| --- | --- | --- |
| Finder, Apple-menu alias | −2419 (kernelIDErr: no such task) | not asked: the name came from the program list |
| Disk Copy | −2419 | `PBDTGetPath` 0, `PBDTGetAPPLSync` −36 (ioErr) |

- **The Finder did not recover** (STRONGLY SUPPORTED): its task was gone two seconds after the exception, the same answer as for Disk Copy, which quit. The Finder on the screen afterwards is a new one: the system restarted it. The earlier reading of this run as "an exception the Finder recovered from" is withdrawn. The check works from the logger's background side: it gives the kernel's own "no such ID" answer.
- **The Desktop Database lookup does not work on D11E4** for this case (VERIFIED, −36). Cause UNKNOWN (Disk Copy was copied onto the disk from outside, and D11E4's Finder may never have registered it). The fallback was removed; build `65860c3d…` is `2af519f3…` plus the "kept running" note.

### 5.4 Current build on all three machines

Build `65860c3d…` on end-user images (`enduserpatch --no-debugger-traps`, the Debugger Switch, the Power Debugger and CRASH TEST in Startup Items), 180 s each (VERIFIED):

| Run or session | Machine | Crash Log | Screen at the end |
| --- | --- | --- | --- |
| `20261218_190733_pm7500_fin3` | `pm7500` | `CRASH TEST (task 'CSTS') kIllegalInstructionException at 0x7592F080 LR 0x7592F208` | "CRASH TEST has unexpectedly quit … −2,418"; Finder running |
| `20261218_191137_pmg3dt_fin3` | `pmg3dt` | the same, at `0x7BAD9080`, LR `0x7BAD9208` | the same |
| `20261218_191534_pm7100_fin3` | `pm7100` | the same, at `0x55CA7080`, LR `0x55CA7208` | the same |
| `20261218_191925_eureal4_pm7100` | `pm7100` | `(task 'ddsk') kExcludedMemoryException at 0x55DA6A48 LR 0x55DA6A24 data address 0x73616D42` | Disk Copy gone, its folder open, Finder running |

One line per crash, LR − PC = `0x188` on every machine, and no "kept running" note (both programs were ended). The same images with build `9e25bafc…` (runs `20261218_184437_pm7500_fin2`, `184835_pmg3dt_fin2`, `185231_pm7100_fin2`) gave the same lines.

### 5.5 The end-user patcher's own images

The owner approved shipping ("Go ahead and add them now", 2026-12-18). The tested builds are now the tracked canonical files: `config/pef/canonical/DebuggerSwitch.pef` (`65860c3d…`, replacing the 464-byte `5c9fc649…`) and the new `config/pef/canonical/PowerDebugger.pef` (`f9fbac1a…`). The end-user patcher prototype (`gp_core.c`, kept local) checks both SHA-256 values, packages them with `mkcfmapp`, and adds the Debugger Switch to "Extensions" and the Power Debugger to "Control Panels".

- **An image built from the archive has no "Control Panels" folder** (VERIFIED: the first patcher run failed at that step; `hls` of its image). The goldens have an empty one. The patcher now creates the folder when it is missing.
- **Patcher run** (VERIFIED, `build/enduser_pd_20261218/`, built from commit `b9314be`): `Copland_B3_EndUser_pm7500.img` SHA-256 `13c76be3553b7364…`, `Copland_B3_EndUser_BeigeG3.img` `9e710ead07c7a9f1…`. Both contain `Extensions:Debugger Switch` (`appe`/`CpDS`, 9,280 B) and `Control Panels:Power Debugger` (`APPL`/`CpDP`, 6,960 B).
- **Boot tests** (VERIFIED, screenshots and the files read back from the run disk). Each ran on a copy of the patcher's image with CRASH TEST added at the disk root. The session opened CRASH TEST, then opened the Power Debugger from the Control Panels folder and chose Save, then "Yes, Save":

| Session | Machine | Crash Log | Panel |
| --- | --- | --- | --- |
| `20261218_210555_ptpatch_pm7500` | `pm7500` | `CRASH TEST (task 'CSTS') kIllegalInstructionException at 0x6FE34080 LR 0x6FE34208` | opens from Control Panels; confirmation shown; "Power Debugger Preferences" written (`nub=0`, `log=1`) |
| `20261218_210931_ptpatch_pmg3dt` | `pmg3dt` | the same, at `0x7BDDE080`, LR `0x7BDDE208` | the same |

  On both, the "unexpectedly quit … −2,418" alert appeared and the Finder kept running. No debugger message arrived in either session (0 events).
- **`pm7100`:** at the time of these runs the patcher prototype built only the `pm7500` and Beige G3 images; the same two files passed on a hand-built `pm7100` end-user image (§5.4, `20261218_191534_pm7100_fin3`). Later the same evening the prototype was reworked (version 0.2, [development log](../../history/development-log/2026-12.md)) and builds NuBus images too. Its `pm7100` image (`2e0a326ac0c73e1e…`) passed the same test in session `20261218_215029_v2_pm7100` (VERIFIED): Crash Log line `CRASH TEST (task 'CSTS') kIllegalInstructionException at 0x55CAD080 LR 0x55CAD208`, settings file `nub=0`, `log=1`, 0 debugger events. Its new `pm7500` and Beige G3 images passed again (`20261218_215401_v2_pm7500`, `20261218_215738_v2_pmg3dt`).
- **The log's clock:** the time in each line is the guest's clock, which read one hour ahead of the host in these runs (line `22:07:38`, host 21:07). The cause was found on 2026-12-15 ([development log](../../history/development-log/2026-12.md), "Item 3, guest date"; VERIFIED then on `pm7500` and `pm7100`): upstream DingusPPC `devices/common/viacuda.cpp` builds the Mac epoch with `tm_isdst = 1`, so the guest's clock runs one hour fast while the host is on standard time. For these runs that is STRONGLY SUPPORTED (same offset, same emulator code); the logger only reads the guest's clock.

## 6. Open items

- A crash at non-task level (the Apple Printer Utility system crash) is not a task exception. It cannot reach the logger: the machine stops.
- Shipping: done for the end-user patcher prototype (§5.5); since its version 0.2 it also builds the `pm7100` image.
- The crash log's time stamps are one hour ahead of the host clock in the emulator (§5.5): the emulator's clock runs fast on a host on standard time; nothing to change in the logger.
- **Apple menu (owner, 2026-12-18): work list.** D11E4's Apple Menu Items folder has no "Control Panels" entry. A "Control Panels" folder alias, made by D11E4's own Finder (Make Alias) and placed there, does appear in the Apple menu (VERIFIED, session `20261218_171809_alias2_pm7500`). Two problems:
  1. **No submenu.** Owner: "If it does not produce a sub menu then we will need to add that to the work list for later." Work list item: hierarchical Apple-menu submenus, as Apple Menu Options gave System 7.5.
  2. **Choosing it opens nothing.** On the stock golden (session `20261218_182948_eualias_golden_pm7500`) no window opens and the Finder keeps running (VERIFIED); the nub reported AppleEvent coercion asserts (`StandardCoercion`: `fromType == typeAppleEvent || typeAEList`, `dataSize == sizeof(AEDesc)`) and a read-only resource-map assert. On an end-user image the Finder crashes instead (kUnmappedMemoryException at `0xC0073F8C`) and the system restarts it, so the user sees nothing happen (§5.3). HYPOTHESIS: with the debugger traps removed, the code goes on past the failed assert and faults. Work list item: open a folder chosen in the Apple menu. Not dissected, not numbered.
  3. Correction: the Finder wedge first reported (session `20261218_173544_alias3_pm7500`) came from a test image whose debugger traps were live with the nub off (§5), not from D11E4 or the end-user configuration.

  The alias goes into no image for now.
- An exception that a program recovers from has not been seen yet. If one appears, its line carries the "kept running" note; whether to leave such lines out entirely is a later choice.
- The end-user Finder restarts by itself after a crash (§5.3): a crash the user never sees. The crash log is the only trace.
