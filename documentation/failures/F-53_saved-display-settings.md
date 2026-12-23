# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-53 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F53-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`), Beige Power Mac G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC, 128 MB. The code is machine-independent (`Displays`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; library `Displays`, SHA-256 `d52a8781822d6617…`, unchanged from D11E4.  
**Status:** **FAILURE F-53 DISSECTED & CLEARED LIVE (`VERIFIED` on all current builds)** — display settings are saved, but the next start does not use them. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** A program sets the display to 256 grays and saves the choice with Copland's own call, `DMSaveScreenPrefs`, which reports no error. After the next start the display is back at its normal colours: millions on the 7500, 256 colours on the G3 and the 7100.

**Root cause (`VERIFIED`, traced live on all three machines and read in the code).** Copland does read the saved settings at every start, and accepts them. But a switch inside the Display Manager is on, and while it is on, the saved settings are replaced by the current ones. Nothing changes then, and no error is reported. The switch is set when the Display Manager is installed, and the only routine that can clear it is never called and would refuse to.

**Fix (`VERIFIED`).** One instruction: the switch is no longer set. The new `goldenpatch` op is `displays_apply_saved_prefs`.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of the fragment `DisplayLib` in the file `Displays`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The settings are not saved."** `DISPROVEN`: the file "Display Preferences" on the disk holds the right record (depth 256, colour bit clear). It was read back on the 7500 and the G3.
- **"Nothing ever reads the settings back."** `DISPROVEN`: the start-up code in `FrameBufferBlue` calls `DMUseScreenPrefs` at every start. This was the first explanation; it came from a search that had listed `FrameBufferBlue` as a user of the call, and the hit was overlooked.
- **"A program can make the call again later."** `DISPROVEN`: `DMUseScreenPrefs` from a program, also after `DMFinalInit`, returns 0 and changes nothing on any of the three machines.

### 2.2 Where the Saved Settings Are Lost (`VERIFIED`, traced in runs `20261222_203807_pm7500`, `20261222_204123_pmg3dt` and `20261222_204630_pm7100`)

1. `FrameBufferBlue` (`_eInitFrameBuffers`) calls `DMUseScreenPrefs` and then `DMEndConfigureDisplays`, which leads to `DM_InternalMakeDisplaysMatchScrn` (code+0x12828).
2. This routine opens the file, finds the record for the display and checks it. Every step succeeds; the flags read are 0x8800, which means grays.
3. At code+0x12BB0 it tests byte +37 of the Display Manager's globals. The byte is 1, so the saved mode is overwritten with the current mode.
4. At code+0x12D04 it tests the same byte again and skips the step that sets grays or colours.
5. The "saved" and the current mode are now equal, so the call that would change the mode is never reached.

The two later calls from the test program took the same path, with the same result. All three machines behave alike. In this test the 7500 loses both the depth and the grays; the G3 and the 7100 already start at 256 colours, so they lose only the grays.

### 2.3 The Switch (`VERIFIED`, disassembly)

- `_eDMInstallDisplayManager` sets byte +37 to 1 (code+0xCEC and +0xCF0) if bit 0x20 of the low-memory byte at 0x0B20 is clear. In Copland it is clear. What that bit means is `UNKNOWN`.
- `_eDMFinalInit` clears the byte, but only if byte +150 of the globals is 2 (code+0x6CB4). The library itself only ever writes 0 there, and the traced call found 0.
- No file on the disk other than `Displays` and Copland's list of libraries names `DMFinalInit`. `HYPOTHESIS`: the switch was meant to hold the saved settings back early in the start until a later part of the system called `DMFinalInit`, and that part was not finished in D11E4.

### 2.4 A Trap for Anyone Who Traces This Library (`VERIFIED`)

On the 7500 and the 7100, `DisplayLib` was found at two addresses in memory, 0xC000 apart, and which one is used varies from start to start. A breakpoint for one address also stops on unrelated code at the other. Two early traces were mixed up by this and were withdrawn.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `displays_apply_saved_prefs`** (`tools/host/goldenpatch/stage4b.c`): one word at code+0xCEC, `li r7,1` becomes `li r7,0`. The library is `33992789388e26a1…` afterwards.
- **Checks:** the hashes of both forks, the word itself, the four words around it, and the output hash.
- **Unit tests:** refusals for a wrong hash and wrong words, a second run, and a pass on the real file, skipped where the file is absent.
- **What changes for the user:** depth, grays or colours, and resolution come back at the next start, before any program runs. This holds for every program that saves them the usual way.

## 4. Verification Matrix

A small test program sets 256 grays, saves, and ends; the same disk is then started a second time. "Grays" means: 256 entries in the display's colour table, all of them gray, already when the program starts.

| Run / Task ID | Machine | Image | Display at the second start | Verdict |
|---|---|---|---|---|
| `20261222_202155_pm7500` | `pm7500` | batch-12 candidate without the fix | millions of colours | **FAIL (reproduces)** |
| `20261222_202229_pmg3dt` | `pmg3dt` | the same | 256 colours | **FAIL (reproduces)** |
| `20261222_202646_pm7100` | `pm7100` | the same | 256 colours | **FAIL (reproduces)** |
| `20261222_204128_pm7500` | `pm7500` | the same with the one changed instruction | 256 grays | **PASS** |
| `20261222_204121_pmg3dt` | `pmg3dt` | the same | 256 grays | **PASS** |
| `20261222_204211_pm7100` | `pm7100` | the same | 256 grays | **PASS** |
| `20261222_204823_pm7500` | `pm7500` | written by the finished operation | 256 grays | **PASS** |
| `20261222_204908_pmg3dt` | `pmg3dt` | the same | 256 grays | **PASS** |
| `20261222_204958_pm7100` | `pm7100` | the same | 256 grays | **PASS** |
| `20261222_205458_pm7100` | `pm7100` | the same; 16 grays saved | 16 grays | **PASS** |
| `20261222_205300_pm7500`, `20261222_205327_pm7500` | `pm7500` | the same; settings record cut to 20 bytes and to 2 bytes | normal colours, normal desktop | **PASS** (damaged settings are ignored) |
| `20261222_205428_pm7500` | `pm7500` | the disk saved at 16 grays on the 7100, moved to the 7500 | normal colours, normal desktop | **PASS** (settings of another Mac are ignored) |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- The last screen of each PASS run at 256 grays with the hand-made change shows the desktop without one coloured pixel. The operation writes exactly the same disk images. The debugger messages are of the same kinds with and without the fix.
- **Not tested yet:** other kinds of damage to the settings file, a saved resolution (the emulated display has only one), a second monitor, and real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-53; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** black and white on the 7500 and the G3 is a colour table, which the settings file cannot hold. The Sounds & Monitors control panel handles that case itself.
- **Seen on the way, not part of this failure:** at 16 grays the 7100 draws the text of the menu bar garbled, before the restart as well as after it. This is [F-56](F-56_text-below-256-colours.md).
- **Next failure:** F-54 (ledger only, until its report is written).
