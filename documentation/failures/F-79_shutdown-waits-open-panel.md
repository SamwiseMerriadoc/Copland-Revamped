# Copland D11E4 Beta B4 — All Current Builds Failure F-79 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F79-REPORT`  
**Date:** 2026-12-25  
**Target Platform:** `pm7500` Power Mac 7500, `pmg3dt` Beige G3 and `pm7100` Power Mac 7100/80 (DingusPPC; nothing on real hardware)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4; seen on the promoted batch 18 image and on batch 20 test disks)  
**Status:** **FAILURE F-79 DISSECTED & REPAIRED, PROMOTED IN B4 BATCH 20 (our own programs)** — "Shut Down" never finished while one of 18 control panels was open  

The number was assigned by Claude under the owner's delegation of 2026-12-24.

---

## 1. Executive Summary

- **Symptom** (`VERIFIED`, live): with "Sounds & Monitors", "Energy" or a placeholder panel open, choosing "Shut Down"
  left the Mac on for the whole 180 s the run waited. The panel stayed open and in front; no message appeared.
- **Cause** (`VERIFIED` in our source and by the live comparison): these 18 control panels said in their `SIZE`
  resource that they take high-level events, but installed no Apple event handlers and dropped the events. The "Shut
  Down Helper" (F-58) asks each open program to quit and waits without a time limit for a program that takes
  high-level events and has been in front. The panels never answered.
- **Repair:** the panels answer the quit event and end. The patchers refuse to install a program with the same fault.
  Seen live on the three machines: the Mac switched itself off. In the images from B4 batch 20.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The first Shut Down does nothing in Copland"** (seen in an earlier test run): a fault of the test, which moved the
  pointer while the mouse button was held and lost the choice. A different matter from this failure.
- **"Any open control panel stops Shut Down":** with "Mouse", whose code already answered, the Mac switched off before
  the repair too (run `20261225_082327_gxcrash_quitopen_mouse_7500_r2`, emulator log "Cuda: system shutdown").
- **"The batch 20 work brought the fault in":** "Sounds & Monitors" open on the promoted batch 18 image shows it too
  (run `20261225_082724_gxcrash_quitopen_sounds_b18_7500`).

### 2.2 Who waits, and for what (`VERIFIED`, source)

`source/copland/system/shutdown_helper.c`: D11E4's Finder switches off without asking anyone, so since F-58 the
patched Finder starts the helper. It sends `'aevt' 'quit'` to one program at a time and counts a program as agreed
only when its process is gone. A program that takes high-level events and has been in front is waited for without a
time limit, so that it can hold a question about unsaved work. Its two ways out do not apply here: the panels do not
answer the helper's ping (no handler runs) and show no dialog window.

The 18 programs: "Sounds & Monitors", "Energy" and the 16 placeholder panels on the finished disk (one program,
`placeholder_panels.c`). The other panels are built on `small_panel_program.h`, which installs the handlers.

### 2.3 The same fault in "Power Debugger" (`VERIFIED`, disassembly)

"Power Debugger" (end-user images only) is one `ModalDialog`. In the "Dialogs" library (SHA-256 `6aac4709…`),
`ModalDialog` (code offset `0x2F8C`) takes events with `GetNextEvent` and the mask `0x817E`, which leaves out the
high-level events (`0x0400`), so no filter procedure can see the quit event. It was not run with the unrepaired
program; the finding is from the disassembly and the guard below.

## 3. Code, Shim, or Patch Changes

No Apple binary is patched for this failure. All changes are in our own programs and tools.

- `source/copland/system/required_events.h` (new): the handlers for "open application" and "quit", shared by
  `small_panel_program.h`, `sounds_monitors.c`, `energy.c` and `placeholder_panels.c`. Quit does what closing the
  window does. Under "Keep this resolution?" the quit stays queued until the question is answered or its time is over;
  under a video card's Options sheet it is noted and the program ends when the sheet is closed.
- `source/copland/system/power_debugger.c`: both dialogs run on a loop of their own (`WaitNextEvent`, `IsDialogEvent`,
  `DialogSelect`); quit counts as Cancel.
- **Quit guard:** `ch_cfmapp_answers_quit` (libcoplandhost). `goldenpatch` refuses to write a disk, and
  `mkcfmapp --require-quit-answer` (used by the Power Patcher) refuses a program, that takes high-level events, is not
  background-only and does not import `AEInstallEventHandler` and `AEProcessAppleEvent`. With the old program files it
  named 25 installs (the 18 above and 7 placeholder panels that later operations replace). The guard reads imports; it
  cannot show that a program really calls them.
- Host tests `unit_required_events_host`, `unit_quit_guard`, `unit_power_debugger_host`.

## 4. Verification Matrix

The runs open one program, bring the Finder to the front and choose "Shut Down". Run directories are local build
output (`build/b19_wt/build/b2s_stress_env/runs/`), logs in `build/b20_work/quitopen/logs/`, the last picture of a
failed run in `screenshots/sd1_sd_end.png` of its run directory. Test disks before: `06012c28…` (7500), `1697228b…`
(G3), `fa7e4ab2…` (7100). After: `b3d568b5…`, `33d9424a…`, `24620a9a…`.

| Run (2026-12-25) | Machine | Open | Image | Result |
|---|---|---|---|---|
| `20261225_082047_gxcrash_quitopen_sounds_7500_r2` | `pm7500` | Sounds & Monitors | before | on after 180 s |
| `20261225_082423_gxcrash_quitopen_speech_7500` | `pm7500` | Speech (placeholder) | before | on after 180 s |
| `20261225_082603_gxcrash_quitopen_energy_7500` | `pm7500` | Energy | before | on after 180 s |
| `20261225_082724_gxcrash_quitopen_sounds_b18_7500` | `pm7500` | Sounds & Monitors | promoted batch 18 | on after 180 s |
| `20261225_082732_gxcrash_quitopen_sounds_g3` | `pmg3dt` | Sounds & Monitors | before | on after 180 s |
| `20261225_082939_gxcrash_quitopen_sounds_7100` | `pm7100` | Sounds & Monitors | before | on after 180 s |
| `20261225_082327_gxcrash_quitopen_mouse_7500_r2` | `pm7500` | Mouse (control) | before | switched off |
| `20261225_083119_gxcrash_quitopen_sounds_7500_s4` | `pm7500` | Sounds & Monitors | after | switched off (emulator log) |
| `20261225_083240_gxcrash_quitopen_mouse_7500_s4` | `pm7500` | Mouse (control) | after | switched off (emulator log) |
| `20261225_083252_gxcrash_quitopen_speech_7500_s4` | `pm7500` | Speech (placeholder) | after | switched off (emulator log) |
| `20261225_083450_gxcrash_quitopen_energy_7500_s4` | `pm7500` | Energy | after | switched off (emulator log) |
| `20261225_084806_gxcrash_quitopen_sounds_g3_s4` | `pmg3dt` | Sounds & Monitors | after | switched off, 3 s |
| `20261225_084806_gxcrash_quitopen_sounds_7100_s4` | `pm7100` | Sounds & Monitors | after | switched off, 4 s |
| `20261225_085014_gxcrash_quitopen_power_7500_pd` | `pm7500` | Power Debugger | end-user style test disk | switched off, 3 s |

In the `pm7500` "after" runs the harness hung once the emulator had gone; "switched off" is the line "Cuda: system
shutdown" in `dingusppc.log`, about 6 to 7 s after the choice (`STRONGLY SUPPORTED` for the time). Two first runs of
the series opened "Energy" under another label because of an error in the test script and are not listed.

**Batch 20 gate, on the promoted images** (2026-12-25): the same run (open one panel, choose "Shut Down") for 15
panels on each of the three machines and "Power Debugger" once. 44 of 46 switched off at the first try. The other
two were "Control Strip" on `pm7500` (repeats passed; the test's pointer) and "Startup Disk" on `pmg3dt` (an older,
timing-dependent lock freeze); see the [development log](../history/development-log/2026-12.md).

Not checked: the other 15 placeholder panels one by one (they are the same program file as "Speech"), and "Sounds &
Monitors" under its two questions.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger row, CHANGELOG line, index link, chronology and status page updated.
- Next failure: none isolated from this one.
