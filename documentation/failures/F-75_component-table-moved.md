# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-75 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F75-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. The gray screen was seen on the 7500 only; the repair ran on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), batch 18 disks; library `Components`, SHA-256 `c98a6820677790dd…` before, `cd012afea884589c…` after the first operation, `5781e31f09515810…` after the second.  
**Status:** **FAILURE F-75 DISSECTED & CLEARED LIVE ON TEST DISKS (`VERIFIED`)** — the Component Manager wrote into memory it had already given back. In the images from B4 batch 19 (gate: every job started on the images; the copied-theme case itself was not a gate job).

**Failure-series note:** numbered by the owner on 2026-12-24. It is an F-series failure because the defect is in Copland's own Component Manager.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With a copied or home-made theme as the start-up theme, the 7500 stops at a gray screen. The debugger port reports more than 3,000 messages, among the first an assertion in `ResourceFileReference.c` and "Failed to load component. Not enough memory".

**Root cause (`VERIFIED`).** The Component Manager keeps all registered components in one table. A full table is copied to a larger block and the old block is given back. `_LoadComponent` takes the address of a component's record, loads the component's code and then goes on using that address. At the start, the code that is loaded for a sound component registers about 100 more components. The table moves 12 times during that one load, and the old address points into memory that now belongs to something else.

**Why the theme matters (`VERIFIED`).** The wrong write happens on the published batch 18 disk as well, at the same address and with the same value, and does no visible harm there. The theme only changes what lies at that address: with the failing disks it is the Resource Manager's table of open files.

**Fix (`VERIFIED` on test disks of the three machines).** After every call that can run code outside the Component Manager, the kept address is brought up to date. If the component was removed meanwhile, the load fails without writing.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `Components`. The runtime code base on the 7500 is `0x750C2F50`.

### 2.1 Empirical Disproofs (`DISPROVEN`)

Each was a suspicion about the theme file, tried on its own disk on `pm7500`:

- **A clash of creator codes, the bundle flag, or the name of the file.** Disks that change only these still fail (`20261224_184548_v_creator_pm7500`, `20261224_183946_v_flag_pm7500`, `20261224_192121_v_same_pm7500`).
- **Locked or preloaded `layo` resources.** Set on Z Theme, the disk starts (`20261224_200413_w_zlock_pm7500`).
- **The font or color settings in the theme's collection.** Disks with only one of them still fail (`20261224_202529_w_khco_pm7500`, `20261224_202207_w_kfont_pm7500`, `20261224_201838_w_kact_pm7500`). One disk without the collection started, with 9 debug messages (`20261224_200004_w_dcltn_pm7500`): another memory layout, not a cure.

### 2.2 The Damaged Word (`VERIFIED`, store trace)

A scratch build of the emulator logged every write of a chosen value or to a chosen address.

1. The Resource Manager's table of open files has 22 places. Its last, free place holds `0x01E94860`, which is no file (`20261224_203119_cap_w_khco_pm7500`). The next file to open takes that place and the assertion follows.
2. The value is written to `0x014FCA64` by `_OpenComponent` (code+0x6EB8, `*record = entry point`; `20261224_205051_watch_pm7500`).
3. `0x014FCA64` is record 9 of the **first** table, which began at `0x014FC770` and was given back long before. Record 9 is `sift`/`conv`, a sound converter.

### 2.3 Who Moves the Table (`VERIFIED`, trace with the chain of callers)

Run `20261224_212437_stack32_pm7500` logged the globals of the Component Manager and the callers of each write. The table grows from 32 to 128 records in 12 steps of 8, all with the same chain:

`_RegisterComponent` ← `_RegisterComponentResource` ← `_RegisterComponentResourceFile` ← start routine of a library (its name was not looked up) ← Code Fragment Manager ← `ResolveCodeFragment` ← `ResolveComponentMainRoutine` ← `_LoadComponent` (returns to code+0x57E0) ← `_OpenComponent` ← the start routine of the Sound library.

### 2.4 The Counter-Proof (`VERIFIED`)

| Disk | Result |
|---|---|
| failing disk, first table of 128 records instead of 32 (one byte changed) | starts, 0 debug messages (`20261224_205448_x_table128_pm7500`) |
| the unchanged failing disk in the same series | gray screen, 3,242 messages (`20261224_210045_again32_pm7500`) |

A larger first table is not a repair: the published disk registers more than 128 components, and the table moves again (`20261224_214225_g18watch_pm7500`, 13th move).

### 2.5 The Same Mistake Elsewhere (`VERIFIED` in the host model, not seen live)

Apple's own `_RegisterComponentResource` (code+0x3C64) and `CloneComponent` (code+0x4F2C) look the record up again after such a call. These do not: `_LoadComponent`, `ResolveCodeFragment`, `_UnloadComponent`, `_DestroyComponent`, `_UnregisterComponent`, `DestroyOlder` and `KillHeapComponents`. When the record table grows past the table of open components, that one is enlarged and moved as well (code+0x26A4). `PowerPCCallComponent`, `_DelegateComponentCall` and `_CloseComponent` keep an address in it.

## 3. Code, Shim, or Patch Changes

Two `goldenpatch` operations (`tools/host/goldenpatch/stage4b.c`), both after `components_connection_list` ([F-63](F-63_component-connection-list.md)), whose words are not touched:

- **`components_moved_table`** (39,168 → 39,952 bytes): 13 calls go through 9 short routines appended to the code (772 bytes). Each notes the table's address, makes the call, and moves the kept addresses by the difference. An index in the table never changes, so this also holds for clones and for places in the sorted list. For `_LoadComponent` the routine also compares the record's generation byte. If it differs, the component was removed while it was loading: the function takes its own failure exit and writes nothing. This operation alone cures the failing disk.
- **`components_moved_instances`** (38 words, same length): the two call paths keep the component's A5 value in a free stack word instead of reading it again after the call; the number of instructions stays the same (83/67 and 79/63), with no lock, allocation or search. `_CloseComponent` looks the open component up again; one that has already closed itself is no longer counted down twice.
- **A small change of behavior:** register A5 of the emulated 68K is now restored exactly when it was set. The old code read the value again after the call, so a component that set its A5 during the call got an undefined value back.

**Known and left alone (by reading, not seen):** `_UnloadComponent` keeps the address of an entry in the list of programs (F-63) while the component's code is closed. That list moves only when all its 60 places are in use and closing code opens a component for a program that is not yet listed.

**Unit tests** (`tests/unit/test_goldenpatch_rsrc_guard.c`, `components_moved_model.h`): refusals for a wrong input, word or result; a second run changes nothing; and a run of the real functions in a PowerPC interpreter while both tables move, to a higher and to a lower address. At each repaired call the old code fails and the new code gives the same result as when nothing moves. The part on the real library is skipped where the file is absent (it is Apple's and not in the repository).

**Independent review:** an agent that did not write the code checked the output words (registers, saved return addresses, stack words, branch targets, the removal path) and all 98 named functions; nothing had to be changed.

## 4. Verification Matrix

All on DingusPPC, 128 MB RAM (`pm7100`: 128 MB of SIMMs), first in `build/theme_probe/runs/`, the movie runs in `build/b2s_stress_env/runs/`. "Starts" means desktop, Control Panels window, "Sounds & Monitors" and the File menu, looked at in the pictures.

| Run / Task ID | Machine | Disk | Result | Verdict |
|---|---|---|---|---|
| `20261224_210045_again32_pm7500` | `pm7500` | theme "Three Parts", without the repair | gray screen, 3,242 messages | **FAIL (reproduces)** |
| `20261224_220139_fix1khco_pm7500` | `pm7500` | the same with `components_moved_table` alone | starts, 0 messages | **PASS** |
| `20261224_220139_fix2khco_pm7500` | `pm7500` | the same with both operations | starts, 0 messages | **PASS** |
| `20261224_222211_fixwatch_pm7500` | `pm7500` | the same with both operations, every write to the old table (records 0 to 9) logged | starts, 0 messages; the table still moves 13 times, and the write to `0x014FCA64` by `_OpenComponent` is gone | **PASS** |
| `20261224_220736_khcoG3_pmg3dt`, `20261224_221318_khco71_pm7100` | `pmg3dt`, `pm7100` | the same theme, without the repair | start, 0 messages: the failure does not show there | **not reproduced** |
| `20261224_220434_fix2khcoG3_pmg3dt`, `20261224_221318_fix2khco71_pm7100` | `pmg3dt`, `pm7100` | the same theme with both operations | start, 0 messages | **PASS** |
| `20261224_220431_fix2g18_pm7500`, `20261224_221027_fix2g18G3_pmg3dt`, `20261224_221318_fix2g1871_pm7100` | all current builds | batch 18 disk with both operations | start, 0 messages | **PASS** (3 of 3) |
| `20261224_221617_cst_pm7500_only_1_2_3_4`, `…_pmg3dt_…`, `…_pm7100_…` | all current builds | batch 18 disk with both operations | QuickTime: 6 of 6 movies, one with sound; the same number of debug messages (4, 5, 5) as batch 18 without the repair | **PASS** (3 of 3) |
| `20261224_221732_pm7500_PPC`, `20261224_221717_pmg3dt_PPC` | `pm7500`, `pmg3dt` | batch 18 disk with both operations | recording window: six recordings, pause, cancel, little memory; every sample checked against the tone | **PASS** (2 of 2) |

- **The disks:** the batch 18 disk of the 7500 with both operations has the fingerprint `f02d96f6994914400c61f1a0ae7ceae6d4107d26ac9455cbf070427dec1626a4`, the same as the patcher's own output.
- **More than 128 components:** every start of the batch 18 disk on the 7500 reaches that number (2.4).
- **Not tested:** CST and WS-R (the batch gate), a component removed while it loads (host model only), real hardware, 68K programs that register components.
- **Comparison with System 7.5.5:** not run.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-75; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Related:** [F-63](F-63_component-connection-list.md), the other defect in this library.
- **Next:** the two operations wait for the next batch and its gate. After that, home-made themes can be tried as start-up themes.
