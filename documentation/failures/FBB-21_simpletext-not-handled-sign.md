# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-21 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB21-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the test of the fix. The library with the fault is the same on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-8 goldens. `AppleEventsLib` there is `d7018bb1…`, `AppleEventsPreemptive` is `5e6c15dd3e802faf…`.  
**Status:** **FAILURE FBB-21 DISSECTED & CLEARED LIVE (`VERIFIED`)** — SimpleText 1.3 opened no window and answered nothing. It now opens its window, types, saves, quits and opens its documents. Promoted 2026-12-22 08:00 (B4 batch 9).

**Failure-series note:** numbered by the owner on 2026-12-21, when the crash before it (FBB-17) was removed. The first description, "SimpleText hangs", was **wrong**: it runs normally, but its events are thrown away (§2.1).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** SimpleText 1.3 starts and shows its menu bar. No untitled window opens. Clicks, menus and ⌘Q do nothing. There is no debugger message and no crash; the system is idle.

**Root cause (`VERIFIED` in the code, `STRONGLY SUPPORTED` by the trace, confirmed by the fix).** An Apple event handler may answer −1708, "not handled, do it the normal way". A 68K handler gives this answer as a 16-bit number. Copland's `CAECallAppleEventHandler` passes it on as a 32-bit number without its sign, so −1708 (`0xFFFFF954`) becomes 63828 (`0x0000F954`). The caller compares with −1708, finds no match, and treats the event as handled. A handler of this kind sees every event in SimpleText before anything else does, so every event is lost.

**Fix (`VERIFIED`).** One instruction in `CAECallAppleEventHandler` now loads the result with its sign. The same mistake in a second function of the library is corrected as well (§2.4).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"SimpleText hangs."** `DISPROVEN`. Guest memory, saved while it "hung" (`20261222_053558`), shows it in its own main event loop, inside `_WaitNextEvent` (`CODE` 1 +0x333A, sleep 18,000 ticks).
- **"The system does not wake SimpleText's event queue."** `DISPROVEN`. In the trace (`ev_20261222_055439`) the Process Server signals that queue 25 times during the clicks and 4 times for ⌘Q, and the events are looked up in SimpleText's context.
- **"The missing window and the dead menus are two problems."** `DISPROVEN`. One word of code clears both.

### 2.2 What Happens to an Event (`VERIFIED`, breakpoint trace)

On Copland, clicks, keys and Apple events all travel as Apple events. For each one that reaches SimpleText:

| Step | Where | Result |
|---|---|---|
| 1 | `_eAEReceive` offers the event to the program's pre-dispatch handler, a 68K routine | |
| 2 | the handler answers "not handled" | −1708 in 16 bits |
| 3 | `CAECallAppleEventHandler` returns | `r3 = 0x0000F954` |
| 4 | `_eAEReceive` compares with −1708 | no match: "handled" |
| 5 | `_WaitNextEvent` returns to SimpleText | a null event |

- The "open application" event is lost in the same way, during SimpleText's first `EventAvail` calls and before it has installed its own handlers. That is why no untitled window opens.
- The Finder's handler is native and answers `0xFFFFF954`, so the Finder is not affected.

### 2.3 The Code (`VERIFIED`, disassembly)

`CAECallAppleEventHandler`, `AppleEventsLib` code+0x1474:

| Offset | Instruction | Meaning |
|---|---|---|
| +0x14C8 | `li r4,4064` | procedure description `0xFE0`: a C routine with a **2-byte** result |
| +0x14CC | `bl CallUniversalProc` | |
| +0x14D4 | `stw r3,76(r1)` | stored as 32 bits |
| +0x1538 | `lwz r3,76(r1)` | returned as 32 bits, without the sign |

The comparison is in `AppleEventsPreemptive`, `_eAEReceive`, file offset 0x6920: `cmpwi r3,-1708`.

Apple's own code does it correctly in the same library: `_eCAEResumeTheCurrentEvent` makes the same kind of call at +0x11A4 and has `extsh` at +0x11E8.

### 2.4 The Same Mistake Elsewhere

`CAEStubCoercionHandler` in the same library (it returns at code+0x5B18) calls a program's own data-conversion routine in the same way (calls at +0x5A70 and +0x5ADC, both with a 2-byte result) and also returns it without the sign (`VERIFIED`, disassembly). An error from such a routine still counts as an error there, but with the wrong number. It is corrected too. No program is known to fail because of it (`UNKNOWN`).

`AppleEventsPreemptive` does not call 68K routines itself.

## 3. Code, Shim, or Patch Changes

**One binary patch in the image builder; no change to our C99 OS modules.** It is op 66, `appleeventslib_handler_result_sign`, in `tools/host/goldenpatch/stage4b.c`.

- code+0x1538: `lwz r3,76(r1)` (`8061004C`) → `lha r3,78(r1)` (`A861004E`). Nothing else reads the stored value.
- code+0x5B18: `lwz r3,72(r1)` (`80610048`) → `lha r3,74(r1)` (`A861004A`). Every other value that reaches this instruction is a 16-bit error code as well (each source was checked in the disassembly), so it does not change.
- `d7018bb1…` → `1a017ddad5bcb1e6…`, same size. The op checks the input hash, both old words and the output hash; unit tests cover the refusals, a synthetic pass and a real-file pass.
- Native handlers are not affected: they already return the sign, and the low 16 bits are the same.

## 4. Verification Matrix

| Run / Task ID | Machine | Disk | Result |
|---|---|---|---|
| `20261222_052001_pm7500_b8_st` | `pm7500` | batch 8 + SimpleText 1.3 | **FAIL (reproduces)**: no window, no reaction |
| `20261222_053558` (memory saved) | `pm7500` | batch 8 + SimpleText 1.3 | in its event loop |
| `ev_20261222_055439` (trace) | `pm7500` | batch 8 + SimpleText 1.3 | the steps of §2.2; Speedometer 3.06 as the control program answers clicks |
| `20261222_060626_st13_sx` | `pm7500` | the same + the one word | **PASS**: untitled window, typing, File menu, Save As, ⌘Q; a double-click opens the saved document with its text; no exception |
| `20261222_073253_pm7500_b4b9_st` (gate) | `pm7500` | the batch-9 image + SimpleText 1.3 | window opens, no exception; **the scripted check failed by its own mistake**: it types Return, so ⌘Q asks "Save changes?", and the script expected the Finder |
| `20261222_075612_st13_b9gate` | `pm7500` | the same image | **PASS**, the same steps by hand: Return, ⌘Q, Don't Save; the Finder comes forward and its Apple menu opens; no exception |
| Gate of batch 9 (06:22 to 07:58, three emulators at once) | all current builds | batch-9 images | **PASS**: CST PASS on all three builds (runs `20261222_073949`, `20261222_072103`, `20261222_073603`), WS-R 112 of 125 on each with only the 13 F-38 cases failing, the comparison scenarios and the probes PASS, six PowerPC programs open, `make check` 182 of 182 |

**Debugger messages in the passing run**, none of them fatal: `StandardCoercions.c` 211 and 212 with `AEDescList.c` 507, at launch and when the front program changes (the same three appear in run `20261220_162534`, without this fix), and `TextServicesDOC.c` 1141 on quitting (run `20261222_075612` also logged its lines 987 and 707). Who causes them is `UNKNOWN`. The first three come back each time such an event reaches SimpleText: 27 times in the gate run. They only show on images with the debugger.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synchronized:** the failure ledger, the change log, the documentation index, the chronology and the current status.
- **Not explained (`UNKNOWN`):** who installs the pre-dispatch handler, SimpleText or one of its add-ons.
- **Seen, not dissected:** with the File menu open, a click on another program's window brings that program forward and leaves the menu on the screen. SimpleText goes on when an item is chosen.
- **Not this failure:** the QuickTime 2.5 installer's error −608 stays with this fix (run `20261222_060613_qt25_sxall`).
