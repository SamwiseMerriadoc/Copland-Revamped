# Copland D11E4 Beta B4 "Appalachia" — Power Mac G3 Failure F-51 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F51-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac G3 Desktop (`pmg3dt`, Beige, Heathrow I/O chip) under DingusPPC, 128 MB. The driver file is on all three current builds; its behaviour changes only on the G3.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). `NVRAMCudaPluginGrC` in the batch-11 goldens is `cfd30f65c33d1e1b…`, unchanged from D11E4.  
**Status:** **FAILURE F-51 DISSECTED & CLEARED LIVE (`VERIFIED`)** — on a Beige G3, a program that saves a setting such as the alert sound hangs for good. Promoted 2026-12-23 02:10 (B4 batch 12).

**Failure-series note:** numbered by the owner on 2026-12-22. It is an F-series failure because the defect is in a native PowerPC driver.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** On the G3, `SetAlertBeepResID` never returns, and the calling program hangs. The 7500 and the 7100 answer at once. The setting is kept in the Mac's small settings memory (NVRAM). Other settings kept there should hang in the same way (`HYPOTHESIS`: only the alert sound was tried).

**Root cause (`VERIFIED`, disassembly and emulator log).** The NVRAM driver knows two ways to address the memory: directly, or through a bank number as on the 7500's I/O chip. It picks the direct way only on one other model. On the G3 the bank number is written into the first byte of the settings memory, and the setting itself into unused addresses. The server reads the value back, finds it wrong, and never answers.

**Fix (`VERIFIED`).** New `goldenpatch` op `nvram_heathrow_direct`: the driver uses direct addressing on the G3 as well.

## 2. Diagnostic Investigation & Reverse Engineering Findings

"code+" offsets are into the code section of `NVRAMCudaPluginGrC`.

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"A write command to the Cuda chip never completes."** `DISPROVEN`: this was the first explanation. In the log of every Cuda command, the G3 never sends the command for writing settings (`01 0C`), neither in the failing nor in the passing run. The G3 uses another driver, which writes to the memory itself.

### 2.2 The Wrong Choice (`VERIFIED`, disassembly)

1. `NVRAMPluginInit` (code+0x0) reads the machine's `compatible` name and sets a flag: direct if the name is `AAPL,e407`, otherwise banked.
2. The Beige G3 is `AAPL,Gossamer`, so it gets the banked way.
3. Banked: the bank number goes to the first address, the byte to the second address plus 16 times the low five bits of its position. On the G3's Heathrow chip, the first address is the settings memory's byte 0, and the second range is unused.

### 2.3 What the Run Shows (`VERIFIED`)

- The emulator reports writes to unused Heathrow registers, among them `write @1d0.b = 05`: 5 is the number of the alert sound.
- Afterwards byte 0 of the settings memory holds 0x9F. In the run with the fix it stays 0.
- The server compares the memory with what it wrote (`isPRAMVerifyForWrite`). When they differ, it sends no answer, and the caller waits without a time limit.

## 3. Code, Shim, or Patch Changes

- **`goldenpatch` op `nvram_heathrow_direct`** (`tools/host/goldenpatch/stage4b.c`): 15 words at code+0x5C and code+0xA0 to +0xD4. Direct addressing is used if the sixth character of the name is `e` or `G`. The buffer for the name is given as 24 bytes instead of 20, which is its real size.
- **Other machines:** the 7500 keeps the banked way.
- **Checks:** the input hash, all old words and the output hash (`ac40cd358f9f8b35…`).
- **Unit tests:** refusals for a wrong hash and wrong words, a wrong result, a second run, and a pass on the real file, skipped where the file is absent.
- **Left alone:** the server still never answers when a read-back fails. With correct addressing this does not happen on the three machines.

## 4. Verification Matrix

| Run / Task ID | Machine | Image | Log signature | Verdict |
|---|---|---|---|---|
| `20261222_190348_pmg3dt` | `pmg3dt` | batch-12 candidate without the fix, `77e53c8f…` | last line `> SetAlertBeepResID(&5)`, nothing more for 41 seconds; settings byte 0 = 0x9F | **FAIL (reproduces)** |
| `20261222_191319_pmg3dt` | `pmg3dt` | the same with the fix, `43222490…` | `SetAlertBeepResID(&5) err=0`, read back as 5; set back to 0 and read back as 0; settings byte 0 = 0 | **PASS** |
| `20261222_191319_smon1c_pmg3dt` | `pmg3dt` | the same plus the *Sounds & Monitors* panel, `43597c9c…` | the panel saves another alert sound and goes on through its remaining steps | **PASS** for this failure |
| Batch-12 gate (23:43 to 02:06, three emulators at once) | all current builds | the promoted images | CST PASS on all three (`20261223_020439`, `20261223_004657`, `20261223_001201`); WS-R 126 of 126 on each (`20261222_234335`, `20261222_234556`, `20261222_234502`); comparison scenarios and probes PASS; six PowerPC programs and SimpleText open; `make check` 352 of 352; nothing new or changed | **PASS** |

- The second run ends later in a different call, `GetSoundOutputInfo` with `'volu'`, which does not return on the 7100 either. That is a separate matter without a number.
- **Not tested:** the 7500 and 7100 in the emulator with this driver file (in a simulation of the start routine, the 7500's choice is unchanged); whether the setting survives a restart; real hardware; the full batch gate.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row F-51; `CHANGELOG.md`; [documentation index](../README.md) (Failures table).
- **Next failure:** [F-52](F-52_background-file-call-memory.md).
