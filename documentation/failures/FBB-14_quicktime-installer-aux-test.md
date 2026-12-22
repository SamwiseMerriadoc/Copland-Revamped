# Copland D11E4 Beta B4 "Appalachia" — 68K Runtime Failure FBB-14 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-FBB14-REPORT`  
**Date:** 2026-12-22  
**Target Platform:** Power Mac 7500 (`pm7500`, Open Firmware 1.0.5, PowerPC 601) under DingusPPC, 128 MB, for the dissection and the installer runs; System 7.5.5 on the PowerPC and the 68K reference machines for the native values. The cause is the same on all three current builds (`pm7500`, `pmg3dt`, `pm7100`), and the fix ships on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"). In the batch-7 goldens `LowMem` is D11E4's own (`963bb0196c4bace4…`, 126,736 bytes), and so is `Patches` (`b122d8743974f16c…`, 14,724 bytes).  
**Status:** **FAILURE FBB-14 DISSECTED & CLEARED LIVE (`VERIFIED`)** — the QuickTime 2.5 installer believed it was running on A/UX, made an A/UX system call, and took the session down. It now starts without any debugger message. It does not install yet: it stops later, with a message of its own (§5). Promoted 2026-12-22 05:02 (B4 batch 8).

**Failure-series note:** numbered by the owner on 2026-12-19. The first explanation, that the installer adds a trap of its own which Copland refuses, was **wrong** and is corrected here (§2.1). The fix chosen on that basis is right in itself and is part of this work, but it is not what clears the failure.

---

## 1. Executive Summary

**Symptom (`VERIFIED`).** Opening the QuickTime 2.5 installer (Apple Installer 4.0.3) gives "0xABF9/0x0 is unimplemented", a fatal Mixed Mode error, and then about 36 "SysError (-2526)" messages a second. The menu bar goes blank and the session is lost.

**Root cause (`VERIFIED`).** The word `HWCfgFlags` in low memory (`$0B22`) describes the hardware, one bit per feature. Copland fills low memory with ones at startup and never sets this word. So every feature looks present, including bit 9: A/UX, Apple's Unix. The installer tests that bit and then calls `$ABF9`, a trap that does not exist here.

**Fix (`VERIFIED`).** Copland now sets the word to `$EC00`, the value System 7.5.5 has on the PowerPC reference machine.

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Empirical Disproof of Initial Hypotheses (`DISPROVEN`)

- **"The installer installs its own trap `$ABF9`, and Copland refuses it"** (2026-12-19). `DISPROVEN` in two ways:
  - The unpacked code of the installer contains no such installation; it only calls the trap.
  - With Copland accepting handlers on unused traps (§3.2), the installer fails exactly as before (run `20261222_024922_qt25_after`).
- **"The selector `'cith'` must have been registered by the installer."** `DISPROVEN`: the flag that was read as "`'cith'` succeeded" is set earlier, by the A/UX test. The `'cith'` question is not even asked then.
- **"The first trap fix is incomplete"** (2026-12-19). `DISPROVEN`: the test program of that day crashed by itself. A corrected one (TrapProbe2) gives the same results on Copland with the fix as on System 7.5.5.

### 2.2 The Installer's Test (`VERIFIED`, disassembly)

`CODE` 2 is compressed in the file; the offsets are into the unpacked segment.

| Offset | What it does |
|---|---|
| +0xE62 | `Gestalt('a/ux')`; success means A/UX |
| +0xE7C to +0xE88 | otherwise reads `$0B22` and tests **bit 9** |
| +0xE94 | only if neither says A/UX: `Gestalt('cith')` |
| +0xEAE to +0xEBC | if any of the three said yes: calls `$ABF9` with the number 25 |

On Copland `Gestalt('a/ux')` fails as it should. The bit decides.

That `$ABF9` is A/UX's own dispatch trap is `STRONGLY SUPPORTED` by this logic; no A/UX documentation was consulted.

### 2.3 Where the Value Comes From (`VERIFIED`)

`InitLowMemForSys` in the `LowMem` library (code+0x3B0) fills addresses 0 to `$240F` with `$FF`, then sets a few of them. `$0B22` is not among them. A probe program that copies low memory to a file gives:

| System | `$0B22` | A/UX bit | FPU bit |
|---|---|---|---|
| System 7.5.5, PowerPC reference machine | `$EC00` | off | off |
| System 7.5.5, 68040 reference machine | `$FC00` | off | on |
| Copland, all three builds, before | `$FFFF` | **on** | **on** |

## 3. Code, Shim, or Patch Changes

**Two binary patches, in the image builder; no change to our C99 OS modules.** Both are in `tools/host/goldenpatch/stage4b.c`.

### 3.1 `lowmem_hwcfgflags` (op 65): the Fix

- Five words in place at code+0xB78. The function registers the address range `$0398` to `$039B` twice. The second time has no effect, because the table already holds that range, so its place is used to store `$EC00` in `$0B22`.
- The library's own code was run for all 70 registrations in a small interpreter, before and after the patch: the table is identical.
- `$0B22` is not one of the values Copland keeps per program, so one store at startup serves every program.
- `963bb019…` → `818b292d7a39e194…`, same size.
- **Other readers:** `SoundBundle` is the only system library found that reads the word (`InterfaceLib` passes the call on). It tests only bit 14, which is on in both values. The 68K code inside the System file was not searched.

### 3.2 `patches_unimplemented_trap_set` (op 64): Handlers on Unused Traps

- D11E4 ignores a program that sets its own handler on a trap the system does not implement, and calling that trap is then fatal. System 7.5.5 allows it. The owner chose on 2026-12-19 to follow 7.5.5.
- 13 words in place in `NormalizedSetTrapAddress`: such a trap's own entry becomes an ordinary 68K one, and the handler is stored the normal way.
- `b122d874…` → `4edb27b6249df086…`, same size.

**Both ops** check the input hash, every old word, and the output hash. Unit tests cover the refusals, a synthetic pass and a real-file pass.

## 4. Verification Matrix

| Run / Task ID | Machine | Disk | Result |
|---|---|---|---|
| `20261222_024814_qt25_before` | `pm7500` | installer disk of 2026-12-18 | **FAIL (reproduces)** |
| `20261222_024922_qt25_after` | `pm7500` | the same + op 64 only | **FAIL**, identical |
| `20261222_032221_qt25_lowmem` | `pm7500` | the same + op 65 only | **PASS** for this failure: 0 debugger messages, no crash; stops at §5 |
| `20261222_033110_qt25_b8` | `pm7500` | batch-8 candidate + installers | the same |
| `20261222_024143_X-TRAP2_refppc_slot1` | System 7.5.5 | reference disk | reference answer for op 64 |
| `20261222_024340_X-TRAP2_copland_pm7500_slot1` | `pm7500` | before op 64 | handler ignored, fatal |
| `20261222_024345_X-TRAP2_copland_pm7500_slot2` | `pm7500` | op 64 | same results as System 7.5.5 |
| `20261222_025929_X-LOWMEM_refppc_slot1`, `20261222_030456_X-LOWMEM_ref68k_slot1` | System 7.5.5 | reference disks | the values of §2.3 |
| `20261222_031200` / `_031204` / `_031210` `X-LOWMEM` | `pm7100` / `pmg3dt` / `pm7500` | batch 7 | `$FFFF` on all three |

- The two System 7.5.5 low-memory runs overlapped with another emulator. They read fixed values, so this does not affect them.
- **Gate of batch 8** (2026-12-22, 03:26 to 05:01, three emulators at once): CST PASS on all three builds (runs `20261222_044727`, `20261222_042830`, `20261222_044526`), WS-R 112 of 125 on each with only the 13 F-38 cases failing, the comparison scenarios, the trap and low-memory probes and six PowerPC programs PASS, `make check` 176 of 176.
- **End users** get this fix only with a new Power Patcher release, which needs the owner's approval.

## 5. Synchronized Documentation & Next Failure Isolation

- **Synced:** [ledger](LEDGER.md) row FBB-14; `CHANGELOG.md`; [documentation index](../README.md) (Failures table); [current status](../progress/current-status.md); [chronology](../history/chronology.md); the December [development log](../history/development-log/2026-12.md); the correction in the [PPC tester findings](../research/findings/PPC_Testers_2026-12-18.md) §7.3.
- **Next stop of the same installer (not numbered):** "A disk error has occurred and installation cannot continue. Your disk may be damaged." It is not a disk error.
  - `VERIFIED` (disassembly): before its first window the installer looks up the volume of its own resource file with MPW's inline `GetVRefNum` (`CODE` 1 +0xC3A). That code accepts only a refNum that is an offset into the FCB table (refNum mod `FSFCBLen` = 2), and otherwise returns −51 (`rfNumErr`). `CODE` 2 +0x101E turns any failure of that step into −51, and the installer's own error table shows the "disk error" text for −51.
  - `VERIFIED` (low-memory dumps): `CurMap` of a running program is 3 on all three Copland builds, and `$10E6` / `$0B06` on the two System 7.5.5 machines. `FSFCBLen` is `$5E` everywhere. 3 mod `$5E` is not 2, so the check fails.
  - `VERIFIED` (run `20261222_045416_qt25peek_qt_b8_505511`, memory read while the message was up): the installer's stored error is `$FFCD` = −51, and its own file number is 3.
  - This is the known difference D10 (owner, 2026-12-04), now with a program that loses function.
- **Other low-memory values:** most classic globals are never set by D11E4 and stay at `$FF`. Several are zero on both System 7.5.5 machines, which matters to a program that tests for zero. No program is known to fail because of them, so nothing was changed.
- **QuickTime 5.0.5:** its installer fails on another trap (`0xA88F/0x40`, "turned off"). Not traced.
