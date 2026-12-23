# Copland D11E4 Beta B4 "Appalachia" — Emulator Failure F-60 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F60-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** DingusPPC with the project's patch, all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`), 128 MB. The freeze was seen on the 7500, the lost power-off on the 7500 and the 7100.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), disks of batches 11 and 12. No file of Copland is involved.  
**Status:** **FAILURE F-60 DISSECTED & CLEARED LIVE (`VERIFIED`)** — the emulated Cuda chip could swallow its own interrupt. Promoted 2026-12-23 09:18 (B4 batch 13).

**Failure-series note:** numbered by the owner on 2026-12-23, when it looked like a fault of BBEdit or of Copland's input. The cause is in the emulator. Whether it keeps an F number is her decision.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A document is opened in BBEdit 4.0.4 from the Finder and text is typed. Only the first letter arrives. After that no key, no menu and no click works, in any program. The system itself goes on running: timers advance and programs ask for events. The second form is quieter: a Shut Down saves the documents and closes the programs, but the Mac stays on.

**Root cause.** On these machines the keyboard, the mouse, the clock and the power switch all go through one small chip, Cuda. It tells the processor about each byte with an interrupt. The emulator sent a keyboard or mouse packet on a fixed 11 ms beat, even when the interrupt for the previous byte was still on its way or had not been taken yet. The new packet then replaced or merged with that interrupt.
- **Lost command (`VERIFIED`):** Copland's Cuda driver waits for the end of a command that never comes. Every later command waits behind it, also the one that switches the power off.
- **Lost input (`VERIFIED`):** Cuda waits with a packet that the guest never fetches, so no key or mouse movement gets through any more. The state was read in the running emulator, and setting the lost interrupt by hand brought the input back.

A real Cuda does one thing at a time and cannot do this, so nothing in Copland was changed.

**Fix (`VERIFIED`).** In the emulator, a packet now waits until the running transaction is finished and its interrupt has been taken. With the same steps in BBEdit, the old emulator froze 3 times out of 3 and the repaired one never in 3. A second, related fault in the emulated interrupt controllers is repaired as well; the first repair alone already passes this test 3 of 3 times, and the second fault was never seen to cause a freeze by itself.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"BBEdit freezes."** `DISPROVEN`: the same state came up with ClarisWorks in front, before BBEdit had been started (run `20261223_014646_f58D3_pm7500`).
- **"The Finder or the Apple Event path loses the keys."** `DISPROVEN`: BBEdit asks for every kind of event, and all 14 levels of its event queue are empty. The keys never enter the system.
- **"The system stops waking programs."** `DISPROVEN`: memory snapshots show timers and event loops running.
- **"The debugger messages clear the interrupt."** Not needed: the guest's sequence around a stall is the same as in a normal packet (2.2).

### 2.2 What the Guest Sees (`VERIFIED`, run `20261223_031312_f58F_pm7500`)

Copland's motherboard code clears the interrupt controller's event first and then reads the Cuda interface. In three traced stalls, everything up to the last byte of the packet before is normal. After that the guest gets no Cuda interrupt at all. About a second later its clock task finds Cuda asking for a transfer and steps back, as it should.

### 2.3 The State of the Emulated Chips in a Stall (`VERIFIED`, run `20261223_014646_f58D3_pm7500`)

| Part | Value | Meaning |
|---|---|---|
| VIA flags / enabled | `0x84` / `0x04` | the shift register interrupt is raised and enabled |
| Cuda | transfer request on, guest idle | a packet is waiting |
| Grand Central levels | `0x00040000` | the Cuda line is high |
| Grand Central events | `0` | the processor is not told |

Grand Central notices a line only when it goes from low to high. The line is high already, so nothing can wake it. Setting the event bit by hand restored the input at once, three times (runs `f58D3`, `f58D4`).

The runs with a freeze carry the same mark in the emulator's log, the line "Cuda transaction probably in progress": 2,765, 2,002 and 2,236 times in runs `20261222_224811_f58a`, `20261222_232424_bbr1` and `20261222_234057_j1b`. Normal runs have 0 to 3. One run in which the freeze was seen as well, `20261222_233043_bbr2`, has none, so it is not explained by this mark.

### 2.4 The Lost Command (`VERIFIED`, `pm7500` and `pm7100`)

A log of every Cuda step shows the moment itself. After a command, Cuda raises its last interrupt 61 µs after the guest ends the transfer. When a mouse packet starts inside those 61 µs, its own interrupt takes the place of the last one: once per run, exactly at the command that never finishes. The command is Copland's clock question, sent every second.

The driver marks itself busy with one flag and clears it when the command ends. It never ends, so later commands are only queued. Mouse and keyboard still work, because they come without being asked for. That is why the fault shows only at the very end, when the power should go off.

### 2.5 The Interrupt Latch (`VERIFIED` by injection)

In Grand Central and Heathrow, reporting a line as "high" a second time cleared the event that was still waiting. A forced second report stopped the input for good; with the repair it does not. It was not seen happening by itself.

## 3. Code, Shim, or Patch Changes

All in `tools/scripts/dingusppc_copland.patch`; no change to Copland and no binary patch.

- `devices/common/viacuda.cpp`, `autopoll_handler`: no packet is sent while a transfer request is on, a step is pending, or an enabled shift register interrupt has not been taken. The check comes before the devices are read, so nothing is lost: it goes out on a later beat. A missed one-second packet is remembered.
- `devices/ioctrl/grandcentral.cpp` and `devices/ioctrl/maciobase.cpp`: an event is cleared when the line goes low, no longer when "high" is reported again.

## 4. Verification Matrix

| Run / Task ID | Machine | Emulator | What was done | Verdict |
|---|---|---|---|---|
| `20261222_224811_f58a`, `20261222_232424_bbr1`, `20261222_233043_bbr2`, `20261222_234057_j1b` | `pm7500` | before | BBEdit: one letter arrives, then nothing | **FAIL (reproduces)** |
| `20261223_051118_bbz_old1`, `20261223_051440_bbz_old2`, `20261223_051746_bbz_old3` | `pm7500` | before | the steps of `bbr1` by a script: open the document, click, type 18 characters, open the File menu. Only "C" arrives, the menu stays closed; 1,386, 876 and 1,386 warnings in the log | **FAIL, 3 of 3** |
| `20261223_050848_bbz_new1`, `20261223_051133_bbz_new2`, `20261223_051418_bbz_new3` | `pm7500` | after (all repairs) | the same script: every character arrives, the menu opens, no warning | **PASS, 3 of 3** |
| `20261223_051701_bbz_wait1`, `20261223_051947_bbz_wait2`, `20261223_052229_bbz_wait3` | `pm7500` | with the first part of the repair only | the same script: every character arrives, the menu opens, no warning | **PASS, 3 of 3** (this part alone cures the freeze) |
| Shut Down right after a save (F-58), 6 runs, `20261223_034158_fast` to `20261223_034936_fast` | `pm7500`, `pm7100` | before | the power stays on in 3 of 6 | **FAIL (reproduces)** |
| the same, 10 runs, `20261223_035452_fast` to `20261223_041426_fast` | `pm7500`, `pm7100` | with the first part of the repair (packets wait for pending steps) | 5 of 5 and 5 of 5 switch off | **PASS** |
| `20261223_023127_base1`, `20261223_024704_base2`, `20261223_030519_base3` | `pm7500` | before | random moves, clicks and keys for 605, 902 and 1,004 s: one lost command in two of three runs, no total loss of input | **FAIL (lost command)** |
| `20261223_041311_after2`, `20261223_043023_after3` | `pm7500` | after | the same for 963 and 1,053 s: no lost command | **PASS** |
| `20261223_035437_inject_wait` / `20261223_040610_inject_latch` | `pm7500` | latch as before / repaired | a second "high" report forced: input lost / input alive | **FAIL / PASS** |
| Batch-13 gate (07:07 to 09:17, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_090520`, `20261223_074528`, `20261223_074455`); WS-R 126 of 126 on each (`20261223_072143`, `20261223_071832`, `20261223_071905`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; Shut Down with Save and with Cancel; typing in BBEdit; `make check` 375 of 375; nothing new or changed | **PASS** |

- **Not tested:** real hardware. The typing test and the stress runs were made on the 7500 only; the batch gate covers all three machines.
- **Known limits of the emulated mouse,** not part of this failure: a press and release that both fall inside one 11 ms beat do not reach the guest, and very fast movement is cut to 63 steps per beat.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-60; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** [F-58](F-58_shut-down-asks-to-save.md), whose tests found the lost power-off.
- **Next failure:** none isolated.
