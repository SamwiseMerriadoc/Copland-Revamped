# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-45 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F45-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB, for the dissection. The code is machine-independent (`Windows`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `Windows` in the batch-10 goldens is `5fd566691b56622f…`; the fix is applied after F-41's (`881d0c70…`).  
**Status:** **FAILURE F-45 DISSECTED & CLEARED LIVE (`VERIFIED`)** — a floating tool palette made every menu of its program grey. It is now an ordinary window to the menu system. **Promoted 2026-12-22 17:04 (B4 batch 11).**

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** While a program shows a floating tool palette, all of its menus are grey and nothing can be chosen from them.

**Root cause (`VERIFIED`, disassembly and probe).** Copland sorts windows into classes; class 0 is a modal dialog, which switches the menus off. `NewWindowCommon` picks class 0 by the variant number of the window type alone. Apple's floating window type (`procID` 1985: window definition 124, variant 1) has the same variant number as a dialog box, so the palette counts as a dialog.

**Fix (`VERIFIED`).** New `goldenpatch` op `windows_float_wdef_class`: windows with definition 124 keep the ordinary class. All other windows follow the old rule, so real dialogs still switch the menus off.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Windows` (file offset = code + 0x3020).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The program disables its own menus."** `DISPROVEN`: the probe never disables a menu. Its items change from enabled (255) to disabled (0) in the moment the palette appears, and back when no such window is left.
- **"Clicks go through the palette to the Finder."** `DISPROVEN` as an effect of this failure or its fix: the test driver's pointer had stayed on the desktop strip at the bottom of the screen; both images behave the same.

### 2.2 How a Palette Becomes a Dialog (`VERIFIED`)

1. `NewWindowCommon` (the test starts at code+0x1C008) gives a loaded window definition class 0 if it has variant 1 and is created in front, or variant 3 and is created at the back.
2. When a class-0 window is shown, `Windows` calls `SetRootMenuModalState` with `FFFFFFC7`, and `Menus` greys every menu.

### 2.3 What System 7.5.5 Does (`VERIFIED` for the picture)

System 7.5.5 has no window classes, and its System file has a window definition 124. With a palette on the screen its menu titles stay black. No picture of a pulled-down menu with the palette showing was taken there.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `windows_float_wdef_class`** (`tools/host/goldenpatch/stage4b.c`), after `windows_context_layer_type` ([F-41](F-41_window-layer-unusual-type.md)): 18 words at code+0x1C008 to +0x1C04C. It first compares `procID >> 4` with 124 and leaves the class alone if they match. The old rule follows, in fewer words.
- **Checks:** the input hash, all old words and the output hash (`881d0c70…` → `c22c659532b7728f…`).
- **Unit tests:** refusals, a synthetic pass, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

The test program shows a document window, then a palette (`procID` 1985), then a modal dialog, and reads the menu state each time.

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_141252_X-B11_copland_pm7500_slot2` | `pm7500` | batch-10 golden `93b7166b…` | palette up: `root modal state=FFFFFFC7`, items 0 0; no menu choice possible | **FAIL (reproduces)** |
| `20261222_142737_X-B11_copland_pm7500_slot2` | `pm7500` | first batch-11 candidate `a15ff4ac…` (F-41 to F-45 only) | palette up: menu items black, item Two chosen with the mouse (`f45_float_menu_down.png`); dialog up: items grey (`f45_dialog_menu_down.png`) | **PASS** |
| `20261222_143520_X-B11_copland_pm7500_slot2`, `20261222_143148_X-B11_copland_pmg3dt_slot1`, `20261222_143413_X-B11_copland_pm7100_slot3` | `pm7500`, `pmg3dt`, `pm7100` | batch-11 images (gate) | palette up: the menus stay enabled and an item is chosen with the mouse; dialog up: menus grey, as they should be | **PASS** |
| Gate of batch 11 (14:30 to 17:01, restarted at 15:45 for its last 21 jobs, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261222_170004`, `20261222_145744`, `20261222_145710`); WS-R 126 of 126 on each (`20261222_143421`, `20261222_143050`, `20261222_143117`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 252 of 252 | **PASS** |

- **Not tested:** real hardware.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-45; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); the December [development log](../history/development-log/2026-12.md).
- **Open:** a window with a program's *own* definition and variant 1 still counts as a dialog, as before. Two programs on our test disks have such windows; no visible effect is known.
- **Next failure:** [F-46](F-46_pm7100-second-start.md).
