# Copland D11E4 Beta B3 "Piedmont" — `pm7500` & Beige G3 (`pmg3dt`) Failure F-24 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F24-REPORT`  
**Date:** 2026-12-01  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige Power Mac G3 Desktop (`pmg3dt`, Open Firmware `2.0f1`, PowerPC `750` / Grackle / Heathrow / ATI Rage II+). Native references: DingusPPC Power Mac 7500 running System 7.5.5, and QEMU Quadra 800 (`MC68040`) running System 7.5.5.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"; promoted images `copland_b3_piedmont_256mb_pm7500.img` `d9f05ca3…` and `copland_b3_piedmont_256mb_gossamer.img` `6d8c77ce…`, both rebuilt bit-reproducibly from `copland_b2_outer_banks.img` `04057473…`; previous images kept as `*.pre_f24.img`, `43795141…` / `178327e8…`)  
**Status:** **FAILURE F-24 DISSECTED & CLEARED LIVE (`VERIFIED`)** — an unhandled 68K bus error in the Blue Box now ends only the faulting application, and the Finder shows the native "…has unexpectedly quit, because an error of type 1 occurred" alert. The revised CST-15 passes on both machines, CST-01..14 are unchanged, and STRESS-07 is `SURVIVED (0)` on both.  

**Failure-series note:** F-24 is the first failure isolated in Beta B3 and continues the **Beta-stage F-Series** (owner decision 2026-11-30; AGENTS.md rule 6). The number was confirmed by the owner on 2026-11-30.

**Scope note:** the fix follows the owner-approved re-scope of 2026-12-01 ([F-24 Re-Scope](F24_Rescope_Native_7.5.5_Exception_Semantics.md)). The B3 compatibility definition is that 7.5.5 programs must run as they would on a native machine, agnostic to Copland. So a 68K fault is handled the System 7.5.5 way and is not routed to native task handlers. The earlier "full routing (kernel + Emulator)" direction (2026-11-30) was withdrawn.

---

## 1. Executive Summary

**Symptoms (`VERIFIED`, 2026-11-30).** In CST-15, a 68K routine stores into an area set to user read-only. This killed CST Runner on both machines (runs `20261130_163914` `pm7500`, `20261130_165054` `pmg3dt`):
1. a DSI at `0x68061034` in the 68K emulator core;
2. a second DSI at `0x6806D700` (`0x6806D740` on `pmg3dt`);
3. a recursive `kIllegalInstructionException` at `Emulator:RunEmulator+0x43C` (`0x6F306E44` / `0x7B2BCE44`);
4. "Unhandled task exception … task `'CSTS'`".

The application died and the system survived. On 2026-12-01 a native 68K probe application, BusErrProbe, showed the same result for any 68K program: an unhandled bus error gave the double-fault recursion and no alert (run `20261201_131409`).

**Root causes.**
1. **D11E4 never installs system handlers for 68K exception vectors 2–9 (`VERIFIED`).** `LowMem` fills low memory with `0xFF`. `68kEnvironment:Initialize68KEnvironment` installs only the interrupt autovectors, `Unassigned2` and Line-A. Native 7.5.5 installs a stub table (`bsr.s` → dispatcher at `0x30484`) that records `DSErrCode` and ends the application.
2. **D11E4 QuickDraw writes `0x000A0000` onto vectors 2 and 3 through a NULL pointer (`VERIFIED`).** `InitializeCursors` stores Fixed `10.0` to `CG[1]+8`/`+0xC` one call before `AllocCursor` allocates `CG[1]`. This is a statement-order bug. The value was never a handler address.
3. **Consequence (`VERIFIED`):**
   - the Blue Box's delivery path works: a program's own handler at `0x8` receives a format-$B bus-error frame and resumes;
   - with the system vector pointing at unmapped `0x000A0000`, fetching the first handler instruction faults inside the emulator's exception path;
   - the `Emulator` therefore takes its deliberate double-fault exit (`'Dbl '` trap word at `RunEmulator+0x43C`), which recurses until the task dies.
4. **Latent second defect, exposed once (1)–(3) were fixed (`VERIFIED`).**
   - Copland's application-death path is complete: exit status → ProcessServer `'obit'` with `errn` → Finder `TProcessList::Command` → `AlertErr(4000)` → `PresentAlert`.
   - But the Finder draws the alert only when `TThread::CanInteractWithUser` is true. That reads the event's `keyInteractLevelAttr` (`'inte'`).
   - ProcessServer never sets it, and Copland's `AESendEventCore` ignores the send-mode interaction bits. So the alert was always suppressed.

**Fix and status.** Four project changes, applied by [b2s_golden_patcher.py](../../../tools/image-analysis/b2s_golden_patcher.py) and the CST sources:
- **`F-24q`:** two QuickDraw `stw` → `nop`; the vectors stay `0xFFFFFFFF` until R1 sets them.
- **R1:** a new project C99 library, `68kExceptionVectors`, loaded through a weak import of `68kEnvironment`. Its CFM init points vectors 2–9 at Mixed Mode descriptors of native handlers. Each handler stores the 7.5.5 error number in `DSErrCode` and calls `ExitTask(0, n)`.
- **`F-24f`:** ProcessServer puts `'inte'` = `'alwi'` on the `'obit'` event, through one appended import (`AEPutAttributePtr`) and a 63-instruction region rewrite.
- **CST-15 revision** (owner-approved): (i) 68K code handles its own bus errors; (ii) an unhandled fault ends a separate helper application, and the Finder alert is checked on screen.

**Results on both machines:**
- BusErrProbe T4 now shows **"The application "BusErrProbe" has unexpectedly quit, because an error of type 1 occurred."**;
- the full CST passes (`20261201_164300` `pm7500`, `20261201_164506` `pmg3dt`), with 0 UNEXPECTED;
- STRESS-07 is `SURVIVED (0)` (`20261201_165139`, `20261201_164846`).

**Still open (not part of F-24):**
- R3 (report System 7.5.5 to 68K programs): **dropped by the owner (2026-12-01)** unless a program's behaviour depends on it. Copland still reports `SysVersion = 0x0800`.
- Comparison-plan scenario A-10, which needs the comparison runner.
- Toolchain reproducibility of `68kExceptionVectors.pef` across GCC versions (§5).

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Test | Outcome |
|---|---|---|
| `RunEmulator+0x43C` is control flow wrongly transferred into data | Disassembly of `Emulator` (SHA-256 `6e0541ab…`) and the special-context handler (code `+0xadc`); nub captures, runs `20261130_194728`, `20261130_195257`, `20261130_200003` | `DISPROVEN`: it is the emulator's deliberate double-fault exit. The handler branches there while its "in exception" flag (`ori r6,r6,0x800` on `204(context)`) is still set. |
| DingusPPC DSI emulation causes the recursion | Same chain on both machines. BusErrProbe T2/T3 faults are delivered correctly (run `20261201_131409`). | `DISPROVEN`: the trigger is Copland data (an unmapped handler address), not CPU behaviour. |
| Re-scope option (a): `0x000A0000` is an intended 68K exception page that is not mapped | Temporary DingusPPC store watch on EA `0x8`–`0x2F` (runs `20261201_134935`…`140148`, diagnostic removed) | `DISPROVEN`: the writer is QuickDraw `InitializeCursors` storing Fixed 10.0 through NULL `CG[1]` (§2.3). |
| Re-scope option (b): point the vectors at D11E4's own 68K `SysError` / "application died" path | Probes `SysErrProbe` (`7001 A9C9 A9F4`, run `20261201_140402`) and `ExitErrProbe` (`DSErrCode` + `_ExitToShell`, run `20261201_140554`) | `DISPROVEN` as a usable path: `_SysError` prints "SysError (1) not yet implemented" in a loop. `DSErrCode` + `ExitToShell` quits with status 0 and no alert. |
| Native task-handler routing is a D11E4 bug fix | KernelCore `RunExceptionHandler` (code `+0xc068`), `_scInstallExceptionHandler` (`+0xbdec`), *Microkernel and Core System Services* p. 8-13 | `DISPROVEN`: routing a 68K fault to a native task handler would be new kernel behaviour. It is also not native 7.5.5 semantics, so the direction was withdrawn. |
| After R1, the alert is missing because the Finder's `txt#` 4000 is not in the current resource chain (`CurMap` = 27, runs `20261201_153919`…`155348`) | Run `20261201_162200` (final image): both asserts still occur, and the alert is drawn correctly | `DISPROVEN` as the cause. The asserts (`TextObjectUtilitiesBlue.c:172`, `MoreTypes.cp:1704`) belong to the debug-build error-text lookup. The `TError(0,1)` lookup fails and falls back to `txt#` 400 item 3 (`STRONGLY SUPPORTED`, static RE). The alert text resolves anyway. |
| `F-24f` v1: send `'obit'` with interaction bits (send mode `0x1030`) | Rebuilt image + BusErrProbe | `DISPROVEN`: Copland `AESendEventCore` uses only send-mode bits `0x1000`/`0x2000`/`0x8000` and never sets `'inte'`. No alert. |
| `F-24f` v2: add an `'auto'` = false parameter | PC trace in `PresentAlert` (run `20261201_161400`, §2.5) | `DISPROVEN`: the descriptor `PresentAlert` reads `'auto'` from is `'null'` at that point. `CanInteractWithUser` decides, and it returned 0. |
| CST-15 (ii): CST Runner can make the Finder launch the helper with an `'odoc'` Apple event | Runs `20261201_163235` (alias) and `20261201_163557` (alias, then FSSpec) | `DISPROVEN` for D11E4: the Finder replies `errn` 0 but launches nothing. The Finder resolves the direct object through its scripting object model (`ResolveAndCreateIconList`). Its launch path, `TAppl::HandleCommand` → `LaunchApplication`, is reached for icons it opens itself, such as Startup Items. |
| CST Runner may wait with the kernel's `DelayFor` while a 68K helper runs | Run `20261201_163937`: the helper was launched by the Finder but did not see "CST Go" within 30 s. Run `20261201_164119`: the same wait with `WaitNextEvent` → the helper ended 43 ticks later. | `DISPROVEN`: `DelayFor` blocks CST Runner's task but does not give up the cooperative Blue Box. Other Blue Box applications only run when CST Runner yields through the Event Manager. |

### 2.2 The F-24 Mechanism (`VERIFIED` on `pm7500` and `pmg3dt`)

**Method:** harness options `--capture-halts-after REGEX` / `--capture-reads` read registers, the back chain and memory over the Low-Level Nub at each `0x044d` TaskHalted, before the halt is propagated (op 105, `W = 1`).

1. **DSI #1:** PC `0x68061034` (`stw r4,0(r16)`), `r16 = 0x04491010` (the RO area), `r4 = 0xDEADDEAD`. This is the expected protection fault.
2. **Emulator special-context handler** (`Emulator` code `+0xadc`, installed with `InstallSpecialContextExceptionHandler`):
   - sets its "in exception" flag;
   - records kind `9` and the fault address (context `+0x84`/`+0x88`);
   - redirects the saved PC into the 68K emulator's exception entry and returns "handled".
3. The emulator delivers a **68K bus error** through vector 2. Read live, the vectors were:
   - vector 2 (`0x8`) and vector 3 (`0xC`): `0x000A0000`;
   - vectors 4–9: `0xFFFFFFFF`;
   - Line-A (`0x28`): valid.
4. **DSI #2:** the emulator fetches the first handler instruction (`lha r27,0(r24)`, `r24 = 0x000A0000`, PC `0x6806D700` / `0x6806D740`). The address is unmapped (nub reads return `0xEE` filler).
5. The flag is still set, so the handler branches to `RunEmulator+0x43C` (`0x00000000`, tagged `'Dbl '`). The resulting `kIllegalInstructionException` re-enters the same handler. It recurses, with the stack falling about `0x3F0` per level, until the task dies.

### 2.3 Who Writes `0x000A0000` — QuickDraw `InitializeCursors` (`VERIFIED`)

`System Libraries:Quickdraw` (SHA-256 `8f2f2dae…`), `InitializeCursors` at Ghidra `0x1005F21C` (code `+0x5F21C`):
- allocates the cursor-globals record `CG` (`NewPtrSysClear(0x16)`) and stores it at `ExpandMem+0x1E0`;
- writes Fixed `10.0` to `CG[1]+8` (`stw r6,8(r4)`, code `+0x5F5BC`) and `CG[1]+0xC` (`stw r5,12(r8)`, code `+0x5F5CC`);
- only then calls `AllocCursor` → `vAllocCrsr`, which does `CG[1] = NewPtrClear(0x46)`.

`CG[1]` is still NULL at the stores, so they land on logical `0x8`/`0xC`, which are 68K vectors 2 and 3. The record allocated afterwards is zero-filled. No QuickDraw cursor function was found reading `+8`/`+0xC` (a heuristic search over 15 functions). Removing the stores therefore leaves the cursor record exactly as it has always been at run time.

The other vector writers (`VERIFIED`, same store watch):
- `LowMem` `InitLowMemForSys` fills `0x0`–`0x240F` with `0xFF`;
- `68kEnvironment:Initialize68KEnvironment` (SHA-256 `a8ceeeb1…`) sets `LMSetAutoInt1..7`, `LMSetUnassigned2` and `LMSetLine1010` (a 68K stub escaping to native code with `FE04`);
- nothing in D11E4 installs vectors 2–9.

### 2.4 The Native Contract — BusErrProbe A/B (`VERIFIED`)

BusErrProbe (`tests/b3_native_reference/busprobe/BusErrProbe.s`, 68K) runs four tests:
- **T1** reports vectors `0x8`/`0xC`;
- **T2/T3** perform loads and a store to unmapped addresses with the program's own handler at `0x8`;
- **T4** performs one unhandled load.

| Machine | T1 vectors | T2/T3 | T4 |
|---|---|---|---|
| Quadra 800, System 7.5.5 (68K reference) | `000304D6` / `000304D8` | delivered, frame format 7, resumed | "…unexpectedly quit, because an error of type 1 occurred"; system continues |
| Power Mac 7500, System 7.5.5 (PPC reference) | `0006FA76` / `0006FA78` | delivered, format $B, resumed | same alert |
| Copland B3, before the fix (`20261201_131409`) | `000A0000` / `000A0000` | delivered, format $B, resumed | double-fault recursion at `0x6F312E44`, "Unhandled task exception … `'BEPr'`"; no alert |
| Copland B3, final image (`20261201_162200` `pm7500`, `20261201_164655` `pmg3dt`) | `012E9A90` / `012E9AB0` (R1 descriptors) | unchanged: `fv=B008`, `fa` = accessed address, resumed | **"The application "BusErrProbe" has unexpectedly quit, because an error of type 1 occurred."**; system continues |

The 7.5.5 handler, disassembled live on the 68K reference, is a `bsr.s` stub table feeding a dispatcher at `0x30484`. The dispatcher sets `DSErrCode` (`0x0AF0`), then takes the Process Manager application path, the debugger chain, or `_SysError`.

### 2.5 Copland's Application-Death Path and the Finder Alert Gate (`VERIFIED`)

**Path (static RE):**
1. `ProcessServer` (`Server Libraries:ProcessServer`, SHA-256 `66e3175d…`) launches each application with a kernel termination notification `{queue, p1 = process entry, p2 = 'dead'}`. The kernel supplies `p3` = the termination status (`ExitTask(options, exitStatus)`).
2. On `'dead'`, ProcessServer deletes the kernel process and calls `internalSendAppDiedMsg(entry, p3)` (Ghidra `0x100016DC`). That function sends only if the **launcher's** process entry has flag `0x100` (acceptAppDiedEvents) at `+0x92`, and addresses the event to the launcher's PSN.
3. `sendAppDiedMessage` (`0x100062E0`) builds `'aevt'/'obit'` with `'errn'` = status and `'psn '`, and sends it with `AESendEvent(ev, 0, 0x1000, 0, 0x3c)`.
4. In the Finder (`Finder` SHA-256 `96ec7d7b…`), `TProcessList::Command` (`0x100849B4`) calls `AlertErr(4000, …)` (`0x100A7888`) for a status that is neither 0 nor `0x4E22`. That calls `PresentAlert(…, 0x8A2, …)` (`0x100A79D0`).

**Gate (PC trace, run `20261201_161400`, temporary environment-gated DingusPPC PC hook since removed).** The Finder's runtime code was at Ghidra + `0x5FA0BA20`, identified by `PresentAlert`'s entry hit with `r4 = 0x8A2` and `r25 = 0xFA0`.

| Ghidra PC | Instruction | Observed | Meaning |
|---|---|---|---|
| `0x100A7BE8` | `cmplwi r0,0` after `bl TThread::CanInteractWithUser` (`0x1001A330`) | `r3 = 0` | the thread may not interact |
| `0x100A7C98` | `cmplw r0,'null'` on the descriptor at `0x16C(r1)` | `r0 = 0x6E756C6C` | the `'auto'` override descriptor is `'null'`, so it cannot help (why v2 failed) |
| `0x100A7D10` | `cmplwi r0,0` → `bne 0x100A7E28` | `r0 = 1` | branch around the `Alert` call (`bl 0x101746E0` at `0x100A7E1C`) |
| `0x100A7E28` | (taken path) | hit | `Alert()` is never reached |

`TAEvent::CanInteractWithUser` (`0x1001186C`) reads attribute `'inte'` as `'enum'`:
- `'alwi'` → true;
- `'nevi'` → false;
- default `'cans'` → (argument == 1), and the Finder passes 0.

ProcessServer sets no `'inte'`, so the result is always false. Setting `'inte'` = `'alwi'` on the `'obit'` is the smallest change that makes Copland's own Finder show its own alert.

### 2.6 Why CST-15 Was Revised (`VERIFIED` evidence; owner decision 2026-12-01)

The original CST-15 expected CST Runner's native task exception handler to recover a fault taken inside 68K emulation. Native 7.5.5 never does that, and by the kernel contract (§2.1) the fault is not routed to the native handler. The owner approved the revision with the re-scope:
- **(i)** each protected 68K access is made with the 68K code's own bus-error handler, exactly as BusErrProbe T2/T3;
- **(ii)** an unhandled 68K fault happens in a separate application, which must end alone with the native alert.

The first full run of the new CST-15 already showed (i) passing on the R1 image: every access arrived as one format-$B frame with the right fault address (§4).

---

## 3. Code, Shim, or Patch Changes

### 3.1 Binary patches and additions (applied by `b2s_golden_patcher.py`)

| ID | Fragment / file | Change | Rationale |
|---|---|---|---|
| `F-24q` | `System Libraries:Quickdraw` (data fork `0x6222C`, 36 bytes; code `+0x5F5BC`, `+0x5F5CC`) | `90c40008` (`stw r6,8(r4)`) → `60000000`; `90a8000c` (`stw r5,12(r8)`) → `60000000` | Removes the NULL stores onto vectors 2/3; the record is unchanged (§2.3). Owner-approved option Q2. |
| `F-24-R1-68kEnvironment-weak-import` | `System Libraries:68kEnvironment:68kEnvironment` (2,460 → 2,504 B, SHA-256 `a8ceeeb1…` → `06e0ebdc…`) | One **weak** import-library entry, `68kExceptionVectors`, with no symbols, appended to the loader section | CFM loads and initializes the library before `68kEnvironment` in every Blue Box context. Apple's code is untouched. |
| `F-24-R1-68kExceptionVectors-file` | new `System Libraries:68kEnvironment:68kExceptionVectors` (CNID 1002; data 1,840 B, SHA-256 `00148f22…`; resource fork 406 B, `cfrg` cloned from `68kEnvironment`) | `shlb`/`maxx` library file added with hfsutils; MDB `drLsMod` and the folder's `dirMdDat` restored afterwards | Keeps the build bit-reproducible. |
| `F-24f-ProcessServer-obit-interact-alwi` | `Server Libraries:ProcessServer` (45,840 → 45,916 B, SHA-256 `66e3175d…` → `413f8db2…`; applied only to the verified original) | See below | Makes the Finder's `CanInteractWithUser` true for `'obit'` (§2.5). |

**`F-24f` in detail** (`install_obit_interaction`, `pef_append_import`, `_obit_region_code`):
- **Append-only import.** A 13th import-library entry, `AppleEventsPreemptive`, holds one symbol, `AEPutAttributePtr` (class 2, index 55). Existing symbol indices and relocations do not move. The loader offsets (`relocInstrOffset`, strings, hash) shift by 28 + 6 bytes; the hash table stays 4-aligned.
- **TOC slot.** The data section's zero-filled tail grows by 4 bytes (`totalSize` `0x3D00` → `0x3D04`). The new slot is at data `+0x3D00` = `r2 + 0x3B94`; the TOC base is data `+0x16C`, read from the main TVector.
- **Relocations.** Appended to the data section's block (count 5 → 8): `RelocSetPosition(0x3D00)` = `A000 3D00`, then `RelocSmByImport(55)` = `6037`.
- **Code.** `sendAppDiedMessage` region code `+0x631C`..`+0x6417` (63 instructions) is rewritten with the same calls and arguments, plus an inline cross-TOC call:
  ```
  lis r0,'al' ; ori r0,r0,'wi' ; stw r0,0x4c(r1)          ; 'alwi' in a free frame slot
  addi r3,r1,0x44 ; 'inte' -> r4 ; 'enum' -> r5 ; addi r6,r1,0x4c ; li r7,4
  lwz r12,0x3b94(r2) ; lwz r0,0(r12) ; stw r2,0x14(r1) ; mtctr r0 ; lwz r2,4(r12) ; bctrl ; lwz r2,0x14(r1)
  ```
  To make room, the status checks after the `'errn'` and `'psn '` `AEPutParamPtr` calls were dropped; every status is still stored at `0x40(r1)` for the unchanged epilogue. The stack frame is 80 bytes, and `0x4C`–`0x4F` is otherwise unused (verified in the function's prologue and epilogue). The new code was disassembled and checked before the first build.

### 3.2 Project sources

- **`source/copland/system/blue_box_68k_exception_vectors.c`** (new, C99, freestanding). Eight handlers `BlueBox68K_BusError` … `BlueBox68K_Trace` call `BlueBox68KExceptionExit(n)`, which writes `DSErrCode` (`0x0AF0`) and calls `ExitTask(0, n)` (vector *n* → 7.5.5 error *n* − 1).
  - `gVectorDescriptors[8]` are 32-byte routine descriptors (`0xAAFE`, version 7, `kPowerPCISA`, `kUseNativeISA`).
  - `BlueBox68K_InitializeVectors` (the CFM init) fills vectors 2–9 only where they hold `0xFFFFFFFF` or 0.
  - Manifest: `config/pef/blue_box_68k_exception_vectors.json`; `Makefile` target `build/pef/68kExceptionVectors.pef`.
- **`tools/image-analysis/b2s_golden_patcher.py`:** the `F-24q` `patch_file` entry, the R1 helpers (`pef_add_weak_import_library`, `library_cfrg`, `install_blue_box_68k_vectors`, `add_blue_box_68k_vectors_file`) and the `F-24f` helpers above. CLI `--blue-box-68k-vectors PEF` applies R1 and `F-24f` together. The ineffective static `F-24f` v2 patch was removed.
- **CST-15 revision:**
  - `tests/b3_stress_suite/guest/cst_bluebox.c` gains a 214-byte 68K routine `k68_guarded`, assembled from `tests/b3_stress_suite/guest68k/cst15_guarded.s`. It installs its own vector-`0x8` handler for one access and records the frame.
  - New `probe68()` and `helper_alert_probe()`: `GetNextProcess`/`GetProcessInformation` checks that the Finder is the helper's launcher, `FSpCreate` creates "CST Go", and waits use `WaitNextEvent` with null events only.
  - `cst.h`: `ProcessInfoRec` (60 B), `EventRecord`, 4-argument `CST_PROCINFO_C`. The manifest gains 4 InterfaceLib imports.
  - `cst_runtime.c`: `cst_elapsed_us` now handles more than 2³² time-base units without libgcc division. The old code saturated at `0xFFFFFFFF`, i.e. `ms=4294967`.
  - `tests/b3_stress_suite/guest68k/cst15_fault_helper.s`: "CST Fault Helper" (`APPL`/`CSTF`, a Startup Item). It idles in `WaitNextEvent` until `Startup Items:CST Go` exists, then makes one load from `0xFC000000`. `build.sh` assembles both 68K sources in the `m68k-binutils` podman image.
  - `tests/b3_stress_suite/run_cst.py`: builds and installs the helper, and on the `CST-15 ALERT-CHECK` marker runs `check_cst15_alert()`:
    - binarized template search for the stop icon and the "…error of type 1" line (`tests/b3_stress_suite/reference/`, cropped from run `20261201_162200`);
    - clicks OK and checks that the alert is gone;
    - a failed check turns CST-15 into FAIL.
- **Unit tests:**
  - `tests/unit/test_pef_weak_import.py`: 5 tests, including the appended import/TOC/relocation layout and the `'obit'` region code;
  - `tests/unit/test_b2s_golden_patcher.py`: `F-24q` fixture; the `F-24f` v2 fixture removed.
- **Diagnostics used and removed:**
  - DingusPPC store watch (EA `0x8`–`0x2F`) and PC watch (`COPLAND_F24_PCWATCH`). Diffs are kept in `build/ghidra/f24/`, and `dingusppc-copland-src/cpu/ppc/ppcexec.cpp` and `ppcmmu.cpp` are restored.
  - Harness options added and kept: `--capture-halts-after`, `--capture-reads`, `--capture-resource-chain`, `--post-action`.

There is **no kernel change** and no change to the `Emulator` fragment.

---

## 4. Verification Matrix

All Copland runs use 128 MB; harness: op 105 `W = 1` propagation, plus `--auto-continue-llnub --decline-task-exceptions` for STRESS-07. Screenshots are under `screenshots/2026-12-01/<run>_<machine>/`.

| Run / Task ID | Machine | Image | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|
| `20261130_163914` / `20261130_165054` | `pm7500` / `pmg3dt` | B3 pre-F-23 | CST-15: "Unhandled task exception at `0x6F306E44` / `0x7B2BCE44` … `kIllegalInstructionException`" | — | **FAIL (F-24 isolated)** |
| `20261201_131409_busprobe` | `pm7500` | `43795141…` | T1 `vec08=000A0000`; T4 recursion at `0x6F312E44` | `busprobe_t002.png` | **FAIL (baseline)** |
| `20261201_141718_cst` | `pm7500` | `F-24q` staged | vectors `0xFFFFFFFF`; CST-01..14 PASS; 132 halts; UNEXPECTED 1 (CST-15) | `cst_final.png` | **FAIL (CST-15)** |
| `20261201_151334_buserrprobe` | `pm7500` | `F-24q` + R1 (`206e8257…`) | T1 `vec08=012E9A90`; T4: no double fault, status 1, no alert | `busprobe_t060.png` | **PARTIAL** |
| `20261201_151718_cst` | `pm7500` | `F-24q` + R1 | CST-01..14 PASS; 68 halts; UNEXPECTED 0; old CST-15 ends CST Runner | `cst_final.png` | **FAIL (old CST-15)** |
| `20261201_161400_buserrprobe` | `pm7500` | `F-24f` v2 (diagnostic) | PC trace: `CanInteractWithUser` = 0; `Alert` skipped | — | **diagnostic** |
| `20261201_162200_buserrprobe` | `pm7500` | final (`d9f05ca3…`) | T2/T3 `fv=B008`; asserts `:172`/`:1704` present; alert drawn | `busprobe_t060.png` | **PASS** |
| `20261201_163235_cst` / `20261201_163557_cst` | `pm7500` | final | CST-15 (i) all as expected; helper via Finder `'odoc'` never launched (errn 0) | `cst15_alert_0.png` | **FAIL (harness design, §2.1)** |
| `20261201_163937_cst` | `pm7500` | final | helper launched by the Finder; "did NOT end within 30 s" (`DelayFor` wait) | `cst_final.png` | **FAIL (harness design, §2.1)** |
| `20261201_164119_cst` (CST-15 only) | `pm7500` | final | "helper: ended (43 ticks after CST Go)"; alert check `PASS` | `cst15_alert_0.png`, `cst15_alert_dismissed.png` | **PASS** |
| **`20261201_164300_cst_pm7500_all`** | `pm7500` | final | CST-01..15 PASS; `SUITE END pass=13 fail=0`; 72 halts, 72 propagated; expected unhandled 1 (CST-10 stack overflow); **UNEXPECTED 0**; CST-15 `ms=6170` | `cst15_alert_0.png`, `cst15_alert_dismissed.png` | **PASS** |
| **`20261201_164506_cst_pmg3dt_all`** | `pmg3dt` | final (`6d8c77ce…`) | CST-01..15 PASS; 72 halts, 72 propagated; **UNEXPECTED 0**; helper ended 47 ticks after CST Go; CST-15 `ms=5869` | `cst15_alert_0.png`, `cst15_alert_dismissed.png` | **PASS** |
| **`20261201_164655_buserrprobe_pmg3dt`** | `pmg3dt` | final | T1 `vec08=012E9A90`; T2/T3 `fv=B008`; alert icon + "type 1" line matched | `busprobe_t060.png` | **PASS** |
| **`20261201_164846_STRESS_07`** | `pmg3dt` | final | `verdict=SURVIVED faults=0` (31 known-benign messages recorded, not counted) | `06_after_depth_storm.png` | **SURVIVED (0)** |
| **`20261201_165139_STRESS_07`** | `pm7500` | final | `verdict=SURVIVED faults=0` (23 known-benign) | `06_after_depth_storm.png` | **SURVIVED (0)** |
| `make check` | host | — | ctest 3/3; unit tests incl. `test_pef_weak_import.py` 5/5; PEF + Markdown checks | — | **PASS** |

**Per-test `0x044d` halts** (`pm7500`, `20261201_141718` → `20261201_164300`): CST-08 9 → 9, CST-09 4 → 4, CST-10 7 → 7, CST-11 47 → 47. CST-15 went from 65 (the double-fault recursion) to 5, all passed to handlers. The `pmg3dt` total is the same (72).

**CST-15 (i) signatures** (`20261201_164300`): every protected access reported "68K bus error delivered to the program's own handler: hits=1 fv=B008 fa=<accessed address>":
- store into a user-RO area;
- load from a user-excluded area;
- store into a user-excluded area;
- value-preserving write to `Debugger:LLDebugStr` (`0xC010C438`);
- load from a supervisor-only area.

Protected words stayed `6800CAFE`. 200 + 200 + 200 Mixed Mode calls were exact.

**Reproducibility:**
- two independent rebuilds from `04057473…` gave `d9f05ca3…` (`pm7500`) and `6d8c77ce…` (Gossamer), identical to the promoted images;
- the staged R1 image was also bit-reproducible (`206e8257…`, twice).

---

## 5. Synchronized Documentation & Next Failure Isolation

**Synchronized documents:**
- [Failure ledger](../../testing/B2S_Standardized_Stress_Failure_Ledger.md) (F-24 entry → CLEARED);
- [Chronological History](../Copland_Project_Chronological_History.md) Stage 33;
- [current-status](../../progress/current-status.md);
- [development-log](../../progress/development-log.md);
- [documentation index](../../README.md);
- [CHANGELOG](../../../CHANGELOG.md);
- [CST specification](../../testing/CST_Suite_Specification.md) (CST-15 revised, verification record);
- [F-24 Re-Scope](F24_Rescope_Native_7.5.5_Exception_Semantics.md) §10;
- [68K side-by-side rationale](../B3_68K_Side_By_Side_Reference_Rationale.md);
- [stress environment README](../../../tests/b2s_stress_env/README.md) (new golden hashes).

**Open items carried forward (not failures):**
1. **R3:** the Blue Box reports `SysVersion = 0x0800` to 68K programs, where native machines report 7.5.5 (BusErrProbe T1, every run). **Dropped by the owner (2026-12-01)** unless the comparison runs show a program behaving differently because of it.
2. **Comparison runner and scenario A-10** (another program works after an unexpected quit). CST-15 (ii) covers the system side: after the alert, the Finder and CST Runner keep running.
3. **Toolchain reproducibility of `68kExceptionVectors.pef` (`VERIFIED` difference).** Built with Ubuntu 24.04 `powerpc-linux-gnu-gcc` 13.3 (clean container), the PEF is `8ca9eff7…`; with this machine's Fedora GCC 16.2 it is `00148f22…`. A reader following the Beta B3 Windows Setup Guide would get a functionally equivalent but not byte-identical image. **Resolved (owner decision 2026-12-01):** the canonical PEF is tracked at `config/pef/canonical/68kExceptionVectors.pef`, and the patcher warns about any other copy. In a fresh Ubuntu 24.04 container, the guide's Part 9 commands now reproduce `d9f05ca3…` / `6d8c77ce…`.
4. Copland's Finder accepts `'odoc'` for an application without launching it (§2.1). It is recorded as a D11E4 behaviour difference from System 7.5 (`VERIFIED` reply; mechanism `STRONGLY SUPPORTED`). It was not pursued further, because no B3 test depends on it.

**Next failure isolation:** none isolated by this work. Every CST-01..15 and STRESS-07 run on the final images ended with 0 UNEXPECTED events.
