# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-11 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB11-REPORT`  
**Date:** 2026-12-08  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige G3 (`pmg3dt`, Open Firmware `2.0f1`, PowerPC `750`) under DingusPPC. Native references: System 7.5.5 on QEMU `q800` (68K) and on the PowerPC reference machine; both quit MacDraw Pro cleanly after Cancel.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime). Evidence images: promoted goldens `83b9a155…` (`pm7500`) / `38e47c13…` (Gossamer); release candidates `st_pm7500_b3c.img` `aa291f15…` and `st_gossamer_b3c.img` `055017bc…`, with their program copies `build/compare/scratch/st_pm7500_b3c_programs.img` and `st_pmg3dt_b3c_programs.img`.  
**Status:** **FAILURE FBB-11 CLEARED on both machines on the release-candidate images (`VERIFIED`)**; it goes into the goldens at the next promotion, after the full CST on all current builds. The owner gave the number and chose the fix (option B) on 2026-12-08.

**Update (2026-12-17):** promoted. The FBB-11 release candidates, which carry the FBB-11 fix, became the final B3 golden images on 2026-12-08 ([Chronological History](../history/chronology.md), Stage 41; image check in §4 below). This status line is kept as written on its date.

**Failure-series note:** FBB-11 belongs to the FBB sub-series (68K-runtime failures) of the Beta F-Series. It was found by the B3 closure pass on 2026-12-08.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** At MacDraw Pro's first launch, Cancel in the "Please personalize your copy" dialog crashes the program on both machines: "MacDraw Pro has unexpectedly quit, because an error of type -2,418 occurred".
- `pm7500`: run `20261208_030820`.
- `pmg3dt`: run `20261208_062456`, nub `Unhandled task exception at 0x7AD48068, task 'dPro', type kExcludedMemoryException (0x300, data access)`.
- Both 7.5.5 references close the dialog and quit cleanly.

**Cause (`VERIFIED`).** MacDraw keeps the dialog's DialogRecord in a 68K stack frame and calls `ExitToShell` with the dialog still linked into its window list. On Copland the 68K stack is the application task's native stack. The native `ExitToShell` path (the Mixed Mode switch and `Processes`) reuses that stack memory before any Window Manager cleanup runs. Then the window walks at quit read native frames as if they were a window record:
- FBB-6's `HideApplicationLayer` → `ShowHideLayer`;
- without FBB-6, D11E4's own `TERM_Windows` → `TerminateAction`.

`SetRectRgn` / `EmptyRgn` then fault on a garbage region handle.

**Fix (owner option B).** Patch Apple's `Windows` library so that its quit-time walks skip windows whose port lies in a "released stack" range, and have R1 (`68kExceptionVectors`) set that range to the quitting application's task stack:
- **Windows:** a zero-filled 8-byte `[low, high)` slot in its data, and six code sites (`TerminateAction`, the `ShowHideLayer` hide loop, `CalculateLayerAggregate`, two in `SET_NextWindowData`, one in `GET_NextWindowData`) branch to small stubs that test the window's port against the range.
- **R1:** `MarkReleasedStackForWindows()` writes the range at `ExitToShell` and at the 68K exception exit, before any window walk.

While the range is zero (every application that is not quitting), Windows behaves exactly as before.

**Result (`VERIFIED`).** On both machines Cancel now quits MacDraw cleanly, the Finder is clean, and MacDraw launches again, personalises and quits normally: `pm7500` run `20261208_111053`, `pmg3dt` run `20261208_113827`, 0 task halts.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Fault site and back chain (`VERIFIED`, `pm7500`, run `20261208_053008`)
- The fault is in `_eSetRectRgn` (+0x58).
- Back chain: `_eSetRectRgn` ← `_eSetEmptyRgn` ← `ShowHideLayer` ← `_eHideLayer` ← `68kExceptionVectors` (data fork `+0x11CC`, located by mapping the frame's code bytes to the HFS extent, run `20261208_053523`) ← trap glue.
- That caller is R1's FBB-6 `HideApplicationLayer`, called from the `ExitToShell` hook (`BlueBox68K_ExitToShellCleanup`).
- On `pmg3dt` the PC ends in the same `…068`, so the same site is `STRONGLY SUPPORTED` there (no G3 register capture).

### 2.2 The window (`VERIFIED`, run `20261208_054049`)
- The application layer's window data `0x03838040` has its port (+8) at `0x035C54E0`, inside the Blue Box task's stack.
- port+0x18 (visRgn) = `0x692EF020`, the handle `SetEmptyRgn` faulted on; its "master pointer" reads `'dflt'`.
- `ShowHideLayer` (Windows `2a3cac6e…` analysed; the golden's `8770c5ad…` after F-23 has the same offsets) empties each window's visRgn. `TerminateAction` reads port+0x6E/+0x72 while the layer is visible.

### 2.3 Not caused by FBB-6 alone (`VERIFIED`, run `20261208_054619`)
A scratch R1 without the `ExitToShell` hide still faults. D11E4's own `TERM_Windows` → `_eEachWindow` → `TerminateAction` → `_eUnionRgn` → `_eEmptyRgn` faults on the same window, followed by a `SysError (-2526)` flood.

### 2.4 The record is already overwritten when the hook starts (`VERIFIED`, trace run `20261208_055401`)
- At hook entry (SP `0x035C5770`) the classic `WindowList` holds one window, `0x035C54E0`.
- Its fields are already native data: kind 0, visRgn `0x035C5648` (a stack address), strucRgn `0x0001037D`.
- So neither copying nor closing the record from the hook is possible. This ruled out a pure R1 repair (owner option 1 as first drafted) and led to option B.

### 2.5 Windows internals used by the fix (`VERIFIED`, Ghidra, `Windows` `8770c5ad…`)
- `WindowData`: +0 WindowRef, +8 port, +0xC next, +0x14 owner, +0x18 layer, +0x28 flags, +0x2C saved visRgn, +0x34 class.
- A spare bit in the +0x28 flags is not safe: public masks change that word. So the fix keeps the range in a data slot instead.
- `SET_NextWindowData` writes port+0x90, so a dead record would also be written to. `GET_NextWindowData`, when layer+0x33 is set, calls `GetValidatedNextWindowData`, which reads port+0x90.
- The Windows TOC is data `+0x644`. The new slot lies at TOC + `0x8E90`, beyond a 16-bit displacement, so the stubs use `addis`+`lwz`.

### 2.6 Why the range is the task stack (`VERIFIED`)
- In the Blue Box the 68K stack is the application task's native stack. `CurStackBase` equals `ApplLimit` (`0x402C4EE`), so the classic low-memory globals cannot bound the stack.
- R1 therefore asks the kernel: `GetTaskInformation(CurrentTaskID(), 1, &info)` gives `stackLimit` (+32) and `stackSize` (+36).
- R1 only writes the range when its own SP lies inside it, so a wrong answer cannot hide live windows.

### 2.7 Pre-existing signals, not part of FBB-11 (`VERIFIED`)
- 14–35 `WindowAccessors.c:690 "WindowRefToWindowData((theWindowRef)) != 0"` asserts appear in normal MacDraw sessions (runs `20261208_014758`, `021251`, `021727`, before the fix).
- `WindowEvents.c:976` (`exception_PostUpdateEvent_rgnToUpdate`) appears at MacDraw's first launch and is known benign.
- The speckled desktop pattern after a MacDraw quit is pre-existing (run `20261208_014758`).

## 3. Code, Shim, or Patch Changes

- **`tools/image-analysis/b2s_golden_patcher.py`:**
  - constants `WINDOWS_PATH`, `WINDOWS_B2S_SHA256` (`8770c5ad…`), `WINDOWS_TOC` (`0x644`), `WINDOWS_DEAD_RANGE_DISP` (`0x8E90`) and `WINDOWS_DEAD_SITES` (six sites);
  - `_windows_dead_stub()` and `windows_dead_stack_pef()`;
  - `install_windows_dead_stack_windows()` (step id `FBB-11-Windows-skip-dead-stack-windows`), called under `--classic-compat` right after FBB-10's `install_resources_shadow_map`.
- **The six Windows sites** (code offsets; the words replaced by the branch are repeated in the stub):

  | Site | Branch site (replaced words) | Live path resumes at | Dead window: skip to |
  | --- | --- | --- | --- |
  | `TerminateAction` | `+0x09F8` | `+0x09FC` | `+0x0A44` |
  | `ShowHideLayer` hide loop | `+0x36AC` | `+0x36B0` | `+0x36FC` |
  | `CalculateLayerAggregate` | `+0x31B4` | `+0x31BC` | `+0x31E4` |
  | `SET_NextWindowData` (next) | `+0x59E0` | `+0x59E8` | `+0x5A04` |
  | `SET_NextWindowData` (nil) | `+0x59F4` | `+0x59FC` | `+0x5A04` |
  | `GET_NextWindowData` (validated) | `+0x5958` | `+0x595C` | `+0x594C` |

- **Each stub** does three things:
  1. repeats the replaced words, then loads the port, `lwz port,8(wd)`;
  2. loads the range bounds through `addis tmp,r2,ha; lwz tmp,lo(tmp)` and compares (`cmplw`), branching to the live path when the port is below the low bound or at or above the high bound;
  3. otherwise branches to the skip target.

  The stubs start at code `+0x22174`. The data grows by 8 zero bytes for the range slot (data `+0x94D4` = TOC + `0x8E90`).
- **Windows data fork:** 185,696 B `8770c5ad…` → 185,984 B `5fd56669…`.
- **`source/copland/system/blue_box_68k_exception_vectors.c` (R1):**
  - `CallWindows1` is split into `WindowsRoutine(which)`, which looks up and caches the TVector, and `CallWindows1`.
  - New `MarkReleasedStackForWindows()`. It gets the `HideLayer` TVector and checks that the word at `TV[0] + 0x1C0` (the `ShowHideLayer` hide-loop site, `+0x36AC`) is a branch (opcode 18), i.e. that the patched Windows is installed. It then reads the task's stack bounds (§2.6), requires its own frame address to lie inside them, and stores `[low, high)` at `TV[1] + 0x8E90`.
  - It is called before `HideApplicationLayer()` in `BlueBox68K_ExitToShellCleanup` and in `BlueBox68KExceptionExit`.
- **`config/pef/blue_box_68k_exception_vectors.json`:** imports `CurrentTaskID` and `GetTaskInformation` from `Kernel`.
- **`68kExceptionVectors`:** 22,272 B `2dddd6dd…` → 22,672 B `e9faf417…` (scratch build). At promotion the canonical file, its README table and `CANONICAL_68K_VECTORS_SHA256` are updated.
- **Unit tests:** `tests/unit/test_b2s_golden_patcher.py` `WindowsDeadStackTests`. They check that an unknown `Windows` is refused, check the stub shape, and run the transform on the real `Windows` fragment.
- **Rationale:** the record is gone before any project code runs (§2.4), so the skip has to happen inside Windows' own walks. Scoping it to the quitting task's stack leaves every other window untouched. The owner chose this approach (option B) on 2026-12-08.

## 4. Verification Matrix

| Run | Machine | Image | Check | Evidence | Result |
| --- | --- | --- | --- | --- | --- |
| `20261208_030820` | `pm7500` | promoted | X-MDPC Cancel | error −2,418 | **FAIL** (baseline) |
| `20261208_062456` | `pmg3dt` | promoted | X-MDPC Cancel | error −2,418, `0x044d` at `0x7AD48068` | **FAIL** (baseline) |
| `20261208_025541`, `20261208_061151` | 68K / PPC 7.5.5 references | — | Cancel | dialog closes, clean Finder | reference |
| `20261208_111053` | `pm7500` | `st_pm7500_b3c_programs` | X-MDPC | Cancel → clean Finder (`mdpc_mdpc_cancelled.png`); relaunch, personalise, document, quit; 0 task halts; nub only `WindowEvents.c:976` ×1 (first launch) and `WindowAccessors.c:690` ×14 | **PASS** |
| `20261208_111524`, `20261208_112619` | `pmg3dt` | `st_pmg3dt_b3c_programs` | X-MDPC | harness lost the cursor over the Claris panel; Cancel not pressed | **INVALID** (harness) |
| `20261208_113827` | `pmg3dt` | `st_pmg3dt_b3c_programs` | X-MDPC (Cancel via arrow-shape seek) | Cancel → clean Finder; relaunch, personalise, document (`mdpc_mdpc_document.png`), quit (`mdpc_mdpc_closed.png`); 0 task halts; nub only `WindowAccessors.c:690` ×14 | **PASS** |
| `20261208_121729`, `20261208_153948` | `pm7500`, `pmg3dt` | release candidates | A-01 regression (all seven programs) | launch and quit as on the baselines (`20261207_224009`/`20261208_001254`); 0 task halts; signature multiset matches | **PASS** |
| `20261208_130215`, `20261208_162505` | `pm7500`, `pmg3dt` | release candidates | A-10 crash recovery through the exception exit | the expected BusErrProbe crash; 5 halts / 5 notables, signature sets identical to baselines `20261208_000741`/`013822` | **PASS** |
| `20261208_130730`, `20261208_163056` | `pm7500`, `pmg3dt` | release candidates | A-09 Disinfectant full scan | "963"/"962 total files. 1 error. 0 total infected files."; 0 halts; only known signals | **PASS** |
| `20261208_163402` | `pmg3dt` | release candidate | A-04 G3 boot proof | TattleTech General panel: "Machine = Power Mac G3 (510)" (`tt_tt_general.png`, sha256 `f38c2d7d…`); 0 halts | **PASS** |
| `20261208_164256`, `20261208_164450`, `20261208_164642` | `pm7500`, `pmg3dt`, `pm7100` | promoted finals | full CST batch | `cst_report.json` verdict PASS, CST-01…15 (03…15 on `pm7100`) all PASS, 0 unexpected, `SUITE END`; `pmg3dt` `"native_g3_root": true` | **PASS** |

- **Image check (`VERIFIED`):** against the promoted goldens, the release candidates differ only in the intended files: `Windows` `5fd56669…`, `68kExceptionVectors` `e9faf417…`, `Resources` (FBB-10), and on Gossamer `PSMotherboard` `2dcd9578…` (G3 identity, option B).
- **Harness change:** X-MDPC's Cancel click uses the arrow-shape seek (`"arrow@200,334"`), like MacDraw's OK click in `MDP_FIRST`. The PPC reference keeps its waypoint.
- **Closure (2026-12-08, `VERIFIED`):** the regressions on the candidates (A-01, A-10, A-09 on both machines) and the full CST on all current builds all PASS (matrix above). The candidates were promoted as the B3 golden images the same day; B3 "Piedmont" closed ([ADR-0010](../decisions/architecture-decision-records/ADR-0010-b3-closure-and-b4-carry-forward.md)).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: B3 Native Comparison, closure-pass notes (FBB-11). History: next Stage. Progress: `current-status.md`, `development-log.md` (2026-12-08). Index: `documentation/README.md`. `CHANGELOG.md`. ADR-0010 (owner decision 4).
- **Not done (owner's option 3, not investigated):** a gap between the 68K stack pointer and the native frames at the 68K-to-native switch would keep stack-resident records alive through `ExitToShell`, as on 7.5.5. That would be a wider change.
- **Open (`UNKNOWN`):** with the range set, the dead window stays linked until the layer is torn down, and no area is repainted for it. In the tested runs nothing was left on screen, because the dialog's area was already redrawn by the Finder. Other programs that quit with stack-resident windows have not been surveyed.
- **Seen 2026-12-19 (`VERIFIED`):** a test program (WinCrash) whose `WindowRecord` is on its stack, crashing with an unhandled bus error, leaves that window's pixels on screen after the "unexpectedly quit" alert. This happens on `pm7500`, `pmg3dt` and `pm7100`, on the first crash of a boot as well as the second. The System 7.5.5 PowerPC reference leaves nothing. Runs and the FBB-12 two-crash test: [FBB-12 deep dive](FBB-12_exception-exit-cleanup.md) §5. Possible fixes: repaint the dead window's area when the layer is hidden, or option 3 above. Not numbered (owner's call).

## 6. Addendum 2026-12-23: the current port also lies in the released stack (repaired)

**What was missed.** MacDraw's dialog is not only in the window list. It is also still the **current port** (`qd.thePort`) when `ExitToShell` runs. The FBB-11 repair covers Windows' walks over window records; it does not cover the current port.

**Evidence (`VERIFIED` unless marked).**
- On the new disk of 2026-12-23 X-MDPC crashed in 4 of 4 runs on `pm7500`, with the same registers each time. 22 earlier runs on older disks passed.
- Call chain: `ExitToShell` hook → `HideApplicationLayer` → `HideLayer` → `ShowHideLayer` → `AdjustToNewWindowActivation` → `ActivatePalette` → `ActivatePaletteCore` → `FindIntersectingDevices` → `EachWindow` → `IntersectingDevicesEachWindow` → `LocalToGlobal` → `BitsToMap(&thePort->portBits)`. The window visited is a live one.
- The current port is the dead dialog at `0x01FC54E0`, in the released stack. Its `rowBytes` word is by then the low half of a TOC pointer that `LocalToGlobal` saved in its own frame (`0x029BCB64` → `0xCB64`). `BitsToMap` takes a colour port to be one whose `rowBytes` has bits 15 and 14 set, so it follows a garbage handle: data access exception at QuickDraw code `+0x1774`.

**Why the passing runs were luck (`STRONGLY SUPPORTED`; the TOC of the passing disks is still to be measured).** With another load address of QuickDraw's data the half word has other top bits. `LocalToGlobal` then computes garbage and nothing is seen. The same memory was read on every one of those runs, so a passing run alone proves nothing.

**Repair.** `LeaveDeadStackPort()` in R1, called on both ways out (the `ExitToShell` hook and the 68K exception exit) after `MarkReleasedStackForWindows()` and before any window walk. If `GetPort` lies in the range stored in Windows (the same range the window walks use), it makes the Window Manager port current (`GetWMgrPort`, `SetPort`). Otherwise, or without a range, nothing happens.
- That port exists already (nothing is allocated, so a full heap cannot make it fail), `TERM_Windows` does not close it, and `INIT_Windows` and Windows' own drawing (`GetSetWMgrPort`) make it current themselves (`VERIFIED`, disassembly).
- `GetPort` and `SetPort` use the word native QuickDraw reads: `_eGetQDGlobals` returns `*A5 - 202`, so `thePort` at `+202` is `*(*A5)`, the 68K program's `qd.thePort` (`VERIFIED`, disassembly).
- `SetPort` only stores the new pointer; it does not read the old port. Windows' routines that save and restore the current port (also FBB-13's `RedrawAll`) now restore the live one.

**Other state that could point into that stack (read, not run).**
- Current `GDevice`: a handle, not stack memory; the path walks the device list. Safe (`STRONGLY SUPPORTED`).
- `visRgn` and `clipRgn` of the old port: not read once another port is current.
- The dead window record itself: `EachWindow` is not one of the six patched walks. For every window, `IntersectingDevicesEachWindow` first calls `WhatPal`, which reads `rowBytes` in the record itself (`VERIFIED`, disassembly). In the crash run the walk had already passed the first window of the list, very likely the dead dialog, without a fault before it stopped at a live one (`STRONGLY SUPPORTED`); the repaired runs pass the same walk.
- Palettes' `UpdateDevices` follows the window chain through the records (`nextWindow` at `+144`) only if a screen's colour table changed. A program that has its own palette and also quits with a window on its stack could still fault there (`HYPOTHESIS`; no such program tested). Taking the dead windows out of the layer's list before the hide would cover every such read.
- The layer's active window, used by `AdjustToNewWindowActivation` for the deactivate event: the search reads the dead record's `visible` byte, which is mapped stack and cannot fault. `CurActivate` and `CurDeactive` have no caller on this path (`VERIFIED`).
- Dialog Manager and TextEdit current records: no call of either is on this path.

**Tests.** Host test `unit_r1_exit` (both exits from the library source: order of the calls, port inside and outside the range, nil port, no range).

**Live verification (pm7500, MacDraw Pro first launch, Cancel, quit; the same disk layout each time):**

| Run | Disk | Port at quit → after the repair | QuickDraw TOC | Result |
|---|---|---|---|---|
| `20261223_173658` | old R1 | `01FC54E0`, not changed | `029BCB64` (bits 15, 14 = 11) | crash, as before |
| `20261223_173700` | old R1, batch 13 sound files | `01F8F4E0`, not changed | `02986B64` (bits 01) | PASS by luck: the port is just as dead |
| `20261223_173702` | repaired R1 | `01FC54E0` → `6B6FF3A0` | `029BCB64` (bits 11) | PASS |
| `20261223_174146` | repaired R1 without the test's log lines | not logged | not logged | PASS |

The second run shows why the failure appeared only now: the port was always dead, and the larger sound files moved QuickDraw to an address whose low half looks like a colour port (`VERIFIED`).

