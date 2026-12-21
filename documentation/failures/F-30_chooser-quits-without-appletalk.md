# Copland D11E4 Beta B4 "Appalachia" — Power Mac 7500 and Beige G3 Failure F-30 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F30-REPORT`  
**Date:** 2026-12-20  
**Target Platform:** `pm7500` Power Mac 7500 (Open Firmware 1.0.5, PowerPC 601) and `pmg3dt` Beige G3 (Open Firmware 2.0f1, PowerPC 750), 128 MB, under DingusPPC. `pm7100` (no Open Firmware) is not affected and was run as a regression check. The defect is in one D11E4 program (`Apple Menu Items:Chooser`), byte-identical on all three goldens.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Evidence images: scratch images built by `goldenpatch` with the new op, `build/f30/img/pm7500_p1p2.img` (`c7ab1b36…`), `pmg3dt_p1p2.img` (`e14dcb6a…`) and `pm7100_p1p2.img` (`03393a8f…`). The goldens at the time were `pm7500` `86635e03…`, Gossamer `1b058230…`, `pm7100` `20ca8604…`; they were only read.  
**Status:** **FAILURE F-30 DISSECTED, FIXED AND CLEARED; PROMOTED 2026-12-20 (`VERIFIED`)** — the Chooser quit silently at start because Open Transport could not open AppleTalk. Two 4-byte edits in the Chooser (goldenpatch op `chooser_no_appletalk`) let it run with an empty zone list and an empty entity list. It opens with 5 GX printers and closes on all three builds. Full CST and WS-R passed on the staged images on all three builds and they were promoted on 2026-12-20 at 19:57 (`pm7500` `76b242e7…`, Gossamer `6b13605c…`, `pm7100` `805e84e0…`; §4).  

**Failure-series note:** the dissection was first recorded unnumbered in [Chooser Quits Without AppleTalk](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md). The owner numbered it F-30 and chose the fix (option A, "let the Chooser run without AppleTalk") on 2026-12-19. The patch design (read-only study, 2026-12-20) is in design notes that are not committed.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Choosing Apple menu ▸ Chooser on `pm7500` or `pmg3dt` starts the program, which ends within about a second: no window, no menu bar, no alert. The application menu then lists only SystemProcess and Finder (run `20261219_135115_chooser_appmenu_pm7500`). The only nub message is `0x0451` `NB TeardownATConfig - gConfigor is not NULL`, sent while the process is torn down (run `20261219_134229_chooser_golden_pm7500`, t = 82.45 s). On `pm7100` the Chooser opens (run `20261219_134548_chooser_golden_pm7100`).

**Root cause (`VERIFIED`, disassembly and trapped runs).**
1. `ChooserApp::Initialize` runs `SetupZoneScanner` and returns 0 on its failure; `ChooserApp::Run` ends silently on 0.
2. `SetupZoneScanner` needs `OTAsyncOpenAppleTalkServices` on AppleTalk's default path. On `pm7500` and `pmg3dt` it returns **−3201** (`kOTNotFoundErr`): run `20261219_140657_chooser_trapscan_pm7500` stopped at the failure-only instruction with r3 = r29 = `0xFFFFF37F`.
3. Why AppleTalk will not open there is a separate, unsolved matter (§2.4): the 7500's MACE Ethernet has no frame path in DingusPPC, the G3 image has no BMac driver, and LocalTalk on the printer port does not come up. On `pm7100` AppleTalk opens over the MACE behind AMIC, so the same code path succeeds.

The end-user debugger patch is not the cause (`VERIFIED`): a fresh copy of the `pm7500` golden fails the same way with the debugger library's traps live.

**Fix (`VERIFIED` on scratch images).** Two same-size edits in the Chooser's code fragment (§3): P1 keeps the zone list when the scan cannot start, P2 swallows a failed Name Binding mapper open. With both, the Chooser opens on `pm7500` and `pmg3dt` with five GX printers listed (CustomWriter GX, ImageWriter GX, ImageWriterLQ GX, LaserWriter GX, PDDMaker GX), an empty zone area and an empty right-hand list, and closes with Cmd-W. The only nub event is the same `0x0451` teardown message. On `pm7100` the window looks the same as before the fix.

**Limits and UNKNOWN.**
- **AppleTalk-only printing still fails** (`STRONGLY SUPPORTED`): the printers listed are GX desktop and PDF printers; a printer that needs AppleTalk cannot be reached. No printer icon was clicked in these runs (`UNKNOWN`).
- **The end-user (no-debugger) close path was not separately tested: `UNKNOWN`.** All three runs used a host that acknowledges every nub message. Before the fix the 12-19 menu sweep had recorded an `AbstractApplication.cp:1219` assert and, with no debugger host, a machine freeze in `LLNubDriver_WaitForByte` when closing the Chooser on `pm7100`; after this fix users on `pm7500` and `pmg3dt` reach that close path too. If it freezes it is a new failure, not part of F-30.
- Whether P2 is needed is `UNKNOWN` (probe A, §2.5, has no recorded run): it is shipped as inert insurance.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The end-user debugger patch breaks the Chooser."** `DISPROVEN`: a fresh golden copy fails identically with the traps live and a host that answers them (`20261219_134229_chooser_golden_pm7500`).
- **"AppleTalk Setup has to be opened first."** `DISPROVEN`: with it opened first the Chooser still does not start (`20261219_135338_chooser_atfirst2_pm7500`; AppleTalk Setup's Connect Via pop-up holds only "Printer Port", `20261219_135846_chooser_atswitch_pm7500`).
- **"The binary differs on the machine where it works."** `DISPROVEN`: the Chooser's SHA-256 is the same on all three goldens, and no existing `goldenpatch` op touches it.
- **"Ignoring the failure in `Initialize` is enough."** `DISPROVEN` by reading `Run`: after `Initialize`, `Run` polls `OTGetZonesCount` in a tight loop until `done`; with a NULL list that call returns done = 0, count = 0, −3153 for ever, so a bare skip would hang the Chooser instead of quitting.
- **"The 12-15 menu-sweep Chooser opening on `pm7500`."** Not reproduced on fresh copies, with or without AppleTalk Setup first; why that persistent play disk differed is `UNKNOWN`.

### 2.2 The Path in the Chooser (`VERIFIED`, disassembly)

Binary: `:Mac OS Folder:Apple Menu Items:Chooser`, PowerPC CFM, data fork 100,707 B, SHA-256 `a957b03260a28ac1…dce8b`, identical on all goldens. Code section 0 is at file offset `0x14D0` (Ghidra maps it at `0x10000000`); offsets below are code-section offsets.
- `ChooserApp::Run` (`0x1D74`) calls `Initialize` and returns at once if it fails.
- `Initialize` (`0x1E7C`) runs `SetupMenus`, `SetupWindow`, `SetupIconList`, **`SetupZoneScanner`**, `SetupEntityList`, `OTCreateNBPEntitiesEnumerator`, `SetupButtons`, `SetupDDPEventsNotifier`; any failure jumps to `0x2070`, which returns 0. Only two steps depend on AppleTalk.
- **Step 1.** `SetupZoneScanner` (`0x27B0`, called at `0x1F6C`, tested at `0x1F74/0x1F78 bne 0x2070`) → `OTCreateZonesEnumerator` (`0xAABC`, linked into the Chooser) → `TZoneList::ScanForZones` (`0x9FE0`) → import `OTAsyncOpenAppleTalkServices(config −3, …)`. On failure `ScanForZones` stores the error at list+0x58 and returns false; `OTCreateZonesEnumerator` then deletes the list (`0xAB9C`), leaves `*out` NULL and returns −3201; `SetupZoneScanner` maps it to −3.
- **Step 2.** `OTCreateNBPEntitiesEnumerator` (`0xAEA8`, called at `0x1FDC`, tested `0x1FEC…0x1FF8`) → `AppleTalkLookup::Init` (`0x228`) → `OpenMapper` (`0xFA4`: `OTCreateConfiguration("nbp")` + `OTOpenMapper`). Its outcome with AppleTalk down was not reached before the fix (`UNKNOWN`).
- The Chooser has no "AppleTalk Active/Inactive" radio buttons and no LAP Manager call: its 239 imports hold only Open Transport (`OTATalkClientLib`, `OTClientLib`, `OTATalkSharedLib`) (`VERIFIED`).

### 2.3 What Runs After a Successful `Initialize` With an Empty Zone List (`VERIFIED`, static reading, then run)

- `OTGetZonesCount` (`0xAC04`) on a finished list returns done = 1, count = list+0xC = 0, so `Run`'s poll ends at once. `TZoneList::IsDone` (`0xA088`) treats a list with an error stored at +0x58 as done.
- `FillZoneList` (`0x5670`) with count 0 is a normal path: the zone list object is never built and the window is laid out without it; `GetCurrentZone` returns the Pascal name `"*"`.
- `StartLookup` (`0x502C`) with a NULL mapper returns −3211 and the Chooser ignores the status; an `AppleTalkLookup` object with a NULL mapper is tolerated end to end (empty entity list).
- `OTDestroyZonesEnumerator` and `TZoneList::Reset` (`0xA2F0`) are safe on a list that failed to open (+0x50 and +0x54 are 0).

### 2.4 Why AppleTalk Has No Working Port Here (`VERIFIED` in part)

- **`pm7500` (`VERIFIED` that no Ethernet port is offered; cause `UNKNOWN`):** the image carries Apple's Grand Central/MACE driver and DingusPPC's MACE model has no frame path; AppleTalk Setup offers only "Printer Port". The boot log shows `MACE: unsupported transceiver interface 0x6 in PLSCC` (`HYPOTHESIS` that this is the cause).
- **`pmg3dt`:** the image has no driver for the G3's BMac Ethernet; only "Printer Port" is offered (`20261219_140935_chooser_atswitch_pmg3dt`).
- **Printer Port (LocalTalk):** AppleTalk does not come up on it in DingusPPC; the emulator's printer port has no back end. Why the open fails is `UNKNOWN`.
- **`pm7100`:** AppleTalk opens over the MACE behind AMIC, with no network attached (emulator log at the Chooser's launch).
- **Real hardware (`HYPOTHESIS`, no real machine tested):** a 7500 has working Ethernet and LocalTalk, so this is probably emulator-only there.
This part stays open (Option B in the findings, the networking work of the Golden Master leg).

### 2.5 The Trap Probes (`VERIFIED`)

Scratch copies with one failure-only instruction replaced by a trap showed where the quit happens (git-ignored runner `chooser_trace.py`, which continues every nub message and records the registers):
- `20261219_140328_chooser_trapinit_pm7500`: trap at `0x2070` (the join of `Initialize`'s failures), LR `0x1F70` (the return from `SetupZoneScanner`), r3 = −3.
- `20261219_140657_chooser_trapscan_pm7500`: trap at `0xA030` in `ScanForZones`, r3 = r29 = `0xFFFFF37F` = −3201.
The design also defined probe A (P1 plus a trap at `0x2070`) to show whether step 2 fails without P2; its binaries were built, but no run of it is in the evidence kept (`UNKNOWN`: whether `OTOpenMapper` fails, blocks or succeeds there).

## 3. Code, Shim, or Patch Changes

**Two binary edits in one Apple program, in the image builder; no change to our C99 OS modules.**

- **New `goldenpatch` op `chooser_no_appletalk`** (`tools/host/goldenpatch/stage4b.c`, the comment and table above `chooser_ps`, op table entry `chooser_no_appletalk`; ordered after `fontobjects_fond_style_check` and before `aedatamodel_desc_check`). It uses the same `install_site_patches` helper as the other in-place ops:
  - refuses any Chooser data fork whose SHA-256 is not the D11E4 original `a957b03260a28ac1b003b75a0e5a99b86c5e01273115f5f66b0b3aea98dbce8b` ("Chooser is not the known D11E4 original; refusing the F-30 patch");
  - dies with "unexpected Chooser bytes at code+0x…" if a site does not hold the expected bytes;
  - keeps the fork size and the catalog, and finds the file by its path, so moved-file builds work like the other ops.
- **P1, `OTCreateZonesEnumerator`, code+0xAB90 (file offset `0xC060`):** `41 82 00 0C` (`beq 0x1000AB9C`, scan failed → delete the list) becomes `60 00 00 00` (`nop`). The enumerator is then returned as a finished, empty list with −3201 stored in it, instead of NULL. A working AppleTalk never takes the branch, so behavior there is unchanged, and a refresh retries the open.
- **P2, `AppleTalkLookup::Init`, code+0x2E0 (file offset `0x17B0`):** `7C 7F 1B 78` (`or r31,r3,r3`, r31 = the `OpenMapper` status) becomes `3B E0 00 00` (`li r31,0`). A failed mapper open then leaves an empty entity list instead of failing `Initialize`. The index-list and replies-list failures are still propagated. When `OTOpenMapper` succeeds r3 is already 0, so P2 is inert there.
- **Fragment hashes (scratch computation, design notes):** original `a957b032…dce8b`; P1 only `9e268bfc…`; P2 only `9d245f7f…`; **P1 + P2 `c38c198ce4dd2ec66bbaf1d8af3e0647c57ef3696543ebafa69321105ff821d2`**.
- **Rejected shape:** patching `Initialize` (`0x1F78 bne → nop`) alone hangs `Run` (§2.1); patching `Run`, `EventLoop` and `StartZoneScan` too needs 4+ sites and a code-growth stub.
- **DEVIATION from D11E4:** the Chooser runs without AppleTalk. The Chooser shows no alert that AppleTalk is off; the zone area is simply absent.
- **Unit tests (asset-free, `make check`):** `unit_goldenpatch_rsrc_chooser_wrong_hash` (refuses a fork with another hash), `unit_goldenpatch_rsrc_chooser_wrong_bytes` (dies on "unexpected Chooser bytes at code+0x2e0") and `unit_goldenpatch_rsrc_chooser_patch_ok` (both sites edited, every other byte unchanged), all in `tests/unit/test_goldenpatch_rsrc_guard.c`.
- **Not done in this change:** the end-user Golden Patcher port of the op, and the golden pins (counts of ops) which move at promotion.

## 4. Verification Matrix

All runs: `chooser_trace.py` (a git-ignored scratch runner on the stress environment): boot, host acknowledges and continues every nub message, pick Apple menu ▸ Chooser, 40 s with a screenshot every 5 s, Cmd-W. Screenshots are under `screenshots/<date>/<run>/`.

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261219_134229_chooser_golden_pm7500` | `pm7500` | golden copy | 128 MB | host continues every message | no Chooser window in 40 s; one message at the pick (t = 82.45 s): `0x0451` `NB TeardownATConfig - gConfigor is not NULL` | `screenshots/2026-12-19/20261219_134229_chooser_golden_pm7500/` | **FAIL (baseline)** |
| `20261219_140935_chooser_atswitch_pmg3dt` | `pmg3dt` | golden copy | 128 MB | the same | pop-up holds only "Printer Port"; no Chooser process; the same message at the pick | `screenshots/2026-12-19/20261219_140935_chooser_atswitch_pmg3dt/` | **FAIL (baseline)** |
| `20261219_134548_chooser_golden_pm7100` | `pm7100` | golden copy | 128 MB | the same | the Chooser opens; same message at Cmd-W (t = 121.66 s) | `screenshots/2026-12-19/20261219_134548_chooser_golden_pm7100/ct_after_20s.png` | **REFERENCE (opens)** |
| `20261219_140657_chooser_trapscan_pm7500` | `pm7500` | scratch copy, trap at code+0xA030 | 128 MB | the same | trap at `0xA030`, r3 = r29 = `0xFFFFF37F` (−3201) | — | **ROOT CAUSE** |
| `20261220_115725_chooser_f30_p1p2_pm7500` | `pm7500` | `pm7500_p1p2.img` `c7ab1b36…` (Chooser `c38c198c…`) | 128 MB | the same | 3 events: `0x03e8`, `0x0451` `NB TeardownATConfig - gConfigor is not NULL` at t = 121.76 s (the Cmd-W), `0x0000`; nothing before the pick | `screenshots/2026-12-20/20261220_115725_chooser_f30_p1p2_pm7500/ct_after_20s.png` (Chooser, 5 GX printers) and `ct_after_cmdw.png` (desktop) | **PASS** |
| `20261220_115942_chooser_f30_p1p2_pmg3dt` | `pmg3dt` | `pmg3dt_p1p2.img` `e14dcb6a…` | 128 MB | the same | the same three events, message at t = 122.3 s | `screenshots/2026-12-20/20261220_115942_chooser_f30_p1p2_pmg3dt/ct_after_20s.png`, `ct_after_cmdw.png` | **PASS** |
| `20261220_120156_chooser_f30_p1p2_pm7100` | `pm7100` | `pm7100_p1p2.img` `03393a8f…` | 128 MB | the same | the same three events, message at t = 122.32 s | `screenshots/2026-12-20/20261220_120156_chooser_f30_p1p2_pm7100/ct_after_20s.png`: looks the same as the 12-19 reference | **PASS (regression)** |
| Unit tests `unit_goldenpatch_rsrc_chooser_{wrong_hash,wrong_bytes,patch_ok}` | host | synthetic fork | — | `make check` | refuse / die / patch bytes as specified | — | **PASS** |
| `20261220_194658_cst_pm7500_all` | `pm7500` | staged `76b242e7…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194658_cst_pm7500_all/` | **PASS** |
| `20261220_194849_cst_pmg3dt_all` | `pmg3dt` | staged `6b13605c…` | 128 MB | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-01–15 PASS; `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_194849_cst_pmg3dt_all/` | **PASS** |
| `20261220_195040_cst_pm7100_all` | `pm7100` | staged `805e84e0…` | 136 MB (128 + 8) | `run_cst.py --image`; task exceptions answered with Propagate | `VERDICT PASS`, CST-03–15 PASS (CST-01/02 N/A: no Open Firmware); `SUITE END` seen; the same three known nub messages and 72 answered task exceptions as golden run `20261219_231506` | `screenshots/2026-12-20/20261220_195040_cst_pm7100_all/` | **PASS** |
| `20261220_195221_cst_pm7500_only_1_2_3` | `pm7500` | staged `76b242e7…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_195519`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195221_cst_pm7500_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195324_cst_pmg3dt_only_1_2_3` | `pmg3dt` | staged `6b13605c…` plus the WS-R cases | 128 MB | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_102340`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195324_cst_pmg3dt_only_1_2_3/` | **PASS (known-failure rule)** |
| `20261220_195423_cst_pm7100_only_1_2_3` | `pm7100` | staged `805e84e0…` plus the WS-R cases | 136 MB (128 + 8) | `run_wsr.sh` with `WSR_IMAGE`; `--exclude lang-c-passff --exclude cmp8-random --timeout 300` | 94 of 124 case files pass and every case ends as on the golden run `20261220_101600`; the only differences are the fault PC or address inside F-36's `HOpenResFile` faults, which also differ between golden runs | `screenshots/2026-12-20/20261220_195423_cst_pm7100_only_1_2_3/` | **PASS (known-failure rule)** |
| Promotion, 2026-12-20 19:57 | all three | goldens now `pm7500` `76b242e75fc9…`, Gossamer `6b13605cda1a…`, `pm7100` `805e84e09ba5…`; the previous goldens kept as `*.pre_b4b2.img` | — | owner's standing approval (promote after the gate) | `sha256sum` of each golden equals the staged image | — | **PROMOTED** |

- **Verdict note (`VERIFIED`):** the runner labels each run `DEBUG_ASSERT_HALT` because any `0x0451` counts as a halt (Rule 14: `0x0451` is a PrintfMsg/assert message, not a task exception). Here it is the single teardown message at close. No `0x044d` event occurred in any of the three runs.
- **Before and after on `pm7100`:** the Chooser window looks the same (five GX printers, empty right list); the 7100 has no zone list in either screenshot, so this run shows no change in layout, not that the zone list is unchanged when AppleTalk is up.
- **Not run:** clicking a printer icon, three open/close repeats per machine, the end-user build (`--no-debugger-traps`, no host) — all `UNKNOWN`.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced at promotion (2026-12-20):** [ledger](LEDGER.md) row F-30 (cleared, promoted); [current status](../progress/current-status.md); [chronology](../history/chronology.md) stage 48; the December development log; the golden pins (`CMakeLists.txt`, the unit test's history) and the corpus manifest's Chooser row (`c38c198c…`, no longer marked F-30). `CHANGELOG.md` and the [documentation index](../README.md) (Failures table) too. The findings file [Chooser Quits Without AppleTalk](../research/findings/Chooser_Quits_Without_AppleTalk_2026-12-19.md) remains the dissection record.
- **End users** get the fix with the next Golden Patcher release (its patch step is this `goldenpatch`); a release needs the owner's approval. End-user images built from this checkout carry the patched Chooser (`c38c198c…`, 2026-12-20).
- **Next failures:** (a) the Chooser's close path with no debugger host (`AbstractApplication.cp:1219`, `LLNubDriver_WaitForByte`) — recorded in the 12-19 menu sweep on `pm7100`, not isolated here; (b) AppleTalk itself (MACE frame path, BMac driver, LocalTalk), not numbered.
