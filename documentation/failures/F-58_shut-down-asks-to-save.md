# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-58 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F58-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC, 128 MB. The loss itself was seen on the 7500; the code on this path is the same on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-12 disks; the Finder's code on this path is D11E4's own, unchanged by this project.  
**Status:** **FAILURE F-58 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Shut Down and Restart now ask every open program to save. Promoted 2026-12-23 09:18 (B4 batch 13).

**Failure-series note:** numbered by the owner on 2026-12-22; repair chosen by her the same day: "Ask each to save".

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Shut Down and Restart switch the Mac off or restart it at once. An open document with unsaved changes is lost without a question.

**Root cause (`VERIFIED`, code and live runs).** The Finder saves only its own state and then powers off. It sends no quit request to any program and waits for nothing. It does still contain the part that receives the *answer* to such a request, with the message "The shutdown could not be completed, because the application … could not quit". But no code in D11E4 sends the request.

**Fix (`VERIFIED` on all three machines).** The Finder now starts a small program of ours, *Shut Down Helper*. It brings each open program to the front and asks it to quit, so that the program can ask its own "Save changes?". When all of them are gone, the helper sends the Finder the answer it has always been able to receive, and the Finder switches off as before.

**The one rule.** The Mac is switched off only when every program that was asked has disappeared from the list of programs. A time limit never leads to switching off.

## 2. Diagnostic Investigation & Reverse Engineering Findings

Finder offsets are from `Command__12TApplication` (code+0x31EC4), where not stated otherwise.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Our own changes to the Finder removed the question."** `DISPROVEN`: the Finder on the disk differs from the pristine one in 15 places, none of them on this path.
- **"The reply to the quit request says whether the user agreed."** `DISPROVEN` with three programs: SimpleText 1.3 answers "no error" at once and asks afterwards; ClarisWorks 4.0 answers "no error" for Cancel as well; ResEdit 2.1.3 answers "no error" and quits. A refused quit has never reached the sender in these tests.
- **"A time-out protects the sender."** `DISPROVEN` as observed: in four long waits `AESend` did not come back at its time-out; one wait lasted 31,211 ticks instead of 5,400.

### 2.2 What the Finder Does (`VERIFIED`, disassembly)

- Commands 'shut' and 'rest' (+0x708): save the Finder's windows, then call `ShutDownApplication` (+0x7BC) with 0 for power off or 1 for restart.
- Command 'ansr' (+0x50C): read the attribute 'rtid' of the event that came in. For 'shut' or 'rest' without an error it calls `ShutDownApplication` too. With error −128 it does nothing, and with any other error it shows alert 500, text 50, with the name of the program.
- Every event in the Finder is made with an automatic number, so an answer with 'shut' or 'rest' can never arrive.

### 2.3 Why the Finder's Message Was Not Shown at First (`VERIFIED`, live trace)

The first test sent the Finder an answer with an error. The Finder reached the call of its alert, but nothing appeared on the screen.

The alert first asks whether the event allows a question to the user. D11E4 reads that only from the attribute 'inte' of the event. `AESend` ignores the bits of its send mode that should set it (seen before in F-24). With 'inte' = 'alwi' set by hand, the message appears (run `20261223_022209_alog`). The quit requests get the same attribute.

### 2.4 Where a Question Appears (`VERIFIED`)

A program that is asked while it is in the background does show its question, but behind the others, and the first click only brings the program forward. So the helper brings each program to the front before it asks.

### 2.5 How System 7.5.5 Behaves (`VERIFIED`, reference machine)

The same steps on the System 7.5.5 reference machine, 2026-12-23:

- Shut Down asks one program after the other, the last one started first. A question that is not answered waits without a limit, and so does a program that never answers (watched for 261 s; it gets one single quit request).
- Cancel keeps the Mac on. There is no message, and the programs not asked yet stay open.
- The request is not forgotten: when the last program is quit by hand afterwards, the Mac switches off by itself (tried 15 s after Cancel).
- Restart behaves the same way.

A first version of the helper gave up after two minutes with the Finder's message. After this comparison the limit was taken out for every program that has been in front.

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/shutdown_helper.c`** → `ShutdownHelper.pef`, SHA-256 `a43e606a36cc2c72aea3e06b03bc15ae4f4ebc957e0252c0e9d6fe260192bc81`. One program under two names beside the Finder, "Shut Down Helper" and "Restart Helper"; the name says which command it serves. Under any other name it does nothing.
  1. It lists the open programs. Left out are the Finder, programs that only run in the background, and the helper itself.
  2. It brings the front program forward, asks it to quit and watches the list about six times a second.
  3. A program started in the meantime is asked too, because the list is made again each time.
  4. "Nothing left to ask" counts only if two complete lists in a row say so.
- **When it gives up (never by switching off):** as System 7.5.5 does (section 2.5):
  - A program that takes Apple events and has been in front is waited for without a time limit. After Cancel there is no message. The Mac stays on, and the programs that were not asked yet stay open.
  - The request ends without a message as soon as the user turns to another program for three seconds or starts one. While it still stands, quitting the last program by hand switches the Mac off, also as on 7.5.5.
  - A program that never came to the front (the user saw no question) is named by the Finder's message after two minutes, and one that takes no Apple events after five seconds. The Mac stays on.
- **`goldenpatch` op `finder_shutdown_asks`:** the call at +0x7BC leads to new code that starts the helper. If the helper cannot be started, the Finder says so and the Mac stays on. A second Shut Down while a helper is running makes the newer one go on alone.
- **`goldenpatch` op `shutdown_helper_install`:** the two files in "Mac OS Folder".
- **Unit tests:** `unit_shutdown_helper_host` (made-up list of programs and Apple event calls) and `shutfnd_*` (the new Finder code, run under `qemu-ppc`).

**Changed 2026-12-23 (B4 batch 15, not yet tried on a machine):** Cancel now ends the request completely, for Shut Down and Restart: the Mac stays on, and quitting the last program later no longer switches it off. This differs from System 7.5.5 (section 2.5) on purpose (owner decision). The helper pings the asked program and watches its dialog windows ([development log](../history/development-log/2026-12.md)). The text above and the runs below describe batch 13's helper.

**Not covered.** A program that switches the Mac off by itself (`ShutDwnStart`, `ShutDwnPower`), for example the Restart button of an installer, still does so at once.

## 4. Verification Matrix

"SimpleText" is version 1.3 with a changed document. After each run the document was read back from a copy of the disk. The first table is of the helper's earlier build (SHA-256 `f7295443…`), which gave up after two minutes; the second is of the final one.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261222_230258_f58c`, `20261222_231428_f58d` | `pm7500` | before | Shut Down and Restart with changed documents: off at once, both changes gone | **FAIL (reproduces)** |
| `20261223_024227_answer` | `pm7500` | after | an answer with an error: the Finder's message names the program, the Mac stays on | **PASS** |
| `20261223_024404_nothing` | `pm7500` | after | nothing open: off within 10 s | **PASS** |
| `20261223_025510_save` | `pm7500` | after | SimpleText asks; Save: the change is on the disk. The power-off then stuck in the queue of the Cuda driver (see below) | **PASS for the question, INVALID for the power-off** |
| `20261223_030302_save`, `20261223_031004_save` | `pm7500` | after, helper with trace output | Save: the change is on the disk, off at once | **PASS** |
| `20261223_025906_dontsave` | `pm7500` | after | Don't Save: off within 1 s, document unchanged | **PASS** |
| `20261223_030307_cancel` | `pm7500` | after | Cancel: the document stays open, the Mac stays on; the message comes when the waiting time is over | **PASS** |
| `20261223_030834_refuser` | `pm7500` | after | a program that refuses to quit: the message names it, the Mac stays on | **PASS** |
| `20261223_032236_save` | `pmg3dt` | after | Save: the change is on the disk, off at once | **PASS** |
| `20261223_033614_save` | `pm7100` | after | Save: the change is on the disk, off at once | **PASS** |
| `20261223_032634_cancel`, `20261223_040526_cancel` | `pmg3dt` | after | Cancel: as on the 7500 | **PASS** |
| `20261223_032233_cancel` | `pm7100` | after | Cancel: as on the 7500 | **PASS** |
| `20261223_040127_save` | `pmg3dt`, repaired emulator | after | Save: the change is on the disk, off at once | **PASS** |
| `20261223_035956_fast`, `040219`, `040941`, `041203`, `041426` | `pm7500`, repaired emulator | after | Save as fast as the test can answer, five times: the change is on the disk, off at once | **PASS, 5 of 5** |
| `20261223_035452_fast`, `035706`, `035921`, `040136`, `040351` | `pm7100`, repaired emulator | after | the same | **PASS, 5 of 5** |
| `20261223_041605_bbedit` | `pm7500`, repaired emulator | after | BBEdit 4.0.4 and SimpleText open, both changed. BBEdit asks, but its Save fails with "There is no space left on the destination disk"; the Finder's message names BBEdit, the Mac stays on | **PASS for the question**; the failed Save is a separate fault of the Files library (`Allocate`), not of Shut Down |
| `20261223_044636_bbedit` | `pm7500`, repaired emulator | after, plus the `Allocate` repair | BBEdit asks, Save; SimpleText asks, Save; both changes are on the disk, off at once | **PASS** |

The final helper, on the staged disks of batch 13, with the repaired emulator:

| Run / Task ID | Machine | Result | Verdict |
|---|---|---|---|
| `20261223_063410_cancel` | `pm7500` | Cancel: SimpleText keeps its changed document, no message in 170 s, the Mac stays on; then quit by hand, Don't Save: switched off, as on 7.5.5 | **PASS** |
| `20261223_064036_leave` | `pm7500` | Cancel, then a click into the Finder: the request is over. SimpleText quit by hand: the Mac stays on | **PASS** |
| `20261223_064553_again` | `pm7500` | Cancel, then Shut Down again: SimpleText asks again; Save: the change is on the disk, switched off | **PASS** |
| `20261223_070006_save` | `pm7500` | Save: the change is on the disk, switched off | **PASS** |
| `20261223_065427_restart` | `pm7500` | Restart, Don't Save: the document is unchanged on the disk, the Mac restarts (the emulator logs "Restarting..."; its 7500 stays dark after any restart, a known limit of the test set-up) | **PASS** |
| `20261223_070131_refuser` | `pm7500` | a program that answers "no" to the quit request: no message in 180 s, the Mac stays on, as on 7.5.5 | **PASS** |
| `20261223_065131_deaf` | `pm7500` | a program that takes no high-level events: the Finder's message names it after about 5 s, the Mac stays on | **PASS** |
| `20261223_063731_cancel` | `pmg3dt` | Cancel: SimpleText keeps its changed document, no message in 170 s, the Mac stays on; then quit by hand, Don't Save: switched off, as on 7.5.5 | **PASS** |
| `20261223_064355_leave` | `pmg3dt` | Cancel, then a click into the Finder: the request is over. SimpleText quit by hand: the Mac stays on | **PASS** |
| `20261223_064910_save` | `pmg3dt` | Save: the change is on the disk, switched off | **PASS** |
| `20261223_065311_deaf` | `pmg3dt` | a program that takes no high-level events: the Finder's message names it after about 5 s, the Mac stays on | **PASS** |
| `20261223_063103_cancel` | `pm7100` | Cancel: SimpleText keeps its changed document, no message in 170 s, the Mac stays on; then quit by hand, Don't Save: switched off, as on 7.5.5 | **PASS** |
| `20261223_063722_leave` | `pm7100` | Cancel, then a click into the Finder: the request is over. SimpleText quit by hand: the Mac stays on | **PASS** |
| `20261223_064232_save` | `pm7100` | Save: the change is on the disk, switched off | **PASS** |
| `20261223_064628_restart` | `pm7100` | Restart, Don't Save: the document is unchanged on the disk, the Mac restarts to the desktop | **PASS** |
| `20261223_065631_refuser` | `pm7500` | the same program, which ends by itself after six minutes: the Mac then switches off, because nothing is open any more (7.5.5 was tried with quitting by hand only) | **as intended** |
| Batch-13 gate (07:07 to 09:17, three emulators at once) | all three | CST PASS on all three (`20261223_090520`, `20261223_074528`, `20261223_074455`); WS-R 126 of 126 on each (`20261223_072143`, `20261223_071832`, `20261223_071905`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; Shut Down with Save and with Cancel; typing in BBEdit; `make check` 375 of 375; nothing new or changed | **PASS** |

**The lost power-off (`VERIFIED`: a fault of the emulator, not of Copland).** In some "Save" runs the Mac stayed on although the document was saved and every program was gone (runs `20261223_025510_save`, `20261223_034158_fast` and `20261223_034647_fast` on the 7500, `20261223_031846_save` and `20261223_034650_fast` on the 7100). Break points in the Finder (run `20261223_034158_fast`) show the same path as in a good run, up to and including its call of `ShutDwnPower`.

- Once a second Copland asks the power chip (Cuda) for the time. At the end of the answer the chip gives one last interrupt, 61 µs after the Mac has let go of the line.
- The emulator could send a mouse or keyboard packet within those 61 µs. The packet's interrupt then *replaced* the pending one (runs `20261223_034647_fast`, `20261223_034650_fast`: exactly one such event each, exactly at the question that never finished).
- Copland's Cuda driver never sees the end of its question and keeps its "busy" mark. `CudaStartIO` puts every later command into a queue that nobody empties, and so the power-off is never sent. Mouse and keyboard go on working, because their packets do not use that queue.
- A real Cuda works on one thing at a time and does not start a packet before the last one is finished. The repair makes the emulator do the same: no packet is started while a transaction still has a step to come. Before it, 3 of 6 fast Save tests stayed on; after it, 10 of 10 switched off.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, `documentation/README.md` and the development log of 2026-12-23.
- The lost interrupt in the emulator is [F-60](F-60_lost-cuda-interrupt.md).
- **Next:** F-54 (the disk is not marked as cleanly closed at Shut Down) uses the same path and waits for the owner's choice.
