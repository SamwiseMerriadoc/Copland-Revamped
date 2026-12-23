# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-49 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F49-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`) under DingusPPC, 128 MB. The code is machine-independent (`Menus`), so the fix ships on all three current builds.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch-11 goldens; `Menus` is a member of `MenusBundle`.  
**Status:** **FAILURE F-49 DISSECTED & CLEARED LIVE (`VERIFIED` on `pm7500`)** — an idle Finder used up memory, and with it the disk, because deleted menu items never gave back their titles. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC library.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With nothing running but the Finder, Copland writes about 3 MB of new memory contents to its virtual memory files every five minutes, for as long as it was watched (one hour). At that rate the free space of the end-user disk would be gone within hours (`STRONGLY SUPPORTED`; no run was left until the disk was full).

**Root cause (`VERIFIED`, disassembly and memory contents).** Copland keeps the title of each menu item as an image object that belongs to the item. When an item is deleted, `Menus` moves the later items over it and never releases that object. Disposing a whole menu has the same fault. The Finder deletes three items of its View menu and adds them again on every idle pass.

**Fix (`VERIFIED` on `pm7500`).** New `goldenpatch` op `menus_item_title_release`: both routines release the title first. In 15 idle minutes the loss of disk space fell from about 0.71 MB to 0.10 MB a minute. What is left has another cause (section 5).

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Menus`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The kernel's page ageing writes the same memory again and again."** `DISPROVEN` as the main cause: in the one-hour run about 3 MB per five minutes were blocks never written before, and only about 0.35 MB were rewrites.
- **"A program leaves the memory behind."** `DISPROVEN`: only the Finder was running.

### 2.2 What Fills the Memory (`VERIFIED`)

The new virtual memory files are full of menu title objects with texts such as "as Window" and "as Popup Window", which are items of the Finder's View menu.

### 2.3 Where They Are Lost (`VERIFIED`, disassembly)

1. A menu's items are records of 0x28 bytes in one array; record 0 is the menu's own title. The first field of a record is its title image. Only `InitializeImageRef` (code+0x7E64) creates it, so the item owns it.
2. `_eDeleteMenuItem` (code+0x76BC) moves the later records down with `BlockMoveData`. The deleted item's image is no longer named anywhere.
3. `_eDisposeMenu` (code+0x13360) frees the array without releasing the images in it.
4. The Finder rebuilds three items on every idle pass (`SetupDefaultMenus`, then `RemoveDynamicMenu` and `AddDynamicMenu`).

All other fields of a record were checked: they are flags, numbers, a submenu reference and an icon suite that belongs to the caller. None of them may be released here.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `menus_item_title_release`** (`tools/host/goldenpatch/stage4b.c`): 72 words in `Menus`, without growing it.
  - `InitializeImageRef` clears the field after releasing an image, and can now be asked only to release.
  - `_eDeleteMenuItem` releases the item's image before it moves the records. A negative item number now takes the existing "out of range" way out; it used to read in front of the array.
  - `_eDisposeMenu` releases the image of every record before it frees the array.
- **Checks:** the input hash, all old words and the output hash (`312119d4e5fa315e…`).
- **Unit tests:** refusals for a wrong hash and wrong words, a second run, and a pass on the real file, skipped where the file is absent.

## 4. Verification Matrix

All runs: `pm7500`, 128 MB, Finder idle at the desktop. Free space is read from the volume header of the running disk.

| Run / Task ID | Image | Log signature | Verdict |
|---|---|---|---|
| `20261222_181625_pm7500` (60 minutes) | end-user disk, batch 11 | about 3 MB of new blocks in every five minutes, for the whole hour | **FAIL (reproduces)** |
| `20261222_185811_pm7500_2` (15 minutes) | batch-12 power candidate `2dad95d1…`, without the fix | free space 128.39 → 121.89 MB in about nine minutes; new blocks 3.25 MB in minutes 5 to 10 | **FAIL (reproduces)** |
| `20261222_185811_pm7500` (15 minutes, at the same time) | the same with the fix, `9a73103d…` | free space 131.39 → 130.39 MB in about ten minutes; new blocks 0.59 MB in minutes 5 to 10 | **PASS** |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | the promoted images, all three machines | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- **Not tested:** the memory measurement on `pmg3dt` and `pm7100`, although the same file runs there; real hardware; the full batch gate.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-49; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **What is left:** a second, smaller growth of about 0.1 MB a minute. It is a different defect in a different library: [F-52](F-52_background-file-call-memory.md).
- **Next failure:** [F-50](F-50_beige-g3-display-dimming.md).
