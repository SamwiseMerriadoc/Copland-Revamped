# Copland D11E4 Beta B4 "Appalachia" — Power Macintosh 7100 (`pm7100`) Failure F-31 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F31-REPORT`  
**Date:** 2026-12-19  
**Target Platform:** Power Macintosh 7100/80 (`pm7100`, PDM board, PowerPC 601, no Open Firmware) under DingusPPC, 128 MB, where the crash shows. The defect is in shared D11E4 code (`Devices`) and is reached on `pm7500` too, where it happens to read 0 (`VERIFIED`, §2.3); `pmg3dt` was not probed.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Evidence images: a scratch end-user `pm7100` image (`build/ppc_testers_20261218/eu_fix2_pm7100.img`, `10c82f72…`, `Devices` `c29da0bb…`) and its copy with the fix (`f31_eu_after_pm7100.img`, `6b1e1332…`, `Devices` `d3779f5a…`). Promoted goldens: `pm7500` `96f4614d…`, Gossamer `b9917d6f…`, `pm7100` `1126d895…`.  
**Status:** **FAILURE F-31 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Disk Copy 6.3.3 crashed at launch on the 7100 because D11E4's `GetDCtlEntry` checks its range with a signed compare, so refNum 0 reads the word before the unit table. One instruction (`cmpw` → `cmplw`) makes such a refNum return NIL. Promoted 2026-12-19 after a full CST PASS on all current builds.  

**Failure-series note:** the owner gave the number and chose the fix (option b, "`GetDCtlEntry` returns NIL out of range") on 2026-12-19. Before that the crash was recorded, unnumbered, in [PPC Testers §7.1](../research/findings/PPC_Testers_2026-12-18.md#71-disk-copy-6-on-pm7100-the-crash-mapped-2026-12-19).

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** On `pm7100`, Disk Copy 6.3.3 (PEF, SHA-256 `a4cd07541dc23c6d…`) crashes as it starts, 3 of 3 in the 12-18 launch batches. On an end-user image (debugger-free, crash log on) the crash log reads `(task 'ddsk')  kExcludedMemoryException at 0x55DA6A48  LR 0x55DA6A24  data address 0x73616D42` and the Finder comes back with Disk Copy gone (run `20261219_203430_f31eubefore_pm7100`). Every crash PC ends in `…A48`. On `pm7500` and `pmg3dt` the same program opens its licence window (12-18 runs `20261218_110313_cmp_20261218_105734_pm7500`, `20261218_113226_cmp_20261218_112722_pmg3dt`).

**Root cause (`VERIFIED`).**
1. Disk Copy asks the boot volume for its driver: `ioVDrvInfo` is 1 (above 0), so it takes `ioVDRefNum`, which is 0, and calls `GetDCtlEntry(0)`.
2. D11E4's `GetDCtlEntry` turns the refNum into a unit-table index (`~refNum`, so refNum 0 gives −1) and accepts it if it is less than the table's entry count. The compare is signed (`cmpw`), so −1 passes and the call returns the word just before the unit table.
3. On `pm7100` that word is `0x73616D42` (`'samB'`), the exact data address of the fault; on `pm7500` it is 0, so Disk Copy gets NIL there and carries on. The machines differ only in what lies in memory before the table.

The volume's driver refNum is 0 because D11E4's `Files:VCBCreate` sets `vcbDRefNum` to 0 for every volume (`VERIFIED` in [F-27](F-27_pm7100-get-info-refnum-0.md) §2.4), the same root as F-27, reached through a different call.

**Fix (`VERIFIED`).** `GetDCtlEntry`'s compare becomes unsigned (`cmplw`): a negative index is then larger than any count, fails the bound, and the call takes D11E4's own out-of-range path, which returns NIL. Every valid refNum (index 0 to count − 1) behaves as before. With the fix Disk Copy opens its licence window on the 7100 and the crash log stays empty (run `20261219_203644_f31euafter_pm7100`). **Still `UNKNOWN`:** what System 7.5.5's `GetDCtlEntry` does with refNum 0; whether `vcbDRefNum` 0 harms other programs (option a, giving the boot volume a real driver refNum, was not chosen).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"A 7100-only code path."** `DISPROVEN` by the volume probe (§2.3): the boot volume, the drive queue and the unit-table size are identical on `pm7500` and `pm7100`; only the word before the unit table differs.
- **"The fix can be judged on the classic-mode image."** The first before/after pair (runs `20261219_202556_f31before_pm7100`, `20261219_202912_f31after_pm7100`) used `cl_fix2_pm7100.img`. That image's Finder takes a `kTrapException` at `0xC010C348` before Disk Copy is reached, as on 12-18. Both runs are **invalid as a test of F-31** and were redone on the end-user image (§4). They neither confirm nor refute the fix.

### 2.2 The Crash Site in Disk Copy (`VERIFIED`)

Disk Copy 6.3.3 has no traceback names; its code section is at file+0x80 and the crash PCs end in `…A48` on every run, so the code is mapped page-aligned and the offsets are certain up to the page:
- **PC `…A48` = code+0x4a9c8, `lwz r7,0(r6)`.** It dereferences the handle the call just before returned; the data address `0x73616D42` is that handle's value.
- **LR `…A24` follows the `bl` at code+0x4a9a0 to the import `GetDCtlEntry`** (TOC slot data+0x240, main TOC data+0x12a4).
- The next instructions read `dCtlFlags` (offset 4) and test `0x40` (`dRAMBased`): the program is looking up a driver from its control entry (`STRONGLY SUPPORTED`).
- The refNum comes from Disk Copy's routine at code+0x4a7a4: `PBHGetVInfoSync` on a volume, then `ioVDRefNum` (offset 68) only when `ioVDrvInfo` (offset 66) is above 0.

### 2.3 The Volume Data on Both Machines (`VERIFIED`)

A scratch in-guest probe (`VolProbe`, run through the CST runner, same golden on both machines, 128 MB; runs `20261219_160940_cst_pm7100_only_3` and `20261219_161031_cst_pm7500_only_3`):

| | `pm7100` | `pm7500` |
| --- | --- | --- |
| Mounted volumes | 1: "Copland HD", vRefNum −1 | the same |
| `ioVDrvInfo` / `ioVDRefNum` | **1 / 0** | **1 / 0** |
| Unit-table entries | 128 | 128 |
| `GetDCtlEntry(0)` | **`0x73616D42`** (`'samB'`) | **0** |
| Word just before the unit table | `0x73616D42` | 0 |
| Drive queue | drives 8–15, refNums −33…−40, each inside the unit table with a driver | the same |

### 2.4 `GetDCtlEntry`'s Range Check (`VERIFIED`, disassembly)

Fragment `:Mac OS Folder:System Libraries:Devices`; D11E4 original SHA-256 `226117a9a88f0798…`, golden input `c29da0bb9713c652…` (D11E4 + the F-27 fix at code+0x69C4, a different routine); code section at file offset `0xE50`. Inside `_eGetDCtlEntry`:

| Code offset | Instruction | Meaning |
| --- | --- | --- |
| `+0x1464` | `bl …` | returns the unit-table entry count in `r3` (128 here, §2.3; `STRONGLY SUPPORTED` that it is `UnitNtryCnt`) |
| `+0x146C` | `lha r4,56(r1)` | the index `~refNum`, as a signed halfword |
| `+0x1470` | `cmpw r4,r3` | **signed** compare |
| `+0x1474` | `blt …` | in range: read the table entry |
| `+0x1478` | `li r3,0` | out of range: return NIL |

For refNum 0 the index is −1; `−1 < 128` is true for a signed compare, so the call reads entry −1, the word before the table. Any positive refNum gives a negative index the same way.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **New `goldenpatch` op `devices_dctl_range`** (`tools/host/goldenpatch/stage4b.c`, lines 3196–3214), run right after `devices_refnum0_badunit` (F-27):
  - Target `:System Libraries:Devices`; refuses any file but `c29da0bb…` ("Devices is not D11E4 + the F-27 refNum-0 fix; refusing the F-31 patch").
  - Site code+0x146C, 12 bytes: `a8810038 7c041800 4180000c` → `a8810038 7c041840 4180000c`, that is `cmpw r4,r3` → `cmplw r4,r3` at code+0x1470. The first and last words are checked, not changed.
  - Result: `Devices` `d3779f5a362c554f…`, the same size (44,672 B). Disassembly of the promoted file shows `cmplw r4,r3` at code+0x1470 and nothing else changed in that range.
- **Counts and pins** (with F-33, the other op of this batch): `pm7500` now runs 52 numbered ops, Gossamer 65 (`tests/unit/test_goldenpatch_moved_file.c`); `PM7500_GOLDEN_SHA256` in `tests/unit/test_goldenpatch_partial_cleanup.c` and the golden-match test in `CMakeLists.txt` re-pinned to `96f4614d…`.
- **Python reference:** `tools/image-analysis/b2s_golden_patcher.py` is frozen (ADR-0009) and does not have this op. The same evening, a build with the code before this batch reproduced the previous golden (`FINAL 02ecfbb1…`, `build/staging_b4b1/base_pm7500.log`), and the new build's checkpoints for ops 1–43 are identical to it line for line (`build/staging_b4b1/b1_pm7500.log`).

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261219_203430_f31eubefore_pm7100` | `pm7100` | `eu_fix2_pm7100.img` `10c82f72…` (`Devices` `c29da0bb…`) | 128 MB | end-user image (debugger-free, crash log) | crash log: `(task 'ddsk') kExcludedMemoryException at 0x55DA6A48 LR 0x55DA6A24 data address 0x73616D42`; 0 nub events (the harness field reads `SURVIVED` because a debugger-free crash only quits the program) | `screenshots/2026-12-19/20261219_203430_cmp_20261219_203430_f31eubefore_pm7100/cmp_diskcopy_2.png` (Finder in front, Disk Copy gone) | **FAIL (baseline)** |
| `20261219_203644_f31euafter_pm7100` | `pm7100` | `f31_eu_after_pm7100.img` `6b1e1332…` (`Devices` `d3779f5a…`; one byte differs) | 128 MB | the same | crash log empty; 0 nub events | `…/20261219_203644_cmp_20261219_203644_f31euafter_pm7100/cmp_diskcopy_2.png`: the licence window with Disk Copy's own menus (File, Edit, Image, Utilities) | **PASS** |
| `20261218_110313_cmp_20261218_105734_pm7500` (reference) | `pm7500` | the 12-18 golden | 128 MB | — | no crash | `screenshots/2026-12-18/20261218_110313_cmp_20261218_105734_pm7500/cmp_diskcopy6_2_plus10s.png`: the same screen as the 7100 after the fix | **REFERENCE** |
| `20261219_202556_f31before_pm7100`, `20261219_202912_f31after_pm7100` | `pm7100` | `cl_fix2_pm7100.img` | 128 MB | classic mode | Finder `kTrapException` at `0xC010C348` before Disk Copy | `screenshots/2026-12-19/…_f31before_pm7100/`, `…_f31after_pm7100/` | **INVALID** (§2.1) |
| `20261219_205923_cst_pm7500_all` | `pm7500` | staged = promoted `96f4614d…` | 128 MB | `run_cst.py --image` | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_205923_cst_pm7500_all/` | **PASS** |
| `20261219_210115_cst_pmg3dt_all` | `pmg3dt` | staged = promoted `b9917d6f…` | 128 MB | the same | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_210115_cst_pmg3dt_all/` | **PASS** |
| `20261219_210306_cst_pm7100_all` | `pm7100` | staged = promoted `1126d895…` (7100 builder) | 128 MB | the same | `VERDICT PASS`, 13 results (CST-01/02 N/A), 0 unexpected | `screenshots/2026-12-19/20261219_210306_cst_pm7100_all/` | **PASS** |
| `make check` | host | — | — | — | 34/34 CTest, all Python suites OK, equivalence 18 identical, 0 broken links, `EXIT=0` (`build/b4_defects_20261219/make_check_promotion2_20261219.log`) | — | **PASS** |

- **Not shown:** Disk Copy's licence window draws a second copy of its top text over the window's top-left corner. The 7500 does the same on 12-18 (reference row), so it is a separate drawing defect, not traced and not part of F-31.
- **The fix on `pm7500` and `pmg3dt`:** not run with Disk Copy. There `GetDCtlEntry(0)` already returned 0 (§2.3) and now returns NIL by rule, so the behaviour is the same (`STRONGLY SUPPORTED`).
- **Promotion (owner's standing approval of 2026-12-19, "promote, commit, push" after CST ×3 PASS):** the previous goldens are kept as `*.pre_b4b1.img` (`02ecfbb1…`, `fae4d579…`, `db42664a…`); the staged images were copied into `assets/disk-images/` and each hash checked (`build/staging_b4b1/promotion_golden_write_20261219.log`).
- **End users** get this fix only through a new Golden Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-31; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md) (goldens, failures); [chronology](../history/chronology.md) (the promotion); the December [development log](../history/development-log/2026-12.md); [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §7; the golden hashes in the [architecture overview](../architecture/overview.md), the [CST specification](../testing/CST_Suite_Specification.md) and the [Windows setup guide](../platforms/Beta_B3_Windows_Setup_Guide.md).
- **Related:** [F-33](F-33_printer-utility-lang-resource.md), the other fix of this batch; [F-27](F-27_pm7100-get-info-refnum-0.md), the other refNum-0 failure from `vcbDRefNum` 0.
- **Next failure:** none isolated from F-31. The open numbered failures of the same program survey (F-32 Apple Event descriptors, F-34 MacBench `FOND`, FBB-14 QuickTime 2.5's own trap) are recorded in the [ledger](LEDGER.md).
