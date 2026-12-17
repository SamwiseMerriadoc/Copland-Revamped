# Copland D11E4 Beta B3 — Beige Power Mac G3 (`pmg3dt`) Failure F-25 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-F25-REPORT`  
**Date:** 2026-12-06  
**Target Platform:** Beige Power Mac G3 Desktop (`pmg3dt`, Open Firmware `2.0f1`, PowerPC 750 / Grackle MPC106 / Heathrow / ATI Rage II+), 256 MB (`128+128`)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont" / `copland_b3_piedmont_256mb_gossamer.img` `6d8c77ce…`, built by `b2s_golden_patcher.py --gossamer`)  
**Status:** **FAILURE F-25 DISSECTED & CLEARED LIVE (`VERIFIED`)** — F-22's DBAT3 trampoline was never carried into the golden builder; with it restored, the B3 Gossamer image boots to the Finder at 256 MB with 0 faults, with and without the B2S_Drivers USB driver bound  

---

## 1. Executive Summary

**Symptom.** The promoted B3 Gossamer golden boots at 128 MB, but at **256 MB** (`128+128`) it halts about 5 s after the nub connects:
- TLLNub `0x044d` TaskHalted (`len=186`), `exceptKind 0x0010`, vector **`0x0300` (DSI)**.
- First halt: PC `0xC02CD73C`, LR `0xC02CF06C`.
- Then a repeating halt: PC `0xC02CD804`, LR `0xC01C73B8`, `r4 = 0x81000000`.
- Then `0x0451` "Page fault at unsuitable execution level." without end. Run `20261206_080616_cst_pmg3dt_only_3` logged 5,900 faults (verdict `FATAL_EXCEPTION`).

It was first seen on 2026-12-06 at 03:10 during the G2 driver-binding check and recorded as an unnumbered candidate (`blockers.md` item 2). The owner numbered it F-25 on 2026-12-06.

**Root cause (`VERIFIED`).** This is F-22 again.
- On the Beige G3, PSMotherboard's `gGrandCentralBase` is `0x71000000 + RAM size`. At 256 MB that is `0x81000000`. The page-table mapping for it to Heathrow (`0xF3000000`) is evicted before the interrupt path next uses it.
- Both faulting instructions are `lwz r5,36(r4)` with `r4 = gGrandCentralBase`:
  - `DisableInts+0x18`, F-22's original fault site;
  - `icrDispatcher+0x24`, reached from KernelCore `theInterruptDispatcher`.
- B2-S fixed this with F-22, a DBAT3 trampoline in PSMotherboard that pins `gGrandCentralBase` → `0xF3000000`. That patch exists only in the 1 GB tester image and in the probe tool's 1 GB patch table.
- The golden builder (`b2s_golden_patcher.py --gossamer`) applies F-11..F-21 from the probe tool's `winref` table, and that table had **no F-22 entry**. So neither the B2-S Gossamer golden nor the B3 Gossamer golden ever carried F-22. The PSMotherboard in the B3 golden has the original bytes at both F-22 sites.

**Fix (`VERIFIED`).**
- Ported F-22's two patch sites to the `winref` layout and turned them on in the golden builder (`patch_f22=True`).
- PSMotherboard changes by exactly the 11 F-22 instruction words. No other file changes.
- Rebuilt staged image `g37f22`: 256 MB with no driver PASS; 256 MB with B2S_Drivers bound (OHCI probe) PASS; 128 MB PASS. Each run: 0 faults, Finder frame.
- The hand-patched golden copy also PASSes at 256 MB.
- The 7-program A-01 regression on `g37f22_programs` matches `g36` (§4).

**Still open (not blockers):**
- Promotion of an F-22-carrying Gossamer golden. This waits for CST and the owner, as usual.
- The `ram256` half of the original hypothesis is **DISPROVEN** as needed: F-22 alone clears the fault.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

1. **"The fault PC is `0xC01C73B8`, so this is not F-22" (`blockers.md` item 2, 03:10) — `DISPROVEN`.**
   - `0xC01C73B8` is the first word after the 0x24-byte header in the `0x044d` payload. That word is saved GPR0, which holds a return address here; it is not SRR0.
   - The halt capture (`--capture-halts-after "Page fault"`, run `080616`, events seq 11 and 15) read the special registers over the nub:
     - SPR `0x20` (PC) = `0xC02CD804`, which the nub resolves to `icrDispatcher` (`0xC02CD7E0..0xC02CD8C0`);
     - SPR `0x21` (LR) = `0xC01C73B8`, inside `theInterruptDispatcher` (`0xC01C7330..0xC01C75F0`).
   - The first halt in the same run (seq 5, t = 5.01 s) has PC `0xC02CD73C`. That is exactly F-22's `DisableInts+0x18`.
2. **"Fault needs both F-22 and `ram256`" — `ram256` part `DISPROVEN`.**
   - `ram256` is the 1 GB tester's MemAllocatorGlobals pool enlargement. The golden builder already ships its own rebuilt MemAllocatorGlobals (4×1 MB BSS).
   - The golden copy patched with **F-22 only** (`f25_g3_f22.img`) boots at 256 MB: `PASS (llnub=0, faults=0, frame_ok=True)`.
3. **"Hardware, driver or firmware upload" — `DISPROVEN` (2026-12-06, 03:10 controls).** The 256 MB fault reproduces with no driver property, with no OhciUsb card and with no OF upload. The B2 1 GB tester (which carries F-22) boots at 256 MB under the same harness.

### 2.2 Fault Sites in PSMotherboard (`VERIFIED`)

Fragment: `PSMotherboard` from `copland_b3_piedmont_256mb_gossamer.img`.
- Data fork 33,664 B, SHA-256 `de436d38f1ef37f2…`.
- Code section at file offset `0x5C0`, 30,632 B, 121 traceback-named functions.
- Runtime code base `0xC02CD5C0`.

| Function (traceback) | Code range | Fault offset | Runtime PC | Bytes | Instruction |
|---|---|---|---|---|---|
| `DisableInts` | `0x164..0x200` | `+0x18` (code `0x17C`) | `0xC02CD73C` | `80a40024` | `lwz r5,36(r4)` |
| `icrDispatcher` | `0x220..0x304` | `+0x24` (code `0x244`) | `0xC02CD804` | `80a40024` | `lwz r5,36(r4)` |
| `initializeInterruptTree` | `0x30CC..0x47DC` | exit (code `0x47C4`) | — | `38600000` | `li r3,0` (F-22 hook site, unpatched) |

Halt-capture registers at `icrDispatcher+0x24` (seq 11 and seq 15 are identical):
- `r0 = 0xC01C73B8`, `r1 = 0xC4491118`, `r3 = 0xC42555A8`, **`r4 = 0x81000000`**;
- special-register words `0x22`/`0x23` = `0x55000093` / `0xC02CD7E0`. The nub numbering documents only `0x20` = PC and `0x21` = LR. Reading `0x23` as CTR holding the `icrDispatcher` entry, i.e. a TVector call from `theInterruptDispatcher`, is a `HYPOTHESIS`.

`0x81000000 = 0x71000000 + 0x10000000` is `gGrandCentralBase` at 256 MB, the same value F-22 recorded (`task-2606`). This is the same mechanism as F-22 (see the [F-22 Deep Dive](Copland_Beige_G3_Failure_F22_Deep_Dive.md) §2), reached a second way: once the HTAB entry is gone, the first interrupt dispatch dereferences Heathrow's register block. Because that happens at interrupt level, the kernel cannot service the page fault ("Page fault at unsuitable execution level."), and the dispatcher re-enters forever.

### 2.3 Why the Goldens Lack F-22 (`VERIFIED`)

F-22 bytes at the B3 Gossamer image offsets (entry `0x237D384`, trampoline `0x237EC9C`), read directly from each image:

| Image | Entry `0x237D384` | Trampoline `0x237EC9C` (first 8 B) | F-22 |
|---|---|---|---|
| `assets/disk-images/copland_b2s_256mb_gossamer.img` (B2-S Gossamer golden) | `38600000` | `480006143861006c` | **absent** |
| `assets/disk-images/copland_b3_piedmont_256mb_gossamer.img` (`6d8c77ce…`) | `38600000` | `480006143861006c` | **absent** |
| `build/compare/scratch/g36_staged.img` (last staged build before the fix) | `38600000` | `480006143861006c` | **absent** |
| `build/compare/scratch/g37f22_staged.img` (rebuilt with the fix) | `48001918` | `3c60f3006063002a` | **present** |

- `b2s_golden_patcher.py` calls `_apply_gossamer_prepatches()`. That function applies the probe tool's patch table for the `winref` source layout: F-11, F-12, F-13…F-21.
- In `tools/boot/gossamer_f11_f12_llnub_probe.py`, F-22 existed only in the `1gb` table (offsets `0x1A33584` / `0x1A34E9C`). It had no `winref` entry, so the builder never applied it.
- The B2-S and B3 Gossamer goldens were therefore only ever exercised at 128 MB by CST and the comparison runs. They support up to 128 MB, the same boundary F-22 found (192 MB and above fail).

PSMotherboard itself (33,650-byte PEF container) is the same build in the 1 GB tester and in the `winref` source. Both F-22 sites sit at the 1 GB offsets **+ 0x81BC00** in the `winref` source image: `0x224F184` and `0x2250A9C`.

---

## 3. Code, Shim, or Patch Changes

| File | Change | Rationale |
|---|---|---|
| `tools/boot/gossamer_f11_f12_llnub_probe.py` | New `"f22"` entry in the `"winref"` table: `(0x224F184, 38600000 → 48001918)` and `(0x2250A9C, <40 B original> → <40 B trampoline>)`, comment "F-22 ported to the winref layout (F-25, 2026-12-06)" | Same bytes as F-22 (see F-22 Deep Dive §3), at the `winref` offsets |
| `tools/image-analysis/b2s_golden_patcher.py` | `_apply_gossamer_prepatches(..., patch_f22=True)`; docstring, line 7 and `--gossamer` help now say F-11..F-22, with a note that F-22 was missing until F-25 | Carries F-22 into every `--gossamer` build |

Resulting binary change in PSMotherboard (golden `de436d38…` → `g37f22` `e803f285…`, same 33,664 B): **exactly 11 words**.

| Fragment file offset | Code offset | Original | Patched | Meaning |
|---|---|---|---|---|
| `0x4D84` | `0x47C4` | `38600000` | `48001918` | `initializeInterruptTree` exit → `b` trampoline |
| `0x669C..0x66C0` | `0x60DC..0x6100` | `48000614 3861006c 8081007c 80a10080 4bffef1d 90610084 80810084 2c040000 4182000c 80610084` (dead F-21 `/platinum` branch) | `3c60f300 6063002a 7c7f83a6 8062ffd8 80630008 60630007 7c7e83a6 4c00012c 38600000 4bffe6c8` | `lis/ori r3 = 0xF300002A; mtdbatl 3; lwz r3,-0x28(r2); lwz r3,8(r3)` (`gGrandCentralBase`)`; ori 7; mtdbatu 3; isync; li r3,0; b` back |

Zero other binary patches; no C source changed for F-25.

---

## 4. Verification Matrix

All runs: `third_party/dingusppc/build/bin/dingusppc -m pmg3dt`, ROM `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM`, serial socket.
- NDRV runs: `tests/integration/run_b2s_ndrv_autoload.py`, with `B2S_NDRV_IMAGE` (copied, never written) and `B2S_NDRV_NO_DRIVER` / `B2S_NDRV_RAM`. Its stdout is the record, kept in `build/compare/f25_evidence/`.
- CST and A-01 runs have run directories.

| Run / Task ID | Image | RAM | Configuration | Log signature | Frame | Verdict |
|---|---|---|---|---|---|---|
| `f25_prefix_golden_256_nodrv` (08:05) | `copland_b3_piedmont_256mb_gossamer.img` (golden) | 256 MB | no driver | `0x044d seq=5` DSI `0x0300`, then seq 7, 11, 15, 19, 23 (same LR `0xC01C73B8`, `r4 = 0x81000000`) | — | **FAIL (baseline)** |
| `20261206_080616_cst_pmg3dt_only_3` | golden (CST copy) | 256 MB | CST-03 only, `--no-firmware`, `--capture-halts-after "Page fault"` | seq 5 PC `0xC02CD73C`; seq 7+ PC `0xC02CD804` (`icrDispatcher`), LR `0xC01C73B8` (`theInterruptDispatcher`); "Page fault at unsuitable execution level."; 5,900 faults | — | **FAIL (`FATAL_EXCEPTION`, baseline)** |
| `f25_handpatch_256_nodrv` (08:03) | `f25_g3_f22.img` (golden + F-22 by hand) | 256 MB | no driver | `PASS (llnub=0, faults=0, bound=False, frame_ok=True)` | Finder | **PASS** |
| `f25_256_nodrv` (08:10) | `g37f22_staged.img` (patcher rebuild) | 256 MB | no driver | `PASS (llnub=0, faults=0, bound=False, frame_ok=True)` | Finder | **PASS** |
| `f25_256_drv` (08:11) | `g37f22_staged.img` | 256 MB | B2S_Drivers attached | `init refNum=00001234`, `AAPL,address=63BE8000`, `OHCI rev=00000010`, `ports=00000002`, `USB-MSC sectors=00000080`; `PASS (llnub=13, faults=0, bound=True, ohci_probe=True, frame_ok=True)` | Finder | **PASS** (G2 at 256 MB) |
| `f25_128_nodrv` (08:12) | `g37f22_staged.img` | 128 MB | no driver | `PASS (llnub=0, faults=0, bound=False, frame_ok=True)` | Finder | **PASS (no regression)** |
| `20261206_081201_A-01_02_copland_pmg3dt` | `g37f22_programs.img` | 128 MB | A-01, 7 programs (ClarisWorks, Disinfectant, HyperCard, Lemmings, MacDraw Pro, ResEdit, TattleTech) | all 7 booted and completed, 0 task halts; same step counts and nub-message sets as `g36` (`20261206_015242`) except that HyperCard's `AETransport.c:581` assert, seen on `g36`, did not occur | per-program | **PASS (no regression vs `g36`)** |

---

## 5. Synchronized Documentation & Next Failure Isolation

- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](../../testing/B2S_Standardized_Stress_Failure_Ledger.md): added **Failure F-25** (DISSECTED & CLEARED LIVE, 2026-12-06).
- [`documentation/research/Copland_Project_Chronological_History.md`](../Copland_Project_Chronological_History.md): appended **Stage 34**.
- [`documentation/progress/current-status.md`](../../progress/current-status.md), [`documentation/progress/development-log.md`](../../progress/development-log.md), [`documentation/progress/blockers.md`](../../archive/progress/blockers_to_2026-12-17.md) (archived 2026-12-17; item 2's side finding resolved; G2 now also verified at 256 MB on the B3 Gossamer build).
- [`documentation/README.md`](../../README.md): index link to this Deep Dive; `CHANGELOG.md` (Unreleased).
- **Next failure:** none isolated by F-25. The staged `g37f22` build carries F-22 into the B3 Gossamer line. It enters the owner's sequence with the other staged changes: CST on staged images, then promotion. A 192 MB check was not run for F-25. F-22 verified 192 MB on the 1 GB tester with the same bytes, so 192 MB is `STRONGLY SUPPORTED`, not `VERIFIED`, on the B3 build.
