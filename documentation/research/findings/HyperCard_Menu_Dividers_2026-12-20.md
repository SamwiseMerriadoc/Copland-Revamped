# FBB-18: HyperCard's menu dividers drawn as "-1", "-2", "-3" (2026-12-20)

**Status:** numbered **FBB-18** by the owner, who chose fix **A** (2026-12-20). **Fixed and promoted 2026-12-21** (B4 batch 3, op `menus_divider_leading_hyphen`): HyperCard's dividers draw as lines on all three builds, and the File menu matches 7.5.5 row for row. Details and runs: [FBB-18 deep dive](../../failures/FBB-18_hypercard-menu-dividers.md). Fix options in §4. The owner asked for this to be investigated after B4 batch 2 (2026-12-20, "Investigate after batch 2").
**Machines:** all current builds (the code is the same on every image). Seen on `pm7500`.
**Binary:** `System Libraries:MenusBundle`, cfrg member 1 `Menus` (data-fork offset `0x1F0`, length `0x1FF90`). The original fork is `5cce5056…` and the member `d3bd1309452179cc…` (130,960 B; `VERIFIED`, sliced from the original fork). Offsets below are code-section offsets; Ghidra adds `0x10000000`. The promoted golden's Menus (ops 29–30) has the same bytes at all four sites (`VERIFIED`).

## 1. Summary

HyperCard 2.3's File, Edit and Objects menus show their divider rows as grey text, "-1", "-2", "-3", where a line belongs. Golden run `20261220_160527_X-HCD-stackinfo_copland_pm7500` shows it (`home_filemenu`, `home_editmenu`, `home_objectsmenu`). It is older than batch 2. One divider in the Edit menu, the one above "Audio…", draws as a line.

**Cause (`VERIFIED`, disassembly):** D11E4's Menu Manager treats a classic menu item as a divider only when its text is exactly one hyphen. Every test compares the first **two** bytes of the Pascal string, length and first character, with `0x012D` (length 1, `'-'`). HyperCard names its dividers "-1", "-2" and so on, so they have length 2 and are typed as ordinary text. They are also disabled, so they draw grey.

**System 7.5.5 (`VERIFIED` for the File menu):** the same HyperCard 2.3 on the 7.5.5 PowerPC reference draws divider lines in exactly those rows: after "Save a Copy…", after "Delete Stack…" and before "Quit HyperCard" (run `20261220_202505_X-HCM_refppc`, `hcm_file.png`). That the item text there is the same "-1"… is `STRONGLY SUPPORTED` (same program, same `MENU` resources); 7.5.5 draws a line, so the text cannot be seen.

## 2. The four tests (`VERIFIED`)

Each is `lhz rX,0(rY)` (or `20(rY)`) followed by `cmpwi crN,rX,0x12d`:

| Code offset | Function | When the text is exactly "-" |
| --- | --- | --- |
| `+0x1AD4` (load at `+0x1AD0`) | `GetClassicMenuStandardCollectionItems` | the item's kind becomes `'dvdr'` |
| `+0x3EA0` (load at `+0x3E9C`) | `_eSetMenuItemText` | the item is disabled (`DisableItem`, through Menus' own transition vector at TOC+`0x114` = `_eDisableItem` at `+0x3AC4`) |
| `+0x55F0` (load at `+0x55EC`) | `_eGetMenuItemType` (`MenuAccessors.c`) | returns `'dvdr'` instead of `'text'`; CoreMenu draws a line for `'dvdr'` (it imports `GetMenuItemType`) |
| `+0x657C` (load at `+0x6578`, `20(r6)`) | `InsertMenuItemInternal` | the new item is disabled (`DisableItem`) |

A fifth use writes rather than tests: `_eSetMenuItemType` (`+0x5390`, `li r5,0x12d`) gives an item set to `'dvdr'` the text "-". CoreMenu itself has no such constant (scan of its code section, `VERIFIED`).

## 3. Evidence

| Run | Machine, image | What it shows |
| --- | --- | --- |
| `20261220_160527_X-HCD-stackinfo_copland_pm7500` | `pm7500`, golden `86635e03…` (before batch 2) | "-1", "-2", "-3" as grey text in File, Edit and Objects |
| `20261220_161021_X-HCD_copland_pm7500` | `pm7500`, batch-2 staged image | the same |
| `20261220_202505_X-HCM_refppc` | System 7.5.5 PowerPC reference (`s755_reference_programs_v1.img`), HyperCard 2.3 | `hcm_file.png`: the File menu with three divider lines where Copland shows "-1", "-2", "-3". The Edit and Objects pull-downs did not open in this run (`hcm_edit.png` and `hcm_objects.png` show the Home card); the run's `PASS` says only that no item was chosen |

## 4. Fix options (the owner's choice)

- **A. Match 7.5.5 at all four tests:** load the first character instead of the first two bytes and compare it with `'-'` (`lbz rX,1(rY)` or `21(rY)`, `cmpwi crN,rX,0x2d`). Each site stays two words, so the patch is eight words in place, with no stub. The effect is that any item whose text begins with a hyphen becomes a disabled divider, as on 7.5.5. One edge case: an empty item text with icon number 45 would also count, because the byte after an empty string is the icon field. Whether 7.5.5 checks the length is `UNKNOWN`.
- **B. Drawing only:** change the two type tests (`+0x1AD4`, `+0x55F0`) and leave the two disable calls. HyperCard's dividers are already disabled (they draw grey; whether HyperCard or its `MENU` resources disable them is `UNKNOWN`), so its menus would look the same as with A. A program that inserts "-x" items and expects them disabled would not get that.
- **C. Leave it:** a cosmetic difference; record it as a known difference.

A and B are a new `stage4b` op on the MenusBundle member, installed after ops 29–30 the way they are. Its test: the HyperCard menu frames against the 7.5.5 frames, then A-03 and the HyperCard dialog set (X-HCD), then the gate.
