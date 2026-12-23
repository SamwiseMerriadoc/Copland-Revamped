# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-57 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F57-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7100/80 (`pm7100`) under DingusPPC, 128 MB. The code and the theme files are on all current builds, but the Power Mac 7500 and the Beige G3 have no display mode below 256 colours, so only the 7100 shows the fault on screen.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; library `AppearanceBundle`, SHA-256 `bfc41aef9f81b736…`; theme file `Default Theme`, resource fork `0cc9a656dfd77557…` on the G3 and 7100 disks and `df0e6cdcea3c0bf2…` on the 7500 disk (the same content; the first has 1,125 more zero bytes at its end).  
**Status:** **FAILURE F-57 DISSECTED & CLEARED LIVE (`VERIFIED` on `pm7100`)** — buttons, arrows and frames are missing below 256 colours. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in Copland's native look and the library that draws it.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Below 256 colours, radio buttons, scroll arrows, the close box and the corners of windows are white. In black and white, pop-up menus also have no frame.

**Root cause (`VERIFIED`).** Copland's theme files hold two versions of every part: one in colour and one in black and white. The black-and-white version was never filled in: the pictures are blank and the frames have no lines. Copland uses it below 256 colours for pictures, and in black and white for frames. It therefore draws blank parts.

**Fix (`VERIFIED` on the 7100).** The colour version is used at every setting where the black-and-white one is blank. QuickDraw turns it into the available colours, and the result is complete and readable.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of the named fragment inside `AppearanceBundle`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The parts are drawn but not refreshed after the change."** `DISPROVEN`: a start directly in black and white shows the same missing parts.
- **"The black-and-white pictures of the library `StandardThemeDataServer` are missing, and that is why."** `DISPROVEN` for the parts seen here. Those pictures are indeed missing, and asking for one gives the assertion "depth >= 4" (`StandardThemeDataServer.c`, line 431). But no run of the panel in black and white produced that assertion, so its controls do not come from there. Which programs still use that library is `UNKNOWN`.
- **"QuickDraw cannot draw colour pictures at these settings."** `DISPROVEN`: colour pictures drawn into memory at 1, 2 and 4 bits are complete, also at odd positions and through a mask (run `20261222_215152_pm7100`).

### 2.2 The Blank Pictures (`VERIFIED`, disassembly and resource data)

- A small part, such as a radio button in all its states, is a list of pictures (resource type `pxm#`). Each list holds masks, black-and-white bitmaps and colour pictures, and at offset 14 the smallest depth at which the colour pictures may be used.
- `PlotPixMapListLoop` (code+0x3BD8 in the fragment that exports `PlotPixMapList`) compares the depth of the screen with this number (code+0x3C14). Below it, the routine copies the bitmap through the mask; otherwise the colour picture. `PlotPixMapListPartLoop` (code+0x294C) does the same for tiles.
- In both theme files the number is 8 in every list: below 256 colours the bitmap is used.

| Theme file | Lists | Lists whose bitmaps are all blank |
|---|---|---|
| `Default Theme` | 92 | 86 |
| `Z Theme` | 100 | 26 |

A blank bitmap copied through the mask of a button is a white shape of that button. That is what the screen shows.

### 2.3 The Empty Frames (`VERIFIED`, disassembly and resource data)

- A frame (resource type `frme`) is a set of rings from the outside to the inside. After the colour description comes a second one for black and white.
- `FrameLoop` (code+0xA464 in the first fragment) takes the second description when the depth is 1 (code+0xA558).
- In `Default Theme` the second description has no rings in any of the 76 frames. In `Z Theme` one frame has some (number 671), of the 55 frames out of 70 that could be read; the other 15 were not decoded.

## 3. Code, Shim, or Patch Changes

- **Pictures, `goldenpatch` op `theme_bw_picture_lists`** (`tools/host/goldenpatch/stage4b.c`): the smallest depth of each blank list goes from 8 to 1, in 86 lists of `Default Theme` and 26 of `Z Theme`. Lists with a real black-and-white bitmap stay as Apple made them. In `Default Theme` these are the lists 406 to 409, 7138 and 7140; changing them as well made no visible difference in the panel.
- **Frames, `goldenpatch` op `appearancebundle_frame_rings`:** in black and white the second description is used only if it has rings, otherwise the colour one (twelve words at code+0xA554). `AppearanceBundle` is `e03b7132b838e64d…` afterwards.
- **Checks:** the input and output hashes of every file, the number of changed lists, and the old words.
- **Unit tests:** refusals for a wrong input and for a second run, and a pass on the real files, skipped where they are absent.

## 4. Verification Matrix

The Sounds & Monitors control panel is driven through the display settings, and each step checks the radio buttons, the list and the colours on the screen.

| Run / Task ID | Machine | Image | Result | Verdict |
|---|---|---|---|---|
| `20261222_212249_d71gold_pm7100` | `pm7100` | batch-11 golden with the panel added | radio buttons, arrows and close box missing at 16 and 4 colours and in black and white | **FAIL (reproduces)** |
| `20261222_215454_th71_pm7100` | `pm7100` | the 86 blank lists changed by hand | every part back at 16 and 4 colours, 16 and 4 grays and in black and white; every step passed; pop-up without a frame in black and white | **PASS (pictures)** |
| `20261222_215904_th71all_pm7100` | `pm7100` | all 92 lists changed by hand | the same | **PASS (pictures)** |
| `20261222_220335_th71fr_pm7100` | `pm7100` | the same with the one byte in `FrameLoop` | all three pages complete in black and white, with the frame | **PASS** |
| `20261222_221722_f57b12f_pm7100` | `pm7100` | written by the finished operations | radio buttons, arrows, close box and the pop-up's frame present at 16 colours, 16 grays, 4 grays and in black and white; every step passed | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **Seen on the way, not part of this failure:** a white bar beside a desktop icon at 16 colours and at 4 grays. It is also on the batch-11 disk (`20261222_212249_d71gold_pm7100`). This is F-59 (ledger only, until its cause is known).
- **Not tested yet:** push buttons with a frame in black and white, `Z Theme` in use, dialogs and other programs at these settings, and real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-57; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** [F-56](F-56_text-below-256-colours.md), garbled text at 4 and 16 colours, has a different cause.
- **Next failure:** F-58 (ledger only, until its cause is known).
