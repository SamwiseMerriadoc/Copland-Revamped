# Copland D11E4 Beta B4 "Appalachia" — Power Mac 7500 Failure F-34 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F34-REPORT`  
**Date:** 2026-12-19  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the fix test. The defect is in machine-independent code (`FontObjectsBundle`), so the fix ships on all three current builds (`pm7500`, `pmg3dt`, `pm7100`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Evidence images: the patcher's 12-18 end-user `pm7500` image with the MacBench folder (`build/ppc_testers_20261218/eu_mb2_pm7500.img`, nub off) and a golden-based copy with the debugger on (`build/ppc_testers_20261218/ia_mb_run.img`, `281147017a0ddba4…`); `FontObjectsBundle` in the batch-1 goldens is `1bc60fdb4fbaae71…` (D11E4 `3695f54e541f056a…` plus op 40, FBB-7).  
**Status:** **FAILURE F-34 DISSECTED & CLEARED LIVE (`VERIFIED`)** — opening MacBench 5.0 took the Finder down: D11E4 registers the fonts of every resource file it opens and follows the style-table offset of a program's private `FOND` records without checking it. The fix refuses such a record and makes the registration loop skip it. With it, MacBench opens to its licence screen on both image kinds and the crash log stays empty. Promoted 2026-12-19 (B4 batch 2a) after a full CST PASS on all current builds.

**Failure-series note:** the owner gave the number and chose the fix ("check the font record's offsets and skip bad ones") on 2026-12-19. The first dissection was recorded unnumbered in [PPC Testers §7.4](../research/findings/PPC_Testers_2026-12-18.md#74-macbench-50-takes-the-finder-down-font-registration-reads-a-private-fond-2026-12-19). Two earlier fix attempts did not hold; both are recorded in §2.1.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** On the end-user image, opening the MacBench 5 folder and the program leaves a textured area at the top left, no menu bar, and a crash-log line `Finder (task 'MACS') kUnmappedMemoryException` (run `20261219_192601_eumacbench_pm7500`; again at `0x741D2A04` in run `20261219_204411_f34before_pm7500`).

**Root cause (`VERIFIED`, register captures plus disassembly).** Four facts together:
1. Every resource file D11E4 opens has its fonts registered (`RsrcFile_Open` → `_eFMRegisterFontsInFile` → `_eFORegisterFontsInFile`). For each `FOND`, `NewFontFamilySet` → `CheckForValidFOND` validates the record, and `AddFONDFontObjects` then reads it. Nothing checks that the style table at `FOND + ffStylOff` lies inside the record.
2. MacBench's resource fork holds two 60-byte private records under `FOND` (`.AldusFont`, ID −128, and `.CtrlFont`, ID −2) whose `ffStylOff` is `0x13F6F310`. Two readers follow it: `CountUniqueStyles` (the first crash) and `FOND_GetNameTable` under `FLAddFontObject` (the second, once the first was covered).
3. **A D11E4 use-after-free:** on its copy path `CheckForValidFOND` stores the address of its private copy of the record in the new family entry and then frees the copy on the way out. Every such entry points at freed memory. This is why repairing the copy alone changed nothing (§2.1).
4. **The registration loop ignores errors:** `_eFORegisterFontsInFile` does not look at `NewFontFamilySet`'s result. A refused record would be followed by `AddFONDFontObjects` on the previous record's family index.

This is the same class as [F-33](F-33_printer-utility-lang-resource.md): D11E4 gave a resource type a system meaning and parses it in every file it opens, while older programs kept private data under that type.

**Fix (`VERIFIED`).** New `goldenpatch` op `fontobjects_fond_style_check`, in three parts: a 15-word check on the copy path refuses a record whose fixed header or style table does not fit, through D11E4's own invalid-record exit; the copy is kept instead of freed; the loop skips a record whose family set was not made. MacBench then opens to its licence screen on the debugger-on image (run `20261219_230343_f34v3_pm7500`) and the end-user image (run `20261219_230737_f34v3eu_pm7500`), with nothing in the crash log.

## 2. Diagnostic Investigation & Reverse Engineering Findings

All runtime addresses below are in `FontObjectsBundle`'s code section, loaded at `0x741C4EA0` in these runs (`VERIFIED`, from the symbolized capture); "code+" offsets are into its code section (file offset `0xEA0`).

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"Zero the copy's `ffStylOff` when the table does not fit."** `DISPROVEN` (run `20261219_204730_f34after_pm7500`, end-user image): the crash is unchanged, at `0x741D2A04`, data address `0x89D8871A`, the same as the unfixed image (`20261219_204411_f34before_pm7500`). The repaired copy is freed before `CountUniqueStyles` reads it (§2.3).
- **"Repair the copy and keep it; `CountUniqueStyles` is the only reader."** `DISPROVEN` (run `20261219_220842_f34bafter_pm7500`): the first crash is gone, and the Finder now dies at `0x741D0354` (code+0xB4B4), LR `0x741D034C`, data address `0x89D888FA`. The capture run (§2.2) shows a second reader that reads the record through the font object, not the repaired copy. A bad record therefore has to be refused, not repaired.
- **"The fault is in MacBench's code."** `DISPROVEN` by both captures: the faulting task is the Finder (`MACS`), reading MacBench's resource fork to install its bundle.

### 2.2 The Call Chains (`VERIFIED`)

- **First crash**, run `20261219_192949_mbcap_pm7500` (halt capture armed, debugger-on image): `TFile` constructor → `InstallFinderInfo` → `CheckInstallBundle` → `InstallBundle` → `OpenResourceFile` → `HOpenResFile` → `OpenResFileCommon` → `ModernOpenResFileCommon` → `RsrcFile_Open` → `FMRegisterFontsInFile` → `FORegisterFontsInFile` → `AddFONDFontObjects` → `CountUniqueStyles`, crash at `0x741D2A04` = code+0xDB64. Registers: r3 = the record, r4 = `ffStylOff` `0x13F6F310`.
- **Second crash**, run `20261219_225041_f34cap_pm7500` (the attempt-2 bundle `23658875…` on the debugger-on image): `ModernOpenResFileCommon` → `RsrcFile_Open` → `_eFMRegisterFontsInFile` → `_eFORegisterFontsInFile` → `AddFONDFontObjects` → `FLAddFontObject` → `FOComputeFamily` → `_eFOFindName` → `_eFOFindTable` → `_eFOFindTableParts` → `_eFOFindTableIndex` → `_eFOGetDirectory` → `FTNfntGetDirectory` → `ConstructFONDDirectory` → `FOND_GetNameTable` → `ConstructFONDName`, crash at `0x741D0354`. r8 and r10 hold `0x13F6F310` again; r5 = record + `ffStylOff` = `0x89D5F65A`.

### 2.3 The Registration Code (`VERIFIED`, disassembly of `3695f54e…`)

| Function (code+) | What it does | Fact that matters |
| --- | --- | --- |
| `_eFORegisterFontsInFile` (0x9378–0x9A8C) | Loops over the file's `FOND`s: get the resource (code+0x94C0), `NewFontFamilySet` (code+0x94E0), then `AddFONDFontObjects` (code+0x9584) when the storage mode at 68(r1) is 1 | The storage mode is 1 when bit `0x2` of the caller's flags is set, else 0 (code+0x93D0–0x93EC). `NewFontFamilySet`'s result in r3 is **never tested**; the family index at 92(r1) is used either way. A resource error (code+0x94CC) also lands on the storage test |
| `NewFontFamilySet` (0x87C0–0x8B74) | Calls `CheckForValidFOND` (code+0x885C); on success makes a 20-byte family entry: record pointer +0, handle +4, file +8, storage +12 | Returns 0 on success; on a validation error asserts (`FontFamilyList.c` line 386) and returns the error; −108 after line 421. Its only caller is the loop above |
| `CheckForValidFOND` (0x84B0–0x879C) | Storage 0: a pointer into the resource itself. Storage 1: gets the size n (code+0x85FC), allocates n bytes (`'FObj'`/`'FMR '`), reads the record into it (code+0x869C) | At code+0x86FC it stores the copy's address for the caller, then **always** reaches the free at code+0x8758 (the success path by `b` at code+0x8714). D11E4's own invalid-record path (`numAssoc` < 0, line 345) sets −1 and takes the same exit. Its only caller is `NewFontFamilySet` |
| `DeleteMatchingFontFamilySets` (0x8EAC–0x90F8) | On unregister, frees an entry's record pointer when its storage is 3 (code+0x8F78) | The loop passes only 0 or 1, so this free is never reached for loop entries: nothing frees a storage-1 copy |

So the storage-1 entries the loop makes always point at a freed copy. Readers during the same registration find whatever the allocator has put there since. In the attempt-1 run that was again MacBench's bad offset (`HYPOTHESIS`: the next record's resource data reused the freed block).

### 2.4 Two Readers, One Offset (`VERIFIED`)

`CountUniqueStyles` reads 48 bytes at `FOND + ffStylOff + 10`; `FOND_GetNameTable` reads the style table's name data at the same offset. A style-mapping table is 58 bytes before its strings (`fontClass`, `offset`, reserved word, 48 index bytes), so "fits" means `ffStylOff + 58 ≤ n`. `ffWTabOff` and `ffKernOff` were not seen used by either crash path and are not checked (§5).

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **`goldenpatch` op `fontobjects_fond_style_check`** (`tools/host/goldenpatch/stage4b.c`, lines 3376–3521), run after `coreresources_lang_check` (F-33). It refuses any `FontObjectsBundle` but `1bc60fdb…` (D11E4 plus op 40) and checks every word it replaces. Three deviations from D11E4:
  1. **Refuse a bad record.** The word at code+0x86F4 (`lwz r3,60(r1)`, the copy) becomes `b` to a 15-word stub appended to the code section (code+0xE7EC). With n the copy's size, the stub refuses the record when n < 54 (D11E4 itself reads the word at +52), when `ffStylOff` is negative, or when `ffStylOff + 58 > n`. `ffStylOff` = 0 means no style table and is accepted. A refused record gets D11E4's invalid-record result −1 and goes to the shared exit at code+0x8758, which frees the copy. A good record returns to code+0x86F8 with r3 = the copy.
  2. **Keep the copy.** code+0x8714 `b +0x44` (to the free) becomes `b +0x74` (to the return, which loads the same result). The copy stays allocated for as long as the family entry exists, a small leak per registered `FOND` read on the copy path. It is not freed at unregister, because op 40 (FBB-7) keeps replaced family lists alive for other processes' font caches, and a freed copy could be reached through them.
  3. **Skip a refused record.** code+0x94E4–0x9520 (16 words) is rewritten in place, same length: `cmpwi r3,0` / `bne` to the next record (code+0x958C), then the original storage test and entry lookup. The space comes from taking the list head from r6 instead of reloading it, and from letting a NULL entry fall through into its assert (`FontFamilyList.c` line 671), which continues at code+0x9554 as before.
- **Result:** `FontObjectsBundle` `7f57b901d512d120…`, 69,632 B (was 69,568). The code section grows from `0xE7EC` to `0xE82C` bytes (+64: the stub and one zero word); the data section moves from file offset `0xF68C` to `0xF6CC`; member 1 (`FontObjectGlobals`) shifts by 64 through `install_member_growth` (F-33). The data fork fits its existing allocation.
- **Disassembly of the built file** (`build/staging_b4b2/FOB3.pef`, extracted from the staged `pm7500` image): `b` to code+0xE7EC at code+0x86F4; `b` to code+0x8788 at code+0x8714; the stub's branches to code+0xE818 (refuse), code+0xE824 (accept), code+0x8758 and code+0x86F8; the loop as described.
- **Counts:** 53 ops on `pm7500`, 66 on Gossamer (`tests/unit/test_goldenpatch_moved_file.c`).

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261219_192601_eumacbench_pm7500` | `pm7500` | patcher end-user image + MacBench | 128 MB | nub off | crash log: `Finder (task 'MACS') kUnmappedMemoryException` | see [PPC Testers §7.4](../research/findings/PPC_Testers_2026-12-18.md#74-macbench-50-takes-the-finder-down-font-registration-reads-a-private-fond-2026-12-19) | **FAIL (reproduces)** |
| `20261219_192949_mbcap_pm7500` | `pm7500` | `ia_mb_run.img` (debugger on) | 128 MB | halt capture armed | halt at `0x741D2A04` (`CountUniqueStyles`), chain in §2.2 | — | **CAPTURE** |
| `20261219_204411_f34before_pm7500` | `pm7500` | end-user + MacBench, bundle `1bc60fdb…` | 128 MB | nub off | crash log: Finder, `0x741D2A04`, data `0x89D8871A` | `screenshots/2026-12-19/20261219_204411_cmp_20261219_204411_f34before_pm7500/` | **FAIL (before)** |
| `20261219_204730_f34after_pm7500` | `pm7500` | the same, attempt 1 (repair only) | 128 MB | nub off | crash log unchanged: `0x741D2A04`, data `0x89D8871A` | `screenshots/2026-12-19/20261219_204730_cmp_20261219_204730_f34after_pm7500/` | **FAIL (attempt 1)** |
| `20261219_220842_f34bafter_pm7500` | `pm7500` | the same, attempt 2 (repair + keep), bundle `23658875…` | 128 MB | nub off | crash log: Finder, `0x741D0354`, LR `0x741D034C`, data `0x89D888FA` | `screenshots/2026-12-19/20261219_220842_cmp_20261219_220842_f34bafter_pm7500/` | **FAIL (attempt 2)** |
| `20261219_225041_f34cap_pm7500` | `pm7500` | `ia_mb_run.img` + bundle `23658875…` | 128 MB | halt capture armed | halt at `0x741D0354`, chain in §2.2 | `screenshots/2026-12-19/20261219_225041_cmp_20261219_225041_f34cap_pm7500/` | **CAPTURE** |
| `20261219_230343_f34v3_pm7500` | `pm7500` | `ia_mb_run.img` + bundle `7f57b901…` (this fix) | 128 MB | halt capture armed, debugger on | no halt (raw capture 72 bytes, empty); 4 × `FontFamilyList.c` line 386 (the refusals); crash log empty | `screenshots/2026-12-19/20261219_230344_cmp_20261219_230343_f34v3_pm7500/`: MacBench's menus and licence screen | **PASS** |
| `20261219_230737_f34v3eu_pm7500` | `pm7500` | end-user + MacBench + bundle `7f57b901…` | 128 MB | nub off | crash log empty; 0 events | `screenshots/2026-12-19/20261219_230737_cmp_20261219_230737_f34v3eu_pm7500/`: the same licence screen | **PASS** |
| `20261219_231506_cst_pm7500_all` | `pm7500` | staged, then promoted, `86635e03…` | 128 MB | `run_cst.py --image` | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_231506_cst_pm7500_all/` | **PASS** |
| `20261219_231701_cst_pmg3dt_all` | `pmg3dt` | staged, then promoted, `1b058230…` | 128 MB | the same | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_231701_cst_pmg3dt_all/` | **PASS** |
| `20261219_231851_cst_pm7100_all` | `pm7100` | staged, then promoted, `20ca8604…` | 128 MB | the same | `VERDICT PASS`, 13 results (CST-01/02 N/A), 0 unexpected | `screenshots/2026-12-19/20261219_231851_cst_pm7100_all/` | **PASS** |

- **Four refusals, two bad records.** The four line-386 asserts came only while MacBench was opened, none at boot, so no system font is refused. Which opens produced them is `UNKNOWN` (`HYPOTHESIS`: the two records, read once by the Finder's bundle reading and once at launch).
- **The refusal does not change what the file open sees** (`STRONGLY SUPPORTED`, disassembly): `_eFORegisterFontsInFile` returns its font-file object (56(r1)), never `NewFontFamilySet`'s status.
- **On `pmg3dt` and `pm7100` MacBench was not re-run with the fix.** The code is machine-independent and the CST passes there (`STRONGLY SUPPORTED`).
- **Promotion:** under the owner's standing approval of 2026-12-19; fallbacks `*.pre_b4b2a.img` (the batch-1 goldens `96f4614d…`, `b9917d6f…`, `1126d895…`); log `build/staging_b4b2a/promotion_golden_write_20261219.log`.
- **End users** get this fix only through a new Golden Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-34; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md) (stage 47); the December [development log](../history/development-log/2026-12.md); [PPC Testers §7.4](../research/findings/PPC_Testers_2026-12-18.md#74-macbench-50-takes-the-finder-down-font-registration-reads-a-private-fond-2026-12-19) (its capture run ID corrected to `20261219_192949`).
- **Known gaps of this fix:**
  - The storage-0 path (a pointer into the resource itself, used when the caller's flag `0x2` is clear) is not checked: it has no size at hand, and the code section has room for 64 bytes only. Whether any open of a program's file takes it is `UNKNOWN`.
  - Only `ffStylOff` is checked, not `ffWTabOff` or `ffKernOff`.
  - Storage-1 copies are kept (a small leak per registration), by the same reasoning as FBB-7.
- **Next failure isolated (unnumbered, for the owner):** right after the four refusals, on the debugger-on image, the nub reported `StreamOpen(): Attempt to open non-file!`, then `Assertion falied: "status == noErr"` (`./ForkFormats/TModernContainer.cp`, line 1108) and `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest` (`./Server/TCoreServer.cp`, line 359), the panic line F-33 also produced. The system stayed up, MacBench's licence screen appeared, and on the end-user image nothing was logged. It was never reached before, because the Finder died first. Not traced yet.
- **Suggested test:** the resource-fuzzing family WS-R of the [whole-system suite design](../testing/B4_Whole_System_Test_Suite_Design.md) §4.2 covers this class (`FOND` cases (a)–(f)).
