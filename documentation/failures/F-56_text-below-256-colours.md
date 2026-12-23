# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-56 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F56-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`), Beige Power Mac G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC, 128 MB. The code is machine-independent (`QuickdrawText`). On screen only the 7100 shows the fault, because the other two have no display mode below 256 colours.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; library `QuickdrawText`, SHA-256 `fd36bf042f5d66f0…`, unchanged from D11E4.  
**Status:** **FAILURE F-56 DISSECTED & CLEARED LIVE (`VERIFIED` on all current builds)** — text is garbled at 4 and 16 colours or grays. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** At 4 or 16 colours or grays, the text of the menu bar, window titles, buttons and labels is unreadable. Small text in lists stays correct. At black and white, and from 256 colours up, all text is correct.

**Root cause (`VERIFIED`, read in the code and confirmed by a test program on all three machines).** Letters up to 8 dots wide are stored with one byte per row. The routine that copies letters to a screen of 4 or 16 colours does not know this case. It reads two bytes per row, so it skips every second row of the letter and then runs into the next letter's data.

**Fix (`VERIFIED`).** The routine now has the missing case. The new `goldenpatch` op is `quickdrawtext_narrow_glyphs`.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `QuickdrawText` (file offset 0xB30).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"It is a fault of the 7100 or of its display driver."** `DISPROVEN`: a test program that draws into memory, not on the screen, gets the same garbled text on the 7500, the G3 and the 7100, dot for dot.
- **"The saved display settings repair (F-53) causes it."** `DISPROVEN`: the text is garbled right after the change of colours as well as after a restart, and also on a batch-11 disk without that repair (run `20261222_212249_d71gold_pm7100`).
- **"All text is affected."** `DISPROVEN`, see 2.2.

### 2.2 What Is Drawn Wrongly (`VERIFIED`)

The test program draws "File Edit" at 1, 2, 4, 8 and 16 bits per dot and prints the dots.

| Font and way of drawing | 1 bit | 2 bits | 4 bits | 8 bits | 16 bits |
|---|---|---|---|---|---|
| System font, 12 point, drawn over the background | correct | **garbled** | **garbled** | correct | correct |
| System font, 12 point, copied with its background | correct | correct | correct | not run | not run |
| Geneva, 9 and 12 point, drawn over the background | correct | correct | correct | not run | not run |

A garbled letter shows its rows 1, 3, 5, 7 and 9 and below them pieces of the letter that follows it in memory. The rows are twice as far apart as they should be.

### 2.3 The Missing Case (`VERIFIED`, disassembly)

`QuickdrawText` has one copying routine for each kind of screen. Each chooses a smaller routine by the width of the letter:

| Routine | Screen | 8 dots or fewer | 9 to 16 dots |
|---|---|---|---|
| `TBMonoTo1` (code+0x3C34) | 1 bit | `ByteFast`, `BigByteFast`: one byte per row | `WordFast`, `BigWordFast`: two bytes per row |
| `TBMonoTo8` (code+0x3E28) | 8 bits | `ByteFast8`, `BigByteFast8`: one byte per row | `WordFast8`, `BigWordFast8`: two bytes per row |
| `TBMonoTo2And4` (code+0x4034) | 2 and 4 bits | **no such case** | `WordFast2`, `BigWordFast2`, `WordFast4`, `BigWordFast4`: two bytes per row |

`TBMonoTo2And4` compares the width with 16 (code+0x4064) and with 32, but never with 8. Letters of 17 dots and more take routines that read four bytes per row on all kinds of screen and are not affected.

`STRONGLY SUPPORTED`: Geneva is correct because its letters come from ready-made bitmaps, which take another route (`BitmapFontBlit`, code+0xBCB0). The system font is computed from outlines.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `quickdrawtext_narrow_glyphs`** (`tools/host/goldenpatch/stage4b.c`): `WordFast2` (code+0x31F8), `BigWordFast2` (0x3088), `WordFast4` (0x3B3C) and `BigWordFast4` (0x39B4) are replaced by shorter routines of our own inside their old space. For a letter of 8 dots or fewer they read one byte per row, otherwise two, and never beyond the last row. No caller changes, and the file keeps its size and exports. The library is `c5ac9c87e20ed9e8…` afterwards.
- **Checks:** the hash of the file, the first and last word of each routine, and the output hash.
- **Host comparison:** old and new routines gave the same dots in 7,168 cases under `qemu-ppc` (letters of 8 dots or fewer were given to the old routines as two bytes per row), with the letter's data ending at a guard page.
- **Unit tests:** refusals for a wrong input and for a second run, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | Text at 2 and 4 bits | Verdict |
|---|---|---|---|---|
| `20261222_214536_pm7500` | `pm7500` | batch-12 candidate, drawn into memory | garbled | **FAIL (reproduces)** |
| `20261222_214603_pmg3dt` | `pmg3dt` | the same | garbled, the same dots | **FAIL (reproduces)** |
| `20261222_214827_pm7100` | `pm7100` | the same | garbled, the same dots | **FAIL (reproduces)** |
| `20261222_212249_d71gold_pm7100` | `pm7100` | batch-11 golden with the Sounds & Monitors panel added, on the screen | garbled | **FAIL (reproduces)** |
| `20261222_205458_pm7100` | `pm7100` | batch-12 candidate, 16 grays, on the screen after a restart | garbled | **FAIL (reproduces)** |
| `20261222_221655` | `pm7500` | batch-12 candidate without the repair, second test program | garbled; every other depth correct | **FAIL (control)** |
| `20261222_221544` | `pm7500` | the same with the repair | the same dots as at 1 bit | **PASS** |
| `20261222_221609` | `pmg3dt` | the same | the same | **PASS** |
| `20261222_221627` | `pm7100` | the same | the same | **PASS** |
| `20261222_221722_f57b12f_pm7100` | `pm7100` | the same with the Sounds & Monitors panel, on the screen | menus, title, buttons and labels readable at 16 colours, 16 grays and 4 grays | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **Not tested yet:** bold, italic and other styles, other outline fonts, other programs, and real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-56; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** [F-57](F-57_controls-below-256-colours.md), missing buttons and frames at the same settings, has a different cause.
- **Next failure:** F-57.
