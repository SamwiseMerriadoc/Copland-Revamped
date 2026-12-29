# Copland D11E4 Beta B4 — Power Mac 7500 Failure F-83 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F83-REPORT`  
**Date:** 2026-12-26  
**Target Platform:** seen on `pm7500` Power Mac 7500 (DingusPPC; nothing on real hardware). The Finder code at fault is the same on `pmg3dt` and `pm7100`  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4, batch 21 candidate disks)  
**Status:** **FAILURE F-83 CLEARED; PROMOTED IN B4 BATCH 21 (2026-12-29)** — after a Finder window is closed, the Finder puts that window's closed and freed port back as the current port; QuickDraw later reads through it and takes a task exception in `BitsToMap`

---

## 1. Executive Summary

- **What was observed** (`VERIFIED`): a task exception in the Finder at `BitsToMap+0x34` on `pm7500` in a test session that
  opens and closes Finder windows and a control panel (run `20261225_233920`, and both traced disks below).
- **Cause** (`VERIFIED`, traced): the Finder's `CloseWindowCommon__5TIcon` makes the window's port current, keeps the port
  that was current before, destroys the window and puts the kept port back. When a command for that window is running,
  the window's port is already current, so the port kept and put back is the one just closed and freed.
- **Frequency** (`VERIFIED`, four traced boots): 8 distinct folder window closes over one path, each seen on two disks,
  all left the closed port current. Two of the four boots then faulted. Any close along this path can lead to the
  crash; it does not need a control panel. For other ways of closing a window this is `STRONGLY SUPPORTED` by the
  code, not traced.
- **Repair:** `goldenpatch` operation `finder_dead_port_restore`, Finder only: a kept port whose window was destroyed in
  the meantime is not put back; the Window Manager port is made current.
- **Live** (`VERIFIED`, 4.2 and 4.3): seven runs of the failing scenario passed with the repair; then a test that closes
  Finder windows in many ways passed on `pm7500`, `pmg3dt` and `pm7100`. In two traced `pm7500` runs of that test a
  closed port was written back 430 times without the repair and never with it.
- **Pending:** the full test of batch 21.
- **Open:** ways of closing a window that no run used (4.3). Why only the `pm7500` has shown the fault is `UNKNOWN`.

## 2. Diagnostic Investigation & Reverse Engineering Findings

Method: a private DingusPPC build that logs every write of QuickDraw's current port, every `ClosePort`/`CloseCPort`, the
freeing of the port's memory block and the first use of a freed port; guest memory and cycle counts are unchanged.
Offsets are data fork file offsets unless "code+" is written.

### 2.1 The sequence (`VERIFIED`, traced boot 2 of the crash disk)

1. `CloseWindowInternal` and `FreeWindowRef` (`Windows`) close and free port `02ab97c0`; `CloseWindowInternal` leaves the
   Window Manager port current.
2. `CloseWindowCommon__5TIcon+0x13C` calls `SetGWorld` with the closed port; the write is made by `_eSetGWorld+0x30`
   (`QDOffscreen`, file `0x436C`, `stw r4,202(r3)`).
3. Other code keeps and restores what it finds current, and so passes the closed port on (`ShowHideLayer`,
   `HiliteWindowFrameInContext`, Finder list drawing and others).
4. The freed block is used and freed again by text layout, and `BitsToMap` faults on the first use.

### 2.2 The Finder code (`VERIFIED`)

`Finder` data fork, SHA-256 `2ba5bf46f1d1…` (as `finder_recent_items` leaves it), 1 716 608 bytes.

| Function | File offset | What it does |
|---|---|---|
| `CloseWindowCommon__5TIconFP7TWindow` | `0xD3AB8`, `0x158` bytes | `+0x30`..`+0x40` `SetTheWindowPort` of the window, result kept in `r31`; `+0x12C` destructor; `+0x13C` `SetGWorld(r31, 0)` |
| `SetTheWindowPort__7TWindowFv` | `0xFE094` | `SetSavePortCommon` (`GetGWorld`, `SetGWorld`): returns the **previous** port |
| `DestroyWindowRef__5TIconFPC7TWindow` | `0xD2E1C` | `DisposeWindow` of the window reference at window `+28` (the port's address) |
| `DispatchCommand__20TAbstractApplicationFP8TCommand` | `0xA1D40`, `0x1E8` bytes | `+0x74` makes the command target's port current and keeps the previous one in `r30`; performs the command; `+0x1CC` `SetGWorld(r30, 0)` |

In a command that closes a window, `DispatchCommand` has made that window's port current, so `CloseWindowCommon`
keeps exactly that port. `DispatchCommand` does not always keep the Finder's own port `6b6ff430`: after commands that
open a window its restore wrote the live window ports `02ab97c0`, `02ab9940` and `02ab9ac0` back (`VERIFIED`: restores
at `DispatchCommand+0x1D0`, four in boot 1 and two in boot 2 of run `20261226_115332`), so a window port stays current
between commands. A command dispatched then that closes that window would keep, and put back, a closed port in
`DispatchCommand` too (`STRONGLY SUPPORTED`; not seen, because in every traced close the key handler had put
`6b6ff430` back first).

### 2.3 Why it usually does no harm (`VERIFIED`)

`BitsToMap` gets the address of the port's bit map (port `+2`). It reads the signed halfword at port `+6`. Only if that is
negative **and** has bit `0x4000` set does it treat the port as a color port and follow the long word at port `+2` as a
handle. A freed block that still holds the old values, or values without those two bits, passes. The crashing reads
found `0xCDCC`, `0xCDEC` and `0xD98C` there (different in different runs), with `0xFFF40002` as the pointer followed.

### 2.4 What is not known

- **Why only the `pm7500`:** `UNKNOWN`. Only the `pm7500` was traced. `HYPOTHESIS`: what the freed block is used for next
  depends on the memory layout.
- **What the control panel of the first scenario contributes:** no code of it was seen in the sequence. `HYPOTHESIS`: it changes which memory
  is used next; `UNKNOWN`.
- **Other programs:** in the traced sessions every closed port was first put back by `CloseWindowCommon`. Other programs
  that close the window whose port they had kept were not examined (`UNKNOWN`).
- **Other Finder paths:** the runs of 4.3 use many ways of closing, but the trace counts writes of closed ports over a whole
  session, not by way. Find windows, quitting the Finder and the desktop printer window were in no run (`UNKNOWN`). The static scan covered ports kept around
  destroy calls made by name, not every virtual call.
- **Known path not covered:** `DestroyWindowRef__15TPrintingDriver` (code+`0x13D9DC`) can call `DisposeDialog` itself
  (`bl` at code+`0x13DA10`) instead of `DestroyWindowRef__5TIcon`, so no saved port is marked there (`VERIFIED` by the
  code; which windows meet its two conditions is `UNKNOWN`). It behaves as in D11E4.
- **Threads:** only the stack of the closing thread is walked. A port kept in the `DispatchCommand` frame of another
  thread is not marked. Whether commands of two Finder threads overlap is `UNKNOWN`.

### 2.5 Ways to repair

| Way | Verdict |
|---|---|
| Finder: do not put back a port whose window was destroyed | Chosen: at the cause |
| `Windows` (`CloseWindowInternal`, `FreeWindowRef`) | Cannot help: the Window Manager port is already current when it ends; the Finder's restore comes later |
| `ShowHideLayer` | Passes the closed port on, but is not where it comes from; many other sites do the same |
| `BitsToMap` guard | Not considered: it would hide the closed port, not remove it |

## 3. Code, Shim, or Patch Changes

`tools/host/goldenpatch/stage4b.c`, operation `finder_dead_port_restore`, after `finder_recent_items`. Input SHA-256
`2ba5bf46…`, output `4a18d835…`; five instruction words are checked and replaced by calls, and the frames, arguments and
the two callees they rely on are checked too.

Each of the two keeping sites writes a mark and the kept port into words 12 and 16 of its own stack frame (reserved words
of the PowerPC linkage area; not written by Finder, `Windows` or `Quickdraw` code (scanned); other fragments are covered
by the live runs). `DestroyWindowRef__5TIcon` walks up the stack before it disposes of the window and changes
the mark of every frame that kept that window's port. The two restoring sites call `SetWindowManagerPort__Fv` when the
mark was changed and `SetGWorld` as before otherwise. No Finder data is added. The walk stops at a null back chain, at a
step upwards from one walked frame to the next outside 1 to 65 536 bytes, or after 64 frames. A lost mark gives D11E4's behaviour.

| Site | code+ | Was |
|---|---|---|
| `DestroyWindowRef+0x0C` | `0xD2DA8` | `lwz r3,28(r4)` |
| `CloseWindowCommon+0x40` | `0xD3A78` | `mr r31,r3` |
| `CloseWindowCommon+0x13C` | `0xD3B74` | `bl SetGWorld` |
| `DispatchCommand+0x7C` | `0xA1D3C` | `mr r30,r3` |
| `DispatchCommand+0x1CC` | `0xA1E8C` | `bl SetGWorld` |

## 4. Verification Matrix

### 4.1 Host (`VERIFIED`)

| Check | Result |
|---|---|
| `deadport_caves`: the appended code run by an interpreter on an invented stack (no Apple files) | pass |
| `deadport_edges`: 70 frames (only the 64 above the destroying one are walked), a step of 65 536 bytes (walked) and of 65 537 (stops), a mark with another port, a stale mark | pass |
| `deadport_real_ok`: on the Finder fork, only the five sites change and the appended code is exact | pass |
| Refusals: wrong input, wrong site word, wrong context word, wrong result, applied twice | pass |
| The operation on scratch copies of the `pm7500`, `pmg3dt` and `pm7100` test disks | applied; `hfscheck` on the `pm7500` copies: 0 problems |

### 4.2 Emulator: the failing scenario (`VERIFIED`, 2026-12-26, seven runs)

To pass: no write of a closed port into the current port in the whole session, no task exception, every driver step
passed. Each run is the control panel test in which the fault was first seen, with its two boots; "traced" uses the private trace build.

| Run (run ID) | Before the repair | With the repair |
|---|---|---|
| Traced, `pm7500`, crash disk, 2 boots | fault in boot 2; 38 and 20 writes of a closed port (`20261226_115332`) | PASS: 5 + 4 window closes, 0 writes of a closed port, no task exception (`20261226_123258`) |
| Traced, `pm7500`, second disk, 2 boots | fault in boot 2; 38 and 20 writes of a closed port (`20261226_115338`) | PASS: 5 + 4 window closes, 0 writes of a closed port, no task exception (`20261226_123340`) |
| Panel test, `pm7500`, three times | — | PASS, PASS, PASS (`20261226_123351`, `_123540`, `_123644`) |
| Panel test, `pmg3dt` | — | PASS (`20261226_123727`) |
| Panel test, `pm7100` | — | PASS (`20261226_124351`) |

### 4.3 Emulator: many ways of closing a Finder window (`VERIFIED`, 2026-12-26)

A second test driver closes Finder windows with Command-W, the menu's Close Window, the close box, Option with the
close box, Option-Command-W, opening with Option (which closes the parent), opening and closing at once, typing ahead,
icon and list views, Get Info, "About This Macintosh", moving an open folder to the Trash, the Trash window, ejecting a
CD with open windows and Shut Down with open windows, with control panels opened and closed in between, over two
boots. After each close it checks the screen, that there is no task exception and no gray screen, and that the Finder's
menus are in the menu bar. A complete run closes 132 windows and opens 20 panels.

| Machine and disk | Run ID | Result |
|---|---|---|
| `pm7500`, traced, the crash disk **without** the repair | `20261226_162346` | all steps passed, no task exception; **430** writes of a closed port (355 + 75 in the two boots) |
| `pm7500`, traced, the same disk **with** the repair | `20261226_162405` | all steps passed, no task exception; **0** writes of a closed port |
| `pm7500`, test disk with the repair | `20261226_154207` | PASS, 132 windows, 20 panels |
| `pmg3dt`, test disk with the repair | `20261226_163606` | PASS, 132 windows, 20 panels |
| `pm7100`, batch 21 disk, part a | `20261226_172502` | PASS, 78 windows, 13 panels |
| `pm7100`, batch 21 disk, part b | `20261226_172640` | PASS, 32 windows, 2 panels |
| `pm7100`, batch 21 disk, part c (second boot) | `20261226_172750` | PASS, 22 windows, 5 panels |

- The traced run without the repair did **not** crash. The count of closed ports written back is the evidence that the
  repair changes what happens, not the absence of a crash.
- On `pm7100` the test run in one piece ended as invalid (run `20261226_163753`: the driver could not do the Trash and
  eject steps, 120 windows); the three parts together hold every step, and each has its own disk copy and boot.
- In part b a debugger message that the driver lists as known appeared once, at Shut Down (an assert of component
  `txto`, `textObjectListH != 0`, `NIL_TEXT_OBJECT_LIST`). The message is in 215 `result.json` files since 2026-12-22
  (first one found: `20261222_004923`, A-10 on `pmg3dt`; nothing further back was searched), in batch 20's full test logs
  on all three machines (boot, CST, A-10), and in both traced F-83 runs, with and without the repair, twice each. So the
  message itself comes neither from the F-83 repair nor from batch 21. Not compared: whether the older ones came at Shut
  Down. The cause of the assert itself is `UNKNOWN`.

**Full test of batch 21:** passed and promoted 2026-12-29 (`pm7500` `12c26ea5…`, Gossamer `3576298b…`, `pm7100` `20b608bc…`).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line and index link added with this report. The status changes again after the full test of
  batch 21 (pending) and at promotion.
- Next: a run that closes the desktop printer window (the possible `TPrintingDriver` path); then, if wanted, a trace of
  the other two machines.
