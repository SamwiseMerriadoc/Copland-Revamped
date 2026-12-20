# Copland D11E4 Beta B4 "Appalachia" — All Current Builds Failure F-33 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F33-REPORT`  
**Date:** 2026-12-19  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the fix test. The crash was seen on all three current builds (`pm7500`, `pmg3dt`, `pm7100`) on 12-18; the defect is in machine-independent D11E4 code (`CoreResources`).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). Evidence images: a scratch copy of the then-`pm7500` golden with the program copied in (`build/b4_defects_20261219/apu/src_copy.img`, `fb077e79…`, `CoreResources` `cb7c28c4…`) and the same image with the fixed `CoreResources` (`apu/f33_after.img`, `75744610…`, `CoreResources` `94f44b03…`). Promoted goldens: `pm7500` `96f4614d…`, Gossamer `b9917d6f…`, `pm7100` `1126d895…`.  
**Status:** **FAILURE F-33 DISSECTED & CLEARED LIVE (`VERIFIED`)** — opening Apple Printer Utility-PPC stopped the whole system: D11E4's resource server reads every opened file's `'lang'` resources as Copland language descriptors and follows offsets in them unchecked, and this program's own `'lang'` 128 is a Japanese font table. A bounds check before the walk now treats such a file as unlocalized. Promoted 2026-12-19 after a full CST PASS on all current builds.  

**Failure-series note:** the owner gave the number and chose the fix (option a, "validate `'lang'`") on 2026-12-19. The dissection was recorded first, unnumbered, in [PPC Testers §3](../research/findings/PPC_Testers_2026-12-18.md#3-apple-printer-utility-ppc-system-crash), which holds the full bisect tables.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Opening the program "Apple Printer Utility-PPC", or any document in its folder, ends with `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest` (`TCoreServer.cp` line 359), then a `MACS` stack overflow, a `DeviceManagerServer.c` assert and "Page fault at unsuitable execution level". Seen 5 of 5 times in the 12-18 launch batches on all three builds and 3 of 3 on fresh boots; the Finder stays in front with its File menu title highlighted. In the same-day baseline (run `20261219_203859_f33before_pm7500`) the open step logged 16 nub events, among them the panic and `Unhandled non-task exception at 0xC022C4EC, task 'MACS', type kStackOverflowException`; the run verdict is `FATAL_EXCEPTION`.

**Root cause (`VERIFIED`, register capture plus disassembly).**
1. When any resource file is opened, `DetermineLocalization` (`CoreResources`, code+0xB164) counts its resources of type `'lang'` and reads each as a Copland language descriptor (`LNGLanguageDescriptor`).
2. `LNGRestartResourceIterator` (in `LanguagesBoot`, the second fragment in `CoreResources`' data fork) walks offsets taken from that descriptor with no bounds check.
3. The printer utility's `'lang'` 128 (105 bytes, attributes `0x24`) is the program's own Japanese printer font table, so the server follows offsets made of ASCII text, faults, and nothing catches the exception.

So this is a D11E4 incompatibility: Copland gave the resource type `'lang'` a system meaning that older programs had used for their own data. Other programs with a private `'lang'` resource are expected to fail the same way (`HYPOTHESIS`; only this one was tested).

**Fix (`VERIFIED`).** A 28-word check appended to `CoreResources`' code runs after each `'lang'` read: if the walk's first offsets do not fit inside the resource, both buffers are freed and the file takes D11E4's own "no `'lang'`" path (unlocalized). With the fix the program starts and shows its own alert ("AppleTalk is currently off…"), with no nub events (run `20261219_204130_f33after_pm7500`). **Limits:** only the restart's reads are checked; a resource that passes is iterated as D11E4 does it. No genuine D11E4 file has a `'lang'` resource (`STRONGLY SUPPORTED`, §2.4), so the accepting path has not met a real Copland descriptor.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

All on `pm7500`, each run from a fresh golden copy with one variant of the program (details and every run ID in [PPC Testers §3](../research/findings/PPC_Testers_2026-12-18.md#3-apple-printer-utility-ppc-system-crash)):
- **"The Read Me is the trigger."** `DISPROVEN` (run `20261218_151728_pm7500_rmtest`): the Read Me alone in another folder opens with the normal "could not be opened" alert; the program alone in its folder crashes.
- **"A bundle resource (`BNDL`, `FREF`, `open`, `kind`) is the trigger."** `DISPROVEN` by the removal bisect: removing `open` + `kind` or the second `BNDL` still crashes (`20261219_163058`, `20261219_163323`); removing **`'lang'` alone** stops it (`20261219_165238`).
- **"The preload attribute is the trigger."** `DISPROVEN`: with the preload bit cleared (attributes `0x20`) it still crashes (`20261219_174400`).
- **"The type alone, or the bytes alone."** `DISPROVEN`: the same bytes under the type `lanX` do not crash (`20261219_175429`), and type `'lang'` with its bytes zeroed does not either (`20261219_175651`). Something looks the resource up by type and then reads its contents.
- **"D11E4 does not treat `'lang'` specially."** `DISPROVEN`: a first code search missed MrC's `lis`/`addic` form of the constant (§2.2).

### 2.2 The Call Chain (`VERIFIED`)

Run `20261219_175926_apu_cap_pm7500` armed the halt capture before opening the program. The halted task is the resource server; its stack, from the bottom: `CallInContext` → `ServerAcceptRunner` → `TServer::ProcessMessage` → `TCoreServer::HandleRequest` → `TCoreServer::HandleContainerCall` → `OpenResFileCommon` → `LocalizeContainerRef` → `EstablishLocalization` → `TLangContainer::InitLangContainerCommon` → `TLangContainer::InitLangResourceData` → `LNGCreateResourceIterator` → `MemDbgNewFixed`, PC in `LNGRestartResourceIterator`. `CoreResources`' code base in that boot was `0xC00DD2A0` (`EstablishLocalization` at code+0xAF7C = `0xC00E821C`, as captured).

### 2.3 `DetermineLocalization` (`VERIFIED`, disassembly)

Fragment `:Mac OS Folder:System Libraries:CoreResources`, D11E4 original SHA-256 `cb7c28c4faa4d5e1…` (the goldens before this fix carried it unchanged), 164,800 B. Its data fork holds two PEF containers (`cfrg` member 0, `CoreResources`, 164,352 B; member 1, 448 B, at file offset `0x28200`). Member 0's code section is at file offset `0x12A0`, 0x24EFF bytes long (it ends unaligned).
- The type `'lang'` is built with `lis r4,0x6C61` / `addic r4,r4,0x6E67` at code+0xB1AC, +0xB248 and +0xB4E8.
- **code+0xB48C `lwz r3,316(r1)`, +0xB490 `lwz r3,16(r3)`**: after a `'lang'` resource has been read, its buffer pointer is loaded (316(r1)) and the walk starts. The resource's size is at 312(r1); the array of resource IDs at 408(r1).
- **code+0xB1D0 `lwz r3,504(r1)`, `li r4,0`**: D11E4's own path for a file with no `'lang'` resource: `SetLangContainer(this, 0)`, then the function returns −192. It uses `r29` as 0.
- **code+0x1AC4** is the local `Alloc_Free` (prologue `mflr r0`, `7C0802A6`).

### 2.4 No Genuine D11E4 File Has a `'lang'` Resource (`STRONGLY SUPPORTED`)

A byte scan of the resource-type lists of the golden's files found no `'lang'` type; D11E4's `Locales` files keep their data in `lobj` and `ldfl` resources (scratch script `build/b4_defects_20261219/f33/lang_dump.py`). So on the goldens the only `'lang'` resources the server meets come from programs. Not checked: every 3rd-party program that uses a `'lang'` resource for its own data.

## 3. Code, Shim, or Patch Changes

**One binary patch, in the image builder; no change to our C99 OS modules.**

- **New `goldenpatch` op `coreresources_lang_check`** (`tools/host/goldenpatch/stage4b.c`, lines 3257–3374), run after `devices_dctl_range` (F-31):
  - Refuses any `CoreResources` but the D11E4 original `cb7c28c4…`, and checks the anchor words: `8061013C 80630010` at the site, `806101F8 38800000` at the no-`'lang'` path, `7C0802A6` at `Alloc_Free`.
  - Pads the code section to a word (1 byte) and appends a 28-word stub at code+0x24F00, then zeros to a multiple of 16: the code section grows from 0x24EFF to 0x24F7F bytes (+128 B, with the pad and zero words); the data section moves from file offset `0x261A0` to `0x26220`.
  - Replaces the word at code+0xB48C with `b` to the stub (`48019A74`).
  - The stub (B = the resource, n = its size): `n ≥ 0x34`; if the word at B+0x28 is 0, there is nothing to walk; otherwise p = 0x2C + the word at B+0x30, and `p < n`, `n − p ≥ 0x1C`, `u16(B+p+0x18) + 10 ≤ n − p` and `u16(B+p+0x1A) ≤ n − p` must all hold. Good: the replaced `lwz` is redone and the code returns to +0xB490. Bad: `Alloc_Free(B)`, `Alloc_Free(id array)`, `li r29,0`, branch to +0xB1D0.
  - **New helper `install_member_growth`** (lines 3216–3255): grows any `cfrg` member and shifts the members after it (here member 0 grows to 164,480 B; member 1 moves to `0x28280`). The frozen Menus copy it was taken from (`install_menus_growth`, FBB-5) is unchanged.
  - Result: `CoreResources` `94f44b03ec497d5f…`, 164,928 B. It fits the data fork's existing allocation: the op refuses to grow a fork past it, and did not refuse.
- **Counts and pins:** as in [F-31](F-31_pm7100-disk-copy-dctl-range.md) §3 (52 ops on `pm7500`, 65 on Gossamer; golden pins `96f4614d…`).
- **Disassembly of the promoted file** (`build/b4_defects_20261219/rule6/CoreResources_after.pef`, extracted from a scratch copy of the promoted `pm7500` golden): the branch at +0xB48C, the stub at +0x24F00 to +0x24F6C, its return to +0xB490, `bl` to +0x1AC4 twice and its branch to +0xB1D0, as described.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | RAM | Flags | Log signature | Screenshot | Verdict |
|---|---|---|---|---|---|---|---|
| `20261219_203859_f33before_pm7500` | `pm7500` | `apu/src_copy.img` `fb077e79…` (`CoreResources` `cb7c28c4…`) | 128 MB | interactive driver, debugger host attached | open step: 16 nub events incl. `CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest` (`./Server/TCoreServer.cp`, line 359) and `Unhandled non-task exception at 0xC022C4EC, task 'MACS', type kStackOverflowException`; run `FATAL_EXCEPTION`, 48 events | `screenshots/2026-12-19/20261219_203859_cmp_20261219_203859_f33before_pm7500/cmp_apu_2.png` | **FAIL (baseline)** |
| `20261219_204130_f33after_pm7500` | `pm7500` | `apu/f33_after.img` `75744610…` (`CoreResources` `94f44b03…`, both forks) | 128 MB | the same | 0 nub events; run `SURVIVED` | `…/20261219_204130_cmp_20261219_204130_f33after_pm7500/cmp_apu_2.png`: the program's own alert "AppleTalk is currently off. The Apple Printer Utility cannot communicate with printers unless AppleTalk is on…" | **PASS** |
| `20261219_165238` (12-19 bisect) | `pm7500` | golden copy, program without `'lang'` 128 | 128 MB | — | no panic; the same alert | see [PPC Testers §3](../research/findings/PPC_Testers_2026-12-18.md#3-apple-printer-utility-ppc-system-crash) | **REFERENCE** |
| `20261219_205923_cst_pm7500_all` | `pm7500` | promoted `96f4614d…` | 128 MB | `run_cst.py --image` | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_205923_cst_pm7500_all/` | **PASS** |
| `20261219_210115_cst_pmg3dt_all` | `pmg3dt` | promoted `b9917d6f…` | 128 MB | the same | `VERDICT PASS`, 15 results, 0 unexpected | `screenshots/2026-12-19/20261219_210115_cst_pmg3dt_all/` | **PASS** |
| `20261219_210306_cst_pm7100_all` | `pm7100` | promoted `1126d895…` | 128 MB | the same | `VERDICT PASS`, 13 results (CST-01/02 N/A), 0 unexpected | `screenshots/2026-12-19/20261219_210306_cst_pm7100_all/` | **PASS** |
| `make check` | host | — | — | — | 34/34 CTest, equivalence 18 identical, 0 broken links, `EXIT=0` (`build/b4_defects_20261219/make_check_promotion2_20261219.log`) | — | **PASS** |

- **On `pmg3dt` and `pm7100` the program was not re-run with the fix.** The code is machine-independent and the CST passes there (`STRONGLY SUPPORTED`).
- **Promotion:** with F-31, under the owner's standing approval of 2026-12-19; fallbacks `*.pre_b4b1.img` (see [F-31](F-31_pm7100-disk-copy-dctl-range.md) §4).
- **End users** get this fix only through a new Golden Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-33; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md) (the promotion, with F-31); the December [development log](../history/development-log/2026-12.md); [PPC Testers](../research/findings/PPC_Testers_2026-12-18.md) §3 and §7.
- **Same class, still open:** [F-34](LEDGER.md) (MacBench), where D11E4's font registration follows an unchecked offset in a program's private `FOND` resource: another system parser that trusts data in every file it opens. A first fix for F-34 in the same style did not take effect (2026-12-19) and is being traced again.
- **Suggested test:** a resource-fuzzing test that opens files carrying malformed or private resources of the types D11E4 parses on open (`'lang'`, `FOND`, …) on all three builds.
- **Next failure:** none isolated from F-33.
