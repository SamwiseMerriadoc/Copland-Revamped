# About This Macintosh: Test of the One-Word Fix, and the Options (2026-12-19)

| Field | Value |
| --- | --- |
| Status | **Owner chose A+ (2026-12-19); fixed 2026-12-20 (§3) and promoted in B4 batch 2 the same day.** One byte in the Finder makes "About This Macintosh…" draw black and open a working About box on all three builds. Each opening still logs two non-fatal asserts. |
| Author | Claude |
| Asked by | End-user stability plan (2026-12-16) §3.5; B4 list row 4.2 |
| Cause, found 2026-12-18 | `TAppleMenu::AddAppleMenuItems` (Finder, Ghidra `0x1014aaa4`) adds item 1 and at once calls `Menus:SetMenuItemEnableState(menu, 1, 0)`; the `0` is `li r5,0` at Finder data-fork offset `0x150588`. Nothing re-enables it. The handler path exists: item 1 sends `'abou'` to `TApplication::ShowAboutBox`. See the development log, 2026-12-18. |

## 1. The test (`VERIFIED`)

Two boots of `pm7500`, each from a scratch copy of the golden (golden SHA-256 prefix `02ecfbb1`, unchanged). In the patched copy the Finder's data fork differs in one byte: `li r5,0` (`38A00000`) became `li r5,1` (`38A00001`) at `0x150588`; the resource fork is untouched. The same steps ran on both: click the Apple menu, screenshot, click item 1, wait, screenshot, wait 15 s, screenshot.

| Image | Run (`build/ppc_testers_20261218/drive_runs/`) | Apple menu | After choosing item 1 | Nub events |
| --- | --- | --- | --- | --- |
| Unpatched copy | `20261219_172131_about_ctl_pm7500` | Item 1 grey | **Nothing happens** | none |
| Patched copy | `20261219_163827_about_pm7500` | Item 1 **still drawn grey** | **"About This Macintosh" window opens** and stays: "Modern Macintosh", "System Software 8.0.0d11e4", "© Apple Computer, Inc. 1983-1996", Total Memory 128 MB, Largest Unused Block 1.9 MB, bars for Finder (2.2 MB) and System Software (94.7 MB) | two `0x0451` asserts: component `txto`, `textObjectListH != 0`, exception `NIL_TEXT_OBJECT_LIST`, `TextObjectUtilitiesBlue.c` line 172 |

So the patch is what makes the item work (the control rules out the item having worked all along). The asserts are non-fatal here, where the host answers the nub. On end-user images no host answers; there the Debugger Switch is what keeps asserts from stopping the machine, and the About box was not tried on an end-user image. The same `txto` assert also appears in three unpatched runs of 12-18 (installer sessions), so it is not specific to the About box. Why the menu still draws item 1 grey once it is enabled is `UNKNOWN`. The box says "Modern Macintosh", not the model name.

## 2. Options

| Option | What | For | Against |
| --- | --- | --- | --- |
| **A** | Ship the one-word Finder patch (in the image builders and the Golden Patcher, like the other Finder patches) | Smallest change; the box works and shows real memory figures | Item still looks grey; two asserts per opening; a change to Apple's Finder behaviour; needs a full CST on all current builds and a promotion |
| **A+** | A, after first finding why the item is drawn grey | The menu then looks right | More reverse engineering in Menus first |
| **B** | Leave it as D11E4 shipped it | No change, no risk | The item stays dead |
| **C** | Our own About program (for example in Apple Menu Items) naming the machine, the RAM and the build | Could name the model, which the boot-proof screenshots need; no Finder change | Most work; a second About item beside Apple's |

Not decided here; the owner chooses. Option A is ready to add to the builders once chosen.

## 3. Option A+: why the item was grey, and the fix (2026-12-20)

**Owner's choice (2026-12-19): A+.**

**Cause (`VERIFIED`, disassembly of the pm7500 golden's Finder and Menus):**
- `Menus:SetMenuItemEnableState` stores the low byte of its third argument as the item's state byte, unchanged.
- The menu drawing code (`CoreMenu` `DrawItem`) reads that byte as a mask: bit `0x02` = the text, `0x04` = the mark, `0x10` = the command key.
- `MenuSelect` only tests for non-zero.
- The Finder passes `0xFF` at every other site. The 12-19 test passed `1`: selectable, but with no text bit, so drawn grey.

**Fix:**
- The stage4b op `finder_about_enable` (`tools/host/goldenpatch/stage4b.c`) writes `li r5,0xFF` (`38A000FF`) instead of `li r5,0` at Finder data-fork offset `0x150588` (one byte, `0x15058B`).
- Finder data fork `96ec7d7b…` → `094c654e…`.
- Neither the resource fork nor Menus changes.
- The Golden Patcher gets the op through `goldenpatch`.

| Run (`build/ppc_testers_20261218/drive_runs/`) | Machine | Apple menu | About box | Nub |
| --- | --- | --- | --- | --- |
| `20261220_124830_aplus_pm7500` | `pm7500` | item 1 drawn black | opens | the same two `txto` asserts |
| `20261220_125046_aplus_pmg3dt` | `pmg3dt` | item 1 drawn black | opens | the same two `txto` asserts |
| `20261220_125259_aplus_pm7100` | `pm7100` | item 1 drawn black | opens (Total Memory 136 MB) | the same two `txto` asserts |
| `20261220_145319_staged_pm7500` | `pm7500`, an earlier batch-2 staged image | item 1 drawn black; the menu bar reads "Appalachia" | opens | the same two `txto` asserts |

**Still open:**
- The two `txto` asserts (`NIL_TEXT_OBJECT_LIST`, `TextObjectUtilitiesBlue.c` line 172). They are non-fatal, and they also appear without the About box.
- The box says "Modern Macintosh", not the model name.

