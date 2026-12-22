# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-17 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB17-REPORT`  
**Date:** 2026-12-21  
**Target Platform:** All three current builds crash the same way (12-18 runs, §4). Dissected on `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601), 128 MB, under DingusPPC. The defect is in machine-independent code: D11E4's Menu Manager (`System Libraries:MenusBundle`, member `Menus`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box running SimpleText 1.3 (68K) with its "SimpleText Color Menu" add-on. Evidence images: scratch copies of the `pm7500` golden of 2026-12-21 (`78069901…`) with the test programs installed (`ia_b4b3_pm7500.img`, `ccab15d4…`) and one experiment image (`585f365a…`). The reference is System 7.5.5 on the PowerPC reference machine. The golden was only read.  
**Status:** **FAILURE FBB-17 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-21 in B4 batch 4 (fix A, `stage4b` op `menus_showmenu_once`; `VERIFIED`). SimpleText then opened no window: that was FBB-21, cleared 2026-12-22 (it did not hang).** — In D11E4, every `DrawMenuBar` re-shows the menu-bar window with `ShowWindow`, and that native call reaches 68K `ShowWindow` patches. SimpleText's Color Menu add-on patches `ShowWindow` to call `DrawMenuBar` afterwards, so the two call each other until the stack runs out. Removing that one `DrawMenuBar` call from the add-on (on a scratch copy) lets SimpleText launch. On System 7.5.5 the unmodified program launches normally.

**Failure-series note:** FBB-17 belongs to the FBB sub-series (68K-runtime failures). It was first seen in the PPC Testers sweep of 2026-12-18 ([findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive)) and numbered by the owner on 2026-12-19.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Launching SimpleText 1.3 ends with `Unhandled task exception at 0xC01D3AF8, task 'ttxt', type kStackOverflowException (0x300, data access)` (TLLNub `0x0451` after the first-chance `0x044d`) and alert −2,418. The PC is in `CurrentExecutionLevel`, called by `IsCurrentExecutionSafe` ← `MemoryEntry` ← `_eGetHandleSize` ← `GetMenuHandleFromSpecialMenuList` ← `_eGetMenuHandle` ← Mixed Mode's 68K-to-native switch. Seen on all three builds on 2026-12-18; unchanged on the goldens of 2026-12-21.

**Root cause (`VERIFIED`).**
1. **SimpleText's add-on.** SimpleText 1.3 carries a 68K code resource, `PROC` 150 "SimpleText Color Menu" (32,964 bytes). It patches about a dozen Toolbox traps with `_GetToolTrapAddress` and `_SetToolTrapAddress`. Two patches matter:
   - **`DrawMenuBar` (`$A937`, `PROC`+`0x2A82`):** updates the Color menu, then calls the original.
   - **`ShowWindow` (`$A915`, `PROC`+`0x2AA0`):** calls the original, then calls `_DrawMenuBar` itself.
2. **D11E4's DrawMenuBar.** It shows the menu-bar window with `ShowWindow` every time: `_eDrawMenuBar` → `_eDrawMenu(menuBar)` → `_eShowMenu(menuBar)` → `ShowWindow(the menu-bar window)` (D11E4's menu bar is a window, `MenuWindow.c`).
3. **The loop.** That native `ShowWindow` call reaches the add-on's patch. The patch calls `DrawMenuBar`, which calls `ShowWindow` again. SimpleText's 32 KB stack capture holds this cycle about 80 times before the guard page.
4. **System 7.5.5.** Its DrawMenuBar draws the menu bar and does not call `ShowWindow`, so the same program launches normally there.

**Proof (`VERIFIED`, experiments).**
- On a scratch copy of the program, the add-on's `_DrawMenuBar` call inside its `ShowWindow` patch was replaced with `NOP` (`PROC` 150 `+0x2ABA`, `A937` → `4E71`). SimpleText then launches with no task exception and no messages, and shows its full menu bar (File … Color, Sound, Goodies). Run `20261221_085227`. It does not get further than that: no "untitled" window opens (System 7.5.5 opens one), and the program then ignores ⌘Q and the Apple menu (the driver's check `alive False`). The fix-A run (`20261221_111314`, §4) shows the same. This second fault is being dissected separately (§5).
- On System 7.5.5, the unmodified program launches and opens an untitled window. Run `20261221_085929_X-RL_refppc`.

**Limits and UNKNOWN.**
- **How the native call reaches the patch (`HYPOTHESIS`).** The Windows export `ShowWindow` is the transition vector of `_eShowWindow`, so a 68K patch reaches native callers some other way. The likely way is D11E4's trap-address stubs (the `Patches` library, FBB-14) re-pointing that vector when a program patches the trap. The loop shows that the patch is reached (§2.3).
- **No untitled window (`UNKNOWN`).** In the experiment, SimpleText showed its menu bar but no untitled window, as it does on 7.5.5. The cause is not known.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Disproof |
|---|---|
| The program's stack is too small for it (D11E4 gives 68K programs a fixed task stack) | The 32 KB above the fault hold the same 784-byte cycle about 41 times (§2.2): a recursion, not deep normal use. |
| The ROM-specific patches in SimpleText's `CODE` 66 (`_Read`, trap `$A0FC`, `IAZNotify`) | They are installed only when `ROMBase+8` is one of five old ROM versions (Plus, SE, II, Portable, IIci); none of the cycle's 68K addresses are in `CODE` 66. |
| Recursion through the System's 68K MDEF or MBDF | The cycle's 68K return addresses are all inside SimpleText's own `PROC` 150 (byte-matched, §2.3). |

### 2.2 The cycle on the stack (`VERIFIED`, halt captures)

- **Capture.** Run `20261221_080441_pm7500_fbb_r3` (`ia_b4b3_pm7500.img`, 128 MB) read 32 KB above `r1 = 0x03574020` at the halt. All of it is readable; the guard page is below `0x03574000`.
- **Repeating return addresses.** The stack repeats a 784-byte cycle about 41 times. Each cycle holds the 68K return addresses `ApplZone+0x7989A` and `+0x798BC` (twice each) and the routine entries `+0x79882` and `+0x798A0` (once each).
- **Repeating menu data.** Each cycle also holds pointers to SimpleText's menu records (for example `ApplZone+0xE756` inside MENU 155 "Sort") and the native return `_eDrawMenuBar+0x18`.
- **Fixed offsets.** These offsets from `ApplZone` are the same in three boots whose `ApplZone` differed (`0x03E00000`, `0x03E42000`, `0x03E84000`; runs `fbb_r3`, `fbb_r6`, `fbb_r7`). Two other boots had other bases again (`0x03E42000`, `0x03E87000`; `fbb_r4`, `fbb_r5`), so absolute reads miss and the later reads follow `ApplZone`.

### 2.3 The 68K side: SimpleText's Color Menu add-on (`VERIFIED`)

**Which code it is.**
- Run `20261221_084540_pm7500_fbb_r7` read `ApplZone+0x78000` to `+0x7F000` through a pointer chain on `ApplZone` (`$2AA`).
- `PROC` 150 of `SimpleText 1.3` (MacBinary `2930b091…`) sits there from `ApplZone+0x76E00`. 28,356 bytes overlap the read; 55 differ, which fits relocation at load.
- The resource names are `PROC` 150 "SimpleText Color Menu" and `PROC` 151 "About ST Color Menu", with `MENU` 150 "Color" and `mctb` 150.

**The installer (`PROC`+`0x255A` onward).** Each patch is installed in the same pattern: `move.w #trap,d0; _GetToolTrapAddress; move.l a0,off(a4); lea patch,a0; move.w #trap,d0; _SetToolTrapAddress`. The add-on patches traps `$A9CC`, `$A9DC`, `$A93D`, `$A93E`, `$A83E`, `$A937`, `$A915`, `$A884`, `$A8FD`, `$A9EA` and `$AA52`.

**The two patches in the cycle:**

```
+2A82  48E7 1020   movem.l d3/a2,-(sp)          ; DrawMenuBar patch
+2A86  4EBA ….     jsr     SetUpA4
+2A8C  4EBA 0DE2   jsr     +3870                ; update the Color menu
+2A90  246C 05EE   movea.l 1518(a4),a2          ; original DrawMenuBar
+2A98  4E92        jsr     (a2)
+2A9A …            ; return              <- ApplZone+0x7989A
+2AA0  48E7 1030   movem.l d3/a2-a3,-(sp)       ; ShowWindow patch
+2AA4  266F 0010   movea.l 16(sp),a3            ; the window
+2AAE  246C 05EA   movea.l 1514(a4),a2          ; original ShowWindow
+2AB6  2F0B        move.l  a3,-(sp)
+2AB8  4E92        jsr     (a2)
+2ABA  A937        _DrawMenuBar                 <- the experiment's NOP
+2ABC …            ; return              <- ApplZone+0x798BC
```

The installer stores the original `$A937` at `1518(a4)` with the patch at `+0x2A82`. It stores the original `$A915` at `1514(a4)` with the patch at `+0x2AA0` (`PROC`+`0x2668` and `+0x267C`).

**`_ShowWindow` inside the add-on.** It occurs once, at `+0x105C`, in a dialog routine. Whether the Color-menu update at `+0x3870` can reach it was not traced. The experiment does not depend on it: with `+0x2ABA` removed, nothing in the add-on calls `DrawMenuBar` from `ShowWindow`.

### 2.4 The native side: D11E4's DrawMenuBar shows a window (`VERIFIED`, disassembly)

`System Libraries:MenusBundle` (`521345af…`), member `Menus` at file `+0x1F0`. The extract analysed differs from the golden's member only at FBB-18's eight divider instructions; code section at member `+0x27B0`, TOC at data `+0x4B4`.

| Function | Code offset | What it does |
|---|---|---|
| `_eDrawMenuBar` | `+0xED64` | Calls the transition vector at data `+0x978` (`_eDrawMenu`) with the menu bar |
| `_eDrawMenu` | `+0xE964` | For the menu bar: if `LMGetMBarHeight() == 0`, calls data `+0x970` (`_eHideMenu`), else data `+0x968` (`_eShowMenu`) |
| `_eShowMenu` | `+0xE764` | `ShowWindow(menu-bar window)` through import slot data `+0x1F0` (`Windows:ShowWindow`), then `UpdateMenuBarHeight` and `DrawRootMenuCore(0)` |

`Windows:ShowWindow` is the transition vector of `_eShowWindow` (`System Libraries:Windows`, code `+0x15BF0`).

### 2.5 System 7.5.5 (`VERIFIED`, reference run)

Run `20261221_085929_X-RL_refppc`: the unmodified SimpleText 1.3, installed on a scratch copy of the reference disk, launches. It shows File, Edit, Font, Size, Style, Color, Sound and Goodies, with an empty untitled window in front (`st13_plus10.png`). GraphicConverter 2.0.6 and Speedometer 3.06 launch in the same run (FBB-15, FBB-16).

## 3. Code, Shim, or Patch Changes

**No change is committed or promoted.** The only change is the experiment, one instruction in a copy of the program: `PROC` 150 `+0x2ABA` (MacBinary file `+0xD6F4+0x2ABA`), `A937` → `4E71`. It was written back into a scratch image with `hcopy`; `hfscheck` found 0 problems.

**Fix options for the owner** (a `goldenpatch` op on `Menus`):

| Option | What changes | Effect |
|---|---|---|
| **A. Show the menu-bar window only when it is hidden** | `_eShowMenu` calls `ShowWindow` only when the menu-bar window is not visible. | `DrawMenuBar` behaves as on 7.5.5 (it draws, it does not show a window). The patch sees at most the one real show. |
| **B. Ignore a nested `DrawMenuBar`** | `_eDrawMenuBar` returns at once when called while it is already running. | Ends any such loop after one round; the patch is still called on every draw. |
| **C. Leave it** | Nothing; recorded as an incompatibility of this add-on. | SimpleText 1.3 with the Color Menu add-on keeps crashing. |

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261218_172021_pmg3dt_ia`, `20261218_173958_pm7100_ia` | `pmg3dt`, `pm7100` | `ia_<machine>.img` (12-18 goldens) | 128 MB | `run_ia.py` | task `ttxt`, `kStackOverflowException` at `0xC01D3AF8`, −2,418 | [findings §5](../research/findings/PPC_Testers_2026-12-18.md#5-programs-from-the-internet-archive) | **FAIL** (baseline) |
| `20261221_073938_pm7500_fbb15_17` | `pm7500` | `ia_b4b3_pm7500.img` `ccab15d4…` | 128 MB | `--overrides capture_halts_after` | `… at 0xC01D3AF8, task 'ttxt', type kStackOverflowException` | `screenshots/2026-12-21/20261221_073938_cmp_20261221_073938_pm7500_fbb15_17/cmp_simpletext13_2_plus10s.png` | **FAIL** |
| `20261221_080441_pm7500_fbb_r3` | `pm7500` | same | 128 MB | 32 KB stack read | same; ~41 cycles in 32 KB | `screenshots/2026-12-21/20261221_080441_cmp_20261221_080441_pm7500_fbb_r3/` | **FAIL** (dissection) |
| `20261221_083756_pm7500_fbb_r6`, `20261221_084540_pm7500_fbb_r7` | `pm7500` | same | 128 MB | heap reads relative to `ApplZone` | same offsets; `PROC` 150 found | — | **FAIL** (dissection) |
| `20261221_085227_pm7500_fbb17_exp1` | `pm7500` | experiment `585f365a…` (`PROC` 150 `+0x2ABA` → `NOP`) | 128 MB | capture armed, none needed | no `0x044d`, no `0x0451` for SimpleText; menu bar shown; no window, then no response to ⌘Q or the Apple menu | `screenshots/2026-12-21/20261221_085227_cmp_20261221_085227_pm7500_fbb17_exp1/cmp_simpletext13_2_plus10s.png` | **PASS** for the recursion (experiment only); the program then hangs |
| `20261221_111314_pm7500_fbb1617_fixA` | `pm7500` | `ia_fbb1617_fixA_pm7500.img` (FBB-16 A + FBB-17 A on the batch-3 golden; its `MenusBundle` `57518461…` is byte-identical to the promoted golden's) | 128 MB | `run_ia.py` | no `0x044d`, no `0x0451` for SimpleText; no window (FBB-21) | `screenshots/2026-12-21/20261221_111314_cmp_20261221_111314_pm7500_fbb1617_fixA/` | **PASS** for the recursion (fix) |
| `20261221_120653_X-HCM_copland_pm7500`, `20261221_121021_X-HCM_copland_pmg3dt`, `20261221_121347_X-HCM_copland_pm7100` | all three | batch-4 programs images | 128 MB (`pm7100` 136) | `X-HCM` (HyperCard menus, gate) | harness `PASS` | — | **PASS** (menus regression) |
| `20261221_155536_cst_pm7500_all`, `20261221_155731_cst_pmg3dt_all`, `20261221_155921_cst_pm7100_all` | all three | batch-4 staged `460e1f16…` / `77dc4083…` / `940607f8…` | 128 MB (`pm7100` 136) | `run_cst.py --image` | `VERDICT PASS`, 0 unexpected | — | **PASS** (gate) |
| `20261221_160020`, `20261221_160120`, `20261221_160218` (WS-R) | all three | same | same | `wssrsrc` 124 cases | 94 of 124 pass on each, every case's verdict as batch 3 (F-35 to F-38 known) | — | **PASS** (no new or changed failure) |
| Promotion, 2026-12-21 16:37 | all three | goldens now `pm7500` `460e1f162ef2…`, Gossamer `77dc4083b8f7…`, `pm7100` `940607f8d24b…`; `hfscheck` 0 problems on each; previous goldens kept as `*.pre_b4b4.img` | — | — | — | — | **PROMOTED** |
| `20261221_085929_X-RL_refppc` | 7.5.5 PowerPC reference | scratch copy of `s755_reference_programs_v1.img` | — | scratch driver `X-RL` | no alert; untitled window | `build/compare/runs/20261221_085929_X-RL_refppc/screenshots/st13_plus10.png` | **PASS** (reference) |

## 5. Synchronized Documentation & Next Failure Isolation

- **Records (2026-12-21, promotion).** The ledger row, the failures index, the status page, the chronology (B4 batch 4) and the CHANGELOG are updated.
- **Done.** The owner chose fix A; it was checked with the unmodified SimpleText 1.3 and, for the menus, with HyperCard on all three builds (X-HCM above).
- **Next failure: FBB-21** (numbered by the owner on 2026-12-21). With the recursion gone, SimpleText opens no window and stops responding while the system idles (sampler run `20261221_114005`, 95 % of samples in the idle loop). Two experiment images each turn off one of the add-on's `DrawMenuBar` and `ShowWindow` patches, to tell whether the add-on is involved.
- **FBB-16 (Speedometer 3.06) is a different failure.** Its first-chance halt is in the 68K emulator with `r1 = 0xFFFFFFC0`: the 68K stack pointer had already reached 0. Speedometer patches no traps. It is dissected separately.
