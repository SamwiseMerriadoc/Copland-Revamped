# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-7 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB7-REPORT`  
**Date:** 2026-12-07  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC; checked by the full CST on `pm7500`, Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`). Native reference: System 7.5.5 on the emulated Power Mac 7500 (reference run `20261201_222709`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime). Evidence images are scratch builds of the comparison image with the test programs installed (`build/compare/scratch/p49_programs.img`, `p50_programs.img`).  
**Status:** **FAILURE FBB-7 DISSECTED & CLEARED (`VERIFIED` on scratch image `p50`); IN THE PROMOTED B3 IMAGES OF 2026-12-07** (full CST PASS on all current builds, [FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md) §4.1). ResEdit 2.1.3 opens the 7.5.5 "System Copy" and shows every type name and list entry, as on 7.5.5.

**Failure-series note:** FBB-7 belongs to the FBB sub-series of the Beta F-Series. It is a native font-system bug in D11E4 that a 68K program triggers. The owner chose the fix (option 1, "keep the old record") and gave the number on 2026-12-07.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** With the ResEdit refNum shim (p49, see §3), ResEdit opens files. But with the 7.5.5 "System Copy" open, it draws no text: the type names and list entries are missing. 7.5.5 shows them.

- With a file that holds no fonts, ResEdit draws normally (control run `20261207_023417`). So its file access works, and the fault is in the font system.

**Root cause (`VERIFIED`, trace run `20261207_024118`).**

- Opening a file that holds fonts registers them (`FMRegisterFontsInFile` → `FontObjectsBundle` `FORegisterFontsInFile`).
- For a family that already exists (Geneva, Chicago …), `NewFontFamilySet` builds a larger family-set record. It then **frees the replaced record** (`bl MemDbgDisposeVariable`).
- Every process's font results still cache a pointer to the old record. `Fonts` `FRGetFontRec` reads `fontResult[0x34]`, the family set, and `[0x33]`, its index, and calls `GetFONDReferenceFontRec` on them.
- Lookups through the freed record find no font, so the text is not drawn.
- D11E4 resets the current process's font cache when a font file is **closed**, but not when one is **opened**. The caches are per process, so other processes keep the stale pointer either way.

**Fix (owner option 1, 2026-12-07).** In `NewFontFamilySet` (code `+0x8B54`), the free call and the TOC reload after it become two `nop`s. The replaced record stays valid. Each time such a file is opened, a few dozen bytes per duplicate family are leaked, until restart.

**Result (`VERIFIED`, run `20261207_025046`, scratch `p50`).**

- ResEdit opens "System Copy" and shows every type name and list entry, exactly like the 7.5.5 reference, and quits cleanly.
- The font errors and CoreResources panics are gone.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Fragments (`VERIFIED`)

| Fragment | SHA-256 (D11E4 original) | Function / code offset |
| --- | --- | --- |
| `System Libraries:FontObjectsBundle` | `3695f54e541f056aa4d757276531b21a126a1c7cc6043e68b7d0fe6d7460d332` | `FORegisterFontsInFile`, `NewFontFamilySet` (free at `+0x8B54`: `48005895 80410014` = `bl MemDbgDisposeVariable; lwz r2,20(r1)`) |
| `System Libraries:Fonts` | (read in Ghidra, not patched) | `_eFRGetFontRec` (asserts `FontResultRoutines.c` lines `0x245`/`0x246`), `GenerateFontResult`, `WTFillWidthTableViaOFA` |

`FMRegisterFontsInFile` (`Fonts`) only forwards to `FORegisterFontsInFile`. The family sets are kept in `FontObjectsBundle`.

### 2.2 Trace (`VERIFIED`, run `20261207_024118`, A-06 ResEdit scenario, scratch `p49`)

Entry and return tracing of `FORegisterFontsInFile`, `NewFontFamilySet`, `FOUnregisterFontsInFile` and `GetFONDReferenceFontRec`, with arguments, gave:

| Event | Count |
| --- | --- |
| `FORegisterFontsInFile` calls | 34 |
| `NewFontFamilySet` calls | 38 |
| `FOUnregisterFontsInFile` calls | 4 |
| `GetFONDReferenceFontRec` calls | 1,553 |
| of these, through a family-set record already freed by `NewFontFamilySet` | **162** (151 while the file was open, 11 after it was closed) |

Unregistering refreshes the current process's cache; registering does not.

### 2.3 Disproven or ruled-out hypotheses

- **ResEdit's file access (`DISPROVEN` as the cause).** It draws normally with a font-free file (`20261207_023417`).
- **A refresh in the current process only (`ruled out` as a fix).** The font results are cached per process, so the owner was offered a cache reset across every process as option 2 (about a day, no leak). She chose option 1.

## 3. Code, Shim, or Patch Changes

- **`tools/image-analysis/b2s_golden_patcher.py`**, applied with `--classic-compat`:
  - Constants: `FONTOBJECTS_PATH`, `FONTOBJECTS_SHA256`, `FONTOBJECTS_FREE_SITE = 0x8B54`, `FONTOBJECTS_FREE_OLD = 4800589580410014`, `FONTOBJECTS_FREE_NEW = 6000000060000000`.
  - Functions: `fontobjects_keep_family_set_pef` and `install_fontobjects_keep_family_set`. Patch ID `FontObjectsBundle-NewFontFamilySet-keep-replaced-set`.
  - Output `1bc60fdb4fbaae71c38be2f23849149fbfaa43f8fe328a5fd71247e23d329dfe`, byte-identical to `p50` (`VERIFIED`).
- **Same ResEdit work, in the Blue Box R1 library** (`source/copland/system/blue_box_68k_exception_vectors.c`, `InstallResourceRefNumIO`; owner option 1 of 2026-12-06 evening): a read-only shim for Resource Manager refNums in 68K `_GetEOF`, `_GetFPos`, `_SetFPos` and `_Read`. Without it, ResEdit reported "Error getting/setting end of file. [-51]".
  - Each trap gets a 68K stub that calls D11E4's own routine first.
  - Only on `rfNumErr` (−51) from a synchronous call does the stub run `_GetFCBInfo` in the application's context.
  - The native routine then opens the same resource fork read-only for that one operation (p49, run `20261207_003303`).
  - The tracked canonical PEF is `config/pef/canonical/68kExceptionVectors.pef` `2dddd6dd…` (was `520d0b5e…`).
- **Unit tests:** `FontObjectsKeepFamilySetTests`.

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261207_003303` | `pm7500`, `p49` | ResEdit opens a file | no `-51` error | **PASS** (text missing with fonts) |
| `20261207_023417` | `pm7500`, `p49` | control: font-free file | text drawn | **PASS** |
| `20261207_024118` | `pm7500`, `p49` | font trace | 162 lookups through freed records (§2.2) | cause `VERIFIED` |
| `20261207_025046` | `pm7500`, `p50` | ResEdit opens "System Copy" | all type names and list entries, as 7.5.5 (`20261201_222709`); clean quit; one `pnPixPat` assert at quit, also present on the promoted images | **PASS** |
| `20261207_084749` (A-01) | `pm7500`, `p58` (includes p50) | all seven programs | 0 task halts | **PASS** |
| CST batch | staged `pm7500`, `pmg3dt`, `pm7100` | full CST | `20261207_093753`, `093943`, `094132` ([FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md) §4.1) | **PASS** ×3 |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: ResEdit section (FBB-7). History: Stage 37. Progress: `current-status.md`, `development-log.md` (2026-12-07). Index: `documentation/README.md`. `CHANGELOG.md` (Unreleased, 2026-12-07).
- Related: [FBB-8 Deep Dive](Copland_B3_Failure_FBB8_Deep_Dive.md), [FBB-9 Deep Dive](Copland_B3_Failure_FBB9_Deep_Dive.md).
- **Known cost:** the leak described in §1, until restart.
- **Open:** in the A-06 run, the list window opened RECT where the test typed STR#. This is the harness's typing speed (the type-select times out on the emulator), not ResEdit (`STRONGLY SUPPORTED`).
