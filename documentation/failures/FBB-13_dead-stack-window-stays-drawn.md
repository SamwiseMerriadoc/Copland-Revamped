# Copland D11E4 Beta B4 "Appalachia" — Blue Box (68K runtime) Failure FBB-13 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB13-REPORT`  
**Date:** 2026-12-20  
**Target Platform:** All three current builds: `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601), `pmg3dt` Beige G3 (Open Firmware 2.0f1, PowerPC 750) and `pm7100` Power Mac 7100/80 (no Open Firmware), 128 MB, under DingusPPC. The defect is in machine-independent code: the Blue Box exception exit in `68kExceptionVectors` (R1) together with the FBB-11 `Windows` patch.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), Blue Box. Evidence images: scratch copies built by `goldenpatch` (`copland_source.img`, deleted after each run; SHA-256 prefixes in §4) carrying the new R1. The goldens were only read.  
**Status:** **FAILURE FBB-13 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-20 (`VERIFIED`)** — when a 68K program died with a window whose record lay on its own stack, the window's pixels stayed on the screen. R1 now calls Windows' exported `RedrawAll` once after hiding the dead program's layer, when it has positively found such a window. The canonical `68kExceptionVectors.pef` is now `aab5f07d…` (was `fef2a8cd…`). Full CST and WS-R passed on the staged images on all three builds and they were promoted on 2026-12-20 at 19:57 (`pm7500` `76b242e7…`, Gossamer `6b13605c…`, `pm7100` `805e84e0…`; §4).  

**Failure-series note:** FBB-13 belongs to the FBB sub-series (68K-runtime failures). The owner numbered it and chose the fix on 2026-12-19 ("repaint the dead window's area"); on 2026-12-20 she chose how: "Our code calls RedrawAll (Recommended)". That means the whole desktop is redrawn, because the dead window's area cannot be read safely (§2.3). It was first noted in [FBB-12 §5](FBB-12_exception-exit-cleanup.md#5-synchronized-documentation--next-failure-isolation) and [FBB-11 §5](FBB-11_macdraw-cancel-stack.md). The design (read-only study, 2026-12-20) is in design notes that are not committed.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, screenshots).** A 68K test program ("WinCrash", 258 bytes) opens a window whose record is on its stack ("Stack window") and one in the heap, then takes a deliberate bus error. The Stop alert appears, and after OK the frame and text of the stack window ("WindowRecord on the program stack.") are still drawn over the Finder window and the desktop; the program's heap window is gone. Seen on all three builds: `20261219_142803_X-1CW_copland_pm7500` (first crash), `20261219_141615_X-2CW_copland_pm7500`, `20261219_143239_X-2CW_copland_pmg3dt` and `20261219_143801_X-2CW_copland_pm7100` (second crash). The System 7.5.5 PPC reference shows nothing left (`20261219_144322_X-1CW_refppc`). The window is only a picture: nothing else is damaged (no extra task halts).

**Root cause (`VERIFIED` by disassembly; the runtime state `STRONGLY SUPPORTED`).**
1. The exception exit (FBB-12) hides the dead program's layer with Windows' `HideLayer` (FBB-6). `ShowHideLayer(layer, false)` repaints only the layer's aggregate region (layer+0x20), recomputing it with `CalculateLayerAggregate` when layer+0x24 is 0.
2. The FBB-11 patch of `CalculateLayerAggregate` (and of the hide loop) skips any window whose port lies in the dead program's stack range, because walking such a record is unsafe. So the stack window's area is not in the aggregate, nothing is painted over it, and its pixels stay. The heap window is in the aggregate and disappears.
3. The window's bounds cannot be recovered: `WindowData` holds no rectangle, and the port record that does is the released memory. So an exact repaint is impossible.

**Fix (`VERIFIED` on scratch images).** After `HideLayer`, `RepaintDeadStackWindows` (in R1) walks the layer's `WindowData` chain, comparing each window's port value (never dereferenced) with the dead range. If one is found, and Windows has the exact layout this was written against, it calls `RedrawAll` once. Apple's `Windows` bytes are unchanged. With it, the stale frame is gone on all three builds.

**Limits and UNKNOWN.**
- **The whole desktop is redrawn** (`VERIFIED` by design): every visible window's frame is redrawn once and other programs get update events; a brief flicker is possible, and only when a dead stack window is found. Not measured.
- **A program whose window records were popped from the stack in another way** (MacDraw's dialog, FBB-11) was not run with this fix (`UNKNOWN`).
- **A layer with a validated chain (layer+0x33 ≠ 0) is not examined** and gets no repaint (`STRONGLY SUPPORTED`, by the guard; no run).
- **The release R1 used in the runs vs. the canonical file (`VERIFIED`, 2026-12-20):** `68kExceptionVectors` read back from the three release-run images (`pm7500`, `gossamer`, `pm7100` `_new.img`) has SHA-256 `aab5f07d…` in each, the same file that is now canonical (23,712 B). The release runs therefore tested exactly the promoted bytes.
- **One run was invalid** (§4): `20261220_121855_X-2CW_copland_pm7100`.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"FBB-12's cleanup causes it."** Not as such: on the pre-FBB-12 image the second crash (`20261219_142239_X-2CW_copland_pm7500`, no cleanup ran) took no fault and the window was gone, because `TERM_Windows` walked the unmarked record. FBB-11/FBB-12 made the walk safe by skipping the dead window, which is what leaves the pixels (`STRONGLY SUPPORTED`: this is a hint about one program's stack layout, not a guarantee, so it could not be used as a design).
- **"The window's bounds can be read and repainted exactly."** `DISPROVEN` for design purposes (§2.3): no second copy of the structure region exists outside the port, and at the ExitToShell hook the record already holds native frames (FBB-11 §2.4); for the exception exit no trace existed.
- **"Invalidate only."** Rejected: no `Inval` call reaches the desktop or the layers behind without a window, and update events for the desktop do not exist.
- **"`PaintBehind` with a nil window."** Not usable: a nil window goes to a different routine.

### 2.2 Why the Pixels Stay (`VERIFIED`, disassembly of `Windows`)

Fragment `Windows` (before FBB-11 `8770c5ad…`, FBB-11 patched `5fd56669…`, 185,984 B; all offsets below identical in both; the fix leaves the `5fd56669…` fork unchanged). Code offsets are section-relative.
- `CalculateLayerAggregate` (+0x3134…+0x3220, patched site +0x31B4) builds the aggregate as the union of each window's structure region (`port+0x72`, read only when `port+0x6E` is set). `ShowHideLayer` (+0x35F0) after its hide loop (+0x36AC patched) takes `work = GetWorkRgn()`, recomputes the aggregate if layer+0x24 is 0, copies layer+0x20, subtracts the layers above and, if non-empty, calls `PaintFromLayerToDesktop(layer->next, work, 1)`.
- layer+0x24 is cleared by `_eShowHide`, `_eMoveWindow`, `SizeWindowCommon`, `_eZoomWindow`, `_eChangeWindowDefinition`, `MoveWindowToLayer` and `ReconnectAllWindowsInContext`, and set only by `CalculateLayerAggregate` (+0x320C) and `_eNewLayerRef` (+0x211C). A program that just showed its windows reaches the hide with the flag 0, so the aggregate is recomputed and the patched site drops the stack window. The heap window stays in the aggregate and disappears, as seen.
- `HideApplicationLayer` (R1) calls `HideLayer` once per process (FBB-12 guards); `MarkReleasedStackForWindows` stores the dead range `[low, high)` in a `Windows` data slot (TOC + `0x8E90`) first.

### 2.3 The Record Is Not Readable (`VERIFIED` for the structure; the exception-exit state `UNKNOWN`)

`WindowData` (+0 ref, +8 port, +0xC next, +0x14 owner, +0x18 layer, +0x28 flags, +0x2C a saved visRgn handle, +0x34 class) holds no bounds. The layer aggregate is the only cached union and is the value that excludes the window. `WindowData` itself is Windows' own heap object and outlives the program until `TERM_Windows`, and the walks in `PaintWindowRange*` read only `WindowData` fields and layer+0x25 before touching a port. So the port can be compared as a number but must not be dereferenced; the area to repaint has to be a superset, triggered only on a positive detection.

### 2.4 What `RedrawAll` Does and Why It Is Safe Here (`VERIFIED`, decompile)

`Windows` exports `RedrawAll` (`_eRedrawAll`, +0xF180) and `RedrawRegion` (+0xF1D8), with transition vectors in the same TOC as `HideLayer` (TV word 1 `0x644`). `RedrawAll` is `PaintFromLayerToDesktop(gFirstLayer, gDesktopRgn, 1)` and reads no argument. `PaintWindowRangeInContext` (+0xE254) tests layer+0x25 for every layer and skips a hidden layer before it looks at any window, so the dead port is never touched; the layers of other programs are painted through the same hand-off that `ShowHideLayer` already uses at that moment. The desktop left over gets `DrawVacantScreen`.

### 2.5 The Trace Run (`VERIFIED`)

A scratch build with `-DFBB13_TRACE` (never committed) printed through the nub. In `20261220_120532_cmp_20261220_120532_X-1CW_copland_pm7500` (events in `result.json`, harness verdict `PASS`, 45 events):
- t = 112.53 s: `FBB13 dead window 381ec40 port 35c88c8 range 35b9000..35c9000` — the port lies inside the 0x10000-byte dead stack range;
- t = 112.56 s: `FBB13 layout guards 1`;
- t = 112.60 s: `FBB13 RedrawAll returned`.
Each line appears twice in `events` (the harness records a pair of `0x0451` events per message; the same pair pattern is in every run). The line "layout guards" is printed once per exit, so the exit ran once.

## 3. Code, Shim, or Patch Changes

**One source change in R1; zero binary patches (Apple's `Windows` bytes untouched); no new `goldenpatch` op.** Owner decision 2026-12-20: our code calls `RedrawAll`.

- **`source/copland/system/blue_box_68k_exception_vectors.c`** (about 110 lines added):
  - `kWinRedrawAll` added to the Windows routine table (line 1450; `kWinRoutineCount` 3 → 4; `kWinRequiredCount` keeps `HideLayer`'s cache from depending on it): a missing `RedrawAll` export does not disable the cached lookups.
  - `DeadStackRange` (line 1722) returns the range stored by `MarkReleasedStackForWindows`, or 0 unless `HideLayer`'s TV word at `TV[0]+0x1C0` is a branch (the FBB-11 `Windows`) and the range is non-empty.
  - `RepaintDeadStackWindows(layer)` (line 1738), called at the end of `HideApplicationLayer` (line 1610) inside the FBB-12 once-per-process guards, on both the ExitToShell hook and the exception exit:
    - returns if there is no dead range, or if `layer+0x33 != 0` (validated chain: not conclusive);
    - walks `w = *(layer+0)` then `*(w+0xC)`, at most 64 steps (`kMaxDeadWindowWalk`); each `w` must be 4-aligned, `≥ 0x10000` and have `*(w+0x18) == layer`, else the walk stops quietly; it records `found` if `*(w+8)` (the port, a value) lies in `[low, high)`;
    - if found, calls `RedrawAll` only if `RedrawAll`'s TV has the same TOC as `HideLayer`'s, its code is exactly `0xBC94` bytes after `HideLayer`'s (`RedrawAll` `+0xF180` minus `HideLayer` `+0x34EC`) and its first two words are `7C0802A6` (`mflr r0`) and `90010008` (`stw r0,8(r1)`). Any other `Windows`: nothing happens, silently.
  - A nested exception in the repaint leaves through `ExitTask`, because the FBB-12 set entries are forgotten only after the cleanup (order unchanged).
- **Canonical PEF:** `config/pef/canonical/68kExceptionVectors.pef`, 23,712 B (was 23,072 B), SHA-256 `aab5f07d9c5c6f6f7274fba28642718b8690c16f5191b1b36def674558a89dc8` (was `fef2a8cd0c0059cea32e9f0404d0e29fddc4ba9132fe3347ef7248f854cc81ac`); README row updated (`config/pef/canonical/README.md`).
- **Pins moved with it:** `CANONICAL_68K_VECTORS_SHA256` in `tools/host/goldenpatch/goldenpatch.c` and `tools/image-analysis/b2s_golden_patcher.py`; the golden pin and its history comment in `tests/unit/test_goldenpatch_partial_cleanup.c` (59 ops, final `pm7500` hash `90d2c54b…` there at the time; the promoted batch-2 golden is `76b242e7…`, 58 ops, after the owner deferred `system_menus_add`). `pm7100` is rebuilt from the staged `pm7500` (Rule 7).
- **Cost:** when it fires, every visible window is redrawn once. Rejected alternatives: `RedrawRegion` with the dead rectangle (bounds unreadable); a larger `CalculateLayerAggregate` patch giving a dead window a conservative rectangle (changes the FBB-11 op, a new `Windows` hash and a wider blast radius); a bounded range `[low, native SP)` (needs a trace; `HYPOTHESIS`).

## 4. Verification Matrix

Screenshots of the compare runs are in `build/compare/runs/<run>/screenshots/` (not committed); the stress-environment copies are under `screenshots/2026-12-20/…`. The harness verdict (`PASS`) checks completion, boot, screenshots present, the Stop-alert template and task halts; it does **not** check the pixels, so the screenshots were read by eye.

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261219_142803_X-1CW_copland_pm7500` | `pm7500` | scratch golden copy `cabae2ed…` | 128 MB | X-1CW, `two_crash.py` driver | task halts `0x044d` only; harness `PASS` | `one_crash_w1_alert.png`, `one_crash_w1_after_ok.png`: "Stack window" frame and text still drawn over the Finder window | **FAIL (baseline)** |
| `20261219_141615_X-2CW_copland_pm7500` | `pm7500` | `a53dcd03…` | 128 MB | X-2CW | harness `PASS` | `two_crash_c2_after_ok.png`: stale frame | **FAIL (baseline)** |
| `20261219_143239_X-2CW_copland_pmg3dt` | `pmg3dt` | `4d2ea640…` | 128 MB | X-2CW | harness `PASS` | `two_crash_c2_after_ok.png`: stale frame | **FAIL (baseline)** |
| `20261219_143801_X-2CW_copland_pm7100` | `pm7100` | `d39406b0…` | 128 MB | X-2CW | harness `PASS` | `two_crash_c2_after_ok.png`: stale frame | **FAIL (baseline)** |
| `20261219_144322_X-1CW_refppc` | System 7.5.5 PPC reference | — | 128 MB | X-1CW | harness `PASS` | `one_crash_w1_after_ok.png`: nothing left | **REFERENCE** |
| `20261219_142239_X-2CW_copland_pm7500` | `pm7500` | pre-FBB-12 image | 128 MB | X-2CW | no cleanup ran; no fault | windows already gone | **REFERENCE** |
| `20261220_120532_X-1CW_copland_pm7500` | `pm7500` | trace build `544a51d3…` | 128 MB | X-1CW | `FBB13 dead window 381ec40 port 35c88c8 range 35b9000..35c9000`, `FBB13 layout guards 1`, `FBB13 RedrawAll returned`; 45 events; harness `PASS` | `one_crash_w1_after_ok.png`: Finder window and desktop clean | **PASS** |
| `20261220_120932_X-1CW_copland_pm7500` | `pm7500` | release build `7e7006fe…` | 128 MB | X-1CW | 36 events, no `FBB13` lines; harness `PASS` | `one_crash_w1_alert.png`: the alert over a redrawn Finder window; `one_crash_w1_after_ok.png`: clean, same as the reference | **PASS** |
| `20261220_121332_X-2CW_copland_pmg3dt` | `pmg3dt` | release build `c5e81ef3…` | 128 MB | X-2CW | 51 events; harness `PASS` | `two_crash_c2_after_ok.png`, `two_crash_c3_after_ok.png`: clean (WinCrash, then BusErrProbe) | **PASS** |
| `20261220_121855_X-2CW_copland_pm7100` | `pm7100` | release build `6b38823e…` | 128 MB | X-2CW | harness `PASS`, but **invalid** (below) | `two_crash_c3_alert.png`: the Finder, no alert | **INVALID (not counted)** |
| `20261220_122656_X-2CW_copland_pm7100` | `pm7100` | release build `b63436d7…` | 128 MB | X-2CW | 57 events; harness `PASS` | `two_crash_c2_after_ok.png`: clean; `two_crash_c3_alert.png` and `two_crash_c3_after_ok.png`: the third program's alert and a clean Finder window | **PASS** |
| `20261220_194658_cst_pm7500_all` | `pm7500` | staged `76b242e7…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194658_cst_pm7500_all/` | **PASS** |
| `20261220_194849_cst_pmg3dt_all` | `pmg3dt` | staged `6b13605c…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194849_cst_pmg3dt_all/` | **PASS** |
| `20261220_195040_cst_pm7100_all` | `pm7100` | staged `805e84e0…` | 136 MB (128 + 8) | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-03–15 PASS (CST-01/02 N/A: no Open Firmware); `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_195040_cst_pm7100_all/` | **PASS** |
| `20261220_195221_cst_pm7500_only_1_2_3` | `pm7500` | staged `76b242e7…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_195519`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195221_cst_pm7500_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195324_cst_pmg3dt_only_1_2_3` | `pmg3dt` | staged `6b13605c…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_102340`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195324_cst_pmg3dt_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195423_cst_pm7100_only_1_2_3` | `pm7100` | staged `805e84e0…` plus the WS-R cases | 136 MB (128 + 8) | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_101600`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195423_cst_pm7100_only_1_2_3/` | **PASS (known-failure rule)** |
| Promotion, 2026-12-20 19:57 | all three | goldens now `pm7500` `76b242e75fc9…`, Gossamer `6b13605cda1a…`, `pm7100` `805e84e09ba5…`; the previous goldens kept as `*.pre_b4b2.img` | — | owner's standing approval (promote after the gate) | `sha256sum` of each golden equals the staged image | — | **PROMOTED** |

- **Invalid run, recorded honestly.** During the third launch of `20261220_121855_X-2CW_copland_pm7100` (about 12:22:50–12:23:20) the lead opened a GUI window on the same Xvfb display (`:46`). The third program never opened, and `two_crash_c3_alert.png` shows the Finder with no Stop alert. The harness still said `PASS`, which shows the verdict does not detect it. The run was repeated cleanly as `20261220_122656_X-2CW_copland_pm7100`; only that run counts.
- **Stale-frame check by eye (`VERIFIED`):** the three 12-19 baselines show the stack window's frame and text after OK on all three machines; the 12-20 runs show none on `pm7500` (X-1CW, trace and release), `pmg3dt` and `pm7100` (X-2CW). X-2CW on `pm7500` with the fix was not run.
- **Not run (`UNKNOWN`):** MacDraw's dialog (FBB-11) with this fix, a second dead stack window in one program, the ExitToShell path with a stack window.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced at promotion (2026-12-20):** [ledger](LEDGER.md) row FBB-13 (cleared, promoted); [current status](../progress/current-status.md); [chronology](../history/chronology.md) stage 48; the December development log; the golden pins. `CHANGELOG.md` and the [documentation index](../README.md) (Failures table) too. The R1 README row and the code pins are listed in §3.
- **The `pm7100` golden** is the 7100 builder's output from the staged `pm7500` image (Rule 7), promoted with it.
- **Suggested test:** keep X-1CW / X-2CW and add a pixel check of the area behind the alert, since the harness verdict does not see it.
- **Next failure:** none isolated from FBB-13.
