# Copland D11E4 Beta B2-S — Beige Power Mac G3 (`pmg3dt`) Failure F-22 Comprehensive Technical Report

**Document ID:** `COPLAND-B2S-F22-REPORT`  
**Date:** 2026-11-29  
**Target Platform:** Beige Power Mac G3 Desktop (`pmg3dt`, Open Firmware `2.0f1`, PowerPC 750 / Grackle MPC106 / Heathrow / ATI Rage II+)  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B2-S / `scratch_f19_pmg3dt.img` based on `copland_b2_1gb_tester.img` with `F-11..F-21` + `MemAllocatorGlobals` 256 MB expansion)  
**Status:** **FAILURE F-22 DISSECTED & CLEARED LIVE (`VERIFIED`)** — Live Copland Finder Desktop Reached Across `64 MB`, `128 MB`, `192 MB`, and `256 MB` RAM (`0` LLNub Events)  

---

> **Correction, 2026-12-23.** This report gives the size of the `DBAT3` block as 512 KB. The register value the
> repair writes (`gGrandCentralBase | 7`) means **256 KB**: in `DBAT3U` the low two bits are `Vs` and `Vp`, and the
> block length field above them is then 1, which is 256 KB (for 512 KB it would be 3, the value `0x0F` with both
> valid bits). So the range in section 2.3 ends at `base + 0x3FFFF`, not `base + 0x7FFFF`, and "`BL = 512 KB`" in
> section 3 should read 256 KB. The text below is left as written. The same value sets `Vp = 1`, which gave user
> mode access to the block; a later operation (`psmotherboard_gc_bat_supervisor`, [F-69](F-69_beige-g3-grand-central-user-access.md)) clears that bit.

## 1. Executive Summary

Failure **F-22** blocked Copland D11E4 Beta B2-S bring-up on the Beige Power Mac G3 (`pmg3dt`) at **`> 128 MB` RAM** (`192 MB` and `256 MB` configurations) after Failures **F-19 through F-21** cleared `64 MB` and `128 MB` live Finder desktop boots.

Prior to this fix, booting `pmg3dt` at `192 MB` (`128+64`) or `256 MB` (`128+128`) with the `MemAllocatorGlobals` expansion cleared early kernel stack exhaustion (`Dispatcher: No kernel stacks available!`) and initialized ATI Rage `640×480` 8bpp (`~11.3s–11.56s`), but immediately halted into an `LLNub` `0x03e8` → `0x044d` (`TaskHalted`, `len=186`) exception loop (`PC = 0xC0055BDC..0xC0055C0C`) with:
- `exceptKind = 0x0010` (`16`), vector `0x0300` (**Data Storage Interrupt / DSI**)
- Faulting instruction: `0xC02CD73C` (`PSMotherboard::DisableInts + 0x18`, `0x80a40024` = `lwz r5, 0x24(r4)`), where `r4 = gGrandCentralBase`:
  - `0x7D000000` at `192 MB` (`task-2830`)
  - `0x81000000` at `256 MB` (`task-2606`, `task-2614`, `task-2626`)

Root-cause investigation across `PSMotherboard`, `NuKernel` HTAB/SW-HTAB (`0x2730400..0x2730A20`), `TLLNub`, and DingusPPC `regions` established:
1. **Dynamic HTAB Eviction / Unmapping of `gGrandCentralBase` (`0x71000000 + RAM_SIZE`) Before `START_PowerSurgeMotherboard`:** At `PSMotherboard::initializeInterruptTree` exit (`0x01A33584`, `task-2510`), `0x81000000 → 0xF3000000` (Heathrow MMIO) **is** present in the hardware HTAB (`0x02e40700`: `8000 0E04 F300 01B0`). By `START_PowerSurgeMotherboard` entry (`0x01A36030`, `task-2665`, `task-2834`) and `PS_MBoardAdminTask` entry (`0x01A35E74`, `task-2653`, `task-2856`), `gGrandCentralBase` is unmapped from the hardware HTAB in **both** `128 MB` and `256 MB` configurations, and the 64-bucket `SW-HTAB` (`0x3a40..0x3b40`, `task-2852`) contains all zeroes.
2. **Non-Resolvable `0x0300` DSI Above `128 MB` (`sdr1 = 0x02E0001F`):** Whereas `64 MB` (`0x75000000`) and `128 MB` (`0x79000000`, `task-2878` at `t = 14s`) fault `gGrandCentralBase` back into the hardware HTAB before `DisableInts` hits an unrecoverable context, `192 MB` (`0x7D000000`) and `256 MB` (`0x81000000`) fail at `DisableInts + 0x18` (`0xC02CD73C`) right after ATI Rage `640×480` 8bpp initialization (`11.31s–11.56s`), sending `0x044d` (`0x0300` DSI) via `TLLNub::BReportLLException` (`0x0275D580`).
3. **Clean RAM-Agnostic `DBAT3` Fix (`PSMotherboard` Dead F-21 `/platinum` Slot):** Because PowerPC `DBAT3` (`dbat3u` / `dbat3l`) is completely unused (`0x00000000`) across all tested Copland boot stages (`task-2495`, `task-2510`, `task-2635`, `task-2878`), installing a 10-instruction RAM-size-agnostic `DBAT3` trampoline in the dead F-21 `/platinum` branch (`0x01A34E9C..0x01A34EC0`, invoked from `initializeInterruptTree` exit `0x01A33584`) reads `gGrandCentralBase` dynamically (`lwz r3, -0x28(r2); lwz r3, 8(r3)`) and pins `gGrandCentralBase..+512 KB → 0xF3000000` (`WIMG = 0101`, `PP = 10`) in `DBAT3`.

With this fix applied, Beige G3 (`pmg3dt`) boots cleanly to the live Copland Finder desktop (`Copland HD`, `File Edit View Outer Banks`) with **`0` LLNub events** across **`64 MB`**, **`128 MB`**, **`192 MB`**, and **`256 MB` (`128+128`)** RAM.

---

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

Two initial hypotheses from earlier sessions were empirically tested and falsified:

1. **Hypothesis: `0x81000000` collides with Heathrow MMIO at guest physical `0x80000000` or lacks a `256 MB` HTAB entry at `initializeInterruptTree` (`DISPROVEN` by `task-2495`, `task-2510`, `task-2830`):**
   - Debugger `regions` (`task-2495`) under `256 MB` (`128+128`) confirmed physical memory layout:
     - `0: 0x00000000..0x0FFFFFFF (RAM)`
     - `5: 0xF3000000..0xF307FFFF (MMIO) (mac-io_heathrow)`
     - `6: 0x82000000..0x829FFFFF (MMIO) (ati-rage@pci_GPU)`
     There is no physical region at `0x80000000` or `0x81000000`.
   - Physical HTAB inspection (`set msr=0x3000` to disable `DR`/`IR` in `dingusdbg>`) at `initializeInterruptTree` exit (`0x01A33584`, `task-2510`) proved `0x02e40700` **does** contain `8000 0E04 F300 01B0` (`VSID = 0x1C`, `API = 0x04` → `VA = 0x81000000 → PA = 0xF3000000`, Heathrow MMIO). Earlier `DSI/ISI exception: unmapped memory access` errors on `dump 16w,0x02e40700` occurred only because `MSR[DR]` was `1`.
   - Booting at **`192 MB` (`128+64`, `task-2830`)** reproduced the exact same `0x044d` `0x0300` DSI fault at `0xC02CD73C`, except with `r4 = 0x7D000000` (inside segment `sr7`, `VSID = 0x1B`, the same segment used by working `64 MB` `0x75000000` and `128 MB` `0x79000000`). Thus `gGrandCentralBase = 0x71000000 + RAM_SIZE`, and the failure is **not** specific to `0x81000000` or segment `sr8`.

2. **Hypothesis: The `256 MB` crash hits `PageFault` nonzero return at `0x2732C9C` inside `PreprocessException` (`DISPROVEN` by `task-2635`, `task-2676`, `task-2681`, `task-2723`):**
   - Trapping (`0x48000000`) at `0x02732C9C` (`task-2635`), `0x02737BD8` (`RunInterruptStackExceptionHandler`, `task-2676`), `0x027380E4` (`RunExceptionHandler`, `task-2681`), and `0x0272EC90` (`UnhandledExcExitTaskGlue`, `task-2723`) all failed to fire before `LLNub` (`0xC0055CAC` / `0x044d`).
   - Trapping `TLLNub::BReportLLException` (`0x0275D580` / `0xC0033A10`, `task-2704`, `task-2711`, `task-2736`) captured the live exception dispatch: `r5 = 0x00000010` (`16`), `r6 = 0x00000300` (`DSI`), `r4 = 0xC4036150` (`ExceptionRecord` containing `0x0006` at `+0x10`, `0xC0007A6C` at `+0x20`, `0xC02CD73C` at `+0x30`).

### 2.2 RAM-Size Threshold Bisection (`VERIFIED`)

Testing `scratch_f19_pmg3dt.img` across single- and dual-bank RAM configurations isolated the exact failure boundary:

| RAM Configuration | `sdr1` | `gGrandCentralBase` (`0x71000000 + RAM`) | Outcome | Task ID |
|---|---|---|---|---|
| `64 MB` (`64+0`) | `0x02D00007` | `0x75000000` (`sr7`) | **PASS** — Finder desktop (`0` LLNub) | `task-2642` |
| `128 MB` (`128+0`) | `0x02D0000F` | `0x79000000` (`sr7`) | **PASS** — Finder desktop (`0` LLNub) | `task-2817` |
| `128 MB` (`64+64`) | `0x02D0000F` | `0x79000000` (`sr7`) | **PASS** — Finder desktop (`0` LLNub) | `task-2825` |
| `192 MB` (`128+64`) | `0x02E0001F` | `0x7D000000` (`sr7`) | **FAIL** — `0x044d` DSI at `0xC02CD73C` (`r4 = 0x7D000000`) | `task-2830` |
| `256 MB` (`128+128`) | `0x02E0001F` | `0x81000000` (`sr8`) | **FAIL** — `0x044d` DSI at `0xC02CD73C` (`r4 = 0x81000000`) | `task-2606`, `task-2626` |

### 2.3 `DBAT3` Diagnostic Proof & Hook Timing (`VERIFIED`)

1. **Hardcoded `DBAT3` Proof (`task-2922`):** Injecting a temporary `DBAT3` setup (`dbat3u = 0x81000007`, `dbat3l = 0xF300002A`, mapping `0x81000000..0x8107FFFF → 0xF3000000`) immediately cleared the `256 MB` `0x044d` DSI and booted Copland all the way to the live Finder desktop (`Copland HD`, `0` LLNub events).
2. **`START_PowerSurgeMotherboard` vs. `initializeInterruptTree` Hook Placement (`task-2933`, `task-2944`, `task-2948`):**
   - Hooking at `START_PowerSurgeMotherboard` exit (`0x01A36148`) with dynamic `lwz r3, -0x28(r2); lwz r3, 8(r3)` read `r3 = 0` (`dbat3u = 0x00000007`, `task-2944`), mapping `0x00000000..0x0007FFFF` over Heathrow MMIO and faulting at `0xC00A1F90` (`task-2933`).
   - Moving the hook to **`initializeInterruptTree` exit (`0x01A33584`)**, immediately after `EnableInts(0x400)` has already initialized and used `gGrandCentralBase`, produced the valid dynamic `gGrandCentralBase` (`0x75000000` / `0x79000000` / `0x7D000000` / `0x81000000`) and booted cleanly across all four RAM sizes.

---

## 3. Patch Changes (`PSMotherboard` PEF, `copland_b2_1gb_tester.img` Offsets)

The F-22 fix reuses 10 of the 11 dead instructions inside the F-21 skipped `/platinum` branch (`0x01A34E9C..0x01A34EC0`, already bypassed by F-21 `0x01A34E98: 48000030`), invoked from `initializeInterruptTree` exit (`0x01A33584`):

| Disk Offset | Original Bytes | Patched Bytes | Instruction / Rationale |
|---|---|---|---|
| `0x01A33584` | `38 60 00 00` (`li r3, 0`) | `48 00 19 18` | `b 0x01A34E9C` (branch to `DBAT3` trampoline at `initializeInterruptTree` exit) |
| `0x01A34E9C` | `48 00 06 14` *(dead F-21)* | `3C 60 F3 00` | `lis r3, 0xF300` |
| `0x01A34EA0` | `38 61 00 6C` *(dead F-21)* | `60 63 00 2A` | `ori r3, r3, 0x002A` (`PA = 0xF3000000`, `WIMG = 0101` I+G, `PP = 10` R/W) |
| `0x01A34EA4` | `80 81 00 7C` *(dead F-21)* | `7C 7F 83 A6` | `mtdbatl 3, r3` (`SPR 543`) |
| `0x01A34EA8` | `80 A1 00 80` *(dead F-21)* | `80 62 FF D8` | `lwz r3, -0x28(r2)` (`gPSMotherboardGlobals` from `TOC[-0x28]`) |
| `0x01A34EAC` | `4B FF EF 1D` *(dead F-21)* | `80 63 00 08` | `lwz r3, 8(r3)` (`gGrandCentralBase = 0x71000000 + RAM_SIZE`) |
| `0x01A34EB0` | `90 61 00 84` *(dead F-21)* | `60 63 00 07` | `ori r3, r3, 0x0007` (`BL = 512 KB`, `Vs = 1`, `Vp = 1`) |
| `0x01A34EB4` | `80 81 00 84` *(dead F-21)* | `7C 7E 83 A6` | `mtdbatu 3, r3` (`SPR 542`) |
| `0x01A34EB8` | `2C 04 00 00` *(dead F-21)* | `4C 00 01 2C` | `isync` |
| `0x01A34EBC` | `41 82 00 0C` *(dead F-21)* | `38 60 00 00` | `li r3, 0` (restore `initializeInterruptTree` return value) |
| `0x01A34EC0` | `80 61 00 84` *(dead F-21)* | `4B FF E6 C8` | `b 0x01A33588` (return to `mtlr r0; blr` in `initializeInterruptTree`) |

---

## 4. Verification Matrix

All runs executed on `dingusppc-copland-src/build/bin/dingusppc` (`-m pmg3dt`, ROM `1997-11 - 79D68D63 - Power Mac G3 desktop.ROM`, `SDL_VIDEODRIVER=offscreen`, `gossamer_of20f1_powersurge_shim.fs`, `AF_UNIX` serial socket `dingussocket`):

| Run / Task ID | Image | RAM Config | Configuration | LLNub / Serial Result | Framebuffer Output | Verdict |
|---|---|---|---|---|---|---|
| `task-2922` | `probe_dbat3_test.img` | `256 MB` (`128+128`) | Hardcoded `0x81000007` `DBAT3` test | `0` LLNub frames (`208` serial bytes) | `frame_256_dbat3_v2.png` (`38 KB`, live Finder desktop + `Copland HD`) | **PASS (Proof of Concept)** |
| `task-2948` | `scratch_f19_pmg3dt.img` | `256 MB` (`128+128`) | RAM-agnostic `DBAT3` at `0x01A33584` | `0` LLNub frames (`208` serial bytes) | `frame_256_final.png` (`38 KB`, live Finder desktop + `Copland HD`) | **FINAL VERIFIED PASS (`256 MB`)** |
| `task-2953` | `scratch_f19_pmg3dt.img` | `192 MB` (`128+64`) | RAM-agnostic `DBAT3` at `0x01A33584` | `0` LLNub frames (`208` serial bytes) | `frame_192_final.png` (`38 KB`, live Finder desktop) | **FINAL VERIFIED PASS (`192 MB`)** |
| `task-2964` | `scratch_f19_pmg3dt.img` | `128 MB` (`128+0`) | RAM-agnostic `DBAT3` at `0x01A33584` | `0` LLNub frames (`208` serial bytes) | `frame_128_final.png` (`38 KB`, live Finder desktop) | **FINAL VERIFIED PASS (`128 MB`)** |
| `task-2959` | `scratch_f19_pmg3dt.img` | `64 MB` (`64+0`) | RAM-agnostic `DBAT3` at `0x01A33584` | `0` LLNub frames (`208` serial bytes) | `frame_64_final.png` (`38 KB`, live Finder desktop) | **FINAL VERIFIED PASS (`64 MB`)** |

---

## 5. Synchronized Documentation & Next Steps

In accordance with **Rule 22 (`AGENTS-6`)**, the following files in `copland-os/` were updated in sync:
- [`documentation/testing/B2S_Standardized_Stress_Failure_Ledger.md`](LEDGER.md): Added **Failure F-22** (`DISSECTED & CLEARED LIVE (2026-11-29)`).
- [`documentation/research/Copland_Project_Chronological_History.md`](../history/chronology.md): Appended **Stage 25** covering F-22 root cause, disproven hypotheses, RAM-agnostic `DBAT3` fix, and `64–256 MB` verification.
- [`documentation/progress/current-status.md`](../progress/current-status.md) and [`documentation/progress/development-log.md`](../progress/development-log.md).
- [`documentation/README.md`](../README.md): Added index link to this Deep Dive.
