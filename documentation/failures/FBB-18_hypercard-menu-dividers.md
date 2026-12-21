# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-18 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB18-REPORT`  
**Date:** 2026-12-20  
**Target Platform:** All three current builds: `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601), `pmg3dt` Beige G3 (Open Firmware 2.0f1, PowerPC 750) and `pm7100` Power Mac 7100/80 (no Open Firmware), 128 MB, under DingusPPC. The defect is in machine-independent code: D11E4's Menu Manager (`System Libraries:MenusBundle`, cfrg member 1 `Menus`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box running HyperCard 2.3. Evidence images: scratch copies of the goldens and of the batch-3 staged images with the test programs installed (SHA-256 prefixes in §4). The goldens were only read.  
**Status:** **FAILURE FBB-18 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-21 (`VERIFIED`)** — HyperCard 2.3's divider items "-1", "-2", "-3" drew as grey text because D11E4's Menus types only a bare "-" as a divider. The new op `menus_divider_leading_hyphen` makes the four tests look at the first character only. The dividers draw as lines on all three builds, and the File menu matches 7.5.5 row for row. The staged images passed full CST and WS-R on all three builds and were promoted on 2026-12-21 at 03:23 (`pm7500` `78069901…`, Gossamer `e46e7b24…`, `pm7100` `ecbb7cc2…`; §4).

**Failure-series note:** FBB-18 belongs to the FBB sub-series (68K-runtime failures). It was first seen as an unnumbered candidate while B4 batch 2 was tested; the owner asked for it to be "Investigate[d] after batch 2" (2026-12-20). The dissection is in the [findings note](../research/findings/HyperCard_Menu_Dividers_2026-12-20.md). On 2026-12-20 (about 20:35) she numbered it FBB-18 and chose fix A: a leading hyphen marks a divider at all four tests.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, screenshots).** HyperCard 2.3's File, Edit and Objects menus show their divider rows as grey text, "-1", "-2", "-3", where System 7.5.5 draws a line. Seen on the golden before batch 2 (`20261220_160527_X-HCD-stackinfo_copland_pm7500`, frames `hcd_stackinfo_home_filemenu`, `hcd_stackinfo_home_editmenu`, `hcd_stackinfo_home_objectsmenu`) and on the batch-2 staged image (`20261220_161021_X-HCD_copland_pm7500`). The 7.5.5 PowerPC reference running the same HyperCard draws divider lines in exactly those rows (`20261220_202505_X-HCM_refppc`, `hcm_file.png`). One Edit-menu divider, above "Audio…", already drew as a line on Copland.

**Root cause (`VERIFIED`, disassembly of the D11E4 `Menus` fragment).** D11E4's Menu Manager treats a classic menu item as a divider only when its text is exactly one hyphen. Each of its four tests loads the first two bytes of the item's Pascal string, the length and the first character, as one halfword (`lhz`) and compares it with `0x012D` (length 1, `'-'`). HyperCard names its dividers "-1", "-2" and so on: length 2, so they are typed as ordinary text, and because they are also disabled they draw grey.

**Fix (`VERIFIED` on the staged images, §4).** A new `goldenpatch` op, `menus_divider_leading_hyphen`, changes the four tests in place to load only the first character (`lbz … 1(rY)`, or `21(rY)`) and compare it with `'-'` (`0x2D`). Eight instructions change; the fragment's size does not. Any item whose text begins with a hyphen is now a disabled divider, as on 7.5.5.

**Limits and UNKNOWN.**
- **Edge case (`VERIFIED` by reading the code, not run):** an item with empty text and icon number 45 also counts as a divider, because the byte after an empty string is the item's icon field. Whether 7.5.5 checks the length is `UNKNOWN`.
- **`_eSetMenuItemType`** (`+0x5390`, `li r5,0x12d`) is unchanged: an item set to `'dvdr'` is still given the text "-", which the new tests also accept.
- **The Edit and Objects menus on 7.5.5** were not captured (their pull-downs did not open in the reference run); that 7.5.5 draws their dividers as lines is `STRONGLY SUPPORTED` (same program, same `MENU` resources, same rule as File).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Disproof |
| --- | --- |
| Batch 2's CoreMenu op (`coremenu_nilport_wmgr`) caused it | The golden built before batch 2 shows the same grey "-1"/"-2"/"-3" (`20261220_160527_X-HCD-stackinfo_copland_pm7500`, golden `86635e03…`) |
| CoreMenu decides what a divider is | CoreMenu's code section contains no `0x012D` constant (scan, `VERIFIED`); it asks Menus through `GetMenuItemType`, which it imports |
| 7.5.5 also shows the text | `20261220_202505_X-HCM_refppc`, `hcm_file.png`: three divider lines in those rows |

### 2.2 The Four Tests (`VERIFIED`, disassembly)

Binary: `System Libraries:MenusBundle`, original data fork `5cce5056…`; cfrg member 1 `Menus` at data-fork offset `0x1F0`, length `0x1FF90`, member SHA-256 `d3bd1309452179cc…` (130,960 B; sliced from the original fork). Its code section starts at member offset `0x27B0`. Offsets below are code-section offsets; Ghidra adds `0x10000000`.

| Load at | Function | Instructions (D11E4) | Effect when the text is exactly "-" |
| --- | --- | --- | --- |
| `+0x1AD0` | `GetClassicMenuStandardCollectionItems` | `A0830000 2C04012D` (`lhz r4,0(r3)`; `cmpwi r4,0x12d`) | the item's kind becomes `'dvdr'` |
| `+0x3E9C` | `_eSetMenuItemText` | `A0830000 2C04012D` | the item is disabled (`DisableItem`, through Menus' own transition vector at TOC+`0x114` = `_eDisableItem` `+0x3AC4`) |
| `+0x55EC` | `_eGetMenuItemType` (`MenuAccessors.c`) | `A0A40000 2C05012D` (`lhz r5,0(r4)`; `cmpwi r5,0x12d`) | returns `'dvdr'` instead of `'text'`; CoreMenu draws a line for `'dvdr'` |
| `+0x6578` | `InsertMenuItemInternal` | `A1060014 2C88012D` (`lhz r8,20(r6)`; `cmpwi cr1,r8,0x12d`) | the new item is disabled |

A fifth use writes rather than tests: `_eSetMenuItemType` (`+0x5390`, `li r5,0x12d`) gives an item set to `'dvdr'` the text "-". The promoted golden's `Menus` (after ops 29–30, the D4 guard and the FBB-5 `menuProc` fix) has the same bytes at all four sites (`VERIFIED`).

### 2.3 Why One Edit Divider Was Already a Line (`STRONGLY SUPPORTED`)

The divider above "Audio…" is drawn as a line on Copland before the fix. By the rule in §2.2 only a text of exactly "-" draws as a line, so that item's text is a single hyphen; this is read from the result, not from HyperCard's code. Where HyperCard gets that item (its `MENU` resource or its own `InsertMenuItem` call) is `UNKNOWN`.

## 3. Code, Shim, or Patch Changes

**One new `goldenpatch` op; no source change to our C99 libraries.**

- **`tools/host/goldenpatch/stage4b.c`:** op `menus_divider_leading_hyphen`, in the op table right after `menus_mdef0_menuproc` (it runs as op 31 on `pm7500` and op 44 on the Gossamer build):
  - pins the MenusBundle data fork as ops 29–30 leave it (`e728f5afe390aa39…`) and its resource fork (`60e2bdbd7d0f1f50…`, cfrg edited by op 30), and refuses anything else ("refusing the FBB-18 divider patch");
  - finds the `Menus` member through the cfrg and its code section through the member's section-0 header, checks the eight "before" bytes at all four sites before writing any (else "unexpected Menus bytes at code+0x…"), then writes:

| Site | Before | After |
| --- | --- | --- |
| `+0x1AD0` | `A0830000 2C04012D` | `88830001 2C04002D` (`lbz r4,1(r3)`; `cmpwi r4,0x2d`) |
| `+0x3E9C` | `A0830000 2C04012D` | `88830001 2C04002D` |
| `+0x55EC` | `A0A40000 2C05012D` | `88A40001 2C05002D` (`lbz r5,1(r4)`; `cmpwi r5,0x2d`) |
| `+0x6578` | `A1060014 2C88012D` | `89060015 2C88002D` (`lbz r8,21(r6)`; `cmpwi cr1,r8,0x2d`) |

  - same fork size; installed with `install_d_fork`. A `DEVIATION` comment above the op records what D11E4 does and why this differs.
- **Unit tests:** `tests/unit/test_goldenpatch_rsrc_guard.c` (a synthetic `Menus`-like fragment: wrong input hash, wrong bytes at the last site, wrong bytes at the first site — all refused — and a patch case that checks exactly the four 8-byte windows change, to the expected words); registered in `CMakeLists.txt`. Op counts: `test_goldenpatch_moved_file.c` 60/73, `PM7500_OPS` 61 and the final `pm7500` hash in `test_goldenpatch_partial_cleanup.c`.
- **Rejected options** (owner's choice, [findings §4](../research/findings/HyperCard_Menu_Dividers_2026-12-20.md#4-fix-options-the-owners-choice)): B (the two type tests only; a program inserting "-x" items would not get them disabled) and C (leave it as a known difference).

## 4. Verification Matrix

Screenshots of the compare runs are in `build/compare/runs/<run>/screenshots/` (not committed); the stress-environment copies are under `screenshots/2026-12-20/…`. The `X-HCM` verdict checks only that no menu item was chosen; the menus were read by eye.

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261220_160527_X-HCD-stackinfo_copland_pm7500` | `pm7500` | golden before batch 2 (`86635e03…`) + test programs | 128 MB | `X-HCD` (scratch `hc_dialogs.py`) | — | `hcd_stackinfo_home_filemenu.png`: "-1", "-2", "-3" as grey text | **FAIL (baseline)** |
| `20261220_161021_X-HCD_copland_pm7500` | `pm7500` | batch-2 staged image + test programs | 128 MB | `X-HCD` | — | the same grey text | **FAIL (baseline)** |
| `20261220_202505_X-HCM_refppc` | System 7.5.5 PowerPC reference | `s755_reference_programs_v1.img` | — | `X-HCM` (scratch `hc_menus.py`) | harness `PASS` | `hcm_file.png`: three divider lines in those rows | **REFERENCE** |
| `20261220_210657_X-HCM_copland_pm7500` | `pm7500` | staged `78069901…` + test programs (`a8369463…`) | 128 MB | `X-HCM`, display `:46` | harness `PASS` | `hcm_file.png`, `hcm_edit.png`, `hcm_objects.png`: every divider a line; File matches the 7.5.5 frame row for row | **PASS** |
| `20261220_211025_X-HCM_copland_pmg3dt` | `pmg3dt` | staged `e46e7b24…` + test programs (`1cc24b02…`) | 128 MB | `X-HCM` | harness `PASS` | every divider a line in all three menus | **PASS** |
| `20261220_211350_X-HCM_copland_pm7100` | `pm7100` | staged `ecbb7cc2…` + test programs (`77f7e343…`) | 136 MB (128 + 8) | `X-HCM`; this machine's comparison runs are black and white | harness `PASS` | every divider a line; disabled items draw black at this depth, as they already did before the fix (`20261221_032328_X-HCM_copland_pm7100`, batch-2 golden + test programs: "-1", "-2", "-3" and "Close Stack" all black) | **PASS** |
| `20261220_211711_A-03_copland_pm7500` | `pm7500` | staged + test programs | 128 MB | `A-03` (ClarisWorks, MacDraw Pro, HyperCard round trips) | 32 / 74 / 514 nub messages; the same message set as batch-2 run `20261220_193158`, no task halt | every frame within 0.06 % of `20261220_193158` | **PASS** |
| `20261220_213326_A-03_copland_pmg3dt` | `pmg3dt` | staged + test programs | 128 MB | `A-03` | every message is one that batch-2 run `20261220_193158` (`pm7500`) also logged (the last `pmg3dt` run, `20261208_005152`, predates several fixes); no task halt | HyperCard frames match the `pm7500` run | **PASS** |
| `20261220_215008_A-03_copland_pm7100` | `pm7100` | staged + test programs | 136 MB | `A-03` | ClarisWorks and HyperCard pass; MacDraw Pro takes a trap at `0xC010C304` after its Save dialog | `mdp_mdp_open_dialog.png`: "unexpectedly quit … −2,418" | **FAIL, not from this batch** (§5: the same trap on the batch-2 golden) |
| `20261220_231209_cst_pm7500_all` | `pm7500` | staged `78069901…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END`; the same three known nub messages and 72 answered task exceptions as batch-2 run `20261220_194658` | `screenshots/2026-12-20/20261220_231209_cst_pm7500_all/` | **PASS** |
| `20261220_231401_cst_pmg3dt_all` | `pmg3dt` | staged `e46e7b24…` | 128 MB | the same | `VERDICT PASS`, CST-01–15 PASS; as batch-2 run `20261220_194849` | `screenshots/2026-12-20/20261220_231401_cst_pmg3dt_all/` | **PASS** |
| `20261220_231551_cst_pm7100_all` | `pm7100` | staged `ecbb7cc2…` | 136 MB (128 + 8) | the same | `VERDICT PASS`, CST-03–15 PASS (CST-01/02 N/A); as batch-2 run `20261220_195040` | `screenshots/2026-12-20/20261220_231551_cst_pm7100_all/` | **PASS** |
| `20261220_231650`, `20261220_231750`, `20261220_231848` (`cst_<machine>_only_1_2_3`) | all three | staged images plus the WS-R cases | 128 MB (`pm7100` 136 MB) | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass on each; every case ends as on batch 2's runs once fault addresses are masked (F-35 to F-38 known) | — | **PASS (no new or changed failure)** |
| `20261220_231944_A-05`, `20261220_232246_A-10` (`pm7500`), `20261220_232803_A-10` (`pmg3dt`), `20261220_233256_A-10` (`pm7100`), `20261220_233748_X-MDPC` (`pm7500`) | as named | staged + test programs | 128 MB (`pm7100` 136 MB) | compare harness | the same task halts and nub messages as batch 2's runs of each (`20261220_190743`, `191045`, `191638`, `192152`, `192641`) | every frame within 0.08 % of batch 2's | **PASS** |
| `20261221_010326_A-01_02` (`pm7500`), `20261221_014830_A-01_02` (`pmg3dt`), `20261221_023606_A-01_02` (`pm7100`) | as named | staged + test programs | 128 MB (`pm7100` 136 MB) | compare harness, A-01 and A-02 (seven programs) | no task halt; the same nub messages as batch 2's runs (`20261220_164445`, `173219`, `182032`); only the `CEEvents.c` assert count differs (by at most 1.2 %) | launch frames differ by animation timing (≤ 1.5 %); batch 2's `pmg3dt` ResEdit frames were the outlier (late splash), this run matches the `pm7500` frames | **PASS** |
| Promotion, 2026-12-21 03:23 | all three | goldens now `pm7500` `78069901cd2a…`, Gossamer `e46e7b24aedd…`, `pm7100` `ecbb7cc26cec…`; the previous goldens kept as `*.pre_b4b3.img` | — | owner's standing approval (promote after the gate) | `sha256sum` of each golden equals the staged image; `fsck.hfs` finds the `pm7500` and Gossamer volumes OK; `make check` 75/75 | — | **PROMOTED** |

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row FBB-18; `CHANGELOG.md`; the [documentation index](../README.md) (Failures table); the [findings note](../research/findings/HyperCard_Menu_Dividers_2026-12-20.md) (status); the December development log; at the promotion also the [current status](../progress/current-status.md), the [chronology](../history/chronology.md) (stage 49) and the golden pins (`CMakeLists.txt`, `test_goldenpatch_partial_cleanup.c`).
- **Suggested test:** keep `X-HCM` (`build/hc_dividers/hc_menus.py`, scratch) as a frame comparison of HyperCard's File, Edit and Objects menus against 7.5.5; it is not yet a tracked scenario.
- **Found during this gate, not caused by it:** MacDraw Pro on `pm7100` sometimes takes a trap at `0xC010C304` (task `'dPro'`, `kTrapException`) just after its Save dialog closes; the program quits with −2,418. The file it saved is byte-identical to the passing runs'. The same trap happens on the batch-2 golden. MacDraw Pro alone, 17 runs on `pm7100`: it failed 3 of 8 times on the batch-2 golden (`20261220_223928`, `20261220_235840`, `20261221_003101`; passes `20261220_220709`, `20261220_222315`, `20261220_225546`, `20261220_234236`, `20261221_001449`) and 3 of 9 on the staged image (`20261220_215008`, the full A-03, `20261220_223121`, `20261220_224739`; passes `20261220_221402`, `20261220_230348`, `20261220_235038`, `20261221_000647`, `20261221_002259`, `20261221_003912`): the same trap at the same rate. Two capture runs (`20261221_004715`, `20261221_005522`; `capture_halts_after` on the `WindowAccessors.c:690` assert) caught it both times with the same back chain (`VERIFIED`): MacDraw Pro's `MoreMasters` → `_eMoreMasters` → `c_MoreMasters` → `AllocateMoreMasters` → `NewAlignedBlock` → `MakeAlignedSpaceLow` → `MakeAlignedSpace` → `PurgeAndMakeAlignedSpace` (link register, +0x43C), which calls the kernel's debugger break at `0xC010C300` (just before `_edprintf`). So the Memory Manager stops while it grows the program's heap for more master pointers; what it found wrong is `UNKNOWN`. The owner numbered it **FBB-19** on 2026-12-21 ([ledger](LEDGER.md)); not yet dissected.
- **Next failure:** none isolated from FBB-18.
