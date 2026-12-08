# Copland D11E4 Beta B3 — High-RAM Failure F-29 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F29-REPORT`  
**Date:** 2026-12-07  
**Target Platform:** DingusPPC machines with more than ~600 MB of RAM: `pm7500` model rows 7500/100 and 8500/120 at 1024 MB, 9500/120 at 1024 and 1280 MB, Beige G3 (`pmg3dt`) at 768 MB. Not reachable on NuBus/PDM machines (264 MB maximum)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"; KernelCore `8181a099…` original, `c254b84d…` patched)  
**Status:** **FAILURE F-29 DISSECTED AND CLEARED LIVE (`VERIFIED`)** — numbered by the owner on 2026-12-07; fix ("raise the maximum", value left to the project) in `b2s_golden_patcher.py --classic-compat` for every image; full CST on all current builds PASS with the updated emulator patch (`88503546…`): `20261207_222520` (`pm7500`), `20261207_222714` (`pmg3dt`), `20261207_222904` (`pm7100`), CST-15 included, UNEXPECTED 0; **promoted**  

---

## 1. Executive Summary

**Symptom (VERIFIED).** Once F-28 is fixed, a PCI Power Mac with 1024 MB or more of RAM still does not
boot. Early in File Manager start-up the nub receives the 0x0451 DebugStr
`CreateFSLock: CreateLock returned error.` (7500/100 at 1024 MB, run `20261207_185717`; 9500/120 at
1280 MB with a 65,536 maximum, run `20261207_193110`), and the boot does not reach the Finder.

**Root cause (VERIFIED).** The File Manager cache (`FSCommon` `InitCacheModule`) is sized from physical
RAM and gives every buffer header its own lock. Each lock is a kernel event group, and each event group
takes one ID from KernelCore's `'EVNT'` ID category. KernelCore creates that category with a maximum of
**32,767** IDs. At 1024 MB the cache needs more, `CreateID` finds the category full and returns −108
(`memFullErr`), and `CreateLock` fails. Live reads of the category at the failure show count = maximum
(0x7FFF at 1024 MB; 0x10000 with the experimental 65,536 maximum at 1280 MB).

**Fix (owner decision 2026-12-07: number F-29, "raise the maximum", value entrusted to the project).**
One instruction in KernelCore: the `CreateIDCategory('EVNT', …)` maximum `li r4,32767` → `lis r4,2`
(**131,072**). A 1280 MB boot (the measured ceiling of D11E4's address layout, F-28 §2.5) uses
**67,840** IDs at the end of start-up, so the new maximum leaves almost 2× headroom (VERIFIED,
run `20261207_214735`). The change costs no memory up front: the maximum only bounds how far the ID
table may grow. It is applied to every image, including the NuBus 7100 image, where it is inert.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

| Hypothesis | Test | Result |
|---|---|---|
| The 1024 MB failure is still F-28 (early kernel pool) | F-28 candidate with 4+4 MB buffers at 1024 MB (`20261207_185717`) | Different signature: `CreateFSLock: CreateLock returned error.`, no `No kernel stacks` message (DISPROVEN) |
| The pools' 10 MB growth cap (`MemCreateAllocator` 0xA80000) runs out | Tests F (kernel pool cap → 0x2080000, `20261207_191207`) and G (both pools, `20261207_191956`) | Same `CreateFSLock` failure (DISPROVEN) |
| A 65,536 maximum is enough for every supported size | Test H (`lis r4,1`) at 1280 MB on the 9500 (`20261207_193110`) | Category full again at 0x10000 (`20261207_193728` live read) (DISPROVEN) |

### 2.2 Call chain (`VERIFIED`)

Captured with `--capture-assert-context` on the `CreateFSLock` DebugStr (runs `20261207_191002`,
`20261207_191831`, `20261207_192703`, 7500/100 at 1024 MB, F-28 test-D image):

`FSDispatchMain → InitLibraries → InitCacheModule → CreateBufferHeaders → FillPageWithHeaders →
CreateFSLock` (FSCommon `d77e5afe…`) → `CreateLock` (Synchronization `8a64dbed…`) → `CreateEventGroup`
→ KernelCore `_scCreateEventGroup` (code 0xB684) → `CreateID` (code 0x199F0).

- The error word saved at 56(r1) of `CreateFSLock`'s frame (0x63B25D04) reads **0xFFFFFF94 (−108)**
  (run `20261207_191831`, read `0x63b25d00`: `c4029764 ffffff94 …`).
- `CreateID` returns −108 when the category's count has reached its maximum.
- `InitCacheModule` sizes the cache from physical RAM (and checks it is allocating from the resident
  pool), so the number of locks grows with RAM.

### 2.3 The `'EVNT'` category and its maximum (`VERIFIED`)

- KernelCore (`8181a09947a4855c…`, D11E4 original) creates the category at static 0x1000B580:
  `CreateIDCategory('EVNT' 0x45564E54, max, initial 256)`; the maximum is loaded at code offset
  **0xB594** (Ghidra 0x1000B594) by `li r4,32767` (`38807FFF`). `CreateIDCategory` is code 0x19DD0.
- The category record is reached through the TOC-relative global at runtime 0xC4030938
  (`**0xC4030938`). Three live reads of its first 40 bytes:

| Run | Maximum built in | RAM | Count (+8) | Max (+0xC) | Index mask (+0x10) | Index bits (+0x14) | Generation mask (+0x18) |
|---|---|---|---|---|---|---|---|
| `20261207_192703` (at the failure) | 32,767 | 1024 | 0x7FFF | 0x7FFF | 0x7FFF | 15 | 0xFFFF8000 |
| `20261207_193728` (at the failure) | 65,536 | 1280 | 0x10000 | 0x10000 | 0xFFFF | 16 | 0xFFFF0000 |
| `20261207_214735` (SUITE BEGIN, booted) | 131,072 | 1280 | **0x10900 (67,840)** | 0x20000 | 0x1FFFF | 17 | 0xFFFE0000 |

  The field names are inferred from how the values change with the maximum (STRONGLY SUPPORTED); count
  and maximum are VERIFIED by the failures they predict. `CreateIDCategory` derives the index width from
  the maximum, so 131,072 IDs use 17 index bits and leave 15 generation bits.

### 2.4 How many IDs each RAM size needs (`STRONGLY SUPPORTED`)

At 1280 MB the booted system holds 67,840 event IDs, about 53 per MB of RAM. Scaling linearly
(HYPOTHESIS for the exact slope; consistent with every run):

| RAM | Estimated IDs | Old maximum 32,767 | Observed |
|---|---|---|---|
| 512 MB | ≈ 27,100 | fits | 7500 at 512 MB boots without F-29 (`20261207_185605`) |
| 768 MB | ≈ 40,700 | full | Beige G3 at 768 MB boots with F-29 (`20261207_221304`); without F-29 it first fails on F-28 (`20261207_220119`) |
| 1024 MB | ≈ 54,300 | full | fails without F-29 (`20261207_185717`); passes with 65,536 (`20261207_192839`) |
| 1280 MB | 67,840 (measured) | full | fails with 65,536 (`20261207_193110`); passes with 131,072 (`20261207_193855`) |

So F-29 matters on every image whose machine can hold more than about 600 MB: the 7500/8500 image
(1024 MB), the Beige G3 image (768 MB) and a future 9500 image (1280 MB).

## 3. Code, Shim, or Patch Changes

**KernelCore (one instruction).** `:System Libraries:KernelCore`, code offset 0xB594 (image offset
0xE8DF04 in the `pm7500` B3 images): `38807FFF` (`li r4,32767`) → `3C800002` (`lis r4,2`, 131,072).
Patched fragment SHA-256 `c254b84dc28ff712…`. Test H used `3C800001` (65,536) and is not adopted.

**Golden patcher** (`tools/image-analysis/b2s_golden_patcher.py`):

| Lines | Change |
|---|---|
| 3060–3081 | F-29 comment, `KERNELCORE_PATH`, `KERNELCORE_SHA256` (pinned D11E4 original), `KERNELCORE_EVNT_MAX_SITE/OLD/NEW`, `kernelcore_evnt_max_pef()` (via `_code_site_patch_pef`: refuses any other KernelCore or unexpected bytes), `install_kernelcore_evnt_max()` |
| 3224 | `build_golden_image`: applied under `--classic-compat` for every image (`pm7500` and `--gossamer`) |

**Unit tests** (`tests/unit/test_b2s_golden_patcher.py`, class `KernelCoreEvntMaxTests`, line 1547):
the new instruction decodes as `addis r4,0,2` = 131,072; an unknown KernelCore is refused; on the locally
extracted D11E4 KernelCore exactly three bytes change at code+0xB594 and a second application is refused.

**7100 builder** (local, `build/pm7100_tools/build_pm7100.sh`): inherits F-29 from the `pm7500` golden and
keeps it (step 8 strips only F-28).

Rationale: raising the maximum keeps D11E4's cache sizing intact and needs no memory up front; capping
the File Manager cache instead was the untested alternative and was not chosen.

## 4. Verification Matrix

All rows: harness hardware probe (`tests/hw_probe/run_hw_probe.sh`), auto-continue LLNub, decline task
exceptions; PCI rows on ROM 9630C68B, Beige G3 on its own ROM. F-28 is applied in every row with
≥ 768 MB.

| Run | Model | Image (EVNT max) | RAM | Log signature | Verdict |
|---|---|---|---|---|---|
| `20261207_185605` | 7500/100 | F-28 test D (32,767) | 512 | `SUITE END pass=3 fail=0` | **PASS** (no F-29 needed) |
| `20261207_185717` | 7500/100 | test D (32,767) | 1024 | `CreateFSLock: CreateLock returned error.` | **FAIL** (F-29) |
| `20261207_192703` | 7500/100 | test D (32,767) | 1024 | live read: count = max = 0x7FFF | **FAIL** (F-29, evidence) |
| `20261207_192839` | 7500/100 | test H (65,536) | 1024 | `SUITE END pass=3 fail=0`, MB=1024 | **PASS** |
| `20261207_193009` | 9500/120 | test H (65,536) | 1024 | `SUITE END pass=3 fail=0` | **PASS** |
| `20261207_193110` | 9500/120 | test H (65,536) | 1280 | `CreateFSLock` DebugStr | **FAIL** |
| `20261207_193728` | 9500/120 | test H (65,536) | 1280 | live read: count = max = 0x10000 | **FAIL** (evidence) |
| `20261207_193855` | 9500/120 | `f28i` (131,072) | 1280 | `SUITE END pass=3 fail=0`, MB=1280 | **PASS** |
| `20261207_200925` | 8500/120 | `f28i` (131,072) | 1024 | `SUITE END pass=3 fail=0` | **PASS** |
| `20261207_214735` | 9500/120 | `f28i` probe image (131,072) | 1280 | SUITE BEGIN read: count 67,840 of 131,072 | **PASS** (headroom) |
| `20261207_215427` | 7500/100 | `sz43` = staged `st_pm7500.img` `83b9a155…` (131,072) | 1024 | `SUITE END pass=3 fail=0`, MB=1024 | **PASS** |
| `20261207_221304` | Beige G3 | `sz32` (131,072) | 768 | `SUITE END pass=3 fail=0`, MB=768 | **PASS** |

TattleTech boot proofs at 1024/1280 MB with F-29 (`20261207_201425_tt_7500_100_1024`,
`201802_tt_8500_120_1024`, `202139_tt_9500_120_1280`) name the machine with 0 task halts (see the F-28
report). Full CST on all current builds with F-29 (promotion gate, VERIFIED): `20261207_222520` (`pm7500`),
`20261207_222714` (`pmg3dt`), `20261207_222904` (`pm7100`): every test PASS, UNEXPECTED 0.

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger (F-29 entry), chronological history (Stage 39), `current-status.md`, `development-log.md`,
  `documentation/README.md` and `CHANGELOG.md` updated together with the F-28 adoption.
- **Promoted (2026-12-07 night):** `pm7500` `83b9a155…`, Gossamer `38e47c13…` and local `pm7100` `4a639a07…`
  carry F-29 (previous images kept as `*.pre_f28.img`).
- **Risk to watch (HYPOTHESIS):** IDs now use 17 index bits instead of 15, leaving 15 generation bits.
  No D11E4 code is known to assume a narrower ID; the full CST passed on all three builds.
- **Next limit:** none isolated below 1280 MB. 1536 MB is out of scope (owner, 2026-12-07; F-28 §2.5).
