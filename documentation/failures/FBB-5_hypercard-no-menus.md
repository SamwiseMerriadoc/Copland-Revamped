# Copland D11E4 Beta B3 "Piedmont" — `pm7500` Failure FBB-5 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB5-REPORT`  
**Date:** 2026-12-05  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC. Native reference: DingusPPC Power Mac 7500 running System 7.5.5 (PowerPC). Beige G3 (`pmg3dt`) not yet run for this failure.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"). Evidence images are scratch builds of the comparison image with the test programs installed (`build/compare/scratch/c8_programs.img` … `c27_programs.img`); the promoted golden images are unchanged.  
**Status:** **FAILURE FBB-5 DISSECTED & CLEARED ON SCRATCH IMAGE `c27` (`VERIFIED`); NOT YET PROMOTED.** HyperCard 2.3 shows its full menu bar, opens its Home stack and goes to the next card on two launches with no task exception. The A-01 regression (all seven programs) and the X-MN menu probe show no new assert or fault. Open follow-up: after HyperCard quits, the Finder's menu bar is blank and its window half drawn (§5).

**Update (2026-12-17):** promoted. The FBB-5 fix is in the Beta B3 images promoted on 2026-12-06 ([Chronological History](../history/chronology.md), Stage 35). This status line is kept as written on its date.

**Failure-series note:** FBB-5 belongs to the **FBB sub-series** of the Beta F-Series: failures in the 68K runtime (the Blue Box) found by the System 7.5.5 comparison (owner decision 2026-12-02). The number was given by the owner on 2026-12-04. The fake-handle crash in §2.4 is part of FBB-5 by owner decision (no new number).

---

## 1. Executive Summary

**Symptoms (`VERIFIED`, 2026-12-04).** After FBB-4 was fixed, HyperCard 2.3 started but its menu bar showed only **Tools**. Choosing anything that HyperTalk resolves by menu name gave **"No such menu."** The same program on the System 7.5.5 reference shows Apple, File, Edit, Go, Tools, Objects, Font, Style and Home.

**Root causes.**
1. **Copland's `GetMenu` leaves `menuProc` nil for standard menus (`VERIFIED`).**
   - `_eGetMenu` (MenusBundle `Menus`, code `+0x13080`) skips `InstallMenuDefinitions` when the MENU resource's MDEF ID is 0 (`beq` at `+0x13208`). 7.5.5 always stores the MDEF handle.
   - HyperCard re-inserts its menus only when `menuProc` (MenuInfo `+6`) is non-nil (`lwz r3,6(r3); cmpwi; beq` at HyperCard23.pef `0x100b7ce0…e8`). So every menu except Tools, whose `menuProc` HyperCard sets itself, is dropped from the classic `MenuList`.
2. **Copland's debug Memory Manager faults on a fake handle that 7.5.5 tolerates (`VERIFIED`).** HyperCard's palette window sets `windowDefProc` to the address of a global holding a pointer to a static routine descriptor, not a handle in any heap. With the menus fixed, the next `CallWDEF` → `HGetState` → `GetHandleHeap` → `IsHandleFree` asserts `MemoryDebug.c:457` and faults (`0x6EDECEB8`, task `'WILD'`).

**Fix (owner-chosen 2026-12-04, implemented 2026-12-05, check revised and accepted 2026-12-05).** Two binary patches in [b2s_golden_patcher.py](../../tools/image-analysis/b2s_golden_patcher.py), classic-compat list:
- **`install_menus_mdef0_menuproc` ("GetMenu + NewMenu"):**
  - `_eGetMenu` always reaches its existing `InstallMenuDefinitions(menu,'MDEF',0,0)` call;
  - `_eNewMenu` makes the same call through a 16-word stub.
- **`install_memory_handle_check` ("GetHandleHeap check"):**
  - all twelve `bl GetHandleHeap` sites go through a checked lookup that accepts only a real master pointer in a real heap;
  - "not a handle" leaves through each caller's own error path with `noErr` and no other effect.

**Result (`VERIFIED`, scratch `c27`, run `20261205_004308`):**
- HyperCard 2.3 shows its full menu bar, the Home stack and Cmd-3 (next card) on two launches;
- no task exception, no `MemoryDebug.c:457`, no `MemoryBlock.c` assert;
- regression clean (A-01 run `20261205_004709`, X-MN run `20261205_013537`).

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

Binaries (all from the D11E4 image, read-only; Ghidra `PowerPC:BE:32:default`, code at `0x10000000`):

| Fragment | SHA-256 | Role |
|---|---|---|
| MenusBundle (D11E4 + D4 guard) | `d8f05dbe…` → patched `e728f5af…` (148,352 B) | `_eGetMenu`, `_eNewMenu`, `InstallMenuDefinitions` (`+0x948`) |
| `System Libraries:Memory` | `04d02601…` → patched `68a4e585…` (121,840 B) | `GetHandleHeap` `+0x4DF4`, `IsHandleFree` `+0x15CF0`, TOC = data `+0x1DC` |
| HyperCard 2.3 (PPC) | `861e2f59…` | menu-bar routine `0x100c2570`, insert helper `0x100b7cc4`, palette window `0x100b8558` |

### 2.1 Empirical disproof of earlier hypotheses (`DISPROVEN`)

Each was a single scratch run that changed one thing:

| Image / run | Change | Result |
|---|---|---|
| `c10`, `20261204_123431` | `_LayerDispatch` selector 6 always nil | same symptoms: the FBB-4 window list is not the cause |
| `c11`, `20261204_123940` | 68K `_SetPort` front end (nil → WMgrPort) | inconclusive; HyperCard's PPC `SetPort` comes from InterfaceLib, not the 68K table; dropped |
| `c12`, `20261204_124414` | CoreMenu `GetItemTextWidth` measures in WMgrPort when the port is nil | every `BAD_GRAF_PORT` / `CoreMenu.c:614` assert gone, symptoms unchanged: nil-port sizing is a real difference but not the cause |
| `c8m`, `20261204_115035`; `c13`, `20261204_124758` | System MENU `-16473/-16472/-16471` added (7.5.5 has them, D11E4 has none) | `GetMenu` assert gone, symptoms unchanged: missing System menus are a real difference but not the cause |

The owner recorded the nil-port sizing and the missing System menus as known differences, not to be fixed yet (2026-12-04).

### 2.2 `MenuList` evidence (`VERIFIED`, run `20261204_132639`, `c13`)

Pointer-chain captures of `$0A1C` (`MenuList`):
- **Through 119.3 s:** it holds HyperCard's six menus (Apple 1, File 12, Edit 13, Go 4, Font 7, Style 8) and the hierarchical "Scripting Language" (33).
- **By 122.7 s:** only Tools (5).
- **What happens in between:** HyperCard's menu-bar routine (`0x100c2570`) calls `DeleteMenu(1…14)` and re-inserts through `0x100b7cc4`, which skips `InsertMenu` when `menuProc` is nil.
- **The captured values:** every menu that came from Copland's `GetMenu` had `menuProc = 0`; Tools had `0x03FEC760`, set by HyperCard.
- **"No such menu.":** HyperCard finds menus by title by walking the classic `MenuList` (`0x100b0758`). That walk fails for every dropped menu and gives the error.

### 2.3 Copland's `GetMenu` and the intended `MDEF 0` value (`VERIFIED`, decompile)

- **Two paths:** `_eGetMenu` calls `InstallMenuDefinitions(menu,'MDEF',procID,0)` only for a non-zero MDEF ID (`beq` at `+0x13208` → `+0x132A4` skips it). Copland's own design handles ID 0 correctly when the call is made.
- **What the call stores:** `InstallMenuDefinitions` stores `MapDefProcReference('MDEF',0)`. That is the System file's `MDEF 0` handle (a 172-byte 68K stub that loads the native definition).
- **How it is used:** `GetMenuDefinitionInfo` treats "`menuProc` == slot 1" as the native standard definition. So drawing stays native (`DrawMenuWindow`, `_eGetMenuSize`; AppearanceBundle `_eMapDefProcReference` code `+0x586C`).
- **Discriminators:**
  - `c14` (`20261204_133437`): HyperCard's `beq` at `+0xB7CE8` → `nop`.
  - `c15` (`20261204_133832`): Copland's `beq` at `+0x13208` retargeted.
  - In both, the menus are inserted, a fourth `AppendResMenu('FONT')` appears (it runs only once `GetMenuHandle(7)` succeeds), and "No such menu." is gone.

### 2.4 The fake WDEF handle (`VERIFIED`, run `20261204_133832`)

With the menus inserted, HyperCard reached the next failure:
- **Fault:** `_eShowHide` → `CalculateWindowRegions` → `GetPartRgn` → `CallWDEF` → `HGetState(windowDefProc)` → `GetHandleHeap` → `IsHandleFree`. It asserted `MemoryDebug.c:457` (heap type) and faulted at `0x6EDECEB8`; HyperCard quit with -2418.
- **Where the fake comes from:** HyperCard's palette window code (`0x100b8558`) stores `r2+0x68DC` into `windowDefProc` (`addi r6,r2,0x68DC; stw r6,0x7E(r29)` at `0x100b8660`). That is a global holding `r2+0x5638`, a static routine descriptor set at `0x100b2bc0`. It is not a handle in any heap.
- **7.5.5 vs Copland:** 7.5.5's Memory Manager does not validate it. Copland's debug Memory Manager looks up the owning heap from it.
- **The "lenient" flag:** at TOC `+0x5F5C` it is a per-process no-partition mode (set by `INIT_Memory` for processes without an application partition), not a tolerance switch. The earlier note "only ever set to 0" was corrected after a scan of all 28 sites (`VERIFIED`, 2026-12-05).
- **Sites:** all twelve handle calls (`DisposeHandle`, `GetHandleSize`, `SetHandleSize`, `HandleZone`, `ReallocHandle`, `EmptyHandle`, `SetHandleLock`, `SetHandlePurge`, `MoveHandle`, `SetResourceBit`, `HGetState`, `HSetState`) go through `GetHandleHeap` → `IsHandleFree`.

### 2.5 First check corrupted heaps: Toolbox heaps are shared (`VERIFIED`, 2026-12-05)

- **The first build:** it accepted only handles in one of the calling process's zones (`IsAddressInSys/App/TempZone`, `FindInHeapTree`, `IsMasterPointer`).
- **Failure on `c17`** (`20261204_235222`): the full menu bar and Home stack appeared (`hc_a01_launch.png`, `hc_a01_nextcard.png`). Then Memory faulted in `SetFreeChain` (`0x6EDDD94C`, free-chain words `0x7FFF7FFF`) and `KillBlock`, with `MemoryBlock.c:111`.
- **Code base:** Memory's code base `0x6EDD70E0` was fixed from three independent faults.
- **Isolation:**
  - `c19` (`20261205_000417`, Menus fix only) runs cleanly to the known WDEF fault;
  - `c20` (`20261205_000844`, Memory patch with the check bypassed) does the same;
  - so the check body caused the corruption.
- **Diagnostic build** (`c21`, `20261205_001331`; a non-fatal assert on each rejection): `c_SetHandleSize` ← `PackRgn` ← `DiffRgn` ← `CalcVisBehindAggregate` ← `ShowWindow` was rejecting a **real** region handle:
  - h `0x032140AC`, *h `0x0321F420`, run `20261205_003201`;
  - in a shared Toolbox heap that is none of the process's zones, and not the classic `ApplZone` (`$2AA` = `0x03E45000`) or `SysZone` (`$2A6` = `0x014FC000`) either (run `20261205_002202`).
- **Mechanism:** SetHandleSize did nothing, so PackRgn wrote past the block; the `0x7FFF` words are region data.
- **Lesson:** "outside this process's zones" does not mean fake.

### 2.6 The revised check (`VERIFIED`, `c26` → `c27`)

1. **Zones:** the process's own zones plus the classic `LMGetApplZone`/`LMGetSysZone`.
   - Use the innermost heap from `FindInHeapTree`.
   - Require the master pointer inside it, and `IsMasterPointer` (or an inner heap holding h).
   - Require heap type 3 or 7.
2. **Outside every zone: a structural check of the handle's own heap.**
   - heap2 = h − *(p−4): aligned, below h, within 64 MB.
   - Type 3 or 7, and holding both h and p.
   - Each address is confirmed mapped before it is read, with `GetAreaFromAddress(CurrentAddressSpaceID(), addr, &area)` (the call `INIT_LowMem` makes). This needed one new Kernel import; the loader section is moved last.
   - Without the guard, HyperCard's fake faulted reading heap2's header (`c26`, `20261205_003715`, `lbz r12,0x1E(r11)` at `0x6EDEDE30`).
3. **A real handle** tail-branches to the original `GetHandleHeap`.
4. **A fake** returns heap = TheZone, block = 0, r3 = 1. Each site's 8-word stub then stores `noErr` and leaves through that function's own error continuation. So `HGetState` returns 0, `GetHandleSize` 0, `HandleZone` TheZone, and `SetHandleSize`/`ReallocHandle` do nothing (owner accepted 2026-12-05).

---

## 3. Code, Shim, or Patch Changes

All in `tools/image-analysis/b2s_golden_patcher.py`. No Apple bytes are tracked.

| Change | Location | Detail |
|---|---|---|
| `install_menus_mdef0_menuproc` | lines 1757–1846 (`MENUSBUNDLE_D4_SHA256`, `_menus_newmenu_stub`, `menus_mdef0_menuproc_pef`) | requires MenusBundle `d8f05dbe…`. `_eGetMenu` `beq` `+0x13208` → `+0x132A4` (`0x4182009C`). `_eNewMenu` site `+0x12FC4` → stub (`lwz r3,0x78(r1); lis/ori 'MDEF'; li r5,0; li r6,0; bl 0x948`) before `SetMenuItemText`, mirroring `GetMenu`'s order. Member +64 B, `cfrg` updated. Byte checks include the GetMenu install sequence `80610038 a8a1004c 38804546 3c844d44 38c00000 4bfed691`. |
| `install_memory_handle_check` | lines 1847–2045 (`MEMORY_SHA256`, `MEMORY_HELPERS`, `MEMORY_GHH_SITES`, `_memory_checked_lookup`, `_memory_site_stub`, `memory_handle_check_pef`) | requires Memory `04d02601…`. Appends the checked lookup and twelve 8-word site stubs to the code section. Retargets the twelve `bl` sites (`0x12E8`, `0x1554`, `0x17F4`, `0x1B60`, `0x2010`, `0x38D4`, `0x3AB4`, `0x3D34`, `0x3F70`, `0x45D0`, `0x478C`, `0x4930`) and their `sth r3,err(r1)` at site+8. Adds the `Kernel:GetAreaFromAddress` import (`pef_append_import`, loader last). Exports unchanged. |
| build order | `build_golden_image`, classic-compat list (line ~2469) | both run after `install_menus_nil_out_guard` (D4). |
| unit tests | `tests/unit/test_b2s_golden_patcher.py`: `MenusMdef0MenuProcTests` (line 712), `MemoryHandleCheckTests` (line 748) | the latter interprets the lookup over a model heap: real MP, empty handle, outside zone, not in tree, wrong MP, wrong type, inner heap, classic ApplZone, shared-heap handle, unmapped header and MP, routine-descriptor fake, site stub, real Memory sites. 45/45 pass. |
| harness | `tests/b2s_stress_env/copland_stress_env.py` `capture_symbols`; `tests/b3_native_reference/compare/scenarios.py` `X-MN` | nub symbol lookup at given addresses; pull-down menu probe (ClarisWorks, MacDraw Pro). |

---

## 4. Verification Matrix

All `pm7500`, 256 colours, `run_compare.py --scenario A-01` unless noted. Screenshots are under `build/compare/runs/<run>/screenshots/`.

| Run | Image | Purpose | Signature / evidence | Outcome |
|---|---|---|---|---|
| `20261204_132639` | `c13` | `MenuList` capture | six menus → Tools only between 119.3 s and 122.7 s; `menuProc = 0` | root cause `VERIFIED` |
| `20261204_133437` / `133832` | `c14` / `c15` | discriminators | menus inserted; fourth `AppendResMenu('FONT')`; then `MemoryDebug.c:457` + fault `0x6EDECEB8` (`'WILD'`) | both causes `VERIFIED` |
| `20261204_143928` | `c16` (menus fix only) | regression | no new assert or fault in the other six programs | PASS |
| `20261204_152538` / `153723` | `c8` / `c16` | X-MN | eight open-menu screenshots pixel-identical; identical nub output | PASS |
| `20261204_235222` | `c17` (first check) | HC | full menu bar, then `SetFreeChain`/`KillBlock` faults, `MemoryBlock.c:111` | FAIL (heap corruption, §2.5) |
| `20261205_000417` / `000844` | `c19` / `c20` | isolation | clean to the known WDEF fault | check body is the cause |
| `20261205_001331`, `002202`, `003201` | `c21`… | diagnostics | real region handle rejected in a shared heap | mechanism `VERIFIED` |
| `20261205_003715` | `c26` | HC | fault reading heap2 header `0x6EDEDE30` | FAIL (needs mapped guard) |
| **`20261205_004308`** | **`c27`** | **HC, 2 launches** | full menu bar, Home, Cmd-3 (`hc_a01_launch.png`, `hc_a01_nextcard.png`, `hc_a02_*`); no task exception, no `MemoryDebug.c:457` | **PASS** |
| **`20261205_004709`** | **`c27`** | **A-01, all seven programs** | nub-assert signatures identical to `c16` for every program; HyperCard `WILD` fault gone | **PASS** |
| **`20261205_013537`** | **`c27`** | **X-MN** | identical to `c16` | **PASS** |

---

## 5. Synchronized Documentation & Next Failure Isolation

- **Ledger:** FBB-5 entries under "B3 Native Comparison" in [B2S_Standardized_Stress_Failure_Ledger.md](LEDGER.md).
- **Still to do at promotion, as one batch with FBB-1..4:** the chronological-history Stage, current-status, development-log and README index entries, then the `check_sync.py` run.
- **Not yet done:** promotion into the golden images (owner order: 68K defects → G1–G3 → `pmg3dt` → CST on staged images → promote → commit); `pmg3dt` verification.
- **Open after FBB-5 (`VERIFIED` symptom, cause `HYPOTHESIS`):** after HyperCard quits, the menu bar is blank and the Finder window half drawn (`c27` `hc_a01_closed.png`, `hc_a02_closed.png`); the next launch works. `HYPOTHESIS`: the same termination-path mechanism as FBB-6 (window activation and repaint running in `TERM_Windows` after the application's A5 world is gone) in a form that does not fault. The FBB-6 option-A image `c28` will test this. **Cleared (note of 2026-12-20):** the blank-then-late repaint went away on 2026-12-06 with the per-process Windows-lookup cache in `blue_box_68k_exception_vectors.c`. Before the cache, HyperCard's idle calls to `_LayerDispatch` built a new closure each time, and the quit tore them all down. After it: X-HCQ3 `20261206_151835`, fully drawn 2 s after quitting. It is still cleared on the B4 batch-2 staged image (X-HCD `20261220_161021`).
- **Next failure isolated: FBB-6** (TattleTech quit-time crash: `TERM_Windows` → `DisposeLayerRef` → activation → `ActivatePalette` → `LocalToGlobal` through a dead 68K A5). Owner chose option A (hide the application's primary layer while A5 is valid) with option E (`LocalToGlobal` guard) as a backstop.
