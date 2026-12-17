# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-10 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB10-REPORT`  
**Date:** 2026-12-08  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) under DingusPPC; also checked on the Beige G3 (`pmg3dt`). Native reference: System 7.5.5 (Disinfectant 3.7.1 full scan completes).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime). Evidence images: promoted goldens `83b9a155…` (`pm7500`) / `38e47c13…` (Gossamer); staged `st_pm7500_shadow.img` `a5d21015…`, `st_gossamer_shadow.img` `98364cb4…`; release candidates `st_pm7500_b3c.img` `aa291f15…`, `st_gossamer_b3c.img` `055017bc…`.  
**Status:** **FAILURE FBB-10 CLEARED on the staged images (`VERIFIED`)**; it goes into the goldens at the next promotion, after the full CST on all current builds. Fix approved by the owner on 2026-12-08 ("Go ahead with the Disinfectant fix."). She gave the number FBB-10 the same day.

**Update (2026-12-17):** promoted. The FBB-11 release candidates, which carry the FBB-10 fix, became the final B3 golden images on 2026-12-08 ([Chronological History](../research/Copland_Project_Chronological_History.md), Stage 41; [FBB-11 deep dive](FBB-11_macdraw-cancel-stack.md) §4, image check). This status line is kept as written on its date.

**Failure-series note:** FBB-10 belongs to the FBB sub-series (68K-runtime failures) of the Beta F-Series. It was found by the B3 closure pass (A-09) on 2026-12-08.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** On `pm7500`, Disinfectant's full scan stops partway with "error of type 1" (nub `0x044d`, vector `0x0300` data access, about 220 s into the run): runs `20261208_000320` and `20261208_014340`, 2 of 2. On `pmg3dt` the same scan passes (run `20261208_013218`, 963 files). The 7.5.5 references complete the scan.

**Cause (`VERIFIED`).** D11E4's `Resources` library builds every open file's classic in-memory ("shadow") resource map as an almost empty 0x38-byte block:
- `typeListOffset` = 0 and `nameListOffset` = 0;
- an uninitialised 16-byte header copy.

On 7.5.5 the in-memory map is the file's real map, with `typeListOffset` 28. Disinfectant walks the map chain itself from `TopMapHndl`. It takes the uninitialised header (heap fill `0xBBBB`) as the type count and scans heap memory for `'WDEF'`. Whether that scan meets a stray match, and then faults, depends on heap layout (`STRONGLY SUPPORTED`). That explains why `pmg3dt` and the images before the ResEdit refNum shim pass: the shim only shifts the layout.

**Fix.** 14 words in `Resources` `NewFile`, rewritten in place (no size change). Each shadow map becomes a valid empty map: `typeListOffset` 28, `nameListOffset` 30, type count − 1 = −1, and the header copy zeroed. Golden patcher step `install_resources_shadow_map` (under `--classic-compat`, after D5).

**Result (`VERIFIED`).** A-09 completes on both machines with the fix: "963 total files, 1 error, 0 total infected files" (`pm7500`) and 962 files with the same result (`pmg3dt`). The one error is D11's damaged Osaka fork in Apple's own archive. A-06 ResEdit is unchanged.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Bisection over local candidates (`VERIFIED`)
| Image | Run | A-09 on `pm7500` |
| --- | --- | --- |
| `af44b020…` | `20261208_033146` | PASS |
| `p40` | `20261208_033944` | PASS |
| `p49` | `20261208_034657` | FAIL |
| `cd70858f…` | `20261208_032738` | FAIL |

The only file that differs between `p40` and `p49` is `68kEnvironment:68kExceptionVectors`, which carries the ResEdit refNum shim (owner Option 1, 2026-12-06).

### 2.2 The shim's own code is ruled out (`DISPROVEN` as the cause)
- A trace build of `68kExceptionVectors` logged no call of the shim's native slow path before the fault (run `20261208_040154`).
- Installing only the `_Read` stub (run `20261208_043834`) or only the other three stubs (run `20261208_044242`) crashes the same way.
- Changing the stub's final `tst.w d0` to `ext.l d0` (run `20261208_041305`) does not help.

### 2.3 The fault (`VERIFIED`, register-relative halt capture, runs `20261208_045258`, `20261208_045808`)
- Register map of the 68K emulator at the halt: r1 = A7, r8–r15 = D0–D7, r16–r22 = A0–A6, r24 = PC, r27 = next opcode.
- 68K PC `0x03E4D338`: `tst.l (a4)` with A4 = `0xF6F6F6F6`, in Disinfectant's own code (the byte pattern occurs once in the program image).
- Disinfectant's lookup routine walks the in-memory map chain from `TopMapHndl` (`$A50`) to the map whose refNum equals `CurMap` (`$A5A`). It reads that map's `typeListOffset` (+24), scans the type list for `'WDEF'` and indexes the reference list. The caller then reads the resource handle from the reference entry.

### 2.4 The map at the fault (`VERIFIED`)
The top map, refNum 247 (the file being scanned), is a 0x38-byte block:

| Offset | Content |
| --- | --- |
| +0..+15 | header copy, uninitialised (`0xBB` fill) |
| +16 | next map |
| +20 | refNum |
| +22 | attributes 0 |
| +24 | `typeListOffset` = 0 |
| +26 | `nameListOffset` = 0 |
| +28 | `0xFFFF` (an empty type list's count − 1) |

Disinfectant reads the type count at map + `typeListOffset` = map + 0, which is the `0xBBBB` fill: 48,060 types.

### 2.5 Source in D11E4 (`VERIFIED`, `System Libraries:Resources` `de4ebde4…`, Ghidra)
- `NewFile` (code `+0xA688`) allocates the shadow map with `NewHandleSys(0x38)`. It stores refNum (+0x14), next = 0, attributes 0, `typeListOffset` = 0 (`+0xA9CC sth r11,0x18`), `nameListOffset` = 0 (`+0xA9DC sth r11,0x1A`) and `0xFFFF` (+0x1C). It never sets the header copy.
- D11E4's own users of the shadow map, `RsrcShadow_Check`, `RsrcShadow_DoubleCheck` and `RecreateShadow`, read only the next-map field. So a valid empty map changes nothing for Copland's code.

### 2.6 Why only some machines and images (`STRONGLY SUPPORTED`)
The scan of 48,060 "types" reads past the block into whatever follows in the system heap; the fault needs a stray `'WDEF'` match and then a bad reference. Heap layout differs between machines (`pmg3dt` passes) and between images (the shim's extra code shifts it). No run reproduced the fault with the fix in place.

### 2.7 Early-boot kernel fault seen once (`STRONGLY SUPPORTED` unrelated)
The first prototype run (`20261208_050511`) never reached the Finder: `Unhandled non-task exception at 0xC0018594, task 'strt'`. The same fault was seen once before the patch existed (run `20261202_212026`). It is a sporadic boot fault, not caused by this change.

## 3. Code, Shim, or Patch Changes

- **`tools/image-analysis/b2s_golden_patcher.py`:**
  - constants `RESOURCES_D5_SHA256`, `RESOURCES_SHADOW_STORES` (`0xA9C0`), `RESOURCES_SHADOW_OLD` and `RESOURCES_SHADOW_NEW`;
  - `resources_shadow_map_pef()`, which accepts only the D11E4 original or its D5 form and checks the 14 words at the site;
  - `install_resources_shadow_map()` (step id `A09-Resources-NewFile-valid-empty-shadow-map`), called under `--classic-compat` after the D5 step.
- **The 14 words** at `Resources` code `+0xA9C0…+0xA9F4`:
  - `lwz` ×3 load the map;
  - `li r12,28; sth r12,0x18(r10)`;
  - `li r12,30; sth r12,0x1A(r10)`;
  - `li r12,-1; sth r12,0x1C(r10)`;
  - `stw r11(=0)` at +0, +4, +8, +12;
  - `nop`.
- **Data fork hashes:** `565643b3…` (after D5) → `5103af73…`. Size unchanged.
- **Unit tests:** `tests/unit/test_b2s_golden_patcher.py` `ResourcesShadowMapTests`: refuses an unknown `Resources`; the replacement has the same length and does not change `r11` (still 0 for the header stores); the real fragment, original and after D5, is accepted and patched.
- **Rationale:** the smallest change that makes D11E4's shadow map what 68K programs expect, without changing D11E4's own shadow-map logic. An alternative (a real copy of each file's map) was not needed for any tested program.

## 4. Verification Matrix

| Run | Machine | Image | Check | Evidence | Result |
| --- | --- | --- | --- | --- | --- |
| `20261208_000320`, `20261208_014340` | `pm7500` | promoted `83b9a155…` | A-09 | "error of type 1", nub `0x044d` vector `0x0300` | **FAIL** (baseline) |
| `20261208_013218` | `pmg3dt` | promoted `38e47c13…` | A-09 | 963 files, completes | PASS (baseline) |
| `20261208_050834` | `pm7500` | scratch prototype | A-09 | "963 total files, 1 error, 0 total infected files" | **PASS** |
| `20261208_051913` | `pmg3dt` | scratch prototype | A-09 | "962 total files, 1 error, 0 total infected files" | **PASS** |
| `20261208_051204`, `20261208_052218` | `pm7500`, `pmg3dt` | scratch prototype | A-06 ResEdit System Copy | type icons shown, nub messages as baseline | **PASS** |
| `20261208_101938` | `pm7500` | staged `a5d21015…` | A-09 | 963 files, 1 error (Osaka), 0 infected, no unhandled exception | **PASS** |
| `20261208_102246` | `pmg3dt` | staged `98364cb4…` | A-09 | 962 files, same result | **PASS** |

- **Build check (`VERIFIED`):** with the new step disabled, the canonical build command reproduces the promoted goldens byte for byte. With it enabled, a file-hash diff against the promoted goldens shows 1 of 648 files changed on each image: the `Resources` data fork.
- **Screenshots:** the A-09 runs' `screenshots/` (scan summary windows) under `build/compare/runs/<run>/` and `screenshots/2026-12-08/`.
- **Still to come:** the full CST on all current builds (`pm7500`, `pmg3dt`, `pm7100`) with FBB-10 and FBB-11 in the images (owner, 2026-12-08: the batch must include both fixes).

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: B3 Native Comparison, closure-pass notes (FBB-10). History: next Stage. Progress: `current-status.md`, `development-log.md` (2026-12-08). Index: `documentation/README.md`. `CHANGELOG.md`. ADR-0010 (owner decision 3).
- **Related, not part of FBB-10:**
  - D10: Disinfectant's disk popup is drawn as text; a known difference (owner, 2026-12-04).
  - D11: Osaka's resource fork is damaged in Apple's own archive; not a defect.
- **Open (`UNKNOWN`):** other programs that walk the classic map chain have not been surveyed; with valid empty maps they now see "no resources" for files whose real map lives only in the native Resource Manager. A program that needs the real entries would need a fuller shadow (a copy of the map). None of the tested programs does.
