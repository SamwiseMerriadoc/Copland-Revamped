# Copland D11E4 Beta B3 "Piedmont" — Failure FBB-2 Comprehensive Technical Report

**Document ID:** `COPLAND-B3-FBB2-REPORT`  
**Date:** 2026-12-06 (failure found and cleared 2026-12-02; report written at the B3 image promotion)  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware `1.0.5`, PowerPC `601`) and Beige G3 (`pmg3dt`, Open Firmware `2.0f1`) under DingusPPC. Native references: System 7.5.5 on the emulated Power Mac 7500 (PowerPC) and on QEMU Quadra 800 (68040).  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B3 "Piedmont"), Blue Box (68K runtime).  
**Status:** **FAILURE FBB-2 DISSECTED & CLEARED (`VERIFIED`); IN THE PROMOTED B3 IMAGES OF 2026-12-06.** `MACEVersion` returns the PowerPC 7.5.5 reference's value and TattleTech reaches its General Hardware page.

**Failure-series note:** FBB-2 belongs to the FBB sub-series of the Beta F-Series (68K-runtime failures; owner decision 2026-12-02). The owner gave the number on 2026-12-02.

---

## 1. Executive Summary

**Symptom (`VERIFIED`, runs `20261202_114232` A-01 and `20261202_114553` A-04, on the FBB-1 image).** With FBB-1 fixed, TattleTech 2.84 still stops after its splash screen. The nub log shows 72 debug asserts `TrapAddressUtilities.c:279` ("Unexpected calling convention in TrapAddress compatibility handler.", continued by the harness), then:

```text
Mixed Mode fatal error: selector not found in RD, E->N. RD @ 0x6F6DCB50, attempted selector = 0x10, trap-table vector = 0xA800
SysError (-2526) not yet implemented          (loop)
```

**Root cause (`VERIFIED`).** `_SoundDispatch` (`0xA800`) has no routine record for selector `0x00000010`, `MACEVersion`. This is the same kind of gap as FBB-1: one missing selector in a trap's descriptor takes down the Blue Box.

**Fix (owner decision 2026-12-02: "extend the `_Pack7` mechanism").** The `68kExceptionVectors` library points `_SoundDispatch` at a 68K stub. The stub answers `MACEVersion` with the PowerPC reference's value, `0x01028000`, and passes every other selector to D11E4's descriptor unchanged.

**Result (`VERIFIED`).** No fatal; TattleTech shows its General Hardware page; LaunchProbe reads `MACEVersion = 0x01028000` through the stub, as on the PPC reference.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 The descriptor (`VERIFIED`, 2026-12-02)

- The `_SoundDispatch` descriptor is in `68kEnvironment:TrapTable` (`90993e6e…`) at data `+0x3B10`. It has 72 records and `selectorInfo 0xC4` (the selector is in `D0`).
- No record has selector `0x00000010`. Mixed Mode therefore raises "selector not found" when TattleTech asks for the MACE version.

### 2.2 What 7.5.5 returns (`VERIFIED`, LaunchProbe 1.4)

- PowerPC reference: `MACEVersion` = `0x01028000` (run `20261202_121056`).
- 68K reference: `0x02000000` (run `20261202_121533`).
- Copland runs 68K programs on PowerPC hardware, so the stub returns the PowerPC reference's value.

### 2.3 Not resolved here

- Whether the 72 `TrapAddressUtilities.c:279` asserts are related to the gap is `UNKNOWN`. They are debug asserts that continue, and they appear without any effect on the program's result.

## 3. Code, Shim, or Patch Changes

- **`source/copland/system/blue_box_68k_exception_vectors.c`**, block "FBB-2" (about lines 390–437), `InstallSoundDispatchMACEVersion()`, called from the library's CFM init after `InstallPack7DecimalSelectors()`:
  - replaces the toolbox entry for `_SoundDispatch` with a 68K stub;
  - selector `0x10` → returns `0x01028000` in the result slot;
  - any other selector → jumps to D11E4's original descriptor.
- **Built into** `config/pef/canonical/68kExceptionVectors.pef` (`520d0b5e…`, promoted 2026-12-06).

## 4. Verification Matrix

| Run | Machine / image | Check | Evidence | Result |
| --- | --- | --- | --- | --- |
| `20261202_131910` | `pm7500`, combined staged image `2ef21238…` | TattleTech start-up | General Hardware page shown; no `0xA800` fatal | **PASS** |
| `20261202_133907` | `pm7500`, LaunchProbe 1.7 | `MACEVersion` | `0x01028000`, equal to the PPC reference | **PASS** |
| `20261202_141643` | `pm7500`, LaunchProbe 1.8 | `MACEVersion` (L14) | unchanged `01028000` | **PASS** |
| `20261206_100915` (A-01) | `pm7500`, staged `s38bss` | TattleTech launch/quit | 12 steps, 0 task halts, baseline-equal | **PASS** |
| `20261206_110345` (A-01) | `pmg3dt`, staged `g38bss` | TattleTech launch/quit | 12 steps, 0 task halts | **PASS** |
| `20261206_121521`, `20261206_121714` (CST) | promoted candidates `s39` / `g39` | full CST | `SUITE END pass=13 fail=0`, 0 unexpected | **PASS** |

## 5. Synchronized Documentation & Next Failure Isolation

- Ledger: "B3 Native Comparison A-01..A-10", row **FBB-2**. History: Stage 35. Progress: `current-status.md`, `development-log.md` (2026-12-06). Index: `documentation/README.md`.
- Previous: [FBB-1 Deep Dive](Copland_B3_Failure_FBB1_Deep_Dive.md). Next in the sub-series: [FBB-3 Deep Dive](Copland_B3_Failure_FBB3_Deep_Dive.md) (MacDraw Pro FixMath).
- A side difference found at the same time: TattleTech reports "Power Mac 7100 (112)" where the PPC 7.5.5 reference reports the 7500. It was handled separately by D12 (`GestaltHardware`).
