# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-22 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB22-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection; the fix is tested on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-8 and batch-9 goldens. The trap table is library `TrapTable` `90993e6e…`.  
**Status:** **FAILURE FBB-22 DISSECTED & CLEARED LIVE (`VERIFIED`)** — four calls of the Process Manager trap `_OSDispatch` (`$A88F`) that System 7.5.5 answers ended in a Mixed Mode fatal error on Copland. They are answered now. Promoted 2026-12-22 13:20 (B4 batch 10).

**Failure-series note:** first seen on 2026-12-18 with the QuickTime 5.0.5 installer ("turned off", not traced) and again on 2026-12-22 through a native library. Numbered by the owner on 2026-12-22; one number covers the four selectors, because they have one cause and one fix.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program that calls `_OSDispatch` with selector `$40` gets the debugger message "0xA88F/0x40 is turned off" and then a Mixed Mode fatal error; `SysError(-2526)` follows without end. Selector `$55` ends the same way, with "selector not found". The QuickTime 5.0.5 installer stops there at launch.

**Root cause (`VERIFIED`, table and disassembly).** The routine descriptor for `$A88F` in D11E4 lists 50 selectors. Only 16 have a routine. The other 34, `$40` and `$41` among them, point to a "turned off" placeholder whose calling convention Mixed Mode does not accept. `$54` and `$55` are not listed at all. System 7.5.5 has a routine for 83 of its first 100 selectors.

**Fix (`VERIFIED`).** Our `68kExceptionVectors` library, which already completes other trap tables (FBB-1, FBB-2, FBB-4), makes a completed copy of the descriptor at start-up. `$40`, `$41` and `$55` answer "no error", as on 7.5.5; `$54` answers "no routine". Everything else in the descriptor is unchanged.

**Limit.** The routine that a program registers with `$55` is not kept, and Copland never calls it.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"A small 68K routine in the trap table is enough."** `DISPROVEN` as a clean fix. The first version did that. The calls were answered (`20261222_083631_qt5_osd1`), but `NGetTrapAddress($A88F)` expects a routine descriptor there and reported `TrapAddress.c` line 649 three times. Many programs ask for that address.
- **"New records can be added at the end of the list."** `DISPROVEN` before it was built. The 68K emulator in the ROM searches a list of 15 or more records by halving, so it must stay in ascending order. A simulation of those ROM instructions finds every selector when `$54` and `$55` stand between `$53` and `$56`, and reports both as missing when they are at the end. The ROMs of the 7500 and the G3 give the same result.

### 2.2 The Descriptor (`VERIFIED`)

`TrapTable`, data section +0x9958: selector on the stack, two bytes (`selectorInfo` `0x8E`), 50 records of 20 bytes.

| Records | Selectors | What a call does |
|---|---|---|
| 16 | `$15 $18 $1D $33`–`$3D $45 $46` | runs a Copland routine |
| 34 | `$12 $14 $19 $1A $27 $2C`–`$32 $3E`–`$44 $47`–`$4F $51`–`$53 $56 $69 $6A` | "turned off", then the fatal error |
| none | everything else, `$54` and `$55` included | "selector not found", then the fatal error |

A "turned off" record has `procInfo` 6. That is no calling convention Mixed Mode knows, so the call never returns to the program.

### 2.3 What System 7.5.5 Does (`VERIFIED`, disassembly of its System file)

| Selector | 7.5.5 | Result |
|---|---|---|
| `$40` | adds 1 to a word in the current process's entry (+0x82) | `noErr` |
| `$41` | subtracts 1 from it, not below 0 | `noErr` |
| `$54` | returns the address stored by `$55` | an address or nil |
| `$55` | stores the address of a program's routine in the process entry (+0x15C) | `noErr` |

- The routine of `$55` answers "should this click bring my window to the front?". The Note Pad of 7.5.5 registers one.
- What reads the word at +0x82, and Apple's names for `$40` and `$41`, are `UNKNOWN`.

### 2.4 Who Makes the Calls

- **QuickTime 5.0.5 installer (`VERIFIED`).** Its disk driver calls `$40` and `$41` in five pairs around its work with resource files. It never reads the result.
- **A native library (`VERIFIED`, run of a side session).** It calls `$55` from PowerPC code through `CallUniversalProc`.

## 3. Code, Shim, or Patch Changes

**One change in our own C99 library and one small patch to D11E4's `Patches` library.**

- **`source/copland/system/blue_box_68k_exception_vectors.c`**, `InstallOSDispatchFrontEnd()`: checks that the descriptor is D11E4's, copies it, puts records for `$40` and `$41` in place of the "turned off" ones, inserts `$54` and `$55` in order, and points toolbox entry `$08F` at the copy. If the descriptor is not the expected one, nothing is changed.
  The four records share one routine and one transition vector, and each carries a mark (`reserved1` = 1) for the Patches library; see 3.1.
- **`config/pef/blue_box_68k_exception_vectors.json`:** one new export, `BlueBox68K_OSDispatch`, which answers all four selectors with 0.
- **`config/pef/canonical/68kExceptionVectors.pef`:** `56a4289b192ca850…`, 25,760 bytes (before: `aab5f07d…`, 23,712 bytes), and the two hash pins of the image builders.
- **`tools/host/goldenpatch/stage4b.c`**, op `patches_shared_record_copy` (op 68 on `pm7500`, 81 on Gossamer), on `:System Libraries:RuntimeBundle:Patches`: 11 words, same length (14,724 bytes); `4edb27b6249df086…` becomes `6347e186a3670e06…`. The two parts belong together, and the op list always holds both.
- **Tests:** `tests/unit/test_osdispatch.c` checks the order, the 48 unchanged records, the four new ones, their mark and the refusals. `tests/unit/test_goldenpatch_rsrc_guard.c` runs the patched words of `Patches` in a small PowerPC interpreter: a marked record is copied, an unmarked one goes through Apple's own test.

### 3.1 Why the Records Are Marked: A Defect Found by the First Gate

**Symptom (`VERIFIED`, run `20261222_103022`, `pmg3dt`).** In the first batch gate, MacDraw Pro 1.5 crashed on its second start in one session: a data access exception in `PatchesServer:IsTVectorInPatchChain+0x18`, reading the code address `$041608C4` of the transition vector at `$012EC428`. That vector was the `$40` record's own, in our library's data (library base `$012E9620`, offset `0x2E08`).

**Cause (`VERIFIED`).**

- `NGetTrapAddress($A88F)` runs `Patches:SetUpTrapAddressPatch`. It installs a patch on the transition vector of every record, with memory from the calling program's pool.
- D11E4's own records hold no address. They hold an index (`routineFlags` bit `$20`), which Mixed Mode resolves to a transition vector of the current program. The patch disappears with that program.
- The first version of our four records held the address of a vector that lives for the whole session. The first program's patch stayed in it after that program had quit.

**Measured (`VERIFIED`, probe `TVLife`, `pmg3dt`, three starts in one session).** `TV[0]` of a record before and after the call:

| Record | Start 1, before | Start 1, after | Start 2, before | Start 2, after | Start 3, before |
|---|---|---|---|---|---|
| `$38`, D11E4's (index) | `7AD4ED64` | `03836A84` | `7AD4ED64` | `03833A84` | `7AD4ED64` |
| `$40`, ours, first version (address) | `7B1CCE40` | `03836D24` | **`03836D24`** | `03833D24` | **`03833D24`** |

The released images (batch 9) do not have the defect: in the same probe, every record that Mixed Mode resolves per program started each run unpatched, and the table holds no record of ours (run `20261222_111445`; first version: run `20261222_110950`).

Whether a program then crashed depended on what had become of the freed memory. MacDraw passed the same test on `pm7500` and `pm7100`, and again on `pmg3dt` (run `20261222_110539`).

**Repair.** `SetUpTrapAddressPatch` already copies a record's transition vector, instead of patching it, for the routines on its list of unimplemented traps. That list is full (four entries), so the image builder's op `patches_shared_record_copy` makes the library treat a marked record the same way. `$A88F`'s four records are the only marked ones.

**Consequence.** A program's own patch on `_OSDispatch` does not see these four selectors when they are called through the shared table. The same holds for D11E4's unimplemented selectors.

**Rejected.** D11E4's `Obsolete` routine (`SelfDIL` slot 3) is not silent: it prints a debugger message. Removing the patch when a program quits would leave a second running program with links into the freed memory.

**Deviation from 7.5.5.** `$55` does not keep the routine and `$54` always answers nil. One copy of the table serves all programs, so a stored address could reach the wrong program. Because Copland never asks such a routine, "none is set" is the true answer. The other selectors that 7.5.5 has and Copland lacks stay as they are: answering an unknown call with "no error" could hide a real failure.

## 4. Verification Matrix

The rows up to `eub4` ran with the first version of the fix (one routine for each selector, records not marked; §3.1). The later rows ran with the repaired version.

| Run / Task ID | Machine | Disk | Result |
|---|---|---|---|
| `20261222_081821_qt5_b8` | `pm7500` | batch 8 + QuickTime 5.0.5 | **FAIL (reproduces)**: "0xA88F/0x40 is turned off", the fatal error, 1,234 `SysError` messages |
| `20261222_085440_qt5_osd2` | `pm7500` | the same + the fix | `$40` and `$41` answered, no `TrapAddress.c` message, no exception; the installer opens its window and stops at the next missing call (§5) |
| Probe `OSDProbe`, `20261222_092750`, `_092607`, `_092324` (`X-OSD`) | `pm7500`, `pmg3dt`, `pm7100` | fresh images + the fix | **PASS**, 16 of 16 checks on each |
| Probe `OSDProbe`, `20261222_092329_X-OSD` | `pm7500` | batch-9 golden | **FAIL (reproduces)**: stops at selector `$40` |
| `20261222_085440_pm7500_osd_ia2` | `pm7500` | batch 9 + seven PowerPC programs + the fix | as batch 9: the same 12 kinds of debugger messages, none new |
| `20261222_093614_odC55_pm7500` | `pm7500` | batch 9 + a native caller of `$55` + the fix | **PASS**: the call reaches `BlueBox68K_OSDispatch55` once and returns into the library |
| `20261222_092053`, `_092058`, `_092555` (`eub4`) | all current builds | end-user images + the fix | start to the Finder, no debugger message |
| `20261222_103022` (compare run `20261222_102157`, A-01/02) | `pmg3dt` | first gate, first version | **FAIL**: MacDraw Pro's second start crashes (§3.1); gate stopped |
| Probe `TVLife`, `20261222_110950_X-TVLIFE` | `pmg3dt` | first version | **FAIL (reproduces)**: the four records keep the previous program's patch |
| Probe `TVLife`, `20261222_111445_X-TVLIFE` | `pmg3dt` | batch 9 (released) | no record keeps a patch |
| Probe `TVLife`, `20261222_112456`, `_112503`, `_112742` (`X-TVLIFE`) | `pm7500`, `pmg3dt`, `pm7100` | repaired version | **PASS**: the four records keep the same vector words before and after every call in all three starts |
| Probe `OSDProbe`, `20261222_112953`, `_112958` | `pm7500`, `pmg3dt` | repaired version | **PASS**, 16 of 16 checks on each |
| `20261222_132910`, `_132749`, `_132522` (`eub4`) | all current builds | end-user images of the promoted batch 10 | start to the Finder, no debugger message |
| Probe `OSDProbe`, `20261222_113233` | `pm7100` | repaired version | **PASS**, 16 of 16 checks |
| `20261222_113757` (A-01/02, the job that failed first) | `pmg3dt` | repaired version | **PASS**: MacDraw Pro starts a second time |
| Gate of batch 10, second pass (11:24 to 13:14, three emulators at once, 37 jobs) | all current builds | the promoted images | **PASS**: CST PASS on all three (`20261222_125354`, `20261222_113508`, `20261222_113503`); WS-R 112 of 125 on each, only the 13 F-38 cases failing; comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 205 of 205, one of them for work that is not committed yet. In the first pass Navigator did not open: the test script had typed its way into another folder. The step was repeated on the same image (runs `20261222_131532_pm7500_b4b10_navA` and `20261222_131534_pm7500_b4b10_navB`, 13:15 to 13:20) and Navigator opens |

## 5. Synchronized Documentation & Next Failure Isolation

- **Synchronized:** the failure ledger, the change log, the documentation index, the chronology and the current status.
- **The QuickTime 5.0.5 installer still does not run (`VERIFIED`).** It is a disk image that mounts itself with its own 68K disk driver. The driver jumps into the inside of 7.5.5's file system, which Copland does not have, and needs at least three more missing calls, `_AddDrive` among them. Support for 68K disk drivers would be a feature of its own. The same applies to other `.smi` downloads.
