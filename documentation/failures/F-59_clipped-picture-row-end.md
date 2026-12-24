# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-59 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F59-REPORT`  
**Date:** 2026-12-23  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC, 128 MB. The white bars beside the desktop icons were seen on the 7100, and as a dotted line on the G3; the fault behind them was measured on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-12 disks; library `Quickdraw`, SHA-256 `4d3d8281b8254eb3…`, the same on the three machines.  
**Status:** **FAILURE F-59 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a clipped picture changed the word to the right of it. Promoted 2026-12-23 09:18 (B4 batch 13).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in Copland's own QuickDraw.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Below 256 colours, a white bar as high as the icon stands directly to the right of a desktop icon: 16 dots wide at 4 colours, 8 at 16 colours. At 256 colours it is 4 dots wide and looks like a dotted line. It is always 4 bytes per row.

**Root cause (`VERIFIED`).** When QuickDraw copies a picture through a mask that is not a rectangle, it draws each row dot by dot and collects the dots in a 32-bit word. After the row, a last step stores a word that is only partly filled. That step also ran when the row had ended exactly on a word, so it stored one more word, to the right of the picture. 18 routines have this defect.

**Not only cosmetic (`VERIFIED`).** In a picture without spare bytes at the end of its rows, up to 4 bytes behind the end of the picture were changed. That memory can belong to something else.

**Fix (`VERIFIED` on the three machines).** The last step runs only if a dot has gone into the current word. Nothing got longer or slower.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Quickdraw`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The icon library draws too wide a mask."** `DISPROVEN`: `CopyBits` alone, called by a small test program with the same mask, shows the same extra word (runs `20261222_231905_pm7100`, `20261222_232236_pm7100`).
- **"The general transfer routines handle a right edge on a word boundary wrongly."** `DISPROVEN` for `TransferAnyToAny` (code+0x4CF60) and the forward half of `TransferDither` (code+0x4D400): both test for that case. The write comes from the row routines with a clip mask.
- **"It only happens below 256 colours."** `DISPROVEN`: the edge test finds it at 2, 4 and 16 bits per dot, and the desktop shows it at 256 colours as well. The condition is that the picture and the destination have different depths, the mask is not a rectangle and the right edge ends on a 32-bit word.

### 2.2 The Extra Store (`VERIFIED`, live trace and disassembly)

Trace of the test program on the 7100 (run `20261222_234151_pm7100`): the extra word is written at code+0x54DCC, in `SBCopyIdxToAnyClip`.

The routine keeps a count of the dots that still fit into the current word.

1. When the word is full, it is stored and the count goes back to "dots per word".
2. If that was the last dot of the row, the loop ends. The mask word that is read next belongs to nothing.
3. The step after the loop asks two things: is the count above 0, and is the mask word not 0? The first is always true after step 1. The second depends on what happens to be in memory.

So the extra word appears or not depending on leftover memory. That explains why at one setting only one of two icons had the bar.

### 2.3 The Same Defect in 18 Routines (`VERIFIED`, emulation of each routine)

Every routine that draws a clipped row was run on its own under `qemu-ppc`, with all left edges, widths 0 to 70 and four mask patterns, and compared with a reference drawn dot by dot.

| Kind | Routines |
|---|---|
| Test for the last dot exists, but leads to the wrong place | `SBCopyIdxToAnyClip`, `SBCopyDirToIdxClip`, `SBCopyDirToGrayClip`, `SBCopyDirToBitMapClip`, `SBCopyDir32To16Clip`, `SBCopyDir16To32Clip`, `SBIdxToAnyClip`, `SBIdxToRGBToIdxClip`, `SBDirToIdxPixelClip`, `SBDirToIdxRGBClip`, `SBDirToBitMapRGBClip`, `SBDir32To16PixelClip` |
| No test for the last dot | `SBIdxToAnySlabClip`, `SBDirToIdxClip`, `SBDirToBitMapClip`, `SBDir32To16Clip`, `SBDir16To32Clip` |
| No test, and the last step uses the mask of the next word | `SBAntiAliasIndOr16Clip` (smoothed text) |

`SBAntiAlias32Clip` is not affected; it stores whole dots only.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `quickdraw_clip_row_end`** (`tools/host/goldenpatch/stage4b.c`): 55 words in place, no growth. `Quickdraw` is `28476ef8fbb39a5a…` afterwards.
  - In the first twelve routines one word each: the existing test "last dot?" now leads to the end of the row (for example code+0x54D40, `41820010` to `41820090`).
  - In the five without a test, the step after the loop compares the count with "dots per word". If they are equal, nothing is waiting to be stored. Three of them have a fixed number of dots per word (32, 2 and 1).
  - In `SBAntiAliasIndOr16Clip` the same, and the last step takes the mask of the word it stores.
- **Checks:** the hash of the library before and after, and each of the 55 old words.
- **Unit tests:** refusals for a wrong input, a wrong first or last word, a wrong result and a second run; a pass on a made-up library, and one on the real file, skipped where it is absent.

## 4. Verification Matrix

"Edge test" is a small program that copies pictures of 32 and 64 dots through a mask at four depths, in 16 cases, and looks at the memory beside each picture. "Before" and "after" are copies of the batch-12 disks that differ only in `Quickdraw`.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261222_212249_d71gold_pm7100` | `pm7100` | batch-11 golden with the panel added | bar beside the hard disk icon at 16 colours, beside the Trash at 4 colours | **FAIL (reproduces)** |
| `20261222_232542_pm7100` | `pm7100` | batch-12 candidate | up to 4 bytes changed behind the end of a picture without spare bytes | **FAIL (reproduces)** |
| `20261223_001628_pm7100` / `20261223_001657_pm7100` | `pm7100` | before / after | traced case: 128 bytes outside the picture before, 0 after; the picture itself the same | **FAIL / PASS** |
| `20261223_004322_pm7100` / `20261223_004352_pm7100` | `pm7100` | before / after | edge test: 6 of 16 cases wrong before, 0 after | **FAIL / PASS** |
| `20261223_014821_pm7500` / `20261223_014844_pm7500` | `pm7500` | before / after | edge test: 5 of 16 cases wrong before, 0 after | **FAIL / PASS** |
| `20261223_014908_pmg3dt` / `20261223_014927_pmg3dt` | `pmg3dt` | before / after | edge test: 6 of 16 cases wrong before, 0 after | **FAIL / PASS** |
| `20261223_015301_f59before_pm7100` / `20261223_015435_f59after_pm7100` | `pm7100` | before / after | colours switched in the Sounds & Monitors panel, 8 pictures each. Bars at 16 colours, 16 grays and 4 grays, and the dotted line at 256 colours, before; none after. No other dot on the screen differs | **FAIL / PASS** |
| host test under `qemu-ppc` | — | the 18 routines, before and after | after: no dot wrong and none outside, with the exception below | **PASS** |
| Batch-13 gate (07:07 to 09:17, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_090520`, `20261223_074528`, `20261223_074455`); WS-R 126 of 126 on each (`20261223_072143`, `20261223_071832`, `20261223_071905`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; Shut Down with Save and with Cancel; typing in BBEdit; `make check` 375 of 375; nothing new or changed | **PASS** |

- **A way that does not show the bars:** a test program that changes the number of colours right after the start (runs `20261223_014945_pm7100`, `20261223_015048_pm7100`). Neither disk shows a bar there. That agrees with 2.2, because the bar needs a leftover mask word that is not 0; the word itself was not read in these runs (`HYPOTHESIS`).
- **Seen on the way, not part of this failure:** `SBCopyDir16To32Clip` gives wrong colours to dots that the mask leaves out inside a row. A mask with a gap in the row changes every dot of the gap (runs `20261223_015611_pm7500`, `20261223_015634_pm7500`: 16 of 16, 4 of 4 and 1 of 1), with and without this repair. It has a different cause and is [F-61](F-61_picture-through-a-gap.md), repaired in batch 13 and numbered afterwards.
- **Not tested:** the smoothed-text routine `SBAntiAliasIndOr16Clip` on a running machine. A program that draws text around a gap at 4, 8 and 16 bits never reaches it (runs `20261223_015659_pm7100`, `20261223_015731_pm7100`; the text is right with both libraries), so its repair rests on the emulation of the routine. Real hardware was not used either.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-59; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** [F-56](F-56_text-below-256-colours.md) and [F-57](F-57_controls-below-256-colours.md), the other two faults below 256 colours. Their causes are different.
- **Next failure:** [F-60](F-60_lost-cuda-interrupt.md), a fault of the emulator.
