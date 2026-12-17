# Copland D11E4 Beta B3 "Piedmont" — `pm7500` Failure FBB-6 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB6-REPORT`  
**Date:** 2026-12-05  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC. Native reference: DingusPPC Power Mac 7500 running System 7.5.5 (PowerPC). Beige G3 (`pmg3dt`) not yet run for this failure.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"). Evidence images are scratch builds of the comparison image with the test programs installed (`build/compare/scratch/c6_programs.img` … `c32_programs.img`); the promoted golden images are unchanged.  
**Status:** **FAILURE FBB-6 DISSECTED & CLEARED ON SCRATCH IMAGE `c32` (`VERIFIED`); NOT YET PROMOTED.** TattleTech A-01 ×40 on `c32`: no crash. All five exception exits, three of them with the odd A5 that crashed every time on `c28`–`c31t`, end as on System 7.5.5, with the Finder's "unexpectedly quit" alert and the Finder alive. The A-01 (all seven programs), X-MN, A-05 and A-10 regressions are identical to the earlier images. Open and deferred by the owner: why TattleTech takes a 68K exception at quit (§5).

**Update (2026-12-17):** promoted. The FBB-6 fix is in the Beta B3 images promoted on 2026-12-06 ([Chronological History](../Copland_Project_Chronological_History.md), Stage 35). This status line is kept as written on its date.

**Failure-series note:** FBB-6 belongs to the **FBB sub-series** of the Beta F-Series: failures in the 68K runtime (the Blue Box) found by the System 7.5.5 comparison (owner decision 2026-12-02). The owner gave the number on 2026-12-05 and chose each fix approach (§3).

---

## 1. Executive Summary

**Symptoms (`VERIFIED`, 2026-12-04).** TattleTech 2.84 sometimes takes the Finder down when it quits.
- **Crash:** TattleTech's task (`'Tt…k'`) faults with `kUnmappedMemoryException` in QuickDraw, `CFMx` faults at `0xC00A2050`, and the Finder faults in `_eDisposePixPat` and `CalcVisBehindAggregate`. The TattleTech folder window is left half drawn.
- **First recorded as a launch crash.** It was then shown to be a quit crash: the A-01 recipe quits TattleTech right after launch.
- **Rate:** it hit the crash in some runs and quit cleanly in the rest. On 7.5.5 the program quits normally.

**Root cause (`VERIFIED` mechanism; trigger `UNKNOWN`).**
1. **TattleTech takes a 68K exception at quit.** It is mostly a bus error (emulator PC `0x68066350`, `0x6806D700`, `0x6806624C`, `0x6806626C`), once an address error. It happened in 18 of 138 TattleTech runs on `c28`–`c32` (§4). At the bus error, the 68K A5 is sometimes wrong:
   - CurrentA5 + 1 (odd), with garbage at `*(CurrentA5)` (`0xA21DE348`, `0xA21DB348`);
   - or CurrentA5 − 2, with a valid world (`c32` runs `125617`, `142653`).
   Why TattleTech faults, and why A5 moves, is `UNKNOWN`; the owner deferred that dissection (2026-12-05).
2. **The exception exit tears the application down through A5.** R1's exception exit calls `ExitTask`. CFM then runs the termination routines of every library the application used, in its context:
   - `TERM_Windows` disposes the application's layer, and the window activation reaches `LocalToGlobal`;
   - `TERM_Quickdraw` calls `InitCursor` → `SetCursor`.
   Each finds the QuickDraw globals through A5 (`_eGetQDGlobals`: `*(A5) − 0xCA`). With the odd A5 the base is `0x1DE34736` / `0x1DB34736`, outside RAM, and the read faults.
3. **The Blue Box process goes down with it.** The faulting task is part of the Blue Box process, so CFM's own teardown (`CFMx`, `TerminateOneConnection`) and the Finder fault next.

**Fix (owner-chosen, 2026-12-05):**
- **(A) R1 `HideApplicationLayer`:** at `ExitToShell` and at exception exit, the application's primary layer is hidden before `TERM_Windows` disposes it.
- **D13 GX cleanup at exception exit:** R1 `DisposeProcessGXClients`.
- **`_eGetQDGlobals` guard:** patcher `install_quickdraw_gqg_guard`. When the A5 world is unusable, QuickDraw's single globals accessor returns private, valid globals.
- **Tried and replaced:** backstop E (a `LocalToGlobal`/`GlobalToLocal` guard) and an A5 repair in R1. R1 cannot reach the application's emulator context (§2.5).

**Result:** (`VERIFIED`, scratch `c32`, runs `20261205_122610` … `143700`):
- **TattleTech ×40:** 0 crashes; 35 clean quits; 5 exception exits ending in the Finder alert with the Finder alive and drawn.
- **Odd-A5 exits:** 3 of the 5 (`124615`, `134002`, `142012`). Before the guard, 5 of 5 odd-A5 exits crashed (`c28` `021259`; `c29` `025608`, `030249`; `c31` `094330`; `c31t` `120307`).
- **GX:** no `not disposed` message in any run.
- **Regression:** A-01, all seven programs (run `20261205_144021`) and X-MN (`20261205_152007`) identical to `c27`; A-05 (`153216`) and A-10 (`153522`) identical to `c31`; no unhandled task exception.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

Binaries (from the D11E4 image, read-only; Ghidra `PowerPC:BE:32:default`, code at `0x10000000`; offsets are code-section relative):

| Fragment | SHA-256 | Role |
|---|---|---|
| `System Libraries:Quickdraw` (D11E4 + F-01 + F-24q) | `8d723429…` → patched `4d3d8281…` (457,232 → 457,972 B) | `_eGetQDGlobals` `+0xAB14`, `_eLocalToGlobal` `+0x1B920`, `TERM_Quickdraw` `+0x258`, `_eInitCursor` `+0x66110`, `_eSetCursor` `+0x661F0`, `ResetCursorToArrow` `+0x5F624` (arrow at data `+0x4FD0`); TOC = data `+0xAD4` |
| `68kEnvironment:MixedMode` | `76d299be…` | `GetEmulatorRegister` `+0x3DC`, `SetEmulatorRegister` `+0x5BC`, 68K→native switch `+0x1A80…+0x1CA8` |
| `System Libraries:Debugger` | `0309ad75…` | `_edprintf` `+0x1B4` (diagnostic only) |
| `System Libraries:Windows:Windows` | `2a3cac6e…` | `TERM_Windows` (`DisposeLayerRef` at `+0x560`), `ShowHideLayer` |

### 2.1 The fault site and the termination chain (`VERIFIED`)

- **Fault site.** Run `20261204_152200` (`c8`, nub symbol lookups through the `capture_symbols` harness option): `0x6F0935C8` = `_eLocalToGlobal +0x28`, the `lwz r4,0xCA(r3)` after `_eGetQDGlobals`. `0xCA` is `thePort` in the 206-byte QuickDraw globals. `r3` = `0x1DE34736` is outside RAM.
- **Back chain.** Run `20261204_160323` (`c8`), after Cmd-Q:
  - `CFragReleaseProcess` → `ReleaseCurrentClosures` → `CFragReleaseClosure` → `TerminateConnections` → `TerminateOneConnection`;
  - → **`TERM_Windows`** → `_eDisposeLayerRef` → `DisposeSingleLayer` → `ShowHideLayer` → `AdjustToNewWindowActivation` → `_eActivatePalette` → `ActivatePaletteCore` → `FindIntersectingDevices` → `_eEachWindow` → `IntersectingDevicesEachWindow` → **`_eLocalToGlobal`**.
  - Then `CFMx` (`_ptrgl12`, `0xC00A2050`) and the Finder (`_eDisposePixPat` from `HiliteControl` and `DesktopAnimationTerminate`).
- **Not the dialog focus change.** That patch only affects `IsKeyboardSelectableItem`; the crash was first seen with it set, but it is unrelated by mechanism.

### 2.2 The odd A5 (`VERIFIED`)

- **`c28` run `20261205_021259`.** It showed the start of the chain: a 68K bus error at quit (SRR0 `0x68066350`) with A5 (`r21`) = `0x041DC393` and CurrentA5 (`$904`) = `0x041DC392`. The long at the odd address is `0x1DB34800`, so the base is `0x1DB34736`.
- **Earlier crashes, by arithmetic** (`STRONGLY SUPPORTED`): CurrentA5 `0x041DF392` holds `0xA21DE348`, and the long one byte higher, `0x1DE348xx`, gives the base `0x1DE34736` of every earlier fault.
- **The A5 world itself is bad, not only A5.** In every odd-A5 case, `*(CurrentA5)` is `0xA21Dx348`, not a plausible `thePort` address.
- **The exception does not depend on A5.** In other runs the bus error came with a valid A5 (A5 = CurrentA5 = `0x0419A392`, `*(A5)` = `0x04199348`: `c30` run `20261205_044532`, `c31` runs `083254`, `091314`). In `c32` run `20261205_125617`, A5 was `0x0419A390` (CurrentA5 − 2) with a valid world.

### 2.3 Option A and backstop E were not enough (`VERIFIED`)

- **A (`c28`):** 7 of 8 TattleTech runs were clean. Run `20261205_021259` crashed: with a bad A5, hiding the layer early does not help.
  - `ShowHideLayer` returns early when the layer's visibility byte `+0x25` already has the requested value (`VERIFIED`, code). So `TERM_Windows` later disposes a hidden layer without activating anything.
- **E (`c29`)** guarded only `_eLocalToGlobal` / `_eGlobalToLocal`. That fault went away, but two of ten runs (`20261205_025608`, `030249`) faulted in **`TERM_Quickdraw` → `_eInitCursor` → `_eSetCursor`** (`_eSetCursor +0x6C`), reading `arrow` at the same garbage base + 0x5E (`r6` `0x1DE34794` / `0x1DB34794`).
- **Conclusion:** every termination routine that reaches the QuickDraw globals through A5 is exposed.

### 2.4 The A5 repair could not work (`VERIFIED`)

The owner first chose "repair A5 at exit". The implementation:
- `RepairA5ForTeardown` in R1: read A5 with MixedMode `GetEmulatorRegister(13)`, test the A5 world with Kernel `GetAreaFromAddress`, and if it is unusable point A5 at a private world with `SetEmulatorRegister(13, …)`.
- **Why it looked right on paper:** selector 13 reads and writes the emulator context word `+0x34`, the word `_eGetQDGlobals` reads. Both MixedMode routines reach the context through the same global (TOC−0x100 → global → context).
- **`c30`:** 0 crashes in 15 runs. But no exception exit in that loop had an odd A5, so the repair was never tested.
- **`c31` run `20261205_094330`:** an odd-A5 exit (`0x041DF393`) crashed in `TERM_Quickdraw` exactly as before.
- **Diagnostic** (`FBB6_TRACE`, a compile-time flag that the Makefile never sets; scratch image `c31t`): R1 reports through `Debugger:dprintf`. D11E4's `_edprintf` reads the format from its **second** argument (r4) and the values from r5 on; the first argument is never read (Debugger code `+0x1B4…+0x214`). The first attempt passed the format first and printed garbage.
- **Trace result:**
  - BusErrProbe (run `20261205_115645`) printed `FBB6 exit: A5 1dfbfe0 CurrentA5 3ea1fd2`, `A5 world usable, kept`.
  - TattleTech (run `20261205_120307`): bus error at 185.57 s with A5 `0x041DC393`. R1 at 186.07 s printed `FBB6 exit: A5 1dfbfe0 CurrentA5 41dc392`, `A5 world usable, kept`. At 186.56 s it crashed in `TERM_Quickdraw`.
- **Conclusion:** inside R1's exception exit, MixedMode's current context is not the application's. `GetEmulatorRegister(13)` returns the fixed value `0x01DFBFE0`, while QuickDraw's termination later reads the application's context. What `0x01DFBFE0` is, and how the two contexts relate, is `UNKNOWN`.
- MixedMode, 68kEnvironment, Emulator and TrapTable have no CFM termination routines (PEF entry points), so none of them resets the context between the two moments.

### 2.5 One accessor for the QuickDraw globals (`VERIFIED`)

- **The accessor:** `_eGetQDGlobals` (`+0xAB14`) is `li r3,13; bl GetEmulatorRegister; lwz r2,20(r1); lwz r4,0(r3); r3 = r4 − 0xCA`.
- **Its callers:** QuickDraw's own code reaches it through its TOC. Windows, Palettes, QDOffscreen and TextObjectsBundle import it (import tables).
- **Consequence:** a guard there covers `LocalToGlobal`, `InitCursor`/`SetCursor` and any other reader during teardown.

### 2.6 The GX client of a dead application (`STRONGLY SUPPORTED`)

On `c30`, both exception exits logged `GXGraphics - graphics client not disposed 0x04244F80`. The exception exit skips `ExitToShell`, so D13's GX cleanup did not run. This is the condition that broke ClarisWorks' second launch before D13. With the cleanup at exception exit (`c31`), three exception exits logged no such message.

---

## 3. Code, Shim, or Patch Changes

| Change | Location | Detail |
|---|---|---|
| (A) `HideApplicationLayer` | `source/copland/system/blue_box_68k_exception_vectors.c` lines 1161–1197 | Windows `GetContextPrimaryLayer` + `HideLayer`, once per CFM context; layer signature checked at `+0x40`. Called from `BlueBox68K_ExitToShellCleanup` (normal quit, A5 valid) and from the exception exit. |
| GX cleanup at exception exit | same file: `gExceptionExitStarted` (line 89), `BlueBox68KExceptionExit` (line 97), `BlueBox68K_ExitToShellCleanup` (line 793), `DisposeProcessGXClients` (line 803) | D13's loop over `agClientList` (dispose every client whose creator PSN at `+0x1C` is the current process) is shared. Exception exit: hide layer, dispose GX clients, `ExitTask`, at most once per application (a nested 68K exception goes straight to `ExitTask`). No new imports. R1 17,456 B. |
| `_eGetQDGlobals` guard | `tools/image-analysis/b2s_golden_patcher.py` lines 2396–2539 (`QUICKDRAW_GQG_SITE`, `QD_ARROW_CURSOR`, `_quickdraw_gqg_guard`, `quickdraw_gqg_guard_pef`, `install_quickdraw_gqg_guard`); classic-compat list line 2620 | Requires QuickDraw `8d723429…` and checks `+0xAB20…+0xAB58`. `+0xAB30` (`lwz r4,0(r3)`) → `b guard` (code `+0x687AC`). Fast path: A5 even and (A5, `*(A5)`) = cache (data `+0x5E48`) → `*(A5) − 0xCA`. Otherwise A5, A5+3, `p−0xCA`, `p+3` mapped (appended Kernel `CurrentAddressSpaceID`, `GetAreaFromAddress`) and p even → cache and return. Unusable → private globals (data `+0x5E50`, 332 B; initialized once: D11E4 arrow, randSeed 1, thePort = empty GrafPort with empty visRgn/clipRgn). All paths return through `+0xAB48`. Replaces E. |
| removed | R1 `RepairA5ForTeardown`, `FBB6_TRACE`, and the MixedMode/Kernel imports it needed | The diagnostic is kept in the ledger and this report; the source no longer carries it. |
| unit tests | `tests/unit/test_b2s_golden_patcher.py` `QuickDrawGlobalsGuardTests` (line 940) | Interpreter model of the guard: usable world, cached world, cache recheck, odd A5, unmapped globals, initialize once, refuse unknown QuickDraw, real QuickDraw (only `+0xAB30` changes; data +348 B; two Kernel imports; exports unchanged). 53/53 pass in the file. |
| harness | `tests/b2s_stress_env/copland_stress_env.py` `capture_symbols`, `capture_reads` pointer chains | Used for the fault-site mapping and the CurrentA5 / `*(CurrentA5)` captures. |

Note: `elf2pef` writes a timestamp into the PEF header, so R1's SHA-256 changes on every build. Compare the code, not the hash.

---

## 4. Verification Matrix

All `pm7500`, 256 colours, `run_compare.py --scenario A-01 --programs tt` unless noted. Screenshots are under `build/compare/runs/<run>/screenshots/`.

| Run(s) | Image | Purpose | Signature / evidence | Outcome |
|---|---|---|---|---|
| `20261204_152200` | `c8` | fault-site symbols | `0x6F0935C8` = `_eLocalToGlobal +0x28`; `r3` `0x1DE34736` | site `VERIFIED` |
| `20261204_160323` | `c8` | back chain | `TERM_Windows` → … → `_eLocalToGlobal` after Cmd-Q | quit-path `VERIFIED` |
| `20261205_015936` … `022946` | `c28` (A) | ×10 | 7/8 clean; `021259` crash with odd A5 `0x041DC393` | A insufficient |
| `20261205_024245` … `031255` | `c29` (A+E) | ×10 | 8 clean; `025608`, `030249`: `TERM_Quickdraw` → `_eSetCursor` | E insufficient |
| `20261205_041840` … `050537` | `c30` (A+E+A5 repair) | ×15 | 0 crashes; exception exits `044532` (type 1, valid A5) and `050216` (type 2); both logged `not disposed` | no odd-A5 case; repair untested |
| `20261205_051319`, `060313` | `c30` | A-01 all / X-MN | signatures identical to `c27` | PASS |
| `20261205_065647` … `074345` | `c31` (+GX cleanup) | ×15 | no exception exit | — |
| `20261205_074810`, `075112` / `075658`, `080000` | `c30` / `c31` | A-05 / A-10 | identical; ClarisWorks works after BusErrProbe | PASS (no harm) |
| `20261205_080602` … `094330` | `c31` | ×30 | 3 graceful exits without `not disposed`; **`094330` crash with odd A5** | GX cleanup PASS; A5 repair FAIL |
| `20261205_094654`, `103658` | `c31` | A-01 all / X-MN | identical to `c27` | PASS |
| `20261205_115645`, `120307` | `c31t` (trace) | diagnostic | `GetEmulatorRegister(13)` = `0x01DFBFE0` in R1's exit; crash in `TERM_Quickdraw` | repair cannot work (`VERIFIED`) |
| `20261205_124614` | `c32` | odd-A5 exit | A5 `0x041DC393`; alert "type 1"; Finder alive (`tt_a02_closed.png`) | **PASS** |
| `20261205_125617` | `c32` | exit with A5 = CurrentA5 − 2 | alert; Finder alive | PASS |
| `20261205_134002`, `142012` | `c32` | odd-A5 exits (`0x041DF393`, `*(CurrentA5)` `0xA21DE348`) | alert; Finder alive; no task halt after the bus error | **PASS** |
| `20261205_142653` | `c32` | exit with A5 = CurrentA5 − 2 (`0x0419D390`) | alert; Finder alive | PASS |
| `20261205_122610` … `143700` (40 runs) | `c32` | TattleTech ×40 | 0 crashes, 35 clean, 5 graceful exits (3 odd A5), 0 `not disposed` | **PASS** |
| **`20261205_144021`** | **`c32`** | **A-01, all seven programs** | nub signatures identical to `c27`; 0 task halts | **PASS** |
| **`20261205_152007`** | **`c32`** | **X-MN** | identical to `c27` | **PASS** |
| **`20261205_153216`, `153522`** | **`c32`** | **A-05, A-10** | identical to `c31`; ClarisWorks types and quits after BusErrProbe (`bep_cw_cw_closed.png`) | **PASS** |

Exception exits at TattleTech's quit, all images (TattleTech A-01 runs; `c28` excludes two harness-artefact runs):

| Image | Runs | Exits | A5 at the bus error (halt capture) | Crashes |
|---|---|---|---|---|
| `c28` | 8 | 1 | odd | 1 |
| `c29` | 10 | 2 | odd, odd | 2 |
| `c30` | 15 | 2 | valid; not captured | 0 |
| `c31` | 45 | 4 | valid, valid, not captured, odd | 1 |
| `c31t` | 20 | 4 | valid, not captured ×2, odd | 1 |
| `c32` | 40 | 5 | odd, CurrentA5 − 2, odd, odd, CurrentA5 − 2 | 0 |
| **Total** | **138** | **18** | **8 odd** | **5 (all odd-A5, all before the guard)** |

---

## 5. Synchronized Documentation & Next Failure Isolation

- **Ledger:** the FBB-6 entry under "B3 Native Comparison" in [B2S_Standardized_Stress_Failure_Ledger.md](../../testing/B2S_Standardized_Stress_Failure_Ledger.md).
- **Still to do at promotion, as one batch with FBB-1..5:** the chronological-history Stage, current-status, development-log and README index entries, then the `check_sync.py` run.
- **Not yet done:** promotion into the golden images (owner order: 68K defects → G1–G3 → `pmg3dt` → CST on staged images → promote → commit); `pmg3dt` verification.
- **Open, deferred by the owner (2026-12-05):** why TattleTech takes a 68K exception at quit, and why A5 moves (CurrentA5 + 1, CurrentA5 − 2) — `UNKNOWN`. On 7.5.5 the program quits normally.
- **Open:** what `0x01DFBFE0` is (the A5 that MixedMode's current context holds inside the 68K exception path) — `UNKNOWN`; relevant if anything else in R1 needs the application's 68K registers.
- **Open (from FBB-5):** after HyperCard quits, the Finder's menu bar is blank (`c27` and `c30`, `hc_a01_closed.png`). On `c30` the Finder window is drawn active, on `c27` inactive.
- **Next:** the HyperCard post-quit display item above is the next 68K item in the owner's order (68K defects → G1–G3 → `pmg3dt` → CST on staged images → promote → commit).
